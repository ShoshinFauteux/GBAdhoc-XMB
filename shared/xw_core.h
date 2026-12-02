/* xw_core.h -- make a game's own XMB entry for GBAdhoc (issue #29,
 * docs/XMB-LAUNCH.md).  Platform-free C: the Windows maker (xw_win.c), the
 * command line (xw_cli.c) and, later, the PSP's own maker share it, so every
 * maker writes the same entry.
 *
 * An entry is a folder PSP/GAME/<folder>/ holding
 *   EBOOT.PBP   the launcher's code (DATA.PSP, from the launcher template),
 *               a PARAM.SFO with the entry's title, ICON0 (144x80) and PIC1
 *               (480x272) made from the chosen art;
 *   launch.ini  which ROM (relative to GBAdhoc's roms/) and where GBAdhoc is.
 * No ROM goes into an entry.  <folder> may be <category>/<name>: see
 * "PSP/GAME and Categories Lite" below. */
#ifndef XW_CORE_H
#define XW_CORE_H

#include <stddef.h>

typedef struct
{
   unsigned char *data;
   size_t len;
} xw_buf;

void xw_buf_free(xw_buf *b);

/* A file into memory / memory into a file (paths in UTF-8). 0 = ok. */
int xw_read_file(const char *path, xw_buf *out);
int xw_write_file(const char *path, const void *data, size_t len);

/* PBP: the eight sections (PARAM.SFO, ICON0.PNG, ICON1.PMF, PIC0.PNG,
 * PIC1.PNG, SND0.AT3, DATA.PSP, DATA.PSAR) as views into `pbp`. */
enum { XW_SFO, XW_ICON0, XW_ICON1, XW_PIC0, XW_PIC1, XW_SND0, XW_PSP, XW_PSAR,
       XW_NSECT };
int xw_pbp_split(const xw_buf *pbp, const unsigned char *sect[XW_NSECT],
                 size_t len[XW_NSECT]);
int xw_pbp_join(const unsigned char *const sect[XW_NSECT],
                const size_t len[XW_NSECT], xw_buf *out);

/* PARAM.SFO with one string key replaced (TITLE). 0 = ok. */
int xw_sfo_set_string(const unsigned char *sfo, size_t len, const char *key,
                      const char *value, unsigned max_len, xw_buf *out);
/* Read a string key (for tests and for showing an entry's title). */
int xw_sfo_get_string(const unsigned char *sfo, size_t len, const char *key,
                      char *out, size_t cap);

/* Art: any image stb_image reads (PNG, JPEG, BMP, GIF, TGA) into a PNG of
 * exactly w x h.  `cover` 1 fills the frame (crops), 0 fits inside it with
 * transparent margins.  0 = ok. */
int xw_image_png(const char *path, int w, int h, int cover, xw_buf *png);

/* ---- .565: GBAdhoc's own art file (GBAdhoc 5.0.0, psp/ui_psp.c art_load_565) ----
 * The texture as the PSP's GE samples it, so GBAdhoc loads it with one read
 * and tries it before png/jpg/bmp:
 *    0  4  '565R'      4  2  width      6  2  height      8  2  stride (texels a row)
 *   10  2  flags (bit 0: dithered)     12  4  0          16 ..  stride * height u16, LE,
 *   R in the low bits: (r>>3) | (g>>2)<<5 | (b>>3)<<11
 * A hero is 480x272 at stride 512 (GBAdhoc's 512x512 hero texture: one read).
 * Box art is at most 128x128 at stride 128: GBAdhoc 5.0.0's list refuses a
 * .565 taller than its 128-texel stride, though its box is 128x176.
 * The 4x4 ordered dither is GBAdhoc's tools/heroforge/raw565.py, bit for bit
 * (shared/tests/test_565.c). */
#define XW_565_HDR 16
enum { XW_565_HERO_W = 480, XW_565_HERO_H = 272, XW_565_HERO_STRIDE = 512, XW_565_BOX = 128 };
/* 0 = a whole, valid .565; fills w, h, stride */
int xw_565_info(const unsigned char *d, size_t n, int *w, int *h, int *stride);
/* RGBA8888 rows of w pixels (transparency goes to black) -> a .565 file */
int xw_565_from_rgba(const unsigned char *rgba, int w, int h, int stride, xw_buf *out);
/* a .565 file -> w*h RGBA8888 (opaque); `rgba` holds w*h*4 bytes */
int xw_565_to_rgba(const unsigned char *d, size_t n, unsigned char *rgba);
/* Any image stb_image reads, or a .565: `hero` 1 = covered into 480x272, stride
 * 512; 0 = fitted inside 128x128 (no margins: the file is as big as the
 * picture), stride 128.  A .565 of that shape already comes back as it is. */
