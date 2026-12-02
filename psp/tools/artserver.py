#!/usr/bin/env python3
"""Fault-injecting art server for GBAdhoc XMB XMB_NETTEST builds (tools/test_art.sh).

    python3 artserver.py <port> <scenario> <log file>

Paths: /libretro/... (thumbnails.libretro.com stand-in, box art) and
/raw/... (raw.githubusercontent.com stand-in: libretro-thumbnails box art,
GBAdhoc-heroart masters, and GBAdhoc-heroart's psp/ pack of ready-made .565
files).  A .png request is served a generated PNG (box 256x256, hero
1376x768); a .565 request under /psp/ is a 404 unless the scenario has the
pack.  Nothing here is a game's art: the pictures are gradients.

Kinds: box1 = /libretro, box2 = /raw/libretro-thumbnails, hero = the masters,
pbox / phero = the pack's .565 box art and heroes, ppng = its 480x272 hero PNGs.

Scenarios:
  ok         everything 200; no pack (every title is looked up the old way)
  pack       the pack has every title: .565 heroes (480x272) and boxes (128x128)
  packpng    the pack as it is published today: 480x272 hero PNGs (psp/<name>.png), no .565
  packtall   as pack, with a box .565 taller than 128 (never GBAdhoc's: refused)
  packbad    the pack answers 200 with a web page
  login      /libretro answers every request 200 with a sign-in page (a hotel
             or cafe network); the HTTPS mirror is fine
  drop       hero: first 2 answers send half the body then close; Range honoured (206)
  dropnr     hero: same, Range ignored (200 again)
  e503       first 2 answers of every kind are 503
  r429       hero: first answer 429 Retry-After: 2
  stall      hero: first answer: headers never come (app idle timeout 15 s)
  slow       hero: trickle 2 KB / 100 ms
  box1down   /libretro always 503 (mirror must be used)
  dead       everything 503 (all tries fail -> the error on screen)
"""
import socket, struct, sys, threading, time, zlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

PORT = int(sys.argv[1]); SCEN = sys.argv[2]; LOG = open(sys.argv[3], 'a', buffering=1)
COUNT = {}
LOCK = threading.Lock()
PAGE = b'<!doctype html><html><head><title>Sign in</title></head><body>Sign in to use this network.</body></html>'


