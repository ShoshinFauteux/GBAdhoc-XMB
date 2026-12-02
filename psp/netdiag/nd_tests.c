/* nd_tests.c -- the measurements of GBAdhoc XMB Net Test (PLAN.md 2.4).
 *
 * Two rounds; inside a round the decisive tests come first and variants are
 * interleaved (round 2 runs them in another order), so a run cut short still
 * holds one of everything:
 *   checks      fresh DNS per host; SO_RCVBUF/SO_SNDBUF defaults, then 32,
 *               64 and 128 KB asked for and read back; a temp file renamed
 *               into place, then onto an existing file (own folder only)
 *   box         the Fire Emblem box art (476,356 B) from libretro at the
 *               default buffer, 32 and 64 KB, and from the GitHub mirror at
 *               the default and 32 KB; each followed within 0.3 s by a
 *               connect (+HEAD) to the same host
 *   hero        a 185 KB PNG from GitHub (the pre-sized hero's size) at
 *               222/333 MHz, idle and under load; the 1.3 MB Fire Emblem
 *               master, then its decode/fit/PNG phases at 222/333 MHz, idle
 *               and under load, each followed by an idle connect pair; one
 *               GitHub box download under load
 *   conns       15 plain + 15 racing connects to libretro and 15 plain to
 *               GitHub, 1 s apart, each with a HEAD
 *   idle        both hosts connected at once after 10 s with no traffic
 *   ka          3 GitHub boxes on one keep-alive connection against 3 fresh
 *               connections, and 2 GETs in parallel
 * About 14 MB and 7-8 minutes.  Every transfer is one "T" line:
 *   T r= test= var= site= host= lport= bytes= clen= dns= conn= tls= tlsres=
 *     first= body= total= rcvbuf= sndbuf= socks= win= status= kept= cpu=
 *     load= gap= nfree= npeak= res= [extra]
 * (ms; -1 = that phase did not happen).  builds/xmb-artspeed-out/
 * netdiag_summary.py turns the log into tables. */
#include <pspkernel.h>
#include <pspnet.h>
#include <pspnet_apctl.h>
#include <psputility.h>
#include <psppower.h>
#include <pspiofilemgr.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "netdiag.h"
#include "../net.h"
#include "../art.h"
#include "../util.h"

const nd_step g_plan[] = {
   { "Connecting to Wi-Fi", 8 },
   { "Round 1 of 2: quick checks", 3 },
   { "Round 1 of 2: box art speed", 25 },
   { "Round 1 of 2: hero art", 95 },
   { "Round 1 of 2: connection tests", 75 },
   { "Round 1 of 2: idle test", 12 },
   { "Round 1 of 2: keep-alive and parallel", 15 },
   { "Round 2 of 2: quick checks", 3 },
   { "Round 2 of 2: box art speed", 25 },
   { "Round 2 of 2: hero art", 95 },
   { "Round 2 of 2: connection tests", 75 },
   { "Round 2 of 2: idle test", 12 },
   { "Round 2 of 2: keep-alive and parallel", 15 },
   { "Finishing", 2 },
};
const int g_nplan = (int)(sizeof(g_plan) / sizeof(g_plan[0]));

#define IDLE_MS      10000u       /* "after a 10 s idle" */
#define SPACING_MS   1000u        /* connect series: 1 s apart */
#define RACE_MS      1500u        /* F4: another socket after 1.5 s (~10 RTTs) */
#define MAXB         (4u << 20)
#define NCONN        15

enum { LR = 0, GH = 1 };
static const char *const SITE[2] = { "lr", "gh" };
static char g_base[2][160] = { "http://thumbnails.libretro.com", "https://raw.githubusercontent.com" };
static char g_host[2][128];               /* the host[:port] part, for the log */
static char g_dnshost[2][128];            /* the host alone, for lookups */
static char p_fe[2][400];                 /* the Fire Emblem box art on each host */
static char p_185[400], p_master[400], p_box[3][400];

static unsigned g_idle_ms = IDLE_MS, g_spacing_ms = SPACING_MS;
static volatile unsigned g_last_net;      /* the end of the last network activity */
static volatile long g_rx;                /* bytes received */
static int g_slot;                        /* the Wi-Fi connection in use */
static int g_nt, g_nfail;                 /* T lines, failed ones */
static unsigned g_t0;

static const nd_opts g_def = { 0, 0, 0, 0, 0, NULL };

/* ---- helpers ---- */

static void enc_path(char *out, size_t cap, const char *prefix, const char *plain)
{
   char e[400];
   if (net_urlencode_path(plain, e, sizeof(e)) < 0)
      e[0] = 0;
   snprintf(out, cap, "%s%s", prefix, e);
}

