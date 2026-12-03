/* main.c -- GBAdhoc XMB: a standalone PSP app that gives each GBA/GB/GBC
 * game its own entry in the XMB's Game column (docs/XMB-LAUNCH.md).
 *
 * One loop at 60 fps: read the pad, draw the screen (ui.c), swap.  All
 * Memory Stick, decoding, network and entry writing runs on the worker
 * (jobs.c).
 *
 * HARNESS.  <app dir>/xmbapp-harness.ini drives the app without hands, for
 * PPSSPP runs (tools/run_ppsspp.sh):
 *   script = home shot:home right w400 shot:right demo:game:Kirby shot:g quit
 * tokens: up down left right x o t s l r st (a press), hold:KEY:MS (a
 * direction or shoulder button held for MS ms: the pad's own repeat runs),
 * wN (wait N ms), home (wait for the library), idle (wait for the worker),
 * shot:NAME (log/NAME.bmp of the next frame), demo:WHAT[:GAME] (open a
 * state, like the design's ?demo=), quit.  Absent file = a normal run.
 *
 * DEMO (make XMB_DEMO=1 only; a release build has none of it).  For the
 * README's recordings: <app dir>/xmbapp-demo.txt is the same script, one
 * or more tokens per line, '#' to the end of a line a comment, plus
 *   rec:NAME  append every frame to log/NAME.rgb (480x272 RGBX, raw)
 *   stop      close it        pace:N  the wait after a press (default 450 ms)
 * and the clock is virtual: each frame is exactly 1/60 s (util.c), so the
 * footage is smooth however long a frame takes to write. */
#include <pspkernel.h>
#include <pspctrl.h>
#include <pspdisplay.h>
#include <psputility.h>
#include <pspgu.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>

#include "gfx.h"
#include "jobs.h"
#include "model.h"
#include "art.h"
#include "theme.h"
#include "net.h"
#include "ui.h"
#include "util.h"
#include "labtest.h"
#include "newconn.h"

PSP_MODULE_INFO("GBAdhocXMB", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);
/* The heap is "all but THRESHOLD": the net modules (sceUtilityLoadNetModule),
 * sceNetInit's pool, the network dialog and every thread stack are allocated
 * from what the heap leaves.  NOTE: pspdev's libcglue reads only the SIGN of
 * a negative PSP_HEAP_SIZE_KB -- the amount kept back is
 * PSP_HEAP_THRESHOLD_SIZE_KB, default 512 KB (_sbrk: MaxFreeMemSize -
 * threshold).  beta.2 said -3072 and so kept 512 KB: 764 KB free at main(),
 * and on the Go the INET module load failed with 0x800208D9 (no memory). */
PSP_HEAP_SIZE_KB(-1);
PSP_HEAP_THRESHOLD_SIZE_KB(4096);

void ui_init(void);
void ui_draw(void);
void ui_key(int k);
int ui_on_home(void);
void ui_demo(const char *what, const char *arg);

static volatile int g_quit;

static int exit_cb(int a, int b, void *c)
{
   (void)a; (void)b; (void)c;
   g_quit = 1;
   return 0;
}

static int cb_thread(SceSize a, void *b)
{
   int cb;
   (void)a; (void)b;
   cb = sceKernelCreateCallback("xmbexit", exit_cb, NULL);
   sceKernelRegisterExitCallback(cb);
   sceKernelSleepThreadCB();
   return 0;
}

void ui_request_exit(void)
{
   g_quit = 1;
}

/* ---- connecting ----
 *
 * Settings > Network (offline) first asks the network thread to try every
 * saved XMB connection directly (jobs.c: the sequence GBAdhoc uses on the
 * same Go).  Only when none connects does the firmware's network dialog
 * open, as a way to pick or fix one -- and only once that attempt has
 * ended, with apctl initialised and disconnected, because the dialog drives
 * apctl itself.  Every failure is shown with its step and firmware code. */

static pspUtilityNetconfData g_nc;
static struct pspUtilityNetconfAdhoc g_nc_adhoc;
static int g_nc_running;
static int g_net_wait;        /* 1 = waiting for the network thread's attempt (2 = then no dialog) */
static double g_net_wait_t;
void ui_toast_ext(const char *msg, int tone);

