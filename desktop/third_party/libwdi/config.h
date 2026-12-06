/* config.h for building libwdi 1.5.1 with MinGW-w64 without autotools
 * (desktop/build.sh), for GBAdhoc XMB's one-click WinUSB install of the PSP in
 * USB (via PC) mode (054C:01CF).  The values libwdi's configure picks for
 * --host=x86_64-w64-mingw32 --disable-32bit, WinUSB only: no libusb0, no libusbK,
 * no user driver.
 *
 * WINUSB_INBOX is ours (README.md, "Changes"): WinUSB for Windows 8 and later, where
 * WinUSB and KMDF are part of Windows, so no WDK co-installers are embedded (WDK_DIR is
 * not defined).  WDF_VER stays defined only because libwdi.c reads it unconditionally;
 * the modified winusb.inf.in no longer uses it. */
#define _GNU_SOURCE 1
#define WINUSB_INBOX 1
#define WDF_VER 1011
#define OPT_M64 1
#define ENABLE_LOGGING 1
#define INCLUDE_DEBUG_LOGGING 1
