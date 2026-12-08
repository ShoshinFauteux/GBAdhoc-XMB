#!/usr/bin/env bash
# test_app.sh [OUT_DIR] -- GBAdhoc XMB (desktop/dist/GBAdhoc-XMB.exe) end to end, on Windows
# (Git Bash).  Every case runs the real app -- host, WebView2, UI -- on a fake PSP
# made by make_fakepsp.py (placeholder ROMs, no games), offline (XMB_NET=offline) so
# nothing depends on GitHub, with its own app-data folder.  The app is never pointed
# at a real drive: --fake-psp makes it ignore every drive letter.  Its window is never
# seen: XMB_TEST_OFFSCREEN=1 puts it off every monitor, with no taskbar button, never
# activated (desktop/host.c g_offscreen), and every case checks that the page still
# counted as shown.
#   main      scan + recognition, make all (one write "unplugged" -> the queue
#              stops there and resumes there), fix a moved ROM's entry, remove one;
#              every entry then checked by check_entry.py --card
#   eboot      unplugged after EBOOT.PBP: nothing reaches PSP/GAME; next scan clears it
#   move       unplugged after the write, before the move: next scan finishes it
#   move-update  the same while updating an entry: the next scan finishes the swap
#   resumescan unplugged during a queue, the PSP app makes one of its games meanwhile: Resume
#              reads the PSP again first, so that game gets no second entry
#   twin       two entries start one ROM: the second is called that, not "ROM missing"
#   full       0 MB free: refused, banner, buttons off
#   exists     another program owns the folder name: never replaced, the entry takes _2
#   nopsp      no PSP: the waiting screen
#   go         a PSP Go's internal storage (ef0:)
#   cat-*      Categories Lite (GitHub issue #1): GBAdhoc, the app and entries in category
#              folders, CAT_ / no prefix / sorted; make, update and remove there
#   catmove, cateboot  the unplug cases, writing into a category
#   gbmoved    entries made, then GBAdhoc moved into a category
#   collide    a category folder with an entry's name: read, never written into (_2)
#   dedupe     names cut for a category collide: the Make button and Make all give each game
#              its own folder (_2, _3 ...), never another game's; all 99 names taken: refused
#   gotwo      a PSP Go: GBAdhoc on ef0: in a category, entries on ms0: (in a category, and one
#              made before GBAdhoc moved): updated and removed there, never copied to ef0:
#   gotwo-move that Go, unplugged while updating ms0:'s entry: the next scan finishes it on ms0:
#   gotwo-both a Go with GBAdhoc on both storages: an entry naming the other storage's GBAdhoc
#              is in the XMB, not "GBAdhoc moved" (the launcher starts that one)
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
. "$HERE/tests/no_real_volumes.sh"   # real volumes OFF for every app instance
EXE="$HERE/dist/GBAdhoc-XMB.exe"
TPL="$HERE/../launcher/EBOOT.PBP"
OUT="${1:-$(mktemp -d)}"
mkdir -p "$OUT"
win() { if command -v cygpath >/dev/null 2>&1; then cygpath -m "$1"; else echo "$1"; fi; }
PY=python; command -v python >/dev/null 2>&1 || PY=python3
[ -x "$EXE" ] || { echo "build first: desktop/build.sh"; exit 2; }
[ -f "$TPL" ] || { echo "build the launcher first"; exit 2; }
rc=0

fresh() {   # fresh NAME [make_fakepsp.py options] -> $CARD; Emerald's entry (in GBAdhoc's category
            # with --category) and Mario Kart's (top of PSP/GAME, its ROM moved since)
  local cat="" a
  CARD="$OUT/$1"; shift
  for a in "$@"; do [ "$a" = --category ] && cat=next || { [ "$cat" = next ] && cat="$a"; }; done
  rm -rf "$CARD"
  $PY "$HERE/tests/make_fakepsp.py" "$CARD" "$@" >/dev/null
  GBDIR="PSP/GAME/${cat:+$cat/}GBAdhoc"
  "$HERE/dist/xmbwrap.exe" --rom-file "$CARD/$GBDIR/roms/Pokemon - Emerald Version (USA, Europe).gba" \
     --title "Pokemon Emerald" --folder "${cat:+$cat/}XMB_Pokemon_Emerald" >/dev/null
  "$HERE/dist/xmbwrap.exe" --root "$CARD" --rom "Mario Kart - Super Circuit (USA).gba" --gbadhoc "$GBDIR" \
     --title "Mario Kart Super Circuit" --folder XMB_Mario_Kart_Super_Circuit --no-art >/dev/null
}

