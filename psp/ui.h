/* ui.h -- GBAdhoc XMB's screens (design A: psp.js and psp.css of the design).
 * ui_kit.c draws the pieces every screen shares; ui.c holds the screens,
 * the dialogs and the input. */
#ifndef XMBAPP_UI_H
#define XMBAPP_UI_H

#include "gfx.h"
#include "model.h"
#include "gen/xmb_font_ids.h"

/* design tokens (brand.css): the current theme's (theme.h) */
#include "theme.h"
#define C_INK0 (g_th->ink0)
#define C_FG (g_th->fg)
#define C_FG2 (g_th->fg2)
#define C_FG3 (g_th->fg3)
#define C_FG4 (g_th->fg4)
#define C_FG_SMALL (g_th->fg_small)
#define C_ACCENT (g_th->accent)
#define C_ACCENT_INK (g_th->accent_ink)
#define C_FOCUS (g_th->focus)
#define C_FOCUS_IN (g_th->focus_in)
#define C_OK (g_th->ok)
#define C_WARN (g_th->warn)
#define C_BAD (g_th->bad)
#define C_INFO (g_th->info)
#define C_WHITE 0xFFFFFFFFu
#define C_LINE (g_th->line)
#define C_LINE2 (g_th->line2)
#define C_GOOD_TXT (g_th->ok_text)
#define C_LOW_TXT (g_th->warn_text)
#define C_BAD_TXT (g_th->bad_text)
#define C_PEND_TXT (g_th->accent_text)
#define C_PANEL (g_th->panel_a)
#define C_SOFT (g_th->soft)
#define C_HI (g_th->fg_hi)
/* a name's face: Shippori Mincho in the Woodblock themes, Inter in the others */
#define NAME_FACE(mincho, inter) (g_th->serif ? (mincho) : (inter))

enum { K_UP = 1, K_DOWN, K_LEFT, K_RIGHT, K_CROSS, K_CIRCLE, K_TRI, K_SQ, K_L, K_R, K_START, K_SELECT };

/* hint glyph kinds */
enum { HG_CROSS, HG_CIRCLE, HG_TRI, HG_SQ, HG_LR, HG_START };
typedef struct { int g; const char *label; } hint;

void kit_init(void);
void kit_background(void);                 /* the app's ground */
uint32_t kit_clear_colour(void);
void kit_top(const char *crumb_dim, const char *crumb_bold);
void kit_hints(const hint *h, int n);
void kit_toast(const char *msg, uint32_t dot, float t);   /* t = seconds shown */
float kit_glyph(int g, float x, float cy, uint32_t col);  /* returns width */
float kit_chip(float x, float y, const char *text, uint32_t dot);   /* returns width */
/* a status chip: in the Woodblock themes its fill, outline and text are the status's */
enum { TONE_NONE, TONE_OK, TONE_WARN, TONE_BAD };
float kit_chip_tone(float x, float y, const char *text, uint32_t dot, int tone);
float kit_chip_w(const char *text, int dot);
void kit_row_bg(float x, float y, float w, float h, int on);
void kit_toggle(float x, float y, int on);
void kit_bar(float x, float y, float w, float frac);
void kit_bar_indeterminate(float x, float y, float w);
void kit_spinner(float cx, float cy, float r, uint32_t col);
void kit_step_icon(float x, float y, int st);
/* panel frame: returns content box via *cx,*cy,*cw; pop = 0..1 entrance */
void kit_panel(float x, float y, float w, float h, float pop);   /* pushes: content at (0,0) */
void kit_panel_end(void);
float kit_button(float x, float y, const char *label, int on, int danger);   /* returns width */
float kit_button_w(const char *label);
void kit_scrim(float a);
/* the GBAdhoc logo (baked) */
void kit_logo(int which, float x, float y, float w, float h, float alpha);
enum { LOGO_TOP, LOGO_BOOT, LOGO_ITEM };
/* the Woodblock themes' pieces: the wordmark from its SVG (boot: 204 px wide, else 60), the
 * moon disc, the strip of mountains (480x87, its foot at `bottom`), the outline "XMB" badge
 * (returns its width; centre: x is its middle) */
void kit_wordmark(int boot, float x, float y, float alpha);
float kit_wordmark_h(int boot);
void kit_moon(float cx, float cy, float diameter);
void kit_strip(float bottom);
float kit_badge(float x, float y, int big, int centre);
/* a drop shadow's colour, and a label plate's over art, for the theme (given the dark themes') */
uint32_t kit_shadow(uint32_t classic);
uint32_t kit_plate(uint32_t classic);

/* the ICON0 of a game (or the title card while it is made) at any size */
void kit_icon(int game, float x, float y, float w, float h, float radius, float alpha);
/* the faithful XMB preview of game `gi` at (x,y) scaled by s (1 = 480x272).
 * flags: XP_NOBG (hide the background), XP_ARRIVE (the arrival motion,
 * t = seconds since it started); shift = the column moved up/down by items */
enum { XP_NOBG = 1, XP_ARRIVE = 2 };
void kit_xmb(int gi, float x, float y, float s, int flags, float t, float shift, const int *neighbours, int nn);
/* page-ground colour at a screen point (for rounding a frame's corners) */
uint32_t kit_ground_at(int x, int y);
void kit_corners(float x, float y, float w, float h, float r);
void kit_lin(float deg, float w, float h, uint32_t a, uint32_t b, uint32_t *c);
void kit_set_ground(uint32_t c);   /* rounded images corner colour; 0 = the page */
uint32_t kit_panel_colour(void);
/* switch theme: rebuilds the grounds */
void kit_theme(int i);
/* every game's icon is composed again (the title face changed) */
void kit_remake_icons(void);

#endif
