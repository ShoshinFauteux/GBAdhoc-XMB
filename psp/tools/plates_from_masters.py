#!/usr/bin/env python3
"""The PSP's woodblock pictures from the plates' masters.

    python tools/plates_from_masters.py <masters dir>          (from psp/; needs Pillow)

<masters dir> holds the woodblock plates painted at their native resolution (the GBAdhoc
project's `woodblock-plates/masters`).  They are not in this repository (6 to 8 MB each);
what is made from them is, in assets/brand/:

    pic1-night-480x272.png    from window-night-3840.png, the full-window plate (the sheet,
                              the ridges and the banks of cloud along its foot, at night):
                              the PIC1 of an entry whose game has no hero art, and of the app
    strip-day-480x87.png      from hero-day-5120.png and hero-night-5120.png, the band of
    strip-night-480x87.png    ridges and cloud: the strip on the start screen and on an
                              empty library, by day and by night (the same drawing, so the
                              two themes swap without a jump)

Each picture is brought down in one step with a Lanczos filter, never enlarged and never
blurred first, so the grain and the keylines arrive as texture.  The plate: 3840x2160 to
484x272, the 2 columns over at each side cut.  The strip: 3840 px of the band's 5120
(from x 1280: 1920 drawing units across the screen, the scale the design's mockup drew its
strip at) to 480x150, of which the lowest 87 rows.  Then run bake_wood.py and
make_app_art.py.
"""
import os, sys
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
BRAND = os.path.join(os.path.dirname(HERE), 'assets', 'brand')
Image.MAX_IMAGE_PIXELS = None
STRIP_X = 1280          # where in the 5120 px band the screen's 3840 px start


def plate(path):
    im = Image.open(path).convert('RGB')
    assert im.size == (3840, 2160), f'{path}: 3840x2160 wanted, not {im.size}'
    return im.resize((484, 272), Image.LANCZOS).crop((2, 0, 482, 272))


def strip(path):
    im = Image.open(path).convert('RGB')
    assert im.size == (5120, 1200), f'{path}: 5120x1200 wanted, not {im.size}'
    return im.crop((STRIP_X, 0, STRIP_X + 3840, 1200)).resize((480, 150), Image.LANCZOS).crop((0, 63, 480, 150))


def main():
    m = sys.argv[1]
    plate(os.path.join(m, 'window-night-3840.png')).save(os.path.join(BRAND, 'pic1-night-480x272.png'), optimize=True)
    strip(os.path.join(m, 'hero-night-5120.png')).save(os.path.join(BRAND, 'strip-night-480x87.png'), optimize=True)
    strip(os.path.join(m, 'hero-day-5120.png')).save(os.path.join(BRAND, 'strip-day-480x87.png'), optimize=True)
    for n in ('pic1-night-480x272.png', 'strip-night-480x87.png', 'strip-day-480x87.png'):
        print(n, os.path.getsize(os.path.join(BRAND, n)), 'bytes')


if __name__ == '__main__':
    main()
