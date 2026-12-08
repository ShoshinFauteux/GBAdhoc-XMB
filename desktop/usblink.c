/* usblink.c -- see usblink.h. */
#include "usblink.h"
#include "util.h"
#include "third_party/gbadhoc-link/tools/usblink/glh_link.h"

#include <windows.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LOG_N 60
#define PSP_VID 0x054C
#define LINK_PID 0x01CF

typedef struct
{
   char t[12];
   char text[200];
} usb_log_line;

static struct
{
   int inited;
   CRITICAL_SECTION cs;
   HWND hwnd;
   UINT msg;
   volatile LONG news;
   glh_link *l;
   unsigned short pid;
   int auto_on;
   int held;                 /* stopped by the person: no auto start until the PSP is unplugged */
   usb_seen seen;
   /* the last status the link reported, and the rates made from it */
   glh_link_status st;
   int have_st;
   ULONGLONG started_ms, prev_ms, linked_ms;
   uint64_t prev_in, prev_out;
   double kbs_up, kbs_down;
   uint32_t rtt_best;
   int last_state;
   usb_log_line log[LOG_N];
   unsigned log_n, log_head;
   char err[200];
} U;

/* ---- the core's callbacks: its threads; copy and post, never block ---------------- */

static void notify(void)
{
   if (U.hwnd && InterlockedExchange(&U.news, 1) == 0)
      PostMessageW(U.hwnd, U.msg, 0, 0);
}

static void add_log(const char *line)
{
   SYSTEMTIME t;
   usb_log_line *l;
   GetLocalTime(&t);
   EnterCriticalSection(&U.cs);
   l = &U.log[(U.log_head + U.log_n) % LOG_N];
   if (U.log_n == LOG_N)
      U.log_head = (U.log_head + 1) % LOG_N;
   else
      U.log_n++;
   snprintf(l->t, sizeof(l->t), "%02u:%02u:%02u", t.wHour, t.wMinute, t.wSecond);
   snprintf(l->text, sizeof(l->text), "%s", line);
   LeaveCriticalSection(&U.cs);
}

static void on_log(void *user, const char *line)
{
   char fixed[300];
   const char *see = strstr(line, " (see INSTALL.txt)");
   (void)user;
   /* the standalone gbadhoc-link's INSTALL.txt is not part of this app: its Install button is */
   if (see)
   {
      snprintf(fixed, sizeof(fixed), "%.*s (Install driver, in the Online tab)%s", (int)(see - line), line,
               see + strlen(" (see INSTALL.txt)"));
      line = fixed;
   }
   add_log(line);
   u_log("usb: %s", line);
   notify();
}

static void on_status(void *user, const glh_link_status *st)
{
   ULONGLONG now = GetTickCount64();
   (void)user;
   EnterCriticalSection(&U.cs);
   if (U.have_st && now > U.prev_ms && st->in_bytes >= U.prev_in && st->out_bytes >= U.prev_out)
   {
      double dt = (double)(now - U.prev_ms);
      /* bytes per ms = kB/s; a little smoothing so the readout does not flicker */
      double up = (double)(st->in_bytes - U.prev_in) / dt, down = (double)(st->out_bytes - U.prev_out) / dt;
      U.kbs_up = U.kbs_up * 0.35 + up * 0.65;
      U.kbs_down = U.kbs_down * 0.35 + down * 0.65;
   }
   if (st->state == GLH_LINK_LINKED && U.last_state != GLH_LINK_LINKED)
   {
      U.linked_ms = now;
      U.rtt_best = 0;
   }
   if (st->usb_rtt_us && (!U.rtt_best || st->usb_rtt_us < U.rtt_best))
      U.rtt_best = st->usb_rtt_us;
   U.last_state = st->state;
   U.st = *st;
   U.have_st = 1;
   U.prev_ms = now;
   U.prev_in = st->in_bytes;
   U.prev_out = st->out_bytes;
   LeaveCriticalSection(&U.cs);
   notify();
}

/* ---- lifecycle --------------------------------------------------------------------- */

void usblink_init(HWND hwnd, UINT msg)
{
   if (!U.inited)
   {
      char v[16];
      DWORD n = GetEnvironmentVariableA("XMB_USB_PID", v, sizeof(v));
      InitializeCriticalSection(&U.cs);
      U.pid = LINK_PID;
      if (n > 0 && n < sizeof(v))
         U.pid = (unsigned short)strtoul(v, NULL, 16);
      U.inited = 1;
   }
   U.hwnd = hwnd;
   U.msg = msg;
}

int usblink_running(void) { return U.l != NULL; }

