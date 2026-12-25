/* Turns the sensor's 64x64 dots into a large picture for the Ridges app.
 * Built as a library: gcc -O3 -ffast-math -shared -fPIC -o draw.so draw.c -lm */
#include <math.h>
#include <stdint.h>
#include <string.h>

enum { N = 64, EDGE = 3 };	/* the outermost dots see the frame, not the finger */
enum { GLOW, RELIEF, INK };
static float held[N * N];

static float at(const float *v, int x, int y) { return v[(y < 0 ? 0 : y > N - 1 ? N - 1 : y) * N + (x < 0 ? 0 : x > N - 1 ? N - 1 : x)]; }
static void weights(float f, float *w)
{
	w[0] = f * (-.5f + f * (1 - .5f * f));
	w[1] = 1 + f * f * (-2.5f + 1.5f * f);
	w[2] = f * (.5f + f * (2 - 1.5f * f));
	w[3] = f * f * (-.5f + .5f * f);
}
static float clip(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

/* The dots, contrast evened out: how much of the sensor is touched. fingers: only skin counts and light spots are ridges;
 * otherwise anything that differs from the empty sensor is stretched to the full range. */
float draw_take(const uint8_t *dots, const uint8_t *empty, int empty_base, int base, int fingers, int fresh)
{
	float d[N * N], v[N * N], touched = 0;
	int count[512] = { 0 };

	for (int i = 0; i < N * N; i++) {
		/* A higher base makes everything darker, about nine steps each: the two pictures are brought together first */
		d[i] = (float)dots[i] - empty[i] + (fingers ? 0 : (base - empty_base) * 6.6f);
		touched += d[i] > 25;
	}
	touched /= N * N;
	for (int y = 0; y < N; y++)
		for (int x = 0; x < N; x++) {
			float a = 0, w = 0;
			if (fingers) {	/* against the surroundings, so that light and heavy pressure look alike */
				for (int j = -7; j <= 7; j++)
					for (int i = -7; i <= 7; i++) {
						int X = x + i, Y = y + j;
						if (X < 0 || Y < 0 || X >= N || Y >= N)
							continue;
						float k = 49 - .8f * (i * i + j * j);
						if (k > 0) {
							a += k * d[Y * N + X];
							w += k;
						}
					}
				a /= w;
				v[y * N + x] = clip(.5f + (d[y * N + x] - a) / 52) * clip((a - 12) / 30);
			}
		}
	if (!fingers) {
		int low = 0, high = 511, n = 0;
		for (int i = 0; i < N * N; i++)
			count[(int)(clip((d[i] + 256) / 512) * 511)]++;
		while (n < N * N / 100)
			n += count[low++];
		for (n = 0; n < N * N / 100;)
			n += count[high--];
		float span = high - low < 14 ? 14 : high - low;	/* an empty sensor stays calm instead of showing its noise */
		for (int i = 0; i < N * N; i++)
			v[i] = clip((d[i] + 256 - low) / span);
	}
	for (int i = 0; i < N * N; i++)
		held[i] = fresh ? v[i] : held[i] * .45f + v[i] * .55f;
	return touched;
}

/* size x size, blue green red alpha. low, mid, high: the colours as 0xrrggbb */
void draw_put(uint32_t *out, int size, int look, uint32_t low, uint32_t mid, uint32_t high)
{
	float c[3][3], big[2][1024];

	for (int i = 0; i < 3; i++) {
		c[0][i] = low >> (8 * i) & 255;
		c[1][i] = mid >> (8 * i) & 255;
		c[2][i] = high >> (8 * i) & 255;
	}
	memset(big, 0, sizeof big);
	for (int y = 0; y < size; y++) {
		float *now = big[y & 1], *before = big[~y & 1], sy = EDGE - .5f + (size - y - .5f) * (N - 2 * EDGE) / size, wy[4];	/* the sensor's first row is at the bottom */
		int b = (int)floorf(sy);

		weights(sy - b, wy);
		for (int x = 0; x < size; x++) {
			/* From left to right the sensor's own order already looks right from the front, checked by moving a finger */
			float sx = EDGE - .5f + (x + .5f) * (N - 2 * EDGE) / size, wx[4], v = 0;
			int a = (int)floorf(sx);
			weights(sx - a, wx);
			for (int j = 0; j < 4; j++)
				for (int i = 0; i < 4; i++)
					v += wy[j] * wx[i] * at(held, a - 1 + i, b - 1 + j);
			now[x] = v = clip(v);
			float light = 0;
			if (look == RELIEF) {
				float dx = x ? v - now[x - 1] : 0, dy = y ? v - before[x] : 0, slope = (-dx - dy) * size / 44;
				light = slope;
				v = .22f + .5f * v + slope * .55f;
			} else if (look == INK)
				v = clip((v - .42f) * 7);
			v = clip(v);
			float shine = look == RELIEF && light > .45f ? (light - .45f) * 90 : 0;
			uint32_t p = 0xff000000;
			for (int i = 0; i < 3; i++) {
				float t = v < .55f ? c[0][i] + (c[1][i] - c[0][i]) * v / .55f : c[1][i] + (c[2][i] - c[1][i]) * (v - .55f) / .45f;
				t += shine;
				p |= (uint32_t)(t > 255 ? 255 : t) << (8 * i);
			}
			out[y * size + x] = p;
		}
	}
}
