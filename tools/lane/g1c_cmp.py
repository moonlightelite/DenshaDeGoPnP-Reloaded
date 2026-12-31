#!/usr/bin/env python3
"""g1c_cmp.py ORIG_TIMELINE CONSOLE [SEG]: the branch-point flag (timeline g1c, the port's [nat2] g1c=) per live tick of segment SEG: the ticks where the two differ and the 1-pulses of both."""
import csv, re, sys
orig, cons = sys.argv[1], sys.argv[2]
SEG = int(sys.argv[3]) if len(sys.argv) > 3 else 0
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
port = {}
seg_now = None
for ln in open(cons, errors='replace'):
    if '[nat] ' in ln:
        d = dict(KV.findall(ln))
        try:
            seg_now = int(d['seg'])
        except (KeyError, ValueError):
            seg_now = None
    elif '[nat2] ' in ln and seg_now == SEG:
        d = dict(KV.findall(ln))
        try:
            port[int(d['j'])] = int(d['g1c'])
        except (KeyError, ValueError):
            pass
og = [int(r['g1c']) for r in rows]
def pulses(seq):
    out = []
    j = 0
    while j < len(seq):
        if seq[j] != 0:
            k = j
            while k < len(seq) and seq[k] != 0:
                k += 1
            out.append((j, k - 1, seq[j]))
            j = k
        else:
            j += 1
    return out
pg = [port.get(j, 0) for j in range(len(rows))]
print('segment', SEG, 'orig rows', len(rows), 'port lines', len(port))
print('original g1c runs (first j, last j, value):', pulses(og)[:12])
print('port     g1c runs (first j, last j, value):', pulses(pg)[:12])
diff = [j for j in range(len(rows)) if og[j] != pg[j]]
print('ticks differing:', len(diff), diff[:20])