int usblink_start(char *err, size_t cap)
{
   glh_link_cfg cfg;
   if (U.l)
      return 0;
   U.held = 0;
   memset(&cfg, 0, sizeof(cfg));
   cfg.vid = PSP_VID;
   cfg.pid = U.pid;
   cfg.status_ms = 1000;
   cfg.log = on_log;
   cfg.status = on_status;
   EnterCriticalSection(&U.cs);
   U.have_st = 0;
   U.kbs_up = U.kbs_down = 0;
   U.rtt_best = 0;
   U.last_state = -1;
   U.linked_ms = 0;
   U.err[0] = '\0';
   U.started_ms = GetTickCount64();
   LeaveCriticalSection(&U.cs);
   U.l = glh_link_start(&cfg);
   if (!U.l)
   {
      snprintf(U.err, sizeof(U.err), "GBAdhoc Link could not start (USB library or threads).");
      if (err && cap)
         snprintf(err, cap, "%s", U.err);
      u_log("usb: start failed");
      notify();
      return -1;
   }
   u_log("usb: link started (PSP USB id %04X:%04X)", PSP_VID, U.pid);
   notify();
   return 0;
}

void usblink_stop(void)
{
   glh_link *l = U.l;
   if (!l)
      return;
   U.l = NULL;
   U.held = 1;                  /* "Stop" stays stopped while the PSP stays plugged in */
   glh_link_stop(l);            /* joins the core's threads: no callback runs after this */
   EnterCriticalSection(&U.cs);
   U.have_st = 0;
   U.kbs_up = U.kbs_down = 0;
   U.last_state = -1;
   LeaveCriticalSection(&U.cs);
   add_log("GBAdhoc Link stopped");
   u_log("usb: link stopped");
   notify();
}

int usblink_take_news(void) { return InterlockedExchange(&U.news, 0) != 0; }

void usblink_set_auto(int on)
{
   U.auto_on = on;
   usblink_devices_changed();
}

const usb_seen *usblink_seen(void) { return &U.seen; }

void usblink_devices_changed(void)
{
   usb_seen s;
   usb_scan(&s, U.pid);
   if (memcmp(&s, &U.seen, sizeof(s)) != 0)
   {
      U.seen = s;
      notify();
   }
   if (!s.link)
      U.held = 0;                /* unplugged (or out of that mode): it starts by itself next time */
   if (U.auto_on && s.link && !U.l && !U.held)
   {
      char e[200];
      add_log("The PSP is in USB (via PC) mode: starting GBAdhoc Link");
      usblink_start(e, sizeof(e));
   }
}

/* ---- Windows' device list (SetupAPI): read only ------------------------------------ */

static unsigned pid_of(const wchar_t *ids)
{
   /* REG_MULTI_SZ of "USB\VID_054C&PID_01CF&REV_0100", "USB\VID_054C&PID_01CF" */
   for (; ids && *ids; ids += wcslen(ids) + 1)
   {
      const wchar_t *v = wcsstr(ids, L"VID_"), *p = wcsstr(ids, L"PID_");
      if (v && p && wcstoul(v + 4, NULL, 16) == PSP_VID)
         return (unsigned)wcstoul(p + 4, NULL, 16);
   }
   return 0;
}

