/* psp.c -- see psp.h. */
#include "psp.h"
#include "art.h"
#include "util.h"
#include "../shared/xw_core.h"
#include "../shared/xw_match.h"

#include <windows.h>
#include <winioctl.h>
#include <bcrypt.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "build/launcher_pbp.h"      /* xw_launcher_pbp[], xw_launcher_pbp_len */

/* ---- test folders ------------------------------------------------------- */

#define MAX_FAKE 4
static struct { char root[1024]; char kind[4]; int go; } g_fake[MAX_FAKE];
static int g_nfake;

void psp_add_fake(const char *spec)
{
   char tmp[1100], *c;
   if (g_nfake >= MAX_FAKE)
      return;
   snprintf(tmp, sizeof(tmp), "%s", spec);
   strcpy(g_fake[g_nfake].kind, "ms0");
   while ((c = strrchr(tmp, ',')) != NULL)
   {
      if (!strcmp(c + 1, "ef0")) strcpy(g_fake[g_nfake].kind, "ef0");
      if (!strcmp(c + 1, "go")) g_fake[g_nfake].go = 1;
      *c = '\0';
   }
   u_slashes(tmp);
   if (tmp[0] && tmp[strlen(tmp) - 1] != '/')
      strncat(tmp, "/", sizeof(tmp) - strlen(tmp) - 1);
   snprintf(g_fake[g_nfake].root, sizeof(g_fake[0].root), "%s", tmp);
   g_nfake++;
}

int psp_fake_mode(void)
{
   return g_nfake > 0;
}

/* ---- allowed paths for the UI's image requests -------------------------- */

static CRITICAL_SECTION g_allow_cs;
static char *g_allowed[64];
static int g_nallowed;
static LONG g_allow_init;

static void allow_init(void)
{
   if (InterlockedCompareExchange(&g_allow_init, 1, 0) == 0)
   {
      InitializeCriticalSection(&g_allow_cs);
      InterlockedExchange(&g_allow_init, 2);
   }
   while (g_allow_init != 2)
      Sleep(1);
}

void psp_allow_path(const char *path)
{
   allow_init();
   EnterCriticalSection(&g_allow_cs);
   if (g_nallowed == 64)
   {
      free(g_allowed[0]);
      memmove(g_allowed, g_allowed + 1, 63 * sizeof(char *));
      g_nallowed--;
   }
   g_allowed[g_nallowed++] = _strdup(path);
   LeaveCriticalSection(&g_allow_cs);
}

int psp_path_allowed(const char *path)
{
   psp_dev d[8];
   char cache[1024];
   int n, i, ok = 0;
   if (strstr(path, ".."))
      return 0;
   art_cache_dir(cache, sizeof(cache));
   if (u_istarts(path, cache))
      return 1;
   n = psp_devices(d, 8);
   for (i = 0; i < n; i++)
      if (u_istarts(path, d[i].root))
         return 1;
   allow_init();
   EnterCriticalSection(&g_allow_cs);
   for (i = 0; i < g_nallowed; i++)
      if (u_ieq(path, g_allowed[i]))
         ok = 1;
   LeaveCriticalSection(&g_allow_cs);
   return ok;
}

/* ---- devices ------------------------------------------------------------ */

static void trim(char *s)
{
   size_t n = strlen(s);
   while (n && (s[n - 1] == ' ' || s[n - 1] == '\t'))
      s[--n] = '\0';
   while (s[0] == ' ')
      memmove(s, s + 1, strlen(s));
}

/* The USB storage's vendor, product and serial, from the volume. */
static void storage_names(char letter, char *product, size_t pcap, char *serial, size_t scap)
{
   wchar_t dev[8];
   HANDLE h;
   STORAGE_PROPERTY_QUERY q;
   unsigned char buf[1024];
   DWORD got = 0;
   product[0] = serial[0] = '\0';
   swprintf(dev, 8, L"\\\\.\\%c:", letter);
   h = CreateFileW(dev, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
   if (h == INVALID_HANDLE_VALUE)
      return;
   memset(&q, 0, sizeof(q));
   q.PropertyId = StorageDeviceProperty;
   q.QueryType = PropertyStandardQuery;
   if (DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &q, sizeof(q), buf, sizeof(buf), &got, NULL) &&
       got >= sizeof(STORAGE_DEVICE_DESCRIPTOR))
   {
      STORAGE_DEVICE_DESCRIPTOR *d = (STORAGE_DEVICE_DESCRIPTOR *)buf;
      char v[64] = "", p[64] = "";
      if (d->VendorIdOffset && d->VendorIdOffset < got)
         snprintf(v, sizeof(v), "%s", (char *)buf + d->VendorIdOffset);
      if (d->ProductIdOffset && d->ProductIdOffset < got)
         snprintf(p, sizeof(p), "%s", (char *)buf + d->ProductIdOffset);
      if (d->SerialNumberOffset && d->SerialNumberOffset < got)
         snprintf(serial, scap, "%s", (char *)buf + d->SerialNumberOffset);
      trim(v);
      trim(p);
      trim(serial);
      snprintf(product, pcap, "%s%s%s", v, v[0] ? " " : "", p);
   }
   CloseHandle(h);
}

/* ---- PSP/GAME and its category folders (shared/xw_core.h) ----------------
 * Categories Lite shows the folders directly in PSP/GAME that are not games
 * (or, with its prefix option, the CAT_<name> ones) as categories of the
 * games inside them; those are real folders.  GBAdhoc and entries are looked
 * for in PSP/GAME and one folder down, in every folder xw_is_container()
 * accepts: every mode of the plugin, read from the stick alone.  `fn` gets
 * the folder under PSP/GAME ("GBAdhoc", "CAT_Emu/GBAdhoc"), its full path and
 * the depth; nonzero stops the walk. */
typedef int (*game_dir_fn)(const char *rel, const char *dir, int depth, void *ctx);

/* Categories Lite's own test: EBOOT.PBP, PARAM.PBP or PBOOT.PBP in it. */
static int is_game_dir(const char *dir)
{
   static const char *pbp[] = { "EBOOT.PBP", "PARAM.PBP", "PBOOT.PBP" };
   char p[1400];
   int i;
   for (i = 0; i < 3; i++)
   {
      wchar_t *w;
      DWORD at;
      u_join(p, sizeof(p), dir, pbp[i]);
      w = u_wide(p);
      at = w ? GetFileAttributesW(w) : INVALID_FILE_ATTRIBUTES;
      free(w);
      if (at != INVALID_FILE_ATTRIBUTES)
         return 1;
   }
   return 0;
}

static int walk_game_dirs(const char *root, game_dir_fn fn, void *ctx)
{
   char game[1100], base[1300], pat[1400];
   char **cats = NULL;
   int ncat = 0, cap = 0, i, stop = 0;
   u_join(game, sizeof(game), root, "PSP/GAME");
   for (i = -1; i < ncat && !stop; i++)
   {
      wchar_t *w;
      WIN32_FIND_DATAW fd;
      HANDLE h;
      if (i < 0)
         snprintf(base, sizeof(base), "%s", game);
      else
         u_join(base, sizeof(base), game, cats[i]);
      u_join(pat, sizeof(pat), base, "*");
      w = u_wide(pat);
      h = w ? FindFirstFileW(w, &fd) : INVALID_HANDLE_VALUE;
      free(w);
      if (h == INVALID_HANDLE_VALUE)
         continue;
      do
      {
         char *name, dir[1500], rel[1100];
         if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == '.')
            continue;
         name = u_utf8(fd.cFileName);
         if (!name)
            continue;
         u_join(dir, sizeof(dir), base, name);
         if (i < 0)
            snprintf(rel, sizeof(rel), "%s", name);
         else
            snprintf(rel, sizeof(rel), "%s/%s", cats[i], name);
         stop = fn(rel, dir, i >= 0, ctx);
         /* CAT_<name> needs no look inside; any other folder is one if it is not a game */
         if (!stop && i < 0 && (xw_is_container(name, 1) || xw_is_container(name, is_game_dir(dir))))
         {
            if (ncat == cap)
            {
               int c = cap ? cap * 2 : 16;
               char **nc = (char **)realloc(cats, (size_t)c * sizeof(*nc));
               if (nc)
               {
                  cats = nc;
                  cap = c;
               }
            }
            if (ncat < cap)
               cats[ncat++] = _strdup(name);
         }
         free(name);
      } while (!stop && FindNextFileW(h, &fd));
      FindClose(h);
   }
   for (i = 0; i < ncat; i++)
      free(cats[i]);
   free(cats);
   return stop;
}

/* PARAM.SFO's TITLE of a PBP, read from its first sections only (a PSP
 * game's EBOOT can be tens of MB). */
static int pbp_title(const char *path, char *title, size_t cap)
{
   unsigned char head[0x2800];
   size_t got = 0;
   unsigned off0, off1;
   title[0] = '\0';
   if (u_read_head(path, head, sizeof(head), &got) != 0 || got < 40 || memcmp(head, "\0PBP", 4) != 0)
      return -1;
   off0 = head[8] | head[9] << 8 | head[10] << 16 | (unsigned)head[11] << 24;
   off1 = head[12] | head[13] << 8 | head[14] << 16 | (unsigned)head[15] << 24;
   if (off1 <= off0 || off1 > got)
      return -1;
   return xw_sfo_get_string(head + off0, off1 - off0, "TITLE", title, cap);
}

/* GBAdhoc's install on a storage: a folder with roms/ (and an EBOOT.PBP whose
 * PARAM.SFO title starts "GBAdhoc", named GBAdhoc), not an entry; in PSP/GAME
 * or a category folder.  The first best wins, the top of PSP/GAME first. */
typedef struct
{
   char *install, *title;
   size_t icap, tcap;
   int best;
} inst_find;

static int install_cand(const char *rel, const char *dir, int depth, void *ctx)
{
   inst_find *f = (inst_find *)ctx;
   const char *name = strrchr(rel, '/') ? strrchr(rel, '/') + 1 : rel;
   char p[1600], t[128] = "";
   int score = 0;
   (void)depth;
   u_join(p, sizeof(p), dir, "launch.ini");
   if (u_is_file(p))
      return 0;
   u_join(p, sizeof(p), dir, "roms");
   if (!u_is_dir(p))
      return 0;
   score = 1;
   u_join(p, sizeof(p), dir, "EBOOT.PBP");
   if (pbp_title(p, t, sizeof(t)) == 0 && u_istarts(t, "GBAdhoc"))
      score += 2;
   if (u_ieq(name, "GBAdhoc"))
      score += 4;
   if (score > f->best)
   {
      f->best = score;
      snprintf(f->install, f->icap, "PSP/GAME/%s", rel);
      snprintf(f->title, f->tcap, "%s", t);
   }
   return 0;
}

static void find_install_walk(const char *root, char *install, size_t icap, char *title, size_t tcap)
{
   inst_find f;
   install[0] = title[0] = '\0';
   f.install = install;
   f.icap = icap;
   f.title = title;
   f.tcap = tcap;
   f.best = 0;
   walk_game_dirs(root, install_cand, &f);
}

