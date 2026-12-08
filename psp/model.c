/* model.c -- see model.h. */
#include "model.h"
#include "theme.h"

#include <pspkernel.h>
#include <pspiofilemgr.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "util.h"
#include "art.h"
#include "labtest.h"
#include "../shared/text_fold.h"
#include "../shared/rom_resolve.h"
#include "../shared/xw_core.h"

game g_games[MAX_GAMES];
int g_ngames;
entry_t g_entries[MAX_ENTRIES];
int g_nentries;
storage_t g_st;
/* new installs: Woodblock.  A saved theme this release does not have (Mono, Graphite,
 * Slate, Teal, Classic) is not found, so the default stays */
prefs_t g_prefs = { .prefer_own = 1, .heroes = 1, .keep_art = 1, .theme = TH_WOODBLOCK, .icon_serif = 1, .wood_pic1 = 1 };
int g_scan_ver;

/* ---- status ---- */

int game_has_pic(const game *g)
{
   return g->bg.kind != ART_NONE || g_prefs.wood_pic1;
}

int game_has_icon(const game *g)
{
   return g->icon.kind != ART_NONE || (g->fit != FIT_FIT && g->bg.kind != ART_NONE);
}

int game_status(const game *g)
{
   if (g->entry >= 0 && g_entries[g->entry].game < 0)
      return ST_MISSING;
   if (!g->m.recognised)
      return ST_UNKNOWN;
   if (g->entry >= 0 && (g_entries[g->entry].rom_moved || g_entries[g->entry].gb_moved))
      return ST_MOVED;
   if (g->entry >= 0)
      return ST_INXMB;
   if (!game_has_icon(g))
      return ST_NOART;
   return ST_READY;
}

const char *status_label(int st)
{
   switch (st)
   {
   case ST_UNKNOWN: return "Not recognised";
   case ST_MOVED: return "ROM moved";
   case ST_INXMB: return "In XMB";
   case ST_NOART: return "No art yet";
   case ST_MISSING: return "ROM missing";
   default: return "Ready";
   }
}

const char *game_status_label(const game *g)
{
   int st = game_status(g);
   if (st == ST_MOVED && !g_entries[g->entry].rom_moved)
      return "GBAdhoc moved";
   if (st == ST_MISSING && g_entries[g->entry].twin >= 0)
      return "Second entry";
   return status_label(st);
}

uint32_t status_colour(int st)
{
   /* the brand's three: green = in the XMB, amber = waiting (no art yet), the seal red =
    * wrong (not recognised, moved, missing); a game that is simply ready is quiet */
   switch (st)
   {
   case ST_UNKNOWN: case ST_MOVED: case ST_MISSING: return g_th->bad;
   case ST_INXMB: return g_th->ok;
   case ST_NOART: return g_th->warn;
   default: return g_th->fg4;
   }

   switch (st)
   {
   case ST_UNKNOWN: return g_th->warn;
   case ST_MOVED: case ST_MISSING: return g_th->bad;
   case ST_INXMB: return g_th->ok;
   case ST_NOART: return g_th->fg3;         /* muted */
   default: return g_th->info;
   }
}

const char *sys_name(int sys)
{
   return sys == SYS_GBA ? "Game Boy Advance" : sys == SYS_GBC ? "Game Boy Color" : "Game Boy";
}

void art_label(const art_choice *a, char *out, unsigned cap)
{
   switch (a->kind)
   {
   case ART_NONE: snprintf(out, cap, "None"); break;
   case ART_OWN: snprintf(out, cap, "GBAdhoc's own"); break;
   case ART_ENTRY: snprintf(out, cap, "The entry's own"); break;
   case ART_CUSTOM: snprintf(out, cap, "Your picture \xC2\xB7 %s", a->label); break;
   case ART_NET:
      if (a->label[0])
         snprintf(out, cap, "Internet \xC2\xB7 %s", a->label);
      else
         snprintf(out, cap, "Internet");
      break;
   default: snprintf(out, cap, "%s", a->label); break;
   }
}

void game_touch(game *g)
{
   g->ver++;
}

/* ---- prefs ---- */

void prefs_load(void)
{
   char p[PATHCAP], v[PATHCAP];
   unsigned char *buf;
   size_t n;
   path_join(p, sizeof(p), g_st.app_dir, "xmbapp.ini");
   g_st.nfolders = 0;
   if (read_all(p, &buf, &n) != 0)
      return;
   if (ini_get((char *)buf, "prefer_own", v, sizeof(v)) == 0) g_prefs.prefer_own = atoi(v);
   if (ini_get((char *)buf, "region", v, sizeof(v)) == 0) g_prefs.region = atoi(v) % 3;
   if (ini_get((char *)buf, "heroes", v, sizeof(v)) == 0) g_prefs.heroes = atoi(v);
   if (ini_get((char *)buf, "keep_art", v, sizeof(v)) == 0) g_prefs.keep_art = atoi(v) != 0;
   if (ini_get((char *)buf, "theme", v, sizeof(v)) == 0 && theme_find(v) >= 0) g_prefs.theme = theme_find(v);
   if (ini_get((char *)buf, "icon_font", v, sizeof(v)) == 0) g_prefs.icon_serif = strcmp(v, "inter") != 0;
   art_icon_serif = g_prefs.icon_serif;
   if (ini_get((char *)buf, "woodblock_bg", v, sizeof(v)) == 0) g_prefs.wood_pic1 = atoi(v) != 0;
   {
      char *line = (char *)buf;
      while (line && *line && g_st.nfolders < MAX_FOLDERS)
      {
         char *eol = strchr(line, '\n');
         if (eol) *eol = 0;
         if (strncmp(line, "folder", 6) == 0 && ini_get(line, "folder", v, sizeof(v)) == 0 && v[0])
            snprintf(g_st.folders[g_st.nfolders++], PATHCAP, "%s", v);
         line = eol ? eol + 1 : NULL;
      }
   }
   free(buf);
}

