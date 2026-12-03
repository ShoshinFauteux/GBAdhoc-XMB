/* newconn.c -- Settings > Network (see newconn.h).
 *
 * The firmware's network dialog (sceUtilityNetconf, CONNECTAP) only picks
 * among connections that already exist; a PSP with none had to quit to the
 * XMB's Network Settings.  This panel lists the saved connections plus
 * "New connection", and makes one here:
 *
 *   1. scan       sceNetApctl's scan (the access points in range, with their
 *                 security), on the network thread (jobs_net_call)
 *   2. pick       a network from the list
 *   3. password   the firmware's on-screen keyboard (sceUtilityOsk)
 *   4. security   from the scan; asked only when the scan did not say
 *   5. save       into the FIRST FREE slot, never over a saved connection
 *   6. test       connect to it and wait for an address
 *
 * WRITING A CONNECTION.  Through the firmware's own netparam functions
 * (sceUtility_netparam_internal: Create/Set/Copy/Delete), never the
 * registry directly:
 *   - CreateNetParam(n) makes connection n with the firmware's defaults
 *     (n = 0 is the scratch connection);
 *   - SetNetParam(param, &value) writes one value into connection 0;
 *   - CopyNetParam(0, n) copies it to n and commits it to flash.
 * That is how the XMB's own wizard (netconf_plugin.prx) saves; how each was
 * established (6.61 disassembly) is in docs/NEW-CONNECTION.md.  The slot is
 * the first one CheckNetParam calls exactly "no connection" (0x80110601);
 * any other answer stops the save.  If a step fails after the slot was
 * made, that slot -- and only it -- is deleted, so a failure never leaves a
 * half-written connection and a saved one is never touched.  The password
 * lives only in this file's buffers while needed, is never logged, and is
 * wiped (the scratch connection is reset after every save). */
#include <pspkernel.h>
#include <psputility.h>
#include <psputility_netparam.h>
#include <psputility_osk.h>
#include <pspnet_apctl.h>
#include <psppower.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "newconn.h"
#include "net.h"
#include "jobs.h"
#include "ui.h"
#include "util.h"

void ui_toast_ext(const char *msg, int tone);   /* ui.c */
void ui_network_try(int slot);                   /* main.c: connect to a saved connection */

#define NC_SLOTS 10      /* the XMB keeps at most 10 connections (slots 1..10) */
#define NC_MAXAP 24

/* ---- what the firmware calls things ------------------------------------- */

/* What the firmware stores, read from 6.61's utility.prx (the setter's
 * value check) and netconf_plugin.prx (the XMB's own wizard), see
 * docs/NEW-CONNECTION.md:
 *   param 2  auth_proto    0 none, 1 WEP 64, 2 WEP 128, 3 WPA-PSK (TKIP), 4 WPA-PSK (AES)
 *   param 3  wep_key       13-byte field: the key's bytes (5 or 13), zero-padded
 *   param 4  how_to_set_ip 0 DHCP
 *   param 21 wpa_key_type  1 passphrase (8..63 characters), 0 raw key (64 hex -> 32 bytes)
 *   param 22 wpa_key       64-byte field
 * Every value is passed by POINTER, ints too, and the setter copies the
 * whole field from it (the wrapper checks 128 bytes), so strings go in
 * zero-filled 128-byte buffers. */
#define NP_WPA_KEY_TYPE 21
#define NP_WPA_KEY      22
enum { AUTH_NONE = 0, AUTH_WEP64 = 1, AUTH_WEP128 = 2, AUTH_WPA_TKIP = 3, AUTH_WPA_AES = 4 };
#define NP_ERR_NOCONF 0x80110601   /* CheckNetParam: no connection in that slot */

/* what the panel offers (the firmware's Network Settings names) */
enum { KIND_NONE, KIND_WEP, KIND_WPA_TKIP, KIND_WPA_AES, KIND_UNKNOWN };
static const char *const KIND_NAME[] = { "None", "WEP", "WPA-PSK (TKIP)", "WPA-PSK (AES)", "?" };

/* ---- the scan (sceNetApctl, user mode) ----------------------------------
 * stubs in newconn_stubs.S; see there for the NIDs and their sources */
int sceNetApctlScanUser(void);
int sceNetApctlGetBSSDescIDListUser(unsigned *size, void *buf);
int sceNetApctlGetBSSDescEntryUser(int id, int info, void *out);
enum { BSS_BSSID = 0, BSS_SSID = 1, BSS_SSID_LEN = 2, BSS_CHANNEL = 3, BSS_RSSI = 4, BSS_SECURITY = 5 };

typedef struct
{
   char ssid[33];
   int rssi;      /* 0..100 */
   int chan;
   int kind;      /* KIND_* */
   int sec_raw;   /* the scan's own security number (the log) */
} ap_t;

/* ---- state ----------------------------------------------------------------- */

