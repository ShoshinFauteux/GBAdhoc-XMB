#!/usr/bin/env python3
"""netdiag_summary.py -- GBAdhoc XMB Net Test's log/netdiag.log as tables.

    python netdiag_summary.py <netdiag.log> [--session N | --all] [--check] [--csv out.csv]

The log is appended by every run; each run starts with an HDR line.  By
default the LAST run is summarised (--session N picks the Nth, 1-based;
--all summarises every run, one after the other).  --check also validates
the log: every line parses, every T line has every field, the run reached
its SUM/DONE/EXIT lines; the exit code is 1 when it does not.  --csv writes
every T line of the chosen run(s) as a spreadsheet.

Line types (psp/netdiag/nd_tests.c): HDR ENV PLAN STEP WIFI NET DNS BUF REN
T (one transfer or connect) PH (hero decode/fit/png) LOAD UI PAR SUM DONE
EXIT TEST, and net| (the Wi-Fi bring-up trace).  ms values of -1 mean that
phase did not happen.  Standard library only.
"""
import csv
import re
import statistics
import sys

T_FIELDS = ['r', 'test', 'var', 'site', 'host', 'lport', 'bytes', 'clen', 'dns', 'conn', 'tls', 'tlsres', 'first',
            'body', 'total', 'rcvbuf', 'sndbuf', 'socks', 'win', 'status', 'kept', 'cpu', 'load', 'gap', 'nfree',
            'npeak', 'res']
KNOWN = {'HDR', 'ENV', 'PLAN', 'STEP', 'WIFI', 'NET', 'DNS', 'BUF', 'REN', 'T', 'PH', 'LOAD', 'UI', 'PAR', 'SUM',
         'DONE', 'EXIT', 'TEST', 'net|'}
LINE = re.compile(r'^\s*(\d+) (\S+)(?: (.*))?$')
KV = re.compile(r'(\w+)=("([^"]*)"|\S*)')


def parse(path):
    """-> list of runs; a run is a list of (ms, type, dict, raw); and parse errors"""
    runs, errors = [], []
    cur = None
    with open(path, encoding='utf-8', errors='replace') as fh:
        for n, raw in enumerate(fh, 1):
            raw = raw.rstrip('\r\n')
            if not raw.strip():
                continue
            m = LINE.match(raw)
            if not m:
                errors.append('line %d: not "<ms> <TYPE> ...": %r' % (n, raw[:80]))
                continue
            ms, typ, rest = int(m.group(1)), m.group(2), m.group(3) or ''
            if typ not in KNOWN:
                errors.append('line %d: unknown type %s' % (n, typ))
            kv = {}
            if typ != 'net|':
                for k, v, q in KV.findall(rest):
                    kv[k] = q if v.startswith('"') else v
            if typ == 'HDR' or cur is None:
                cur = []
                runs.append(cur)
            cur.append((ms, typ, kv, raw, n))
            if typ == 'T':
                missing = [f for f in T_FIELDS if f not in kv]
                if missing and not kv.get('res', '').startswith('fail:memory'):
                    errors.append('line %d: T line without %s' % (n, ','.join(missing)))
    return runs, errors


def num(v, default=None):
    try:
        return int(v)
    except (TypeError, ValueError):
        try:
            return float(v)
        except (TypeError, ValueError):
            return default


def med(xs):
    xs = [x for x in xs if x is not None and x >= 0]
    return statistics.median(xs) if xs else None


def fmt(v, unit=''):
    if v is None:
        return '-'
    if isinstance(v, float) and not v.is_integer():
        return '%.1f%s' % (v, unit)
    return '%d%s' % (int(v), unit)


def table(title, head, rows):
    out = ['', title, '']
    if not rows:
        return out + ['  (none)']
    cols = [head] + [[str(c) for c in r] for r in rows]
    w = [max(len(r[i]) for r in cols) for i in range(len(head))]
    out.append('  ' + '  '.join(h.ljust(w[i]) for i, h in enumerate(head)))
    out.append('  ' + '  '.join('-' * w[i] for i in range(len(head))))
    for r in cols[1:]:
        out.append('  ' + '  '.join(c.rjust(w[i]) if i else c.ljust(w[i]) for i, c in enumerate(r)))
    return out


def kbs(t):
    b, ms = num(t.get('bytes')), num(t.get('body'))
    if not b or not ms or ms <= 0:
        return None
    return b / 1024.0 / (ms / 1000.0)


