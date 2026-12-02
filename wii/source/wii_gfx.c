// The drawing layer on the Wii's GX (Flipper/Hollywood fixed-function GPU).
#include <gccore.h>
#include <malloc.h>
#include <string.h>
#include <ogc/conf.h>
#include "gr.h"

#define FIFO_SIZE (256 * 1024)
#define VTX_BYTES 24  // f32 xyz + rgba8 + f32 st

static void *xfb[2];
static int fb;
static GXRModeObj *rmode;
static float aspect = 4.0f / 3.0f;
static float proj_near = 0.5f, proj_far = 3000;
static GXTexObj texobj[TEX_COUNT];
static int tex_ok[TEX_COUNT];
static u32 clear_col;

struct GfxList { void *buf; u32 size; };
static void *list_buf;
static u32 list_cap;

void gfx_init(void) {
  VIDEO_Init();
  rmode = VIDEO_GetPreferredMode(NULL);
  if (CONF_GetAspectRatio() == CONF_ASPECT_16_9) aspect = 16.0f / 9.0f;
  xfb[0] = MEM_K0_TO_K1(SYS_AllocateFramebuffer(rmode));
  xfb[1] = MEM_K0_TO_K1(SYS_AllocateFramebuffer(rmode));
  VIDEO_Configure(rmode);
  VIDEO_SetNextFramebuffer(xfb[0]);
  VIDEO_ClearFrameBuffer(rmode, xfb[0], COLOR_BLACK);
  VIDEO_ClearFrameBuffer(rmode, xfb[1], COLOR_BLACK);
  VIDEO_SetBlack(FALSE);
  VIDEO_Flush();
  VIDEO_WaitVSync();
  if (rmode->viTVMode & VI_NON_INTERLACE) VIDEO_WaitVSync();

  void *fifo = memalign(32, FIFO_SIZE);
  memset(fifo, 0, FIFO_SIZE);
  GX_Init(fifo, FIFO_SIZE);
  GXColor bg = {0, 0, 0, 255};
  GX_SetCopyClear(bg, GX_MAX_Z24);
  f32 yscale = GX_GetYScaleFactor(rmode->efbHeight, rmode->xfbHeight);
  u32 xfbHeight = GX_SetDispCopyYScale(yscale);
  GX_SetViewport(0, 0, rmode->fbWidth, rmode->efbHeight, 0, 1);
  GX_SetScissor(0, 0, rmode->fbWidth, rmode->efbHeight);
  GX_SetDispCopySrc(0, 0, rmode->fbWidth, rmode->efbHeight);
  GX_SetDispCopyDst(rmode->fbWidth, xfbHeight);
  GX_SetCopyFilter(rmode->aa, rmode->sample_pattern, GX_TRUE, rmode->vfilter);
  GX_SetFieldMode(rmode->field_rendering, ((rmode->viHeight == 2 * rmode->xfbHeight) ? GX_ENABLE : GX_DISABLE));
  GX_SetPixelFmt(rmode->aa ? GX_PF_RGB565_Z16 : GX_PF_RGB8_Z24, GX_ZC_LINEAR);
  GX_SetCullMode(GX_CULL_NONE);
  GX_CopyDisp(xfb[0], GX_TRUE);
  GX_SetDispCopyGamma(GX_GM_1_0);

  // one vertex format for everything
  GX_ClearVtxDesc();
  GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
  GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT);
  GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);
  GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
  GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
  GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
  // lighting is baked into the vertex colours: the colour channel just passes them through
  GX_SetNumChans(1);
  GX_SetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHTNULL, GX_DF_NONE, GX_AF_NONE);
  GX_SetNumTexGens(1);
  GX_SetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
  GX_SetNumTevStages(1);
  GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
  GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
  GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
  GX_SetBlendMode(GX_BM_NONE, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
  GX_SetAlphaUpdate(GX_TRUE);
  GX_SetColorUpdate(GX_TRUE);
  GX_SetLineWidth(9, GX_TO_ZERO);
  GX_InvVtxCache();
  GX_InvalidateTexAll();
}

void gfx_frame_begin(u32 clear) {
  clear_col = clear;
  GX_SetViewport(0, 0, rmode->fbWidth, rmode->efbHeight, 0, 1);
  GX_InvVtxCache();
}

void gfx_frame_end(void) {
  GXColor c = {(u8)(clear_col >> 24), (u8)(clear_col >> 16), (u8)(clear_col >> 8), 255};
  GX_SetCopyClear(c, GX_MAX_Z24);
  GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
  GX_SetColorUpdate(GX_TRUE);
  GX_CopyDisp(xfb[fb], GX_TRUE);
  GX_DrawDone();
  VIDEO_SetNextFramebuffer(xfb[fb]);
  VIDEO_Flush();
  VIDEO_WaitVSync();
  fb ^= 1;
}

float gfx_aspect(void) { return aspect; }

void gfx_perspective(float fovy, float asp, float zn, float zf) {
  Mtx44 p;
  guPerspective(p, fovy, asp, zn, zf);
  GX_LoadProjectionMtx(p, GX_PERSPECTIVE);
  proj_near = zn;
  proj_far = zf;
}

