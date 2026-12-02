/* test_resolve.c -- shared/rom_resolve.h on the host, against model firmwares.
 *
 *   gcc -O2 -Wall -Wextra -I shared -o test_resolve shared/tests/test_resolve.c && ./test_resolve
 *
 * A model card (folders and ROM files, each with its FAT long name and 8.3
 * alias) is listed three ways:
 *   LONG     the firmware hands every long name back in d_name and can stat it
 *            (PPSSPP does; it reports no 8.3 names at all: model PPSSPP)
 *   SHORT    a name with a byte outside ASCII comes back in d_name in another
 *            encoding (Latin-1 here) and does not stat by either long form;
 *            d_private has both names, the long one in UTF-8
 *   D83      such a name comes back in d_name as its 8.3 alias, and
 *            d_private's long name is not UTF-8 either: only the 8.3 name
 *            can match what launch.ini says
 * For every ROM and every model, the name GBAdhoc's own list would open it by
 * is worked out the way GBAdhoc 5.0.0's scan does (rom_scan_dir: folders by
 * d_name, the file by fat_rom_pick), and rom_resolve must give exactly that
 * from each form a launch.ini can have: the long path, the long path with
 * rom8, the 8.3 path alone (entries made by the Windows app 0.2.0-beta.1),
 * and the list's own name (entries made on the PSP). */
#include "rom_resolve.h"
#include <stdio.h>
#include <stdlib.h>

enum { LONG, PPSSPP, SHORT, D83, NMODEL };
static const char *const MODEL[NMODEL] = { "LONG", "PPSSPP", "SHORT", "D83" };

typedef struct { const char *parent, *lname, *sname; int is_dir; } node;

/* parent = the long path of the folder it is in, under the card's root "ms0:" */
static const node CARD[] = {
   { "", "PSP", "PSP", 1 },
   { "PSP", "GAME", "GAME", 1 },
   { "PSP/GAME", "GBAdhoc", "GBADHOC", 1 },
   { "PSP/GAME/GBAdhoc", "roms", "ROMS", 1 },
   { "PSP/GAME/GBAdhoc/roms", "Golden Sun (USA, Europe).gba", "GOLDEN~1.GBA", 0 },
   { "PSP/GAME/GBAdhoc/roms", "Pok\xC3\xA9mon Rojo.gba", "POKMON~1.GBA", 0 },
   { "PSP/GAME/GBAdhoc/roms", "Pok\xC3\xA9mon Verde.gba", "POKMON~2.GBA", 0 },
   { "PSP/GAME/GBAdhoc/roms", "TETRIS.GB", "TETRIS.GB", 0 },
   { "PSP/GAME/GBAdhoc/roms", "Game Boy Advance", "GAMEBO~1", 1 },
   { "PSP/GAME/GBAdhoc/roms/Game Boy Advance", "Pok\xC3\xA9mon - Edici\xC3\xB3n Esmeralda (Spain).gba", "POKMON~1.GBA", 0 },
   { "PSP/GAME/GBAdhoc/roms/Game Boy Advance", "Metroid Fusion (USA).gba", "METROI~1.GBA", 0 },
   { "PSP/GAME/GBAdhoc/roms", "hacks", "HACKS", 1 },
   { "PSP/GAME/GBAdhoc/roms/hacks", "deep", "DEEP", 1 },
   { "PSP/GAME/GBAdhoc/roms/hacks/deep", "Zelda - Kaizo.gbc", "ZELDA-~1.GBC", 0 },
   { "PSP/GAME/GBAdhoc/roms", "Pok\xC3\xA9mon hacks", "POKMON~3", 1 },
   { "PSP/GAME/GBAdhoc/roms/Pok\xC3\xA9mon hacks", "Emerald Kaizo.gba", "EMERAL~1.GBA", 0 },
   { "", "ROMS", "ROMS", 1 },
   { "ROMS", "Pok\xC3\xA9mon Azul.gba", "POKMON~1.GBA", 0 },
};
#define NCARD (sizeof(CARD) / sizeof(CARD[0]))

static int g_model;
static int ascii(const char *s) { for (; *s; s++) if ((unsigned char)*s >= 0x80) return 0; return 1; }