def summarise(run):
    L = []
    by = {}
    for ms, typ, kv, raw, n in run:
        by.setdefault(typ, []).append((ms, kv))
    T = [dict({f: '-' for f in T_FIELDS}, **kv) for ms, kv in by.get('T', [])]
    hdr = by.get('HDR', [(0, {})])[0][1]
    L.append('GBAdhoc XMB Net Test %s (built %s), %s' % (hdr.get('ver', '?'), hdr.get('built', '?'), hdr.get('dir', '?')))
    for ms, kv in by.get('ENV', []):
        L.append('ENV  firmware %s, %s, CPU %s / bus %s MHz, on AC %s, battery %s %%, WLAN Power Save setting %s, '
                 'free %s KB' % (kv.get('fw'), kv.get('model'), kv.get('cpu'), kv.get('bus'), kv.get('ac'),
                                 kv.get('batt_pct'), {'0': 'Off', '1': 'On'}.get(kv.get('ps_setting',
                                 kv.get('wlan_ps_setting')), kv.get('wlan_ps_setting')), kv.get('mem_free_kb')))
    for ms, kv in by.get('TEST', []):
        L.append('TEST ' + ' '.join('%s=%s' % x for x in kv.items()))
    for ms, typ, kv, raw, n in run:
        if typ == 'WIFI':
            L.append('WIFI ' + raw.split(' WIFI ', 1)[-1])
    rows = []
    for ms, kv in by.get('NET', []):
        rows.append([kv.get('when'), kv.get('ssid'), kv.get('ip'), kv.get('strength'), kv.get('channel'),
                     kv.get('ps_live'), kv.get('ps_setting'), kv.get('npool'), kv.get('nfree'), kv.get('npeak')])
    L += table('Wi-Fi link (ps_live = WLAN Power Save as the link runs it; npool/nfree/npeak = sceNet pool bytes)',
               ['when', 'ssid', 'ip', 'signal %', 'channel', 'ps_live', 'ps_setting', 'npool', 'nfree', 'npeak'], rows)

    rows = [[kv.get('r'), kv.get('site'), kv.get('host'), kv.get('ms'), kv.get('via'), kv.get('fwrc'), kv.get('ip'),
             kv.get('rc')] for ms, kv in by.get('DNS', [])]
    L += table('Fresh name lookups (via fw = firmware resolver, udp = own query after it failed)',
               ['round', 'site', 'host', 'ms', 'via', 'fw rc', 'ip', 'rc'], rows)

    rows = [[kv.get('r'), kv.get('set'), kv.get('rcv_def'), kv.get('snd_def'), kv.get('rcv_rc'), kv.get('rcv'),
             kv.get('snd_rc'), kv.get('snd')] for ms, kv in by.get('BUF', [])]
    L += table('Socket buffers on a fresh TCP socket (set = asked for; rcv/snd = read back)',
               ['round', 'set', 'rcv default', 'snd default', 'rcv rc', 'rcv', 'snd rc', 'snd'], rows)

    rows = [[kv.get('r'), kv.get('test'), kv.get('rc', kv.get('rmdir')), kv.get('ms', '-'), kv.get('dst', '-'),
             kv.get('src_left', kv.get('left', '-'))] for ms, kv in by.get('REN', [])]
    L += table('Rename in its own folder (into = onto nothing; onto = onto an existing file; dst = what the '
               'target holds after: A first file, B second)', ['round', 'test', 'rc', 'ms', 'dst', 'src left'], rows)

    def group(sel):
        g = {}
        for t in T:
            if sel(t):
                g.setdefault((t['test'], t['site'], t['var']), []).append(t)
        return g

    rows = []
    for (test, site, var), ts in sorted(group(lambda t: t['test'] == 'box').items()):
        ok = [t for t in ts if t['res'] == 'ok']
        rows.append([var, len(ts), len(ts) - len(ok), fmt(med([num(t['bytes']) for t in ok])),
                     fmt(med([num(t['rcvbuf']) for t in ts])), fmt(med([num(t['conn']) for t in ok])),
                     fmt(med([num(t['tls']) for t in ok])), fmt(med([num(t['first']) for t in ok])),
                     fmt(med([num(t['body']) for t in ok])), fmt(med([kbs(t) for t in ok])),
                     fmt(min([kbs(t) for t in ok if kbs(t)], default=None)), fmt(max([kbs(t) for t in ok if kbs(t)],
                                                                                     default=None)),
                     fmt(med([num(t['total']) for t in ok]))])
    L += table('Box art download (Fire Emblem 476,356 B; medians; KB/s = body bytes / body ms)',
               ['variant', 'n', 'fail', 'bytes', 'rcvbuf', 'conn', 'tls', 'first', 'body', 'KB/s', 'min', 'max',
                'total'], rows)

    rows = []
    for (test, site, var), ts in sorted(group(lambda t: t['test'] == 'conn').items()):
        ok = [t for t in ts if t['res'] == 'ok']
        conn = [num(t['conn']) for t in ts if num(t['conn']) is not None and num(t['conn']) >= 0]
        first = [num(t['first']) for t in ok if num(t['first']) is not None and num(t['first']) >= 0]
        c = sorted(conn)
        p90 = c[min(len(c) - 1, int(round(0.9 * (len(c) - 1))))] if c else None
        won_late = sum(1 for t in ts if num(t['win'], 0) > 0)
        tlsres = [num(t['tlsres']) for t in ts if num(t['tlsres'], -1) >= 0]
        rows.append([site, var, len(ts), len(ts) - len(ok), fmt(med(conn)), fmt(p90), fmt(max(c) if c else None),
                     sum(1 for x in c if x >= 1000), sum(1 for x in c if x >= 3000), sum(1 for x in c if x >= 6000),
                     fmt(med(first)), fmt(max(first) if first else None), sum(1 for x in first if x >= 1000),
                     won_late, '%d/%d' % (sum(tlsres), len(tlsres)) if tlsres else '-'])
    L += table('Connects (+HEAD): plain, racing (2nd socket after 1.5 s), right after a download, after 10 s idle '
               '(ms)', ['site', 'variant', 'n', 'fail', 'conn med', 'p90', 'max', '>=1s', '>=3s', '>=6s', 'first med',
                        'first max', 'first>=1s', 'won by 2nd/3rd', 'tls resumed'], rows)

    lports = {}
    for t in T:
        if num(t['lport'], -1) > 0:
            lports.setdefault((t['site'], t['lport']), []).append(t['var'])
    reused = {k: v for k, v in lports.items() if len(v) > 1}
    gaps = [num(t['gap']) for t in T if t['var'] == 'afterdl' and num(t['gap'], -1) >= 0]
    L.append('')
    L.append('Local ports: %d connections logged a port, %d ports used more than once%s; afterdl gap med %s ms, '
             'max %s ms' % (sum(len(v) for v in lports.values()), len(reused),
                            (' (' + ', '.join('%s:%s x%d' % (k[0], k[1], len(v)) for k, v in
                                              list(reused.items())[:8]) + ')') if reused else '',
                            fmt(med(gaps)), fmt(max(gaps) if gaps else None)))
    idle = [num(t.get('idle_ms')) for t in T if t['var'] == 'idle' and t.get('idle_ms')]
    if idle:
        L.append('Idle connects came after %s-%s ms with no traffic (%d connects)' % (fmt(min(idle)), fmt(max(idle)),
                                                                                   len(idle)))

    rows = []
    for (test, site, var), ts in sorted(group(lambda t: t['test'] in ('hero185', 'master')).items()):
        ok = [t for t in ts if t['res'] == 'ok']
        rows.append([ts[0]['test'], var, len(ts), len(ts) - len(ok), fmt(med([num(t['bytes']) for t in ok])),
                     fmt(med([num(t['conn']) for t in ok])), fmt(med([num(t['tls']) for t in ok])),
                     fmt(med([num(t['first']) for t in ok])), fmt(med([num(t['body']) for t in ok])),
                     fmt(med([kbs(t) for t in ok])), fmt(med([num(t['total']) for t in ok]))])
    L += table('Hero downloads from GitHub (hero185 = 185 KB, the size of a pre-sized hero; master = 1.3 MB; '
               'variant = MHz and idle/busy CPU)', ['file', 'variant', 'n', 'fail', 'bytes', 'conn', 'tls', 'first',
                                                    'body', 'KB/s', 'total'], rows)

    ph = {}
    for ms, kv in by.get('PH', []):
        ph.setdefault(kv.get('var'), []).append(kv)
    rows = []
    for var in ('222-idle', '333-idle', '222-load', '333-load'):
        ks = ph.get(var, [])
        if not ks:
            continue
        rows.append([var, len(ks), fmt(med([num(k['decode']) for k in ks])), fmt(med([num(k['fit']) for k in ks])),
                     fmt(med([num(k['png']) for k in ks])), fmt(med([num(k['total']) for k in ks])),
                     ' '.join(k.get('total', '-') for k in ks), ks[0].get('w', '?') + 'x' + ks[0].get('h', '?'),
                     ks[0].get('out_bytes', '?'), ','.join(sorted(set(k.get('rc', '?') for k in ks)))])
    L += table('Hero master resize on the PSP, the app\'s own code (ms; load = a 0x20 thread burning 8 of every '
               '16.7 ms)', ['variant', 'n', 'decode', 'fit', 'png', 'total', 'totals', 'source', 'png bytes', 'rc'],
               rows)
    loads = [num(kv.get('duty_pct')) for ms, kv in by.get('LOAD', [])]
    if loads:
        L.append('  load thread duty: median %s %% over %d periods' % (fmt(med(loads)), len(loads)))

    rows = []
    for r in sorted(set(t['r'] for t in T if t['test'] == 'ka')):
        ka = [t for t in T if t['test'] == 'ka' and t['r'] == r and t['var'].startswith('ka')]
        fr = [t for t in T if t['test'] == 'ka' and t['r'] == r and t['var'].startswith('fresh')]
        pa = [t for t in T if t['test'] == 'ka' and t['r'] == r and t['var'].startswith('par')]
        wall = None
        for t in pa:
            m = re.search(r'par_wall=(\d+)', ' '.join('%s=%s' % x for x in t.items()))
            if m:
                wall = int(m.group(1))
        f12 = sum(num(t['total'], 0) for t in fr if t['var'] in ('fresh1', 'fresh2'))
        rows.append([r, '%d/%d' % (sum(t['res'] == 'ok' for t in ka), len(ka)), sum(num(t['total'], 0) for t in ka),
                     ' '.join(t['kept'] for t in ka), '%d/%d' % (sum(t['res'] == 'ok' for t in fr), len(fr)),
                     sum(num(t['total'], 0) for t in fr), ' '.join(t['tlsres'] for t in fr),
                     '%d/%d' % (sum(t['res'] == 'ok' for t in pa), len(pa)), fmt(wall), f12])
    L += table('GitHub: 3 boxes on one keep-alive connection vs 3 fresh connections; 2 parallel GETs vs the same '
               '2 in a row (ms)', ['round', 'ka ok', 'ka total', 'kept', 'fresh ok', 'fresh total', 'fresh tls resumed',
                                   'par ok', 'par wall', 'fresh1+2'], rows)

    for ms, kv in by.get('UI', []):
        L.append('')
        L.append('UI thread: %s frames, %s ms CPU per frame on average (max %s)' % (kv.get('frames'),
                 kv.get('draw_ms_avg'), kv.get('draw_ms_max')))
    s = by.get('SUM', [(0, {})])[-1][1]
    L.append('')
    L.append('Run: ok=%s, %s MB received, %s s, %s measurements, %s did not answer ok%s' % (
        s.get('ok', '?'), fmt(num(s.get('rx_bytes'), 0) / 1048576.0) if s.get('rx_bytes') else '-',
        fmt(num(s.get('wall_ms'), 0) / 1000.0) if s.get('wall_ms') else '-', s.get('tlines', '-'), s.get('fails', '-'),
        (', why=' + s['why']) if 'why' in s else ''))
    L += readings(by, T)
    return L


