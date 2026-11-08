#!/usr/bin/env python3
"""make_netdiag_icon.py -- netdiag/ICON0.PNG: the app's icon with "NET TEST"
in its pill instead of "XMB", so the two never look alike in the Game column.

    python3 make_netdiag_icon.py <psp/assets/ICON0.PNG> <psp/fonts/InterVariable.ttf> <out ICON0.PNG>
"""
import sys
from collections import Counter
from PIL import Image, ImageDraw, ImageFont

src, font_path, out = sys.argv[1:4]
im = Image.open(src).convert('RGBA')
w, h = im.size
# the pill's yellow: the commonest strongly yellow pixel
px = [im.getpixel((x, y)) for y in range(h) for x in range(w)]
yellow = Counter(p for p in px if p[0] > 200 and p[1] > 150 and p[2] < 80).most_common(1)[0][0]
bg = im.getpixel((2, 2))
d = ImageDraw.Draw(im)
d.rectangle((0, 42, w - 1, 73), fill=bg)
font = ImageFont.truetype(font_path, 13)
try:
    font.set_variation_by_axes([800])
except Exception:
    pass
text = 'NET TEST'
tw = d.textlength(text, font=font)
pw = int(tw) + 18
x0 = (w - pw) // 2
d.rounded_rectangle((x0, 46, x0 + pw, 68), radius=4, fill=yellow)
d.text((w / 2, 57.5), text, font=font, fill=(10, 9, 14, 255), anchor='mm')
im.convert('RGB').save(out, optimize=True)
print('wrote', out, im.size, 'pill', yellow)