/* the names a firmware model reports for a node */
static void names(const node *n, char *dn, char *ln, char *sn)
{
   const char *s;
   char *o;
   strcpy(ln, n->lname);
   strcpy(sn, n->sname);
   strcpy(dn, n->lname);
   if (g_model == PPSSPP)
      sn[0] = '\0';
   if ((g_model == SHORT || g_model == D83) && !ascii(n->lname))
   {
      /* the long name in Latin-1: C3 A9 -> E9, C3 B3 -> F3 */
      char l1[256];
      for (s = n->lname, o = l1; *s; s++)
         if ((unsigned char)*s == 0xC3 && s[1])
            *o++ = (char)((unsigned char)*++s + 0x40);
         else
            *o++ = *s;
      *o = '\0';
      if (g_model == SHORT)
         strcpy(dn, l1);
      else
      {
         strcpy(dn, n->sname);
         strcpy(ln, l1);
      }
   }
}

/* does `name` open the node in this model: its 8.3 alias (not in PPSSPP),
 * its long name when that is ASCII or the model stats long names */
static int opens_as(const node *n, const char *name)
{
   if (g_model != PPSSPP && rr_name_eq(name, n->sname))
      return 1;
   if (rr_name_eq(name, n->lname))
      return ascii(n->lname) || g_model == LONG || g_model == PPSSPP;
   return 0;
}

/* a path under "ms0:" -> the node, walking by names that open; NULL = no such path */
static const node *walk(const char *path)
{
   char parent[512] = "", part[256];
   const node *hit = NULL;
   const char *p = path;
   if (strncmp(p, "ms0:", 4) != 0)
      return NULL;
   p += 4;
   while (*p == '/') p++;
   if (!*p)
      return NULL;
   while (*p)
   {
      const char *e = strchr(p, '/');
      size_t n = e ? (size_t)(e - p) : strlen(p), i;
      memcpy(part, p, n);
      part[n] = '\0';
      p = e ? e + 1 : p + n;
      hit = NULL;
      for (i = 0; i < NCARD && !hit; i++)
         if (strcmp(CARD[i].parent, parent) == 0 && opens_as(&CARD[i], part))
            hit = &CARD[i];
      if (!hit)
         return NULL;
      if (parent[0]) strcat(parent, "/");
      strcat(parent, hit->lname);
   }
   return hit;
}

/* ---- the file-system table ---- */
static char it_dir[512];
static size_t it_i;
static char it_dn[256], it_ln[256], it_sn[16];
static int it_open;

static int fs_exists(void *c, const char *path) { (void)c; return walk(path) != NULL; }

static int fs_open(void *c, const char *dir)
{
   size_t l = strlen(dir);
   (void)c;
   if (it_open) { printf("FAIL: a folder was left open\n"); exit(1); }
   if (strcmp(dir, "ms0:/") == 0)
      it_dir[0] = '\0';
   else
   {
      const node *n = walk(dir);
      if (!n || !n->is_dir || (l && dir[l - 1] == '/'))
         return -1;
      snprintf(it_dir, sizeof(it_dir), "%s%s%s", n->parent, n->parent[0] ? "/" : "", n->lname);
   }
   it_i = 0;
   it_open = 1;
   return 0;
}

static int fs_next(void *c, rr_ent *e)
{
   (void)c;
   for (; it_i < NCARD; it_i++)
      if (strcmp(CARD[it_i].parent, it_dir) == 0)
      {
         names(&CARD[it_i], it_dn, it_ln, it_sn);
         e->d_name = it_dn;
         e->long_name = it_ln;
         e->short_name = it_sn;
         e->is_dir = CARD[it_i].is_dir;
         it_i++;
         return 1;
      }
   return 0;
}

static void fs_close(void *c) { (void)c; it_open = 0; }

static const rr_fs FS = { NULL, fs_open, fs_next, fs_close, fs_exists };

/* ---- GBAdhoc 5.0.0's own scan (psp/ui_psp.c rom_scan_dir), on the model ---- */
typedef struct { const char *dir; } scan_ctx;
static int scan_opens(const char *name, void *ctx)
{
   char p[600];
   snprintf(p, sizeof(p), "%s/%s", ((scan_ctx *)ctx)->dir, name);
   return walk(p) != NULL;
}

