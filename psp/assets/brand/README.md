# The Woodblock brand's sources (PSP app)

Everything the PSP app shows of the brand is made from these files by scripts in
`psp/tools/`. Nothing here is drawn by hand, and the wordmark is never redrawn: it is
rasterised from its SVG.

| File | What it is | Used by |
|---|---|---|
| `gbadhoc-logo-dark.svg` | The GBAdhoc wordmark for dark grounds (letters `#ECEAE4`), as on the GBAdhoc site | `bake_wood.py` (the Night theme), `make_app_art.py` (the app's PIC1) |
| `gbadhoc-logo-ink.svg` | The same wordmark for paper: the same file with the letters' fill `#25213B`, as the GBAdhoc 5.0.0 print shows it | `bake_wood.py` (the Woodblock theme), `make_app_art.py` (the app's ICON0) |
| `strip-day-480x87.png` | The foot of the GBAdhoc 5.0.0 woodblock print (the mountains and the cloud), 480x87 | `bake_wood.py` (start-up, the empty library), `make_app_art.py` (the ICON0's foot) |
| `strip-night-480x87.png` | The same strip at dusk: the print itself, graded dark (its paper grain and keylines kept), so the two themes swap without a jump | `bake_wood.py` |
| `pic1-night-480x272.png` | The print's valley at dusk, graded the same way: the moon over the ridges, banks of cloud | `bake_wood.py` (the PIC1 of an entry whose game has no hero art, and the app's preview of it), `make_app_art.py` (the app's PIC1) |

The two dusk pictures are the design mockup's own (the 5.0.0 stills through one colour grade).
Plates painted for night at the PSP's size replace them file for file: put the new
`strip-night-480x87.png` and `pic1-night-480x272.png` here and run the two scripts below.

What the scripts write:

- `python tools/bake_wood.py` writes `psp/gen/xmb_wood.h` (the wordmark at 60 and 204 px, the
  two strips blended with each theme's ground) and `psp/gen/xmb_plate.h` (the night plate, as
  the PNG an entry gets).
- `python tools/make_app_art.py` writes `psp/assets/ICON0.PNG` and `psp/assets/PIC1.PNG`, the
  app's own XMB art.
- `python tools/bake_fonts.py` bakes the faces, Shippori Mincho among them
  (`psp/fonts/ShipporiMincho-ExtraBold-latin.ttf`).

All three need Pillow; the first two also need numpy, the `websocket-client` module and a
Chrome to rasterise the SVG (`CHROME=<path to chrome>`). The generated headers and the two
PNGs are committed, so building the app needs none of this.
