#!/usr/bin/env python3
"""swf_offscan.py HOLD PORTDIR [CAPPREFIX]: whole-frame error of the port's Windows shots (swf_winpix.sh, a wide MARGIN) against the original's ring shot of each capture as a function of the swap offset d
(port swap S + d), one line per capture: the offset of the minimum and the curve. A replay frame that is N frames early / late in the port shows its minimum at the standard harness offset (+1) + N.
Pure numpy; the swaps S come from the pass-1 console of the hold (`[nat] f= swap= seg= j=`), the original's shot from the ring copy of the capture."""
import gzip
import json
import os
import re
import sys

import numpy as np

hold, pdir = sys.argv[1], sys.argv[2]
prefix = sys.argv[3] if len(sys.argv) > 3 else ""
run = "/code/lane_wt/swf/orig/%s" % hold
con = "/code/lane_wt/swf/winpix/%s/p1/%s_px1.console.txt" % (hold, hold)


def read_ppm(path):
    op = gzip.open if path.endswith(".gz") else open
    with op(path, "rb") as f:
        data = f.read()
    m = re.match(rb"P6\s+(\d+)\s+(\d+)\s+(\d+)\s", data)
    w, h = int(m.group(1)), int(m.group(2))
    return np.frombuffer(data[m.end():], dtype=np.uint8, count=w * h * 3).reshape(h, w, 3)


plan = json.load(open(os.path.join(run, "plan", "plan.json")))
swap = {}
for ln in open(con, errors="replace"):
    m = re.search(r"\[nat\] f=(\d+) swap=(\d+) seg=(-?\d+) j=(\d+) ", ln)
    if m:
        swap[(int(m.group(3)), int(m.group(4)))] = int(m.group(2))
for c in plan["captures"]:
    if not c["tag"].startswith(prefix):
        continue
    S = swap.get((c["seg"], c["j"]))
    osh = None
    for suf in ("", ".gz"):
        p = os.path.join(run, "gl", c["tag"], "shot_%d.ppm%s" % (c["swapno"], suf))
        if os.path.exists(p):
            osh = p
            break
    if S is None or osh is None:
        continue
    o = read_ppm(osh).astype(np.int16)
    curve = {}
    for d in range(-16, 17):
        pp = os.path.join(pdir, "sw_%05d.ppm" % (S + d))
        if os.path.exists(pp):
            curve[d] = float(np.abs(o - read_ppm(pp).astype(np.int16)).mean())
    if not curve:
        continue
    dmin = min(curve, key=curve.get)
    print("%-6s S=%d best d %+d MAE %.3f | %s" % (c["tag"], S, dmin, curve[dmin], " ".join("%+d:%.2f" % (d, curve[d]) for d in sorted(curve) if abs(d - dmin) <= 3)))
