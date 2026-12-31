#!/usr/bin/env python3
"""ring_phase.py ORIGDIR FRAME0 FRAME1 IMPLDIR IMPLFRAME : for the original's ring frames FRAME0..FRAME1, the uMVPMatrix of a few direct draws (first 12 entries equal to the implementation's draw of the same object)
against the implementation's: max abs difference of the 16 entries per frame (which ring frame is the camera phase of the implementation's frame)."""
import os
import sys

import numpy as np

REPO = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
sys.path.insert(0, os.path.join(REPO, "tools", "lane"))
sys.path.insert(0, os.path.join(REPO, "tools"))
import gldt_report as R  # noqa: E402


def mats(cap):
    out = []
    for i, d in enumerate(cap.draws):
        if not d["en"]["depth"] or d["prog"] in (1, 4, 12):
            continue
        m = d["uni"].get("uMVPMatrix") or d["uni"].get("uMvp")
        if m is None:
            continue
        m = np.array(m["v"], dtype=np.float64)
        if abs(m[15] - 1.0) < 1e-6 or d["count"] > 3000:
            continue
        out.append((i, m))
    return out


p = R.load(sys.argv[4], int(sys.argv[5]))
PM = mats(p)
for f in range(int(sys.argv[2]), int(sys.argv[3]) + 1):
    o = R.load(sys.argv[1], f)
    OM = mats(o)
    diffs = []
    for i, m in OM:
        best = None
        for j, mj in PM:
            if np.abs(m[:12] - mj[:12]).max() < 1e-5:
                dd = float(np.abs(m[12:] - mj[12:]).max())
                if best is None or dd < best:
                    best = dd
        if best is not None:
            diffs.append(best)
    diffs = np.array(diffs)
    print("ring %d: %d matched direct draws, translation column max diff: median %.6f min %.6f max %.6f; exact (==0) %d" % (f, len(diffs), np.median(diffs), diffs.min(), diffs.max(), int((diffs == 0).sum())))
