#!/usr/bin/env python3
"""mkclouds.py MASTERS_DIR -- the Woodblock theme's cloud band, from the GBAdhoc woodblock plates.

    python -I desktop/mkclouds.py <builds>/woodblock-plates/masters

Reads window-day-3840.png and window-night-3840.png (the full-window plates, 3840x2160, painted
at that size: nothing in them was ever enlarged) and writes the lowest 756 rows of each, where
the ridges and the clouds are, as desktop/ui/assets/clouds-day.jpg and clouds-night.jpg
(3840x756, JPEG quality 92, 4:4:4).  The rows above are plain paper in the app's own ground
colour, which the app draws itself.  Nothing is resized: the app shows the band across the
window's width, so it is drawn at or under its own size on any window up to 3840 pixels wide.
Needs Pillow (a development tool only; the build does not run this)."""
import hashlib
import os
import sys

from PIL import Image

Image.MAX_IMAGE_PIXELS = None
src = sys.argv[1]
out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "ui", "assets")
ROWS = 756
for name in ("day", "night"):
    p = os.path.join(src, "window-%s-3840.png" % name)
    im = Image.open(p).convert("RGB")
    if im.size != (3840, 2160):
        sys.exit("%s is %dx%d, not 3840x2160" % (p, im.width, im.height))
    band = im.crop((0, im.height - ROWS, im.width, im.height))
    o = os.path.join(out, "clouds-%s.jpg" % name)
    band.save(o, "JPEG", quality=92, optimize=True, subsampling=0)
    print("%s  <- %s  sha256 %s  -> %dx%d, %d KB" % (os.path.basename(o), os.path.basename(p),
          hashlib.sha256(open(p, "rb").read()).hexdigest()[:16], band.width, band.height, os.path.getsize(o) // 1024))