static void host_part(const char *base, char *hp, size_t hcap, char *h, size_t cap)
{
   const char *p = strstr(base, "://"), *e;
   size_t n;
   p = p ? p + 3 : base;
   e = strchr(p, '/');
   n = e ? (size_t)(e - p) : strlen(p);
   snprintf(hp, hcap, "%.*s", (int)n, p);
   snprintf(h, cap, "%s", hp);
   if ((e = strchr(h, ':')) != NULL)
      *(char *)e = 0;
}

static void build_paths(void)
{
   const char *lrp = "", *ghp = "";
   static const char *const box[3] = {
      "Final Fantasy VI Advance (USA).png",
      "Drill Dozer (Europe) (En,Fr,De,Es,It) (Virtual Console).png",
      "Colin McRae Rally 2.0 (Europe) (En,Fr,De).png",
   };
   char plain[300];
   int i;
#ifdef XMB_NETTEST
   if (g_test_http[0])
   {
      snprintf(g_base[LR], sizeof(g_base[LR]), "%s", g_test_http);
      lrp = "/libretro";
   }
   if (g_test_https[0])
   {
      snprintf(g_base[GH], sizeof(g_base[GH]), "%s", g_test_https);
      ghp = "/raw";
   }
   if (g_test_quick)
   {
      g_idle_ms = 2000;
      g_spacing_ms = 100;
   }
#endif
   for (i = 0; i < 2; i++)
      host_part(g_base[i], g_host[i], sizeof(g_host[i]), g_dnshost[i], sizeof(g_dnshost[i]));
   enc_path(p_fe[LR], sizeof(p_fe[LR]), lrp,
            "/Nintendo - Game Boy Advance/Named_Boxarts/Fire Emblem - The Sacred Stones (USA) (Virtual Console).png");
   enc_path(p_fe[GH], sizeof(p_fe[GH]), ghp,
            "/libretro-thumbnails/Nintendo_-_Game_Boy_Advance/master/Named_Boxarts/"
            "Fire Emblem - The Sacred Stones (USA) (Virtual Console).png");
   /* 185,083 B: the size of a pre-sized 480x272 hero (F1), on the same host */
   enc_path(p_185, sizeof(p_185), ghp,
            "/libretro-thumbnails/Nintendo_-_Game_Boy_Advance/master/Named_Boxarts/"
            "Contra Advance - The Alien Wars EX (Europe) (Virtual Console).png");
   enc_path(p_master, sizeof(p_master), ghp,
            "/ShoshinFauteux/GBAdhoc-heroart/main/masters/Fire Emblem - The Sacred Stones (USA, Australia).png");
   for (i = 0; i < 3; i++)
   {
      snprintf(plain, sizeof(plain), "/libretro-thumbnails/Nintendo_-_Game_Boy_Advance/master/Named_Boxarts/%s", box[i]);
      enc_path(p_box[i], sizeof(p_box[i]), ghp, plain);
   }
}

typedef struct
{
   nd_times t;
   int rc, cpu, load, gap;
   unsigned t_start, t_end;
   unsigned char *body;
   size_t blen;
} meas;

static void meas_init(meas *m)
{
   memset(m, 0, sizeof(*m));
   nd_times_init(&m->t);
   m->gap = -1;
   m->cpu = clock_mhz();
   m->load = load_is_on();
   m->t_start = nd_ms();
}

static void meas_end(meas *m)
{
   m->t_end = nd_ms();
   m->t.total_ms = (int)(m->t_end - m->t_start);
   g_last_net = m->t_end;
   g_rx += m->t.bytes;
   prog_bytes(g_rx);
}

/* one fresh connection, one request (head: HEAD), closed */
static void run_get(meas *m, int site, const char *path, int head, const nd_opts *o0, int keep_body)
{
   char url[600];
   nd_opts o = *o0;
   nd_conn *c;
   meas_init(m);
   o.cancel = &g_stop;
   snprintf(url, sizeof(url), "%s%s", g_base[site], path);
   c = nd_new(url, &o);
   if (!c)
   {
      m->rc = NET_E_NOMEM;
      snprintf(m->t.step, sizeof(m->t.step), "memory");
   }
   else
   {
      m->rc = nd_open(c, &m->t);
      if (m->rc == NET_OK)
         m->rc = nd_request(c, NULL, head, 0, MAXB, keep_body ? &m->body : NULL, &m->blen, &m->t);
      nd_free(c);
   }
   meas_end(m);
}

