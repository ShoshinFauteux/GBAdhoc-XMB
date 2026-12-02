/* labtest.h -- GBAdhoc Lab hardware fixtures for GBAdhoc XMB (make XMB_LABTEST=1).
 *
 * A release build defines none of this: every hook below is a macro or a call
 * inside #ifdef XMB_LABTEST, so the release EBOOT is byte-identical with or
 * without this file in the tree.  The design is GBAdhoc-Lab's
 * docs/XMB-SUITE.md (builds/xmb-rig-suite/DESIGN.md); the card protocol is
 * GBAdhoc-Lab docs/PROTOCOL.md, whose GBAdhoc lab harness hops into this app
 * like into any other lab build (ms0:/GBALAB/builds/<bid>/EBOOT.PBP). */
#ifndef XMBAPP_LABTEST_H
#define XMBAPP_LABTEST_H

#ifdef XMB_LABTEST
#include <stddef.h>

/* main(): argv[0] names a lab build dir and the queue's next task is ours.
 * Fills `script` (comments out) and redirects g_st.app_dir to the task's own
 * out/<tid>/work/app.  0 = not a lab launch: the app runs as it always does.
 * A lab launch that cannot run (wrong build, bad files) never returns. */
int lab_init(int argc, char **argv, char *script, size_t cap);
int lab_active(void);
/* One labtest script token.  0 = not a labtest token, 1 = done (advance),
 * 2 = still working (call again next frame).  `elapsed` = seconds since the
 * token became current. */
int lab_token(const char *tok, double elapsed);
int lab_token_busy(void);   /* the last lab_token() said 2 */
/* every token, as it is consumed: the step record (time + memory) */
void lab_step(const char *tok);
/* each main-loop turn, after ui_draw (blink square, power tick, wall limit) */
void lab_frame(void);
/* the main loop ended (script `quit`, HOME): RESULT.TXT, then back to the
 * GBAdhoc lab launcher.  Returns only when no lab task is active. */
void lab_exit(void);
/* model_find_install(): the task's GBAdhoc (a lab build dir).  1 = given. */
int lab_install(char *install, size_t icap, char *rel, size_t rcap);
/* where "kept" internet art goes (GBAdhoc's boxart/ and hero/ folders):
 * in a task, its own work dir, never the PC's build dir */
const char *lab_keep_root(const char *install);
#define XMB_KEEP_ROOT(install) lab_keep_root(install)
#else
#define XMB_KEEP_ROOT(install) (install)
#endif

#endif
