#!/usr/bin/env bash
# test_categories.sh -- the PSP app with Categories Lite category folders (GitHub issue #1),
# in PPSSPP through run_ppsspp.sh (WSL/Linux: a PPSSPP SDL build, xvfb-run, Pillow, gcc).
# Build the app first (psp/Makefile) and the launcher (launcher/Makefile).
#
#   bash tools/test_categories.sh [work dir]          (from psp/)
#
# Each case: a fixture card (make_fixture.py, placeholder ROMs), entries made beforehand by
# the command-line maker (tools/xw_cli.c), one key script, then the app's log, the text on
# its shots and the card itself (tools/check_entry.py --card) are checked.
#   cat-CAT_Emulators  GBAdhoc in a CAT_ category, the app in another (CAT_Tools), Emerald's
#                      entry in GBAdhoc's category, Mario Kart's at the top: make Kirby (beside
#                      GBAdhoc, name cut for 30 characters), make Golden Sun (a homebrew there
#                      already has that name: _2), update Emerald (in place), remove Mario Kart
#   cat-01Emus         the same, a sorted category with no prefix, the app at the top
#   gbmoved            Emerald's entry made, then GBAdhoc moved into a category: "GBAdhoc
#                      moved", Update rewrites launch.ini, the entry stays where it is
#   top                no categories at all (regression): GBAdhoc and the new entry at the top
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
APP="$(cd "$HERE/.." && pwd)"
TREE="$(cd "$APP/.." && pwd)"
W="${1:-$HOME/xmbcat-e2e/psp}"
TPL="$TREE/launcher/EBOOT.PBP"
[ -f "$APP/EBOOT.PBP" ] || { echo "build the app first (psp/Makefile)"; exit 2; }
[ -f "$TPL" ] || { echo "build the launcher first (launcher/Makefile)"; exit 2; }
rm -rf "$W"; mkdir -p "$W"
gcc -O2 -I"$TREE/shared" -o "$W/xmbwrap" "$TREE/tools/xw_cli.c" "$TREE/shared/xw_core.c" -lm 2>/dev/null || exit 2
rc=0
FIX=; OUT=; CARD=

fail() { echo "FAIL: $*"; rc=1; }
has() {      # has WHAT FILE PATTERN
  if grep -qF -- "$3" "$2" 2>/dev/null; then echo "  ok   $1"; else fail "$1 (no \"$3\" in $(basename "$2"))"; fi
}
hasnt() {
  if grep -qF -- "$3" "$2" 2>/dev/null; then fail "$1 (\"$3\" in $(basename "$2"))"; else echo "  ok   $1"; fi
}
ini() { sed -n "s/^$2 = //p" "$CARD/PSP/GAME/$1/launch.ini" 2>/dev/null; }
is() {       # is WHAT GOT WANT
  if [ "$2" = "$3" ]; then echo "  ok   $1"; else fail "$1: \"$2\", want \"$3\""; fi
}
fixture() {  # fixture NAME [--category CAT]
  FIX="$W/fix-$1"; OUT="$W/out-$1"; shift
  python3 "$HERE/make_fixture.py" "$FIX" "$@" >/dev/null || fail "make_fixture.py"
}
mk() {       # mk ARGS... -- an entry on the fixture card
  "$W/xmbwrap" --template "$TPL" --no-art "$@" >/dev/null || fail "xmbwrap $*"
}
run() {      # run NAME SCRIPT [app folder under PSP/GAME]
  XMB_SANDBOX="$W/sb-$1" XMB_APP_REL="${3:-GBAdhocXMB}" bash "$HERE/run_ppsspp.sh" "$FIX/ms" "$OUT" "$2" "" offline >/dev/null 2>&1
  CARD="$W/sb-$1/ppsspp"
  [ -f "$OUT/xmbapp.log" ] || fail "$1: no app log"
}
cardcheck() { python3 "$TREE/tools/check_entry.py" --card "$TPL" "$CARD" "$1" | sed 's/^/  /'; [ "${PIPESTATUS[0]}" = 0 ] || rc=1; }

