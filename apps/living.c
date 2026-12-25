/* A wallpaper with depth: the picture's near parts move more than its far ones when the phone is tilted, and faint contour lines
 * float in front. Denial shows it as a background layer. It draws only while something moves and the home screen is visible,
 * and steps aside while the phone is locked, so that the lock screen and the always-on display keep their own picture. */
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <gio/gio.h>
#include <glib-unix.h>
#include <math.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <wayland-client.h>
#include <wayland-egl.h>
#include "layer.h"
#include "apps.h"

enum { DW = 72, DH = 156 };
/* Two thirds of the screen's dots: at all of them the graphics chip manages only 37 pictures a second instead of 55 */
static int SCALE = 2;
#define REACH .30f	/* tilt in radians for the full shift; beyond it the middle follows along */
#define DEAD .012f	/* smaller changes are the sensor's noise */

static struct wl_display *display;
static struct wl_compositor *compositor;
static struct zwlr_layer_shell_v1 *shell;
static struct wl_surface *surface;
static struct zwlr_layer_surface_v1 *layer;
static struct wl_egl_window *native;
static struct wl_callback *waiting;	/* Denial answers it only while the wallpaper is visible */
static EGLDisplay egl;
static EGLConfig config;
static EGLContext context;
static EGLSurface target;
static GLuint show, lines, pic, depth, over;
static GMainLoop *loop;
static char *picture;
static int width, height, accel[3] = { -1, -1, -1 };
static gboolean locked = TRUE, on = TRUE, low, fake, logging, lines_on = TRUE;
static int in_front;	/* apps on the screen; the picture rests under them */
static guint idle_timer, battery_timer;
static int pause_at = 20;	/* percent; at this level and below the picture holds still, unless it charges. 0: never */
static float seen[2], aim[2], base[2], at[2], intro;	/* across, up: measured, without noise, middle, shown */
static gboolean have;
static gint64 last, since;
static int frames;
static double worst;

static const char VERTEX[] = "#version 300 es\nout vec2 uv; void main() { vec2 p = vec2(gl_VertexID & 1, gl_VertexID >> 1) * 2.; uv = vec2(p.x, 1. - p.y); gl_Position = vec4(p * 2. - 1., 0, 1); }";
static const char SHOW[] = "#version 300 es\nprecision highp float; in vec2 uv; out vec4 o; uniform sampler2D pic, depth, over; uniform vec2 shift; uniform float zoom, front;\n"
"void main() { vec2 q = (uv - .5) / zoom + .5, p = q; p = q - shift * (texture(depth, p).r - .3); p = q - shift * (texture(depth, p).r - .3);\n"
" vec2 l = texture(over, (uv - .5) / 1.12 + .5 - shift * 1.5).rg, t = texture(over, (uv - .5) / 1.12 + .5 - shift * 2.4).rg;\n"
" vec3 c = texture(pic, p).rgb; c = mix(c, vec3(1), l.r * front * .16); o = vec4(mix(c, vec3(1., .95, .0), t.g * front * .75), 1); }";
/* Contour lines and the triangle, drawn once */
static const char LINES[] = "#version 300 es\nprecision highp float; in vec2 uv; out vec4 o;\n"
"float edge(vec2 p, vec2 a, vec2 b) { vec2 d = b - a; return length(p - a - d * clamp(dot(p - a, d) / dot(d, d), 0., 1.)); }\n"
"void main() { float y = 1. - uv.y; vec2 p = vec2(uv.x, y * 2.1667); vec2 q = p * 2.3 + vec2(.7, .2); q += .45 * sin(q.yx * 1.7 + vec2(.4, 2.1));\n"
" float f = (sin(q.x * 1.3 + 1.) + sin(q.y * 1.1 + .5 * q.x) + .5 * sin(q.x * 2.3 - q.y * 1.9)) * 2.2; float w = fwidth(f);\n"
" float line = 1. - smoothstep(.5, 1.5, abs(fract(f) - .5) / w); line *= smoothstep(.15, .5, y) * .6 + .4;\n"
" vec2 c = vec2(.5, 1.06); float s = .085, d = min(min(edge(p, c + vec2(-s, -.6 * s), c + vec2(s, -.6 * s)), edge(p, c + vec2(s, -.6 * s), c + vec2(0, 1.13 * s))), edge(p, c + vec2(-s, -.6 * s), c + vec2(0, 1.13 * s)));\n"
" float px = fwidth(p.x); o = vec4(line, 1. - smoothstep(.9 * px, 1.9 * px, d), 0, 1); }";

