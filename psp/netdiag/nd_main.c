/* nd_main.c -- GBAdhoc XMB Net Test: the app shell (netdiag.h).
 *
 * Threads:  main (0x20)    the progress screen, 4 frames a second, and the
 *                          once-a-second scePowerTick
 *           ndwork (0x30)  the tests (nd_tests.c), as the app's xmbworker
 *           ndload (0x20)  idle unless a "load" variant runs: then it burns
 *                          8 ms after every vblank, as the app's UI thread
 *                          does while it composes icons (PLAN cause 9)
 *           ndexit (0x11)  the exit callback */
#include <pspkernel.h>
#include <pspdisplay.h>
#include <psppower.h>
#include <psputility.h>
#include <pspgu.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "netdiag.h"
#include "../gfx.h"
#include "../theme.h"
#include "../util.h"
#include "../net.h"
#include "../gen/xmb_font_ids.h"

PSP_MODULE_INFO("GBAdhocXMBNetTest", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);
/* as the app (main.c): all but 4 MB, which the net modules and stacks need */
PSP_HEAP_SIZE_KB(-1);
PSP_HEAP_THRESHOLD_SIZE_KB(4096);

char g_dir[256];
volatile int g_stop;
static volatile int g_quit;

#ifdef XMB_NETTEST
char g_test_http[128], g_test_https[128];
int g_test_quick;
static int g_test_exit;
#endif

unsigned nd_ms(void)
{
   return (unsigned)(sceKernelGetSystemTimeWide() / 1000);
}

void nd_sleep_ms(unsigned ms)
{
   unsigned t0 = nd_ms();
   while (!g_stop && nd_ms() - t0 < ms)
   {
      unsigned left = ms - (nd_ms() - t0);
      sceKernelDelayThread((left > 100 ? 100 : left ? left : 1) * 1000);
   }
}

/* ---- log ---------------------------------------------------------------- */

static char g_logpath[300];
static SceUID g_logsema = -1;

static void log_init(void)
{
   char d[300];
   snprintf(d, sizeof(d), "%s/log", g_dir);
   mkdirs(d);
   snprintf(g_logpath, sizeof(g_logpath), "%s/netdiag.log", d);
   g_logsema = sceKernelCreateSema("ndlog", 0, 1, 1, NULL);
}

void nd_log(const char *fmt, ...)
{
   char b[768];
   int n;
   va_list ap;
   SceUID fd;
   n = snprintf(b, sizeof(b), "%9u ", nd_ms());
   va_start(ap, fmt);
   n += vsnprintf(b + n, sizeof(b) - (size_t)n - 2, fmt, ap);
   va_end(ap);
   if (n > (int)sizeof(b) - 2)
      n = (int)sizeof(b) - 2;
   b[n++] = '\n';
   if (g_logsema >= 0)
      sceKernelWaitSema(g_logsema, 1, NULL);
   /* never O_TRUNC: every run appends; closed after each line so a line
    * written is a line kept, whatever happens next */
   fd = sceIoOpen(g_logpath, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_APPEND, 0777);
   if (fd >= 0)
   {
      sceIoWrite(fd, b, (SceSize)n);
      sceIoClose(fd);
   }
   if (g_logsema >= 0)
      sceKernelSignalSema(g_logsema, 1);
}

/* ---- clock ---------------------------------------------------------------- */

static int g_cpu0, g_bus0;
static SceUID g_clksema = -1;

static void clock_init(void)
{
   g_cpu0 = scePowerGetCpuClockFrequencyInt();
   g_bus0 = scePowerGetBusClockFrequencyInt();
   g_clksema = sceKernelCreateSema("ndclk", 0, 1, 1, NULL);
}

int clock_set(int mhz)
{
   int rc;
   sceKernelWaitSema(g_clksema, 1, NULL);
   if (mhz == 0)
      rc = scePowerSetClockFrequency(g_cpu0, g_cpu0, g_bus0);
   else if (g_stop)
      rc = 0;                     /* quitting: never raise it again */
   else
      rc = scePowerSetClockFrequency(mhz, mhz, mhz / 2);
   sceKernelSignalSema(g_clksema, 1);
   return rc;
}

int clock_mhz(void)
{
   return scePowerGetCpuClockFrequencyInt();
}

/* ---- the load thread ---------------------------------------------------------- */

static volatile int g_load;
static volatile unsigned g_load_frames, g_load_us;

