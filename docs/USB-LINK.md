# PSP over USB: GBAdhoc Link in GBAdhoc XMB for Windows

GBAdhoc's **USB connection mode** lets a PSP play online through a PC instead of its own Wi-Fi:
on the PSP, GBAdhoc › Wireless › Online › Network › **USB (via PC)**; its online datagrams go down
the USB cable, and the PC sends and receives them as ordinary UDP. Everything above the socket is
GBAdhoc's own: the relay protocol, rooms, invites, the lobby, the direct path. The PC end of the
cable is **GBAdhoc Link**. GBAdhoc ships it as a small command-line program; GBAdhoc XMB has it
built in, in the **Online** tab, under **PSP over USB**.

Why it exists: the PSP's 802.11b radio is the suspected bottleneck of online trades (srtt 80-220 ms
where the far side sees 30 ms). Over USB the radio is out of the path, so the same trade on the
same console is also the measurement. GBAdhoc's spec: `docs/USB-LINK.md` in GBAdhoc (sections 6, 7,
15 and 17).

## What the player sees

| state | when | the section says |
|---|---|---|
| **Waiting for your PSP** | the link listens (or will start by itself) and no PSP is on the cable | the three steps on the PSP |
| **PSP connected via USB** | the PSP is on the cable in USB (via PC) mode; no online session yet | "On the PSP, choose Find a match, Create room or Join with code" |
| **In a session** | the PSP's online session runs through this PC | the live readout (below) |

The **readout**, once a second while the PSP is on the cable: the **cable round trip** (the PSP's
own measurement, PING/PONG over USB, with the best of the session and the USB speed), **kB/s up
and down** over the cable, and the **datagrams** sent for the PSP and received for it, with the
number of sockets the PSP has open on this PC. The pill shows how long the session has run. The
rail, the status bar ("PSP online via USB · cable 0.6 ms") and the Online item's *Live* chip
follow it.

**Plain errors**, each with the one action that helps:

| case | how it is known | says |
|---|---|---|
| the driver is missing | Windows lists 054C:01CF with no driver (problem 28), or libusb cannot open it | "Your PSP needs its USB driver" + **Install driver…** |
| another driver is bound (libusb0 from an old Zadig run) | the device's service is not WinUSB | "Your PSP has another USB driver (libusb0)" + **Install driver…** (replaces it, this device only) |
| the PSP is in its **memory-stick USB mode** | Windows lists 054C:01C8 (or 02D2), not 01CF | "Your PSP is in its memory-stick USB mode": that is the XMB's mode for games and art; how to get to USB (via PC) |
| another program holds the PSP | libusb: busy | "Another program has your PSP" (the standalone gbadhoc-link.exe, Zadig, PSPLink) |
| WinUSB is on the PSP, and it still cannot be opened | the device's service is WinUSB, libusb cannot open it | "GBAdhoc Link cannot open your PSP" + the reason; no Install offered (the driver is there) |
| the link cannot start | `glh_link_start` failed | "GBAdhoc Link could not start" |