int xw_image_565(const char *path, int hero, xw_buf *out);
/* a .565 file as a PNG of its picture (to show it where only PNGs show) */
int xw_565_png(const unsigned char *d, size_t n, xw_buf *png);
/* An image file's first bytes are a PNG's, a JPEG's, a BMP's or a .565's */
int xw_is_image(const unsigned char *d, size_t n);
/* GBAdhoc's art slot for a ROM stem is taken: any of <install>/<dir>/<stem>.
 * 565, png, jpg, jpeg or bmp is there (GBAdhoc's own list of names). */
int xw_art_taken(const char *install, const char *dir, const char *stem);

/* A folder name from a title: letters, digits, space, - and _, at most 32. */
void xw_folder_from_title(const char *title, char *out, size_t cap);

typedef struct
{
   const unsigned char *template_pbp;  /* the launcher's EBOOT.PBP */
   size_t template_len;
   const char *title;        /* XMB title, UTF-8 */
   const char *rom;          /* relative to GBAdhoc's roms/ (or dev:/...), long names */
   const char *rom8;         /* the same path in FAT 8.3 names when a part of it is not
                                ASCII (launch.ini's rom8); NULL or "" = none */
   const char *gbadhoc;      /* GBAdhoc's folder, e.g. "PSP/GAME/GBAdhoc" */
   const char *icon_image;   /* NULL = no ICON0 (the XMB's default) */
   const char *bg_image;     /* NULL = no PIC1 */
   const char *root;         /* the card's root ("G:/", "/mnt/psp") */
   const char *folder;       /* under PSP/GAME, "<name>" or "<category>/<name>";
                                NULL = from the title */
} xw_entry;

/* A ROM picked on the PSP's card (".../PSP/GAME/<gbadhoc>/roms/<rel>", or
 * one category down, ".../PSP/GAME/<category>/<gbadhoc>/roms/<rel>"): the
 * card's root, GBAdhoc's folder ("PSP/GAME/[<category>/]<gbadhoc>") and the
 * ROM relative to roms/.  0 = it is inside a GBAdhoc install; -1 = not. */
int xw_infer(const char *rom_path, char *root, size_t root_cap, char *gbadhoc,
             size_t gb_cap, char *rel, size_t rel_cap);

/* The ROM as launch.ini names it: `out` is `rel`, the long names, always.
 * Whether the PSP's firmware opens a name that is not ASCII ("Pokémon") by
 * its long name or only by its FAT 8.3 name cannot be known off the PSP, and
 * GBAdhoc keys the game's save on whichever its own list uses; so when a
 * part of `rel` is not ASCII, `out8` gets the same path in 8.3 names (Windows
 * reads them off the card) for launch.ini's rom8, and the entry's launcher
 * picks, on the PSP, the name GBAdhoc's list does (shared/rom_resolve.h).
 * `out8` is "" for a plain ASCII path.  1 = not ASCII and no 8.3 names known
 * (not on Windows): the entry works where the firmware opens the long name. */
int xw_rom_for_psp(const char *rom_path, const char *rel, char *out, size_t cap,
                   char *out8, size_t cap8);

/* GBAdhoc's own art for a ROM, if the install has it: hero/<stem>.png (a
 * 480x272 background) and boxart/<stem>.{png,bmp,jpg} (the icon).  Either
 * comes back "" when there is none.  `install` = root + gbadhoc folder. */
void xw_default_art(const char *install, const char *rom_rel, char *hero,
                    size_t hero_cap, char *box, size_t box_cap);

/* A title from a ROM file name: the stem, "(USA)"-style tags kept. */
void xw_title_from_rom(const char *rom_rel, char *out, size_t cap);

/* Write PSP/GAME/<folder>/{EBOOT.PBP,launch.ini} under entry->root (a
 * category folder is made if missing).  On success `made` holds the folder
 * written.  On failure `err` says why. */
int xw_make_entry(const xw_entry *e, char *made, size_t made_cap, char *err,
                  size_t err_cap);


/* ---- added for GBAdhoc XMB (the desktop app; API-NOTES.md) ------------
 * Everything above is unchanged.  These split xw_make_entry into parts so a
 * maker can stage an entry and move it into place, use art it composed
 * itself, and read entries back. */

/* EBOOT.PBP for `e` in memory.  `icon_png` / `pic_png`, when not NULL, are
 * finished PNGs used as they are (they must be 144x80 and 480x272); when
 * NULL, e->icon_image / e->bg_image are made into PNGs as xw_make_entry
 * does.  0 = ok; on failure `err` says why. */
int xw_build_pbp(const xw_entry *e, const xw_buf *icon_png,
                 const xw_buf *pic_png, xw_buf *pbp, char *err, size_t err_cap);

/* launch.ini's text for `e` (what xw_make_entry writes). */
void xw_launch_ini(const xw_entry *e, char *out, size_t cap);

/* rom and gbadhoc from launch.ini's text ("" when absent).  0 = has rom. */
int xw_parse_launch_ini(const char *text, char *rom, size_t rom_cap,
                        char *gbadhoc, size_t gb_cap);