/* psp_devices() runs on the UI thread every poll and for every image request,
 * and the category-aware walk reads every top folder, so the install found on
 * a storage is kept for a few seconds.  A scan, make or remove forgets it. */
#define INSTALL_CACHE_MS 5000
static struct { char root[260]; DWORD at; char install[256]; char title[128]; } g_icache[8];
static void install_cache_clear(void) { memset(g_icache, 0, sizeof(g_icache)); }
static void find_install(const char *root, char *install, size_t icap, char *title, size_t tcap)
{
   DWORD now = GetTickCount();
   int i, slot = 0;
   for (i = 0; i < 8; i++)
   {
      if (g_icache[i].root[0] && !strcmp(g_icache[i].root, root) && now - g_icache[i].at < INSTALL_CACHE_MS)
      {
         snprintf(install, icap, "%s", g_icache[i].install);
         snprintf(title, tcap, "%s", g_icache[i].title);
         return;
      }
      if (g_icache[i].at < g_icache[slot].at || !g_icache[i].root[0])
         slot = i;
   }
   find_install_walk(root, install, icap, title, tcap);
   snprintf(g_icache[slot].root, sizeof(g_icache[slot].root), "%s", root);
   snprintf(g_icache[slot].install, sizeof(g_icache[slot].install), "%s", install);
   snprintf(g_icache[slot].title, sizeof(g_icache[slot].title), "%s", title);
   g_icache[slot].at = now;
}

static void fill_space(psp_dev *d)
{
   ULARGE_INTEGER fr, tot;
   wchar_t *w = u_wide(d->root);
   char env[32];
   if (w && GetDiskFreeSpaceExW(w, &fr, &tot, NULL))
   {
      d->free_mb = (double)fr.QuadPart / 1048576.0;
      d->total_mb = (double)tot.QuadPart / 1048576.0;
   }
   free(w);
   if (d->fake)
   {
      d->total_mb = 7629;
      d->free_mb = 212;
      if (GetEnvironmentVariableA("XMB_FAKE_FREE_MB", env, sizeof(env)))
         d->free_mb = atof(env);
   }
}

/* ---- which PSP this is ----
 * Queues, and the storage the app shows, were tied to a drive letter.  With
 * two PSPs, the second one gets the first one's letter the moment the first
 * is unplugged, and a queue interrupted on one was resumed onto the other
 * (audit H3).  So each storage carries its own id: 16 random hex digits in
 * PSP/COMMON/GBAdhocXMB/id.txt, written the first time the app sees a PSP's
 * storage (one that reports itself as a PSP, or has GBAdhoc on it) and read
 * ever after.  A PSP Go's two storages each have one. */
static void dev_uid_write(psp_dev *d);

/* While listing (every poll): only READ id.txt.  Nothing is written to a storage the
 * person has not chosen: dev_uid_write() runs from psp_scan, for the storage scanned. */
static void dev_uid(psp_dev *d)
{
   char dir[1100], p[1200];
   unsigned char head[40];
   size_t got = 0, i;
   d->uid[0] = '\0';
   u_join(dir, sizeof(dir), d->root, "PSP/COMMON/GBAdhocXMB");
   u_join(p, sizeof(p), dir, "id.txt");
   if (u_read_head(p, head, sizeof(head) - 1, &got) == 0 && got >= 16)
   {
      for (i = 0; i < got && i < 32 && ((head[i] >= '0' && head[i] <= '9') || (head[i] >= 'a' && head[i] <= 'f')); i++)
         d->uid[i] = (char)head[i];
      d->uid[i] = '\0';
      if (i >= 16)
         return;
      d->uid[0] = '\0';
   }
}

