/* PC test harness: software implementation of the be_* backend (decodes the very same GX texture
 * data that the Wii loads, so the texture encoders get exercised too). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "../source/gfx_be.h"

typedef struct { int w, h, repeat; float *px; } Tex;           /* straight RGBA floats 0..1 */
static Tex T[TX_N];
static float fbuf[SCREEN_H][SCREEN_W][3];

static unsigned char *slurp(const char *name, long *n)
{
    char path[512]; const char *d = getenv("WC_DATA");
    snprintf(path, sizeof path, "%s/%s", d ? d : "data", name);
    FILE *f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "cannot open %s\n", path); exit(2); }
    fseek(f, 0, SEEK_END); *n = ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char *b = malloc(*n); if (fread(b, 1, *n, f) != (size_t)*n) exit(2); fclose(f);
    return b;
}

static void put(Tex *t, int x, int y, float r, float g, float b, float a)
{ float *p = &t->px[(y * t->w + x) * 4]; p[0] = r; p[1] = g; p[2] = b; p[3] = a; }

/* fmt: 'R' = RGBA8, 'I' = IA8, '5' = RGB5A3 */
static void load(int id, const char *file, int w, int h, char fmt, int repeat)
{
    long n; unsigned char *d = slurp(file, &n);
    Tex *t = &T[id]; t->w = w; t->h = h; t->repeat = repeat; t->px = calloc((size_t)w * h * 4, sizeof(float));
    const unsigned char *p = d;
    for (int ty = 0; ty < h; ty += 4) for (int tx = 0; tx < w; tx += 4) {
        if (fmt == 'R') {
            for (int i = 0; i < 16; i++) {
                int x = tx + (i & 3), y = ty + (i >> 2);
                /* AR block then GB block */
                float a = p[i * 2] / 255.f, r = p[i * 2 + 1] / 255.f, g = p[32 + i * 2] / 255.f, b = p[32 + i * 2 + 1] / 255.f;
                put(t, x, y, r, g, b, a);
            }
            p += 64;
        } else if (fmt == 'I') {
            for (int i = 0; i < 16; i++) { float a = p[i * 2] / 255.f, in = p[i * 2 + 1] / 255.f; put(t, tx + (i & 3), ty + (i >> 2), in, in, in, a); }
            p += 32;
        } else {
            for (int i = 0; i < 16; i++) {
                unsigned v = (p[i * 2] << 8) | p[i * 2 + 1]; float r, g, b, a;
                if (v & 0x8000) { r = ((v >> 10) & 31) / 31.f; g = ((v >> 5) & 31) / 31.f; b = (v & 31) / 31.f; a = 1; }
                else { a = ((v >> 12) & 7) / 7.f; r = ((v >> 8) & 15) / 15.f; g = ((v >> 4) & 15) / 15.f; b = (v & 15) / 15.f; }
                put(t, tx + (i & 3), ty + (i >> 2), r, g, b, a);
            }
            p += 32;
        }
    }
    if (p - d != n) { fprintf(stderr, "%s: size mismatch (%ld bytes, decoded %ld)\n", file, n, (long)(p - d)); exit(2); }
    free(d);
}

void be_init(void)
{
    load(TX_FONT_S, "font_s.bin", FONT_S_W, FONT_S_H, 'I', 0);
    load(TX_FONT_L, "font_l.bin", FONT_L_W, FONT_L_H, 'I', 0);
    load(TX_PIECES, "pieces.bin", 384, 128, '5', 0);
    load(TX_UI, "ui.bin", UI_W, UI_H, 'R', 0);
    load(TX_BAR, "bar.bin", BAR_W, BAR_H, 'R', 0);
    load(TX_BARSM, "barsm.bin", BAR_W, BARSM_H, 'R', 0);
    load(TX_BG, "bg.bin", BG_N, BG_N, 'I', 1);
}

