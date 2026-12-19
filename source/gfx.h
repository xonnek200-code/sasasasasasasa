#ifndef GFX_H
#define GFX_H
#include <gccore.h>
#include "ui_atlas.h"

#define SCREEN_W 640
#define SCREEN_H 480
#define RGBA(r, g, b, a) ((((u32)(r)) << 24) | (((u32)(g)) << 16) | (((u32)(b)) << 8) | (u32)(a))

void  gfx_init(void);
void  gfx_end(void);                                   /* copy to XFB + vsync */

/* flat / gradient rectangles */
void  gfx_rect(float x, float y, float w, float h, u32 rgba);
void  gfx_rect_v(float x, float y, float w, float h, u32 top, u32 bottom);

/* sprites from data/ui.bin (SPR_* ids in ui_atlas.h); `rgba` tints (white = unchanged) */
void  gfx_sprite(int spr, float x, float y, float w, float h, u32 rgba);
void  gfx_nine(int spr, float x, float y, float w, float h, u32 rgba);   /* 9-slice, 1:1 corners */
/* draw rotated by `deg` around the hotspot (hx,hy) given in sprite pixels; (x,y) is where the hotspot lands */
void  gfx_sprite_rot(int spr, float x, float y, float hx, float hy, float deg, u32 rgba);

void  gfx_bg(void);                                    /* brushed-metal background */
void  gfx_bar(int small, float y);                     /* Wii Menu bottom bar (136 px) or the flat one (64 px) */

/* text: y is the top of the capital letters; scale 1.0 = 18 px Fira Sans */
void  gfx_text(float x, float y, float scale, u32 rgba, const char *s);
float gfx_text_w(const char *s, float scale);
void  gfx_text_c(float cx, float y, float scale, u32 rgba, const char *s);   /* horizontally centred */
#define GFX_CAP(scale) (FONT_CAP * (scale))

void  gfx_piece(int piece, float x, float y, float size, u32 rgba);  /* piece: engine code (1-6 white, 9-14 black) */
#endif