enum
{
   S_OFF,
   S_PICK,        /* saved connections + "New connection" */
   S_NONE,        /* none saved: "Set up a new connection" */
   S_BUSY,        /* a step runs on the network thread (spinner) */
   S_LIST,        /* the networks found */
   S_KIND,        /* which security (the scan did not say) */
   S_RESULT       /* done or failed: rows of what to do next */
};
enum { OP_NONE, OP_SCAN, OP_SAVE_TEST, OP_DELETE };
/* S_RESULT rows */
enum { R_OK, R_RETYPE, R_KEEP, R_REMOVE, R_RESCAN, R_CLOSE };

static int g_s = S_OFF;
static double g_t0;
static int g_sel, g_top;
static char g_title[64], g_body[300];

static int g_slots[NC_SLOTS], g_nslots;
static char g_names[NC_SLOTS][40];

static ap_t g_ap[NC_MAXAP];
static volatile int g_nap;
static int g_pick = -1;        /* the network picked (index in g_ap) */
static int g_kind;             /* its security (KIND_*) */
static char g_key[72];         /* the password, while it is needed */

static int g_rows[8], g_nrows; /* S_RESULT */

/* the step on the network thread */
static volatile int g_op, g_op_done, g_op_rc;
static volatile int g_cancel;
static char g_op_msg[200];
static volatile int g_new_slot;   /* the slot this panel wrote, 0 = none */
static int g_then_key;            /* after OP_DELETE: the keyboard again */

/* the keyboard */
static SceUtilityOskParams g_osk;
static SceUtilityOskData g_oskd;
static unsigned short g_osk_desc[64], g_osk_in[2], g_osk_out[72];
static int g_osk_on;
static char g_osk_inject[72];
static int g_osk_inject_set;
static int g_test_none;           /* harness nc:none: list no saved connection */
static int g_test_sec = -1;       /* harness nc:sec=N: every network scans as security N */

/* ---- the firmware side (network thread) ----------------------------------- */

/* 1 = the slot is free (CheckNetParam says exactly "no such connection"),
 * 0 = it holds one, -1 = some other answer (then nothing is written) */
static int slot_free(int s)
{
   int rc = sceUtilityCheckNetParam(s);
   if (rc == 0)
      return 0;
   return (unsigned)rc == NP_ERR_NOCONF ? 1 : -1;
}

static void op_scan(void)
{
   unsigned size, *buf;
   int rc, i, n;
   unsigned t0 = (unsigned)(sceKernelGetSystemTimeWide() / 1000);
   g_nap = 0;
   net_disconnect();           /* a scan needs apctl idle */
   if ((rc = sceNetApctlScanUser()) < 0)
   {
      snprintf(g_op_msg, sizeof(g_op_msg), "The scan did not start (0x%08X)", (unsigned)rc);
      g_op_rc = rc;
      return;
   }
   /* apctl goes SCANNING, then back to DISCONNECTED when the scan is
    * complete (SCAN_COMPLETE); at most 10 s.  If SCANNING is never seen
    * (a scan quicker than the poll), 1 s of DISCONNECTED ends it. */
   {
      int seen = 0, st;
      for (i = 0; i < 100; i++)
      {
         sceKernelDelayThread(100 * 1000);
         st = -1;
         if (sceNetApctlGetState(&st) < 0)
            break;
         if (st == PSP_NET_APCTL_STATE_SCANNING)
            seen = 1;
         else if (st == PSP_NET_APCTL_STATE_DISCONNECTED && (seen || i >= 10))
            break;
      }
      LOG("newconn: scan state %d after %d ms (scanning seen %d)", st, (i + 1) * 100, seen);
   }
   buf = (unsigned *)malloc(8 * 64);
   if (!buf)
   {
      snprintf(g_op_msg, sizeof(g_op_msg), "Out of memory");
      g_op_rc = -1;
      return;
   }
   size = 8 * 64;
   rc = sceNetApctlGetBSSDescIDListUser(&size, buf);
   if (rc < 0)
   {
      free(buf);
      snprintf(g_op_msg, sizeof(g_op_msg), "The scan found nothing it could list (0x%08X)", (unsigned)rc);
      g_op_rc = rc;
      return;
   }
   /* entries of 8 bytes: { next, id } */
   n = (int)(size / 8);
   for (i = 0; i < n && g_nap < NC_MAXAP; i++)
   {
      int id = (int)buf[i * 2 + 1], j, dup = -1;
      unsigned char ssid[36];
      unsigned len = 0, sec = 0, ch = 0;
      unsigned char rssi = 0;
      ap_t a;
      memset(ssid, 0, sizeof(ssid));
      if (sceNetApctlGetBSSDescEntryUser(id, BSS_SSID, ssid) < 0)
         continue;
      sceNetApctlGetBSSDescEntryUser(id, BSS_SSID_LEN, &len);
      sceNetApctlGetBSSDescEntryUser(id, BSS_CHANNEL, &ch);
      sceNetApctlGetBSSDescEntryUser(id, BSS_RSSI, &rssi);
      sceNetApctlGetBSSDescEntryUser(id, BSS_SECURITY, &sec);
      if (g_test_sec >= 0)
         sec = (unsigned)g_test_sec;
      if (len > 32) len = 32;
      if (len == 0 || ssid[0] == 0)
         continue;               /* a hidden network: not listed */
      memset(&a, 0, sizeof(a));
      memcpy(a.ssid, ssid, len);
      a.rssi = rssi > 100 ? 100 : rssi;
      a.chan = (int)ch;
      /* the firmware's security type (SceNetApctlInfo's: 0 none, 1 WEP,
       * 2 WPA (TKIP), 3 unsupported, 4 WPA (AES)); anything else asks */
      a.kind = sec == 0 ? KIND_NONE : sec == 1 ? KIND_WEP : sec == 2 ? KIND_WPA_TKIP : sec == 4 ? KIND_WPA_AES
                                                                                             : KIND_UNKNOWN;
      a.sec_raw = (int)sec;
      /* one row per name: the strongest */
      for (j = 0; j < g_nap; j++)
         if (strcmp(g_ap[j].ssid, a.ssid) == 0)
            dup = j;
      if (dup >= 0)
      {
         if (a.rssi > g_ap[dup].rssi)
            g_ap[dup] = a;
         continue;
      }
      g_ap[g_nap++] = a;
      LOG("newconn: ap \"%s\" ch %d signal %d security %d", a.ssid, a.chan, a.rssi, a.sec_raw);
   }
   free(buf);
   /* strongest first */
   for (i = 1; i < g_nap; i++)
   {
      ap_t t = g_ap[i];
      int j = i;
      while (j > 0 && g_ap[j - 1].rssi < t.rssi)
      {
         g_ap[j] = g_ap[j - 1];
         j--;
      }
      g_ap[j] = t;
   }
   LOG("newconn: scan %d entries, %d networks, %u ms", n, g_nap,
       (unsigned)(sceKernelGetSystemTimeWide() / 1000) - t0);
   g_op_rc = 0;
}

