#!/usr/bin/env python3
"""check_565.py hero|box FILE [FILE ...] -- would GBAdhoc 5.0.0 load this .565?

The tests of GBAdhoc 5.0.0's own loader (psp/ui_psp.c, art_load_565), for the
texture each kind is loaded into: a hero into the 512-texel hero texture
(480x272 expected), box art into the list's 128-texel one.  The loader refuses
a width or a HEIGHT over the texture's stride, so box art over 128 rows never
loads there, although the list's box is 128x176.  Exit 0 = every file loads.
"""
import struct, sys


def check(kind, path):
    d = open(path, 'rb').read()
    if len(d) < 16:
        return 'shorter than its header'
    magic, w, h, fstride, flags, _ = struct.unpack('<4sHHHHI', d[:16])
    stride = 512 if kind == 'hero' else 128
    if magic != b'565R':
        return 'no 565R magic'
    if w <= 0 or h <= 0 or w > stride or h > stride or fstride < w or fstride > stride:
        return '%dx%d stride %d does not fit a %d-texel texture' % (w, h, fstride, stride)
    if len(d) != 16 + fstride * h * 2:
        return '%d bytes, %d expected' % (len(d), 16 + fstride * h * 2)
    if kind == 'hero' and (w, h, fstride) != (480, 272, 512):
        return 'a hero is 480x272 at stride 512, this is %dx%d at %d' % (w, h, fstride)
    return None


def main():
    kind, bad = sys.argv[1], 0
    for p in sys.argv[2:]:
        why = check(kind, p)
        if why:
            print('FAIL: %s: %s' % (p, why))
            bad = 1
    return bad


if __name__ == '__main__':
    sys.exit(main())