/* the list's name for the node at long path `lpath` under `base_l` (a long path under ms0:) */
static void list_name(const char *base_l, const char *lrel, char *out)
{
   char parent[512], dir[600], part[256], dn[256], ln[256], sn[16];
   const char *p = lrel;
   size_t i;
   out[0] = '\0';
   snprintf(parent, sizeof(parent), "%s", base_l);
   snprintf(dir, sizeof(dir), "ms0:%s%s", base_l[0] ? "/" : "", base_l);
   while (*p)
   {
      const char *e = strchr(p, '/'), *pick = NULL, *show = NULL;
      size_t n = e ? (size_t)(e - p) : strlen(p);
      const node *hit = NULL;
      scan_ctx sc;
      memcpy(part, p, n);
      part[n] = '\0';
      p = e ? e + 1 : p + n;
      for (i = 0; i < NCARD && !hit; i++)
         if (strcmp(CARD[i].parent, parent) == 0 && strcmp(CARD[i].lname, part) == 0)
            hit = &CARD[i];
      names(hit, dn, ln, sn);
      sc.dir = dir;
      if (hit->is_dir)
         pick = dn;
      else
         fat_rom_pick(dn, ln, sn, rr_is_rom, scan_opens, &sc, &pick, &show);
      if (out[0]) strcat(out, "/");
      strcat(out, pick);
      if (parent[0]) strcat(parent, "/");
      strcat(parent, hit->lname);
      strcat(dir, "/");
      strcat(dir, pick);
   }
}

static int fails, checks;
static void expect(const char *what, const char *base, const char *rel, const char *rel8, const char *want)
{
   char got[320];
   int rc = rom_resolve(&FS, base, rel, rel8, got, sizeof(got));
   checks++;
   if ((want && (rc != 0 || strcmp(got, want) != 0)) || (!want && (rc == 0 || got[0])))
   {
      printf("FAIL [%s] %s: rom=%s rom8=%s -> rc %d \"%s\", want %s%s%s\n", MODEL[g_model], what, rel, rel8 ? rel8 : "-",
             rc, got, want ? "\"" : "", want ? want : "not found", want ? "\"" : "");
      fails++;
   }
}

