#!/usr/bin/env bash
# test_art.sh [work dir] -- the PSP app's art downloads and what it puts in GBAdhoc's
# folders, in PPSSPP against tools/artserver.py (WSL/Linux, docker image pspdev/pspdev, a
# PPSSPP SDL build, xvfb-run, Pillow).  Loopback only; the pictures are gradients.
#
# The app is built with XMB_NETTEST=1 in a copy (art URLs go to the local server), so
# psp/EBOOT.PBP is untouched.  Cases (the scenario names are artserver.py's):
#   pack       the ready-made .565 pack: nothing but .565 is downloaded, and the files
#              land in GBAdhoc's hero/ and boxart/ as <ROM stem>.565, byte for byte
#   packpng    the pack as published today (480x272 hero PNGs): no master, no resize
#   ok         no pack: the picture and the master as before; the PSP makes the .565
#              itself (a hero 480x272, box art inside 128x128)
#   okmono     the same with the Mono theme chosen: the master still fits in the heap
#   own        GBAdhoc already has art for the game (the owner's): never replaced
#   keepoff    the setting off: nothing is written to GBAdhoc's folders
#   login      a network that answers every HTTP request with its sign-in page: the page
#              is never kept as art; the HTTPS mirror gives the picture
#   stale      a sign-in page an earlier build kept in the cache: removed, fetched again
#   packtall / packbad   a pack file GBAdhoc would refuse, or a web page: not used
#   drop dropnr e503 r429 stall box1down   the download faults: art still arrives
#   dead       every host down: a named failure, nothing written
#   batchdead  "Get art for all games" with every host down: stopped after two games
#   batch      "Get art for all games" with the pack: every recognised game published,
#              those GBAdhoc had art for are not downloaded again
#   picture    the owner's own picture from PICTURE (and a folder in it) as hero and as
#              box art: made into GBAdhoc's .565; an existing picture kept unless replaced
# PPSSPP=path (default $HOME/ppsspp/build/PPSSPPSDL).  Only processes started here are stopped.
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
APP="$(cd "$HERE/.." && pwd)"
TREE="$(cd "$APP/.." && pwd)"
W="${1:-$HOME/xmbart-e2e}"
PORT="${ART_PORT:-8799}"
rm -rf "$W"; mkdir -p "$W/build"
cp -r "$APP" "$W/build/psp" && cp -r "$TREE/shared" "$W/build/shared"
docker run --rm -v "$W/build":/build -w /build/psp pspdev/pspdev sh -c 'make clean >/dev/null 2>&1; make XMB_NETTEST=1 >/dev/null 2>&1' \
  && [ -f "$W/build/psp/EBOOT.PBP" ] || { echo "FAIL: building the app with XMB_NETTEST=1"; exit 2; }
python3 "$HERE/make_fixture.py" "$W/fix" >/dev/null || { echo "FAIL: make_fixture.py"; exit 2; }
rc=0
OUT=; CARD=; GB=; LOG=; SRV=
GS="Golden Sun (USA, Europe)"

fail() { echo "FAIL: $*"; rc=1; }
ok() { echo "  ok   $*"; }
has() { if grep -qF -- "$2" "$LOG" 2>/dev/null; then ok "$1"; else fail "$1 (no \"$2\" in the app log)"; fi; }
hasnt() { if grep -qF -- "$2" "$LOG" 2>/dev/null; then fail "$1 (\"$2\" in the app log)"; else ok "$1"; fi; }
srv() { if grep -qE -- "$2" "$SRV" 2>/dev/null; then ok "$1"; else fail "$1 (no /$2/ in the server log)"; fi; }
srvnot() { if grep -qE -- "$2" "$SRV" 2>/dev/null; then fail "$1 (/$2/ in the server log)"; else ok "$1"; fi; }
file565() {   # file565 WHAT hero|box PATH
  if [ -f "$3" ] && python3 -I "$TREE/tools/check_565.py" "$2" "$3"; then ok "$1"; else fail "$1 ($3)"; fi
}
nofile() { if [ -e "$2" ]; then fail "$1 ($2 is there)"; else ok "$1"; fi; }
dims() { python3 -I -c "import struct,sys; print('%dx%d/%d' % struct.unpack('<HHH', open(sys.argv[1],'rb').read()[4:10]))" "$1" 2>/dev/null; }
is() { if [ "$2" = "$3" ]; then ok "$1"; else fail "$1: \"$2\", want \"$3\""; fi; }
notmp() { if find "$GB/hero" "$GB/boxart" -name '*.xmbtmp' 2>/dev/null | grep -q .; then fail "$1: a .xmbtmp was left"; else ok "no temporary file left"; fi; }

