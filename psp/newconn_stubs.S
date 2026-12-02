/* newconn_stubs.S -- the whole sceNetApctl import block of the app: the 8
 * functions PSPSDK's libpspnet_apctl has (NIDs as in that archive) plus the
 * access-point scan, which it does not declare (newconn.c).
 *
 * WHY THE WHOLE BLOCK.  A second IMPORT_START "sceNetApctl" next to the
 * archive's would split the library's stubs in two, and psp-fixup-imports
 * warns "could not fixup imports, stubs out of order" -- an EBOOT whose
 * imports break on hardware (memory: build-traps, psp-stub-order-trap).
 * With every sceNetApctl symbol defined here, the linker pulls nothing of
 * libpspnet_apctl (build.mak still names it; an archive member is only
 * taken for an undefined symbol), so there is one block.
 *
 * The scan functions are user-mode exports of the firmware's sceNetApctl
 * library; retail games call them (Metal Gear Solid: Peace Walker scans for
 * access points to recruit).  NIDs as PPSSPP's HLE table lists them
 * (Core/HLE/sceNet.cpp, sceNetApctl[]):
 *   0xE9B2E5E6 sceNetApctlScanUser()                      start a scan
 *   0x6BDDCB8C sceNetApctlGetBSSDescIDListUser(size*, buf) { next, id } x n
 *   0x04776994 sceNetApctlGetBSSDescEntryUser(id, info, out)
 * The netparam writers (Create/Set/Copy/Delete) come from PSPSDK's
 * libpsputility (sceUtility_netparam_internal) with its old NIDs: 6.61
 * re-scrambled them, but utility.prx keeps a table of the old NIDs that
 * loadcore resolves (docs/NEW-CONNECTION.md). */
	.set noreorder

#include "pspimport.s"

	IMPORT_START "sceNetApctl",0x00090000
	IMPORT_FUNC  "sceNetApctl",0xE2F91F9B,sceNetApctlInit
	IMPORT_FUNC  "sceNetApctl",0xB3EDD0EC,sceNetApctlTerm
	IMPORT_FUNC  "sceNetApctl",0x2BEFDF23,sceNetApctlGetInfo
	IMPORT_FUNC  "sceNetApctl",0x8ABADD51,sceNetApctlAddHandler
	IMPORT_FUNC  "sceNetApctl",0x5963991B,sceNetApctlDelHandler
	IMPORT_FUNC  "sceNetApctl",0xCFB957C6,sceNetApctlConnect
	IMPORT_FUNC  "sceNetApctl",0x24FE91A1,sceNetApctlDisconnect
	IMPORT_FUNC  "sceNetApctl",0x5DEAC81B,sceNetApctlGetState
	IMPORT_FUNC  "sceNetApctl",0xE9B2E5E6,sceNetApctlScanUser
	IMPORT_FUNC  "sceNetApctl",0x6BDDCB8C,sceNetApctlGetBSSDescIDListUser
	IMPORT_FUNC  "sceNetApctl",0x04776994,sceNetApctlGetBSSDescEntryUser
