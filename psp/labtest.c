/* labtest.c -- GBAdhoc Lab hardware fixtures for GBAdhoc XMB.  XMB_LABTEST=1 only.
 *
 * GBAdhoc's lab harness (the launcher at ms0:/PSP/GAME/GBALAB) runs a task
 * queue from the Memory Stick and hops (LoadExec) into whichever build a task
 * names.  A task whose build is THIS app lands here, at
 * ms0:/GBALAB/builds/<bid>/EBOOT.PBP.  We then play the task half of the
 * protocol (GBAdhoc-Lab docs/PROTOCOL.md 6.1.10 and 6.2), and only that half:
 *
 *   - start: CURRENT.TXT, hop counter reset in sys/BOOT.TXT, out/<tid>/work/;
 *   - run the task's script (the harness tokens of main.c, plus the labtest
 *     tokens below) in the real app, with its data dir (log, cache, settings)
 *     moved into out/<tid>/work/app so nothing lands in the PC's build dir;
 *   - end: out/<tid>/RESULT.TXT (same keys as the harness) + XMB.TXT (one
 *     record per step and check), CURRENT.TXT removed, then LoadExec back to
 *     the launcher, which picks the next task or opens the USB window.
 *
 * Windows, ACKs, crash/hang classification and retries stay the launcher's:
 * a run that dies leaves CURRENT.TXT, and the launcher's next boot (or the
 * rig's power-cycle + autoboot) records `crash` / `hang` for it.  A main loop
 * that stops turning for xmb_stall_s writes HANG.TXT and relaunches, like the
 * harness's stall thread.
 *
 * Paths the app writes in a task: GBALAB/sys/{CURRENT,BOOT,JOURNAL}.TXT (the
 * harness's own files, written the way it writes them, never while it runs),
 * GBALAB/out/<tid>/, and the entries the script makes in PSP/GAME/ -- each
 * one's launch.ini names a GBAdhoc under GBALAB/, which is how `cleanup`
 * (and the PC's leftover check) tell them from the owner's own entries. */
#ifdef XMB_LABTEST
#include <pspkernel.h>
#include <pspiofilemgr.h>
#include <psppower.h>
#include <psputility.h>
#include <systemctrl.h>
#include <pspgu.h>
#include <malloc.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "labtest.h"
#include "gfx.h"
#include "jobs.h"
#include "model.h"
#include "util.h"
#include "../shared/xw_core.h"
#include "gen/launcher_pbp.h"

#define LABTEST_V 1

int ui_find_game(const char *needle);
int ui_on_home(void);

static int L_on;
static char L_root[16] = "ms0:/GBALAB";
static char L_bid[16], L_tid[48], L_ini_path[160], L_out[128], L_app[192], L_self[160];
static char L_ini[4096];
static char L_labid[20], L_fixture[48], L_case[48];
static unsigned L_boot, L_attempt = 1;
static char L_first[8];
static char L_install[PATHCAP], L_install_rel[96], L_keep[PATHCAP];
static int L_wall_s = 900, L_stall_s = 30, L_blink, L_keep_cache;
static double L_t0, L_last_tick;
static volatile unsigned L_frames;
static int L_checks, L_fails, L_steps;
static char L_fail[96];
static int L_batt0 = -1;
static int L_phase, L_try;
static double L_next;
static unsigned L_free0_kb;

/* ------------------------------------------------------------------ files */

static int lrd(const char *p, char *buf, int cap)
{
   SceUID fd = sceIoOpen(p, PSP_O_RDONLY, 0);
   int n;
   if (fd < 0)
      return -1;
   n = sceIoRead(fd, buf, (SceSize)(cap - 1));
   sceIoClose(fd);
   if (n < 0) n = 0;
   buf[n] = 0;
   return n;
}

static int lwr(const char *p, const char *d, int n, int append)
{
   SceUID fd = sceIoOpen(p, PSP_O_WRONLY | PSP_O_CREAT | (append ? PSP_O_APPEND : PSP_O_TRUNC), 0777);
   int w;
   if (fd < 0)
      return -1;
   w = sceIoWrite(fd, d, (SceSize)n);
   sceIoClose(fd);
   return w == n ? 0 : -1;
}

static void lpath(char *out, size_t cap, const char *rel)
{
   snprintf(out, cap, "%s/%s", L_root, rel);
}

static unsigned uval(const char *buf, const char *key, unsigned def)
{
   char v[32];
   return ini_get(buf, key, v, sizeof(v)) == 0 && v[0] ? (unsigned)strtoul(v, NULL, 10) : def;
}

static int ini_int(const char *key, int def)
{
   char v[32];
   return ini_get(L_ini, key, v, sizeof(v)) == 0 && v[0] ? atoi(v) : def;
}

static int batt(void)
{
   int b = scePowerGetBatteryLifePercent();
   return (b < 0 || b > 100) ? -1 : b;
}