run() {       # run NAME SCENARIO SCRIPT [extra ini lines] ; PRE=function runs on the sandbox card first
  local name=$1 scen=$2 script=$3 extra=${4:-} spid
  OUT="$W/out-$name"; SRV="$OUT/server.log"; mkdir -p "$OUT"; rm -f "$OUT"/*
  export XMB_SANDBOX="$W/sb-$name" XMB_APP_EBOOT="$W/build/psp/EBOOT.PBP" TIMEOUT_S="${TIMEOUT_S:-240}"
  CARD="$XMB_SANDBOX/ppsspp"; GB="$CARD/PSP/GAME/GBAdhoc"
  rm -rf "$XMB_SANDBOX"; mkdir -p "$CARD/PSP/SYSTEM"; cp -r "$W/fix/ms/." "$CARD/"
  [ -n "${PRE:-}" ] && $PRE
  python3 "$HERE/artserver.py" "$PORT" "$scen" "$SRV" &
  spid=$!
  sleep 1
  bash "$HERE/run_ppsspp.sh" "$CARD" "$OUT" "$script
art_base = http://127.0.0.1:$PORT${extra:+
$extra}" keep > "$OUT/run.txt" 2>&1
  kill $spid 2>/dev/null; wait $spid 2>/dev/null
  LOG="$OUT/xmbapp.log"
  [ -f "$LOG" ] || fail "$name: no app log"
}
FETCH="home online idle demo:fetch:Golden_Sun w2000 idle w1500 shot:fetch quit"

echo "== pack: the ready-made .565 files"
PRE= run pack pack "$FETCH"
srv "box art asked from the pack" 'GET pbox .*psp/boxart/Nintendo%20-%20Game%20Boy%20Advance/Golden%20Sun'
srv "hero asked from the pack" 'GET phero .*psp/hero/Golden%20Sun'
srvnot "no picture or master downloaded" 'GET (box1|box2|hero) '
file565 "boxart/$GS.565 is one GBAdhoc 5.0.0 loads" box "$GB/boxart/$GS.565"
file565 "hero/$GS.565 is one GBAdhoc 5.0.0 loads" hero "$GB/hero/$GS.565"
is "the hero is the pack's file, byte for byte" "$(cmp -s "$GB/hero/$GS.565" "$XMB_SANDBOX/ppsspp/PSP/GAME/GBAdhocXMB/cache/"h*.565 && echo same)" same
has "the steps say where it went" "Put in GBAdhoc's boxart and hero folders"
has "the art is on the card (the entry's icon)" "step* 1 Hero art found"
notmp pack

echo "== packpng: the pack as published today (480x272 hero PNGs): no master, nothing resized"
PRE= run packpng packpng "$FETCH"
srv "the .565 was asked first" 'GET phero '
srv "then the 480x272 PNG" 'GET ppng .*psp/Golden%20Sun'
srvnot "the 1.3 MB master was not downloaded" 'GET hero '
hasnt "nothing was resized on the PSP" "hero resize+png"
file565 "hero/$GS.565, made from the PNG" hero "$GB/hero/$GS.565"

echo "== ok: no pack; the PSP makes the .565 from the picture and the master"
PRE= run ok ok "$FETCH"
srv "the pack was asked first" 'GET phero '
srv "then the master" 'GET hero .*masters/Golden%20Sun'
file565 "boxart/$GS.565" box "$GB/boxart/$GS.565"
file565 "hero/$GS.565" hero "$GB/hero/$GS.565"
is "box art fitted inside 128x128 (the 256x256 picture)" "$(dims "$GB/boxart/$GS.565")" "128x128/128"
is "the hero is 480x272 at stride 512" "$(dims "$GB/hero/$GS.565")" "480x272/512"
notmp ok

echo "== okmono: the same in Mono, the theme with the least heap to spare (its ground is a 522 KB picture)"
mono_pre() { mkdir -p "$CARD/PSP/GAME/GBAdhocXMB"; printf 'theme = mono\n' > "$CARD/PSP/GAME/GBAdhocXMB/xmbapp.ini"; }
PRE=mono_pre run okmono ok "$FETCH"
srv "the master was asked" 'GET hero .*masters/Golden%20Sun'
has "the 1376x768 master was decoded and resized" "step* 1 Hero art found"
file565 "hero/$GS.565" hero "$GB/hero/$GS.565"

echo "== own: GBAdhoc's own art for the game is never replaced"
own_pre() { cp "$GB/hero/Pokemon - Emerald Version (USA, Europe).png" "$W/emerald-hero.png"; }
PRE=own_pre run own pack "home online idle demo:fetch:Pokemon_-_Emerald w2000 idle w1500 quit"
is "hero/…Emerald….png is the owner's, unchanged" "$(cmp -s "$GB/hero/Pokemon - Emerald Version (USA, Europe).png" "$W/emerald-hero.png" && echo same)" same
nofile "no .565 put beside the owner's hero" "$GB/hero/Pokemon - Emerald Version (USA, Europe).565"
nofile "no .565 put beside the owner's box art" "$GB/boxart/Pokemon - Emerald Version (USA, Europe).565"

echo "== keepoff: \"Put art in GBAdhoc's folders\" off"
keep_pre() { mkdir -p "$CARD/PSP/GAME/GBAdhocXMB"; printf 'keep_art = 0\n' > "$CARD/PSP/GAME/GBAdhocXMB/xmbapp.ini"; }
PRE=keep_pre run keepoff pack "$FETCH"
has "the art was fetched" "step* 1 Hero art found"
nofile "nothing in boxart/" "$GB/boxart/$GS.565"
nofile "nothing in hero/" "$GB/hero/$GS.565"

echo "== login: a sign-in page instead of the picture"
PRE= run login login "$FETCH"
has "the page was not kept" "that are not a picture; not kept"
srv "the HTTPS mirror was used" 'GET box2 '
file565 "boxart/$GS.565 is a picture" box "$GB/boxart/$GS.565"
is "no web page in the cache" "$(grep -l 'Sign in' "$CARD"/PSP/GAME/GBAdhocXMB/cache/* 2>/dev/null | wc -l)" 0

echo "== stale: a sign-in page an earlier build kept as box art"
stale_pre() {
  local c="$CARD/PSP/GAME/GBAdhocXMB/cache"; mkdir -p "$c"
  # the cache name of "Golden Sun (USA, Europe)": b + FNV-1a of the name
  local n; n=$(python3 -I -c "
import sys
h = 2166136261
for c in sys.argv[1].encode(): h = ((h ^ c) * 16777619) & 0xffffffff
print('b%08x.png' % h)" "$GS")
  printf '<html>Sign in to use this network.</html>' > "$c/$n"; echo "$n" > "$W/stale-name"
}
PRE=stale_pre run stale ok "$FETCH"
has "the page was removed from the cache" "is not a picture, removed"
file565 "boxart/$GS.565 is a picture" box "$GB/boxart/$GS.565"
is "the cache file is a PNG now" "$(head -c 4 "$CARD/PSP/GAME/GBAdhocXMB/cache/$(cat "$W/stale-name")" | tail -c 3)" PNG

echo "== packtall, packbad: a pack file that is not GBAdhoc's"
PRE= run packtall packtall "$FETCH"
has "a box .565 over 128 rows is not used" "that are not a picture; not kept"
is "box art from the picture instead, inside 128x128" "$(dims "$GB/boxart/$GS.565")" "128x128/128"
PRE= run packbad packbad "$FETCH"
has "a web page from the pack is not used" "that are not a picture; not kept"
is "no web page in GBAdhoc's folders" "$(grep -l 'Sign in' "$GB"/hero/* "$GB"/boxart/* 2>/dev/null | wc -l)" 0

for s in drop dropnr e503 r429 stall box1down; do
  echo "== $s"
  PRE= run "$s" "$s" "$FETCH"
  has "the hero arrived" "step* 1 Hero art found"
  file565 "hero/$GS.565" hero "$GB/hero/$GS.565"
  file565 "boxart/$GS.565" box "$GB/boxart/$GS.565"
done
LOG="$W/out-drop/xmbapp.log";   has "drop: resumed (206)" "status 206 (resume asked)"
LOG="$W/out-dropnr/xmbapp.log"; has "dropnr: the whole file again" "resume refused"
LOG="$W/out-box1down/xmbapp.log"; has "box1down: the HTTPS mirror" "the HTTPS mirror for the rest of this lookup"

echo "== dead: every host down"
PRE= run dead dead "$FETCH"
has "box art: a named failure" "Box art failed: HTTP 503"
has "hero: a named failure" "Hero art failed: HTTP 503 after 4 tries"
nofile "nothing in boxart/" "$GB/boxart/$GS.565"
nofile "nothing in hero/" "$GB/hero/$GS.565"

echo "== batchdead: Get art for all games, every host down"
PRE= run batchdead dead "home online idle demo:artall w3000 idle w2000 shot:batch quit"
has "stopped after two games" "batch stopped: 2 lookups in a row failed on the network"
is "only two games were tried" "$(grep -o 'fetch [^:]*: [A-Za-z ]* failed' "$LOG" | sed 's/: .*//' | sort -u | wc -l)" 2

echo "== batch: Get art for all games, the pack"
PRE= run batch pack "home online idle demo:artall w3000 idle w2000 shot:batch quit"
n565=$(find "$GB/hero" -name '*.565' | wc -l)
[ "$n565" -ge 5 ] && ok "$n565 heroes in GBAdhoc's hero folder" || fail "only $n565 heroes published"
python3 -I "$TREE/tools/check_565.py" hero "$GB"/hero/*.565 && ok "every hero is one GBAdhoc 5.0.0 loads" || rc=1
python3 -I "$TREE/tools/check_565.py" box "$GB"/boxart/*.565 && ok "every box art is one GBAdhoc 5.0.0 loads" || rc=1
srvnot "games GBAdhoc had art for were not downloaded again" 'psp/hero/Pokemon%20-%20Emerald'
nofile "the owner's hero kept as it was" "$GB/hero/Pokemon - Emerald Version (USA, Europe).565"
notmp batch

echo "== picture: the owner's own picture"
PRE= run pichero ok "home idle demo:picpick:Golden_Sun w1500 shot:pick x w3000 shot:picked quit" ""
has "PICTURE and the folder in it were listed" "pictures: 3 in PICTURE"
file565 "hero/$GS.565 from the picture" hero "$GB/hero/$GS.565"
has "it says so" "publish hero/$GS.565 rc 1"
PRE= run picbox ok "home idle demo:picbox:Golden_Sun w1500 right right x w3000 shot:picked quit"
file565 "boxart/$GS.565 from PICTURE/Saved/web_page.jpg (640x480)" box "$GB/boxart/$GS.565"
is "fitted inside 128x128" "$(dims "$GB/boxart/$GS.565")" "128x96/128"
if grep -qi -- "(from web_page.jpg)" "$LOG"; then ok "from the folder in PICTURE"; else fail "not from PICTURE/Saved/web_page.jpg"; fi
echo "-- GBAdhoc has a hero for the game: kept, then replaced on request"
PRE=own_pre run pickeep ok "home idle demo:picpick:Pokemon_-_Emerald w1500 x w1500 shot:ask x w2000 quit"
is "Keep: the owner's hero is unchanged" "$(cmp -s "$GB/hero/Pokemon - Emerald Version (USA, Europe).png" "$W/emerald-hero.png" && echo same)" same
nofile "Keep: no .565 written" "$GB/hero/Pokemon - Emerald Version (USA, Europe).565"
PRE=own_pre run picreplace ok "home idle demo:picpick:Pokemon_-_Emerald w1500 x w1500 right x w3000 quit"
file565 "Replace: hero/…Emerald….565 is the picture" hero "$GB/hero/Pokemon - Emerald Version (USA, Europe).565"
nofile "Replace: the old .png is gone" "$GB/hero/Pokemon - Emerald Version (USA, Europe).png"

echo
[ $rc = 0 ] && echo "ALL PASS" || echo "FAILED"
exit $rc