static void dev_uid_write(psp_dev *d)
{
   char dir[1100], p[1200];
   size_t i;
   if (d->uid[0] || d->lab)
      return;
   u_join(dir, sizeof(dir), d->root, "PSP/COMMON/GBAdhocXMB");
   u_join(p, sizeof(p), dir, "id.txt");
   if (!d->psp && !d->install[0])
      return;                       /* some other drive with a PSP folder: not written to */
   {
      unsigned char r[8];
      char id[20];
      if (BCryptGenRandom(NULL, r, sizeof(r), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0)
         return;
      for (i = 0; i < 8; i++)
         snprintf(id + i * 2, 3, "%02x", r[i]);
      id[16] = '\n';
      if (u_mkdirs(dir) == 0 && u_write_durable(p, id, 17) == 0)
      {
         id[16] = '\0';
         snprintf(d->uid, sizeof(d->uid), "%s", id);
         u_log("%s: this storage is now %s (PSP/COMMON/GBAdhocXMB/id.txt)", d->root, d->uid);
      }
   }
}

/* A Lab console's Memory Stick (GBAdhoc-Lab): it has GBALAB/ at the top and is mounted on
 * this PC only during the Lab's card windows, which may unmount it at any moment; the Lab
 * forbids any PC write outside GBALAB/.  Such a volume is not listed as a PSP at all (no
 * scan, no id.txt, no art, no entries, no recovery can reach it through psp_find); the
 * UI is told only that it is there ("Lab console (ignored)").  The test is one directory
 * check, before anything else is read. */
static char g_lab_seen[26];
static int is_lab_volume(const char *root)
{
   char p[1100];
   u_join(p, sizeof(p), root, "GBALAB");
   return u_is_dir(p);
}
static void lab_note(char letter, const char *root)
{
   int k = letter >= 'A' && letter <= 'Z' ? letter - 'A' : -1;
   if (k >= 0 && g_lab_seen[k])
      return;
   if (k >= 0)
      g_lab_seen[k] = 1;
   u_log("%s: a Lab console's card (GBALAB/): ignored, never read or written", root);
}

static int g_nlab;
static char g_lab_root[8][1024];

int psp_devices(psp_dev *out, int cap)
{
   int n = 0, i;
   g_nlab = 0;
   if (g_nfake)
   {
      for (i = 0; i < g_nfake && n < cap; i++)
      {
         char p[1100];
         psp_dev *d = &out[n];
         u_join(p, sizeof(p), g_fake[i].root, "PSP");
         if (!u_is_dir(p))
            continue;               /* "unplugged" */
         if (is_lab_volume(g_fake[i].root))
         {
            lab_note(0, g_fake[i].root);
            if (g_nlab < 8)
               snprintf(g_lab_root[g_nlab++], sizeof(g_lab_root[0]), "%s", g_fake[i].root);
            continue;
         }
         memset(d, 0, sizeof(*d));
         snprintf(d->id, sizeof(d->id), "F%d", i);
         snprintf(d->root, sizeof(d->root), "%s", g_fake[i].root);
         snprintf(d->kind, sizeof(d->kind), "%s", g_fake[i].kind);
         snprintf(d->label, sizeof(d->label), "%s", !strcmp(d->kind, "ef0") ? "Internal storage" : "Memory Stick");
         snprintf(d->product, sizeof(d->product), "test folder");
         snprintf(d->serial, sizeof(d->serial), "%s", g_fake[i].go ? "FAKEGO" : "");
         d->go = g_fake[i].go;
         d->psp = 1;
         d->fake = 1;
         fill_space(d);
         find_install(d->root, d->install, sizeof(d->install), d->install_title, sizeof(d->install_title));
         dev_uid(d);
         n++;
      }
      return n;
   }
   /* Tests: real volumes OFF.  XMB_NO_REAL_VOLUMES=1, and always under XMB_TEST_OFFSCREEN=1:
    * no drive letter is looked at, ever, even with no --fake-psp (a PC running the tests
    * may have the owner's PSP or a Lab console's card mounted).  The real path below logs
    * "volumes: looking at drive letters" once; the test scripts fail on that line. */
   {
      char v[8];
      DWORD k1 = GetEnvironmentVariableA("XMB_NO_REAL_VOLUMES", v, sizeof(v));
      int off = k1 > 0 && k1 < sizeof(v) && !strcmp(v, "1");
      DWORD k2 = GetEnvironmentVariableA("XMB_TEST_OFFSCREEN", v, sizeof(v));
      off = off || (k2 > 0 && k2 < sizeof(v) && !strcmp(v, "1"));
      if (off)
      {
         static LONG said;
         if (InterlockedExchange(&said, 1) == 0)
            u_log("test: real volumes are off: no drive letter is looked at");
         return 0;
      }
   }
   {
      static LONG said_real;
      DWORD mask;
      if (InterlockedExchange(&said_real, 1) == 0)
         u_log("volumes: looking at drive letters");
      mask = GetLogicalDrives();
      UINT old = SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
      char sysdrv[8] = "C";
      GetEnvironmentVariableA("SystemDrive", sysdrv, sizeof(sysdrv));
      for (i = 2; i < 26 && n < cap; i++)
      {
         wchar_t r[4] = { (wchar_t)('A' + i), ':', '\\', 0 }, lab[64] = L"";
         UINT t;
         char p[16];
         psp_dev *d = &out[n];
         if (!(mask & (1u << i)) || (char)('A' + i) == sysdrv[0])
            continue;
         t = GetDriveTypeW(r);
         if (t != DRIVE_REMOVABLE && t != DRIVE_FIXED)
            continue;
         {
            char root[8];
            snprintf(root, sizeof(root), "%c:/", 'A' + i);
            if (is_lab_volume(root))
            {
               lab_note((char)('A' + i), root);
               if (g_nlab < 8)
                  snprintf(g_lab_root[g_nlab++], sizeof(g_lab_root[0]), "%s", root);
               continue;
            }
         }
         snprintf(p, sizeof(p), "%c:/PSP", 'A' + i);
         if (!u_is_dir(p))
            continue;
         memset(d, 0, sizeof(*d));
         snprintf(d->id, sizeof(d->id), "%c", 'A' + i);
         snprintf(d->root, sizeof(d->root), "%c:/", 'A' + i);
         snprintf(d->letter, sizeof(d->letter), "%c:", 'A' + i);
         if (GetVolumeInformationW(r, lab, 64, NULL, NULL, NULL, NULL, 0))
         {
            char *l = u_utf8(lab);
            snprintf(d->label, sizeof(d->label), "%s", l ? l : "");
            free(l);
         }
         storage_names((char)('A' + i), d->product, sizeof(d->product), d->serial, sizeof(d->serial));
         d->psp = strstr(d->product, "PSP") != NULL;
         /* SONY "PSP" SS is a PSP Go's internal storage (ef0:) */
         strcpy(d->kind, d->psp && strstr(d->product, "\" SS") ? "ef0" : "ms0");
         fill_space(d);
         find_install(d->root, d->install, sizeof(d->install), d->install_title, sizeof(d->install_title));
         dev_uid(d);
         n++;
      }
      SetErrorMode(old);
   }
   /* a PSP Go: two storages, one serial, one of them SS */
   for (i = 0; i < n; i++)
   {
      int j;
      if (!strcmp(out[i].kind, "ef0"))
         out[i].go = 1;
      for (j = 0; j < n; j++)
         if (j != i && out[i].serial[0] && !strcmp(out[i].serial, out[j].serial) &&
             !strcmp(out[j].kind, "ef0"))
            out[i].go = 1;
   }
   return n;
}

int psp_find(const char *id, psp_dev *out)
{
   psp_dev d[8];
   int n = psp_devices(d, 8), i;
   for (i = 0; i < n; i++)
      if (!strcmp(d[i].id, id))
      {
         *out = d[i];
         return 0;
      }
   return -1;
}

static void dev_json(sb *b, const psp_dev *d)
{
   sb_add(b, "{");
   sb_kv_str(b, "id", d->id);
   sb_kv_str(b, "uid", d->uid);
   sb_kv_str(b, "root", d->root);
   sb_kv_str(b, "letter", d->letter);
   sb_kv_str(b, "label", d->label);
   sb_kv_str(b, "product", d->product);
   sb_kv_str(b, "serial", d->serial);
   sb_kv_str(b, "kind", d->kind);
   sb_kv_bool(b, "go", d->go);
   sb_kv_bool(b, "psp", d->psp);
   sb_kv_bool(b, "fake", d->fake);
   sb_kv_num(b, "totalMB", (double)(long long)(d->total_mb * 10) / 10);
   sb_kv_num(b, "freeMB", (double)(long long)(d->free_mb * 10) / 10);
   sb_kv_str(b, "install", d->install);
   sb_kv_str(b, "installTitle", d->install_title);
   sb_add(b, "}");
}

void psp_devices_json(sb *b)
{
   psp_dev d[8];
   int n = psp_devices(d, 8), i;
   sb_add(b, "[");
   for (i = 0; i < n; i++)
   {
      if (i)
         sb_add(b, ",");
      dev_json(b, &d[i]);
   }
   /* the Lab's cards: shown as "Lab console (ignored)", never a target (psp_find never
    * returns one: they are not in psp_devices' list) */
   for (i = 0; i < g_nlab; i++)
   {
      char id[16];
      if (n + i)
         sb_add(b, ",");
      sb_add(b, "{");
      snprintf(id, sizeof(id), "lab:%d", i);
      sb_kv_str(b, "id", id);
      sb_kv_bool(b, "lab", 1);
      sb_kv_str(b, "letter", g_lab_root[i][1] == ':' ? (char[]){ g_lab_root[i][0], ':', 0 } : "");
      sb_kv_str(b, "root", g_lab_root[i]);
      sb_add(b, "}");
   }
   sb_add(b, "]");
}

/* ---- recovery: finish or undo what an unplug interrupted ---------------- */

/* <xmb>/stage/<folder>/      an entry being written
 * <xmb>/stage/<folder>.ready all of it is written and flushed
 * <xmb>/trash/<folder>/      the entry it replaces, until the swap
 * PSP/GAME only ever sees a whole entry: the stage moves in by one rename,
 * so <xmb> is on the entry's own storage: <GBAdhoc>/xmb, or PSP/xmb on a
 * storage with no GBAdhoc (a PSP Go's other one, where an entry is updated
 * in place).  An entry in a category folder, PSP/GAME/<category>/<name>, is
 * staged as "<category>~<name>" (a name never holds '~', so the last one
 * splits it); a stage with no '~' goes to the top of PSP/GAME, as before. */
static void work_dir(const psp_dev *d, int gbadhoc, char *out, size_t cap)
{
   char base[1300];
   if (gbadhoc)
      u_join(base, sizeof(base), d->root, d->install);
   else
      u_join(base, sizeof(base), d->root, "PSP");
   u_join(out, cap, base, "xmb");
}

static void stage_writer(const psp_dev *d, char *out, size_t cap)
{
   work_dir(d, d->install[0] != '\0', out, cap);
}

static void stage_name(const char *folder, char *out, size_t cap)
{
   size_t i;
   snprintf(out, cap, "%s", folder);
   for (i = 0; out[i]; i++)
      if (out[i] == '/')
         out[i] = '~';
}

static void stage_folder(const char *name, char *out, size_t cap)
{
   char *t;
   snprintf(out, cap, "%s", name);
   t = strrchr(out, '~');
   if (t)
      *t = '/';
}

/* <root>/PSP/GAME/<folder>, its category folder made if it is missing */
static void game_path(const psp_dev *d, const char *folder, char *out, size_t cap, int make_cat)
{
   char g[1100];
   u_join(g, sizeof(g), d->root, "PSP/GAME");
   u_join(out, cap, g, folder);
   if (make_cat && strchr(folder, '/'))
   {
      char c[1500], *sl;
      snprintf(c, sizeof(c), "%s", out);
      sl = strrchr(c, '/');
      *sl = '\0';
      u_mkdirs(c);
   }
}

static void recover_in(const psp_dev *d, const char *xmb, sb *log)
{
   char stage[1400], trash[1400], pat[1500];
   wchar_t *w;
   WIN32_FIND_DATAW fd;
   HANDLE h;
   if (!u_is_dir(xmb))
      return;
   u_join(stage, sizeof(stage), xmb, "stage");
   u_join(trash, sizeof(trash), xmb, "trash");
   u_join(pat, sizeof(pat), stage, "*");
   w = u_wide(pat);
   h = w ? FindFirstFileW(w, &fd) : INVALID_HANDLE_VALUE;
   free(w);
   if (h != INVALID_HANDLE_VALUE)
   {
      do
      {
         char *name, sdir[1600], mark[1700], fin[1600], tdir[1600], folder[1100];
         if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == '.')
            continue;
         name = u_utf8(fd.cFileName);
         if (!name)
            continue;
         u_join(sdir, sizeof(sdir), stage, name);
         snprintf(mark, sizeof(mark), "%s.ready", sdir);
         stage_folder(name, folder, sizeof(folder));
         game_path(d, folder, fin, sizeof(fin), u_is_file(mark));
         u_join(tdir, sizeof(tdir), trash, name);
         if (u_is_file(mark))
         {
            /* written in full: put it in place (an update: the old entry aside
             * first, into a trash folder that may not be there yet, as the
             * unplug came before psp_make made it) */
            if (u_is_dir(fin))
            {
               u_rmtree(tdir);
               u_mkdirs(trash);
               u_move(fin, tdir);
            }
            if (u_move(sdir, fin) == 0)
            {
               DeleteFileW((w = u_wide(mark)));
               free(w);
               u_rmtree(tdir);
               if (log)
               {
                  if (log->n > 1) sb_add(log, ",");
                  sb_add(log, "{");
                  sb_kv_str(log, "folder", folder);
                  sb_kv_str(log, "did", "finished");
                  sb_add(log, "}");
               }
               u_log("recover: finished %s", folder);
            }
         }
         else
         {
            /* half-written: it never reached PSP/GAME; drop it */
            u_rmtree(sdir);
            if (log)
            {
               if (log->n > 1) sb_add(log, ",");
               sb_add(log, "{");
               sb_kv_str(log, "folder", folder);
               sb_kv_str(log, "did", "discarded");
               sb_add(log, "}");
            }
            u_log("recover: discarded half-written %s", folder);
         }
         free(name);
      } while (FindNextFileW(h, &fd));
      FindClose(h);
   }
   /* a replaced entry whose new one never arrived: put the old one back */
   u_join(pat, sizeof(pat), trash, "*");
   w = u_wide(pat);
   h = w ? FindFirstFileW(w, &fd) : INVALID_HANDLE_VALUE;
   free(w);
   if (h != INVALID_HANDLE_VALUE)
   {
      do
      {
         char *name, tdir[1600], fin[1600], folder[1100];
         if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == '.')
            continue;
         name = u_utf8(fd.cFileName);
         if (!name)
            continue;
         u_join(tdir, sizeof(tdir), trash, name);
         stage_folder(name, folder, sizeof(folder));
         game_path(d, folder, fin, sizeof(fin), 0);
         if (u_is_dir(fin))
            u_rmtree(tdir);
         else
         {
            game_path(d, folder, fin, sizeof(fin), 1);
            if (u_move(tdir, fin) == 0 && log)
            {
               if (log->n > 1) sb_add(log, ",");
               sb_add(log, "{");
               sb_kv_str(log, "folder", folder);
               sb_kv_str(log, "did", "restored");
               sb_add(log, "}");
            }
         }
         free(name);
      } while (FindNextFileW(h, &fd));
      FindClose(h);
   }
   /* the working folders go once empty */
   w = u_wide(trash); RemoveDirectoryW(w); free(w);
   w = u_wide(stage); RemoveDirectoryW(w); free(w);
   w = u_wide(xmb); RemoveDirectoryW(w); free(w);
}

/* Finish or undo what an unplug interrupted on storage `d`: in GBAdhoc's
 * working folder and in PSP/xmb (writes to a storage with no GBAdhoc). */
static void recover(const psp_dev *d, sb *log)
{
   char xmb[1400];
   if (d->install[0])
   {
      work_dir(d, 1, xmb, sizeof(xmb));
      recover_in(d, xmb, log);
   }
   work_dir(d, 0, xmb, sizeof(xmb));
   recover_in(d, xmb, log);
}

/* ---- scanning ----------------------------------------------------------- */

typedef struct
{
   char path[1100];      /* absolute, '/' */
   long long size;
} rom_file;

typedef struct
{
   rom_file *f;
   int n, cap;
} rom_list;

static int is_rom_ext(const char *e)
{
   return u_ieq(e, "gba") || u_ieq(e, "gbc") || u_ieq(e, "gb");
}

static void walk(const char *dir, int depth, rom_list *l, psp_prog cb, void *ctx)
{
   char pat[1200];
   wchar_t *w;
   WIN32_FIND_DATAW fd;
   HANDLE h;
   if (depth > 4 || l->n >= 2000)
      return;
   u_join(pat, sizeof(pat), dir, "*");
   w = u_wide(pat);
   h = w ? FindFirstFileW(w, &fd) : INVALID_HANDLE_VALUE;
   free(w);
   if (h == INVALID_HANDLE_VALUE)
      return;
   do
   {
      char *name, p[1200];
      if (fd.cFileName[0] == '.')
         continue;
      name = u_utf8(fd.cFileName);
      if (!name)
         continue;
      u_join(p, sizeof(p), dir, name);
      if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
      {
         /* GBAdhoc 4.6 keeps saves/ and states/ beside (or under) roms/: never ROMs */
         if (!u_ieq(name, "saves") && !u_ieq(name, "states") && !u_ieq(name, "xmb"))
            walk(p, depth + 1, l, cb, ctx);
      }
      else if (is_rom_ext(u_ext(name)))
      {
         if (l->n == l->cap)
         {
            int c = l->cap ? l->cap * 2 : 64;
            rom_file *nf = (rom_file *)realloc(l->f, (size_t)c * sizeof(*nf));
            if (!nf)
            {
               free(name);
               break;
            }
            l->f = nf;
            l->cap = c;
         }
         snprintf(l->f[l->n].path, sizeof(l->f[0].path), "%s", p);
         l->f[l->n].size = (long long)fd.nFileSizeHigh << 32 | fd.nFileSizeLow;
         l->n++;
      }
      free(name);
   } while (FindNextFileW(h, &fd));
   FindClose(h);
}