/* undo: only ever the slot this panel created, and only if it is there */
static void drop_new_slot(int s)
{
   int rc;
   if (s < 1 || slot_free(s) != 0)
      return;
   rc = sceUtilityDeleteNetParam(s);
   LOG("newconn: removed connection %d (0x%08X)", s, (unsigned)rc);
}

/* the scratch connection 0 back to the firmware's defaults: what the XMB's
 * wizard does before and after every save.  It also wipes the password
 * from the registry's slot 0. */
static int scratch_reset(void)
{
   sceUtilityDeleteNetParam(0);     /* fails harmlessly when there is none */
   return sceUtilityCreateNetParam(0);
}

static int set_int(int p, int v)
{
   int rc = sceUtilitySetNetParam(p, &v);
   if (rc < 0)
      LOG("newconn: SetNetParam(%d) 0x%08X", p, (unsigned)rc);
   return rc;
}

static int set_buf(int p, const void *d, size_t n)
{
   unsigned char b[128];
   int rc;
   memset(b, 0, sizeof(b));
   memcpy(b, d, n > sizeof(b) ? sizeof(b) : n);
   rc = sceUtilitySetNetParam(p, b);
   memset(b, 0, sizeof(b));
   if (rc < 0)
      LOG("newconn: SetNetParam(%d) 0x%08X", p, (unsigned)rc);
   return rc;
}

static int hexval(char c)
{
   return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : 0;
}

/* "1A2B..." -> bytes; returns the byte count */
static size_t unhex(const char *k, unsigned char *out)
{
   size_t n = strlen(k) / 2, i;
   for (i = 0; i < n; i++)
      out[i] = (unsigned char)(hexval(k[2 * i]) << 4 | hexval(k[2 * i + 1]));
   return n;
}

/* fill the scratch connection 0 (reset first) with this network */
static int fill_scratch(const ap_t *a, int kind, const char *key)
{
   unsigned char kb[64];
   size_t kn = strlen(key);
   int rc = scratch_reset();
   if (rc < 0)
   {
      LOG("newconn: CreateNetParam(0) 0x%08X", (unsigned)rc);
      return rc;
   }
   if ((rc = set_buf(PSP_NETPARAM_NAME, a->ssid, strlen(a->ssid))) < 0) return rc;
   if ((rc = set_buf(PSP_NETPARAM_SSID, a->ssid, strlen(a->ssid))) < 0) return rc;
   if (kind == KIND_WEP)
   {
      /* 5/13 characters are the key's bytes; 10/26 hex digits are its bytes written out */
      size_t n = (kn == 10 || kn == 26) ? unhex(key, kb) : (memcpy(kb, key, kn), kn);
      if ((rc = set_int(PSP_NETPARAM_SECURE, n == 5 ? AUTH_WEP64 : AUTH_WEP128)) < 0) return rc;
      rc = set_buf(PSP_NETPARAM_WEPKEY, kb, n);
   }
   else if (kind == KIND_WPA_TKIP || kind == KIND_WPA_AES)
   {
      int raw = kn == 64;
      size_t n = raw ? unhex(key, kb) : (memcpy(kb, key, kn), kn);
      if ((rc = set_int(PSP_NETPARAM_SECURE, kind == KIND_WPA_AES ? AUTH_WPA_AES : AUTH_WPA_TKIP)) < 0) return rc;
      if ((rc = set_int(NP_WPA_KEY_TYPE, raw ? 0 : 1)) < 0) return rc;
      rc = set_buf(NP_WPA_KEY, kb, n);
   }
   else
      rc = set_int(PSP_NETPARAM_SECURE, AUTH_NONE);
   memset(kb, 0, sizeof(kb));
   if (rc < 0) return rc;
   /* address by DHCP; DNS and proxy stay the firmware's defaults (automatic, none) */
   return set_int(PSP_NETPARAM_IS_STATIC_IP, 0);
}

