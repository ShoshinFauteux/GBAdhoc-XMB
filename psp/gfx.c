/* gfx.c -- see gfx.h. */
#include "gfx.h"

#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspgu.h>
#include <pspge.h>
#include <malloc.h>
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include "util.h"
#include "gen/xmb_fonts.h"

#define BUF_W 512
#define FB_BYTES (BUF_W * SCR_H * 4)

static unsigned int __attribute__((aligned(64))) g_list[2][192 * 1024];

/* ---- vertices and draws: what a frame's list costs the CPU ----
 * Measured on a PSP-1000 and a PSP-3000 with the Lab's profiling kit (XMB_LAB_PERF, main.c;
 * the library in Woodblock): 8.7 ms of a 13 ms frame went into building the display list.
 * Two things here were part of it.
 *  - In a GU_DIRECT list sceGuGetMemory and sceGuDrawArray each tell the GE how far it may
 *    run (sceGeListUpdateStallAddr, a system call), and every piece of a 9-slice and every
 *    run of text took one of each: 800 a frame, 1 ms.  Vertices now come out of the list a
 *    block at a time, and a draw is written into the list as its four commands.  Every
 *    DRAW_KICK-th draw still goes through sceGuDrawArray, as GU_DIRECT lists do.  (On the
 *    consoles a frame took the same whether the stall address moved at every draw, every
 *    24th or never: the GE's share came after the list in each case.)
 *  - The list is written through the uncached address (the GE reads the memory itself).
 *    Vertices are now written through the cache and written back before the GE may reach
 *    them (vflush: before a kick, a clear, a snapshot, and the end of the list): 0.5 ms a
 *    frame, and the same picture (the kit sums the screen both ways).  A block is whole
 *    cache lines (64 bytes) with nothing else in them: a line that held both vertices and
 *    the list's own commands would write stale commands back over new ones. */

#define VBLOCK 4096
#define DRAW_KICK 24
#ifdef XMB_LAB_PERF
extern int gfx_perf_skip;
#endif
static uint8_t *g_vb, *g_vb_clean;      /* the block's next free byte; what is written back up to */

static unsigned g_vb_left;
static int g_ndraw;

static void vflush(void)
{
   if (g_vb > g_vb_clean)
   {
      sceKernelDcacheWritebackRange(g_vb_clean, (unsigned)(g_vb - g_vb_clean));
      g_vb_clean = g_vb;
   }
}

static void *vmem(unsigned bytes)
{
   void *p;
   bytes = (bytes + 3) & ~3u;
   if (bytes > g_vb_left)
   {
      unsigned n = bytes > VBLOCK ? (bytes + 63) & ~63u : VBLOCK;
      uintptr_t raw;
      vflush();
      raw = (uintptr_t)sceGuGetMemory((int)(n + 128));
      g_vb = g_vb_clean = (uint8_t *)(((raw & ~(uintptr_t)0x40000000) + 63) & ~(uintptr_t)63);
#ifdef XMB_LAB_PERF
      if (gfx_perf_skip & 8)       /* the old way, to compare the picture with: straight to memory */
         g_vb = g_vb_clean = (uint8_t *)((uintptr_t)g_vb | 0x40000000);
#endif
      g_vb_left = n;
   }
   p = g_vb;
   g_vb += bytes;
   g_vb_left -= bytes;
   return p;
}

/* draws so far (the profiling kit counts them a frame) */
int gfx_draw_count(void)
{
   return g_ndraw;
}

static int g_in_target;

