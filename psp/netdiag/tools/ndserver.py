#!/usr/bin/env python3
"""ndserver.py -- the two art hosts, locally, for the XMB_NETTEST build of
GBAdhoc XMB Net Test (build.sh netdiag-test; tools/run_netdiag_ppsspp.sh).

    python3 ndserver.py --make-certs <cert dir>
    python3 ndserver.py <http port> <https port> <blackhole port> <cert dir> <log file>

  http  port   stands in for thumbnails.libretro.com    (paths /libretro/...)
  https port   stands in for raw.githubusercontent.com  (paths /raw/...), TLS 1.2+
               with a certificate for "localhost" from a test CA made by
               --make-certs (<cert dir>/ca.pem is what the PSP side trusts:
               netdiag-test.ini `ca = test_ca.pem`)
  blackhole    a listener whose accept queue is kept full, so a SYN sent to it
               is dropped and never answered: the "lost first SYN" a racing
               connect has to beat (netdiag-test.ini race_blackhole_port)

Both hosts speak HTTP/1.1 with Content-Length, keep-alive and HEAD, as the
real ones do (measure.md, heads.out).  Every .png is a generated PNG (no art
from anyone) of the real file's size class:
  Fire Emblem box art   512x512, ~476 KB        other box art  512x512, ~250 KB
  "Contra" (the 185 KB pre-sized hero stand-in)  480x272, ~185 KB
  GBAdhoc-heroart master                         1376x768, ~1.3 MB
The log has one line per request: time, host, client address:port (the
PSP's local port, to check the app's lport= against), method, path, status,
bytes and whether the connection was kept.
"""
import datetime
import os
import random
import socket
import ssl
import struct
import sys
import threading
import time
import zlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer


def make_certs(d):
    from cryptography import x509
    from cryptography.hazmat.primitives import hashes, serialization
    from cryptography.hazmat.primitives.asymmetric import rsa
    from cryptography.x509.oid import ExtendedKeyUsageOID, NameOID
    os.makedirs(d, exist_ok=True)
    now = datetime.datetime.now(datetime.timezone.utc)
    ca_key = rsa.generate_private_key(public_exponent=65537, key_size=2048)
    ca_name = x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, 'GBAdhoc XMB Net Test local CA')])
    ca = (x509.CertificateBuilder().subject_name(ca_name).issuer_name(ca_name).public_key(ca_key.public_key())
          .serial_number(x509.random_serial_number()).not_valid_before(now - datetime.timedelta(days=1))
          .not_valid_after(now + datetime.timedelta(days=3650))
          .add_extension(x509.BasicConstraints(ca=True, path_length=None), critical=True)
          .add_extension(x509.KeyUsage(digital_signature=True, key_cert_sign=True, crl_sign=True,
                                       content_commitment=False, key_encipherment=False, data_encipherment=False,
                                       key_agreement=False, encipher_only=False, decipher_only=False), critical=True)
          .sign(ca_key, hashes.SHA256()))
    key = rsa.generate_private_key(public_exponent=65537, key_size=2048)
    name = x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, 'localhost')])
    cert = (x509.CertificateBuilder().subject_name(name).issuer_name(ca_name).public_key(key.public_key())
            .serial_number(x509.random_serial_number()).not_valid_before(now - datetime.timedelta(days=1))
            .not_valid_after(now + datetime.timedelta(days=397))
            .add_extension(x509.SubjectAlternativeName([x509.DNSName('localhost')]), critical=False)
            .add_extension(x509.ExtendedKeyUsage([ExtendedKeyUsageOID.SERVER_AUTH]), critical=False)
            .sign(ca_key, hashes.SHA256()))
    pem = serialization.Encoding.PEM
    with open(os.path.join(d, 'ca.pem'), 'wb') as f:
        f.write(ca.public_bytes(pem))
    with open(os.path.join(d, 'server.pem'), 'wb') as f:
        f.write(cert.public_bytes(pem) + ca.public_bytes(pem))
    with open(os.path.join(d, 'server.key'), 'wb') as f:
        f.write(key.private_bytes(pem, serialization.PrivateFormat.TraditionalOpenSSL,
                                  serialization.NoEncryption()))
    print('certificates in', d)


