/* rom_resolve.h -- the name GBAdhoc's own game list opens a ROM by, worked
 * out on the PSP from what launch.ini says (the launcher uses it; GitHub
 * audit finding H2).
 *
 * WHY.  GBAdhoc keys a game's save, states and art on the path its list opens
 * the ROM by: each folder by the firmware's d_name, and the file by its long
 * name when that is ASCII or the firmware can stat it, else by its FAT 8.3
 * name (GBAdhoc's fat_rom_pick, shared/text_fold.h).  Which of the two it is
 * for a name such as "Pokemon" with an accent depends on the firmware, so no
 * maker can know it: the Windows app sees the card through Windows.  An
 * entry that starts the game under another spelling ("GAMEBO~1/POKMON~1.GBA")
 * gets its own, second save.
 *
 * WHAT.  launch.ini carries the long path (`rom`) and, when a part is not
 * ASCII, the same path in 8.3 names (`rom8`).  Here each part is found in
 * its folder's own listing -- by its long name, its d_name or its 8.3 alias,
 * whichever launch.ini has -- and replaced by the name GBAdhoc's list would
 * use for that entry.  So an entry made by either app, with long or with
 * 8.3 names, starts the one game the list starts.
 *
 * Pure C over a small file-system table, so shared/tests/test_resolve.c runs
 * it on the host against model firmwares. */
#ifndef ROM_RESOLVE_H
#define ROM_RESOLVE_H

#include <stddef.h>
#include <string.h>
#include "text_fold.h"

typedef struct
{
   const char *d_name;       /* SceIoDirent.d_name */
   const char *long_name;    /* the FAT long name from d_private, "" if none */
   const char *short_name;   /* the FAT 8.3 name from d_private, "" if none */
   int is_dir;
} rr_ent;

typedef struct
{
   void *ctx;
   int (*open)(void *ctx, const char *dir);        /* 0 = open */
   int (*next)(void *ctx, rr_ent *e);              /* 1 = an entry (valid until the next call), 0 = no more */
   void (*close)(void *ctx);
   int (*exists)(void *ctx, const char *path);     /* the path stats (a file or a folder) */
} rr_fs;

#define RR_PATH 512

/* ASCII letters without case, every other byte exactly */
static inline int rr_name_eq(const char *a, const char *b)
{
   for (; *a && *b; a++, b++)
   {
      unsigned char x = (unsigned char)*a, y = (unsigned char)*b;
      if (x >= 'A' && x <= 'Z') x = (unsigned char)(x + 32);
      if (y >= 'A' && y <= 'Z') y = (unsigned char)(y + 32);
      if (x != y)
         return 0;
   }
   return !*a && !*b;
}

static inline int rr_is_rom(const char *n, void *ctx)
{
   size_t l = strlen(n);
   (void)ctx;
   return (l > 4 && rr_name_eq(n + l - 4, ".gba")) || (l > 4 && rr_name_eq(n + l - 4, ".gbc")) ||
          (l > 3 && rr_name_eq(n + l - 3, ".gb"));
}

typedef struct { const rr_fs *fs; const char *dir; } rr_opens_ctx;

static inline int rr_opens(const char *name, void *ctx)
{
   const rr_opens_ctx *c = (const rr_opens_ctx *)ctx;
   char p[RR_PATH];
   size_t dl = strlen(c->dir);
   if (dl + 1 + strlen(name) >= sizeof(p))
      return 0;
   memcpy(p, c->dir, dl);
   p[dl] = '/';
   strcpy(p + dl + 1, name);
   return c->fs->exists(c->fs->ctx, p);
}

/* `base`: the folder `rel` is under ("ms0:/PSP/GAME/GBAdhoc/roms"; "ms0:"
 * for a ROM named by its whole path).  `rel`: launch.ini's rom, parts
 * separated by '/'.  `rel8`: launch.ini's rom8, or NULL / "".
 * 0 = every part was found: `out` is the path under `base` as GBAdhoc's
 * list names it.  -1 = a part is not there (the ROM moved, or was removed),
 * or the result does not fit: `out` is "". */
