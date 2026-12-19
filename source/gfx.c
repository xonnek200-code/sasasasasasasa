/* Portable 2D layer: sprites, 9-slices, text.  All drawing ends up in be_quad(). */
#include <math.h>
#include <string.h>
#include "gfx_be.h"

#define PIECES_W 384.0f
#define PIECES_H 128.0f

void gfx_init(void) { be_init(); }
void gfx_end(void)  { be_end(); }

static void rectq(int tex, float x, float y, float w, float h, float u0, float v0, float u1, float v1, u32 c0, u32 c1)
{
    float px[4] = { x, x + w, x + w, x }, py[4] = { y, y, y + h, y + h };
    be_quad(tex, px, py, u0, v0, u1, v1, c0, c1);
}

void gfx_rect_v(float x, float y, float w, float h, u32 top, u32 bottom)
{
    const SprDef *s = &SPRS[SPR_PX];                  /* sample the middle of the solid block */
    float u = (s->x + s->w / 2.0f) / UI_W, v = (s->y + s->h / 2.0f) / UI_H;
    rectq(TX_UI, x, y, w, h, u, v, u, v, top, bottom);
}
void gfx_rect(float x, float y, float w, float h, u32 c) { gfx_rect_v(x, y, w, h, c, c); }

void gfx_sprite(int spr, float x, float y, float w, float h, u32 c)
{
    const SprDef *s = &SPRS[spr];
    rectq(TX_UI, x, y, w, h, (float)s->x / UI_W, (float)s->y / UI_H, (float)(s->x + s->w) / UI_W, (float)(s->y + s->h) / UI_H, c, c);
}

void gfx_sprite_rot(int spr, float x, float y, float hx, float hy, float deg, u32 c)
{
    const SprDef *s = &SPRS[spr];
    float r = deg * 3.14159265f / 180.0f, cs = cosf(r), sn = sinf(r);
    float cx[4] = { 0, (float)s->w, (float)s->w, 0 }, cy[4] = { 0, 0, (float)s->h, (float)s->h };
    float px[4], py[4];
    for (int i = 0; i < 4; i++) {
        float dx = cx[i] - hx, dy = cy[i] - hy;
        px[i] = x + dx * cs - dy * sn;
        py[i] = y + dx * sn + dy * cs;
    }
    be_quad(TX_UI, px, py, (float)s->x / UI_W, (float)s->y / UI_H, (float)(s->x + s->w) / UI_W, (float)(s->y + s->h) / UI_H, c, c);
}

void gfx_nine(int spr, float x, float y, float w, float h, u32 c)
{
    const SprDef *s = &SPRS[spr];
    float ml = s->ml, mr = s->mr, mt = s->mt, mb = s->mb;
    if (mt == 0 && mb == 0 && s->h > 0) {              /* horizontal-only slice (pills): keep the caps round */
        float k = h / s->h; ml *= k; mr *= k;
    }
    if (ml + mr > w) { float k = w / (ml + mr); ml *= k; mr *= k; }
    if (mt + mb > h) { float k = h / (mt + mb); mt *= k; mb *= k; }
    float sx[4] = { 0, s->ml, s->w - s->mr, (float)s->w }, sy[4] = { 0, s->mt, s->h - s->mb, (float)s->h };
    float dx[4] = { 0, ml, w - mr, w }, dy[4] = { 0, mt, h - mb, h };
    for (int j = 0; j < 3; j++) for (int i = 0; i < 3; i++) {
        float dw = dx[i + 1] - dx[i], dh = dy[j + 1] - dy[j];
        if (dw <= 0 || dh <= 0 || sx[i + 1] <= sx[i] || sy[j + 1] <= sy[j]) continue;
        rectq(TX_UI, x + dx[i], y + dy[j], dw, dh,
              (s->x + sx[i]) / UI_W, (s->y + sy[j]) / UI_H, (s->x + sx[i + 1]) / UI_W, (s->y + sy[j + 1]) / UI_H, c, c);
    }
}

void gfx_bg(void)
{
    gfx_rect_v(0, 0, SCREEN_W, SCREEN_H, RGBA(0xEF, 0xF0, 0xF1, 0xFF), RGBA(0xDC, 0xDD, 0xDF, 0xFF));
    rectq(TX_BG, 0, 0, SCREEN_W, SCREEN_H, 0, 0, SCREEN_W / (float)BG_N, SCREEN_H / (float)BG_N, RGBA(255, 255, 255, 255), RGBA(255, 255, 255, 255));
}

void gfx_bar(int small, float y)
{
    rectq(small ? TX_BARSM : TX_BAR, 0, y, BAR_W, small ? BARSM_H : BAR_H, 0, 0, 1, 1, RGBA(255, 255, 255, 255), RGBA(255, 255, 255, 255));
}

/* ------------------------------------------------------------------ text */
float gfx_text_w(const char *s, float scale)
{
    float w = 0;
    for (; *s; s++) { int c = (unsigned char)*s; if (c < 32 || c > 126) c = '?'; w += FONT_ADV[c - 32]; }
    return w * scale;
}

void gfx_text(float x, float y, float scale, u32 c, const char *s)
{
    int big = scale > 1.25f;
    int tex = big ? TX_FONT_L : TX_FONT_S;
    float W = big ? FONT_L_W : FONT_S_W, H = big ? FONT_L_H : FONT_S_H;
    float cw = big ? FONT_L_CW : FONT_S_CW, ch = big ? FONT_L_CH : FONT_S_CH;
    float unit = big ? FONT_L_UNIT : FONT_S_UNIT, padx = big ? FONT_L_PADX : FONT_S_PADX, top = big ? FONT_L_TOP : FONT_S_TOP;
    float dw = cw / unit * scale, dh = ch / unit * scale;
    float ox = padx / unit * scale, oy = top / unit * scale;
    for (; *s; s++) {
        int k = (unsigned char)*s;
        if (k < 32 || k > 126) k = '?';
        int i = k - 32;
        if (k != ' ') {
            int col = i % 16, row = i / 16;
            rectq(tex, x - ox, y - oy, dw, dh, col * cw / W, row * ch / H, (col + 1) * cw / W, (row + 1) * ch / H, c, c);
        }
        x += FONT_ADV[i] * scale;
    }
}

void gfx_text_c(float cx, float y, float scale, u32 c, const char *s) { gfx_text(cx - gfx_text_w(s, scale) / 2, y, scale, c, s); }

void gfx_piece(int piece, float x, float y, float size, u32 c)
{
    int col = (piece & 7) - 1, row = piece >> 3;
    rectq(TX_PIECES, x, y, size, size, col * 64 / PIECES_W, row * 64 / PIECES_H, (col + 1) * 64 / PIECES_W, (row + 1) * 64 / PIECES_H, c, c);
}
