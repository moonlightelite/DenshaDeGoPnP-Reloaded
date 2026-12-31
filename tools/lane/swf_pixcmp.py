#!/usr/bin/env python3
"""swf_pixcmp.py HOLD [PORTDIR]: whole-frame error of the port's Windows shots (swf_winpix.sh) against the original's ring shots, per capture, best swap of the +-2 window; writes
side-by-side PNGs (original | port | |diff| x4) to /code/lane_wt/swf/winpix/HOLD/cmp/."""
import gzip
import json
import os
import re
import sys

import numpy as np
from PIL import Image

hold = sys.argv[1]
run = "/code/lane_wt/swf/orig/%s" % hold
pdir = sys.argv[2] if len(sys.argv) > 2 else "/code/lane_wt/swf/winpix/%s/p2/%s_px2_d" % (hold, hold)
out = "/code/lane_wt/swf/winpix/%s/cmp" % hold
os.makedirs(out, exist_ok=True)


def read_ppm(path):
    op = gzip.open if path.endswith(".gz") else open
    with op(path, "rb") as f:
        data = f.read()
    m = re.match(rb"P6\s+(\d+)\s+(\d+)\s+(\d+)\s", data)
    w, h = int(m.group(1)), int(m.group(2))
    return np.frombuffer(data[m.end():], dtype=np.uint8, count=w * h * 3).reshape(h, w, 3)


plan = json.load(open(os.path.join(run, "plan", "plan.json")))
swap = {}
con = "/code/lane_wt/swf/winpix/%s/p1/%s_px1.console.txt" % (hold, hold)
for ln in open(con, errors="replace"):
    m = re.search(r"\[nat\] f=(\d+) swap=(\d+) seg=(-?\d+) j=(\d+) ", ln)
    if m:
        swap[(int(m.group(3)), int(m.group(4)))] = int(m.group(2))
rows = []
for c in plan["captures"]:
    if not c["tag"].startswith(os.environ.get("CAPFILTER", "")):
        continue
    S = swap.get((c["seg"], c["j"]))
    osh = None
    for suf in ("", ".gz"):
        p = os.path.join(run, "gl", c["tag"], "shot_%d.ppm%s" % (c["swapno"], suf))
        if os.path.exists(p):
            osh = p
            break
    if S is None or osh is None:
        print(c["tag"], "no pair (swap %s, orig shot %s)" % (S, osh))
        continue
    o = read_ppm(osh).astype(np.int16)
    best = None
    for d in range(-int(os.environ.get("MARGIN", "2")), int(os.environ.get("MARGIN", "2")) + 1):
        pp = os.path.join(pdir, "sw_%05d.ppm" % (S + d))
        if not os.path.exists(pp):
            continue
        i = read_ppm(pp).astype(np.int16)
        e = np.abs(o - i)
        mae = float(e.mean())
        if best is None or mae < best[0]:
            best = (mae, d, i, e)
    if best is None:
        continue
    mae, d, i, e = best
    px8 = int((e.max(axis=2) > 8).sum())
    rows.append((c["tag"], c["kind"], c["speed"], d, mae, px8))
    print("%-5s %-9s v=%5.1f km/h best swap offset %+d  MAE %.3f  px>8: %d" % (c["tag"], c["kind"], c["speed"] or 0, d, mae, px8))
    side = np.concatenate([o.astype(np.uint8), i.astype(np.uint8), np.clip(e * 4, 0, 255).astype(np.uint8)], axis=1)
    Image.fromarray(side).resize((side.shape[1] // 2, side.shape[0] // 2)).save(os.path.join(out, "%s.png" % c["tag"]))
json.dump(rows, open(os.path.join(out, "summary.json"), "w"))
