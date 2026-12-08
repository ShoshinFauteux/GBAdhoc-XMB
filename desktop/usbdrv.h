/* usbdrv.h -- the one-click driver for the PSP in USB (via PC) mode, as Zadig does it,
 * with libwdi (third_party/libwdi, LGPL-3.0) inside the app.  docs/USB-LINK.md.
 *
 * Windows has no driver for a vendor-class USB device, so the PSP in USB (via PC) mode
 * (054C:01CF) needs Microsoft's WinUSB bound to it, once.  Windows 8 and later only: the
 * .inf includes Windows' own winusb.inf and ships no Microsoft files (libwdi built with
 * WINUSB_INBOX, its WinUSB template rewritten: third_party/libwdi/README.md).  The install touches ONLY that
 * hardware ID: the PSP's memory-stick mode (01C8) and every other device keep their
 * drivers.
 *
 * Install (one UAC prompt):
 *   the app (never elevated) runs ITSELF elevated with ShellExecuteEx "runas":
 *     GBAdhoc-XMB.exe --usb-driver install --dir D --result R
 *   the elevated copy opens no window and does, with libwdi:
 *     wdi_prepare_driver   writes gbadhoc_link_psp.inf (WinUSB, USB\VID_054C&PID_01CF) and a
 *                          .cat into D, makes a self-signed certificate, puts it in the
 *                          machine's Trusted Root and Trusted Publisher stores, signs the
 *                          .cat with it and DELETES its private key (it can sign nothing else)
 *     wdi_install_driver   installs the package (UpdateDriverForPlugAndPlayDevices, or
 *                          SetupCopyOEMInf when the PSP is not plugged in)
 *   and writes its result as JSON to R.
 * Uninstall (one UAC prompt): the elevated copy removes the PSP's device nodes (01CF
 *   only), the driver package(s) whose .inf names USB\VID_054C&PID_01CF and comes from
 *   libwdi (SetupUninstallOEMInf), and the certificate(s) with this app's subject.
 *
 * Not plugged in: libwdi stages the package (SetupCopyOEMInf) and this copy flags any device
 *   node Windows remembers for 01CF (a PSP plugged in before, with no driver) for reinstall
 *   (CONFIGFLAG_REINSTALL, as Microsoft documents for pre-installed drivers), so the PSP gets
 *   WinUSB the next time it is plugged in.
 * The Windows installer (installer/GBAdhoc-XMB.iss) runs the same copy, already elevated:
 *     GBAdhoc-XMB.exe --usb-driver install --if-missing --dir D --result R
 *       --if-missing: does nothing when WinUSB is already there (the PSP plugged in with
 *       WinUSB, or not plugged in and a libwdi package for 01CF is in the driver store)
 *     GBAdhoc-XMB.exe --usb-driver uninstall --only-ours [--result R]
 *       --only-ours: removes only packages this app made (they name "GBAdhoc"), never one
 *       Zadig or another tool installed for the same ID
 *   exit code 0 = done (or nothing to do), 1 = failed (the reason is in R).
 *
 * Dry run (the tests, and XMB_USB_DRIVER_DRYRUN=1; ALWAYS under XMB_TEST_OFFSCREEN=1):
 *   everything up to the UAC call, then the same child NOT elevated with --dry-run:
 *   install: libwdi's WinUSB support, the device list, the .inf written into D with no
 *   .cat and no certificate (disable_cat, disable_signing), the .inf checked; it stops
 *   before wdi_install_driver.  uninstall: lists what it would remove and removes nothing.
 *   No dry run asks for administrator rights or changes the system.
 */
#ifndef XMB_USBDRV_H
#define XMB_USBDRV_H

#include "json.h"

typedef void (*usbdrv_prog)(void *ctx, const char *json_obj);

/* What is installed now (read only, never elevated):
 * {supported, device:{present, driver, problem}, packages:[oemNN.inf..], certs, dryRun} */
void usbdrv_plan_json(sb *out);
/* action "install" | "uninstall".  dry: never elevate (see above).  Blocks until the
 * elevated copy ends (up to 3 minutes).  out: the child's result JSON
 * {ok, action, dryRun, code, error, steps:[..], log:[..]}.  0 = ok. */
int usbdrv_run(const char *action, int dry, usbdrv_prog cb, void *ctx, sb *out);
/* the elevated (or dry-run) copy: wWinMain hands it argv when argv[1] is --usb-driver */
int usbdrv_child_main(int argc, wchar_t **argv);
/* Windows 8 or later (USB (via PC) mode's driver needs it; Windows 7 and older are not
 * supported) */
int usbdrv_windows_ok(void);
/* the dry-run switch for this process (tests) */
int usbdrv_forced_dry(void);

#endif
