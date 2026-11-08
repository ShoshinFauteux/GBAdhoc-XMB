/* test_paths.c -- xw_core's PSP/GAME rules for Categories Lite (GitHub issue #1), on the
 * host: which folders are looked inside, a path's category, the entry folder names allowed
 * and their length in a category, GBAdhoc's own path limit, and xw_infer one category down.
 *   gcc -I shared -o t shared/tests/test_paths.c shared/xw_core.c -lm && ./t WORKDIR
 * WORKDIR is an empty folder the test may write a fake card into. */
#include "xw_core.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;

static void ok(int cond, const char *what)
{
   printf("%s %s\n", cond ? "  ok  " : "  FAIL", what);
   fails += !cond;
}

static void streq(const char *got, const char *want, const char *what)
{
   char m[512];
   snprintf(m, sizeof(m), "%s: \"%s\" (want \"%s\")", what, got, want);
   ok(strcmp(got, want) == 0, m);
}

/* xw_folder_unique's `taken`: the names in a NULL-ended list, any case (FAT) */
static int in_list(const char *folder, void *ctx)
{
   const char **l = (const char **)ctx;
   for (; *l; l++)
   {
      const char *a = *l, *b = folder;
      while (*a && *b && ((*a | 32) == (*b | 32)))
         a++, b++;
      if (!*a && !*b)
         return 1;
   }
   return 0;
}

static int all_taken(const char *folder, void *ctx)
{
   (void)folder;
   (*(int *)ctx)++;
   return 1;
}

static void touch(const char *p)
{
   FILE *f = fopen(p, "wb");
   if (f)
      fclose(f);
}