int main(void)
{
   static const char ROMS[] = "PSP/GAME/GBAdhoc/roms";
   size_t i;
   for (g_model = 0; g_model < NMODEL; g_model++)
   {
      for (i = 0; i < NCARD; i++)
      {
         const node *n = &CARD[i];
         char lrel[512], srel[512], want[512], under[512];
         const char *p;
         size_t k;
         if (n->is_dir || strncmp(n->parent, ROMS, sizeof(ROMS) - 1) != 0)
            continue;
         /* the long path and the 8.3 path under roms/ */
         snprintf(under, sizeof(under), "%s", n->parent + sizeof(ROMS) - 1);
         p = under[0] == '/' ? under + 1 : under;
         snprintf(lrel, sizeof(lrel), "%s%s%s", p, p[0] ? "/" : "", n->lname);
         srel[0] = '\0';
         {
            /* each folder's alias, from the card */
            char acc[512];
            const char *q = p;
            snprintf(acc, sizeof(acc), "%s", ROMS);
            while (*q)
            {
               const char *e = strchr(q, '/');
               size_t len = e ? (size_t)(e - q) : strlen(q);
               char part[256];
               memcpy(part, q, len);
               part[len] = '\0';
               for (k = 0; k < NCARD; k++)
                  if (strcmp(CARD[k].parent, acc) == 0 && strcmp(CARD[k].lname, part) == 0)
                  {
                     strcat(srel, CARD[k].sname);
                     strcat(srel, "/");
                  }
               strcat(acc, "/");
               strcat(acc, part);
               q = e ? e + 1 : q + len;
            }
            strcat(srel, n->sname);
         }
         list_name(ROMS, lrel, want);
         {
            /* A folder whose d_name does not open is one GBAdhoc's scan cannot enter:
             * the game is not in its list at all, so there is no list name to equal.
             * The entry must still start it: the resolved path has to open. */
            char full[700], got[320];
            snprintf(full, sizeof(full), "ms0:/%s/%s", ROMS, want);
            if (!walk(full))
            {
               int rc = rom_resolve(&FS, "ms0:/PSP/GAME/GBAdhoc/roms", lrel, srel, got, sizeof(got));
               snprintf(full, sizeof(full), "ms0:/%s/%s", ROMS, got);
               checks++;
               if (rc != 0 || !walk(full))
               {
                  printf("FAIL [%s] a ROM the list cannot reach must still open: %s -> rc %d \"%s\"\n", MODEL[g_model], lrel, rc, got);
                  fails++;
               }
               continue;
            }
         }
         expect("the long path", "ms0:/PSP/GAME/GBAdhoc/roms", lrel, NULL, g_model == D83 && !ascii(lrel) ? NULL : want);
         expect("the long path + rom8", "ms0:/PSP/GAME/GBAdhoc/roms", lrel, srel, want);
         expect("the list's own name", "ms0:/PSP/GAME/GBAdhoc/roms", want, NULL, want);
         if (g_model != PPSSPP)       /* PPSSPP has no 8.3 names to be given */
            expect("the 8.3 path alone", "ms0:/PSP/GAME/GBAdhoc/roms", srel, NULL, want);
      }
      /* what the audit found: every folder shortened, the ASCII ones too */
      if (g_model == LONG)
         expect("0.2.0-beta.1's 8.3 path, a firmware that stats long names", "ms0:/PSP/GAME/GBAdhoc/roms",
                "GAMEBO~1/POKMON~1.GBA", NULL, "Game Boy Advance/Pok\xC3\xA9mon - Edici\xC3\xB3n Esmeralda (Spain).gba");
      if (g_model == SHORT)
      {
         expect("the same, a firmware that does not", "ms0:/PSP/GAME/GBAdhoc/roms",
                "GAMEBO~1/POKMON~1.GBA", NULL, "Game Boy Advance/POKMON~1.GBA");
         expect("two names with one stem: rom8 picks the file", "ms0:/PSP/GAME/GBAdhoc/roms",
                "Pok\xC3\xA9mon Verde.gba", "POKMON~2.GBA", "POKMON~2.GBA");
         expect("a folder that does not open by its d_name: its 8.3 name", "ms0:/PSP/GAME/GBAdhoc/roms",
                "Pok\xC3\xA9mon hacks/Emerald Kaizo.gba", "POKMON~3/EMERAL~1.GBA", "POKMON~3/Emerald Kaizo.gba");
      }
      expect("letters in another case", "ms0:/PSP/GAME/GBAdhoc/roms", "HACKS/DEEP/zelda - kaizo.GBC", NULL, "hacks/deep/Zelda - Kaizo.gbc");
      expect("a ROM outside roms/, by its whole path", "ms0:", "ROMS/Pok\xC3\xA9mon Azul.gba", "ROMS/POKMON~1.GBA",
             g_model == LONG || g_model == PPSSPP ? "ROMS/Pok\xC3\xA9mon Azul.gba" : "ROMS/POKMON~1.GBA");
      expect("a ROM that is not there", "ms0:/PSP/GAME/GBAdhoc/roms", "Gone (USA).gba", NULL, NULL);
      expect("a folder that is not there", "ms0:/PSP/GAME/GBAdhoc/roms", "nowhere/Golden Sun (USA, Europe).gba", NULL, NULL);
      expect("a folder named where a ROM is wanted", "ms0:/PSP/GAME/GBAdhoc/roms", "hacks", NULL, NULL);
      expect("a ROM named where a folder is wanted", "ms0:/PSP/GAME/GBAdhoc/roms", "TETRIS.GB/x.gba", NULL, NULL);
      expect("an empty part", "ms0:/PSP/GAME/GBAdhoc/roms", "hacks//deep/Zelda - Kaizo.gbc", NULL, NULL);
      {
         char got[8];
         checks++;
         if (rom_resolve(&FS, "ms0:/PSP/GAME/GBAdhoc/roms", "Golden Sun (USA, Europe).gba", NULL, got, sizeof(got)) == 0 || got[0])
         {
            printf("FAIL [%s] a result that does not fit is refused\n", MODEL[g_model]);
            fails++;
         }
      }
   }
   printf("%s: rom_resolve, %d checks on %d model firmwares, %d failed\n", fails ? "FAILED" : "ok", checks, NMODEL, fails);
   return fails != 0;
}
