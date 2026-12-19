/* GX backend (Wii).  Everything is a textured, vertex-coloured quad in 640x480 pixel space. */
#include "gfx_be.h"
#include <malloc.h>
#include <string.h>
#include "font_s_bin.h"
#include "font_l_bin.h"
#include "pieces_bin.h"
#include "ui_bin.h"
#include "bar_bin.h"
#include "barsm_bin.h"
#include "bg_bin.h"

#define DEFAULT_FIFO_SIZE (256 * 1024)

static GXRModeObj *rmode;
static void *xfb[2];
static int fb;
static GXTexObj tex[TX_N];
static int cur_tex = -1;

static void *upload(const u8 *src, u32 size)
{
    u32 n = (size + 31) & ~31u;
    void *p = memalign(32, n);
    memcpy(p, src, size);
    DCFlushRange(p, n);
    return p;
}

static void make_tex(int id, const u8 *data, u32 size, int w, int h, u8 fmt, u8 wrap)
{
    GX_InitTexObj(&tex[id], upload(data, size), w, h, fmt, wrap, wrap, GX_FALSE);
    GX_InitTexObjFilterMode(&tex[id], GX_LINEAR, GX_LINEAR);
}

void be_init(void)
{
    VIDEO_Init();
    rmode = VIDEO_GetPreferredMode(NULL);
    xfb[0] = MEM_K0_TO_K1(SYS_AllocateFramebuffer(rmode));
    xfb[1] = MEM_K0_TO_K1(SYS_AllocateFramebuffer(rmode));
    VIDEO_Configure(rmode);
    VIDEO_SetNextFramebuffer(xfb[0]);
    VIDEO_SetBlack(FALSE);
    VIDEO_Flush();
    VIDEO_WaitVSync();
    if (rmode->viTVMode & VI_NON_INTERLACE) VIDEO_WaitVSync();

    void *fifo = memalign(32, DEFAULT_FIFO_SIZE);
    memset(fifo, 0, DEFAULT_FIFO_SIZE);
    GX_Init(fifo, DEFAULT_FIFO_SIZE);

    GXColor bg = { 0xE4, 0xE5, 0xE6, 0xFF };
    GX_SetCopyClear(bg, GX_MAX_Z24);
    GX_SetViewport(0, 0, rmode->fbWidth, rmode->efbHeight, 0, 1);
    f32 yscale = GX_GetYScaleFactor(rmode->efbHeight, rmode->xfbHeight);
    u32 xfbHeight = GX_SetDispCopyYScale(yscale);
    GX_SetScissor(0, 0, rmode->fbWidth, rmode->efbHeight);
    GX_SetDispCopySrc(0, 0, rmode->fbWidth, rmode->efbHeight);
    GX_SetDispCopyDst(rmode->fbWidth, xfbHeight);
    GX_SetCopyFilter(rmode->aa, rmode->sample_pattern, GX_TRUE, rmode->vfilter);
    GX_SetFieldMode(rmode->field_rendering, ((rmode->viHeight == 2 * rmode->xfbHeight) ? GX_ENABLE : GX_DISABLE));
    GX_SetPixelFmt(GX_PF_RGB8_Z24, GX_ZC_LINEAR);
    GX_SetCullMode(GX_CULL_NONE);
    GX_SetDispCopyGamma(GX_GM_1_0);
    GX_SetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
    GX_SetColorUpdate(GX_TRUE);
    GX_SetAlphaUpdate(GX_FALSE);

    /* 2D orthographic projection in 640x480 pixel space */
    Mtx44 proj;
    guOrtho(proj, 0, SCREEN_H, 0, SCREEN_W, 0, 10);
    GX_LoadProjectionMtx(proj, GX_ORTHOGRAPHIC);
    Mtx mv;
    guMtxIdentity(mv);
    GX_LoadPosMtxImm(mv, GX_PNMTX0);

    GX_ClearVtxDesc();
    GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
    GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XY, GX_F32, 0);
    GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
    GX_SetNumChans(1);
    GX_SetNumTexGens(1);
    GX_SetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
    GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
    GX_SetTevOp(GX_TEVSTAGE0, GX_MODULATE);
    GX_SetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);

    make_tex(TX_FONT_S, font_s_bin, font_s_bin_size, FONT_S_W, FONT_S_H, GX_TF_IA8, GX_CLAMP);
    make_tex(TX_FONT_L, font_l_bin, font_l_bin_size, FONT_L_W, FONT_L_H, GX_TF_IA8, GX_CLAMP);
    make_tex(TX_PIECES, pieces_bin, pieces_bin_size, 384, 128, GX_TF_RGB5A3, GX_CLAMP);
    make_tex(TX_UI,     ui_bin,     ui_bin_size,     UI_W, UI_H, GX_TF_RGBA8, GX_CLAMP);
    make_tex(TX_BAR,    bar_bin,    bar_bin_size,    BAR_W, BAR_H, GX_TF_RGBA8, GX_CLAMP);
    make_tex(TX_BARSM,  barsm_bin,  barsm_bin_size,  BAR_W, BARSM_H, GX_TF_RGBA8, GX_CLAMP);
    make_tex(TX_BG,     bg_bin,     bg_bin_size,     BG_N, BG_N, GX_TF_IA8, GX_REPEAT);
    GX_InvalidateTexAll();
    cur_tex = -1;
}

void be_end(void)
{
    GX_SetColorUpdate(GX_TRUE);
    GX_CopyDisp(xfb[fb], GX_TRUE);
    GX_DrawDone();
    VIDEO_SetNextFramebuffer(xfb[fb]);
    VIDEO_Flush();
    VIDEO_WaitVSync();
    fb ^= 1;
}

void be_quad(int t, const float *px, const float *py, float u0, float v0, float u1, float v1, u32 c0, u32 c1)
{
    if (cur_tex != t) { GX_LoadTexObj(&tex[t], GX_TEXMAP0); cur_tex = t; }
    GX_Begin(GX_QUADS, GX_VTXFMT0, 4);
    GX_Position2f32(px[0], py[0]); GX_Color1u32(c0); GX_TexCoord2f32(u0, v0);
    GX_Position2f32(px[1], py[1]); GX_Color1u32(c0); GX_TexCoord2f32(u1, v0);
    GX_Position2f32(px[2], py[2]); GX_Color1u32(c1); GX_TexCoord2f32(u1, v1);
    GX_Position2f32(px[3], py[3]); GX_Color1u32(c1); GX_TexCoord2f32(u0, v1);
    GX_End();
}