/* write the connection: 0 = saved in g_new_slot, else g_op_msg says why
 * and nothing is left behind.
 *
 * The XMB's wizard (netconf_plugin, 6.61): reset scratch 0, Create(n) in the
 * first free slot of 1..10, Set each value into 0, Copy(0, n), reset 0;
 * on an error it deletes n.  Same here, with one change: everything goes
 * into 0 BEFORE Create(n), because Create(n) at once makes a visible, blank
 * connection, so the window in which a crash could leave one is a single
 * Create + Copy.  Suspend is held off meanwhile (every call writes flash). */
static int save_profile(const ap_t *a, int kind, const char *key)
{
   int slot = 0, rc, i, f;
   netData d;
   scePowerLock(0);
   rc = fill_scratch(a, kind, key);
   if (rc < 0)
   {
      snprintf(g_op_msg, sizeof(g_op_msg), "The connection could not be prepared (0x%08X); nothing was saved.",
               (unsigned)rc);
      goto out;
   }
   for (i = 1; i <= NC_SLOTS && !slot; i++)
   {
      f = slot_free(i);
      if (f < 0)
      {
         snprintf(g_op_msg, sizeof(g_op_msg), "The PSP gave an odd answer about connection %d; nothing was saved.", i);
         rc = -1;
         goto out;
      }
      if (f)
         slot = i;
   }
   if (!slot)
   {
      snprintf(g_op_msg, sizeof(g_op_msg),
               "This PSP already has %d connections, the most it keeps. Delete one in the XMB's Network Settings first.",
               NC_SLOTS);
      rc = -1;
      goto out;
   }
   LOG("newconn: saving \"%s\" (%s) into free slot %d", a->ssid, KIND_NAME[kind], slot);
   rc = sceUtilityCreateNetParam(slot);
   if (rc >= 0)
   {
      rc = sceUtilityCopyNetParam(0, slot);
      if (rc < 0)
         LOG("newconn: CopyNetParam(0, %d) 0x%08X", slot, (unsigned)rc);
   }
   else
      LOG("newconn: CreateNetParam(%d) 0x%08X", slot, (unsigned)rc);
   /* read it back: the slot holds this network, with this security */
   if (rc >= 0)
   {
      netData s2;
      memset(&d, 0, sizeof(d));
      memset(&s2, 0, sizeof(s2));
      if (slot_free(slot) != 0 || sceUtilityGetNetParam(slot, PSP_NETPARAM_SSID, &d) < 0 ||
          strncmp(d.asString, a->ssid, 32) != 0 || sceUtilityGetNetParam(slot, PSP_NETPARAM_SECURE, &s2) < 0)
      {
         LOG("newconn: read-back of slot %d failed (ssid \"%.32s\")", slot, d.asString);
         rc = -1;
      }
      else
         LOG("newconn: slot %d reads back ssid \"%.32s\" auth %u", slot, d.asString, (unsigned)s2.asUint);
   }
   if (rc < 0)
   {
      snprintf(g_op_msg, sizeof(g_op_msg), "The connection could not be saved (0x%08X); nothing was kept.",
               (unsigned)rc);
      drop_new_slot(slot);
      goto out;
   }
   g_new_slot = slot;
   LOG("newconn: saved as connection %d", slot);
out:
   scratch_reset();
   scePowerUnlock(0);
   return rc < 0 ? -1 : 0;
}

static void op_save_test(void)
{
   int rc;
   unsigned code;
   const ap_t *a = &g_ap[g_pick];
   rc = save_profile(a, g_kind, g_key);
   memset(g_key, 0, sizeof(g_key));
   if (rc < 0)
   {
      g_op_rc = -1;
      return;
   }
   snprintf(g_op_msg, sizeof(g_op_msg), "Saved. Connecting to \"%s\"\xE2\x80\xA6", a->ssid);
   rc = net_connect(g_new_slot, &g_cancel);
   if (rc == NET_OK)
   {
      char ssid[40], ip[32];
      net_info(ssid, sizeof(ssid), ip, sizeof(ip));
      LOG("newconn: connection %d online, ip %s", g_new_slot, ip);
      snprintf(g_op_msg, sizeof(g_op_msg), "Connected to \"%s\" (%s). It is saved on this PSP as connection %d.",
               a->ssid, ip, g_new_slot);
      g_op_rc = 0;
      return;
   }
   {
      const char *step = net_last_error(&code);
      const char *nm = net_apctl_err_name(code);
      LOG("newconn: test of connection %d failed: %s 0x%08X", g_new_slot, step, code);
      snprintf(g_op_msg, sizeof(g_op_msg), "Saved, but it did not connect: %s (0x%08X).%s", nm[0] ? nm : step, code,
               g_kind == KIND_NONE ? "" : " A wrong password looks like this too.");
   }
   net_apctl_reset();
   g_op_rc = 1;
}