for c in CAT_Emulators:Kirby_The_Amazing:CAT_Tools/GBAdhocXMB 01Emus:Kirby_The_Amazing_Mirror:GBAdhocXMB; do
  CAT="${c%%:*}"; rest="${c#*:}"; KIRBY="$CAT/${rest%%:*}"; APPREL="${rest#*:}"
  echo "== cat-$CAT: GBAdhoc in $CAT, the app in PSP/GAME/$APPREL"
  fixture "cat-$CAT" --category "$CAT"
  M="$FIX/ms"; G="PSP/GAME/$CAT/GBAdhoc"
  mk --rom-file "$M/$G/roms/Pokemon - Emerald Version (USA, Europe).gba" --title "Pokemon Emerald" --folder "$CAT/Pokemon_Emerald"
  mk --root "$M" --rom "racing/Mario Kart - Super Circuit (USA).gba" --gbadhoc "$G" --title "Mario Kart" --folder Mario_Kart
  mkdir -p "$M/PSP/GAME/$CAT/Golden_Sun" && cp "$TPL" "$M/PSP/GAME/$CAT/Golden_Sun/EBOOT.PBP"   # another homebrew
  run "cat-$CAT" "home idle demo:make:Amazing_Mirror idle w1200 demo:make:Golden_Sun idle w1200 demo:make:Emerald w900 x idle w1200 demo:remove:Mario_Kart w900 right x idle w1200 quit" "$APPREL"
  L="$OUT/xmbapp.log"
  has "the app runs from PSP/GAME/$APPREL" "$L" "GBAdhoc XMB start, app ms0:/PSP/GAME/$APPREL"
  has "GBAdhoc found in its category" "$L" "GBAdhoc: ms0:/$G, category $CAT"
  has "12 ROMs and both entries found" "$L" "scan: 12 ROMs, 2 entries"
  has "Kirby made beside GBAdhoc" "$L" "Making PSP/GAME/$KIRBY/"
  has "Golden Sun: the homebrew's name taken, _2" "$L" "Making PSP/GAME/$CAT/Golden_Sun_2/"
  has "Emerald: asked before replacing" "$L" "dialog Replace the existing entry?"
  has "Emerald updated in place" "$L" "Making PSP/GAME/$CAT/Pokemon_Emerald/"
  [ -f "$CARD/PSP/GAME/$CAT/Golden_Sun/launch.ini" ] && fail "the homebrew in $CAT was written into"
  [ -e "$CARD/PSP/GAME/Mario_Kart" ] && fail "Mario Kart's entry was not removed"
  is "Kirby: launch.ini's gbadhoc" "$(ini "$KIRBY" gbadhoc)" "$G"
  cat > "$W/cat-$CAT-expect.json" <<EOF
{"folders": ["$KIRBY", "$CAT/Golden_Sun_2", "$CAT/Pokemon_Emerald"], "absent": ["Mario_Kart"],
 "$KIRBY": {"gbadhoc": "$G", "rom": "Kirby & The Amazing Mirror (USA).gba"},
 "$CAT/Pokemon_Emerald": {"gbadhoc": "$G"}}
EOF
  cardcheck "$W/cat-$CAT-expect.json"
done

echo "== gbmoved: Emerald's entry made, then GBAdhoc moved into the category Emulators"
fixture gbmoved
M="$FIX/ms"
mk --rom-file "$M/PSP/GAME/GBAdhoc/roms/Pokemon - Emerald Version (USA, Europe).gba" --title "Pokemon Emerald" --folder Pokemon_Emerald
mkdir -p "$M/PSP/GAME/Emulators" && mv "$M/PSP/GAME/GBAdhoc" "$M/PSP/GAME/Emulators/"
run gbmoved "home idle demo:game:Emerald w1500 shot:moved demo:make:Emerald idle w1200 quit"
L="$OUT/xmbapp.log"
has "GBAdhoc found where it is now" "$L" "GBAdhoc: ms0:/PSP/GAME/Emulators/GBAdhoc, category Emulators"
has "the entry says GBAdhoc moved" "$OUT/moved.txt" "GBAdhoc moved to"          # wrapped: two lines
has "  ... and where to" "$OUT/moved.txt" "PSP/GAME/Emulators/GBAdhoc."
has "its action fixes the path" "$OUT/moved.txt" "Update entry · fix GBAdhoc path"
hasnt "no replace question for a fix" "$L" "dialog Replace the existing entry?"
has "updated in place" "$L" "Making PSP/GAME/Pokemon_Emerald/"
is "launch.ini's gbadhoc rewritten" "$(ini Pokemon_Emerald gbadhoc)" "PSP/GAME/Emulators/GBAdhoc"
echo '{"folders": ["Pokemon_Emerald"], "Pokemon_Emerald": {"gbadhoc": "PSP/GAME/Emulators/GBAdhoc"}}' > "$W/gbmoved-expect.json"
cardcheck "$W/gbmoved-expect.json"

echo "== top: no category folders (as before)"
fixture top
run top "home idle demo:make:Amazing_Mirror idle w1200 quit"
L="$OUT/xmbapp.log"
has "GBAdhoc at the top of PSP/GAME" "$L" "GBAdhoc: ms0:/PSP/GAME/GBAdhoc"
hasnt "no category" "$L" ", category "
has "12 ROMs, no entries" "$L" "scan: 12 ROMs, 0 entries"
has "Kirby made at the top, its whole name" "$L" "Making PSP/GAME/Kirby_The_Amazing_Mirror/"
echo '{"folders": ["Kirby_The_Amazing_Mirror"], "Kirby_The_Amazing_Mirror": {"gbadhoc": "PSP/GAME/GBAdhoc"}}' > "$W/top-expect.json"
cardcheck "$W/top-expect.json"

[ $rc = 0 ] && echo "ALL PASS" || echo "FAILED"
exit $rc
