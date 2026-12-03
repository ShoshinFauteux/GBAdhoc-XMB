/* ui_kit.c -- the pieces every screen shares; see ui.h.  Numbers are the
 * design's (psp.css, data.js previewCSS), measured off the page in Chrome. */
#include "ui.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>

#include "art.h"
#include "jobs.h"
#include "util.h"
#include "gen/xmb_art.h"
#include "gen/xmb_wood.h"

static gtex g_wood[XWOOD_COUNT];
static gtex g_wave;        /* the XMB's own wave (no PIC1): 120x68, drawn four times as large */
#define WAVE_W 120
#define WAVE_H 68
static gtex g_art[XART_COUNT];
static uint32_t g_ground_override;

/* ---- colour maths for the precomputed grounds ---- */

typedef struct { float r, g, b, a; } rgbaf;

static rgbaf hexc(uint32_t c, float a)
{
   rgbaf o = { (float)(c >> 16 & 0xFF), (float)(c >> 8 & 0xFF), (float)(c & 0xFF), a };
   return o;
}

static rgbaf stops(const rgbaf *c, const float *at, int n, float t)
{
   int i;
   if (t <= at[0]) return c[0];
   for (i = 1; i < n; i++)
      if (t <= at[i])
      {
         float k = (t - at[i - 1]) / (at[i] - at[i - 1]);
         /* premultiplied, as CSS interpolates gradients */
         float a = c[i - 1].a + (c[i].a - c[i - 1].a) * k;
         rgbaf o;
         o.r = a > 0 ? (c[i - 1].r * c[i - 1].a + (c[i].r * c[i].a - c[i - 1].r * c[i - 1].a) * k) / a : 0;
         o.g = a > 0 ? (c[i - 1].g * c[i - 1].a + (c[i].g * c[i].a - c[i - 1].g * c[i - 1].a) * k) / a : 0;
         o.b = a > 0 ? (c[i - 1].b * c[i - 1].a + (c[i].b * c[i].a - c[i - 1].b * c[i - 1].a) * k) / a : 0;
         o.a = a;
         return o;
      }
   return c[n - 1];
}

static uint32_t pack(rgbaf c)
{
   return (uint32_t)clampf(c.r + 0.5f, 0, 255) | (uint32_t)clampf(c.g + 0.5f, 0, 255) << 8 |
          (uint32_t)clampf(c.b + 0.5f, 0, 255) << 16 | 0xFF000000u;
}

static rgbaf over_f(rgbaf d, rgbaf s)
{
   rgbaf o;
   o.r = s.r * s.a + d.r * (1 - s.a);
   o.g = s.g * s.a + d.g * (1 - s.a);
   o.b = s.b * s.a + d.b * (1 - s.a);
   o.a = 1;
   return o;
}

static void make_wave(void)
{
   /* linear-gradient(170deg,#4a3ab0,#1e1a6e 50%,#0b0a2a), and the crest:
    * a 672 x 163 box at (-96, 125) rotated -5deg, radial-gradient(55% 45% at
    * 50% 0, rgba(255,255,255,.28), transparent 70%) */
   rgbaf c[3] = { hexc(g_th->xmb_wave[0], 1), hexc(g_th->xmb_wave[1], 1), hexc(g_th->xmb_wave[2], 1) };
   float at[3] = { 0, 0.5f, 1 };
   float dx = sinf(170 * 3.14159265f / 180), dy = -cosf(170 * 3.14159265f / 180);
   float len = fabsf(480 * dx) + fabsf(272 * dy);
   float ca = cosf(5 * 3.14159265f / 180), sa = sinf(5 * 3.14159265f / 180);
   int x, y;
   /* a smooth gradient and a soft crest: a quarter-size picture (32 KB, not 522) that the
    * GE enlarges with its bilinear filter shows the same thing */
   if (!g_wave.px) gtex_alloc(&g_wave, WAVE_W, WAVE_H);
   for (y = 0; y < WAVE_H; y++)
      for (x = 0; x < WAVE_W; x++)
      {
         float px = (x + 0.5f) * SCR_W / WAVE_W, py = (y + 0.5f) * SCR_H / WAVE_H;
         float t = ((px - 240) * dx + (py - 136) * dy) / len + 0.5f;
         rgbaf p = stops(c, at, 3, t);
         /* into the crest box's own frame (undo its -5deg rotation) */
         float qx = px - 240, qy = py - 206.7f;
         float lx = ca * qx - sa * qy + 336, ly = sa * qx + ca * qy + 81.6f;
         if (lx >= 0 && lx <= 672 && ly >= 0 && ly <= 163.2f)
         {
            float ex = (lx - 336) / 369.6f, ey = ly / 73.44f, d = sqrtf(ex * ex + ey * ey);
            if (d < 0.7f)
            {
               rgbaf w = hexc(0xffffff, 0.28f * (1 - d / 0.7f));
               p = over_f(p, w);
            }
         }
         ((uint32_t *)g_wave.px)[y * g_wave.bw + x] = pack(p);
      }
   gtex_flush(&g_wave);
}



