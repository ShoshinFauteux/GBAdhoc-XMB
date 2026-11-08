#!/usr/bin/env bash
# launcher/tests/test_launch.sh -- the entry launcher run in PPSSPP (WSL/Linux, docker
# image pspdev/pspdev, a PPSSPP SDL build, xvfb-run): where it finds GBAdhoc.
#
# Each case is a card with GBAdhoc somewhere in PSP/GAME (top level or a Categories Lite
# category folder, GitHub issue #1) and one entry, made by the command-line maker.  GBAdhoc
# here is a probe EBOOT (tests/probe) that writes the argv it was started with to
# ms0:/probe.txt; the entry carries the DEMO launcher (launcher/Makefile XMB_DEMO=1, the
# same code but for the user-mode launch call PPSSPP emulates; systemctrl it does not).
# Checked: the probe's argv[0] (which GBAdhoc was started), argv[1] "launch", argv[2] the ROM.
#
#   bash launcher/tests/test_launch.sh [work dir]
# PPSSPP=path (default $HOME/ppsspp/build/PPSSPPSDL).  LAUNCHER_SRC=dir builds the launcher
# from another main.c + Makefile (an older one, as a control).  Only processes started here
# are stopped.
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
TREE="$(cd "$HERE/../.." && pwd)"
W="${1:-$HOME/xmbcat-e2e/launch}"
PPSSPP="${PPSSPP:-$HOME/ppsspp/build/PPSSPPSDL}"
SRC="${LAUNCHER_SRC:-$TREE/launcher}"
SECS="${SECS:-25}"
rm -rf "$W"; mkdir -p "$W/bin" "$W/demo"
[ -x "$PPSSPP" ] || { echo "no PPSSPP at $PPSSPP"; exit 2; }

# the DEMO launcher (built from a copy, so launcher/EBOOT.PBP is untouched) and the probe
cp "$SRC/main.c" "$SRC/Makefile" "$W/demo/"
docker run --rm -v "$TREE/launcher/tests/probe":/p -v "$W/demo":/d pspdev/pspdev sh -c \
  'cd /p && make >/dev/null 2>&1 && cp EBOOT.PBP /d/probe.PBP && make clean >/dev/null 2>&1; cd /d && make XMB_DEMO=1 >/dev/null 2>&1' \
  || { echo "FAIL: building the probe / DEMO launcher"; exit 2; }
DEMO="$W/demo/EBOOT.PBP"; PROBE="$W/demo/probe.PBP"
[ -f "$DEMO" ] && [ -f "$PROBE" ] || { echo "FAIL: no DEMO launcher or probe"; exit 2; }
gcc -O2 -Wall -I"$TREE/shared" -o "$W/bin/xmbwrap" "$TREE/tools/xw_cli.c" "$TREE/shared/xw_core.c" -lm || exit 2

