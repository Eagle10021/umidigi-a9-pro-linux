/* Compares fingerprint pictures of 64x64 dots by laying the ridges over each other. The sensor sees too little of a finger for the
 * usual comparison of line endings. One picture is turned and shifted over the other; the score is the correlation of the ridges
 * where both pictures show skin: 1 = the same, around 0.2-0.5 = different fingers.
 *   ready()   picture minus empty sensor -> evened out ridges and a mask of the skin
 *   turned()  a stored picture in all angles, done once
 *   compare() best score of a new picture against a stored one
 * Built as a library: gcc -O3 -ffast-math -shared -fPIC -o match.so match.c -lm */
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum { N = 64, H = 32, ANGLES = 21, STEP = 4, REACH = 20, KEEP = 10 };
struct turned { int8_t v[ANGLES][H][H], m[ANGLES][H][H]; float full[N][N], mask[N][N]; };

static void blur(const float *in, float *out, float s)
{
	float k[64], t[N][N], sum = 0;
	int r = (int)(3 * s);

	for (int i = -r; i <= r; i++)
		sum += k[i + r] = expf(-i * i / (2 * s * s));
	for (int y = 0; y < N; y++)
		for (int x = 0; x < N; x++) {
			float a = 0;
			for (int i = -r; i <= r; i++) {
				int p = x + i;
				a += k[i + r] * in[y * N + (p < 0 ? 0 : p > N - 1 ? N - 1 : p)];
			}
			t[y][x] = a / sum;
		}
	for (int y = 0; y < N; y++)
		for (int x = 0; x < N; x++) {
			float a = 0;
			for (int i = -r; i <= r; i++) {
				int p = y + i;
				a += k[i + r] * t[p < 0 ? 0 : p > N - 1 ? N - 1 : p][x];
			}
			out[y * N + x] = a / sum;
		}
}

/* Returns the share of the sensor that skin covers */
float ready(const uint8_t *picture, const uint8_t *empty, float *v, float *m)
{
	float d[N * N], wide[N * N], fine[N * N], spread[N * N], covered = 0;

	for (int i = 0; i < N * N; i++)
		d[i] = (float)picture[i] - empty[i];
	blur(d, m, 3);
	blur(d, fine, .7f);
	blur(d, wide, 4);
	for (int i = 0; i < N * N; i++) {
		int y = i / N, x = i % N;
		m[i] = m[i] > 35 && y > 2 && y < N - 3 && x > 2 && x < N - 3;
		covered += m[i];
		v[i] = fine[i] - wide[i];
		d[i] = v[i] * v[i];
	}
	blur(d, spread, 5);
	for (int i = 0; i < N * N; i++) {
		float a = v[i] / (sqrtf(spread[i]) + 2);
		v[i] = (a > 1.5f ? 1.5f : a < -1.5f ? -1.5f : a) * m[i];
	}
	return covered / (N * N);
}

static void turn(const float *in, float degrees, float dx, float dy, float *out)
{
	float t = degrees * (float)M_PI / 180, c = cosf(t), s = sinf(t), h = (N - 1) / 2.f;

	for (int y = 0; y < N; y++)
		for (int x = 0; x < N; x++) {
			float X = x - h - dx, Y = y - h - dy, sx = c * X + s * Y + h, sy = -s * X + c * Y + h;
			int a = (int)floorf(sx), b = (int)floorf(sy);
			if (a < 0 || b < 0 || a >= N - 1 || b >= N - 1) {
				out[y * N + x] = 0;
				continue;
			}
			const float *p = in + b * N + a;
			sx -= a;
			sy -= b;
			out[y * N + x] = (p[0] * (1 - sx) + p[1] * sx) * (1 - sy) + (p[N] * (1 - sx) + p[N + 1] * sx) * sy;
		}
}

static void half(const float *v, const float *m, int8_t ov[H][H], int8_t om[H][H])
{
	for (int y = 0; y < H; y++)
		for (int x = 0; x < H; x++) {
			int i = 2 * y * N + 2 * x;
			int on = m[i] + m[i + 1] + m[i + N] + m[i + N + 1] > 3.6f;
			om[y][x] = on;
			ov[y][x] = on ? (int8_t)lrintf((v[i] + v[i + 1] + v[i + N] + v[i + N + 1]) * 10) : 0;
		}
}

int turned_size(void) { return sizeof(struct turned); }
void turned(const float *v, const float *m, struct turned *t)
{
	float a[N * N], b[N * N];

	memcpy(t->full, v, sizeof t->full);
	memcpy(t->mask, m, sizeof t->mask);
	for (int i = 0; i < ANGLES; i++) {
		turn(v, (i - ANGLES / 2) * STEP, 0, 0, a);
		turn(m, (i - ANGLES / 2) * STEP, 0, 0, b);
		half(a, b, t->v[i], t->m[i]);
	}
}

