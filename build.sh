#!/usr/bin/env bash
# build.sh -- everything, in docker: the launcher, the PSP app and the Windows app.
#   launcher/EBOOT.PBP            the per-game launcher (the template every entry carries)
#   psp/EBOOT.PBP                 GBAdhoc XMB for the PSP
#   desktop/dist/GBAdhoc-XMB.exe  GBAdhoc XMB for Windows (+ xmbwrap.exe, the command line)
# Runs from Git Bash on Windows or from WSL/Linux.  Needs docker; pulls pspdev/pspdev.
#   ./build.sh            all three
#   ./build.sh psp        launcher + PSP app
#   ./build.sh desktop    launcher + Windows app
#   ./build.sh netdiag    psp/netdiag/EBOOT.PBP: "GBAdhoc XMB Net Test", the art-speed
#                         diagnostic (psp/netdiag/netdiag.h); netdiag-test: its
#                         XMB_NETTEST build for psp/netdiag/tools/ndserver.py
set -eu
HERE="$(cd "$(dirname "$0")" && pwd)"
export MSYS_NO_PATHCONV=1
if command -v cygpath >/dev/null 2>&1; then MNT="$(cygpath -m "$HERE")"; else MNT="$HERE"; fi
what="${1:-all}"

if [ "$what" = netdiag ] || [ "$what" = netdiag-test ]; then
  T=0; [ "$what" = netdiag-test ] && T=1
  echo "== GBAdhoc XMB Net Test (XMB_NETTEST=$T)"
  # always clean: the two builds share object names and differ only in flags
  docker run --rm -v "$MNT":/build -w /build/psp pspdev/pspdev \
    sh -c "make XMB_NETDIAG=1 clean >/dev/null && make XMB_NETDIAG=1 XMB_NETTEST=$T"
  ls -la "$HERE/psp/netdiag/EBOOT.PBP"
  exit 0
fi

echo "== launcher"
docker run --rm -v "$MNT":/build -w /build/launcher pspdev/pspdev make
# The PSP app embeds the launcher as a committed header; say so if it is stale.
PY=python3; for c in python3 python py; do "$c" -c "" </dev/null >/dev/null 2>&1 && { PY=$c; break; }; done
# $MNT: with MSYS_NO_PATHCONV=1 a Windows python cannot open Git Bash's /c/... paths
# A stale header made the PSP app write one launcher and the Windows app (which embeds
# launcher/EBOOT.PBP as it builds) another: it is regenerated here, never only reported.
if ! $PY "$MNT/tools/check_launcher_header.py" "$MNT/launcher/EBOOT.PBP" "$MNT/psp/gen/launcher_pbp.h"; then
  $PY "$MNT/psp/tools/embed_launcher.py" || { echo "FAIL: psp/gen/launcher_pbp.h could not be regenerated"; exit 1; }
  $PY "$MNT/tools/check_launcher_header.py" "$MNT/launcher/EBOOT.PBP" "$MNT/psp/gen/launcher_pbp.h"     || { echo "FAIL: psp/gen/launcher_pbp.h still differs from launcher/EBOOT.PBP"; exit 1; }
  echo "note: psp/gen/launcher_pbp.h was regenerated from launcher/EBOOT.PBP (launcher/main.c or the"
  echo "      toolchain changed): both apps now embed the same launcher. Commit the header."
fi

if [ "$what" = all ] || [ "$what" = psp ]; then
  echo "== PSP app"
  docker run --rm -v "$MNT":/build -w /build/psp pspdev/pspdev make
  ls -la "$HERE/psp/EBOOT.PBP"
fi
if [ "$what" = all ] || [ "$what" = desktop ]; then
  echo "== Windows app"
  bash "$HERE/desktop/build.sh"
fi