static void warm_shadows(void)
{
   /* every soft shadow the screens draw (radius after spread, blur): see gfx_warm */
   static const float soft[][2] = { { 0, 16 }, { 0, 30 }, { 6, 8 }, { 6, 24 }, { 3, 5 } };
   unsigned i;
   for (i = 0; i < sizeof(soft) / sizeof(soft[0]); i++) gfx_warm(soft[i][0], soft[i][1]);
}

void kit_theme(int i)
{
   int night;
   theme_set(i);
   make_wave();
   /* the cards follow the look: those the theme paints are made again in it */
   night = !g_th->light;
   if (night != art_card_night)
   {
      int g;
      art_card_night = night;
      for (g = 0; g < g_ngames; g++)
         if (art_icon_themed(&g_games[g]))
            g_games[g].icon_img.ver = -1;
   }

   warm_shadows();
}

void kit_remake_icons(void)
{
   /* what an icon is drawn with changed (the title face): make them again */
   int g;
   for (g = 0; g < g_ngames; g++)
      g_games[g].icon_img.ver = -1;
}

void kit_init(void)
{
   int i;
   make_wave();

   warm_shadows();
   for (i = 0; i < XART_COUNT; i++)

   {
      gtex *t = &g_art[i];
      memset(t, 0, sizeof(*t));
      t->px = (void *)xart_table[i].px;
      t->w = xart_table[i].w;
      t->h = xart_table[i].h;
      t->tw = xart_table[i].tw;
      t->th = xart_table[i].th;
      t->bw = xart_table[i].tw;
      t->psm = 3; /* GU_PSM_8888 */
   }
   for (i = 0; i < XWOOD_COUNT; i++)
   {
      gtex *t = &g_wood[i];
      memset(t, 0, sizeof(*t));
      t->px = (void *)xwood_table[i].px;
      t->w = xwood_table[i].w;
      t->h = xwood_table[i].h;
      t->tw = xwood_table[i].tw;
      t->th = xwood_table[i].th;
      t->bw = xwood_table[i].tw;
      t->psm = xwood_table[i].rgba ? 3 : 5;   /* GU_PSM_8888 : GU_PSM_T8 */
      t->clut = (const uint32_t *)xwood_table[i].clut;
   }
}

/* The ground: one colour, and what a frame is cleared to.  Nothing is drawn for it. */
uint32_t kit_clear_colour(void)
{
   return g_th->ground;
}

/* ---- the woodblock: wordmark, moon, the strip of mountains ---- */

void kit_wordmark(int boot, float x, float y, float alpha)
{
   /* the real wordmark in the layers its SVG paints: the letters (coverage, in the SVG's
    * own ink or light fill), then the arc and the rule over them (bake_wood.py) */
   int id = boot ? XWOOD_MARK_BOOT : XWOOD_MARK_TOP, i;
   const gtex *l = &g_wood[id];
   gfx_tex(l, 0, 0, (float)l->w, (float)l->h, x, y, (float)l->w, (float)l->h,
           col_alpha(g_th->light ? XWOOD_MARK_INK : XWOOD_MARK_LIGHT, alpha), 0);
   for (i = 1; i <= xwood_table[id].parts; i++)
   {
      const gtex *r = &g_wood[id + i];
      gfx_tex(r, 0, 0, (float)r->w, (float)r->h, x + xwood_table[id + i].ox, y + xwood_table[id + i].oy,
              (float)r->w, (float)r->h, col_alpha(C_WHITE, alpha), 0);
   }
}


float kit_wordmark_h(int boot)
{
   return (float)g_wood[boot ? XWOOD_MARK_BOOT : XWOOD_MARK_TOP].h;
}

void kit_strip(float bottom)
{
   /* 480x87, already blended with the theme's ground: an opaque quad */
   const gtex *t = &g_wood[g_th->light ? XWOOD_STRIP_DAY : XWOOD_STRIP_NIGHT];
   gfx_tex_opaque(t, 0, 0, (float)t->w, (float)t->h, 0, bottom - t->h, (float)t->w, (float)t->h, 0);
}

