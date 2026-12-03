/* shared/tests/psp_go_sim.h -- TESTS ONLY: a PSP Go in PPSSPP.  Never in a release.
 *
 * PPSSPP mounts the Memory Stick (ms0:) but not a Go's internal storage (ef0:).  Built
 * with -DXMB_GO_SIM -include psp_go_sim.h, a program sends every file call on an
 * "ef0:" path to ms0:/EF0 instead, so a test card's EF0 folder plays the internal
 * storage.  The program itself still sees, compares and writes "ef0:" paths: its
 * own logic for two storages runs as on a Go.  go_sim_self() turns argv[0] of an
 * EBOOT started from ms0:/EF0 back into its ef0: path.  Used by the launcher's and
 * the PSP app's PPSSPP tests (launcher/tests/test_launch.sh, psp/tools/test_categories.sh). */
/* -include reaches the app's assembler files too (psp/newconn_stubs.S): C only. */
#if !defined(PSP_GO_SIM_H) && !defined(__ASSEMBLER__)
#define PSP_GO_SIM_H

#include <pspkernel.h>
#include <pspiofilemgr.h>
#include <psploadexec.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/types.h>
#include <sys/stat.h>

#define GO_SIM_DIR "ms0:/EF0"

static inline const char *go_sim_path(const char *p)
{
   static char buf[4][512];
   static int k;
   if (!p || strncasecmp(p, "ef0:", 4) != 0)
      return p;
   k = (k + 1) & 3;
   snprintf(buf[k], sizeof(buf[k]), "%s%s%s", GO_SIM_DIR, p[4] == '/' || !p[4] ? "" : "/", p + 4);
   return buf[k];
}

/* a device name for sceIoDevctl (free space): the stick's */
static inline const char *go_sim_dev(const char *d)
{
   return d && strncasecmp(d, "ef0:", 4) == 0 ? "ms0:" : d;
}

/* argv[0] as on a Go: an EBOOT started from ms0:/EF0/... (by another program) is on
 * ef0:.  PPSSPP boots only from ms0:/PSP/GAME/..., so a test that boots an EBOOT on ef0:
 * puts a copy at the same path on ms0: and the file ms0:/EF0/boot_from_ef0 beside. */
static inline const char *go_sim_self(const char *argv0)
{
   static char buf[512];
   SceIoStat st;
   size_t n = strlen(GO_SIM_DIR);
   if (!argv0)
      return argv0;
   if (strncasecmp(argv0, GO_SIM_DIR, n) == 0 && (argv0[n] == '/' || !argv0[n]))
      snprintf(buf, sizeof(buf), "ef0:%s", argv0 + n);
   else if (strncasecmp(argv0, "ms0:", 4) == 0 && sceIoGetstat(GO_SIM_DIR "/boot_from_ef0", &st) >= 0)
      snprintf(buf, sizeof(buf), "ef0:%s", argv0 + 4);
   else
      return argv0;
   return buf;
}

#define sceIoOpen(p, f, m)               sceIoOpen(go_sim_path(p), f, m)
#define sceIoDopen(p)                    sceIoDopen(go_sim_path(p))
#define sceIoGetstat(p, s)               sceIoGetstat(go_sim_path(p), s)
#define sceIoMkdir(p, m)                 sceIoMkdir(go_sim_path(p), m)
#define sceIoRmdir(p)                    sceIoRmdir(go_sim_path(p))
#define sceIoRemove(p)                   sceIoRemove(go_sim_path(p))
#define sceIoRename(a, b)                sceIoRename(go_sim_path(a), go_sim_path(b))
#define sceIoDevctl(d, c, i, il, o, ol)  sceIoDevctl(go_sim_dev(d), c, i, il, o, ol)
#define sceKernelLoadExec(p, x)          sceKernelLoadExec(go_sim_path(p), x)
#define fopen(p, m)                      fopen(go_sim_path(p), m)
#define mkdir(p, m)                      mkdir(go_sim_path(p), m)
#define stat(p, s)                       stat(go_sim_path(p), s)

#endif