static int load_thread(SceSize a, void *b)
{
   (void)a; (void)b;
   while (!g_quit)
   {
      unsigned t0;
      if (!g_load)
      {
         sceKernelDelayThread(20 * 1000);
         continue;
      }
      sceDisplayWaitVblankStart();
      t0 = sceKernelGetSystemTimeLow();
      while (sceKernelGetSystemTimeLow() - t0 < 8000u)
         ;
      g_load_us += sceKernelGetSystemTimeLow() - t0;
      g_load_frames++;
   }
   return 0;
}

void load_on(int on)
{
   static unsigned t0;
   if (on && !g_load)
   {
      g_load_frames = 0;
      g_load_us = 0;
      t0 = nd_ms();
      g_load = 1;
   }
   else if (!on && g_load)
   {
      unsigned el = nd_ms() - t0, fr = g_load_frames;
      g_load = 0;
      nd_log("LOAD frames=%u busy_ms=%u wall_ms=%u duty_pct=%u", fr, g_load_us / 1000, el,
             el ? (unsigned)(g_load_us / 10 / el) : 0);
   }
}

int load_is_on(void)
{
   return g_load;
}

/* ---- the progress screen ----------------------------------------------------- */

static volatile int g_cur = -1, g_done, g_ok;
static volatile unsigned g_cur_t0, g_t_start, g_t_end;
static volatile long g_bytes;
static char g_sub[160], g_msg[200];
static SceUID g_progsema = -1;

void prog_step(int i)
{
   g_cur = i;
   g_cur_t0 = nd_ms();
   sceKernelWaitSema(g_progsema, 1, NULL);
   g_sub[0] = 0;
   sceKernelSignalSema(g_progsema, 1);
   nd_log("STEP n=%d of=%d name=\"%s\" est_s=%d", i + 1, g_nplan, g_plan[i].name, g_plan[i].est_s);
}

void prog_sub(const char *fmt, ...)
{
   va_list ap;
   sceKernelWaitSema(g_progsema, 1, NULL);
   va_start(ap, fmt);
   vsnprintf(g_sub, sizeof(g_sub), fmt, ap);
   va_end(ap);
   sceKernelSignalSema(g_progsema, 1);
}

void prog_bytes(long total)
{
   g_bytes = total;
}

void prog_done(int ok, const char *msg)
{
   sceKernelWaitSema(g_progsema, 1, NULL);
   snprintf(g_msg, sizeof(g_msg), "%s", msg ? msg : "");
   sceKernelSignalSema(g_progsema, 1);
   g_ok = ok;
   g_t_end = nd_ms();
   g_done = 1;
}

static int secs_left(void)
{
   int i, left = 0, cur = g_cur;
   if (cur < 0)
      cur = 0;
   for (i = cur + 1; i < g_nplan; i++)
      left += g_plan[i].est_s;
   {
      int in = (int)((nd_ms() - g_cur_t0) / 1000), rest = g_plan[cur].est_s - in;
      left += rest > 3 ? rest : 3;          /* a step past its estimate: "a few seconds" */
   }
   return left;
}

static void fmt_left(int s, char *out, size_t cap)
{
   if (s >= 90)
      snprintf(out, cap, "About %d min left", (s + 30) / 60);
   else if (s >= 50)
      snprintf(out, cap, "About 1 min left");
   else
      snprintf(out, cap, "Less than a minute left");
}

static unsigned g_build_us;