rc=0
SB="$W/sb"; MS="$SB/ppsspp"
gbadhoc() {   # gbadhoc REL -- a GBAdhoc (the probe) at PSP/GAME/REL with roms/Test Game.gba
  mkdir -p "$MS/PSP/GAME/$1/roms"
  cp "$PROBE" "$MS/PSP/GAME/$1/EBOOT.PBP"
  head -c 4096 /dev/zero > "$MS/PSP/GAME/$1/roms/Test Game.gba"
}
entry() {     # entry FOLDER GBADHOC -- an entry at PSP/GAME/FOLDER whose launch.ini names GBADHOC
  "$W/bin/xmbwrap" --template "$DEMO" --root "$MS" --rom "Test Game.gba" --gbadhoc "$2" \
     --title "Test Game" --folder "$1" --no-art >/dev/null || { echo "FAIL: xmbwrap $1"; rc=1; }
}
fresh() { rm -rf "$SB"; mkdir -p "$MS/PSP/SYSTEM" "$MS/PSP/GAME"; }
run() {       # run CASE ENTRY WANT_ARGV0 (or "none": the launcher must refuse)
  local name="$1" ent="$2" want="$3" PID PGID i
  echo "== $name"
  rm -f "$MS/probe.txt"
  cat > "$MS/PSP/SYSTEM/ppsspp.ini" <<EOF
[General]
FirstRun = False
CheckForNewVersion = False
[Graphics]
GraphicsBackend = 3 (VULKAN)
SoftwareRenderer = True
[Network]
EnableWlan = False
EOF
  ( cd "$(dirname "$PPSSPP")" && XDG_CONFIG_HOME="$SB" SDL_AUDIODRIVER=dummy LIBGL_ALWAYS_SOFTWARE=1 \
    exec setsid timeout "$SECS" xvfb-run -a -s "-screen 0 1280x720x24 +extension GLX +render -noreset" \
    "$PPSSPP" --windowed "$MS/PSP/GAME/$ent/EBOOT.PBP" > "$W/$name-emu.log" 2>&1 ) &
  PID=$!
  for i in $(seq 1 $((SECS * 2))); do
    [ -s "$MS/probe.txt" ] && grep -q "^argv2=" "$MS/probe.txt" && break
    [ "$want" = none ] && [ "$i" -ge 16 ] && break       # 8 s: the launcher's error screen
    kill -0 $PID 2>/dev/null || break
    sleep 0.5
  done
  sleep 0.5
  PGID=$(ps -o pgid= -p $PID 2>/dev/null | tr -d ' ')
  [ -n "$PGID" ] && kill -- -"$PGID" 2>/dev/null
  wait $PID 2>/dev/null
  if [ "$want" = none ]; then
    if [ -s "$MS/probe.txt" ]; then echo "FAIL: $name: GBAdhoc was started: $(head -1 "$MS/probe.txt")"; rc=1
    else echo "  ok   no GBAdhoc started"; fi
    return
  fi
  local a0 a1 a2
  a0=$(sed -n 's/^argv0=//p' "$MS/probe.txt" 2>/dev/null)
  a1=$(sed -n 's/^argv1=//p' "$MS/probe.txt" 2>/dev/null)
  a2=$(sed -n 's/^argv2=//p' "$MS/probe.txt" 2>/dev/null)
  if [ "$a0" = "$want" ] && [ "$a1" = launch ] && [ "$a2" = "Test Game.gba" ]; then
    echo "  ok   started $a0 launch \"$a2\""
  else
    echo "FAIL: $name: argv0=\"$a0\" argv1=\"$a1\" argv2=\"$a2\", want argv0=\"$want\""; rc=1
  fi
}

# 1. today's layout (regression)
fresh; gbadhoc GBAdhoc; entry XMB_Test PSP/GAME/GBAdhoc
run top XMB_Test "ms0:/PSP/GAME/GBAdhoc/EBOOT.PBP"
# 2. GBAdhoc and the entry in a CAT_ category (prefix on), as launch.ini says
fresh; gbadhoc CAT_Emulators/GBAdhoc; entry CAT_Emulators/XMB_Test PSP/GAME/CAT_Emulators/GBAdhoc
run cat CAT_Emulators/XMB_Test "ms0:/PSP/GAME/CAT_Emulators/GBAdhoc/EBOOT.PBP"
# 3. GBAdhoc moved into a category (no prefix) after the entry was made
fresh; gbadhoc Emulators/GBAdhoc; entry XMB_Test PSP/GAME/GBAdhoc
run moved-in XMB_Test "ms0:/PSP/GAME/Emulators/GBAdhoc/EBOOT.PBP"
# 4. moved out of a sorted category (CAT_01...) to the top; the entry stays in the category
fresh; gbadhoc GBAdhoc; entry CAT_01Games/XMB_Test PSP/GAME/CAT_01Games/GBAdhoc
run moved-out CAT_01Games/XMB_Test "ms0:/PSP/GAME/GBAdhoc/EBOOT.PBP"
# 5. moved to another category; a folder of that name with no roms/ (not GBAdhoc) is passed over
fresh; gbadhoc 02Emus/GBAdhoc; mkdir -p "$MS/PSP/GAME/01Other/GBAdhoc"; cp "$PROBE" "$MS/PSP/GAME/01Other/GBAdhoc/EBOOT.PBP"
entry XMB_Test PSP/GAME/CAT_Old/GBAdhoc
run moved-across XMB_Test "ms0:/PSP/GAME/02Emus/GBAdhoc/EBOOT.PBP"
# 6. two levels down is not a category: not found, the launcher says so and starts nothing
fresh; gbadhoc CAT_A/Sub/GBAdhoc; entry XMB_Test PSP/GAME/GBAdhoc
run too-deep XMB_Test none

[ $rc = 0 ] && echo "ALL PASS" || echo "FAILED"
exit $rc
