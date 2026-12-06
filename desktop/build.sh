#!/usr/bin/env bash
# desktop/build.sh -- GBAdhoc XMB for Windows, in docker with mingw-w64.
#   desktop/dist/GBAdhoc-XMB.exe   one exe: the WebView2 host, the UI inside it,
#                                  the launcher inside it.  Nothing to install
#                                  (WebView2 is part of Windows 10/11).
#   desktop/dist/xmbwrap.exe       the command-line entry maker (tools/xw_cli.c),
#                                  used by test_app.sh to set up existing entries.
#   The Online tab's relay host (online.c, upnp.c) links shared/relay/relay_core.c,
#   GBAdhoc's GBR1 relay core and relay_dirclient.c (the directory registration).
#   The Online tab's USB link (usblink.c) links GBAdhoc Link (third_party/gbadhoc-link)
#   and libusb (third_party/libusb); its driver install (usbdrv.c) links libwdi
#   (third_party/libwdi) with Microsoft's WDK 8.0 WinUSB co-installers inside, which
#   are downloaded once into desktop/build/ and checked against WDK_SHA256 below.
#   (build_usb.sh builds those three; docs/USB-LINK.md.)
#   ./build.sh fakeusb             also desktop/dist/GBAdhoc-XMB-fakeusb.exe: the same app
#                                  whose "USB" is a loopback TCP cable to a simulated PSP
#                                  (tests/usblink); never shipped.
# Runs from Git Bash on Windows or from WSL/Linux.  Needs launcher/EBOOT.PBP
# (build it first: see launcher/Makefile, or run ./build.sh at the top).
set -eu
HERE="$(cd "$(dirname "$0")" && pwd)"
TREE="$(cd "$HERE/.." && pwd)"
[ -f "$TREE/launcher/EBOOT.PBP" ] || { echo "build the launcher first (launcher/Makefile)"; exit 2; }
export MSYS_NO_PATHCONV=1
# docker on Windows wants a Windows path for the mount
if command -v cygpath >/dev/null 2>&1; then MNT="$(cygpath -m "$TREE")"; else MNT="$TREE"; fi
CTX="$MNT/desktop"
IMG=gbadhoc-xmb-mingw2
docker image inspect $IMG >/dev/null 2>&1 || \
  docker build -q -t $IMG -f "$CTX/Dockerfile" "$CTX" >/dev/null
mkdir -p "$HERE/dist" "$HERE/build"
# Microsoft's WDK 8.0 redistributable components (WdfCoInstaller01011.dll and
# winusbcoinstaller2.dll, which libwdi's WinUSB .inf names), as libwdi's own CI fetches it
WDK_URL="https://go.microsoft.com/fwlink/p/?LinkID=253170"
WDK_SHA256=29314207814ce9d5d73695f7e9239539cf37c79e750b9d5ea5a5ef5487a583d6
MSI="$HERE/build/wdk-redist.msi"
if [ ! -f "$MSI" ] || [ "$(sha256sum "$MSI" | cut -c1-64)" != "$WDK_SHA256" ]; then
  echo "downloading the WDK 8.0 redistributable (31 MB, once)"
  curl -sSfL -o "$MSI" "$WDK_URL"
  [ "$(sha256sum "$MSI" | cut -c1-64)" = "$WDK_SHA256" ] || { echo "FAIL: wdk-redist.msi has another SHA-256"; rm -f "$MSI"; exit 1; }
fi
FAKE=0; [ "${1:-}" = fakeusb ] && FAKE=1
docker run --rm -e FAKE=$FAKE -v "$MNT":/g -w /g/desktop $IMG sh -c '
  set -e
  sh build_usb.sh >/dev/null
  python3 ../tools/embed_launcher.py ../launcher/EBOOT.PBP build/launcher_pbp.h
  python3 mkicon.py build/app.ico
  python3 embed.py ui build/ui_res.c
  x86_64-w64-mingw32-windres app.rc -O coff -o build/app_res.o
  SRC="host.c wv2.c json.c util.c net.c psp.c art.c online.c upnp.c usblink.c usbdrv.c
    ../shared/xw_core.c ../shared/xw_match.c ../shared/relay/relay_core.c ../shared/relay/relay_dirclient.c ../shared/relay/relay_obs.c build/ui_res.c build/app_res.o"
  LIBS="-lole32 -luuid -lshlwapi -lshell32 -lcomdlg32 -ldwmapi -lwinhttp -ladvapi32 -lws2_32 -lbcrypt
    -lsetupapi -lcfgmgr32 -lnewdev -lcrypt32 -lntdll -lm"
  CF="-O2 -Wall -Wno-unknown-pragmas -Wno-missing-braces -municode -mwindows -static"
  quiet() { grep -v "initialized and declared .extern." | grep -v "EXTERN_C __declspec" | grep -v "^ *|" | grep -v "In file included" | grep -v "^ *from " || true; }
  x86_64-w64-mingw32-gcc $CF -o dist/GBAdhoc-XMB.exe $SRC build/usb/gbadhoc_link.a build/usb/libusb-1.0.a build/usb/libwdi.a $LIBS 2>&1 | quiet
  x86_64-w64-mingw32-gcc -O2 -Wall -municode -static -DXW_EMBED_TEMPLATE -I../shared -Ibuild \
    -o dist/xmbwrap.exe ../tools/xw_cli.c ../shared/xw_core.c -lm
  x86_64-w64-mingw32-strip dist/GBAdhoc-XMB.exe dist/xmbwrap.exe
  if [ "$FAKE" = 1 ]; then
    # the test flavour: the core links tests/usblink/glh_usb_tcp.c in place of glh_usb.c + libusb
    G=third_party/gbadhoc-link/tools/usblink; O=build/usb/fake; mkdir -p $O
    for f in glh_link glh_core; do x86_64-w64-mingw32-gcc -std=gnu11 -O2 -Wall -Wextra -include tests/usblink/loopback_only.h -c $G/$f.c -o $O/$f.o; done
    x86_64-w64-mingw32-gcc -std=gnu11 -O2 -Wall -Wextra -I$G -c tests/usblink/glh_usb_tcp.c -o $O/glh_usb_tcp.o
    x86_64-w64-mingw32-gcc $CF -o dist/GBAdhoc-XMB-fakeusb.exe $SRC $O/glh_link.o $O/glh_core.o $O/glh_usb_tcp.o \
      build/usb/libwdi.a $LIBS 2>&1 | quiet
    x86_64-w64-mingw32-strip dist/GBAdhoc-XMB-fakeusb.exe
  fi'
ls -la "$HERE/dist"