static void net_toast_failed(const char *what)
{
   char e[200], m[260];
   jobs_net_error(e, sizeof(e));
   snprintf(m, sizeof(m), "%s%s%s", what, e[0] ? ": " : "", e);
   LOG("%s", m);
   ui_toast_ext(m, 2);
}

void ui_netconf_open(void)
{
   int rc;
   unsigned code;
   char m[200];
   if (g_nc_running)
      return;
   if (!net_ready())
   {
      /* net_init runs on the network thread; it failed there */
      const char *step = net_last_error(&code);
      snprintf(m, sizeof(m), "Network could not start: %s (0x%08X)", step[0] ? step : "not initialised", code);
      LOG("%s", m);
      ui_toast_ext(m, 2);
      return;
   }
   net_disconnect();               /* the dialog connects itself; apctl must be idle */
   memset(&g_nc, 0, sizeof(g_nc));
   memset(&g_nc_adhoc, 0, sizeof(g_nc_adhoc));
   g_nc.base.size = sizeof(g_nc);  /* 0x44 */
   sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_LANGUAGE, &g_nc.base.language);
   g_nc.base.buttonSwap = PSP_UTILITY_ACCEPT_CROSS;
   g_nc.base.graphicsThread = 17;
   g_nc.base.accessThread = 19;
   g_nc.base.fontThread = 18;
   g_nc.base.soundThread = 16;
   g_nc.action = PSP_NETCONF_ACTION_CONNECTAP;
   g_nc.adhocparam = &g_nc_adhoc;
   rc = sceUtilityNetconfInitStart(&g_nc);
   if (rc == 0)
   {
      g_nc_running = 1;
      LOG("netconf open");
   }
   else
   {
      snprintf(m, sizeof(m), "The network dialog could not open (0x%08X). Free heap %u KB.", (unsigned)rc,
               (unsigned)(sceKernelMaxFreeMemSize() / 1024));
      LOG("%s", m);
      ui_toast_ext(m, 2);
   }
}

/* Settings > Network, the "Network settings" button: the Wi-Fi panel
 * (newconn.c), which makes a new connection or picks a saved one */
void ui_network_connect(void)
{
   if (g_nc_running || g_net_wait)
      return;
   nc_open();
}

/* the panel chose saved connection `slot` (0 = any): connect, and if that
 * fails, the firmware's network dialog */
void ui_network_try(int slot)
{
   if (g_nc_running || g_net_wait)
      return;
   if (jobs_online() == 1)
   {
      char s[64], m[100];
      jobs_net_info(s, sizeof(s));
      snprintf(m, sizeof(m), "Connected to \"%s\"", s);
      ui_toast_ext(m, 0);
      return;
   }
   if (slot > 0)
      jobs_net_prefer(slot);
   jobs_net_retry();
   if (jobs_online() == 1)
   {
      char s[64], m[100];
      jobs_net_info(s, sizeof(s));
      snprintf(m, sizeof(m), "Connected to \"%s\"", s);
      ui_toast_ext(m, 0);
      return;
   }
   g_net_wait = 1;
   g_net_wait_t = now_s();
   ui_toast_ext("Connecting with the XMB's saved Wi-Fi connections\xE2\x80\xA6", 0);
}

static void net_wait_step(void)
{
   if (!g_net_wait || now_s() - g_net_wait_t < 0.3 || jobs_net_busy())
      return;
   if (jobs_online() == 1)
   {
      char s[64], m[100];
      jobs_net_info(s, sizeof(s));
      snprintf(m, sizeof(m), "Connected to \"%s\"", s);
      ui_toast_ext(m, 0);
   }
   else if (g_net_wait == 2)
      net_toast_failed("Still offline");
   else
   {
      char e[200];
      jobs_net_error(e, sizeof(e));
      LOG("direct connect failed: %s; opening the network dialog", e);
      ui_netconf_open();
      if (!g_nc_running)
         net_toast_failed("Could not connect");
   }
   g_net_wait = 0;
}