void kit_moon(float cx, float cy, float diameter)
{
   if (g_th->moon)
      gfx_disc(cx, cy, diameter / 2, g_th->moon);
}

float kit_badge(float x, float y, int big, int centre)
{
   /* "XMB", an outline in the text colour: Inter 800, letter-spacing .18em, a 1.5 px stroke */
   int face = big ? XF_800_12 : XF_800_10;
   float px = big ? 12 : 10, tr = px * 0.18f, tw = text_wt(face, "XMB", tr);
   float padl = big ? 7 : 5, padr = big ? 4 : 3, pady = big ? 3 : 2, r = big ? 5 : 4;
   float w = 1.5f + padl + tw + padr + 1.5f, h = 1.5f + pady + px + pady + 1.5f;
   if (centre) x -= w / 2;
   gfx_rring(x, y, w, h, r, 1.5f, C_FG);
   gfx_text_n(face, x + 1.5f + padl, y + 1.5f + pady + face_baseline(face, px), "XMB", -1, tr, C_FG);
   return w;
}

uint32_t kit_shadow(uint32_t classic)
{
   /* a drop shadow: black on the dark themes; on paper, ink and a little over half as strong */
   if (!g_th->light)
      return classic;
   return col_alpha(0xFF141028u, (float)(classic >> 24) / 255.0f * 0.55f);
}

uint32_t kit_plate(uint32_t classic)
{
   /* a plate under a label that sits on art: dark with light text, or paper with ink */
   if (!g_th->light)
      return classic;
   return 0xE6F6F0E0u;      /* nine tenths: ink on it keeps its contrast whatever the art */
}

/* the GBAdhoc item in the XMB preview: the XMB shows the app's own logo there */
static void logo_item(float x, float y, float w, float h, float alpha)
{
   const gtex *t = &g_art[XART_LOGO_ITEM];
   gfx_tex(t, 0, 0, (float)t->w, (float)t->h, x, y, w, h, col_alpha(C_WHITE, alpha), w != t->w);
}

/* ---- chrome ---- */

void kit_top(const char *dim, const char *bold)

{
   /* 30 px: wordmark 60 wide at 12, the outline badge, the screen's name in the serif,
    * the right cluster, a hairline under it all */
   char right[96], fb[32];
   int hh, mm, on = jobs_online();
   float x, rx = 468, w, by = face_baseline(XF_500_105, 30);
   kit_wordmark(0, 12, floorf((30 - kit_wordmark_h(0)) / 2 + 0.5f), 1);
   x = 80 + kit_badge(80, 6.5f, 0, 0) + 10;
   gfx_rect(0, 30, SCR_W, 1, C_LINE);
   wall_hm(&hh, &mm);
   snprintf(right, sizeof(right), "%02d:%02d", hh, mm);
   w = text_w(XF_600_105, right);
   gfx_text(XF_600_105, rx - w, by, right, C_FG);
   rx -= w + 8;
   if (g_st.free_bytes >= 0)
   {
      char fr[48];
      fmt_mb(g_st.free_bytes, fb, sizeof(fb));
      snprintf(fr, sizeof(fr), "%s free", fb);
      w = text_w(XF_500_105, fr);
      gfx_text(XF_500_105, rx - w, by, fr, g_st.free_bytes < 1024 * 1024 ? C_BAD_TXT : C_FG3);
      rx -= w + 8;
   }
   {
      const char *nt = on == 1 ? "Wi-Fi" : on < 0 ? "Connecting" : "Offline";
      w = text_w(XF_500_105, nt);
      gfx_text(XF_500_105, rx - w, by, nt, C_FG3);
      rx -= w + 4 + 7;
      gfx_circle(rx + 3.5f, 15, 3.5f, on == 1 ? C_OK : on < 0 ? C_WARN : C_FG4);
   }
   {
      float cy = 1 + face_baseline(XF_M800_15, 30);
      if (dim && dim[0])
      {
         x += gfx_text_ell(XF_M800_15, x, cy, (rx - 12 - x) * 0.55f, dim, C_FG3);
         x += gfx_text(XF_M800_15, x, cy, " \xE2\x80\xBA ", C_FG3);
      }
      if (bold)
         gfx_text_ell(XF_M800_15, x, cy, rx - 12 - x, bold, C_FG);
   }
}


