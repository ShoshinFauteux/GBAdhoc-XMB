#!/usr/bin/env bash
# desktop/tests/usblink/test_usblink.sh [OUT_DIR] -- every test of the PSP over USB (GBAdhoc Link
# in the app, docs/USB-LINK.md), on Windows (Git Bash), loopback only and off-screen:
#   1. the Online tab's USB section on fixtures (node, usb_ui.js)
#   2. the simulated PSP (fakepsp.exe: the PSP's own usbnet_core.c + GBAdhoc's relay client)
#      and a plain console (relay_client.exe), built with mingw
#   3. the driver step, dry runs of the elevated copy itself (GBAdhoc-XMB.exe --usb-driver):
#      install writes and checks the .inf and stops before wdi_install_driver; uninstall lists
#   4. the real app end to end (GBAdhoc-XMB-fakeusb.exe: the same app, its USB a loopback cable):
#      waiting -> PSP connected via USB -> In a session, the readout, a netdrv session through
#      the app's OWN relay on 127.0.0.1 against a plain console, then the window closed (the tray;
#      the session goes on), then Quit: the link stops cleanly and the process ends; and the
#      server check a PSP makes of its configured server, answered by the app's core from
#      Windows' UDP table (the app's relay: busy; a free loopback port: free, so the PSP uses
#      its fallback, and the app's log says so; 192.0.2.1: not this PC)
#   5. the PSP without a driver: the plain error, then Install and Uninstall from the UI, as dry
#      runs (XMB_TEST_OFFSCREEN=1 makes every driver step a dry run: Windows is never asked)
# Never the players' relay (:27420) or gateway (:27422); every socket is 127.0.0.1; every
# process started here is stopped by its own PID.  Needs docker (gbadhoc-xmb-mingw2), node,
# python, desktop/dist/GBAdhoc-XMB.exe and GBAdhoc-XMB-fakeusb.exe (desktop/build.sh fakeusb).
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
. "$HERE/../no_real_volumes.sh"   # real volumes OFF for every app instance
DESK="$(cd "$HERE/../.." && pwd)"
TREE="$(cd "$DESK/.." && pwd)"
OUT="${1:-$(mktemp -d)}"
mkdir -p "$OUT"
export MSYS_NO_PATHCONV=1
win() { if command -v cygpath >/dev/null 2>&1; then cygpath -m "$1"; else echo "$1"; fi; }
PY=python; command -v python >/dev/null 2>&1 || PY=python3
BIN="$OUT/bin"; mkdir -p "$BIN"
rc=0
step() { echo; echo "== $*"; }
PIDS=()
cleanup() { for p in "${PIDS[@]:-}"; do [ -n "$p" ] && kill "$p" 2>/dev/null; done; }
trap cleanup EXIT

step "1. the USB section's states (node)"
node "$(win "$HERE/usb_ui.js")" | tail -1 || rc=1
node "$(win "$DESK/tests/online/online_ui.js")" | tail -1 || rc=1

