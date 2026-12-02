/* theme.c -- the four themes; see theme.h.  Woodblock and Woodblock Night are
 * the brand's tokens (the lobby's light palette, the site's dark ground); Mono
 * and Graphite are desktop/ui/brand.css's, value for value as before. */
#include "theme.h"

#include <string.h>
#include <strings.h>

const theme_t g_themes[TH_COUNT] = {
   /* Woodblock (the default): warm paper, indigo ink, no accent colour: buttons, focus and
    * selection are ink.  A flat ground (nothing to band on the LCD), opaque hairlines,
    * one colour for the hint glyphs.  Text is 4.5:1 or better on the ground and on a panel. */
   { "woodblock", "Woodblock",
     0xFFDFD3B3u, 0xFF25213Bu, 0xFF3F3A58u, 0xFF575270u, 0xFF625D74u,
     0xFF575270u,
     0xFFD3C7A7u, 0xFFB5A782u,
     0xFF2B2649u, 0xFFF8F3E4u, 0xFF25213Bu, 0xFF3A3364u, 0x1725213Bu,
     0x1725213Bu, 0xFF25213Bu, 0xFFF6F0E0u,
     0xFF25213Bu,
     0xFF6F9414u, 0xFFD29A1Cu, 0xFFB93A26u, 0xFF0B7D77u,
     0xFF47620Au, 0xFF7A4F06u, 0xFF5C3B04u, 0xFFA8321Fu, 0xFF07635Eu,
     0xFFF1E0B1u, 0xFFCFAE62u, 0xFFD6E7DFu, 0xFF8DBDB3u,
     0xF525213Bu,
     { 0xFFEBE2CBu, 0xFFEBE2CBu, 0xFFEBE2CBu },
     0xFFFFFFu, 0.0f,
     0xFFF6F0E0u, 0xFFF6F0E0u,
     0xFFEBE2CBu,
     0xFFECE3CCu, 0xFFDFD3B3u,
     0xFF0E1A3Au, { 0xFF2E63C9u, 0xFF163A8Au, 0xFF081433u },
     1, 1, 1, 0xFFF5EED9u,
     0x7525213Bu, 0xFFEBE2CBu,
     0xFF25213Bu, 0xFFF6F0E0u, 0xFFFBF7ECu, 0xFFD3C7A7u,
     0xFFB5A782u, 0xFFFBF7ECu, 0xFFFBF7ECu,
     0xFF25213Bu, 0xFFEBE2CBu, 0xC8EBE2CBu,
     0x00000000u, 0xFFD3C7A7u,
     0xFFDDE5AEu, 0xFFA9BB55u, 0xFFF2D8CBu, 0xFFD99A88u, 0xFFA8321Fu,
     0xFF47620Au, 0xFFF8F3E4u },
   /* Woodblock Night: the GBAdhoc site's dark ground, moon cream as the one light */
   { "night", "Woodblock Night",
     0xFF0E0E13u, 0xFFECEBE4u, 0xFFC9C8CFu, 0xFFA3A2AEu, 0xFF8A8996u,
     0xFFA3A2AEu,
     0xFF2A2A35u, 0xFF3D3C4Cu,
     0xFFEFE6CFu, 0xFF1A1730u, 0xFFEFE6CFu, 0xFFF8F2DFu, 0x1AEFE6CFu,
     0x1AEFE6CFu, 0xFFEFE6CFu, 0xFF0E0E13u,
     0xFFECEBE4u,
     0xFF9BBC0Fu, 0xFFE3B55Au, 0xFFEA5C44u, 0xFF1FB8B0u,
     0xFFBCD84Au, 0xFFE3B55Au, 0xFFF0D49Au, 0xFFF08A76u, 0xFFC8F3F1u,
     0x1CE3B55Au, 0x6BE3B55Au, 0x241FB8B0u, 0x731FB8B0u,
     0xF522222Cu,
     { 0xFF0E0E13u, 0xFF0E0E13u, 0xFF0E0E13u },
     0xFFFFFFu, 0.0f,
     0xFF16161Du, 0xFF16161Du,
     0xFF0E0E13u,
     0xFF1C1C25u, 0xFF16161Du,
     0xFF0E1A3Au, { 0xFF2E63C9u, 0xFF163A8Au, 0xFF081433u },
     0, 1, 1, 0xFF24222Fu,
     0xA8050509u, 0xFFECEBE4u,
     0xFFECEBE4u, 0xFF1C1C25u, 0xFF22222Cu, 0xFF2A2A35u,
     0xFF3D3C4Cu, 0xFF22222Cu, 0xFFA3A2AEu,
     0xFFECEBE4u, 0xFF0E0E13u, 0xC80E0E13u,
     0x00000000u, 0xFF2A2A35u,
     0x219BBC0Fu, 0x809BBC0Fu, 0x1FEA5C44u, 0x73EA5C44u, 0xFFF6B8ABu,
     0xFF9BBC0Fu, 0xFF0E0E13u },
   /* Mono (owner 2026-11-05): true mono black, layered dark greys, off-white text, a soft
    * silver accent; warn is a muted sand, info a cool grey-blue; the XMB badge is an
    * outline (ui.c, ui_kit.c) */
   { "mono", "Mono",
     0xFF0B0B0Cu, 0xFFEEEEECu, 0xFFC6C6C4u, 0xFFA2A2A0u, 0xFF8A8A8Eu,
     0xFFA2A2A0u,
     0x1AFFFFFFu, 0x33FFFFFFu,
     0xFFD6D8DCu, 0xFF0B0B0Cu, 0xFFE4E6EAu, 0xFFF4F5F7u, 0x1FD6D8DCu,
     0x1CFFFFFFu, 0xFFFFFFFFu, 0xFF0B0B0Cu,
     0xFF8FC1EEu,
     0xFF8AC32Au, 0xFFC8B68Eu, 0xFFEF3F6Du, 0xFF8EA4BAu,
     0xFFB7EA5Cu, 0xFFDDCFABu, 0xFFECE3CCu, 0xFFFF8AA8u, 0xFFDBE5EFu,
     0x24C8B68Eu, 0x80C8B68Eu, 0x248EA4BAu, 0x738EA4BAu,
     0xF50D0D0Eu,
     { 0xFF262629u, 0xFF151517u, 0xFF0D0D0Eu },
     0xFFFFFFu, 0.06f,
     0xFF252528u, 0xFF151517u,
     0xFF131315u,
     0xFF2C2C30u, 0xFF18181Au,
     0xFF0E1A3Au, { 0xFF2E63C9u, 0xFF163A8Au, 0xFF081433u },
     0, 0, 0, 0x00000000u,
     0x9E05060Fu, 0xFFEEEEECu,
     0xFFFFFFFFu, 0x14FFFFFFu, 0x59000000u, 0x1AFFFFFFu,
     0x24FFFFFFu, 0xFF0B0B0Cu, 0xFFC6C6C4u,
     0x1FFFFFFFu, 0xFFFFFFFFu, 0xFFC6C6C4u,
     0x8C05060Fu, 0x0FFFFFFFu,
     0x14FFFFFFu, 0x00000000u, 0x29EF3F6Du, 0x73EF3F6Du, 0xFFFFC4D3u,
     0xFF8AC32Au, 0xFF0B0B0Cu },
   /* Graphite: neutral graphite, white focus, the logo's amber accent;
    * warn moves to orange so it is never the accent */
   { "graphite", "Graphite",
     0xFF0A0A0Bu, 0xFFF1F1F0u, 0xFFC8C8C6u, 0xFFA1A19Fu, 0xFF858589u,
     0xFFA1A19Fu,
     0x17FFFFFFu, 0x2EFFFFFFu,
     0xFFF5C518u, 0xFF141004u, 0xFFF7D45Cu, 0xFFFFE596u, 0x24F5C518u,
     0x1AFFFFFFu, 0xFFFFFFFFu, 0xFF0A0A0Bu,
     0xFF8FC1EEu,
     0xFF8AC32Au, 0xFFF2842Bu, 0xFFEF3F6Du, 0xFF1FB5B0u,
     0xFFB7EA5Cu, 0xFFFFB36Bu, 0xFFFFD3A8u, 0xFFFF8AA8u, 0xFFC8F3F1u,
     0x24F2842Bu, 0x80F2842Bu, 0x241FB5B0u, 0x731FB5B0u,
     0xF50E0E0Fu,
     { 0xFF2A2A2Eu, 0xFF171719u, 0xFF0D0D0Eu },
     0xFFFFFFu, 0.07f,
     0xFF28282Cu, 0xFF161618u,
     0xFF141415u,
     0xFF303034u, 0xFF19191Bu,
     0xFF0E1A3Au, { 0xFF2E63C9u, 0xFF163A8Au, 0xFF081433u },
     0, 0, 0, 0x00000000u,
     0x9E05060Fu, 0xFFF1F1F0u,
     0xFFFFFFFFu, 0x14FFFFFFu, 0x59000000u, 0x1AFFFFFFu,
     0x24FFFFFFu, 0xFF0A0A0Bu, 0xFFC8C8C6u,
     0x1FFFFFFFu, 0xFFFFFFFFu, 0xFFC8C8C6u,
     0x8C05060Fu, 0x0FFFFFFFu,
     0x14FFFFFFu, 0x00000000u, 0x29EF3F6Du, 0x73EF3F6Du, 0xFFFFC4D3u,
     0xFF8AC32Au, 0xFF0A0A0Bu },
};

int g_theme = TH_WOODBLOCK;
const theme_t *g_th = &g_themes[TH_WOODBLOCK];

int theme_set(int i)
{
   if (i < 0 || i >= TH_COUNT)
      i = TH_WOODBLOCK;
   g_theme = i;
   g_th = &g_themes[i];
   return i;
}

int theme_find(const char *id)
{
   int i;
   for (i = 0; i < TH_COUNT; i++)
      if (strcasecmp(id, g_themes[i].id) == 0)
         return i;
   return -1;
}