app() {     # app CASE TEST [fake spec ...] -- one run of the real app; result in $OUT/CASE.json
  local c="$1" t="$2" s; shift 2
  local fakes=()
  [ $# -eq 0 ] && set -- "$CARD"
  for s in "$@"; do fakes+=(--fake-psp "$(win "$s")"); done
  rm -f "$OUT/$c.json"
  mkdir -p "$OUT/appdata-$c/cache/dat" && cp "$OUT"/dats/*.dat "$OUT/appdata-$c/cache/dat/"
  XMB_TEST_OFFSCREEN=1 XMB_NET=offline XMB_APPDATA="$(win "$OUT/appdata-$c")" timeout 120 "$EXE" "${fakes[@]}" \
     --ui-dir "$(win "$HERE/ui")" --script "$(win "$HERE/tests/e2e.js")" --open "?test=$t" \
     --result "$(win "$OUT/$c.json")"
  [ -f "$OUT/$c.json" ] || { echo "FAIL: $c: the app gave no result"; rc=1; return 1; }
}

result() { $PY "$HERE/tests/result.py" "$@" || rc=1; }
cardcheck() { $PY "$HERE/../tools/check_entry.py" --card "$TPL" "$CARD" "$@" || rc=1; }

[ -x "$HERE/dist/xmbwrap.exe" ] || { echo "build dist/xmbwrap.exe first"; exit 2; }

# The No-Intro lists, once (the app runs offline, as it does with lists it
# cached on an earlier day).  XMB_TEST_DATS=DIR uses DATs already on disk.
mkdir -p "$OUT/dats"
for s in "Game Boy Advance:GBA" "Game Boy Color:GBC" "Game Boy:GB"; do
  n="${s%%:*}"; k="${s##*:}"
  [ -s "$OUT/dats/$k.dat" ] && continue
  if [ -n "${XMB_TEST_DATS:-}" ] && [ -s "$XMB_TEST_DATS/$k.dat" ]; then cp "$XMB_TEST_DATS/$k.dat" "$OUT/dats/"; continue; fi
  curl -sf -m 120 -o "$OUT/dats/$k.dat" \
    "https://raw.githubusercontent.com/libretro/libretro-database/master/metadat/no-intro/Nintendo%20-%20${n// /%20}.dat" ||
    { echo "need the No-Intro DATs: online once, or XMB_TEST_DATS=DIR"; exit 2; }
done

echo "== main: scan, make all (unplug at the 3rd, resume), fix a moved ROM, remove one"
fresh main
XMB_FAULT=eboot@3 app main main && result "$OUT/main.json"
cat > "$OUT/main-expect.json" <<'EOF'
{"folders": ["XMB_Pokemon_Emerald", "XMB_Mario_Kart_Super_Circuit", "XMB_Kirby_The_Amazing_Mirror",
             "XMB_Golden_Sun", "XMB_Pokemon_MonoMyth", "XMB_Fire_Emblem_The_Morrow_s", "XMB_Pokemon_Crystal"],
 "absent": ["XMB_Tetris"],
 "XMB_Mario_Kart_Super_Circuit": {"title": "Mario Kart Super Circuit", "rom": "racing/Mario Kart - Super Circuit (USA).gba"},
 "XMB_Pokemon_Crystal": {"title": "Pokemon Crystal", "rom": "GBC/Pokemon - Crystal Version (USA, Europe) (Rev 1).gbc"},
 "XMB_Kirby_The_Amazing_Mirror": {"rom": "GBA/Kirby & The Amazing Mirror (USA).gba"},
 "XMB_Pokemon_MonoMyth": {"title": "Pokemon MonoMyth", "rom": "hacks/Pokemon MonoMyth v1.2.gba"}}
EOF
cardcheck "$OUT/main-expect.json"
ls "$CARD/PSP/GAME/GBAdhoc/xmb/stage" 2>/dev/null | grep -q . && { echo "FAIL: stage not empty"; rc=1; }

echo "== eboot: unplugged after EBOOT.PBP"
fresh eboot
XMB_FAULT=eboot app eboot1 makeone && result "$OUT/eboot1.json" code=disconnected
[ -d "$CARD/PSP/GAME/XMB_Kirby_The_Amazing_Mirror" ] && { echo "FAIL: half an entry reached PSP/GAME"; rc=1; }
app eboot2 scanonly && result "$OUT/eboot2.json" recovered=discarded:XMB_Kirby_The_Amazing_Mirror
echo '{"romMissing": ["XMB_Mario_Kart_Super_Circuit"]}' > "$OUT/eboot-expect.json"; cardcheck "$OUT/eboot-expect.json"

echo "== move: unplugged after writing, before the move"
fresh move
XMB_FAULT=move app move1 makeone && result "$OUT/move1.json" code=disconnected
app move2 scanonly && result "$OUT/move2.json" recovered=finished:XMB_Kirby_The_Amazing_Mirror
echo '{"folders": ["XMB_Kirby_The_Amazing_Mirror"], "romMissing": ["XMB_Mario_Kart_Super_Circuit"]}' > "$OUT/move-expect.json"
cardcheck "$OUT/move-expect.json"

echo "== move-update: unplugged while updating an entry, before the swap: the next scan finishes the swap"
fresh moveupd
XMB_FAULT=move app moveupd1 "updateone&rom=Pokemon" && result "$OUT/moveupd1.json" code=disconnected
[ -f "$CARD/PSP/GAME/GBAdhoc/xmb/stage/XMB_Pokemon_Emerald.ready" ] || { echo "FAIL: no ready stage"; rc=1; }
cp "$CARD/PSP/GAME/GBAdhoc/xmb/stage/XMB_Pokemon_Emerald/EBOOT.PBP" "$OUT/moveupd-new.pbp" 2>/dev/null
app moveupd2 scanonly && result "$OUT/moveupd2.json" recovered=finished:XMB_Pokemon_Emerald
cmp -s "$OUT/moveupd-new.pbp" "$CARD/PSP/GAME/XMB_Pokemon_Emerald/EBOOT.PBP" || { echo "FAIL: the update did not reach PSP/GAME"; rc=1; }
[ -e "$CARD/PSP/GAME/GBAdhoc/xmb" ] && { echo "FAIL: working folders left in GBAdhoc/xmb"; rc=1; }
echo '{"folders": ["XMB_Pokemon_Emerald"], "romMissing": ["XMB_Mario_Kart_Super_Circuit"]}' > "$OUT/moveupd-expect.json"
cardcheck "$OUT/moveupd-expect.json"

echo "== unplug: the cable pulled during a queue, then put back"
fresh unplug
( XMB_SLOW=1200 app unplug unplug ) &
pid=$!
for i in $(seq 1 300); do   # first new entry written -> pull it
  [ "$(ls -d "$CARD"/PSP/GAME/XMB_* 2>/dev/null | wc -l)" -ge 3 ] && break
  sleep 0.1
done
mv "$CARD/PSP" "$CARD/PSP.unplugged"; sleep 6; mv "$CARD/PSP.unplugged" "$CARD/PSP"
wait $pid
[ -f "$OUT/unplug.json" ] && result "$OUT/unplug.json"
echo '{"romMissing": ["XMB_Mario_Kart_Super_Circuit"], "folders": ["XMB_Kirby_The_Amazing_Mirror", "XMB_Golden_Sun", "XMB_Pokemon_Crystal", "XMB_Tetris"]}' > "$OUT/unplug-expect.json"
cardcheck "$OUT/unplug-expect.json"

echo "== resumescan: unplugged during a queue; meanwhile the PSP app makes Tetris's entry; back, Resume"
fresh resumescan
( XMB_SLOW=1200 app resumescan resumescan ) &
pid=$!
for i in $(seq 1 300); do   # first new entry written -> pull it
  [ "$(ls -d "$CARD"/PSP/GAME/XMB_* 2>/dev/null | wc -l)" -ge 3 ] && break
  sleep 0.1
done
mv "$CARD/PSP" "$CARD/PSP.unplugged"
# the PSP app, on the PSP itself, makes Tetris's entry under its own folder name (Tetris)
SCR="$OUT/resumescan-psp"; rm -rf "$SCR"; mkdir -p "$SCR/PSP/GAME"
"$HERE/dist/xmbwrap.exe" --root "$SCR" --rom "GB/Tetris (World) (Rev 1).gb" --gbadhoc PSP/GAME/GBAdhoc \
   --title "Tetris" --folder Tetris --no-art >/dev/null && mv "$SCR/PSP/GAME/Tetris" "$CARD/PSP.unplugged/GAME/" \
   || { echo "FAIL: the PSP app's Tetris entry"; rc=1; }
sleep 6; mv "$CARD/PSP.unplugged" "$CARD/PSP"
wait $pid
[ -f "$OUT/resumescan.json" ] && result "$OUT/resumescan.json"
echo '{"romMissing": ["XMB_Mario_Kart_Super_Circuit"], "folders": ["Tetris", "XMB_Golden_Sun", "XMB_Pokemon_Crystal"],
 "absent": ["XMB_Tetris"], "Tetris": {"rom": "GB/Tetris (World) (Rev 1).gb"}}' > "$OUT/resumescan-expect.json"
cardcheck "$OUT/resumescan-expect.json"

echo "== twin: a second entry for Emerald (made by the other app): called one, not a missing ROM"
fresh twin
"$HERE/dist/xmbwrap.exe" --rom-file "$CARD/PSP/GAME/GBAdhoc/roms/Pokemon - Emerald Version (USA, Europe).gba" \
   --title "Pokemon Emerald" --folder Pokemon_Emerald --no-art >/dev/null
app twin twinentry && result "$OUT/twin.json"

echo "== full: no space"
fresh full
XMB_FAKE_FREE_MB=0 app full full && result "$OUT/full.json"

echo "== exists: another program's folder"
fresh exists
mkdir -p "$CARD/PSP/GAME/XMB_Golden_Sun" && cp "$CARD/PSP/GAME/SOMEAPP/EBOOT.PBP" "$CARD/PSP/GAME/XMB_Golden_Sun/"
app exists exists && result "$OUT/exists.json"
cmp -s "$CARD/PSP/GAME/SOMEAPP/EBOOT.PBP" "$CARD/PSP/GAME/XMB_Golden_Sun/EBOOT.PBP" && [ ! -e "$CARD/PSP/GAME/XMB_Golden_Sun/launch.ini" ] || { echo "FAIL: the other program was touched"; rc=1; }
echo '{"folders": ["XMB_Golden_Sun_2"], "absent": ["XMB_Golden_Sun"], "romMissing": ["XMB_Mario_Kart_Super_Circuit"],
 "XMB_Golden_Sun_2": {"rom": "Golden Sun (USA, Europe).gba"}}' > "$OUT/exists-expect.json"
cardcheck "$OUT/exists-expect.json"

echo "== nopsp: nothing connected (and settings saved by an older version: the Mono theme)"
mkdir -p "$OUT/appdata-nopsp" && printf '{"prefs":{"palette":"mono","theme":"light"}}' > "$OUT/appdata-nopsp/prefs.json"
app nopsp nopsp "$OUT/no-such-psp" && result "$OUT/nopsp.json"

echo "== go: a PSP Go's internal storage"
fresh go --go
app go makeone "$CARD,ef0,go" && result "$OUT/go.json" code=ok
echo '{"folders": ["XMB_Kirby_The_Amazing_Mirror"], "romMissing": ["XMB_Mario_Kart_Super_Circuit"]}' > "$OUT/go-expect.json"
cardcheck "$OUT/go-expect.json"

# ---- Categories Lite (GitHub issue #1) ----
# GBAdhoc, the XMB app and an entry in category folders: prefix on (CAT_), off, and sorted
# (v1.6: CAT_01Name, 01Name).  A new entry goes beside GBAdhoc, its name cut so
# <category>/<name> fits 30 characters (folder mode).
for c in CAT_Emulators:XMB_Kirby_The_Ama Emulators:XMB_Kirby_The_Amazing CAT_01Emus:XMB_Kirby_The_Amazin \
         01Emus:XMB_Kirby_The_Amazing_Mi; do
  CAT="${c%%:*}"; KIRBY="$CAT/${c##*:}"
  echo "== cat-$CAT: GBAdhoc, the app and Emerald's entry in category folders; make, update, remove"
  fresh "cat-$CAT" --category "$CAT" --app-category CAT_Tools
  cp "$CARD/PSP/GAME/$CAT/OTHERAPP/EBOOT.PBP" "$OUT/otherapp-$CAT.pbp"
  # an entry moved by hand into a game folder (SOMEAPP has an EBOOT.PBP): never looked in, never found
  "$HERE/dist/xmbwrap.exe" --root "$CARD" --rom "GBC/Pokemon - Crystal Version (USA, Europe) (Rev 1).gbc" --gbadhoc "PSP/GAME/$CAT/GBAdhoc" \
     --title "Decoy" --folder XMB_Decoy --no-art >/dev/null && mv "$CARD/PSP/GAME/XMB_Decoy" "$CARD/PSP/GAME/SOMEAPP/" \
     || { echo "FAIL: making the decoy entry"; rc=1; }
  app "cat-$CAT" "category&cat=$CAT" && result "$OUT/cat-$CAT.json" "kirby=$KIRBY"
  cat > "$OUT/cat-$CAT-expect.json" <<EOF
{"folders": ["XMB_Mario_Kart_Super_Circuit", "$KIRBY"], "absent": ["$CAT/XMB_Pokemon_Emerald"],
 "$KIRBY": {"gbadhoc": "PSP/GAME/$CAT/GBAdhoc", "rom": "GBA/Kirby & The Amazing Mirror (USA).gba"},
 "XMB_Mario_Kart_Super_Circuit": {"gbadhoc": "PSP/GAME/$CAT/GBAdhoc", "rom": "racing/Mario Kart - Super Circuit (USA).gba"}}
EOF
  cardcheck "$OUT/cat-$CAT-expect.json"
  cmp -s "$OUT/otherapp-$CAT.pbp" "$CARD/PSP/GAME/$CAT/OTHERAPP/EBOOT.PBP" && [ ! -e "$CARD/PSP/GAME/$CAT/OTHERAPP/launch.ini" ] \
    || { echo "FAIL: the other homebrew in $CAT was touched"; rc=1; }
  ls "$CARD/PSP/GAME/$CAT/GBAdhoc/xmb" 2>/dev/null | grep -q . && { echo "FAIL: working folders left in GBAdhoc/xmb"; rc=1; }
done

echo "== cat-move: unplugged after writing into a category, before the move; the next scan finishes it there"
fresh catmove --category CAT_Emulators
XMB_FAULT=move app catmove1 makeone && result "$OUT/catmove1.json" code=disconnected
[ -e "$CARD/PSP/GAME/CAT_Emulators/XMB_Kirby_The_Ama" ] && { echo "FAIL: half an entry reached the category"; rc=1; }
[ -f "$CARD/PSP/GAME/CAT_Emulators/GBAdhoc/xmb/stage/CAT_Emulators~XMB_Kirby_The_Ama.ready" ] || { echo "FAIL: no ready stage"; rc=1; }
app catmove2 scanonly && result "$OUT/catmove2.json" recovered=finished:CAT_Emulators/XMB_Kirby_The_Ama
echo '{"folders": ["CAT_Emulators/XMB_Kirby_The_Ama", "CAT_Emulators/XMB_Pokemon_Emerald"], "romMissing": ["XMB_Mario_Kart_Super_Circuit"], "absent": ["XMB_Kirby_The_Ama"]}' > "$OUT/catmove-expect.json"
cardcheck "$OUT/catmove-expect.json"
echo "== cat-eboot: unplugged after EBOOT.PBP in a category: nothing reaches it; the next scan clears it"
fresh cateboot --category CAT_Emulators
XMB_FAULT=eboot app cateboot1 makeone && result "$OUT/cateboot1.json" code=disconnected
app cateboot2 scanonly && result "$OUT/cateboot2.json" recovered=discarded:CAT_Emulators/XMB_Kirby_The_Ama
[ -e "$CARD/PSP/GAME/CAT_Emulators/XMB_Kirby_The_Ama" ] && { echo "FAIL: half an entry reached the category"; rc=1; }
echo '{"absent": ["CAT_Emulators/XMB_Kirby_The_Ama"], "romMissing": ["XMB_Mario_Kart_Super_Circuit"]}' > "$OUT/cateboot-expect.json"
cardcheck "$OUT/cateboot-expect.json"

echo "== gbmoved: entries made, then GBAdhoc moved into a category: flagged, updated in place"
fresh gbmoved
mkdir -p "$CARD/PSP/GAME/CAT_Emulators" && mv "$CARD/PSP/GAME/GBAdhoc" "$CARD/PSP/GAME/CAT_Emulators/"
app gbmoved gbmoved && result "$OUT/gbmoved.json" kirby=CAT_Emulators/XMB_Kirby_The_Ama
cat > "$OUT/gbmoved-expect.json" <<'EOF'
{"folders": ["XMB_Pokemon_Emerald", "XMB_Mario_Kart_Super_Circuit", "CAT_Emulators/XMB_Kirby_The_Ama"],
 "XMB_Pokemon_Emerald": {"gbadhoc": "PSP/GAME/CAT_Emulators/GBAdhoc"},
 "XMB_Mario_Kart_Super_Circuit": {"gbadhoc": "PSP/GAME/GBAdhoc"},
 "romMissing": ["XMB_Mario_Kart_Super_Circuit"], "gbMoved": ["XMB_Mario_Kart_Super_Circuit"],
 "gbadhocNow": "PSP/GAME/CAT_Emulators/GBAdhoc"}
EOF
cardcheck "$OUT/gbmoved-expect.json"

echo "== collide: a category folder named like an entry (XMB_Golden_Sun): read, never written into"
fresh collide
mkdir -p "$CARD/PSP/GAME/XMB_Golden_Sun/SOMEGAME" && cp "$CARD/PSP/GAME/SOMEAPP/EBOOT.PBP" "$CARD/PSP/GAME/XMB_Golden_Sun/SOMEGAME/"
"$HERE/dist/xmbwrap.exe" --root "$CARD" --rom "GB/Tetris (World) (Rev 1).gb" --title "Tetris" \
   --folder XMB_Golden_Sun/XMB_Tetris --no-art >/dev/null || { echo "FAIL: xmbwrap into a category"; rc=1; }
app collide collide && result "$OUT/collide.json"
cmp -s "$CARD/PSP/GAME/SOMEAPP/EBOOT.PBP" "$CARD/PSP/GAME/XMB_Golden_Sun/SOMEGAME/EBOOT.PBP" || { echo "FAIL: the homebrew in the category was touched"; rc=1; }
[ -e "$CARD/PSP/GAME/XMB_Golden_Sun/EBOOT.PBP" ] || [ -e "$CARD/PSP/GAME/XMB_Golden_Sun/launch.ini" ] && { echo "FAIL: the category was written into"; rc=1; }
echo '{"folders": ["XMB_Pokemon_Emerald", "XMB_Golden_Sun_2"], "absent": ["XMB_Golden_Sun", "XMB_Golden_Sun/XMB_Tetris"], "romMissing": ["XMB_Mario_Kart_Super_Circuit"]}' > "$OUT/collide-expect.json"
cardcheck "$OUT/collide-expect.json"

echo "== gotwo: a PSP Go, GBAdhoc in a category on the internal storage, entries on the Memory Stick:"
echo "   one in a category, one made when GBAdhoc was at the top; both updated there, one removed there"
gotwo_cards() {   # gotwo_cards NAME -> $EF0 $MS0
  EF0="$OUT/$1-ef0"; MS0="$OUT/$1-ms0"; rm -rf "$EF0" "$MS0"
  $PY "$HERE/tests/make_fakepsp.py" "$EF0" --category CAT_Emu --go >/dev/null
  mkdir -p "$MS0/PSP/GAME"
  "$HERE/dist/xmbwrap.exe" --root "$MS0" --rom "Pokemon - Emerald Version (USA, Europe).gba" --gbadhoc PSP/GAME/CAT_Emu/GBAdhoc \
     --title "Pokemon Emerald" --folder CAT_GBA/XMB_Pokemon_Emerald --no-art >/dev/null
  "$HERE/dist/xmbwrap.exe" --root "$MS0" --rom "GB/Tetris (World) (Rev 1).gb" --gbadhoc PSP/GAME/GBAdhoc \
     --title "Tetris" --folder XMB_Tetris --no-art >/dev/null
}
gotwo_cards gotwo
app gotwo gotwo "$EF0,ef0,go" "$MS0,go" && result "$OUT/gotwo.json" kirby=CAT_Emu/XMB_Kirby_The_Amazing_M
[ -e "$MS0/PSP/GAME/CAT_GBA/XMB_Pokemon_Emerald" ] && { echo "FAIL: the Memory Stick's entry was not removed"; rc=1; }
[ -e "$EF0/PSP/GAME/CAT_GBA" ] && { echo "FAIL: written to the wrong storage (CAT_GBA on the internal storage)"; rc=1; }
[ -e "$EF0/PSP/GAME/XMB_Tetris" ] && { echo "FAIL: written to the wrong storage (a copy of Tetris's entry beside GBAdhoc)"; rc=1; }
[ -e "$MS0/PSP/xmb" ] && { echo "FAIL: working folders left on the Memory Stick (PSP/xmb)"; rc=1; }
CARD="$EF0"; echo '{"folders": ["CAT_Emu/XMB_Kirby_The_Amazing_M"], "absent": ["XMB_Tetris", "CAT_GBA/XMB_Pokemon_Emerald"]}' > "$OUT/gotwo-expect.json"
cardcheck "$OUT/gotwo-expect.json"
CARD="$MS0"; cat > "$OUT/gotwo-ms0-expect.json" <<JSON
{"gbadhocCard": "$(win "$EF0")", "folders": ["XMB_Tetris"], "absent": ["CAT_GBA/XMB_Pokemon_Emerald"],
 "XMB_Tetris": {"gbadhoc": "PSP/GAME/CAT_Emu/GBAdhoc", "rom": "GB/Tetris (World) (Rev 1).gb", "title": "Tetris"}}
JSON
cardcheck "$OUT/gotwo-ms0-expect.json"

echo "== gotwo-move: that Go, unplugged while updating the Memory Stick's entry, before the move: the next scan finishes it there"
gotwo_cards gotwomove
XMB_FAULT=move app gotwomove1 updateone "$EF0,ef0,go" "$MS0,go" && result "$OUT/gotwomove1.json" code=disconnected
[ -f "$MS0/PSP/xmb/stage/XMB_Tetris.ready" ] || { echo "FAIL: no ready stage on the Memory Stick (PSP/xmb/stage)"; rc=1; }
[ "$(sed -n 's/^gbadhoc = //p' "$MS0/PSP/GAME/XMB_Tetris/launch.ini")" = PSP/GAME/GBAdhoc ] || { echo "FAIL: the old entry was touched before the move"; rc=1; }
app gotwomove2 scanonly "$EF0,ef0,go" "$MS0,go" && result "$OUT/gotwomove2.json" recovered=finished:XMB_Tetris
[ -e "$MS0/PSP/xmb" ] && { echo "FAIL: working folders left on the Memory Stick (PSP/xmb)"; rc=1; }
[ -e "$EF0/PSP/GAME/XMB_Tetris" ] && { echo "FAIL: finished on the wrong storage"; rc=1; }
CARD="$MS0"; cat > "$OUT/gotwomove-expect.json" <<JSON
{"gbadhocCard": "$(win "$EF0")", "folders": ["XMB_Tetris", "CAT_GBA/XMB_Pokemon_Emerald"],
 "XMB_Tetris": {"gbadhoc": "PSP/GAME/CAT_Emu/GBAdhoc"}}
JSON
cardcheck "$OUT/gotwomove-expect.json"

echo "== dedupe: GBAdhoc in a 20-byte category (names cut to 10): games whose names start alike each get"
echo "   their own folder (_2, _3 ...) from the Make button and Make all; Tetris's 99 names taken: refused"
C="CAT_Game Boy Advance"
fresh dedupe --category "$C" --lib "Need for Speed - Carbon - Own the City (USA, Europe) (En,Fr,De,Es,It).gba" \
  --lib "Need for Speed - Most Wanted (USA, Europe) (En,Fr,De,It).gba" --lib "Need for Speed - Underground (USA, Europe) (En,Fr,De,It).gba" \
  --lib "Need for Speed - Underground 2 (USA, Europe) (En,Fr,De,It).gba"
D="$CARD/PSP/GAME/$C"
mkdir -p "$D/XMB_Tetris"; for k in $(seq 2 9); do mkdir -p "$D/XMB_Tetr_$k"; done; for k in $(seq 10 99); do mkdir -p "$D/XMB_Tet_$k"; done
app dedupe "dedupe&cat=CAT_Game%20Boy%20Advance" && result "$OUT/dedupe.json"
n=$(ls "$D"/XMB_Tet*/launch.ini 2>/dev/null | wc -l); [ "$n" = 0 ] || { echo "FAIL: $n of Tetris's taken folders written into"; rc=1; }
cat > "$OUT/dedupe-expect.json" <<EOF
{"folders": ["$C/XMB_Need_f", "$C/XMB_Need_2", "$C/XMB_Need_3", "$C/XMB_Need_4", "$C/XMB_Pokemo", "$C/XMB_Poke_2",
             "$C/XMB_Pokemon_Emerald", "$C/XMB_Kirby", "$C/XMB_Golden", "$C/XMB_Fire_E", "XMB_Mario_Kart_Super_Circuit"],
 "absent": ["$C/XMB_Tetris"], "romMissing": ["XMB_Mario_Kart_Super_Circuit"]}
EOF
cardcheck "$OUT/dedupe-expect.json"

echo "== gotwo-both: a PSP Go with GBAdhoc on both storages; the Memory Stick's entry names the internal one's"
MS0="$OUT/gotwoboth-ms0"; EF0="$OUT/gotwoboth-ef0"; rm -rf "$MS0" "$EF0"
$PY "$HERE/tests/make_fakepsp.py" "$MS0" --category CAT_Emu >/dev/null
$PY "$HERE/tests/make_fakepsp.py" "$EF0" --go >/dev/null
"$HERE/dist/xmbwrap.exe" --root "$MS0" --rom "GB/Tetris (World) (Rev 1).gb" --gbadhoc PSP/GAME/GBAdhoc \
   --title "Tetris" --folder XMB_Tetris --no-art >/dev/null || { echo "FAIL: xmbwrap on the Memory Stick"; rc=1; }
app gotwoboth gotwoboth "$MS0,go" "$EF0,ef0,go" && result "$OUT/gotwoboth.json"

echo "== publish: art into GBAdhoc's own folders as the .565 files GBAdhoc 5.0.0 shows"
fresh publish
cp "$CARD/PSP/GAME/GBAdhoc/hero/Pokemon - Emerald Version (USA, Europe).png" "$OUT/emerald-hero.png"
app publish publish && result "$OUT/publish.json"
G="$CARD/PSP/GAME/GBAdhoc"
$PY -I "$HERE/../tools/check_565.py" hero "$G/hero/Golden Sun (USA, Europe).565" "$G/hero/Pokemon - Emerald Version (USA, Europe).565" \
  && echo "  ok   the heroes are files GBAdhoc 5.0.0 loads (480x272, stride 512)" || rc=1
$PY -I "$HERE/../tools/check_565.py" box "$G/boxart/Golden Sun (USA, Europe).565" \
  && echo "  ok   the box art is a file GBAdhoc 5.0.0 loads (inside 128x128)" || rc=1
[ ! -e "$G/hero/Pokemon - Emerald Version (USA, Europe).png" ] && echo "  ok   the replaced picture is gone" || { echo "FAIL: the old hero .png is still there"; rc=1; }
[ -z "$(find "$G/hero" "$G/boxart" -name '*.xmbtmp')" ] && echo "  ok   no temporary file left" || { echo "FAIL: a .xmbtmp was left"; rc=1; }

echo "== twopsp: two PSPs; a queue interrupted on one is never resumed onto the other"
PA="$OUT/twopsp-a"; PB="$OUT/twopsp-b"; rm -rf "$PA" "$PB" "$OUT/twopsp.back"
for c in "$PA" "$PB"; do
  $PY "$HERE/tests/make_fakepsp.py" "$c" >/dev/null
  "$HERE/dist/xmbwrap.exe" --rom-file "$c/PSP/GAME/GBAdhoc/roms/Pokemon - Emerald Version (USA, Europe).gba" \
     --title "Pokemon Emerald" --folder XMB_Pokemon_Emerald >/dev/null
done
( XMB_SLOW=1200 app twopsp "twopsp&back=$(win "$OUT/twopsp.back")" "$PA" "$PB" ) &
pid=$!
for i in $(seq 1 400); do   # two new entries written on A -> pull it
  [ "$(ls -d "$PA"/PSP/GAME/XMB_* 2>/dev/null | wc -l)" -ge 3 ] && break
  sleep 0.1
done
mv "$PA/PSP" "$PA/PSP.unplugged"
BN=$(ls -d "$PB"/PSP/GAME/XMB_* 2>/dev/null | wc -l)
for i in $(seq 1 900); do   # the test asks for A back once it has looked at B
  [ -f "$OUT/twopsp.back" ] && break
  kill -0 $pid 2>/dev/null || break
  sleep 0.1
done
[ "$(ls -d "$PB"/PSP/GAME/XMB_* 2>/dev/null | wc -l)" = "$BN" ] && echo "  ok   nothing was written to the other PSP ($BN entry there, as before)" || { echo "FAIL: entries appeared on the other PSP"; rc=1; }
mv "$PA/PSP.unplugged" "$PA/PSP"
wait $pid
[ -f "$OUT/twopsp.json" ] && result "$OUT/twopsp.json" || { echo "FAIL: twopsp: the app gave no result"; rc=1; }
[ "$(ls -d "$PB"/PSP/GAME/XMB_* 2>/dev/null | wc -l)" = "$BN" ] && echo "  ok   the other PSP still has only its own entry" || { echo "FAIL: entries on the other PSP at the end"; rc=1; }
[ "$(ls -d "$PA"/PSP/GAME/XMB_* 2>/dev/null | wc -l)" -ge 6 ] && echo "  ok   the queue's entries are all on the PSP it was started on" || { echo "FAIL: entries missing on the first PSP"; rc=1; }
A_ID=$(cat "$PA/PSP/COMMON/GBAdhocXMB/id.txt" 2>/dev/null); B_ID=$(cat "$PB/PSP/COMMON/GBAdhocXMB/id.txt" 2>/dev/null)
[ ${#A_ID} = 16 ] && [ ${#B_ID} = 16 ] && [ "$A_ID" != "$B_ID" ] && echo "  ok   each PSP carries its own id (PSP/COMMON/GBAdhocXMB/id.txt)" || { echo "FAIL: ids \"$A_ID\" \"$B_ID\""; rc=1; }

no_real_volumes_check "$OUT" || rc=1
[ $rc = 0 ] && echo "ALL PASS" || echo "FAILED"
exit $rc