static GLuint program(const char *fragment)
{
	GLuint p = glCreateProgram();
	const char *s[] = { VERTEX, fragment };
	GLint ok;

	for (int i = 0; i < 2; i++) {
		GLuint h = glCreateShader(i ? GL_FRAGMENT_SHADER : GL_VERTEX_SHADER);

		glShaderSource(h, 1, &s[i], NULL);
		glCompileShader(h);
		glAttachShader(p, h);
		glDeleteShader(h);
	}
	glLinkProgram(p);
	glGetProgramiv(p, GL_LINK_STATUS, &ok);
	if (!ok) {
		char log[600];

		glGetProgramInfoLog(p, sizeof log, NULL, log);
		g_error("shader: %s", log);
	}
	return p;
}

static GLuint texture(void)
{
	GLuint t;

	glGenTextures(1, &t);
	glBindTexture(GL_TEXTURE_2D, t);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_MIRRORED_REPEAT);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_MIRRORED_REPEAT);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	return t;
}

/* How near each part of the picture is, guessed: bright and colourful things are in front of dark ones, and the bottom is nearer */
static void guess_depth(GdkPixbuf *b)
{
	g_autoptr(GdkPixbuf) s = gdk_pixbuf_scale_simple(b, DW, DH, GDK_INTERP_BILINEAR);
	static float v[DW * DH], t[DW * DH];
	static guchar out[DW * DH];
	int n = gdk_pixbuf_get_n_channels(s), row = gdk_pixbuf_get_rowstride(s);
	const guchar *d = gdk_pixbuf_read_pixels(s);
	float low = 9, high = -9;

	for (int y = 0; y < DH; y++)
		for (int x = 0; x < DW; x++) {
			const guchar *c = d + y * row + x * n;
			int most = MAX(c[0], MAX(c[1], c[2])), least = MIN(c[0], MIN(c[1], c[2]));

			v[y * DW + x] = (.6f * most + .4f * (most - least)) / 255;
		}
	for (int pass = 0; pass < 6; pass++) {	/* smooth, so that nothing tears */
		for (int y = 0; y < DH; y++)
			for (int x = 0; x < DW; x++) {
				float a = 0;

				for (int k = -2; k <= 2; k++)
					a += pass & 1 ? v[CLAMP(y + k, 0, DH - 1) * DW + x] : v[y * DW + CLAMP(x + k, 0, DW - 1)];
				t[y * DW + x] = a / 5;
			}
		memcpy(v, t, sizeof v);
	}
	for (int i = 0; i < DW * DH; i++) {
		low = MIN(low, v[i]);
		high = MAX(high, v[i]);
	}
	for (int i = 0; i < DW * DH; i++)
		out[i] = CLAMP(((v[i] - low) / MAX(high - low, .05f) * .62f + (float)(i / DW) / DH * .38f) * 255, 0, 255);
	glBindTexture(GL_TEXTURE_2D, depth);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, DW, DH, 0, GL_RED, GL_UNSIGNED_BYTE, out);
}

/* Denial keeps the choice as {"all": "file:/..."} */
static char *chosen(void)
{
	g_autofree char *f = g_build_filename(g_get_user_state_dir(), "denial", "wallpaper", NULL), *text = NULL;
	char *a, *b;

	if (!g_file_get_contents(f, &text, NULL, NULL) || !(a = strstr(text, "\"file:")) || !(b = strchr(a + 6, '"')))
		return NULL;
	g_autofree char *part = g_strndup(a + 6, b - a - 6);
	return g_uri_unescape_string(g_str_has_prefix(part, "//") ? part + 2 : part, NULL);
}

