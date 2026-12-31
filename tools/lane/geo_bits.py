#!/usr/bin/env python3
"""geo_bits.py ORIG_DIR ORIG_FRAME IMPL_DIR IMPL_FRAME IMPL_LABELS

Per object class of the implementation (DGF_DRAWLABEL label stem: oki / rail / wire-strip / ground-fill / ...), how many of the implementation's world vertices
are BIT-IDENTICAL members of the original's merged world vertex set (stride-20 float positions of the DrawBind streams), how many have a counterpart within
4 mm (with the ulp difference per axis) and how many have none; then the reverse direction: the original's merged vertices (per draw) that no implementation
vertex is within 4 mm of.  Every count is given for all vertices and for the vertices in FRONT of the camera (w > 0 and inside the clip box with a 15 % margin: the
original merges whole objects behind the camera too, which the port culls, so the behind-camera part is not a visible difference).
wire-strip / sky / trains are direct draws in the original (int16 local vertices, per-draw MVP): their rows against the merged set mean nothing.
"""
import collections
import os
import re
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))
sys.path.insert(0, HERE)
import gldt_report as R  # noqa: E402
from draw_stream_diff import load_labels  # noqa: E402
from scipy.spatial import cKDTree  # noqa: E402


def mono(a):
    a = np.asarray(a, np.float32).view(np.int32).astype(np.int64)
    return np.where(a < 0, -(a & 0x7FFFFFFF), a)


def first_bind_mvp(cap):
    for d in cap.draws:
        v = d.get("uni", {}).get("uMVPMatrix") or d.get("uni", {}).get("uMvp")
        if v and len(v["v"]) == 16 and abs(v["v"][15]) > 100 and d["en"]["depth"]:
            return np.array(v["v"], np.float64).reshape(4, 4).T
    return None


def infront(mvp, v):
    h = np.c_[v.astype(np.float64), np.ones(len(v))] @ mvp.T
    w = h[:, 3]
    with np.errstate(divide="ignore", invalid="ignore"):
        x, y = h[:, 0] / w, h[:, 1] / w
    return (w > 0) & (np.abs(x) < 1.15) & (np.abs(y) < 1.15)


def orig_merged(cap):
    out = []
    for d in cap.draws:
        a = cap.attr(d, "pos")
        if a is None or a["type"] != 5126 or not d["en"]["depth"] or a["stride"] != 20:
            continue
        pos = cap.verts(d, "pos")
        if pos is None or pos.shape[1] < 3:
            continue
        out.append(pos[:, :3])
    v = np.unique(np.concatenate(out), axis=0)
    return v[(np.abs(v) < 1e5).all(1)]


def stem(lab):
    return re.split(r"[ =]", lab)[0]


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    o = R.load(args[0], int(args[1]))
    p = R.load(args[2], int(args[3]))
    labs, blk = load_labels(args[4], p.frame, len(p.draws))
    mvp = first_bind_mvp(o)
    M = orig_merged(o)
    Mset = set(map(tuple, M.view(np.uint32).tolist()))
    tree = cKDTree(M.astype(np.float64))
    print("original merged world vertices: %d (%d in front of the camera)" % (len(M), infront(mvp, M).sum()))
    byclass = collections.defaultdict(list)
    allp = []
    for i, d in enumerate(p.draws):
        pos = p.verts(d, "pos")
        if pos is None or pos.shape[1] < 3 or not d["en"]["depth"]:
            continue
        allp.append(pos[:, :3])
        if labs[i]:
            byclass[stem(labs[i])].append(pos[:, :3])
    print("\nimplementation vertices (unique per class); 'front' = in front of the camera")
    print("| class | verts (front) | bit-identical (front) | within 4 mm, not identical (front) | no counterpart (front) |")
    print("|---|---:|---:|---:|---:|")
    tot = np.zeros(8, int)
    for c, lst in sorted(byclass.items()):
        v = np.unique(np.concatenate(lst), axis=0)
        v = v[(np.abs(v) < 1e5).all(1)]
        if len(v) == 0:
            continue
        fr = infront(mvp, v)
        ident = np.array([t in Mset for t in map(tuple, v.view(np.uint32).tolist())])
        dd, ii = tree.query(v.astype(np.float64), k=1, distance_upper_bound=0.004)
        near = np.isfinite(dd) & ~ident
        none = ~np.isfinite(dd) & ~ident
        print("| %s | %d (%d) | %d (%d) %.1f %% | %d (%d) | %d (%d) |" % (c, len(v), fr.sum(), ident.sum(), (ident & fr).sum(), 100.0 * ident.mean(),
                                                                  near.sum(), (near & fr).sum(), none.sum(), (none & fr).sum()))
        tot += np.array([len(v), fr.sum(), ident.sum(), (ident & fr).sum(), near.sum(), (near & fr).sum(), none.sum(), (none & fr).sum()])
        if near.any() and "--ulp" in sys.argv:
            O = M[ii[near]]
            P = v[near]
            hs = []
            for ax in range(3):
                u = mono(P[:, ax]) - mono(O[:, ax])
                hs.append(" ".join("%s%d:%d" % ("+" if k > 0 else "", k, int((np.clip(u, -3, 3) == k).sum())) for k in range(-3, 4)))
            print("|   ulp diff x / y / z (clipped +-3) | %s | %s | %s |" % tuple(hs))
    print("| ALL | %d (%d) | %d (%d) | %d (%d) | %d (%d) |" % tuple(tot[[0, 1, 2, 3, 4, 5, 6, 7]]))
    P = np.unique(np.concatenate(allp), axis=0)
    P = P[(np.abs(P) < 1e5).all(1)]
    ptree = cKDTree(P.astype(np.float64))
    print("\nreverse: original merged vertices with no implementation vertex (any class) within 4 mm; per original draw, vertices unique per draw; front = in front of the camera")
    print("| orig draw | texture | verts (front) | no counterpart (front) | share of front |")
    print("|---|---|---:|---:|---:|")
    rows = []
    tv = tn = tfv = tfn = 0
    for i, d in enumerate(o.draws):
        a = o.attr(d, "pos")
        if a is None or a["type"] != 5126 or not d["en"]["depth"] or a["stride"] != 20:
            continue
        pos = o.verts(d, "pos")
        if pos is None or pos.shape[1] < 3:
            continue
        v = np.unique(pos[:, :3], axis=0)
        v = v[(np.abs(v) < 1e5).all(1)]
        dd, ii = ptree.query(v.astype(np.float64), k=1, distance_upper_bound=0.004)
        miss = ~np.isfinite(dd)
        fr = infront(mvp, v)
        tex = "-"
        if d.get("tex"):
            t0 = d["tex"][0]
            tt = o.tex.get(t0.get("id"), {})
            tex = "%sx%s" % (tt.get("w", "?"), tt.get("h", "?"))
        rows.append((int((miss & fr).sum()), i, tex, len(v), int(fr.sum()), int(miss.sum())))
        tv += len(v); tn += int(miss.sum()); tfv += int(fr.sum()); tfn += int((miss & fr).sum())
    for nf, i, tex, nv, nfr, n in sorted(rows, reverse=True)[:12]:
        print("| %d | %s | %d (%d) | %d (%d) | %.1f %% |" % (i, tex, nv, nfr, n, nf, 100.0 * nf / max(nfr, 1)))
    print("| ALL (sum over draws) | | %d (%d) | %d (%d) | %.1f %% |" % (tv, tfv, tn, tfn, 100.0 * tfn / max(tfv, 1)))


if __name__ == "__main__":
    main()