static void op_delete(void)
{
   drop_new_slot(g_new_slot);
   g_new_slot = 0;
   g_op_rc = 0;
}

static void op_run(void)
{
   switch (g_op)
   {
   case OP_SCAN: op_scan(); break;
   case OP_SAVE_TEST: op_save_test(); break;
   case OP_DELETE: op_delete(); break;
   }
   g_op_done = 1;
}

static void busy(int op, const char *title, const char *msg)
{
   g_s = S_BUSY;
   snprintf(g_title, sizeof(g_title), "%s", title);
   snprintf(g_op_msg, sizeof(g_op_msg), "%s", msg);
   g_op = op;
   g_op_done = 0;
   g_op_rc = 0;
   g_cancel = 0;
   g_t0 = now_s();
   jobs_net_call(op_run);
}

/* ---- screens ---------------------------------------------------------------- */

static void to_pick(void)
{
   int i;
   g_nslots = g_test_none ? 0 : net_profiles(g_slots, NC_SLOTS);
   for (i = 0; i < g_nslots; i++)
      if (net_profile_name(g_slots[i], g_names[i], sizeof(g_names[i])) < 0 || !g_names[i][0])
         snprintf(g_names[i], sizeof(g_names[i]), "Connection %d", g_slots[i]);
   g_sel = g_top = 0;
   g_t0 = now_s();
   if (g_nslots == 0)
   {
      g_s = S_NONE;
      snprintf(g_title, sizeof(g_title), "No Wi-Fi connection yet");
      snprintf(g_body, sizeof(g_body),
               "This PSP has no saved Wi-Fi connection. Set one up here: pick your network from a scan and type "
               "its password. It is saved like one made in the XMB's Network Settings.");
   }
   else
   {
      g_s = S_PICK;
      snprintf(g_title, sizeof(g_title), "Wi-Fi");
      if (jobs_online() == 1)
      {
         char s[40];
         jobs_net_info(s, sizeof(s));
         snprintf(g_body, sizeof(g_body),
                  "Connected to \"%s\". A new connection scans for networks, which ends this one first.", s);
      }
      else
         snprintf(g_body, sizeof(g_body), "Connect with a saved connection, or set up a new one.");
   }
}

static void to_list(void)
{
   g_s = S_LIST;
   g_sel = g_top = 0;
   g_t0 = now_s();
   snprintf(g_title, sizeof(g_title), "Choose your network");
   if (g_op_rc < 0)
      snprintf(g_body, sizeof(g_body), "%s", g_op_msg);
   else if (g_nap == 0)
      snprintf(g_body, sizeof(g_body), "No network found. Check that the Wi-Fi switch is on and the router is near.");
   else
      g_body[0] = 0;
}

static void result(const char *title, const int *rows, int n)
{
   int i;
   g_s = S_RESULT;
   g_sel = g_top = 0;
   snprintf(g_title, sizeof(g_title), "%s", title);
   snprintf(g_body, sizeof(g_body), "%s", g_op_msg);
   LOG("newconn: %s: %s", title, g_op_msg);
   for (i = 0; i < n && i < 8; i++)
      g_rows[i] = rows[i];
   g_nrows = n;
}

/* ---- the keyboard ----------------------------------------------------------- */

static void u16_from(unsigned short *o, int cap, const char *s)
{
   int i = 0;
   while (*s && i < cap - 1)
      o[i++] = (unsigned char)*s++;
   o[i] = 0;
}

static void after_key(void);