/* The picture, cut to the screen's shape as Denial does it */
static gboolean load(void)
{
	g_autoptr(GError) e = NULL;
	g_autoptr(GdkPixbuf) b = picture ? gdk_pixbuf_new_from_file(picture, &e) : NULL;
	int w = width * SCALE, h = height * SCALE;

	if (!b) {
		g_warning("no picture: %s", e ? e->message : "none chosen");
		return FALSE;
	}
	double k = MAX((double)w / gdk_pixbuf_get_width(b), (double)h / gdk_pixbuf_get_height(b));
	g_autoptr(GdkPixbuf) o = gdk_pixbuf_new(GDK_COLORSPACE_RGB, FALSE, 8, w, h);
	gdk_pixbuf_scale(b, o, 0, 0, w, h, (w - gdk_pixbuf_get_width(b) * k) / 2, (h - gdk_pixbuf_get_height(b) * k) / 2, k, k, GDK_INTERP_BILINEAR);
	glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 4);	/* GdkPixbuf fills its lines up to 4 bytes */
	glBindTexture(GL_TEXTURE_2D, pic);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, w, h, 0, GL_RGB, GL_UNSIGNED_BYTE, gdk_pixbuf_read_pixels(o));
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	guess_depth(o);
	return TRUE;
}

static void prepare(void)
{
	GLuint f, vao;
	int w = width * SCALE, h = height * SCALE;

	glGenVertexArrays(1, &vao);
	glBindVertexArray(vao);
	show = program(SHOW);
	lines = program(LINES);
	pic = texture();
	depth = texture();
	over = texture();
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RG8, w, h, 0, GL_RG, GL_UNSIGNED_BYTE, NULL);
	glGenFramebuffers(1, &f);
	glBindFramebuffer(GL_FRAMEBUFFER, f);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, over, 0);
	glViewport(0, 0, w, h);
	glUseProgram(lines);
	glDrawArrays(GL_TRIANGLES, 0, 3);
	glBindFramebuffer(GL_FRAMEBUFFER, 0);
	glDeleteFramebuffers(1, &f);
	glUseProgram(show);
	glUniform1i(glGetUniformLocation(show, "pic"), 0);
	glUniform1i(glGetUniformLocation(show, "depth"), 1);
	glUniform1i(glGetUniformLocation(show, "over"), 2);
}

/* ---------------------------------------------------------------- tilt */

static void find_sensor(void)
{
	static const char *const axis[] = { "x", "y", "z" };

	for (int i = 0; i < 16; i++) {
		g_autofree char *n = g_strdup_printf("/sys/bus/iio/devices/iio:device%d/in_accel_x_raw", i);

		if (access(n, R_OK))
			continue;
		for (int k = 0; k < 3; k++) {
			g_autofree char *f = g_strdup_printf("/sys/bus/iio/devices/iio:device%d/in_accel_%s_raw", i, axis[k]);

			accel[k] = open(f, O_RDONLY | O_CLOEXEC);
		}
		return;
	}
}

static float turned(float a) { return a > G_PI ? a - 2 * G_PI : a < -G_PI ? a + 2 * G_PI : a; }

static void feel(float dt)
{
	float g[3], now[2];

	if (fake) {
		double t = g_get_monotonic_time() / 1e6;

		now[0] = .28f * sin(t * 1.9);
		now[1] = .28f * sin(t * 1.3);
	} else {
		for (int k = 0; k < 3; k++) {
			char s[16] = "";

			if (accel[k] < 0 || pread(accel[k], s, sizeof s - 1, 0) <= 0)
				return;
			g[k] = atoi(s);
		}
		now[0] = atan2f(g[0], hypotf(g[1], g[2]));
		now[1] = atan2f(g[1], g[2]);
	}
	for (int k = 0; k < 2; k++) {
		if (!have)
			seen[k] = aim[k] = base[k] = now[k];
		seen[k] += turned(now[k] - seen[k]) * (1 - expf(-dt / .09f));
		seen[k] = turned(seen[k]);
		float d = turned(seen[k] - aim[k]);
		if (fabsf(d) > DEAD)
			aim[k] = turned(aim[k] + d - copysignf(DEAD, d));
		d = turned(aim[k] - base[k]);
		if (fabsf(d) > REACH)
			base[k] = turned(base[k] + d - copysignf(REACH, d));
	}
	have = TRUE;
}

