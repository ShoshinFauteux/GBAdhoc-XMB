#!/usr/bin/env bash
# tools/test_core.sh -- the shared entry writer's host test (WSL/Linux, docker
# image pspdev/pspdev), through the command-line maker (tools/xw_cli.c).
# A fake card (dummy ROM bytes, no real game), one entry per case, checked by
# check_entry.py: PBP structure, DATA.PSP == the launcher's, PARAM.SFO
# byte-identical to the SDK's own mksfoex for the same title, art sizes,
# launch.ini; GBAdhoc and entries in Categories Lite category folders, and the
# shared PSP/GAME rules (shared/tests/test_paths.c).  Needs launcher/EBOOT.PBP
# built (launcher/Makefile).
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
TREE="$(cd "$HERE/.." && pwd)"
TPL="$TREE/launcher/EBOOT.PBP"
W=$(mktemp -d)
trap 'rm -rf "$W"' EXIT
[ -f "$TPL" ] || { echo "build the launcher first (launcher/Makefile)"; exit 2; }
gcc -O2 -Wall -Wextra -I"$TREE/shared" -o "$W/xmbwrap" "$HERE/xw_cli.c" "$TREE/shared/xw_core.c" -lm || exit 2

CARD="$W/card"; GB="$CARD/PSP/GAME/GBAdhoc"
mkdir -p "$GB/roms/sub" "$GB/hero" "$GB/boxart"
head -c 4096 /dev/urandom > "$GB/roms/Test Game (USA).gba"
head -c 4096 /dev/urandom > "$GB/roms/sub/Other.gbc"
python3 - "$GB" <<'EOF'
import sys, struct, zlib
def png(path, w, h, rgb):
    raw = b"".join(b"\0" + bytes(rgb) * w for _ in range(h))
    def ch(t, d): return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
    open(path, "wb").write(b"\x89PNG\r\n\x1a\n" + ch(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) +
                           ch(b"IDAT", zlib.compress(raw)) + ch(b"IEND", b""))
def bmp(path, w, h, bgr):
    row = (bytes(bgr) * w + b"\0" * ((4 - w * 3 % 4) % 4))
    data = row * h
    open(path, "wb").write(b"BM" + struct.pack("<IHHI", 54 + len(data), 0, 0, 54) +
                           struct.pack("<IiiHHIIiiII", 40, w, h, 1, 24, 0, len(data), 2835, 2835, 0, 0) + data)
g = sys.argv[1]
png(g + "/hero/Test Game (USA).png", 480, 272, (10, 120, 200))
bmp(g + "/boxart/Test Game (USA).bmp", 112, 112, (0, 200, 50))
png(g + "/wide.png", 1000, 300, (250, 250, 0))
png(g + "/exact144.png", 144, 80, (200, 30, 90))
d = open(g + "/exact144.png", "rb").read()
open(g + "/trunc144.png", "wb").write(d[:len(d) - 20])
EOF

rc=0
run() { echo "== $1"; shift; "$W/xmbwrap" --template "$TPL" "$@" || { echo "FAIL: xmbwrap exited $?"; rc=1; }; }
check() { python3 "$HERE/check_entry.py" "$TPL" "$@" || rc=1; }

run "inferred, GBAdhoc's art" --rom-file "$GB/roms/Test Game (USA).gba"
check "$CARD/PSP/GAME/Test_Game_USA" "Test Game (USA)" "Test Game (USA).gba" "PSP/GAME/GBAdhoc" 144x80 480x272

run "subfolder ROM, no art, own title" --rom-file "$GB/roms/sub/Other.gbc" --title "Pokémon Other" --no-art
check "$CARD/PSP/GAME/Pok_mon_Other" "Pokémon Other" "sub/Other.gbc" "PSP/GAME/GBAdhoc" - -

run "explicit root, own art, own folder" --root "$CARD" --rom "Test Game (USA).gba" --title "Wide" \
    --icon "$GB/wide.png" --background "$GB/wide.png" --folder MYGAME
check "$CARD/PSP/GAME/MYGAME" "Wide" "Test Game (USA).gba" "PSP/GAME/GBAdhoc" 144x80 480x272

echo "== an icon already 144x80 is kept byte for byte; a damaged one is refused"
"$W/xmbwrap" --template "$TPL" --root "$CARD" --rom "Test Game (USA).gba" --title "AsIs" --icon "$GB/exact144.png" --folder ASIS >/dev/null || rc=1
python3 -c "
import struct,sys
d=open(sys.argv[1],'rb').read(); o=list(struct.unpack('<8I',d[8:40]))+[len(d)]
sys.exit(0 if d[o[1]:o[2]]==open(sys.argv[2],'rb').read() else 1)" "$CARD/PSP/GAME/ASIS/EBOOT.PBP" "$GB/exact144.png" \
  && echo "ok: ICON0 is the file's own bytes" || { echo "FAIL: ICON0 was re-encoded"; rc=1; }
