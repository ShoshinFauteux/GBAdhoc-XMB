#!/usr/bin/env bash
# installer/tests/test_installer.sh [OUT_DIR] -- the Windows installer, tested under Wine in a
# throwaway docker container (Dockerfile.wine), never on this PC's Windows (no Windows Sandbox
# or VM needed).  Git Bash on Windows; needs docker, Inno Setup's ISCC (as installer/build.sh),
# desktop/dist/GBAdhoc-XMB.exe and installer/build/stage (run installer/build.sh first).
#
# wine_run.sh, in the container: a fresh install of an installer labelled 0.9.0 (the same files)
# with the driver task; the uninstall entry's name, version and publisher; an upgrade to this
# version while a stand-in app (fakeapp.c: the app's mutex, window class and WM_APP + 6) runs,
# which must be closed; a stand-in that refuses to quit, which must stop setup; the driver step
# for real (it fails under Wine, which has no real driver store: setup must say so and finish);
# a silent uninstall (files, shortcuts and the uninstall entry gone; the app's folder kept).
# Not covered here: a real driver install or removal, a real PSP, the questions answered by a
# person (a silent run takes the defaults), SmartScreen.
set -eu
HERE="$(cd "$(dirname "$0")" && pwd)"
INST="$(cd "$HERE/.." && pwd)"
TREE="$(cd "$INST/.." && pwd)"
VER="$(tr -d ' \r\n' < "$TREE/VERSION")"
OUT="${1:-$(mktemp -d)}"
mkdir -p "$OUT"
export MSYS_NO_PATHCONV=1
win() { if command -v cygpath >/dev/null 2>&1; then cygpath -m "$1"; else echo "$1"; fi; }
winb() { if command -v cygpath >/dev/null 2>&1; then cygpath -w "$1"; else echo "$1"; fi; }
ST="$INST/build/stage"
[ -f "$ST/GBAdhoc-XMB.exe" ] || { echo "run installer/build.sh first"; exit 2; }
ISCC_EXE="${ISCC:-}"
for c in "${LOCALAPPDATA:-}/Programs/Inno Setup 6/ISCC.exe" "${PROGRAMFILES:-}/Inno Setup 6/ISCC.exe" \
         "/c/Program Files (x86)/Inno Setup 6/ISCC.exe"; do
  [ -z "$ISCC_EXE" ] && [ -f "$c" ] && ISCC_EXE="$c"
done
[ -n "$ISCC_EXE" ] || { echo "Inno Setup 6 (ISCC.exe) not found"; exit 2; }

W="$OUT/w"; mkdir -p "$W"
for v in 0.9.0 "$VER"; do
  "$ISCC_EXE" /Qp "/DAppVer=$v" "/DStage=$(winb "$ST")" "/O$(winb "$W")" "$(winb "$INST/GBAdhoc-XMB.iss")" >/dev/null
done
mv -f "$W/GBAdhoc-XMB-Setup-0.9.0.exe" "$W/old.exe"
mv -f "$W/GBAdhoc-XMB-Setup-$VER.exe" "$W/new.exe"
cp "$HERE/fakeapp.c" "$HERE/wine_run.sh" "$W/"
docker run --rm --network none -v "$(win "$W")":/w -w /w gbadhoc-xmb-mingw2 \
  x86_64-w64-mingw32-gcc -O2 -mwindows -o fakeapp.exe fakeapp.c
docker image inspect gbadhoc-xmb-winetest >/dev/null 2>&1 || \
  docker build -q -t gbadhoc-xmb-winetest -f "$(win "$HERE/Dockerfile.wine")" "$(win "$HERE")" >/dev/null
rc=0
docker run --rm --init --network none -e OLDVER=0.9.0 -e NEWVER="$VER" -v "$(win "$W")":/w \
  gbadhoc-xmb-winetest xvfb-run -a bash /w/wine_run.sh > "$OUT/wine.log" 2>&1 || rc=$?
grep -E '^(PASS|FAIL|==)|^   ' "$OUT/wine.log"
echo "(full log: $OUT/wine.log; setup and uninstall logs: $W/logs)"
exit $rc
