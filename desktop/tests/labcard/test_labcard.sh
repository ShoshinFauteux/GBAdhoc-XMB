#!/usr/bin/env bash
# desktop/tests/labcard/test_labcard.sh [OUT_DIR] -- the owner's 2026-12-06 reports, on fake
# volumes in OUT_DIR only (never a real drive: --fake-psp makes the app ignore every letter):
#   a Lab console's card (GBALAB/) is never read beyond detection nor written, not even id.txt;
#   a ROM in two folders is listed once; an art queue skips a lookup that never answers and
#   never moves to another PSP when its own goes away.  Off-screen (XMB_TEST_OFFSCREEN=1).
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"; DESK="$(cd "$HERE/../.." && pwd)"
. "$HERE/../no_real_volumes.sh"   # real volumes OFF for every app instance
OUT="${1:-$(mktemp -d)}"; mkdir -p "$OUT"
EXE="${EXE:-$DESK/dist/GBAdhoc-XMB.exe}"; UIDIR="${UIDIR:-$DESK/ui}"; SCRIPT="${SCRIPT:-$HERE/labcard.js}"   # (overrides: an older build)
w() { if command -v cygpath >/dev/null 2>&1; then cygpath -m "$1"; else echo "$1"; fi; }
PY=python; command -v python >/dev/null 2>&1 || PY=python3
rc=0
rm -rf "$OUT/LAB" "$OUT/A" "$OUT/B" "$OUT/appdata" "$OUT/r.json" "$OUT/swap.note"
for v in LAB A B; do $PY -I "$(w "$DESK/tests/make_fakepsp.py")" "$(w "$OUT/$v")" >/dev/null; done
mkdir -p "$OUT/LAB/GBALAB"; echo "lab job folder" > "$OUT/LAB/GBALAB/job.txt"
G="$OUT/A/PSP/GAME/GBAdhoc/roms"; cp "$G/GB/"*.gb "$G/"; cp "$G/GBC/"*.gbc "$G/"     # the copies
mv "$OUT/B/PSP" "$OUT/B/PSP.off"                                                   # B unplugged
snap() { (cd "$1" && find . -printf '%p %s %T@\n' | sort); }
snap "$OUT/LAB" > "$OUT/lab-before.txt"
( for i in $(seq 1 900); do [ -f "$OUT/swap.note" ] && break; sleep 0.1; done
  [ -f "$OUT/swap.note" ] && { mv "$OUT/A/PSP" "$OUT/A/PSP.off"; mv "$OUT/B/PSP.off" "$OUT/B/PSP"; echo "  (swapped: A unplugged, B plugged in)"; } ) &
SW=$!
XMB_TEST_OFFSCREEN=1 XMB_NET=offline XMB_APPDATA="$(w "$OUT/appdata")" timeout 150 "$EXE" \
  --fake-psp "$(w "$OUT/LAB")" --fake-psp "$(w "$OUT/A")" --fake-psp "$(w "$OUT/B")" --ui-dir "$(w "$UIDIR")" \
  --script "$(w "$SCRIPT")" --open "?test=labcard&itemms=3000&note=$(w "$OUT/swap.note")&png=$(w "$OUT/A/PICTURE/sunset.png")" \
  --result "$(w "$OUT/r.json")"
kill $SW 2>/dev/null; wait $SW 2>/dev/null
[ -f "$OUT/r.json" ] && { $PY -I "$(w "$DESK/tests/result.py")" "$(w "$OUT/r.json")" || rc=1; } || { echo "FAIL: no result"; rc=1; }
snap "$OUT/LAB" > "$OUT/lab-after.txt"
if cmp -s "$OUT/lab-before.txt" "$OUT/lab-after.txt"; then echo "  ok   the Lab card: not one file written, changed or added (no id.txt)"; else echo "  FAIL the Lab card changed:"; diff "$OUT/lab-before.txt" "$OUT/lab-after.txt" | head; rc=1; fi
nb=$(find "$OUT/B" -name '*.565' -newer "$OUT/lab-before.txt" | wc -l)
[ "$nb" = 0 ] && echo "  ok   B (plugged in mid-queue): no art written to it" || { echo "  FAIL B got $nb art file(s)"; rc=1; }
na=$(find "$OUT/A" -name '*.565' -newer "$OUT/lab-before.txt" | wc -l)
[ "$na" -ge 1 ] && echo "  ok   A (the queue's own PSP): its art written ($na file(s))" || { echo "  FAIL nothing written to A"; rc=1; }
[ -f "$OUT/B/PSP/COMMON/GBAdhocXMB/id.txt" ] && { echo "  FAIL B got an id.txt without being chosen"; rc=1; } || echo "  ok   B: no id.txt (never chosen)"
[ -f "$OUT/A/PSP.off/COMMON/GBAdhocXMB/id.txt" ] || [ -f "$OUT/A/PSP/COMMON/GBAdhocXMB/id.txt" ] && echo "  ok   A: its id.txt (the PSP being worked on)" || { echo "  FAIL A has no id.txt"; rc=1; }
grep -q "Lab console's card (GBALAB/): ignored" "$OUT/appdata/log.txt" && echo "  ok   the log names the Lab card as ignored" || { echo "  FAIL no Lab line in the log"; rc=1; }
no_real_volumes_check "$OUT" || rc=1
[ $rc = 0 ] && echo "ALL PASS" || echo "FAILED"
exit $rc
