#!/bin/bash
# installer/tests/wine_run.sh -- runs INSIDE the throwaway Wine container (test_installer.sh starts
# it under xvfb-run); never on a real Windows.  /w holds old.exe (an earlier-labelled installer,
# $OLDVER), new.exe ($NEWVER) and fakeapp.exe.
# Fresh install of old.exe, upgrade to new.exe while
# a stand-in app holds the mutex, a stubborn app that will not quit, the driver step for real
# under Wine, then a silent uninstall.  Prints PASS/FAIL lines.
set -u
cd /w
C=/root/.wine/drive_c
APP="$C/Program Files/GBAdhoc XMB"
KEY='HKLM\Software\Microsoft\Windows\CurrentVersion\Uninstall\{2F8D49E4-F2F1-4D19-92F2-CDFDF317E804}_is1'
SM="$C/ProgramData/Microsoft/Windows/Start Menu/Programs/GBAdhoc XMB.lnk"
DT="$C/users/Public/Desktop/GBAdhoc XMB.lnk"
pass() { echo "PASS $*"; }
FAILS=0
fail() { echo "FAIL $*"; FAILS=$((FAILS + 1)); }
chk() { if eval "$2"; then pass "$1"; else fail "$1"; fi; }
regval() { wine reg query "$KEY" /v "$1" /reg:64 2>/dev/null | tr -d '\r' | awk -v k="$1" '$1 == k { $1 = ""; $2 = ""; sub(/^ +/, ""); print }'; }
setup() {  # $1 exe, rest: args; returns setup's exit code
  local exe="$1"; shift
  wine "$exe" /VERYSILENT /SUPPRESSMSGBOXES "$@"; local rc=$?
  return $rc
}

wineboot -i >/dev/null 2>&1; wineserver -w
winecfg -v win10 >/dev/null 2>&1; wineserver -w
echo "== Wine says: $(wine cmd /c ver 2>/dev/null | tr -d '\r' | grep -i version)"
echo "== Wine $(wine --version)"

echo "== 1. fresh install of the earlier-labelled build ($OLDVER), driver task, dry driver step"
XMB_USB_DRIVER_DRYRUN=1 setup old.exe '/LOG=C:\s1.log' '/TASKS=usbdriver'; rc=$?
chk "setup exit 0 (got $rc)" '[ $rc = 0 ]'
for f in GBAdhoc-XMB.exe README.txt LICENSE.txt NOTICE.txt LICENSES/LGPL-2.1.txt LICENSES/LGPL-3.0.txt unins000.exe; do
  chk "installed $f" '[ -f "$APP/$f" ]'
done
chk "Start menu shortcut" '[ -f "$SM" ]'
chk "no desktop shortcut (task unticked)" '[ ! -f "$DT" ]'
chk "DisplayName = GBAdhoc XMB" '[ "$(regval DisplayName)" = "GBAdhoc XMB" ]'
chk "DisplayVersion = $OLDVER" '[ "$(regval DisplayVersion)" = "$OLDVER" ]'
chk "Publisher = GBAdhoc" '[ "$(regval Publisher)" = "GBAdhoc" ]'
echo "   DisplayIcon: $(regval DisplayIcon)"
chk "driver step ran (setup log)" 'grep -q "driver step: exit 0" $C/s1.log'
grep -a "driver step" $C/s1.log | sed 's/^/   | /' | cut -c1-400

echo "== 2. upgrade to $NEWVER while the app runs (stand-in holds the mutex), + desktop shortcut"
rm -f $C/fakeapp.log
wine fakeapp.exe & FP=$!; sleep 3
XMB_USB_DRIVER_DRYRUN=1 setup new.exe '/LOG=C:\s2.log' '/TASKS=usbdriver,desktopicon'; rc=$?
chk "setup exit 0 (got $rc)" '[ $rc = 0 ]'
chk "the running app got WM_APP+6 and quit" 'grep -q "quitting" $C/fakeapp.log && grep -q exited $C/fakeapp.log'
chk "setup log: GBAdhoc XMB closed" 'grep -q "GBAdhoc XMB closed" $C/s2.log'
chk "DisplayVersion = $NEWVER" '[ "$(regval DisplayVersion)" = "$NEWVER" ]'
chk "same folder, one uninstaller" '[ -f "$APP/unins000.exe" ] && [ ! -f "$APP/unins001.exe" ]'
chk "desktop shortcut" '[ -f "$DT" ]'
kill $FP 2>/dev/null; wineserver -k; sleep 2
chk "driver step: already there or dry run, exit 0" 'grep -q "driver step: exit 0" $C/s2.log'

echo "== 3. an app that will not quit: setup must stop, not install over it"
rm -f $C/fakeapp.log
wine fakeapp.exe stubborn & FP=$!; sleep 3
XMB_USB_DRIVER_DRYRUN=1 setup new.exe '/LOG=C:\s3.log' '/TASKS=usbdriver'; rc=$?
echo "   setup exit $rc"
chk "setup refused (exit != 0)" '[ $rc != 0 ]'
chk "its log says the app still runs" 'grep -q "still running" $C/s3.log'
kill $FP 2>/dev/null; wineserver -k; sleep 1

echo "== 4. the driver step for real, under Wine (no PSP, no real driver store): setup must go on"
setup new.exe '/LOG=C:\s4.log' '/TASKS=usbdriver'; rc=$?
chk "setup exit 0 even if the driver step fails (got $rc)" '[ $rc = 0 ]'
grep -a "driver step" $C/s4.log | sed 's/^/   | /' | cut -c1-600

echo "== 5. silent uninstall: files, shortcuts, key gone; app folder kept; driver step asked"
mkdir -p "$C/users/root/AppData/Local/GBAdhoc XMB/cache" && echo x > "$C/users/root/AppData/Local/GBAdhoc XMB/log.txt"
XMB_USB_DRIVER_DRYRUN=1 wine "$APP/unins000.exe" /VERYSILENT /SUPPRESSMSGBOXES '/LOG=C:\u1.log'
for i in $(seq 1 120); do [ -e "$APP" ] || break; sleep 1; done; sleep 3
chk "program folder gone" '[ ! -e "$APP" ]'
chk "Start menu shortcut gone" '[ ! -f "$SM" ]'
chk "desktop shortcut gone" '[ ! -f "$DT" ]'
chk "uninstall key gone" '! wine reg query "$KEY" /reg:64 >/dev/null 2>&1'
chk "app folder kept (silent default)" '[ -f "$C/users/root/AppData/Local/GBAdhoc XMB/log.txt" ]'
chk "driver check ran before the files went" 'grep -q "driver step: exit" $C/u1.log'
grep -a "driver step\|app folder\|GBAdhoc XMB" $C/u1.log | sed 's/^/   | /' | cut -c1-400
mkdir -p /w/logs; cp $C/*.log /w/logs/ 2>/dev/null
echo "== done: $FAILS failed"
exit $((FAILS > 0))