static void osk_open(void)
{
   char d[96];
   int rc;
   if (g_osk_inject_set)
   {
      /* harness: no keyboard, this text */
      snprintf(g_key, sizeof(g_key), "%s", g_osk_inject);
      g_osk_inject_set = 0;
      memset(g_osk_inject, 0, sizeof(g_osk_inject));
      after_key();
      return;
   }
   snprintf(d, sizeof(d), "Password for %s", g_ap[g_pick].ssid);
   u16_from(g_osk_desc, 64, d);
   memset(g_osk_in, 0, sizeof(g_osk_in));
   memset(g_osk_out, 0, sizeof(g_osk_out));
   memset(&g_oskd, 0, sizeof(g_oskd));
   g_oskd.language = PSP_UTILITY_OSK_LANGUAGE_DEFAULT;
   g_oskd.inputtype = PSP_UTILITY_OSK_INPUTTYPE_ALL;
   g_oskd.lines = 1;
   g_oskd.desc = g_osk_desc;
   g_oskd.intext = g_osk_in;
   g_oskd.outtextlength = 72;
   g_oskd.outtextlimit = 64;     /* a WPA passphrase is 8..63, a raw key 64 hex */
   g_oskd.outtext = g_osk_out;
   memset(&g_osk, 0, sizeof(g_osk));
   g_osk.base.size = sizeof(g_osk);
   sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_LANGUAGE, &g_osk.base.language);
   g_osk.base.buttonSwap = PSP_UTILITY_ACCEPT_CROSS;
   g_osk.base.graphicsThread = 17;
   g_osk.base.accessThread = 19;
   g_osk.base.fontThread = 18;
   g_osk.base.soundThread = 16;
   g_osk.datacount = 1;
   g_osk.data = &g_oskd;
   rc = sceUtilityOskInitStart(&g_osk);
   if (rc < 0)
   {
      char m[120];
      snprintf(m, sizeof(m), "The keyboard could not open (0x%08X)", (unsigned)rc);
      LOG("newconn: %s", m);
      ui_toast_ext(m, 2);
      return;
   }
   g_osk_on = 1;
}

int nc_osk_running(void)
{
   return g_osk_on;
}

void nc_osk_update(void)
{
   switch (sceUtilityOskGetStatus())
   {
   case PSP_UTILITY_DIALOG_VISIBLE:
      sceUtilityOskUpdate(1);
      break;
   case PSP_UTILITY_DIALOG_QUIT:
      sceUtilityOskShutdownStart();
      break;
   case PSP_UTILITY_DIALOG_NONE:
   case PSP_UTILITY_DIALOG_FINISHED:
      g_osk_on = 0;
      if (g_oskd.result == PSP_UTILITY_OSK_RESULT_CANCELLED)
      {
         memset(g_osk_out, 0, sizeof(g_osk_out));
         return;              /* back on the list */
      }
      {
         int i;
         for (i = 0; i < 71 && g_osk_out[i]; i++)
            g_key[i] = g_osk_out[i] < 0x80 ? (char)g_osk_out[i] : '?';
         g_key[i] = 0;
         memset(g_osk_out, 0, sizeof(g_osk_out));
      }
      after_key();
      break;
   default:
      break;
   }
}

void nc_test(const char *what)
{
   if (strcmp(what, "none") == 0)
      g_test_none = 1;
   else if (strncmp(what, "sec=", 4) == 0)
      g_test_sec = atoi(what + 4);
}

void nc_osk_inject(const char *text)
{
   snprintf(g_osk_inject, sizeof(g_osk_inject), "%s", text);
   g_osk_inject_set = 1;
}

static int is_hex(const char *s, size_t n)
{
   size_t i;
   for (i = 0; i < n; i++)
      if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f') || (s[i] >= 'A' && s[i] <= 'F')))
         return 0;
   return 1;
}

/* a password the firmware would refuse is caught here: "" = fine */
static const char *key_problem(int kind, const char *k)
{
   size_t n = strlen(k), i;
   for (i = 0; i < n; i++)
      if ((unsigned char)k[i] < 0x20 || (unsigned char)k[i] > 0x7E)
         return "The password can only use plain letters, digits and symbols.";
   if (kind == KIND_WEP)
      return n == 5 || n == 13 || ((n == 10 || n == 26) && is_hex(k, n)) ? ""
             : "A WEP key is 5 or 13 characters, or 10 or 26 hex digits.";
   if (kind == KIND_WPA_TKIP || kind == KIND_WPA_AES)
      return (n >= 8 && n <= 63) || (n == 64 && is_hex(k, n)) ? "" : "A WPA password is 8 to 63 characters.";
   return "";
}

static void after_key(void)
{
   const char *p = key_problem(g_kind, g_key);
   if (p[0])
   {
      memset(g_key, 0, sizeof(g_key));
      ui_toast_ext(p, 1);
      return;                 /* still on the list: X types it again */
   }
   busy(OP_SAVE_TEST, "Setting up", "Saving the connection\xE2\x80\xA6");
}

/* a network chosen: its security known -> password; unknown -> ask */
static void chose_network(int i)
{
   g_pick = i;
   g_kind = g_ap[i].kind;
   if (g_kind == KIND_UNKNOWN)
   {
      g_s = S_KIND;
      g_sel = 0;                 /* rows: AES (the likeliest today), TKIP, WEP, None */
      g_top = 0;
      snprintf(g_title, sizeof(g_title), "Security of \"%.32s\"", g_ap[i].ssid);
      if (g_ap[i].sec_raw == 3)
         /* the firmware's "unsupported": a WPA2- or WPA3-only router (ARK-4's
          * wpa2 option makes a WPA2 router scan as WPA-PSK (AES) instead) */
         snprintf(g_body, sizeof(g_body),
                  "The PSP reports this network's security as unsupported: usually WPA2 or WPA3 only. Turn on "
                  "ARK-4's WPA2 option and choose WPA-PSK (AES), or set the router to WPA/WPA2 mixed mode.");
      else
         snprintf(g_body, sizeof(g_body),
                  "The scan did not say. Choose what the router uses (a WPA2 router: WPA-PSK (AES)).");
      return;
   }
   if (g_kind == KIND_NONE)
   {
      g_key[0] = 0;
      busy(OP_SAVE_TEST, "Setting up", "Saving the connection\xE2\x80\xA6");
      return;
   }
   osk_open();
}

