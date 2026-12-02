#!/usr/bin/env bash
# run_netdiag_ppsspp.sh -- GBAdhoc XMB Net Test in a private PPSSPP sandbox
# (WSL).  Shows that it runs to "Done", that it writes nothing outside its
# own folder, and that its log parses.
#
#   bash run_netdiag_ppsspp.sh <netdiag EBOOT.PBP> <out dir> <netdiag_summary.py> [0|1|release]
#
#   0 / 1     the XMB_NETTEST build (build.sh netdiag-test) against
#             tools/ndserver.py on this machine; 1 = short idle waits and
#             spacing (development only), 0 = the real schedule.  The test
#             build quits by itself after "Done" (exit_when_done).
#   release   the owner's build (build.sh netdiag) against the REAL art hosts
#             (about 15 MB from thumbnails.libretro.com and GitHub); it is
#             stopped 3 s after its DONE line, as it waits for HOME there.
#
# The sandbox card also holds GBAdhoc XMB's folder (net.ini: slot 1, the
# slot the test must use) and GBAdhoc's art folders: the before/after
# listing (tools/tree_check.py) must show changes only under
# PSP/GAME/GBAdhocXMBNetTest/ (and PPSSPP's own PSP/SYSTEM/).  The card is
# $ND_SANDBOX (default $HOME/xmbnetdiag-sb), removed at the start of a run.
# Only the processes started here are stopped (their own process group and
# the server's PID).  PPSSPP=path to a PPSSPPSDL build (default
# $HOME/ppsspp/build/PPSSPPSDL); needs xvfb-run, Pillow and python3-cryptography.
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
EBOOT="$1"; OUT="$2"; SUMPY="$3"; MODE="${4:-0}"
SB="${ND_SANDBOX:-$HOME/xmbnetdiag-sb}"
MS="$SB/ppsspp"
GAME="$MS/PSP/GAME/GBAdhocXMBNetTest"
PPSSPP="${PPSSPP:-$HOME/ppsspp/build/PPSSPPSDL}"
TIMEOUT_S="${TIMEOUT_S:-1500}"
# ports of its own (the app's NETTEST runs use 8799): http, https, the black hole
HP="${ND_HTTP_PORT:-18799}"; SP="${ND_HTTPS_PORT:-18443}"; BP="${ND_HOLE_PORT:-18798}"
case "$SB" in */xmbnetdiag-sb*) rm -rf "$SB" ;; *) echo "refusing to clear $SB"; exit 2 ;; esac
rm -rf "$OUT"
mkdir -p "$MS/PSP/SYSTEM" "$GAME" "$OUT"
# the empty folders PPSSPP itself makes on every card at start, made first
# so that the before/after listing shows only what the app wrote
for d in SAVEDATA Cheats PLUGINS TEXTURES PPSSPP_STATE SYSTEM/CACHE; do mkdir -p "$MS/PSP/$d"; done
# the neighbours it must leave alone
mkdir -p "$MS/PSP/GAME/GBAdhocXMB/cache" "$MS/PSP/GAME/GBAdhoc/hero" "$MS/PSP/GAME/GBAdhoc/boxart"
printf 'slot = 1\n' > "$MS/PSP/GAME/GBAdhocXMB/net.ini"
printf 'stand-in, not an EBOOT\n' > "$MS/PSP/GAME/GBAdhocXMB/EBOOT.PBP"
printf 'cached art\n' > "$MS/PSP/GAME/GBAdhocXMB/cache/h0badf00.png"
printf 'the owner art\n' > "$MS/PSP/GAME/GBAdhoc/hero/Test Game (USA).png"
printf 'the owner box\n' > "$MS/PSP/GAME/GBAdhoc/boxart/Test Game (USA).jpg"
cp "$EBOOT" "$GAME/EBOOT.PBP"
if [ "$MODE" != release ]; then
  python3 -I "$HERE/ndserver.py" --make-certs "$SB/certs" > /dev/null || exit 2
  cp "$SB/certs/ca.pem" "$GAME/test_ca.pem"
  cat > "$GAME/netdiag-test.ini" <<EOF