static void texel(const Tex *t, int x, int y, float *o)
{
    if (t->repeat) { x = ((x % t->w) + t->w) % t->w; y = ((y % t->h) + t->h) % t->h; }
    else { x = x < 0 ? 0 : x >= t->w ? t->w - 1 : x; y = y < 0 ? 0 : y >= t->h ? t->h - 1 : y; }
    memcpy(o, &t->px[(y * t->w + x) * 4], 16);
}

static void sample(const Tex *t, float u, float v, float *o)
{
    float fx = u * t->w - 0.5f, fy = v * t->h - 0.5f;
    int x0 = (int)floorf(fx), y0 = (int)floorf(fy); float ax = fx - x0, ay = fy - y0, a[4], b[4], c[4], d[4];
    texel(t, x0, y0, a); texel(t, x0 + 1, y0, b); texel(t, x0, y0 + 1, c); texel(t, x0 + 1, y0 + 1, d);
    for (int i = 0; i < 4; i++) o[i] = (a[i] * (1 - ax) + b[i] * ax) * (1 - ay) + (c[i] * (1 - ax) + d[i] * ax) * ay;
}

void be_quad(int tex, const float *px, const float *py, float u0, float v0, float u1, float v1, u32 c0, u32 c1)
{
    const Tex *t = &T[tex];
    float ex = px[1] - px[0], exy = py[1] - py[0], fx = px[3] - px[0], fy = py[3] - py[0];
    float det = ex * fy - exy * fx;
    if (fabsf(det) < 1e-6f) return;
    float minx = px[0], maxx = px[0], miny = py[0], maxy = py[0];
    for (int i = 1; i < 4; i++) { if (px[i] < minx) minx = px[i]; if (px[i] > maxx) maxx = px[i]; if (py[i] < miny) miny = py[i]; if (py[i] > maxy) maxy = py[i]; }
    int X0 = (int)floorf(minx), X1 = (int)ceilf(maxx), Y0 = (int)floorf(miny), Y1 = (int)ceilf(maxy);
    if (X0 < 0) X0 = 0; if (Y0 < 0) Y0 = 0; if (X1 > SCREEN_W) X1 = SCREEN_W; if (Y1 > SCREEN_H) Y1 = SCREEN_H;
    float ca[4] = { (c0 >> 24) / 255.f, ((c0 >> 16) & 255) / 255.f, ((c0 >> 8) & 255) / 255.f, (c0 & 255) / 255.f };
    float cb[4] = { (c1 >> 24) / 255.f, ((c1 >> 16) & 255) / 255.f, ((c1 >> 8) & 255) / 255.f, (c1 & 255) / 255.f };
    for (int y = Y0; y < Y1; y++) for (int x = X0; x < X1; x++) {
        float dx = x + 0.5f - px[0], dy = y + 0.5f - py[0];
        float s = (dx * fy - dy * fx) / det, tt = (ex * dy - exy * dx) / det;
        if (s < 0 || s >= 1 || tt < 0 || tt >= 1) continue;
        float tc[4]; sample(t, u0 + (u1 - u0) * s, v0 + (v1 - v0) * tt, tc);
        float vc[4]; for (int i = 0; i < 4; i++) vc[i] = ca[i] + (cb[i] - ca[i]) * tt;
        float a = tc[3] * vc[3];
        for (int i = 0; i < 3; i++) fbuf[y][x][i] = fbuf[y][x][i] * (1 - a) + tc[i] * vc[i] * a;
    }
}

void host_save_ppm(const char *path)
{
    FILE *f = fopen(path, "wb"); if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
    for (int y = 0; y < SCREEN_H; y++) for (int x = 0; x < SCREEN_W; x++) for (int i = 0; i < 3; i++) {
        float v = fbuf[y][x][i]; unsigned char b = (unsigned char)(v < 0 ? 0 : v > 1 ? 255 : v * 255 + 0.5f); fputc(b, f);
    }
    fclose(f);
}

void be_end(void) { /* frame presented: nothing to do, the next frame redraws everything */ }