static void log_t(int r, const char *test, const char *var, int site, const meas *m, const char *extra)
{
   const nd_times *t = &m->t;
   SceNetMallocStat ms;
   char res[64];
   int nf = -1, np = -1;
   if (sceNetGetMallocStat(&ms) >= 0)
   {
      nf = ms.free;
      np = ms.maximum;
   }
   if (m->rc == NET_OK && t->status == 200)
      snprintf(res, sizeof(res), "ok");
   else if (m->rc == NET_OK)
      snprintf(res, sizeof(res), "http:%d", t->status);
   else
      snprintf(res, sizeof(res), "fail:%s:%d:rc%d", t->step[0] ? t->step : "-", t->code, m->rc);
   g_nt++;
   if (strcmp(res, "ok") != 0)
      g_nfail++;
   nd_log("T r=%d test=%s var=%s site=%s host=%s lport=%d bytes=%ld clen=%ld dns=%d conn=%d tls=%d tlsres=%d "
          "first=%d body=%d total=%d rcvbuf=%d sndbuf=%d socks=%d win=%d status=%d kept=%d cpu=%d load=%d gap=%d "
          "nfree=%d npeak=%d res=%s%s%s",
          r + 1, test, var, SITE[site], g_host[site], t->lport, t->bytes, t->clen, t->dns_ms, t->conn_ms, t->tls_ms,
          t->tls_resumed, t->first_ms, t->body_ms, t->total_ms, t->rcvbuf, t->sndbuf, t->socks, t->win, t->status,
          t->kept, m->cpu, m->load, m->gap, nf, np, res, extra && extra[0] ? " " : "", extra ? extra : "");
}

/* ---- environment ---- */

static void env_log(void)
{
   int ps = -1;
   SceUID d = sceIoDopen("ef0:/");
   int ef0 = d >= 0;
   if (d >= 0)
      sceIoDclose(d);
   sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_WLAN_POWERSAVE, &ps);
   nd_log("ENV fw=0x%08X model=%s cpu=%d bus=%d ac=%d batt_pct=%d wlan_ps_setting=%d mem_free_kb=%u mem_block_kb=%u",
          (unsigned)sceKernelDevkitVersion(), ef0 ? "go(ef0)" : "not-go(no-ef0)", scePowerGetCpuClockFrequencyInt(),
          scePowerGetBusClockFrequencyInt(), scePowerIsPowerOnline(), scePowerGetBatteryLifePercent(), ps,
          (unsigned)(sceKernelTotalFreeMemSize() / 1024), (unsigned)(sceKernelMaxFreeMemSize() / 1024));
}

static void info_str(int code, char *out, size_t cap)
{
   union SceNetApctlInfo in;
   memset(&in, 0, sizeof(in));
   out[0] = 0;
   if (sceNetApctlGetInfo(code, &in) < 0)
      return;
   if (code == PSP_NET_APCTL_INFO_SSID)
      snprintf(out, cap, "%.*s", (int)sizeof(in.ssid), in.ssid);
   else
      snprintf(out, cap, "%.15s", in.ip);   /* ip, gateway and DNS share the layout */
}

static int info_u8(int code)
{
   union SceNetApctlInfo in;
   memset(&in, 0, sizeof(in));
   if (sceNetApctlGetInfo(code, &in) < 0)
      return -1;
   if (code == PSP_NET_APCTL_INFO_STRENGTH)
      return in.strength;
   if (code == PSP_NET_APCTL_INFO_CHANNEL)
      return in.channel;
   if (code == PSP_NET_APCTL_INFO_POWER_SAVE)
      return in.powerSave;
   if (code == PSP_NET_APCTL_INFO_SECURITY_TYPE)
      return (int)in.securityType;
   return -1;
}

/* the live link: WLAN power save as the link runs it, signal, channel */
static void link_log(const char *when)
{
   char ssid[40], ip[16], gw[16], d1[16], d2[16];
   int ps = -1, st = -1;
   SceNetMallocStat ms;
   memset(&ms, 0xFF, sizeof(ms));
   info_str(PSP_NET_APCTL_INFO_SSID, ssid, sizeof(ssid));
   info_str(PSP_NET_APCTL_INFO_IP, ip, sizeof(ip));
   info_str(PSP_NET_APCTL_INFO_GATEWAY, gw, sizeof(gw));
   info_str(PSP_NET_APCTL_INFO_PRIMDNS, d1, sizeof(d1));
   info_str(PSP_NET_APCTL_INFO_SECDNS, d2, sizeof(d2));
   sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_WLAN_POWERSAVE, &ps);
   sceNetApctlGetState(&st);
   sceNetGetMallocStat(&ms);
   nd_log("NET when=%s state=%d slot=%d ssid=\"%s\" ip=%s gw=%s dns1=%s dns2=%s strength=%d channel=%d ps_live=%d "
          "ps_setting=%d security=%d cpu=%d npool=%d nfree=%d npeak=%d",
          when, st, g_slot, ssid, ip, gw, d1, d2, info_u8(PSP_NET_APCTL_INFO_STRENGTH),
          info_u8(PSP_NET_APCTL_INFO_CHANNEL), info_u8(PSP_NET_APCTL_INFO_POWER_SAVE), ps,
          info_u8(PSP_NET_APCTL_INFO_SECURITY_TYPE), clock_mhz(), ms.pool, ms.free, ms.maximum);
}

