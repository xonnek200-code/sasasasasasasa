#ifndef GFX_BE_H
#define GFX_BE_H
/* Low-level backend used by gfx.c.  Wii: gfx_gx.c (GX).  PC test harness: host/gfx_host.c (software). */
#include "gfx.h"

enum { TX_FONT_S, TX_FONT_L, TX_PIECES, TX_UI, TX_BAR, TX_BARSM, TX_BG, TX_N };

void be_init(void);
void be_end(void);          /* present the frame */
/* One textured parallelogram, corners TL,TR,BR,BL. c0 colours the top edge, c1 the bottom edge.
 * u/v are normalised.  TX_BG repeats, everything else clamps. */
void be_quad(int tex, const float *px, const float *py, float u0, float v0, float u1, float v1, u32 c0, u32 c1);
#endif