On the PSP side GBAdhoc says its own errors ("Plug the PSP into a PC running GBAdhoc Link", "GBAdhoc
Link is not running on the PC"); the app needs nothing for those.

**Two USB modes, told apart.** The PSP in the XMB's USB mode (mass storage, 054C:01C8) is the
Library's PSP; in USB (via PC) mode (054C:01CF) it is the Online tab's. When the PSP appears in
USB (via PC) mode the app goes to the Online tab (unless a queue is writing or a dialog is open)
and the rail says "PSP on USB (via PC)" instead of "No PSP yet". When it then comes back as a
memory stick (the player left GBAdhoc and turned on USB mode), the app goes to the Library.

## How it is built in

```
 GBAdhoc-XMB.exe
 ┌──────────────────────────────────────────────────────────────────────────────┐
 │ UI thread (host.c)          WebView2 page (ui/online.js, desktop.js)          │
 │   WM_APP_USB ──► usblink_status_json ──► {event:"usb", data}  ──► the section │
 │        ▲  (one coalesced message)                                             │
 │ usblink.c: start/stop, status copy under a lock, device scan (SetupAPI)        │
 │        ▲ status / log callbacks                                               │
 │ GBAdhoc Link core (third_party/gbadhoc-link, vendored, unchanged)              │
 │   USB thread: libusb bulk IN ◄── PSP          UDP thread: select() sockets     │
 │   glh_core: records ◄──► UDP sockets on this PC  ──►  relay / peers / lobby    │
 └──────────────────────────────────────────────────────────────────────────────┘
```

- The core runs on **its own two native threads**; packets never touch the window or WebView2.
  Its status callback (once a second) and log lines run on those threads: `usblink.c` copies
  them under a lock and posts one window message (coalesced: never more than one pending); the
  UI thread turns the snapshot into a JSON event. The page redraws the section only when its
  shape changes (`usbKey`), otherwise it writes the new numbers in place.
- **When the link runs.** It starts by itself when Windows reports the PSP in USB (via PC) mode
  (`WM_DEVICECHANGE`, then SetupAPI: a read of Windows' device list, no I/O to any device), or
  with **Start**. Until then libusb is not even initialised, so the app never enumerates or opens
  other USB devices (a PSP in its memory-stick mode, a Lab console, a keyboard). Once started it
  runs until **Stop** or Quit: GBAdhoc keeps the PSP's sockets 30 s across a pulled cable, so a
  replug continues the session. *Start by itself* (on by default) is in the section. **Stop**
  stays stopped while the PSP stays plugged in ("USB link stopped", with **Start**); unplugged,
  it starts by itself again the next time. **Uninstall** stops the link first.
- **Tray.** While the link runs, closing or minimising the window puts the app in the
  notification area (a one-time balloon says so); the link, and a room the app hosts, keep
  running. Click the icon to open the window; right-click: the link's state, **Stop the USB
  link**, **Quit GBAdhoc XMB**. Quit stops the link cleanly (`glh_link_stop` joins its threads,
  closes its sockets and the device), then the relay host, then the window. A second start of
  the app brings the hidden window back. When the link is not running, closing works as before.
- **Hosted rooms.** The core only does UDP from this PC, so a USB PSP reaches the shared relay, a
  friend's PC, or **this app's own room** exactly as a PSP on this PC's Wi-Fi would. To join this
  PC's own room it uses the **LAN invite** (the section says so while both run): the public
  address does not loop back through most routers, for a USB PSP as for a Wi-Fi one. Tested: a
  USB PSP's room on the app's own relay with a second console on plain UDP (below).

## The driver: one click, as Zadig does it

The PSP in USB (via PC) mode is a vendor-class device, so Windows needs a driver bound to it once:
Microsoft's **WinUSB**, which is part of Windows 8, 10 and 11. The app installs it with **libwdi**,
the library inside Zadig, modified to use Windows' own WinUSB with no co-installers. **Windows 7
and older are not supported** for USB mode.

**What Install does** (`usbdrv.c`):

1. The dialog explains first: one Windows prompt; only USB ID 054C:01CF (the memory-stick mode and
   every other device keep their drivers); a certificate made for this driver is added to the PC
   and its private key destroyed; Uninstall undoes it.
2. **One UAC prompt.** The app (never elevated) starts *itself* with `ShellExecuteEx("runas")`:
   `GBAdhoc-XMB.exe --usb-driver install --dir D --result R`. That copy opens no window.
3. Elevated, it first checks for Windows 8 or later, then, with libwdi: `wdi_prepare_driver`
   writes `gbadhoc_link_psp.inf` (Windows' own WinUSB for `USB\VID_054C&PID_01CF`, no files
   copied, the device name "GBAdhoc Link (PSP)", a fixed interface GUID) and its
   `.cat` into D, creates a self-signed certificate "GBAdhoc Link PSP USB (libwdi autogenerated)",
   adds it to the machine's **Trusted Root** and **Trusted Publisher** stores, signs the `.cat`
   and deletes the private key. The app checks the `.inf` names 054C:01CF and WinUSB, then
   `wdi_install_driver` runs libwdi's `installer_x64.exe` (already elevated, so no second prompt):
   `UpdateDriverForPlugAndPlayDevices` when the PSP is plugged in, `SetupCopyOEMInf` (staged for
   later) when it is not.
4. The result (steps and libwdi's own log) comes back as JSON; the app shows it and re-reads the
   device list. A link waiting on a driverless PSP opens it by itself once WinUSB is bound.

**Uninstall** (one UAC prompt, the same elevated copy with `uninstall`): removes the PSP's device
nodes (054C:01CF only), every driver package in `%WINDIR%\INF\oem*.inf` that comes from libwdi and
names `VID_054C&PID_01CF` (`SetupUninstallOEMInf`, forced), and the certificates with the app's
subject from Root and Trusted Publisher. The Driver row shows what is installed (read-only:
`usbDriverPlan`).

**With the PSP unplugged** (`wdi_install_driver` without a device): libwdi's
`UpdateDriverForPlugAndPlayDevices` answers "no such device", and it stages the signed package
in the driver store with `SetupCopyOEMInf`. Windows then binds it the first time the PSP is
plugged in, with no prompt (the certificate is already trusted). A PSP plugged in earlier with
no driver leaves a device node Windows remembers as "no driver" (problem 28); staging alone
does not touch it, so the app flags such nodes with `CONFIGFLAG_REINSTALL` (`flag_phantoms`,
Microsoft's documented way for pre-installed drivers), and Windows looks for a driver again
when that PSP comes back.

### The installer

`installer/GBAdhoc-XMB.iss` (Inno Setup 6, built by `installer/build.sh`) has a task, ticked by
default on Windows 8 or later: *Install the USB driver for playing online over USB*. Setup is
already elevated (its one UAC prompt), so it runs the installed exe's own driver step directly,
hidden, with no second prompt: the same code as the app's button.

    GBAdhoc-XMB.exe --usb-driver install --if-missing --dir {tmp}\usbdrv --result {tmp}\usbdrv-result.json

- `--if-missing`: nothing is changed when WinUSB is already there (the PSP plugged in with
  WinUSB as its driver, or unplugged with a libwdi package for 054C:01CF in the driver store), so
  an upgrade or a reinstall does not make a second certificate and package.
- The result JSON goes into setup's log (`%TEMP%\Setup Log <date> #NNN.txt`). If the step fails,
  setup says why and finishes: the app works without the driver, and its **Install driver…**
  button (shown whenever the PSP is plugged in without WinUSB) tries again.
- **Uninstall** first runs `--usb-driver uninstall --only-ours --dry-run` (read only). If that
  finds the package or certificate, it asks, then runs `--usb-driver uninstall --only-ours`:
  the PSP's device nodes, the driver packages **this app made** (their `.inf` names
  "GBAdhoc"; a package Zadig or another tool installed for 054C:01CF is left, and the steps say
  so), and the certificate with the app's subject. A silent uninstall removes them.
- A running GBAdhoc XMB is closed before setup or uninstall touches the exe or the driver: setup
  sees the app's single-instance mutex (`Local\GBAdhocXMB.Desktop`), asks, then posts
  `WM_APP + 6` (`WM_APP_QUIT`, pinned in `host.c`) to the window of class `GBAdhocXMB` and waits
  up to 20 s. If the app is still running, setup stops and says so.

**Dry run.** With `XMB_USB_DRIVER_DRYRUN=1`, and **always** under `XMB_TEST_OFFSCREEN=1` (every
automated test), the app never calls `ShellExecuteEx("runas")`: it logs the exact command it would
run, then runs the same copy **unelevated** with `--dry-run`. Install then checks the Windows
version and libwdi's WinUSB support, reads the device list, writes the `.inf` into a temporary folder **with no `.cat` and no
certificate** (`disable_cat`, `disable_signing`; libwdi also skips both when not elevated), checks
it, and **stops before `wdi_install_driver`**. Uninstall lists what it would remove and removes
nothing. The elevated copy itself also refuses to act in a test environment.

**Not run on the development PC**: no install, no uninstall, no UAC prompt. That PC's USB also
carries the Lab's rig consoles; the install is the owner's to make (below).

Linux and macOS need no driver; GBAdhoc XMB is Windows-only.

## Licensing

- **GBAdhoc Link** (the core): GBAdhoc's, GPL-2.0-or-later, as this repository.
- **libusb 1.0.27**: LGPL-2.1-or-later. **libwdi 1.5.1**: LGPL-3.0-or-later.
- **Decision: static linking.** The app stays one exe with nothing beside it. The LGPL's
  condition for a statically linked program is that the user can change the library and
  relink; GBAdhoc XMB's complete source is public with the exact libusb and libwdi it builds
  (`desktop/third_party/`) and the scripts (`desktop/build.sh`, `desktop/build_usb.sh`), so that
  holds. With libwdi (LGPL-3.0) inside, the Windows exe as a whole is distributed under the GPL,
  version 3 or later, which the app's "version 2 or later" allows (as the PSP launcher already
  does with GPL-3.0 stubs). NOTICE, THIRD_PARTY.md and `LICENSES/` (LGPL-2.1, LGPL-3.0, GPL-3.0)
  say this.
- **No Microsoft files.** Upstream libwdi installs WinUSB through Microsoft's WDK 8.0 co-installers,
  which matter only on Windows 7 and older and come under Microsoft's redistribution terms. This
  copy of libwdi is modified for Windows 8 and later instead (its WinUSB `.inf` and `.cat`
  templates, and two one-line guards; `desktop/third_party/libwdi/README.md` lists them): the
  `.inf` includes Windows' own `winusb.inf` and copies nothing, so the app embeds no Microsoft
  file and the build downloads none. **Windows 7 and older are not supported for USB mode** (the
  `.inf` is decorated `NTamd64.6.2`, the elevated copy checks the version, and the section says
  "USB (via PC) needs Windows 8 or later").

## Tests (all on loopback and off-screen)

`desktop/tests/usblink/test_usblink.sh` (Git Bash, docker, node, python):

1. **The section on fixtures** (`usb_ui.js`, node): every state, its words, its one button, the
   readout's numbers, that a number never redraws the section, escaping of system strings.
2. **The driver step's own copy**, run directly with `--dry-run`: the `.inf` binds WinUSB to
   054C:01CF and nothing else, Windows 8+ only, names no co-installer and none is extracted, no
   `.cat`, stopped before `wdi_install_driver`; uninstall lists.
3. **The app end to end**: `GBAdhoc-XMB-fakeusb.exe` is the same app whose libusb layer is a
   loopback TCP "cable" (`glh_usb_tcp.c`, linked only into that test build), plugged into
   `fakepsp.exe`, a simulated PSP running **the PSP's own side of the cable** (GBAdhoc's
   `usbnet_core.c` with the kernel module's two jobs) and GBAdhoc's unmodified relay client. The
   app hosts its own room on 127.0.0.1; the simulated PSP creates room USBA there over USB; a
   plain-UDP console joins; 900 reliable payloads each way. Checked: Waiting → PSP connected via
   USB → In a session; the round trip, kB/s and datagram counts on the page; the room on the
   app's relay with both players; then the window closed: the app is in the tray, the session
   goes on to its end; then Quit: the link stops (the log says so) and the process exits. Both
   consoles' sessions pass (got 900, bad 0, lost 0). After its session the simulated PSP makes
   the check a PSP makes of its configured server (GBAdhoc `docs/USB-LINK.md`, "A server
   setting that points at the PC"), which the core answers from Windows' UDP table: the app's
   own relay is "this PC, busy", a loopback port nothing holds is "this PC, free" (the PSP then
   uses its fallback, and the app's log says why), 192.0.2.1 is "not this PC".
4. **No driver**: the plain error, then Install and Uninstall clicked in the UI, as dry runs.

The test build binds the core's sockets to 127.0.0.1 (`loopback_only.h`, force-included); the
shipped app binds every interface, as GBAdhoc's direct path needs. Never the players' relay
(:27420) or the gateway (:27422). `tests/usblink/shots.sh` takes the section's screenshots from
the same fixtures. `desktop/test_app.sh` and `tests/online/test_online.sh` run as before.

## Not proven yet (needs the owner)

- **Real hardware.** GBAdhoc Link has not yet run against a PSP on a real cable (the PSP Go test is
  pending: GBAdhoc's `usblink-test2` build, and WinUSB for 054C:01CF on the PC). The app embeds the
  same core, so the Go test proves both; a core fix after it is a re-vendor
  (`desktop/third_party/gbadhoc-link/vendor.sh`).
- **The driver install** itself (and its uninstall) on a real PC, from the app or from the
  installer, with the PSP plugged in or not: designed and dry-run tested up to the UAC call
  only. The installer's own logic (files, shortcuts, upgrade, closing a running app, uninstall)
  was tested under Wine in a throwaway container, where there is no real driver store.
- The tray icon is never shown in tests (off-screen rule); its menu was not exercised by a person.
