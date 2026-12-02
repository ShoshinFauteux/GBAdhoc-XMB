#!/usr/bin/env python3
"""Bake the Woodblock themes' fixed art into gen/xmb_wood.h.

    python tools/bake_wood.py          (from psp/; needs headless Chrome: CHROME=path, numpy, Pillow)

Everything comes from assets/brand/ (README.md there says where each file is from):

- The GBAdhoc wordmark, from the real SVGs (never redrawn): gbadhoc-logo-ink.svg for paper,
  gbadhoc-logo-dark.svg for the night ground; the two files differ in the letters' fill
  and nothing else.  Rasterised by headless Chrome at 8x and box-filtered down in
  premultiplied alpha, cropped to the letters' own box (the SVG's 364x107 at 38,38: the
  brand's `.wm` crop), at the two sizes the screens draw it: 60 px wide (the top bar) and
  204 px wide (start-up).  The rule under the letters is snapped to whole pixel rows
  (tools/snap_rule.py says why).
  It is stored as the SVG paints it, in two layers: the letters as 8-bit coverage (the
  screen tints them with the SVG's own fill, ink or light: one picture serves both
  themes) and, over them, the arc and the rule in their colours, 8888 (only the two small
  boxes they fill are stored, each with where it goes).  A whole wordmark has far more
  than 256 colours-with-alpha, so a palette would change its edges; layers are exact.
  The baker draws the SVG whole as well and stops if the layers, put together, differ
  from it by more than a rounding step.
- The mountain strip, 480x87: the foot of the woodblock plate, by day and by night
  (tools/plates_from_masters.py).  Its top fades out into the theme's flat ground here, as
  the design's CSS mask does (transparent, half at 30 %, whole from 62 %), so the GE draws
  an opaque quad and blends nothing.

- The night plate, 480x272: the PIC1 an entry gets when its game has no hero art.  Kept as
  the PNG it is written as (it goes into the entry's EBOOT byte for byte), in a header of
  its own, gen/xmb_plate.h; and once more as a 256-colour picture for the app's own XMB
  preview, which then needs no decoded copy of it in the heap.

Wordmarks and strips are GU_PSM_T8 with a 256-colour CLUT each (a quarter of the bytes of
8888).  The strip is quantised with a light ordered dither (the print's own paper grain does
most of the work: grain and keylines are kept as texture, nothing is blurred), and its
ground colour is one exact palette entry, so its top edge cannot show against the screen.
Only the rows used are stored (the GE is told the next power-of-two height and never
samples past the picture; one more row pads the bilinear neighbour).
"""
import base64, io, json, os, socket, subprocess, sys, tempfile, time, urllib.request
import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
BRAND = os.path.join(ROOT, 'assets', 'brand')
OUT = os.path.join(ROOT, 'gen', 'xmb_wood.h')
CHROME = os.environ.get('CHROME', 'chrome')
SS = 8                                     # supersampling of the wordmark
# the letters' box inside the SVG's 440x160 view box
VB_W, VB_H, CROP_X, CROP_Y, CROP_W, CROP_H = 440, 160, 38, 38, 364, 107
GROUND = {'day': (0xEB, 0xE2, 0xCB), 'night': (0x0E, 0x0E, 0x13)}      # theme.c app_bg


