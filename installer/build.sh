#!/usr/bin/env bash
# installer/build.sh -- GBAdhoc-XMB-Setup-<version>.exe, the Windows installer (Inno Setup 6).
#   ./installer/build.sh [OUTDIR]
# Needs desktop/dist/GBAdhoc-XMB.exe and desktop/build/app.ico (./build.sh desktop makes both)
# and Inno Setup 6.3 or later's ISCC.exe: $ISCC, or the usual install folders (a per-user
# install, `innosetup-6.x.exe /CURRENTUSER`, is enough; setup is only compiled, never run).
# Runs from Git Bash on Windows.  The version is the repository's VERSION file.
#
# Stages, in installer/build/stage (the names the installer and the portable zip share):
#   GBAdhoc-XMB.exe, app.ico, README.txt (installer/README.txt, @VERSION@ filled, CRLF),
#   LICENSE.txt (LICENSES/GPL-3.0.txt: the exe links libwdi, LGPL-3.0, so as a whole it is
#   GPL-3.0-or-later), NOTICE.txt (CRLF), LICENSES/LGPL-2.1.txt, LICENSES/LGPL-3.0.txt
# then compiles installer/GBAdhoc-XMB.iss into OUTDIR (default installer/build/out).
set -eu
HERE="$(cd "$(dirname "$0")" && pwd)"
TREE="$(cd "$HERE/.." && pwd)"
VER="$(tr -d ' \r\n' < "$TREE/VERSION")"
OUT="${1:-$HERE/build/out}"
EXE="$TREE/desktop/dist/GBAdhoc-XMB.exe"
ICO="$TREE/desktop/build/app.ico"
for f in "$EXE" "$ICO"; do
  [ -f "$f" ] || { echo "missing $f: run ./build.sh desktop first"; exit 2; }
done

ISCC_EXE="${ISCC:-}"
if [ -z "$ISCC_EXE" ]; then
  for c in "${LOCALAPPDATA:-}/Programs/Inno Setup 6/ISCC.exe" \
           "${PROGRAMFILES:-}/Inno Setup 6/ISCC.exe" \
           "${PROGRAMFILES:-} (x86)/Inno Setup 6/ISCC.exe" \
           "/c/Program Files (x86)/Inno Setup 6/ISCC.exe"; do
    [ -f "$c" ] && { ISCC_EXE="$c"; break; }
  done
fi
[ -n "$ISCC_EXE" ] && [ -f "$ISCC_EXE" ] || {
  echo "Inno Setup 6 (ISCC.exe) not found: install it (a per-user install is enough) or set ISCC"; exit 2; }

ST="$HERE/build/stage"
rm -rf "$ST"
mkdir -p "$ST/LICENSES" "$OUT"
crlf() { awk '{ sub(/\r$/, ""); printf "%s\r\n", $0 }' "$1"; }
cp "$EXE" "$ST/GBAdhoc-XMB.exe"
cp "$ICO" "$ST/app.ico"
# @VERSION@ filled in; the title's underline follows the title's length; then CRLF
tr -d '\r' < "$HERE/README.txt" | sed "s/@VERSION@/$VER/g" |
  awk 'NR == 1 { t = $0 } NR == 2 { u = ""; for (i = 0; i < length(t); i++) u = u "="; $0 = u } { print }' |
  awk '{ printf "%s\r\n", $0 }' > "$ST/README.txt"
cp "$TREE/LICENSES/GPL-3.0.txt" "$ST/LICENSE.txt"
crlf "$TREE/NOTICE" > "$ST/NOTICE.txt"
cp "$TREE/LICENSES/LGPL-2.1.txt" "$TREE/LICENSES/LGPL-3.0.txt" "$ST/LICENSES/"

win() { if command -v cygpath >/dev/null 2>&1; then cygpath -w "$1"; else echo "$1"; fi; }
MSYS_NO_PATHCONV=1 MSYS2_ARG_CONV_EXCL='*' "$ISCC_EXE" /Qp "/DAppVer=$VER" "/DStage=$(win "$ST")" \
  "/O$(win "$OUT")" "$(win "$HERE/GBAdhoc-XMB.iss")"
ls -la "$OUT/GBAdhoc-XMB-Setup-$VER.exe"