void prefs_save(void)
{
   char p[PATHCAP], b[4096];
   int n, i;
   path_join(p, sizeof(p), g_st.app_dir, "xmbapp.ini");
   n = snprintf(b, sizeof(b), "# GBAdhoc XMB settings\nprefer_own = %d\nregion = %d\nheroes = %d\nkeep_art = %d\ntheme = %s\n"
                "icon_font = %s\nwoodblock_bg = %d\n",
                g_prefs.prefer_own, g_prefs.region, g_prefs.heroes, g_prefs.keep_art, g_themes[g_prefs.theme].id,
                g_prefs.icon_serif ? "serif" : "inter", g_prefs.wood_pic1);
   for (i = 0; i < g_st.nfolders && n < (int)sizeof(b) - PATHCAP - 16; i++)
      n += snprintf(b + n, sizeof(b) - (size_t)n, "folder = %s\n", g_st.folders[i]);
   write_all(p, b, (size_t)n);
}

/* ---- the install ---- */

static int sfo_title(const char *eboot, char *title, size_t cap, int *has_icon, int *has_pic)
{
   SceUID fd = sceIoOpen(eboot, PSP_O_RDONLY, 0);
   unsigned char hdr[40], *sfo;
   unsigned off[9];
   int i, rc = -1;
   if (has_icon) *has_icon = 0;
   if (has_pic) *has_pic = 0;
   if (fd < 0)
      return -1;
   if (sceIoRead(fd, hdr, 40) == 40 && memcmp(hdr, "\0PBP", 4) == 0)
   {
      for (i = 0; i < 8; i++)
         off[i] = hdr[8 + 4 * i] | hdr[9 + 4 * i] << 8 | hdr[10 + 4 * i] << 16 | (unsigned)hdr[11 + 4 * i] << 24;
      if (has_icon) *has_icon = off[2] > off[1];
      if (has_pic) *has_pic = off[5] > off[4];
      if (has_pic && *has_pic)
      {
         /* the woodblock plate stands in for hero art the game does not have: it is not a
          * background the owner chose, so the entry counts as having none (and takes the
          * hero when one is found).  Told by its length and its last 64 bytes. */
         const unsigned char *plate;
         unsigned char tail[64];
         size_t pn = art_plate_png(&plate);
         if (off[5] - off[4] == pn && sceIoLseek(fd, off[5] - 64, PSP_SEEK_SET) >= 0 &&
             sceIoRead(fd, tail, 64) == 64 && memcmp(tail, plate + pn - 64, 64) == 0)
            *has_pic = 0;
      }
      if (off[1] > off[0] && off[1] - off[0] < 65536)
      {
         sfo = (unsigned char *)malloc(off[1] - off[0]);
         if (sfo)
         {
            sceIoLseek(fd, off[0], PSP_SEEK_SET);
            if (sceIoRead(fd, sfo, off[1] - off[0]) == (int)(off[1] - off[0]))
               rc = xw_sfo_get_string(sfo, off[1] - off[0], "TITLE", title, cap);
            free(sfo);
         }
      }
   }
   sceIoClose(fd);
   return rc;
}

static void dev_label(const char *dev)
{
   snprintf(g_st.dev, sizeof(g_st.dev), "%s", dev);
   snprintf(g_st.label, sizeof(g_st.label), "%s", strcmp(dev, "ef0:") == 0 ? "internal storage" : "Memory Stick");
}

/* ---- PSP/GAME and its category folders (shared/xw_core.h) ----
 * Every folder in <dev>/PSP/GAME, then every folder inside the ones
 * xw_is_container() accepts (Categories Lite's categories: CAT_<name>, or any
 * folder that is not a game).  `fn` gets the folder under PSP/GAME ("GBAdhoc",
 * "CAT_Emu/GBAdhoc"), its full path and the depth, 0 or 1; nonzero stops. */
typedef int (*game_dir_fn)(const char *dev, const char *rel, const char *dir, int depth, void *ctx);

/* Categories Lite's own test: EBOOT.PBP, PARAM.PBP or PBOOT.PBP in it */
static int is_game_dir(const char *dir)
{
   static const char *pbp[] = { "EBOOT.PBP", "PARAM.PBP", "PBOOT.PBP" };
   char p[PATHCAP];
   SceIoStat st;
   int i;
   for (i = 0; i < 3; i++)
      if (snprintf(p, sizeof(p), "%s/%s", dir, pbp[i]) < (int)sizeof(p) && sceIoGetstat(p, &st) >= 0)
         return 1;
   return 0;
}

static union
{
   SceIoFatDirentPrivate fat;
   unsigned char raw[FAT_PRIV_BYTES + 3];
} s_wfat;
static int s_wfat_layout;

static void wdirent_reset(SceIoDirent *e)
{
   memset(e, 0, sizeof(*e));
   memset(&s_wfat, 0, sizeof(s_wfat));
   s_wfat.fat.size = sizeof(s_wfat.fat);
   e->d_private = &s_wfat.fat;
}

/* The name a folder opens by: d_name (with the long name's case), or for a
 * name that is not ASCII the long name if it opens, else its 8.3 name
 * (text_fold.h; GitHub issue #19).  A static buffer. */
static size_t s_wname_bytes;   /* the last name's long form, in UTF-8 bytes */

static const char *wdirent_name(const char *parent, const char *d_name)
{
   static char dl[1024], ds[13], p[PATHCAP];
   s_wfat.raw[FAT_PRIV_BYTES - 1] = 0;
   fat_private_names(s_wfat.raw, d_name, &s_wfat_layout, dl, sizeof(dl), ds, sizeof(ds));
   /* the longest of the names the card gives: what Categories Lite measures is the long
    * name (a non-ASCII letter at least two bytes), never the 8.3 one opened below */
   s_wname_bytes = strlen(dl) > strlen(d_name) ? strlen(dl) : strlen(d_name);
   if (text_is_ascii(d_name))
      return dl[0] && text_is_ascii(dl) && ieq_str(dl, d_name) ? dl : d_name;
   if (dl[0] && snprintf(p, sizeof(p), "%s/%s", parent, dl) < (int)sizeof(p) && dir_exists(p))
      return dl;
   if (snprintf(p, sizeof(p), "%s/%s", parent, d_name) < (int)sizeof(p) && dir_exists(p))
      return d_name;
   return ds[0] ? ds : d_name;
}

