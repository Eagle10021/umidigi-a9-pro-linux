// SPDX-License-Identifier: GPL-2.0
/*
 * Start animation, inspired by the interface of Arknights: Endfield, drawn on the bare screen until Denial takes over: a triangle of
 * flowing map lines, its frame, the name behind a yellow block. Denial's shell carries the picture on (start_cover.dart) and
 * opens the triangle onto its home screen; a shell that does not say so ("start-cover") gets the opening from here.
 * "bootanim FILE FPS SECONDS" writes raw pictures (XRGB, 1080 x 2340) into a file instead, "bootanim time" measures.
 */
#include <dirent.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/kd.h>
#include <math.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include "animation/letters.h"

#define W 1080
#define H 2340
#define CX 540.f			/* middle of the triangle */
#define CY 1110.f
#define R 372.f				/* half its width */
#define ROOT3 1.7320508f
#define EX 108				/* the part that changes every frame: x, y, width, height */
#define EY 752
#define EW 864
#define EH 864
#define CELL 6				/* the map is worked out every CELL pixels and filled in between */
#define GW (EW / CELL + 3)
#define GH (EH / CELL + 3)
#define BG 24
#define INK 240
#define BAR_Y (H - 300)
#define CELLS 22
#define OPEN_S .62f			/* the triangle opening at the end */
#define THREADS 4
#define CHUNK 12			/* rows a thread takes at a time: slow cores simply take fewer */

static uint8_t *ground;			/* faint map lines behind everything, 0..255 */
static uint32_t *page;			/* the picture as it is on the screen, for the parts that change */
static uint8_t name_a[NAME_H * NAME_W], sub_a[SUB_H * SUB_W];
static float grid[GH][GW];

