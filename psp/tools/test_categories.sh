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
#   go                 a PSP Go: the app built with XMB_GO_SIM=1 (shared/tests/psp_go_sim.h:
#                      ms0:/EF0 plays the internal storage ef0:, which PPSSPP lacks).  GBAdhoc in
#                      CAT_Emu on ef0:, the app on ms0:, entries on both: make Kirby (beside
#                      GBAdhoc, on ef0:), update two on ms0: in place (one made before GBAdhoc
#                      moved), remove one on ef0:; nothing is written on the other storage
#   names              GBAdhoc in a 22-byte category (names cut to 8): Kirby's name and _2.._19
#                      taken by other entries (_20, none replaced), Golden Sun's and _2.._99 all
#                      taken (refused); an entry in a 197-byte category updated in its own folder
#   manycats           70 category folders listed before GBAdhoc's: GBAdhoc and the entries found
# The cat-* cases also have an entry inside another game folder (OTHERGAME/Decoy): a game
# folder is never looked in, so it is never found.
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
# the app built with XMB_GO_SIM=1 (for the go case), in a copy so psp/EBOOT.PBP is untouched
mkdir -p "$W/gosim" && cp -r "$APP" "$W/gosim/psp" && cp -r "$TREE/shared" "$W/gosim/shared"
docker run --rm -v "$W/gosim":/build -w /build/psp pspdev/pspdev sh -c 'make clean >/dev/null 2>&1; make XMB_GO_SIM=1 >/dev/null 2>&1' \
  && [ -f "$W/gosim/psp/EBOOT.PBP" ] || { echo "FAIL: building the app with XMB_GO_SIM=1"; exit 2; }
GOSIM="$W/gosim/psp/EBOOT.PBP"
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
  mkdir -p "$M/PSP/GAME/OTHERGAME" && cp "$TPL" "$M/PSP/GAME/OTHERGAME/EBOOT.PBP"        # a game folder, never
  mk --root "$M" --rom "Tetris (World) (Rev 1).gb" --gbadhoc "$G" --title Decoy --folder Decoy   # looked in: an entry
  mv "$M/PSP/GAME/Decoy" "$M/PSP/GAME/OTHERGAME/"                                         # moved in by hand
  run "cat-$CAT" "home idle demo:make:Amazing_Mirror idle w1200 demo:make:Golden_Sun idle w1200 demo:make:Emerald w900 x idle w1200 demo:remove:Mario_Kart w900 right x idle w1200 quit" "$APPREL"
  L="$OUT/xmbapp.log"
  has "the app runs from PSP/GAME/$APPREL" "$L" "GBAdhoc XMB start, app ms0:/PSP/GAME/$APPREL"
  has "GBAdhoc found in its category" "$L" "GBAdhoc: ms0:/$G, category $CAT"
  has "12 ROMs and both entries found (none inside a game folder)" "$L" "scan: 12 ROMs, 2 entries"
  hasnt "nothing found inside a game folder" "$L" "OTHERGAME/"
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

echo "== go: a PSP Go (ef0: = ms0:/EF0): GBAdhoc in CAT_Emu on ef0:, the app and two entries on ms0:, one on ef0:"
fixture go
M="$FIX/ms"; E="$M/EF0"; G=PSP/GAME/CAT_Emu/GBAdhoc; KIRBY=CAT_Emu/Kirby_The_Amazing_Mirro
mkdir -p "$E/PSP/GAME/CAT_Emu" && mv "$M/PSP/GAME/GBAdhoc" "$E/PSP/GAME/CAT_Emu/"
mk --root "$M" --rom "Pokemon - Emerald Version (USA, Europe).gba" --gbadhoc "$G" --title "Pokemon Emerald" --folder CAT_GBA/Pokemon_Emerald
mk --root "$M" --rom "racing/Mario Kart - Super Circuit (USA).gba" --gbadhoc PSP/GAME/GBAdhoc --title "Mario Kart" --folder Mario_Kart
mk --root "$E" --rom "Tetris (World) (Rev 1).gb" --gbadhoc "$G" --title "Tetris" --folder CAT_Emu/Tetris
XMB_APP_EBOOT="$GOSIM" run go "home idle demo:make:Amazing_Mirror idle w1200 demo:make:Mario_Kart idle w1200 demo:make:Emerald w900 x idle w1200 demo:remove:Tetris w900 right x idle w1200 quit"
L="$OUT/xmbapp.log"; EC="$CARD/EF0"
has "a PSP Go" "$L" "GBAdhoc: ef0:/$G, category CAT_Emu"
has "12 ROMs, the entries on both storages found" "$L" "scan: 12 ROMs, 3 entries"
has "Kirby made beside GBAdhoc" "$L" "Making PSP/GAME/$KIRBY/"
has "Mario Kart updated in place (GBAdhoc moved)" "$L" "Making PSP/GAME/Mario_Kart/"
has "Emerald updated in place" "$L" "Making PSP/GAME/CAT_GBA/Pokemon_Emerald/"
[ -f "$EC/PSP/GAME/$KIRBY/EBOOT.PBP" ] || fail "Kirby is not on ef0: beside GBAdhoc"
[ -e "$CARD/PSP/GAME/CAT_Emu" ] && fail "a category made on ms0: for Kirby"
[ -e "$EC/PSP/GAME/Mario_Kart" ] && fail "Mario Kart's update written on ef0: (a copy)"
[ -e "$EC/PSP/GAME/CAT_GBA" ] && fail "Emerald's update written on ef0: (a copy)"
[ -e "$EC/PSP/GAME/CAT_Emu/Tetris" ] && fail "Tetris's entry was not removed from ef0:"
is "Mario Kart: launch.ini's gbadhoc rewritten on ms0:" "$(ini Mario_Kart gbadhoc)" "$G"
cat > "$W/go-ef0-expect.json" <<JSON
{"folders": ["$KIRBY"], "absent": ["CAT_Emu/Tetris", "Mario_Kart", "CAT_GBA/Pokemon_Emerald"],
 "$KIRBY": {"gbadhoc": "$G", "rom": "Kirby & The Amazing Mirror (USA).gba"}}