/* Which folders at the top of PSP/GAME are categories, kept from one walk to the next
 * until the next scan (model_find_install): the install walk, the entry walk and the
 * entry walks after every make and remove in a batch then test each folder once (a
 * make or a remove never turns a game folder into a category or back). */
#define TOP_MAX 512
#define TOP_POOL 16384
static struct
{
   char pool[TOP_POOL];
   unsigned short off[TOP_MAX];
   unsigned char cat[TOP_MAX];
   int n, used;
} s_top[2];

static int s_long_logged;     /* "too long" log lines this scan (at most 8) */

static void top_reset(void)
{
   s_top[0].n = s_top[0].used = s_top[1].n = s_top[1].used = 0;
   s_long_logged = 0;
}

/* 1 = a category, 0 = not; tested (and kept) the first time */
static int top_is_category(const char *dev, const char *name, const char *dir)
{
   int d = strcmp(dev, "ef0:") == 0, k, cat;
   size_t len = strlen(name) + 1;
   for (k = 0; k < s_top[d].n; k++)
      if (strcmp(s_top[d].pool + s_top[d].off[k], name) == 0)
         return s_top[d].cat[k];
   /* CAT_<name> needs no look inside; any other folder is one if it is not a game */
   cat = xw_is_container(name, 1) || xw_is_container(name, is_game_dir(dir));
   if (s_top[d].n < TOP_MAX && s_top[d].used + len <= TOP_POOL)
   {
      memcpy(s_top[d].pool + s_top[d].used, name, len);
      s_top[d].off[s_top[d].n] = (unsigned short)s_top[d].used;
      s_top[d].cat[s_top[d].n++] = (unsigned char)cat;
      s_top[d].used += (int)len;
   }
   return cat;
}

/* the long-name length of the category being walked (depth 1), for install_cand */
static size_t s_walk_cat_bytes;

/* The categories found at the top, walked after it: as many as there are (Categories Lite
 * keeps its own in a list with no limit either), on the heap for the walk. */
typedef struct
{
   char *name;
   size_t bytes;              /* the long name's UTF-8 bytes (s_wname_bytes) */
} walk_cat;

static int walk_cat_add(walk_cat **cats, int *n, int *cap, const char *name, size_t bytes)
{
   size_t len = strlen(name) + 1;
   char *s;
   if (*n == *cap)
   {
      int nc = *cap ? *cap * 2 : 16;
      walk_cat *nw = (walk_cat *)realloc(*cats, (size_t)nc * sizeof(**cats));
      if (!nw)
         return -1;
      *cats = nw;
      *cap = nc;
   }
   if (!(s = (char *)malloc(len)))
      return -1;
   memcpy(s, name, len);
   (*cats)[*n].name = s;
   (*cats)[*n].bytes = bytes;
   (*n)++;
   return 0;
}

static int walk_game_dirs(const char *dev, game_dir_fn fn, void *ctx)
{
   static char base[PATHCAP], dir[PATHCAP], rel[PATHCAP];
   walk_cat *cats = NULL;
   char gd[32];
   int ncat = 0, capc = 0, i, stop = 0;
   snprintf(gd, sizeof(gd), "%s/PSP/GAME", dev);
   for (i = -1; i < ncat && !stop; i++)
   {
      SceUID dh;
      SceIoDirent e;
      if (i < 0)
         snprintf(base, sizeof(base), "%s", gd);
      else if (snprintf(base, sizeof(base), "%s/%s", gd, cats[i].name) >= (int)sizeof(base))
         continue;
      s_walk_cat_bytes = i < 0 ? 0 : cats[i].bytes;
      dh = sceIoDopen(base);
      if (dh < 0)
         continue;
      wdirent_reset(&e);
      while (!stop && sceIoDread(dh, &e) > 0)
      {
         int is_dir = (e.d_stat.st_mode & 0x1000) != 0 || (e.d_stat.st_attr & 0x0010) != 0;
         if (e.d_name[0] != '.' && is_dir)
         {
            char name[ENTRY_FOLDER_CAP];
            /* copied: wdirent_name's buffer is reused */
            if (snprintf(name, sizeof(name), "%s", wdirent_name(base, e.d_name)) < (int)sizeof(name) &&
                snprintf(dir, sizeof(dir), "%s/%s", base, name) < (int)sizeof(dir) &&
                snprintf(rel, sizeof(rel), "%s%s%s", i < 0 ? "" : cats[i].name, i < 0 ? "" : "/", name) < (int)sizeof(rel))
            {
               size_t bytes = s_wname_bytes;
               stop = fn(dev, rel, dir, i >= 0, ctx);
               if (!stop && i < 0 && top_is_category(dev, name, dir) &&
                   walk_cat_add(&cats, &ncat, &capc, name, bytes) != 0)
                  LOG("PSP/GAME: out of memory listing category folders; %s is not looked in", name);
            }
            else if (s_long_logged < 8)
            {
               s_long_logged++;
               LOG("%s/%s: a path too long for this app (%u bytes); not looked at",
                   base, e.d_name, (unsigned)(strlen(base) + 1 + strlen(e.d_name)));
            }
         }
         wdirent_reset(&e);
      }
      sceIoDclose(dh);
   }
   for (i = 0; i < ncat; i++)
      free(cats[i].name);
   free(cats);
   return stop;
}

