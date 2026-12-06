/* config.h for building libwdi 1.5.1 with MinGW-w64 without autotools
 * (desktop/build.sh), for GBAdhoc XMB's one-click WinUSB install of the PSP in
 * USB (via PC) mode (054C:01CF).  The values libwdi's configure picks for
 * --host=x86_64-w64-mingw32 --disable-32bit --with-wdkdir=... --with-wdfver=1011,
 * WinUSB only: no libusb0, no libusbK, no user driver.
 *
 * WDK_DIR is where build.sh unpacks Microsoft's WDK 8.0 redistributable
 * (the WDF and WinUSB co-installers libwdi's WinUSB .inf names), inside the
 * build container.  It is the embedder's input only: the app never reads it. */
#define _GNU_SOURCE 1
#define WDK_DIR "/wdk/Program Files/Windows Kits/8.0"
#define WDF_VER 1011
#define COINSTALLER_DIR "wdf"
#define X64_DIR "x64"
#define OPT_M64 1
#define ENABLE_LOGGING 1
#define INCLUDE_DEBUG_LOGGING 1