step "2. mingw builds: fakepsp.exe, relay_client.exe"
docker run --rm --network none -v "$(win "$TREE")":/g:ro -v "$(win "$BIN")":/out -w /g gbadhoc-xmb-mingw2 sh -c '
  set -e; O=/tmp/o; mkdir -p $O; CC=x86_64-w64-mingw32-gcc
  R=shared/relay; T=desktop/tests/online; U=desktop/tests/usblink; GL=desktop/third_party/gbadhoc-link
  W="-O1 -g -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -static"
  $CC $W -I$T/wincompat -include $T/wincompat/wincompat.h -include $U/fp_rename.h -I$R -I$R/client -Dmain=relay_client_main \
      -c $R/tests/relay_client.c -o $O/rc_usb.o
  $CC $W -I$R -I$R/client -o $O/fakepsp.exe $U/fakepsp.c $GL/psp/usbnet/usbnet_core.c $O/rc_usb.o \
      $R/client/transport_relay.c $R/client/netdrv.c -lws2_32 -lwinmm -lpthread
  $CC $W -I$T/wincompat -include $T/wincompat/wincompat.h -I$R -I$R/client -o $O/relay_client.exe \
      $R/tests/relay_client.c $R/client/transport_relay.c $R/client/netdrv.c -lws2_32 -lwinmm -lpthread
  cp $O/*.exe /out/' || { echo "FAILED: mingw build"; exit 1; }
echo "  built"

EXE="$DESK/dist/GBAdhoc-XMB.exe"; FAKE="$DESK/dist/GBAdhoc-XMB-fakeusb.exe"
[ -f "$EXE" ] && [ -f "$FAKE" ] || { echo "FAILED: build the app first (desktop/build.sh fakeusb)"; exit 1; }

step "3. the driver step's own copy, dry runs (never elevated, never installs)"
for a in install uninstall; do
  D="$OUT/drv-$a"; rm -rf "$D"; mkdir -p "$D"
  XMB_USB_DRIVER_DRYRUN=1 "$EXE" --usb-driver $a --dir "$(win "$D")" --result "$(win "$D/result.json")" --dry-run
  e=$?
  $PY -I -c "
import json,sys
r=json.load(open(sys.argv[1],encoding='utf-8'))
ok = r['ok'] and r['dryRun'] and not r['elevated']
for s in r['steps']: print('    '+s)
if sys.argv[2]=='install':
    inf=open(sys.argv[3]+'/gbadhoc_link_psp.inf','rb').read().decode('utf-16')
    ok = ok and 'VID_054C&PID_01CF' in inf and 'WINUSB' in inf.upper() and 'PID_01C8' not in inf
    # Windows 8+ WinUSB: Windows' own winusb.inf, no co-installer named, none extracted
    import glob
    nocoi = 'COINSTALLER' not in inf.upper() and 'NTamd64.6.2' in inf and 'WINUSB.NT.Services' in inf
    nocoi = nocoi and not glob.glob(sys.argv[3]+'/**/*.dll', recursive=True)
    print('  %s no co-installers: Windows 8+ WinUSB only (NTamd64.6.2), no .dll extracted' % ('ok  ' if nocoi else 'FAIL'))
    ok = ok and nocoi and any(s.startswith('Windows ') and 'part of Windows' in s for s in r['steps'])
    ok = ok and any('stopping before wdi_install_driver' in s for s in r['steps'])
    import os; ok = ok and not os.path.exists(sys.argv[3]+'/gbadhoc_link_psp.cat')
print('  %s %s dry run' % ('ok  ' if ok and sys.argv[4]=='0' else 'FAIL', sys.argv[2]))
sys.exit(0 if ok and sys.argv[4]=='0' else 1)" "$(win "$D/result.json")" $a "$(win "$D")" $e || rc=1
done

app() {   # app CASE TEST [fakepsp options] -- runs the fake-USB app with fakepsp plugged in on cue
  local case=$1 test=$2; shift 2
  local RP=$(( 38000 + RANDOM % 900 )) CP=$(( 39000 + RANDOM % 900 ))
  local N="$OUT/$case.note"; rm -f "$N" "$OUT/$case.json"; mkdir -p "$OUT/appdata-$case"
  ( for i in $(seq 1 300); do [ -f "$N" ] && break; sleep 0.1; done
    "$BIN/fakepsp.exe" --cable $CP "$@" -- --server 127.0.0.1:$RP --host --code USBA --bind 0.0.0.0:0 \
        --relay-only --payloads 900 --secs 45 > "$OUT/$case-fakepsp.txt" 2>&1 &
    FP=$!; echo $FP > "$OUT/$case-fakepsp.pid"
    if [ "$test" = usblink ] || [ "$test" = usbshot ]; then
      sleep 9
      "$BIN/relay_client.exe" --server 127.0.0.1:$RP --join --code USBA --bind 127.0.0.1:0 --relay-only \
          --payloads 900 --secs 40 > "$OUT/$case-join.txt" 2>&1 &
      echo $! > "$OUT/$case-join.pid"; wait $!
    fi
    wait $FP ) &
  local CL=$!; PIDS+=("$CL")
  XMB_TEST_OFFSCREEN=1 XMB_NET=offline XMB_APPDATA="$(win "$OUT/appdata-$case")" XMB_ONLINE_BIND=127.0.0.1 \
    XMB_SHARED_RELAY=off XMB_DIRECTORY=off XMB_FAKE_USB_PORT=$CP XMB_FAKE_USB_MODE="${MODE:-}" \
    timeout 150 "$FAKE" --fake-psp "$(win "$OUT/no-such-psp")" --ui-dir "$(win "$DESK/ui")" \
      --script "$(win "$HERE/e2e_usb.js")" --open "?test=$test&port=$RP&note=$(win "$N")" ${SHOT:+--shot "$SHOT" --wait 16000 --size 1280x860} \
      ${SHOT:---result "$(win "$OUT/$case.json")"}
  APP_RC=$?
  # the consoles finish their own sessions (a few seconds at most), then whatever is left goes
  for i in $(seq 1 300); do kill -0 "$CL" 2>/dev/null || break; sleep 0.1; done
  # stop only what this run started, by PID: the simulated PSP, then its subshell
  for f in "$OUT/$case-fakepsp.pid" "$OUT/$case-join.pid"; do [ -f "$f" ] && kill "$(cat "$f")" 2>/dev/null; done
  kill "$CL" 2>/dev/null; wait "$CL" 2>/dev/null
}

