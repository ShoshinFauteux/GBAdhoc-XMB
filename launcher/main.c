/* launcher/main.c -- a game's own XMB entry (issue #29, docs/XMB-LAUNCH.md).
 *
 * One small EBOOT, the same for every game.  What makes an entry a particular
 * game is the PARAM.SFO title, the ICON0/PIC1 art and the `launch.ini` beside
 * it, all written by the entry maker (GBAdhoc XMB).  This program reads
 * launch.ini and starts the installed GBAdhoc with
 *
 *     argv[0] = <GBAdhoc>/EBOOT.PBP   argv[1] = "launch"   argv[2] = <rom>
 *
 * so the game runs in the one install: its saves, states, settings, cheats
 * and art are the game list's own, and updating GBAdhoc updates every entry.
 * No ROM is copied into an entry.
 *
 * launch.ini (key = value, # comments):
 *   rom      the ROM, relative to GBAdhoc's roms/ (or an absolute dev:/ path)
 *   rom8     the same path in FAT 8.3 names, written when a part of `rom` is
 *            not ASCII (optional)
 *   gbadhoc  GBAdhoc's folder, default PSP/GAME/GBAdhoc; a bare folder is
 *            looked for on this entry's own device first (ms0: or ef0:), then
 *            on the other one, so an entry on a PSP Go's internal storage can
 *            start GBAdhoc on its Memory Stick and the other way round.
 *
 * GBAdhoc moved (GitHub issue #1): when it is not where launch.ini says, its
 * folder name (the last part of `gbadhoc`) is looked for in PSP/GAME and one
 * folder down, PSP/GAME/<folder>/<name> -- a Categories Lite category such as
 * PSP/GAME/CAT_Emulators/GBAdhoc -- on the same device first, then the other.
 * A folder counts when it holds EBOOT.PBP and roms/ (never an entry: those
 * have no roms/).  So moving GBAdhoc into a category, out of one, or to
 * another, keeps every entry working; the entry makers rewrite the path when
 * the entry is next updated.
 *
 * The ROM's name (shared/rom_resolve.h): GBAdhoc keys a game's save, states
 * and art on the path its own list opens the ROM by, which for a name that is
 * not ASCII is the long name or the 8.3 one, as this PSP's firmware allows.
 * No entry maker can know which.  So each part of `rom` (or `rom8`) is found
 * in its folder's listing here, and argv[2] is the path the list would use:
 * the game an entry starts is the game the list starts, with the same save.
 *
 * Launching: the firmware has a different launch call per device, and on CFW
 * an EBOOT must be started the way the firmware starts it (GBAdhoc's own
 * relaunch_eboot does the same): Ms2 for the Memory Stick, Ef2 for ef0:. */
#include <pspkernel.h>
#include <pspdebug.h>
#include <pspctrl.h>
#include <pspdisplay.h>
#include <systemctrl.h>
#include <stdio.h>
#include <string.h>
#include "rom_resolve.h"

PSP_MODULE_INFO("GBAdhocLauncher", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER);
PSP_HEAP_SIZE_KB(256);

#define PATH_CAP 320

static int file_exists(const char *path)
{
   SceIoStat st;
   return sceIoGetstat(path, &st) >= 0 && !FIO_S_ISDIR(st.st_mode);
}

/* <dir> is a GBAdhoc to start: EBOOT.PBP and roms/ in it.  `eboot` gets the
 * EBOOT's path. */
static int gbadhoc_in(const char *dir, char *eboot, size_t cap)
{
   char p[PATH_CAP];
   SceIoStat st;
   if (snprintf(eboot, cap, "%s/EBOOT.PBP", dir) >= (int)cap || !file_exists(eboot) ||
       snprintf(p, sizeof(p), "%s/roms", dir) >= (int)sizeof(p))
      return 0;
   return sceIoGetstat(p, &st) >= 0 && FIO_S_ISDIR(st.st_mode);
}

/* PSP/GAME/<name> is a folder to look inside, the rule every part uses
 * (shared/xw_core.h, xw_is_container): its name starts with CAT_ (any case),
 * or it is not a game -- no EBOOT.PBP, PARAM.PBP or PBOOT.PBP in it, Categories
 * Lite's own test.  Never inside a game folder. */
static int is_container(const char *base, const char *name)
{
   static const char *pbp[] = { "EBOOT.PBP", "PARAM.PBP", "PBOOT.PBP" };
   char p[PATH_CAP];
   SceIoStat st;
   int i;
   if (strncasecmp(name, "CAT_", 4) == 0)
      return 1;
   for (i = 0; i < 3; i++)
      if (snprintf(p, sizeof(p), "%s/%s/%s", base, name, pbp[i]) >= (int)sizeof(p) ||
          sceIoGetstat(p, &st) >= 0)
         return 0;
   return 1;
}

