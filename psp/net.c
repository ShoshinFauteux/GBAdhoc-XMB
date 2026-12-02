/* net.c -- see net.h.  Wi-Fi bring-up after psp/mgift_net.c (proven on
 * hardware), then a small HTTP/1.1 GET client over raw sceNetInet sockets,
 * with mbedTLS 2.28 for https://. */
#include "net.h"

#include <pspkernel.h>
#include <pspnet.h>
#include <pspnet_apctl.h>
#include <pspnet_inet.h>
#include <pspnet_resolver.h>
#include <pspwlan.h>
#include <psputility.h>
#include <psputility_netmodules.h>
#include <psprtc.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <malloc.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#include <mbedtls/ssl.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/x509_crt.h>
#include <mbedtls/sha256.h>
#include <mbedtls/error.h>
#include <mbedtls/net_sockets.h>   /* MBEDTLS_ERR_NET_* codes only */

#include "net_ca.h"

#define NET_POOL        (128 * 1024)
#define NET_PRIO        0x2A
#define NET_STACK       4096
#define APCTL_STACK     0x1400
#define APCTL_PRIO      0x30
/* GBAdhoc's own Wi-Fi budget (online_psp.c: mgnet_wifi_up(.., 30 s)); was
 * 20 s here, short for a phone hotspot that has to wake up first */
#define CONNECT_WAIT_US (30u * 1000000u)
/* apctl may give up by itself before then (its scan missed the hotspot):
 * connect again while at least this much budget is left */
#define RECONNECT_MIN_LEFT_US (8u * 1000000u)

#define TCP_CONNECT_MS  10000u   /* SYN to established (first try) */
#define IO_IDLE_MS      15000u   /* no byte for this long = timeout (first try) */
#define SLICE_MS        250u     /* cancel is polled this often */
#define DNS_TIMEOUT_S   5
#define DNS_RETRY       2

#define PSO_SOL_SOCKET  0xffff
#define PSO_NBIO        0x1009
#define PSO_ERROR       0x1007
#define PSO_RCVBUF      0x1002
#define PERR_EAGAIN     11
#define PERR_EINPROGRESS 119

/* ---- bring-up ------------------------------------------------------------ */

enum { ST_DOWN, ST_MOD_COMMON, ST_MOD_INET, ST_NET, ST_INET, ST_RESOLVER, ST_APCTL };
static int g_progress = ST_DOWN;
/* the last failing step and its firmware code, for the screen and the log */
static const char *volatile g_err_step = "";
static volatile unsigned g_err_code;

static unsigned now_ms(void)
{
   return (unsigned)(sceKernelGetSystemTimeWide() / 1000);
}

static int fail(int rc, const char *step, unsigned code)
{
   g_err_step = step;
   g_err_code = code;
   return rc;
}

const char *net_last_error(unsigned *code)
{
   if (code) *code = g_err_code;
   return g_err_step;
}

int net_wlan_switch(void)
{
   return sceWlanGetSwitchState() != 0;
}

/* The switch read is advisory. On the owner's PSP Go (2026-11-08) it read 0
 * about 0.4 s after the network modules loaded, with the switch on, and a
 * one-shot check refused to try. Wait for it after net_init, then let apctl
 * decide: a switch that is really off fails the connect with 0x80410A06. */
int net_wlan_switch_wait(unsigned max_ms, volatile int *cancel)
{
   unsigned t0 = (unsigned)sceKernelGetSystemTimeLow();
   for (;;)
   {
      if (sceWlanGetSwitchState() != 0)
         return 1;
      if (cancel && *cancel)
         return 0;
      if ((unsigned)sceKernelGetSystemTimeLow() - t0 >= max_ms * 1000u)
         return 0;
      sceKernelDelayThread(100 * 1000);
   }
}

/* ---- the apctl handler ----
 * It runs on apctl's own thread, so it only stores numbers (GBAdhoc's rule
 * for library-thread callbacks).  Polling the state alone never sees the
 * firmware's error code: a failed join reads as "back to DISCONNECTED", and
 * the code the network dialog shows (0x80410A0B) was invisible to us. */
static volatile unsigned g_ap_err;      /* last EVENT_ERROR code since connect */
static volatile int g_ap_err_state;     /* the state it failed from */
static volatile int g_ap_events;        /* events seen since connect (any) */
static int g_ap_handler = -1;

static void apctl_handler(int old_st, int new_st, int event, int error, void *arg)
{
   (void)new_st; (void)arg;
   g_ap_events++;
   if (event == PSP_NET_APCTL_EVENT_ERROR && error)
   {
      g_ap_err = (unsigned)error;
      g_ap_err_state = old_st;
   }
}

static int apctl_up(void)
{
   int rc = sceNetApctlInit(APCTL_STACK, APCTL_PRIO);
   if (rc < 0)
      return rc;
   g_ap_handler = sceNetApctlAddHandler(apctl_handler, NULL);
   return 0;
}

static void apctl_down(void)
{
   if (g_ap_handler >= 0)
      sceNetApctlDelHandler(g_ap_handler);
   g_ap_handler = -1;
   sceNetApctlTerm();
}

unsigned net_apctl_error(void)
{
   return g_ap_err;
}

/* SCE_NET_APCTL_ERROR_* (the codes the firmware's network dialog prints) */
const char *net_apctl_err_name(unsigned code)
{
   switch (code)
   {
   case 0x80410A04: return "previous connection still up";
   case 0x80410A05: return "not joined to the access point";
   case 0x80410A06: return "Wi-Fi switch off";
   case 0x80410A07: return "access point stopped answering (beacon lost)";
   case 0x80410A08: return "access point dropped the PSP";
   case 0x80410A09: return "bad connection number";
   case 0x80410A0A: return "Wi-Fi suspended";
   case 0x80410A0B: return "timed out: no answer from the access point";
   default: return "";
   }
}

/* sceUtilityLoadNetModule on a module that is already in: tolerated */
static int already(int rc)
{
   return rc == (int)0x80110F02 || rc == (int)0x80111102;
}

int net_init(void)
{
   int rc;
   if (g_progress == ST_APCTL)
      return NET_OK;
   if (g_progress < ST_MOD_COMMON)
   {
      rc = sceUtilityLoadNetModule(PSP_NET_MODULE_COMMON);
      if (rc < 0 && !already(rc))
         return fail(NET_E_INIT, "load net module", (unsigned)rc);
      g_progress = ST_MOD_COMMON;
   }
   if (g_progress < ST_MOD_INET)
   {
      rc = sceUtilityLoadNetModule(PSP_NET_MODULE_INET);
      if (rc < 0 && !already(rc))
         return fail(NET_E_INIT, "load inet module", (unsigned)rc);
      g_progress = ST_MOD_INET;
   }
   if (g_progress < ST_NET)
   {
      if ((rc = sceNetInit(NET_POOL, NET_PRIO, NET_STACK, NET_PRIO, NET_STACK)) < 0)
         return fail(NET_E_INIT, "sceNetInit", (unsigned)rc);
      g_progress = ST_NET;
   }
   if (g_progress < ST_INET)
   {
      if ((rc = sceNetInetInit()) < 0)
         return fail(NET_E_INIT, "sceNetInetInit", (unsigned)rc);
      g_progress = ST_INET;
   }
   if (g_progress < ST_RESOLVER)
   {
      if ((rc = sceNetResolverInit()) < 0)
         return fail(NET_E_INIT, "sceNetResolverInit", (unsigned)rc);
      g_progress = ST_RESOLVER;
   }
   if (g_progress < ST_APCTL)
   {
      if ((rc = apctl_up()) < 0)
         return fail(NET_E_INIT, "sceNetApctlInit", (unsigned)rc);
      g_progress = ST_APCTL;
   }
   return NET_OK;
}

int net_ready(void)
{
   return g_progress == ST_APCTL;
}

int net_state(void)
{
   int st = 0;
   if (g_progress < ST_APCTL || sceNetApctlGetState(&st) < 0)
      return NET_OFF;
   if (st == PSP_NET_APCTL_STATE_GOT_IP)
      return NET_ONLINE;
   return st == PSP_NET_APCTL_STATE_DISCONNECTED ? NET_OFF : NET_CONNECTING;
}

/* The XMB's saved connections.  sceUtilityCheckNetParam returns 0 when the
 * slot EXISTS; slots are 1-based and may have gaps (one deleted in the
 * middle), so every slot is probed (GBAdhoc's mgift_net.c does the same). */
int net_profiles(int *slots, int max)
{
   int i, n = 0;
   for (i = 1; i <= 10 && n < max; i++)
      if (sceUtilityCheckNetParam(i) == 0)
         slots[n++] = i;
   return n;
}

int net_profile_name(int slot, char *out, size_t cap)
{
   netData d;
   if (!cap)
      return -1;
   out[0] = '\0';
   memset(&d, 0, sizeof(d));
   if (sceUtilityGetNetParam(slot, PSP_NETPARAM_NAME, &d) < 0)
      return -1;
   snprintf(out, cap, "%.*s", (int)sizeof(d.asString), d.asString);
   return 0;
}

/* leave the AP and wait until apctl says so: terminating, connecting again
 * or opening the network dialog under a live association wedges the next
 * bring-up (mgift_net.c) */
/* 1 = apctl is DISCONNECTED (or not running), 0 = it would not settle in
 * ~5 s.  The old version returned silently either way, so after a hotspot
 * dropped (apctl busy re-joining: EVENT_RECONNECT) the next
 * sceNetApctlConnect -- or the network dialog -- could start on top of a
 * live attempt. */
static int wait_disconnected(void)
{
   int i;
   for (i = 0; i < 100; i++)
   {
      int st = 0;
      if (sceNetApctlGetState(&st) < 0 || st == PSP_NET_APCTL_STATE_DISCONNECTED)
         return 1;
      if (i == 0 || i == 40)
         sceNetApctlDisconnect();
      sceKernelDelayThread(50000);
   }
   return 0;
}

/* Term + Init apctl: what GBAdhoc's mgnet_wifi_down does after every failed
 * bring-up (there the whole stack goes; the modules and sceNet stay up here
 * because the HTTP client and the dialog need them).  A failed join can
 * leave the WLAN driver mid-scan; a fresh apctl starts clean. */
int net_apctl_reset(void)
{
   int rc;
   if (g_progress < ST_APCTL)
      return 0;
   wait_disconnected();
   apctl_down();
   g_progress = ST_RESOLVER;
   sceKernelDelayThread(200 * 1000);
   if ((rc = apctl_up()) < 0)
   {
      fail(NET_E_INIT, "sceNetApctlInit (reset)", (unsigned)rc);
      return 0;
   }
   g_progress = ST_APCTL;
   return 1;
}

/* make apctl idle, resetting it when it will not settle */
static int ensure_idle(void)
{
   if (wait_disconnected())
      return 1;
   return net_apctl_reset() && wait_disconnected();
}

int net_connect(int config, volatile int *cancel)
{
   unsigned t0, el;
   int rc, seen = 0, last = 0, issued = 0;
   unsigned sw0;
   if ((rc = net_init()) != NET_OK)
      return rc;
   sw0 = (unsigned)sceKernelGetSystemTimeLow();
   if (!net_wlan_switch_wait(5000, cancel))
   {
      if (cancel && *cancel)
         return fail(NET_E_OFFLINE, "cancelled", 0);
      if (net_trace)
         net_trace("switch still reads off after 5000 ms; trying apctl anyway");
   }
   else if (net_trace)
   {
      char b[64];
      snprintf(b, sizeof(b), "switch on after %u ms", ((unsigned)sceKernelGetSystemTimeLow() - sw0) / 1000u);
      net_trace(b);
   }
   if (net_state() == NET_ONLINE)
      return NET_OK;
   if (!ensure_idle())
      return fail(NET_E_OFFLINE, "apctl would not disconnect", 0);
   t0 = (unsigned)sceKernelGetSystemTimeLow();
   for (;;)
   {
      int st = 0;
      if (!issued)
      {
         g_ap_err = 0;
         g_ap_err_state = 0;
         g_ap_events = 0;
         if ((rc = sceNetApctlConnect(config < 1 ? 1 : config)) < 0)
            return fail(NET_E_OFFLINE, "sceNetApctlConnect", (unsigned)rc);
         issued++;
         seen = 0;
      }
      if ((rc = sceNetApctlGetState(&st)) < 0)
         return fail(NET_E_OFFLINE, "sceNetApctlGetState", (unsigned)rc);
      if (st == PSP_NET_APCTL_STATE_GOT_IP)
         return NET_OK;
      el = (unsigned)sceKernelGetSystemTimeLow() - t0;
      if (st != PSP_NET_APCTL_STATE_DISCONNECTED)
      {
         seen = 1;
         last = st;
      }
      else if (seen)
      {
         /* apctl gave up on its own.  A sleeping phone hotspot often misses
          * the first scan and answers the next: connect again while there
          * is time (GBAdhoc's loop just keeps waiting the full 30 s). */
         if (issued < 3 && el < CONNECT_WAIT_US && CONNECT_WAIT_US - el > RECONNECT_MIN_LEFT_US &&
             !(cancel && *cancel))
         {
            if (net_trace)
            {
               char b[96];
               snprintf(b, sizeof(b), "apctl gave up (state %d, error 0x%08X) after %u ms: connecting again",
                        last, g_ap_err, el / 1000);
               net_trace(b);
            }
            sceKernelDelayThread(500 * 1000);
            g_ap_err = 0;
            if ((rc = sceNetApctlConnect(config < 1 ? 1 : config)) < 0)
               return fail(NET_E_OFFLINE, "sceNetApctlConnect (again)", (unsigned)rc);
            issued++;
            seen = 0;
            continue;
         }
         /* the code is the firmware's error event when one came (0x80410A0B
          * ...), else the last state reached (1 scan, 2 join, 3 DHCP, 5/6 auth) */
         if (g_ap_err)
            return fail(NET_E_OFFLINE, "apctl_connect", g_ap_err);
         return fail(NET_E_OFFLINE, "connection dropped at apctl state", (unsigned)last);
      }
      if (cancel && *cancel)
      {
         ensure_idle();
         return fail(NET_E_CANCEL, "cancelled", 0);
      }
      if (el > CONNECT_WAIT_US)
      {
         unsigned e = g_ap_err;
         ensure_idle();
         if (e)
            return fail(NET_E_TIMEOUT, "apctl_connect", e);
         return fail(NET_E_TIMEOUT, "timed out at apctl state", (unsigned)last);
      }
      sceKernelDelayThread(50000);
   }
}