/* launch.ini's rom8 ("" when absent) */
void xw_parse_launch_rom8(const char *text, char *rom8, size_t cap);

/* A PNG's size from its IHDR.  0 = ok. */
int xw_png_size(const unsigned char *png, size_t len, int *w, int *h);

/* An entry folder read back: TITLE from EBOOT.PBP's PARAM.SFO, rom and
 * gbadhoc from launch.ini; `launcher` 1 when DATA.PSP is the template's
 * (0 = a different or older launcher, -1 = no template given).  0 = the
 * folder holds an EBOOT.PBP and a launch.ini. */
typedef struct
{
   char title[160];
   char rom[1024];
   char rom8[1024];          /* launch.ini's rom8, "" when it has none */
   char gbadhoc[256];
   int launcher;
   int has_icon, has_pic;
   size_t pbp_len;
} xw_entry_info;
int xw_read_entry(const char *dir, const unsigned char *template_pbp,
                  size_t template_len, xw_entry_info *info);

/* One section (XW_ICON0, XW_PIC1, ...) of a PBP file, copied out.  0 = ok
 * (an empty section is ok with out->len 0). */
int xw_pbp_section_file(const char *pbp_path, int sect, xw_buf *out);

/* CRC-32 (the zlib/No-Intro one); start with crc = 0. */
unsigned long xw_crc32(unsigned long crc, const void *data, size_t len);

/* ---- PSP/GAME and Categories Lite (GitHub issue #1) --------------------
 * Categories Lite (codestation/gclite) groups the XMB's games by the folders
 * directly in PSP/GAME.  A folder there that is not a game (it holds no
 * EBOOT.PBP, PARAM.PBP or PBOOT.PBP) is a category; with the plugin's
 * prefix option on, a folder named CAT_<name> is one (v1.6's sort option
 * only hides two characters after it: CAT_01Name).  The games inside are
 * real folders, PSP/GAME/<category>/<game>/EBOOT.PBP: the plugin changes
 * what the XMB lists, never the paths homebrew, the launcher or Windows see.
 * So GBAdhoc and entries are looked for in PSP/GAME and one folder down, in
 * each folder xw_is_container() accepts: every mode of the plugin, from the
 * card alone (its settings are never read).  Never deeper (the plugin has
 * one level) and never inside a game folder (GBAdhoc's roms/, an entry). */

/* PSP/GAME/<name> is looked inside: its name starts with CAT_ (any case),
 * or `is_game` is 0 (no EBOOT.PBP, PARAM.PBP or PBOOT.PBP in it). */
int xw_is_container(const char *name, int is_game);

/* The category of a path under PSP/GAME: "CAT_Emu" for "PSP/GAME/CAT_Emu/
 * GBAdhoc" or "CAT_Emu/XMB_x", "" for "PSP/GAME/GBAdhoc" or "XMB_x". */
void xw_category_of(const char *path, char *out, size_t cap);

/* The longest entry folder name to make in `category` ("" = the top of
 * PSP/GAME): 32 at the top; in a category 30 - strlen(category), as
 * Categories Lite's folder mode lists <category>/<name> only up to 30
 * characters (its readme); never below 8. */
size_t xw_folder_cap(const char *category);
/* The same for a category whose long name is `category_bytes` UTF-8 bytes (a non-ASCII
 * letter counts at least two, as the plugin counts it), when the name at hand may be the
 * shorter 8.3 one (the PSP app). */
size_t xw_folder_cap_n(size_t category_bytes);

/* 0 when an entry may be written to PSP/GAME/<folder>: "<name>" or
 * "<category>/<name>", no "." or ".." part, no other separator. */
int xw_folder_ok(const char *folder);

/* A NEW entry's folder, the same rule in both apps: "<category>/<name>" ("<name>" when
 * `category` is "" or NULL) for the first of <name>, <name>_2 ... <name>_99 that `taken`
 * says is free (0), each cut to `cap` characters with its suffix kept (and no '_' left
 * just before it).  Names cut that short collide often (a Categories Lite category leaves
 * 8 to 29 characters), so a new entry never goes into a folder that is there: another
 * game's entry, another program, a category.  `taken` gets the folder under PSP/GAME.
 * 0 = `out` holds it; -1 = all 99 are taken, or it does not fit `out`. */
#define XW_FOLDER_SUFFIX_MAX 99
int xw_folder_unique(const char *category, const char *name, size_t cap,
                     int (*taken)(const char *folder, void *ctx), void *ctx,
                     char *out, size_t out_cap);

/* GBAdhoc keeps its own folder, argv[0] up to the last '/' with the device
 * ("ms0:/PSP/GAME/GBAdhoc"), in 128 bytes (main_psp.c g_dir_base) and runs
 * from a default folder when it is longer: entries are refused for such an
 * install.  1 = "ms0:/" + gbadhoc fits. */
#define XW_GBADHOC_DIR_MAX 127
int xw_gbadhoc_path_ok(const char *gbadhoc);

#endif