def readings(by, T):
    """the plan's open questions, read off the numbers (no judgement beyond them)"""
    L = ['', 'Readings for PLAN.md (computed, not interpreted):']
    bufs = [kv for ms, kv in by.get('BUF', [])]
    for size in ('32768', '65536', '131072'):
        got = [kv.get('rcv') for kv in bufs if kv.get('set') == size]
        if got:
            L.append('  - SO_RCVBUF asked %s, read back %s (default %s)' % (size, '/'.join(got),
                     '/'.join(sorted(set(kv.get('rcv_def') for kv in bufs)))))
    box = {}
    for t in T:
        if t['test'] == 'box' and t['res'] == 'ok':
            box.setdefault(t['var'], []).append(kbs(t))
    if box:
        L.append('  - box art KB/s (median): ' + ', '.join('%s %s' % (k, fmt(med(v))) for k, v in sorted(box.items())))
    for site in ('lr', 'gh'):
        c = [num(t['conn']) for t in T if t['test'] == 'conn' and t['site'] == site and t['var'] == 'plain'
             and num(t['conn'], -1) >= 0]
        if c:
            L.append('  - %s plain connects: %d, %d took >= 1 s, %d >= 6 s' % (site, len(c), sum(x >= 1000 for x in c),
                                                                          sum(x >= 6000 for x in c)))
    rc = [t for t in T if t['test'] == 'conn' and t['var'] == 'race']
    if rc:
        L.append('  - racing connects: %d, won by a later socket %d, slowest %s ms' % (
            len(rc), sum(num(t['win'], 0) > 0 for t in rc), fmt(max(num(t['conn'], -1) for t in rc))))
    ren = [kv for ms, kv in by.get('REN', []) if kv.get('test') == 'onto']
    if ren:
        L.append('  - rename onto an existing file: rc %s, target then holds %s' % (
            '/'.join(kv.get('rc') for kv in ren), '/'.join(kv.get('dst') for kv in ren)))
    ph = [kv for ms, kv in by.get('PH', [])]
    if ph:
        L.append('  - hero resize total (ms, median): ' + ', '.join(
            '%s %s' % (v, fmt(med([num(k['total']) for k in ph if k.get('var') == v])))
            for v in ('222-idle', '333-idle', '222-load', '333-load') if any(k.get('var') == v for k in ph)))
    for ms, kv in by.get('NET', [])[:1]:
        L.append('  - WLAN Power Save: setting %s, live link %s' % (kv.get('ps_setting'), kv.get('ps_live')))
    return L