static void draw(void)
{
   const theme_t *t = g_th;
   char line[200], sub[160], msg[200];
   float frac;
   int i, total = 0, before = 0;
   unsigned b0 = sceKernelGetSystemTimeLow();
   sceKernelWaitSema(g_progsema, 1, NULL);
   snprintf(sub, sizeof(sub), "%s", g_sub);
   snprintf(msg, sizeof(msg), "%s", g_msg);
   sceKernelSignalSema(g_progsema, 1);
   gfx_frame_begin(t->app_bg[2]);
   gfx_vgrad(0, 0, SCR_W, SCR_H, t->app_bg[0], t->app_bg[2]);
   gfx_text(XF_800_17, 24, 40, "GBAdhoc XMB Net Test", t->fg);
   gfx_text(XF_400_12, 24, 60, "Measures how your Wi-Fi handles art downloads.", t->fg2);
   for (i = 0; i < g_nplan; i++)
   {
      total += g_plan[i].est_s;
      if (i < g_cur)
         before += g_plan[i].est_s;
   }
   if (g_done)
   {
      unsigned el = (g_t_end - g_t_start) / 1000;
      gfx_text(XF_800_19, 24, 112, g_ok ? "Done" : "Stopped", g_ok ? t->ok : t->bad);
      if (g_ok)
         snprintf(line, sizeof(line), "All tests finished in %u min %u s.", el / 60, el % 60);
      else
         snprintf(line, sizeof(line), "%s", msg);
      gfx_text_ell(XF_400_12, 24, 136, 432, line, t->fg2);
      if (g_ok && msg[0])
         gfx_text_ell(XF_400_12, 24, 154, 432, msg, t->fg2);
      gfx_text(XF_800_13, 24, 190, "Press HOME and choose Quit.", t->fg);
      gfx_text(XF_400_12, 24, 210, "Then plug the PSP into the PC.", t->fg2);
      frac = 1;
   }
   else
   {
      int cur = g_cur < 0 ? 0 : g_cur;
      int in = (int)((nd_ms() - g_cur_t0) / 1000);
      if (in > g_plan[cur].est_s)
         in = g_plan[cur].est_s;
      snprintf(line, sizeof(line), "Step %d of %d \xC2\xB7 %s", cur + 1, g_nplan, g_plan[cur].name);
      gfx_text_ell(XF_700_15, 24, 108, 432, line, t->fg);
      if (sub[0])
         gfx_text_ell(XF_400_12, 24, 128, 432, sub, t->fg2);
      frac = total ? (float)(before + (g_cur < 0 ? 0 : in)) / (float)total : 0;
      fmt_left(secs_left(), line, sizeof(line));
      gfx_text(XF_800_16, 24, 196, line, t->fg);
      gfx_text(XF_400_12, 24, 216, "Leave the PSP where you usually play. No need to press anything.", t->fg2);
   }
   if (frac > 1)
      frac = 1;
   if (!g_done)
   {
      gfx_rrect(24, 150, 432, 8, 4, t->line2);
      if (frac > 0.02f)
         gfx_rrect(24, 150, 432 * frac, 8, 4, t->accent);
   }
   snprintf(line, sizeof(line), "Downloaded %.1f MB \xC2\xB7 results go to log/netdiag.log in this app's folder",
            (double)g_bytes / (1024.0 * 1024.0));
   gfx_text_ell(XF_400_11, 24, 252, 432, line, t->fg3);
   g_build_us = sceKernelGetSystemTimeLow() - b0;    /* CPU work, before the GE and vblank waits */
   gfx_frame_end();
}

#ifdef XMB_NETTEST
/* test builds: the screen as log/<name>.bmp (still inside this app's folder) */
static void shot(const char *name)
{
   int stride, x, y;
   const uint32_t *px = gfx_front_pixels(&stride);
   static unsigned char row[480 * 3];
   unsigned char hdr[54];
   unsigned size = 54 + 480 * 3 * 272;
   char p[320];
   SceUID fd;
   snprintf(p, sizeof(p), "%s/log/%s.bmp", g_dir, name);
   fd = sceIoOpen(p, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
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
         uint32_t q = px[y * stride + x];
         row[x * 3 + 0] = (unsigned char)(q >> 16);
         row[x * 3 + 1] = (unsigned char)(q >> 8);
         row[x * 3 + 2] = (unsigned char)q;
      }
      sceIoWrite(fd, row, sizeof(row));
   }
   sceIoClose(fd);
}

static void test_config(void)
{
   char p[320], v[160];
   unsigned char *d;
   size_t n;
   snprintf(p, sizeof(p), "%s/netdiag-test.ini", g_dir);
   if (read_all(p, &d, &n) != 0)
      return;
   ini_get((const char *)d, "http_base", g_test_http, sizeof(g_test_http));
   ini_get((const char *)d, "https_base", g_test_https, sizeof(g_test_https));
   if (ini_get((const char *)d, "quick", v, sizeof(v)) == 0)
      g_test_quick = atoi(v);
   if (ini_get((const char *)d, "exit_when_done", v, sizeof(v)) == 0)
      g_test_exit = atoi(v);
   if (ini_get((const char *)d, "race_blackhole_port", v, sizeof(v)) == 0)
   {
      extern int g_nettest_race_blackhole;
      g_nettest_race_blackhole = atoi(v);
      nd_log("TEST race_blackhole_port=%d", g_nettest_race_blackhole);
   }
   if (ini_get((const char *)d, "ca", v, sizeof(v)) == 0)
   {
      unsigned char *pem;
      size_t pn;
      snprintf(p, sizeof(p), "%s/%s", g_dir, v);
      if (read_all(p, &pem, &pn) == 0)
      {
         int rc = net_test_ca(pem, pn + 1);    /* read_all NUL-terminates */
         nd_log("TEST ca=%s rc=%d", v, rc);
         free(pem);
      }
      else
         nd_log("TEST ca=%s unreadable", v);
   }
   free(d);
   nd_log("TEST http_base=%s https_base=%s quick=%d exit_when_done=%d", g_test_http, g_test_https, g_test_quick,
          g_test_exit);
}
#endif