static float fine(const struct turned *t, const float *v, const float *m, float angle, float dx, float dy, float least, float *over)
{
	float a[N * N], b[N * N], ab = 0, aa = 0, bb = 0, n = 0;

	turn(&t->full[0][0], angle, dx, dy, a);
	turn(&t->mask[0][0], angle, dx, dy, b);
	for (int i = 0; i < N * N; i++) {
		float on = b[i] > .9f ? m[i] : 0;
		ab += on * a[i] * v[i];
		aa += on * a[i] * a[i];
		bb += on * v[i] * v[i];
		n += on;
	}
	*over = n / (N * N);
	return *over < least ? -1 : ab / sqrtf(aa * bb + 1e-6f);
}

/* Sums over any rectangle in four steps, so that only the ridges themselves have to be multiplied for every shift */
static void add_up(const int8_t v[H][H], const int8_t m[H][H], int e[H + 1][H + 1], int n[H + 1][H + 1])
{
	memset(e, 0, sizeof(int) * (H + 1) * (H + 1));
	memset(n, 0, sizeof(int) * (H + 1) * (H + 1));
	for (int y = 0; y < H; y++)
		for (int x = 0; x < H; x++) {
			e[y + 1][x + 1] = v[y][x] * v[y][x] + e[y][x + 1] + e[y + 1][x] - e[y][x];
			n[y + 1][x + 1] = m[y][x] + n[y][x + 1] + n[y + 1][x] - n[y][x];
		}
}

static int in(int s[H + 1][H + 1], int x, int y, int w, int h) { return s[y + h][x + w] - s[y][x + w] - s[y + h][x] + s[y][x]; }

/* found: angle, shift right, shift down, share of the sensor compared */
float compare(const struct turned *t, const float *v, const float *m, float least, float *found)
{
	int8_t hv[H][H], hm[H][H];
	struct { float s; int a, x, y; } top[KEEP];
	float best = -1, over;
	int ep[H + 1][H + 1], np[H + 1][H + 1], eq[H + 1][H + 1], nq[H + 1][H + 1];

	half(v, m, hv, hm);
	for (int i = 0; i < KEEP; i++)
		top[i].s = -1;
	add_up(hv, hm, eq, nq);
	for (int a = 0; a < ANGLES; a++) {
		add_up(t->v[a], t->m[a], ep, np);
		for (int dy = -REACH; dy <= REACH; dy++)
			for (int dx = -REACH; dx <= REACH; dx++) {
				int y0 = dy > 0 ? dy : 0, h = H - abs(dy), x0 = dx > 0 ? dx : 0, w = H - abs(dx), ab = 0;
				if (h * w < least * H * H)
					continue;
				int n = in(np, x0 - dx, y0 - dy, w, h), o = in(nq, x0, y0, w, h);
				if ((n < o ? n : o) < least * H * H * .9f)
					continue;
				int aa = in(ep, x0 - dx, y0 - dy, w, h), bb = in(eq, x0, y0, w, h);
				for (int y = y0; y < y0 + h; y++) {
					const int8_t *p = &t->v[a][y - dy][x0 - dx], *q = &hv[y][x0];
					int row = 0;
					for (int x = 0; x < w; x++)
						row += (int16_t)(p[x] * q[x]);
					ab += row;
				}
				float s = ab / sqrtf((float)aa * bb + 1);
				int low = 0, near = -1;
				for (int i = 0; i < KEEP; i++) {
					if (top[i].s >= 0 && abs(top[i].a - a) < 2 && abs(top[i].x - dx) < 2 && abs(top[i].y - dy) < 2)
						near = i;
					if (top[i].s < top[low].s)
						low = i;
				}
				if (near >= 0)
					low = near;
				if (s > top[low].s) {
					top[low].s = s;
					top[low].a = a;
					top[low].x = dx;
					top[low].y = dy;
				}
			}
	}
	for (int i = 0; i < KEEP; i++) {
		if (top[i].s < 0)
			continue;
		float p[3] = { (top[i].a - ANGLES / 2) * STEP, top[i].x * 2, top[i].y * 2 }, size[3] = { 2, 1, 1 };
		float s = fine(t, v, m, p[0], p[1], p[2], least, &over);
		if (s < best - .25f)
			continue;
		for (int round = 0; round < 3; round++) {
			for (int k = 0; k < 6; k++) {
				float o[3] = { p[0], p[1], p[2] };
				o[k / 2] += k & 1 ? size[k / 2] : -size[k / 2];
				float z = fine(t, v, m, o[0], o[1], o[2], least, &over);
				if (z > s) {
					s = z;
					memcpy(p, o, sizeof p);
					k = -1;
				}
			}
			for (int k = 0; k < 3; k++)
				size[k] /= 2;
		}
		if (s > best) {
			best = s;
			if (found) {
				fine(t, v, m, p[0], p[1], p[2], least, &over);
				memcpy(found, p, sizeof p);
				found[3] = over;
			}
		}
	}
	return best;
}
