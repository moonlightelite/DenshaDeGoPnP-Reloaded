#!/usr/bin/env python3
# enjoy_poll_trace.py POLL_LOG FROM_LINE TO_LINE [keys...]  : condensed trace of the POLL lines (one per game frame) of the original's capture
# (tools/lane/orig_enjoy_capture.sh): prints t (s since the first line of the window) and the chosen keys whenever one of them changes.
import sys
log, a, b = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
keys = sys.argv[4:] or ["ls", "cnt", "subp", "p0s", "p0i", "p0f", "p0l", "p1s", "p1i", "p1f", "p1l", "icm", "icm2"]
t0 = None
last = None
n = 0
for i, ln in enumerate(open(log), 1):
    if i < a or i > b or " POLL " not in ln:
        continue
    t = float(ln.split()[0])
    d = dict(kv.split("=", 1) for kv in ln.split(" POLL ", 1)[1].split())
    if t0 is None:
        t0 = t
    cur = tuple(d.get(k) for k in keys)
    if cur != last:
        print("%7.3f L%-5d %s" % (t - t0, i, " ".join("%s=%s" % (k, v) for k, v in zip(keys, cur))))
        last = cur
        n += 1
print("(%d changes)" % n)