float kit_glyph(int g, float x, float cy, uint32_t col)
{
   if (g <= HG_SQ)
   {
      static const char *sym[4] = { "\xE2\x9C\x95", "\xE2\x97\x8B", "\xE2\x96\xB3", "\xE2\x96\xA1" };
      uint32_t c = col ? col : g_th->cross;
      const xf_face *f = face_get(XF_800_10);
      float w = text_w(XF_800_10, sym[g]);
      gfx_ring(x + 7.5f, cy, 7.5f, 1.5f, c);
      /* the symbol's ink centred in the ring */
      {
         const char *s = sym[g];
         unsigned cp = xf_utf8(&s);
         const xf_glyph *gl = xf_find(f, cp);
         float gy = gl ? cy - (gl->yo + gl->h / 2.0f) : cy + 3;
         float gx = gl ? x + 7.5f - (gl->xo + gl->w / 2.0f) : x + 7.5f - w / 2;
         gfx_text(XF_800_10, gx, gy, sym[g], c);
      }
      return 15;
   }
   {
      const char *t = g == HG_LR ? "L R" : "START";
      uint32_t c = col ? col : g_th->cross;
      float tw = text_wt(XF_800_10, t, 0.4f), w = tw + 10 + 3;
      gfx_rring(x, cy - 7.5f, w, 15, 7, 1.5f, c);
      gfx_text_n(XF_800_10, x + 6.5f, cy + 3.6f, t, -1, 0.4f, c);
      return w;
   }
}

void kit_hints(const hint *h, int n)
{
   int i;
   float x = 12, top = 246;
   gfx_rect(0, top, SCR_W, SCR_H - top, g_th->hint_bg);
   gfx_rect(0, top, SCR_W, 1, g_th->hint_line);
   for (i = 0; i < n; i++)
   {
      float gw = kit_glyph(h[i].g, x, 260, 0);
      x += gw + 5;
      x += gfx_text(XF_600_11, x, 252.5f + face_baseline(XF_600_11, 15), h[i].label, C_FG);
      x += 13;
   }
}

void kit_toast(const char *msg, uint32_t dot, float t)
{
   float k = ease_out(clampf(t / 0.22f, 0, 1)) * clampf((2.4f - t) / 0.2f, 0, 1);   /* in, and out again */
   float y = 248 + (1 - k) * 24;
   {
      /* a pill above the hint bar, centred; it rises 8 px as it fades in, and fades out */
      float tw = text_w(XF_600_11, msg), w, x, a = k;
      if (tw > SCR_W - 24 - 31) tw = SCR_W - 24 - 31;
      w = 12 + 7 + 7 + tw + 12;
      x = floorf((SCR_W - w) / 2);
      y = 214 + (1 - k) * 8;
      gfx_push(0, 0, 1, a);
      gfx_rrect(x, y, w, 24, 12, g_th->toast | 0xFF000000u);
      gfx_text_cover(x, y, w, 24);
      gfx_circle(x + 12 + 3.5f, y + 12, 3.5f, dot);
      gfx_text_ell(XF_600_11, x + 12 + 7 + 7, y + face_baseline(XF_600_11, 24), tw + 0.5f, msg, g_th->toast_fg);
      gfx_pop();
      return;
   }
   gfx_rect(0, y, SCR_W, 24, g_th->toast);
   gfx_text_cover(0, y, SCR_W, 24);            /* the hints under it are not on screen */
   gfx_rect(0, y, SCR_W, 1, 0x0FFFFFFFu);
   gfx_circle(11.5f, y + 11.5f, 3.5f, dot);
   gfx_text_ell(XF_600_115, 20, y + face_baseline(XF_600_115, 24), SCR_W - 32, msg, g_th->toast_fg);
}

float kit_chip_w(const char *text, int dot)
{
   /* 17 high, a 1 px outline: 6 | dot 7 + 5 | text | 7 */
   return 1 + 6 + (dot ? 12 : 0) + text_w(XF_600_105, text) + 7 + 1;
}

float kit_chip_tone(float x, float y, const char *text, uint32_t dot, int tone)
{
   float w = kit_chip_w(text, dot != 0);
   {
      /* a status chip takes its status's soft fill, line and text; any other is panel and ink */
      uint32_t bg = tone == TONE_OK ? g_th->ok_soft : tone == TONE_WARN ? g_th->warn_soft : tone == TONE_BAD ? g_th->bad_soft : C_PANEL;
      uint32_t ln = tone == TONE_OK ? g_th->ok_line : tone == TONE_WARN ? g_th->warn_line : tone == TONE_BAD ? g_th->bad_line : C_LINE2;
      uint32_t fg = tone == TONE_OK ? C_GOOD_TXT : tone == TONE_WARN ? C_LOW_TXT : tone == TONE_BAD ? C_BAD_TXT : C_FG;
      gfx_rrect(x, y, w, 17, 8.5f, bg);
      gfx_rring(x, y, w, 17, 8.5f, 1, ln);
      if (dot)
         gfx_circle(x + 7 + 3.5f, y + 8.5f, 3.5f, dot);
      gfx_text(XF_600_105, x + 7 + (dot ? 12 : 0), y + face_baseline(XF_600_105, 17), text, fg);
      return w;
   }
   gfx_rrect(x, y, w, 16.5f, 5, C_SOFT);
   if (dot)
      gfx_circle(x + 10, y + 8.25f, 3, dot);
   gfx_text(XF_700_105, x + 7 + (dot ? 11 : 0), y + 3 + face_baseline(XF_700_105, 10.5f), text, C_FG2);
   return w;
}

