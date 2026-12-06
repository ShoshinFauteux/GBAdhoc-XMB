#!/usr/bin/env bash
# desktop/tests/usblink/shots.sh OUT_DIR [EXE] -- the Online tab's "PSP over USB" section in each
# state and each look (Woodblock day = light, Woodblock Night = dark), shot by the real app off
# every monitor (XMB_TEST_OFFSCREEN=1) from the fixtures in usb_ui.js.  No PSP, no network.
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"; DESK="$(cd "$HERE/../.." && pwd)"
. "$HERE/../no_real_volumes.sh"   # real volumes OFF for every app instance
OUT="${1:?out dir}"; EXE="${2:-$DESK/dist/GBAdhoc-XMB.exe}"
mkdir -p "$OUT/appdata"
win() { if command -v cygpath >/dev/null 2>&1; then cygpath -m "$1"; else echo "$1"; fi; }
S="$OUT/inject.js"
node -e "const m=require(process.argv[1]); process.stdout.write('window.__USBFIX='+JSON.stringify({FIX:m.FIX,PLAN_NONE:m.PLAN_NONE,PLAN_OK:m.PLAN_OK})+';\n')" "$(win "$HERE/usb_ui.js")" > "$S"
cat "$HERE/shots_inject.js" >> "$S"
shot() {   # NAME FIXTURE PLAN MODE [extra query]
  XMB_TEST_OFFSCREEN=1 XMB_NET=offline XMB_APPDATA="$(win "$OUT/appdata")" XMB_SHARED_RELAY=off XMB_USB_DRIVER_DRYRUN=1 \
    timeout 60 "$EXE" --fake-psp "$(win "$OUT/no-psp")" --ui-dir "$(win "$DESK/ui")" --script "$(win "$S")" \
      --open "?demo=usb&mode=$4&motion=off&usbfix=$2&plan=$3${5:-}" --shot "$(win "$OUT/$1-$4.png")" --wait 3200 --size 1280x860
  echo "  $1-$4.png"
}
for mode in light dark; do
  shot usb-linked linked ok $mode
  shot usb-cable cable ok $mode
  shot usb-waiting waiting ok $mode
  shot usb-nodriver nodriver none $mode
  shot usb-stick stick ok $mode
  shot usb-install-dialog nodriver none $mode "&dlg=install"
done
no_real_volumes_check "$OUT" || exit 1
