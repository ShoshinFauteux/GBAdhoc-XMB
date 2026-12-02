#!/usr/bin/env bash
# launcher/tests/test_launch.sh -- the entry launcher run in PPSSPP (WSL/Linux, docker
# image pspdev/pspdev, a PPSSPP SDL build, xvfb-run): where it finds GBAdhoc.
#
# Each case is a card with GBAdhoc somewhere in PSP/GAME (top level or a Categories Lite
# category folder, GitHub issue #1) and one entry, made by the command-line maker.  GBAdhoc
# here is a probe EBOOT (tests/probe) that writes the argv it was started with to
# ms0:/probe.txt; the entry carries the DEMO launcher (launcher/Makefile XMB_DEMO=1, the
# same code but for the user-mode launch call PPSSPP emulates; systemctrl it does not),
# which also writes what it says on screen when it refuses to ms0:/launcher_fail.txt.
# PPSSPP has no ef0:, so the DEMO launcher is built with XMB_GO_SIM=1
# (shared/tests/psp_go_sim.h): ms0:/EF0 plays a PSP Go's internal storage.
# Checked: the probe's argv[0] (which GBAdhoc was started), argv[1] "launch", argv[2] the
# ROM; for a refusal, that the launcher said GBAdhoc was not found and started nothing.
# The ROM's name (shared/rom_resolve.h; the rule itself is tested on model firmwares by
# shared/tests/test_resolve.c): argv[2] is the path as the folders list it, whatever
# spelling launch.ini has; a name that is not ASCII with its rom8; a ROM that is gone.
# PPSSPP opens every long name and reports no 8.3 names, so the 8.3 side needs a PSP.
#
#   bash launcher/tests/test_launch.sh [work dir]
# PPSSPP=path (default $HOME/ppsspp/build/PPSSPPSDL).  LAUNCHER_SRC=dir builds the launcher
# from another main.c + Makefile (an older one, as a control: it has no failure file and no
# ef0: stand-in, so its refusals and Go cases fail too).  Only processes started here are
# stopped.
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
cp "$SRC/main.c" "$SRC/Makefile" "$TREE/shared/tests/psp_go_sim.h" "$TREE/shared/rom_resolve.h" "$TREE/shared/text_fold.h" "$W/demo/"
docker run --rm -v "$TREE/launcher/tests/probe":/p -v "$W/demo":/d pspdev/pspdev sh -c \
  'cd /p && make >/dev/null 2>&1 && cp EBOOT.PBP /d/probe.PBP && make clean >/dev/null 2>&1; cd /d && make XMB_DEMO=1 XMB_GO_SIM=1 GO_SIM_H=psp_go_sim.h >/dev/null 2>&1' \
  || { echo "FAIL: building the probe / DEMO launcher"; exit 2; }
DEMO="$W/demo/EBOOT.PBP"; PROBE="$W/demo/probe.PBP"
[ -f "$DEMO" ] && [ -f "$PROBE" ] || { echo "FAIL: no DEMO launcher or probe"; exit 2; }
gcc -O2 -Wall -I"$TREE/shared" -o "$W/bin/xmbwrap" "$TREE/tools/xw_cli.c" "$TREE/shared/xw_core.c" -lm || exit 2

