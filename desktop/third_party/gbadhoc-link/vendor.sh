#!/usr/bin/env bash
# desktop/third_party/gbadhoc-link/vendor.sh GBADHOC_REPO COMMIT
# Copies GBAdhoc Link (the PC end of GBAdhoc's USB connection mode) into this folder
# from ONE commit of the GBAdhoc source tree, byte for byte, and records the commit in
# VENDORED.  A fix to the core is a re-vendor: run this with the new commit, rebuild,
# run desktop/tests/usblink/test_usblink.sh.  Nothing here is edited by hand.
#   GBADHOC_REPO  a checkout of the GBAdhoc tree (the one holding gpsp/)
#   COMMIT        the commit to take (e.g. 2641a0a6 on claude/usb-link)
set -euo pipefail
REPO="${1:?GBAdhoc repo}"; C="${2:?commit}"
HERE="$(cd "$(dirname "$0")" && pwd)"
FULL="$(git -C "$REPO" rev-parse --verify "$C^{commit}")"
# the library the app links (glh_main.c, the CLI, is not used), and for the tests the
# PSP's own side of the cable (usbnet_core.c, the code the PSP's online module runs)
FILES="tools/usblink/glh_link.h tools/usblink/glh_link.c tools/usblink/glh_core.h tools/usblink/glh_core.c
tools/usblink/glh_usb.h tools/usblink/glh_usb.c tools/usblink/glh_compat.h tools/usblink/libusb_config_mingw.h
psp/usb/usblink_wire.h psp/usb/usblink.h psp/usbnet/usbnet_core.h psp/usbnet/usbnet_core.c"
for f in $FILES; do
  mkdir -p "$HERE/$(dirname "$f")"
  git -C "$REPO" show "$FULL:gpsp/$f" > "$HERE/$f"
done
{ echo "commit $FULL"; echo "date   $(git -C "$REPO" show -s --format=%cI "$FULL")"
  echo "files"; for f in $FILES; do printf '  %s  %s\n' "$(sha256sum "$HERE/$f" | cut -c1-16)" "$f"; done; } > "$HERE/VENDORED"
cat "$HERE/VENDORED"
