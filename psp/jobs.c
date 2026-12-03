/* jobs.c -- see jobs.h. */
#include "jobs.h"
#include "theme.h"

#include <pspkernel.h>
#include <malloc.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "art.h"
#include "net.h"
#include "util.h"
#include "../shared/xw_core.h"
#include "gen/launcher_pbp.h"
#include "labtest.h"

task_t g_task;
static lock_t g_lock;            /* g_task text, the request queue, retired buffers */
static int g_sema;               /* wakes the worker */
static volatile int g_net_state; /* NET_OFF / CONNECTING / ONLINE */
static volatile int g_net_retry;
static char g_ssid[64];

void task_lock(void) { lock_take(&g_lock); }
void task_unlock(void) { lock_give(&g_lock); }

/* ---- retired buffers ---- */

static void *g_retired[256];
static int g_nretired;

static void retire(void *p)
{
   if (!p) return;
   lock_take(&g_lock);
   if (g_nretired < 256)
      g_retired[g_nretired++] = p;
   else
      free(p);                     /* never happens at 60 fps */
   lock_give(&g_lock);
}

void jobs_frame_end(void)
{
   void *batch[256];
   int n, i;
   lock_take(&g_lock);
   n = g_nretired;
   memcpy(batch, g_retired, sizeof(void *) * (size_t)n);
   g_nretired = 0;
   lock_give(&g_lock);
   for (i = 0; i < n; i++)
      free(batch[i]);
}

/* ---- steps ---- */