http_base = http://localhost:$HP
https_base = https://localhost:$SP
ca = test_ca.pem
race_blackhole_port = $BP
exit_when_done = 1
quick = $MODE
EOF
fi
cat > "$MS/PSP/SYSTEM/ppsspp.ini" <<EOF
[General]
FirstRun = False
CheckForNewVersion = False
[Graphics]
GraphicsBackend = 3 (VULKAN)
SoftwareRenderer = True
FrameSkip = 0
[Network]
EnableWlan = True
EnableAdhocServer = False
EnableUPnP = False
[SystemParam]
NickName = NETDIAG
EOF
python3 -I "$HERE/tree_check.py" snap "$MS" "$OUT/before.tsv" > /dev/null
SPID=
if [ "$MODE" != release ]; then
  python3 -I "$HERE/ndserver.py" $HP $SP $BP "$SB/certs" "$OUT/server.log" &
  SPID=$!
  for i in $(seq 1 60); do grep -q "serving http" "$OUT/server.log" 2>/dev/null && break; sleep 1; done
fi
T0=$(date +%s)
( cd "$(dirname "$PPSSPP")" && XDG_CONFIG_HOME="$SB" SDL_AUDIODRIVER=dummy LIBGL_ALWAYS_SOFTWARE=1 \
  exec setsid timeout "$TIMEOUT_S" xvfb-run -a -s "-screen 0 1280x720x24 +extension GLX +render -noreset" \
  "$PPSSPP" --windowed "$GAME/EBOOT.PBP" > "$OUT/emu.log" 2>&1 ) &
PID=$!
LOG="$GAME/log/netdiag.log"
while kill -0 $PID 2>/dev/null; do
  grep -q " EXIT " "$LOG" 2>/dev/null && break
  if [ "$MODE" = release ] && grep -qE " (DONE|SUM ok=0)" "$LOG" 2>/dev/null; then sleep 3; break; fi
  sleep 2
done
T1=$(date +%s)
sleep 2
# stop only what this script started: PPSSPP's own session (setsid above), then the server
PGID=$(ps -o pgid= -p $PID 2>/dev/null | tr -d ' ')
[ -n "$PGID" ] && kill -- -"$PGID" 2>/dev/null
wait $PID 2>/dev/null
if [ -n "$SPID" ]; then kill $SPID 2>/dev/null; wait $SPID 2>/dev/null; fi
python3 -I "$HERE/tree_check.py" snap "$MS" "$OUT/after.tsv" > /dev/null
python3 -I "$HERE/tree_check.py" diff "$OUT/before.tsv" "$OUT/after.tsv" \
  PSP/GAME/GBAdhocXMBNetTest/ PSP/SYSTEM/ PSP/PPSSPP_STATE/ > "$OUT/tree_diff.txt"
TREE=$?
cp "$LOG" "$OUT/netdiag.log" 2>/dev/null
for b in "$GAME"/log/*.bmp; do
  [ -f "$b" ] || continue
  python3 -I -c "import sys; from PIL import Image; Image.open(sys.argv[1]).save(sys.argv[2])" \
    "$b" "$OUT/$(basename "${b%.bmp}").png"
done
python3 -I "$SUMPY" "$OUT/netdiag.log" --check --csv "$OUT/netdiag_t.csv" > "$OUT/summary.txt" 2>&1
SUM=$?
PORTS=0
if [ "$MODE" != release ]; then
  # the local ports it logged are the ones the server saw
  python3 -I "$HERE/lport_check.py" "$OUT/netdiag.log" "$OUT/server.log" > "$OUT/lport_check.txt" 2>&1
  PORTS=$?
  tail -1 "$OUT/lport_check.txt"
fi
ls -laR "$GAME" > "$OUT/app_folder.txt" 2>&1
printf 'mode=%s wall_s=%s tree_rc=%s summary_rc=%s lport_rc=%s\n' "$MODE" "$((T1 - T0))" "$TREE" "$SUM" "$PORTS" \
  | tee "$OUT/run.txt"
tail -3 "$OUT/tree_diff.txt"
grep -A40 "^CHECK" "$OUT/summary.txt" | head -20
[ "$TREE" = 0 ] && [ "$SUM" = 0 ] && [ "$PORTS" = 0 ]
