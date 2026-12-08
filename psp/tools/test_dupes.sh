#!/usr/bin/env bash
# test_dupes.sh -- one game, one XMB entry: the PSP app's duplicate cases, in PPSSPP through
# run_ppsspp.sh (WSL/Linux: a PPSSPP SDL build, xvfb-run, Pillow, gcc).  Build the app first
# (psp/Makefile) and the launcher (launcher/Makefile).
#
#   bash tools/test_dupes.sh [work dir]          (from psp/)
#
#   copies   the same ROM in two folders (roms/Tetris.gb beside roms/GB/Tetris.gb, a copy an
#            older layout left: same name, size and CRC-32) is one game, as in the Windows app
#            (desktop/psp.c psp_scan): listed once, the copy an entry starts kept, and Make all
#            makes no second entry for it
#   order    an entry whose ROM is gone (launch.ini names old/Tetris.gb) and one whose ROM is
#            there (Tetris.gb), the stale one walked first: the game is the present one's
#            ("In XMB"), not the stale one's ("ROM moved"); the stale one is the "ROM missing" row
#   twin     two entries start one ROM (made by both apps, or copied by hand): the second is called
#            a second entry, not "ROM missing" (its ROM is there)
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
APP="$(cd "$HERE/.." && pwd)"
TREE="$(cd "$APP/.." && pwd)"
W="${1:-$HOME/xmbdupes-e2e/psp}"
TPL="$TREE/launcher/EBOOT.PBP"
[ -f "$APP/EBOOT.PBP" ] || { echo "build the app first (psp/Makefile)"; exit 2; }
[ -f "$TPL" ] || { echo "build the launcher first (launcher/Makefile)"; exit 2; }
rm -rf "$W"; mkdir -p "$W"
gcc -O2 -I"$TREE/shared" -o "$W/xmbwrap" "$TREE/tools/xw_cli.c" "$TREE/shared/xw_core.c" -lm 2>/dev/null || exit 2
rc=0
FIX=; OUT=; CARD=
TET="Tetris (World) (Rev 1).gb"

fail() { echo "FAIL: $*"; rc=1; }
has() {      # has WHAT FILE PATTERN
  if grep -qF -- "$3" "$2" 2>/dev/null; then echo "  ok   $1"; else fail "$1 (no \"$3\" in $(basename "$2"))"; fi
}
hasnt() {
  if grep -qF -- "$3" "$2" 2>/dev/null; then fail "$1 (\"$3\" in $(basename "$2"))"; else echo "  ok   $1"; fi
}
is() {       # is WHAT GOT WANT
  if [ "$2" = "$3" ]; then echo "  ok   $1"; else fail "$1: \"$2\", want \"$3\""; fi
}
fixture() {  # fixture NAME [make_fixture.py options]
  FIX="$W/fix-$1"; OUT="$W/out-$1"; shift
  python3 "$HERE/make_fixture.py" "$FIX" "$@" >/dev/null || fail "make_fixture.py"
}
mk() {       # mk ARGS... -- an entry on the fixture card
  "$W/xmbwrap" --template "$TPL" --no-art "$@" >/dev/null || fail "xmbwrap $*"
}
run() {      # run NAME SCRIPT
  XMB_SANDBOX="$W/sb-$1" bash "$HERE/run_ppsspp.sh" "$FIX/ms" "$OUT" "$2" "" offline >/dev/null 2>&1
  CARD="$W/sb-$1/ppsspp"
  [ -f "$OUT/xmbapp.log" ] || fail "$1: no app log"
}
entries_for() {   # entries_for ROM-SUFFIX -- how many launch.ini on the card start that ROM
  grep -l "^rom = .*$1\$" "$CARD"/PSP/GAME/*/launch.ini "$CARD"/PSP/GAME/*/*/launch.ini 2>/dev/null | wc -l
}

echo "== copies: $TET in roms/ and in roms/GB/ (the same file); the entry starts the roms/GB copy"
fixture copies
M="$FIX/ms"; G=PSP/GAME/GBAdhoc
mkdir -p "$M/$G/roms/GB" && cp -p "$M/$G/roms/$TET" "$M/$G/roms/GB/$TET"
mk --root "$M" --rom "GB/$TET" --gbadhoc "$G" --title "Tetris" --folder Tetris
run copies "home idle demo:game:Tetris w1500 shot:tet o w400 demo:confirm idle w900 x idle w1500 quit"
L="$OUT/xmbapp.log"
has "the copy is listed once (12 ROMs, not 13)" "$L" "scan: 12 ROMs, 1 entries"
has "the copy is said in the log" "$L" "is a copy of"
has "Tetris shows its entry" "$OUT/tet.txt" "In XMB"
has "Make all does not offer Tetris again (8 games, not 9)" "$L" "dialog Make 8 entries?"
is "one entry starts Tetris" "$(entries_for "$TET")" 1
grep -q "^rom = GB/$TET\$" "$CARD/PSP/GAME/Tetris/launch.ini" 2>/dev/null && echo "  ok   the kept copy is the one the entry starts" \
  || fail "Tetris's entry was changed"

echo "== order: a stale entry (old/$TET, gone) walked before the present one ($TET)"
fixture order
M="$FIX/ms"; G=PSP/GAME/GBAdhoc
mk --root "$M" --rom "old/$TET" --gbadhoc "$G" --title "Tetris Old" --folder AAA_Tetris_Old
mk --root "$M" --rom "$TET" --gbadhoc "$G" --title "Tetris" --folder ZZZ_Tetris
run order "home idle demo:game:Tetris_(World) w1500 shot:tet quit"
L="$OUT/xmbapp.log"
has "both entries found (12 ROMs and the stale one's row)" "$L" "scan: 13 ROMs, 2 entries"
has "Tetris is in the XMB (its own entry)" "$OUT/tet.txt" "In XMB"
hasnt "... not 'ROM moved' (the stale entry's)" "$OUT/tet.txt" "ROM moved"
hasnt "... no path to fix" "$OUT/tet.txt" "fix ROM path"

echo "== twin: two entries start Emerald (one made by each app): the second is said to be one, not a missing ROM"
fixture twin
M="$FIX/ms"; G=PSP/GAME/GBAdhoc
EM="Pokemon - Emerald Version (USA, Europe).gba"
mk --root "$M" --rom "$EM" --gbadhoc "$G" --title "Pokemon Emerald" --folder Pokemon_Emerald
mk --root "$M" --rom "$EM" --gbadhoc "$G" --title "Emerald Twin" --folder XMB_Pokemon_Emerald
run twin "home idle demo:game:Emerald_Twin w1500 shot:twin quit"
L="$OUT/xmbapp.log"
has "both entries found (12 ROMs and the second entry's row)" "$L" "scan: 13 ROMs, 2 entries"
has "the second entry is called one" "$OUT/twin.txt" "Two entries start"
hasnt "... not 'ROM missing'" "$OUT/twin.txt" "ROM missing"
hasnt "... not 'not on the Memory Stick'" "$OUT/twin.txt" "is not on the"

[ $rc = 0 ] && echo "ALL PASS" || echo "SOME FAILED"
exit $rc