/* ---------------------------------------------------------------- drawing */

static void step(void);
static void answered(void *d, struct wl_callback *cb, uint32_t t)
{
	wl_callback_destroy(cb);
	waiting = NULL;
	step();
}
static const struct wl_callback_listener answer = { answered };

static void draw(void)
{
	float ease = intro * intro * (3 - 2 * intro);

	glViewport(0, 0, width * SCALE, height * SCALE);
	glUseProgram(show);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, pic);
	glActiveTexture(GL_TEXTURE1);
	glBindTexture(GL_TEXTURE_2D, depth);
	glActiveTexture(GL_TEXTURE2);
	glBindTexture(GL_TEXTURE_2D, over);
	glActiveTexture(GL_TEXTURE0);
	glUniform2f(glGetUniformLocation(show, "shift"), at[0] / REACH * .042f * ease, at[1] / REACH * .020f * ease);
	glUniform1f(glGetUniformLocation(show, "zoom"), 1 + .065f * ease);
	glUniform1f(glGetUniformLocation(show, "front"), lines_on ? ease : 0);
	glDrawArrays(GL_TRIANGLES, 0, 3);
	waiting = wl_surface_frame(surface);
	wl_callback_add_listener(waiting, &answer, NULL);
	eglSwapBuffers(egl, target);
	wl_display_flush(display);
}

static gboolean look(gpointer data)
{
	idle_timer = 0;
	step();
	return G_SOURCE_REMOVE;
}

static void step(void)
{
	gint64 now = g_get_monotonic_time();
	float dt = CLAMP((now - last) / 1e6f, .001f, .2f), far = 0;

	if (!target || waiting || idle_timer)
		return;
	if (in_front && intro >= 1) {	/* goes on when the last one is gone */
		frames = 0;
		return;
	}
	if (logging) {
		if (frames && dt * 1000 > worst && dt < .2f)
			worst = dt * 1000;
		if (now - since > 2000000) {
			g_print("%.1f pictures/s, longest gap %.0f ms\n", frames * 1e6 / (now - since), worst);
			since = now;
			frames = 0;
			worst = 0;
		}
	}
	last = now;
	feel(dt);
	for (int k = 0; k < 2; k++) {
		float want = turned(aim[k] - base[k]);

		at[k] += (want - at[k]) * (1 - expf(-dt / .11f));
		far = MAX(far, fabsf(want - at[k]));
	}
	if (intro < 1 || far > .0015f) {
		intro = MIN(1, intro + MIN(dt, .04f) / .7f);
		frames++;
		draw();
	} else		/* at rest: nothing is drawn, the sensor is read now and then */
		idle_timer = g_timeout_add(120, look, NULL);
}

/* ---------------------------------------------------------------- on and off the screen */

static void hide(void)
{
	if (idle_timer)
		g_source_remove(idle_timer);
	idle_timer = 0;
	if (waiting)
		wl_callback_destroy(waiting);
	waiting = NULL;
	if (target) {
		eglMakeCurrent(egl, EGL_NO_SURFACE, EGL_NO_SURFACE, context);
		eglDestroySurface(egl, target);
		wl_egl_window_destroy(native);
	}
	target = EGL_NO_SURFACE;
	if (layer)
		zwlr_layer_surface_v1_destroy(layer);
	if (surface)
		wl_surface_destroy(surface);
	layer = NULL;
	surface = NULL;
	wl_display_flush(display);
}

