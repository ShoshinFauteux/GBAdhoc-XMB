#!/usr/bin/env python3
"""mkicon.py OUT.ico [PREVIEW.png] -- the app icon, drawn in code (no image files).

The Woodblock mark: a paper square (#ebe2cb, corners rounded by 20 %), the moon as a
disc (#f8f2df, 58 % wide, at 21 % / 13 %), an ink band (#2b2649) from 64 % to 91 % of
the height, and the GBAdhoc logo's seven-colour rule along the last 9 %.  The rule stands
in for the wordmark, which cannot be read at 16 px.  Every size from 16 to 256 is drawn
from the same description, 4x4 supersampled, so small sizes are not a scaled-down picture.

PREVIEW.png (optional): every size side by side on a dark and on a light ground."""
import struct
import sys
import zlib

PAPER = (0xeb, 0xe2, 0xcb)
MOON = (0xf8, 0xf2, 0xdf)
INK = (0x2b, 0x26, 0x49)
# the logo's rule, left to right, with each colour's share of the width
RULE = [((0x8f, 0x80, 0xff), 5), ((0x9b, 0xbc, 0x0f), 5), ((0xe8, 0x38, 0x6d), 1), ((0xf5, 0xc5, 0x18), 1),
        ((0x7d, 0xcb, 0x2f), 1), ((0x1f, 0xb8, 0xb0), 1), ((0x7b, 0x4f, 0xd8), 1)]
SIZES = [16, 20, 24, 32, 40, 48, 64, 128, 256]
SS = 4


def colour_at(u, v):
    """the colour at (u, v) in 0..1, or None outside the rounded plate"""
    r = 0.20
    cx = min(max(u, r), 1 - r)
    cy = min(max(v, r), 1 - r)
    if (u - cx) ** 2 + (v - cy) ** 2 > r * r:
        return None
    if v >= 0.91:
        acc, tot = 0.0, float(sum(w for _, w in RULE))
        for col, w in RULE:
            acc += w / tot
            if u <= acc:
                return col
        return RULE[-1][0]
    if v >= 0.64:
        return INK
    if (u - 0.50) ** 2 + (v - 0.42) ** 2 <= 0.29 ** 2:      # 58 % wide at (21 %, 13 %)
        return MOON
    return PAPER


def draw(n):
    px = []
    for y in range(n):
        row = []
        for x in range(n):
            r = g = b = hit = 0
            for sy in range(SS):
                for sx in range(SS):
                    c = colour_at((x + (sx + .5) / SS) / n, (y + (sy + .5) / SS) / n)
                    if c:
                        r += c[0]; g += c[1]; b += c[2]; hit += 1
            row.append((r // hit, g // hit, b // hit, 255 * hit // (SS * SS)) if hit else (0, 0, 0, 0))
        px.append(row)
    return px


def png(px):
    h, w = len(px), len(px[0])
    raw = b"".join(b"\0" + bytes(c for p in row for c in p) for row in px)

    def ch(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
    return (b"\x89PNG\r\n\x1a\n" + ch(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)) +
            ch(b"IDAT", zlib.compress(raw, 9)) + ch(b"IEND", b""))


def preview(imgs):
    """every size on a dark half and a light half"""
    pad, w = 12, sum(SIZES) + 12 * (len(SIZES) + 1)
    h = 2 * (256 + 2 * pad)
    out = [[(0x20, 0x20, 0x24, 255) if y < h // 2 else (0xf3, 0xf3, 0xf3, 255) for _ in range(w)] for y in range(h)]
    for half in range(2):
        x0 = pad
        for n, px in zip(SIZES, imgs):
            y0 = half * (h // 2) + pad + 256 - n
            for y in range(n):
                for x in range(n):
                    r, g, b, a = px[y][x]
                    br, bg, bb, _ = out[y0 + y][x0 + x]
                    out[y0 + y][x0 + x] = ((r * a + br * (255 - a)) // 255, (g * a + bg * (255 - a)) // 255, (b * a + bb * (255 - a)) // 255, 255)
            x0 += n + pad
    return png(out)


imgs = [draw(s) for s in SIZES]
data = [png(i) for i in imgs]
hdr = struct.pack("<HHH", 0, 1, len(SIZES))
off = 6 + 16 * len(SIZES)
dirs = b""
for s, d in zip(SIZES, data):
    dirs += struct.pack("<BBBBHHII", s % 256, s % 256, 0, 0, 1, 32, len(d), off)
    off += len(d)
open(sys.argv[1], "wb").write(hdr + dirs + b"".join(data))
print("icon:", sys.argv[1], "sizes", SIZES)
if len(sys.argv) > 2:
    open(sys.argv[2], "wb").write(preview(imgs))
    print("preview:", sys.argv[2])