static float clamp(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
static float ease(float t) { t = 1 - clamp(t); return 1 - t * t * t * t; }
static float inout(float t) { t = clamp(t); return t * t * (3 - 2 * t); }
static uint32_t grey(float v) { uint32_t g = v; return 0xff000000 | g << 16 | g << 8 | (g > 1 ? g : 0); }

/* Height of the land; x and y in pixels */
static float land(float x, float y, float t)
{
	float a, b;

	x /= 240; y /= 240;
	a = x + .55f * sinf(1.3f * y + .35f * t) + .25f * sinf(2.9f * x - .5f * t + 1);
	b = y + .5f * sinf(1.1f * x - .28f * t + 2);
	return .55f * sinf(1.25f * a + .4f * sinf(b)) + .45f * sinf(1.7f * b - .22f * t) + .28f * sinf(2.3f * a + 1.9f * b + .3f * t) +
	       .12f * sinf(5.1f * a - 3.3f * b);
}

/* How much a pixel is covered by a map line: v = height times number of lines, g = its slope per pixel */
static inline float line(float v, float g, float half) { return clamp(half - fabsf(v - rintf(v)) / g + .5f); }

/* Work is split into rows between a few threads */
static void (*job)(int, int, float);
static float job_t;
static int job_b;
static atomic_int job_next;
static pthread_barrier_t go, done;

static void share(void)
{
	int a;

	while ((a = atomic_fetch_add(&job_next, CHUNK)) < job_b)
		job(a, a + CHUNK < job_b ? a + CHUNK : job_b, job_t);
}
static void *worker(void *n)
{
	for (;;) {
		pthread_barrier_wait(&go);
		share();
		pthread_barrier_wait(&done);
	}
	return NULL;
}
static void run(void (*f)(int, int, float), int a, int b, float t)
{
	job = f; job_b = b; job_t = t;
	atomic_store(&job_next, a);
	pthread_barrier_wait(&go);
	share();
	pthread_barrier_wait(&done);
}

static void make_ground(int a, int b, float t)
{
	for (int y = a; y < b; y++) {
		float row[W / CELL + 2], below[W / CELL + 2];

		for (int i = 0; i < W / CELL + 2; i++) {
			row[i] = 4.5f * land(i * CELL * .8f + 800, y * .8f, 3);
			below[i] = 4.5f * land(i * CELL * .8f + 800, (y + 1) * .8f, 3);
		}
		for (int x = 0; x < W; x++) {
			int i = x / CELL;
			float f = (x % CELL) / (float)CELL, dx = (row[i + 1] - row[i]) / CELL, dy = below[i] - row[i];
			float far = clamp(hypotf((x - CX) / W, (y - CY) / H) * 2.2f - .35f);

			ground[y * W + x] = 255 * far * line(row[i] + (row[i + 1] - row[i]) * f, hypotf(dx, dy) + 1e-4f, 1.f);
		}
	}
}

static uint32_t shade[256];
static void put_ground(int a, int b, float t)
{
	for (int y = a; y < b; y++)
		for (int x = 0; x < W; x++)
			page[y * W + x] = shade[ground[y * W + x]];
}

static void make_grid(int a, int b, float t)
{
	for (int j = a; j < b; j++)
		for (int i = 0; i < GW; i++)
			grid[j][i] = 5.2f * land(EX + (i - 1) * CELL, EY + (j - 1) * CELL, t * 1.15f);
}

/* Corners of a triangle standing on its tip */
struct tri { float x[3], y[3]; };
static struct tri triangle(float r, float cy) { float h = r * ROOT3; return (struct tri){ { CX - r, CX + r, CX }, { cy - h * .42f, cy - h * .42f, cy + h * .58f } }; }

/* Pixels a point lies inside the triangle; negative outside */
static float inside(const struct tri *t, float x, float y)
{
	float top = y - t->y[0], side = (t->y[2] - y) * .5f - fabsf(x - CX) * (ROOT3 / 2);

	return top < side ? top : side;
}

static float near(float x, float y, float ax, float ay, float bx, float by)
{
	float dx = bx - ax, dy = by - ay, k = clamp(((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy));

	return hypotf(x - ax - k * dx, y - ay - k * dy);
}

static void emblem(int a, int b, float t)
{
	struct tri in = triangle(R * .86f, CY), out = triangle(R * 1.1f, CY + 8);
	float grown = ease((t - .7f) / .9f) * 660, room = inout((t - .7f) / .3f), l = CX - NAME_HALF - 16, r = CX + NAME_HALF + 16;
	float head = l + (r - l) * ease((t - 1.05f) / .6f), tail = l + (r - l) * ease((t - 1.3f) / .6f);
	float k = ease((t - .1f) / .45f), shut = 1 - inout((t - .75f) / .3f), half = fmaxf(k * (NAME_HALF + 12), 8);
	float chev = 22 * ease((t - 1) / .4f), ex[3], ey[3], len[3], drawn[3], gap[3];

	for (int i = 0; i < 3; i++) {
		int n = (i + 1) % 3;

		ex[i] = out.x[n] - out.x[i]; ey[i] = out.y[n] - out.y[i];
		len[i] = hypotf(ex[i], ey[i]); ex[i] /= len[i]; ey[i] /= len[i];
		drawn[i] = t > .55f + .12f * i ? ease((t - .55f - .12f * i) / .9f) * .97f : 0;
		gap[i] = fmodf(t * .11f + i * .37f, 1.3f) - .15f;
	}
	for (int y = a; y < b; y++) {
		int band = y > CY - 32 && y < CY + 172, words = y > CY - 22 && y < CY + 122;
		int from = CX, to = CX, corner = 0;
		uint32_t *px;
		int gj = (y - EY) / CELL + 1;
		float fy = ((y - EY) % CELL) / (float)CELL, wide = y < out.y[0] - 4 ? 0 : (out.y[2] - y) / ROOT3 + 5;

		for (int i = 0; i < 3; i++)
			corner |= chev > 0 && fabsf(y - out.y[i]) < 24;
		if (corner)
			wide = fmaxf(wide, y < CY ? R * 1.1f + 20 : 20);
		if (band)
			wide = fmaxf(wide, NAME_HALF + 60);
		from = fmaxf(EX, CX - wide); to = fminf(EX + EW, CX + wide + 1);
		px = page + y * W + from;
		for (int x = from; x < to; x++, px++) {
			float v, yel = 0, m = inside(&in, x, y) + .5f, f = 0;
			uint32_t c = shade[ground[y * W + x]] >> 8 & 255;

			v = c;
			if (m > 0) {
				int gi = (x - EX) / CELL + 1;
				float fx = ((x - EX) % CELL) / (float)CELL;
				float h0 = grid[gj][gi], h1 = grid[gj][gi + 1], h2 = grid[gj + 1][gi], h3 = grid[gj + 1][gi + 1];
				float up = h0 + (h1 - h0) * fx, low = h2 + (h3 - h2) * fx;
				float dx = (h1 - h0 + (h3 - h2 - h1 + h0) * fy) / CELL, dy = (low - up) / CELL;

				m = clamp(m) * clamp(grown - fabsf(y - (CY + 60)));
				if (band)
					m *= 1 - room;
				if (m > 0)
					v += (INK - v) * m * .97f * (1 - line(up + (low - up) * fy, sqrtf(dx * dx + dy * dy) + 1e-4f, 1.9f));
			}
			if (!band) {
				float o = inside(&out, x, y);

				if (o < 4 && o > -4)
					for (int i = 0; i < 3; i++) {
						float qx = x - out.x[i], qy = y - out.y[i], d = fabsf(qx * ey[i] - qy * ex[i]), s = (qx * ex[i] + qy * ey[i]) / len[i];

						if (d < 2.5f && s > .03f && s < drawn[i] && !(s > gap[i] && s < gap[i] + .09f) && !(s > gap[i] + .13f && s < gap[i] + .16f))
							f = fmaxf(f, clamp(2.2f - d));
					}
				if (corner)
					for (int i = 0; i < 3; i++) {
						float down = i < 2 ? chev * .8f : -chev * .8f;

						if (fabsf(x - out.x[i]) < 20 && fabsf(y - out.y[i]) < 24) {
							float d = fminf(near(x, y, out.x[i] - chev * .55f, out.y[i] - chev * .1f, out.x[i], out.y[i] + down),
									near(x, y, out.x[i], out.y[i] + down, out.x[i] + chev * .55f, out.y[i] - chev * .1f));

							f = fmaxf(f, clamp(2.2f - d));
						}
					}
				v += (INK - v) * f;
			}
			if (words) {
				if (x < tail && y >= NAME_Y && y < NAME_Y + NAME_H)
					v += (INK - v) * name_a[(y - NAME_Y) * NAME_W + x] / 255;
				if (t > 1.05f && x >= tail && x < head)
					yel = 1;
			}
			if (y >= SUB_Y && y < SUB_Y + SUB_H && sub_a[(y - SUB_Y) * SUB_W + x])
				v += (INK - v) * .85f * inout((t - 1.75f + (x - CX) / W * .6f) / .45f) * sub_a[(y - SUB_Y) * SUB_W + x] / 255;
			if (k > 0 && shut > 0 && fabsf(y - CY - 52) < 3.2f + 6 * (1 - k) && fabsf(x - CX) < half)
				yel = shut;
			if (yel > 0) {
				uint32_t red = v + (255 - v) * yel, green = v + (243 - v) * yel, blue = v * (1 - yel);

				*px = 0xff000000 | red << 16 | green << 8 | blue;
			} else {
				*px = grey(v);
			}
		}
	}
}

/* Shows that it is working, not how far it is */
static void bar(float t)
{
	float seen = inout((t - 1.9f) / .4f), pos = fmodf(t * 13, CELLS + 7);

	for (int i = 0; i < CELLS; i++) {
		float a = pos >= i ? clamp(1 - (pos - i) / 6) : 0, base = INK * .22f + BG * .78f;

		for (int y = BAR_Y; y < BAR_Y + 8; y++)
			for (int x = 0; x < 14; x++) {
				uint32_t *p = page + y * W + (int)CX - CELLS * 11 + i * 22 + x, under = shade[ground[p - page]] >> 8 & 255;
				uint32_t red = under + (base + (255 - base) * a - under) * seen, green = under + (base + (243 - base) * a - under) * seen;
				uint32_t blue = under + (base * (1 - a) - under) * seen;

				*p = 0xff000000 | red << 16 | green << 8 | blue;
			}
	}
}

/* The triangle opens over everything: dark, with a yellow rim */
static void opening(int a, int b, float t)
{
	float e = inout(t / OPEN_S), r = e * e * 3600;
	struct tri in = triangle(fmaxf(r, 2), CY), rim = triangle(r * 1.12f + 8, CY);

	for (int y = a; y < b; y++) {
		float w0 = y < rim.y[0] ? -1 : (rim.y[2] - y) / ROOT3, w1 = y < in.y[0] ? -1 : (in.y[2] - y) / ROOT3;

		for (int x = fmaxf(0, CX - w0); x < W && x <= CX + w0; x++)
			page[y * W + x] = fabsf(x - CX) <= w1 ? 0xff0c0a14 : 0xfffff300;
	}
}

struct part { int x, y, w, h; };
/* Draws the moment t (closing: seconds since the opening began, or less than 0) and tells which part changed */
static struct part draw(float t, float closing)
{
	static float shown = -1;
	float g = .13f * inout((t - .5f) / 1.4f);
	int all = g != shown;

	if (all) {
		for (int i = 0; i < 256; i++)
			shade[i] = grey(BG + (INK - BG) * g * i / 255);
		run(put_ground, 0, H, t);
		shown = g;
	}
	run(make_grid, 0, GH, t);
	run(emblem, EY, EY + EH, t);
	bar(t);
	if (closing >= 0) {
		run(opening, 0, H, closing);
		all = 1;
	}
	return all ? (struct part){ 0, 0, W, H } : (struct part){ EX, EY, EW, EH };
}

static void prepare(void)
{
	static pthread_t th[THREADS];

	ground = malloc(W * H);
	page = malloc(W * H * 4);
	for (int i = 0; i < NAME_W * NAME_H; i++)
		name_a[i] = (i & 1 ? name_px[i / 2] & 15 : name_px[i / 2] >> 4) * 17;
	for (int i = 0; i < SUB_W * SUB_H; i++)
		sub_a[i] = (i & 1 ? sub_px[i / 2] & 15 : sub_px[i / 2] >> 4) * 17;
	pthread_barrier_init(&go, NULL, THREADS);
	pthread_barrier_init(&done, NULL, THREADS);
	for (long i = 1; i < THREADS; i++)
		pthread_create(&th[i], NULL, worker, (void *)i);
	run(make_ground, 0, H, 0);
}

static float now(void)
{
	static struct timespec s;
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	if (!s.tv_sec)
		s = t;
	return t.tv_sec - s.tv_sec + (t.tv_nsec - s.tv_nsec) / 1e9f;
}

static int proc_dir = -1;	/* opened at the start: the path is gone once the full system has taken over */

static int denial_runs(void)
{
	int copy = openat(proc_dir, ".", O_RDONLY | O_DIRECTORY);
	DIR *d = copy < 0 ? NULL : fdopendir(copy);
	struct dirent *e;
	int found = 0;

	while (d && !found && (e = readdir(d))) {
		char p[300], name[32] = "";
		int f;

		if (e->d_name[0] < '1' || e->d_name[0] > '9')
			continue;
		snprintf(p, sizeof(p), "%s/comm", e->d_name);
		if ((f = openat(proc_dir, p, O_RDONLY)) < 0)
			continue;
		if (read(f, name, sizeof(name) - 1) > 0)
			found = !strcmp(name, "deniald\n");
		close(f);
	}
	if (d)
		closedir(d);
	return found;
}

/* Same as hide-boot-text, only earlier: nothing is changed unless the display is exactly as the bootloader leaves it */
static void bootloader_text_off(void)
{
	int f = open("/dev/mem", O_RDWR | O_SYNC);
	volatile uint32_t *m = f < 0 ? MAP_FAILED : mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, f, 0x14008000);

	if (m == MAP_FAILED)
		return;
	if ((m[0x30 / 4] & ~0x100) == 0x20ff)
		m[0x30 / 4] = 0x20ff;
	if (m[0x2c / 4] == 9)
		m[0x2c / 4] = 1;
	munmap((void *)m, 4096);
	close(f);
}

/* The shell of the user (1000) draws the same picture now; seen through process 1, whose root is the full system's */
static int shell_draws(void) { return !faccessat(proc_dir, "1/root/run/user/1000/start-cover", F_OK, 0); }

/* When the animation began, for the shell to carry it on: seconds of the system's clock */
static void tell_start(int dev, float ago)
{
	struct timespec n;
	char b[40];
	int f = openat(dev, "start-animation", O_WRONLY | O_CREAT | O_TRUNC, 0644);

	if (f < 0)
		return;
	clock_gettime(CLOCK_MONOTONIC, &n);
	if (write(f, b, snprintf(b, sizeof(b), "%.3f\n", n.tv_sec + n.tv_nsec / 1e9 - ago)) < 0)
		perror("start-animation");
	close(f);
}

static volatile sig_atomic_t stop;
static void quit(int s) { stop = 1; }

static int measure(void)
{
	static const struct { const char *what; float from, to, closing; } m[] = { { "background comes in", .5f, 1.9f, -1 }, { "running", 2, 6, -1 }, { "opening", 6, 6.6f, 0 } };
	float s = now(), c, worst;

	prepare();
	printf("prepare %.0f ms\n", 1000 * (now() - s));
	for (int i = 0; i < 3; i++) {
		int n = 0;

		s = now(); worst = 0;
		for (float t = m[i].from; t < m[i].to; t += 1 / 55.f, n++) {
			c = now();
			draw(t, m[i].closing < 0 ? -1 : t - m[i].from);
			worst = fmaxf(worst, now() - c);
		}
		printf("%-20s %.1f ms a picture, longest %.1f\n", m[i].what, 1000 * (now() - s) / n, 1000 * worst);
	}
	return 0;
}

int main(int argc, char **argv)
{
	struct fb_var_screeninfo v;
	struct fb_fix_screeninfo x;
	float gone = 0, look = 0, late, seen = 0;
	int fb, tty, mode, dev, wipe = 1;
	uint32_t *screen;

	if (argc == 2)
		return measure();
	if (argc == 4) {
		FILE *f = fopen(argv[1], "wb");
		float fps = atof(argv[2]), end = atof(argv[3]);

		prepare();
		for (int i = 0; i < fps * end; i++) {
			draw(i / fps, i / fps - (end - .7f));
			fwrite(page, W * 4, H, f);
		}
		return fclose(f);
	}

	proc_dir = open("/proc", O_RDONLY | O_DIRECTORY);
	dev = open("/dev", O_RDONLY | O_DIRECTORY);
	for (int i = 0; (fb = open("/dev/fb0", O_RDWR)) < 0; i++) {
		if (i > 100)
			return 1;
		usleep(50000);
	}
	tty = open("/dev/tty0", O_RDWR | O_NOCTTY);
	if (ioctl(fb, FBIOGET_VSCREENINFO, &v) || ioctl(fb, FBIOGET_FSCREENINFO, &x) || v.bits_per_pixel != 32 || v.xres < W || v.yres < H)
		return 1;
	screen = mmap(NULL, x.line_length * v.yres, PROT_READ | PROT_WRITE, MAP_SHARED, fb, 0);
	if (screen == MAP_FAILED)
		return 1;
	signal(SIGTERM, quit);
	prepare();
	bootloader_text_off();
	late = now();			/* the animation begins when everything is ready */
	tell_start(dev, 0);
	while (!stop) {
		float t = now() - late;
		struct part p;

		/* Whenever something switches the screen back to text, take it again and draw all of it */
		if (!ioctl(tty, KDGETMODE, &mode) && mode != KD_GRAPHICS)
			wipe = 1;
		if (wipe)
			ioctl(tty, KDSETMODE, KD_GRAPHICS);
		p = draw(t, gone ? t - (gone - OPEN_S - .1f) : -1);
		if (wipe)
			p = (struct part){ 0, 0, W, H };
		wipe = 0;
		for (int y = p.y; y < p.y + p.h; y++)
			memcpy(screen + y * (x.line_length / 4) + p.x, page + y * W + p.x, p.w * 4);
		for (int y = BAR_Y; p.h < H && y < BAR_Y + 8; y++)
			memcpy(screen + y * (x.line_length / 4) + (int)CX - CELLS * 11, page + y * W + (int)CX - CELLS * 11, CELLS * 22 * 4);
		if (t > look) {
			look = t + (gone ? .05f : .25f);
			if (!gone && denial_runs())
				gone = t + 9;	/* a shell that never says it draws */
			if (gone && !seen && shell_draws())
				seen = t + .3f;		/* its picture is on the screen by then */
		}
		if ((gone && t > gone) || (seen && t > seen) || t > 90)
			break;
		usleep(3000);
	}
	if (stop || !gone)
		ioctl(tty, KDSETMODE, KD_TEXT);
	return 0;
}