static void prog_kv(psp_prog cb, void *ctx, const char *k1, const char *v1, const char *k2,
                    const char *v2, double p)
{
   sb b;
   if (!cb)
      return;
   sb_init(&b);
   sb_add(&b, "{");
   if (k1) sb_kv_str(&b, k1, v1);
   if (k2) sb_kv_str(&b, k2, v2);
   if (p >= 0) sb_kv_num(&b, "p", p);
   sb_add(&b, "}");
   cb(ctx, b.s);
   sb_free(&b);
}

/* A save next to the ROM, as GBAdhoc names it (.sav, .gbc.sav, .gb.sav). */
static int has_save(const char *path, const char *sys)
{
   char p[1200], *dot;
   snprintf(p, sizeof(p), "%s", path);
   dot = strrchr(p, '.');
   if (!dot || dot < strrchr(p, '/'))
      return 0;
   *dot = '\0';
   {
      char q[1300];
      snprintf(q, sizeof(q), "%s%s", p, !strcmp(sys, "GBA") ? ".sav" : !strcmp(sys, "GBC") ? ".gbc.sav" : ".gb.sav");
      if (u_is_file(q))
         return 1;
      snprintf(q, sizeof(q), "%s.sav", p);
      return u_is_file(q);
   }
}

/* ... or in GBAdhoc's saves/ folder (4.6.0-beta.4 and later, 5.0.0): saves/ mirrors roms/, so
 * roms/GBA/hacks/Game.gba saves to saves/GBA/hacks/Game.sav and nowhere else (GBAdhoc's
 * sidecar_dirs.h).  A ROM outside roms/ keeps its save beside it (has_save). */
static int has_save_in(const char *inst, const char *path, const char *sys)
{
   const char *suf = !strcmp(sys, "GBA") ? ".sav" : !strcmp(sys, "GBC") ? ".gbc.sav" : ".gb.sav";
   char q[1700], roms[1300];
   if (!inst[0])
      return 0;
   u_join(roms, sizeof(roms), inst, "roms/");
   if (u_istarts(path, roms))
   {
      char rel[1200], *dot;
      snprintf(rel, sizeof(rel), "%s", path + strlen(roms));
      dot = strrchr(rel, '.');
      if (dot && dot > strrchr(rel, '/'))
      {
         *dot = '\0';
         snprintf(q, sizeof(q), "%s/saves/%s%s", inst, rel, suf);
         if (u_is_file(q))
            return 1;
      }
   }
   return 0;
}

static void game_id(const char *path, char *out)
{
   char low[1200];
   size_t i;
   for (i = 0; path[i] && i < sizeof(low) - 1; i++)
      low[i] = path[i] >= 'A' && path[i] <= 'Z' ? (char)(path[i] + 32) : path[i];
   low[i] = '\0';
   sprintf(out, "g%08lx", xw_crc32(0, low, i));
}

/* The ROM as launch.ini names it, from the storage it is on: `out` (rom)
 * in long names, always; `out8` (rom8) the same path in FAT 8.3 names when a
 * part of it is not ASCII, else "".  Which of the two the PSP's firmware
 * opens, and so which GBAdhoc's own list keys the save on, is settled on the
 * PSP by the entry's launcher (shared/rom_resolve.h); this app cannot know. */
static void launch_rom(const psp_dev *d, const char *path, char *out, size_t cap, char *out8, size_t cap8)
{
   char roms[1300];
   out8[0] = '\0';
   u_join(roms, sizeof(roms), d->root, d->install);
   u_join(roms, sizeof(roms), roms, "roms/");
   if (d->install[0] && u_istarts(path, roms))
   {
      xw_rom_for_psp(path, path + strlen(roms), out, cap, out8, cap8);
      return;
   }
   /* outside GBAdhoc's roms folder: an absolute ms0:/ (or ef0:/) path */
   {
      char rel[1200], rel8[1200];
      xw_rom_for_psp(path, path + strlen(d->root), rel, sizeof(rel), rel8, sizeof(rel8));
      snprintf(out, cap, "%s:/%s", d->kind, rel);
      if (rel8[0])
         snprintf(out8, cap8, "%s:/%s", d->kind, rel8);
   }
}

typedef struct
{
   char dir[1100];
   char folder[1100];    /* under PSP/GAME: "XMB_x", or "CAT_GBA/XMB_x" in a category */
   char dev[16];         /* the storage it is on (a PSP Go has two) */
   xw_entry_info info;
   char rom_abs[1300];
   int gb_moved;         /* launch.ini's gbadhoc is gone: GBAdhoc moved */
   int matched;          /* a game has it */
} entry_rec;

typedef struct
{
   const psp_dev *d, *main;
   const psp_dev *other;   /* a PSP Go's other storage (NULL: none connected) */
   entry_rec *list;
   int n, cap;
} entry_scan;

/* launch.ini's gbadhoc, where the launcher looks first: on the entry's own
 * storage, then (a PSP Go) the other one, whichever is shown.  "" = in neither. */
static void entry_install(const entry_scan *es, const char *gb, char *out, size_t cap)
{
   const char *g = gb[0] ? gb : "PSP/GAME/GBAdhoc";
   char p[1500];
   out[0] = '\0';
   u_join(p, sizeof(p), es->d->root, g);
   u_join(p, sizeof(p), p, "EBOOT.PBP");
   if (u_is_file(p))
   {
      u_join(out, cap, es->d->root, g);
      return;
   }
   if (es->other)
   {
      u_join(p, sizeof(p), es->other->root, g);
      u_join(p, sizeof(p), p, "EBOOT.PBP");
      if (u_is_file(p))
         u_join(out, cap, es->other->root, g);
   }
}

static int entry_cand(const char *rel, const char *dir, int depth, void *ctx)
{
   entry_scan *es = (entry_scan *)ctx;
   entry_rec e;
   (void)depth;
   memset(&e, 0, sizeof(e));
   snprintf(e.dir, sizeof(e.dir), "%s", dir);
   snprintf(e.folder, sizeof(e.folder), "%s", rel);
   snprintf(e.dev, sizeof(e.dev), "%s", es->d->id);
   if (xw_read_entry(e.dir, xw_launcher_pbp, xw_launcher_pbp_len, &e.info) != 0)
      return 0;
   /* where its ROM is */
   if (strchr(e.info.rom, ':'))
   {
      const char *c = strchr(e.info.rom, ':');
      snprintf(e.rom_abs, sizeof(e.rom_abs), "%s%s", es->d->root, c[1] == '/' ? c + 2 : c + 1);
   }
   else
   {
      char inst[1300];
      entry_install(es, e.info.gbadhoc, inst, sizeof(inst));
      if (!inst[0] && es->main->install[0] && !strchr(e.info.gbadhoc, ':'))
      {
         /* GBAdhoc moved since the entry was made (into a category, out of
          * one): this version's launcher still finds it, an older one does
          * not.  Its ROM is where GBAdhoc is now; Update rewrites launch.ini. */
         e.gb_moved = 1;
         u_join(inst, sizeof(inst), es->main->root, es->main->install);
      }
      else if (!inst[0])
         u_join(inst, sizeof(inst), es->d->root, e.info.gbadhoc[0] ? e.info.gbadhoc : es->d->install);
      u_join(inst, sizeof(inst), inst, "roms");
      u_join(e.rom_abs, sizeof(e.rom_abs), inst, e.info.rom);
   }
   /* launch.ini may name the ROM in 8.3 names, whole or in part (entries made by
    * 0.2.0-beta.1; by the PSP app where the firmware opens such a name only that
    * way): the file's own long path, so the entry is matched to its game */
   if (strchr(e.rom_abs, '~'))
   {
      wchar_t *w = u_wide(e.rom_abs), lp[1024];
      DWORD n = w ? GetLongPathNameW(w, lp, 1024) : 0;
      free(w);
      if (n > 0 && n < 1024)
      {
         char *s = u_utf8(lp);
         if (s && strlen(s) < sizeof(e.rom_abs))
         {
            u_slashes(s);
            snprintf(e.rom_abs, sizeof(e.rom_abs), "%s", s);
         }
         free(s);
      }
   }
   if (es->n == es->cap)
   {
      int c = es->cap ? es->cap * 2 : 16;
      entry_rec *ne = (entry_rec *)realloc(es->list, (size_t)c * sizeof(*ne));
      if (!ne)
         return 1;
      es->list = ne;
      es->cap = c;
   }
   es->list[es->n++] = e;
   return 0;
}

/* The entries on storage `d`, in PSP/GAME and its category folders; `main`
 * is the storage being shown (GBAdhoc's), the same or a Go's other one;
 * `other` is the Go's storage that is not `d` (NULL: not a Go, or not there). */
static int scan_entries(const psp_dev *d, const psp_dev *main, const psp_dev *other, entry_rec **out)
{
   entry_scan es;
   es.d = d;
   es.main = main;
   es.other = other;
   es.list = NULL;
   es.n = es.cap = 0;
   walk_game_dirs(d->root, entry_cand, &es);
   *out = es.list;
   return es.n;
}

static void entry_json(sb *b, const entry_rec *e, const char *dev_id)
{
   char url[2600], enc[2400], eboot[1200];
   sb_add(b, "{");
   sb_kv_str(b, "dev", e->dev[0] ? e->dev : dev_id);
   sb_kv_str(b, "folder", e->folder);
   sb_kv_str(b, "dir", e->dir);
   sb_kv_str(b, "title", e->info.title);
   sb_kv_str(b, "rom", e->info.rom);
   sb_kv_str(b, "gbadhoc", e->info.gbadhoc);
   sb_kv_bool(b, "launcher", e->info.launcher == 1);
   sb_kv_bool(b, "gbMoved", e->gb_moved);
   sb_kv_bool(b, "romOk", u_is_file(e->rom_abs));
   sb_kv_str(b, "romAbs", e->rom_abs);
   sb_kv_num(b, "kb", (double)(e->info.pbp_len / 1024));
   u_join(eboot, sizeof(eboot), e->dir, "EBOOT.PBP");
   u_urlenc(eboot, enc, sizeof(enc), 0);
   if (e->info.has_icon)
   {
      snprintf(url, sizeof(url), "https://xmb.gbadhoc/pbp?s=1&p=%s", enc);
      sb_kv_str(b, "iconUrl", url);
   }
   if (e->info.has_pic)
   {
      snprintf(url, sizeof(url), "https://xmb.gbadhoc/pbp?s=4&p=%s", enc);
      sb_kv_str(b, "picUrl", url);
   }
   {
      WIN32_FILE_ATTRIBUTE_DATA fa;
      wchar_t *w = u_wide(eboot);
      if (w && GetFileAttributesExW(w, GetFileExInfoStandard, &fa))
      {
         ULARGE_INTEGER t;
         t.LowPart = fa.ftLastWriteTime.dwLowDateTime;
         t.HighPart = fa.ftLastWriteTime.dwHighDateTime;
         sb_kv_num(b, "made", (double)((t.QuadPart / 10000000ULL) - 11644473600ULL));
      }
      free(w);
   }
   sb_add(b, "}");
}