static int install_cand(const char *dev, const char *rel, const char *dir, int depth, void *ctx)
{
   int *best_score = (int *)ctx, score = 0;
   char p[PATHCAP], title[128];
   const char *name = strrchr(rel, '/') ? strrchr(rel, '/') + 1 : rel;
   snprintf(p, sizeof(p), "%s/roms", dir);
   if (!dir_exists(p))
      return 0;
   score = 1;
   snprintf(p, sizeof(p), "%s/EBOOT.PBP", dir);
   title[0] = 0;
   if (file_exists(p) && sfo_title(p, title, sizeof(title), NULL, NULL) == 0 && strstr(title, "GBAdhoc"))
      score += 2;
   if (ieq_str(name, "GBAdhoc"))
      score += 4;
   /* the first best wins: ms0: before ef0:, the top of PSP/GAME before a
    * category (the walk lists the top first) */
   if (score > *best_score)
   {
      const char *v = title;
      *best_score = score;
      dev_label(dev);
      snprintf(g_st.install, sizeof(g_st.install), "%s", dir);
      snprintf(g_st.install_rel, sizeof(g_st.install_rel), "PSP/GAME/%s", rel);
      if (depth)
      {
         snprintf(g_st.install_cat, sizeof(g_st.install_cat), "%.*s", (int)(name - 1 - rel), rel);
         g_st.install_cat_bytes = s_walk_cat_bytes > strlen(g_st.install_cat) ? s_walk_cat_bytes : strlen(g_st.install_cat);
      }
      else
      {
         g_st.install_cat[0] = 0;
         g_st.install_cat_bytes = 0;
      }
      /* the version: the first digit run in the title ("GBAdhoc 4.5.0") */
      while (*v && !(*v >= '0' && *v <= '9'))
         v++;
      snprintf(g_st.version, sizeof(g_st.version), "%s", *v ? v : "");
      g_st.found = 1;
   }
   return 0;
}

int model_find_install(void)
{
   static const char *devs[] = { "ms0:", "ef0:" };
   int d, best_score = 0;
   g_st.found = 0;
   g_st.install_cat[0] = 0;
   g_st.install_cat_bytes = 0;
   g_st.is_go = dir_exists("ef0:/");
   top_reset();                  /* a new scan: test the top folders again */
#ifdef XMB_LABTEST
   /* a lab task names its GBAdhoc (a lab build dir under GBALAB/), never the owner's install */
   if (lab_install(g_st.install, sizeof(g_st.install), g_st.install_rel, sizeof(g_st.install_rel)))
   {
      char p[PATHCAP], title[128];
      const char *v = title;
      dev_label("ms0:");
      snprintf(p, sizeof(p), "%s/EBOOT.PBP", g_st.install);
      title[0] = 0;
      g_st.found = file_exists(p) && sfo_title(p, title, sizeof(title), NULL, NULL) == 0;
      while (*v && !(*v >= '0' && *v <= '9'))
         v++;
      snprintf(g_st.version, sizeof(g_st.version), "%s", v);
      model_refresh_free();
      return g_st.found ? 0 : -1;
   }
#endif
   for (d = 0; d < 2; d++)
      walk_game_dirs(devs[d], install_cand, &best_score);
   if (!g_st.found)
      dev_label(strncmp(g_st.app_dir, "ef0", 3) == 0 ? "ef0:" : "ms0:");
   else
      LOG("GBAdhoc: %s%s%s", g_st.install, g_st.install_cat[0] ? ", category " : "", g_st.install_cat);
   model_refresh_free();
   return g_st.found ? 0 : -1;
}

void model_refresh_free(void)
{
   g_st.free_bytes = dev_free(g_st.dev);
}

/* ---- the scan ---- */

static union
{
   SceIoFatDirentPrivate fat;
   unsigned char raw[FAT_PRIV_BYTES + 3];
} s_fat;
static int s_fat_layout;

static int rom_sys(const char *name)
{
   /* GBAdhoc's own three (its list shows no others, and its launch mode
    * runs anything that is not .gb or .gbc as a GBA game) */
   if (ends_with_i(name, ".gba")) return SYS_GBA;
   if (ends_with_i(name, ".gbc")) return SYS_GBC;
   if (ends_with_i(name, ".gb")) return SYS_GB;
   return -1;
}

static int pick_match(const char *n, void *ctx)
{
   (void)ctx;
   return rom_sys(n) >= 0;
}

static int pick_opens(const char *n, void *ctx)
{
   char p[PATHCAP];
   path_join(p, sizeof(p), (const char *)ctx, n);
   return file_exists(p);
}

static scan_progress s_prog;
static float s_frac0, s_frac1;

static void add_rom(const char *dir, const char *open_name, const char *show_name, long long size,
                    const char *folder_label, const char *rel_prefix)
{
   game *g;
   char stem[160];
   if (g_ngames >= MAX_GAMES)
      return;
   g = &g_games[g_ngames];
   memset(g, 0, sizeof(*g));
   path_join(g->path, sizeof(g->path), dir, open_name);
   if (rel_prefix)
   {
      if (rel_prefix[0])
         snprintf(g->rel, sizeof(g->rel), "%s/%s", rel_prefix, open_name);
      else
         snprintf(g->rel, sizeof(g->rel), "%s", open_name);
   }
   else
      snprintf(g->rel, sizeof(g->rel), "%s", g->path);
   snprintf(g->file, sizeof(g->file), "%s", show_name);
   snprintf(g->folder, sizeof(g->folder), "%s", folder_label);
   g->sys = rom_sys(show_name) >= 0 ? rom_sys(show_name) : rom_sys(open_name);
   g->size = size;
   g->entry = -1;
   stem_of(show_name, stem, sizeof(stem));
   snprintf(g->stem, sizeof(g->stem), "%s", stem);
   g_ngames++;
   if (s_prog)
   {
      char msg[96];
      snprintf(msg, sizeof(msg), "%d ROM%s found, matching titles\xE2\x80\xA6", g_ngames, g_ngames == 1 ? "" : "s");
      s_prog(msg, show_name, s_frac1);
   }
}

