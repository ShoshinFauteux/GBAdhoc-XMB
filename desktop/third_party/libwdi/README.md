# libwdi 1.5.1 (WinUSB for Windows 8 and later), modified

The Windows Driver Installer library that Zadig is built on. GBAdhoc XMB uses it for the one-click
install of Microsoft's WinUSB driver for the PSP in USB (via PC) mode (`desktop/usbdrv.c`,
`docs/USB-LINK.md`). Statically linked into `GBAdhoc-XMB.exe`.

- Upstream: https://github.com/pbatard/libwdi, tag `v1.5.1`, commit
  `9b23b82a2dd1cbffc16d46c212f92c6bf8c0c602` (2024-06-13).
- Here: `libwdi/` holds the library's sources and templates (`libwdi.c`, `pki.c`, `tokenizer.c`,
  `logging.c`, `vid_data.c`, `libwdi_dlg.c`, `installer.c`, the embedder, their headers, the
  `.inf.in` / `.cat.in` templates), unmodified **except the four files listed under Changes**.
  Left out: the examples (Zadig, wdi-simple), the MSVC and autotools build files.
- `config.h` is ours: libwdi's configure values for `--host=x86_64-w64-mingw32 --disable-32bit`,
  WinUSB only (no libusb0, libusbK or user driver), plus our `WINUSB_INBOX` (below).
- The build (`desktop/build_usb.sh`) compiles `installer_x64.exe` (libwdi's own installer, from
  `installer.c`), runs libwdi's embedder over it and the templates, and compiles the library
  around the result, as libwdi's own build does. Nothing from Microsoft is embedded.
- Licence: **GNU LGPL 3.0 or later** (`COPYING-LGPL`, which builds on the GPL 3.0 in
  `COPYING`; also `LICENSES/LGPL-3.0.txt` and `LICENSES/GPL-3.0.txt`). Authors: `AUTHORS`.

## Changes (GBAdhoc XMB, 2026-12): WinUSB without the WDK co-installers

Upstream, libwdi's WinUSB `.inf` installs WinUSB through Microsoft's WDF and WinUSB
co-installers (`WdfCoInstaller01011.dll`, `winusbcoinstaller2.dll`, from the WDK 8.0
redistributable components), which it embeds; they matter only on Windows 7 and older.
Windows 8 and later have WinUSB and KMDF built in. This copy targets them only:

| File | Change |
|---|---|
| `libwdi/winusb.inf.in` | rewritten: `Include = winusb.inf`, `Needs = WINUSB.NT` and `WINUSB.NT.Services` (Microsoft's documented form for Windows 8+); no co-installer, `SourceDisks*`, `CopyFiles` or `.Wdf` sections; model sections decorated `NTx86.6.2`, `NTamd64.6.2` (so Windows 7 and older refuse the `.inf`), `NTarm64`; `DriverVer` version `1.0.0.0` (upstream took the co-installer's) |
| `libwdi/winusb.cat.in` | no files listed (the catalog covers the `.inf` alone, as for libwdi's USB CDC driver) |
| `libwdi/libwdi.c` | one line: `wdi_is_driver_supported(WDI_WINUSB)` is true with `WINUSB_INBOX` as with `WDK_DIR` |
| `libwdi/embedder.h` | one line: `WINUSB_INBOX` satisfies the "at least one driver" check |

With `WDK_DIR` undefined the embedder embeds no co-installer (`embedder_files.h` is unchanged).
Windows 7 and older are therefore not supported for USB (via PC) mode; the app says so.

**Combined work (LGPL-3.0 section 4).** GBAdhoc XMB's own code is GPL-2.0-or-later; with libwdi
inside, the Windows executable as a whole is distributed under the terms of the GPL, version 3
or later (which "or later" allows, as for the PSP launcher's GPL-3.0 stubs). Its complete source,
this modified copy of libwdi included, is public with the build scripts, so it can be changed and
relinked.