static void sized(void *d, struct zwlr_layer_surface_v1 *l, uint32_t serial, uint32_t w, uint32_t h)
{
	gboolean first = !show;

	zwlr_layer_surface_v1_ack_configure(l, serial);
	if (!w || !h || (target && (int)w == width && (int)h == height))
		return;
	gboolean other = (int)w != width || (int)h != height;
	width = w;
	height = h;
	if (target) {
		wl_egl_window_resize(native, w * SCALE, h * SCALE, 0, 0);
	} else {
		native = wl_egl_window_create(surface, w * SCALE, h * SCALE);
		target = eglCreateWindowSurface(egl, config, (EGLNativeWindowType)native, NULL);
		eglMakeCurrent(egl, target, target, context);
		eglSwapInterval(egl, 0);	/* never wait inside: hidden, no answer would come */
	}
	if (first)
		prepare();
	if ((first || other) && !load()) {
		hide();
		return;
	}
	intro = 0;
	have = FALSE;
	at[0] = at[1] = 0;
	last = since = g_get_monotonic_time();
	step();
}
static void closed(void *d, struct zwlr_layer_surface_v1 *l) { hide(); }
static const struct zwlr_layer_surface_v1_listener events = { sized, closed };

static void appear(void)
{
	if (surface || !picture)
		return;
	surface = wl_compositor_create_surface(compositor);
	wl_surface_set_buffer_scale(surface, SCALE);
	struct wl_region *none = wl_compositor_create_region(compositor);
	wl_surface_set_input_region(surface, none);
	wl_region_destroy(none);
	layer = zwlr_layer_shell_v1_get_layer_surface(shell, surface, NULL, ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND, "living-wallpaper");
	zwlr_layer_surface_v1_set_anchor(layer, 15);
	zwlr_layer_surface_v1_set_exclusive_zone(layer, -1);
	zwlr_layer_surface_v1_add_listener(layer, &events, NULL);
	wl_surface_commit(surface);
	wl_display_flush(display);
}

/* The settings, written by Settings */
static char *settings_file(void) { return g_build_filename(g_get_user_config_dir(), "denial", "living-wallpaper.conf", NULL); }
static void settings(void)
{
	g_autoptr(GKeyFile) k = g_key_file_new();
	g_autofree char *f = settings_file();

	on = lines_on = TRUE;
	pause_at = 20;
	if (!g_key_file_load_from_file(k, f, 0, NULL))
		return;
	if (g_key_file_has_key(k, "living", "on", NULL))
		on = g_key_file_get_boolean(k, "living", "on", NULL);
	if (g_key_file_has_key(k, "living", "lines", NULL))
		lines_on = g_key_file_get_boolean(k, "living", "lines", NULL);
	if (g_key_file_has_key(k, "living", "pause", NULL))
		pause_at = g_key_file_get_integer(k, "living", "pause", NULL);
}

static int percent(void)	/* -1 on the cable */
{
	const char *dir = g_getenv("LIVING_BATTERY") ? g_getenv("LIVING_BATTERY") : "/sys/class/power_supply/battery";
	g_autofree char *a = g_build_filename(dir, "status", NULL), *b = g_build_filename(dir, "capacity", NULL), *s = NULL, *c = NULL;

	if (!g_file_get_contents(a, &s, NULL, NULL) || !g_file_get_contents(b, &c, NULL, NULL) || !g_str_has_prefix(s, "Discharging"))
		return -1;
	return atoi(c);
}

static gboolean decide(gpointer data)
{
	gboolean wanted = on && !locked;

	if (wanted) {	/* two percent more to start again, so that it does not go back and forth */
		int p = percent();
		gboolean now = p >= 0 && pause_at > 0 && p <= pause_at + (low ? 2 : 0);

		if (now != low && logging)
			g_print("battery %d %%, limit %d: %s\n", p, pause_at, now ? "holds still" : "moves");
		low = now;
	}
	if (wanted && !battery_timer)
		battery_timer = g_timeout_add_seconds(30, decide, NULL);
	else if (!wanted && battery_timer) {
		g_source_remove(battery_timer);
		battery_timer = 0;
		wanted && !low ? appear() : hide();
		return G_SOURCE_REMOVE;
	}
	wanted && !low ? appear() : hide();
	return G_SOURCE_CONTINUE;
}

