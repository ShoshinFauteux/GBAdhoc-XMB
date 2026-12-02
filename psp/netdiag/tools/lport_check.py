#!/usr/bin/env python3
"""lport_check.py -- every local port GBAdhoc XMB Net Test logged is one the
server saw a request from (test runs against ndserver.py only).

    python3 lport_check.py <netdiag.log> <server.log>

Exit 1 when a T line that answered ok names a port the server never saw.
"""
import re
import sys

log, srv = sys.argv[1], sys.argv[2]
T = [dict(re.findall(r'(\w+)=(\S+)', line)) for line in open(log, encoding='utf-8') if ' T ' in line]
seen = {}
for line in open(srv, encoding='utf-8'):
    m = re.match(r'[\d.]+ (lr|gh) 127\.0\.0\.1:(\d+) (GET|HEAD)', line)
    if m:
        seen.setdefault((m.group(1), m.group(2)), []).append(m.group(3))
ok = [t for t in T if t.get('res') == 'ok']
missing = [t for t in ok if (t['site'], t['lport']) not in seen]
for t in missing:
    print('not seen by the server: %s:%s (%s %s)' % (t['site'], t['lport'], t['test'], t['var']))
print('lports: %d T lines answered ok, %d ports seen by the server, %d not seen; server requests %d'
      % (len(ok), len(ok) - len(missing), len(missing), sum(len(v) for v in seen.values())))
sys.exit(1 if missing else 0)
