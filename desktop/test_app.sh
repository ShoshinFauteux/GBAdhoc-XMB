#!/usr/bin/env bash
# test_app.sh [OUT_DIR] -- GBAdhoc XMB (desktop/dist/GBAdhoc-XMB.exe) end to end, on Windows
# (Git Bash).  Every case runs the real app -- host, WebView2, UI -- on a fake PSP
# made by make_fakepsp.py (placeholder ROMs, no games), offline (XMB_NET=offline) so
# nothing depends on GitHub, with its own app-data folder.  The app is never pointed
# at a real drive: --fake-psp makes it ignore every drive letter.
#   main       scan + recognition, make all (one write "unplugged" -> the queue
#              stops there and resumes there), fix a moved ROM's entry, remove one;
#              every entry then checked by check_entry.py --card
#   eboot      unplugged after EBOOT.PBP: nothing reaches PSP/GAME; next scan clears it
#   move       unplugged after the write, before the move: next scan finishes it
#   full       0 MB free: refused, banner, buttons off
#   exists     another program owns the folder name: never replaced
#   nopsp      no PSP: the waiting screen
#   go         a PSP Go's internal storage (ef0:)
#   cat-*      Categories Lite (GitHub issue #1): GBAdhoc, the app and entries in category
#              folders, CAT_ / no prefix / sorted; make, update and remove there
#   catmove, cateboot  the unplug cases, writing into a category
#   gbmoved    entries made, then GBAdhoc moved into a category
#   collide    a category folder with an entry's name: read, never written into
#   gotwo      a PSP Go: GBAdhoc on ef0: in a category, an entry on ms0: in another
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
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
  XMB_NET=offline XMB_APPDATA="$(win "$OUT/appdata-$c")" timeout 120 "$EXE" "${fakes[@]}" \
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

echo "== full: no space"
fresh full
XMB_FAKE_FREE_MB=0 app full full && result "$OUT/full.json"

echo "== exists: another program's folder"
fresh exists
mkdir -p "$CARD/PSP/GAME/XMB_Golden_Sun" && cp "$CARD/PSP/GAME/SOMEAPP/EBOOT.PBP" "$CARD/PSP/GAME/XMB_Golden_Sun/"
app exists exists && result "$OUT/exists.json"
cmp -s "$CARD/PSP/GAME/SOMEAPP/EBOOT.PBP" "$CARD/PSP/GAME/XMB_Golden_Sun/EBOOT.PBP" || { echo "FAIL: the other program was touched"; rc=1; }

echo "== nopsp: nothing connected"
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
echo '{"folders": ["XMB_Pokemon_Emerald"], "absent": ["XMB_Golden_Sun", "XMB_Golden_Sun/XMB_Tetris"], "romMissing": ["XMB_Mario_Kart_Super_Circuit"]}' > "$OUT/collide-expect.json"
cardcheck "$OUT/collide-expect.json"

echo "== gotwo: a PSP Go, GBAdhoc in a category on the internal storage, an entry in one on the Memory Stick"
EF0="$OUT/gotwo-ef0"; MS0="$OUT/gotwo-ms0"; rm -rf "$EF0" "$MS0"
$PY "$HERE/tests/make_fakepsp.py" "$EF0" --category CAT_Emu --go >/dev/null
mkdir -p "$MS0/PSP/GAME"
"$HERE/dist/xmbwrap.exe" --root "$MS0" --rom "Pokemon - Emerald Version (USA, Europe).gba" --gbadhoc PSP/GAME/CAT_Emu/GBAdhoc \
   --title "Pokemon Emerald" --folder CAT_GBA/XMB_Pokemon_Emerald --no-art >/dev/null
app gotwo gotwo "$EF0,ef0,go" "$MS0,go" && result "$OUT/gotwo.json" kirby=CAT_Emu/XMB_Kirby_The_Amazing_M
[ -e "$MS0/PSP/GAME/CAT_GBA/XMB_Pokemon_Emerald" ] && { echo "FAIL: the Memory Stick's entry was not removed"; rc=1; }
[ -e "$EF0/PSP/GAME/CAT_GBA" ] && { echo "FAIL: written to the wrong storage"; rc=1; }
CARD="$EF0"; echo '{"folders": ["CAT_Emu/XMB_Kirby_The_Amazing_M"]}' > "$OUT/gotwo-expect.json"
cardcheck "$OUT/gotwo-expect.json"

[ $rc = 0 ] && echo "ALL PASS" || echo "FAILED"
exit $rc
