# GBAdhoc Link (vendored from GBAdhoc)

The PC end of GBAdhoc's USB connection mode ("USB (via PC)" in GBAdhoc's Online › Network): the
PSP's online datagrams arrive over the USB cable and leave this PC as ordinary UDP. GBAdhoc XMB
embeds it as a library (`desktop/usblink.c`, `docs/USB-LINK.md`); GBAdhoc also builds it as the
standalone `gbadhoc-link.exe`.

- Upstream: the GBAdhoc source tree, branch `claude/usb-link`, from ONE commit, recorded in
  `VENDORED` with each file's SHA-256 prefix. The files keep their upstream paths under
  `gpsp/` (`tools/usblink/`, `psp/usb/`, `psp/usbnet/`), so their own `#include`s work
  unchanged. **Nothing here is edited by hand.**
- What the app links: `glh_link.c` (threads, lifecycle, status), `glh_core.c` (wire records <->
  UDP sockets), `glh_usb.c` (libusb), with `usblink_wire.h`. Not taken: `glh_main.c` (the CLI).
- What only the tests use: `psp/usbnet/usbnet_core.c` and `psp/usb/usblink.h`, the PSP's own side
  of the cable, which `desktop/tests/usblink/fakepsp.c` runs to simulate a PSP.
- Licence: GPL-2.0-or-later, as GBAdhoc and this repository.

**A fix to the core is a re-vendor:**

    desktop/third_party/gbadhoc-link/vendor.sh /path/to/GBAdhoc <commit>
    desktop/build.sh fakeusb && desktop/tests/usblink/test_usblink.sh

The embedding API is `tools/usblink/glh_link.h` (GBAdhoc `docs/USB-LINK.md` section 15). The wire
type `GLW_CTRL` (12) is reserved there for PC -> PSP commands; the app sends none.