void usb_scan(usb_seen *out, unsigned short link_pid)
{
   HDEVINFO set;
   SP_DEVINFO_DATA d;
   DWORD i;
   memset(out, 0, sizeof(*out));
   set = SetupDiGetClassDevsW(NULL, L"USB", NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
   if (set == INVALID_HANDLE_VALUE)
      return;
   d.cbSize = sizeof(d);
   for (i = 0; SetupDiEnumDeviceInfo(set, i, &d); i++)
   {
      wchar_t ids[1024], svc[64];
      unsigned pid;
      ULONG status = 0, problem = 0;
      memset(ids, 0, sizeof(ids));
      if (!SetupDiGetDeviceRegistryPropertyW(set, &d, SPDRP_HARDWAREID, NULL, (BYTE *)ids, sizeof(ids) - 4, NULL))
         continue;
      pid = pid_of(ids);
      if (!pid)
         continue;
      if (pid == link_pid)
      {
         out->link = 1;
         svc[0] = 0;
         if (SetupDiGetDeviceRegistryPropertyW(set, &d, SPDRP_SERVICE, NULL, (BYTE *)svc, sizeof(svc) - 2, NULL))
         {
            char *u = u_utf8(svc);
            snprintf(out->link_service, sizeof(out->link_service), "%s", u ? u : "");
            free(u);
         }
         if (CM_Get_DevNode_Status(&status, &problem, d.DevInst, 0) == CR_SUCCESS && (status & DN_HAS_PROBLEM))
            out->link_problem = problem;
      }
      else if (pid == 0x01C8 || pid == 0x02D2)
         out->storage++;
      else if (pid >= 0x01C9 && pid <= 0x01CB)
         out->other++;
   }
   SetupDiDestroyDeviceInfoList(set);
}

/* ---- the Online tab's view of it --------------------------------------------------- */

static const char *state_name(int running, int st)
{
   if (!running)
      return "off";
   switch (st)
   {
   case GLH_LINK_NODRIVER: return "nodriver";
   case GLH_LINK_CABLE: return "cable";
   case GLH_LINK_LINKED: return "linked";
   default: return "waiting";
   }
}

void usblink_status_json(sb *b)
{
   glh_link_status st;
   int running = U.l != NULL, have;
   double up, down;
   ULONGLONG now = GetTickCount64(), started, linked;
   uint32_t best;
   char ip[24];
   unsigned i;
   memset(&st, 0, sizeof(st));
   if (running)
      glh_link_status_get(U.l, &st);   /* the live numbers; the rates come from the callback */
   EnterCriticalSection(&U.cs);
   have = U.have_st;
   up = U.kbs_up;
   down = U.kbs_down;
   started = U.started_ms;
   linked = U.linked_ms;
   best = U.rtt_best;
   LeaveCriticalSection(&U.cs);
   {
      const uint8_t *a = (const uint8_t *)&st.lan_ip;
      if (st.lan_ip)
         snprintf(ip, sizeof(ip), "%u.%u.%u.%u", a[0], a[1], a[2], a[3]);
      else
         ip[0] = '\0';
   }
   sb_add(b, "{");
   sb_kv_bool(b, "running", running);
   sb_kv_bool(b, "auto", U.auto_on);
   sb_kv_bool(b, "held", U.held && !running);
   sb_kv_str(b, "state", state_name(running, st.state));
   sb_kv_str(b, "speed", !running || st.state < GLH_LINK_CABLE ? "" : st.speed >= 3 ? "high" : st.speed == 2 ? "full" : "low");
   sb_kv_num(b, "rttUs", st.usb_rtt_us);
   sb_kv_num(b, "rttBestUs", best);
   sb_kv_str(b, "lan", ip);
   sb_kv_num(b, "sockets", st.sockets);
   sb_kv_num(b, "upBytes", (double)st.in_bytes);
   sb_kv_num(b, "downBytes", (double)st.out_bytes);
   sb_kv_num(b, "upKBs", have && running ? (double)(long long)(up * 10 + 0.5) / 10 : 0);
   sb_kv_num(b, "downKBs", have && running ? (double)(long long)(down * 10 + 0.5) / 10 : 0);
   sb_kv_num(b, "dgUp", (double)st.dg_up);
   sb_kv_num(b, "dgDown", (double)st.dg_down);
   sb_kv_num(b, "dgFail", (double)st.dg_fail);
   sb_kv_num(b, "bad", (double)st.bad);
   sb_kv_str(b, "pspBuild", st.psp_build);
   sb_kv_str(b, "why", st.why);
   sb_kv_str(b, "err", U.err);
   sb_kv_num(b, "sinceS", running && started ? (double)((now - started) / 1000) : 0);
   sb_kv_num(b, "linkedS", running && st.state == GLH_LINK_LINKED && linked ? (double)((now - linked) / 1000) : 0);
   sb_key(b, "pid");
   sb_printf(b, "\"054C:%04X\"", U.pid);
   sb_key(b, "dev");
   sb_add(b, "{");
   sb_kv_bool(b, "link", U.seen.link);
   sb_kv_str(b, "linkDriver", U.seen.link_service);
   sb_kv_num(b, "linkProblem", U.seen.link_problem);
   sb_kv_num(b, "storage", U.seen.storage);
   sb_kv_num(b, "other", U.seen.other);
   sb_add(b, "}");
   sb_key(b, "log");
   sb_add(b, "[");
   EnterCriticalSection(&U.cs);
   for (i = 0; i < U.log_n; i++)
   {
      const usb_log_line *l = &U.log[(U.log_head + i) % LOG_N];
      if (i)
         sb_add(b, ",");
      sb_add(b, "{");
      sb_kv_str(b, "t", l->t);
      sb_kv_str(b, "text", l->text);
      sb_add(b, "}");
   }
   LeaveCriticalSection(&U.cs);
   sb_add(b, "]}");
}

void usblink_summary(char *out, size_t cap)
{
   glh_link_status st;
   if (!U.l)
   {
      snprintf(out, cap, "USB link off");
      return;
   }
   glh_link_status_get(U.l, &st);
   switch (st.state)
   {
   case GLH_LINK_LINKED:
      if (st.usb_rtt_us)
         snprintf(out, cap, "PSP in a session \xC2\xB7 cable %.1f ms", st.usb_rtt_us / 1000.0);
      else
         snprintf(out, cap, "PSP in a session");
      break;
   case GLH_LINK_CABLE: snprintf(out, cap, "PSP connected via USB"); break;
   case GLH_LINK_NODRIVER: snprintf(out, cap, "PSP found: its USB driver is missing"); break;
   default: snprintf(out, cap, "Waiting for your PSP"); break;
   }
}