static void scan_dir(const char *dir, int depth, const char *folder_label, const char *rel_prefix)
{
   SceUID d = sceIoDopen(dir);
   SceIoDirent e;
   char subs[24][128];
   int nsub = 0, i;
   if (d < 0)
      return;
   memset(&e, 0, sizeof(e));
   memset(&s_fat, 0, sizeof(s_fat));
   s_fat.fat.size = sizeof(s_fat.fat);
   e.d_private = &s_fat.fat;
   while (sceIoDread(d, &e) > 0)
   {
      int is_dir = (e.d_stat.st_mode & 0x1000) != 0 || (e.d_stat.st_attr & 0x0010) != 0;
      if (e.d_name[0] != '.')
      {
         if (is_dir)
         {
            /* GBAdhoc 4.6's saves/ and states/ hold no ROMs */
            if (depth > 0 && nsub < 24 && !ieq_str(e.d_name, "saves") && !ieq_str(e.d_name, "states"))
            {
               /* the long name (d_name can come back as the 8.3 "HACKS") */
               static char dl[1024], ds[13];
               s_fat.raw[FAT_PRIV_BYTES - 1] = 0;
               fat_private_names(s_fat.raw, e.d_name, &s_fat_layout, dl, sizeof(dl), ds, sizeof(ds));
               snprintf(subs[nsub++], sizeof(subs[0]), "%s",
                        dl[0] && text_is_ascii(dl) && ieq_str(dl, e.d_name) ? dl : e.d_name);
            }
         }
         else
         {
            static char sl[1024], ss[13];
            const char *open_name, *show_name;
            s_fat.raw[FAT_PRIV_BYTES - 1] = 0;
            fat_private_names(s_fat.raw, e.d_name, &s_fat_layout, sl, sizeof(sl), ss, sizeof(ss));
            if (fat_rom_pick(e.d_name, sl, ss, pick_match, pick_opens, (void *)dir, &open_name, &show_name))
               add_rom(dir, open_name, show_name, (long long)e.d_stat.st_size, folder_label, rel_prefix);
         }
      }
      memset(&e, 0, sizeof(e));
      memset(&s_fat, 0, sizeof(s_fat));
      s_fat.fat.size = sizeof(s_fat.fat);
      e.d_private = &s_fat.fat;
   }
   sceIoDclose(d);
   for (i = 0; i < nsub; i++)
   {
      char sd[PATHCAP], fl[96], rp[PATHCAP];
      path_join(sd, sizeof(sd), dir, subs[i]);
      snprintf(fl, sizeof(fl), "%s/%s", folder_label, subs[i]);
      if (rel_prefix)
      {
         if (rel_prefix[0])
            snprintf(rp, sizeof(rp), "%s/%s", rel_prefix, subs[i]);
         else
            snprintf(rp, sizeof(rp), "%s", subs[i]);
      }
      if (s_prog)
         s_prog("Scanning for ROMs\xE2\x80\xA6", sd + 5, s_frac0);
      scan_dir(sd, depth - 1, fl, rel_prefix ? rp : NULL);
   }
}

/* ---- the owner's own pictures: <app dir>/custom ----
 * <ROM file name without extension>.png is that game's icon (box art, or a
 * finished 144x80 ICON0), <stem>.bg.png its background (any size; 480x272
 * goes in as it is).  .jpg/.jpeg/.bmp work too.  Names match without case. */

char g_custom[MAX_CUSTOM][128];
int g_ncustom;

static int is_image_name(const char *n)
{
   return ends_with_i(n, ".png") || ends_with_i(n, ".jpg") || ends_with_i(n, ".jpeg") || ends_with_i(n, ".bmp");
}

void model_scan_custom(void)
{
   char d[PATHCAP];
   SceUID dh;
   SceIoDirent e;
   g_ncustom = 0;
   snprintf(d, sizeof(d), "%s/custom", g_st.app_dir);
   dh = sceIoDopen(d);
   if (dh < 0)
   {
      /* make it, so the owner finds where to put pictures */
      mkdirs(d);
      return;
   }
   memset(&e, 0, sizeof(e));
   while (sceIoDread(dh, &e) > 0 && g_ncustom < MAX_CUSTOM)
   {
      if (!FIO_S_ISDIR(e.d_stat.st_mode) && e.d_name[0] != '.' && is_image_name(e.d_name) && strlen(e.d_name) < 128)
         snprintf(g_custom[g_ncustom++], 128, "%s", e.d_name);
      memset(&e, 0, sizeof(e));
   }
   sceIoDclose(dh);
}

int model_custom_for(const game *g, int bg, char *path, unsigned cap)
{
   int i;
   size_t sl = strlen(g->stem);
   for (i = 0; i < g_ncustom; i++)
   {
      const char *n = g_custom[i], *rest;
      if (strncasecmp(n, g->stem, sl) != 0)
         continue;
      rest = n + sl;
      if (bg ? strncasecmp(rest, ".bg.", 4) == 0 && strchr(rest + 4, '.') == NULL
             : rest[0] == '.' && strchr(rest + 1, '.') == NULL)
      {
         snprintf(path, cap, "%s/custom/%s", g_st.app_dir, n);
         return 0;
      }
   }
   return -1;
}

/* the custom picture for one side, checked; 1 = chosen */
static int use_custom(game *g, int bg)
{
   char p[PATHCAP], why[96];
   art_choice *a = bg ? &g->bg : &g->icon;
   if (model_custom_for(g, bg, p, sizeof(p)) != 0)
      return 0;
   if (art_check(p, why, sizeof(why)) != 0)
   {
      snprintf(g->custom_msg, sizeof(g->custom_msg), "custom/%s %s", base_name(p), why);
      LOG("custom: %s", g->custom_msg);
      return 0;
   }
   memset(a, 0, sizeof(*a));
   a->kind = ART_CUSTOM;
   snprintf(a->path, PATHCAP, "%s", p);
   snprintf(a->label, sizeof(a->label), "%s", base_name(p));
   return 1;
}

void model_default_art(game *g)
{
   int ci, cb;
   memset(&g->icon, 0, sizeof(g->icon));
   memset(&g->bg, 0, sizeof(g->bg));
   g->fit = FIT_SIDE;
   g->custom_msg[0] = 0;
   /* the owner's own pictures (custom folder) come before anything else */
   ci = use_custom(g, 0);
   cb = use_custom(g, 1);
   if (ci && cb)
      return;
   if (!ci && !cb && g->entry >= 0)
   {
      entry_t *e = &g_entries[g->entry];
      if (e->has_icon) { g->icon.kind = ART_ENTRY; snprintf(g->icon.path, PATHCAP, "%s/EBOOT.PBP", e->dir); }
      if (e->has_pic) { g->bg.kind = ART_ENTRY; snprintf(g->bg.path, PATHCAP, "%s/EBOOT.PBP", e->dir); }
      if (e->has_icon || e->has_pic)
         return;
   }
   if (!ci && g->own_box[0])
   {
      g->icon.kind = ART_OWN;
      snprintf(g->icon.path, PATHCAP, "%s", g->own_box);
   }
   if (!cb && g->own_hero[0])
   {
      g->bg.kind = ART_OWN;
      snprintf(g->bg.path, PATHCAP, "%s", g->own_hero);
   }
}

