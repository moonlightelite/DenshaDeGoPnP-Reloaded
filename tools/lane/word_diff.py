#!/usr/bin/env python3
"""word_diff.py ORIG_TIMELINE CONSOLE WORD [SEG]: the ticks where an [nat3] word of the port differs from the original's column, grouped in runs, next to the original's station-step ticks (stn column)."""
import csv, re, sys
orig, cons, word = sys.argv[1], sys.argv[2], sys.argv[3]
SEG = int(sys.argv[4]) if len(sys.argv) > 4 else 0
colmap = {'comlimn': 'comlimn', 'comlim': 'comlim', 'sigchk': 'sigchk', 'atstop': 'atstop', 'speedlim': 'speedlim', 'comatc': 'comatc'}
segs, cur = [], None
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
port = {}
seg_now = None
for ln in open(cons, errors='replace'):
    if '[nat] ' in ln:
        d = dict(KV.findall(ln))
        try:
            seg_now = int(d['seg'])
        except (KeyError, ValueError):
            seg_now = None
    elif '[nat3] ' in ln and seg_now == SEG:
        d = dict(KV.findall(ln))
        try:
            port[int(d['j'])] = float(d[word])
        except (KeyError, ValueError):
            pass
diff = [j for j in range(len(rows)) if j in port and abs(float(rows[j][colmap[word]]) - port[j]) > 0.01]
runs = []
for j in diff:
    if runs and j == runs[-1][1] + 1:
        runs[-1][1] = j
    else:
        runs.append([j, j])
stn = [j for j in range(1, len(rows)) if rows[j]['stn'] != rows[j - 1]['stn']]
print('%s: %d ticks differ in %d runs' % (word, len(diff), len(runs)))
for a, b in runs[:40]:
    near = [s for s in stn if 0 <= a - s <= 400]
    print('  j %d..%d  orig %s port %s   (station step %s ticks before)' % (a, b, rows[a][colmap[word]], port[a], [a - s for s in near]))
print('station steps at j:', stn[:20])
