/* theme.h -- GBAdhoc XMB's colour themes (desktop/ui/brand.css as a C table).
 * Every colour a screen draws with comes from g_th; ui.h maps the C_* names
 * onto it.  Colours are 0xAARRGGBB.  Woodblock (paper, the default) and
 * Woodblock Night are the brand's; Mono and Graphite are the two older dark
 * themes, drawn as they always were.  tools/test_themes.py checks every theme
 * sets every field. */
#ifndef XMBAPP_THEME_H
#define XMBAPP_THEME_H

#include <stdint.h>

enum { TH_WOODBLOCK, TH_NIGHT, TH_MONO, TH_GRAPHITE, TH_COUNT };

typedef struct
{
   const char *id, *name;
   /* ink and text */
   uint32_t ink0, fg, fg2, fg3, fg4;
   uint32_t fg_small;          /* 10-11 px decorative text (tab counts, L/R, chevrons) */
   uint32_t line, line2;
   /* the accent and focus */
   uint32_t accent, accent_ink, accent_text, accent_edge, accent_soft;
   uint32_t sel, focus, focus_in;   /* selected row; 2-ring focus: focus outside, focus_in inside */
   uint32_t cross;             /* the cross glyph in the hint bar */
   /* status */
   uint32_t ok, warn, bad, info;
   uint32_t ok_text, warn_text, warn_text2, bad_text, info_text2;
   uint32_t warn_soft, warn_line, info_soft, info_line;
   /* surfaces */
   uint32_t toast;
   uint32_t app_bg[3];         /* .app: the radial ground, 0 / 42 / 100 % (one colour three times = flat) */
   uint32_t glow_rgb;          /* the glow at the top right, and its alpha */
   float glow_a;
   uint32_t panel_a, panel_b;  /* dialogs: linear-gradient(160deg, a, b) */
   uint32_t strip_fade;        /* the filmstrip's edge fades */
   uint32_t empty_a, empty_b;  /* "None" art tiles */
   uint32_t xmb_bg, xmb_wave[3];   /* the XMB preview with no PIC1 */
   /* what kind of theme it is */
   int light;                  /* dark text on a light ground: shadows are ink, plates over art are paper */
   int serif;                  /* names (screens, games, dialogs) in Shippori Mincho */
   int flat;                   /* the Woodblock kit: hairlines, pills, outline chips, flat dialogs */
   uint32_t moon;              /* the disc behind the wordmark (start-up, an empty library); 0 = none */
   /* colours the dark themes used to give as literals */
   uint32_t scrim, toast_fg;
   uint32_t fg_hi;             /* an action's label (white on the dark themes) */
   uint32_t soft;              /* a neutral fill: keys, a button without focus, chips */
   uint32_t field, track;      /* a text field; a progress bar's track */
   uint32_t tog_off, tog_knob_on, tog_knob_off;
   uint32_t tab_bg, tab_fg, tab_num;   /* the active filter tab */
   uint32_t hint_bg, hint_line;        /* the hint bar and its top edge */
   uint32_t ok_soft, ok_line, bad_soft, bad_line, bad_text2;
   uint32_t ok_fill, on_ok;    /* a badge filled with the ok colour, and the text on it */
} theme_t;

extern const theme_t g_themes[TH_COUNT];
extern const theme_t *g_th;
extern int g_theme;            /* index of g_th */

/* select a theme by index; returns the index used */
int theme_set(int i);
/* "woodblock" -> TH_WOODBLOCK; -1 if unknown (a theme an older release had: the default stays) */
int theme_find(const char *id);

#endif
