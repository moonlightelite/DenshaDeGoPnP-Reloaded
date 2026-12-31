#!/usr/bin/env python3
"""rows.py ORIG_TIMELINE CONSOLE J0 J1 [cols] [SEG]: original live rows j0..j1 (nat_pair's pairing: row index j, 0-based, of live segment SEG, default 0) next to the port's [nat] / [nat3] / [nat2] lines of the same j and segment."""
import csv, re, sys
orig, cons, j0, j1 = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4])
cols = sys.argv[5].split(',') if len(sys.argv) > 5 and sys.argv[5] else ['L', 'gc', 'notch', 'brake', 'speed', 'rundist', 'diststop', 'atstmp', 'atshit', 'atschk', 'atsfrm', 'atstop', 'sigchk', 'lim0', 'lim1', 'lim2', 'comlim', 'comlimn', 'speedlim', 'comatc', 'life', 'stn']
SEG = int(sys.argv[6]) if len(sys.argv) > 6 else 0
segs = []
cur = None
for r in csv.DictReader(open(orig, newline='')):
    if r['mmm'] != '2':
        cur = None
        continue
    if cur is None:
        cur = []
        segs.append(cur)
    cur.append(r)
rows = segs[SEG]
KV = re.compile(r"(\w+)=(\S+)")
want = {}
seg_now = None
for ln in open(cons, errors='replace'):
    for tag in ('[nat] ', '[nat2] ', '[nat3] '):
        if tag in ln:
            d = dict(KV.findall(ln))
            try:
                j = int(d['j'])
            except (KeyError, ValueError):
                break
            if tag == '[nat] ':
                try:
                    seg_now = int(d['seg'])
                except (KeyError, ValueError):
                    seg_now = None
            if seg_now == SEG and j0 <= j <= j1:
                want.setdefault(j, {})[tag.strip()] = ln.strip()[ln.index(tag):]
            break
for j in range(j0, j1 + 1):
    r = rows[j]
    print('O j=%d ' % j + ' '.join('%s=%s' % (c, r.get(c, '?')) for c in cols))
    w = want.get(j, {})
    for tag in ('[nat]', '[nat3]', '[nat2]'):
        if tag in w:
            print('  P ' + w[tag][:420])