void net_info(char *ssid, size_t ssid_cap, char *ip, size_t ip_cap)
{
   union SceNetApctlInfo in;
   if (ssid_cap) ssid[0] = '\0';
   if (ip_cap) ip[0] = '\0';
   if (net_state() != NET_ONLINE)
      return;
   memset(&in, 0, sizeof(in));
   if (ssid_cap && sceNetApctlGetInfo(PSP_NET_APCTL_INFO_SSID, &in) >= 0)
      snprintf(ssid, ssid_cap, "%.*s", (int)sizeof(in.ssid), in.ssid);
   memset(&in, 0, sizeof(in));
   if (ip_cap && sceNetApctlGetInfo(PSP_NET_APCTL_INFO_IP, &in) >= 0)
      snprintf(ip, ip_cap, "%.*s", (int)sizeof(in.ip), in.ip);
}

void net_disconnect(void)
{
   if (g_progress < ST_APCTL)
      return;
   ensure_idle();
}

void net_term(void)
{
   if (g_progress == ST_DOWN)
      return;
   net_disconnect();
   if (g_progress >= ST_APCTL) apctl_down();
   if (g_progress >= ST_RESOLVER) sceNetResolverTerm();
   if (g_progress >= ST_INET) sceNetInetTerm();
   if (g_progress >= ST_NET) sceNetTerm();
   if (g_progress >= ST_MOD_INET) sceUtilityUnloadNetModule(PSP_NET_MODULE_INET);
   if (g_progress >= ST_MOD_COMMON) sceUtilityUnloadNetModule(PSP_NET_MODULE_COMMON);
   g_progress = ST_DOWN;
}

/* ---- URL ----------------------------------------------------------------- */