float kit_chip(float x, float y, const char *text, uint32_t dot)
{
   return kit_chip_tone(x, y, text, dot, TONE_NONE);
}

void kit_row_bg(float x, float y, float w, float h, int on)
{
   if (!on)
      return;
   gfx_rrect(x, y, w, h, 7, C_PANEL);
   gfx_rring(x, y, w, h, 7, 2, C_FOCUS);
}

void kit_toggle(float x, float y, int on)
{
   gfx_rrect(x, y, 26, 14, 7, on ? C_OK : g_th->tog_off);
   gfx_circle(x + (on ? 14 : 2) + 5, y + 7, 5, on ? g_th->tog_knob_on : g_th->tog_knob_off);
}

void kit_bar(float x, float y, float w, float frac)
{
   gfx_rrect(x, y, w, 4, 2, g_th->track);
   if (frac > 0)
   {
      gfx_clip(x, y, w * clampf(frac, 0, 1), 4);
      gfx_rrect(x, y, w, 4, 2, C_FG);
      gfx_unclip();
   }
}

void kit_bar_indeterminate(float x, float y, float w)
{
   /* .bar2 b.ind: 40 % wide, translateX -100% <-> 250%, 1.2 s alternate */
   double t = now_s() / 1.2;
   float k = (float)(t - floor(t));
   float p;
   if (((long)floor(t)) & 1) k = 1 - k;
   k = bezier(0.42f, 0, 0.58f, 1, k);
   p = -1.0f + k * 3.5f;
   gfx_rrect(x, y, w, 4, 2, g_th->track);
   gfx_clip(x, y, w, 4);
   gfx_rect(x + p * w * 0.4f, y, w * 0.4f, 4, C_FG);
   gfx_unclip();
}

void kit_spinner(float cx, float cy, float r, uint32_t col)
{
   /* a ring with its top quarter missing, turning once per 0.8 s */
   double t = now_s() / 0.8;
   float a0 = (float)((t - floor(t)) * 2 * 3.14159265);
   int i, seg = 18;
   for (i = 0; i < seg; i++)
   {
      float a = a0 + i * (3.14159265f * 1.5f / seg);
      gfx_circle(cx + cosf(a) * (r - 1), cy + sinf(a) * (r - 1), 1.0f, col);
   }
}

void kit_step_icon(float x, float y, int st)
{
   /* 12 px circle, 2 px border; filled when settled */
   uint32_t c = st == STEP_OK ? C_OK : st == STEP_BAD ? C_BAD : st == STEP_WARN ? C_WARN : C_FG;
   if (st == STEP_PEND)
      kit_spinner(x + 6, y + 6, 6, c);
   else
      gfx_circle(x + 6, y + 6, 6, c);
}

void kit_scrim(float a)
{
   gfx_rect(0, 0, SCR_W, SCR_H, col_alpha(g_th->scrim, a));
   if (a > 0.5f) gfx_text_cover(0, 0, SCR_W, SCR_H);
}

void kit_panel(float x, float y, float w, float h, float pop)
{
   /* the panel colour, a 1 px outline, radius 10, one soft shadow; it rises 10 px as it comes */
   float k = ease_out(clampf(pop, 0, 1));
   float s = 0.97f + 0.03f * k, ty = (1 - k) * 10;
   gfx_push(x + w / 2 * (1 - s), y + ty + h / 2 * (1 - s), s, 1);
   gfx_shadow(0, 0, w, h, 10, 0, 14, 30, -12, g_th->light ? 0x8C141028u : 0xB3000000u);
   gfx_rrect(0, 0, w, h, 10, C_PANEL);
   gfx_rring(0, 0, w, h, 10, 1, C_LINE2);
   gfx_text_cover(0, 0, w, h);
}

