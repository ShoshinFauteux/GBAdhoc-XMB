GBAdhoc XMB @VERSION@ for Windows
=================================

Gives each GBA, Game Boy and Game Boy Color game its own entry in your PSP's
XMB, opening straight into GBAdhoc. ROMs are never copied. Also hosts
GBAdhoc's online play from your PC, and can carry a PSP's online play over
USB (both experimental).

You need
- GBAdhoc 5.0.0 (entries also start 4.6.0-beta.4 or later) on the PSP, in
  PSP/GAME/GBAdhoc or a Categories Lite folder, with your ROMs in its roms
  folder.
- Windows 10 or 11 with the WebView2 runtime (both include it).

Two ways to get it
- The installer, GBAdhoc-XMB-Setup-@VERSION@.exe (recommended): one Windows
  prompt, then GBAdhoc XMB is in Program Files with a Start menu shortcut
  (and a desktop shortcut if you tick it). It also sets up the USB driver
  for playing online over USB (below), ticked by default; that works with
  the PSP unplugged too. Remove it in Settings > Apps, which also offers to
  remove the USB driver and your settings.
- The portable zip, GBAdhoc-XMB-@VERSION@-windows.zip: one exe, nothing
  installed. Unzip anywhere and run GBAdhoc-XMB.exe. The USB driver is
  installed from the app's Online tab when you need it.

Make entries
1. Connect the PSP in USB mode (on a PSP Go: Settings > USB Connection).
2. Start GBAdhoc XMB. It finds the PSP and scans it.
3. Click a game and choose Make entry, or use Make all entries.
4. When the app says Done, leave USB mode. The games are in the Game column.

Art the app gets also goes into GBAdhoc's hero and boxart folders, so GBAdhoc
shows it too (a picture GBAdhoc already has is kept).

Host online play (experimental; both PSPs need GBAdhoc 5.0.0)
1. Open the Online tab and click Host online room. The app asks your router
   to open its ports (UPnP) and checks that friends can reach you.
2. When it says Ready, click Copy message and send it to your friend.
   A PSP on the same Wi-Fi as this PC uses the LAN invite.
3. On each PSP, in GBAdhoc: turn on Settings > Online play, then
   Wireless > Online > Join with code, and type the code. Connections go
   direct between players whenever the networks allow; this PC only passes
   traffic along when they can't.
Trouble connecting? See the FAQ:
https://github.com/ShoshinFauteux/GBAdhoc-XMB#faq-and-troubleshooting

Play online over USB (experimental)
The PSP side, USB (via PC), comes with GBAdhoc 5.1.0 (coming soon); it is
not in 5.0.0. Not yet tested on a real PSP. Needs Windows 8 or later.
1. On the PSP, in GBAdhoc: Wireless > Online > Network > USB (via PC), and
   plug the PSP into this PC.
2. Open the Online tab: its PSP over USB section says what to do. If the
   driver is not there yet (the portable zip, or the installer's driver box
   unticked), click Install driver... It puts Windows' own WinUSB on the PSP
   in this mode only (USB ID 054C:01CF), after one Windows prompt.
   Uninstall takes it off again.
3. While the link runs, closing the window keeps the app (and your PSP's
   session) in the notification area. Quit from its icon there.

Looks: Woodblock, with Light and Dark at the foot of the side bar.

Neither the installer nor the exe is signed. If Windows shows "Windows
protected your PC", click More info, then Run anyway.

To undo, use Remove from the XMB, or delete the entry folders (each holds a
launch.ini; this app names them XMB_<title>) in PSP/GAME or its category
folders. ROMs, saves and GBAdhoc are never touched.

Problems: https://github.com/ShoshinFauteux/GBAdhoc-XMB/issues
Please attach %LOCALAPPDATA%\GBAdhoc XMB\log.txt and your PSP model.

Licence: the source is GPL-2.0-or-later. This exe links libusb (LGPL-2.1)
and libwdi (LGPL-3.0) statically, so as a whole it is distributed under the
GPL, version 3 or later (LICENSE.txt). Notices: NOTICE.txt, and the LGPL
texts in LICENSES. Source and third-party notices:
https://github.com/ShoshinFauteux/GBAdhoc-XMB