/* ---- Wi-Fi: the slot GBAdhoc XMB saved (its net.ini), then the others ---- */

static void trace_log(const char *msg)
{
   nd_log("net| %s", msg);
}

static int saved_slot(char *from, size_t cap)
{
   char p[3][320], parent[256], v[16], *s;
   int i;
   snprintf(parent, sizeof(parent), "%s", g_dir);
   if ((s = strrchr(parent, '/')) != NULL)
      *s = 0;
   snprintf(p[0], sizeof(p[0]), "%s/GBAdhocXMB/net.ini", parent);
   snprintf(p[1], sizeof(p[1]), "ms0:/PSP/GAME/GBAdhocXMB/net.ini");
   snprintf(p[2], sizeof(p[2]), "ef0:/PSP/GAME/GBAdhocXMB/net.ini");
   for (i = 0; i < 3; i++)
   {
      unsigned char *d;
      size_t n;
      if (read_all(p[i], &d, &n) != 0)
         continue;
      if (ini_get((const char *)d, "slot", v, sizeof(v)) == 0 && atoi(v) > 0 && atoi(v) <= 10)
      {
         snprintf(from, cap, "%s", p[i]);
         free(d);
         return atoi(v);
      }
      free(d);
   }
   snprintf(from, cap, "none");
   return 0;
}

static int wifi_up(void)
{
   int slots[10], n, i, saved;
   unsigned code;
   char from[320], name[48], m[200];
   if (net_init() != NET_OK)
   {
      const char *step = net_last_error(&code);
      nd_log("WIFI init_failed step=\"%s\" code=0x%08X", step, code);
      snprintf(m, sizeof(m), "The network could not start (%s 0x%08X).", step, code);
      prog_done(0, m);
      return -1;
   }
   n = net_profiles(slots, 10);
   saved = saved_slot(from, sizeof(from));
   nd_log("WIFI profiles=%d saved_slot=%d from=%s switch=%d", n, saved, from, net_wlan_switch());
   if (n == 0)
   {
      prog_done(0, "No saved Wi-Fi connection in the PSP's Network Settings.");
      return -1;
   }
   for (i = 1; i < n; i++)
      if (slots[i] == saved)
      {
         memmove(slots + 1, slots, sizeof(int) * (size_t)i);
         slots[0] = saved;
         break;
      }
   net_trace = trace_log;
   for (i = 0; i < n && !g_stop; i++)
   {
      unsigned t0 = nd_ms();
      int rc;
      net_profile_name(slots[i], name, sizeof(name));
      prog_sub("Connection %d \"%s\"", slots[i], name);
      nd_log("WIFI try slot=%d name=\"%s\"", slots[i], name);
      rc = net_connect(slots[i], &g_stop);
      if (rc == NET_OK)
      {
         g_slot = slots[i];
         nd_log("WIFI online slot=%d name=\"%s\" ms=%u", slots[i], name, nd_ms() - t0);
         net_trace = NULL;
         return 0;
      }
      {
         const char *step = net_last_error(&code);
         nd_log("WIFI failed slot=%d rc=%d step=\"%s\" code=0x%08X apctl_err=0x%08X ms=%u", slots[i], rc, step, code,
                net_apctl_error(), nd_ms() - t0);
      }
      net_apctl_reset();
   }
   net_trace = NULL;
   prog_done(0, "Could not connect to Wi-Fi with the saved connections.");
   return -1;
}

/* Wi-Fi dropped since the last step: reconnect once with the same slot */
static int ensure_online(void)
{
   unsigned t0;
   int rc;
   if (net_state() == NET_ONLINE)
      return 0;
   nd_log("WIFI dropped state=%d: reconnecting slot=%d", net_state(), g_slot);
   t0 = nd_ms();
   net_trace = trace_log;
   rc = net_connect(g_slot, &g_stop);
   net_trace = NULL;
   nd_log("WIFI reconnect rc=%d ms=%u", rc, nd_ms() - t0);
   if (rc == NET_OK)
   {
      link_log("reconnected");
      return 0;
   }
   return -1;
}

/* ---- checks ---- */

