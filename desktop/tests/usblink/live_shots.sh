#!/usr/bin/env bash
# desktop/tests/usblink/live_shots.sh OUT_DIR BIN_DIR -- the USB section during a REAL session,
# shot in both looks: GBAdhoc-XMB-fakeusb.exe hosts its own room on 127.0.0.1, fakepsp.exe (from
# test_usblink.sh's BIN_DIR) creates a room in it over the loopback "cable", relay_client.exe
# joins; the shot is taken 16 s in.  Off-screen, loopback only, own PIDs.
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"; DESK="$(cd "$HERE/../.." && pwd)"
. "$HERE/../no_real_volumes.sh"   # real volumes OFF for every app instance
OUT="${1:?out dir}"; BIN="${2:?bin dir with fakepsp.exe and relay_client.exe}"
mkdir -p "$OUT"
win() { if command -v cygpath >/dev/null 2>&1; then cygpath -m "$1"; else echo "$1"; fi; }
for mode in light dark; do
  RP=$(( 38000 + RANDOM % 900 )); CP=$(( 39000 + RANDOM % 900 )); N="$OUT/live-$mode.note"; rm -f "$N"
  mkdir -p "$OUT/appdata-$mode"
  ( sleep 6   # (testNote writes its cue only in --result runs: a --shot run starts the PSP on time)
    "$BIN/fakepsp.exe" --cable $CP --session-after-ms 1500 --hold-ms 1000 -- --server 127.0.0.1:$RP --host --code USBA \
        --bind 0.0.0.0:0 --relay-only --payloads 1500 --secs 40 > "$OUT/live-$mode-fakepsp.txt" 2>&1 &
    echo $! > "$OUT/live-$mode.pid"
    sleep 4
    "$BIN/relay_client.exe" --server 127.0.0.1:$RP --join --code USBA --bind 127.0.0.1:0 --relay-only \
        --payloads 1500 --secs 35 > "$OUT/live-$mode-join.txt" 2>&1 &
    echo $! > "$OUT/live-$mode-join.pid"; wait ) &
  CL=$!
  XMB_TEST_OFFSCREEN=1 XMB_NET=offline XMB_APPDATA="$(win "$OUT/appdata-$mode")" XMB_ONLINE_BIND=127.0.0.1 \
    XMB_SHARED_RELAY=off XMB_DIRECTORY=off XMB_FAKE_USB_PORT=$CP \
    timeout 90 "$DESK/dist/GBAdhoc-XMB-fakeusb.exe" --fake-psp "$(win "$OUT/no-psp")" --ui-dir "$(win "$DESK/ui")" \
      --script "$(win "$HERE/e2e_usb.js")" --open "?test=usbshot&port=$RP&note=$(win "$N")&mode=$mode&motion=off" \
      --shot "$(win "$OUT/usb-live-session-$mode.png")" --wait 16000 --size 1280x860
  # stop only what this run started, by PID: the simulated PSP and the joiner
  for f in "$OUT/live-$mode.pid" "$OUT/live-$mode-join.pid"; do [ -f "$f" ] && kill "$(cat "$f")" 2>/dev/null; done
  kill $CL 2>/dev/null; wait $CL 2>/dev/null
  echo "  usb-live-session-$mode.png"
done
no_real_volumes_check "$OUT" || exit 1