static void file_url(const char *path, char *out, size_t cap)
{
   char enc[2400];
   u_urlenc(path, enc, sizeof(enc), 0);
   snprintf(out, cap, "https://xmb.gbadhoc/fs?p=%s", enc);
}

int psp_scan(const jv *args, psp_prog cb, void *ctx, sb *out, char *err, size_t cap)
{
   install_cache_clear();   /* GBAdhoc may have moved: walk again */
   psp_dev d, all[8];
   rom_list roms = { 0, 0, 0 };
   entry_rec *ent = NULL;
   int nent = 0, i, k, nall, ngba = 0, ngbc = 0, ngb = 0, shown = 0, *dup_of = NULL, *copies = NULL;
   char inst[1300], dir[1300], **folder_of;
   const jv *folders = jv_get(args, "folders");
   sb rec;

   if (psp_find(jv_str(args, "dev", ""), &d) != 0)
   {
      snprintf(err, cap, "The PSP is not connected.");
      return -1;
   }
   dev_uid_write(&d);      /* the storage the person is working on: its id, once */
   sb_init(&rec);
   sb_add(&rec, "[");
   prog_kv(cb, ctx, "msg", "Looking for GBAdhoc…", "file", d.root, 5);
   recover(&d, &rec);
   u_join(inst, sizeof(inst), d.root, d.install);
   /* the folders: GBAdhoc's roms, then the ones the player added */
   if (d.install[0])
   {
      char m[300];
      snprintf(m, sizeof(m), "%s found", d.install_title[0] ? d.install_title : "GBAdhoc");
      prog_kv(cb, ctx, "msg", m, "file", inst, 15);
      u_join(dir, sizeof(dir), inst, "roms");
      prog_kv(cb, ctx, "msg", "Scanning for ROMs…", "file", dir, 20);
      walk(dir, 0, &roms, cb, ctx);
   }
   for (i = 0; i < jv_len(folders); i++)
   {
      const jv *f = jv_at(folders, i);
      if (!f || f->t != JV_STR || !f->s[0])
         continue;
      u_join(dir, sizeof(dir), d.root, f->s);
      if (d.install[0])
      {
         char r[1300];
         u_join(r, sizeof(r), inst, "roms");
         if (u_istarts(dir, r))
            continue;                       /* already walked */
      }
      prog_kv(cb, ctx, "msg", "Scanning for ROMs…", "file", dir, 20 + 20.0 * i / (jv_len(folders) + 1));
      walk(dir, 0, &roms, cb, ctx);
   }
   for (i = 0; i < roms.n; i++)
   {
      const char *e = u_ext(roms.f[i].path);
      if (u_ieq(e, "gba")) ngba++;
      else if (u_ieq(e, "gbc")) ngbc++;
      else ngb++;
   }
   prog_kv(cb, ctx, "msg", "Getting the No-Intro lists ready…", "file", "libretro-database", 40);
   art_prepare_dats(ngba > 0, ngbc > 0 || ngb > 0, ngb > 0 || ngbc > 0, cb, ctx);

   /* a PSP Go: its other storage, where the launcher also looks for GBAdhoc */
   nall = psp_devices(all, 8);
   {
      const psp_dev *other = NULL;
      for (k = 0; k < nall && !other; k++)
         if (d.go && all[k].go && strcmp(all[k].id, d.id) && !strcmp(all[k].serial, d.serial))
            other = &all[k];
      nent = scan_entries(&d, &d, other, &ent);
   }
   /* and the entries there too */
   for (k = 0; k < nall; k++)
      if (d.go && all[k].go && strcmp(all[k].id, d.id) && !strcmp(all[k].serial, d.serial))
      {
         entry_rec *more = NULL;
         int nm, j;
         recover(&all[k], &rec);     /* an update there, interrupted */
         nm = scan_entries(&all[k], &d, &d, &more);
         entry_rec *ne = (entry_rec *)realloc(ent, (size_t)(nent + nm + 1) * sizeof(*ne));
         if (ne)
         {
            ent = ne;
            for (j = 0; j < nm; j++)
               ent[nent++] = more[j];
         }
         free(more);
      }

   /* The same ROM twice in the folders walked (roms/Tetris.gb beside roms/GB/Tetris.gb, a copy
    * left where an older layout had it) is one game, not two rows with one title: same name,
    * same size, same CRC-32.  The copy kept is the one an XMB entry starts, else the one in
    * GBAdhoc's own folder for its system (roms/GBA, roms/GB, roms/GBC), else the first. */
   dup_of = (int *)calloc((size_t)(roms.n ? roms.n : 1), sizeof(int));
   copies = (int *)calloc((size_t)(roms.n ? roms.n : 1), sizeof(int));
   if (dup_of && copies)
   {
      unsigned long *crc = (unsigned long *)calloc((size_t)roms.n + 1, sizeof(*crc));
      char *have = (char *)calloc((size_t)roms.n + 1, 1);
      for (i = 0; i < roms.n; i++)
         dup_of[i] = -1;
      for (i = 0; i < roms.n && crc && have; i++)
      {
         if (dup_of[i] >= 0)
            continue;
         for (k = i + 1; k < roms.n; k++)
         {
            if (dup_of[k] >= 0 || roms.f[k].size != roms.f[i].size ||
                !u_ieq(u_base(roms.f[k].path), u_base(roms.f[i].path)))
               continue;
            if (!have[i]) have[i] = u_file_crc(roms.f[i].path, &crc[i]) == 0 ? 1 : 2;
            if (!have[k]) have[k] = u_file_crc(roms.f[k].path, &crc[k]) == 0 ? 1 : 2;
            if (have[i] == 1 && have[k] == 1 && crc[i] == crc[k])
               dup_of[k] = i;
         }
      }
      /* the keeper of each group */
      for (i = 0; i < roms.n && crc && have; i++)
      {
         int best = i, bs = -1;
         if (dup_of[i] >= 0)
            continue;
         for (k = i; k < roms.n; k++)
         {
            int sc = 0, j2;
            char lrk[1300], lr8k[1300], sys[8], want[1400];
            const char *e = u_ext(roms.f[k].path);
            if (k != i && dup_of[k] != i)
               continue;
            launch_rom(&d, roms.f[k].path, lrk, sizeof(lrk), lr8k, sizeof(lr8k));
            for (j2 = 0; j2 < nent; j2++)
               if (u_ieq(ent[j2].rom_abs, roms.f[k].path) || u_ieq(ent[j2].info.rom, lrk))
                  sc += 4;
            snprintf(sys, sizeof(sys), "%s", u_ieq(e, "gba") ? "GBA" : u_ieq(e, "gbc") ? "GBC" : "GB");
            snprintf(want, sizeof(want), "%s/roms/%s/", inst, sys);
            if (d.install[0] && u_istarts(roms.f[k].path, want))
               sc += 2;
            if (sc > bs)
            {
               bs = sc;
               best = k;
            }
         }
         if (best != i)
         {
            /* the keeper leads the group */
            for (k = i; k < roms.n; k++)
               if (k == i || dup_of[k] == i)
                  dup_of[k] = best;
            dup_of[best] = -1;
         }
      }
      for (i = 0; i < roms.n; i++)
         if (dup_of[i] >= 0)
         {
            copies[dup_of[i]]++;
            u_log("scan: %s is a copy of %s: listed once", roms.f[i].path, roms.f[dup_of[i]].path);
         }
      free(crc);
      free(have);
   }
   sb_add(out, "{");
   sb_kv_str(out, "dev", d.id);
   sb_kv_str(out, "uid", d.uid);          /* (written just now if it had none) */
   sb_kv_str(out, "install", d.install);
   sb_key(out, "games");
   sb_add(out, "[");
   folder_of = NULL;
   (void)folder_of;
   for (i = 0, shown = 0; i < roms.n; i++)
   {
      const char *path = roms.f[i].path;
      art_ident id;
      char gid[16], lr[1300], lr8[1300], folder[1200], stem[512], hero[1300], box[1300], url[2700];
      char m[700];
      int j;
      if (dup_of && dup_of[i] >= 0)
         continue;                          /* a copy of a ROM listed once (above) */
      snprintf(m, sizeof(m), "%d ROMs found, matching No-Intro titles…", i + 1);
      prog_kv(cb, ctx, "msg", m, "file", u_base(path), 45 + 50.0 * i / roms.n);
      art_identify(path, roms.f[i].size, &id);
      game_id(path + strlen(d.root), gid);   /* the same whichever letter the PSP gets */
      launch_rom(&d, path, lr, sizeof(lr), lr8, sizeof(lr8));
      /* the folder, as the design shows it: roms, roms/hacks, ROMS/GBA */
      if (d.install[0] && u_istarts(path, inst))
         snprintf(folder, sizeof(folder), "%s", path + strlen(inst) + 1);
      else
         snprintf(folder, sizeof(folder), "%s", path + strlen(d.root));
      {
         char *sl = strrchr(folder, '/');
         if (sl) *sl = '\0'; else folder[0] = '\0';
      }
      u_stem(path, stem, sizeof(stem));
      hero[0] = box[0] = '\0';
      if (d.install[0])
      {
         char rel[1200];
         char r[1300];
         u_join(r, sizeof(r), inst, "roms/");
         snprintf(rel, sizeof(rel), "%s", u_istarts(path, r) ? path + strlen(r) : u_base(path));
         xw_default_art(inst, rel, hero, sizeof(hero), box, sizeof(box));
      }
      if (shown++)
         sb_add(out, ",");
      sb_add(out, "{");
      sb_kv_str(out, "id", gid);
      sb_kv_str(out, "path", path);
      if (copies && copies[i])
         sb_kv_num(out, "copies", copies[i]);
      sb_kv_str(out, "file", u_base(path));
      sb_kv_str(out, "folder", folder);
      sb_kv_str(out, "stem", stem);
      sb_kv_str(out, "system", id.sys);
      sb_kv_num(out, "size", (double)roms.f[i].size / 1048576.0);
      sb_kv_str(out, "launchRom", lr);
      if (lr8[0])
         sb_kv_str(out, "launchRom8", lr8);
      sb_kv_str(out, "nointro", id.nointro);
      sb_kv_str(out, "title", id.title);
      sb_kv_str(out, "base", id.base);
      sb_kv_str(out, "how", id.how);
      sb_kv_str(out, "code", id.code);
      sb_kv_bool(out, "recognised", id.recognised);
      sb_kv_num(out, "confidence", id.confidence);
      sb_kv_bool(out, "hack", id.hack);
      sb_kv_bool(out, "save", has_save(path, id.sys) || has_save_in(d.install[0] ? inst : "", path, id.sys));
      if (box[0]) { file_url(box, url, sizeof(url)); sb_kv_str(out, "ownBoxart", url); sb_kv_str(out, "ownBoxartPath", box); }
      if (hero[0]) { file_url(hero, url, sizeof(url)); sb_kv_str(out, "ownHero", url); sb_kv_str(out, "ownHeroPath", hero); }
      /* its entry */
      for (j = 0; j < nent; j++)
         /* by the path, by the name launch.ini has (long, or 8.3 as 0.2.0-beta.1 and the
          * PSP app on some firmwares write it), or by its rom8 */
         if (!ent[j].matched && (u_ieq(ent[j].rom_abs, path) || u_ieq(ent[j].info.rom, lr) ||
                                 (lr8[0] && (u_ieq(ent[j].info.rom, lr8) || u_ieq(ent[j].info.rom8, lr8)))))
         {
            ent[j].matched = 1;
            sb_key(out, "entry");
            entry_json(out, &ent[j], d.id);
            break;
         }
      if (j == nent)   /* an entry whose ROM moved here? */
         for (j = 0; j < nent; j++)
            if (!ent[j].matched && !u_is_file(ent[j].rom_abs) &&
                u_ieq(u_base(ent[j].info.rom), u_base(path)))
            {
               ent[j].matched = 1;
               sb_key(out, "entry");
               entry_json(out, &ent[j], d.id);
               sb_kv_bool(out, "romMoved", 1);
               break;
            }
      sb_add(out, "}");
   }
   sb_add(out, "]");
   /* entries with no ROM on the stick */
   sb_key(out, "orphans");
   sb_add(out, "[");
   for (i = 0, k = 0; i < nent; i++)
      if (!ent[i].matched)
      {
         if (k++)
            sb_add(out, ",");
         entry_json(out, &ent[i], d.id);
      }
   sb_add(out, "]");
   sb_add(&rec, "]");
   sb_key(out, "recovered");
   sb_add(out, rec.s);
   sb_kv_num(out, "folders", jv_len(folders) + (d.install[0] ? 1 : 0));
   sb_add(out, "}");
   prog_kv(cb, ctx, "msg", "Done", NULL, NULL, 100);
   sb_free(&rec);
   free(roms.f);
   free(ent);
   free(dup_of);
   free(copies);
   return 0;
}