/* ---- public ----------------------------------------------------------------- */

/* the log only: how each saved connection is set up (never a key), which
 * shows the firmware's own numbers for security next to a known router */
static void log_profiles(void)
{
   int i;
   for (i = 0; i < g_nslots; i++)
   {
      netData sec, wt, ip;
      memset(&sec, 0, sizeof(sec));
      memset(&wt, 0, sizeof(wt));
      memset(&ip, 0, sizeof(ip));
      sceUtilityGetNetParam(g_slots[i], PSP_NETPARAM_SECURE, &sec);
      sceUtilityGetNetParam(g_slots[i], NP_WPA_KEY_TYPE, &wt);
      sceUtilityGetNetParam(g_slots[i], PSP_NETPARAM_IS_STATIC_IP, &ip);
      LOG("newconn: saved connection %d \"%s\": auth %u wpa_key_type %u ip_mode %u", g_slots[i], g_names[i],
          (unsigned)sec.asUint, (unsigned)wt.asUint, (unsigned)ip.asUint);
   }
}

void nc_open(void)
{
   if (g_s != S_OFF)
      return;
   g_new_slot = 0;
   to_pick();
   log_profiles();
}

int nc_active(void)
{
   return g_s != S_OFF;
}

static void close_panel(void)
{
   memset(g_key, 0, sizeof(g_key));
   g_s = S_OFF;
}

static int nrows(void)
{
   switch (g_s)
   {
   case S_PICK: return g_nslots + 1;
   case S_NONE: return 2;
   case S_LIST: return g_nap + 1;
   case S_KIND: return 4;
   case S_RESULT: return g_nrows;
   default: return 0;
   }
}

void nc_key(int k)
{
   int n = nrows();
   if (g_s == S_BUSY)
   {
      if (k == K_CIRCLE && g_op == OP_SAVE_TEST)
         g_cancel = 1;         /* the test stops; the connection stays saved */
      return;
   }
   if (k == K_UP && n) g_sel = (g_sel + n - 1) % n;
   else if (k == K_DOWN && n) g_sel = (g_sel + 1) % n;
   else if (k == K_CIRCLE)
   {
      if (g_s == S_LIST || g_s == S_KIND)
      {
         if (g_s == S_KIND) { to_list(); return; }
         to_pick();
         if (g_s == S_NONE) g_sel = 0;
         return;
      }
      close_panel();
   }
   else if (k == K_CROSS)
   {
      switch (g_s)
      {
      case S_PICK:
         if (g_sel < g_nslots)
         {
            int s = g_slots[g_sel];
            close_panel();
            ui_network_try(s);
         }
         else
            busy(OP_SCAN, "Looking for networks", "Scanning\xE2\x80\xA6");
         break;
      case S_NONE:
         if (g_sel == 0) busy(OP_SCAN, "Looking for networks", "Scanning\xE2\x80\xA6");
         else close_panel();
         break;
      case S_LIST:
         if (g_sel < g_nap) chose_network(g_sel);
         else busy(OP_SCAN, "Looking for networks", "Scanning\xE2\x80\xA6");
         break;
      case S_KIND:
         g_kind = KIND_NONE + 3 - g_sel;  /* rows: AES, TKIP, WEP, None */
         if (g_kind == KIND_NONE) { g_key[0] = 0; busy(OP_SAVE_TEST, "Setting up", "Saving the connection\xE2\x80\xA6"); }
         else osk_open();
         break;
      case S_RESULT:
         switch (g_rows[g_sel])
         {
         case R_OK: case R_KEEP: case R_CLOSE:
            close_panel();
            jobs_net_retry();   /* the app picks the connection up (or tries the saved ones) */
            break;
         case R_RETYPE:
            /* the connection this panel saved goes, then the keyboard again */
            busy(OP_DELETE, "Setting up", "Removing the connection that did not workâ¦");
            g_then_key = 1;
            break;
         case R_REMOVE:
            busy(OP_DELETE, "Setting up", "Removing it\xE2\x80\xA6");
            break;
         case R_RESCAN:
            busy(OP_SCAN, "Looking for networks", "Scanning\xE2\x80\xA6");
            break;
         }
         break;
      }
   }
   if (g_sel < g_top) g_top = g_sel;
   if (g_sel >= g_top + 6) g_top = g_sel - 5;
}

