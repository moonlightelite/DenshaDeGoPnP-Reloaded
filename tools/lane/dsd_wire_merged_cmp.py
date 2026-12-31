#!/usr/bin/env python3
"""dsd_wire_merged_cmp.py ORIG_DIR ORIG_FRAME IMPL_DIR IMPL_FRAME

The alpha-1 overhead-wire strips (the ones the original merges into the masked plane's batched draw: DrawBind bakes their vertices on the CPU into the absolute frame) of an original
capture against the implementation's: the original's merged triangles whose three texel coordinates are the wire model's (the uv set of the frame's direct strip draws) give the
absolute vertex positions; the implementation's alpha-1 strip draws (uMaskAlpha = 1, uFadeOut = 0, absolute float positions) give theirs. Printed: how many of the implementation's
strip vertices have a bit-identical position (x, y, z binary32) among the original's, and the position error of the rest to the nearest original vertex (mm).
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


def wire_uvs(cap):
    s = set()
    for d in cap.draws:
        a = cap.attr(d, "pos")
        if a is None or a["type"] != 5122 or d["prog"] != 7 or d["count"] not in (12, 6):
            continue
        uv = cap.verts(d, "uv")
        for u, v in uv:
            s.add((float(u), float(v)))
    return s


def main():
    co = R.load(sys.argv[1], int(sys.argv[2]))
    ci = R.load(sys.argv[3], int(sys.argv[4]))
    uvs = wire_uvs(co)
    ov = []
    for d in co.draws:
        a = co.attr(d, "pos")
        if a is None or a["type"] != 5126 or a["stride"] != 20 or d["prog"] != 7:
            continue
        pos, uv = co.verts(d, "pos"), co.verts(d, "uv")
        idx = co.indices(d).astype(np.int64) - a["geo"]["v0"]
        for tri in idx.reshape(-1, 3):
            if all((float(uv[i][0]), float(uv[i][1])) in uvs for i in tri):
                ov.extend(pos[i] for i in tri)
    ov = np.unique(np.array(ov, np.float32).reshape(-1, 3), axis=0) if ov else np.zeros((0, 3), np.float32)
    iv = []
    for d in ci.draws:
        u = d["uni"]
        if "uMaskAlpha" not in u or abs(u["uMaskAlpha"]["v"][0] - 1.0) > 1e-6 or abs(u.get("uAlphaRef", {}).get("v", [0])[0] - 0.50196) > 1e-3:
            continue
        if abs(float(u["uFadeOut"]["v"][0])) > 1e-9:       # faded strips are direct draws (object-local positions)
            continue
        pos = ci.verts(d, "pos")
        if pos is not None and np.abs(pos).max() > 2000.0 and not np.all(pos == np.round(pos)):
            iv.extend(pos)
    iv = np.unique(np.array(iv, np.float32).reshape(-1, 3), axis=0) if iv else np.zeros((0, 3), np.float32)
    print("original merged wire vertices %d (unique positions), implementation alpha-1 strip vertices %d" % (len(ov), len(iv)))
    if len(ov) == 0 or len(iv) == 0:
        return
    ob = {tuple(v.view(np.uint32)) for v in ov}
    exact = sum(1 for v in iv if tuple(v.view(np.uint32)) in ob)
    t = cKDTree(ov.astype(np.float64))
    dd, _ = t.query(iv.astype(np.float64), k=1, distance_upper_bound=0.05)
    near = np.isfinite(dd)
    ib = {tuple(v.view(np.uint32)) for v in iv}
    reproduced = sum(1 for v in ov if tuple(v.view(np.uint32)) in ib)
    print("ORIGINAL merged vertices reproduced bit for bit by the implementation: %d / %d (%.1f %%)" % (reproduced, len(ov), 100.0 * reproduced / len(ov)))
    print("implementation vertices bit-identical to an original merged vertex: %d / %d (the rest are strips the original does not draw: it culls them by PdbCheckBoundBox)" % (exact, len(iv)))
    print("within 50 mm of an original vertex: %d ; position error of those (mm): p50 %.3f p90 %.3f max %.3f" % (int(near.sum()), 1000 * np.percentile(dd[near], 50) if near.any() else 0, 1000 * np.percentile(dd[near], 90) if near.any() else 0, 1000 * dd[near].max() if near.any() else 0))


if __name__ == "__main__":
    main()