static void lock_changed(gboolean now)
{
	if (now == locked)
		return;
	locked = now;
	decide(NULL);
}

static void other_settings(GFileMonitor *m, GFile *a, GFile *b, GFileMonitorEvent e, gpointer d)
{
	gboolean before = lines_on;

	settings();
	low = FALSE;
	decide(NULL);
	if (before != lines_on && target && !waiting) {	/* at rest: show it at once */
		if (idle_timer)
			g_source_remove(idle_timer);
		idle_timer = 0;
		draw();
	}
}

static void session_news(GDBusConnection *b, const char *who, const char *path, const char *i, const char *s, GVariant *v, gpointer d)
{
	g_autoptr(GVariant) changed = g_variant_get_child_value(v, 1);
	gboolean now;

	if (!g_strcmp0(path, d) && g_variant_lookup(changed, "LockedHint", "b", &now))
		lock_changed(now);
}

static void watch_lock(GDBusConnection *bus)
{
	g_autoptr(GVariant) r = g_dbus_connection_call_sync(bus, "org.freedesktop.login1", "/org/freedesktop/login1/seat/seat0", "org.freedesktop.DBus.Properties", "Get",
		g_variant_new("(ss)", "org.freedesktop.login1.Seat", "ActiveSession"), NULL, 0, 3000, NULL, NULL);
	g_autoptr(GVariant) v = NULL;
	char *path = NULL;

	if (!r)
		g_error("the session cannot be found");
	g_variant_get(r, "(v)", &v);
	g_variant_get(v, "(so)", NULL, &path);
	g_dbus_connection_signal_subscribe(bus, "org.freedesktop.login1", "org.freedesktop.DBus.Properties", "PropertiesChanged", path, NULL, 0, session_news, path, NULL);
	g_autoptr(GVariant) l = g_dbus_connection_call_sync(bus, "org.freedesktop.login1", path, "org.freedesktop.DBus.Properties", "Get",
		g_variant_new("(ss)", "org.freedesktop.login1.Session", "LockedHint"), NULL, 0, 3000, NULL, NULL);
	if (l) {
		g_autoptr(GVariant) h = NULL;

		g_variant_get(l, "(v)", &h);
		lock_changed(g_variant_get_boolean(h));
	}
}

static void other_picture(GFileMonitor *m, GFile *a, GFile *b, GFileMonitorEvent e, gpointer d)
{
	char *now = chosen();

	if (!g_strcmp0(now, picture)) {
		g_free(now);
		return;
	}
	g_free(picture);
	picture = now;
	hide();
	width = 0;		/* loads it again */
	decide(NULL);
}

/* The windows of the apps, and which of them are not put away */
struct app { gboolean front, next; };
static void count(int by)
{
	in_front += by;
	if (by < 0 && !in_front && target && !waiting && !idle_timer) {
		last = since = g_get_monotonic_time();
		step();
	}
}
static void app_text(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, const char *s) { }
static void app_output(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, struct wl_output *o) { }
static void app_state(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, struct wl_array *states)
{
	struct app *a = d;
	uint32_t *s;

	a->next = TRUE;
	wl_array_for_each(s, states)
		if (*s == ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_MINIMIZED)
			a->next = FALSE;
}
static void app_done(void *d, struct zwlr_foreign_toplevel_handle_v1 *h)
{
	struct app *a = d;

	if (a->next == a->front)
		return;
	a->front = a->next;
	count(a->front ? 1 : -1);
}
static void app_closed(void *d, struct zwlr_foreign_toplevel_handle_v1 *h)
{
	struct app *a = d;

	zwlr_foreign_toplevel_handle_v1_destroy(h);
	if (a->front)
		count(-1);
	g_free(a);
}
static void app_parent(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, struct zwlr_foreign_toplevel_handle_v1 *p) { }
static const struct zwlr_foreign_toplevel_handle_v1_listener app_events = { app_text, app_text, app_output, app_output, app_state, app_done, app_closed, app_parent };
static void app_new(void *d, struct zwlr_foreign_toplevel_manager_v1 *m, struct zwlr_foreign_toplevel_handle_v1 *h)
{
	zwlr_foreign_toplevel_handle_v1_add_listener(h, &app_events, g_new0(struct app, 1));
}
static void app_end(void *d, struct zwlr_foreign_toplevel_manager_v1 *m) { }
static const struct zwlr_foreign_toplevel_manager_v1_listener apps = { app_new, app_end };