/* GBAdhoc's folder `name` in <dev>/PSP/GAME, or one folder down (see the top
 * of this file).  1 = found, `eboot` set. */
static int search(const char *dev, const char *name, char *eboot, size_t cap)
{
   char base[16], dir[PATH_CAP];
   SceIoDirent e;
   SceUID d;
   int found;
   snprintf(base, sizeof(base), "%s/PSP/GAME", dev);
   if (snprintf(dir, sizeof(dir), "%s/%s", base, name) < (int)sizeof(dir) &&
       gbadhoc_in(dir, eboot, cap))
      return 1;
   d = sceIoDopen(base);
   if (d < 0)
      return 0;
   found = 0;
   memset(&e, 0, sizeof(e));
   while (!found && sceIoDread(d, &e) > 0)
   {
      /* the folder rule only for a match, so a miss costs one stat as before */
      if (e.d_name[0] != '.' && FIO_S_ISDIR(e.d_stat.st_mode) &&
          snprintf(dir, sizeof(dir), "%s/%s/%s", base, e.d_name, name) < (int)sizeof(dir))
         found = gbadhoc_in(dir, eboot, cap) && is_container(base, e.d_name);
      memset(&e, 0, sizeof(e));
   }
   sceIoDclose(d);
   return found;
}

/* ---- a folder's listing for rom_resolve: each entry's d_name, and the long
 * and 8.3 names the FAT driver reports in d_private (as GBAdhoc's own scan
 * reads them, in either of the block's two layouts: text_fold.h) ---- */
static union
{
   SceIoFatDirentPrivate fat;
   unsigned char raw[FAT_PRIV_BYTES + 3];
} s_fat;
static int s_fat_layout;
static SceUID s_ls = -1;
static SceIoDirent s_ent;
static char s_long[1024], s_short[13];

static int ls_open(void *c, const char *dir)
{
   (void)c;
   s_ls = sceIoDopen(dir);
   return s_ls >= 0 ? 0 : -1;
}

static int ls_next(void *c, rr_ent *e)
{
   (void)c;
   memset(&s_ent, 0, sizeof(s_ent));
   memset(&s_fat, 0, sizeof(s_fat));
   s_fat.fat.size = sizeof(s_fat.fat);
   s_ent.d_private = &s_fat.fat;
   if (sceIoDread(s_ls, &s_ent) <= 0)
      return 0;
   s_fat.raw[FAT_PRIV_BYTES - 1] = '\0';
   fat_private_names(s_fat.raw, s_ent.d_name, &s_fat_layout, s_long, sizeof(s_long), s_short, sizeof(s_short));
   e->d_name = s_ent.d_name;
   e->long_name = s_long;
   e->short_name = s_short;
   /* a folder shows in st_mode on some firmwares and only in st_attr on others */
   e->is_dir = (s_ent.d_stat.st_mode & 0x1000) != 0 || (s_ent.d_stat.st_attr & 0x0010) != 0;
   return 1;
}

static void ls_close(void *c)
{
   (void)c;
   sceIoDclose(s_ls);
   s_ls = -1;
}

static int ls_exists(void *c, const char *path)
{
   SceIoStat st;
   (void)c;
   return sceIoGetstat(path, &st) >= 0;
}

/* `key = value` from an ini held in memory; trims spaces and a trailing \r. */
static int ini_get(const char *buf, const char *key, char *out, int cap)
{
   size_t klen = strlen(key);
   const char *p = buf;
   while (*p)
   {
      const char *line = p, *eol = strchr(p, '\n');
      const char *v, *end;
      p = eol ? eol + 1 : line + strlen(line);
      end = eol ? eol : p;
      while (line < end && (*line == ' ' || *line == '\t'))
         line++;
      if (line >= end || *line == '#' || *line == ';')
         continue;
      if ((size_t)(end - line) <= klen || strncmp(line, key, klen) != 0)
         continue;
      v = line + klen;
      while (v < end && (*v == ' ' || *v == '\t'))
         v++;
      if (v >= end || *v != '=')
         continue;
      v++;
      while (v < end && (*v == ' ' || *v == '\t'))
         v++;
      while (end > v && (end[-1] == '\r' || end[-1] == ' ' || end[-1] == '\t'))
         end--;
      if (end - v >= cap)
         return -1;
      memcpy(out, v, (size_t)(end - v));
      out[end - v] = '\0';
      return 0;
   }
   return -1;
}