rc=0
SB="$W/sb"; MS="$SB/ppsspp"; EF="$MS/EF0"
gbadhoc() {   # gbadhoc REL [CARD] -- a GBAdhoc (the probe) at PSP/GAME/REL with roms/Test Game.gba
  local c="${2:-$MS}"
  mkdir -p "$c/PSP/GAME/$1/roms"
  cp "$PROBE" "$c/PSP/GAME/$1/EBOOT.PBP"
  head -c 4096 /dev/zero > "$c/PSP/GAME/$1/roms/Test Game.gba"
}
game() {      # game REL [CARD] -- another homebrew (a game folder: EBOOT.PBP) at PSP/GAME/REL
  local c="${2:-$MS}"
  mkdir -p "$c/PSP/GAME/$1"; cp "$PROBE" "$c/PSP/GAME/$1/EBOOT.PBP"
}
entry() {     # entry FOLDER GBADHOC [CARD] -- an entry at PSP/GAME/FOLDER whose launch.ini names GBADHOC
  "$W/bin/xmbwrap" --template "$DEMO" --root "${3:-$MS}" --rom "Test Game.gba" --gbadhoc "$2" \
     --title "Test Game" --folder "$1" --no-art >/dev/null || { echo "FAIL: xmbwrap $1"; rc=1; }
}
romfile() {   # romfile GBADHOC_REL ROM_REL -- a ROM at PSP/GAME/GBADHOC_REL/roms/ROM_REL
  mkdir -p "$(dirname "$MS/PSP/GAME/$1/roms/$2")"; head -c 4096 /dev/zero > "$MS/PSP/GAME/$1/roms/$2"
}
entry_rom() { # entry_rom FOLDER GBADHOC ROM [ROM8] -- an entry whose launch.ini has rom = ROM (and rom8)
  "$W/bin/xmbwrap" --template "$DEMO" --root "$MS" --rom "$3" ${4:+--rom8 "$4"} --gbadhoc "$2" \
     --title "Test Game" --folder "$1" --no-art >/dev/null || { echo "FAIL: xmbwrap $1"; rc=1; }
}
fresh() { rm -rf "$SB"; mkdir -p "$MS/PSP/SYSTEM" "$MS/PSP/GAME"; }
go() { mkdir -p "$EF/PSP/GAME"; }    # this card is a PSP Go's: ms0:/EF0 is ef0:
run() {       # run CASE ENTRY WANT_ARGV0 [CARD] [WANT_ROM] (WANT "none": the launcher must refuse;
              # "norom": it must say the ROM is not there)
  local name="$1" ent="$2" want="$3" card="${4:-$MS}" wantrom="${5:-Test Game.gba}" PID PGID i
  echo "== $name"
  rm -f "$MS/probe.txt" "$MS/launcher_fail.txt"
  if [ "$card" = "$EF" ]; then
    # PPSSPP boots only from ms0:/PSP/GAME: a copy of the EBOOT there, and the stand-in's
    # marker saying it is the one on ef0: (shared/tests/psp_go_sim.h); no launch.ini, no roms/
    mkdir -p "$MS/PSP/GAME/$ent"; cp "$EF/PSP/GAME/$ent/EBOOT.PBP" "$MS/PSP/GAME/$ent/"
    : > "$EF/boot_from_ef0"; card="$MS"
  fi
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
    "$PPSSPP" --windowed "$card/PSP/GAME/$ent/EBOOT.PBP" > "$W/$name-emu.log" 2>&1 ) &
  PID=$!
  for i in $(seq 1 $((SECS * 2))); do
    [ -s "$MS/probe.txt" ] && grep -q "^argv2=" "$MS/probe.txt" && break
    [ -s "$MS/launcher_fail.txt" ] && { sleep 2; break; }   # then a moment: nothing else may start
    kill -0 $PID 2>/dev/null || break
    sleep 0.5
  done
  sleep 0.5
  PGID=$(ps -o pgid= -p $PID 2>/dev/null | tr -d ' ')
  [ -n "$PGID" ] && kill -- -"$PGID" 2>/dev/null
  wait $PID 2>/dev/null
  if [ "$want" = norom ]; then
    if [ -s "$MS/probe.txt" ]; then echo "FAIL: $name: GBAdhoc was started: $(sed -n 's/^argv2=//p' "$MS/probe.txt")"; rc=1
    elif ! grep -q "^The game's ROM is not in GBAdhoc's roms folder" "$MS/launcher_fail.txt" 2>/dev/null; then
      echo "FAIL: $name: the launcher did not say the ROM is missing ($(head -1 "$MS/launcher_fail.txt" 2>/dev/null || echo "nothing said"))"; rc=1
    else echo "  ok   nothing started; the launcher said: $(head -1 "$MS/launcher_fail.txt")"; fi
    return
  fi
  if [ "$want" = none ]; then
    if [ -s "$MS/probe.txt" ]; then echo "FAIL: $name: GBAdhoc was started: $(head -1 "$MS/probe.txt")"; rc=1
    elif ! grep -q "^GBAdhoc was not found" "$MS/launcher_fail.txt" 2>/dev/null; then
      echo "FAIL: $name: the launcher did not say GBAdhoc was not found ($(head -1 "$MS/launcher_fail.txt" 2>/dev/null || echo "nothing said"))"; rc=1
    else echo "  ok   nothing started; the launcher said: $(head -1 "$MS/launcher_fail.txt")"; fi
    return
  fi
  local a0 a1 a2
  a0=$(sed -n 's/^argv0=//p' "$MS/probe.txt" 2>/dev/null)
  a1=$(sed -n 's/^argv1=//p' "$MS/probe.txt" 2>/dev/null)
  a2=$(sed -n 's/^argv2=//p' "$MS/probe.txt" 2>/dev/null)
  if [ "$a0" = "$want" ] && [ "$a1" = launch ] && [ "$a2" = "$wantrom" ]; then
    echo "  ok   started $a0 launch \"$a2\""
  else
    echo "FAIL: $name: argv0=\"$a0\" argv1=\"$a1\" argv2=\"$a2\", want argv0=\"$want\" argv2=\"$wantrom\"$( [ -s "$MS/launcher_fail.txt" ] && echo "; the launcher said: $(head -1 "$MS/launcher_fail.txt")")"; rc=1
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
# 7. inside a game folder (it has an EBOOT.PBP, so it is a game, not a category): never looked in
fresh; game SOMEGAME; gbadhoc SOMEGAME/GBAdhoc; entry XMB_Test PSP/GAME/GBAdhoc
run in-a-game XMB_Test none
# 8. two installs: launch.ini's one wins over PSP/GAME/GBAdhoc (it is not a search)
fresh; gbadhoc GBAdhoc; gbadhoc CAT_Emu/GBAdhoc; entry XMB_Test PSP/GAME/CAT_Emu/GBAdhoc
run ini-wins XMB_Test "ms0:/PSP/GAME/CAT_Emu/GBAdhoc/EBOOT.PBP"
# 9. GBAdhoc in a folder of another name (GBAdhoc_beta) in a category, as launch.ini says
fresh; gbadhoc CAT_Emu/GBAdhoc_beta; entry CAT_Emu/XMB_Test PSP/GAME/CAT_Emu/GBAdhoc_beta
run other-name CAT_Emu/XMB_Test "ms0:/PSP/GAME/CAT_Emu/GBAdhoc_beta/EBOOT.PBP"
# 10. that GBAdhoc_beta moved to the top, a GBAdhoc beside it: found by its own folder name
fresh; gbadhoc GBAdhoc_beta; gbadhoc GBAdhoc; entry CAT_Emu/XMB_Test PSP/GAME/CAT_Emu/GBAdhoc_beta
run other-name-moved CAT_Emu/XMB_Test "ms0:/PSP/GAME/GBAdhoc_beta/EBOOT.PBP"
# 11-14. a PSP Go (ef0: = ms0:/EF0, shared/tests/psp_go_sim.h)
# 11. the entry on the Memory Stick, GBAdhoc where launch.ini says on the internal storage
fresh; go; gbadhoc GBAdhoc "$EF"; entry XMB_Test PSP/GAME/GBAdhoc
run go-other XMB_Test "ef0:/PSP/GAME/GBAdhoc/EBOOT.PBP"
# 12. ... GBAdhoc since moved into a category there: found on the other storage
fresh; go; gbadhoc CAT_Emu/GBAdhoc "$EF"; entry XMB_Test PSP/GAME/GBAdhoc
run go-moved XMB_Test "ef0:/PSP/GAME/CAT_Emu/GBAdhoc/EBOOT.PBP"
# 13. the entry in a category on the internal storage, GBAdhoc moved, a copy on each storage:
#     the entry's own storage first
fresh; go; gbadhoc Emus/GBAdhoc; gbadhoc CAT_Emu/GBAdhoc "$EF"; entry CAT_GBA/XMB_Test PSP/GAME/GBAdhoc "$EF"
run go-own-first CAT_GBA/XMB_Test "ef0:/PSP/GAME/CAT_Emu/GBAdhoc/EBOOT.PBP" "$EF"
# 14. the same entry on the internal storage, GBAdhoc moved into a category on the Memory Stick
fresh; go; gbadhoc Emus/GBAdhoc; entry CAT_GBA/XMB_Test PSP/GAME/GBAdhoc "$EF"
run go-ef0-to-ms0 CAT_GBA/XMB_Test "ms0:/PSP/GAME/Emus/GBAdhoc/EBOOT.PBP" "$EF"