def png(w, h, target, seed):
    """A valid RGB PNG of about `target` bytes: some rows noise, the rest a gradient."""
    base = png_rows(w, h, 0, seed)
    one = png_rows(w, h, 16, seed)
    per_row = max(1, (len(one) - len(base)) // 16)
    return png_rows(w, h, max(0, min(h, (target - len(base)) // per_row)), seed)


def png_rows(w, h, noisy, seed):
    rnd = random.Random(seed)
    raw = bytearray()
    for y in range(h):
        raw.append(0)
        if y < noisy:
            raw += rnd.randbytes(w * 3)
        else:
            g, b = (y * 255 // h) & 255, (seed * 7) & 255
            raw += bytes(v for x in range(w) for v in ((x * 255 // w + seed) & 255, g, b))

    def chunk(t, d):
        c = struct.pack('>I', len(d)) + t + d
        return c + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) +
            chunk(b'IDAT', zlib.compress(bytes(raw), 1)) + chunk(b'IEND', b''))


FILES = {}


def body_for(path):
    if 'GBAdhoc-heroart' in path:
        key = 'master'
    elif 'Contra' in path:
        key = 'h185'
    elif 'Fire%20Emblem' in path or 'Fire Emblem' in path:
        key = 'fe'
    else:
        key = 'box'
    if key not in FILES:
        FILES[key] = {'master': lambda: png(1376, 768, 1300000, 90), 'h185': lambda: png(480, 272, 185000, 30),
                      'fe': lambda: png(512, 512, 476000, 40), 'box': lambda: png(512, 512, 250000, 50)}[key]()
    return FILES[key]


LOCK = threading.Lock()
LOG = None


def log(*a):
    with LOCK:
        LOG.write('%.3f %s\n' % (time.time(), ' '.join(str(x) for x in a)))
        LOG.flush()


class Handler(BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'
    server_version = 'ndserver/1'

    def log_message(self, *a):
        pass

    def answer(self, head):
        site = self.server.site
        ok = self.path.startswith('/libretro/' if site == 'lr' else '/raw/') and self.path.endswith('.png')
        body = body_for(self.path) if ok else b'not found'
        self.send_response(200 if ok else 404)
        self.send_header('Content-Type', 'image/png' if ok else 'text/plain')
        self.send_header('Content-Length', str(len(body)))
        self.send_header('Accept-Ranges', 'bytes')
        if self.close_connection:
            self.send_header('Connection', 'close')
        self.end_headers()
        if not head:
            self.wfile.write(body)
        log(site, '%s:%d' % self.client_address[:2], 'HEAD' if head else 'GET', self.path[:110], 200 if ok else 404,
            0 if head else len(body), 'close' if self.close_connection else 'kept')

    def do_GET(self):
        self.answer(False)

    def do_HEAD(self):
        self.answer(True)


class TLSServer(ThreadingHTTPServer):
    daemon_threads = True

    def finish_request(self, request, client_address):
        # the handshake in the request's own thread, not the accept loop
        try:
            request = self.ctx.wrap_socket(request, server_side=True)
        except (ssl.SSLError, OSError) as e:
            log('gh', '%s:%d' % client_address[:2], 'TLS-FAIL', e)
            return
        super().finish_request(request, client_address)


class PlainServer(ThreadingHTTPServer):
    daemon_threads = True


def blackhole(port):
    """A listener that never accepts, its queue full: further SYNs are dropped."""
    s = socket.socket()
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind(('127.0.0.1', port))
    s.listen(0)
    fillers = []
    for _ in range(4):
        c = socket.socket()
        c.setblocking(False)
        try:
            c.connect(('127.0.0.1', port))
        except (BlockingIOError, OSError):
            pass
        fillers.append(c)
    log('blackhole', port, 'listening, queue filled with', len(fillers))
    return s, fillers


def main():
    global LOG
    if sys.argv[1] == '--make-certs':
        make_certs(sys.argv[2])
        return
    hp, sp, bp, cdir, logf = int(sys.argv[1]), int(sys.argv[2]), int(sys.argv[3]), sys.argv[4], sys.argv[5]
    LOG = open(logf, 'a')
    for k in ('fe', 'box', 'h185', 'master'):
        body_for({'fe': 'Fire Emblem', 'box': 'x', 'h185': 'Contra', 'master': 'GBAdhoc-heroart'}[k])
    log('start sizes', {k: len(v) for k, v in FILES.items()})
    hole = blackhole(bp)
    plain = PlainServer(('127.0.0.1', hp), Handler)
    plain.site = 'lr'
    tls = TLSServer(('127.0.0.1', sp), Handler)
    tls.site = 'gh'
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.minimum_version = ssl.TLSVersion.TLSv1_2
    ctx.load_cert_chain(os.path.join(cdir, 'server.pem'), os.path.join(cdir, 'server.key'))
    tls.ctx = ctx
    threading.Thread(target=plain.serve_forever, daemon=True).start()
    log('serving http', hp, 'https', sp)
    try:
        tls.serve_forever()
    finally:
        hole[0].close()


if __name__ == '__main__':
    main()
