# The Woodblock brand's sources (PSP app)

Everything the PSP app shows of the brand is made from these files by scripts in
`psp/tools/`. Nothing here is drawn by hand, and the wordmark is never redrawn: it is
rasterised from its SVG.

| File | What it is | Used by |
|---|---|---|
| `gbadhoc-logo-dark.svg` | The GBAdhoc wordmark for dark grounds (letters `#ECEAE4`), as on the GBAdhoc site | `bake_wood.py` (the Night theme), `make_app_art.py` (the app's PIC1) |
| `gbadhoc-logo-ink.svg` | The same wordmark for paper: the same file with the letters' fill `#25213B`, as the GBAdhoc 5.0.0 print shows it | `bake_wood.py` (the Woodblock theme), `make_app_art.py` (the app's ICON0) |
| `strip-day-480x87.png` | The band of ridges and cloud of the woodblock plates, by day, at the PSP's size | `bake_wood.py` (start-up, the empty library), `make_app_art.py` (the ICON0's foot) |
| `strip-night-480x87.png` | The same drawing by night, so the two themes swap without a jump | `bake_wood.py` |
| `pic1-night-480x272.png` | The full plate by night: the dark sheet, the ridges and the banks of cloud along its foot, dark where the XMB draws its own text and icons | `bake_wood.py` (the PIC1 of an entry whose game has no hero art, and the app's preview of it), `make_app_art.py` (the app's PIC1) |

The three pictures are cut from the plates' masters, which are painted at their native
resolution and are too large to keep here: `python tools/plates_from_masters.py <masters dir>`
brings them down to the PSP's size in one Lanczos step (nothing is enlarged or blurred), so
the paper grain and the keylines arrive as texture. The pictures here were cut on 2026-12-02
from the masters painted at 13:54 that day, the ones the plates' README describes (md5
`6270c86b…` window-night-3840, `4bbcfa38…` hero-night-5120, `21b2fe92…` hero-day-5120); if
the masters are painted again, run the three scripts again.

What the scripts write:

- `python tools/bake_wood.py` writes `psp/gen/xmb_wood.h` (the wordmark at 60 and 204 px, the
  two strips with their top faded into each theme's ground, the night plate in 256 colours for
  the app's own preview) and `psp/gen/xmb_plate.h` (the night plate as the 256-colour PNG an
  entry gets).
- `python tools/make_app_art.py` writes `psp/assets/ICON0.PNG` and `psp/assets/PIC1.PNG`, the
  app's own XMB art.
- `python tools/bake_fonts.py` bakes the faces, Shippori Mincho among them
  (`psp/fonts/ShipporiMincho-ExtraBold-latin.ttf`).

All three need Pillow; the first two also need numpy, the `websocket-client` module and a
Chrome to rasterise the SVG (`CHROME=<path to chrome>`). The generated headers and the two
PNGs are committed, so building the app needs none of this.
