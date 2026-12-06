#!/bin/sh
# desktop/build_usb.sh -- run by desktop/build.sh INSIDE the build container (cwd desktop/):
# the static libraries for GBAdhoc Link, the PSP-over-USB connection (usblink.c), and for
# its one-click driver install (usbdrv.c):
#   build/usb/libusb-1.0.a      libusb 1.0.27 (third_party/libusb), Windows backends only
#   build/usb/libwdi.a          libwdi 1.5.1 (third_party/libwdi), WinUSB only, with its
#                               installer_x64.exe and the WDK 8.0 co-installers embedded
#   build/usb/gbadhoc_link.a    the core, vendored from GBAdhoc (third_party/gbadhoc-link)
# Needs build/wdk-redist.msi (build.sh downloads it and checks its SHA-256).
set -e
CC=x86_64-w64-mingw32-gcc
AR=x86_64-w64-mingw32-ar
O=build/usb
mkdir -p $O/lu $O/wdi $O/glh
# ---- libusb (the configure values: third_party/gbadhoc-link/.../libusb_config_mingw.h)
L=third_party/libusb/libusb
cp third_party/gbadhoc-link/tools/usblink/libusb_config_mingw.h $O/lu/config.h
for f in core descriptor hotplug io strerror sync os/events_windows os/threads_windows \
         os/windows_common os/windows_usbdk os/windows_winusb; do
  $CC -O2 -w -I$O/lu -I$L -c $L/$f.c -o $O/lu/$(basename $f).o
done
rm -f $O/libusb-1.0.a; $AR rcs $O/libusb-1.0.a $O/lu/*.o
# ---- GBAdhoc Link (unchanged sources; glh_main.c, the command line, is not taken)
G=third_party/gbadhoc-link/tools/usblink
for f in glh_link glh_core glh_usb; do
  $CC -std=gnu11 -O2 -Wall -Wextra -I$L -c $G/$f.c -o $O/glh/$f.o
done
rm -f $O/gbadhoc_link.a; $AR rcs $O/gbadhoc_link.a $O/glh/*.o
# ---- libwdi: the WDK redistributable, the installer, the embedder, the library
W=$O/wdi
if [ ! -f /wdk/.done ]; then
  rm -rf /wdk; mkdir -p /wdk; (cd /wdk && msiextract /g/desktop/build/wdk-redist.msi >/dev/null); touch /wdk/.done
fi
rm -rf $W/src; mkdir -p $W/src; cp third_party/libwdi/libwdi/* $W/src/; cp third_party/libwdi/config.h $W/src/
WF="-std=gnu11 -O2 -w -DWINVER=0x0601 -D_WIN32_WINNT=0x0601 -D_WIN32_IE=0x0700 -DCOBJMACROS -D_WIN64 -m64"
$CC $WF -I$W/src -o $W/src/installer_x64.exe $W/src/installer.c -lsetupapi -lnewdev -lole32 -static
x86_64-w64-mingw32-strip $W/src/installer_x64.exe
gcc -O2 -w -I$W/src -o $W/embedder $W/src/embedder.c
(cd $W/src && ../embedder embedded.h >/dev/null)
for f in logging tokenizer vid_data pki libwdi_dlg libwdi; do
  $CC $WF -I$W/src -c $W/src/$f.c -o $W/$f.o
done
rm -f $O/libwdi.a; $AR rcs $O/libwdi.a $W/*.o
ls -l $O/*.a
