// SPDX-License-Identifier: MIT
/*
 * Keeps a picture on Denial's always-on display. The AOD Art app writes it to ~/.local/share/aod-art/NUMBER.raw: width and
 * height (32 bit), then the pixels (blue, green, red, unused). With several pictures the next one comes every few minutes.
 */
#define _GNU_SOURCE
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>
#include "ambient.h"
#include "layer.h"

static struct wl_compositor *compositor;
static struct wl_shm *shm;
static struct zwlr_layer_shell_v1 *layers;
static struct denial_ambient_manager_v1 *manager;
static struct wl_surface *surface;
static char dir[400];
static int every = 5;				/* minutes per picture */
static struct { int number; time_t written; } shown = { -1, 0 };

static void gone(void *d, struct wl_buffer *b) { wl_buffer_destroy(b); }
static const struct wl_buffer_listener buffer_events = { gone };

/*
 * Puts the picture that is due at this moment on the surface. When it is there already, it is only sent again to answer
 * a frame event: Denial waits for that answer without sleeping.
 */
static void draw(time_t now, int answer)
{
	char path[440];
	uint32_t size[2];
	struct stat st;
	int count = 0, number, f, m;
	size_t bytes;
	void *to;
	FILE *set;

	snprintf(path, sizeof(path), "%s/minutes", dir);
	if ((set = fopen(path, "r"))) {
		if (fscanf(set, "%d", &every) != 1 || every < 1)
			every = 5;
		fclose(set);
	}
	while (snprintf(path, sizeof(path), "%s/%d.raw", dir, count), !access(path, R_OK))
		count++;
	if (!count)
		exit(0);			/* no picture: Denial shows the clock alone */
	number = now / 60 / every % count;
	snprintf(path, sizeof(path), "%s/%d.raw", dir, number);
	if ((f = open(path, O_RDONLY | O_CLOEXEC)) < 0)
		return;
	if (fstat(f, &st) || (!answer && number == shown.number && st.st_mtime == shown.written) || read(f, size, 8) != 8 ||
	    !size[0] || !size[1] || size[0] > 2000 || size[1] > 2000 || st.st_size != 8 + (off_t)size[0] * size[1] * 4) {
		close(f);
		return;
	}
	bytes = (size_t)size[0] * size[1] * 4;
	m = memfd_create("aod-art", MFD_CLOEXEC);
	if (m >= 0 && !ftruncate(m, bytes) && (to = mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, m, 0)) != MAP_FAILED) {
		if (pread(f, to, bytes, 8) == (ssize_t)bytes) {
			struct wl_shm_pool *pool = wl_shm_create_pool(shm, m, bytes);
			struct wl_buffer *b = wl_shm_pool_create_buffer(pool, 0, size[0], size[1], size[0] * 4, WL_SHM_FORMAT_XRGB8888);

			wl_shm_pool_destroy(pool);
			wl_buffer_add_listener(b, &buffer_events, NULL);
			wl_surface_attach(surface, b, 0, 0);
			wl_surface_damage_buffer(surface, 0, 0, size[0], size[1]);
			wl_surface_commit(surface);
			shown.number = number;
			shown.written = st.st_mtime;
		}
		munmap(to, bytes);
	}
	if (m >= 0)
		close(m);
	close(f);
}

static void interval(void *d, struct denial_ambient_surface_v1 *a, uint32_t ms) { }
static void frame(void *d, struct denial_ambient_surface_v1 *a, uint32_t serial, uint32_t sh, uint32_t sl, uint32_t sn,
		  uint32_t uh, uint32_t ul, uint32_t un)
{
	static uint32_t follows;

	/* The first one comes while the screen fades out. An answer then is lost, and Denial waits for it at full speed */
	if (sl > follows + 1 || sl + 1 < follows)
		usleep(1500000);
	follows = ul;
	draw(time(NULL) + 1, 1);
}
static const struct denial_ambient_surface_v1_listener ambient_events = { interval, frame };

static void configure(void *d, struct zwlr_layer_surface_v1 *l, uint32_t serial, uint32_t w, uint32_t h)
{
	zwlr_layer_surface_v1_ack_configure(l, serial);
	draw(time(NULL), 0);
}
static void closed(void *d, struct zwlr_layer_surface_v1 *l) { exit(1); }
static const struct zwlr_layer_surface_v1_listener layer_events = { configure, closed };

static void global(void *d, struct wl_registry *r, uint32_t name, const char *what, uint32_t version)
{
	if (!strcmp(what, "wl_compositor"))
		compositor = wl_registry_bind(r, name, &wl_compositor_interface, 4);
	else if (!strcmp(what, "wl_shm"))
		shm = wl_registry_bind(r, name, &wl_shm_interface, 1);
	else if (!strcmp(what, "zwlr_layer_shell_v1"))
		layers = wl_registry_bind(r, name, &zwlr_layer_shell_v1_interface, 1);
	else if (!strcmp(what, "denial_ambient_manager_v1"))
		manager = wl_registry_bind(r, name, &denial_ambient_manager_v1_interface, 1);
}
static void global_gone(void *d, struct wl_registry *r, uint32_t name) { }
static const struct wl_registry_listener registry_events = { global, global_gone };

int main(void)
{
	struct wl_display *display = wl_display_connect(NULL);
	struct zwlr_layer_surface_v1 *layer;
	struct denial_ambient_surface_v1 *ambient;
	struct wl_region *none;
	uint32_t size[2] = { 0, 0 };
	char path[440];
	int f;

	snprintf(dir, sizeof(dir), "%s/.local/share/aod-art", getenv("HOME"));
	snprintf(path, sizeof(path), "%s/0.raw", dir);
	if ((f = open(path, O_RDONLY)) < 0 || read(f, size, 8) != 8)
		return 0;
	close(f);
	if (!display)
		return 1;
	wl_registry_add_listener(wl_display_get_registry(display), &registry_events, NULL);
	wl_display_roundtrip(display);
	if (!compositor || !shm || !layers || !manager) {
		fprintf(stderr, "this session has no always-on pictures\n");
		return 1;
	}
	surface = wl_compositor_create_surface(compositor);
	layer = zwlr_layer_shell_v1_get_layer_surface(layers, surface, NULL, ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND, "aod-art");
	zwlr_layer_surface_v1_add_listener(layer, &layer_events, NULL);
	zwlr_layer_surface_v1_set_size(layer, size[0], size[1]);
	none = wl_compositor_create_region(compositor);
	wl_surface_set_input_region(surface, none);
	wl_region_destroy(none);
	ambient = denial_ambient_manager_v1_get_ambient_surface(manager, surface);
	denial_ambient_surface_v1_add_listener(ambient, &ambient_events, NULL);
	denial_ambient_surface_v1_set_interval_hint(ambient, 60000);
	wl_surface_commit(surface);
	while (wl_display_dispatch(display) != -1)
		;
	return 1;
}