void kit_lin(float deg, float w, float h, uint32_t a, uint32_t b, uint32_t *c)
{
   /* CSS linear-gradient(<deg>, a, b) over w x h: its colour at the corners */
   float dx = sinf(deg * 3.14159265f / 180), dy = -cosf(deg * 3.14159265f / 180);
   float len = fabsf(w * dx) + fabsf(h * dy);
   c[0] = col_mix(a, b, ((-w / 2) * dx + (-h / 2) * dy) / len + 0.5f);
   c[1] = col_mix(a, b, ((w / 2) * dx + (-h / 2) * dy) / len + 0.5f);
   c[2] = col_mix(a, b, ((-w / 2) * dx + (h / 2) * dy) / len + 0.5f);
   c[3] = col_mix(a, b, ((w / 2) * dx + (h / 2) * dy) / len + 0.5f);
}

void kit_set_ground(uint32_t c)
{
   g_ground_override = c;
}

uint32_t kit_panel_colour(void)
{
   return C_PANEL;
}

void kit_panel_end(void)
{
   gfx_pop();
}

float kit_button_w(const char *label)
{
   return text_w(XF_700_115, label) + 24 + 2;
}

float kit_button(float x, float y, const char *label, int on, int danger)
{
   float w = kit_button_w(label) + (on ? 21 : 0);
   {
      /* a pill, 24 high in the 26 the layouts leave: an outline; with focus, filled, and the
       * 2-ring around it */
      float by = y + 1 + face_baseline(XF_700_115, 24);
      y += 1;
      if (on)
      {
         /* accent_ink reads on the accent and on the status red alike, in both themes */
         gfx_rring(x - 4, y - 4, w + 8, 32, 16, 2, C_FOCUS);
         gfx_rrect(x, y, w, 24, 12, danger ? C_BAD : C_ACCENT);
         kit_glyph(HG_CROSS, x + 9, y + 12, C_ACCENT_INK);
         gfx_text(XF_700_115, x + 9 + 21, by, label, C_ACCENT_INK);
      }
      else
      {
         gfx_rring(x, y, w, 24, 12, 1, C_LINE2);
         gfx_text(XF_700_115, x + 13, by, label, danger ? C_BAD_TXT : C_FG);
      }
      return w;
   }
   if (on)
   {
      gfx_rrect(x, y, w, 26, 7, danger ? C_BAD : C_ACCENT);
      gfx_rring(x, y, w, 26, 7, 1.5f, danger ? 0xFFFFB3C6u : g_th->accent_edge);
      kit_glyph(HG_CROSS, x + 11.5f, y + 13, danger ? C_WHITE : C_ACCENT_INK);
      gfx_text(XF_700_115, x + 11.5f + 21, y + face_baseline(XF_700_115, 26), label, danger ? C_WHITE : C_ACCENT_INK);
   }
   else
   {
      gfx_rrect(x, y, w, 26, 7, C_SOFT);
      gfx_text(XF_700_115, x + 11.5f, y + face_baseline(XF_700_115, 26), label, C_FG);
   }
   return w;
}

void kit_corners(float x, float y, float w, float h, float r)
{
   gfx_corner_mask(x, y, w, h, r, g_th->ground, g_th->ground, g_th->ground, g_th->ground);
}

/* ---- icons ---- */

static void wrap_slot(gtex *t, const img_slot *s)
{
   int tw = 8, th = 8;
   while (tw < s->w) tw <<= 1;
   while (th < s->h) th <<= 1;
   memset(t, 0, sizeof(*t));
   t->px = s->px;
   t->w = s->w;
   t->h = s->h;
   t->tw = tw;
   t->th = th;
   t->bw = s->w;
   t->psm = 3;
   t->swz = s->swz;

}

void kit_icon(int gi, float x, float y, float w, float h, float radius, float alpha)
{
   const img_slot *s = jobs_icon(gi);
   if (s && s->px)
   {
      gtex t;
      wrap_slot(&t, s);
      gfx_push(0, 0, 1, alpha);
      gfx_rrect(x, y, w, h, radius, C_INK0);         /* .ic0 ground (a fitted icon's margins) */
      gfx_tex(&t, 0, 0, 144, 80, x, y, w, h, col_alpha(C_WHITE, jobs_fade(s)), 1);   /* it fades in as it arrives */
      gfx_pop();
      if (radius >= 1)
      {
         if (g_ground_override)
            gfx_corner_mask(x, y, w, h, radius, g_ground_override, g_ground_override, g_ground_override, g_ground_override);
         else
            kit_corners(x, y, w, h, radius);
      }
   }
   else
      gfx_rrect(x, y, w, h, radius, col_alpha(C_INK0, alpha));
}