static void recognise(game *g)
{
   names_match(g->stem, g->sys, g_prefs.region, &g->m);
   if (g->m.nointro)
   {
      names_plain_title(g->m.nointro, g->nointro_title, sizeof(g->nointro_title));
      names_short_title(g->m.nointro, g->short_title, sizeof(g->short_title));
   }
   if (g->m.hack && g->m.hero)
   {
      names_short_title(g->m.hero, g->short_title, sizeof(g->short_title));
      names_plain_title(g->m.hero, g->nointro_title, sizeof(g->nointro_title));
   }
   if (g->m.recognised && g->short_title[0])
      snprintf(g->title, sizeof(g->title), "%s", g->short_title);
   else
      snprintf(g->title, sizeof(g->title), "%s", g->stem);
}

static int game_cmp(const void *a, const void *b)
{
   const game *x = (const game *)a, *y = (const game *)b;
   return strcasecmp(x->title, y->title);
}

/* ---- the same ROM twice ----
 * The same file in two folders walked (roms/Tetris.gb beside roms/GB/Tetris.gb, a copy
 * left where an older layout had it) is one game, not two rows with one title, each
 * of which "Make all" gave an entry: same name, same size, same CRC-32, as the
 * Windows app has it (desktop/psp.c psp_scan).  The copy kept is the one an XMB entry
 * starts, else the one in GBAdhoc's own folder for its system (roms/GBA, roms/GB,
 * roms/GBC), else the first. */
static int crc_file(const char *path, unsigned long *out)
{
   SceUID fd = sceIoOpen(path, PSP_O_RDONLY, 0);
   unsigned char *buf;
   unsigned long c = 0;
   int n;
   if (fd < 0)
      return -1;
   buf = (unsigned char *)malloc(64 * 1024);
   if (!buf)
   {
      sceIoClose(fd);
      return -1;
   }
   while ((n = sceIoRead(fd, buf, 64 * 1024)) > 0)
      c = xw_crc32(c, buf, (size_t)n);
   free(buf);
   sceIoClose(fd);
   if (n < 0)
      return -1;
   *out = c;
   return 0;
}

static void drop_copies(void)
{
   static short dup_of[MAX_GAMES];
   static signed char have[MAX_GAMES];   /* 0 not read, 1 crc[] holds it, 2 unreadable */
   static unsigned long crc[MAX_GAMES];
   int i, k, n = g_ngames, any = 0;
   for (i = 0; i < n; i++)
   {
      dup_of[i] = -1;
      have[i] = 0;
   }
   for (i = 0; i < n; i++)
   {
      if (dup_of[i] >= 0)
         continue;
      for (k = i + 1; k < n; k++)
      {
         if (dup_of[k] >= 0 || g_games[k].size != g_games[i].size || !ieq_str(g_games[k].file, g_games[i].file))
            continue;
         if (!have[i]) have[i] = crc_file(g_games[i].path, &crc[i]) == 0 ? 1 : 2;
         if (!have[k]) have[k] = crc_file(g_games[k].path, &crc[k]) == 0 ? 1 : 2;
         if (have[i] == 1 && have[k] == 1 && crc[i] == crc[k])
         {
            dup_of[k] = (short)i;
            any = 1;
         }
      }
   }
   if (!any)
      return;
   model_scan_entries();      /* which copy an entry starts */
   g_ngames = n;              /* (its "ROM not on the card" rows: made again after this) */
   for (i = 0; i < n; i++)
   {
      int best = -1, bs = -1;
      if (dup_of[i] >= 0)
         continue;
      for (k = i; k < n; k++)
      {
         const game *g = &g_games[k];
         const char *sys = g->sys == SYS_GBA ? "GBA" : g->sys == SYS_GBC ? "GBC" : "GB";
         char want[16];
         int sc = 0;
         if (k != i && dup_of[k] != i)
            continue;
         if (g->entry >= 0 && !g_entries[g->entry].rom_moved)
            sc += 4;
         snprintf(want, sizeof(want), "roms/%s", sys);
         if (ieq_str(g->folder, want))
            sc += 2;
         if (sc > bs)
         {
            bs = sc;
            best = k;
         }
      }
      for (k = i; k < n; k++)
         if (k == i || dup_of[k] == i)
            dup_of[k] = (short)(k == best ? -1 : best);
   }
   for (i = 0; i < n; i++)
      if (dup_of[i] >= 0)
         LOG("scan: %s is a copy of %s: listed once", g_games[i].path, g_games[dup_of[i]].path);
   for (i = 0, k = 0; i < n; i++)
   {
      if (dup_of[i] >= 0)
         continue;
      if (k != i)
         g_games[k] = g_games[i];
      k++;
   }
   g_ngames = k;
}

