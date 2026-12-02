#!/usr/bin/env bash
# launcher/tests/test_real_gbadhoc.sh -- a real GBAdhoc started from an entry in a Categories
# Lite category folder, in PPSSPP (WSL/Linux, docker image pspdev/pspdev, a PPSSPP SDL build,
# xvfb-run).  GitHub issue #1.
#
#   bash launcher/tests/test_real_gbadhoc.sh <GBAdhoc release zip> [work dir]
#
# The zip (GBAdhoc 4.6.0-beta.4 or later, e.g. GBAdhoc-4.6.0-beta.4.1.zip from GBAdhoc's
# releases) is unpacked and its PSP/GAME/GBAdhoc moved to PSP/GAME/CAT_Emulators/GBAdhoc;
# an empty placeholder ROM goes in its roms/ (no game is involved), and the command-line
# maker makes the entry CAT_Emulators/XMB_Category_Test with the DEMO launcher
# (launcher/Makefile XMB_DEMO=1: the user-mode launch call PPSSPP emulates).  Passes when
# GBAdhoc ran from its category folder: it made its per-system folders roms/GBA, roms/GB
# and roms/GBC there (the zip has none), and not its default folder PSP/GAME/gpsp-adhoc
# (which it uses when the folder it was started from is not usable).
# PPSSPP=path (default $HOME/ppsspp/build/PPSSPPSDL).  Only processes started here are stopped.
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
TREE="$(cd "$HERE/../.." && pwd)"
ZIP="${1:?usage: test_real_gbadhoc.sh <GBAdhoc release zip> [work dir]}"
W="${2:-$HOME/xmbcat-e2e/real}"
PPSSPP="${PPSSPP:-$HOME/ppsspp/build/PPSSPPSDL}"
SECS="${SECS:-20}"
[ -f "$ZIP" ] || { echo "no zip at $ZIP"; exit 2; }
[ -x "$PPSSPP" ] || { echo "no PPSSPP at $PPSSPP"; exit 2; }
rm -rf "$W"; mkdir -p "$W/demo" "$W/x"
cp "$TREE/launcher/main.c" "$TREE/launcher/Makefile" "$TREE/shared/rom_resolve.h" "$TREE/shared/text_fold.h" "$W/demo/"
docker run --rm -v "$W/demo":/d pspdev/pspdev sh -c 'cd /d && make XMB_DEMO=1 >/dev/null 2>&1' && [ -f "$W/demo/EBOOT.PBP" ] \
  || { echo "FAIL: building the DEMO launcher"; exit 2; }
gcc -O2 -Wall -I"$TREE/shared" -o "$W/xmbwrap" "$TREE/tools/xw_cli.c" "$TREE/shared/xw_core.c" -lm || exit 2

SB="$W/sb"; MS="$SB/ppsspp"; CAT="$MS/PSP/GAME/CAT_Emulators"; G="$CAT/GBAdhoc"
mkdir -p "$MS/PSP/SYSTEM" "$CAT"
python3 -m zipfile -e "$ZIP" "$W/x" || exit 2
[ -f "$W/x/PSP/GAME/GBAdhoc/EBOOT.PBP" ] || { echo "FAIL: no PSP/GAME/GBAdhoc/EBOOT.PBP in the zip"; exit 2; }
mv "$W/x/PSP/GAME/GBAdhoc" "$G"
rc=0
for s in GBA GB GBC; do [ -e "$G/roms/$s" ] && { echo "note: the zip has roms/$s already; that check proves nothing"; rc=2; }; done
: > "$G/roms/Category Test (USA).gba"
"$W/xmbwrap" --template "$W/demo/EBOOT.PBP" --rom-file "$G/roms/Category Test (USA).gba" --no-art \
   --folder CAT_Emulators/XMB_Category_Test >/dev/null || { echo "FAIL: xmbwrap"; exit 1; }
echo "launch.ini: $(grep -v '^#' "$CAT/XMB_Category_Test/launch.ini" | tr '\n' ' ')"
printf '[General]\nFirstRun = False\nCheckForNewVersion = False\n[Graphics]\nGraphicsBackend = 3 (VULKAN)\nSoftwareRenderer = True\n[Network]\nEnableWlan = False\n' > "$MS/PSP/SYSTEM/ppsspp.ini"
( cd "$(dirname "$PPSSPP")" && XDG_CONFIG_HOME="$SB" SDL_AUDIODRIVER=dummy LIBGL_ALWAYS_SOFTWARE=1 \
  exec setsid timeout "$SECS" xvfb-run -a -s "-screen 0 1280x720x24 +extension GLX +render -noreset" \
  "$PPSSPP" --windowed "$CAT/XMB_Category_Test/EBOOT.PBP" > "$W/emu.log" 2>&1 ) &
PID=$!
for i in $(seq 1 $((SECS * 2))); do
  [ -d "$G/roms/GBA" ] && [ -d "$G/roms/GB" ] && [ -d "$G/roms/GBC" ] && { sleep 2; break; }
  kill -0 $PID 2>/dev/null || break
  sleep 0.5
done
PGID=$(ps -o pgid= -p $PID 2>/dev/null | tr -d ' ')
[ -n "$PGID" ] && kill -- -"$PGID" 2>/dev/null
wait $PID 2>/dev/null
for s in GBA GB GBC; do
  if [ -d "$G/roms/$s" ]; then echo "  ok   GBAdhoc made PSP/GAME/CAT_Emulators/GBAdhoc/roms/$s"
  else echo "FAIL: no PSP/GAME/CAT_Emulators/GBAdhoc/roms/$s: GBAdhoc did not run from its category folder"; rc=1; fi
done
if [ -e "$MS/PSP/GAME/gpsp-adhoc" ]; then echo "FAIL: GBAdhoc used its default folder PSP/GAME/gpsp-adhoc"; rc=1
else echo "  ok   no default folder (PSP/GAME/gpsp-adhoc)"; fi
echo "written in PSP/GAME since the entry was made:"
find "$MS/PSP/GAME" -newer "$CAT/XMB_Category_Test/launch.ini" | sed "s#^$MS/#  #" | head -20
[ $rc = 0 ] && echo "ALL PASS" || echo "FAILED"
exit $rc
