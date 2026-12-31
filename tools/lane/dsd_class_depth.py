#!/usr/bin/env python3
"""dsd_class_depth.py ORIG_DIR ORIG_FRAME IMPL_DIR IMPL_FRAME [--label impl_labels.txt] [--tol 2.0]

Per object label of the implementation (DGF_DRAWLABEL: wire-strip, rail, oki, sky, ...) and per draw class of the original (plane, masked, ...): the matched triangles of the
draw-stream diff (tools/lane/draw_stream_diff.py), how many agree to <= 0.02 px / <= 0.25 px, and the window-depth difference of the matched vertices in 24-bit depth steps
(0.5 + 0.5 * clip.z / clip.w times 2^24; 1 step = 0.6 um at 5 m, 0.02 mm at 30 m, 0.24 mm at 100 m): p50 / p90 / max, plus the fraction of vertices whose depth differs by 0 steps.
"""
import argparse
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, ".."))
import draw_stream_diff as D  # noqa: E402
import dsd_tris as T  # noqa: E402
import gldt_report as R  # noqa: E402


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("orig")
    ap.add_argument("of")
    ap.add_argument("impl")
    ap.add_argument("if_")
    ap.add_argument("--label", default=None)
    ap.add_argument("--tol", type=float, default=2.0)
    ap.add_argument("--detail", action="store_true", help="also one row per oki model")
    a = ap.parse_args()
    co = R.load(a.orig, None if a.of == "-" else int(a.of))
    ci = R.load(a.impl, None if a.if_ == "-" else int(a.if_))
    A, B = T.extract(co), T.extract(ci)
    for t, cap in ((A, co), (B, ci)):
        su = D.sky_end(cap)
        t.klass = np.array([D.draw_class(cap, cap.draws[int(d)], int(d) == 0, str(k), int(d), su) for d, k in zip(t.draw, t.tkey)], dtype=object)
    SA, SB = D.aggregate(A), D.aggregate(B)
    pa, pb, da, db, ma, mb = D.match_all(SA, SB, a.tol, a.tol)
    dpos, duv, perm = D.vertex_residuals(SA, pa, SB, pb)
    # window depth of the matched vertices under the chosen vertex permutation
    zdiff = np.zeros(len(pa))
    for pi, p in enumerate(D.PERMS):
        sel = perm == pi
        if sel.any():
            zdiff[sel] = np.abs(SA.z[pa][sel] - SB.z[pb][sel][:, p]).max(axis=1)
    zdiff *= float(1 << 24)
    unclipped = (SA.npieces[pa] == 1) & (SB.npieces[pb] == 1)
    labels = None
    if a.label:
        lab, _ = D.load_labels(a.label, ci.frame, len(ci.draws))
        if lab is not None:
            labels = np.array([lab[int(d)] if int(d) < len(lab) else "" for d in SB.draw], dtype=object)

    def row(name, sel):
        sel = sel & unclipped
        n = int(sel.sum())
        if n == 0:
            return
        e, z = dpos[sel], zdiff[sel]
        print("| %-22s | %6d | %6d (%5.1f %%) | %6d | %5d | %8.1f | %8.1f | %9.0f | %5.1f %% |" % (name, n, int((e <= 0.02).sum()), 100.0 * (e <= 0.02).mean(), int(((e > 0.02) & (e <= 0.25)).sum()), int((e > 0.25).sum()),
                                                                                                np.percentile(z, 50), np.percentile(z, 90), z.max(), 100.0 * (z < 0.5).mean()))

    print("| group | matched (unclipped) | <= 0.02 px | <= 0.25 px | > 0.25 px | depth p50 (steps) | p90 | max | vertices at 0 steps |")
    print("|---|---:|---:|---:|---:|---:|---:|---:|---:|")
    for k in sorted(set(SB.klass[pb])):
        row("class " + str(k), SB.klass[pb] == k)
    if labels is not None:
        fam = np.array([str(x).split(" ")[0] for x in labels], dtype=object)    # "oki mi=82 pl=4" -> "oki"
        for k in sorted(set(fam[pb])):
            if k:
                row("label " + str(k), fam[pb] == k)
        if a.detail:
            for k in sorted(set(labels[pb])):
                if k and " " in str(k):
                    row("  " + str(k), labels[pb] == k)


if __name__ == "__main__":
    main()