void model_scan(scan_progress p)
{
   char roms[PATHCAP];
   int i, nf;
   s_prog = p;
   g_ngames = 0;
   nf = 1 + g_st.nfolders;
   if (g_st.found)
   {
      path_join(roms, sizeof(roms), g_st.install, "roms");
      s_frac0 = 0.15f;
      s_frac1 = 0.15f + 0.8f / nf;
      if (p) p("Scanning for ROMs\xE2\x80\xA6", roms + 5, s_frac0);
      scan_dir(roms, 3, "roms", "");
   }
   for (i = 0; i < g_st.nfolders; i++)
   {
      const char *f = g_st.folders[i];
      s_frac0 = 0.15f + 0.8f * (i + 1) / nf;
      s_frac1 = 0.15f + 0.8f * (i + 2) / nf;
      if (p) p("Scanning for ROMs\xE2\x80\xA6", f, s_frac0);
      /* a folder inside GBAdhoc's roms is already covered */
      if (g_st.found && strncasecmp(f, roms, strlen(roms)) == 0)
         continue;
      scan_dir(f, 2, strchr(f, '/') ? strchr(f, '/') + 1 : f, NULL);
   }
   for (i = 0; i < g_ngames; i++)
   {
      game *g = &g_games[i];
      char hero[PATHCAP], box[PATHCAP];
      recognise(g);
      if (g_st.found)
      {
         xw_default_art(g_st.install, g->rel[0] && !strchr(g->rel, ':') ? g->rel : g->file, hero, sizeof(hero),
                        box, sizeof(box));
         snprintf(g->own_hero, PATHCAP, "%s", hero);
         snprintf(g->own_box, PATHCAP, "%s", box);
      }
   }
   qsort(g_games, (size_t)g_ngames, sizeof(game), game_cmp);
   drop_copies();
   model_scan_entries();
   model_scan_custom();
   for (i = 0; i < g_ngames; i++)
      model_default_art(&g_games[i]);
   s_prog = NULL;
   g_scan_ver++;
}

/* ---- entries ---- */

static long stat_unix(const ScePspDateTime *t)
{
   long y = t->year, m = t->month, d = t->day;
   long era, yoe, doy, doe;
   if (y < 1970)
      return 0;
   y -= m <= 2;
   era = (y >= 0 ? y : y - 399) / 400;
   yoe = y - era * 400;
   doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
   doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
   return (era * 146097L + doe - 719468L) * 86400L + t->hour * 3600L + t->minute * 60L + t->second;
}

/* launch.ini's gbadhoc is there, where the launcher looks first: on the
 * entry's own device, then the other one */
static int gbadhoc_there(const char *dev, const char *gb)
{
   char p[PATHCAP];
   const char *g = gb[0] ? gb : "PSP/GAME/GBAdhoc";
   if (strchr(g, ':'))
   {
      snprintf(p, sizeof(p), "%s%s", g, ends_with_i(g, ".PBP") ? "" : "/EBOOT.PBP");
      return file_exists(p);
   }
   snprintf(p, sizeof(p), "%s/%s/EBOOT.PBP", dev, g);
   if (file_exists(p))
      return 1;
   snprintf(p, sizeof(p), "%s/%s/EBOOT.PBP", strcmp(dev, "ef0:") == 0 ? "ms0:" : "ef0:", g);
   return file_exists(p);
}

static int entry_cand(const char *dev, const char *rel, const char *dir, int depth, void *ctx)
{
   char ini[PATHCAP], eboot[PATHCAP], v[PATHCAP];
   unsigned char *buf;
   size_t n;
   entry_t *en = &g_entries[g_nentries];
   (void)depth;
   (void)ctx;
   if (g_nentries >= MAX_ENTRIES)
      return 1;
   if (strlen(rel) >= sizeof(en->folder) || snprintf(ini, sizeof(ini), "%s/launch.ini", dir) >= (int)sizeof(ini))
   {
      /* no maker writes one this long (GBAdhoc's own path limit keeps them short): one
       * moved by hand into a long-named category; said, not silently passed over */
      if (s_long_logged < 8)
      {
         s_long_logged++;
         LOG("PSP/GAME/%s: a folder name too long for this app (%u bytes, %d at most); an entry there is not listed",
             rel, (unsigned)strlen(rel), ENTRY_FOLDER_CAP - 1);
      }
      return 0;
   }
   if (read_all(ini, &buf, &n) != 0)
      return 0;
   memset(en, 0, sizeof(*en));
   snprintf(en->dir, sizeof(en->dir), "%s", dir);
   snprintf(en->dev, sizeof(en->dev), "%s", dev);
   snprintf(en->folder, sizeof(en->folder), "%s", rel);
   if (ini_get((char *)buf, "rom", v, sizeof(v)) == 0)
      snprintf(en->rom, sizeof(en->rom), "%s", v);
   if (ini_get((char *)buf, "rom8", v, sizeof(v)) == 0 && strlen(v) < sizeof(en->rom8))
      snprintf(en->rom8, sizeof(en->rom8), "%s", v);
   if (ini_get((char *)buf, "gbadhoc", v, sizeof(v)) == 0)
      snprintf(en->gbadhoc, sizeof(en->gbadhoc), "%s", v);
   free(buf);
   snprintf(eboot, sizeof(eboot), "%s/EBOOT.PBP", en->dir);
   if (sfo_title(eboot, en->title, sizeof(en->title), &en->has_icon, &en->has_pic) != 0)
      snprintf(en->title, sizeof(en->title), "%s", base_name(rel));
   {
      SceIoStat st;
      if (sceIoGetstat(ini, &st) >= 0)
         en->made = stat_unix(&st.sce_st_mtime);
   }
   en->game = -1;
   en->twin = -1;
   /* GBAdhoc moved since the entry was made (into a category, out of one):
    * this version's launcher still finds it, an older one does not.  Update
    * rewrites launch.ini. */
   en->gb_moved = g_st.found && !gbadhoc_there(dev, en->gbadhoc);
   if (en->rom[0])
      g_nentries++;
   return g_nentries >= MAX_ENTRIES;
}

/* ---- an entry's ROM under the name this app's scan (and GBAdhoc's list)
 * opens it by: shared/rom_resolve.h, the launcher's own rule.  launch.ini
 * may spell a name that is not ASCII another way -- the Windows app writes
 * the long name and the 8.3 one, 0.2.0-beta.1 wrote 8.3 names throughout --
 * and such an entry is still its game's, not a second, "missing" one. ---- */
static union
{
   SceIoFatDirentPrivate fat;
   unsigned char raw[FAT_PRIV_BYTES + 3];
} s_rfat;
static int s_rfat_layout;
static SceUID s_rls = -1;
static SceIoDirent s_rent;
static char s_rlong[1024], s_rshort[13];

static int rls_open(void *c, const char *dir)
{
   (void)c;
   s_rls = sceIoDopen(dir);
   return s_rls >= 0 ? 0 : -1;
}