static inline int rom_resolve_(const rr_fs *fs, const char *base, const char *rel, const char *rel8,
                               char *out, size_t cap)
{
   char dir[RR_PATH], part[256], part8[16], dn[256], ln[256], sn[16];
   const char *p = rel, *p8 = rel8 && rel8[0] ? rel8 : NULL;
   size_t on = 0, dl = strlen(base);
   if (cap)
      out[0] = '\0';
   if (dl + 2 >= sizeof(dir) || !rel[0])
      return -1;
   memcpy(dir, base, dl + 1);
   while (*p)
   {
      const char *e = strchr(p, '/'), *pick;
      size_t n = e ? (size_t)(e - p) : strlen(p), kn;
      int last = !e, found = 0;
      rr_ent ent;
      if (!n || n >= sizeof(part))
         return -1;
      memcpy(part, p, n);
      part[n] = '\0';
      p = e ? e + 1 : p + n;
      part8[0] = '\0';
      if (p8)
      {
         const char *e8 = strchr(p8, '/');
         size_t n8 = e8 ? (size_t)(e8 - p8) : strlen(p8);
         if (n8 && n8 < sizeof(part8))
         {
            memcpy(part8, p8, n8);
            part8[n8] = '\0';
         }
         p8 = e8 ? e8 + 1 : NULL;
      }
      /* a drive root lists as "ms0:/" */
      if (dir[dl - 1] == ':')
      {
         dir[dl] = '/';
         dir[dl + 1] = '\0';
      }
      if (fs->open(fs->ctx, dir) != 0)
         return -1;
      if (dir[dl - 1] == ':')
         dir[dl] = '\0';
      while (!found && fs->next(fs->ctx, &ent))
      {
         const char *L = ent.long_name ? ent.long_name : "", *S = ent.short_name ? ent.short_name : "";
         if (!ent.d_name || !ent.d_name[0] || !!ent.is_dir != !last)
            continue;
         if (rr_name_eq(part, ent.d_name) || (L[0] && rr_name_eq(part, L)) || (S[0] && rr_name_eq(part, S)) ||
             (part8[0] && ((S[0] && rr_name_eq(part8, S)) || rr_name_eq(part8, ent.d_name))))
         {
            if (strlen(ent.d_name) >= sizeof(dn) || strlen(L) >= sizeof(ln) || strlen(S) >= sizeof(sn))
               continue;
            strcpy(dn, ent.d_name);
            strcpy(ln, L);
            strcpy(sn, S);
            found = 1;
         }
      }
      fs->close(fs->ctx);
      if (!found)
         return -1;
      {
         rr_opens_ctx oc;
         const char *open_name = NULL, *show_name = NULL;
         oc.fs = fs;
         oc.dir = dir;
         if (last && fat_rom_pick(dn, ln, sn, rr_is_rom, rr_opens, &oc, &open_name, &show_name))
            pick = open_name;                    /* GBAdhoc's own rule for a ROM file */
         else if (text_is_ascii(dn) || rr_opens(dn, &oc) || !sn[0])
            pick = dn;                           /* a folder: GBAdhoc's list goes by d_name */
         else
            pick = sn;                           /* one the firmware cannot open by d_name */
      }
      kn = strlen(pick);
      if (on + (on ? 1 : 0) + kn >= cap || dl + 1 + kn + 2 >= sizeof(dir))
      {
         if (cap)
            out[0] = '\0';
         return -1;
      }
      if (on)
         out[on++] = '/';
      memcpy(out + on, pick, kn + 1);
      on += kn;
      dir[dl++] = '/';
      memcpy(dir + dl, pick, kn + 1);
      dl += kn;
   }
   return 0;
}

static inline int rom_resolve(const rr_fs *fs, const char *base, const char *rel, const char *rel8,
                              char *out, size_t cap)
{
   int rc = rom_resolve_(fs, base, rel, rel8, out, cap);
   if (rc != 0 && cap)
      out[0] = '\0';
   return rc;
}

#endif