def chrome_shots(pages):
    """[(html, w, h)] -> [RGBA Image], on a transparent page, by headless Chrome (CDP)."""
    import websocket
    s = socket.socket(); s.bind(('127.0.0.1', 0)); port = s.getsockname()[1]; s.close()
    prof = tempfile.mkdtemp(prefix='bake-wood-')
    ch = subprocess.Popen([CHROME, '--headless=new', f'--remote-debugging-port={port}',
                           f'--user-data-dir={os.path.abspath(prof)}', '--no-first-run', 'about:blank'],
                          stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        for _ in range(100):
            try:
                tabs = json.load(urllib.request.urlopen(f'http://127.0.0.1:{port}/json')); break
            except Exception:
                time.sleep(0.2)
        ws = websocket.create_connection([t for t in tabs if t['type'] == 'page'][0]['webSocketDebuggerUrl'],
                                         suppress_origin=True)
        n = [0]

        def call(method, **p):
            n[0] += 1
            ws.send(json.dumps({'id': n[0], 'method': method, 'params': p}))
            while True:
                r = json.loads(ws.recv())
                if r.get('id') == n[0]:
                    return r.get('result', {})
        call('Emulation.setDefaultBackgroundColorOverride', color={'r': 0, 'g': 0, 'b': 0, 'a': 0})
        out = []
        for html, w, h in pages:
            call('Emulation.setDeviceMetricsOverride', width=w, height=h, deviceScaleFactor=1, mobile=False)
            call('Page.navigate', url='data:text/html;base64,' + base64.b64encode(html.encode()).decode())
            time.sleep(0.6)
            img = call('Page.captureScreenshot', format='png', clip={'x': 0, 'y': 0, 'width': w, 'height': h, 'scale': 1})
            out.append(Image.open(io.BytesIO(base64.b64decode(img['data']))).convert('RGBA'))
        return out
    finally:
        ch.terminate()


def wordmark_page(svg_text, width):
    """the SVG cropped to its letters, `width` px wide, drawn SS times larger"""
    svg = base64.b64encode(svg_text.encode('utf-8')).decode()
    k = width * SS / CROP_W
    w, h = width * SS, int(round(CROP_H * k))
    html = (f'<html><body style="margin:0;background:transparent;overflow:hidden">'
            f'<img src="data:image/svg+xml;base64,{svg}" style="position:absolute;left:{-CROP_X * k}px;'
            f'top:{-CROP_Y * k}px;width:{VB_W * k}px;height:{VB_H * k}px"></body></html>')
    return html, w, h


def premul_down(im, size):
    a = np.asarray(im.convert('RGBA')).astype(np.float64)
    a[..., :3] *= a[..., 3:4] / 255.0
    sy, sx = a.shape[0] // size[1], a.shape[1] // size[0]
    a = a[:size[1] * sy, :size[0] * sx].reshape(size[1], sy, size[0], sx, 4).mean(axis=(1, 3))
    al = a[..., 3:4]
    rgb = np.where(al > 0, a[..., :3] * 255.0 / np.maximum(al, 1e-9), 0)
    return Image.fromarray(np.clip(np.concatenate([rgb, al], axis=2) + 0.5, 0, 255).astype(np.uint8), 'RGBA')


def snapped(im):
    sys.path.insert(0, HERE)
    from snap_rule import snap
    w, h = im.size
    px = [[im.getpixel((x, y)) for x in range(w)] for y in range(h)]
    snap(px, w, h)
    for y in range(h):
        for x in range(w):
            im.putpixel((x, y), tuple(px[y][x]))
    return im


def svg_fill(svg):
    """the letters' fill, from the file: the rect that the letter mask cuts"""
    import re
    m = re.search(r'<rect[^>]*fill="#([0-9A-Fa-f]{6})"[^>]*mask="url\(#wm\)"', svg)
    return tuple(int(m.group(1)[i:i + 2], 16) for i in (0, 2, 4))


def wordmark_layers(svg_path, width):
    """(whole, letters, colours): the SVG, its letters alone, and what it paints over them"""
    import re
    svg = open(svg_path, encoding='utf-8').read()
    letters = re.sub(r'<path[^>]*/>', '', svg)
    letters = re.sub(r'<rect(?![^>]*mask=)[^>]*/>', '', letters)
    colours = re.sub(r'<rect[^>]*mask="url\(#wm\)"[^>]*/>', '', svg)
    assert letters != svg and colours != svg and '<path' not in letters and 'mask="url(#wm)"' not in colours
    out = []
    for s in (svg, letters, colours):
        html, w, h = wordmark_page(s, width)
        out.append(premul_down(chrome_shots([(html, w, h)])[0], (width, h // SS)))
    return out[0], out[1], snapped(out[2])


def over(dst, src):
    """src over dst, both float RGBA 0..255, straight alpha"""
    sa, da = src[..., 3:4] / 255.0, dst[..., 3:4] / 255.0
    oa = sa + da * (1 - sa)
    rgb = np.where(oa > 0, (src[..., :3] * sa + dst[..., :3] * da * (1 - sa)) / np.maximum(oa, 1e-9), 0)
    return np.concatenate([rgb, oa * 255.0], axis=2)


def palette_rgba(im):
    """RGBA -> (index image, 256 RGBA entries).  Exact when the picture has 256 colours or
    fewer; else k-means in premultiplied space (the wordmark's anti-aliased edges)."""
    a = np.asarray(im).reshape(-1, 4)
    a = np.where(a[:, 3:4] == 0, 0, a)                      # one transparent colour
    uniq, inv = np.unique(a, axis=0, return_inverse=True)
    inv = inv.reshape(-1)
    if len(uniq) <= 256:
        pal = np.zeros((256, 4), np.uint8); pal[:len(uniq)] = uniq
        return inv.reshape(im.size[1], im.size[0]).astype(np.uint8), pal, 0
    u = uniq.astype(np.float64)
    pm = np.concatenate([u[:, :3] * u[:, 3:4] / 255.0, u[:, 3:4]], axis=1)
    cnt = np.bincount(inv, minlength=len(uniq)).astype(np.float64)
    rng = np.random.default_rng(1)
    # start from the most used colours, then Lloyd's iterations
    c = pm[np.argsort(-cnt)[:256]].copy()
    for _ in range(40):
        d = ((pm[:, None, :] - c[None, :, :]) ** 2).sum(axis=2)
        lab = d.argmin(axis=1)
        for k in range(256):
            m = lab == k
            if m.any():
                c[k] = (pm[m] * cnt[m, None]).sum(axis=0) / cnt[m].sum()
            else:
                c[k] = pm[rng.integers(len(pm))]
    d = ((pm[:, None, :] - c[None, :, :]) ** 2).sum(axis=2)
    lab = d.argmin(axis=1)
    err = float(np.abs(pm - c[lab]).max())
    al = c[:, 3:4]
    rgb = np.where(al > 0.5, c[:, :3] * 255.0 / np.maximum(al, 1e-9), 0)
    pal = np.clip(np.concatenate([rgb, al], axis=1) + 0.5, 0, 255).astype(np.uint8)
    return lab[inv].reshape(im.size[1], im.size[0]).astype(np.uint8), pal, err


def strip_over_ground(path, mode):
    """the strip as the screen shows it: its top faded out into the theme's flat ground"""
    s = np.asarray(Image.open(path).convert('RGB')).astype(np.float64)
    h = s.shape[0]
    g = np.array(GROUND[mode], np.float64)
    blend = s        # the plate's sheet is the theme's ground already: it is laid on as it is
    # mask: linear-gradient(180deg, transparent 0%, rgba(0,0,0,.5) 30%, #000 62%)
    t = (np.arange(h) + 0.5) / h
    m = np.where(t < 0.30, 0.5 * t / 0.30, np.where(t < 0.62, 0.5 + 0.5 * (t - 0.30) / 0.32, 1.0))
    m[0] = 0.0                                                        # the top row IS the ground
    return blend * m[:, None, None] + g * (1 - m[:, None, None]), g


BAYER = np.array([[0, 32, 8, 40, 2, 34, 10, 42], [48, 16, 56, 24, 50, 18, 58, 26], [12, 44, 4, 36, 14, 46, 6, 38],
                  [60, 28, 52, 20, 62, 30, 54, 22], [3, 35, 11, 43, 1, 33, 9, 41], [51, 19, 59, 27, 49, 17, 57, 25],
                  [15, 47, 7, 39, 13, 45, 5, 37], [63, 31, 55, 23, 61, 29, 53, 21]], np.float64) / 64.0 - 0.5


def palette_dithered(rgb, ground):
    """float RGB -> (index image, 256 opaque entries): entry 0 is the ground exactly; the
    rest a median cut of the picture; ordered (Bayer 8x8) dither between neighbours."""
    h, w, _ = rgb.shape
    q = Image.fromarray(np.clip(rgb + 0.5, 0, 255).astype(np.uint8), 'RGB').quantize(255, method=Image.Quantize.MEDIANCUT,
                                                                                    dither=Image.Dither.NONE)
    p = np.array(q.getpalette()[:255 * 3], np.float64).reshape(-1, 3)
    pal = np.concatenate([np.array([ground]), p], axis=0)
    # a light dither: the prints have their own grain, which hides the palette's steps; more
    # than this lays a weave over the paper that the print does not have
    amp = 2.0
    d = rgb + BAYER[np.arange(h)[:, None] % 8, np.arange(w)[None, :] % 8][..., None] * amp
    flat = d.reshape(-1, 3)
    idx = np.empty(len(flat), np.uint8)
    for i in range(0, len(flat), 4096):
        c = flat[i:i + 4096]
        idx[i:i + 4096] = ((c[:, None, :] - pal[None, :, :]) ** 2).sum(axis=2).argmin(axis=1)
    idx = idx.reshape(h, w)
    idx[(np.abs(rgb - np.asarray(ground, np.float64)).max(axis=2) < 0.5)] = 0   # untouched ground stays the ground

    out = np.concatenate([np.clip(pal + 0.5, 0, 255).astype(np.uint8), np.full((256, 1), 255, np.uint8)], axis=1)
    return idx, out


def pow2(n):
    p = 8
    while p < n:
        p *= 2
    return p


def boxes(im):
    """the parts of an RGBA picture that have anything in them: runs of rows, each cut to
    its columns -> [(x, y, part)]"""
    a = np.asarray(im)[..., 3]
    rows = a.any(axis=1)
    out, y = [], 0
    while y < len(rows):
        if not rows[y]:
            y += 1
            continue
        y1 = y
        while y1 < len(rows) and rows[y1]:
            y1 += 1
        cols = np.nonzero(a[y:y1].any(axis=0))[0]
        out.append((int(cols[0]), y, im.crop((int(cols[0]), y, int(cols[-1]) + 1, y1))))
        y = y1
    return out


def emit_rgba(o, name, im, at=(0, 0)):
    """8888, rows of the next power of two, only the rows used (+1)"""
    a = np.asarray(im.convert('RGBA'))
    h, w = a.shape[:2]
    tw, th = pow2(w), pow2(h + 1)
    buf = np.zeros((h + 1, tw, 4), np.uint8)
    buf[:h, :w] = np.where(a[..., 3:4] == 0, 0, a)
    words = buf.reshape(-1, 4).astype(np.uint32)
    words = words[:, 0] | words[:, 1] << 8 | words[:, 2] << 16 | words[:, 3] << 24
    o.write(f'/* {name}: {w}x{h}, 8888 rows of {tw} (GE: {tw}x{th}), {len(words) * 4} bytes */\n')
    o.write(f'static const unsigned int __attribute__((aligned(16))) xwood_{name}[{len(words)}] = {{\n')
    for i in range(0, len(words), 12):
        o.write('  ' + ','.join(f'0x{int(x):08x}u' for x in words[i:i + 12]) + ',\n')
    o.write('};\n')
    return (name, w, h, tw, th, len(words) * 4, '0', 1, at[0], at[1], 0)


def emit(o, name, idx, pal):
    """pal None: 8-bit coverage, tinted when drawn; else a picture with its own 256 colours"""
    h, w = idx.shape
    tw, th = pow2(w), pow2(h + 1)
    buf = np.zeros((h + 1, tw), np.uint8)
    buf[:h, :w] = idx
    raw = buf.tobytes()
    o.write(f'/* {name}: {w}x{h}, T8 rows of {tw} (GE: {tw}x{th}), {len(raw)} bytes'
            + (' + 1 KiB of colours' if pal is not None else ', coverage') + ' */\n')
    o.write(f'static const unsigned char __attribute__((aligned(16))) xwood_{name}[{len(raw)}] = {{\n')
    for i in range(0, len(raw), 32):
        o.write('  ' + ','.join(str(x) for x in raw[i:i + 32]) + ',\n')
    o.write('};\n')
    if pal is None:
        return (name, w, h, tw, th, len(raw), '0', 0, 0, 0, 0)
    words = [int(r) | int(g) << 8 | int(b) << 16 | int(a) << 24 for r, g, b, a in pal]
    o.write(f'static const unsigned int __attribute__((aligned(16))) xwood_{name}_clut[256] = {{\n')
    for i in range(0, 256, 8):
        o.write('  ' + ','.join(f'0x{x:08x}u' for x in words[i:i + 8]) + ',\n')
    o.write('};\n')
    return (name, w, h, tw, th, len(raw) + 1024, f'xwood_{name}_clut', 0, 0, 0, 0)


def main():
    o = io.StringIO()
    o.write('/* generated by tools/bake_wood.py from assets/brand/ -- do not edit */\n#ifndef XMB_WOOD_H\n#define XMB_WOOD_H\n\n')
    o.write('/* px: T8 (coverage when clut is 0, else those 256 colours), or 8888 when rgba.\n'
            ' * A wordmark is its letters (coverage) and the `parts` pictures after it in the table,\n'
            ' * each drawn at (ox, oy) from the letters\' top left. */\n')
    o.write('typedef struct { const void *px; const unsigned int *clut; int w, h, tw, th, rgba, ox, oy, parts; } xwood;\n\n')
    meta = []
    fills = {}
    for size, width in (('top', 60), ('boot', 204)):
        first = None
        for tone, svg in (('ink', 'gbadhoc-logo-ink.svg'), ('light', 'gbadhoc-logo-dark.svg')):
            fill = fills[tone] = svg_fill(open(os.path.join(BRAND, svg), encoding='utf-8').read())
            whole, letters, colours = wordmark_layers(os.path.join(BRAND, svg), width)
            cov = np.asarray(letters)[..., 3]
            col = np.asarray(colours)
            # what the screen will show: the tinted coverage, the colours over it
            lay = np.concatenate([np.broadcast_to(np.array(fill, np.float64), cov.shape + (3,)), cov[..., None].astype(np.float64)], axis=2)
            got = over(lay, col.astype(np.float64))
            want = np.asarray(snapped(whole.copy())).astype(np.float64)
            a = lambda x: np.concatenate([x[..., :3] * x[..., 3:4] / 255.0, x[..., 3:4]], axis=2)
            diff = float(np.abs(a(got) - a(want)).max())
            print(f'wordmark {width} px, {tone}: {whole.size[0]}x{whole.size[1]}, layers vs the SVG drawn whole: {diff:.2f} of 255')
            assert diff <= 2.0, 'the two layers do not add up to the wordmark'
            if first is None:
                first = (cov, col)
                parts = boxes(colours)
                # put back together, the boxes are the layer
                back = Image.new('RGBA', colours.size, (0, 0, 0, 0))
                for x, y, p in parts:
                    back.paste(p, (x, y))
                assert np.array_equal(np.where(np.asarray(back)[..., 3:4] == 0, 0, np.asarray(back)),
                                      np.where(col[..., 3:4] == 0, 0, col))
                m = emit(o, f'mark_{size}', cov, None)
                meta.append(m[:10] + (len(parts),))
                for i, (x, y, p) in enumerate(parts):
                    meta.append(emit_rgba(o, f'mark_{size}_part{i}', p, (x, y)))
            else:
                # both files: the same letters, the same arc and rule
                assert np.array_equal(first[0], cov) and np.array_equal(first[1], col), 'the two SVGs differ in more than the fill'
            if len(sys.argv) > 1:
                Image.fromarray(np.clip(got + 0.5, 0, 255).astype(np.uint8), 'RGBA').save(os.path.join(sys.argv[1], f'mark_{size}_{tone}.png'))
    o.write('/* the letters\' fill, from the two SVGs */\n')
    o.write('#define XWOOD_MARK_INK 0xFF%02X%02X%02Xu\n#define XWOOD_MARK_LIGHT 0xFF%02X%02X%02Xu\n\n' % (fills['ink'] + fills['light']))
    # the night plate as the screens show it (the XMB preview of a game with no hero art): 256
    # colours, dithered, so the preview needs no 522 KB decoded copy of the PNG in the heap
    plate = np.asarray(Image.open(os.path.join(BRAND, 'pic1-night-480x272.png')).convert('RGB')).astype(np.float64)
    idx, pal = palette_dithered(plate, plate[0, 0])
    plate_idx, plate_pal = idx, pal
    meta.append(emit(o, 'plate', idx, pal))
    print(f'plate: 256 colours, dithered; mean error {np.abs(pal[idx][..., :3].astype(np.float64) - plate).mean():.2f}')
    if len(sys.argv) > 1:
        Image.fromarray(pal[idx][..., :3], 'RGB').save(os.path.join(sys.argv[1], 'plate.png'))
    for mode, f in (('day', 'strip-day-480x87.png'), ('night', 'strip-night-480x87.png')):
        rgb, g = strip_over_ground(os.path.join(BRAND, f), mode)
        idx, pal = palette_dithered(rgb, g)
        meta.append(emit(o, f'strip_{mode}', idx, pal))
        err = np.abs(pal[idx][..., :3].astype(np.float64) - rgb)
        print(f'strip {mode}: 256 colours, dithered; mean error {err.mean():.2f}, top row is the ground: {bool((idx[0] == 0).all())}')
        if len(sys.argv) > 1:
            Image.fromarray(pal[idx][..., :3], 'RGB').save(os.path.join(sys.argv[1], f'strip_{mode}.png'))
    o.write('\nenum {\n' + ''.join(f'  XWOOD_{m[0].upper()},\n' for m in meta) + '  XWOOD_COUNT\n};\n')
    o.write('static const xwood xwood_table[XWOOD_COUNT] = {\n' +
            ''.join(f'  {{xwood_{m[0]},{m[6]},{m[1]},{m[2]},{m[3]},{m[4]},{m[7]},{m[8]},{m[9]},{m[10]}}},\n' for m in meta) + '};\n\n')

    o.write('#endif\n')
    with open(OUT, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write(o.getvalue())
    # the plate on its own (art.c alone includes it; the screens' art above is ui_kit.c's): the
    # same 256 colours as the preview's copy, as a palette PNG (about a third of the bytes of
    # the true-colour one, in the app and in every entry that gets it)
    pim = Image.fromarray(plate_idx, 'P')
    pim.putpalette([int(v) for v in plate_pal[:, :3].reshape(-1)])
    b = io.BytesIO()
    pim.save(b, 'PNG', optimize=True)
    png = b.getvalue()
    assert Image.open(io.BytesIO(png)).size == (480, 272)
    if len(sys.argv) > 1:
        open(os.path.join(sys.argv[1], 'plate-entry.png'), 'wb').write(png)
    o = io.StringIO()
    o.write('/* generated by tools/bake_wood.py from assets/brand/pic1-night-480x272.png -- do not edit */\n')
    o.write('#ifndef XMB_PLATE_H\n#define XMB_PLATE_H\n\n')
    o.write('/* the night plate, a PNG: the PIC1 of an entry whose game has no hero art */\n')
    o.write(f'static const unsigned char xwood_pic1_png[{len(png)}] = {{\n')
    for i in range(0, len(png), 32):
        o.write('  ' + ','.join(str(x) for x in png[i:i + 32]) + ',\n')
    o.write('};\n\n#endif\n')
    with open(os.path.join(os.path.dirname(OUT), 'xmb_plate.h'), 'w', encoding='utf-8', newline='\n') as fh:
        fh.write(o.getvalue())
    total = sum(m[5] for m in meta) + len(png)
    print(f'{len(meta)} pictures + the plate, {total // 1024} KiB -> {OUT}')


if __name__ == '__main__':
    main()
