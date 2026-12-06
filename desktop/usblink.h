/* usblink.h -- GBAdhoc Link inside GBAdhoc XMB for Windows: the PC end of GBAdhoc's
 * USB connection mode ("USB (via PC)" in GBAdhoc's Online › Network).  The PSP's online
 * datagrams come over the USB cable and leave this PC as ordinary UDP; what comes back
 * goes down the cable.  docs/USB-LINK.md.
 *
 * The core (third_party/gbadhoc-link, vendored from GBAdhoc unchanged) runs on its own
 * two native threads: one blocks on the USB bulk endpoint, one on the UDP sockets.  No
 * packet ever passes through this file, the window or WebView2.  The core reports its
 * status (once a second) and log lines through callbacks on those threads; this file
 * copies them under a lock and posts ONE window message (coalesced) to the host, whose
 * UI thread builds the JSON event for the page (usblink_status_json).
 *
 * The link is started when the PSP appears in USB (via PC) mode (054C:01CF, seen with
 * SetupAPI, which reads Windows' device list and sends nothing to any device), or by
 * the Online tab's Start button.  Until then libusb is not even initialised, so the app
 * never enumerates or touches other USB devices (the PSP in its memory-stick mode, a
 * Lab console, a keyboard).  It runs until Stop, or until the app quits.
 *
 * Environment (tests):
 *   XMB_USB_PID=0xNNNN     another PID for the PSP in USB (via PC) mode (default 01CF)
 */
#ifndef XMB_USBLINK_H
#define XMB_USBLINK_H

#include <windows.h>
#include "json.h"

/* What Windows' device list says about Sony's PSP right now (SetupAPI, no device I/O). */
typedef struct
{
   int link;               /* 054C:01CF present: the PSP in USB (via PC) mode */
   char link_service[32];  /* its driver ("WinUSB", "libusb0", ...; "" = none) */
   unsigned link_problem;  /* Device Manager's problem code (28 = no driver), 0 = none */
   int storage;            /* 054C:01C8 / 02D2 present: the PSP in the XMB's USB mode */
   int other;              /* another PSP mode (PSPLink 01C9..01CB) */
} usb_seen;

/* Threads: every function here but usb_scan runs on the host's UI thread (start, stop,
 * status and the device scan never overlap, and a status is never read from a link being
 * stopped).  The core's callbacks run on its own threads and only copy under a lock.
 * hwnd gets message `msg` (wParam 0) when the link has something new to show. */
void usblink_init(HWND hwnd, UINT msg);
/* 0 = running (or already running); else err[] holds the reason. */
int  usblink_start(char *err, size_t cap);
/* Stops the link: joins its threads, closes its sockets and the device.  Blocks at most
 * ~0.3 s (the USB read and the UDP wait are 100 / 50 ms).  Safe when not running. */
void usblink_stop(void);
int  usblink_running(void);
/* The host's message handler calls this (UI thread): 1 = there is news to send. */
int  usblink_take_news(void);
/* Windows' device list changed (WM_DEVICECHANGE): look again; with auto on, start the
 * link when the PSP is in USB (via PC) mode.  UI thread. */
void usblink_devices_changed(void);
void usblink_set_auto(int on);
const usb_seen *usblink_seen(void);
/* The Online tab's USB section, as one JSON object (see the top of ui/online.js). */
void usblink_status_json(sb *out);
/* One line for the tray icon's tooltip and menu: "PSP in a session · 0.6 ms" */
void usblink_summary(char *out, size_t cap);

/* SetupAPI only, any thread */
void usb_scan(usb_seen *out, unsigned short link_pid);

#endif
