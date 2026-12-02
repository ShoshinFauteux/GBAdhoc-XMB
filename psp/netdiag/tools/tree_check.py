#!/usr/bin/env python3
"""tree_check.py -- proof that a run wrote only where it may.

    python3 tree_check.py snap <memory stick root> <out.tsv>
    python3 tree_check.py diff <before.tsv> <after.tsv> <allowed prefix>...

snap lists every file and folder (path, size, sha256).  diff prints each
path added, removed or changed, marks the ones under no allowed prefix as
VIOLATION, and exits 1 if there is any.
"""
import hashlib
import os
import sys


def snap(root, out):
    rows = []
    for d, dirs, files in os.walk(root):
        dirs.sort()
        rel = os.path.relpath(d, root).replace(os.sep, '/')
        if rel != '.':
            rows.append((rel + '/', '-', 'dir'))
        for f in sorted(files):
            p = os.path.join(d, f)
            h = hashlib.sha256()
            with open(p, 'rb') as fh:
                for b in iter(lambda: fh.read(1 << 20), b''):
                    h.update(b)
            rows.append(((rel + '/' if rel != '.' else '') + f, str(os.path.getsize(p)), h.hexdigest()))
    with open(out, 'w', encoding='utf-8') as fh:
        for r in rows:
            fh.write('\t'.join(r) + '\n')
    print('%d entries' % len(rows))


def load(p):
    m = {}
    with open(p, encoding='utf-8') as fh:
        for line in fh:
            path, size, h = line.rstrip('\n').split('\t')
            m[path] = (size, h)
    return m


def diff(a, b, allowed):
    before, after = load(a), load(b)
    bad = 0
    for path in sorted(set(before) | set(after)):
        if before.get(path) == after.get(path):
            continue
        what = 'added' if path not in before else 'removed' if path not in after else 'changed'
        ok = any(path.startswith(p) for p in allowed)
        if not ok:
            bad += 1
        print('%-9s %-9s %s' % ('ok' if ok else 'VIOLATION', what, path))
    print('violations: %d' % bad)
    return 1 if bad else 0


if __name__ == '__main__':
    if sys.argv[1] == 'snap':
        snap(sys.argv[2], sys.argv[3])
    else:
        sys.exit(diff(sys.argv[2], sys.argv[3], sys.argv[4:]))
