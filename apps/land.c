/* The landscape's picture: contour lines of a sum of hills. Each of the n hills is a row a[i] across times a column b[i] down, with a colour. */
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#define LEVELS 15.f
#define RINGS 1024
static float *f, room;

void land(int w, int h, int n, const float *a, const float *b, const float *colour, float t, float shake, uint8_t *restrict out) {
    float table[RINGS + 2], tall = (float)h / w;
    if (room < (float)w * h) { free(f); f = malloc(sizeof *f * w * h); room = (float)w * h; }
    memset(f, 0, sizeof *f * w * h);
    #pragma omp parallel for num_threads(3)
    for (int y = 0; y < h; y++) for (int i = 0; i < n; i++) {
        float *restrict row = f + (size_t)y * w; const float *restrict one = a + i * w; float k = b[i * h + y];
        if (k > 1e-4f) for (int x = 0; x < w; x++) row[x] += k * one[x];
    }
    if (shake > .004f) {
        float far = hypotf(.5f, tall / 2);
        for (int r = 0; r <= RINGS + 1; r++) { float d = far * r / RINGS; table[r] = shake * sinf(d * 38 - t * 9) * expf(-d * 2.2f); }
        #pragma omp parallel for num_threads(3)
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { float u = (float)x / w - .5f, v = (float)y / w - tall / 2, r = sqrtf(u * u + v * v) / far * RINGS; int k = r; k = k > RINGS ? RINGS : k; f[(size_t)y * w + x] += table[k] + (table[k + 1] - table[k]) * (r - k); }
    }
    #pragma omp parallel for num_threads(3)
    for (int part = 0; part < h; part += 4) { float q[4 * w]; for (int y = part; y < part + 4 && y < h; y++) {
        const float *row = f + (size_t)y * w, *up = y ? row - w : row, *down = y < h - 1 ? row + w : row; uint8_t *restrict o = out + (size_t)y * w * 3; float *restrict red = q, *restrict green = q + w, *restrict blue = q + 2 * w, *restrict sum = q + 3 * w;
        if (!(y & 3)) {                      /* colours are soft: every fourth line is enough */
            for (int x = 0; x < w; x++) red[x] = green[x] = blue[x] = 0, sum[x] = .02f;
            for (int i = 0; i < n; i++) { float k = b[i * h + y], r = colour[i * 3], g = colour[i * 3 + 1], l = colour[i * 3 + 2]; const float *restrict one = a + i * w; if (k > 1e-4f) for (int x = 0; x < w; x++) { float m = k * one[x]; red[x] += m * r; green[x] += m * g; blue[x] += m * l; sum[x] += m; } }
            for (int x = 0; x < w; x++) { float m = 1 / sum[x]; red[x] *= m; green[x] *= m; blue[x] *= m; }
        }
        for (int x = 0; x < w; x++) {
            float gx = row[x < w - 1 ? x + 1 : x] - row[x ? x - 1 : x], gy = down[x] - up[x], steep = sqrtf(gx * gx + gy * gy) * (LEVELS / 2), g = row[x] * LEVELS, near = floorf(g + .5f), d = fabsf(g - near) / (steep > .009f ? steep : .009f);
            float line = 1.35f - d, high = row[x] < 0 ? 0 : row[x] > 1.6f ? 1.6f : row[x]; line = line < 0 ? 0 : line > 1 ? 1 : line;
            int fifth = (int)near % 5; line = line * (fifth ? .5f : 1.f) + high * .1f; if (line > 1) line = 1;
            o[3 * x] = 17 + (red[x] - 17) * line; o[3 * x + 1] = 17 + (green[x] - 17) * line; o[3 * x + 2] = 19 + (blue[x] - 19) * line;
        }
    } }
}
