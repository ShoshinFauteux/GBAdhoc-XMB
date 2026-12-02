/* newconn.h -- Settings > Network: the saved Wi-Fi connections, and a new
 * one made here (scan, pick, password, save, test) for a PSP that has none.
 * See newconn.c for how a connection is written and why it is safe. */
#ifndef XMBAPP_NEWCONN_H
#define XMBAPP_NEWCONN_H

/* open the Wi-Fi panel: saved connections + "New connection", or, with none
 * saved, "Set up a new connection" */
void nc_open(void);
int nc_active(void);          /* the panel is up: it takes the keys */
void nc_key(int k);           /* K_* (ui.h) */
void nc_draw(void);           /* over the screen, after ui_draw */
/* the on-screen keyboard (sceUtilityOsk) is up: main.c draws it with
 * gfx_frame_end_with(nc_osk_update) and reads no pad meanwhile */
int nc_osk_running(void);
void nc_osk_update(void);
/* harness (xmbapp-harness.ini): the next keyboard is answered with this
 * text instead of opening (PPSSPP runs; the token is osk:TEXT) */
void nc_osk_inject(const char *text);
/* harness nc:none (list no saved connection; PPSSPP always has one) and
 * nc:sec=N (every network scans as security N; PPSSPP's are all open) */
void nc_test(const char *what);

#endif