JSON
SAVE="$CARD"; CARD="$EC"; cardcheck "$W/go-ef0-expect.json"; CARD="$SAVE"
cat > "$W/go-ms0-expect.json" <<JSON
{"gbadhocCard": "$EC", "folders": ["Mario_Kart", "CAT_GBA/Pokemon_Emerald"],
 "Mario_Kart": {"gbadhoc": "$G"}, "CAT_GBA/Pokemon_Emerald": {"gbadhoc": "$G"}}
JSON
cardcheck "$W/go-ms0-expect.json"

echo "== names: GBAdhoc in a 22-byte category (names cut to 8). Kirby's name and _2.._19 taken by other"
echo "   entries: _20.  Golden Sun's name and _2.._99 all taken: refused.  An entry in a 197-byte category:"
echo "   updated in its own folder"
CAT=CAT_GameBoyAdvanceHack; LONG="CAT_$(printf 'x%.0s' $(seq 193))"
fixture names --category "$CAT"
M="$FIX/ms"; G="PSP/GAME/$CAT/GBAdhoc"
for k in Th $(seq 2 19); do      # Kirby_The_Amazing_Mirror cut to 8, then Kirby_2 .. Kirby_19
  mk --root "$M" --rom "Tetris (World) (Rev 1).gb" --gbadhoc "$G" --title "Tetris $k" --folder "$CAT/Kirby_$k"
done
mkdir -p "$M/PSP/GAME/$CAT/Golden_S"      # Golden_Sun cut to 8, Golden_2 .. Golden_9, Golde_10 .. Golde_99
for k in $(seq 2 9); do mkdir -p "$M/PSP/GAME/$CAT/Golden_$k"; done
for k in $(seq 10 99); do mkdir -p "$M/PSP/GAME/$CAT/Golde_$k"; done
mk --root "$M" --rom "Pokemon - Emerald Version (USA, Europe).gba" --gbadhoc "$G" --title "Pokemon Emerald" --folder "$LONG/Pokemon_Emerald"
run names "home idle demo:make:Amazing_Mirror idle w1200 demo:make:Golden_Sun idle w1200 demo:make:Emerald w900 x idle w1200 quit"
L="$OUT/xmbapp.log"
has "GBAdhoc in its category" "$L" "GBAdhoc: ms0:/$G, category $CAT"
has "Kirby: its name and _2.._19 taken, _20" "$L" "Making PSP/GAME/$CAT/Kirby_20/"
n=0; for k in Th $(seq 2 19); do [ "$(ini "$CAT/Kirby_$k" rom)" = "Tetris (World) (Rev 1).gb" ] || n=$((n + 1)); done
is "the 19 other entries untouched" "$n" 0
has "Golden Sun: every name taken, refused" "$L" "Every folder name for \"Golden Sun\" is taken"
is "Golden Sun's taken folders not written into" "$(ls "$CARD/PSP/GAME/$CAT"/Golde*/launch.ini 2>/dev/null | wc -l)" 0
grep "entry written rc 0" "$L" | grep -qF "ms0:/PSP/GAME/$LONG/Pokemon_Emerald" && echo "  ok   Emerald updated in its own 213-byte folder" \
  || fail "Emerald's update not written to ms0:/PSP/GAME/$LONG/Pokemon_Emerald"
is "nothing else made in the long category" "$(ls "$CARD/PSP/GAME/$LONG")" "Pokemon_Emerald"
cat > "$W/names-expect.json" <<EOF
{"folders": ["$CAT/Kirby_20", "$CAT/Kirby_Th", "$CAT/Kirby_19", "$LONG/Pokemon_Emerald"],
 "$CAT/Kirby_20": {"gbadhoc": "$G", "rom": "Kirby & The Amazing Mirror (USA).gba"},
 "$CAT/Kirby_19": {"rom": "Tetris (World) (Rev 1).gb"}}
EOF
cardcheck "$W/names-expect.json"

echo "== manycats: 70 category folders listed before GBAdhoc's (CAT_A00 .. CAT_A69, then CAT_Zz_Emus)"
fixture manycats --category CAT_Zz_Emus
M="$FIX/ms"; G=PSP/GAME/CAT_Zz_Emus/GBAdhoc
for i in $(seq -w 0 69); do mkdir -p "$M/PSP/GAME/CAT_A$i/Empty"; done
mk --rom-file "$M/$G/roms/Pokemon - Emerald Version (USA, Europe).gba" --title "Pokemon Emerald" --folder CAT_Zz_Emus/Pokemon_Emerald
mk --root "$M" --rom "Tetris (World) (Rev 1).gb" --gbadhoc "$G" --title "Tetris" --folder CAT_A69/Tetris
run manycats "home idle w600 quit"
L="$OUT/xmbapp.log"
has "GBAdhoc found in the 71st category" "$L" "GBAdhoc: ms0:/$G, category CAT_Zz_Emus"
has "12 ROMs, both entries (in CAT_A69 and CAT_Zz_Emus)" "$L" "scan: 12 ROMs, 2 entries"
hasnt "no category folder passed over" "$L" "is not looked in"

[ $rc = 0 ] && echo "ALL PASS" || echo "FAILED"
exit $rc