int net_urlencode_path(const char *in, char *out, size_t cap)
{
   static const char hex[] = "0123456789ABCDEF";
   size_t n = 0;
   const unsigned char *p = (const unsigned char *)in;
   for (; *p; p++)
   {
      unsigned c = *p;
      int keep = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                 (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_' ||
                 c == '~' || c == '/';
      if (n + (keep ? 1 : 3) + 1 > cap)
      {
         if (cap) out[0] = '\0';
         return -1;
      }
      if (keep)
         out[n++] = (char)c;
      else
      {
         out[n++] = '%';
         out[n++] = hex[c >> 4];
         out[n++] = hex[c & 15];
      }
   }
   if (!cap)
      return -1;
   out[n] = '\0';
   return (int)n;
}

typedef struct
{
   int tls;
   char host[128];
   int port;
   char path[1024];
} url_t;

static int url_parse(const char *u, url_t *o)
{
   const char *h, *e, *colon;
   size_t hl;
   memset(o, 0, sizeof(*o));
   if (strncmp(u, "https://", 8) == 0) { o->tls = 1; o->port = 443; h = u + 8; }
   else if (strncmp(u, "http://", 7) == 0) { o->tls = 0; o->port = 80; h = u + 7; }
   else return -1;
   e = h;
   while (*e && *e != '/' && *e != '?' && *e != '#')
      e++;
   colon = memchr(h, ':', (size_t)(e - h));
   hl = (size_t)((colon ? colon : e) - h);
   if (!hl || hl >= sizeof(o->host))
      return -1;
   memcpy(o->host, h, hl);
   if (colon)
      o->port = atoi(colon + 1);
   if (o->port <= 0 || o->port > 65535)
      return -1;
   snprintf(o->path, sizeof(o->path), "%s", *e ? e : "/");
   if (o->path[0] != '/')
   {
      memmove(o->path + 1, o->path, strlen(o->path) + 1 < sizeof(o->path) - 1 ? strlen(o->path) + 1 : sizeof(o->path) - 2);
      o->path[0] = '/';
   }
   return strlen(*e ? e : "/") < sizeof(o->path) ? 0 : -1;
}

/* ---- sockets ------------------------------------------------------------- */

typedef struct
{
   int fd;
   volatile int *cancel;
   int why;                 /* NET_E_TIMEOUT / NET_E_CANCEL / NET_E_CONNECT */
   int err_no;              /* the socket errno behind NET_E_CONNECT */
   unsigned idle_ms;        /* no byte for this long = timeout */
   unsigned conn_ms;        /* SYN to established */
   int dns_s, dns_retry;    /* resolver timeout (s) and its own retries */
   unsigned deadline;       /* now_ms() by which the whole attempt must be over, 0 = none */
   int past_deadline;       /* the timeout was the attempt's deadline, not idle */
} conn_t;

static int cancelled(conn_t *c)
{
   return c->cancel && *c->cancel;
}

/* Wait until fd is readable (want_write 0) or writable (1).  1 = ready,
 * 0 = idle for idle_ms, -1 = cancelled / select error (c->why set). */
static int wait_fd(conn_t *c, int want_write, unsigned idle_ms)
{
   unsigned t0 = now_ms();
   for (;;)
   {
      /* NOT newlib's fd_set: that is FD_SETSIZE 64 = 8 bytes, while the
       * firmware's set is 256 bits and select writes all 32 bytes back.
       * With fd_set on the stack PPSSPP's select smashed this frame
       * (first run: a NULL jump right after connect). */
      uint32_t fs[8];
      struct SceNetInetTimeval tv;
      int r;
      if (cancelled(c))
      {
         c->why = NET_E_CANCEL;
         return -1;
      }
      memset(fs, 0, sizeof(fs));
      fs[(unsigned)c->fd >> 5] |= 1u << ((unsigned)c->fd & 31);
      tv.tv_sec = 0;
      tv.tv_usec = SLICE_MS * 1000;
      r = sceNetInetSelect(c->fd + 1, want_write ? NULL : (fd_set *)fs,
                           want_write ? (fd_set *)fs : NULL, NULL, &tv);
      if (r > 0)
         return 1;
      if (r < 0)
      {
         c->why = NET_E_CONNECT;
         return -1;
      }
      if (c->deadline && (int)(now_ms() - c->deadline) >= 0)
      {
         c->why = NET_E_TIMEOUT;
         c->past_deadline = 1;
         return 0;
      }
      if (now_ms() - t0 >= idle_ms)
      {
         c->why = NET_E_TIMEOUT;
         return 0;
      }
   }
}

/* >0 bytes, 0 = peer closed, <0 = error/timeout/cancel (c->why). */
static int sock_recv(conn_t *c, unsigned char *buf, size_t len)
{
   for (;;)
   {
      int w = wait_fd(c, 0, c->idle_ms), n;
      if (w <= 0)
         return -1;
      n = (int)sceNetInetRecv(c->fd, buf, len, 0);
      if (n >= 0)
         return n;
      n = sceNetInetGetErrno();
      if (n != PERR_EAGAIN)
      {
         c->why = NET_E_CONNECT;
         c->err_no = n;
         return -1;
      }
   }
}

static int sock_send_all(conn_t *c, const unsigned char *buf, size_t len)
{
   size_t off = 0;
   while (off < len)
   {
      int w = wait_fd(c, 1, c->idle_ms), n;
      if (w <= 0)
         return -1;
      n = (int)sceNetInetSend(c->fd, buf + off, len - off, 0);
      if (n < 0)
      {
         n = sceNetInetGetErrno();
         if (n == PERR_EAGAIN)
            continue;
         c->why = NET_E_CONNECT;
         c->err_no = n;
         return -1;
      }
      off += (size_t)n;
   }
   return 0;
}

void (*net_trace)(const char *msg);

static void tr(const char *fmt, ...)
{
   char b[200];
   va_list ap;
   if (!net_trace)
      return;
   va_start(ap, fmt);
   vsnprintf(b, sizeof(b), fmt, ap);
   va_end(ap);
   net_trace(b);
}

static void set_step(net_resp *r, const char *step, int code)
{
   snprintf(r->step, sizeof(r->step), "%s", step);
   r->code = code;
}

/* ---- name lookup ----------------------------------------------------------
 *
 * WHY NOT A PLAIN sceNetResolverStartNtoA.  On the PSP-3000 rig (XMB suite
 * batch 1, make_all) one call with timeout 5 s x 2 retries never returned:
 * the worker sat in it for 600 s and the whole batch hung.  The firmware's
 * own timeout cannot be trusted, so:
 *   1. a session cache: one lookup per host, not one per entry;
 *   2. the firmware resolver runs on a helper thread and the caller waits
 *      with a hard deadline (polling cancel); past it, sceNetResolverStop
 *      and the helper is abandoned (it frees itself if it ever returns);
 *   3. then our own DNS query over UDP to apctl's DNS servers, every wait
 *      a select() with a deadline.
 * The caller never blocks longer than the deadline plus a few seconds. */

#define DNS_CACHE 8
static struct { char host[64]; struct in_addr a; } g_dns[DNS_CACHE];
static int g_ndns;
static SceUID g_dns_sema = -1;    /* the cache and the helper hand-off */

static void dns_lock(int on)
{
   if (g_dns_sema < 0)
      g_dns_sema = sceKernelCreateSema("xmbnet_dns", 0, 1, 1, NULL);
   if (on) sceKernelWaitSema(g_dns_sema, 1, NULL);
   else sceKernelSignalSema(g_dns_sema, 1);
}

static int dns_cache_get(const char *host, struct in_addr *a)
{
   int i, hit = 0;
   dns_lock(1);
   for (i = 0; i < g_ndns; i++)
      if (strcmp(g_dns[i].host, host) == 0)
      {
         *a = g_dns[i].a;
         hit = 1;
         break;
      }
   dns_lock(0);
   return hit;
}

static void dns_cache_put(const char *host, struct in_addr a)
{
   int i;
   if (strlen(host) >= sizeof(g_dns[0].host))
      return;
   dns_lock(1);
   for (i = 0; i < g_ndns; i++)
      if (strcmp(g_dns[i].host, host) == 0)
         break;
   if (i == g_ndns)
   {
      if (g_ndns < DNS_CACHE)
         g_ndns++;
      else
         i = 0;                       /* full (never with this app's few hosts) */
   }
   snprintf(g_dns[i].host, sizeof(g_dns[i].host), "%s", host);
   g_dns[i].a = a;
   dns_lock(0);
}

/* a cached address that would not connect: look it up again next time */
static void dns_cache_drop(const char *host)
{
   int i;
   dns_lock(1);
   for (i = 0; i < g_ndns; i++)
      if (strcmp(g_dns[i].host, host) == 0)
      {
         g_dns[i] = g_dns[--g_ndns];
         break;
      }
   dns_lock(0);
}

/* the firmware lookup, on its own thread; refs = 2 (caller + helper), the
 * last one out deletes the resolver and frees the block */
typedef struct
{
   char host[128];
   char buf[1024];          /* the resolver's work buffer (must outlive it) */
   int rid, rc, done, refs;
   unsigned tmo;
   int retry;
   struct in_addr a;
   SceUID sema;
} fwdns_t;

static void fwdns_release(fwdns_t *j)
{
   int last;
   dns_lock(1);
   last = --j->refs == 0;
   dns_lock(0);
   if (last)
   {
      sceNetResolverDelete(j->rid);
      sceKernelDeleteSema(j->sema);
      free(j);
   }
}

#ifdef XMB_NETTEST
int g_nettest_dns_hang;     /* test builds: the firmware lookup "hangs" this many s */
char g_nettest_dns_server[16];   /* test builds: the DNS server our own query asks */
#endif

static int fwdns_thread(SceSize args, void *argp)
{
   fwdns_t *j = *(fwdns_t **)argp;
   (void)args;
#ifdef XMB_NETTEST
   if (g_nettest_dns_hang)
      sceKernelDelayThread((SceUInt)g_nettest_dns_hang * 1000000u);
#endif
   j->rc = sceNetResolverStartNtoA(j->rid, j->host, &j->a, j->tmo, j->retry);
   j->done = 1;
   sceKernelSignalSema(j->sema, 1);
   fwdns_release(j);
   sceKernelExitDeleteThread(0);
   return 0;
}

/* NET_OK / NET_E_DNS (rc set) / NET_E_TIMEOUT / NET_E_CANCEL */
static int fw_resolve(conn_t *c, const char *host, struct in_addr *a, unsigned deadline_ms, int *rc_out)
{
   fwdns_t *j = (fwdns_t *)calloc(1, sizeof(*j));
   unsigned t0 = now_ms();
   int rc, th, out = NET_E_TIMEOUT;
   *rc_out = 0;
   if (!j)
      return NET_E_NOMEM;
   snprintf(j->host, sizeof(j->host), "%s", host);
   /* the firmware's own budget sits inside ours */
   j->tmo = deadline_ms >= 4000 ? (deadline_ms / 1000) / 2 : 2;
   j->retry = 1;
   if ((rc = sceNetResolverCreate(&j->rid, j->buf, sizeof(j->buf))) < 0)
   {
      free(j);
      *rc_out = rc;
      return NET_E_DNS;
   }
   j->sema = sceKernelCreateSema("xmbnet_dnsw", 0, 0, 1, NULL);
   j->refs = 2;
   th = sceKernelCreateThread("xmbnet_dns", fwdns_thread, 0x30, 16 * 1024, PSP_THREAD_ATTR_USER, NULL);
   if (j->sema < 0 || th < 0 || sceKernelStartThread(th, sizeof(j), &j) < 0)
   {
      if (th >= 0) sceKernelDeleteThread(th);
      if (j->sema >= 0) sceKernelDeleteSema(j->sema);
      sceNetResolverDelete(j->rid);
      free(j);
      *rc_out = th < 0 ? th : -1;
      return NET_E_DNS;
   }
   for (;;)
   {
      SceUInt slice = SLICE_MS * 1000;
      if (sceKernelWaitSema(j->sema, 1, &slice) >= 0 || j->done)
      {
         out = j->rc >= 0 ? NET_OK : NET_E_DNS;
         *rc_out = j->rc;
         if (out == NET_OK)
            *a = j->a;
         break;
      }
      if (cancelled(c))
      {
         out = NET_E_CANCEL;
         break;
      }
      if (now_ms() - t0 >= deadline_ms)
         break;
   }
   if (!j->done)
   {
      /* past the deadline (or cancelled): ask the firmware to give up, and
       * leave the helper to clean up after itself if it ever returns */
      tr("dns %s: firmware resolver still busy after %u ms, stopping it", host, now_ms() - t0);
      sceNetResolverStop(j->rid);
   }
   fwdns_release(j);
   return out;
}

/* ---- our own DNS query (UDP, A record) ---- */

static int dns_name(unsigned char *q, size_t cap, const char *host)
{
   size_t n = 0;
   const char *p = host;
   while (*p)
   {
      const char *dot = strchr(p, '.');
      size_t l = dot ? (size_t)(dot - p) : strlen(p);
      if (!l || l > 63 || n + l + 2 > cap)
         return -1;
      q[n++] = (unsigned char)l;
      memcpy(q + n, p, l);
      n += l;
      p += l;
      if (*p == '.')
         p++;
   }
   if (n + 1 > cap)
      return -1;
   q[n++] = 0;
   return (int)n;
}

/* skip a (possibly compressed) name; -1 when malformed */
static int dns_skip(const unsigned char *m, int len, int o)
{
   while (o < len)
   {
      unsigned l = m[o];
      if ((l & 0xC0) == 0xC0)
         return o + 2 <= len ? o + 2 : -1;
      if (l == 0)
         return o + 1;
      o += 1 + (int)l;
   }
   return -1;
}

/* 1 = got an address, 0 = no answer / bad reply, -1 = cancelled */
static int udp_query(conn_t *c, const char *server, const char *host, struct in_addr *a, unsigned wait_ms)
{
   unsigned char q[300], m[512];
   struct sockaddr_in sa;
   int fd, n, qn, one = 1, got = 0, w;
   unsigned short id = (unsigned short)(now_ms() ^ 0x5A5A);
   conn_t uc;
   memset(&sa, 0, sizeof(sa));
   sa.sin_len = sizeof(sa);
   sa.sin_family = AF_INET;
   sa.sin_port = htons(53);
   if (!server[0] || sceNetInetInetAton(server, &sa.sin_addr) == 0 || sa.sin_addr.s_addr == 0 ||
       sa.sin_addr.s_addr == 0xFFFFFFFFu)        /* 0.0.0.0 (PPSSPP): never send there */
      return 0;
   memset(q, 0, 12);
   q[0] = (unsigned char)(id >> 8); q[1] = (unsigned char)id;
   q[2] = 0x01;                      /* RD */
   q[5] = 1;                         /* QDCOUNT */
   if ((qn = dns_name(q + 12, sizeof(q) - 16, host)) < 0)
      return 0;
   qn += 12;
   q[qn++] = 0; q[qn++] = 1;         /* A */
   q[qn++] = 0; q[qn++] = 1;         /* IN */
   fd = sceNetInetSocket(AF_INET, SOCK_DGRAM, 0);
   if (fd < 0)
      return 0;
   sceNetInetSetsockopt(fd, PSO_SOL_SOCKET, PSO_NBIO, &one, sizeof(one));
   memset(&uc, 0, sizeof(uc));
   uc.fd = fd;
   uc.cancel = c->cancel;
   if ((int)sceNetInetSendto(fd, q, (size_t)qn, 0, (struct sockaddr *)&sa, sizeof(sa)) == qn)
   {
      unsigned t0 = now_ms();
      while (!got && now_ms() - t0 < wait_ms)
      {
         unsigned el = now_ms() - t0;
         w = wait_fd(&uc, 0, el < wait_ms ? wait_ms - el : 1);
         if (w < 0 && uc.why == NET_E_CANCEL)
         {
            got = -1;
            break;
         }
         if (w <= 0)
            break;
         {
            struct sockaddr_in from;
            socklen_t fl = sizeof(from);
            /* a real address buffer: PPSSPP fails a NULL one, and a failed
             * read on a readable socket would spin this (high-priority)
             * thread and starve the UI */
            n = (int)sceNetInetRecvfrom(fd, m, sizeof(m), 0, (struct sockaddr *)&from, &fl);
         }
         if (n < 0)
            break;
         if (n < 12 || m[0] != q[0] || m[1] != q[1] || !(m[2] & 0x80))
         {
            sceKernelDelayThread(10 * 1000);
            continue;                 /* not our answer */
         }
         if (m[3] & 0x0F)
            break;                    /* NXDOMAIN, SERVFAIL ... */
         {
            int qd = (m[4] << 8) | m[5], an = (m[6] << 8) | m[7], o = 12, i;
            for (i = 0; i < qd && o > 0; i++)
            {
               o = dns_skip(m, n, o);
               if (o < 0)
                  break;
               o += 4;
            }
            for (i = 0; i < an && o > 0 && o < n; i++)
            {
               int type, rdl;
               o = dns_skip(m, n, o);
               if (o < 0 || o + 10 > n)
                  break;
               type = (m[o] << 8) | m[o + 1];
               rdl = (m[o + 8] << 8) | m[o + 9];
               o += 10;
               if (o + rdl > n)
                  break;
               if (type == 1 && rdl == 4)
               {
                  memcpy(a, m + o, 4);
                  got = 1;
                  break;
               }
               o += rdl;
            }
         }
         if (!got)
            break;                    /* an answer without an A record */
      }
   }
   sceNetInetClose(fd);
   return got;
}

static int udp_resolve(conn_t *c, const char *host, struct in_addr *a, unsigned wait_ms)
{
   union SceNetApctlInfo in;
   char dns[2][16];
   int i, k;
   memset(dns, 0, sizeof(dns));
   memset(&in, 0, sizeof(in));
   if (sceNetApctlGetInfo(PSP_NET_APCTL_INFO_PRIMDNS, &in) >= 0)
      snprintf(dns[0], sizeof(dns[0]), "%.15s", in.primaryDns);
   memset(&in, 0, sizeof(in));
   if (sceNetApctlGetInfo(PSP_NET_APCTL_INFO_SECDNS, &in) >= 0)
      snprintf(dns[1], sizeof(dns[1]), "%.15s", in.secondaryDns);
#ifdef XMB_NETTEST
   if (g_nettest_dns_server[0])
      snprintf(dns[0], sizeof(dns[0]), "%.15s", g_nettest_dns_server);
#endif
   for (k = 0; k < 2; k++)            /* each server twice */
      for (i = 0; i < 2; i++)
      {
         int g;
         if (!dns[i][0] || (i == 1 && strcmp(dns[0], dns[1]) == 0))
            continue;
         tr("dns %s: asking %s directly (udp)", host, dns[i]);
         g = udp_query(c, dns[i], host, a, wait_ms);
         if (g)
            return g;
      }
   return 0;
}

static int resolve(conn_t *c, const char *host, struct in_addr *addr, net_resp *r)
{
   int rc, fwrc = 0, g;
   unsigned t0 = now_ms(), hard;
   if (sceNetInetInetAton(host, addr) != 0)
      return NET_OK;
   if (dns_cache_get(host, addr))
   {
      tr("dns %s (cached)", host);
      return NET_OK;
   }
   /* 5 s, then 8, 10 s on the retry layer's later attempts */
   hard = c->dns_s <= 5 ? 5000u : c->dns_s <= 10 ? 8000u : 10000u;
   tr("dns %s (deadline %u ms)", host, hard);
   rc = fw_resolve(c, host, addr, hard, &fwrc);
   tr("dns %s: firmware rc=%d (%08X) in %u ms", host, rc, (unsigned)fwrc, now_ms() - t0);
   if (rc == NET_OK)
   {
      dns_cache_put(host, *addr);
      return NET_OK;
   }
   if (rc == NET_E_CANCEL)
   {
      set_step(r, "cancel", 0);
      return NET_E_CANCEL;
   }
   /* the firmware hung or failed: our own query */
   g = udp_resolve(c, host, addr, 2000u);
   if (g < 0)
   {
      set_step(r, "cancel", 0);
      return NET_E_CANCEL;
   }
   if (g > 0)
   {
      const unsigned char *ip = (const unsigned char *)addr;
      tr("dns %s -> %u.%u.%u.%u (udp) in %u ms", host, ip[0], ip[1], ip[2], ip[3], now_ms() - t0);
      dns_cache_put(host, *addr);
      return NET_OK;
   }
   if (rc == NET_E_TIMEOUT)
   {
      snprintf(r->err, sizeof(r->err), "Could not find %s: the name lookup did not answer in %u s.", host,
               (now_ms() - t0 + 500) / 1000);
      set_step(r, "dns", 60);
   }
   else
   {
      snprintf(r->err, sizeof(r->err), "Could not find %s (DNS error %08X).", host, (unsigned)fwrc);
      set_step(r, "dns", fwrc);
   }
   return NET_E_DNS;
}

static int tcp_open(conn_t *c, const url_t *u, net_resp *r)
{
   struct in_addr a;
   struct sockaddr_in sa;
   int one = 1, rc, soerr = 0;
   socklen_t sl = sizeof(soerr);
   unsigned t0 = now_ms();
   rc = resolve(c, u->host, &a, r);
   r->ms_dns += now_ms() - t0;
   if (rc != NET_OK)
      return rc;
   c->fd = sceNetInetSocket(AF_INET, SOCK_STREAM, 0);
   if (c->fd < 0)
   {
      int e = sceNetInetGetErrno();
      snprintf(r->err, sizeof(r->err), "Could not open a socket (%d).", e);
      set_step(r, "connect", e);
      return NET_E_CONNECT;
   }
   sceNetInetSetsockopt(c->fd, PSO_SOL_SOCKET, PSO_NBIO, &one, sizeof(one));
   memset(&sa, 0, sizeof(sa));
   sa.sin_len = sizeof(sa);
   sa.sin_family = AF_INET;
   sa.sin_port = htons((unsigned short)u->port);
   sa.sin_addr = a;
   { const unsigned char *ip = (const unsigned char *)&a;
     tr("connect %s -> %u.%u.%u.%u:%d fd=%d", u->host, ip[0], ip[1], ip[2], ip[3], u->port, c->fd); }
   rc = sceNetInetConnect(c->fd, (struct sockaddr *)&sa, sizeof(sa));
   tr("connect rc=%d errno=%d", rc, rc < 0 ? sceNetInetGetErrno() : 0);
   if (rc < 0)
   {
      int e = sceNetInetGetErrno();
      if (e != PERR_EINPROGRESS && e != PERR_EAGAIN && e != 0)
      {
         snprintf(r->err, sizeof(r->err), "Could not connect to %s (errno %d).", u->host, e);
         set_step(r, "connect", e);
         return NET_E_CONNECT;
      }
      rc = wait_fd(c, 1, c->conn_ms);
      tr("connect wait=%d why=%d", rc, c->why);
      if (rc <= 0)
      {
         if (c->why == NET_E_CANCEL)
            return NET_E_CANCEL;
         snprintf(r->err, sizeof(r->err), "%s did not answer in %u s.", u->host, c->conn_ms / 1000);
         set_step(r, "connect", c->why == NET_E_TIMEOUT ? 60 /* ETIMEDOUT */ : 0);
         dns_cache_drop(u->host);     /* maybe a stale address: look it up again */
         return c->why == NET_E_TIMEOUT ? NET_E_TIMEOUT : NET_E_CONNECT;
      }
      if (sceNetInetGetsockopt(c->fd, PSO_SOL_SOCKET, PSO_ERROR, &soerr, &sl) >= 0 && soerr)
      {
         snprintf(r->err, sizeof(r->err), "Could not connect to %s (error %d).", u->host, soerr);
         set_step(r, "connect", soerr);
         dns_cache_drop(u->host);
         return NET_E_CONNECT;
      }
   }
   return NET_OK;
}

/* ---- TLS ----------------------------------------------------------------- */

static mbedtls_x509_crt g_ca;
static int g_ca_state;              /* 0 not parsed, 1 ok, -1 failed */
static SceUID g_ca_sema = -1;

/* Entropy for the DRBG.  The PSP has no user-mode hardware RNG; this mixes
 * the 1 MHz system clock sampled across scheduler yields (jitter), the RTC
 * tick, the Wi-Fi MAC and a counter through SHA-256.  Good enough for what is
 * at stake here -- downloading public images, no secrets are sent -- and it
 * never repeats between boots because the RTC tick does not. */
static int psp_entropy(void *ctx, unsigned char *out, size_t len)
{
   static unsigned counter;
   unsigned char pool[128], h[32];
   size_t done = 0;
   (void)ctx;
   while (done < len)
   {
      int i;
      u64 tick = 0;
      unsigned char mac[8] = { 0 };
      memset(pool, 0, sizeof(pool));
      for (i = 0; i < 16; i++)
      {
         u64 t = sceKernelGetSystemTimeWide();
         memcpy(pool + i * 4, &t, 4);
         sceKernelDelayThread(1 + (i & 3));
      }
      sceRtcGetCurrentTick(&tick);
      memcpy(pool + 64, &tick, 8);
      sceWlanGetEtherAddr(mac);
      memcpy(pool + 72, mac, 6);
      counter++;
      memcpy(pool + 80, &counter, 4);
      memcpy(pool + 84, &out, sizeof(out));
      mbedtls_sha256_ret(pool, sizeof(pool), h, 0);
      for (i = 0; i < 32 && done < len; i++)
         out[done++] = h[i];
   }
   return 0;
}

static int ca_ready(void)
{
   if (g_ca_sema < 0)
      g_ca_sema = sceKernelCreateSema("xmbnet_ca", 0, 1, 1, NULL);
   sceKernelWaitSema(g_ca_sema, 1, NULL);
   if (g_ca_state == 0)
   {
      mbedtls_x509_crt_init(&g_ca);
      g_ca_state = mbedtls_x509_crt_parse(&g_ca, (const unsigned char *)net_ca_pem,
                                          sizeof(net_ca_pem)) == 0 ? 1 : -1;
   }
   sceKernelSignalSema(g_ca_sema, 1);
   return g_ca_state == 1;
}

#ifdef XMB_NETTEST
int net_test_ca(const unsigned char *pem, size_t len)
{
   int rc;
   if (!ca_ready())
      return -1;
   sceKernelWaitSema(g_ca_sema, 1, NULL);
   rc = mbedtls_x509_crt_parse(&g_ca, pem, len);   /* PEM: len counts the NUL */
   sceKernelSignalSema(g_ca_sema, 1);
   return rc;
}
#endif

typedef struct
{
   int clock_unset;
#ifdef XMB_NETDIAG
   int calls;           /* certificates judged: none after a handshake = it was resumed */
#endif
} vrfy_ctx;

static int x509_cmp_now(const mbedtls_x509_time *t, const ScePspDateTime *n)
{
   long a[6] = { t->year, t->mon, t->day, t->hour, t->min, t->sec };
   long b[6] = { n->year, n->month, n->day, n->hour, n->minute, n->second };
   int i;
   for (i = 0; i < 6; i++)
      if (a[i] != b[i])
         return a[i] < b[i] ? -1 : 1;
   return 0;
}

/* mbedTLS judged the dates with time(), which on hardware is ~uptime.
 * Redo that one check with the real clock. */
static int verify_cb(void *p, mbedtls_x509_crt *crt, int depth, uint32_t *flags)
{
   vrfy_ctx *v = (vrfy_ctx *)p;
   ScePspDateTime now;
   (void)depth;
#ifdef XMB_NETDIAG
   v->calls++;
#endif
   *flags &= ~(uint32_t)(MBEDTLS_X509_BADCERT_EXPIRED | MBEDTLS_X509_BADCERT_FUTURE);
   memset(&now, 0, sizeof(now));
   if (sceRtcGetCurrentClock(&now, 0) < 0 || now.year < 2025)
   {
      v->clock_unset = 1;    /* the chain must still verify; only dates are skipped */
      return 0;
   }
   if (x509_cmp_now(&crt->valid_to, &now) < 0)
      *flags |= MBEDTLS_X509_BADCERT_EXPIRED;
   if (x509_cmp_now(&crt->valid_from, &now) > 0)
      *flags |= MBEDTLS_X509_BADCERT_FUTURE;
   return 0;
}

static int bio_send(void *p, const unsigned char *buf, size_t len)
{
   conn_t *c = (conn_t *)p;
   int w = wait_fd(c, 1, c->idle_ms), n;
   if (w <= 0)
      return MBEDTLS_ERR_SSL_TIMEOUT;
   n = (int)sceNetInetSend(c->fd, buf, len, 0);
   if (n < 0)
   {
      if (sceNetInetGetErrno() == PERR_EAGAIN)
         return MBEDTLS_ERR_SSL_WANT_WRITE;
      c->why = NET_E_CONNECT;
      return MBEDTLS_ERR_NET_SEND_FAILED;
   }
   return n;
}

static int bio_recv(void *p, unsigned char *buf, size_t len)
{
   conn_t *c = (conn_t *)p;
   int n = sock_recv(c, buf, len);
   if (n < 0)
      return c->why == NET_E_CONNECT ? MBEDTLS_ERR_NET_RECV_FAILED : MBEDTLS_ERR_SSL_TIMEOUT;
   return n;                 /* 0 = EOF */
}

/* RSA certificates FIRST, by offering only RSA suites on the first try.
 * Verifying RSA is a cheap public-exponent operation; ECDSA verify is a full
 * scalar multiplication.  api.github.com serves an ECDSA chain (P-256 leaf,
 * P-384 intermediates) to a client that offers ECDSA, and its RSA chain to
 * one that does not: measured in PPSSPP 638 ms vs ~200 ms of handshake.
 * A server with only an ECDSA certificate refuses the first try; the
 * second offers everything.  ChaCha20-Poly1305 before AES-GCM: 3.7x faster
 * in software here (64 KB: 7.9 ms vs 29.5 ms). */
static const int g_suites_rsa[] = {
   MBEDTLS_TLS_ECDHE_RSA_WITH_CHACHA20_POLY1305_SHA256,
   MBEDTLS_TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA256,
   MBEDTLS_TLS_ECDHE_RSA_WITH_AES_256_GCM_SHA384,
   0
};
static const int g_suites_all[] = {
   MBEDTLS_TLS_ECDHE_RSA_WITH_CHACHA20_POLY1305_SHA256,
   MBEDTLS_TLS_ECDHE_ECDSA_WITH_CHACHA20_POLY1305_SHA256,
   MBEDTLS_TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA256,
   MBEDTLS_TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256,
   MBEDTLS_TLS_ECDHE_RSA_WITH_AES_256_GCM_SHA384,
   MBEDTLS_TLS_ECDHE_ECDSA_WITH_AES_256_GCM_SHA384,
   0
};

/* Session resumption: a batch fetches dozens of files from one host, each
 * on its own connection (Connection: close keeps the client simple).  A
 * resumed handshake skips every public-key operation.  One slot per host,
 * for the few hosts this app talks to. */
#define SESS_SLOTS 4
static struct { char host[64]; int used; mbedtls_ssl_session s; unsigned age; } g_sess[SESS_SLOTS];
static unsigned g_sess_clock;
static SceUID g_sess_sema = -1;

static void sess_lock(int on)
{
   if (g_sess_sema < 0)
      g_sess_sema = sceKernelCreateSema("xmbnet_sess", 0, 1, 1, NULL);
   if (on) sceKernelWaitSema(g_sess_sema, 1, NULL);
   else sceKernelSignalSema(g_sess_sema, 1);
}
static int sess_find(const char *host)
{
   int i;
   for (i = 0; i < SESS_SLOTS; i++)
      if (g_sess[i].used && strcmp(g_sess[i].host, host) == 0)
         return i;
   return -1;
}
static void sess_load(mbedtls_ssl_context *ssl, const char *host)
{
   int i;
   sess_lock(1);
   if ((i = sess_find(host)) >= 0)
      mbedtls_ssl_set_session(ssl, &g_sess[i].s);
   sess_lock(0);
}
static void sess_save(mbedtls_ssl_context *ssl, const char *host)
{
   int i, old = 0;
   sess_lock(1);
   if ((i = sess_find(host)) < 0)
   {
      for (i = 0; i < SESS_SLOTS; i++)
      {
         if (!g_sess[i].used)
            break;
         if (g_sess[i].age < g_sess[old].age)
            old = i;
      }
      if (i == SESS_SLOTS)
         i = old;
   }
   if (g_sess[i].used)
      mbedtls_ssl_session_free(&g_sess[i].s);
   mbedtls_ssl_session_init(&g_sess[i].s);
   if (mbedtls_ssl_get_session(ssl, &g_sess[i].s) == 0)
   {
      snprintf(g_sess[i].host, sizeof(g_sess[i].host), "%s", host);
      g_sess[i].used = 1;
      g_sess[i].age = ++g_sess_clock;
   }
   else
   {
      mbedtls_ssl_session_free(&g_sess[i].s);
      g_sess[i].used = 0;
   }
   sess_lock(0);
}
static void sess_drop(const char *host)
{
   int i;
   sess_lock(1);
   if ((i = sess_find(host)) >= 0)
   {
      mbedtls_ssl_session_free(&g_sess[i].s);
      g_sess[i].used = 0;
   }
   sess_lock(0);
}
static const mbedtls_ecp_group_id g_curves[] = {
   MBEDTLS_ECP_DP_CURVE25519, MBEDTLS_ECP_DP_SECP256R1, MBEDTLS_ECP_DP_SECP384R1,
   MBEDTLS_ECP_DP_NONE
};

typedef struct
{
   int on;
   mbedtls_ssl_context ssl;
   mbedtls_ssl_config conf;
   mbedtls_ctr_drbg_context drbg;
   vrfy_ctx v;
} tls_t;

static void tls_free(tls_t *t)
{
   if (!t->on)
      return;
   mbedtls_ssl_free(&t->ssl);
   mbedtls_ssl_config_free(&t->conf);
   mbedtls_ctr_drbg_free(&t->drbg);
   t->on = 0;
}

static int tls_open(tls_t *t, conn_t *c, const char *host, int rsa_only, net_resp *r)
{
   int rc;
   long heap0 = (long)mallinfo().uordblks;
   unsigned t0 = now_ms();
   if (!ca_ready())
   {
      snprintf(r->err, sizeof(r->err), "The built-in certificates could not be read.");
      set_step(r, "tls", 0);
      r->fatal = 1;
      return NET_E_TLS;
   }
   memset(t, 0, sizeof(*t));
   t->on = 1;
   mbedtls_ssl_init(&t->ssl);
   mbedtls_ssl_config_init(&t->conf);
   mbedtls_ctr_drbg_init(&t->drbg);
   if (mbedtls_ctr_drbg_seed(&t->drbg, psp_entropy, NULL,
                             (const unsigned char *)"GBAdhoc-XMB", 11) != 0 ||
       mbedtls_ssl_config_defaults(&t->conf, MBEDTLS_SSL_IS_CLIENT,
                                   MBEDTLS_SSL_TRANSPORT_STREAM,
                                   MBEDTLS_SSL_PRESET_DEFAULT) != 0)
   {
      snprintf(r->err, sizeof(r->err), "Could not set up TLS (out of memory?).");
      set_step(r, "memory", 0);
      return NET_E_NOMEM;
   }
   mbedtls_ssl_conf_min_version(&t->conf, MBEDTLS_SSL_MAJOR_VERSION_3,
                                MBEDTLS_SSL_MINOR_VERSION_3);     /* TLS 1.2 */
   mbedtls_ssl_conf_authmode(&t->conf, MBEDTLS_SSL_VERIFY_REQUIRED);
   mbedtls_ssl_conf_ca_chain(&t->conf, &g_ca, NULL);
   mbedtls_ssl_conf_rng(&t->conf, mbedtls_ctr_drbg_random, &t->drbg);
   mbedtls_ssl_conf_verify(&t->conf, verify_cb, &t->v);
   mbedtls_ssl_conf_ciphersuites(&t->conf, rsa_only ? g_suites_rsa : g_suites_all);
   mbedtls_ssl_conf_curves(&t->conf, g_curves);
   if (mbedtls_ssl_setup(&t->ssl, &t->conf) != 0 ||
       mbedtls_ssl_set_hostname(&t->ssl, host) != 0)
   {
      snprintf(r->err, sizeof(r->err), "Could not set up TLS (out of memory?).");
      set_step(r, "memory", 0);
      return NET_E_NOMEM;
   }
   mbedtls_ssl_set_bio(&t->ssl, c, bio_send, bio_recv, NULL);
   sess_load(&t->ssl, host);
   tr("tls handshake %s%s", host, rsa_only ? " (rsa suites)" : " (all suites)");
   while ((rc = mbedtls_ssl_handshake(&t->ssl)) != 0)
   {
      if (rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE)
         continue;
      if (c->why == NET_E_CANCEL)
         return NET_E_CANCEL;
      set_step(r, "tls", rc);
      if (rc == MBEDTLS_ERR_SSL_TIMEOUT)
      {
         snprintf(r->err, sizeof(r->err), "%s stopped answering during the secure handshake (%u s).", host,
                  c->idle_ms / 1000);
         sess_drop(host);
         return NET_E_TIMEOUT;
      }
      if (rc == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED)
      {
         r->fatal = 1;     /* the same certificate will be refused again */
         char vi[96];
         uint32_t fl = mbedtls_ssl_get_verify_result(&t->ssl);
         mbedtls_x509_crt_verify_info(vi, sizeof(vi), "", fl);
         {
            char *nl = strchr(vi, '\n');
            if (nl) *nl = '\0';
         }
         snprintf(r->err, sizeof(r->err), "%s's certificate was refused: %s%s", host, vi,
                  (fl & (MBEDTLS_X509_BADCERT_EXPIRED | MBEDTLS_X509_BADCERT_FUTURE))
                     ? " (check the PSP's date and time)" : "");
      }
      else
      {
         char e[80];
         mbedtls_strerror(rc, e, sizeof(e));
         snprintf(r->err, sizeof(r->err), "Secure connection to %s failed (-0x%04X %s).",
                  host, (unsigned)-rc, e);
      }
      sess_drop(host);
      tr("tls fail -0x%04X", (unsigned)-rc);
      /* refused before any certificate was judged: retryable with ECDSA */
      return (rsa_only && rc != MBEDTLS_ERR_X509_CERT_VERIFY_FAILED) ? NET_E_TLS - 100 : NET_E_TLS;
   }
   r->ms_tls += now_ms() - t0;
   tr("tls ok %s %s %u ms", mbedtls_ssl_get_version(&t->ssl), mbedtls_ssl_get_ciphersuite(&t->ssl), now_ms() - t0);
   sess_save(&t->ssl, host);
   r->heap_tls = (long)mallinfo().uordblks - heap0;
   if (t->v.clock_unset)
      snprintf(r->err, sizeof(r->err), "note: the PSP clock is not set, certificate dates were not checked");
   return NET_OK;
}

/* ---- one HTTP exchange --------------------------------------------------- */

typedef struct
{
   conn_t c;
   tls_t t;
   int tls;
   unsigned char buf[4096];
   size_t have, pos;
} stream_t;

/* Refill: >0 bytes now buffered, 0 EOF, <0 error (NET_E_*). */
static int st_fill(stream_t *s)
{
   int n;
   s->pos = 0;
   s->have = 0;
   if (s->tls)
   {
      for (;;)
      {
         n = mbedtls_ssl_read(&s->t.ssl, s->buf, sizeof(s->buf));
         if (n == MBEDTLS_ERR_SSL_WANT_READ || n == MBEDTLS_ERR_SSL_WANT_WRITE)
            continue;
         break;
      }
      if (n == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY || n == 0)
         return 0;
      if (n < 0)
         return s->c.why == NET_E_CANCEL ? NET_E_CANCEL
              : n == MBEDTLS_ERR_SSL_TIMEOUT ? NET_E_TIMEOUT
              : s->c.why == NET_E_CONNECT ? 0 /* reset after the body: EOF */ : NET_E_TLS;
   }
   else
   {
      n = sock_recv(&s->c, s->buf, sizeof(s->buf));
      if (n < 0)
         return s->c.why == NET_E_CANCEL ? NET_E_CANCEL
              : s->c.why == NET_E_TIMEOUT ? NET_E_TIMEOUT : 0;
   }
   s->have = (size_t)n;
   return n;
}

static int st_write(stream_t *s, const char *p, size_t len)
{
   if (!s->tls)
      return sock_send_all(&s->c, (const unsigned char *)p, len) == 0 ? 0 : -1;
   while (len)
   {
      int n = mbedtls_ssl_write(&s->t.ssl, (const unsigned char *)p, len);
      if (n == MBEDTLS_ERR_SSL_WANT_READ || n == MBEDTLS_ERR_SSL_WANT_WRITE)
         continue;
      if (n < 0)
         return -1;
      p += n;
      len -= (size_t)n;
   }
   return 0;
}

/* One line (CRLF stripped) into out.  0 ok, <0 error. */
static int st_line(stream_t *s, char *out, size_t cap)
{
   size_t n = 0;
   for (;;)
   {
      unsigned char ch;
      if (s->pos >= s->have)
      {
         int f = st_fill(s);
         if (f <= 0)
            return f < 0 ? f : NET_E_PROTO;
      }
      ch = s->buf[s->pos++];
      if (ch == '\n')
         break;
      if (n + 1 < cap)
         out[n++] = (char)ch;
   }
   if (n && out[n - 1] == '\r')
      n--;
   out[n] = '\0';
   return 0;
}

/* Up to len body bytes: >0 copied, 0 EOF, <0 error. */
static int st_read(stream_t *s, unsigned char *dst, size_t len)
{
   size_t k;
   if (s->pos >= s->have)
   {
      int f = st_fill(s);
      if (f <= 0)
         return f;
   }
   k = s->have - s->pos;
   if (k > len)
      k = len;
   memcpy(dst, s->buf + s->pos, k);
   s->pos += k;
   return (int)k;
}

static void st_close(stream_t *s)
{
   if (s->tls && s->t.on)
      mbedtls_ssl_close_notify(&s->t.ssl);
   tls_free(&s->t);
   if (s->c.fd >= 0)
      sceNetInetClose(s->c.fd);
   s->c.fd = -1;
}

static int hdr_is(const char *line, const char *name)
{
   size_t n = strlen(name);
   return strncasecmp(line, name, n) == 0 && line[n] == ':';
}
static const char *hdr_val(const char *line)
{
   const char *v = strchr(line, ':');
   v = v ? v + 1 : line;
   while (*v == ' ' || *v == '\t')
      v++;
   return v;
}

/* Grow r->data to hold `need` bytes plus a NUL. */
static int body_reserve(net_resp *r, size_t *cap, size_t need)
{
   unsigned char *n;
   size_t nc;
   if (need + 1 <= *cap)
      return 0;
   nc = *cap ? *cap : 16384;
   while (nc < need + 1)
      nc *= 2;
   n = (unsigned char *)realloc(r->data, nc);
   if (!n)
      return -1;
   r->data = n;
   *cap = nc;
   return 0;
}

/* per-attempt knobs: a retry gives a slow link longer to answer */
typedef struct
{
   unsigned idle_ms, conn_ms;
   int dns_s, dns_retry;
   size_t resume;          /* >0: r->data holds this many bytes; ask for the rest */
   unsigned attempt_ms;    /* hard limit for the whole attempt (connect, TLS, body) */
} opts_t;

/* "bytes 1234-5678/9999" -> 1234, -1 when unreadable */
static long content_range_start(const char *v)
{
   if (strncasecmp(v, "bytes", 5) != 0)
      return -1;
   v += 5;
   while (*v == ' ')
      v++;
   if (!isdigit((unsigned char)*v))
      return -1;
   return strtol(v, NULL, 10);
}

static int http_once(const url_t *u, net_resp *r, size_t max_bytes, volatile int *cancel,
                     void (*progress)(void *, size_t, size_t), void *ctx,
                     char *location, size_t loc_cap, const opts_t *o)
{
   stream_t *s;
   char line[1024], req[1460], range[48];
   int rc, chunked = 0, have_len = 0, n;
   long cr_start = -1;
   size_t clen = 0, cap = 0, total = 0, base = o->resume;

   s = (stream_t *)calloc(1, sizeof(*s));
   if (!s)
   {
      set_step(r, "memory", 0);
      return NET_E_NOMEM;
   }
   s->c.fd = -1;
   s->c.cancel = cancel;
   s->c.idle_ms = o->idle_ms;
   s->c.conn_ms = o->conn_ms;
   s->c.dns_s = o->dns_s;
   s->c.dns_retry = o->dns_retry;
   s->c.deadline = o->attempt_ms ? now_ms() + o->attempt_ms : 0;
   s->tls = u->tls;
   location[0] = '\0';
   r->retry_after = 0;
   rc = tcp_open(&s->c, u, r);
   if (rc == NET_OK && u->tls)
   {
      rc = tls_open(&s->t, &s->c, u->host, 1, r);
      if (rc == NET_E_TLS - 100)
      {
         /* the server would not take an RSA suite: again, offering ECDSA */
         st_close(s);
         s->c.why = 0;
         rc = tcp_open(&s->c, u, r);
         if (rc == NET_OK)
            rc = tls_open(&s->t, &s->c, u->host, 0, r);
      }
   }
   if (rc != NET_OK)
      goto out;

   range[0] = '\0';
   if (base)
      snprintf(range, sizeof(range), "Range: bytes=%lu-\r\n", (unsigned long)base);
   n = snprintf(req, sizeof(req),
                "GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: GBAdhoc-XMB/0.2.0-beta.1\r\n"
                "Accept: */*\r\nAccept-Encoding: identity\r\n%sConnection: close\r\n\r\n",
                u->path, u->host, range);
   if (n <= 0 || (size_t)n >= sizeof(req) || st_write(s, req, (size_t)n) != 0)
   {
      rc = s->c.why == NET_E_CANCEL ? NET_E_CANCEL : s->c.why == NET_E_TIMEOUT ? NET_E_TIMEOUT : NET_E_CONNECT;
      snprintf(r->err, sizeof(r->err), "Could not send the request to %s.", u->host);
      set_step(r, "send", s->c.err_no);
      goto out;
   }
   /* status line */
   if ((rc = st_line(s, line, sizeof(line))) != 0 || strncmp(line, "HTTP/1.", 7) != 0)
   {
      if (rc == 0 || rc == NET_E_PROTO)
         snprintf(r->err, sizeof(r->err), "%s sent no HTTP answer.", u->host);
      else if (rc == NET_E_TIMEOUT)
         snprintf(r->err, sizeof(r->err), "%s did not answer the request in %u s.", u->host, o->idle_ms / 1000);
      set_step(r, "http", rc == NET_E_TIMEOUT ? 60 : s->c.err_no);
      rc = rc ? rc : NET_E_PROTO;
      goto out;
   }
   r->status = atoi(line + 9);
   tr("status %d%s", r->status, base ? " (resume asked)" : "");
   /* headers */
   for (;;)
   {
      if ((rc = st_line(s, line, sizeof(line))) != 0)
      {
         snprintf(r->err, sizeof(r->err), "%s stopped in the middle of its headers.", u->host);
         set_step(r, "read", rc == NET_E_TIMEOUT ? 60 : s->c.err_no);
         goto out;
      }
      if (!line[0])
         break;
      if (hdr_is(line, "Content-Length"))
      {
         clen = (size_t)strtoul(hdr_val(line), NULL, 10);
         have_len = 1;
      }
      else if (hdr_is(line, "Transfer-Encoding") && strstr(hdr_val(line), "chunked"))
         chunked = 1;
      else if (hdr_is(line, "Location"))
         snprintf(location, loc_cap, "%s", hdr_val(line));
      else if (hdr_is(line, "Content-Range"))
         cr_start = content_range_start(hdr_val(line));
      else if (hdr_is(line, "Retry-After"))
         r->retry_after = atoi(hdr_val(line));
      else if (hdr_is(line, "X-RateLimit-Remaining"))
         r->rl_remaining = atoi(hdr_val(line));
      else if (hdr_is(line, "X-RateLimit-Reset"))
         r->rl_reset = atol(hdr_val(line));
   }
   /* a resume the server honoured carries on from `base`; anything else
    * (200 = it sent the whole file, a range it did not start where asked)
    * starts the body again */
   if (base && !(r->status == 206 && cr_start >= 0 && (size_t)cr_start == base))
   {
      tr("resume refused (status %d, range start %ld): whole file again", r->status, cr_start);
      if (r->status == 206)
      {
         snprintf(r->err, sizeof(r->err), "%s resumed at the wrong place.", u->host);
         set_step(r, "http", r->status);
         free(r->data);
         r->data = NULL;
         r->len = 0;
         r->expect = 0;
         rc = NET_E_PROTO;
         goto out;
      }
      free(r->data);
      r->data = NULL;
      r->len = 0;
      base = 0;
   }
   if (base)
      r->resumed = base;
   r->expect = 0;
   if (chunked)
      have_len = 0;
   total = base + clen;
   if (have_len && total > max_bytes)
   {
      snprintf(r->err, sizeof(r->err), "The file is too large (%u KB).", (unsigned)(total / 1024));
      set_step(r, "size", (int)(total / 1024));
      rc = NET_E_TOOBIG;
      goto out;
   }
   if (have_len)
   {
      /* exact: doubling would hold 2 MB for a 1.1 MB hero master */
      unsigned char *nd = (unsigned char *)realloc(base ? r->data : NULL, total + 1);
      if (!base)
         free(r->data);
      if (!nd)
      {
         if (base)
         {
            free(r->data);
            r->len = 0;
         }
         r->data = NULL;
         snprintf(r->err, sizeof(r->err), "Not enough memory for %u KB from %s.", (unsigned)(total / 1024), u->host);
         set_step(r, "memory", (int)(total / 1024));
         rc = NET_E_NOMEM;
         goto out;
      }
      r->data = nd;
      cap = total + 1;
      /* resumable if it is cut short (a 200 or a 206 we asked for) */
      if (r->status == 200 || r->status == 206)
         r->expect = total;
   }
   else if (base)
   {
      /* a 206 without a length: cannot tell where it ends, start over */
      free(r->data);
      r->data = NULL;
      r->len = 0;
      base = 0;
   }
   /* body */
   for (;;)
   {
      size_t want;
      if (chunked)
      {
         size_t chunk;
         if ((rc = st_line(s, line, sizeof(line))) != 0)
         {
            snprintf(r->err, sizeof(r->err), "The download from %s was cut short.", u->host);
            set_step(r, "read", rc == NET_E_TIMEOUT ? 60 : s->c.err_no);
            goto out;
         }
         chunk = (size_t)strtoul(line, NULL, 16);
         if (!chunk)
            break;
         if (r->len + chunk > max_bytes)
         {
            snprintf(r->err, sizeof(r->err), "The file is too large.");
            set_step(r, "size", (int)((r->len + chunk) / 1024));
            rc = NET_E_TOOBIG;
            goto out;
         }
         if (body_reserve(r, &cap, r->len + chunk) != 0)
         {
            snprintf(r->err, sizeof(r->err), "Not enough memory for the download from %s.", u->host);
            set_step(r, "memory", (int)((r->len + chunk) / 1024));
            rc = NET_E_NOMEM;
            goto out;
         }
         while (chunk)
         {
            n = st_read(s, r->data + r->len, chunk);
            if (n <= 0)
            {
               rc = n < 0 ? n : NET_E_PROTO;
               snprintf(r->err, sizeof(r->err), "The download from %s was cut short.", u->host);
               set_step(r, "read", rc == NET_E_TIMEOUT ? 60 : s->c.err_no);
               goto out;
            }
            r->len += (size_t)n;
            chunk -= (size_t)n;
            if (progress)
               progress(ctx, r->len, 0);
         }
         if ((rc = st_line(s, line, sizeof(line))) != 0)   /* CRLF after chunk */
         {
            set_step(r, "read", rc == NET_E_TIMEOUT ? 60 : s->c.err_no);
            goto out;
         }
         continue;
      }
      if (have_len && r->len >= total)
         break;
      want = have_len ? total - r->len : 16384;
      if (!have_len)
      {
         if (r->len + want > max_bytes)
            want = max_bytes - r->len;
         if (!want)
         {
            unsigned char probe;
            if (st_read(s, &probe, 1) > 0)
            {
               snprintf(r->err, sizeof(r->err), "The file is too large.");
               set_step(r, "size", (int)(r->len / 1024));
               rc = NET_E_TOOBIG;
               goto out;
            }
            break;
         }
         if (body_reserve(r, &cap, r->len + want) != 0)
         {
            snprintf(r->err, sizeof(r->err), "Not enough memory for the download from %s.", u->host);
            set_step(r, "memory", (int)((r->len + want) / 1024));
            rc = NET_E_NOMEM;
            goto out;
         }
      }
      n = st_read(s, r->data + r->len, want);
      if (n < 0)
      {
         rc = n;
         if (rc == NET_E_TIMEOUT)
            snprintf(r->err, sizeof(r->err), "%s stopped sending (%u of %u KB, %u s idle).", u->host,
                     (unsigned)(r->len / 1024), (unsigned)(total / 1024), o->idle_ms / 1000);
         else
            snprintf(r->err, sizeof(r->err), "The download from %s broke off (%u of %u KB).", u->host,
                     (unsigned)(r->len / 1024), (unsigned)(total / 1024));
         set_step(r, "read", rc == NET_E_TIMEOUT ? 60 : s->c.err_no);
         goto out;
      }
      if (n == 0)
      {
         if (have_len)
         {
            snprintf(r->err, sizeof(r->err), "The download from %s was cut short (%u of %u KB).", u->host,
                     (unsigned)(r->len / 1024), (unsigned)(total / 1024));
            set_step(r, "read", 0);
            rc = NET_E_PROTO;
            goto out;
         }
         break;
      }
      r->len += (size_t)n;
      if (progress)
         progress(ctx, r->len, have_len ? total : 0);
   }
   if (r->data)
      r->data[r->len] = '\0';
   r->expect = 0;
   rc = NET_OK;
   if (r->status >= 400)
      set_step(r, "http", r->status);
   if (r->status == 403 || r->status == 429)
   {
      if (r->rl_reset)
         snprintf(r->err, sizeof(r->err), "Rate-limited by %s (HTTP %d). Resets at %ld.",
                  u->host, r->status, r->rl_reset);
      else
         snprintf(r->err, sizeof(r->err), "Rate-limited by %s (HTTP %d).", u->host, r->status);
   }
   else if (r->status >= 400)
      snprintf(r->err, sizeof(r->err), "%s answered HTTP %d.", u->host, r->status);
out:
   if (rc == NET_E_CANCEL)
   {
      snprintf(r->err, sizeof(r->err), "Stopped.");
      set_step(r, "cancel", 0);
   }
   if (rc == NET_E_TIMEOUT && s->c.past_deadline)
      snprintf(r->err, sizeof(r->err), "%s took longer than %u s (%u KB so far); stopped.", u->host,
               o->attempt_ms / 1000, (unsigned)(r->len / 1024));
   st_close(s);
   free(s);
   return rc;
}

static void url_string(const url_t *u, char *out, size_t cap)
{
   int def = u->port == (u->tls ? 443 : 80);
   if (def)
      snprintf(out, cap, "%s://%s%s", u->tls ? "https" : "http", u->host, u->path);
   else
      snprintf(out, cap, "%s://%s:%d%s", u->tls ? "https" : "http", u->host, u->port, u->path);
}

/* One attempt, following up to 3 redirects.  `url` is updated to where the
 * body finally came from (a retry resumes there).  The body is left in r
 * on failure (a resumable partial); the caller frees it. */
static int get_core(char *url, size_t url_cap, net_resp *r, size_t max_bytes, volatile int *cancel,
                    void (*progress)(void *ctx, size_t got, size_t total), void *ctx, opts_t *o)
{
   url_t *u;
   char loc[1024];
   int hop, rc = NET_E_PROTO;
   u = (url_t *)malloc(sizeof(*u));
   if (!u)
   {
      set_step(r, "memory", 0);
      return NET_E_NOMEM;
   }
   if (url_parse(url, u) != 0)
   {
      snprintf(r->err, sizeof(r->err), "Bad address: %.120s", url);
      set_step(r, "http", 0);
      r->fatal = 1;
      free(u);
      return NET_E_PROTO;
   }
   for (hop = 0; hop < 4; hop++)
   {
      rc = http_once(u, r, max_bytes, cancel, progress, ctx, loc, sizeof(loc), o);
      if (rc != NET_OK || !(r->status == 301 || r->status == 302 || r->status == 303 ||
                            r->status == 307 || r->status == 308) || !loc[0])
         break;
      if (hop == 3)
      {
         snprintf(r->err, sizeof(r->err), "Too many redirects.");
         set_step(r, "http", r->status);
         r->fatal = 1;
         rc = NET_E_PROTO;
         break;
      }
      tr("redirect %d -> %.150s", r->status, loc);
      /* follow: absolute, or a path on the same host */
      free(r->data);
      r->data = NULL;
      r->len = 0;
      r->expect = 0;
      r->status = 0;
      o->resume = 0;
      if (loc[0] == '/')
         snprintf(u->path, sizeof(u->path), "%s", loc);
      else if (url_parse(loc, u) != 0)
      {
         snprintf(r->err, sizeof(r->err), "Bad redirect.");
         set_step(r, "http", 0);
         r->fatal = 1;
         rc = NET_E_PROTO;
         break;
      }
      url_string(u, url, url_cap);
   }
   free(u);
   return rc;
}

/* worth another try?  rc as get_core returned it */
static int retryable(int rc, const net_resp *r)
{
   if (rc == NET_OK)
      return r->status >= 500 || r->status == 429 ||
             (r->status == 403 && r->retry_after > 0 && r->retry_after <= 10);
   if (r->fatal)
      return 0;
   return rc == NET_E_DNS || rc == NET_E_CONNECT || rc == NET_E_TIMEOUT ||
          rc == NET_E_TLS || rc == NET_E_TLS - 100 || rc == NET_E_PROTO;
}

int net_get_robust(const char *url, net_resp *r, size_t max_bytes, volatile int *cancel,
                   void (*progress)(void *ctx, size_t got, size_t total), void *ctx, int tries)
{
   char *cur;
   int t, rc = NET_E_PROTO;
   unsigned t0 = now_ms();
   memset(r, 0, sizeof(*r));
   r->rl_remaining = -1;
   if (tries < 1)
      tries = 1;
   if (net_state() != NET_ONLINE)
   {
      snprintf(r->err, sizeof(r->err), "No connection. Connect to a wireless network and try again.");
      set_step(r, "offline", 0);
      return NET_E_OFFLINE;
   }
   cur = (char *)malloc(1100);
   if (!cur)
      return NET_E_NOMEM;
   snprintf(cur, 1100, "%s", url);
   for (t = 0; t < tries; t++)
   {
      opts_t o;
      unsigned wait_ms;
      memset(&o, 0, sizeof(o));
      /* 15/30/45 s idle, 10/20/30 s to connect, 5/10/15 s per DNS try */
      o.idle_ms = IO_IDLE_MS * (unsigned)(t + 1);
      o.conn_ms = TCP_CONNECT_MS * (unsigned)(t + 1);
      o.dns_s = DNS_TIMEOUT_S * (t + 1);
      o.dns_retry = DNS_RETRY;
      o.attempt_ms = 90000u + 30000u * (unsigned)t;   /* 90/120/150 s: no attempt runs forever */
      if (r->expect && r->data && r->len && r->len < r->expect)
         o.resume = r->len;
      else
      {
         free(r->data);
         r->data = NULL;
         r->len = 0;
      }
      r->expect = 0;
      r->status = 0;
      r->err[0] = '\0';
      r->step[0] = '\0';
      r->code = 0;
      r->fatal = 0;
      r->tries = t + 1;
      r->resumed = 0;
      if (o.resume)
         tr("attempt %d/%d: resuming at %u B", t + 1, tries, (unsigned)o.resume);
      rc = get_core(cur, 1100, r, max_bytes, cancel, progress, ctx, &o);
      if (rc == NET_E_TLS - 100)
         rc = NET_E_TLS;
      /* a resumed body is the whole file again: callers check for 200 */
      if (rc == NET_OK && r->status == 206 && r->resumed)
         r->status = 200;
      /* a partial is only worth keeping when the length is known */
      if (rc != NET_OK && !(r->expect && r->len < r->expect))
         r->expect = 0;
      if (!retryable(rc, r) || t + 1 >= tries)
         break;
      if (cancel && *cancel)
      {
         rc = NET_E_CANCEL;
         break;
      }
      if (net_state() != NET_ONLINE)
      {
         snprintf(r->err, sizeof(r->err), "The Wi-Fi connection dropped.");
         set_step(r, "offline", 0);
         rc = NET_E_OFFLINE;
         break;
      }
      wait_ms = 1000u << t;                       /* 1 s, 2 s, 4 s ... */
      if (r->retry_after > 0)
         wait_ms = (unsigned)(r->retry_after > 10 ? 10 : r->retry_after) * 1000u;
      tr("attempt %d/%d failed (rc %d, %s %d, status %d, %u B kept): retrying in %u ms", t + 1, tries, rc,
         r->step[0] ? r->step : "-", r->code, r->status, (unsigned)(r->expect ? r->len : 0), wait_ms);
      {
         unsigned w0 = now_ms();
         while (now_ms() - w0 < wait_ms && !(cancel && *cancel))
            sceKernelDelayThread(100 * 1000);
      }
      if (cancel && *cancel)
      {
         rc = NET_E_CANCEL;
         snprintf(r->err, sizeof(r->err), "Stopped.");
         set_step(r, "cancel", 0);
         break;
      }
   }
   free(cur);
   r->ms_total = now_ms() - t0;
   if (rc != NET_OK)
   {
      free(r->data);
      r->data = NULL;
      r->len = 0;
      r->expect = 0;
   }
   return rc;
}

int net_get(const char *url, net_resp *r, size_t max_bytes, volatile int *cancel,
            void (*progress)(void *ctx, size_t got, size_t total), void *ctx)
{
   return net_get_robust(url, r, max_bytes, cancel, progress, ctx, 1);
}

void net_resp_free(net_resp *r)
{
   if (!r)
      return;
   free(r->data);
   r->data = NULL;
   r->len = 0;
}

#ifdef XMB_NETDIAG
/* ---- XMB Net Test (net.h): every phase on its own ------------------------
 * The same resolve(), sockets, stream and tls_open() as net_get above, cut
 * into steps the diagnostic times and varies.  Not used by the app. */

#define PSO_SNDBUF      0x1001
#define ND_SOCKS        3

#ifdef XMB_NETTEST
int g_nettest_race_blackhole;   /* test builds: the port a racing connect's first SYN is lost to */
#endif

struct nd_conn
{
   url_t u;
   stream_t *s;              /* s->c.fd: the socket that connected */
   nd_opts o;
   struct sockaddr_in sa;
   int fd[ND_SOCKS];         /* sockets still connecting (-1 = closed or won) */
   int nfd;                  /* sockets opened so far */
   int last_err;
   unsigned t0, next;        /* connect start; the next racing socket, ms after t0 */
   int connected, reusable;
};

static void nd_fail(nd_times *t, const char *step, int code)
{
   snprintf(t->step, sizeof(t->step), "%s", step);
   t->code = code;
}

void nd_times_init(nd_times *t)
{
   memset(t, 0, sizeof(*t));
   t->dns_ms = t->conn_ms = t->tls_ms = t->first_ms = t->body_ms = t->total_ms = -1;
   t->lport = t->rcvbuf = t->sndbuf = -1;
   t->win = -1;
   t->tls_resumed = -1;
   t->clen = -1;
}

nd_conn *nd_new(const char *url, const nd_opts *o)
{
   nd_conn *c = (nd_conn *)calloc(1, sizeof(*c));
   int i;
   if (!c)
      return NULL;
   if (url_parse(url, &c->u) != 0 || !(c->s = (stream_t *)calloc(1, sizeof(stream_t))))
   {
      free(c);
      return NULL;
   }
   c->o = *o;
   if (!c->o.conn_ms)
      c->o.conn_ms = TCP_CONNECT_MS;
   if (!c->o.idle_ms)
      c->o.idle_ms = IO_IDLE_MS;
   c->s->c.fd = -1;
   c->s->c.cancel = o->cancel;
   c->s->c.idle_ms = c->o.idle_ms;
   c->s->c.conn_ms = c->o.conn_ms;
   c->s->c.dns_s = DNS_TIMEOUT_S;
   c->s->c.dns_retry = DNS_RETRY;
   c->s->tls = c->u.tls;
   for (i = 0; i < ND_SOCKS; i++)
      c->fd[i] = -1;
   return c;
}

int nd_resolve(nd_conn *c, nd_times *t)
{
   net_resp r;
   struct in_addr a;
   unsigned t0 = now_ms();
   int rc;
   memset(&r, 0, sizeof(r));
   rc = resolve(&c->s->c, c->u.host, &a, &r);
   t->dns_ms = (int)(now_ms() - t0);
   if (rc != NET_OK)
   {
      nd_fail(t, r.step[0] ? r.step : "dns", r.code);
      return rc;
   }
   memset(&c->sa, 0, sizeof(c->sa));
   c->sa.sin_len = sizeof(c->sa);
   c->sa.sin_family = AF_INET;
   c->sa.sin_port = htons((unsigned short)c->u.port);
   c->sa.sin_addr = a;
   return NET_OK;
}

/* one more socket, its buffers set, its SYN sent; -1 = failed at once */
static int nd_sock(nd_conn *c)
{
   int fd, one = 1, rc, e;
   if (c->nfd >= ND_SOCKS)
      return -1;
   fd = sceNetInetSocket(AF_INET, SOCK_STREAM, 0);
   if (fd < 0)
   {
      c->last_err = sceNetInetGetErrno();
      return -1;
   }
   sceNetInetSetsockopt(fd, PSO_SOL_SOCKET, PSO_NBIO, &one, sizeof(one));
   if (c->o.rcvbuf > 0)
      sceNetInetSetsockopt(fd, PSO_SOL_SOCKET, PSO_RCVBUF, &c->o.rcvbuf, sizeof(int));
   if (c->o.sndbuf > 0)
      sceNetInetSetsockopt(fd, PSO_SOL_SOCKET, PSO_SNDBUF, &c->o.sndbuf, sizeof(int));
#ifdef XMB_NETTEST
   if (g_nettest_race_blackhole && c->o.race_ms && c->nfd == 0)
   {
      /* test builds: a racing connect's FIRST SYN goes to a port that never
       * answers (ndserver.py's full queue), as if it had been lost */
      struct sockaddr_in bh = c->sa;
      bh.sin_port = htons((unsigned short)g_nettest_race_blackhole);
      rc = sceNetInetConnect(fd, (struct sockaddr *)&bh, sizeof(bh));
   }
   else
#endif
   rc = sceNetInetConnect(fd, (struct sockaddr *)&c->sa, sizeof(c->sa));
   if (rc < 0 && (e = sceNetInetGetErrno()) != PERR_EINPROGRESS && e != PERR_EAGAIN && e != 0)
   {
      c->last_err = e;
      sceNetInetClose(fd);
      c->nfd++;
      return -1;
   }
   c->fd[c->nfd++] = fd;
   return fd;
}

static void nd_close_pending(nd_conn *c)
{
   int i;
   for (i = 0; i < ND_SOCKS; i++)
      if (c->fd[i] >= 0)
      {
         sceNetInetClose(c->fd[i]);
         c->fd[i] = -1;
      }
}

int nd_connect_start(nd_conn *c, nd_times *t)
{
   c->t0 = now_ms();
   c->next = c->o.race_ms;
   c->connected = 0;
   if (nd_sock(c) < 0)
   {
      t->socks = c->nfd;
      t->conn_ms = (int)(now_ms() - c->t0);
      nd_fail(t, "connect", c->last_err);
      return NET_E_CONNECT;
   }
   t->socks = c->nfd;
   return NET_OK;
}

static void nd_won(nd_conn *c, int i, nd_times *t)
{
   struct sockaddr_in la;
   socklen_t ll = sizeof(la), l;
   int v, fd = c->fd[i];
   c->fd[i] = -1;
   nd_close_pending(c);                  /* the losers */
   c->s->c.fd = fd;
   c->connected = 1;
   t->conn_ms = (int)(now_ms() - c->t0);
   t->win = i;
   t->socks = c->nfd;
   memset(&la, 0, sizeof(la));
   if (sceNetInetGetsockname(fd, (struct sockaddr *)&la, &ll) >= 0)
      t->lport = ntohs(la.sin_port);
   v = 0;
   l = sizeof(v);
   if (sceNetInetGetsockopt(fd, PSO_SOL_SOCKET, PSO_RCVBUF, &v, &l) >= 0)
      t->rcvbuf = v;
   v = 0;
   l = sizeof(v);
   if (sceNetInetGetsockopt(fd, PSO_SOL_SOCKET, PSO_SNDBUF, &v, &l) >= 0)
      t->sndbuf = v;
}

int nd_connect_poll(nd_conn *c, nd_times *t, unsigned wait_ms)
{
   unsigned until = now_ms() + wait_ms;
   for (;;)
   {
      uint32_t fs[8];             /* the firmware's 256-bit set (see wait_fd) */
      struct SceNetInetTimeval tv;
      int i, r, maxfd = -1, live = 0;
      unsigned el;
      if (c->o.cancel && *c->o.cancel)
      {
         nd_close_pending(c);
         nd_fail(t, "cancel", 0);
         return NET_E_CANCEL;
      }
      memset(fs, 0, sizeof(fs));
      for (i = 0; i < c->nfd; i++)
         if (c->fd[i] >= 0)
         {
            fs[(unsigned)c->fd[i] >> 5] |= 1u << ((unsigned)c->fd[i] & 31);
            if (c->fd[i] > maxfd)
               maxfd = c->fd[i];
            live++;
         }
      if (!live)
      {
         t->conn_ms = (int)(now_ms() - c->t0);
         nd_fail(t, "connect", c->last_err);
         return NET_E_CONNECT;
      }
      /* a poll, then a 2 ms sleep below: never a select that blocks.  Two
       * connections polled in turn (the idle pair) each keep ~2 ms
       * resolution, and in PPSSPP -- whose clock stands still while a host
       * socket call blocks -- the 1.5 s racing timer runs in real time. */
      tv.tv_sec = 0;
      tv.tv_usec = 0;
      r = sceNetInetSelect(maxfd + 1, NULL, (fd_set *)fs, NULL, &tv);
      if (r < 0)
      {
         c->last_err = sceNetInetGetErrno();
         nd_close_pending(c);
         t->conn_ms = (int)(now_ms() - c->t0);
         nd_fail(t, "connect", c->last_err);
         return NET_E_CONNECT;
      }
      if (r > 0)
         for (i = 0; i < c->nfd; i++)
         {
            int fd = c->fd[i], soerr = 0;
            socklen_t sl = sizeof(soerr);
            if (fd < 0 || !(fs[(unsigned)fd >> 5] & (1u << ((unsigned)fd & 31))))
               continue;
            if (sceNetInetGetsockopt(fd, PSO_SOL_SOCKET, PSO_ERROR, &soerr, &sl) >= 0 && soerr)
            {
               c->last_err = soerr;
               sceNetInetClose(fd);
               c->fd[i] = -1;
               continue;
            }
            nd_won(c, i, t);
            return 1;
         }
      el = now_ms() - c->t0;
      if (el >= c->o.conn_ms)
      {
         nd_close_pending(c);
         t->conn_ms = (int)el;
         t->socks = c->nfd;
         nd_fail(t, "connect", 60);
         return NET_E_TIMEOUT;
      }
      /* racing: one more SYN on a new socket, the old ones kept */
      if (c->o.race_ms && c->nfd < ND_SOCKS && el >= c->next)
      {
         nd_sock(c);
         c->next += c->o.race_ms;
         t->socks = c->nfd;
      }
      if ((int)(now_ms() - until) >= 0)
         return 0;
      sceKernelDelayThread(2000);
   }
}

int nd_tls(nd_conn *c, nd_times *t)
{
   net_resp r;
   int rc;
   unsigned t0 = now_ms();
   if (!c->u.tls)
      return NET_OK;
   memset(&r, 0, sizeof(r));
   c->s->c.deadline = now_ms() + 60000u;
   rc = tls_open(&c->s->t, &c->s->c, c->u.host, 1, &r);
   if (rc == NET_E_TLS - 100)
   {
      /* no RSA suite taken: a new connection offering ECDSA as well (as http_once) */
      nd_times t2;
      int i;
      st_close(c->s);
      c->s->c.why = 0;
      c->connected = 0;
      c->nfd = 0;
      for (i = 0; i < ND_SOCKS; i++)
         c->fd[i] = -1;
      nd_times_init(&t2);
      rc = nd_connect_start(c, &t2);
      if (rc == NET_OK)
         while ((rc = nd_connect_poll(c, &t2, 250)) == 0)
            ;
      if (rc == 1)
         rc = tls_open(&c->s->t, &c->s->c, c->u.host, 0, &r);
      else
         set_step(&r, "connect", t2.code);
   }
   c->s->c.deadline = 0;
   t->tls_ms = (int)(now_ms() - t0);
   if (rc != NET_OK)
   {
      nd_fail(t, r.step[0] ? r.step : "tls", r.code);
      return rc < 0 ? rc : NET_E_TLS;
   }
   t->tls_resumed = c->s->t.v.calls == 0;
   return NET_OK;
}

int nd_open(nd_conn *c, nd_times *t)
{
   int rc;
   if ((rc = nd_resolve(c, t)) != NET_OK)
      return rc;
   if ((rc = nd_connect_start(c, t)) != NET_OK)
      return rc;
   while ((rc = nd_connect_poll(c, t, 250)) == 0)
      ;
   if (rc < 0)
      return rc;
   return nd_tls(c, t);
}

static int nd_grow(unsigned char **buf, size_t *cap, size_t need)
{
   unsigned char *n;
   size_t nc;
   if (need + 1 <= *cap)
      return 0;
   nc = *cap ? *cap * 2 : 65536;
   while (nc < need + 1)
      nc *= 2;
   n = (unsigned char *)realloc(*buf, nc);
   if (!n)
      return -1;
   *buf = n;
   *cap = nc;
   return 0;
}

int nd_request(nd_conn *c, const char *path, int head, int keep, size_t max, unsigned char **body, size_t *blen,
               nd_times *t)
{
   stream_t *s = c->s;
   char line[1024], req[1460];
   unsigned char scratch[2048], *buf = NULL;
   unsigned t0 = now_ms(), t1 = 0, t2 = 0;
   int rc = NET_OK, n, chunked = 0, have_len = 0, conn_close = 0, conn_ka = 0, http10 = 0, nobody = 0;
   size_t clen = 0, got = 0, cap = 0;
   if (body)
      *body = NULL;
   if (blen)
      *blen = 0;
   t->status = 0;
   t->bytes = 0;
   t->kept = 0;
   t->clen = -1;
   c->reusable = 0;
   if (!c->connected)
   {
      nd_fail(t, "connect", 0);
      return NET_E_CONNECT;
   }
   s->c.why = 0;
   s->c.past_deadline = 0;
   s->c.deadline = now_ms() + 60000u;
   n = snprintf(req, sizeof(req),
                "%s %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: GBAdhoc-XMB/0.2.0-beta.1 (net test)\r\n"
                "Accept: */*\r\nAccept-Encoding: identity\r\nConnection: %s\r\n\r\n",
                head ? "HEAD" : "GET", path ? path : c->u.path, c->u.host, keep ? "keep-alive" : "close");
   if (n <= 0 || (size_t)n >= sizeof(req))
   {
      nd_fail(t, "http", 0);
      rc = NET_E_PROTO;
      goto out;
   }
   if (st_write(s, req, (size_t)n) != 0)
   {
      rc = s->c.why == NET_E_CANCEL ? NET_E_CANCEL : s->c.why == NET_E_TIMEOUT ? NET_E_TIMEOUT : NET_E_CONNECT;
      nd_fail(t, "send", s->c.err_no);
      goto out;
   }
   t1 = now_ms();
   if ((rc = st_line(s, line, sizeof(line))) != 0 || strncmp(line, "HTTP/1.", 7) != 0)
   {
      nd_fail(t, "http", rc == NET_E_TIMEOUT ? 60 : s->c.err_no);
      rc = rc ? rc : NET_E_PROTO;
      goto out;
   }
   t2 = now_ms();
   t->first_ms = (int)(t2 - t1);
   http10 = line[7] == '0';
   t->status = atoi(line + 9);
   for (;;)
   {
      if ((rc = st_line(s, line, sizeof(line))) != 0)
         goto readfail;
      if (!line[0])
         break;
      if (hdr_is(line, "Content-Length"))
      {
         clen = (size_t)strtoul(hdr_val(line), NULL, 10);
         have_len = 1;
      }
      else if (hdr_is(line, "Transfer-Encoding") && strstr(hdr_val(line), "chunked"))
         chunked = 1;
      else if (hdr_is(line, "Connection"))
      {
         if (strncasecmp(hdr_val(line), "close", 5) == 0)
            conn_close = 1;
         else if (strncasecmp(hdr_val(line), "keep-alive", 10) == 0)
            conn_ka = 1;
      }
   }
   if (have_len)
      t->clen = (long)clen;
   if (chunked)
      have_len = 0;
   nobody = head || t->status == 204 || t->status == 304 || (t->status >= 100 && t->status < 200);
   if (nobody)
      goto done;
   if (have_len && clen > max)
   {
      nd_fail(t, "size", (int)(clen / 1024));
      rc = NET_E_TOOBIG;
      goto out;
   }
   if (body && have_len)
   {
      if (!(buf = (unsigned char *)malloc(clen + 1)))
      {
         nd_fail(t, "memory", (int)(clen / 1024));
         rc = NET_E_NOMEM;
         goto out;
      }
      cap = clen + 1;
   }
   if (chunked)
   {
      for (;;)
      {
         size_t ch;
         if ((rc = st_line(s, line, sizeof(line))) != 0)
            goto readfail;
         ch = (size_t)strtoul(line, NULL, 16);
         if (!ch)
         {
            /* trailers, then the blank line */
            do
            {
               if ((rc = st_line(s, line, sizeof(line))) != 0)
                  goto readfail;
            } while (line[0]);
            break;
         }
         if (got + ch > max)
         {
            nd_fail(t, "size", (int)((got + ch) / 1024));
            rc = NET_E_TOOBIG;
            goto out;
         }
         if (body && nd_grow(&buf, &cap, got + ch) != 0)
         {
            nd_fail(t, "memory", (int)((got + ch) / 1024));
            rc = NET_E_NOMEM;
            goto out;
         }
         while (ch)
         {
            size_t want = body ? ch : (ch < sizeof(scratch) ? ch : sizeof(scratch));
            n = st_read(s, body ? buf + got : scratch, want);
            if (n <= 0)
            {
               rc = n < 0 ? n : NET_E_PROTO;
               goto readfail;
            }
            got += (size_t)n;
            ch -= (size_t)n;
         }
         if ((rc = st_line(s, line, sizeof(line))) != 0)   /* CRLF after the chunk */
            goto readfail;
      }
   }
   else if (have_len)
   {
      while (got < clen)
      {
         size_t want = clen - got;
         if (!body && want > sizeof(scratch))
            want = sizeof(scratch);
         n = st_read(s, body ? buf + got : scratch, want);
         if (n <= 0)
         {
            rc = n < 0 ? n : NET_E_PROTO;
            goto readfail;
         }
         got += (size_t)n;
      }
   }
   else
   {
      conn_close = 1;                    /* the body ends where the server closes */
      for (;;)
      {
         if (body && nd_grow(&buf, &cap, got + 16384) != 0)
         {
            nd_fail(t, "memory", (int)(got / 1024));
            rc = NET_E_NOMEM;
            goto out;
         }
         n = st_read(s, body ? buf + got : scratch, body ? cap - got - 1 : sizeof(scratch));
         if (n < 0)
         {
            rc = n;
            goto readfail;
         }
         if (n == 0)
            break;
         got += (size_t)n;
         if (got > max)
         {
            nd_fail(t, "size", (int)(got / 1024));
            rc = NET_E_TOOBIG;
            goto out;
         }
      }
   }
done:
   t->kept = !conn_close && (!http10 || conn_ka) && (nobody || have_len || chunked);
   c->reusable = keep && t->kept;
   rc = NET_OK;
   if (body && buf)
   {
      buf[got] = 0;
      *body = buf;
      buf = NULL;
      if (blen)
         *blen = got;
   }
   goto out;
readfail:
   nd_fail(t, "read", rc == NET_E_TIMEOUT ? 60 : s->c.err_no);
out:
   t->bytes = (long)got;
   if (t2)
      t->body_ms = (int)(now_ms() - t2);
   t->total_ms = (int)(now_ms() - t0);
   free(buf);
   s->c.deadline = 0;
   if (rc != NET_OK)
      c->reusable = 0;
   return rc;
}

int nd_reusable(const nd_conn *c)
{
   return c->reusable;
}

void nd_free(nd_conn *c)
{
   if (!c)
      return;
   nd_close_pending(c);
   if (c->s)
   {
      st_close(c->s);
      free(c->s);
   }
   free(c);
}

int nd_buf_probe(int set, nd_bufprobe *p)
{
   int fd, v;
   socklen_t l;
   memset(p, 0, sizeof(*p));
   p->rcv_def = p->snd_def = p->rcv = p->snd = -1;
   fd = sceNetInetSocket(AF_INET, SOCK_STREAM, 0);
   if (fd < 0)
   {
      p->rcv_errno = sceNetInetGetErrno();
      return -1;
   }
   v = 0;
   l = sizeof(v);
   if (sceNetInetGetsockopt(fd, PSO_SOL_SOCKET, PSO_RCVBUF, &v, &l) >= 0)
      p->rcv_def = v;
   v = 0;
   l = sizeof(v);
   if (sceNetInetGetsockopt(fd, PSO_SOL_SOCKET, PSO_SNDBUF, &v, &l) >= 0)
      p->snd_def = v;
   if (set > 0)
   {
      if ((p->rcv_rc = sceNetInetSetsockopt(fd, PSO_SOL_SOCKET, PSO_RCVBUF, &set, sizeof(set))) < 0)
         p->rcv_errno = sceNetInetGetErrno();
      if ((p->snd_rc = sceNetInetSetsockopt(fd, PSO_SOL_SOCKET, PSO_SNDBUF, &set, sizeof(set))) < 0)
         p->snd_errno = sceNetInetGetErrno();
   }
   v = 0;
   l = sizeof(v);
   if (sceNetInetGetsockopt(fd, PSO_SOL_SOCKET, PSO_RCVBUF, &v, &l) >= 0)
      p->rcv = v;
   v = 0;
   l = sizeof(v);
   if (sceNetInetGetsockopt(fd, PSO_SOL_SOCKET, PSO_SNDBUF, &v, &l) >= 0)
      p->snd = v;
   sceNetInetClose(fd);
   return 0;
}

int nd_dns_fresh(const char *host, unsigned *ms, const char **via, int *fwrc, char *ip, int ipcap)
{
   conn_t cc;
   struct in_addr a;
   unsigned t0 = now_ms();
   int rc;
   memset(&cc, 0, sizeof(cc));
   cc.fd = -1;
   *via = "-";
   *fwrc = 0;
   if (ipcap)
      ip[0] = '\0';
   if (sceNetInetInetAton(host, &a) != 0)
   {
      *via = "literal";
      rc = NET_OK;
   }
   else
   {
      dns_cache_drop(host);
      rc = fw_resolve(&cc, host, &a, 5000u, fwrc);
      if (rc == NET_OK)
         *via = "fw";
      else if (udp_resolve(&cc, host, &a, 2000u) > 0)
      {
         *via = "udp";
         rc = NET_OK;
      }
      else
         rc = NET_E_DNS;
      if (rc == NET_OK)
         dns_cache_put(host, a);
   }
   *ms = now_ms() - t0;
   if (rc == NET_OK && ipcap)
   {
      const unsigned char *b = (const unsigned char *)&a;
      snprintf(ip, (size_t)ipcap, "%u.%u.%u.%u", b[0], b[1], b[2], b[3]);
   }
   return rc;
}
#endif
