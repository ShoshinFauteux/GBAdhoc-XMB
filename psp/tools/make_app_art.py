#!/usr/bin/env python3
"""The app's own XMB art: assets/ICON0.PNG (144x80) and assets/PIC1.PNG (480x272).

    python tools/make_app_art.py          (from psp/; needs headless Chrome: CHROME=path, numpy, Pillow)

Both are the Woodblock brand's, made from assets/brand/ (README.md there) and nothing
drawn by hand: the wordmark is the real SVG, rasterised by Chrome as tools/bake_wood.py
does it.

ICON0, as the design draws it: the paper ground, the moon (56 px, centred at 72,33), the
foot of the 5.0.0 print squeezed into the lowest 26 px (multiplied onto the paper, fading
in from the top), the ink wordmark 108 px wide at (18,14), and the outline "XMB" badge
centred under it at y 54.

PIC1: the night plate with the light wordmark at nine tenths, 120 px wide, 20 px from the
right edge, standing on the dark sheet just above the banks of cloud (WORDMARK_XY below).
The design put it 18 px from the foot; in the plate as painted a bank of cloud is there and
the letters would have 2:1 against it.  Where it stands they have 12:1.
"""
import os, sys
import numpy as np
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
from bake_wood import BRAND, CROP_H, CROP_W, SS, chrome_shots, premul_down, snapped, wordmark_page   # noqa: E402

FONT = os.path.join(ROOT, 'gen', '.inst', 'Inter-800.ttf')
FONT_VAR = os.path.join(ROOT, 'fonts', 'InterVariable.ttf')
PAPER, MOON, INK = (0xEB, 0xE2, 0xCB), (0xF5, 0xEE, 0xD9), (0x25, 0x21, 0x3B)
WORDMARK_XY = (340, 162)        # PIC1: the wordmark's top left (right 20; its foot at 197, the clouds start at 204)
K = 4                           # the icon is composed at 4x and box-filtered down


def font(size):
    if os.path.exists(FONT):
        return ImageFont.truetype(FONT, size)
    f = ImageFont.truetype(FONT_VAR, size)     # Inter's variable font at weight 800
    f.set_variation_by_axes([14 if a['name'] == b'Optical size' else 800 for a in f.get_variation_axes()])
    return f


def wordmark(svg, width, scale=1):
    """the SVG's letters box, `width` px wide (times `scale`), premultiplied box filter from 8x"""
    html, w, h = wordmark_page(open(os.path.join(BRAND, svg), encoding='utf-8').read(), width)
    big = chrome_shots([(html, w, h)])[0]
    k = SS // scale
    im = premul_down(big, (w // k, h // k))
    return snapped(im) if scale == 1 else im


def badge(draw, cx, top, px, colour):
    """the outline badge: Inter 800, letter-spacing .18em, padding 2 3 2 5, a 1.5 px stroke, radius 4"""
    f = font(px * K)
    tr = px * 0.18 * K
    widths = [f.getlength(c) for c in 'XMB']
    tw = sum(widths) + tr * 3
    w, h = (1.5 + 5 + 3 + 1.5) * K + tw, (1.5 + 2 + px + 2 + 1.5) * K
    x0, y0 = cx * K - w / 2, top * K
    draw.rounded_rectangle((x0, y0, x0 + w - 1, y0 + h - 1), radius=4 * K, outline=colour, width=int(1.5 * K))
    x = x0 + 6.5 * K
    for c, cw in zip('XMB', widths):
        draw.text((x, y0 + h / 2), c, font=f, fill=colour, anchor='lm')
        x += cw + tr


def icon0():
    im = Image.new('RGB', (144 * K, 80 * K), PAPER)
    d = ImageDraw.Draw(im)
    d.ellipse((44 * K, 5 * K, 100 * K - 1, 61 * K - 1), fill=MOON)
    # the strip, 480x87 -> 144x26, multiplied onto what is there at .9, its mask transparent -> opaque at 70 %
    a = np.asarray(im).astype(np.float64)
    s = np.asarray(Image.open(os.path.join(BRAND, 'strip-day-480x87.png')).convert('RGB')
                   .resize((144 * K, 26 * K), Image.LANCZOS)).astype(np.float64)
    y0 = (80 - 26) * K
    t = (np.arange(26 * K) + 0.5) / (26 * K)
    m = (np.clip(t / 0.70, 0, 1) * 0.9)[:, None, None]
    a[y0:] = a[y0:] * (1 - m) + (a[y0:] * s / 255.0) * m
    im = Image.fromarray(np.clip(a + 0.5, 0, 255).astype(np.uint8), 'RGB')
    wm = wordmark('gbadhoc-logo-ink.svg', 108, K)
    im.paste(wm, (18 * K, 14 * K), wm)
    badge(ImageDraw.Draw(im), 72, 54, 10, INK)
    a = np.asarray(im).astype(np.float64).reshape(80, K, 144, K, 3).mean(axis=(1, 3))
    return Image.fromarray(np.clip(a + 0.5, 0, 255).astype(np.uint8), 'RGB')


def pic1():
    im = Image.open(os.path.join(BRAND, 'pic1-night-480x272.png')).convert('RGB')
    wm = wordmark('gbadhoc-logo-dark.svg', 120)
    wm.putalpha(wm.getchannel('A').point(lambda v: int(v * 0.9 + 0.5)))
    im.paste(wm, WORDMARK_XY, wm)
    return im


def main():
    out = os.path.join(ROOT, 'assets')
    icon0().save(os.path.join(out, 'ICON0.PNG'), optimize=True)
    pic1().save(os.path.join(out, 'PIC1.PNG'), optimize=True)
    print('assets/ICON0.PNG, assets/PIC1.PNG')


if __name__ == '__main__':
    main()
