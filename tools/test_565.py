#!/usr/bin/env python3
"""test_565.py XMBWRAP WORKDIR -- xmbwrap --to565 against GBAdhoc's .565 format.

The expected bytes are worked out here the way GBAdhoc's tools/heroforge/raw565.py
does it (4x4 ordered dither, PSP channel order, rows at the texture stride), on
pictures that need no resampling, so the files must match byte for byte.  Also:
a box picture is fitted inside 128x128 and never padded, transparency goes to
black, a .565 of the right shape passes through, and a text file is refused.
"""
import os, struct, subprocess, sys, zlib

BAYER = [[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]


def png(path, w, h, px, alpha=False):
    n = 4 if alpha else 3
    raw = b"".join(b"\0" + bytes(c for x in range(w) for c in px(x, y)[:n]) for y in range(h))
    def ch(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
    open(path, "wb").write(b"\x89PNG\r\n\x1a\n" + ch(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6 if alpha else 2, 0, 0, 0)) +
                           ch(b"IDAT", zlib.compress(raw, 6)) + ch(b"IEND", b""))


def raw565(w, h, stride, px):
    out = bytearray(struct.pack("<4sHHHHI", b"565R", w, h, stride, 1, 0))
    for y in range(h):
        row = bytearray(stride * 2)
        for x in range(w):
            r, g, b = px(x, y)[:3]
            t = BAYER[y & 3][x & 3] - 8
            r = min(255, max(0, r + (t >> 1)))
            g = min(255, max(0, g + (t >> 2)))
            b = min(255, max(0, b + (t >> 1)))
            v = (r >> 3) | ((g >> 2) << 5) | ((b >> 3) << 11)
            row[x * 2] = v & 0xFF
            row[x * 2 + 1] = v >> 8
        out += row
    return bytes(out)


def main():
    exe, work = sys.argv[1], sys.argv[2]
    os.makedirs(work, exist_ok=True)
    fails = []

    def run(kind, src, dst):
        return subprocess.run([exe, "--to565", kind, src, dst], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode

    def check(name, ok, detail=""):
        print("  %s %s%s" % ("ok  " if ok else "FAIL", name, "" if ok else ": " + str(detail)))
        if not ok:
            fails.append(name)

    hero = lambda x, y: ((x * 255) // 479, (y * 255) // 271, (x * 7 + y * 13) & 255)
    png(work + "/hero.png", 480, 272, hero)
    check("hero: exit 0", run("hero", work + "/hero.png", work + "/hero.565") == 0)
    got = open(work + "/hero.565", "rb").read()
    check("hero: 278,544 bytes (16 + 512*272*2)", len(got) == 278544, len(got))
    check("hero: byte-identical to raw565.py's rule", got == raw565(480, 272, 512, hero))

    box = lambda x, y: ((x * 2) & 255, (y * 3) & 255, (x ^ y) & 255)
    png(work + "/box.png", 128, 96, box)
    check("box 128x96: exit 0", run("box", work + "/box.png", work + "/box.565") == 0)
    got = open(work + "/box.565", "rb").read()
    check("box 128x96: byte-identical, stride 128, not padded", got == raw565(128, 96, 128, box))

    png(work + "/tall.png", 250, 350, box)
    check("box 250x350: exit 0", run("box", work + "/tall.png", work + "/tall.565") == 0)
    w, h, st = struct.unpack("<HHH", open(work + "/tall.565", "rb").read()[4:10])
    check("box 250x350 -> 91x128 (GBAdhoc 5.0.0 takes no .565 box taller than 128)", (w, h, st) == (91, 128, 128), (w, h, st))

    png(work + "/wide.png", 1000, 300, box)
    run("hero", work + "/wide.png", work + "/wide.565")
    w, h, st = struct.unpack("<HHH", open(work + "/wide.565", "rb").read()[4:10])
    check("hero from 1000x300: covered into 480x272", (w, h, st) == (480, 272, 512), (w, h, st))

    clear = lambda x, y: (255, 255, 255, 0 if x < 64 else 255)
    png(work + "/alpha.png", 128, 128, clear, alpha=True)
    run("box", work + "/alpha.png", work + "/alpha.565")
    d = open(work + "/alpha.565", "rb").read()
    check("transparent pixels become black", d[16:18] == b"\0\0" and d[16 + 127 * 2:16 + 128 * 2] != b"\0\0")

    check("a .565 hero passes through unchanged",
          run("hero", work + "/hero.565", work + "/again.565") == 0 and
          open(work + "/again.565", "rb").read() == open(work + "/hero.565", "rb").read())
    open(work + "/login.png", "wb").write(b"<html><body>Sign in to this network</body></html>")
    check("a web page saved as .png is refused", run("box", work + "/login.png", work + "/login.565") != 0)

    print("FAILED: " + ", ".join(fails) if fails else "ok: .565 files")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
