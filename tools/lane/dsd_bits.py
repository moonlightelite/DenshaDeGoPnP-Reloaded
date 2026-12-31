#!/usr/bin/env python3
"""dsd_bits.py ORIG_CAPTURE_DIR ORIG_FRAME IMPL_CAPTURE_DIR IMPL_FRAME

Bit-level comparison of the two captures' world input data (the draw-stream diff compares screen positions; this tells WHICH bits differ):
  1. the uMVPMatrix of the first world draw with a merged (DrawBind) vertex stream: every entry as a binary32 bit pattern, the difference in ulps;
  2. the absolute world vertices of the merged streams (the original's stride-20 float positions, the implementation's float positions): every original vertex is
     paired with the nearest implementation vertex within 4 mm and x / z are compared in ulps (the table of local/research/vertex_precision_2026-11-11.md);
  3. the clip-space position error a difference of these two inputs produces, by view depth w (float64 evaluation of the recorded data, the same as draw_stream_diff.py):
     matrix only (implementation matrix, original vertices), vertex only (original matrix, implementation vertices), both.
"""
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))
import gldt_report as R  # noqa: E402

try:
    from scipy.spatial import cKDTree
except ImportError:  # pragma: no cover
    cKDTree = None


def mono(a):
    a = np.asarray(a, np.float32).view(np.int32).astype(np.int64)
    return np.where(a < 0, -(a & 0x7FFFFFFF), a)


def first_bind_mvp(cap):
    for d in cap.draws:
        v = d.get("uni", {}).get("uMVPMatrix") or d.get("uni", {}).get("uMvp")
        if v and len(v["v"]) == 16 and abs(v["v"][15]) > 100 and d["en"]["depth"]:
            return np.array(v["v"], np.float32)
    return None


def merged_world_vertices(cap, impl):
    out = []
    for d in cap.draws:
        a = cap.attr(d, "pos")
        if a is None or a["type"] != 5126 or not d["en"]["depth"]:
            continue
        if not impl and a["stride"] != 20:
            continue
        pos = cap.verts(d, "pos")
        if pos is None or pos.shape[1] < 3:
            continue
        out.append(pos[:, :3])
    if not out:
        return np.zeros((0, 3), np.float32)
    v = np.unique(np.concatenate(out), axis=0)
    return v[(np.abs(v) < 1e5).all(1)]


def main():
    o = R.load(sys.argv[1], int(sys.argv[2]))
    p = R.load(sys.argv[3], int(sys.argv[4]))
    mo, mp = first_bind_mvp(o), first_bind_mvp(p)
    print("uMVPMatrix of the first merged world draw (GL upload order, column-major): original bits / implementation bits / ulp difference")
    exact = 0
    for i in range(16):
        c, r = divmod(i, 4)
        u = int(mono([mp[i]])[0] - mono([mo[i]])[0])
        exact += u == 0
        print("  [%d][%d]  %08x  %08x  %+d ulp   (%.9g vs %.9g)" % (r, c, np.float32(mo[i]).view(np.uint32), np.float32(mp[i]).view(np.uint32), u, mo[i], mp[i]))
    print("entries bit-identical: %d / 16" % exact)
    ov, pv = merged_world_vertices(o, False), merged_world_vertices(p, True)
    t = cKDTree(pv.astype(np.float64))
    dd, ii = t.query(ov.astype(np.float64), k=1, distance_upper_bound=0.004)
    ok = np.isfinite(dd)
    O, P = ov[ok], pv[ii[ok]]
    print("\nworld vertices: %d original merged vertices, %d paired with an implementation vertex within 4 mm" % (len(ov), ok.sum()))
    for ax, name in ((0, "x"), (2, "z")):
        u = mono(P[:, ax]) - mono(O[:, ax])
        h = {k: int((np.clip(u, -3, 3) == k).sum()) for k in range(-3, 4)}
        print("  %s: ulp difference histogram (clipped at +-3): %s ; bit-identical %.1f %%" % (name, h, 100.0 * np.mean(u == 0)))
    Oh = np.c_[O.astype(np.float64), np.ones(len(O))]

    def scr(M, X):
        h = np.c_[X.astype(np.float64), np.ones(len(X))] @ M.astype(np.float64).reshape(4, 4)   # GL upload order: reshape(4, 4) is the transpose of the matrix
        return np.stack([(h[:, 0] / h[:, 3] * 0.5 + 0.5) * 1280, (h[:, 1] / h[:, 3] * 0.5 + 0.5) * 720], 1), h[:, 3]
    so, wo = scr(mo, O)
    cases = (("matrix only (implementation matrix, original vertices)", scr(mp, O)[0]),
             ("vertex only (original matrix, implementation vertices)", scr(mo, P)[0]),
             ("both", scr(mp, P)[0]))
    def zwin(M, X):
        h = np.c_[X.astype(np.float64), np.ones(len(X))] @ M.astype(np.float64).reshape(4, 4)
        return 0.5 + 0.5 * h[:, 2] / h[:, 3]
    zo, zp = zwin(mo, O), zwin(mp, P)
    lsb = np.abs(zp - zo) * float(1 << 24)   # a 24-bit depth buffer
    print("\nwindow-depth difference of the paired vertices in 24-bit depth steps (the original's window z = 0.5 + 0.5 * clip.z / clip.w), by view depth w:")
    for lo, hi in ((0.5, 10), (10, 30), (30, 80), (80, 200), (200, 1e9)):
        m = (wo >= lo) & (wo < hi)
        if m.sum():
            print("    w in [%g,%g): n %5d  p50 %.1f  p90 %.1f  max %.0f steps" % (lo, hi, m.sum(), *np.percentile(lsb[m], [50, 90, 100])))
    print("\nscreen position error (px) of the paired vertices by view depth w:")
    for name, s in cases:
        e = np.hypot(*(s - so).T)
        print("  " + name)
        for lo, hi in ((0.5, 10), (10, 30), (30, 80), (80, 200), (200, 1e9)):
            m = (wo >= lo) & (wo < hi)
            if m.sum():
                print("    w in [%g,%g): n %5d  p50 %.4f  p90 %.4f  max %.3f px" % (lo, hi, m.sum(), *np.percentile(e[m], [50, 90, 100])))


if __name__ == "__main__":
    main()
