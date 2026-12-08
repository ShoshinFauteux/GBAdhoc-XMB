# Third-party software and data

GBAdhoc XMB is licensed GPL-2.0-or-later (see `LICENSE`). It includes or links the following
work by other people, each under its own licence.

## Included in this repository

| Component | Where | Licence | Used by |
|---|---|---|---|
| **stb_image** 2.30 and **stb_image_write** 1.16, Sean Barrett | `shared/third_party/` | Public domain or MIT, your choice (the licence is at the end of each header) | both apps: decoding and encoding art |
| **Inter** (variable), The Inter Project Authors | `psp/fonts/InterVariable.ttf`, `desktop/ui/fonts/Inter-latin.woff2` | SIL Open Font License 1.1 (`LICENSES/OFL-1.1.txt`) | PSP app (baked into `psp/gen/xmb_fonts.h`), desktop UI |
| **Shippori Mincho** ExtraBold, The Shippori Mincho Project Authors (a subset: the Latin letters the app sets, cut from the upstream font by `psp/tools/bake_fonts.py --subset`) | `psp/fonts/ShipporiMincho-ExtraBold-latin.ttf` | SIL Open Font License 1.1 (`LICENSES/OFL-1.1.txt`) | PSP app (baked into `psp/gen/xmb_fonts.h`): names in the Woodblock themes, titles on the icons it writes |
| **JetBrains Mono** 500, The JetBrains Mono Project Authors | `desktop/ui/fonts/JetBrainsMono-500-latin.woff2` | SIL Open Font License 1.1 (`LICENSES/OFL-1.1.txt`) | desktop UI |
| **Shippori Mincho** 700 and 800, The Shippori Mincho Project Authors | `desktop/ui/fonts/ShipporiMincho-700-latin.woff2`, `ShipporiMincho-800-latin.woff2` (Latin subsets) | SIL Open Font License 1.1 (`LICENSES/OFL-1.1.txt`) | desktop UI: the Woodblock theme's names and the titles on the icons it draws |
| **WebView2.h**, Microsoft.Web.WebView2 1.0.2903.40, Microsoft Corporation | `desktop/third_party/webview2/` | BSD-style (`desktop/third_party/webview2/LICENSE.txt`, also `LICENSES/WebView2-BSD.txt`) | desktop app; header only, the WebView2 runtime is part of Windows |
| **GBR1 relay core** and its test client and tests, from [GBAdhoc](https://github.com/ShoshinFauteux/GBAdhoc) (`cb6eb47f`), by the same author | `shared/relay/` (see its `README.md`) | GPL-2.0-or-later, as this repository | Windows app: the Online tab's relay; tests |
| **GBAdhoc Link**, the PC end of GBAdhoc's USB connection mode, from GBAdhoc (branch `claude/usb-link`, the commit in `VENDORED`), by the same author | `desktop/third_party/gbadhoc-link/` (see its `README.md`) | GPL-2.0-or-later, as this repository | Windows app: the Online tab's PSP over USB; the PSP side of the cable only in tests |
| **libusb** 1.0.27, the libusb authors (`AUTHORS`), Windows backends | `desktop/third_party/libusb/` (see its `README.md`) | **LGPL-2.1-or-later** (`desktop/third_party/libusb/COPYING`, also `LICENSES/LGPL-2.1.txt`) | Windows app: talking to the PSP through WinUSB; statically linked (relinking: below) |
| **libwdi** 1.5.1, Pete Batard and the libwdi authors (`AUTHORS`), WinUSB only, **modified** for Windows 8 and later without the WDK co-installers (its WinUSB templates and two lines; listed in its `README.md`) | `desktop/third_party/libwdi/` (see its `README.md`) | **LGPL-3.0-or-later** (`COPYING-LGPL` with `COPYING`; also `LICENSES/LGPL-3.0.txt`, `LICENSES/GPL-3.0.txt`) | Windows app: the one-click WinUSB install for the PSP in USB (via PC) mode, as in Zadig; statically linked |
| **Root CA certificates**: ISRG Root X1 and X2, USERTrust ECC and RSA, DigiCert Global Root G2 | `psp/net_ca.h` | Public certificates, redistributed as in every CA bundle | PSP app: checking the TLS servers it fetches from |

## Linked from the toolchain

The PSP builds link these from the `pspdev/pspdev` docker image; they are not in this
repository, but they are in the PSP EBOOTs.

| Component | Licence | Used by |
|---|---|---|
| **Mbed TLS** 2.28 | Apache-2.0 OR GPL-2.0-or-later (`LICENSES/mbedTLS.txt`) | PSP app: https:// |
| **zlib** 1.3.1, Jean-loup Gailly and Mark Adler | zlib licence (below) | PSP app: PNG and the baked name list |
| **PSPSDK** (pspdev) | BSD-style | PSP app and launcher |
| **newlib** | BSD-style and similar, per file | PSP app and launcher |
| **psp-cfw-sdk** (`libpspsystemctrl_user`, the custom firmware's import stubs) | GPL-3.0 | launcher: starting GBAdhoc through the firmware |

The Windows build links only the mingw-w64 runtime and Windows system libraries. The PSP's USB
driver is Windows' own WinUSB (Windows 8 and later); no Microsoft file is in the app.

The Windows installer, `GBAdhoc-XMB-Setup-<version>.exe`, is made with **Inno Setup** 6
(Jordan Russell and Martijn Laan, jrsoftware.org; its own licence, which allows distributing the
installers it makes). Its setup and uninstall programs are Inno Setup's; what it installs is the
exe and the licence files above (`installer/`).

### Static linking of libusb and libwdi

Both are linked into `GBAdhoc-XMB.exe` so the app stays one file with nothing to install. The
LGPL allows that when the user can change the library and relink: GBAdhoc XMB's complete source
is public, including the exact copies of libusb and libwdi it builds and the scripts that build
and link them (`desktop/build.sh`, `desktop/build_usb.sh`), so anyone can. With libwdi
(LGPL-3.0) inside, the Windows executable as a whole is distributed under the GPL, version 3 or
later, which this repository's "version 2 or later" allows; the source files keep their own
licences.

### zlib licence

```
(C) 1995-2024 Jean-loup Gailly and Mark Adler

This software is provided 'as-is', without any express or implied
warranty.  In no event will the authors be held liable for any damages
arising from the use of this software.

Permission is granted to anyone to use this software for any purpose,
including commercial applications, and to alter it and redistribute it
freely, subject to the following restrictions:

1. The origin of this software must not be misrepresented; you must not
   claim that you wrote the original software. If you use this software
   in a product, an acknowledgment in the product documentation would be
   appreciated but is not required.
2. Altered source versions must be plainly marked as such, and must not be
   misrepresented as being the original software.
3. This notice may not be removed or altered from any source distribution.
```

## Data the apps use

- **Game names.** `psp/gen/xmb_names.h` is a list of titles only, the file names of
  libretro-thumbnails' Named_Boxarts folders (No-Intro naming) and of GBAdhoc-heroart's hero
  art. It holds no ROM data and no images. The desktop app downloads the No-Intro DATs from
  [libretro-database](https://github.com/libretro/libretro-database) at run time.
- **Art.** Box art comes from [libretro-thumbnails](https://github.com/libretro-thumbnails) and
  hero art from [GBAdhoc-heroart](https://github.com/ShoshinFauteux/GBAdhoc-heroart), both
  fetched at run time onto the user's own PSP. None of it is in this repository or in a release.

## Our own art

All other art is ours: the GBAdhoc logo (`desktop/ui/assets/`), the app's ICON0 and PIC1
(`psp/assets/`, drawn by `psp/tools/make_app_art.py`), the XMB category glyphs
(`psp/tools/glyphs.js`), the title cards and every UI element, which are drawn in code. The
screenshots in `docs/img/` are captures of the two apps on test folders with placeholder
ROMs and drawn placeholder art.

## Images

| Component | Licence | Used for |
|---|---|---|
| **"Sony PSP" 3D model** by [Ilya Ostrovsky](https://sketchfab.com/strov) ([source](https://sketchfab.com/3d-models/sony-psp-dca89d10ec304d0cab76837750df7761)) | [CC BY 4.0](http://creativecommons.org/licenses/by/4.0/) | the README hero (`docs/img/hero.avif`, its fallback `hero.webp` and its still `hero.png`) and the Windows app's "Connect your PSP" picture (`desktop/ui/assets/psp-paper@2x.png` and `psp-night@2x.png`), both rendered with the app's screen on it. The model itself is not in this repository. |