/* a step finished on the network thread: the next screen */
static void step_done(void)
{
   int op = g_op, rc = g_op_rc;
   (void)rc;
   g_op = OP_NONE;
   switch (op)
   {
   case OP_SCAN:
      to_list();
      break;
   case OP_SAVE_TEST:
      if (rc == 0)
      {
         static const int r[] = { R_OK };
         result("Connected", r, 1);
      }
      else if (rc == 1)
      {
         /* saved but not connected: a wrong password, or out of range */
         static const int r[] = { R_RETYPE, R_KEEP, R_REMOVE };
         if (g_kind == KIND_NONE)
            result("It did not connect", r + 1, 2);
         else
            result("It did not connect", r, 3);
      }
      else
      {
         static const int r[] = { R_RESCAN, R_CLOSE };
         result("Not saved", r, 2);
      }
      break;
   case OP_DELETE:
      if (g_then_key)
      {
         g_then_key = 0;
         to_list();
         g_sel = g_pick;
         osk_open();
      }
      else
         to_pick();
      break;
   }
}

static const char *row_label(int i)
{
   switch (g_s)
   {
   case S_PICK:
      if (i < g_nslots) return g_names[i];
      return "New connection\xE2\x80\xA6";
   case S_NONE:
      return i == 0 ? "Set up a new connection" : "Not now";
   case S_LIST:
      if (i < g_nap) return g_ap[i].ssid;
      return "Scan again";
   case S_KIND:
      return KIND_NAME[KIND_NONE + 3 - i];
   case S_RESULT:
      switch (g_rows[i])
      {
      case R_OK: return "OK";
      case R_RETYPE: return "Type the password again";
      case R_KEEP: return "Keep it saved";
      case R_REMOVE: return "Remove it";
      case R_RESCAN: return "Scan again";
      default: return "Close";
      }
   }
   return "";
}

static const char *row_note(int i, char *buf, size_t cap)
{
   if (g_s == S_LIST && i < g_nap)
   {
      snprintf(buf, cap, "%s \xC2\xB7 %d%%", KIND_NAME[g_ap[i].kind], g_ap[i].rssi);
      return buf;
   }
   if (g_s == S_PICK && i < g_nslots)
   {
      snprintf(buf, cap, "connection %d", g_slots[i]);
      return buf;
   }
   return "";
}

void nc_draw(void)
{
   float w = 380, h, y, pop;
   int i, n, st[6], ln[6], nl = 0;
   static const hint H_LIST[] = { { HG_CROSS, "Choose" }, { HG_CIRCLE, "Back" } };
   static const hint H_BUSY[] = { { HG_CIRCLE, "Stop" } };
   if (g_s == S_OFF)
      return;
   if (g_s == S_BUSY && g_op_done)
      step_done();
   if (g_s == S_OFF)
      return;
   n = nrows();
   pop = (float)((now_s() - g_t0) / 0.25);
   kit_scrim(1);
   if (g_s == S_BUSY && jobs_net_busy())
      nl = text_wrap(XF_400_12, "Waiting for the connection attempt that is runningâ¦", w - 28, 4, st, ln);
   else if (g_s == S_BUSY)
      nl = text_wrap(XF_400_12, g_op_msg, w - 28, 4, st, ln);
   else if (g_body[0])
      nl = text_wrap(XF_400_12, g_body, w - 28, 6, st, ln);
   h = 11 + 17.75f + 8 + nl * 16.8f + (n ? 8 + (n > 6 ? 6 : n) * 26.0f : 0) + (g_s == S_BUSY ? 36 : 0) + 12;
   kit_panel(240 - w / 2, 136 - h / 2, w, h, pop);
   gfx_text_ell(XF_800_14, 14, 11 + face_baseline(XF_800_14, 17.75f), w - 28, g_title, C_FG);
   y = 11 + 17.75f + 8;
   for (i = 0; i < nl; i++)
   {
      char line[300];
      snprintf(line, sizeof(line), "%.*s", ln[i],
               (g_s == S_BUSY ? (jobs_net_busy() ? "Waiting for the connection attempt that is runningâ¦" : g_op_msg)
                              : g_body) + st[i]);
      gfx_text(XF_400_12, 14, y + i * 16.8f + face_baseline(XF_400_12, 16.8f), line, C_FG2);
   }
   y += nl * 16.8f;
   if (g_s == S_BUSY)
   {
      kit_spinner(w / 2, y + 18, 9, C_ACCENT);
      y += 36;
   }
   if (n)
   {
      y += 8;
      for (i = g_top; i < n && i < g_top + 6; i++)
      {
         char nb[64];
         const char *note = row_note(i, nb, sizeof(nb));
         float by = y + face_baseline(XF_600_12, 24);
         kit_row_bg(10, y, w - 20, 24, i == g_sel);
         gfx_text_ell(XF_600_12, 20, by, note[0] ? w - 170 : w - 40, row_label(i), C_FG);
         if (note[0])
            gfx_text_right(XF_500_105, w - 20, by - 0.5f, note, C_FG3);
         y += 26;
      }
   }
   kit_panel_end();
   if (g_s == S_BUSY)
      kit_hints(H_BUSY, g_op == OP_SAVE_TEST ? 1 : 0);
   else
      kit_hints(H_LIST, 2);
}
