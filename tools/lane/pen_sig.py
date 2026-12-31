#!/usr/bin/env python3
"""pen_sig.py RUNDIR: every occurrence of the penalty-SE signature (alBufferData ... 1101 5f34 32c8 followed by 34fc, subLifePoint -> SePlay 0x3b) in the original's audio.log,
mapped to the logic row (clock secs:tcnt) it falls in, next to the life register of the rows around it (a penalty whose charge was restored inside the frame shows no drop)."""
import csv, sys, bisect
base = sys.argv[1].rstrip('/') + '/'
rows = [r for r in csv.DictReader(open(base + 'timeline.csv', newline='')) if r['mmm'] == '2']
tus = [int(r['t_us']) for r in rows]
sig = []
prev = None
for ln in open(base + 'audio.log', errors='replace'):
    p = ln.split()
    if len(p) > 8 and p[0] == 'AL' and p[3] == 'ev=-1' and p[4] == 'alBufferData' and p[6] == '1101':
        t = int(p[2])
        if p[7] == '5f34':
            prev = t
        elif p[7] == '34fc' and prev is not None and t - prev < 5000:
            sig.append(prev)
            prev = None
print('signatures:', len(sig))
for t in sig:
    i = bisect.bisect_left(tus, t)   # the first row whose snapshot is at or after the SE: the frame that played it
    if i >= len(rows):
        continue
    r = rows[i]
    lf = [rows[k]['life'] for k in range(max(0, i - 2), min(len(rows), i + 3))]
    print('SE before row L=%s clock %s:%s  life rows i-2..i+2 = %s' % (r['L'], r['secs'], r['tcnt'], ','.join(lf)))