def check(run):
    probs = []
    types = [typ for ms, typ, kv, raw, n in run]
    # EXIT comes when HOME > Quit is chosen (or, in a test build, by itself):
    # a log read while the app still shows "Done" has none yet
    need_exit = 'TEST' in types
    for need in ('HDR', 'ENV', 'WIFI', 'NET', 'T', 'SUM', 'DONE') + (('EXIT',) if need_exit else ()):
        if need not in types:
            probs.append('no %s line' % need)
    sums = [kv for ms, typ, kv, raw, n in run if typ == 'SUM']
    if sums and sums[-1].get('ok') != '1':
        probs.append('SUM ok=%s' % sums[-1].get('ok'))
    tests = {(kv.get('test'), kv.get('var')) for ms, typ, kv, raw, n in run if typ == 'T'}
    for need in [('box', v) for v in ('lr-def', 'lr-32k', 'lr-64k', 'gh-def', 'gh-32k', 'gh-def-load')] + \
                [('conn', v) for v in ('plain', 'race', 'afterdl', 'idle')] + \
                [('hero185', v) for v in ('222-idle', '333-idle', '222-load', '333-load')] + \
                [('master', '222-idle')] + [('ka', v) for v in ('ka1', 'ka2', 'ka3', 'fresh1', 'fresh2', 'fresh3',
                                                                'par1', 'par2')]:
        if need not in tests:
            probs.append('no T line %s/%s' % need)
    phv = {kv.get('var') for ms, typ, kv, raw, n in run if typ == 'PH'}
    for v in ('222-idle', '333-idle', '222-load', '333-load'):
        if v not in phv:
            probs.append('no PH line %s' % v)
    for need, cnt in (('BUF', 8), ('REN', 6), ('DNS', 4)):
        got = types.count(need)
        if got < cnt:
            probs.append('%d %s lines, expected %d' % (got, need, cnt))
    return probs