if "$W/xmbwrap" --template "$TPL" --root "$CARD" --rom "Test Game (USA).gba" --title "Bad" --icon "$GB/trunc144.png" --folder BADICON 2>/dev/null; then
  echo "FAIL: a truncated PNG was accepted"; rc=1; else echo "ok: a truncated PNG is refused"; fi
[ -d "$CARD/PSP/GAME/BADICON" ] && { echo "FAIL: BADICON written"; rc=1; }

echo "== a ROM outside an install is refused"
if "$W/xmbwrap" --template "$TPL" --rom-file "$W/elsewhere.gba" 2>/dev/null; then echo "FAIL: accepted"; rc=1; else echo "ok"; fi

# Categories Lite (GitHub issue #1): GBAdhoc in a category folder, prefix on (CAT_), off,
# and sorted (CAT_01 / 01); the entry made in that category
for CAT in CAT_Emulators Emulators CAT_01Emus 01Emus; do
  CG="$CARD/PSP/GAME/$CAT/GBAdhoc"
  mkdir -p "$CG/roms"; cp "$GB/roms/Test Game (USA).gba" "$CG/roms/"; cp "$TPL" "$CG/EBOOT.PBP"
  run "GBAdhoc in $CAT, inferred; entry in $CAT" --rom-file "$CG/roms/Test Game (USA).gba" --no-art --folder "$CAT/XMB_Test"
  check "$CARD/PSP/GAME/$CAT/XMB_Test" "Test Game (USA)" "Test Game (USA).gba" "PSP/GAME/$CAT/GBAdhoc" - -
done
echo "== a category folder with an entry's name: never written into (it would stop being a category)"
run "an entry inside the category Test_Game_2" --root "$CARD" --rom "Test Game (USA).gba" --gbadhoc PSP/GAME/GBAdhoc \
    --folder Test_Game_2/XMB_Inner --no-art
check "$CARD/PSP/GAME/Test_Game_2/XMB_Inner" "Test Game (USA)" "Test Game (USA).gba" "PSP/GAME/GBAdhoc" - -
if "$W/xmbwrap" --template "$TPL" --root "$CARD" --rom "Test Game (USA).gba" --folder Test_Game_2 --no-art 2>/dev/null; then
  echo "FAIL: an entry was written into the category Test_Game_2"; rc=1
else echo "ok: refused"; fi
[ -e "$CARD/PSP/GAME/Test_Game_2/EBOOT.PBP" ] || [ -e "$CARD/PSP/GAME/Test_Game_2/launch.ini" ] && { echo "FAIL: Test_Game_2 written"; rc=1; }
echo "== updating an entry in place still works"
run "same folder again" --rom-file "$GB/roms/Test Game (USA).gba"
check "$CARD/PSP/GAME/Test_Game_USA" "Test Game (USA)" "Test Game (USA).gba" "PSP/GAME/GBAdhoc" 144x80 480x272
echo "== refused: a ROM two folders down, an install inside a game folder, bad --folder"
mkdir -p "$CARD/PSP/GAME/A/B/GBAdhoc/roms"; cp "$GB/roms/Test Game (USA).gba" "$CARD/PSP/GAME/A/B/GBAdhoc/roms/"
if "$W/xmbwrap" --template "$TPL" --rom-file "$CARD/PSP/GAME/A/B/GBAdhoc/roms/Test Game (USA).gba" 2>/dev/null; then
  echo "FAIL: two folders down accepted"; rc=1; else echo "ok: two folders down refused"; fi
mkdir -p "$CARD/PSP/GAME/SOMEGAME/GBAdhoc/roms"; cp "$TPL" "$CARD/PSP/GAME/SOMEGAME/EBOOT.PBP"
cp "$GB/roms/Test Game (USA).gba" "$CARD/PSP/GAME/SOMEGAME/GBAdhoc/roms/"
if "$W/xmbwrap" --template "$TPL" --rom-file "$CARD/PSP/GAME/SOMEGAME/GBAdhoc/roms/Test Game (USA).gba" 2>/dev/null; then
  echo "FAIL: an install inside a game folder accepted"; rc=1; else echo "ok: an install inside a game folder refused"; fi
# and an entry inside a game folder (SOMEGAME has an EBOOT.PBP): it would never be found
if "$W/xmbwrap" --template "$TPL" --root "$CARD" --rom "Test Game (USA).gba" --folder SOMEGAME/XMB_In --no-art 2>/dev/null; then
  echo "FAIL: an entry inside a game folder accepted"; rc=1; else echo "ok: an entry inside a game folder refused"; fi