/* ---- threads ------------------------------------------------------------- */

static int exit_cb(int a, int b, void *c)
{
   (void)a; (void)b; (void)c;
   g_stop = 1;
   g_quit = 1;
   return 0;
}

static int cb_thread(SceSize a, void *b)
{
   int cb;
   (void)a; (void)b;
   cb = sceKernelCreateCallback("ndexit", exit_cb, NULL);
   sceKernelRegisterExitCallback(cb);
   sceKernelSleepThreadCB();
   return 0;
}

static int work_thread(SceSize a, void *b)
{
   (void)a; (void)b;
   tests_run();
   return 0;
}

int main(int argc, char **argv)
{
   int t;
   unsigned tick = 0, frames = 0, draw_us = 0, draw_max = 0;
   t = sceKernelCreateThread("ndexit", cb_thread, 0x11, 0x1000, 0, NULL);
   if (t >= 0)
      sceKernelStartThread(t, 0, NULL);
   if (argc > 0 && argv[0] && strchr(argv[0], '/'))
   {
      snprintf(g_dir, sizeof(g_dir), "%s", argv[0]);
      *strrchr(g_dir, '/') = 0;
   }
   else
      snprintf(g_dir, sizeof(g_dir), "ms0:/PSP/GAME/GBAdhocXMBNetTest");
   g_progsema = sceKernelCreateSema("ndprog", 0, 1, 1, NULL);
   log_init();
   clock_init();
   nd_log("HDR app=GBAdhoc-XMB-NetTest ver=%s built=\"%s %s\" dir=%s cpu=%d bus=%d", ND_VERSION, __DATE__, __TIME__,
          g_dir, g_cpu0, g_bus0);
#ifdef XMB_NETTEST
   test_config();
#endif
   theme_set(TH_MONO);
   gfx_init();
   g_t_start = nd_ms();
   t = sceKernelCreateThread("ndload", load_thread, 0x20, 0x2000, PSP_THREAD_ATTR_USER, NULL);
   if (t >= 0)
      sceKernelStartThread(t, 0, NULL);
   t = sceKernelCreateThread("ndwork", work_thread, 0x30, 256 * 1024, PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU,
                             NULL);
   if (t < 0 || sceKernelStartThread(t, 0, NULL) < 0)
      prog_done(0, "Could not start the test thread.");
   while (!g_quit)
   {
      unsigned d;
      draw();
      d = g_build_us;
      draw_us += d;
      if (d > draw_max)
         draw_max = d;
      frames++;
      /* Auto Sleep and the screen's auto-off would end or hide a long run:
       * tick once a second while the tests run (the app never did; F8) */
      if (!g_done && nd_ms() - tick >= 1000)
      {
         scePowerTick(PSP_POWER_TICK_ALL);
         tick = nd_ms();
      }
#ifdef XMB_NETTEST
      {
         static int shot_prog;     /* the progress screen, once, in the first box-art step */
         if (!shot_prog && g_cur == 2 && nd_ms() - g_cur_t0 > 1500)
         {
            shot_prog = 1;
            shot("progress");
            nd_log("TEST shot=log/progress.bmp");
         }
      }
#endif
      if (g_done && frames > 0 && draw_us)
      {
         static int logged;
         if (!logged)
         {
            logged = 1;
            nd_log("UI frames=%u draw_ms_avg=%.2f draw_ms_max=%.2f", frames, draw_us / 1000.0 / frames,
                   draw_max / 1000.0);
#ifdef XMB_NETTEST
            draw();             /* the Done screen on both buffers, then saved */
            shot("done");
            nd_log("TEST shot=log/done.bmp");
            if (g_test_exit)
               g_quit = 1;
#endif
         }
      }
      sceKernelDelayThread(250 * 1000);
   }
   g_stop = 1;
   load_on(0);
   clock_set(0);
   nd_log("EXIT done=%d ok=%d cpu=%d (restored to %d)", g_done, g_ok, clock_mhz(), g_cpu0);
   sceGuTerm();
   sceKernelExitGame();
   return 0;
}