static void netconf_update(void)
{
   switch (sceUtilityNetconfGetStatus())
   {
   case PSP_UTILITY_DIALOG_VISIBLE:
      sceUtilityNetconfUpdate(1);
      break;
   case PSP_UTILITY_DIALOG_QUIT:
      sceUtilityNetconfShutdownStart();
      break;
   case PSP_UTILITY_DIALOG_NONE:
   case PSP_UTILITY_DIALOG_FINISHED:
      g_nc_running = 0;
      LOG("netconf closed, result 0x%08X, apctl error event 0x%08X%s%s, state %d", (unsigned)g_nc.base.result,
          net_apctl_error(), net_apctl_err_name(net_apctl_error())[0] ? " = " : "",
          net_apctl_err_name(net_apctl_error()), net_state());
      /* the dialog may have connected: let the thread pick it up (or try again) */
      jobs_net_retry();
      if (jobs_online() != 1)
      {
         g_net_wait = 2;
         g_net_wait_t = now_s();
      }
      break;
   default:
      break;
   }
}

/* ---- harness ---- */

#if defined(XMB_DEMO) || defined(XMB_LABTEST)
static char g_script[16384];
#else
static char g_script[2048];
#endif
#ifdef XMB_DEMO
static double g_pace = 0.45;
static SceUID g_rec_fd = -1;
static uint32_t g_rec_buf[480 * 272];
static unsigned g_rec_frames;
#endif
static char *g_tok;
static double g_wait_until;
/* hold:KEY:MS -- the harness holds a direction or a shoulder button: read_pad sees it down,
 * so the repeat that a player's held button gets is the one that runs */
static unsigned g_hold_bits;
static double g_hold_until;
static char g_shot[64];
static double g_tok_t0;