int main(int argc, char **argv)
{
   char out[512], root[512], gb[512], rel[512], p[1024];
   const char *w = argc > 1 ? argv[1] : "/tmp/xw_paths";

   printf("== xw_is_container: Categories Lite's categories, in every mode\n");
   ok(xw_is_container("CAT_Emulators", 0), "CAT_ prefix, not a game");
   ok(xw_is_container("CAT_Emulators", 1), "CAT_ prefix, even with an EBOOT (the plugin skips the test)");
   ok(xw_is_container("cat_emus", 1), "cat_ in any case");
   ok(xw_is_container("CAT_01Emus", 0), "sorted (CAT_XX)");
   ok(xw_is_container("Emulators", 0), "no prefix: a folder that is not a game");
   ok(xw_is_container("01Emus", 0), "no prefix, sorted (XX)");
   ok(!xw_is_container("GBAdhoc", 1), "a game folder (GBAdhoc, an entry) is never looked inside");
   ok(!xw_is_container(".hidden", 0), "a dot folder");
   ok(!xw_is_container("CATALOG", 1), "CATALOG with an EBOOT is a game, not CAT_");

   printf("== xw_category_of\n");
   xw_category_of("PSP/GAME/GBAdhoc", out, sizeof(out));         streq(out, "", "PSP/GAME/GBAdhoc");
   xw_category_of("PSP/GAME/CAT_Emu/GBAdhoc", out, sizeof(out)); streq(out, "CAT_Emu", "PSP/GAME/CAT_Emu/GBAdhoc");
   xw_category_of("psp/game/Emulators/GBAdhoc", out, sizeof(out)); streq(out, "Emulators", "psp/game/Emulators/GBAdhoc");
   xw_category_of("CAT_GBA/XMB_x", out, sizeof(out));            streq(out, "CAT_GBA", "CAT_GBA/XMB_x");
   xw_category_of("XMB_x", out, sizeof(out));                    streq(out, "", "XMB_x");
   xw_category_of("PSP/GAME/A/B/C", out, sizeof(out));           streq(out, "", "three deep is no category");

   printf("== xw_folder_cap: <category>/<name> in 30 characters (folder mode)\n");
   ok(xw_folder_cap("") == 32, "top of PSP/GAME: 32, as before");
   ok(xw_folder_cap("CAT_GBA") == 23, "CAT_GBA: 23");
   ok(xw_folder_cap("CAT_01Pokemon") == 17, "CAT_01Pokemon: 17");
   ok(xw_folder_cap("CAT_Game Boy Advance") == 10, "CAT_Game Boy Advance: 10");
   ok(xw_folder_cap("CAT_A very long category name") == 8, "never below 8");
   ok(xw_folder_cap_n(0) == 32 && xw_folder_cap_n(7) == 23 && xw_folder_cap_n(40) == 8,
      "by the long name's bytes (the PSP app may hold the 8.3 name): the same rule");
   ok(xw_folder_cap_n(strlen("\xC3\x89mulateurs")) == 19, "\"\xC3\x89mulateurs\" counts 11 bytes: 19 (the 8.3 EMULAT~1 would give 22)");

   printf("== xw_folder_ok\n");
   ok(xw_folder_ok("XMB_Pokemon_Emerald") == 0, "a name");
   ok(xw_folder_ok("CAT_GBA/XMB_Pokemon_Emerald") == 0, "category/name");
   ok(xw_folder_ok("CAT_Game Boy/XMB_x") == 0, "a category with a space");
   ok(xw_folder_ok("a/b/c") != 0, "two levels refused");
   ok(xw_folder_ok("../x") != 0, ".. refused");
   ok(xw_folder_ok("CAT_x/..") != 0, "/.. refused");
   ok(xw_folder_ok("/x") != 0, "a leading / refused");
   ok(xw_folder_ok("x/") != 0, "a trailing / refused");
   ok(xw_folder_ok("a\\b") != 0, "a backslash refused");
   ok(xw_folder_ok("") != 0, "empty refused");
   ok(xw_folder_ok("CAT_X/...") != 0, "a part of dots only refused");
   ok(xw_folder_ok(".hidden") != 0 && xw_folder_ok("CAT_x/.y") != 0, "a part starting with . refused (the walks pass over it)");
   ok(xw_folder_ok("x.") != 0 && xw_folder_ok("CAT_x /y") != 0 && xw_folder_ok(" x") != 0,
      "a part ending in . or a space, or starting with a space, refused (FAT trims them)");
   ok(xw_folder_ok("CAT_x.y/XMB_a.b") == 0, "a dot inside a part is fine");

   printf("== xw_folder_unique: a new entry's folder, never one that is there\n");
   {
      static const char *none[] = { NULL };
      static const char *nfs[] = { "CAT_Emulators/XMB_Need_for_Spee", NULL };
      static const char *nfs2[] = { "cat_emulators/xmb_need_for_spee", "CAT_Emulators/XMB_Need_for_Sp_2", NULL };
      static const char *top[] = { "XMB_Golden_Sun", NULL };
      static char names[XW_FOLDER_SUFFIX_MAX + 1][64];
      static const char *first19[XW_FOLDER_SUFFIX_MAX + 1];
      int k, calls = 0;
      ok(xw_folder_unique("CAT_Emulators", "XMB_Need_for_Spee", 17, in_list, none, out, sizeof(out)) == 0, "free: 0");
      streq(out, "CAT_Emulators/XMB_Need_for_Spee", "  the name itself");
      ok(xw_folder_unique("CAT_Emulators", "XMB_Need_for_Spee", 17, in_list, nfs, out, sizeof(out)) == 0, "another game's entry there: 0");
      streq(out, "CAT_Emulators/XMB_Need_for_Sp_2", "  _2, cut to 17 with the suffix kept");
      ok(xw_folder_unique("CAT_Emulators", "XMB_Need_for_Spee", 17, in_list, nfs2, out, sizeof(out)) == 0, "the name (other case) and _2 there");
      streq(out, "CAT_Emulators/XMB_Need_for_Sp_3", "  _3");
      ok(xw_folder_unique("", "XMB_Golden_Sun", 40, in_list, top, out, sizeof(out)) == 0, "the top: another program's folder of that name");
      streq(out, "XMB_Golden_Sun_2", "  _2 added, nothing cut");
      ok(xw_folder_unique(NULL, "XMB_Need_for_Speed_Carbon_Ow", 40, in_list, none, out, sizeof(out)) == 0 &&
         !strcmp(out, "XMB_Need_for_Speed_Carbon_Ow"), "the top, NULL category: as before (28 characters, uncut)");
      ok(xw_folder_unique("CAT_Game Boy Advance Hacks", "Pokemon_Hack_01", 8, in_list, none, out, sizeof(out)) == 0, "cap 8");
      streq(out, "CAT_Game Boy Advance Hacks/Pokemon", "  cut to 8, no '_' left at the end");
      /* the PSP app stopped at _19 and then wrote into it (verifier r2, N1): the 20th is _20 */
      for (k = 1; k <= 19; k++)
      {
         if (k == 1)
            snprintf(names[k - 1], sizeof(names[0]), "C/Pokemon");
         else
            snprintf(names[k - 1], sizeof(names[0]), "C/Poke%s_%d", k < 10 ? "mo" : "m", k);
         first19[k - 1] = names[k - 1];
      }
      first19[19] = NULL;
      ok(xw_folder_unique("C", "Pokemon_Hack_20", 8, in_list, first19, out, sizeof(out)) == 0, "the name and _2.._19 there: 0");
      streq(out, "C/Pokem_20", "  _20 (not _19, another game's entry)");
      ok(xw_folder_unique("C", "Pokemon_Hack_99", 8, all_taken, &calls, out, sizeof(out)) != 0 && !out[0],
         "every name taken: -1, nothing to write into");
      ok(calls == XW_FOLDER_SUFFIX_MAX, "  the name and _2.._99 each looked at once");
      ok(xw_folder_unique("CAT_x", "XMB_y", 40, in_list, none, out, 8) != 0, "too long for out: -1");
      ok(xw_folder_unique("CAT_x", "", 40, in_list, none, out, sizeof(out)) != 0, "no name: -1");
   }

   printf("== xw_gbadhoc_path_ok: GBAdhoc's own folder in 128 bytes\n");
   ok(xw_gbadhoc_path_ok("PSP/GAME/CAT_Emulators/GBAdhoc"), "a category install");
   memset(p, 'a', 122); memcpy(p, "PSP/GAME/", 9); p[122] = 0;          /* 5 + 122 = 127 */
   ok(xw_gbadhoc_path_ok(p), "127 with ms0:/ fits");
   p[122] = 'a'; p[123] = 0;
   ok(!xw_gbadhoc_path_ok(p), "128 does not");

   printf("== xw_infer one category down\n");
   snprintf(p, sizeof(p), "mkdir -p '%s/card/PSP/GAME/SOMEGAME/GBAdhoc/roms' '%s/card/PSP/GAME/CAT_X/GBAdhoc/roms'", w, w);
   if (system(p) != 0)
      return 2;
   snprintf(p, sizeof(p), "%s/card/PSP/GAME/SOMEGAME/EBOOT.PBP", w);
   touch(p);
   snprintf(p, sizeof(p), "%s/card/PSP/GAME/CAT_X/EBOOT.PBP", w);
   touch(p);
   snprintf(p, sizeof(p), "%s/card/PSP/GAME/GBAdhoc/roms/sub/Game.gba", w);
   ok(xw_infer(p, root, sizeof(root), gb, sizeof(gb), rel, sizeof(rel)) == 0, "top-level install");
   streq(gb, "PSP/GAME/GBAdhoc", "  gbadhoc");
   streq(rel, "sub/Game.gba", "  rom");
   snprintf(p, sizeof(p), "%s/card/PSP/GAME/CAT_Emu/GBAdhoc/roms/Game.gba", w);
   ok(xw_infer(p, root, sizeof(root), gb, sizeof(gb), rel, sizeof(rel)) == 0, "CAT_Emu/GBAdhoc");
   streq(gb, "PSP/GAME/CAT_Emu/GBAdhoc", "  gbadhoc");
   snprintf(p, sizeof(p), "%s\\card\\PSP\\GAME\\Emulators\\GBAdhoc\\roms\\GBA\\Game.gba", w);
   ok(xw_infer(p, root, sizeof(root), gb, sizeof(gb), rel, sizeof(rel)) == 0, "Emulators\\GBAdhoc (backslashes)");
   streq(gb, "PSP/GAME/Emulators/GBAdhoc", "  gbadhoc");
   streq(rel, "GBA/Game.gba", "  rom");
   snprintf(p, sizeof(p), "%s/card/PSP/GAME/CAT_X/GBAdhoc/roms/Game.gba", w);
   ok(xw_infer(p, root, sizeof(root), gb, sizeof(gb), rel, sizeof(rel)) == 0, "CAT_X with an EBOOT is still a category");
   snprintf(p, sizeof(p), "%s/card/PSP/GAME/SOMEGAME/GBAdhoc/roms/Game.gba", w);
   ok(xw_infer(p, root, sizeof(root), gb, sizeof(gb), rel, sizeof(rel)) != 0, "inside a game folder: refused");
   snprintf(p, sizeof(p), "%s/card/PSP/GAME/A/B/GBAdhoc/roms/Game.gba", w);
   ok(xw_infer(p, root, sizeof(root), gb, sizeof(gb), rel, sizeof(rel)) != 0, "two folders down: refused");

   printf("%s\n", fails ? "FAILED" : "ALL PASS");
   return fails ? 1 : 0;
}
