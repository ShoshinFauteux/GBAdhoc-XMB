/* netdiag.h -- "GBAdhoc XMB Net Test", the one hardware diagnostic for the
 * art-speed plan (builds/xmb-artspeed-out/PLAN.md section 2.4).
 *
 * A separate app (make XMB_NETDIAG=1 in psp/; installs to
 * PSP/GAME/GBAdhocXMBNetTest/).  No ROM scan, no menus: it connects with the
 * saved Wi-Fi connection GBAdhoc XMB last used, runs a fixed list of
 * measurements (two rounds, variants interleaved, the decisive ones first)
 * and shows a progress screen with the time left.
 *
 * WHAT IT TOUCHES.  It writes only inside its own folder: log/netdiag.log
 * (appended, one open-write-close per line, never truncated) and, for the
 * rename test, rt/ (removed again).  Downloads stay in memory.  It reads
 * ../GBAdhocXMB/net.ini for the slot.  It changes no system setting; it
 * raises the CPU clock to 333 MHz only inside the 333 MHz variants and puts
 * back the clock it found, also on HOME > Quit.  scePowerTick keeps Auto
 * Sleep (and the screen) from ending the run.
 *
 * nd_main.c: app shell (threads, log, clock, load thread, progress screen).
 * nd_tests.c: the measurements.  net.c (XMB_NETDIAG): the timed client. */
#ifndef NETDIAG_H
#define NETDIAG_H

#include <stddef.h>

#define ND_VERSION "1.0"

extern char g_dir[256];            /* this app's folder (ms0:/PSP/GAME/GBAdhocXMBNetTest) */
extern volatile int g_stop;        /* HOME > Quit: wind down */

/* log/netdiag.log: "<ms> <TYPE> key=value ..." -- one line, opened,
 * appended, closed (flushed) */
void nd_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
unsigned nd_ms(void);
void nd_sleep_ms(unsigned ms);     /* returns early on g_stop */

/* the progress screen (worker writes, UI reads) */
typedef struct
{
   const char *name;
   int est_s;
} nd_step;
void prog_step(int i);                                  /* step i of g_plan begins */
void prog_sub(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void prog_bytes(long total);                            /* bytes received so far */
void prog_done(int ok, const char *msg);                /* finished (ok) or stopped (msg says why) */

/* CPU clock: 222 / 333 MHz, 0 = put back the clock found at start */
int clock_set(int mhz);
int clock_mhz(void);
/* the UI-like load: a priority-0x20 thread burning 8 ms of every 16.7 ms frame */
void load_on(int on);
int load_is_on(void);

/* nd_tests.c */
extern const nd_step g_plan[];
extern const int g_nplan;
int tests_run(void);

#ifdef XMB_NETTEST
/* test builds: art hosts mapped to a local server (netdiag-test.ini) */
extern char g_test_http[128], g_test_https[128];
extern int g_test_quick;           /* 1 = short idle waits and spacing (development only) */
#endif

#endif