/* ---- writing ------------------------------------------------------------ */

/* Test hook: XMB_FAULT=eboot|move[@N] makes the Nth write (default: every
 * one) act as if the PSP was pulled at that point. */
static int fault(const char *where)
{
   static volatile LONG calls[2];
   char v[32], *at;
   int which = !strcmp(where, "move");
   long n;
   if (!GetEnvironmentVariableA("XMB_FAULT", v, sizeof(v)))
      return 0;
   at = strchr(v, '@');
   if (at)
      *at++ = '\0';
   if (strcmp(v, where))
      return 0;
   n = InterlockedIncrement(&calls[which]);
   return !at || n == atol(at);
}

static int root_gone(const psp_dev *d)
{
   char p[1100];
   u_join(p, sizeof(p), d->root, "PSP");
   return !u_is_dir(p);
}

static const char *classify(const psp_dev *d, DWORD e)
{
   if (e == ERROR_DISK_FULL || e == ERROR_HANDLE_DISK_FULL)
      return "nospace";
   if (root_gone(d) || e == ERROR_DEVICE_NOT_CONNECTED || e == ERROR_NOT_READY ||
       e == ERROR_DEV_NOT_EXIST || e == 433 /* ERROR_NO_SUCH_DEVICE */)
      return "disconnected";
   return "io";
}

static void step(psp_prog cb, void *ctx, const char *msg, int ok, int warn)
{
   sb b;
   if (!cb)
      return;
   sb_init(&b);
   sb_add(&b, "{");
   sb_kv_str(&b, "msg", msg);
   if (ok >= 0)
      sb_kv_bool(&b, "ok", ok);
   if (warn)
      sb_kv_bool(&b, "warn", 1);
   sb_add(&b, "}");
   cb(ctx, b.s);
   sb_free(&b);
}

/* An entry's folder under PSP/GAME: "<name>", or "<category>/<name>" in a
 * Categories Lite category.  The name: letters, digits, - and _, at most 40.
 * The category: any folder name FAT allows (spaces, CAT_, UTF-8, '~'; the
 * stage name splits at the last '~', and entry names never hold one). */
static int valid_folder(const char *f)
{
   const char *n = strrchr(f, '/');
   size_t i;
   if (n)
   {
      size_t cl = (size_t)(n - f);
      if (!cl || cl > 200 || f[0] == '.' || f[cl - 1] == '.' || f[cl - 1] == ' ' || f[0] == ' ')
         return 0;
      for (i = 0; i < cl; i++)
         if ((unsigned char)f[i] < 0x20 || strchr("\\/:*?\"<>|", f[i]))
            return 0;
      f = n + 1;
   }
   if (!f[0] || strlen(f) > 40)
      return 0;
   for (i = 0; f[i]; i++)
      if (!((f[i] >= 'A' && f[i] <= 'Z') || (f[i] >= 'a' && f[i] <= 'z') ||
            (f[i] >= '0' && f[i] <= '9') || f[i] == '_' || f[i] == '-'))
         return 0;
   return 1;
}

/* A folder the scan listed as an entry: "<name>" or "<category>/<name>" under
 * PSP/GAME, holding a launch.ini.  The name rule above is for names this app
 * makes; an entry renamed by hand ("My Game") is still one to update or
 * remove where it is.  ('~' is the stage's separator: such a name is not taken.) */
static int entry_folder(const psp_dev *d, const char *f)
{
   char dir[1500], ini[1600];
   const char *sl = strchr(f, '/');
   size_t i;
   if (!f[0] || strlen(f) > 240 || f[0] == '/' || f[0] == '.' || strstr(f, "..") || (sl && strchr(sl + 1, '/')) || (sl && !sl[1]))
      return 0;
   for (i = 0; f[i]; i++)
      if ((unsigned char)f[i] < 0x20 || strchr("\\:*?\"<>|~", f[i]))
         return 0;
   u_join(dir, sizeof(dir), d->root, "PSP/GAME");
   u_join(dir, sizeof(dir), dir, f);
   u_join(ini, sizeof(ini), dir, "launch.ini");
   return u_is_file(ini);
}

/* launch.ini's gbadhoc as the PSP opens it: a folder whose name is not ASCII
 * (a category "Émulateurs") in its FAT 8.3 form, as ROMs are (issue #19). */
static void gbadhoc_for_psp(const psp_dev *d, const char *gb, char *out, size_t cap)
{
   const unsigned char *c;
   snprintf(out, cap, "%s", gb);
   for (c = (const unsigned char *)gb; *c && *c < 0x80; c++)
      ;
   if (*c)
   {
      char full[1300];
      wchar_t *w, sp[1024];
      DWORD n;
      u_join(full, sizeof(full), d->root, gb);
      w = u_wide(full);
      n = w ? GetShortPathNameW(w, sp, 1024) : 0;
      free(w);
      if (n > 0 && n < 1024)
      {
         char *s8 = u_utf8(sp);
         if (s8)
         {
            u_slashes(s8);
            if (strlen(s8) > strlen(d->root))
               snprintf(out, cap, "%s", s8 + strlen(d->root));
         }
         free(s8);
      }
   }
}

/* xw_folder_unique's test: anything at <root>/PSP/GAME/<folder> (a folder, or
 * a file of that name) */
static int folder_taken(const char *folder, void *ctx)
{
   char p[1500];
   game_path((const psp_dev *)ctx, folder, p, sizeof(p), 0);
   return u_is_dir(p) || u_is_file(p);
}

/* `dev` is the storage the entry is written on: GBAdhoc's for a new entry,
 * the entry's own for an update (a PSP Go's other storage too, so the entry
 * is updated where it is, not copied).  `gbDev` is GBAdhoc's storage when it
 * is not `dev`: the same PSP Go.  `replace` = an update of the entry in
 * `folder`; without it (a new entry) `folder` is the name wanted, and the
 * first free of it, <name>_2 ... _99 is made (the result's "folder"). */