/* ---- the XMB preview ---- */

static const char *CAT_ART[6] = { "set", "photo", "music", "video", "game", "net" };

static int cat_art(int i, int big)
{
   static const int small[6] = { XART_CAT_SET_22, XART_CAT_PHOTO_22, XART_CAT_MUSIC_22, XART_CAT_VIDEO_22,
                                 XART_CAT_GAME_22, XART_CAT_NET_22 };
   static const int large[6] = { XART_CAT_SET_34, XART_CAT_PHOTO_34, XART_CAT_MUSIC_34, XART_CAT_VIDEO_34,
                                 XART_CAT_GAME_34, XART_CAT_NET_34 };
   (void)CAT_ART;
   return big ? large[i] : small[i];
}

static void xmb_text_shadowed(int face, float x, float y, const char *s, float maxw, float sa)
{
   gfx_push(0, 0, 1, sa);
   gfx_text_ell(face, x, y + 1, maxw, s, 0xCC000000u);
   gfx_text_ell(face, x + 0.5f, y + 1.5f, maxw, s, 0x55000000u);
   gfx_pop();
   gfx_text_ell(face, x, y, maxw, s, C_WHITE);
}

/* one item of the column: kind 0 = a game icon, 1 = Memory Stick, 2 = GBAdhoc */
static void xmb_item(int kind, int gi, float top, float op, int sel, float t, int arrive, const char *label)
{
   float s = sel ? 1.0f : 0.58f;
   float cx = 24 + 72, cy = top + 40;
   float ix = cx - 72 * s, iy = cy - 40 * s, iw = 144 * s, ih = 80 * s;
   float icon_scale = 1, bright = 0;
   if (sel && arrive)
   {
      /* xa-ic: 1 s after .2 s: scale .94 -> 1.03 (55 %) -> 1, brightness 1.25 -> 1 */
      float k = clampf((t - 0.2f) / 1.0f, 0, 1), e;
      if (k < 0.55f) { e = bezier(0.2f, 0.9f, 0.2f, 1, k / 0.55f); icon_scale = 0.94f + 0.09f * e; bright = 0.25f * (1 - k / 0.55f); }
      else { e = bezier(0.2f, 0.9f, 0.2f, 1, (k - 0.55f) / 0.45f); icon_scale = 1.03f - 0.03f * e; }
      if (t < 0.2f) { icon_scale = 0.94f; bright = 0.25f; }
      ix = cx - 72 * icon_scale;
      iy = cy - 40 * icon_scale;
      iw = 144 * icon_scale;
      ih = 80 * icon_scale;
   }
   gfx_push(0, 0, 1, op);
   /* drop-shadow(0 2px 5px rgba(0,0,0,.7)) */
   if (kind != 1)
      gfx_shadow(ix, iy, iw, ih, 3 * s, 0, 2 * s, 5 * s, 0, 0xB3000000u);
   if (kind == 0)
      kit_icon(gi, ix, iy, iw, ih, 0, 1);
   else if (kind == 1)
   {
      float mw = 58 * s;
      gfx_shadow(cx - mw / 2, iy, mw, ih, 3 * s, 0, 2 * s, 5 * s, 0, 0xB3000000u);
      gfx_rrect(cx - mw / 2, iy, mw, ih, 3 * s, 0xFF1B3F8Au);
      gfx_clip(cx - mw / 2, iy, mw, ih);
      gfx_hgrad(cx - mw / 2 + 1, iy, mw - 2, ih, 0xFF1B3F8Au, 0xFF2F6FD1u);
      gfx_unclip();
   }
   else
   {
      /* GBAdhoc's own entry: its dark plate whatever the theme (it is not ours to repaint) */
      gfx_rrect(ix, iy, iw, ih, 3 * s, g_th->light ? 0xFF0E0E13u : C_INK0);
      logo_item(cx - 52 * s, cy - 19 * s, 104 * s, 38 * s, op);

   }
   if (bright > 0)
      gfx_rrect(ix, iy, iw, ih, 3, col_alpha(C_WHITE, bright * 0.5f));
   gfx_pop();
   if (sel && label)
   {
      float lx = 24 + 144 + 16, la = 1;
      if (arrive)
      {
         float k = clampf((t - 0.6f) / 0.7f, 0, 1);
         lx += 8 * (1 - bezier(0.2f, 0.9f, 0.2f, 1, k));
         la = t < 0.6f ? 1 : 1;
      }
      gfx_push(0, 0, 1, la);
      xmb_text_shadowed(XF_600_16, lx, cy + face_baseline(XF_600_16, 20) - 10, label, 280, 1);
      gfx_pop();
   }
}

