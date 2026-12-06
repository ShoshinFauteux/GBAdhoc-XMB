# libwdi 1.5.1 (WinUSB only)

The Windows Driver Installer library that Zadig is built on. GBAdhoc XMB uses it for the one-click
install of Microsoft's WinUSB driver for the PSP in USB (via PC) mode (`desktop/usbdrv.c`,
`docs/USB-LINK.md`). Statically linked into `GBAdhoc-XMB.exe`.

- Upstream: https://github.com/pbatard/libwdi, tag `v1.5.1`, commit
  `9b23b82a2dd1cbffc16d46c212f92c6bf8c0c602` (2024-06-13).
- Here: `libwdi/` holds the library's sources and templates **unmodified** (`libwdi.c`,
  `pki.c`, `tokenizer.c`, `logging.c`, `vid_data.c`, `libwdi_dlg.c`, `installer.c`, the
  embedder, their headers, the `.inf.in` / `.cat.in` templates). Left out: the examples (Zadig,
  wdi-simple), the MSVC and autotools build files.
- `config.h` is ours: libwdi's configure values for `--host=x86_64-w64-mingw32 --disable-32bit
  --with-wdkdir=... --with-wdfver=1011`, WinUSB only (no libusb0, libusbK or user driver).
- The build (`desktop/build_usb.sh`) compiles `installer_x64.exe` (libwdi's own installer, from
  `installer.c`), runs libwdi's embedder over it, the templates and Microsoft's two WinUSB
  co-installers (below), and compiles the library around the result, as libwdi's own build does.
- Licence: **GNU LGPL 3.0 or later** (`COPYING-LGPL`, which builds on the GPL 3.0 in
  `COPYING`; also `LICENSES/LGPL-3.0.txt` and `LICENSES/GPL-3.0.txt`). Authors: `AUTHORS`.

**Combined work (LGPL-3.0 section 4).** GBAdhoc XMB's own code is GPL-2.0-or-later; with libwdi
inside, the Windows executable as a whole is distributed under the terms of the GPL, version 3
or later (which "or later" allows, as for the PSP launcher's GPL-3.0 stubs). Its complete source,
this copy of libwdi included, is public with the build scripts, so it can be changed and
relinked.

## Microsoft's WinUSB co-installers (not in this repository)

libwdi's WinUSB `.inf` names two files from Microsoft's **Windows Driver Kit 8.0 redistributable
components**: `WdfCoInstaller01011.dll` and `winusbcoinstaller2.dll` (x64). As in Zadig, they
are embedded in the executable, unmodified, and written next to the `.inf` when the driver is
installed. `desktop/build.sh` downloads Microsoft's package
(https://go.microsoft.com/fwlink/p/?LinkID=253170, the URL libwdi's CI uses) once and checks its
SHA-256 (`29314207…a583d6`); they are not committed here. They are Microsoft's "Distributable
Code" under the WDK 8.0 licence (`redist/wdf/License.rtf` in that package), not covered by the
GPL or the LGPL. See `docs/USB-LINK.md`, "Licensing", for the open question this leaves.