int psp_make(const jv *args, psp_prog cb, void *ctx, sb *out, char *code,
             char *err, size_t cap)
{
   install_cache_clear();   /* GBAdhoc may have moved: walk again */
   psp_dev d, gd;
   const char *folder = jv_str(args, "folder", ""), *title = jv_str(args, "title", "");
   const char *rom = jv_str(args, "rom", ""), *rom8 = jv_str(args, "rom8", ""), *gb = jv_str(args, "gbadhoc", "");
   const char *old = jv_str(args, "oldFolder", ""), *gbdev = jv_str(args, "gbDev", "");
   int replace = jv_bool(args, "replace", 0);
   xw_buf icon = { 0, 0 }, pic = { 0, 0 }, pbp = { 0, 0 }, back = { 0, 0 };
   xw_entry e;
   char inst[1300], xmb[1400], stage[1400], sdir[1500], mark[1600], fin[1500], tdir[1500], p[1700];
   char ini[3000], msg[1400], sname[1200], gbp[1300], uniq[300];
   DWORD we;
   int rc = -1;

   code[0] = err[0] = '\0';
   {
      /* test hook: XMB_SLOW=ms paces writes so a test can pull the "cable" */
      char sl[16];
      if (GetEnvironmentVariableA("XMB_SLOW", sl, sizeof(sl)))
         Sleep((DWORD)atoi(sl));
   }
   if (psp_find(jv_str(args, "dev", ""), &d) != 0 ||
       (gbdev[0] && strcmp(gbdev, d.id) && psp_find(gbdev, &gd) != 0))
   {
      strcpy(code, "disconnected");
      snprintf(err, cap, "The PSP was disconnected. Reconnect it in USB mode and run the queue again; nothing was half-written.");
      return -1;
   }
   {
      /* `uid`: GBAdhoc's storage as the page knows it.  Another PSP on that drive
       * letter is not the one this entry is for. */
      const char *want = jv_str(args, "uid", "");
      const psp_dev *g0 = gbdev[0] && strcmp(gbdev, d.id) ? &gd : &d;
      if (want[0] && g0->uid[0] && strcmp(want, g0->uid) != 0)
      {
         strcpy(code, "disconnected");
         snprintf(err, cap, "Another PSP is connected where this one was. Reconnect the PSP the queue was started on; nothing was half-written.");
         return -1;
      }
   }
   if (!gbdev[0] || !strcmp(gbdev, d.id))
      gd = d;
   else if (!d.go || !gd.go || !d.serial[0] || strcmp(d.serial, gd.serial))
   {
      strcpy(code, "bad");
      snprintf(err, cap, "An entry is written on GBAdhoc's PSP: this storage is another one.");
      return -1;
   }
   if (!gd.install[0])
   {
      strcpy(code, "bad");
      snprintf(err, cap, "GBAdhoc is not installed on this storage, so an entry would have nothing to open.");
      return -1;
   }
   if ((!valid_folder(folder) && !(replace && entry_folder(&d, folder))) || !title[0] || !rom[0])
   {
      strcpy(code, "bad");
      snprintf(err, cap, "An entry needs a title, a ROM and a folder name of letters, digits, - and _.");
      return -1;
   }
   if (!replace)
   {
      /* a new entry never goes into a folder that is there (another game's entry -- names
       * cut for a category collide often --, another program, a category): the first free
       * of <name>, <name>_2 ... _99, cut as the PSP app cuts them (shared/xw_core.h
       * xw_folder_unique): to the category's length, at the top to valid_folder's 40 */
      char cat[256];
      const char *sl = strrchr(folder, '/');
      snprintf(cat, sizeof(cat), "%.*s", sl ? (int)(sl - folder) : 0, folder);
      if (xw_folder_unique(cat, sl ? sl + 1 : folder, sl ? xw_folder_cap_n(strlen(cat)) : 40,
                           folder_taken, &d, uniq, sizeof(uniq)) != 0)
      {
         strcpy(code, "exists");
         snprintf(err, cap, "Every folder name for this entry is taken (PSP/GAME/%s and _2 to _%d). "
                            "Give the entry another title.", folder, XW_FOLDER_SUFFIX_MAX);
         return -1;
      }
      folder = uniq;
   }
   /* the launcher and GBAdhoc hold the ROM in 320-byte buffers (PATH_CAP,
    * PSP_ROM_REL_PATH_CAP) with GBAdhoc's own path in front: keep clear */
   if (strlen(rom) > 255)
   {
      strcpy(code, "bad");
      snprintf(err, cap, "The ROM's path is too long for the PSP (%u characters; 255 at most). "
                         "Move it to a shorter folder or rename it, then rescan.", (unsigned)strlen(rom));
      return -1;
   }
   gbadhoc_for_psp(&gd, gb[0] ? gb : gd.install, gbp, sizeof(gbp));
   /* GBAdhoc keeps its own folder in 128 bytes (shared/xw_core.h) */
   if (!xw_gbadhoc_path_ok(gbp))
   {
      strcpy(code, "bad");
      snprintf(err, cap, "GBAdhoc's folder path is too long for GBAdhoc itself (%u characters with %s:/, %d at most). "
                         "Move GBAdhoc to a shorter folder, then rescan.", (unsigned)(strlen(gbp) + 5), gd.kind, XW_GBADHOC_DIR_MAX);
      return -1;
   }
   if (jv_str(args, "icon", NULL) && u_b64dec(jv_str(args, "icon", ""), &icon) != 0)
      goto oom;
   if (jv_str(args, "pic", NULL) && u_b64dec(jv_str(args, "pic", ""), &pic) != 0)
      goto oom;

   memset(&e, 0, sizeof(e));
   e.template_pbp = xw_launcher_pbp;
   e.template_len = xw_launcher_pbp_len;
   e.title = title;
   e.rom = rom;
   e.rom8 = rom8;
   e.gbadhoc = gbp;
   e.root = d.root;
   e.folder = folder;
   if (xw_build_pbp(&e, icon.len ? &icon : NULL, pic.len ? &pic : NULL, &pbp, err, cap) != 0)
   {
      strcpy(code, "bad");
      goto out;
   }
   xw_launch_ini(&e, ini, sizeof(ini));

   game_path(&d, folder, fin, sizeof(fin), 0);
   if (u_is_dir(fin) && !replace)
   {
      strcpy(code, "exists");
      snprintf(err, cap, "An entry called \"%s\" already exists in PSP/GAME.", folder);
      goto out;
   }
   if (u_is_dir(fin))
   {
      /* never replace something that is not an entry (another homebrew) */
      u_join(p, sizeof(p), fin, "launch.ini");
      if (!u_is_file(p))
      {
         strcpy(code, "exists");
         snprintf(err, cap, "PSP/GAME/%s is another program's folder, not a GBAdhoc entry. Choose another name.", folder);
         goto out;
      }
   }
   if (d.free_mb * 1048576.0 < (double)pbp.len + 256 * 1024)
   {
      strcpy(code, "nospace");
      snprintf(err, cap, "Not enough space on the %s: an entry needs about %u KB and %.1f MB is free.",
               d.label[0] ? d.label : "Memory Stick", (unsigned)(pbp.len / 1024 + 64), d.free_mb);
      goto out;
   }

   u_join(inst, sizeof(inst), gd.root, gd.install);
   stage_writer(&d, xmb, sizeof(xmb));
   u_join(stage, sizeof(stage), xmb, "stage");
   stage_name(folder, sname, sizeof(sname));
   u_join(sdir, sizeof(sdir), stage, sname);
   snprintf(mark, sizeof(mark), "%s.ready", sdir);
   u_join(tdir, sizeof(tdir), xmb, "trash");
   u_join(tdir, sizeof(tdir), tdir, sname);

   snprintf(msg, sizeof(msg), "Making PSP/GAME/%s/", folder);
   step(cb, ctx, msg, -1, 0);
   u_rmtree(sdir);
   {
      wchar_t *w = u_wide(mark);
      DeleteFileW(w);
      free(w);
   }
   if (u_mkdirs(sdir) != 0)
   {
      we = GetLastError();
      strcpy(code, classify(&d, we));
      snprintf(err, cap, !strcmp(code, "disconnected")
                            ? "The PSP was disconnected. Reconnect it in USB mode and run the queue again; nothing was half-written."
                            : "Cannot create a folder on the PSP (error %lu).", we);
      goto out;
   }
   snprintf(msg, sizeof(msg), "Writing EBOOT.PBP (%u KB: launcher, PARAM.SFO, ICON0%s)",
            (unsigned)((pbp.len + 1023) / 1024), pic.len ? ", PIC1" : "");
   step(cb, ctx, msg, -1, 0);
   u_join(p, sizeof(p), sdir, "EBOOT.PBP");
   we = u_write_durable(p, pbp.data, pbp.len);
   if (!we && fault("eboot"))
      we = ERROR_DEVICE_NOT_CONNECTED;
   if (we)
      goto ioerr;
   snprintf(msg, sizeof(msg), "Writing launch.ini → rom = %s", rom);
   step(cb, ctx, msg, -1, 0);
   u_join(p, sizeof(p), sdir, "launch.ini");
   we = u_write_durable(p, ini, strlen(ini));
   if (we)
      goto ioerr;
   step(cb, ctx, "Checking what was written", -1, 0);
   u_join(p, sizeof(p), sdir, "EBOOT.PBP");
   if (xw_read_file(p, &back) != 0 || back.len != pbp.len ||
       xw_crc32(0, back.data, back.len) != xw_crc32(0, pbp.data, pbp.len))
   {
      we = GetLastError();
      if (root_gone(&d))
         goto ioerr;
      strcpy(code, "io");
      snprintf(err, cap, "EBOOT.PBP did not read back the same; the stick may be failing. Nothing was moved into PSP/GAME.");
      goto out;
   }
   we = u_write_durable(mark, "ready\n", 6);
   if (we)
      goto ioerr;
   if (fault("move"))
   {
      we = ERROR_DEVICE_NOT_CONNECTED;
      goto ioerr;
   }
   /* the swap: old entry aside, new one in, old one gone */
   if (u_is_dir(fin))
   {
      u_rmtree(tdir);
      u_mkdirs(tdir);
      {
         wchar_t *w = u_wide(tdir);
         RemoveDirectoryW(w);
         free(w);
      }
      if ((we = (DWORD)u_move(fin, tdir)) != 0)
         goto ioerr;
   }
   game_path(&d, folder, fin, sizeof(fin), 1);
   if ((we = (DWORD)u_move(sdir, fin)) != 0)
      goto ioerr;
   {
      wchar_t *w = u_wide(mark);
      DeleteFileW(w);
      free(w);
   }
   u_rmtree(tdir);
   {
      /* leave no empty working folders behind (these only go if empty) */
      char xd[1400];
      wchar_t *w;
      u_join(xd, sizeof(xd), xmb, "trash");
      w = u_wide(xd); RemoveDirectoryW(w); free(w);
      w = u_wide(stage); RemoveDirectoryW(w); free(w);
      w = u_wide(xmb); RemoveDirectoryW(w); free(w);
   }
   /* an update under a new folder name: the old entry goes */
   if (old[0] && strcmp(old, folder) && valid_folder(old))
   {
      char of[1500], oi[1600];
      game_path(&d, old, of, sizeof(of), 0);
      u_join(oi, sizeof(oi), of, "launch.ini");
      if (u_is_file(oi))
         u_rmtree(of);
   }
   /* (art goes into GBAdhoc's own folders through psp_publish, when it is fetched) */
   sb_add(out, "{");
   sb_kv_str(out, "dev", d.id);
   sb_kv_str(out, "folder", folder);
   sb_kv_str(out, "dir", fin);
   sb_kv_str(out, "gbadhoc", gbp);
   sb_kv_num(out, "kb", (double)(pbp.len / 1024));
   sb_add(out, "}");
   u_log("made %s (%u bytes) rom=%s", fin, (unsigned)pbp.len, rom);
   rc = 0;
   goto out;
ioerr:
   strcpy(code, classify(&d, we));
   if (!strcmp(code, "disconnected"))
      snprintf(err, cap, "The PSP was disconnected. Reconnect it in USB mode and run the queue again; nothing was half-written.");
   else if (!strcmp(code, "nospace"))
      snprintf(err, cap, "The %s filled up while writing. Nothing was moved into PSP/GAME.", d.label[0] ? d.label : "Memory Stick");
   else
      snprintf(err, cap, "Writing to the PSP failed (Windows error %lu). Nothing was moved into PSP/GAME.", we);
   u_log("make %s failed: %s (%lu)", folder, code, we);
   goto out;
oom:
   strcpy(code, "bad");
   snprintf(err, cap, "Out of memory.");
out:
   xw_buf_free(&icon);
   xw_buf_free(&pic);
   xw_buf_free(&pbp);
   xw_buf_free(&back);
   return rc;
}