static void journal(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void journal(const char *fmt, ...)
{
   char line[256], p[64];
   va_list ap;
   int n = snprintf(line, sizeof(line), "b%u t%u xmb ", L_boot, (unsigned)sceKernelGetSystemTimeLow());
   va_start(ap, fmt);
   n += vsnprintf(line + n, sizeof(line) - (size_t)n - 2, fmt, ap);
   va_end(ap);
   if (n > (int)sizeof(line) - 2) n = (int)sizeof(line) - 2;
   line[n++] = '\n';
   lpath(p, sizeof(p), "sys/JOURNAL.TXT");
   lwr(p, line, n, 1);
}

/* a value for XMB.TXT: no spaces, '=' or newlines (percent-encoded) */
static void enc(char *out, size_t cap, const char *s)
{
   size_t o = 0;
   for (; s && *s && o + 4 < cap; s++)
   {
      unsigned char c = (unsigned char)*s;
      if (c <= ' ' || c == '%' || c == '=' || c >= 0x7F)
         o += (size_t)snprintf(out + o, cap - o, "%%%02X", c);
      else
         out[o++] = (char)c;
   }
   out[o] = 0;
}

/* enc() into one of 6 rotating buffers, for a printf argument */
static const char *E(const char *s)
{
   static char b[6][320];
   static int k;
   k = (k + 1) % 6;
   enc(b[k], sizeof(b[k]), s);
   return b[k][0] ? b[k] : "-";
}

static unsigned t_ms(void)
{
   return (unsigned)((now_s() - L_t0) * 1000.0);
}

/* one XMB.TXT record: "<kind> t_ms=.. <fields>" */
static void rec(const char *kind, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void rec(const char *kind, const char *fmt, ...)
{
   char line[640], p[160];
   va_list ap;
   int n = snprintf(line, sizeof(line), "%s t_ms=%u ", kind, t_ms());
   va_start(ap, fmt);
   n += vsnprintf(line + n, sizeof(line) - (size_t)n - 2, fmt, ap);
   va_end(ap);
   if (n > (int)sizeof(line) - 2) n = (int)sizeof(line) - 2;
   line[n++] = '\n';
   snprintf(p, sizeof(p), "%s/XMB.TXT", L_out);
   lwr(p, line, n, 1);
   LOG("lab %.*s", n - 1, line);
}

static void mem_fields(char *out, size_t cap)
{
   struct mallinfo mi = mallinfo();
   snprintf(out, cap, "free_kb=%u max_kb=%u heap_kb=%u arena_kb=%u", (unsigned)(sceKernelTotalFreeMemSize() / 1024),
            (unsigned)(sceKernelMaxFreeMemSize() / 1024), (unsigned)(mi.uordblks / 1024), (unsigned)(mi.arena / 1024));
}

static void check(const char *name, int ok, int hard, const char *fmt, ...) __attribute__((format(printf, 4, 5)));
static void check(const char *name, int ok, int hard, const char *fmt, ...)
{
   char d[300], e[400];
   va_list ap;
   va_start(ap, fmt);
   vsnprintf(d, sizeof(d), fmt, ap);
   va_end(ap);
   enc(e, sizeof(e), d);
   L_checks++;
   if (!ok && hard)
   {
      L_fails++;
      if (!L_fail[0])
         snprintf(L_fail, sizeof(L_fail), "%s", name);
   }
   rec("check", "name=%s ok=%d hard=%d detail=%s", name, ok, hard, e);
}

/* ------------------------------------------------------------- relaunch */

static void loadexec(const char *eboot)
{
   struct SceKernelLoadExecVSHParam param;
   memset(&param, 0, sizeof(param));
   param.size = sizeof(param);
   param.args = (SceSize)(strlen(eboot) + 1);
   param.argp = (void *)eboot;
   param.key = "game";
   sctrlKernelLoadExecVSHMs2(eboot, &param);
   {
      /* returned: no systemctrl (PPSSPP).  The user-mode call, same argv (lab_harness.c does the same). */
      struct SceKernelLoadExecParam p;
      memset(&p, 0, sizeof(p));
      p.size = sizeof(p);
      p.args = (SceSize)(strlen(eboot) + 1);
      p.argp = (void *)eboot;
      sceKernelLoadExec(eboot, &p);
   }
}

static void back_to_launcher(void)
{
   char l[64];
   snprintf(l, sizeof(l), "%.4s/PSP/GAME/GBALAB/EBOOT.PBP", L_root);
   loadexec(l);
   sceKernelExitGame();
}

/* --------------------------------------------------------------- result */

static void write_result(const char *outcome, int code, const char *reason)
{
   char p[160], buf[900];
   int n;
   snprintf(p, sizeof(p), "%s", L_out);
   sceIoMkdir(p, 0777);
   n = snprintf(buf, sizeof(buf),
                "v=1\ntask=%s\nid=%s\nboot=%u\nbuild=%s\neboot_crc=00000000\nattempt=%u\noutcome=%s\nexit=%d\n"
                "reason=%s\nframes=%u\nt_ms=%u\nevt_drop=0\nbatt_start=%d\nbatt_end=%d\ntlm_records=0\n"
                "tlm_dropped=0\nharness_v=1\nini_crc=%08lx\nlab_fixture=%s\nfirst_outcome=%s\napp=xmb\n"
                "xmb_labtest_v=%d\nxmb_case=%s\nchecks=%d\nfails=%d\nsteps=%d\n"
                "keys=lab_v,lab_task,lab_build,lab_fixture,lab_files,lab_attempts,lab_wall_limit_s,lab_blink\n",
                L_tid, L_labid, L_boot, L_bid, L_attempt, outcome, code, reason, (unsigned)L_frames, t_ms(), L_batt0,
                batt(), xw_crc32(0, L_ini, strlen(L_ini)), L_fixture, L_first, LABTEST_V, L_case, L_checks, L_fails,
                L_steps);
   snprintf(p, sizeof(p), "%s/RESULT.TXT", L_out);
   lwr(p, buf, n, 0);
}

static void wait_worker(double secs)
{
   double t = now_s();
   while (jobs_busy() && now_s() - t < secs)
      sceKernelDelayThread(100 * 1000);
}

void log_close(void);

/* the task is over: RESULT.TXT last, CURRENT.TXT gone, back to the launcher */
static void finish(const char *outcome, int code, const char *reason)
{
   char p[160], m[32];
   wait_worker(10);
   mem_fields(p, sizeof(p));
   rec("end", "outcome=%s reason=%s frames=%u %s", outcome, reason, (unsigned)L_frames, p);
   if (!L_keep_cache)
   {
      snprintf(p, sizeof(p), "%s/cache", L_app);
      remove_tree(p);
   }
   write_result(outcome, code, reason);
   lpath(p, sizeof(p), "sys/CURRENT.TXT");
   sceIoRemove(p);
   lpath(p, sizeof(p), "sys/RETRY.TXT");
   sceIoRemove(p);
   snprintf(m, sizeof(m), "%s", outcome);
   journal("task %s %s reason=%s t_ms=%u checks=%d fails=%d", L_tid, m, reason, t_ms(), L_checks, L_fails);
   LOG("lab finish %s %s", outcome, reason);
   log_close();
   L_on = 0;
}

static void finish_and_leave(void)
{
   if (L_fails)
      finish("exit_error", 1, L_fail);
   else
      finish("ok", 0, "ok");
   back_to_launcher();
}

/* ------------------------------------------------------------ watchdog */

static int watchdog(SceSize a, void *b)
{
   unsigned last = 0, still = 0;
   (void)a; (void)b;
   for (;;)
   {
      sceKernelDelayThread(1000 * 1000);
      if (!L_on)
         continue;
      if (L_frames != last)
      {
         last = L_frames;
         still = 0;
         continue;
      }
      if (++still < (unsigned)L_stall_s)
         continue;
      {
         char p[160], buf[200];
         int n = snprintf(buf, sizeof(buf), "v=1\ntask=%s\nframe=%u\nstill_s=%u\nstep=%d\nattempt=%u\napp=xmb\n", L_tid,
                          last, still, L_steps, L_attempt);
         snprintf(p, sizeof(p), "%s/HANG.TXT", L_out);
         lwr(p, buf, n, 0);
         journal("stall: task %s frame %u still %us -- relaunching", L_tid, last, still);
         L_on = 0;
         back_to_launcher();      /* CURRENT.TXT stays: the launcher records `hang` */
      }
   }
   return 0;
}

/* ---------------------------------------------------------------- start */

static int files_ok(char *why, size_t cap)
{
   char list[600], *s, *save = NULL;
   if (ini_get(L_ini, "lab_files", list, sizeof(list)) != 0)
      return 1;
   for (s = strtok_r(list, ",", &save); s; s = strtok_r(NULL, ",", &save))
   {
      char *c1 = strchr(s, ':'), *c2, p[200];
      long want;
      if (!c1)
         continue;
      *c1 = 0;
      want = strtol(c1 + 1, NULL, 10);
      c2 = strchr(c1 + 1, ':');
      if (!strcmp(s, "rom"))
         continue;
      snprintf(p, sizeof(p), "%s/tasks/%s/%s", L_root, L_tid, s);
      if (file_size(p) != want)
      {
         snprintf(why, cap, "file_mismatch:%s", s);
         return 0;
      }
      if (c2 && c2[1])
      {
         unsigned char *d;
         size_t n;
         unsigned long crc = 0;
         if (read_all(p, &d, &n) == 0)
         {
            crc = xw_crc32(0, d, n);
            free(d);
         }
         if (crc != strtoul(c2 + 1, NULL, 16))
         {
            snprintf(why, cap, "crc_mismatch:%s", s);
            return 0;
         }
      }
   }
   return 1;
}

/* the first queued task without a RESULT.TXT (the launcher's own rule) */
static int pick_task(void)
{
   static char q[4096];
   char p[160], *line, *save = NULL;
   lpath(p, sizeof(p), "QUEUE.TXT");
   if (lrd(p, q, sizeof(q)) <= 0)
      return 0;
   for (line = strtok_r(q, "\r\n", &save); line; line = strtok_r(NULL, "\r\n", &save))
   {
      const char *tid;
      size_t i, n;
      if (line[0] != 't' || line[1] != ' ')
         continue;
      tid = line + 2;
      n = strlen(tid);
      if (!n || n > 40)
         continue;
      for (i = 0; i < n; i++)
         if (!((tid[i] >= 'a' && tid[i] <= 'z') || (tid[i] >= '0' && tid[i] <= '9') || tid[i] == '_' || tid[i] == '-'))
            break;
      if (i != n)
         continue;
      snprintf(p, sizeof(p), "%s/out/%s/RESULT.TXT", L_root, tid);
      if (file_exists(p))
         continue;
      snprintf(p, sizeof(p), "%s/tasks/%s/TASK.INI", L_root, tid);
      if (!file_exists(p))
         continue;
      snprintf(L_tid, sizeof(L_tid), "%s", tid);
      snprintf(L_ini_path, sizeof(L_ini_path), "%s", p);
      return 1;
   }
   return 0;
}

/* sys/BOOT.TXT: the hop counter back to 0 (a task started), every other line as it was */
static void boot_hop_reset(void)
{
   char p[64], buf[600], out[640];
   int n, o = 0;
   char *line, *save = NULL;
   lpath(p, sizeof(p), "sys/BOOT.TXT");
   n = lrd(p, buf, sizeof(buf));
   if (n <= 0)
      return;
   L_boot = uval(buf, "boot", 0);
   for (line = strtok_r(buf, "\n", &save); line && o < (int)sizeof(out) - 64; line = strtok_r(NULL, "\n", &save))
   {
      if (!strncmp(line, "hop=", 4))
         o += snprintf(out + o, sizeof(out) - (size_t)o, "hop=0\n");
      else
         o += snprintf(out + o, sizeof(out) - (size_t)o, "%s\n", line);
   }
   write_all(p, out, (size_t)o);
}

static void copy_in(const char *name, const char *to_dir)
{
   char from[200], to[240];
   unsigned char *d;
   size_t n;
   snprintf(from, sizeof(from), "%s/tasks/%s/%s", L_root, L_tid, name);
   if (read_all(from, &d, &n) != 0)
      return;
   snprintf(to, sizeof(to), "%s/%s", to_dir, name);
   write_all(to, d, n);
   free(d);
}

/* the script file: one or more tokens per line, '#' comments (the demo format) */
static void load_script(const char *name, char *script, size_t cap)
{
   char p[200];
   unsigned char *buf;
   size_t n, i, o = 0;
   int com = 0;
   script[0] = 0;
   snprintf(p, sizeof(p), "%s/tasks/%s/%s", L_root, L_tid, name);
   if (read_all(p, &buf, &n) != 0)
      return;
   for (i = 0; i < n && o + 2 < cap; i++)
   {
      char c = (char)buf[i];
      if (c == '#') com = 1;
      if (c == '\n' || c == '\r') { com = 0; c = ' '; }
      if (com) continue;
      if (c == '\t') c = ' ';
      script[o++] = c;
   }
   script[o] = 0;
   free(buf);
}

int lab_init(int argc, char **argv, char *script, size_t cap)
{
   const char *a = (argc > 0 && argv && argv[0]) ? argv[0] : "";
   char p[200], buf[600], why[64], v[64];
   int n;
   /* PPSSPP test aid (ppsspp_smoke.sh): started AS the launcher (on the rig the launcher is always GBAdhoc's lab
    * build), hop into the next task's build like the launcher would; with none left, exit. */
   if (!strcasecmp(a, "ms0:/PSP/GAME/GBALAB/EBOOT.PBP"))
   {
      if (pick_task() && lrd(L_ini_path, L_ini, sizeof(L_ini)) > 0 && ini_get(L_ini, "lab_build", v, sizeof(v)) == 0 &&
          strlen(v) == 12)
      {
         snprintf(p, sizeof(p), "%s/builds/%s/EBOOT.PBP", L_root, v);
         journal("mini launcher: hop to %s for %s", v, L_tid);
         loadexec(p);
      }
      journal("mini launcher: queue done");
      sceKernelExitGame();
   }
   /* only ms0:/GBALAB/builds/<12 hex>/EBOOT.PBP is a lab launch */
   if (strncasecmp(a, "ms0:/GBALAB/builds/", 19) || strlen(a) != 19 + 12 + 10 || strcasecmp(a + 31, "/EBOOT.PBP"))
      return 0;
   snprintf(L_bid, sizeof(L_bid), "%.12s", a + 19);
   snprintf(L_self, sizeof(L_self), "%s", a);
   lpath(p, sizeof(p), "LAB.ID");
   if (lrd(p, buf, sizeof(buf)) > 0)
      ini_get(buf, "id", L_labid, sizeof(L_labid));
   lpath(p, sizeof(p), "sys/BOOT.TXT");
   if (lrd(p, buf, sizeof(buf)) > 0)
      L_boot = uval(buf, "boot", 0);
   lpath(p, sizeof(p), "NOAUTO");
   if (file_exists(p) || !pick_task())
   {
      journal("no task for this build (noauto=%d): back to the launcher", file_exists(p));
      back_to_launcher();
   }
   n = lrd(L_ini_path, L_ini, sizeof(L_ini));
   if (n <= 0 || ini_get(L_ini, "lab_build", v, sizeof(v)) != 0 || strcasecmp(v, L_bid))
   {
      /* not ours: the launcher hops to the right build (its hop counter stops a loop) */
      journal("task %s names build %s, this is %s: back to the launcher", L_tid, n > 0 ? v : "?", L_bid);
      back_to_launcher();
   }
   snprintf(L_out, sizeof(L_out), "%s/out/%s", L_root, L_tid);
   ini_get(L_ini, "lab_fixture", L_fixture, sizeof(L_fixture));
   ini_get(L_ini, "xmb_case", L_case, sizeof(L_case));
   L_t0 = now_s();
   if (ini_int("lab_v", 0) > 1 || !files_ok(why, sizeof(why)))
   {
      if (ini_int("lab_v", 0) > 1)
         snprintf(why, sizeof(why), "protocol_version");
      remove_tree(L_out);
      write_result("infra", 2, why);
      journal("task %s infra %s", L_tid, why);
      back_to_launcher();
   }
   /* a retry the launcher queued after a crash/hang */
   lpath(p, sizeof(p), "sys/RETRY.TXT");
   if (lrd(p, buf, sizeof(buf)) > 0 && ini_get(buf, "task", v, sizeof(v)) == 0 && !strcmp(v, L_tid))
   {
      L_attempt = uval(buf, "attempt", 2);
      ini_get(buf, "first", L_first, sizeof(L_first));
   }
   boot_hop_reset();
   /* sec. 6.1.10: start.  The out dir of an earlier, half-written attempt goes first. */
   remove_tree(L_out);
   {
      char w[160];
      snprintf(w, sizeof(w), "%s/work", L_out);
      mkdirs(w);
      snprintf(L_app, sizeof(L_app), "%s/work/app", L_out);
      mkdirs(L_app);
      snprintf(L_keep, sizeof(L_keep), "%s/work/kept", L_out);
      mkdirs(L_keep);
   }
   n = snprintf(buf, sizeof(buf), "v=1\ntask=%s\nbuild=%s\nboot=%u\nattempt=%u\n", L_tid, L_bid, L_boot, L_attempt);
   lpath(p, sizeof(p), "sys/CURRENT.TXT");
   lwr(p, buf, n, 0);
   journal("task %s start build=%s app=xmb case=%s attempt=%u", L_tid, L_bid, L_case, L_attempt);
   /* the app's own settings for this task (folders, theme), as a player would have them */
   if (ini_get(L_ini, "xmb_settings", v, sizeof(v)) == 0 && v[0] && !strchr(v, '/'))
   {
      copy_in(v, L_app);
      if (strcasecmp(v, "xmbapp.ini"))
      {
         char from[240], to[240];
         snprintf(from, sizeof(from), "%s/%s", L_app, v);
         snprintf(to, sizeof(to), "%s/xmbapp.ini", L_app);
         sceIoRename(from, to);
      }
   }
   ini_get(L_ini, "xmb_install", L_install, sizeof(L_install));
   if (!strncasecmp(L_install, "ms0:/", 5))
      snprintf(L_install_rel, sizeof(L_install_rel), "%s", L_install + 5);
   else
      L_install[0] = 0;
   L_wall_s = ini_int("lab_wall_limit_s", 900);
   L_stall_s = ini_int("xmb_stall_s", 30);
   if (L_stall_s < 10) L_stall_s = 10;
   L_blink = ini_int("lab_blink", 0);
   L_keep_cache = ini_int("xmb_keep_cache", 0);
   if (ini_get(L_ini, "xmb_script", v, sizeof(v)) == 0 && v[0] && !strchr(v, '/'))
      load_script(v, script, cap);
   if (!script[0])
      snprintf(script, cap, "home quit");
   snprintf(g_st.app_dir, sizeof(g_st.app_dir), "%s", L_app);
   L_batt0 = batt();
   L_free0_kb = (unsigned)(sceKernelTotalFreeMemSize() / 1024);
   L_on = 1;
   {
      int t = sceKernelCreateThread("xmblabwd", watchdog, 0x18, 0x2000, 0, NULL);
      if (t >= 0)
         sceKernelStartThread(t, 0, NULL);
   }
   {
      char m[160];
      mem_fields(m, sizeof(m));
      rec("start", "task=%s case=%s build=%s attempt=%u boot=%u batt=%d stick_free_kb=%lld install=%s %s", L_tid, E(L_case),
          L_bid, L_attempt, L_boot, L_batt0, dev_free("ms0:") / 1024, E(L_install), m);
   }
   return 1;
}

int lab_active(void)
{
   return L_on;
}

int lab_install(char *install, size_t icap, char *rel, size_t rcap)
{
   if (!L_on || !L_install[0])
      return 0;
   snprintf(install, icap, "%s", L_install);
   snprintf(rel, rcap, "%s", L_install_rel);
   return 1;
}

const char *lab_keep_root(const char *install)
{
   return L_on ? L_keep : install;
}

/* ----------------------------------------------------------- the frame */

void lab_frame(void)
{
   if (!L_on)
      return;
   L_frames++;
   if (now_s() - L_last_tick >= 1.0)
   {
      scePowerTick(PSP_POWER_TICK_ALL);    /* scripted runs press no buttons: no auto-sleep */
      L_last_tick = now_s();
   }
   if (L_blink)   /* the photoresistor square (PROTOCOL.md 9), 1 Hz */
      gfx_rect(0, 0, 16, 16, ((sceKernelGetSystemTimeWide() / 500000ull) & 1) ? 0xFFFFFFFFu : 0xFF000000u);
   if (L_wall_s > 0 && now_s() - L_t0 > L_wall_s)
   {
      check("wall_limit", 0, 1, "%d s", L_wall_s);
      finish("timeout", 1, "lab_wall_limit");
      back_to_launcher();
   }
}

void lab_step(const char *tok)
{
   char m[160], e[200];
   if (!L_on)
      return;
   L_steps++;
   L_phase = 0;
   L_try = 0;
   mem_fields(m, sizeof(m));
   enc(e, sizeof(e), tok);
   rec("step", "n=%d tok=%s %s", L_steps, e, m);
}

void lab_exit(void)
{
   if (!L_on)
      return;
   if (!L_fail[0] && L_steps == 0)
      check("script", 0, 1, "the app quit before its script ran");
   finish_and_leave();
}

/* --------------------------------------------------------------- checks */

static int game_of(const char *arg)
{
   char needle[96];
   int i;
   if (!arg || !*arg)
      return -1;
   snprintf(needle, sizeof(needle), "%s", arg);
   for (i = 0; needle[i]; i++)
      if (needle[i] == '_') needle[i] = ' ';
   return ui_find_game(needle);
}

static int lab_made(const entry_t *en)
{
   return !strncasecmp(en->gbadhoc, "GBALAB/", 7) || strstr(en->gbadhoc, ":/GBALAB/") != NULL ||
          strstr(en->rom, ":/GBALAB/") != NULL;
}

static int count_lab_entries(void)
{
   int i, n = 0;
   for (i = 0; i < g_nentries; i++)
      n += lab_made(&g_entries[i]);
   return n;
}

static int png_wh(const char *eboot, int sect, int *w, int *h)
{
   xw_buf b = { 0 };
   int rc = -1;
   *w = *h = 0;
   if (xw_pbp_section_file(eboot, sect, &b) == 0 && b.len)
      rc = xw_png_size(b.data, b.len, w, h);
   xw_buf_free(&b);
   return rc;
}

/* the entry's files, read back from the stick (the PC checks its own copy too) */
static int check_entry(int gi, int hard)
{
   game *g = &g_games[gi];
   entry_t *en;
   xw_entry_info info;
   char eb[PATHCAP + 16], ini[PATHCAP + 16], rom[PATHCAP], gb[160], full[PATHCAP * 2];
   unsigned char *d;
   size_t n;
   int w1, h1, w2, h2, ok;
   if (g->entry < 0)
   {
      check("entry", 0, hard, "%s: no entry", g->stem);
      return 0;
   }
   en = &g_entries[g->entry];
   memset(&info, 0, sizeof(info));
   ok = xw_read_entry(en->dir, xw_launcher_pbp, xw_launcher_pbp_len, &info) == 0;
   snprintf(eb, sizeof(eb), "%s/EBOOT.PBP", en->dir);
   snprintf(ini, sizeof(ini), "%s/launch.ini", en->dir);
   png_wh(eb, XW_ICON0, &w1, &h1);
   png_wh(eb, XW_PIC1, &w2, &h2);
   rom[0] = gb[0] = 0;
   if (read_all(ini, &d, &n) == 0)
   {
      xw_parse_launch_ini((const char *)d, rom, sizeof(rom), gb, sizeof(gb));
      free(d);
   }
   if (strchr(rom, ':'))
      snprintf(full, sizeof(full), "%s", rom);
   else
      snprintf(full, sizeof(full), "%s/roms/%s", g_st.install, rom);
   check("entry_pbp", ok && info.launcher == 1, hard, "%s: read=%d launcher=%d pbp=%u", en->folder, ok, info.launcher,
         (unsigned)info.pbp_len);
   check("entry_title", strcmp(info.title, g->title) == 0, hard, "%s: sfo=\"%s\" want=\"%s\"", en->folder, info.title,
         g->title);
   check("entry_icon0", w1 == 144 && h1 == 80, hard, "%s: %dx%d", en->folder, w1, h1);
   /* no background chosen = no PIC1 (the XMB wave shows through, jobs.c do_make): fine; one chosen = 480x272 */
   check("entry_pic1", (w2 == 480 && h2 == 272) || (g->bg.kind == ART_NONE && !info.has_pic), hard,
         "%s: %dx%d (background %s)", en->folder, w2, h2, g->bg.kind == ART_NONE ? "none chosen" : "chosen");
   check("entry_launch_ini", strcmp(rom, g->rel) == 0 && strcasecmp(gb, g_st.install_rel) == 0 && file_exists(full),
         hard, "%s: rom=%s gbadhoc=%s rom_on_stick=%d", en->folder, rom, gb, file_exists(full));
   rec("entry", "folder=%s game=%d", E(en->folder), gi);
   return ok;
}

/* parse "need:what:a:b" -> what, a, b (in place) */
static void split3(char *s, char **a, char **b, char **c)
{
   char *p;
   *a = s; *b = *c = NULL;
   if ((p = strchr(s, ':'))) { *p = 0; *b = p + 1; if ((p = strchr(*b, ':'))) { *p = 0; *c = p + 1; } }
}

static void task_steps_rec(const char *what)
{
   int i;
   char e[220];
   task_lock();
   for (i = 0; i < g_task.nsteps && i < MAX_STEPS; i++)
   {
      enc(e, sizeof(e), g_task.steps[i].msg);
      rec("tstep", "of=%s st=%d msg=%s", what, g_task.steps[i].st, e);
   }
   for (i = 0; i < g_task.nitems; i++)
   {
      enc(e, sizeof(e), g_task.items[i].msg);
      rec("item", "of=%s game=%d st=%d msg=%s", what, g_task.items[i].game, g_task.items[i].st, e);
   }
   task_unlock();
}

/* need:/check: WHAT.  2 = keep waiting. */
static int do_check(char *what, char *a, char *b, int hard, double el)
{
   int gi;
   if (!strcmp(what, "home"))
   {
      double lim = a ? atof(a) : 90;
      if (!ui_on_home() && el < lim) return 2;
      check("home", ui_on_home(), hard, "library after %.1f s: %d games, %d entries, install %s", el, g_ngames,
            g_nentries, g_st.found ? g_st.install : "none");
   }
   else if (!strcmp(what, "install"))
      check("install", g_st.found && (!L_install[0] || !strcasecmp(g_st.install, L_install)), hard, "found=%d %s",
            g_st.found, g_st.install);
   else if (!strcmp(what, "games") || !strcmp(what, "recognised"))
   {
      int i, r = 0, want = a ? atoi(a) : 1;
      for (i = 0; i < g_ngames; i++) r += g_games[i].m.recognised;
      check(what, (what[0] == 'g' ? g_ngames : r) >= want, hard, "games=%d recognised=%d want>=%d", g_ngames, r, want);
   }
   else if (!strcmp(what, "online"))
   {
      /* every saved XMB connection, as the app tries them; `b` more attempts if one fails */
      double lim = a ? atof(a) : 90;
      int retries = b ? atoi(b) : 2;
      if (jobs_online() == 1)
      {
         char s[64];
         jobs_net_info(s, sizeof(s));
         check("online", 1, hard, "ssid=%s secs=%.1f attempts=%d retries_used=%d", s, el, jobs_net_attempts(), L_try);
         return 1;
      }
      if (el < lim)
      {
         if (!jobs_net_busy() && jobs_online() == 0 && L_try < retries && now_s() >= L_next)
         {
            char e[96];
            jobs_net_error(e, sizeof(e));
            rec("net_retry", "try=%d err=%s", L_try + 1, e[0] ? e : "-");
            L_try++;
            L_next = now_s() + 3;
            jobs_net_retry();
         }
         return 2;
      }
      {
         char e[96];
         jobs_net_error(e, sizeof(e));
         check("online", 0, hard, "offline after %.0f s, attempts=%d: %s", el, jobs_net_attempts(), e);
      }
   }
   else if (!strcmp(what, "idle"))
   {
      double lim = a ? atof(a) : 120;
      if (jobs_busy() && el < lim) return 2;
      check("idle", !jobs_busy(), hard, "worker idle after %.1f s", el);
   }
   else if (!strcmp(what, "art") || !strcmp(what, "hero"))
   {
      gi = game_of(a);
      if (gi < 0) { check(what, 0, hard, "no game %s", a ? a : "?"); return 1; }
      if (what[0] == 'a')
         check("art", g_games[gi].ncand > 0 && g_games[gi].cand[0].cache[0], hard, "%s: fetch=%d box_candidates=%d",
               g_games[gi].stem, g_games[gi].fetch, g_games[gi].ncand);
      else
         check("hero", g_games[gi].hero_found, hard, "%s: hero_found=%d", g_games[gi].stem, g_games[gi].hero_found);
   }
   else if (!strcmp(what, "entry"))
   {
      gi = game_of(a);
      if (gi < 0) { check("entry", 0, hard, "no game %s", a ? a : "?"); return 1; }
      check_entry(gi, hard);
   }
   else if (!strcmp(what, "entries"))
   {
      int n = count_lab_entries(), want = a ? atoi(a) : 0;
      check("entries", n == want, hard, "lab entries=%d want=%d (all entries %d)", n, want, g_nentries);
   }
   else if (!strcmp(what, "allentries"))
   {
      /* every recognised game has an entry, each one checked */
      int i, have = 0, rec_n = 0;
      for (i = 0; i < g_ngames; i++)
         if (g_games[i].m.recognised)
         {
            rec_n++;
            if (g_games[i].entry >= 0) { have++; check_entry(i, hard); }
         }
      check("allentries", have == rec_n && rec_n > 0, hard, "%d of %d recognised games have an entry", have, rec_n);
   }
   else if (!strcmp(what, "free"))
   {
      unsigned kb = (unsigned)(sceKernelTotalFreeMemSize() / 1024), want = a ? (unsigned)atoi(a) : 1024;
      check("free", kb >= want, hard, "free_kb=%u want>=%u (start %u)", kb, want, L_free0_kb);
   }
   else if (!strcmp(what, "task"))
      check("task", g_task.result == RES_OK, hard, "kind=%d result=%d", g_task.kind, g_task.result);
   else
      check("unknown_check", 0, 1, "%s", what);
   return 1;
}

static int lab_token_(const char *tok, double el)
{
   char t[160], *what, *a, *b;
   int gi;
   if (!L_on)
      return 0;
   snprintf(t, sizeof(t), "%s", tok);
   if (!strncmp(t, "need:", 5) || !strncmp(t, "check:", 6))
   {
      int hard = t[0] == 'n', r;
      split3(t + (hard ? 5 : 6), &what, &a, &b);
      r = do_check(what, a, b, hard, el);
      if (r == 1 && hard && L_fails)
      {
         /* a required step failed: the rest of the script cannot mean anything */
         rec("abort", "at=%s", what);
         finish_and_leave();
      }
      return r;
   }
   if (!strncmp(t, "mem:", 4))
   {
      char m[160];
      mem_fields(m, sizeof(m));
      rec("mem", "name=%s %s", t + 4, m);
      return 1;
   }
   if (!strncmp(t, "fetch:", 6) || !strncmp(t, "make:", 5) || !strncmp(t, "remove:", 7) || !strcmp(t, "makeall"))
   {
      /* the worker task the UI's buttons start (ui.c fetch_flow, make_flow, act_make_all, remove_flow) */
      int kind = t[0] == 'f' ? TASK_FETCH : t[0] == 'r' ? TASK_REMOVE : !strcmp(t, "makeall") ? TASK_BATCH_MAKE : TASK_MAKE;
      int tries;
      split3(t, &what, &a, &b);
      tries = b ? atoi(b) : 1;
      if (tries < 1) tries = 1;
      if (L_phase == 0)
      {
         if (jobs_busy()) return el < 120 ? 2 : (check(what, 0, 1, "worker busy for 120 s"), 1);
         if (L_try > 0 && now_s() < L_next) return 2;
         gi = kind == TASK_BATCH_MAKE ? 0 : game_of(a);
         if (gi < 0) { check(what, 0, 1, "no game %s", a ? a : "?"); return 1; }
         if (kind == TASK_FETCH) jobs_fetch(gi);
         else if (kind == TASK_MAKE) jobs_make(gi, 1);
         else if (kind == TASK_REMOVE)
         {
            if (g_games[gi].entry < 0) { check("remove", 0, 1, "%s has no entry", g_games[gi].stem); return 1; }
            jobs_remove(gi);
         }
         else
         {
            static int list[MAX_GAMES];
            int i, n = 0;
            for (i = 0; i < g_ngames; i++)        /* act_make_all's choice: recognised, no entry yet */
               if (g_games[i].m.recognised && g_games[i].entry < 0) list[n++] = i;
            if (!n) { check("makeall", 0, 1, "nothing to make"); return 1; }
            jobs_batch(list, n, 1);
         }
         L_try++;
         L_phase = 1;
         L_next = now_s();
         rec("task_begin", "what=%s game=%s try=%d", what, E(a ? a : "-"), L_try);
         return 2;
      }
      if (!g_task.done)
         return now_s() - L_next < 600 ? 2 : (check(what, 0, 1, "task running for 600 s"), 1);
      {
         int res = g_task.result, ok = res == RES_OK;
         double secs = now_s() - L_next;
         task_steps_rec(what);
         if (kind == TASK_FETCH)
         {
            gi = g_task.game;
            rec("art", "game=%s try=%d res=%d box=%d hero=%d secs=%.1f", E(g_games[gi].stem), L_try, res, g_task.nbox_found,
                g_task.hero_found, secs);
            ok = res == RES_OK && g_task.nbox_found > 0;
         }
         jobs_ack();
         if (!ok && L_try < tries && (kind == TASK_FETCH) && res != RES_NOTFOUND)
         {
            /* a network or server failure: again, after a pause (5 s, 15 s, ...) */
            L_phase = 0;
            L_next = now_s() + 5.0 + 10.0 * (L_try - 1);
            return 2;
         }
         if (kind == TASK_BATCH_MAKE)
         {
            int i, bad = 0;
            for (i = 0; i < g_task.nitems; i++) bad += g_task.items[i].st == BI_BAD;
            ok = ok && !bad;
         }
         check(what, ok, 1, "%s result=%d tries=%d secs=%.1f", a ? a : "all", res, L_try, secs);
      }
      return 1;
   }
   if (!strcmp(t, "cleanup"))
   {
      /* every entry this suite made (launch.ini names a GBAdhoc under GBALAB/), and nothing else */
      char gd[32], d[PATHCAP], ini[PATHCAP + 16], rom[PATHCAP], gb[160];
      SceUID dh;
      SceIoDirent e;
      int removed = 0, failed = 0;
      if (jobs_busy()) return el < 120 ? 2 : 1;
      snprintf(gd, sizeof(gd), "%s/PSP/GAME", g_st.dev[0] ? g_st.dev : "ms0:");
      dh = sceIoDopen(gd);
      memset(&e, 0, sizeof(e));
      while (dh >= 0 && sceIoDread(dh, &e) > 0)
      {
         if (e.d_name[0] != '.' && FIO_S_ISDIR(e.d_stat.st_mode))
         {
            unsigned char *x;
            size_t n;
            snprintf(d, sizeof(d), "%s/%s", gd, e.d_name);
            snprintf(ini, sizeof(ini), "%s/launch.ini", d);
            rom[0] = gb[0] = 0;
            if (read_all(ini, &x, &n) == 0)
            {
               xw_parse_launch_ini((const char *)x, rom, sizeof(rom), gb, sizeof(gb));
               free(x);
               if (!strncasecmp(gb, "GBALAB/", 7) || strstr(gb, ":/GBALAB/") || strstr(rom, ":/GBALAB/"))
               {
                  int rc = remove_tree(d);
                  rec("removed", "folder=%s rc=%d", E(e.d_name), rc);
                  if (rc == 0) removed++; else failed++;
               }
            }
         }
         memset(&e, 0, sizeof(e));
      }
      if (dh >= 0) sceIoDclose(dh);
      model_scan_entries();
      check("cleanup", failed == 0 && count_lab_entries() == 0, 1, "removed=%d failed=%d left=%d", removed, failed,
            count_lab_entries());
      return 1;
   }
   if (!strncmp(t, "launch:", 7))
   {
      /* start the entry the way the XMB does (VSH Ms2, argv[0] = its EBOOT): its launcher reads launch.ini and
       * starts the task's GBAdhoc, whose lab harness runs the launch-check task queued right behind this one */
      char eb[PATHCAP + 16];
      entry_t *en;
      if (jobs_busy()) return el < 120 ? 2 : 1;
      gi = game_of(t + 7);
      if (gi < 0 || g_games[gi].entry < 0)
      {
         check("launch", 0, 1, "no entry for %s", t + 7);
         return 1;
      }
      en = &g_entries[g_games[gi].entry];
      snprintf(eb, sizeof(eb), "%s/EBOOT.PBP", en->dir);
      rec("launch", "game=%s folder=%s eboot=%s rom=%s gbadhoc=%s", E(g_games[gi].stem), E(en->folder), E(eb), E(en->rom), E(en->gbadhoc));
      if (L_fails)
         finish("exit_error", 1, L_fail);
      else
         finish("ok", 0, "launched");
      sceGuTerm();
      loadexec(eb);
      /* refused: the launch-check task then runs without the entry and says so */
      back_to_launcher();
   }
   return 0;
}
static int L_last_r;

int lab_token(const char *tok, double el)
{
   L_last_r = lab_token_(tok, el);
   return L_last_r;
}

int lab_token_busy(void)
{
   return L_last_r == 2;
}
#endif /* XMB_LABTEST */