static void step(int st, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void step(int st, const char *fmt, ...)
{
   va_list ap;
   char b[160];
   va_start(ap, fmt);
   vsnprintf(b, sizeof(b), fmt, ap);
   va_end(ap);
   lock_take(&g_lock);
   if (g_task.nsteps < MAX_STEPS)
   {
      snprintf(g_task.steps[g_task.nsteps].msg, sizeof(g_task.steps[0].msg), "%s", b);
      g_task.steps[g_task.nsteps].st = st;
      g_task.nsteps++;
   }
   lock_give(&g_lock);
   LOG("step %d %s", st, b);
}

/* replace the last step (a pending one) */
static void step_end(int st, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void step_end(int st, const char *fmt, ...)
{
   va_list ap;
   char b[160];
   va_start(ap, fmt);
   vsnprintf(b, sizeof(b), fmt, ap);
   va_end(ap);
   lock_take(&g_lock);
   if (g_task.nsteps > 0)
   {
      snprintf(g_task.steps[g_task.nsteps - 1].msg, sizeof(g_task.steps[0].msg), "%s", b);
      g_task.steps[g_task.nsteps - 1].st = st;
   }
   lock_give(&g_lock);
   LOG("step* %d %s", st, b);
}

/* ---- requests (low priority) ---- */

enum { RQ_ICON = 1, RQ_PIC, RQ_THUMB };
typedef struct { int type, game; char path[PATHCAP]; int sect, w, h, cover; } req_t;
#define NREQ 32
static req_t g_req[NREQ];
static int g_nreq;

typedef struct { int game, ver; img_slot s; int used; } pic_slot;
#define NPIC 3
static pic_slot g_pics[NPIC];

typedef struct { char path[PATHCAP]; int sect, w, h, cover; img_slot s; int used; } thumb_slot;
#define NTHUMB 24
static thumb_slot g_thumbs[NTHUMB];
static int g_clock;

static void request(const req_t *r)
{
   int i;
   lock_take(&g_lock);
   for (i = 0; i < g_nreq; i++)
      if (g_req[i].type == r->type && g_req[i].game == r->game && strcmp(g_req[i].path, r->path) == 0 &&
          g_req[i].w == r->w && g_req[i].sect == r->sect)
      {
         lock_give(&g_lock);
         return;
      }
   if (g_nreq == NREQ)
   {
      memmove(g_req, g_req + 1, sizeof(req_t) * (NREQ - 1));   /* drop the oldest */
      g_nreq--;
   }
   g_req[g_nreq++] = *r;
   lock_give(&g_lock);
   sceKernelSignalSema(g_sema, 1);
}

const img_slot *jobs_icon(int gi)
{
   game *g = &g_games[gi];
   if (g->icon_img.state == IMG_READY && g->icon_img.ver == g->ver)
      return &g->icon_img;
   if (g->icon_img.state != IMG_LOADING || g->icon_img.ver != g->ver)
   {
      req_t r;
      memset(&r, 0, sizeof(r));
      r.type = RQ_ICON;
      r.game = gi;
      request(&r);
   }
   return g->icon_img.state == IMG_READY ? &g->icon_img : NULL;   /* the stale one meanwhile */
}

float jobs_fade(const img_slot *s)
{
   /* .18 s from when the picture arrived */
   float k = (float)((now_s() - s->born) / 0.18);
   return k < 0 ? 0 : k > 1 ? 1 : k;
}

const img_slot *jobs_pic(int gi)
{
   game *g = &g_games[gi];
   int i;
   if (g->bg.kind == ART_NONE)
      return NULL;             /* nothing chosen: the wave, or the plate (ui_kit.c draws either) */

   for (i = 0; i < NPIC; i++)
      if (g_pics[i].game == gi && g_pics[i].ver == g->ver && g_pics[i].s.state != IMG_NONE)
      {
         g_pics[i].used = ++g_clock;
         return g_pics[i].s.state == IMG_READY ? &g_pics[i].s : NULL;
      }
   {
      req_t r;
      memset(&r, 0, sizeof(r));
      r.type = RQ_PIC;
      r.game = gi;
      request(&r);
   }
   /* while it loads, the previous picture of the same game if there is one */
   for (i = 0; i < NPIC; i++)
      if (g_pics[i].game == gi && g_pics[i].s.state == IMG_READY)
         return &g_pics[i].s;
   return NULL;
}

const img_slot *jobs_thumb(const char *path, int sect, int w, int h, int cover)
{
   int i;
   for (i = 0; i < NTHUMB; i++)
      if (g_thumbs[i].s.state != IMG_NONE && g_thumbs[i].sect == sect && g_thumbs[i].w == w && g_thumbs[i].h == h &&
          g_thumbs[i].cover == cover && strcmp(g_thumbs[i].path, path) == 0)
      {
         g_thumbs[i].used = ++g_clock;
         return g_thumbs[i].s.state == IMG_READY || g_thumbs[i].s.state == IMG_FAIL ? &g_thumbs[i].s : NULL;
      }
   {
      req_t r;
      memset(&r, 0, sizeof(r));
      r.type = RQ_THUMB;
      snprintf(r.path, sizeof(r.path), "%s", path);
      r.sect = sect;
      r.w = w;
      r.h = h;
      r.cover = cover;
      request(&r);
   }
   return NULL;
}

static unsigned fnv(const char *s);

/* fresh: the slot showed nothing, or another picture's place was taken: the screen fades
 * the new one in.  An icon re-made while its old self was showing just changes. */
/* A published picture is only shown from then on (what is written to the Memory Stick was
 * written from the image before this), so it is put in the order the GE reads fastest:
 * swizzled, 16 bytes by 8 lines a block.  Measured on a PSP-1000 (the library, four icons
 * and the XMB preview): pictures as plain rows took the GE 4.4 ms of its 5.6 ms a frame;
 * drawn at half size every pixel pulls texels from two rows, which lie a row apart in
 * memory.  In place, a band of 8 rows at a time; a picture whose width is not a multiple
 * of 4 or whose height is not a multiple of 8 stays as it is. */
static int swizzle(uint32_t *px, int w, int h)
{
   uint32_t *band;
   int y, x, r;
   if (w <= 0 || h <= 0 || (w & 3) || (h & 7))
      return 0;
   band = (uint32_t *)malloc((size_t)w * 8 * 4);
   if (!band)
      return 0;
   for (y = 0; y < h; y += 8)
   {
      uint32_t *b = px + y * w;
      memcpy(band, b, (size_t)w * 8 * 4);
      for (x = 0; x < w; x += 4)
         for (r = 0; r < 8; r++)
            memcpy(b + (x >> 2) * 32 + r * 4, band + r * w + x, 16);
   }
   free(band);
   return 1;
}

static void publish(img_slot *s, image *im, int ver, int fresh)
{
   void *old = s->px;
   if (fresh || !old)
      s->born = now_s();
   if (im && im->px)
   {
      s->swz = swizzle(im->px, im->w, im->h);
      sceKernelDcacheWritebackRange(im->px, (unsigned)(im->w * im->h * 4));

      s->w = im->w;
      s->h = im->h;
      s->px = im->px;
      s->ver = ver;
      s->state = IMG_READY;
   }
   else
   {
      s->px = NULL;
      s->ver = ver;
      s->state = IMG_FAIL;
   }
   retire(old);
}

static void run_request(const req_t *r)
{
   image im = { 0 };
   if (r->type == RQ_ICON)
   {
      game *g = &g_games[r->game];
      int ver = g->ver;
      unsigned t0 = now_ms();
      if (g->icon_img.state == IMG_READY && g->icon_img.ver == ver)
         return;
      g->icon_img.state = g->icon_img.px ? IMG_READY : IMG_LOADING;
      {
         /* composed icons are kept between launches: cache/i<key>.raw, the
          * key covering everything the icon is made from (sources and their
          * sizes, fit, title, system) */
         char key[3 * PATHCAP + 200], cp[PATHCAP];
         /* the look it is made in (the main thread changes these, then marks icons stale) */
         int look_night = art_card_night, look_serif = art_icon_serif;
         int hit = 0, night = look_night && art_icon_themed(g);
         /* "w1": the paper cards (a cache an older release left is not this icon); the face
          * of the title; "n": a card in Woodblock Night's look (only a card the theme paints:
          * art alone is the same in both, and a paper card keeps the key it always had) */
         snprintf(key, sizeof(key), "%d|%s|%ld|%d|%s|%ld|%d|%s|%d|w1%d%s", g->icon.kind, g->icon.path, file_size(g->icon.path),
                  g->bg.kind, g->bg.path, file_size(g->bg.path), g->fit, g->title, g->sys, g_prefs.icon_serif, night ? "n" : "");
         snprintf(cp, sizeof(cp), "%s/cache/i%08x%08x.raw", g_st.app_dir, fnv(key), fnv(key + 1));
         {
            unsigned char *d;
            size_t n;
            if (read_all(cp, &d, &n) == 0)
            {
               if (n == 144 * 80 * 4)
               {
                  im.px = (uint32_t *)d;
                  im.w = 144;
                  im.h = 80;
                  hit = 1;
               }
               else
                  free(d);
            }
         }
         if (!hit)
         {
            if (art_icon0_as(g, night, &im) != 0)
               im.px = NULL;
            if (im.px && (im.w != 144 || im.h != 80))
            {
               image f;
               if (img_fit(&im, 144, 80, 0, &f) == 0) { img_free(&im); im = f; }
            }
            if (im.px && look_night == art_card_night && look_serif == art_icon_serif)   /* (not one made across a change) */
            {
               char cd[PATHCAP];
               snprintf(cd, sizeof(cd), "%s/cache", g_st.app_dir);
               mkdirs(cd);
               write_all(cp, im.px, 144 * 80 * 4);
            }
         }
         publish(&g->icon_img, &im, ver, 0);
         /* The look changed while it was made: the main thread's "make it again" (ver -1)
          * came before this publish and was overwritten, so it is marked again.  The look
          * is changed before icons are marked, so one of the two always sees the other. */
         if (look_night != art_card_night || look_serif != art_icon_serif)
            g->icon_img.ver = -1;
         LOG("icon %d %s %ums%s", r->game, g->stem, now_ms() - t0, hit ? " (cached)" : "");
      }
   }
   else if (r->type == RQ_PIC)
   {
      game *g = &g_games[r->game];
      int i, best = 0, ver = g->ver;
      unsigned t0 = now_ms();
      for (i = 0; i < NPIC; i++)
         if (g_pics[i].game == r->game && g_pics[i].ver == ver && g_pics[i].s.state == IMG_READY)
            return;
      for (i = 1; i < NPIC; i++)
         if (g_pics[i].used < g_pics[best].used)
            best = i;
      /* never evict the slot the screen is drawing this game from */
      g_pics[best].game = r->game;
      g_pics[best].ver = ver;
      g_pics[best].used = ++g_clock;
      g_pics[best].s.state = IMG_LOADING;
      if (art_pic1(g, &im) != 0)
         im.px = NULL;
      publish(&g_pics[best].s, &im, ver, 1);
      LOG("pic %d %ums", r->game, now_ms() - t0);
   }
   else
   {
      int i, best = 0;
      for (i = 0; i < NTHUMB; i++)
         if (g_thumbs[i].s.state == IMG_READY && strcmp(g_thumbs[i].path, r->path) == 0 && g_thumbs[i].w == r->w &&
             g_thumbs[i].sect == r->sect && g_thumbs[i].cover == r->cover)
            return;
      for (i = 1; i < NTHUMB; i++)
         if (g_thumbs[i].used < g_thumbs[best].used)
            best = i;
      {
         thumb_slot *t = &g_thumbs[best];
         snprintf(t->path, sizeof(t->path), "%s", r->path);
         t->sect = r->sect;
         t->w = r->w;
         t->h = r->h;
         t->cover = r->cover;
         t->used = ++g_clock;
         t->s.state = IMG_LOADING;
         if (art_thumb(r->path, r->sect, r->w, r->h, r->cover, &im) != 0)
            im.px = NULL;
         publish(&t->s, &im, 0, 1);
      }
   }
}

/* ---- network ---- */

/* One attempt: every saved XMB connection, the one that worked last time
 * first.  beta.2 only ever tried slot 1 (sceNetApctlConnect(1)); a console
 * whose working profile sits in another slot -- the owner's Go: "GBAdhoc
 * Relay", made by GBAdhoc's Mystery Gift -- never came online, and the
 * fallback network dialog then failed too.  This is the bring-up GBAdhoc
 * itself uses on the same console (mgift_net.c: modules, sceNetInit,
 * InetInit, ApctlInit, then ApctlConnect(saved slot) and poll for GOT_IP). */
static int g_net_slot;            /* the slot that last worked, 0 = none */
static volatile int g_net_attempts;
static volatile int g_net_busy = 1;   /* an attempt is running or about to (set before the retry flag drops) */
static char g_net_err[200];
static char g_net_trying[40];         /* the connection being tried now, "" = none */

/* <app>/net.ini: "slot = N", the connection that worked last */
static int net_slot_load(void)
{
   char p[PATHCAP], v[16];
   unsigned char *d;
   size_t n;
   int s = 0;
   snprintf(p, sizeof(p), "%s/net.ini", g_st.app_dir);
   if (read_all(p, &d, &n) == 0)
   {
      d[n] = 0;
      if (ini_get((const char *)d, "slot", v, sizeof(v)) == 0)
         s = atoi(v);
      free(d);
   }
   return s > 0 && s <= 10 ? s : 0;
}

static void net_slot_save(int slot)
{
   char p[PATHCAP], b[32];
   int n = snprintf(b, sizeof(b), "slot = %d\n", slot);
   snprintf(p, sizeof(p), "%s/net.ini", g_st.app_dir);
   write_all(p, b, (size_t)n);
}

static void net_trace_log(const char *msg)
{
   LOG("net| %s", msg);
}

static void net_attempt(void)
{
   int slots[10], n, i, rc = NET_E_OFFLINE;
   char ip[32], name[40];
   unsigned code = 0;
   const char *step;
   if (net_init() != NET_OK)
   {
      step = net_last_error(&code);
      /* with what the firmware had left to load into (a module load that
       * fails for memory says 0x800208D9 / 0x800200D9) */
      snprintf(g_net_err, sizeof(g_net_err), "%s failed (0x%08X), %u KB free", step, code,
               (unsigned)(sceKernelMaxFreeMemSize() / 1024));
      LOG("net: %s", g_net_err);
      return;
   }
   /* advisory: the Go can read "off" just after net_init; net_connect waits
    * again and apctl reports a switch that is really off (0x80410A06) */
   if (!net_wlan_switch_wait(5000, NULL))
      LOG("net: the Wi-Fi switch still reads off after 5 s; trying anyway");
   n = net_profiles(slots, 10);
   LOG("net: %d saved connection%s", n, n == 1 ? "" : "s");
   if (n == 0)
   {
      snprintf(g_net_err, sizeof(g_net_err), "no saved connection in the XMB's Network Settings");
      return;
   }
   /* The last good one to the front.  It used to live in memory only, so
    * every launch tried the XMB's slots in order: with home Wi-Fi in slot 1
    * and the phone hotspot after it, a session away from home spent the
    * whole home budget first, while the hotspot (which sleeps when no one
    * joins) was left waiting.  Now it is kept in net.ini. */
   if (!g_net_slot)
      g_net_slot = net_slot_load();
   for (i = 1; i < n; i++)
      if (slots[i] == g_net_slot)
      {
         memmove(slots + 1, slots, sizeof(int) * (size_t)i);
         slots[0] = g_net_slot;
         break;
      }
   g_net_err[0] = 0;
   for (i = 0; i < n; i++)
   {
      unsigned t0 = now_ms(), ap;
      net_profile_name(slots[i], name, sizeof(name));
      g_net_state = NET_CONNECTING;
      snprintf(g_net_trying, sizeof(g_net_trying), "%s", name);
      LOG("net: trying connection %d \"%s\" (%d of %d)", slots[i], name, i + 1, n);
      rc = net_connect(slots[i], NULL);
      if (rc == NET_OK)
      {
         if (g_net_slot != slots[i])
            net_slot_save(slots[i]);
         g_net_slot = slots[i];
         net_info(g_ssid, sizeof(g_ssid), ip, sizeof(ip));
         if (!g_ssid[0])
            snprintf(g_ssid, sizeof(g_ssid), "%s", name);
         g_net_state = NET_ONLINE;
         g_net_err[0] = 0;
         g_net_trying[0] = 0;
         LOG("net online: connection %d \"%s\" ssid %s ip %s in %u ms", slots[i], name, g_ssid, ip, now_ms() - t0);
         return;
      }
      step = net_last_error(&code);
      ap = net_apctl_error();
      LOG("net: connection %d \"%s\": %s 0x%08X%s%s after %u ms (apctl error event 0x%08X)", slots[i], name, step, code,
          net_apctl_err_name(code)[0] ? " = " : "", net_apctl_err_name(code), now_ms() - t0, ap);
      /* every connection's reason, the one used last time first */
      {
         size_t l = strlen(g_net_err);
         if (l < sizeof(g_net_err) - 1)
            snprintf(g_net_err + l, sizeof(g_net_err) - l, "%s\"%.20s\": %s (0x%08X)", l ? "; " : "", name,
                     net_apctl_err_name(code)[0] ? net_apctl_err_name(code) : step, code);
      }
      /* the next connection starts from a fresh apctl (GBAdhoc tears the
       * whole stack down after a failed bring-up) */
      if (rc != NET_E_CANCEL)
         net_apctl_reset();
   }
   g_net_trying[0] = 0;
   g_net_state = NET_OFF;
}

static void (*volatile g_net_call)(void);

void jobs_net_call(void (*fn)(void))
{
   g_net_call = fn;
}

void jobs_net_prefer(int slot)
{
   if (slot < 1 || slot > 10 || slot == g_net_slot)
      return;
   g_net_slot = slot;
   net_slot_save(slot);
}

static int net_thread(SceSize a, void *b)
{
   (void)a; (void)b;
   for (;;)
   {
      if (g_net_state != NET_ONLINE)
      {
         net_attempt();
         if (g_net_state != NET_ONLINE)
            g_net_state = NET_OFF;
      }
      g_net_attempts++;
      g_net_busy = 0;
      /* until asked again; and keep the state honest (an AP that went away) */
      while (!g_net_retry)
      {
         sceKernelDelayThread(500 * 1000);
         if (g_net_call)
         {
            /* newconn.c's scan / save / test: Wi-Fi stays on this thread */
            void (*f)(void) = g_net_call;
            f();
            g_net_call = NULL;
         }
         if (g_net_state == NET_ONLINE && net_state() != NET_ONLINE)
            g_net_state = NET_OFF;
      }
      g_net_busy = 1;
      g_net_retry = 0;
   }
   return 0;
}

int jobs_online(void)
{
   return g_net_state == NET_ONLINE ? 1 : g_net_state == NET_CONNECTING ? -1 : 0;
}

int jobs_net_attempts(void)
{
   return g_net_attempts;
}

int jobs_net_busy(void)
{
   return g_net_busy || g_net_retry;
}

void jobs_net_error(char *out, int cap)
{
   snprintf(out, (size_t)cap, "%s", g_net_err);
}

void jobs_net_retry(void)
{
   if (net_state() == NET_ONLINE)
   {
      char ip[32];
      net_info(g_ssid, sizeof(g_ssid), ip, sizeof(ip));
      g_net_state = NET_ONLINE;
      g_net_err[0] = 0;
      return;
   }
   g_net_retry = 1;
}

void jobs_net_info(char *ssid, int cap)
{
   snprintf(ssid, (size_t)cap, "%s", g_ssid);
}

/* ---- art lookup ---- */

static const char *sys_dir(char s)
{
   return s == 'B' ? "Nintendo - Game Boy" : s == 'C' ? "Nintendo - Game Boy Color" : "Nintendo - Game Boy Advance";
}

static unsigned fnv(const char *s)
{
   unsigned h = 2166136261u;
   while (*s) h = (h ^ (unsigned char)*s++) * 16777619u;
   return h;
}

/* GBAdhoc-heroart's psp/ folder: art already in GBAdhoc's own .565 form (a
 * hero 480x272, box art inside 128x128, dithered on a PC), so the PSP
 * downloads a fraction of the bytes and decodes nothing.  A title that is not
 * there is looked up as before: the picture, resized here. */
#define PACK_BASE "https://raw.githubusercontent.com/ShoshinFauteux/GBAdhoc-heroart/main/psp"

/* a file whose first bytes are a picture's (PNG, JPEG, BMP) or a whole .565 */
static int file_is_image(const char *p)
{
   unsigned char h[32];
   SceUID f = sceIoOpen(p, PSP_O_RDONLY, 0);
   int n;
   long sz;
   if (f < 0)
      return 0;
   n = sceIoRead(f, h, sizeof(h));
   sz = (long)sceIoLseek(f, 0, PSP_SEEK_END);
   sceIoClose(f);
   if (n < 16)
      return 0;
   if (memcmp(h, "565R", 4) == 0)
      return sz == XW_565_HDR + (long)(h[8] | h[9] << 8) * (h[6] | h[7] << 8) * 2;
   return xw_is_image(h, (size_t)n);
}

/* An art file in the cache: <kind><hash>.565 (from the pack) or .png (a
 * picture as it was downloaded, or a hero this PSP resized).  A file that
 * is no picture -- a network's sign-in page kept by an earlier build -- is
 * removed, so it is looked up again.  1 = `path` is it. */
static int cache_have(char *path, char kind, const char *name)
{
   static const char *const ext[2] = { "565", "png" };
   int i;
   for (i = 0; i < 2; i++)
   {
      snprintf(path, PATHCAP, "%s/cache/%c%08x.%s", g_st.app_dir, kind, fnv(name), ext[i]);
      if (!file_exists(path))
         continue;
      if (file_is_image(path))
         return 1;
      LOG("cache: %s is not a picture, removed", path);
      sceIoRemove(path);
   }
   path[0] = 0;
   return 0;
}

/* Why one download failed, for the screen and log/xmbapp.log: the step
 * (DNS, connect, TLS, HTTP status, read, decode, memory) and its code. */
typedef struct
{
   int rc, status, tries, code;
   char step[12];
   char err[160];
} dl_err;

#define DL_TRIES 4          /* 1 + 3 retries: 1 s, 2 s, 4 s apart */

/* "TLS -0x7280", "DNS 0x80410408", "HTTP 503", "decode", ... */
static void dl_code(const dl_err *e, char *out, size_t cap)
{
   const char *s = e->step;
   if (!strcmp(s, "dns"))
      snprintf(out, cap, e->code == 60 ? "DNS timeout" : "DNS 0x%08X", (unsigned)e->code);
   else if (!strcmp(s, "tls"))
      snprintf(out, cap, "TLS -0x%04X", (unsigned)-e->code);
   else if (!strcmp(s, "http"))
      snprintf(out, cap, "HTTP %d", e->code ? e->code : e->status);
   else if (!strcmp(s, "connect") || !strcmp(s, "send") || !strcmp(s, "read"))
      snprintf(out, cap, "%s%s errno %d", s[0] == 'c' ? "connect" : s[0] == 's' ? "send" : "read",
               e->code == 60 ? " timeout," : "", e->code);
   else if (!strcmp(s, "memory"))
      snprintf(out, cap, "memory, %d KB", e->code);
   else if (!strcmp(s, "decode"))
      snprintf(out, cap, "decode %d", e->code);
   else if (!strcmp(s, "body"))
      snprintf(out, cap, "not a picture");
   else if (s[0])
      snprintf(out, cap, "%s %d", s, e->code);
   else
      snprintf(out, cap, "rc %d", e->rc);
}

/* one line for the steps list: "Hero art: TLS -0x7280 after 4 tries (...)" */
static void dl_msg(const char *what, const dl_err *e, char *out, size_t cap)
{
   char c[48];
   dl_code(e, c, sizeof(c));
   snprintf(out, cap, "%s failed: %s%s%s. %s", what, c,
            e->tries > 1 ? " after " : "", e->tries > 1 ? (e->tries == 2 ? "2 tries" : e->tries == 3 ? "3 tries" : "4 tries") : "",
            e->err);
}

#ifdef XMB_NETTEST
/* test builds only: thumbnails.libretro.com -> <art_base>/libretro,
 * raw.githubusercontent.com -> <art_base>/raw (a local server that delays,
 * drops or rate-limits on purpose) */
char g_art_base[128];
static const char *test_url(const char *url, char *buf, size_t cap)
{
   static const char *const from[2] = { "http://thumbnails.libretro.com", "https://raw.githubusercontent.com" };
   static const char *const to[2] = { "/libretro", "/raw" };
   int i;
   if (!g_art_base[0])
      return url;
   for (i = 0; i < 2; i++)
      if (strncmp(url, from[i], strlen(from[i])) == 0)
      {
         snprintf(buf, cap, "%s%s%s", g_art_base, to[i], url + strlen(from[i]));
         return buf;
      }
   return url;
}
#endif

/* `want`: any picture, a hero .565 (480x272), a box-art .565 (inside
 * 128x128), or a 480x272 PNG.  Anything else an HTTP 200 carries -- a sign-in
 * page, an error page -- is not written: it is a failure of the network, not
 * the art. */
enum { WANT_IMAGE = 0, WANT_HERO565, WANT_BOX565, WANT_HERO_PNG };

static int body_ok(const unsigned char *d, size_t n, int want)
{
   int w, h, st;
   if (want == WANT_IMAGE)
      return xw_is_image(d, n);
   if (want == WANT_HERO_PNG)          /* a PNG already 480x272: kept as it is */
      return xw_png_size(d, n, &w, &h) == 0 && w == XW_565_HERO_W && h == XW_565_HERO_H;
   if (xw_565_info(d, n, &w, &h, &st) != 0)
      return 0;
   return want == WANT_HERO565 ? w == XW_565_HERO_W && h == XW_565_HERO_H && st == XW_565_HERO_STRIDE
                               : w <= XW_565_BOX && h <= XW_565_BOX && st == XW_565_BOX;
}

static int http_to_file(const char *url, const char *file, dl_err *e, int tries, int want)
{
   net_resp r;
   int rc;
#ifdef XMB_NETTEST
   char tb[800];
   url = test_url(url, tb, sizeof(tb));
#endif
   rc = net_get_robust(url, &r, 6 * 1024 * 1024, &g_task.cancel, NULL, NULL, tries);
   memset(e, 0, sizeof(*e));
   e->status = r.status;
   e->tries = r.tries;
   e->code = r.code;
   snprintf(e->step, sizeof(e->step), "%s", r.step);
   snprintf(e->err, sizeof(e->err), "%s", r.err);
   LOG("GET %s -> rc %d status %d %u B %u ms (tls %u, dns %u) tries %d%s%s step %s code %d%s%s", url, rc, r.status,
       (unsigned)r.len, r.ms_total, r.ms_tls, r.ms_dns, r.tries, r.resumed ? " resumed" : "", "",
       r.step[0] ? r.step : "-", r.code, r.err[0] ? " : " : "", r.err);
   if (rc == NET_OK && r.status == 200 && r.len && !body_ok(r.data, r.len, want))
   {
      rc = -101;
      snprintf(e->step, sizeof(e->step), "body");
      snprintf(e->err, sizeof(e->err), "The answer was not a picture (a sign-in page on this network?).");
      LOG("GET %s: %u B that are not a picture; not kept", url, (unsigned)r.len);
   }
   else if (rc == NET_OK && r.status == 200 && r.len)
   {
      if (write_all(file, r.data, r.len) != 0)
      {
         rc = -100;
         snprintf(e->step, sizeof(e->step), "write");
         snprintf(e->err, sizeof(e->err), "Could not write the file to the %s.", g_st.label);
      }
   }
   else if (rc == NET_OK)
      rc = -r.status;
   e->rc = rc;
   net_resp_free(&r);
   return rc;
}

/* a failure that says nothing about whether the art exists */
static int dl_transient(const dl_err *e)
{
   if (e->rc == NET_OK || e->rc == NET_E_OFFLINE || e->rc == NET_E_CANCEL)
      return 0;
   if (e->rc < 0 && e->rc > -100)          /* NET_E_* */
      return 1;
   return e->rc == -100 || e->rc == -101 || e->status >= 500 || e->status == 429;
}

/* get one box-art candidate into the cache; 1 = have it */
static int g_box1_down;      /* thumbnails.libretro.com failed in this lookup */

/* the pack's box art: tried until three lookups in a row found nothing with
 * none found yet this session (the pack is not published, or not for boxes) */
static int g_pack_box_hit, g_pack_box_miss;
static int g_gh_down;        /* raw.githubusercontent.com failed in this lookup */

static int fetch_box(box_cand *c, int *rate, int *offline, dl_err *fail)
{
   char url[700];
   int rc;
   dl_err e;
   if (c->cache[0] && file_exists(c->cache))
      return 1;
   if (cache_have(c->cache, 'b', c->name))
      return 1;
   {
      char e1[160], e2[400];
      char sysc = c->sys ? c->sys : 'A';
      net_urlencode_path(sys_dir(sysc), e1, sizeof(e1));
      net_urlencode_path(c->name, e2, sizeof(e2));
      if (g_pack_box_hit || g_pack_box_miss < 3)
      {
         snprintf(c->cache, sizeof(c->cache), "%s/cache/b%08x.565", g_st.app_dir, fnv(c->name));
         snprintf(url, sizeof(url), PACK_BASE "/boxart/%s/%s.565", e1, e2);
         rc = http_to_file(url, c->cache, &e, 2, WANT_BOX565);
         if (rc == NET_OK)
         {
            g_pack_box_hit = 1;
            g_pack_box_miss = 0;
            return 1;
         }
         if (e.status == 404)
            g_pack_box_miss++;
         else if (e.status == 429 || e.status == 403 || rc == NET_E_OFFLINE || rc == NET_E_CANCEL)
         {
            c->cache[0] = 0;
            if (e.status == 429 || e.status == 403) *rate = 1;
            if (rc == NET_E_OFFLINE) *offline = 1;
            return 0;
         }
         else if (dl_transient(&e))
            g_gh_down = 1;     /* the picture hosts below; not GitHub's mirror again */
      }
      snprintf(c->cache, sizeof(c->cache), "%s/cache/b%08x.png", g_st.app_dir, fnv(c->name));
      snprintf(url, sizeof(url), "http://thumbnails.libretro.com/%s/Named_Boxarts/%s.png", e1, e2);
      /* the plain-HTTP host first, with a short budget when a mirror
       * exists; once it has failed for a transient reason the rest of this
       * lookup goes straight to the mirror */
      int skipped = g_box1_down;
      if (!skipped)
         rc = http_to_file(url, c->cache, &e, 2, WANT_IMAGE);
      else
      {
         memset(&e, 0, sizeof(e));
         e.rc = rc = NET_E_CONNECT;
      }
      if (!skipped && dl_transient(&e))
      {
         g_box1_down = 1;
         LOG("thumbnails.libretro.com failed (%s %d): the HTTPS mirror for the rest of this lookup", e.step, e.code);
      }
      if (!g_gh_down && (dl_transient(&e) || (rc < 0 && rc != -404 && e.status >= 400 && e.status != 404)))
      {
         /* the HTTPS mirror */
         char sd[96], *p;
         dl_err first = e;
         snprintf(sd, sizeof(sd), "%s", sys_dir(sysc));
         for (p = sd; *p; p++)
            if (*p == ' ') *p = '_';
         snprintf(url, sizeof(url), "https://raw.githubusercontent.com/libretro-thumbnails/%s/master/Named_Boxarts/%s.png", sd, e2);
         rc = http_to_file(url, c->cache, &e, DL_TRIES, WANT_IMAGE);
         /* both failed: report the mirror's reason unless it was a plain 404 */
         if (rc != NET_OK && e.status == 404 && !skipped && dl_transient(&first))
            e = first;
      }
   }
   if (rc == NET_OK)
      return 1;
   c->cache[0] = 0;
   if (e.status == 429 || e.status == 403) *rate = 1;
   if (rc == NET_E_OFFLINE) *offline = 1;
   if (dl_transient(&e) && fail && !fail->rc)
      *fail = e;
   return 0;
}

static void fill_cands(game *g)
{
   int i;
   if (g->ncand)
      return;
   for (i = 0; i < g->m.nbox && i < NAMES_MAXCAND; i++)
   {
      box_cand *c = &g->cand[i];
      memset(c, 0, sizeof(*c));
      snprintf(c->name, sizeof(c->name), "%s", g->m.box[i].name);
      names_region(c->name, c->region, 60);
      c->sys = g->m.box[i].sys;
      c->conf = g->m.box[i].conf;
      c->below = g->m.box[i].below;
   }
   g->ncand = i;
}

/* The hero into the cache: the pack's 480x272 .565; else the pack's 480x272
 * PNG (psp/<name>.png, published since 2026-11: a seventh of the master's
 * bytes and nothing to resize); else, for a title in neither, the master,
 * resized here to a 480x272 PNG.  1 found, 0 none, -1 rate, -2 network
 * failed, -3 decode/resize failed (fail says why) */
static int fetch_hero(game *g, dl_err *fail)
{
   const char *name = g->m.hero ? g->m.hero : g->m.nointro;
   char enc[400], url[600], raw[PATHCAP];
   int rc;
   image src = { 0 }, out = { 0 };
   memset(fail, 0, sizeof(*fail));
   if (!name)
      return 0;
   if (cache_have(g->hero_cache, 'h', name))
      return 1;
   /* names in the repo use '&' where Named_Boxarts has '_' */
   {
      char nm[200], *p;
      snprintf(nm, sizeof(nm), "%s", name);
      if (!g->m.hero)
         for (p = nm; *p; p++)
            if (*p == '_') *p = '&';
      net_urlencode_path(nm, enc, sizeof(enc));
   }
   snprintf(g->hero_cache, sizeof(g->hero_cache), "%s/cache/h%08x.565", g_st.app_dir, fnv(name));
   snprintf(url, sizeof(url), PACK_BASE "/hero/%s.565", enc);
   rc = http_to_file(url, g->hero_cache, fail, DL_TRIES, WANT_HERO565);
   if (rc == NET_OK)
      return 1;
   if (fail->status != 404)
   {
      g->hero_cache[0] = 0;
      return fail->status == 429 || fail->status == 403 ? -1 : -2;
   }
   snprintf(g->hero_cache, sizeof(g->hero_cache), "%s/cache/h%08x.png", g_st.app_dir, fnv(name));
   snprintf(url, sizeof(url), PACK_BASE "/%s.png", enc);
   rc = http_to_file(url, g->hero_cache, fail, DL_TRIES, WANT_HERO_PNG);
   if (rc == NET_OK)
      return 1;
   if (fail->status != 404 && fail->rc != -101)
   {
      g->hero_cache[0] = 0;
      return fail->status == 429 || fail->status == 403 ? -1 : -2;
   }
   snprintf(url, sizeof(url), "https://raw.githubusercontent.com/ShoshinFauteux/GBAdhoc-heroart/main/masters/%s.png", enc);
   snprintf(raw, sizeof(raw), "%s/cache/hero.tmp", g_st.app_dir);
   rc = http_to_file(url, raw, fail, DL_TRIES, WANT_IMAGE);
   if (rc != NET_OK)
   {
      g->hero_cache[0] = 0;
      if (fail->status == 404) return 0;
      if (fail->status == 429 || fail->status == 403) return -1;
      return -2;
   }
   {
      unsigned t0 = now_ms();
      unsigned char *png;
      size_t len;
      int ok = 0, lr = 0, fr = 0, pr = 0;
      unsigned kb0 = (unsigned)(mallinfo().uordblks / 1024);   /* heap in use */
      if ((lr = img_load(raw, &src, 0)) == 0 && (fr = img_fit(&src, 480, 272, 1, &out)) == 0 &&
          (pr = img_png(&out, &png, &len)) == 0)
      {
         ok = write_all(g->hero_cache, png, len) == 0;
         free(png);
      }
      LOG("hero resize+png %ux%u -> 480x272 in %ums (load %d fit %d png %d write %d, heap in use before %u KB)", src.w, src.h,
          now_ms() - t0, lr, fr, pr, ok, kb0);
      img_free(&src);
      img_free(&out);
      sceIoRemove(raw);
      if (!ok)
      {
         g->hero_cache[0] = 0;
         snprintf(fail->step, sizeof(fail->step), lr || fr || pr ? "decode" : "write");
         fail->code = lr ? lr : fr ? fr : pr;
         fail->rc = -200;
         if (lr)
            snprintf(fail->err, sizeof(fail->err), "The hero image could not be decoded (out of memory? heap in use %u KB).", kb0);
         else if (fr || pr)
            snprintf(fail->err, sizeof(fail->err), "Not enough memory to resize the hero image (heap in use %u KB).", kb0);
         else
            snprintf(fail->err, sizeof(fail->err), "Could not write the hero image to the cache.");
         LOG("hero: %s", fail->err);
         return -3;
      }
   }
   return 1;
}

/* ---- art into GBAdhoc's own folders ----
 * GBAdhoc 5.0.0 shows <install>/hero/<stem>.565 and boxart/<stem>.565 (then
 * png, jpg, jpeg, bmp), <stem> being the ROM's file name without its
 * extension.  Art is put there when it is fetched, not only when an entry
 * is made, so GBAdhoc shows it with or without entries.  Only into an empty
 * slot: a picture that is there (the owner's, or GBAdhoc's own .565 of it)
 * is never replaced -- a rename onto a file fails on the PSP anyway
 * (0x80010011).  The file is written under another name and renamed. */

static void art_stem(const game *g, char *out, size_t cap)
{
   xw_title_from_rom(g->rel, out, cap);
}

/* files a cut-off write left behind, once a session */
static void sweep_tmp(const char *root)
{
   static const char *const dir[2] = { "hero", "boxart" };
   static int done;
   int i;
   if (done)
      return;
   done = 1;
   for (i = 0; i < 2; i++)
   {
      char d[PATHCAP], p[PATHCAP];
      SceIoDirent e;
      SceUID dh;
      snprintf(d, sizeof(d), "%s/%s", root, dir[i]);
      dh = sceIoDopen(d);
      if (dh < 0)
         continue;
      memset(&e, 0, sizeof(e));
      while (sceIoDread(dh, &e) > 0)
      {
         if (ends_with_i(e.d_name, ".xmbtmp") && snprintf(p, sizeof(p), "%s/%s", d, e.d_name) < (int)sizeof(p))
            sceIoRemove(p);
         memset(&e, 0, sizeof(e));
      }
      sceIoDclose(dh);
   }
}

/* any picture (or a .565) -> the .565 GBAdhoc wants: a hero covers 480x272,
 * box art is fitted inside 128x128 */
static int art_to_565(const char *src, int hero, xw_buf *out)
{
   unsigned char *file;
   size_t n;
   int w, h, st, rc = -1;
   image im = { 0 }, fit = { 0 };
   out->data = NULL;
   out->len = 0;
   if (read_all(src, &file, &n) != 0)
      return -1;
   if (xw_565_info(file, n, &w, &h, &st) == 0 &&
       (hero ? w == XW_565_HERO_W && h == XW_565_HERO_H && st == XW_565_HERO_STRIDE
             : w <= XW_565_BOX && h <= XW_565_BOX && st == XW_565_BOX))
   {
      out->data = file;          /* already it: its own bytes */
      out->len = n;
      return 0;
   }
   rc = img_load_mem(file, n, &im);
   free(file);
   if (rc != 0)
      return -1;
   if (hero)
   {
      w = XW_565_HERO_W;
      h = XW_565_HERO_H;
   }
   else
   {
      float k = (float)XW_565_BOX / (im.w > im.h ? im.w : im.h);
      w = (int)(im.w * k + 0.5f);
      h = (int)(im.h * k + 0.5f);
      if (w < 1) w = 1;
      if (h < 1) h = 1;
      if (w > XW_565_BOX) w = XW_565_BOX;
      if (h > XW_565_BOX) h = XW_565_BOX;
   }
   rc = img_fit(&im, w, h, 1, &fit);
   img_free(&im);
   if (rc == 0)
      rc = xw_565_from_rgba((const unsigned char *)fit.px, w, h, hero ? XW_565_HERO_STRIDE : XW_565_BOX, out);
   img_free(&fit);
   return rc;
}

/* remove what fills a slot (the owner asked to replace it) */
static void slot_clear(const char *root, const char *dir, const char *stem)
{
   static const char *const ext[] = { "565", "png", "jpg", "jpeg", "bmp" };
   char p[PATHCAP];
   unsigned i;
   for (i = 0; i < sizeof(ext) / sizeof(ext[0]); i++)
      if (snprintf(p, sizeof(p), "%s/%s/%s.%s", root, dir, stem, ext[i]) < (int)sizeof(p))
         sceIoRemove(p);
}

/* One picture into <GBAdhoc>/<dir>/<stem>.565.  1 = written (`own` is its
 * path), 0 = the slot has a picture already, -1 = could not. */
static int publish_one(const game *g, int hero, const char *src, int replace, char *own)
{
   const char *root = XMB_KEEP_ROOT(g_st.install), *dir = hero ? "hero" : "boxart";
   char stem[200], d[PATHCAP], tmp[PATHCAP], dst[PATHCAP];
   xw_buf b;
   SceUID fd;
   int rc = -1;
   unsigned t0 = now_ms();
   art_stem(g, stem, sizeof(stem));
   if (!stem[0] || !src || !src[0])
      return -1;
   if (snprintf(dst, sizeof(dst), "%s/%s/%s.565", root, dir, stem) >= (int)sizeof(dst) ||
       snprintf(tmp, sizeof(tmp), "%s/%s/%s.xmbtmp", root, dir, stem) >= (int)sizeof(tmp))
      return -1;
   if (!replace && xw_art_taken(root, dir, stem))
      return 0;
   if (art_to_565(src, hero, &b) != 0)
   {
      LOG("publish %s: %s could not be made into a .565", dir, src);
      return -1;
   }
   snprintf(d, sizeof(d), "%s/%s", root, dir);
   mkdirs(d);
   sweep_tmp(root);
   fd = sceIoOpen(tmp, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
   if (fd >= 0)
   {
      int w = sceIoWrite(fd, b.data, (SceSize)b.len);
      sceIoClose(fd);
      if (w == (int)b.len)
      {
         if (replace)
            slot_clear(root, dir, stem);
         if (xw_art_taken(root, dir, stem))
            rc = 0;                               /* one appeared meanwhile: it stays */
         else if (sceIoRename(tmp, dst) >= 0)
            rc = 1;
      }
      if (rc != 1)
         sceIoRemove(tmp);
   }
   xw_buf_free(&b);
   LOG("publish %s/%s.565 rc %d in %ums (from %s)", dir, stem, rc, now_ms() - t0, base_name(src));
   if (rc == 1 && own)
      snprintf(own, PATHCAP, "%s", dst);
   return rc;
}

/* what a lookup found, into GBAdhoc's folders; says so in the steps unless quiet */
static void publish_fetched(game *g, int quiet)
{
   int i, rb = 0, rh = 0;
   if (!g_st.found || !g_prefs.keep_art)
      return;
   for (i = 0; i < g->ncand; i++)
      if (!g->cand[i].below && g->cand[i].cache[0])
      {
         rb = publish_one(g, 0, g->cand[i].cache, 0, g->own_box);
         break;
      }
   if (g->hero_found && g->hero_cache[0])
      rh = publish_one(g, 1, g->hero_cache, 0, g->own_hero);
   if (quiet)
      return;
   if (rb == 1 || rh == 1)
      step(STEP_OK, "Put in GBAdhoc's %s: it shows there now", rb == 1 && rh == 1 ? "boxart and hero folders" : rb == 1 ? "boxart folder" : "hero folder");
   if (rb < 0 || rh < 0)
      step(STEP_WARN, "Could not put the art in GBAdhoc's folders (is the %s full?)", g_st.label);
}

int jobs_publish(int gi, int hero, const char *src, int replace)
{
   game *g = &g_games[gi];
   if (!g_st.found)
      return -1;
   return publish_one(g, hero, src, replace, hero ? g->own_hero : g->own_box);
}

int jobs_slot_taken(int gi, int hero)
{
   char stem[200];
   art_stem(&g_games[gi], stem, sizeof(stem));
   return g_st.found && stem[0] && xw_art_taken(XMB_KEEP_ROOT(g_st.install), hero ? "hero" : "boxart", stem);
}

/* apply what was found where the game has nothing (data.js applyFetch) */
static void apply_fetch(game *g)
{
   int i;
   if (g->icon.kind == ART_NONE)
      for (i = 0; i < g->ncand; i++)
         if (!g->cand[i].below && g->cand[i].cache[0])
         {
            g->icon.kind = ART_NET;
            snprintf(g->icon.path, PATHCAP, "%s", g->cand[i].cache);
            snprintf(g->icon.label, sizeof(g->icon.label), "%s", g->cand[i].region);
            g->icon.conf = g->cand[i].conf;
            break;
         }
   if (g->bg.kind == ART_NONE && g->hero_found)
   {
      g->bg.kind = ART_NET;
      snprintf(g->bg.path, PATHCAP, "%s", g->hero_cache);
      g->bg.label[0] = 0;
   }
   game_touch(g);
}

/* one game's lookup.  quiet = a batch (best candidate only, no steps) */
static char g_fetch_why[48];      /* the last failed lookup's step + code, for a batch row */
static int g_fetch_net;           /* ... and it was the network (not memory, not a decode) */
static int g_fetch_had;           /* a batch lookup skipped: bit 0 box art, bit 1 hero, GBAdhoc has them */

static int do_fetch(int gi, int quiet, int *nbox, int *hero)
{
   game *g = &g_games[gi];
   int i, good = 0, rate = 0, offline = 0, want, hr = 0;
   char cachedir[PATHCAP], m[160];
   dl_err box_fail, hero_fail;
   memset(&box_fail, 0, sizeof(box_fail));
   memset(&hero_fail, 0, sizeof(hero_fail));
   *nbox = 0;
   *hero = 0;
   g_fetch_net = 0;
   /* a batch does not download again what GBAdhoc already has */
   g_fetch_had = quiet ? (g->own_box[0] ? 1 : 0) | (g->own_hero[0] ? 2 : 0) : 0;
   g->fetching = 1;
   snprintf(cachedir, sizeof(cachedir), "%s/cache", g_st.app_dir);
   mkdirs(cachedir);
   if (g_net_state != NET_ONLINE)
   {
      if (!quiet)
      {
         if (!net_wlan_switch())
            step(STEP_BAD, "The Wi-Fi switch is off. Turn it on, then choose Network settings.");
         else
            step(STEP_BAD, "No connection. Connect to a wireless network and try again.");
      }
      g->fetch = FETCH_OFFLINE;
      g->fetching = 0;
      return RES_OFFLINE;
   }
   if (!g->m.recognised)
   {
      if (!quiet) step(STEP_BAD, "Nothing to look up: this ROM was not matched to a title.");
      g->fetch = FETCH_NOTFOUND;
      g->fetching = 0;
      return RES_NOTFOUND;
   }
   g_box1_down = 0;
   g_gh_down = 0;
   fill_cands(g);
   if (!quiet) step(STEP_PEND, "Looking for box art\xE2\x80\xA6");
   want = quiet ? 1 : 3;
   for (i = 0; i < g->ncand && !g_task.cancel && !(g_fetch_had & 1); i++)
   {
      box_cand *c = &g->cand[i];
      if (c->below && good)
         continue;
      if (good >= want && !c->below)
         continue;
      if (fetch_box(c, &rate, &offline, &box_fail))
      {
         if (!c->below) good++;
      }
      /* a network failure (both hosts, all tries) will not be different
       * for the next candidate: stop here and say why */
      if (rate || offline || box_fail.rc)
         break;
   }
   if (rate)
   {
      if (!quiet) step_end(STEP_BAD, "libretro-thumbnails is rate-limiting us (HTTP 429). Try again later.");
      g->fetch = FETCH_RATE;
      g->fetching = 0;
      return RES_RATE;
   }
   if (offline)
   {
      if (!quiet) step_end(STEP_BAD, "The connection dropped. Connect again and retry.");
      g->fetch = FETCH_OFFLINE;
      g->fetching = 0;
      return RES_OFFLINE;
   }
   if (!quiet)
   {
      int nearest = 0;
      for (i = 0; i < g->ncand; i++)
         nearest |= g->cand[i].below && g->cand[i].cache[0];
      if (good)
         step_end(STEP_OK, "%d box art %s found", good, good == 1 ? "match" : "matches");
      else if (box_fail.rc)
      {
         /* a network failure is not "no art": say which step and code */
         dl_msg("Box art", &box_fail, m, sizeof(m));
         step_end(STEP_BAD, "%s", m);
      }
      else
         step_end(STEP_BAD, nearest ? "No box art above the match line (nearest shown)" : "No box art found for this title");
   }
   if (box_fail.rc)
   {
      dl_msg("Box art", &box_fail, m, sizeof(m));
      LOG("fetch %s: %s", g->stem, m);
   }
   *nbox = good;
   if (g_prefs.heroes && !g_task.cancel && !(g_fetch_had & 2))
   {
      if (!quiet) step(STEP_PEND, "Asking GBAdhoc-heroart\xE2\x80\xA6");
      hr = fetch_hero(g, &hero_fail);
      g->hero_found = hr == 1;
      if (hr == -2 || hr == -3)
      {
         dl_msg("Hero art", &hero_fail, m, sizeof(m));
         LOG("fetch %s: %s", g->stem, m);
      }
      if (!quiet)
      {
         if (hr == 1) step_end(STEP_OK, "Hero art found (480\xC3\x97" "272)");
         else if (hr == 0) step_end(STEP_BAD, "No hero art in the repository for this ROM");
         else if (hr == -1) step_end(STEP_BAD, "GitHub is rate-limiting us (HTTP %d). Box art was kept; hero art will need another try later.",
                                     hero_fail.status);
         else step_end(STEP_BAD, "%s", m);
      }
      *hero = hr == 1;
   }
   apply_fetch(g);
   publish_fetched(g, quiet);
   g->fetching = 0;
   if (hr == -1)
   {
      g->fetch = FETCH_RATE;
      return RES_RATE;
   }
   if (!good && !*hero && (box_fail.rc || hr == -2 || hr == -3))
   {
      /* nothing came because the network (or memory) failed: not "not
       * found", so a later Make or batch looks it up again */
      dl_code(box_fail.rc ? &box_fail : &hero_fail, g_fetch_why, sizeof(g_fetch_why));
      g_fetch_net = box_fail.rc ? 1 : hr == -2;
      g->fetch = FETCH_NONE;
      return g_net_state != NET_ONLINE || net_state() != NET_ONLINE ? RES_OFFLINE : RES_FAIL;
   }
   g->fetch = (good || *hero || g_fetch_had) ? FETCH_OK : FETCH_NOTFOUND;
   return g->fetch == FETCH_OK ? RES_OK : RES_NOTFOUND;
}

/* ---- entries ---- */

#define ENTRY_NEED (420 * 1024)    /* launcher + art, with room to spare */

/* xw_folder_unique's test: anything at <dev>/PSP/GAME/<folder> (a folder, or a file of
 * that name), or a path too long to look at */
static int folder_taken(const char *folder, void *ctx)
{
   char p[PATHCAP];
   SceIoStat st;
   if (snprintf(p, sizeof(p), "%s/PSP/GAME/%s", (const char *)ctx, folder) >= (int)sizeof(p))
      return 1;
   return sceIoGetstat(p, &st) >= 0;
}

static int do_make(int gi, int quiet, char *why, size_t whycap)
{
   game *g = &g_games[gi];
   /* folder: as long as an entry's (an update keeps the folder the walk listed) */
   char folder[sizeof(g_entries[0].folder)], root[16], made[PATHCAP], err[256], icon_tmp[PATHCAP], pic_tmp[PATHCAP];
   image ic = { 0 }, pic = { 0 };
   unsigned char *icon_png = NULL, *pic_png = NULL;
   size_t icon_len = 0, pic_len = 0;
   int rc, title_card;
   xw_entry e;
   unsigned t0;
   why[0] = 0;
   model_refresh_free();
   if (g_st.free_bytes >= 0 && g_st.free_bytes < ENTRY_NEED)
   {
      char fb[32];
      fmt_mb(g_st.free_bytes, fb, sizeof(fb));
      if (!quiet) step(STEP_BAD, "Not enough space on the %s: an entry needs about 400 KB and %s is free.", g_st.label, fb);
      snprintf(why, whycap, "No space");
      return RES_NOSPACE;
   }
   /* GBAdhoc keeps its own folder in 128 bytes (shared/xw_core.h) */
   if (!xw_gbadhoc_path_ok(g_st.install_rel))
   {
      if (!quiet) step(STEP_BAD, "GBAdhoc's folder path is too long for GBAdhoc itself (%u characters, %d at most): move it to a shorter folder.",
                       (unsigned)(strlen(g_st.dev) + 1 + strlen(g_st.install_rel)), XW_GBADHOC_DIR_MAX);
      snprintf(why, whycap, "Path too long");
      return RES_FAIL;
   }
   if (g->entry >= 0)
   {
      /* an update: in place, on the entry's own device and in its own
       * folder (moved into a category by hand, it stays there) */
      snprintf(folder, sizeof(folder), "%s", g_entries[g->entry].folder);
      snprintf(root, sizeof(root), "%s/", g_entries[g->entry].dev);
   }
   else
   {
      /* a new entry: beside GBAdhoc, in its category if it is in one (with
       * Categories Lite's default "Show uncategorized: No", the top of
       * PSP/GAME is not shown).  The name fits <category>/<name> in 30
       * characters, the plugin's folder mode (xw_folder_cap), and is never
       * one that is there: the first free of <name>, <name>_2 ... _99
       * (xw_folder_unique, the Windows app's rule too). */
      char base[48];
      const char *cat = g_st.install_cat;
      /* measured by the category's long name, as the plugin counts it */
      size_t cap = cat[0] ? xw_folder_cap_n(g_st.install_cat_bytes) : 44;   /* the top: as before, never cut */
      xw_folder_from_title(g->title, base, sizeof(base));
      if (xw_folder_unique(cat, base, cap, folder_taken, g_st.dev, folder, sizeof(folder)) != 0)
      {
         if (!quiet) step(STEP_BAD, "Every folder name for \"%s\" is taken (%s and _2 to _%d): give the entry another title.",
                          g->title, base, XW_FOLDER_SUFFIX_MAX);
         snprintf(why, whycap, "Folder names taken");
         return RES_FAIL;
      }
      snprintf(root, sizeof(root), "%s/", g_st.dev);
   }
   if (!quiet) step(STEP_OK, "Making PSP/GAME/%s/", folder);
   /* ICON0 */
   t0 = now_ms();
   title_card = !game_has_icon(g);
   if (art_icon0(g, &ic) != 0 || img_png(&ic, &icon_png, &icon_len) != 0)
   {
      if (!quiet) step(STEP_BAD, "Could not make the icon (out of memory?)");
      img_free(&ic);
      snprintf(why, whycap, "Icon failed");
      return RES_FAIL;
   }
   LOG("ICON0 compose+png %ums, %u B", now_ms() - t0, (unsigned)icon_len);
   img_free(&ic);
   if (!quiet)
   {
      if (title_card)
         step(STEP_WARN, "ICON0.PNG (144\xC3\x97" "80 title card: no art for this game yet)");
      else
         step(STEP_OK, "ICON0.PNG (144\xC3\x97" "80, %s)", g->icon.kind == ART_ENTRY ? "as it is" : fit_name(g->fit));
   }
   /* PIC1 */
   if (g->bg.kind == ART_NONE && g_prefs.wood_pic1)
   {
      /* no hero art: the woodblock night plate, the PNG the app carries, as it is */
      const unsigned char *d;
      pic_len = art_plate_png(&d);
      pic_png = (unsigned char *)malloc(pic_len);
      if (pic_png)
         memcpy(pic_png, d, pic_len);
      if (!quiet)
      {
         if (pic_png) step(STEP_OK, "PIC1.PNG (480\xC3\x97" "272, the woodblock: no hero art for this game)");
         else step(STEP_WARN, "No background: the XMB wave shows through");
      }
   }
   else if (g->bg.kind != ART_NONE)
   {
      t0 = now_ms();
      /* the owner's 480x272 PNG goes in as it is: no decode, no re-encode
       * (GBAdhoc's hero art is re-framed without its hint-bar band: art_pic1) */
      if (g->bg.kind == ART_PIC || g->bg.kind == ART_CUSTOM)
      {
         unsigned char *d;
         size_t n;
         if (read_all(g->bg.path, &d, &n) == 0)
         {
            if (n > 24 && memcmp(d, "\x89PNG", 4) == 0 && d[16] == 0 && d[17] == 0 && d[18] == 0x01 && d[19] == 0xE0 &&
                d[20] == 0 && d[21] == 0 && d[22] == 0x01 && d[23] == 0x10)
            {
               pic_png = d;
               pic_len = n;
               LOG("PIC1 as is, %u B", (unsigned)n);
            }
            else
               free(d);
         }
      }
      if (!pic_png && art_pic1(g, &pic) == 0 && img_png(&pic, &pic_png, &pic_len) == 0)
         LOG("PIC1 compose+png %ums, %u B", now_ms() - t0, (unsigned)pic_len);
      img_free(&pic);
      if (!quiet)
      {
         if (pic_png) step(STEP_OK, "PIC1.PNG (480\xC3\x97" "272)");
         else step(STEP_WARN, "The background could not be read: the XMB wave shows through");
      }
   }
   else if (!quiet)
      step(STEP_WARN, "No background chosen: the XMB wave shows through");
   /* The entry itself: xw_core's writer, the Windows maker's, as is.  The
    * two PNGs above are already 144x80 and 480x272, which xw_image_png
    * keeps byte for byte (no decode, no double-precision resample). */
   snprintf(icon_tmp, sizeof(icon_tmp), "%s/cache/icon0.tmp.png", g_st.app_dir);
   snprintf(pic_tmp, sizeof(pic_tmp), "%s/cache/pic1.tmp.png", g_st.app_dir);
   {
      char cd[PATHCAP];
      snprintf(cd, sizeof(cd), "%s/cache", g_st.app_dir);
      mkdirs(cd);
   }
   memset(&e, 0, sizeof(e));
   e.template_pbp = xw_launcher_pbp;
   e.template_len = xw_launcher_pbp_len;
   e.title = g->title;
   e.rom = g->rel;
   e.gbadhoc = g_st.install_rel;
   e.root = root;
   e.folder = folder;
   t0 = now_ms();
   rc = write_all(icon_tmp, icon_png, icon_len);
   if (rc == 0 && pic_png)
      rc = write_all(pic_tmp, pic_png, pic_len);
   if (rc == 0)
   {
      e.icon_image = icon_tmp;
      e.bg_image = pic_png ? pic_tmp : NULL;
      rc = xw_make_entry(&e, made, sizeof(made), err, sizeof(err));
   }
   else
      snprintf(err, sizeof(err), "Could not write to the %s.", g_st.label);
   sceIoRemove(icon_tmp);
   sceIoRemove(pic_tmp);
   free(icon_png);
   free(pic_png);
   LOG("entry written rc %d %ums %s", rc, now_ms() - t0, rc ? err : made);
   if (rc != 0)
   {
      model_refresh_free();
      if (!quiet) step(STEP_BAD, "%s", err);
      snprintf(why, whycap, g_st.free_bytes >= 0 && g_st.free_bytes < ENTRY_NEED ? "No space" : "Write failed");
      return g_st.free_bytes >= 0 && g_st.free_bytes < ENTRY_NEED ? RES_NOSPACE : RES_FAIL;
   }
   {
      char ep[PATHCAP];
      long sz;
      snprintf(ep, sizeof(ep), "%s/EBOOT.PBP", made);
      sz = file_size(ep);
      if (!quiet) step(STEP_OK, "Writing EBOOT.PBP (%ld KB: launcher, PARAM.SFO and art)", sz > 0 ? (sz + 512) / 1024 : 0);
   }
   if (!quiet) step(STEP_OK, "Writing launch.ini \xE2\x86\x92 rom = %s", g->rel);
   /* art from the internet goes into GBAdhoc's own folders when it is
    * fetched (publish_fetched); here for art fetched by an earlier build,
    * which kept it in the cache until an entry was made */
   if (g_st.found && g_prefs.keep_art)
   {
      int kb = g->icon.kind == ART_NET ? publish_one(g, 0, g->icon.path, 0, g->own_box) : 0;
      int kh = g->bg.kind == ART_NET ? publish_one(g, 1, g->bg.path, 0, g->own_hero) : 0;
      if ((kb == 1 || kh == 1) && !quiet)
         step(STEP_OK, "Put the art in GBAdhoc's %s", kb == 1 && kh == 1 ? "boxart and hero folders" : kb == 1 ? "boxart folder" : "hero folder");
   }
   model_scan_entries();
   model_refresh_free();
   if (!quiet) step(STEP_OK, "Done: \"%s\" is in the XMB's Game column.", g->title);
   return RES_OK;
}

static int do_remove(int gi)
{
   game *g = &g_games[gi];
   entry_t *en;
   char ini[PATHCAP];
   if (g->entry < 0)
      return RES_FAIL;
   en = &g_entries[g->entry];
   snprintf(ini, sizeof(ini), "%s/launch.ini", en->dir);
   if (!file_exists(ini))
   {
      step(STEP_BAD, "PSP/GAME/%s is not an entry (no launch.ini); left alone.", en->folder);
      return RES_FAIL;
   }
   if (remove_tree(en->dir) != 0)
   {
      step(STEP_BAD, "Could not remove PSP/GAME/%s", en->folder);
      return RES_FAIL;
   }
   model_scan_entries();
   model_refresh_free();
   /* its art was the entry's own: back to what the card has */
   if (g->icon.kind == ART_ENTRY || g->bg.kind == ART_ENTRY)
      model_default_art(g);
   game_touch(g);
   return RES_OK;
}

/* ---- the worker ---- */

static void scan_prog(const char *msg, const char *sub, float frac)
{
   lock_take(&g_lock);
   snprintf(g_task.msg, sizeof(g_task.msg), "%s", msg);
   snprintf(g_task.sub, sizeof(g_task.sub), "%s", sub ? sub : "");
   g_task.frac = frac;
   lock_give(&g_lock);
}

static void run_task(void)
{
   int kind = g_task.kind, i;
   unsigned t0 = now_ms();
   switch (kind)
   {
   case TASK_SCAN:
   {
      scan_prog("Looking for GBAdhoc\xE2\x80\xA6", "", 0.02f);
      names_init();
      model_find_install();
      if (g_st.found)
         scan_prog("GBAdhoc found", g_st.install, 0.15f);
      sceKernelDelayThread(300 * 1000);
      for (i = 0; i < g_ngames; i++)
         retire(g_games[i].icon_img.px);
      model_scan(scan_prog);
      g_task.result = RES_OK;
      LOG("scan: %d ROMs, %d entries, %ums", g_ngames, g_nentries, now_ms() - t0);
      break;
   }
   case TASK_FETCH:
   {
      int nb, he;
      g_games[g_task.game].ncand = 0;
      g_task.result = do_fetch(g_task.game, 0, &nb, &he);
      g_task.nbox_found = nb;
      g_task.hero_found = he;
      break;
   }
   case TASK_MAKE:
   {
      char why[64];
      game *g = &g_games[g_task.game];
      /* look up art first for a game with none (data.js makeFlow) */
      if ((!game_has_icon(g) || g->bg.kind == ART_NONE) && g->fetch == FETCH_NONE && g->m.recognised &&
          g_net_state == NET_ONLINE)
      {
         int nb, he, r;
         step(STEP_PEND, "Looking up art first\xE2\x80\xA6");
         r = do_fetch(g_task.game, 1, &nb, &he);
         if (r == RES_OK)
            step_end(STEP_OK, "Art found: %s, %s", nb ? "box art" : "no box art", he ? "hero art" : "no hero art");
         else if (r == RES_NOTFOUND)
            step_end(STEP_WARN, "No art found: a title card is used");
         else
            step_end(STEP_WARN, "Art lookup failed (%s): a title card is used", r == RES_RATE ? "rate-limited" :
                     r == RES_FAIL ? g_fetch_why : "offline");
      }
      g_task.result = do_make(g_task.game, 0, why, sizeof(why));
      break;
   }
   case TASK_REMOVE:
      g_task.result = do_remove(g_task.game);
      break;
   case TASK_BATCH_MAKE:
   case TASK_BATCH_ART:
   {
      /* Two games in a row whose lookups ended in a network failure: the
       * rest would fail the same way, after minutes of retries each (DNS
       * down behind a connected Wi-Fi).  The batch stops and says why. */
      int net_fails = 0;
      for (i = 0; i < g_task.nitems; i++)
      {
         batch_item *it = &g_task.items[i];
         game *g = &g_games[it->game];
         int nb = 0, he = 0, r;
         const char *note = "";
         g_task.cur = i;
         if (g_task.cancel)
         {
            it->st = BI_SKIP;
            snprintf(it->msg, sizeof(it->msg), "Skipped");
            continue;
         }
         if (kind == TASK_BATCH_ART ||
             ((!game_has_icon(g) || g->bg.kind == ART_NONE) && g->fetch == FETCH_NONE && g->m.recognised && g_net_state == NET_ONLINE))
         {
            it->st = BI_PEND;
            snprintf(it->msg, sizeof(it->msg), "Getting art\xE2\x80\xA6");
            r = do_fetch(it->game, 1, &nb, &he);
            net_fails = r == RES_FAIL && g_fetch_net ? net_fails + 1 : 0;
            if (net_fails >= 2)
            {
               it->st = BI_BAD;
               snprintf(it->msg, sizeof(it->msg), "Failed: %s", g_fetch_why);
               g_task.cancel = 1;
               g_task.result = RES_FAIL;
               lock_take(&g_lock);
               snprintf(g_task.msg, sizeof(g_task.msg), "Stopped: the network keeps failing (%s). Check the connection and run it again; what was found is kept.",
                        g_fetch_why);
               lock_give(&g_lock);
               LOG("batch stopped: 2 lookups in a row failed on the network (%s)", g_fetch_why);
               continue;
            }
            if (kind == TASK_BATCH_ART)
            {
               it->st = r == RES_OK ? BI_OK : r == RES_NOTFOUND ? BI_WARN : BI_BAD;
               if (r == RES_OK && g_fetch_had == 3)
                  snprintf(it->msg, sizeof(it->msg), "GBAdhoc has both");
               else if (r == RES_OK)
                  snprintf(it->msg, sizeof(it->msg), "%s \xC2\xB7 %s", g_fetch_had & 1 ? "has box art" : nb ? "box art" : "no box art",
                           g_fetch_had & 2 ? "has hero" : he ? "hero" : "no hero");
               else
                  if (r == RES_FAIL)
                  snprintf(it->msg, sizeof(it->msg), "Failed: %s", g_fetch_why);
               else
                  snprintf(it->msg, sizeof(it->msg), "%s", r == RES_OFFLINE ? "Offline" : r == RES_RATE ? "Rate-limited" :
                           g->m.recognised ? "Nothing found" : "Not recognised");
               if (r == RES_RATE || r == RES_OFFLINE)
                  g_task.cancel = 1;
               continue;
            }
            note = r == RES_OFFLINE ? "offline" : r == RES_RATE ? "rate-limited" : r == RES_NOTFOUND ? "no art found" :
                   r == RES_FAIL ? "download failed" : "";
         }
         it->st = BI_PEND;
         snprintf(it->msg, sizeof(it->msg), "Writing\xE2\x80\xA6");
         {
            char why[64];
            int had_icon = game_has_icon(g);
            r = do_make(it->game, 1, why, sizeof(why));
            if (r == RES_OK)
            {
               it->st = had_icon ? BI_OK : BI_WARN;
               if (had_icon)
                  snprintf(it->msg, sizeof(it->msg), "Made");
               else
                  snprintf(it->msg, sizeof(it->msg), "Made with a title card (%s)", note[0] ? note : "no art");
               g->marked = 0;
            }
            else
            {
               it->st = BI_BAD;
               snprintf(it->msg, sizeof(it->msg), "%s", why);
               if (r == RES_NOSPACE)
               {
                  g_task.result = RES_NOSPACE;
                  g_task.cancel = 1;
               }
            }
         }
      }
      g_task.cur = g_task.nitems;
      if (g_task.result != RES_NOSPACE && g_task.result != RES_FAIL)
         g_task.result = RES_OK;
      break;
   }
   default:
      break;
   }
   LOG("task %d done result %d in %ums", kind, g_task.result, now_ms() - t0);
   g_task.done = 1;
}

static int worker(SceSize a, void *b)
{
   (void)a; (void)b;
   for (;;)
   {
      req_t r;
      int have = 0;
      if (g_task.kind != TASK_NONE && !g_task.done)
      {
         run_task();
         continue;
      }
      lock_take(&g_lock);
      if (g_nreq)
      {
         r = g_req[g_nreq - 1];       /* newest first: what the screen shows now */
         g_nreq--;
         have = 1;
      }
      lock_give(&g_lock);
      if (have)
      {
         run_request(&r);
         continue;
      }
      sceKernelWaitSema(g_sema, 1, NULL);
   }
   return 0;
}

void jobs_start(void)
{
   int t;
   lock_init(&g_lock);
   g_sema = sceKernelCreateSema("xmbwork", 0, 0, 1000, NULL);
   memset(g_pics, 0, sizeof(g_pics));
   {
      int i;
      for (i = 0; i < NPIC; i++)
         g_pics[i].game = -1;
   }
   t = sceKernelCreateThread("xmbworker", worker, 0x30, 256 * 1024, PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU, NULL);
   sceKernelStartThread(t, 0, NULL);
   net_trace = net_trace_log;      /* DNS / connect / TLS / retry steps into log/xmbapp.log */
   t = sceKernelCreateThread("xmbnet", net_thread, 0x34, 64 * 1024, PSP_THREAD_ATTR_USER, NULL);
   sceKernelStartThread(t, 0, NULL);
}

int jobs_busy(void)
{
   return g_task.kind != TASK_NONE && !g_task.done;
}

static void begin(int kind, int game)
{
   lock_take(&g_lock);
   memset(&g_task, 0, sizeof(g_task));
   g_task.game = game;
   g_task.kind = kind;
   lock_give(&g_lock);
   sceKernelSignalSema(g_sema, 1);
}

void jobs_scan(void) { begin(TASK_SCAN, -1); }
void jobs_fetch(int game) { begin(TASK_FETCH, game); }
void jobs_remove(int game) { begin(TASK_REMOVE, game); }

void jobs_make(int game, int replace)
{
   lock_take(&g_lock);
   memset(&g_task, 0, sizeof(g_task));
   g_task.game = game;
   g_task.replace = replace;
   g_task.kind = TASK_MAKE;
   lock_give(&g_lock);
   sceKernelSignalSema(g_sema, 1);
}

void jobs_batch(const int *games, int n, int make)
{
   int i;
   lock_take(&g_lock);
   memset(&g_task, 0, sizeof(g_task));
   for (i = 0; i < n && i < MAX_GAMES; i++)
   {
      g_task.items[i].game = games[i];
      g_task.items[i].st = BI_WAIT;
      snprintf(g_task.items[i].msg, sizeof(g_task.items[i].msg), "Waiting");
   }
   g_task.nitems = i;
   g_task.kind = make ? TASK_BATCH_MAKE : TASK_BATCH_ART;
   lock_give(&g_lock);
   sceKernelSignalSema(g_sema, 1);
}

void jobs_ack(void)
{
   if (!jobs_busy())
      g_task.kind = TASK_NONE;
}

void jobs_net_trying(char *out, int cap)
{
   snprintf(out, (size_t)cap, "%s", g_net_trying);
}