static int rls_next(void *c, rr_ent *e)
{
   (void)c;
   memset(&s_rent, 0, sizeof(s_rent));
   memset(&s_rfat, 0, sizeof(s_rfat));
   s_rfat.fat.size = sizeof(s_rfat.fat);
   s_rent.d_private = &s_rfat.fat;
   if (sceIoDread(s_rls, &s_rent) <= 0)
      return 0;
   s_rfat.raw[FAT_PRIV_BYTES - 1] = '\0';
   fat_private_names(s_rfat.raw, s_rent.d_name, &s_rfat_layout, s_rlong, sizeof(s_rlong), s_rshort, sizeof(s_rshort));
   e->d_name = s_rent.d_name;
   e->long_name = s_rlong;
   e->short_name = s_rshort;
   e->is_dir = (s_rent.d_stat.st_mode & 0x1000) != 0 || (s_rent.d_stat.st_attr & 0x0010) != 0;
   return 1;
}

static void rls_close(void *c)
{
   (void)c;
   sceIoDclose(s_rls);
   s_rls = -1;
}

static int rls_exists(void *c, const char *path)
{
   SceIoStat st;
   (void)c;
   return sceIoGetstat(path, &st) >= 0;
}

/* `full` = the ROM's path as the scan has it; 0 = found */
static int entry_rom_path(const entry_t *en, char *full, size_t cap)
{
   static const rr_fs fs = { NULL, rls_open, rls_next, rls_close, rls_exists };
   char base[PATHCAP], as[PATHCAP];
   const char *c = strchr(en->rom, ':'), *c8 = strchr(en->rom8, ':');
   const char *rel = en->rom, *rel8 = en->rom8;
   if (c)
   {
      snprintf(base, sizeof(base), "%.*s", (int)(c - en->rom + 1), en->rom);
      rel = c[1] == '/' ? c + 2 : c + 1;
      rel8 = c8 ? (c8[1] == '/' ? c8 + 2 : c8 + 1) : "";
   }
   else
      snprintf(base, sizeof(base), "%s/roms", g_st.install);
   if (rom_resolve(&fs, base, rel, rel8, as, sizeof(as)) != 0)
      return -1;
   return snprintf(full, cap, "%s/%s", base, as) < (int)cap ? 0 : -1;
}

static int not_plain(const char *s)
{
   for (; *s; s++)
      if ((unsigned char)*s >= 0x80 || *s == '~')
         return 1;
   return 0;
}

void model_scan_entries(void)
{
   static const char *devs[] = { "ms0:", "ef0:" };
   int d, i, nreal;
   g_nentries = 0;
   /* the "ROM not on the card" stand-ins are rebuilt below */
   while (g_ngames > 0 && strcmp(g_games[g_ngames - 1].folder, "not found") == 0)
      g_ngames--;
   nreal = g_ngames;
   for (i = 0; i < g_ngames; i++)
      g_games[i].entry = -1;
   for (d = 0; d < 2; d++)
      walk_game_dirs(devs[d], entry_cand, NULL);
   /* tie each entry to its game: the same path -- every entry first, so an
    * entry whose ROM is there always gets its game --, then for the rest the
    * same file name somewhere else (the ROM moved) */
   for (i = 0; i < g_nentries; i++)
   {
      entry_t *en = &g_entries[i];
      char full[PATHCAP];
      int j;
      if (strchr(en->rom, ':'))
         snprintf(full, sizeof(full), "%s", en->rom);
      else
         snprintf(full, sizeof(full), "%s/roms/%s", g_st.install, en->rom);
      for (j = 0; j < g_ngames; j++)
         if (g_games[j].entry < 0 && ieq_str(g_games[j].path, full))
         {
            en->game = j;
            break;
         }
      /* a name that is not ASCII, or an 8.3 one: launch.ini may spell it
       * another way than the scan does (only these cost a folder listing) */
      if (en->game < 0 && (not_plain(en->rom) || en->rom8[0]))
      {
         char as[PATHCAP];
         if (entry_rom_path(en, as, sizeof(as)) == 0)
            for (j = 0; j < g_ngames; j++)
               if (g_games[j].entry < 0 && ieq_str(g_games[j].path, as))
               {
                  en->game = j;
                  break;
               }
      }
      if (en->game >= 0)
         g_games[en->game].entry = i;
   }
   for (i = 0; i < g_nentries; i++)
   {
      entry_t *en = &g_entries[i];
      char full[PATHCAP];
      int j;
      if (strchr(en->rom, ':'))
         snprintf(full, sizeof(full), "%s", en->rom);
      else
         snprintf(full, sizeof(full), "%s/roms/%s", g_st.install, en->rom);
      if (en->game < 0)
         for (j = 0; j < g_ngames; j++)
            if (g_games[j].entry < 0 && ieq_str(base_name(g_games[j].path), base_name(full)) && !file_exists(full))
            {
               en->game = j;
               en->rom_moved = 1;
               break;
            }
      if (en->game >= 0)
      {
         game *g = &g_games[en->game];
         g->entry = i;
         snprintf(g->title, sizeof(g->title), "%s", en->title);
      }
      else if (g_ngames < MAX_GAMES)
      {
         /* an entry whose ROM is not on the card: listed so it can be removed */
         game *g = &g_games[g_ngames];
         memset(g, 0, sizeof(*g));
         snprintf(g->path, sizeof(g->path), "%s", full);
         snprintf(g->rel, sizeof(g->rel), "%s", en->rom);
         snprintf(g->file, sizeof(g->file), "%s", base_name(full));
         stem_of(full, g->stem, sizeof(g->stem));
         snprintf(g->folder, sizeof(g->folder), "not found");
         snprintf(g->title, sizeof(g->title), "%s", en->title);
         g->sys = rom_sys(full) >= 0 ? rom_sys(full) : SYS_GBA;
         g->entry = i;
         names_match(g->stem, g->sys, g_prefs.region, &g->m);
         en->game = -1;
         /* its ROM is there and another entry has that game: a second entry
          * for one game, not a missing ROM */
         en->twin = -1;
         for (j = 0; j < nreal; j++)
            if (ieq_str(g_games[j].path, full))
               en->twin = j;
         g_ngames++;
      }
   }
}