def main():
    args = sys.argv[1:]
    if not args or args[0].startswith('-'):
        print(__doc__)
        return 2
    path = args[0]
    runs, errors = parse(path)
    if not runs:
        print('no runs in', path)
        return 1
    if '--all' in args:
        chosen = list(range(len(runs)))
    elif '--session' in args:
        chosen = [int(args[args.index('--session') + 1]) - 1]
    else:
        chosen = [len(runs) - 1]
    rc = 0
    for i in chosen:
        run = runs[i]
        print('=' * 100)
        print('Run %d of %d in %s (log lines %d-%d)' % (i + 1, len(runs), path, run[0][4], run[-1][4]))
        print('\n'.join(summarise(run)))
        if '--check' in args:
            probs = check(run)
            print('')
            print('CHECK: %s' % ('OK' if not probs and not errors else 'PROBLEMS'))
            for p in errors + probs:
                print('  - ' + p)
            if probs or errors:
                rc = 1
    if '--csv' in args:
        out = args[args.index('--csv') + 1]
        with open(out, 'w', newline='', encoding='utf-8') as fh:
            w = csv.writer(fh)
            w.writerow(['run', 'ms'] + T_FIELDS + ['extra'])
            for i in chosen:
                for ms, typ, kv, raw, n in runs[i]:
                    if typ == 'T':
                        extra = ' '.join('%s=%s' % (k, v) for k, v in kv.items() if k not in T_FIELDS)
                        w.writerow([i + 1, ms] + [kv.get(f, '') for f in T_FIELDS] + [extra])
        print('wrote', out)
    return rc


if __name__ == '__main__':
    sys.exit(main())