def png(w, h, seed):
    # a small valid RGB PNG, plain zlib (no PIL needed)
    raw = bytearray()
    for y in range(h):
        raw.append(0)
        for x in range(w):
            raw += bytes(((x * 255 // w + seed) & 255, (y * 255 // h) & 255, (seed * 7) & 255))
    def chunk(t, d):
        c = struct.pack('>I', len(d)) + t + d
        return c + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) +
            chunk(b'IDAT', zlib.compress(bytes(raw), 1)) + chunk(b'IEND', b''))


def r565(w, h, stride, seed):
    # GBAdhoc's .565: 16-byte header, stride*h u16 LE, R in the low bits
    out = bytearray(struct.pack('<4sHHHHI', b'565R', w, h, stride, 1, 0))
    for y in range(h):
        row = bytearray(stride * 2)
        for x in range(w):
            r, g, b = (x * 255 // w + seed) & 255, (y * 255 // h) & 255, (seed * 7) & 255
            v = (r >> 3) | ((g >> 2) << 5) | ((b >> 3) << 11)
            row[x * 2] = v & 255
            row[x * 2 + 1] = v >> 8
        out += row
    return bytes(out)


BOX = png(256, 256, 40)
HERO = png(1376, 768, 90)        # bigger than one TCP window, so a cut is mid-body
PBOX = r565(128, 128, 128, 40)
PBOX_TALL = r565(126, 176, 128, 40)
PHERO = r565(480, 272, 512, 90)
PHERO_PNG = png(480, 272, 90)
log = lambda *a: LOG.write('%.3f %s\n' % (time.time(), ' '.join(str(x) for x in a)))


class H(BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'

    def log_message(self, *a):
        pass

    def kind(self):
        p = self.path
        if p.startswith('/libretro/'):
            return 'box1'
        if '/psp/boxart/' in p:
            return 'pbox'
        if '/psp/hero/' in p:
            return 'phero'
        if '/psp/' in p:
            return 'ppng'
        if 'GBAdhoc-heroart' in p:
            return 'hero'
        return 'box2'

    def do_GET(self):
        k = self.kind()
        with LOCK:
            n = COUNT.get(k, 0) + 1
            COUNT[k] = n
        rng = self.headers.get('Range')
        log('GET', k, n, 'range=%s' % rng, self.path[:110])
        s = SCEN
        if k in ('pbox', 'phero'):
            if s == 'dead':
                return self.send_simple(503, b'busy')
            if s == 'packbad':
                return self.send_simple(200, PAGE, 'text/html')
            if s not in ('pack', 'packtall'):
                return self.send_simple(404, b'404: Not Found')
            body = PHERO if k == 'phero' else PBOX_TALL if s == 'packtall' else PBOX
            return self.send_simple(200, body, 'application/octet-stream')
        if k == 'ppng':
            if s == 'dead':
                return self.send_simple(503, b'busy')
            if s != 'packpng':
                return self.send_simple(404, b'404: Not Found')
            return self.send_simple(200, PHERO_PNG, 'image/png')
        if s == 'login' and k == 'box1':
            return self.send_simple(200, PAGE, 'text/html')
        body = HERO if k == 'hero' else BOX
        if s == 'dead' or (s == 'box1down' and k == 'box1') or (s == 'e503' and n <= 2):
            return self.send_simple(503, b'busy')
        if s == 'r429' and k == 'hero' and n == 1:
            self.send_response(429)
            self.send_header('Retry-After', '2')
            self.send_header('Content-Length', '4')
            self.end_headers()
            self.wfile.write(b'slow')
            log(' -> 429')
            return
        if s == 'stall' and k == 'hero' and n == 1:
            log(' -> stall 40 s')
            time.sleep(40)
            return
        start = 0
        if rng and s != 'dropnr' and rng.startswith('bytes=') and rng.endswith('-'):
            start = int(rng[6:-1])
        if start:
            part = body[start:]
            self.send_response(206)
            self.send_header('Content-Range', 'bytes %d-%d/%d' % (start, len(body) - 1, len(body)))
        else:
            part = body
            self.send_response(200)
        self.send_header('Content-Type', 'image/png')
        self.send_header('Content-Length', str(len(part)))
        self.send_header('Accept-Ranges', 'bytes')
        self.send_header('Connection', 'close')
        self.end_headers()
        if s in ('drop', 'dropnr') and k == 'hero' and n <= 2:
            cut = len(part) // 2
            self.wfile.write(part[:cut]); self.wfile.flush()
            log(' -> sent %d of %d then closed' % (cut, len(part)))
            self.connection.shutdown(socket.SHUT_RDWR)
            self.close_connection = True
            return
        if s == 'slow' and k == 'hero':
            for i in range(0, len(part), 2048):
                self.wfile.write(part[i:i + 2048]); self.wfile.flush()
                time.sleep(0.1)
        else:
            self.wfile.write(part)
        log(' -> %d %d B' % (206 if start else 200, len(part)))

    def send_simple(self, code, b, ctype=None):
        self.send_response(code)
        if ctype:
            self.send_header('Content-Type', ctype)
        self.send_header('Content-Length', str(len(b)))
        self.send_header('Connection', 'close')
        self.end_headers()
        self.wfile.write(b)
        log(' ->', code, len(b), 'B')


log('start', SCEN, 'hero', len(HERO), 'box', len(BOX))
ThreadingHTTPServer(('127.0.0.1', PORT), H).serve_forever()
