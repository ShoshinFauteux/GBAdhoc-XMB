# libusb 1.0.27 (Windows backends only)

The USB library GBAdhoc Link uses to talk to the PSP in USB (via PC) mode through Microsoft's
WinUSB driver. Statically linked into `GBAdhoc-XMB.exe` (`desktop/build_usb.sh`).

- Upstream: https://github.com/libusb/libusb, tag `v1.0.27`, commit
  `d52e355daa09f17ce64819122cb067b8a2ee0d4b`.
- Here: `libusb/` holds the files the Windows build compiles, **unmodified**: `core.c`,
  `descriptor.c`, `hotplug.c`, `io.c`, `strerror.c`, `sync.c`, their headers, and
  `os/events_windows`, `os/threads_windows`, `os/windows_common`, `os/windows_usbdk`,
  `os/windows_winusb` (`.c` and `.h`). The rest of the upstream tree (Linux, macOS and BSD
  backends, examples, tests, autotools) is left out.
- The `config.h` it is built with is GBAdhoc Link's
  (`../gbadhoc-link/tools/usblink/libusb_config_mingw.h`): the values libusb's own configure
  picks for `x86_64-w64-mingw32`.
- Licence: **GNU LGPL 2.1 or later** (`COPYING`, also `LICENSES/LGPL-2.1.txt`). Authors:
  `AUTHORS`.

**Relinking (LGPL-2.1 section 6).** GBAdhoc XMB is free software (GPL-2.0-or-later) and its
complete source is public, including this exact copy of libusb and the script that builds and
links it (`desktop/build.sh`, `desktop/build_usb.sh`). Anyone can change libusb here and
rebuild the app with it, which is what the LGPL asks of a statically linked program.

To update: copy the same files from a newer libusb tag, note the tag and commit above, rebuild,
run `desktop/tests/usblink/test_usblink.sh`.
