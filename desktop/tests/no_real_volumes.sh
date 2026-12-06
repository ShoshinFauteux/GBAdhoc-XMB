# desktop/tests/no_real_volumes.sh -- sourced by every test script that starts the app.
# The PC running the tests may have real PSP volumes mounted (the owner's PSP, a Lab console's
# card).  Every app instance runs with real volumes OFF (XMB_NO_REAL_VOLUMES=1; XMB_TEST_OFFSCREEN=1
# implies it too, host psp.c), and after the run no_real_volumes_check OUT fails if any app log
# under OUT says it looked at drive letters.
export XMB_NO_REAL_VOLUMES=1
no_real_volumes_check() {   # OUT_DIR -> 0 = clean
  local hits
  hits=$(grep -rl --include=log.txt "volumes: looking at drive letters" "$1" 2>/dev/null)
  if [ -n "$hits" ]; then
    echo "  FAIL an app instance looked at the PC's real drive letters:"; echo "$hits" | sed 's/^/       /'
    return 1
  fi
  echo "  ok   no app instance looked at a real drive letter (real volumes off)"
  return 0
}