static void draw(int prim, int vtype, int count, const void *v)
{
   if (++g_ndraw % DRAW_KICK == 0
#ifdef XMB_LAB_PERF
       && !(gfx_perf_skip & 16)     /* the GE starts when the list is whole: what is left after it is the GE's own time */
#endif
      )
   {

      vflush();
      sceGuDrawArray(prim, vtype, count, 0, v);
      return;
   }
   /* what sceGuDrawArray writes: VTYPE, BASE, VADDR, PRIM */
   sceGuSendCommandi(18, vtype);
   sceGuSendCommandi(16, (int)((((unsigned)v) >> 8) & 0xf0000));
   sceGuSendCommandi(1, (int)(((unsigned)v) & 0xffffff));
   sceGuSendCommandi(4, (prim << 16) | count);
}
static int g_cur_list;
static void *g_draw_rel;        /* VRAM-relative draw buffer */
static void *g_disp_rel;
static uint32_t __attribute__((aligned(16))) g_clut[256];
static gtex g_target;
/* the harness's text log (gfx_text_log): this frame's, the last frame's */
#define TREC_MAX 320
static gfx_trec g_trec[2][TREC_MAX];
static int g_ntrec[2], g_tcur, g_tlog;
static void free_late(void);
static float clampf_(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
static const void *g_bound;
static const uint32_t *g_bound_clut;
static int g_bound_filter = -1, g_bound_tcc = -1;

/* ---- colour ---------------------------------------------------------- */

static inline uint32_t to_ge(uint32_t c)
{
   /* ARGB -> ABGR */
   return (c & 0xFF00FF00u) | (c >> 16 & 0xFF) | (c & 0xFF) << 16;
}

uint32_t col_mix(uint32_t a, uint32_t b, float t)
{
   int i;
   uint32_t o = 0;
   if (t <= 0) return a;
   if (t >= 1) return b;
   for (i = 0; i < 32; i += 8)
   {
      float x = (float)(a >> i & 0xFF), y = (float)(b >> i & 0xFF);
      o |= (uint32_t)(x + (y - x) * t + 0.5f) << i;
   }
   return o;
}

uint32_t col_alpha(uint32_t c, float k)
{
   float a = (float)(c >> 24) * k;
   if (a < 0) a = 0;
   if (a > 255) a = 255;
   return (c & 0xFFFFFF) | (uint32_t)(a + 0.5f) << 24;
}

/* ---- transform stack --------------------------------------------------- */

typedef struct { float tx, ty, s, a; int clip; float cx0, cy0, cx1, cy1; } xf_state;
static xf_state g_st[24];
static int g_sp;
#define ST (g_st[g_sp])

static void apply_scissor(void)
{
   int x0 = (int)floorf(ST.cx0), y0 = (int)floorf(ST.cy0);
   int x1 = (int)ceilf(ST.cx1), y1 = (int)ceilf(ST.cy1);
   if (x0 < 0) x0 = 0;
   if (y0 < 0) y0 = 0;
   if (x1 > SCR_W) x1 = SCR_W;
   if (y1 > SCR_H) y1 = SCR_H;
   if (x1 < x0) x1 = x0;
   if (y1 < y0) y1 = y0;
   sceGuScissor(x0, y0, x1 - x0, y1 - y0);   /* pspgu: x, y, WIDTH, HEIGHT */
}

void gfx_push(float tx, float ty, float s, float alpha)
{
   xf_state n = ST;
   if (g_sp + 1 >= (int)(sizeof(g_st) / sizeof(g_st[0])))
      return;
   n.tx = ST.tx + ST.s * tx;
   n.ty = ST.ty + ST.s * ty;
   n.s = ST.s * s;
   n.a = ST.a * alpha;
   g_st[++g_sp] = n;
}

void gfx_pop(void)
{
   int clip = ST.clip;
   if (g_sp > 0)
      g_sp--;
   if (clip)
      apply_scissor();
}

void gfx_clip(float x, float y, float w, float h)
{
   float x0 = ST.tx + ST.s * x, y0 = ST.ty + ST.s * y;
   float x1 = x0 + ST.s * w, y1 = y0 + ST.s * h;
   xf_state n = ST;
   if (x0 > n.cx0) n.cx0 = x0;
   if (y0 > n.cy0) n.cy0 = y0;
   if (x1 < n.cx1) n.cx1 = x1;
   if (y1 < n.cy1) n.cy1 = y1;
   n.clip = 1;
   if (g_sp + 1 < (int)(sizeof(g_st) / sizeof(g_st[0])))
      g_st[++g_sp] = n;
   apply_scissor();
}

void gfx_unclip(void)
{
   gfx_pop();
}

#define X(v) (ST.tx + ST.s * (v))
#define Y(v) (ST.ty + ST.s * (v))
#define S(v) (ST.s * (v))
#define C(c) to_ge(col_alpha((c), ST.a))

/* ---- init / frames ------------------------------------------------------ */

void gfx_init(void)
{
   int i;
   for (i = 0; i < 256; i++)
      g_clut[i] = (uint32_t)i << 24 | 0xFFFFFF;
   sceKernelDcacheWritebackRange(g_clut, sizeof(g_clut));
   g_draw_rel = (void *)0;
   g_disp_rel = (void *)FB_BYTES;
   sceGuInit();
   sceGuStart(GU_DIRECT, g_list[0]);
   sceGuDrawBuffer(GU_PSM_8888, g_draw_rel, BUF_W);
   sceGuDispBuffer(SCR_W, SCR_H, g_disp_rel, BUF_W);
   sceGuDepthBuffer((void *)(FB_BYTES * 3), BUF_W);   /* unused: no depth test */
   sceGuOffset(2048 - SCR_W / 2, 2048 - SCR_H / 2);
   sceGuViewport(2048, 2048, SCR_W, SCR_H);
   sceGuScissor(0, 0, SCR_W, SCR_H);
   sceGuEnable(GU_SCISSOR_TEST);
   sceGuDisable(GU_DEPTH_TEST);
   sceGuDisable(GU_CULL_FACE);
   sceGuEnable(GU_BLEND);
   sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
   sceGuShadeModel(GU_SMOOTH);
   sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
   sceGuTexWrap(GU_CLAMP, GU_CLAMP);
   sceGuEnable(GU_DITHER);
   sceGuFinish();
   sceGuSync(0, 0);
   sceDisplayWaitVblankStart();
   sceGuDisplay(GU_TRUE);

   g_target.px = (void *)((char *)sceGeEdramGetAddr() + FB_BYTES * 2);
   g_target.w = SCR_W;
   g_target.h = SCR_H;
   g_target.tw = 512;
   g_target.th = 512;
   g_target.bw = BUF_W;
   g_target.psm = GU_PSM_8888;
   g_st[0].tx = g_st[0].ty = 0;
   g_st[0].s = g_st[0].a = 1;
   g_st[0].cx0 = g_st[0].cy0 = 0;
   g_st[0].cx1 = SCR_W;
   g_st[0].cy1 = SCR_H;
}

/* The frame's ground covers the whole screen (gfx_ground): the frame need not be cleared
 * first.  On a PSP every full-screen pass is about a millisecond of the GE's time. */
static int g_ground_covers;

void gfx_frame_covered(int covered)
{
   g_ground_covers = covered;
}

static void reset_state(uint32_t clear, int do_clear)
{
   g_sp = 0;
   sceGuScissor(0, 0, SCR_W, SCR_H);
   sceGuClearColor(to_ge(clear));
   if (do_clear)
   {
      vflush();
      sceGuClear(GU_COLOR_BUFFER_BIT);
   }
}

/* when the frame's work ended: the display list is built and the GE has drawn it (what is
 * left is the wait for the vertical blank) */
static uint64_t g_work_end, g_work_cpu;

uint64_t gfx_work_end_us(void)
{
   return g_work_end;
}

/* when the display list was complete: before the wait for the GE to finish drawing it */
uint64_t gfx_work_cpu_us(void)
{
   return g_work_cpu;
}

#ifdef XMB_LAB_PERF
int gfx_perf_skip;      /* the profiling kit: 1 text not drawn, 2 nothing blended */
/* ... and where the time of building the list goes: microseconds and calls of
 * 0 text drawn, 1 text measured, 2 a 9-slice, 3 a shape tile looked up, 4 a picture */
unsigned gfx_perf_us[8], gfx_perf_n[8];
#define PERF_IN() unsigned perf_t_ = sceKernelGetSystemTimeLow()
#define PERF_OUT(i) (gfx_perf_us[i] += sceKernelGetSystemTimeLow() - perf_t_, gfx_perf_n[i]++)
#else
#define PERF_IN() ((void)0)
#define PERF_OUT(i) ((void)0)
#endif

static int g_dither = 1;

void gfx_dither(int on)
{
   g_dither = on;
}

void gfx_frame_begin(uint32_t clear)
{
   g_tcur ^= 1;
   g_ntrec[g_tcur] = 0;
   g_cur_list ^= 1;
   sceGuStart(GU_DIRECT, g_list[g_cur_list]);
   g_vb_left = 0;

   g_vb = g_vb_clean = NULL;

   if (g_dither) sceGuEnable(GU_DITHER); else sceGuDisable(GU_DITHER);
#ifdef XMB_LAB_PERF
   if (gfx_perf_skip & 2) sceGuDisable(GU_BLEND); else sceGuEnable(GU_BLEND);
#endif
#ifdef XMB_LAB_PERF
   reset_state(clear, !g_ground_covers || (gfx_perf_skip & (256 | 32 | 4)));
#else
   reset_state(clear, !g_ground_covers);
#endif
}


void gfx_frame_end_with(void (*between)(void))
{
   vflush();
   g_work_cpu = sceKernelGetSystemTimeWide();
   sceGuFinish();
   sceGuSync(0, 0);
   g_work_end = sceKernelGetSystemTimeWide();
   free_late();
   if (between)
      between();

   sceDisplayWaitVblankStart();
   g_disp_rel = g_draw_rel;
   g_draw_rel = sceGuSwapBuffers();
   g_bound = NULL;       /* the dialog changed the GE's texture state */
   g_bound_filter = g_bound_tcc = -1;
}

void gfx_frame_end(void)
{
   vflush();
   g_work_cpu = sceKernelGetSystemTimeWide();
   sceGuFinish();
   sceGuSync(0, 0);
   g_work_end = sceKernelGetSystemTimeWide();
   free_late();
   sceDisplayWaitVblankStart();
   g_disp_rel = g_draw_rel;
   g_draw_rel = sceGuSwapBuffers();
}

void gfx_target_begin(void)
{
   sceGuDrawBufferList(GU_PSM_8888, (void *)(FB_BYTES * 2), BUF_W);
   g_in_target = 1;
   reset_state(0xFF000000, 1);

}

void gfx_target_end(void)
{
   sceGuDrawBufferList(GU_PSM_8888, g_draw_rel, BUF_W);
   g_in_target = 0;
   g_sp = 0;
   sceGuScissor(0, 0, SCR_W, SCR_H);
   sceGuTexFlush();
}

const gtex *gfx_target_tex(void)
{
   return &g_target;
}

/* The frame on screen, copied into the offscreen target inside VRAM (a GE block
 * transfer: no heap, no CPU copy).  Call between gfx_frame_begin and the first
 * draw; gfx_target_tex() is then that frame, to cross-fade a screen change. */
void gfx_snapshot(void)
{
   char *vram = (char *)sceGeEdramGetAddr();
   vflush();
   sceGuCopyImage(GU_PSM_8888, 0, 0, SCR_W, SCR_H, BUF_W, vram + (uintptr_t)g_disp_rel,

                  0, 0, BUF_W, vram + FB_BYTES * 2);
   sceGuTexFlush();
   g_bound = NULL;
}

/* A whole-screen opaque picture as the frame's ground: copied into the draw buffer by the
 * GE's block transfer, not drawn as a texture.  Measured on a PSP-1000 (the library in
 * Mono): the 480x272 8888 ground drawn as a texture took the GE 8 ms of a 19 ms frame,
 * which is why Mono and Graphite ran at 30 frames a second.  Call it first in a frame:
 * it replaces everything, and knows nothing of the scissor or of gfx_push. */
void gfx_ground(const gtex *t)
{
   char *vram = (char *)sceGeEdramGetAddr();
   if (!t || !t->px || t->psm != GU_PSM_8888 || t->w < SCR_W || t->h < SCR_H || g_in_target)
      return;
   vflush();
   sceGuCopyImage(GU_PSM_8888, 0, 0, SCR_W, SCR_H, t->bw, t->px, 0, 0, BUF_W, vram + (uintptr_t)g_draw_rel);
}

const uint32_t *gfx_front_pixels(int *stride)

{
   *stride = BUF_W;
   /* uncached view: the GE wrote it, the CPU's cache knows nothing */
   return (const uint32_t *)(((uintptr_t)sceGeEdramGetAddr() + (uintptr_t)g_disp_rel) | 0x40000000u);
}

/* ---- untextured --------------------------------------------------------- */

typedef struct { uint32_t c; float x, y, z; } cv;
typedef struct { float u, v; uint32_t c; float x, y, z; } tv;

#define CV_FMT (GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D)
#define TV_FMT (GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D)

void gfx_rect(float x, float y, float w, float h, uint32_t c)
{
   cv *v;
   if (w <= 0 || h <= 0 || ((c >> 24) == 0))
      return;
   v = (cv *)vmem(2 * sizeof(cv));
   v[0].c = v[1].c = C(c);
   v[0].x = X(x); v[0].y = Y(y); v[0].z = 0;
   v[1].x = X(x + w); v[1].y = Y(y + h); v[1].z = 0;
   sceGuDisable(GU_TEXTURE_2D);
   draw(GU_SPRITES, CV_FMT, 2, v);
}

void gfx_grad(float x, float y, float w, float h, uint32_t tl, uint32_t tr, uint32_t bl, uint32_t br)
{
   cv *v;
   if (w <= 0 || h <= 0)
      return;
   v = (cv *)vmem(4 * sizeof(cv));
   v[0].c = C(tl); v[0].x = X(x); v[0].y = Y(y); v[0].z = 0;
   v[1].c = C(tr); v[1].x = X(x + w); v[1].y = Y(y); v[1].z = 0;
   v[2].c = C(bl); v[2].x = X(x); v[2].y = Y(y + h); v[2].z = 0;
   v[3].c = C(br); v[3].x = X(x + w); v[3].y = Y(y + h); v[3].z = 0;
   sceGuDisable(GU_TEXTURE_2D);
   draw(GU_TRIANGLE_STRIP, CV_FMT, 4, v);
}

void gfx_tri(float x0, float y0, float x1, float y1, float x2, float y2, uint32_t c)
{
   cv *v = (cv *)vmem(3 * sizeof(cv));
   v[0].c = v[1].c = v[2].c = C(c);
   v[0].x = X(x0); v[0].y = Y(y0); v[0].z = 0;
   v[1].x = X(x1); v[1].y = Y(y1); v[1].z = 0;
   v[2].x = X(x2); v[2].y = Y(y2); v[2].z = 0;
   sceGuDisable(GU_TEXTURE_2D);
   draw(GU_TRIANGLES, CV_FMT, 3, v);
}

void gfx_vgrad(float x, float y, float w, float h, uint32_t top, uint32_t bottom)
{
   gfx_grad(x, y, w, h, top, top, bottom, bottom);
}

void gfx_hgrad(float x, float y, float w, float h, uint32_t left, uint32_t right)
{
   gfx_grad(x, y, w, h, left, right, left, right);
}

/* ---- textures ------------------------------------------------------------ */

static int pow2(int n)
{
   int p = 8;
   while (p < n)
      p <<= 1;
   return p;
}

int gtex_alloc(gtex *t, int w, int h)
{
   memset(t, 0, sizeof(*t));
   t->w = w;
   t->h = h;
   t->tw = pow2(w);
   t->th = pow2(h);
   t->bw = (w + 3) & ~3;
   if (t->bw < 8) t->bw = 8;
   t->psm = GU_PSM_8888;
   t->px = memalign(16, (size_t)t->bw * h * 4);
   t->owned = 1;
   if (!t->px)
      return -1;
   memset(t->px, 0, (size_t)t->bw * h * 4);
   return 0;
}

void gtex_free(gtex *t)
{
   if (t->owned)
      free(t->px);
   memset(t, 0, sizeof(*t));
}

void gtex_flush(const gtex *t)
{
   sceKernelDcacheWritebackRange(t->px, (unsigned)(t->bw * t->h * (t->psm == GU_PSM_T8 ? 1 : 4)));
   sceGuTexFlush();
}

void gtex_wrap(gtex *t, const void *px, int w, int h, int tw, int th)
{
   memset(t, 0, sizeof(*t));
   t->px = (void *)px;
   t->w = w;
   t->h = h;
   t->tw = tw;
   t->th = th;
   t->bw = tw;
   t->psm = GU_PSM_8888;
}


static void bind(const gtex *t, int smooth, int tcc)
{
   const uint32_t *clut = t->psm == GU_PSM_T8 ? (t->clut ? t->clut : g_clut) : NULL;
   sceGuEnable(GU_TEXTURE_2D);
   if (g_bound != t->px || g_bound_clut != clut)
   {
      if (clut)
      {
         /* coverage (the alpha ramp), or a picture's own 256 colours */
         sceGuClutMode(GU_PSM_8888, 0, 0xFF, 0);
         sceGuClutLoad(256 / 8, clut);
      }
      sceGuTexMode(t->psm, 0, 0, t->swz);
      sceGuTexImage(0, t->tw, t->th, t->bw, t->px);
      g_bound = t->px;
      g_bound_clut = clut;
   }
   if (g_bound_filter != smooth)
   {
      sceGuTexFilter(smooth ? GU_LINEAR : GU_NEAREST, smooth ? GU_LINEAR : GU_NEAREST);
      g_bound_filter = smooth;
   }
   if (g_bound_tcc != tcc)
   {
      sceGuTexFunc(GU_TFX_MODULATE, tcc);
      g_bound_tcc = tcc;
   }
}

static void quad_uv(float u0, float v0, float u1, float v1, float x, float y, float w, float h, uint32_t c)
{
   tv *v = (tv *)vmem(2 * sizeof(tv));
   v[0].u = u0; v[0].v = v0; v[0].c = c; v[0].x = X(x); v[0].y = Y(y); v[0].z = 0;
   v[1].u = u1; v[1].v = v1; v[1].c = c; v[1].x = X(x + w); v[1].y = Y(y + h); v[1].z = 0;
   draw(GU_SPRITES, TV_FMT, 2, v);
}

/* Seams, by construction (owner, PSP Go: a horizontal line through the boot
 * logo while it slid in).  Two ways a texture row can go wrong on the GE:
 *  - an unscaled NEAREST sprite at a fractional position: the texel row
 *    boundary lands exactly on a pixel centre and one row is drawn twice or
 *    skipped -- so such sprites are snapped to whole pixels;
 *  - a scaled BILINEAR sprite whose edge samples half a texel outside the
 *    image, into the power-of-two padding (uninitialised past a 272-row
 *    hero) -- so the source rect is inset half a texel where it meets the
 *    image's own edge. */
static void tex_prep(const gtex *t, float *sx, float *sy, float *sw, float *sh, float *x, float *y, float w, float h,
                     int smooth)
{
   if (!smooth)
   {
      if (ST.s > 0.9999f && ST.s < 1.0001f && w == *sw && h == *sh)
      {
         *x += floorf(X(*x) + 0.5f) - X(*x);
         *y += floorf(Y(*y) + 0.5f) - Y(*y);
      }
      return;
   }
   if (w * ST.s != *sw || h * ST.s != *sh)
   {
      if (*sx <= 0.0f) { *sx += 0.5f; *sw -= 0.5f; }
      if (*sx + *sw >= (float)t->w) *sw = (float)t->w - 0.5f - *sx;
      if (*sy <= 0.0f) { *sy += 0.5f; *sh -= 0.5f; }
      if (*sy + *sh >= (float)t->h) *sh = (float)t->h - 0.5f - *sy;
   }
}

static void gfx_tex_do(const gtex *t, float sx, float sy, float sw, float sh, float x, float y, float w, float h,
                       uint32_t c, int smooth);

void gfx_tex(const gtex *t, float sx, float sy, float sw, float sh, float x, float y, float w, float h,
             uint32_t c, int smooth)
{
   PERF_IN();
#ifdef XMB_LAB_PERF
   if (gfx_perf_skip & 512) return;
#endif
   gfx_tex_do(t, sx, sy, sw, sh, x, y, w, h, c, smooth);
   PERF_OUT(4);
}

static void gfx_tex_do(const gtex *t, float sx, float sy, float sw, float sh, float x, float y, float w, float h,
                       uint32_t c, int smooth)
{
   if (!t || !t->px || w <= 0 || h <= 0)
      return;
   tex_prep(t, &sx, &sy, &sw, &sh, &x, &y, w, h, smooth);
   bind(t, smooth, GU_TCC_RGBA);
   /* Large sprites are slow on the GE (texture cache): slice into 64-wide
    * columns. */
   if (w > 64 && sw > 0)
   {
      float step = 64, k = sw / w, xx;
      for (xx = 0; xx < w; xx += step)
      {
         float ww = (w - xx < step) ? w - xx : step;
         quad_uv(sx + xx * k, sy, sx + (xx + ww) * k, sy + sh, x + xx, y, ww, h, C(c));
      }
      return;
   }
   quad_uv(sx, sy, sx + sw, sy + sh, x, y, w, h, C(c));
}

void gfx_tex_opaque(const gtex *t, float sx, float sy, float sw, float sh, float x, float y, float w, float h,
                    int smooth)
{
   if (!t || !t->px)
      return;
   tex_prep(t, &sx, &sy, &sw, &sh, &x, &y, w, h, smooth);
   bind(t, smooth, GU_TCC_RGB);
   {
      float step = 64, k = sw / w, xx;
      for (xx = 0; xx < w; xx += step)
      {
         float ww = (w - xx < step) ? w - xx : step;
         quad_uv(sx + xx * k, sy, sx + (xx + ww) * k, sy + sh, x + xx, y, ww, h, C(0xFFFFFFFF));
      }
   }
   bind(t, smooth, GU_TCC_RGBA);
}

/* ---- shape tiles --------------------------------------------------------
 * A tile is the WHOLE coverage image of a small rounded box: a box 2c x 2c
 * with corner radius r, its edges at texel o and o+2c, inside an S x S
 * image (S = 2(o+c)).  Coverage is 4x4 supersampled (fill/ring) or a
 * Gaussian of the signed distance (blur), so a 1.5 px border reads as
 * 1.5 px.  Any box is drawn as a 9-slice of it: the four corners come from
 * the image's own four corners, the edges stretch the image's middle
 * row/column (the two middle texels are equal, by symmetry).
 *
 * WHY THIS LAYOUT (owner, PSP Go: jagged pills/rings, a dark line through
 * the boot "XMB" pill exactly where its bottom corners begin).  The first
 * version stored one quarter and MIRRORED it for the other three corners
 * with flipped UVs (u1 < u0), sampled GU_NEAREST.  The GE does not sample a
 * flipped sprite at the same texel PPSSPP does: the right/bottom pieces
 * land one texel off -- onto the empty padding column/row (and past the
 * end of a T-row allocation for the bottom corners) -- giving a transparent
 * seam row/column and lopsided corners on hardware that PPSSPP never shows.
 * Now no piece is flipped, every image has a zero margin of >= 1 texel on
 * all sides plus one more zero row/column for the bilinear neighbour, and
 * tiles are sampled GU_LINEAR: at whole-pixel positions a pixel centre
 * hits a texel centre (identical to NEAREST); at fractional positions and
 * under the transition scale the edge stays anti-aliased instead of
 * stair-stepping. */

typedef struct
{
   int key;
   gtex t;             /* T8, S x S image (+1 zero row/column) */
   int o, c, S;
   int used;
} tile;

#define NTILES 160
static tile g_tiles[NTILES];
static int g_tile_clock;
static void *g_late[NTILES];
static int g_nlate;

static void free_late(void)
{
   while (g_nlate)
      free(g_late[--g_nlate]);
}

int gfx_tiles_used(void)
{
   int i, n = 0;
   for (i = 0; i < NTILES; i++)
      n += g_tiles[i].key != 0;
   return n;
}

static float sd_corner(float x, float y, float r)
{
   /* signed distance, positive inside, for the quadrant x,y < big */
   if (x < r && y < r)
   {
      float dx = r - x, dy = r - y;
      return r - sqrtf(dx * dx + dy * dy);
   }
   return x < y ? x : y;
}

static float erf_approx(float x)
{
   /* Abramowitz-Stegun 7.1.26 */
   float t, y, s = x < 0 ? -1.0f : 1.0f;
   x = fabsf(x);
   t = 1.0f / (1.0f + 0.3275911f * x);
   y = 1.0f - (((((1.061405429f * t - 1.453152027f) * t) + 1.421413741f) * t - 0.284496736f) * t + 0.254829592f) * t * expf(-x * x);
   return s * y;
}

/* coverage of the pixel whose top-left is (x, y), box-local, top-left quadrant */
static float cover(float x, float y, float r, float stroke, float blur)
{
   if (blur > 0)
   {
      float sigma = blur / 2, d = sd_corner(x + 0.5f, y + 0.5f, r);
      return 0.5f + 0.5f * erf_approx(d / (sigma * 1.41421356f));
   }
   {
      int i, j, n = 0;
      for (j = 0; j < 4; j++)
         for (i = 0; i < 4; i++)
         {
            float d = sd_corner(x + (i + 0.5f) / 4, y + (j + 0.5f) / 4, r);
            if (d >= 0 && (stroke <= 0 || d < stroke))
               n++;
         }
      return n / 16.0f;
   }
}

static tile *tile_slot(int key)
{
   int i, best = 0;
   tile *t;
   for (i = 1; i < NTILES; i++)
      if (g_tiles[i].used < g_tiles[best].used)
         best = i;
   t = &g_tiles[best];
   if (t->key && t->t.px)
   {
      /* the list being built may still point at it: free after the frame */
      if (g_nlate < (int)(sizeof(g_late) / sizeof(g_late[0])))
         g_late[g_nlate++] = t->t.px;
   }
   memset(t, 0, sizeof(*t));
   t->key = key;
   t->used = ++g_tile_clock;
   g_bound = NULL;
   return t;
}

static int tile_alloc(tile *t, int S)
{
   int n = S + 1;                       /* + the zero neighbour row/column */
   t->S = S;
   t->t.w = t->t.h = n;
   t->t.tw = pow2(n);
   t->t.th = pow2(n);
   t->t.bw = (n + 15) & ~15;            /* T8 rows: multiple of 16 bytes */
   t->t.psm = GU_PSM_T8;
   t->t.px = memalign(16, (size_t)t->t.bw * n);
   if (!t->t.px)
      return -1;
   memset(t->t.px, 0, (size_t)t->t.bw * n);
   return 0;
}

static tile *get_tile_do(float r, float stroke, float blur);

static tile *get_tile(float r, float stroke, float blur)
{
   tile *t;
   PERF_IN();
   t = get_tile_do(r, stroke, blur);
   PERF_OUT(3);
   return t;
}

static tile *get_tile_do(float r, float stroke, float blur)
{
   int kr = (int)(r * 4 + 0.5f), ks = (int)(stroke * 4 + 0.5f), kb = (int)(blur * 2 + 0.5f);
   int key = 1 + kr + (ks << 10) + (kb << 18), i;
   tile *t;
   uint64_t t0;
   for (i = 0; i < NTILES; i++)
      if (g_tiles[i].key == key)
      {
         g_tiles[i].used = ++g_tile_clock;
         return &g_tiles[i];
      }
   t = tile_slot(key);
   r = kr / 4.0f;
   stroke = ks / 4.0f;
   blur = kb / 2.0f;
   t0 = sceKernelGetSystemTimeWide();
   t->o = (int)ceilf(blur * 1.6f) + 1;                                   /* >= 1 texel of nothing outside */
   t->c = (int)ceilf((r > stroke ? r : stroke) + blur * 1.6f) + 1;       /* reach inward from an edge */
   if (tile_alloc(t, 2 * (t->o + t->c)) != 0)
   {
      t->key = 0;
      return NULL;
   }
   {
      int S = t->S, o = t->o, B = 2 * t->c, x, y;
      unsigned char *p = (unsigned char *)t->t.px;
      for (y = 0; y < S; y++)
      {
         int ly = y - o;
         if (ly >= t->c) ly = B - 1 - ly;          /* mirror: pixel [l, l+1) <-> [B-1-l, B-l) */
         for (x = 0; x < S; x++)
         {
            int lx = x - o;
            if (lx >= t->c) lx = B - 1 - lx;
            p[y * t->t.bw + x] = (unsigned char)(cover((float)lx, (float)ly, r, stroke, blur) * 255 + 0.5f);
         }
      }
      sceKernelDcacheWritebackRange(p, (unsigned)(t->t.bw * t->t.h));
   }
   if (g_tlog && sceKernelGetSystemTimeWide() - t0 > 2000)
      LOG("shape tile r %.2f stroke %.2f blur %.1f: %d px square, %.1f ms", r, stroke, blur, t->S, (sceKernelGetSystemTimeWide() - t0) / 1000.0);
   return t;
}

/* ---- the 9-slice ----
 * box (x,y,w,h); the pieces reach o outside it (the soft edge / margin).
 * Colour: one colour, or (lin) an affine gradient over the box -- every
 * vertex takes the box's corner colours interpolated at the vertex, which
 * Gouraud shading reproduces exactly. */
static uint32_t g_lin[4];
static float g_lx, g_ly, g_lw, g_lh;

static uint32_t lin_at(float x, float y)
{
   float u = clampf_((x - g_lx) / g_lw), v = clampf_((y - g_ly) / g_lh);
   return col_mix(col_mix(g_lin[0], g_lin[1], u), col_mix(g_lin[2], g_lin[3], u), v);
}

static tv *g_pq;        /* a 9-slice's pieces in one colour: gathered, drawn as one array of sprites */
static int g_pn;

static void piece(int lin, uint32_t gc, float u0, float v0, float u1, float v1, float x0, float y0, float x1, float y1)
{
   if (x1 <= x0 || y1 <= y0)
      return;
   if (!lin)
   {
      tv *q = &g_pq[g_pn];
      q[0].u = u0; q[0].v = v0; q[0].c = gc; q[0].x = X(x0); q[0].y = Y(y0); q[0].z = 0;
      q[1].u = u1; q[1].v = v1; q[1].c = gc; q[1].x = X(x1); q[1].y = Y(y1); q[1].z = 0;
      g_pn += 2;
      return;
   }
   {
      tv *q = (tv *)vmem(4 * sizeof(tv));
      float xs[4] = { x0, x1, x0, x1 }, ys[4] = { y0, y0, y1, y1 };
      float us[4] = { u0, u1, u0, u1 }, vs[4] = { v0, v0, v1, v1 };
      int i;
      for (i = 0; i < 4; i++)
      {
         q[i].u = us[i]; q[i].v = vs[i]; q[i].c = C(lin_at(xs[i], ys[i]));
         q[i].x = X(xs[i]); q[i].y = Y(ys[i]); q[i].z = 0;
      }
      draw(GU_TRIANGLE_STRIP, TV_FMT, 4, q);
   }
}

static void nine_do(tile *t, float x, float y, float w, float h, uint32_t c, int fill, int lin);

static void nine_ex(tile *t, float x, float y, float w, float h, uint32_t c, int fill, int lin)
{
   PERF_IN();
#ifdef XMB_LAB_PERF
   if (gfx_perf_skip & 1024) return;
#endif
   nine_do(t, x, y, w, h, c, fill, lin);
   PERF_OUT(2);

}

static void nine_do(tile *t, float x, float y, float w, float h, uint32_t c, int fill, int lin)
{
   float o = (float)t->o, S = (float)t->S, mid = (float)(t->o + t->c);
   float cw = (float)t->c, ch = (float)t->c;
   uint32_t gc = lin ? 0 : C(c);
   if (cw * 2 > w) cw = w / 2;
   if (ch * 2 > h) ch = h / 2;
   bind(&t->t, 1, GU_TCC_RGBA);
   if (!lin)
   {
      g_pq = (tv *)vmem(16 * sizeof(tv));
      g_pn = 0;
   }
   /* corners, each from its own corner of the image */
   piece(lin, gc, 0, 0, o + cw, o + ch, x - o, y - o, x + cw, y + ch);
   piece(lin, gc, S - o - cw, 0, S, o + ch, x + w - cw, y - o, x + w + o, y + ch);
   piece(lin, gc, 0, S - o - ch, o + cw, S, x - o, y + h - ch, x + cw, y + h + o);
   piece(lin, gc, S - o - cw, S - o - ch, S, S, x + w - cw, y + h - ch, x + w + o, y + h + o);
   /* edges: the middle column / row stretched */
   piece(lin, gc, mid, 0, mid, o + ch, x + cw, y - o, x + w - cw, y + ch);
   piece(lin, gc, mid, S - o - ch, mid, S, x + cw, y + h - ch, x + w - cw, y + h + o);
   piece(lin, gc, 0, mid, o + cw, mid, x - o, y + ch, x + cw, y + h - ch);
   piece(lin, gc, S - o - cw, mid, S, mid, x + w - cw, y + ch, x + w + o, y + h - ch);
   if (!lin && g_pn)
      draw(GU_SPRITES, TV_FMT, g_pn, g_pq);
   if (fill && w - 2 * cw > 0 && h - 2 * ch > 0)

   {
      /* the inside is full coverage: a plain rect */
      float x0 = x + cw, y0 = y + ch, x1 = x + w - cw, y1 = y + h - ch;
      if (lin)
         gfx_grad(x0, y0, x1 - x0, y1 - y0, lin_at(x0, y0), lin_at(x1, y0), lin_at(x0, y1), lin_at(x1, y1));
      else
      {
         cv *v = (cv *)vmem(2 * sizeof(cv));
         v[0].c = v[1].c = gc;
         v[0].x = X(x0); v[0].y = Y(y0); v[0].z = 0;
         v[1].x = X(x1); v[1].y = Y(y1); v[1].z = 0;
         sceGuDisable(GU_TEXTURE_2D);
         draw(GU_SPRITES, CV_FMT, 2, v);
      }
   }
}

static void nine(tile *t, float x, float y, float w, float h, uint32_t c, int fill)
{
   if (t)
      nine_ex(t, x, y, w, h, c, fill, 0);
}

void gfx_rrect_lin(float x, float y, float w, float h, float r, uint32_t tl, uint32_t tr, uint32_t bl, uint32_t br)
{
   tile *t;
   if (w <= 0 || h <= 0)
      return;
   if (r > w / 2) r = w / 2;
   if (r > h / 2) r = h / 2;
   g_lin[0] = tl; g_lin[1] = tr; g_lin[2] = bl; g_lin[3] = br;
   g_lx = x; g_ly = y; g_lw = w; g_lh = h;
   t = get_tile(r, 0, 0);
   if (t)
      nine_ex(t, x, y, w, h, 0, 1, 1);
}

void gfx_rrect(float x, float y, float w, float h, float r, uint32_t c)
{
   if (w <= 0 || h <= 0 || !(c >> 24))
      return;
   if (r > w / 2) r = w / 2;
   if (r > h / 2) r = h / 2;
   if (r < 0.5f)
   {
      gfx_rect(x, y, w, h, c);
      return;
   }
   nine(get_tile(r, 0, 0), x, y, w, h, c, 1);
}

void gfx_rrect_grad(float x, float y, float w, float h, float r, uint32_t top, uint32_t bottom)
{
   /* corners take the end colours; the body is the gradient */
   float rr = r;
   if (rr > h / 2) rr = h / 2;
   gfx_rrect(x, y, w, rr * 2 + 1, r, top);
   gfx_rrect(x, y + h - rr * 2 - 1, w, rr * 2 + 1, r, bottom);
   gfx_grad(x, y + rr, w, h - 2 * rr, col_mix(top, bottom, rr / h), col_mix(top, bottom, rr / h),
            col_mix(top, bottom, 1 - rr / h), col_mix(top, bottom, 1 - rr / h));
}

void gfx_rring(float x, float y, float w, float h, float r, float stroke, uint32_t c)
{
   if (w <= 0 || h <= 0 || !(c >> 24))
      return;
   if (r > w / 2) r = w / 2;
   if (r > h / 2) r = h / 2;
   nine(get_tile(r, stroke, 0), x, y, w, h, c, 0);
}

void gfx_shadow(float x, float y, float w, float h, float r, float ox, float oy, float blur, float spread, uint32_t c)
{
   x += ox - spread;
   y += oy - spread;
   w += 2 * spread;
   h += 2 * spread;
   r += spread;
   if (r < 0) r = 0;
   if (r > w / 2) r = w / 2;
   if (r > h / 2) r = h / 2;
   if (blur < 0.5f)
   {
      gfx_rrect(x, y, w, h, r, c);
      return;
   }
   nine(get_tile(r, 0, blur), x, y, w, h, c, 1);
}

void gfx_warm(float r, float blur)
{
   /* a soft shadow's tile costs tens of milliseconds to compute (a Gaussian per texel):
    * made before the first frame, not in the frame that first shows it */
   get_tile(r, 0, blur);
}

void gfx_circle(float cx, float cy, float rad, uint32_t c)
{

   gfx_rrect(cx - rad, cy - rad, rad * 2, rad * 2, rad, c);
}

/* A large disc with no texture (a 150 px coverage tile would be 24 KB of
 * heap): a fan, and a one-pixel ring around it whose alpha falls to nothing,
 * so the edge is anti-aliased by the GE's own interpolation. */
void gfx_disc(float cx, float cy, float rad, uint32_t c)
{
   enum { SEG = 64 };
   cv *f = (cv *)vmem((SEG + 2) * sizeof(cv)), *r = (cv *)vmem((SEG + 1) * 2 * sizeof(cv));
   uint32_t in = C(c), out = in & 0x00FFFFFFu;
   float ri = S(rad) - 0.5f, ro = S(rad) + 0.5f;
   int i;
   if (rad <= 0 || !(in >> 24))
      return;
   f[0].c = in; f[0].x = X(cx); f[0].y = Y(cy); f[0].z = 0;
   for (i = 0; i <= SEG; i++)
   {
      float a = (float)i * (2 * 3.14159265f / SEG), ca = cosf(a), sa = sinf(a);
      f[i + 1].c = in; f[i + 1].x = X(cx) + ca * ri; f[i + 1].y = Y(cy) + sa * ri; f[i + 1].z = 0;
      r[i * 2].c = in; r[i * 2].x = f[i + 1].x; r[i * 2].y = f[i + 1].y; r[i * 2].z = 0;
      r[i * 2 + 1].c = out; r[i * 2 + 1].x = X(cx) + ca * ro; r[i * 2 + 1].y = Y(cy) + sa * ro; r[i * 2 + 1].z = 0;
   }
   sceGuDisable(GU_TEXTURE_2D);
   draw(GU_TRIANGLE_FAN, CV_FMT, SEG + 2, f);
   draw(GU_TRIANGLE_STRIP, CV_FMT, (SEG + 1) * 2, r);
}

void gfx_ring(float cx, float cy, float rad, float stroke, uint32_t c)
{
   gfx_rring(cx - rad, cy - rad, rad * 2, rad * 2, rad, stroke, c);
}

void gfx_corner_mask(float x, float y, float w, float h, float r, uint32_t tl, uint32_t tr, uint32_t bl, uint32_t br)
{
   /* an inverted fill tile: coverage of "outside the rounded corner" */
   tile *t, *src;
   int kr = (int)(r * 4 + 0.5f), key = 1 + kr + (1 << 29), i;
   float o, S, a;
   for (i = 0; i < NTILES; i++)
      if (g_tiles[i].key == key)
         break;
   if (i == NTILES)
   {
      int k, n;
      src = get_tile(r, 0, 0);
      if (!src)
         return;
      src->used = ++g_tile_clock;            /* not the slot we are about to take */
      t = tile_slot(key);
      t->o = src->o;
      t->c = src->c;
      if (tile_alloc(t, src->S) != 0)
      {
         t->key = 0;
         return;
      }
      n = t->t.bw * t->t.h;
      {
         const unsigned char *s = (const unsigned char *)src->t.px;
         unsigned char *d = (unsigned char *)t->t.px;
         for (k = 0; k < n; k++)
            d[k] = (unsigned char)(255 - s[k]);
      }
      sceKernelDcacheWritebackRange(t->t.px, (unsigned)n);
      i = (int)(t - g_tiles);
   }
   t = &g_tiles[i];
   t->used = ++g_tile_clock;
   bind(&t->t, 1, GU_TCC_RGBA);
   o = (float)t->o;
   S = (float)t->S;
   a = r;
   g_pq = (tv *)vmem(8 * sizeof(tv));
   g_pn = 0;
   piece(0, C(tl), o, o, o + a, o + a, x, y, x + a, y + a);
   piece(0, C(tr), S - o - a, o, S - o, o + a, x + w - a, y, x + w, y + a);
   piece(0, C(bl), o, S - o - a, o + a, S - o, x, y + h - a, x + a, y + h);
   piece(0, C(br), S - o - a, S - o - a, S - o, S - o, x + w - a, y + h - a, x + w, y + h);
   if (g_pn)
      draw(GU_SPRITES, TV_FMT, g_pn, g_pq);
}


void gfx_tex_vfade(const gtex *t, float sx, float sy, float sw, float sh, float x, float y, float w, float h,
                   uint32_t c, float a_top, float a_bot)
{
   float u[4] = { sx, sx + sw, sx, sx + sw }, v[4] = { sy, sy, sy + sh, sy + sh };
   tv *q;
   float xs[4] = { x, x + w, x, x + w }, ys[4] = { y, y, y + h, y + h };
   int i;
   if (!t || !t->px)
      return;
   bind(t, 1, GU_TCC_RGBA);
   q = (tv *)vmem(4 * sizeof(tv));
   for (i = 0; i < 4; i++)
   {
      q[i].u = u[i]; q[i].v = v[i];
      q[i].c = C(col_alpha(c, i < 2 ? a_top : a_bot));
      q[i].x = X(xs[i]); q[i].y = Y(ys[i]); q[i].z = 0;
   }
   draw(GU_TRIANGLE_STRIP, TV_FMT, 4, q);
}

/* A rounded image.  The GE has no second texture to mask with, and the
 * frame's alpha channel is the stencil (it cannot hold a soft mask), so the
 * image is drawn square and its corners are covered in the colour of what
 * lies under it -- `ground`, which the caller knows (0 = leave square). */
void gfx_tex_rounded(const gtex *t, float sx, float sy, float sw, float sh, float x, float y, float w, float h,
                     float r, uint32_t c, int smooth, uint32_t ground)
{
   gfx_tex(t, sx, sy, sw, sh, x, y, w, h, c, smooth);
   if (ground && r >= 0.5f)
      gfx_corner_mask(x, y, w, h, r, ground, ground, ground, ground);
}

/* ---- text ---------------------------------------------------------------- */

unsigned xf_utf8(const char **ps)
{
   const unsigned char *s = (const unsigned char *)*ps;
   unsigned c = *s++, n = 0, cp;
   if (c < 0x80) { *ps = (const char *)s; return c; }
   if ((c & 0xE0) == 0xC0) { n = 1; cp = c & 0x1F; }
   else if ((c & 0xF0) == 0xE0) { n = 2; cp = c & 0x0F; }
   else if ((c & 0xF8) == 0xF0) { n = 3; cp = c & 0x07; }
   else { *ps = (const char *)s; return '?'; }
   while (n--)
   {
      if ((*s & 0xC0) != 0x80) { *ps = (const char *)s; return '?'; }
      cp = cp << 6 | (*s++ & 0x3F);
   }
   *ps = (const char *)s;
   return cp;
}

static const xf_glyph *find_in(const xf_face *f, unsigned cp)
{
   int lo = 0, hi = f->ng - 1;
   /* the faces are baked with ASCII first and whole: one look, not a search */
   {
      unsigned i = cp - f->g[0].cp;
      if (i < (unsigned)f->ng && f->g[i].cp == cp)
         return &f->g[i];
   }
   while (lo <= hi)
   {
      int m = (lo + hi) / 2;
      if (f->g[m].cp == cp) return &f->g[m];
      if (f->g[m].cp < cp) lo = m + 1; else hi = m - 1;
   }
   return NULL;
}

const xf_glyph *xf_glyph_of(const xf_face *f, unsigned cp, const xf_face **owner)
{
   const xf_glyph *g = find_in(f, cp);
   *owner = f;
   if (!g && f->fallback >= 0)
   {
      /* a symbol the face leaves to another (Shippori Mincho -> Inter) */
      g = find_in(&xf_faces[f->fallback], cp);
      if (g)
         *owner = &xf_faces[f->fallback];
   }
   if (!g && cp != '?')
      g = find_in(f, '?');
   return g;
}

const xf_glyph *xf_find(const xf_face *f, unsigned cp)
{
   const xf_face *owner;
   return xf_glyph_of(f, cp, &owner);
}

/* Where each ASCII first letter's pairs begin in a face's kerning table (and, one further,
 * where they end): made the first time the face is used.  A search of the whole table
 * (1,264 pairs, 10 KB, a different one for every face on the screen) was most of what
 * measuring and drawing text cost on a PSP: 11 steps, most of them a cache miss.  7 KB. */
#define KA0 32
#define KAN 96
static unsigned short g_kat[XF_COUNT][KAN + 1];
static unsigned char g_kat_made[XF_COUNT];

static const unsigned short *kern_at(const xf_face *f)
{
   int fi = (int)(f - xf_faces), i = 0, a;
   if (!g_kat_made[fi])
   {
      for (a = 0; a <= KAN; a++)
      {
         while (i < f->nk && (f->k[i].pair >> 16) < (unsigned)(KA0 + a)) i++;
         g_kat[fi][a] = (unsigned short)i;
      }
      g_kat_made[fi] = 1;
   }
   return g_kat[fi];
}

int xf_kerning(const xf_face *f, unsigned a, unsigned b)
{
   unsigned key = a << 16 | b;
   int lo = 0, hi = f->nk - 1;
   if (a > 0xFFFF || b > 0xFFFF)
      return 0;
   if (a - KA0 < KAN && f >= xf_faces && f < xf_faces + XF_COUNT && f->nk < 65536)
   {
      const unsigned short *at = kern_at(f);
      lo = at[a - KA0];
      hi = at[a - KA0 + 1] - 1;
   }

   while (lo <= hi)
   {
      int m = (lo + hi) / 2;
      if (f->k[m].pair == key) return f->k[m].k;
      if (f->k[m].pair < key) lo = m + 1; else hi = m - 1;
   }
   return 0;
}

static float xf_width_do(const xf_face *f, const char *s, int n, float track);

float xf_width(const xf_face *f, const char *s, int n, float track)
{
   float w;
   PERF_IN();
   w = xf_width_do(f, s, n, track);
   PERF_OUT(1);
   return w;
}

static float xf_width_do(const xf_face *f, const char *s, int n, float track)
{
   const char *end = n < 0 ? s + strlen(s) : s + n;
   float w = 0;
   unsigned prev = 0;
   while (s < end && *s)
   {
      unsigned cp = xf_utf8(&s);
      const xf_glyph *g = xf_find(f, cp);
      if (prev) w += xf_kerning(f, prev, cp) / 64.0f;
      if (g) w += g->adv / 64.0f + track;
      prev = cp;
   }
   return w;
}

const xf_face *face_get(int face)
{
   return &xf_faces[face];
}

static gtex g_face_tex[XF_COUNT];

static const gtex *face_tex(int face)
{
   gtex *t = &g_face_tex[face];
   if (!t->px)
   {
      const xf_face *f = &xf_faces[face];
      t->px = (void *)f->atlas;
      t->w = f->aw;
      t->h = f->ah;
      t->tw = pow2(f->aw);
      t->th = pow2(f->ah);
      t->bw = f->aw;
      t->psm = GU_PSM_T8;
   }
   return t;
}

/* ---- the harness's text log ---- */


void gfx_text_log(int on)
{
   g_tlog = on;
}

int gfx_text_records(const gfx_trec **out)
{
   *out = g_trec[g_tcur];      /* the frame just finished: the one on screen */
   return g_ntrec[g_tcur];
}

void gfx_text_cover(float x, float y, float w, float h)
{
   float x0 = X(x), y0 = Y(y), x1 = X(x + w), y1 = Y(y + h);
   int i;
   if (!g_tlog || g_in_target)
      return;
   for (i = 0; i < g_ntrec[g_tcur]; i++)
   {
      gfx_trec *r = &g_trec[g_tcur][i];
      if (r->x0 < x1 && r->x1 > x0 && r->y0 < y1 && r->y1 > y0)
         r->c &= 0x00FFFFFFu;       /* alpha 0: covered */
   }
}

static void text_rec(const char *s, int n, float x0, float y0, float x1, float y1, uint32_t c, float px)
{
   gfx_trec *r;
   if (!g_tlog || g_in_target || ST.s < 0.999f || g_ntrec[g_tcur] >= TREC_MAX)
      return;
   if (ST.clip)
   {
      if (x0 < ST.cx0) x0 = ST.cx0;
      if (y0 < ST.cy0) y0 = ST.cy0;
      if (x1 > ST.cx1) x1 = ST.cx1;
      if (y1 > ST.cy1) y1 = ST.cy1;
   }
   if (x1 <= x0 || y1 <= y0 || x1 <= 0 || y1 <= 0 || x0 >= SCR_W || y0 >= SCR_H)
      return;
   r = &g_trec[g_tcur][g_ntrec[g_tcur]++];
   r->x0 = (short)floorf(x0); r->y0 = (short)floorf(y0);
   r->x1 = (short)ceilf(x1); r->y1 = (short)ceilf(y1);
   r->c = col_alpha(c, ST.a);
   r->px = px;
   if (n < 0 || n > (int)sizeof(r->s) - 1) n = (int)sizeof(r->s) - 1;
   snprintf(r->s, sizeof(r->s), "%.*s", n, s);
}

/* The width of a string, remembered.  A screen measures the same hundred strings every
 * frame (to centre, to right-align, to cut with an ellipsis, to size a chip), and on a PSP
 * a measurement costs 16 us: 2 ms a frame in the library, 5 ms with the Actions dialog
 * open (measured on a PSP-1000 and a PSP-3000).  Direct-mapped, the whole string kept and
 * compared, so a width is never another string's; longer strings are measured as before.
 * For this thread's drawing only: the icon painter on the worker thread calls xf_width. */
#define TW_N 128
#define TW_S 54
static struct
{
   float track, w;
   unsigned char face, len;
   char s[TW_S];
} g_tw[TW_N];

static float tw(const xf_face *f, const char *s, int n, float track)
{
   unsigned len = 0, h = 2166136261u, slot;
   int fi = (int)(f - xf_faces);
   float w;
   while ((n < 0 || len < (unsigned)n) && s[len] && len < TW_S)
   {
      h = (h ^ (unsigned char)s[len]) * 16777619u;
      len++;
   }
   if (!len)
      return 0;
   if (len >= TW_S || fi < 0 || fi >= XF_COUNT)
      return xf_width(f, s, n, track);
   slot = (h ^ (unsigned)fi * 131u) % TW_N;
   if (g_tw[slot].len == len && g_tw[slot].face == fi && g_tw[slot].track == track && !memcmp(g_tw[slot].s, s, len))
      return g_tw[slot].w;
   w = xf_width(f, s, (int)len, track);
   g_tw[slot].len = (unsigned char)len;
   g_tw[slot].face = (unsigned char)fi;
   g_tw[slot].track = track;
   g_tw[slot].w = w;
   memcpy(g_tw[slot].s, s, len);
   return w;
}

/* floorf, without the call: twice a glyph, a thousand glyphs a frame */
static inline float floor_px(float v)
{
   int i = (int)v;
   return (float)(i - (v < (float)i));
}

static float text_n_do(int face, float x, float y, const char *s, int n, float track, uint32_t c);

float gfx_text_n(int face, float x, float y, const char *s, int n, float track, uint32_t c)
{
   float w;
   PERF_IN();
   w = text_n_do(face, x, y, s, n, track, c);
   PERF_OUT(0);
   return w;
}

static float text_n_do(int face, float x, float y, const char *s, int n, float track, uint32_t c)
{

   const xf_face *f = &xf_faces[face];
   const char *end = n < 0 ? s + strlen(s) : s + n;
   const char *s0 = s;
   float pen = 0, bx0 = 1e9f, by0 = 1e9f, bx1 = -1e9f, by1 = -1e9f;
   unsigned prev = 0;
   uint32_t gc = C(c);
   int count = 0, cap = 0, count2 = 0;
   tv *v, *v2 = NULL;         /* v2: glyphs drawn from the fallback face's atlas */
   float line_y;
   const char *p;
   if (!(gc >> 24))
      return tw(f, s, n, track);
   for (p = s; p < end && *p; p++)
      cap++;
   if (!cap)
      return 0;
   v = (tv *)vmem((unsigned)(cap * 2 * sizeof(tv)));
   line_y = floor_px(Y(y) + 0.5f);
   while (s < end && *s)
   {
      unsigned cp = xf_utf8(&s);
      const xf_face *owner;
      const xf_glyph *g = xf_glyph_of(f, cp, &owner);
      if (prev) pen += xf_kerning(f, prev, cp) / 64.0f;
      prev = cp;
      if (!g)
         continue;
      if (g->w && count + count2 < cap)
      {
         /* snap the glyph to the device pixel grid, keep the pen fractional */
         float gx = floor_px(X(x + pen) + 0.5f) + g->xo * ST.s;
         float gy = line_y + g->yo * ST.s;
         tv *q;
         if (owner != f && !v2)
            v2 = (tv *)vmem((unsigned)(cap * 2 * sizeof(tv)));
         q = owner != f ? &v2[count2 * 2] : &v[count * 2];
         q[0].u = g->x; q[0].v = g->y; q[0].c = gc; q[0].x = gx; q[0].y = gy; q[0].z = 0;
         q[1].u = g->x + g->w; q[1].v = g->y + g->h; q[1].c = gc;
         q[1].x = gx + g->w * ST.s; q[1].y = gy + g->h * ST.s; q[1].z = 0;
         if (gx < bx0) bx0 = gx;
         if (gy < by0) by0 = gy;
         if (q[1].x > bx1) bx1 = q[1].x;
         if (q[1].y > by1) by1 = q[1].y;
         if (owner != f) count2++; else count++;
      }
      pen += g->adv / 64.0f + track;
   }
#ifdef XMB_LAB_PERF
   if (gfx_perf_skip & 1) count = count2 = 0;
#endif
   if (count)
   {
      bind(face_tex(face), ST.s != 1.0f, GU_TCC_RGBA);

      /* positions are already transformed: draw with an identity mapping */
      draw(GU_SPRITES, TV_FMT, count * 2, v);
   }
   if (count2)
   {
      bind(face_tex(f->fallback), ST.s != 1.0f, GU_TCC_RGBA);
      draw(GU_SPRITES, TV_FMT, count2 * 2, v2);
   }
   if (count + count2)
      text_rec(s0, (int)(end - s0), bx0, by0, bx1, by1, c, f->px * ST.s);
   return pen;
}

float gfx_text(int face, float x, float y, const char *s, uint32_t c)
{
   return gfx_text_n(face, x, y, s, -1, 0, c);
}

float text_w(int face, const char *s)
{
   return tw(&xf_faces[face], s, -1, 0);
}

float text_wt(int face, const char *s, float track)
{
   return tw(&xf_faces[face], s, -1, track);
}

float face_baseline(int face, float lh)
{
   const xf_face *f = &xf_faces[face];
   return (lh - (f->asc + f->desc)) / 2 + f->asc;
}

float gfx_text_box(int face, float x, float top, float lh, const char *s, uint32_t c)
{
   return gfx_text(face, x, top + face_baseline(face, lh), s, c);
}

float gfx_text_center(int face, float cx, float y, const char *s, uint32_t c)
{
   float w = text_w(face, s);
   return gfx_text(face, cx - w / 2, y, s, c);
}

float gfx_text_right(int face, float rx, float y, const char *s, uint32_t c)
{
   float w = text_w(face, s);
   return gfx_text(face, rx - w, y, s, c);
}

/* The width of a string's beginning, a glyph at a time: after run_add of its n-th code
 * point, what xf_width gives for those n (the same sums in the same order).  Cutting a
 * line and wrapping it measured every beginning from its start, each one anew. */
typedef struct { float w; unsigned prev; } run_w;

static float run_add(const xf_face *f, run_w *r, unsigned cp)
{
   const xf_glyph *g = xf_find(f, cp);
   if (r->prev) r->w += xf_kerning(f, r->prev, cp) / 64.0f;
   if (g) r->w += g->adv / 64.0f;
   r->prev = cp;
   return r->w;
}

float gfx_text_ell(int face, float x, float y, float maxw, const char *s, uint32_t c)
{
   const xf_face *f = &xf_faces[face];
   float w = tw(f, s, -1, 0), ew;
   const char *p = s, *last = s;
   run_w run = { 0, 0 };
   if (w <= maxw + 0.01f)
      return gfx_text(face, x, y, s, c);
   ew = tw(f, "\xE2\x80\xA6", -1, 0);
   while (*p)
   {
      const char *q = p;
      if (run_add(f, &run, xf_utf8(&q)) + ew > maxw)
         break;
      last = q;
      p = q;
   }
   /* no trailing space before the ellipsis */
   while (last > s && last[-1] == ' ')
      last--;
   {
      float a = gfx_text_n(face, x, y, s, (int)(last - s), 0, c);
      return a + gfx_text(face, x + a, y, "\xE2\x80\xA6", c);
   }
}

int text_wrap(int face, const char *s, float maxw, int maxl, int *starts, int *lens)
{
   const xf_face *f = &xf_faces[face];
   int n = 0;
   const char *p = s;
   while (*p && n < maxl)
   {
      const char *ls = p, *brk = NULL, *q = p;
      run_w run = { 0, 0 };
      while (*p == ' ') p++;
      ls = p;
      q = p;
      while (*q)
      {
         const char *r = q;
         if (run_add(f, &run, xf_utf8(&r)) > maxw)
            break;

         if (*r == ' ' || *r == '\0')
            brk = r;
         q = r;
      }
      if (!*q)
         brk = q;
      else if (!brk)
         brk = q > ls ? q : ls + 1;          /* a word wider than the line */
      starts[n] = (int)(ls - s);
      lens[n] = (int)(brk - ls);
      n++;
      p = brk;
   }
   if (*p && n)
      lens[n - 1] = (int)strlen(s + starts[n - 1]);   /* caller ellipsises */
   return n;
}
