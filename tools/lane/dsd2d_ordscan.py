#!/usr/bin/env python3
"""dsd2d_ordscan.py - draw-order conflicts of the 2D draw-stream diff, frame by frame, and the order of every matched record.

    dsd2d_ordscan.py scan  ORIG_DIR OF IMPL_DIR [LO HI]    for every implementation frame (LO..HI): matched / exact / near / draw-order conflicts against the original frame OF
    dsd2d_ordscan.py pairs ORIG_DIR OF IMPL_DIR IF         the overlapping matched records drawn in the other order, with both draw indices
    dsd2d_ordscan.py perm  ORIG_DIR OF IMPL_DIR IF         every inversion of the draw order of the matched records (not only the overlapping ones)

Why it exists (2026-11-11, local/research/leftovers_2d_2026-11-11.md): the navi strip's overlapping plates alternate their draw order every 60 frames (zsorttbl 0x429bd8 row =
counter / 60, hud_navi.h), so one original snapshot gives 0 conflicts against the port frames of one counter row and 15 against the others; `scan` shows both inside one
capture window and tells a draw-order BUG (conflicts in every frame) from a z-sort PHASE difference (conflicts that flip within the window).
"""
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, ".."))
import draw_stream_diff_2d as D  # noqa: E402
import gldt_report as R  # noqa: E402


def desc(rs, k):
    bb = rs.bbox[k]
    return "%s bb(%.0f,%.0f,%.0f,%.0f) a=%.2f d%d" % (rs.cls[k], bb[0], bb[1], bb[2], bb[3], rs.amean[k], rs.draw[k])


def main():
    if len(sys.argv) < 5:
        print(__doc__)
        return 2
    mode, od, of, idr = sys.argv[1], sys.argv[2], int(sys.argv[3]), sys.argv[4]
    A = D.load_records(R.load(od, of), True)
    if mode == "scan":
        lo = int(sys.argv[5]) if len(sys.argv) > 5 else 0
        hi = int(sys.argv[6]) if len(sys.argv) > 6 else 10 ** 9
        for f in D.frames_of(idr):
            if f < lo or f > hi:
                continue
            B = D.load_records(R.load(idr, f), True)
            d = D.diff_pair(A, B, 4.0)
            oc = D.order_conflicts(A, d["pa"], B, d["pb"])
            print("port frame %4d: records %3d matched %3d exact %3d near %3d conflicts %2d" % (f, B.n, len(d["pa"]), int(d["exact"].sum()), int(d["near"].sum()), len(oc)))
        return 0
    B = D.load_records(R.load(idr, int(sys.argv[5])), True)
    d = D.diff_pair(A, B, 4.0)
    pa, pb = d["pa"], d["pb"]
    if mode == "pairs":
        oc = D.order_conflicts(A, pa, B, pb)
        print("records orig %d port %d matched %d conflicts %d" % (A.n, B.n, len(pa), len(oc)))
        for (i, j) in oc:
            a1, a2, b1, b2 = pa[i], pa[j], pb[i], pb[j]
            lo_a, hi_a = (a1, a2) if a1 < a2 else (a2, a1)
            lo_b, hi_b = (b1, b2) if b1 < b2 else (b2, b1)
            print("orig: [%s] before [%s]\nport: [%s] before [%s]\n" % (desc(A, lo_a), desc(A, hi_a), desc(B, lo_b), desc(B, hi_b)))
        return 0
    if mode == "perm":
        o = np.argsort(pa)
        seq = pb[o]
        inv = [(int(o[i]), int(o[j])) for i in range(len(seq)) for j in range(i + 1, len(seq)) if seq[i] > seq[j]]
        print("matched %d, inversions %d" % (len(seq), len(inv)))
        for i, j in inv[:60]:
            print("orig [%s] < [%s];  port [%s] > [%s]" % (desc(A, pa[i]), desc(A, pa[j]), desc(B, pb[i]), desc(B, pb[j])))
        return 0
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main())