int psp_remove(const jv *args, sb *out, char *code, char *err, size_t cap)
{
   install_cache_clear();   /* GBAdhoc may have moved: walk again */
   psp_dev d;
   const char *folder = jv_str(args, "folder", "");
   char fin[1500], ini[1600], xmb[1400], tdir[1500], sname[1200];
   code[0] = '\0';
   if (psp_find(jv_str(args, "dev", ""), &d) != 0)
   {
      strcpy(code, "disconnected");
      snprintf(err, cap, "The PSP is not connected.");
      return -1;
   }
   if (!valid_folder(folder) && !entry_folder(&d, folder))
   {
      strcpy(code, "bad");
      snprintf(err, cap, "That is not an entry's folder.");
      return -1;
   }
   game_path(&d, folder, fin, sizeof(fin), 0);
   u_join(ini, sizeof(ini), fin, "launch.ini");
   if (!u_is_file(ini))
   {
      strcpy(code, "bad");
      snprintf(err, cap, "PSP/GAME/%s is not a GBAdhoc entry, so it was left alone.", folder);
      return -1;
   }
   /* out of PSP/GAME in one rename, then deleted, through the trash on the
    * entry's own storage (GBAdhoc's working folder, or PSP/xmb) */
   stage_writer(&d, xmb, sizeof(xmb));
   u_join(tdir, sizeof(tdir), xmb, "trash");
   u_mkdirs(tdir);
   stage_name(folder, sname, sizeof(sname));
   u_join(tdir, sizeof(tdir), tdir, sname);
   u_rmtree(tdir);
   if (u_move(fin, tdir) == 0)
      u_rmtree(tdir);
   else if (u_rmtree(fin) != 0)
   {
      strcpy(code, root_gone(&d) ? "disconnected" : "io");
      snprintf(err, cap, "The entry could not be removed.");
      return -1;
   }
   {
      /* the working folders go once empty */
      char xd[1400];
      wchar_t *w;
      u_join(xd, sizeof(xd), xmb, "trash");
      w = u_wide(xd); RemoveDirectoryW(w); free(w);
      w = u_wide(xmb); RemoveDirectoryW(w); free(w);
   }
   sb_add(out, "{");
   sb_kv_str(out, "folder", folder);
   sb_add(out, "}");
   u_log("removed %s", fin);
   return 0;
}

/* ---- art into GBAdhoc's own folders ------------------------------------- */

int psp_publish(const jv *args, sb *out, char *code, char *err, size_t cap)
{
   static const char *const ext[] = { "565", "png", "jpg", "jpeg", "bmp" };
   psp_dev d;
   const char *rom = jv_str(args, "rom", ""), *kind = jv_str(args, "kind", ""), *src = jv_str(args, "src", "");
   int hero = !strcmp(kind, "hero"), replace = jv_bool(args, "replace", 0), taken;
   char inst[1300], stem[512], dir[1400], dst[2000], tmp[2000], url[4200];
   xw_buf b;
   DWORD we;
   size_t i;
   code[0] = err[0] = '\0';
   if (psp_find(jv_str(args, "dev", ""), &d) != 0)
   {
      strcpy(code, "disconnected");
      snprintf(err, cap, "The PSP was disconnected.");
      return -1;
   }
   if (!d.install[0] || !rom[0] || (!hero && strcmp(kind, "box")) || !src[0] || !psp_path_allowed(src))
   {
      strcpy(code, "bad");
      snprintf(err, cap, "GBAdhoc's folder, a ROM and a picture are needed.");
      return -1;
   }
   u_join(inst, sizeof(inst), d.root, d.install);
   u_stem(rom, stem, sizeof(stem));
   u_join(dir, sizeof(dir), inst, hero ? "hero" : "boxart");
   snprintf(dst, sizeof(dst), "%s/%s.565", dir, stem);
   snprintf(tmp, sizeof(tmp), "%s/%s.xmbtmp", dir, stem);
   taken = xw_art_taken(inst, hero ? "hero" : "boxart", stem);
   sb_add(out, "{");
   if (taken && !replace)
   {
      sb_kv_bool(out, "taken", 1);
      sb_kv_bool(out, "written", 0);
      sb_add(out, "}");
      return 0;
   }
   if (xw_image_565(src, hero, &b) != 0)
   {
      out->n = 0;
      if (out->s) out->s[0] = '\0';
      strcpy(code, "bad");
      snprintf(err, cap, "That file is not a picture this app can read (PNG, JPEG or BMP).");
      return -1;
   }
   u_mkdirs(dir);
   we = u_write_durable(tmp, b.data, b.len);
   xw_buf_free(&b);
   if (we == 0)
   {
      wchar_t *wt, *wd;
      if (replace)
         for (i = 0; i < sizeof(ext) / sizeof(ext[0]); i++)
         {
            char old[2000];
            wchar_t *wo;
            snprintf(old, sizeof(old), "%s/%s.%s", dir, stem, ext[i]);
            wo = u_wide(old);
            if (wo)
               DeleteFileW(wo);
            free(wo);
         }
      wt = u_wide(tmp);
      wd = u_wide(dst);
      /* no replacing: a picture that appeared meanwhile stays */
      if (!wt || !wd || !MoveFileExW(wt, wd, MOVEFILE_WRITE_THROUGH))
         we = GetLastError() ? GetLastError() : 1;
      free(wt);
      free(wd);
   }
   if (we != 0)
   {
      wchar_t *wt = u_wide(tmp);
      if (wt)
         DeleteFileW(wt);
      free(wt);
      out->n = 0;
      if (out->s) out->s[0] = '\0';
      strcpy(code, we == ERROR_DISK_FULL ? "nospace" : we == ERROR_PATH_NOT_FOUND || we == ERROR_NOT_READY ? "disconnected" : "io");
      snprintf(err, cap, "Could not write %s/%s.565 (Windows error %lu).", hero ? "hero" : "boxart", stem, (unsigned long)we);
      return -1;
   }
   psp_allow_path(dst);
   file_url(dst, url, sizeof(url));
   sb_kv_bool(out, "taken", taken);
   sb_kv_bool(out, "written", 1);
   sb_kv_str(out, "path", dst);
   sb_kv_str(out, "url", url);
   sb_add(out, "}");
   return 0;
}

/* ---- pictures and folders ----------------------------------------------- */

static void list_images(const char *dir, sb *out, int *n, int cap)
{
   char pat[1200];
   wchar_t *w;
   WIN32_FIND_DATAW fd;
   HANDLE h;
   u_join(pat, sizeof(pat), dir, "*");
   w = u_wide(pat);
   h = w ? FindFirstFileW(w, &fd) : INVALID_HANDLE_VALUE;
   free(w);
   if (h == INVALID_HANDLE_VALUE)
      return;
   do
   {
      char *name, p[1300], url[2800];
      const char *e;
      if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
         continue;
      name = u_utf8(fd.cFileName);
      if (!name)
         continue;
      e = u_ext(name);
      if (u_ieq(e, "png") || u_ieq(e, "jpg") || u_ieq(e, "jpeg") || u_ieq(e, "bmp"))
      {
         u_join(p, sizeof(p), dir, name);
         file_url(p, url, sizeof(url));
         if ((*n)++)
            sb_add(out, ",");
         sb_add(out, "{");
         sb_kv_str(out, "name", name);
         sb_kv_str(out, "path", p);
         sb_kv_str(out, "url", url);
         sb_add(out, "}");
      }
      free(name);
   } while (*n < cap && FindNextFileW(h, &fd));
   FindClose(h);
}

void psp_pictures(const jv *args, sb *out)
{
   psp_dev d;
   char p[1200];
   int n = 0;
   sb_add(out, "[");
   if (psp_find(jv_str(args, "dev", ""), &d) == 0)
   {
      u_join(p, sizeof(p), d.root, "PICTURE");
      list_images(p, out, &n, 24);
      u_join(p, sizeof(p), d.root, "PSP/PICTURE");
      list_images(p, out, &n, 24);
   }
   sb_add(out, "]");
}

/* The PSP app's folder: PSP/GAME/GBAdhocXMB, or wherever it is now (a
 * category folder): named GBAdhocXMB, else titled "GBAdhoc XMB" with a
 * custom/ folder; the top of PSP/GAME first. */
typedef struct
{
   char dir[1500];
   int best;
} app_find;

static int app_cand(const char *rel, const char *dir, int depth, void *ctx)
{
   app_find *f = (app_find *)ctx;
   const char *name = strrchr(rel, '/') ? strrchr(rel, '/') + 1 : rel;
   char p[1600], t[128];
   int score = 0;
   (void)depth;
   u_join(p, sizeof(p), dir, "EBOOT.PBP");
   if (!u_is_file(p))
      return 0;
   if (u_ieq(name, "GBAdhocXMB"))
      score = 2;
   else
   {
      char c[1600];
      u_join(c, sizeof(c), dir, "custom");
      if (u_is_dir(c) && pbp_title(p, t, sizeof(t)) == 0 && u_istarts(t, "GBAdhoc XMB"))
         score = 1;
   }
   if (score > f->best)
   {
      f->best = score;
      snprintf(f->dir, sizeof(f->dir), "%s", dir);
   }
   return 0;
}

/* The owner's pictures in the PSP app's folder, <app>/custom:
 * <ROM stem>.png is a game's icon, <ROM stem>.bg.png its background (the
 * PSP app reads the same folder, so either side makes the same entry). */
void psp_custom(const jv *args, sb *out)
{
   psp_dev d;
   char p[1600];
   int n = 0;
   sb_add(out, "[");
   if (psp_find(jv_str(args, "dev", ""), &d) == 0)
   {
      app_find f;
      f.best = 0;
      u_join(f.dir, sizeof(f.dir), d.root, "PSP/GAME/GBAdhocXMB");
      walk_game_dirs(d.root, app_cand, &f);
      u_join(p, sizeof(p), f.dir, "custom");
      list_images(p, out, &n, 256);
   }
   sb_add(out, "]");
}

void psp_dirs(const jv *args, sb *out)
{
   psp_dev d;
   int n = 0;
   sb_add(out, "[");
   if (psp_find(jv_str(args, "dev", ""), &d) == 0)
   {
      char pat[1200];
      wchar_t *w;
      WIN32_FIND_DATAW fd;
      HANDLE h;
      u_join(pat, sizeof(pat), d.root, "*");
      w = u_wide(pat);
      h = w ? FindFirstFileW(w, &fd) : INVALID_HANDLE_VALUE;
      free(w);
      if (h != INVALID_HANDLE_VALUE)
      {
         do
         {
            char *name;
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == '.' ||
                (fd.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)))
               continue;
            name = u_utf8(fd.cFileName);
            if (!name)
               continue;
            if (!u_ieq(name, "PSP") && !u_ieq(name, "MP_ROOT") && !u_ieq(name, "MUSIC") &&
                !u_ieq(name, "VIDEO") && !u_ieq(name, "ISO"))
            {
               if (n++)
                  sb_add(out, ",");
               sb_jstr(out, name);
            }
            free(name);
         } while (FindNextFileW(h, &fd));
         FindClose(h);
      }
      if (d.install[0])
      {
         char roms[1300];
         u_join(roms, sizeof(roms), d.root, d.install);
         u_join(roms, sizeof(roms), roms, "roms");
         u_join(pat, sizeof(pat), roms, "*");
         w = u_wide(pat);
         h = w ? FindFirstFileW(w, &fd) : INVALID_HANDLE_VALUE;
         free(w);
         if (h != INVALID_HANDLE_VALUE)
         {
            do
            {
               char *name, rel[600];
               if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == '.')
                  continue;
               name = u_utf8(fd.cFileName);
               if (!name)
                  continue;
               snprintf(rel, sizeof(rel), "%s/roms/%s", d.install, name);
               if (n++)
                  sb_add(out, ",");
               sb_jstr(out, rel);
               free(name);
            } while (FindNextFileW(h, &fd));
            FindClose(h);
         }
      }
   }
   sb_add(out, "]");
}