# 15-19. the ROM's name
# 15. a name that is not ASCII, in a folder; launch.ini has the long path and rom8: the long
#     names as the folders list them (the ASCII folder is never shortened)
N15="Game Boy Advance/Pokémon - Edición Esmeralda (Spain).gba"
fresh; gbadhoc GBAdhoc; romfile GBAdhoc "$N15"; entry_rom XMB_Test PSP/GAME/GBAdhoc "$N15" "GAMEBO~1/POKMON~1.GBA"
run rom-long-rom8 XMB_Test "ms0:/PSP/GAME/GBAdhoc/EBOOT.PBP" "$MS" "$N15"
# 16. launch.ini spells folders and file in another case: the listing's own spelling is passed
#     (long folder names: PPSSPP lists a short one such as "hacks" in capitals, as FAT stores it)
fresh; gbadhoc GBAdhoc; romfile GBAdhoc "Rom Hacks Folder/Deep Sub Folder/Other Game (USA).gbc"
entry_rom XMB_Test PSP/GAME/GBAdhoc "ROM HACKS FOLDER/deep sub folder/other game (usa).GBC"
run rom-case XMB_Test "ms0:/PSP/GAME/GBAdhoc/EBOOT.PBP" "$MS" "Rom Hacks Folder/Deep Sub Folder/Other Game (USA).gbc"
# 17. GBAdhoc in a category, the ROM named with rom8 only where the long name is right too
fresh; gbadhoc CAT_Emu/GBAdhoc; romfile CAT_Emu/GBAdhoc "Pokémon Rojo.gba"; entry_rom CAT_Emu/XMB_Test PSP/GAME/CAT_Emu/GBAdhoc "Pokémon Rojo.gba" "POKMON~1.GBA"
run rom-cat CAT_Emu/XMB_Test "ms0:/PSP/GAME/CAT_Emu/GBAdhoc/EBOOT.PBP" "$MS" "Pokémon Rojo.gba"
# 18. a ROM outside roms/, by its whole path
fresh; gbadhoc GBAdhoc; mkdir -p "$MS/ROMS/GBA"; head -c 4096 /dev/zero > "$MS/ROMS/GBA/Pokémon Azul.gba"
entry_rom XMB_Test PSP/GAME/GBAdhoc "ms0:/roms/gba/Pokémon Azul.gba" "ms0:/ROMS/GBA/POKMON~1.GBA"
run rom-absolute XMB_Test "ms0:/PSP/GAME/GBAdhoc/EBOOT.PBP" "$MS" "ms0:/ROMS/GBA/Pokémon Azul.gba"
# 19. the ROM is gone: said on screen, nothing started
fresh; gbadhoc GBAdhoc; entry_rom XMB_Test PSP/GAME/GBAdhoc "Gone Game (USA).gba"
run rom-gone XMB_Test norom

[ $rc = 0 ] && echo "ALL PASS" || echo "FAILED"
exit $rc