[ -e "$CARD/PSP/GAME/SOMEGAME/XMB_In" ] && { echo "FAIL: SOMEGAME/XMB_In written"; rc=1; }
for f in "a/b/c" "../x" "CAT_x/.." "CAT_x/..." "x/" ".x" "CAT_x/y."; do
  if "$W/xmbwrap" --template "$TPL" --root "$CARD" --rom "Test Game (USA).gba" --folder "$f" --no-art 2>/dev/null; then
    echo "FAIL: --folder $f accepted"; rc=1; else echo "ok: --folder $f refused"; fi
done
[ -e "$CARD/PSP/x" ] && { echo "FAIL: ../x written"; rc=1; }
echo "== xw_core's PSP/GAME rules (shared/tests/test_paths.c)"
gcc -O2 -Wall -Wextra -I"$TREE/shared" -o "$W/test_paths" "$TREE/shared/tests/test_paths.c" "$TREE/shared/xw_core.c" -lm 2>/dev/null \
  && mkdir -p "$W/paths" && "$W/test_paths" "$W/paths" || rc=1

echo "== PARAM.SFO matches the SDK's mksfoex for the same titles"
for t in "Test Game (USA)" "Wide"; do
  docker run --rm -v "$W":/w pspdev/pspdev mksfoex -d MEMSIZE=2 "$t" "/w/ref.sfo" >/dev/null 2>&1
  python3 "$HERE/check_entry.py" --sfo-ref "$W/ref.sfo" "$CARD/PSP/GAME/$( [ "$t" = Wide ] && echo MYGAME || echo Test_Game_USA )/EBOOT.PBP" || rc=1
done
echo "== every entry on the card, category folders included (check_entry.py --card)"
cat > "$W/card-expect.json" <<'EOF'
{"folders": ["Test_Game_USA", "MYGAME", "ASIS", "CAT_Emulators/XMB_Test", "Emulators/XMB_Test",
             "CAT_01Emus/XMB_Test", "01Emus/XMB_Test", "Test_Game_2/XMB_Inner"],
 "CAT_Emulators/XMB_Test": {"gbadhoc": "PSP/GAME/CAT_Emulators/GBAdhoc"},
 "01Emus/XMB_Test": {"gbadhoc": "PSP/GAME/01Emus/GBAdhoc"}}
EOF
python3 "$HERE/check_entry.py" --card "$TPL" "$CARD" "$W/card-expect.json" || rc=1

echo "== .565 art files: the dither of GBAdhoc's raw565.py, bit for bit"
python3 -I "$HERE/test_565.py" "$W/xmbwrap" "$W/t565" || rc=1

echo "== the ROM's name at launch (shared/rom_resolve.h on model firmwares); launch.ini's rom8"
gcc -O2 -Wall -Wextra -Wno-format-truncation -I"$TREE/shared" -o "$W/test_resolve" "$TREE/shared/tests/test_resolve.c" && "$W/test_resolve" || rc=1
"$W/xmbwrap" --template "$TPL" --root "$CARD" --rom "Game Boy Advance/Pokémon Rojo.gba" --rom8 "GAMEBO~1/POKMON~1.GBA" \
   --title "Rojo" --folder ROM8 --no-art >/dev/null || rc=1
if grep -qx "rom = Game Boy Advance/Pokémon Rojo.gba" "$CARD/PSP/GAME/ROM8/launch.ini" && grep -qx "rom8 = GAMEBO~1/POKMON~1.GBA" "$CARD/PSP/GAME/ROM8/launch.ini"; then
  echo "ok: launch.ini has the long path in rom and the 8.3 path in rom8"; else echo "FAIL: launch.ini rom / rom8"; rc=1; fi
if grep -q "^rom8" "$CARD/PSP/GAME/MYGAME/launch.ini"; then echo "FAIL: rom8 written for a plain name"; rc=1; else echo "ok: no rom8 for a plain ASCII name"; fi
rm -rf "$CARD/PSP/GAME/ROM8"

echo "== xw_match (No-Intro recognition) and the PSP build of xw_core/xw_match"
gcc -O2 -Wall -Wextra -I"$TREE/shared" -o "$W/test_match" "$TREE/shared/tests/test_match.c" "$TREE/shared/xw_match.c" && "$W/test_match" || rc=1
docker run --rm -v "$TREE/shared":/x -w /x pspdev/pspdev sh -c \
  'psp-gcc -O2 -Wall -c xw_core.c -o /tmp/a.o && psp-gcc -O2 -Wall -Wextra -c xw_match.c -o /tmp/b.o' \
  >/dev/null 2>&1 && echo "ok: psp-gcc builds xw_core.c and xw_match.c" || { echo "FAIL: psp-gcc"; rc=1; }

[ $rc = 0 ] && echo "ALL PASS" || echo "FAILED"
exit $rc
