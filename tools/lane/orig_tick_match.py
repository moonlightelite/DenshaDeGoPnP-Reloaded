#!/usr/bin/env python3
"""orig_tick_match.py REF.png SEQ_RUN_DIR [--smode 3] [--lo N --hi M]

Which game tick is a harness frame? Compares REF (an original frame taken by a free-running harness, e.g. local/research/captures/2026-10-17_inplay/orig_p0.png) with the
ORIGINAL's tick-exact stops of a sequence capture (SEQ_RUN_DIR = the fetched run of tools/lane/orig_gldt_seq.sh: stops.jsonl + shots/snap/<tag>/shot_*.ppm) in the HUD regions
that carry a phase: the limit / ATC badge group (blinks with a 40-tick period from the HUD slide-in), the navi strip, the clocks, the dial, the stop box, the life icons, ...
One line per stop with sMode == --smode and sCnt in [lo, hi]: stop tag, startMapFunc counter, game clock (secs, timecnt) and the mean absolute error per region (0..255).
A region at 0.00 over a run of stops says the two originals show the same HUD state there (e.g. dial / stop box / limit label at 0.00 = same lever, same limit); the badge
column is a 40-tick sawtooth whose minima give the candidate sCnt values (mod 40); the clock second then picks one.
"""
import json
import os
import sys

import numpy as np
from PIL import Image

ROIS = {"badges": (1030, 545, 1250, 700), "navi": (1075, 230, 1245, 550), "limlabel": (0, 395, 215, 447), "clocks": (870, 142, 1280, 215),
        "life": (880, 92, 1240, 142), "panel": (45, 140, 200, 290), "stopbox": (285, 540, 575, 660), "dial": (0, 440, 295, 665), "chain": (1085, 0, 1280, 100)}


def main():
    a = sys.argv[1:]
    smode = "3"
    lo, hi = 0, 10 ** 9
    if "--smode" in a:
        smode = a[a.index("--smode") + 1]
    if "--lo" in a:
        lo = int(a[a.index("--lo") + 1])
    if "--hi" in a:
        hi = int(a[a.index("--hi") + 1])
    ref = np.asarray(Image.open(a[0]).convert("RGB")).astype(int)
    run = a[1]
    for line in open(os.path.join(run, "stops.jsonl")):
        r = json.loads(line)
        try:
            sc = int(r.get("w_sCnt", "0"))
        except ValueError:
            continue
        d = os.path.join(run, "shots", "snap", r["tag"])
        if not os.path.isdir(d) or r.get("w_sMode") != smode or not (lo <= sc <= hi):
            continue
        fs = [f for f in os.listdir(d) if f.endswith(".ppm")]
        if not fs:
            continue
        im = np.asarray(Image.open(os.path.join(d, fs[0])).convert("RGB")).astype(int)
        out = {k: np.abs(ref[y0:y1, x0:x1] - im[y0:y1, x0:x1]).mean() for k, (x0, y0, x1, y1) in ROIS.items()}
        print(r["tag"], sc, r.get("w_secs"), r.get("w_tcnt"), " ".join("%s=%.2f" % (k, v) for k, v in out.items()))


if __name__ == "__main__":
    main()