static void found(void *d, struct wl_registry *r, uint32_t n, const char *i, uint32_t v)
{
	if (!strcmp(i, wl_compositor_interface.name))
		compositor = wl_registry_bind(r, n, &wl_compositor_interface, 4);
	else if (!strcmp(i, zwlr_layer_shell_v1_interface.name))
		shell = wl_registry_bind(r, n, &zwlr_layer_shell_v1_interface, 1);
	else if (!strcmp(i, zwlr_foreign_toplevel_manager_v1_interface.name))
		zwlr_foreign_toplevel_manager_v1_add_listener(wl_registry_bind(r, n, &zwlr_foreign_toplevel_manager_v1_interface, MIN(v, 3)), &apps, NULL);
}
static void gone(void *d, struct wl_registry *r, uint32_t n) { }
static const struct wl_registry_listener names = { found, gone };

static gboolean readable(int fd, GIOCondition c, gpointer d)
{
	if (c & (G_IO_HUP | G_IO_ERR) || wl_display_dispatch(display) < 0) {
		g_main_loop_quit(loop);
		return G_SOURCE_REMOVE;
	}
	wl_display_flush(display);
	return G_SOURCE_CONTINUE;
}

int main(void)
{
	static const EGLint want[] = { EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 0, EGL_NONE };
	static const EGLint three[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
	EGLint n;

	fake = g_getenv("LIVING_FAKE") != NULL;
	logging = g_getenv("LIVING_LOG") != NULL;
	settings();
	if (g_getenv("LIVING_SCALE"))
		SCALE = CLAMP(atoi(g_getenv("LIVING_SCALE")), 1, 3);
	setvbuf(stdout, NULL, _IOLBF, 0);
	display = wl_display_connect(NULL);
	if (!display)
		return 1;	/* not there yet; systemd tries again */
	wl_registry_add_listener(wl_display_get_registry(display), &names, NULL);
	wl_display_roundtrip(display);
	if (!compositor || !shell)
		g_error("this desktop has no layers");
	egl = eglGetDisplay((EGLNativeDisplayType)display);
	eglInitialize(egl, NULL, NULL);
	eglBindAPI(EGL_OPENGL_ES_API);
	if (!eglChooseConfig(egl, want, &config, 1, &n) || !n || !(context = eglCreateContext(egl, config, EGL_NO_CONTEXT, three)))
		g_error("no graphics");
	find_sensor();
	picture = chosen();
	loop = g_main_loop_new(NULL, FALSE);
	g_unix_fd_add(wl_display_get_fd(display), G_IO_IN | G_IO_HUP | G_IO_ERR, readable, NULL);
	g_autofree char *f = g_build_filename(g_get_user_state_dir(), "denial", "wallpaper", NULL);
	g_autoptr(GFile) file = g_file_new_for_path(f);
	GFileMonitor *m = g_file_monitor_file(file, G_FILE_MONITOR_WATCH_MOVES, NULL, NULL);
	if (m)
		g_signal_connect(m, "changed", G_CALLBACK(other_picture), NULL);
	g_autofree char *g = settings_file();
	g_autoptr(GFile) sheet = g_file_new_for_path(g);
	GFileMonitor *o = g_file_monitor_file(sheet, G_FILE_MONITOR_WATCH_MOVES, NULL, NULL);
	if (o)
		g_signal_connect(o, "changed", G_CALLBACK(other_settings), NULL);
	GDBusConnection *bus = g_bus_get_sync(G_BUS_TYPE_SYSTEM, NULL, NULL);
	if (!bus)
		g_error("no system bus");
	watch_lock(bus);
	g_main_loop_run(loop);
	return 1;	/* the desktop is gone; systemd starts it again with the next one */
}