static int write_raw(const char *p, const char *s)
{
   SceUID fd = sceIoOpen(p, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
   int n;
   if (fd < 0)
      return fd;
   n = sceIoWrite(fd, s, strlen(s));
   sceIoClose(fd);
   return n;
}

static const char *content_of(const char *p)
{
   unsigned char *d;
   size_t n;
   const char *r = "missing";
   if (read_all(p, &d, &n) != 0)
      return r;
   if (n >= 9 && memcmp(d, "netdiag A", 9) == 0)
      r = "A";
   else if (n >= 9 && memcmp(d, "netdiag B", 9) == 0)
      r = "B";
   else
      r = "other";
   free(d);
   return r;
}

/* B6: does sceIoRename put a temp file into place, and what does it do
 * when the target already exists?  Only in <app>/rt/, removed afterwards. */
static void rename_test(int r)
{
   char dir[300], a[320], ta[320], tb[320];
   unsigned t0;
   int w, rc;
   snprintf(dir, sizeof(dir), "%s/rt", g_dir);
   mkdirs(dir);
   snprintf(a, sizeof(a), "%s/a.png", dir);
   snprintf(ta, sizeof(ta), "%s/a.xmbtmp", dir);
   snprintf(tb, sizeof(tb), "%s/b.xmbtmp", dir);
   sceIoRemove(a);
   sceIoRemove(ta);
   sceIoRemove(tb);
   w = write_raw(ta, "netdiag A\n");
   t0 = nd_ms();
   rc = sceIoRename(ta, a);
   nd_log("REN r=%d test=into write=%d rc=0x%08X ms=%u dst=%s src_left=%d", r + 1, w, (unsigned)rc, nd_ms() - t0,
          content_of(a), file_exists(ta));
   w = write_raw(tb, "netdiag B\n");
   t0 = nd_ms();
   rc = sceIoRename(tb, a);
   nd_log("REN r=%d test=onto write=%d rc=0x%08X ms=%u dst=%s src_left=%d", r + 1, w, (unsigned)rc, nd_ms() - t0,
          content_of(a), file_exists(tb));
   sceIoRemove(a);
   sceIoRemove(ta);
   sceIoRemove(tb);
   rc = sceIoRmdir(dir);
   nd_log("REN r=%d test=cleanup rmdir=0x%08X left=%d", r + 1, (unsigned)rc, dir_exists(dir));
}

static void checks(int r)
{
   static const int sizes[4] = { 0, 32768, 65536, 131072 };
   int i;
   link_log(r ? "round2" : "round1");
   for (i = 0; i < 2 && !g_stop; i++)
   {
      unsigned ms;
      const char *via;
      int fwrc, rc;
      char ip[20];
      prog_sub("Name lookup: %s", g_dnshost[i]);
      rc = nd_dns_fresh(g_dnshost[i], &ms, &via, &fwrc, ip, sizeof(ip));
      nd_log("DNS r=%d site=%s host=%s ms=%u via=%s fwrc=0x%08X ip=%s rc=%d", r + 1, SITE[i], g_dnshost[i], ms, via,
             (unsigned)fwrc, ip[0] ? ip : "-", rc);
   }
   prog_sub("Socket buffers");
   for (i = 0; i < 4 && !g_stop; i++)
   {
      nd_bufprobe p;
      int rc = nd_buf_probe(sizes[i], &p);
      nd_log("BUF r=%d set=%d rc=%d rcv_def=%d snd_def=%d rcv_rc=%d rcv=%d rcv_errno=%d snd_rc=%d snd=%d snd_errno=%d",
             r + 1, sizes[i], rc, p.rcv_def, p.snd_def, p.rcv_rc, p.rcv, p.rcv_errno, p.snd_rc, p.snd, p.snd_errno);
   }
   prog_sub("File rename in this app's folder");
   rename_test(r);
}

/* ---- connect + HEAD, right after a download / after an idle ---- */

static void idle_pair(int r, const char *why)
{
   meas a, b;
   nd_conn *ca, *cb;
   char ua[600], ub[600], extra[64];
   nd_opts o = g_def;
   unsigned want = g_last_net + g_idle_ms, idle;
   int pa = 0, pb = 0;
   if ((int)(want - nd_ms()) > 0)
   {
      prog_sub("10 s with the network quiet, then both hosts at once");
      nd_sleep_ms(want - nd_ms());
   }
   if (g_stop)
      return;
   idle = nd_ms() - g_last_net;
   o.cancel = &g_stop;
   snprintf(ua, sizeof(ua), "%s%s", g_base[LR], p_fe[LR]);
   snprintf(ub, sizeof(ub), "%s%s", g_base[GH], p_fe[GH]);
   meas_init(&a);
   meas_init(&b);
   ca = nd_new(ua, &o);
   cb = nd_new(ub, &o);
   if (!ca || !cb)
   {
      nd_free(ca);
      nd_free(cb);
      nd_log("T r=%d test=conn var=idle res=fail:memory", r + 1);
      return;
   }
   /* both SYNs leave together; each one's connect time is its own */
   if ((a.rc = nd_resolve(ca, &a.t)) == NET_OK)
      a.rc = nd_connect_start(ca, &a.t);
   if ((b.rc = nd_resolve(cb, &b.t)) == NET_OK)
      b.rc = nd_connect_start(cb, &b.t);
   pa = a.rc == NET_OK ? 0 : a.rc;
   pb = b.rc == NET_OK ? 0 : b.rc;
   while (pa == 0 || pb == 0)
   {
      if (pa == 0)
         pa = nd_connect_poll(ca, &a.t, 5);
      if (pb == 0)
         pb = nd_connect_poll(cb, &b.t, 5);
   }
   a.rc = pa == 1 ? NET_OK : pa;
   b.rc = pb == 1 ? NET_OK : pb;
   if (a.rc == NET_OK)
      a.rc = nd_request(ca, NULL, 1, 0, MAXB, NULL, NULL, &a.t);
   meas_end(&a);
   nd_free(ca);
   if (b.rc == NET_OK && (b.rc = nd_tls(cb, &b.t)) == NET_OK)
      b.rc = nd_request(cb, NULL, 1, 0, MAXB, NULL, NULL, &b.t);
   meas_end(&b);
   nd_free(cb);
   snprintf(extra, sizeof(extra), "idle_ms=%u why=%s", idle, why);
   log_t(r, "conn", "idle", LR, &a, extra);
   log_t(r, "conn", "idle", GH, &b, extra);
}

/* a download, then within 0.3 s a fresh connect + HEAD to the same host
 * (the owner's 10 s connect timeout came 0.25 s after a close) */
static void get_then_connect(int r, const char *test, const char *var, int site, const char *path, const nd_opts *o,
                             const char *extra)
{
   meas m, a;
   run_get(&m, site, path, 0, o, 0);
   {
      unsigned gap0 = nd_ms();
      run_get(&a, site, p_fe[site], 1, &g_def, 0);
      a.gap = (int)(gap0 - m.t_end);
   }
   log_t(r, test, var, site, &m, extra);
   log_t(r, "conn", "afterdl", site, &a, NULL);
}

/* ---- the tests ---- */

static void t_box(int r)
{
   static const struct { int site, buf; const char *var, *what; } V[5] = {
      { LR, 0, "lr-def", "libretro, default buffer" },
      { GH, 0, "gh-def", "GitHub mirror, default buffer" },
      { LR, 32768, "lr-32k", "libretro, 32 KB buffer" },
      { GH, 32768, "gh-32k", "GitHub mirror, 32 KB buffer" },
      { LR, 65536, "lr-64k", "libretro, 64 KB buffer" },
   };
   int k;
   for (k = 0; k < 5 && !g_stop; k++)
   {
      int i = r == 0 ? k : 4 - k;
      nd_opts o = g_def;
      o.rcvbuf = V[i].buf;
      prog_sub("Fire Emblem box art (%d of 5): %s", k + 1, V[i].what);
      get_then_connect(r, "box", V[i].var, V[i].site, p_fe[V[i].site], &o, NULL);
      nd_sleep_ms(300);
   }
}

static unsigned be32(const unsigned char *p)
{
   return (unsigned)p[0] << 24 | (unsigned)p[1] << 16 | (unsigned)p[2] << 8 | p[3];
}

static void t_hero(int r)
{
   static const struct { int mhz, load; const char *var; } HV[4] = {
      { 222, 0, "222-idle" }, { 333, 0, "333-idle" }, { 222, 1, "222-load" }, { 333, 1, "333-load" },
   };
   meas m;
   int k;
   unsigned char *master = NULL;
   size_t mlen = 0;
   /* the pre-sized hero's 185 KB, as F1 would fetch it */
   for (k = 0; k < 4 && !g_stop; k++)
   {
      int i = (k + 2 * r) % 4;
      char extra[48];
      unsigned w = 0, h = 0;
      prog_sub("185 KB file from GitHub at %d MHz%s", HV[i].mhz, HV[i].load ? " with a busy CPU" : "");
      clock_set(HV[i].mhz);
      load_on(HV[i].load);
      run_get(&m, GH, p_185, 0, &g_def, 1);
      load_on(0);
      clock_set(0);
      if (m.body && m.blen >= 24 && memcmp(m.body, "\x89PNG", 4) == 0)
      {
         w = be32(m.body + 16);
         h = be32(m.body + 20);
      }
      snprintf(extra, sizeof(extra), "dims=%ux%u", w, h);
      log_t(r, "hero185", HV[i].var, GH, &m, extra);
      free(m.body);
      nd_sleep_ms(300);
   }
   if (g_stop)
      return;
   /* the master, then the app's own decode / fit / PNG on it */
   prog_sub("Fire Emblem hero master (1.3 MB) from GitHub");
   clock_set(222);
   run_get(&m, GH, p_master, 0, &g_def, 1);
   clock_set(0);
   log_t(r, "master", "222-idle", GH, &m, NULL);
   master = m.body;
   mlen = m.blen;
   for (k = 0; k < 4 && !g_stop && master; k++)
   {
      int i = (k + r) % 4, lr, fr = -9, pr = -9;
      image src = { 0 }, out = { 0 };
      unsigned char *png = NULL;
      size_t plen = 0;
      unsigned t0, t1, t2, t3;
      long heap0 = (long)mallinfo().uordblks;
      prog_sub("Resizing the hero at %d MHz%s", HV[i].mhz, HV[i].load ? " with a busy CPU" : "");
      clock_set(HV[i].mhz);
      load_on(HV[i].load);
      t0 = nd_ms();
      lr = img_load_mem(master, mlen, &src);
      t1 = nd_ms();
      if (lr == 0)
         fr = img_fit(&src, 480, 272, 1, &out);
      t2 = nd_ms();
      if (fr == 0)
         pr = img_png(&out, &png, &plen);
      t3 = nd_ms();
      load_on(0);
      clock_set(0);
      nd_log("PH r=%d var=%s cpu=%d load=%d decode=%u fit=%u png=%u total=%u w=%d h=%d out_bytes=%u rc=%d,%d,%d "
             "heap_kb=%ld",
             r + 1, HV[i].var, HV[i].mhz, HV[i].load, t1 - t0, t2 - t1, t3 - t2, t3 - t0, src.w, src.h,
             (unsigned)plen, lr, fr, pr, heap0 / 1024);
      free(png);
      img_free(&out);
      img_free(&src);
      idle_pair(r, HV[i].var);
   }
   free(master);
   if (g_stop)
      return;
   /* one GitHub box download while the CPU is busy */
   prog_sub("Box art from GitHub with a busy CPU");
   clock_set(222);
   load_on(1);
   run_get(&m, GH, p_fe[GH], 0, &g_def, 0);
   load_on(0);
   clock_set(0);
   log_t(r, "box", "gh-def-load", GH, &m, NULL);
}

static void t_conns(int r)
{
   int i, k, n = 0;
   for (i = 0; i < NCONN && !g_stop; i++)
      for (k = 0; k < 3 && !g_stop; k++)
      {
         int kind = (i + k + r) % 3, site = kind == 2 ? GH : LR;
         nd_opts o = g_def;
         meas m;
         if (kind == 1)
            o.race_ms = RACE_MS;
         prog_sub("Connection %d of %d: %s, %s", ++n, NCONN * 3, site == GH ? "GitHub" : "libretro",
                  kind == 1 ? "racing" : "plain");
         run_get(&m, site, p_fe[site], 1, &o, 0);
         log_t(r, "conn", kind == 1 ? "race" : "plain", site, &m, NULL);
         nd_sleep_ms(g_spacing_ms);
      }
}

static void t_idle(int r)
{
   idle_pair(r, "explicit");
}

static void ka_set(int r)
{
   meas m[3];
   nd_conn *c = NULL;
   char url[600], var[16];
   nd_opts o = g_def;
   int j, opened = 0;
   prog_sub("3 box arts from GitHub on one connection");
   o.cancel = &g_stop;
   for (j = 0; j < 3 && !g_stop; j++)
   {
      meas_init(&m[j]);
      if (!c)
      {
         snprintf(url, sizeof(url), "%s%s", g_base[GH], p_box[j]);
         if (!(c = nd_new(url, &o)))
         {
            m[j].rc = NET_E_NOMEM;
            meas_end(&m[j]);
            break;
         }
         m[j].rc = nd_open(c, &m[j].t);
         opened = j;
      }
      else
      {
         /* the same connection: no dns/connect/tls (-1); its port and buffers */
         m[j].t.lport = m[opened].t.lport;
         m[j].t.rcvbuf = m[opened].t.rcvbuf;
         m[j].t.sndbuf = m[opened].t.sndbuf;
         m[j].t.socks = 0;
      }
      if (m[j].rc == NET_OK)
         m[j].rc = nd_request(c, p_box[j], 0, j < 2, MAXB, NULL, NULL, &m[j].t);
      meas_end(&m[j]);
      snprintf(var, sizeof(var), "ka%d", j + 1);
      if (!nd_reusable(c))
      {
         /* the server closed it (or it failed): the next one starts over */
         nd_free(c);
         c = NULL;
      }
      log_t(r, "ka", var, GH, &m[j], j < 2 && !c ? "reopen_next=1" : NULL);
   }
   nd_free(c);
}

static void fresh_set(int r)
{
   int j;
   char var[16];
   prog_sub("3 box arts from GitHub, a new connection each");
   for (j = 0; j < 3 && !g_stop; j++)
   {
      meas m;
      run_get(&m, GH, p_box[j], 0, &g_def, 0);
      snprintf(var, sizeof(var), "fresh%d", j + 1);
      log_t(r, "ka", var, GH, &m, NULL);
   }
}

typedef struct
{
   int j;
   SceUID go;
   meas m;
} par_arg;

static int par_thread(SceSize a, void *argp)
{
   par_arg *p = *(par_arg **)argp;
   (void)a;
   sceKernelWaitSema(p->go, 1, NULL);
   run_get(&p->m, GH, p_box[p->j], 0, &g_def, 0);
   return 0;
}

static void par_set(int r)
{
   static par_arg pa[2];
   SceUID go = sceKernelCreateSema("ndgo", 0, 0, 2, NULL), th[2];
   unsigned t0, wall;
   int j;
   char extra[48];
   prog_sub("2 box arts from GitHub at the same time");
   for (j = 0; j < 2; j++)
   {
      par_arg *p = &pa[j];
      memset(p, 0, sizeof(*p));
      p->j = j;
      p->go = go;
      th[j] = sceKernelCreateThread("ndpar", par_thread, 0x30, 128 * 1024, PSP_THREAD_ATTR_USER, NULL);
      if (th[j] >= 0)
         sceKernelStartThread(th[j], sizeof(p), &p);
   }
   t0 = nd_ms();
   sceKernelSignalSema(go, 2);
   for (j = 0; j < 2; j++)
      if (th[j] >= 0)
      {
         SceUInt tmo = 120u * 1000000u;
         sceKernelWaitThreadEnd(th[j], &tmo);
         sceKernelDeleteThread(th[j]);
      }
   wall = nd_ms() - t0;
   sceKernelDeleteSema(go);
   snprintf(extra, sizeof(extra), "par_wall=%u", wall);
   log_t(r, "ka", "par1", GH, &pa[0].m, extra);
   log_t(r, "ka", "par2", GH, &pa[1].m, extra);
}

static void t_ka(int r)
{
   if (r == 0)
   {
      ka_set(r);
      fresh_set(r);
   }
   else
   {
      fresh_set(r);
      ka_set(r);
   }
   if (!g_stop)
      par_set(r);
}

/* ---- the run ---- */

int tests_run(void)
{
   static void (*const T[6])(int) = { checks, t_box, t_hero, t_conns, t_idle, t_ka };
   int r, i, est = 0;
   char m[160];
   g_t0 = nd_ms();
   build_paths();
   env_log();
   for (i = 0; i < g_nplan; i++)
      est += g_plan[i].est_s;
   nd_log("PLAN steps=%d est_s=%d est_mb=14 idle_ms=%u spacing_ms=%u race_ms=%u lr=%s gh=%s", g_nplan, est, g_idle_ms,
          g_spacing_ms, RACE_MS, g_base[LR], g_base[GH]);
   prog_step(0);
   if (wifi_up() != 0)
   {
      nd_log("SUM ok=0 why=wifi wall_ms=%u", nd_ms() - g_t0);
      return 0;
   }
   link_log("online");
   g_last_net = nd_ms();
   for (r = 0; r < 2 && !g_stop; r++)
      for (i = 0; i < 6 && !g_stop; i++)
      {
         if (ensure_online() != 0)
         {
            nd_log("SUM ok=0 why=wifi_lost round=%d step=%d rx_bytes=%ld wall_ms=%u tlines=%d fails=%d", r + 1, i,
                   g_rx, nd_ms() - g_t0, g_nt, g_nfail);
            prog_done(0, "The Wi-Fi connection was lost and did not come back.");
            return 0;
         }
         prog_step(1 + r * 6 + i);
         T[i](r);
      }
   if (g_stop)
   {
      nd_log("SUM ok=0 why=quit rx_bytes=%ld wall_ms=%u tlines=%d fails=%d", g_rx, nd_ms() - g_t0, g_nt, g_nfail);
      return 0;
   }
   prog_step(g_nplan - 1);
   link_log("end");
   clock_set(0);
   nd_log("SUM ok=1 rounds=2 rx_bytes=%ld wall_ms=%u tlines=%d fails=%d cpu=%d", g_rx, nd_ms() - g_t0, g_nt, g_nfail,
          clock_mhz());
   net_disconnect();
   snprintf(m, sizeof(m), "%.1f MB downloaded, %d of %d measurements answered.", (double)g_rx / (1024.0 * 1024.0),
            g_nt - g_nfail, g_nt);
   prog_done(1, m);
   nd_log("DONE");
   return 1;
}