void kit_xmb(int gi, float x, float y, float s, int flags, float t, float shift, const int *nb, int nn)
{
   game *g = &g_games[gi];
   const img_slot *pic = (flags & XP_NOBG) ? NULL : jobs_pic(gi);
   int i, hh, mm;
   char clock[8];
   gfx_push(x, y, s, 1);
   gfx_clip(0, 0, SCR_W, SCR_H);
   /* background: PIC1 or the XMB's wave */
   if (!(flags & XP_NOBG) && game_has_pic(g))
   {
      if (g->bg.kind == ART_NONE)
      {
         /* no hero art: the woodblock night plate the entry will get, from the 256-colour
          * copy of it (no decoded PNG in the heap) */
         gfx_tex_opaque(&g_wood[XWOOD_PLATE], 0, 0, SCR_W, SCR_H, 0, 0, SCR_W, SCR_H, 1);
      }
      /* until the picture is there (and while it fades in): the XMB's own wave under it */
      else if (!pic || !pic->px || jobs_fade(pic) < 1)
         gfx_tex_opaque(&g_wave, 0, 0, WAVE_W, WAVE_H, 0, 0, SCR_W, SCR_H, 1);
      if (pic && pic->px)

      {
         gtex pt;
         float k = 1;
         wrap_slot(&pt, pic);
         if (flags & XP_ARRIVE)
            k = 1.04f - 0.04f * bezier(0, 0, 0.58f, 1, clampf(t / 2.4f, 0, 1));
         gfx_push(240 * (1 - k), 136 * (1 - k), k, jobs_fade(pic));   /* it fades in as it arrives */
         gfx_tex_opaque(&pt, 0, 0, (float)pt.w, (float)pt.h, 0, 0, SCR_W, SCR_H, 1);
         gfx_pop();
      }
   }

   else
      gfx_tex_opaque(&g_wave, 0, 0, WAVE_W, WAVE_H, 0, 0, SCR_W, SCR_H, 1);
   /* the category row */

   for (i = 0; i < 6; i++)
   {
      float cx = 96 + (i - 4) * (i < 4 ? 44 : 60);
      int big = i == 4;
      const gtex *a = &g_art[cat_art(i, big)];
      float sz = big ? 34 : 22, top = big ? 18 : 28;
      float op = big ? 1 : 0.6f;
      gfx_push(0, 0, 1, op);
      gfx_tex(a, 0, 0, sz, sz, cx - sz / 2, top + 1, sz, sz, 0x99000000u, 1);
      gfx_tex(a, 0, 0, sz, sz, cx - sz / 2, top, sz, sz, C_WHITE, 1);
      gfx_pop();
      if (big)
      {
         float w = text_w(XF_600_11, "Game");
         xmb_text_shadowed(XF_600_11, cx - w / 2, 54 + face_baseline(XF_600_11, 13.75f), "Game", 80, 1);
      }
   }
   /* clock and battery: right 14, top 10 */
   wall_hm(&hh, &mm);
   snprintf(clock, sizeof(clock), "%02d:%02d", hh, mm);
   {
      float bw = 21, bx = 466 - bw, w = text_w(XF_600_13, clock), by = 10 + face_baseline(XF_600_13, 16.25f);
      xmb_text_shadowed(XF_600_13, bx - 8 - w, by, clock, 80, 1);
      gfx_rring(bx, 12.1f, 21, 12, 2, 1.5f, C_WHITE);
      gfx_rect(bx + 1.5f, 13.6f, 18 * 0.7f, 9, C_WHITE);
   }
   /* the column */
   gfx_push(0, shift * -48, 1, 1);
   {
      static const float tops[5] = { -6, 50, 110, 196, 246 };
      static const float ops[5] = { 0.28f, 0.5f, 1, 0.5f, 0.32f };
      int arrive = (flags & XP_ARRIVE) != 0;
      for (i = 0; i < 5; i++)
      {
         if (i == 2)
            xmb_item(0, gi, tops[i], 1, 1, t, arrive, g->title);
         else if (i == 0)
            xmb_item(1, -1, tops[i], ops[i], 0, t, 0, NULL);
         else if (i == 1)
            xmb_item(2, -1, tops[i], ops[i], 0, t, 0, NULL);
         else
         {
            int k = i - 3;
            if (k < nn && nb[k] >= 0)
               xmb_item(0, nb[k], tops[i], ops[i], 0, t, 0, NULL);
         }
      }
   }
   gfx_pop();
   gfx_unclip();
   gfx_pop();
}