void gfx_ortho(float w, float h) {
  Mtx44 p;
  guOrtho(p, 0, h, 0, w, 0, 1000);
  GX_LoadProjectionMtx(p, GX_ORTHOGRAPHIC);
  Mtx m;
  guMtxIdentity(m);
  guMtxTransApply(m, m, 0, 0, -10);
  GX_LoadPosMtxImm(m, GX_PNMTX0);
}

void gfx_modelview(const Mtx34 *m) { GX_LoadPosMtxImm((MtxP)m->m, GX_PNMTX0); }

void gfx_fog(int on, float start, float end, u32 color) {
  GXColor c = {(u8)(color >> 24), (u8)(color >> 16), (u8)(color >> 8), 255};
  GX_SetFog(on ? GX_FOG_LIN : GX_FOG_NONE, start, end, proj_near, proj_far, c);
}

void gfx_texture(int tex) {
  if (tex == TEX_NONE || !tex_ok[tex]) {
    GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
  } else {
    GX_LoadTexObj(&texobj[tex], GX_TEXMAP0);
    GX_SetTevOp(GX_TEVSTAGE0, GX_MODULATE);
  }
}

void gfx_depth(int test, int write) { GX_SetZMode(test ? GX_TRUE : GX_FALSE, GX_LEQUAL, write ? GX_TRUE : GX_FALSE); }

void gfx_blend(int on) {
  if (on) GX_SetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
  else GX_SetBlendMode(GX_BM_NONE, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
}

void gfx_cull(int on) { (void)on; GX_SetCullMode(GX_CULL_NONE); }

void gfx_begin(int prim, int count) {
  static const u8 P[] = {GX_TRIANGLES, GX_QUADS, GX_TRIANGLESTRIP, GX_LINES};
  GX_Begin(P[prim], GX_VTXFMT0, (u16)count);
}

void gfx_vtx(float x, float y, float z, u32 rgba, float s, float t) {
  GX_Position3f32(x, y, z);
  GX_Color1u32(rgba);
  GX_TexCoord2f32(s, t);
}

void gfx_end(void) { GX_End(); }

// display lists: room for every vertex plus the begin commands, rounded to 32 bytes
void gfx_list_begin(int max_vertices) {
  list_cap = ((u32)max_vertices * VTX_BYTES + 512 + 31) & ~31u;
  list_buf = memalign(32, list_cap);
  DCInvalidateRange(list_buf, list_cap);
  GX_BeginDispList(list_buf, list_cap);
}

GfxList *gfx_list_end(void) {
  u32 n = GX_EndDispList();
  if (!n) { free(list_buf); return NULL; }
  GfxList *l = malloc(sizeof *l);
  l->buf = list_buf;
  l->size = n;
  return l;
}

void gfx_list_draw(const GfxList *l) { if (l) GX_CallDispList(l->buf, l->size); }
void gfx_list_free(GfxList *l) { if (l) { free(l->buf); free(l); } }
int gfx_list_bytes(const GfxList *l) { return l ? (int)l->size : 0; }

// 8-bit intensity texture with its mip chain, swizzled into GX's 8x4 tiles
void gfx_make_texture(int id, int w, int h, const u8 *texels) {
  int levels = 0, total = 0;
  for (int lw = w, lh = h; lw >= 8 && lh >= 4; lw /= 2, lh /= 2) { total += lw * lh; levels++; }
  u8 *out = memalign(32, (total + 31) & ~31);
  u8 *lvl = malloc(w * h), *nxt = malloc(w * h);
  memcpy(lvl, texels, w * h);
  int lw = w, lh = h, o = 0;
  for (int l = 0; l < levels; l++) {
    for (int by = 0; by < lh; by += 4)
      for (int bx = 0; bx < lw; bx += 8)
        for (int y = 0; y < 4; y++)
          for (int x = 0; x < 8; x++) out[o++] = lvl[(by + y) * lw + bx + x];
    // next level: 2x2 box filter
    int nw = lw / 2, nh = lh / 2;
    for (int y = 0; y < nh; y++)
      for (int x = 0; x < nw; x++)
        nxt[y * nw + x] = (u8)((lvl[(2 * y) * lw + 2 * x] + lvl[(2 * y) * lw + 2 * x + 1] + lvl[(2 * y + 1) * lw + 2 * x] + lvl[(2 * y + 1) * lw + 2 * x + 1] + 2) / 4);
    u8 *t = lvl; lvl = nxt; nxt = t;
    lw = nw; lh = nh;
  }
  free(lvl);
  free(nxt);
  DCFlushRange(out, (total + 31) & ~31);
  GX_InitTexObj(&texobj[id], out, w, h, GX_TF_I8, GX_REPEAT, GX_REPEAT, levels > 1 ? GX_TRUE : GX_FALSE);
  if (levels > 1) GX_InitTexObjLOD(&texobj[id], GX_LIN_MIP_LIN, GX_LINEAR, 0, levels - 1, 0, GX_FALSE, GX_FALSE, GX_ANISO_1);
  tex_ok[id] = 1;
}
