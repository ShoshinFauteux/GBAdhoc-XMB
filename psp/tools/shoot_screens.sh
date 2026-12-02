#!/usr/bin/env bash
# shoot_screens.sh -- one still of every screen of the PSP app, in PPSSPP (WSL/Linux,
# through run_ppsspp.sh: nothing on your desktop).  Build the app first (psp/Makefile).
#
#   bash tools/shoot_screens.sh <card ms dir> <out dir> [theme id]     (from psp/)
#
# <card ms dir> is a card's root: tools/make_fixture.py's <out>/ms (placeholder ROMs,
# drawn art), or any card of your own.  [theme id] is written to the app's xmbapp.ini
# (woodblock, night, mono, graphite); without it the app's default shows.
# What is shot, as <out dir>/<name>.png (+ <name>.txt, the text on it, for check_shots.py):
#   boot empty                                 the start screen; a card with no ROMs
#   library game full pick title               one game ($SEL), from the list to its pictures
#   settings folders actions make dialog       the lists and the dialogs
#   attention toast                            an unrecognised game ($ODD); a toast, offline
#   arrive library-inxmb                       an entry made for $SEL, and the list after it
# SEL / ODD / ENTRIES name games by a piece of the file name, '_' for a space; ENTRIES are
# made before the stills (they show as "In the XMB").  XMB_APP_EBOOT=another build.
# OFFLINE=1: PPSSPP's WLAN stays off for every run, so no art is fetched (the README's stills:
# only the card's own drawn art is in them).
# Only the processes run_ppsspp.sh starts are stopped.
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
CARD="$(cd "$1" && pwd)"; OUT="$2"; THEME="${3:-}"
SEL="${SEL:-Emerald}"; ODD="${ODD:-mygame}"; ENTRIES="${ENTRIES:-Mario_Kart}"
W="${SHOOT_WORK:-$HOME/xmbshots-e2e}"
mkdir -p "$OUT"; OUT="$(cd "$OUT" && pwd)"
rm -rf "$W"; mkdir -p "$W/card" "$W/empty"
cp -r "$CARD"/. "$W/card/"
mkdir -p "$W/card/PSP/GAME/GBAdhocXMB"
[ -n "$THEME" ] && printf 'theme = %s\n' "$THEME" > "$W/card/PSP/GAME/GBAdhocXMB/xmbapp.ini"
# the same card with no ROMs at all
cp -r "$W/card"/. "$W/empty/"
find "$W/empty" \( -iname '*.gba' -o -iname '*.gbc' -o -iname '*.gb' \) -delete
export XMB_SANDBOX="$W/sb"
NET=online; OFF=""; [ -n "${OFFLINE:-}" ] && { NET=""; OFF=offline; }
run() { bash "$HERE/run_ppsspp.sh" "$1" "$W/out-$2" "$3" "${4:-}" "${5:-$OFF}" > "$W/$2.log" 2>&1; cp "$W/out-$2"/*.png "$W/out-$2"/*.txt "$OUT/" 2>/dev/null; }

made=""
for e in $ENTRIES; do made="$made demo:make:$e idle w1600 o w500 o w500"; done
run "$W/card" a "w750 shot:boot home $NET idle w600 demo:make:$SEL idle w2200 shot:arrive o w500 o w500$made quit"
run "$W/card" b "home $NET idle demo:select:$SEL idle w900 shot:library-inxmb demo:game:$SEL idle w900 shot:game t w800 shot:full o w500 demo:pick:$SEL idle w1800 shot:pick o w400 o w400 o w400 demo:title:$SEL w800 shot:title o w400 o w400 demo:settings down down down down down down w600 shot:settings o w400 demo:folders w700 shot:folders o w400 o w400 demo:filter:3 demo:select:$ODD idle w900 shot:attention demo:filter:0 w400 demo:actions w800 shot:actions o w400 demo:remove:$SEL w800 shot:dialog o w400 o w400 quit" keep
# the list as a new card shows it (nothing in the XMB yet), and the batch confirmation
rm -rf "$XMB_SANDBOX"
run "$W/card" c "home $NET idle demo:select:$SEL idle w900 shot:library demo:confirm idle w900 shot:make o w400 quit"
run "$W/card" d "home idle demo:game:$ODD idle w700 down down down down x w500 shot:toast quit" "" offline
run "$W/empty" e "home $NET w900 shot:empty quit"
rm -f "$OUT"/emu.txt
ls "$OUT"/*.png 2>/dev/null | wc -l | sed 's/$/ stills in '"$(printf '%s' "$OUT" | sed 's/[&/]/\\&/g')"'/'