static void bmp_write(const char *path)
{
   int stride, x, y;
   const uint32_t *px = gfx_front_pixels(&stride);
   static unsigned char row[480 * 3];
   unsigned char hdr[54];
   unsigned size = 54 + 480 * 3 * 272;
   SceUID fd = sceIoOpen(path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
   if (fd < 0)
      return;
   memset(hdr, 0, sizeof(hdr));
   hdr[0] = 'B'; hdr[1] = 'M';
   hdr[2] = (unsigned char)size; hdr[3] = (unsigned char)(size >> 8); hdr[4] = (unsigned char)(size >> 16);
   hdr[10] = 54; hdr[14] = 40;
   hdr[18] = 480 & 0xFF; hdr[19] = 480 >> 8;
   hdr[22] = 272 & 0xFF; hdr[23] = 272 >> 8;
   hdr[26] = 1; hdr[28] = 24;
   sceIoWrite(fd, hdr, 54);
   for (y = 271; y >= 0; y--)
   {
      for (x = 0; x < 480; x++)
      {
         uint32_t p = px[y * stride + x];
         row[x * 3 + 0] = (unsigned char)(p >> 16);
         row[x * 3 + 1] = (unsigned char)(p >> 8);
         row[x * 3 + 2] = (unsigned char)p;
      }
      sceIoWrite(fd, row, sizeof(row));
   }
   sceIoClose(fd);
}

static int key_of(const char *t)
{
   static const struct { const char *n; int k; } M[] = {
      { "up", K_UP }, { "down", K_DOWN }, { "left", K_LEFT }, { "right", K_RIGHT }, { "x", K_CROSS }, { "o", K_CIRCLE },
      { "t", K_TRI }, { "s", K_SQ }, { "l", K_L }, { "r", K_R }, { "st", K_START }, { "sel", K_SELECT },
   };
   unsigned i;
   for (i = 0; i < sizeof(M) / sizeof(M[0]); i++)
      if (strcmp(t, M[i].n) == 0) return M[i].k;
   return 0;
}

static void harness_step(void)
{
   char tok[160];
   size_t n;
   if (!g_tok || now_s() < g_wait_until || g_shot[0])
      return;
   while (*g_tok == ' ') g_tok++;
   if (!*g_tok)
   {
      g_tok = NULL;
      return;
   }
   n = strcspn(g_tok, " ");
   if (n >= sizeof(tok)) n = sizeof(tok) - 1;
   memcpy(tok, g_tok, n);
   tok[n] = 0;
   if (strcmp(tok, "home") == 0)
   {
      if (!ui_on_home() && now_s() - g_tok_t0 < 90) return;
      g_wait_until = now_s() + 0.4;
   }
   else if (strcmp(tok, "online") == 0)
   {
      if (jobs_online() != 1 && now_s() - g_tok_t0 < 60) return;
      g_wait_until = now_s() + 0.3;
   }
   else if (strcmp(tok, "idle") == 0)
   {
      if (jobs_busy() && now_s() - g_tok_t0 < 120) return;
      g_wait_until = now_s() + 0.3;
   }
   else if (tok[0] == 'w' && tok[1] >= '0' && tok[1] <= '9')
      g_wait_until = now_s() + atoi(tok + 1) / 1000.0;
   else if (strncmp(tok, "shot:", 5) == 0)
      snprintf(g_shot, sizeof(g_shot), "%s", tok + 5);
   else if (strncmp(tok, "hold:", 5) == 0)
   {
      static const struct { const char *n; unsigned b; } H[] = {
         { "up", PSP_CTRL_UP }, { "down", PSP_CTRL_DOWN }, { "left", PSP_CTRL_LEFT }, { "right", PSP_CTRL_RIGHT },
         { "l", PSP_CTRL_LTRIGGER }, { "r", PSP_CTRL_RTRIGGER },
      };
      char *ms = strchr(tok + 5, ':');
      unsigned i;
      if (ms) *ms++ = 0;
      for (i = 0; i < sizeof(H) / sizeof(H[0]); i++)
         if (strcmp(tok + 5, H[i].n) == 0)
         {
            g_hold_bits = H[i].b;
            g_hold_until = now_s() + (ms ? atoi(ms) : 1000) / 1000.0;
            g_wait_until = g_hold_until + 0.1;
            LOG("hold %s %s ms", tok + 5, ms ? ms : "1000");
         }
   }
   else if (strncmp(tok, "osk:", 4) == 0)
      nc_osk_inject(tok + 4);        /* the next keyboard answers this */
   else if (strncmp(tok, "nc:", 3) == 0)
      nc_test(tok + 3);
   else if (strncmp(tok, "demo:", 5) == 0)
   {
      char *a = strchr(tok + 5, ':');
      if (a) *a++ = 0;
      ui_demo(tok + 5, a);
      g_wait_until = now_s() + 0.9;
   }
#ifdef XMB_DEMO
   else if (strncmp(tok, "rec:", 4) == 0)
   {
      char p[PATHCAP];
      if (g_rec_fd >= 0) sceIoClose(g_rec_fd);
      snprintf(p, sizeof(p), "%s/log/%s.rgb", g_st.app_dir, tok + 4);
      g_rec_fd = sceIoOpen(p, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
      g_rec_frames = 0;
      LOG("demo rec %s fd %d", tok + 4, (int)g_rec_fd);
   }
   else if (strcmp(tok, "stop") == 0)
   {
      if (g_rec_fd >= 0) sceIoClose(g_rec_fd);
      LOG("demo stop, %u frames", g_rec_frames);
      g_rec_fd = -1;
   }
   else if (strncmp(tok, "pace:", 5) == 0)
      g_pace = atoi(tok + 5) / 1000.0;
#endif
#ifdef XMB_LABTEST
   else if (lab_active() && lab_token(tok, now_s() - g_tok_t0))
   {
      /* lab_token said "mine": 2 = still working, same token next frame */
      if (lab_token_busy())
         return;
      g_wait_until = now_s() + 0.1;
   }
#endif
   else if (strcmp(tok, "quit") == 0)
      g_quit = 1;
   else
   {
      int k = key_of(tok);
      if (k) { LOG("key %s", tok); ui_key(k); }
#ifdef XMB_DEMO
      g_wait_until = now_s() + g_pace;
#else
      g_wait_until = now_s() + 0.45;
#endif
   }
#ifdef XMB_LABTEST
   lab_step(tok);
#endif
   g_tok += n;
   g_tok_t0 = now_s();
}

/* ---- input ---- */

static void read_pad(void)
{
   static unsigned prev;
   static double held_t[32];
   static double next_t[32];
   static double gap[32];         /* the wait before the next repeat: it shortens while held */
   SceCtrlData pad;
   unsigned cur, i;
   static const struct { unsigned bit; int key; int rep; } MAP[] = {
      { PSP_CTRL_UP, K_UP, 1 }, { PSP_CTRL_DOWN, K_DOWN, 1 }, { PSP_CTRL_LEFT, K_LEFT, 1 }, { PSP_CTRL_RIGHT, K_RIGHT, 1 },
      { PSP_CTRL_CROSS, K_CROSS, 0 }, { PSP_CTRL_CIRCLE, K_CIRCLE, 0 }, { PSP_CTRL_TRIANGLE, K_TRI, 0 },
      { PSP_CTRL_SQUARE, K_SQ, 0 }, { PSP_CTRL_LTRIGGER, K_L, 1 }, { PSP_CTRL_RTRIGGER, K_R, 1 },
      { PSP_CTRL_START, K_START, 0 }, { PSP_CTRL_SELECT, K_SELECT, 0 },
   };
   if (sceCtrlPeekBufferPositive(&pad, 1) <= 0)
      return;
   cur = pad.Buttons;
   /* the stick works as the D-pad */
   if (pad.Lx < 40) cur |= PSP_CTRL_LEFT;
   if (pad.Lx > 215) cur |= PSP_CTRL_RIGHT;
   if (pad.Ly < 40) cur |= PSP_CTRL_UP;
   if (pad.Ly > 215) cur |= PSP_CTRL_DOWN;
   if (now_s() < g_hold_until) cur |= g_hold_bits;     /* the harness's hold: token */
   for (i = 0; i < sizeof(MAP) / sizeof(MAP[0]); i++)
   {
      unsigned b = MAP[i].bit;
      if ((cur & b) && !(prev & b))
      {
         ui_key(MAP[i].key);
         held_t[i] = now_s();
         next_t[i] = held_t[i] + 0.30;
         gap[i] = 0.13;
      }
      else if ((cur & b) && MAP[i].rep && now_s() >= next_t[i])
      {
         /* a held button repeats faster the longer it is held: 130 ms between steps at
          * first, 15 % less each step, down to 45 ms (22 a second) after about a second */
         ui_key(MAP[i].key);
         next_t[i] = now_s() + gap[i];
         gap[i] *= 0.85;
         if (gap[i] < 0.045) gap[i] = 0.045;
      }
   }
   prev = cur;
}

int main(int argc, char **argv)
{
   char ini[PATHCAP];
   unsigned char *buf;
   size_t n;
   int t;
   double fps_t = 0;
   int frames = 0;
   /* a frame's own work: from the top of the loop to the GE having drawn it (the rest of
    * the 16.7 ms is the wait for the vertical blank) */
   uint64_t work_sum = 0, work_max = 0, cpu_sum = 0;
#ifdef XMB_LAB_PERF
   /* The profiling kit (make XMB_LABTEST=1 XMB_LAB_PERF=1; never a release, never the Lab's
    * regular kit).  Once the library is up it goes through these steps over and over and
    * logs the frame work of each: a theme, what is left out of the drawing, and a button
    * pressed at the step's start.  Left out: 1 the text, 2 all blending, 4 everything but
    * the clear, 8 vertices written straight to memory (the old way), 16 the GE not started
    * before the list is whole (what is left after the list is then the GE's own time),
    * 512 the pictures, 1024 the 9-slices.  A step with a press lasts 0.8 s and counts every
    * frame (the transition is the point); one without lasts 1.5 s and skips its first
    * 0.3 s, where a theme change makes its shadows. */
   static const struct { int theme, skip, key; } perf[] = {
      { TH_WOODBLOCK, 0, 0 }, { TH_NIGHT, 0, 0 }, { TH_WOODBLOCK, 0, 0 },
      { TH_WOODBLOCK, 0, K_RIGHT }, { TH_WOODBLOCK, 0, K_RIGHT }, { TH_WOODBLOCK, 0, K_LEFT },
      { TH_WOODBLOCK, 0, K_CROSS }, { TH_WOODBLOCK, 0, K_CIRCLE }, { TH_WOODBLOCK, 0, K_START }, { TH_WOODBLOCK, 0, K_DOWN },
      { TH_WOODBLOCK, 0, K_CIRCLE }, { TH_WOODBLOCK, 0, K_TRI }, { TH_WOODBLOCK, 0, K_CIRCLE },
      { TH_NIGHT, 0, 0 }, { TH_NIGHT, 0, K_CROSS }, { TH_NIGHT, 0, K_CIRCLE }, { TH_NIGHT, 0, K_TRI }, { TH_NIGHT, 0, K_CIRCLE },
      { TH_WOODBLOCK, 0, 0 }, { TH_WOODBLOCK, 8, 0 }, { TH_WOODBLOCK, 16, 0 },
      { TH_WOODBLOCK, 16 | 1, 0 }, { TH_WOODBLOCK, 16 | 512, 0 }, { TH_WOODBLOCK, 16 | 1024, 0 }, { TH_WOODBLOCK, 4, 0 },
   };
   int perf_i = -1, perf_n = 0, perf_slow = 0, perf_d0 = 0;
   unsigned perf_sec[6] = { 0 };       /* before ui_draw, the ground, the view, the top bar, the hints, a dialog */
   extern unsigned ui_perf_at[6];
   double perf_t = 0;
   uint64_t perf_sum = 0, perf_cpu = 0, perf_max = 0;
#endif
   t = sceKernelCreateThread("xmbcb", cb_thread, 0x11, 0x1000, 0, NULL);
   if (t >= 0)
      sceKernelStartThread(t, 0, NULL);
   /* this app's folder, from argv[0] ("ms0:/PSP/GAME/GBAdhocXMB/EBOOT.PBP") */
   if (argc > 0 && argv[0] && strchr(argv[0], '/'))
   {
      snprintf(g_st.app_dir, sizeof(g_st.app_dir), "%s", argv[0]);
      *strrchr(g_st.app_dir, '/') = 0;
   }
   else
      snprintf(g_st.app_dir, sizeof(g_st.app_dir), "ms0:/PSP/GAME/GBAdhocXMB");
#ifdef XMB_LABTEST
   /* a GBAdhoc Lab task (labtest.c): its script, and app_dir moved into the task's out dir */
   if (lab_init(argc, argv, g_script, sizeof(g_script)))
      g_tok = g_script;
#endif
   log_open(g_st.app_dir);
   LOG("GBAdhoc XMB start, app %s", g_st.app_dir);
   LOG("mem at start: max free block %u KB, total free %u KB", (unsigned)(sceKernelMaxFreeMemSize() / 1024),
       (unsigned)(sceKernelTotalFreeMemSize() / 1024));
   path_join(ini, sizeof(ini), g_st.app_dir, "xmbapp-harness.ini");
#ifdef XMB_LABTEST
   if (g_tok)
   {
      gfx_text_log(1);
      LOG("lab script: %s", g_script);
   }
   else
#endif
   if (read_all(ini, &buf, &n) == 0)
   {
      if (ini_get((char *)buf, "script", g_script, sizeof(g_script)) == 0)
      {
         g_tok = g_script;
         gfx_text_log(1);    /* each shot also gets <name>.txt: the text on it */
         LOG("harness script: %s", g_script);
      }
#ifdef XMB_NETTEST
      {
         extern char g_art_base[128];
         extern int g_nettest_dns_hang;
         char v[16];
         if (ini_get((char *)buf, "art_base", g_art_base, sizeof(g_art_base)) == 0)
            LOG("NETTEST: art from %s", g_art_base);
         extern char g_nettest_dns_server[16];
         if (ini_get((char *)buf, "dns_server", g_nettest_dns_server, sizeof(g_nettest_dns_server)) == 0)
            LOG("NETTEST: own DNS queries go to %s", g_nettest_dns_server);
         if (ini_get((char *)buf, "dns_hang", v, sizeof(v)) == 0)
         {
            g_nettest_dns_hang = atoi(v);
            LOG("NETTEST: firmware DNS hangs %d s", g_nettest_dns_hang);
         }
      }
#endif
      free(buf);
   }
#ifdef XMB_DEMO
   path_join(ini, sizeof(ini), g_st.app_dir, "xmbapp-demo.txt");
   if (read_all(ini, &buf, &n) == 0)
   {
      /* lines to one token stream; comments out */
      size_t i, o = 0;
      int com = 0;
      for (i = 0; i < n && o + 2 < sizeof(g_script); i++)
      {
         char c = (char)buf[i];
         if (c == '#') com = 1;
         if (c == '\n' || c == '\r') { com = 0; c = ' '; }
         if (com) continue;
         if (c == '\t') c = ' ';
         g_script[o++] = c;
      }
      g_script[o] = 0;
      g_tok = g_script;
      free(buf);
      LOG("demo script, %u bytes", (unsigned)o);
   }
   demo_clock_start();
#endif
   prefs_load();
   theme_set(g_prefs.theme);
   art_card_night = !g_th->light;
   sceCtrlSetSamplingCycle(0);
   sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
   gfx_init();
   jobs_start();
   ui_init();
   g_tok_t0 = now_s();
   while (!g_quit)
   {
      uint64_t work_t0 = sceKernelGetSystemTimeWide(), work;
      if (!g_nc_running && !nc_osk_running())
         read_pad();
      harness_step();
      net_wait_step();
      gfx_frame_begin(kit_clear_colour());
#ifdef XMB_LAB_PERF
      if (!(gfx_perf_skip & 4))
#endif
      ui_draw();
#ifdef XMB_LABTEST
      lab_frame();
#endif
      if (g_nc_running)
      {
         /* the dialog draws over our frame: finish ours first */
         gfx_frame_end_with(netconf_update);
      }
      else if (nc_osk_running())
         gfx_frame_end_with(nc_osk_update);
      else
         gfx_frame_end();
      work = gfx_work_end_us() - work_t0;
      work_sum += work;
      cpu_sum += gfx_work_cpu_us() - work_t0;
      if (work > work_max) work_max = work;
#ifdef XMB_LAB_PERF
      if (perf_i >= 0 || ui_on_home())
      {
         double t = now_s();
         int keyed = perf_i >= 0 && perf[perf_i].key;
         if (perf_i < 0 || t - perf_t >= (keyed ? 0.8 : 1.5))
         {
            if (perf_i >= 0 && perf_n)
               LOG("perf theme=%s skip=%d key=%d home=%d frames=%d work avg %.2f max %.2f ms, list avg %.2f ms, over 16.6 ms: %d, draws %d",
                   g_th->id, perf[perf_i].skip, perf[perf_i].key, ui_on_home(), perf_n, perf_sum / 1000.0 / perf_n,
                   perf_max / 1000.0, perf_cpu / 1000.0 / perf_n, perf_slow, (gfx_draw_count() - perf_d0) / perf_n);
            if (perf_i >= 0 && perf_n)
            {
               /* the picture on the screen, summed: the same screen drawn two ways must give the same sum */
               int stride, yy, xx;
               const uint32_t *px = gfx_front_pixels(&stride);
               unsigned sum = 0;
               for (yy = 30; yy < 272; yy++)          /* below the top bar and its clock */
                  for (xx = 0; xx < 250; xx++)        /* left of the XMB preview and its clock */
                     sum = (sum << 1 | sum >> 31) ^ px[yy * stride + xx];
               LOG("perf  picture %08x", sum);
               LOG("perf  parts ms: before %.2f ground %.2f view %.2f top %.2f hints %.2f dialog %.2f", perf_sec[0] / 1000.0 / perf_n,
                   perf_sec[1] / 1000.0 / perf_n, perf_sec[2] / 1000.0 / perf_n, perf_sec[3] / 1000.0 / perf_n,
                   perf_sec[4] / 1000.0 / perf_n, perf_sec[5] / 1000.0 / perf_n);
               LOG("perf  kinds ms (calls): text %.2f (%u) measure %.2f (%u) 9-slice %.2f (%u) tile %.2f (%u) picture %.2f (%u)",
                   gfx_perf_us[0] / 1000.0 / perf_n, gfx_perf_n[0] / perf_n, gfx_perf_us[1] / 1000.0 / perf_n, gfx_perf_n[1] / perf_n,
                   gfx_perf_us[2] / 1000.0 / perf_n, gfx_perf_n[2] / perf_n, gfx_perf_us[3] / 1000.0 / perf_n, gfx_perf_n[3] / perf_n,
                   gfx_perf_us[4] / 1000.0 / perf_n, gfx_perf_n[4] / perf_n);
            }
            else if (perf_i < 0)
            {
               /* what a timer pair costs here, to take off the "kinds" above */
               unsigned a = sceKernelGetSystemTimeLow(), k, b = 0;
               for (k = 0; k < 200; k++) b += sceKernelGetSystemTimeLow();
               LOG("perf  200 clock reads: %u us%s", sceKernelGetSystemTimeLow() - a, b ? "" : " ");
            }
            memset(perf_sec, 0, sizeof(perf_sec));
            memset(gfx_perf_us, 0, sizeof(gfx_perf_us));
            memset(gfx_perf_n, 0, sizeof(gfx_perf_n));
            perf_i = (perf_i + 1) % (int)(sizeof(perf) / sizeof(perf[0]));
            if (g_th != &g_themes[perf[perf_i].theme]) kit_theme(perf[perf_i].theme);
            gfx_perf_skip = perf[perf_i].skip;
            if (perf[perf_i].key) ui_key(perf[perf_i].key);
            perf_t = now_s();
            perf_n = perf_slow = 0;
            perf_sum = perf_cpu = perf_max = 0;
            perf_d0 = gfx_draw_count();
         }
         else if (keyed || t - perf_t >= 0.3)
         {
            if (!perf_n) perf_d0 = gfx_draw_count();
            perf_n++;
            perf_sum += work;
            perf_cpu += gfx_work_cpu_us() - work_t0;
            if (work > perf_max) perf_max = work;
            if (work > 16600) perf_slow++;
            if (!(gfx_perf_skip & 4))
            {
               perf_sec[0] += ui_perf_at[0] - (unsigned)work_t0;
               perf_sec[1] += ui_perf_at[1] - ui_perf_at[0];
               perf_sec[2] += ui_perf_at[2] - ui_perf_at[1];
               perf_sec[3] += ui_perf_at[3] - ui_perf_at[2];
               perf_sec[4] += ui_perf_at[4] - ui_perf_at[3];
               perf_sec[5] += ui_perf_at[5] - ui_perf_at[4];
            }

         }
      }
#endif

      if (work > 16600 && g_tok)
         LOG("frame took %.1f ms (over the 16.7 ms of one refresh)", work / 1000.0);    /* harness runs only */

      jobs_frame_end();
#ifdef XMB_DEMO
      demo_clock_tick();
      if (g_rec_fd >= 0)
      {
         int stride, y;
         const uint32_t *px = gfx_front_pixels(&stride);
         for (y = 0; y < 272; y++)
            memcpy(&g_rec_buf[y * 480], &px[y * stride], 480 * 4);
         sceIoWrite(g_rec_fd, g_rec_buf, sizeof(g_rec_buf));
         g_rec_frames++;
      }
#endif
      if (g_shot[0])
      {
         char p[PATHCAP];
         snprintf(p, sizeof(p), "%s/log/%s.bmp", g_st.app_dir, g_shot);
         bmp_write(p);
         {
            /* and the text on it: x0 y0 x1 y1 colour px text */
            const gfx_trec *r;
            int nr = gfx_text_records(&r), i;
            SceUID fd;
            snprintf(p, sizeof(p), "%s/log/%s.txt", g_st.app_dir, g_shot);
            fd = sceIoOpen(p, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
            if (fd >= 0)
            {
               for (i = 0; i < nr; i++)
               {
                  char ln[120];
                  int k = snprintf(ln, sizeof(ln), "%d %d %d %d %08X %.2f %s\n", r[i].x0, r[i].y0, r[i].x1, r[i].y1,
                                   (unsigned)r[i].c, r[i].px, r[i].s);
                  sceIoWrite(fd, ln, (SceSize)k);
               }
               sceIoClose(fd);
            }
         }
         LOG("shot %s (heap in use %u KB, largest free block %u KB)", g_shot, (unsigned)(mallinfo().uordblks / 1024),
             (unsigned)(sceKernelMaxFreeMemSize() / 1024));
         g_shot[0] = 0;
      }
      frames++;
      if (now_s() - fps_t >= 5)
      {
         if (fps_t > 0)
            LOG("fps %.1f, frame work avg %.2f ms max %.2f ms, tiles %d, list avg %.2f ms", frames / (now_s() - fps_t),
                frames ? work_sum / 1000.0 / frames : 0.0, work_max / 1000.0, gfx_tiles_used(),
                frames ? cpu_sum / 1000.0 / frames : 0.0);
         fps_t = now_s();
         frames = 0;
         work_sum = work_max = cpu_sum = 0;


      }
   }
   LOG("exit");
   sceGuTerm();
#ifdef XMB_LABTEST
   lab_exit();          /* a lab task: RESULT.TXT, then back to the lab launcher (no return) */
#endif
   sceKernelExitGame();
   return 0;
}