step "4. the app end to end: link, session through its own relay, tray, quit"
MODE= SHOT= app e2e usblink --session-after-ms 3500 --hold-ms 2000 --check-server
[ -f "$OUT/e2e.json" ] || { echo "FAIL: the app gave no result"; rc=1; }
[ -f "$OUT/e2e.json" ] && { $PY -I "$(win "$DESK/tests/result.py")" "$(win "$OUT/e2e.json")" || rc=1; }
echo "  app exit $APP_RC (0 = it quit by itself after the tray: the link stopped, the window went)"
[ "$APP_RC" = 0 ] || rc=1
grep -q "usb: link stopped" "$OUT/appdata-e2e/log.txt" && echo "  ok   the log says the link stopped at Quit" || { echo "  FAIL no 'link stopped' in the log"; rc=1; }
grep -q "to the tray" "$OUT/appdata-e2e/log.txt" && echo "  ok   the log says the window went to the tray" || { echo "  FAIL no tray in the log"; rc=1; }
echo "  simulated PSP: $(grep -E 'RESULT|session over' "$OUT/e2e-fakepsp.txt" | tr '\n' ' ')"
echo "  plain console: $(grep RESULT "$OUT/e2e-join.txt" 2>/dev/null)"
grep -q "RESULT ok=1" "$OUT/e2e-join.txt" && echo "  ok   the console on plain UDP: its session passed" || { echo "  FAIL the console on plain UDP ($OUT/e2e-join.txt)"; rc=1; }
grep -q "RESULT ok=1" "$OUT/e2e-fakepsp.txt" && echo "  ok   the PSP over USB: its session passed" || { echo "  FAIL the PSP over USB ($OUT/e2e-fakepsp.txt)"; rc=1; }
echo "  $(grep 'server check' "$OUT/e2e-fakepsp.txt")"
grep -q "server check .*: PASS" "$OUT/e2e-fakepsp.txt" && echo "  ok   the server check: busy, free (fallback), not this PC" || { echo "  FAIL the server check ($OUT/e2e-fakepsp.txt)"; rc=1; }
grep -q "points at this PC (127.0.0.1:.*nothing is hosting there" "$OUT/appdata-e2e/log.txt" && echo "  ok   the log says the PSP's setting points at a free port here" || { echo "  FAIL no server-check line in the log"; rc=1; }

step "5. no driver: the error, then Install / Uninstall from the UI as dry runs"
MODE=nodriver SHOT= app nodrv usbnodriver --session-after-ms 60000
[ -f "$OUT/nodrv.json" ] && { $PY -I "$(win "$DESK/tests/result.py")" "$(win "$OUT/nodrv.json")" || rc=1; } || { echo "FAIL: no result"; rc=1; }

echo
no_real_volumes_check "$OUT" || rc=1
[ $rc = 0 ] && echo "ALL PASS" || echo "FAILED"
exit $rc