/* Something went wrong: say what, in words, then back to the XMB. */
static void fail(const char *what, const char *detail)
{
   SceCtrlData pad;
   int i;
#ifdef XMB_DEMO
   {
      /* DEMO only (tests): what was said, for launcher/tests/test_launch.sh */
      SceUID fd = sceIoOpen("ms0:/launcher_fail.txt", PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
      if (fd >= 0)
      {
         sceIoWrite(fd, what, strlen(what));
         sceIoWrite(fd, "\n", 1);
         if (detail)
            sceIoWrite(fd, detail, strlen(detail));
         sceIoClose(fd);
      }
   }
#endif
   pspDebugScreenInit();
   pspDebugScreenSetXY(2, 4);
   pspDebugScreenPrintf("GBAdhoc launcher\n\n  %s\n\n  %s\n\n"
                        "  Press any button to return to the XMB.", what,
                        detail ? detail : "");
   sceCtrlSetSamplingCycle(0);
   for (i = 0; i < 30 * 60; i++)          /* at most ~30 s */
   {
      sceCtrlPeekBufferPositive(&pad, 1);
      if (i > 30 && pad.Buttons)
         break;
      sceDisplayWaitVblankStart();
   }
   sceKernelExitGame();
}

int main(int argc, char *argv[])
{
   static char ini[2048], dir[PATH_CAP], dev[8], rom[PATH_CAP], gb[PATH_CAP];
   static char rom8[PATH_CAP], named[PATH_CAP], base[PATH_CAP], found_as[PATH_CAP];
   static char eboot[PATH_CAP], romcheck[PATH_CAP * 2], args[PATH_CAP * 3];
   static char leaf[PATH_CAP], first_dev[8];
   struct SceKernelLoadExecVSHParam param;
   const char *self = (argc > 0 && argv && argv[0]) ? argv[0] : "ms0:/";
   const char *slash = strrchr(self, '/'), *colon = strchr(self, ':');
   char path[PATH_CAP + 16];
   int fd, n, rc;
   size_t a;

#ifdef XMB_GO_SIM
   self = go_sim_self(self);     /* tests only: shared/tests/psp_go_sim.h */
   slash = strrchr(self, '/');
   colon = strchr(self, ':');
#endif
   /* This entry's folder and device ("ms0:" / "ef0:"). */
   snprintf(dir, sizeof(dir), "%.*s", slash ? (int)(slash - self) : 0, self);
   snprintf(dev, sizeof(dev), "%.*s", colon ? (int)(colon - self + 1) : 0, self);
   if (!dev[0])
      snprintf(dev, sizeof(dev), "ms0:");

   snprintf(path, sizeof(path), "%s/launch.ini", dir);
   fd = sceIoOpen(path, PSP_O_RDONLY, 0);
   if (fd < 0)
      fail("This entry has no launch.ini.", path);
   n = sceIoRead(fd, ini, sizeof(ini) - 1);
   sceIoClose(fd);
   ini[n > 0 ? n : 0] = '\0';
   if (ini_get(ini, "rom", rom, sizeof(rom)) != 0 || !rom[0])
      fail("launch.ini does not name a ROM.", path);
   if (ini_get(ini, "rom8", rom8, sizeof(rom8)) != 0)
      rom8[0] = '\0';
   if (ini_get(ini, "gbadhoc", gb, sizeof(gb)) != 0 || !gb[0])
      snprintf(gb, sizeof(gb), "PSP/GAME/GBAdhoc");

   /* Where GBAdhoc is: as given, or on this device, then the other one;
    * else, moved, its folder name in PSP/GAME or a category folder. */
   eboot[0] = '\0';
   {
      const char *first = dev, *other, *name, *end;
      size_t l = strlen(gb);
      int found;
      if (strchr(gb, ':'))
      {
         snprintf(first_dev, sizeof(first_dev), "%.*s", (int)(strchr(gb, ':') - gb + 1), gb);
         first = first_dev;
         if (l > 4 && strcasecmp(gb + l - 4, ".PBP") == 0)
            snprintf(eboot, sizeof(eboot), "%s", gb);
         else
            snprintf(eboot, sizeof(eboot), "%s/EBOOT.PBP", gb);
         found = file_exists(eboot);
         other = strcasecmp(first, "ef0:") == 0 ? "ms0:" : "ef0:";
      }
      else
      {
         other = strcasecmp(dev, "ef0:") == 0 ? "ms0:" : "ef0:";
         snprintf(eboot, sizeof(eboot), "%s/%s/EBOOT.PBP", dev, gb);
         found = file_exists(eboot);
         if (!found)
         {
            snprintf(eboot, sizeof(eboot), "%s/%s/EBOOT.PBP", other, gb);
            found = file_exists(eboot);
         }
      }
      if (!found)
      {
         /* the folder's own name: "PSP/GAME/CAT_x/GBAdhoc" -> "GBAdhoc" */
         end = gb + l;
         if (l > 4 && strcasecmp(gb + l - 4, ".PBP") == 0)
            while (end > gb && end[-1] != '/')
               end--;
         while (end > gb && end[-1] == '/')
            end--;
         name = end;
         while (name > gb && name[-1] != '/' && name[-1] != ':')
            name--;
         snprintf(leaf, sizeof(leaf), "%.*s", (int)(end - name), name);
         found = leaf[0] && (search(first, leaf, eboot, sizeof(eboot)) ||
                             search(other, leaf, eboot, sizeof(eboot)));
      }
      if (!found)
      {
         snprintf(path, sizeof(path), "%s%s%s", strchr(gb, ':') ? "" : dev,
                  strchr(gb, ':') ? "" : "/", gb);
         fail("GBAdhoc was not found, in PSP/GAME or a category folder.\n"
              "  Install it, or fix `gbadhoc` in launch.ini.", path);
      }
   }

   /* The ROM under the name GBAdhoc's own list opens it by (see the top of
    * this file): each part of launch.ini's path, found in its folder.  A path
    * that is not found that way is passed on as launch.ini has it. */
   snprintf(named, sizeof(named), "%s", rom);
   {
      static const rr_fs fs = { NULL, ls_open, ls_next, ls_close, ls_exists };
      const char *c = strchr(rom, ':'), *c8 = strchr(rom8, ':'), *s = strrchr(eboot, '/');
      const char *rel = rom, *rel8 = rom8;
      if (c)
      {
         /* "ms0:/ROMS/x.gba": from the device's root */
         snprintf(base, sizeof(base), "%.*s", (int)(c - rom + 1), rom);
         rel = c[1] == '/' ? c + 2 : c + 1;
         rel8 = c8 ? (c8[1] == '/' ? c8 + 2 : c8 + 1) : "";
      }
      else
         snprintf(base, sizeof(base), "%.*s/roms", s ? (int)(s - eboot) : 0, eboot);
      if (rom_resolve(&fs, base, rel, rel8, found_as, sizeof(found_as)) == 0)
      {
         if (!c)
            snprintf(named, sizeof(named), "%s", found_as);
         else if (snprintf(named, sizeof(named), "%s/%s", base, found_as) >= (int)sizeof(named))
            snprintf(named, sizeof(named), "%s", rom);
      }
   }
   /* The ROM, checked here so a missing one is named on screen. */
   if (strchr(named, ':'))
      snprintf(romcheck, sizeof(romcheck), "%s", named);
   else
   {
      const char *s = strrchr(eboot, '/');
      snprintf(romcheck, sizeof(romcheck), "%.*s/roms/%s",
               s ? (int)(s - eboot) : 0, eboot, named);
   }
   if (!file_exists(romcheck))
      fail("The game's ROM is not in GBAdhoc's roms folder.", romcheck);

   /* argv for GBAdhoc: EBOOT path, "launch", ROM. */
   a = 0;
   n = snprintf(args + a, sizeof(args) - a, "%s", eboot);    a += (size_t)n + 1;
   n = snprintf(args + a, sizeof(args) - a, "launch");       a += (size_t)n + 1;
   n = snprintf(args + a, sizeof(args) - a, "%s", named);    a += (size_t)n + 1;
   if (a > sizeof(args))
      fail("The paths in launch.ini are too long.", named);

   memset(&param, 0, sizeof(param));
   param.size = sizeof(param);
   param.args = (SceSize)a;
   param.argp = args;
   param.key  = "game";
#ifdef XMB_DEMO
   /* DEMO (make XMB_DEMO=1; never in a release or in an entry the apps make):
    * PPSSPP does not emulate systemctrl, so the README's recording of an entry
    * starting GBAdhoc uses the user-mode call it does emulate, same argv. */
   {
      struct SceKernelLoadExecParam p;
      memset(&p, 0, sizeof(p));
      p.size = sizeof(p);
      p.args = (SceSize)a;
      p.argp = args;
      rc = sceKernelLoadExec(eboot, &p);
   }
#else
   if (strncasecmp(eboot, "ef0:", 4) == 0)
      rc = sctrlKernelLoadExecVSHEf2(eboot, &param);
   else
      rc = sctrlKernelLoadExecVSHMs2(eboot, &param);
#endif

   /* Only returns on failure. */
   snprintf(path, sizeof(path), "%s (error %08x)", eboot, (unsigned)rc);
   fail("The PSP refused to start GBAdhoc.", path);
   return 0;
}
