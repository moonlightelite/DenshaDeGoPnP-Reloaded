#!/usr/bin/env python3
"""dsd_depth_study.py ORIG_DIR ORIG_FRAME IMPL_DIR IMPL_FRAME [--tol 2.0]

Offline depth study of one original / implementation frame pair (tools/lane/draw_stream_diff.py machinery): which triangle owns every pixel, and does the implementation's
owner correspond to the original's?  For every pixel owned by a matched scene triangle on both sides the implementation's owner is mapped to the original's source triangle
through the matching ('agree' = the original's owner is the matched partner of the implementation's owner). The implementation's triangles are rasterised under variants:

  as recorded            the implementation's own depth function (GL_LEQUAL) and draw order
  LESS                   GL_LESS (the original's state; the first draw wins a tie), same order
  LEQUAL, plane-major    the implementation's triangles stably re-sorted by texture key in the order the original draws its batches (sky, plane 0..n, then the masked EC1A plane)
  LESS, plane-major      both changes
  original LEQUAL        the ORIGINAL's own triangles rasterised with GL_LEQUAL: how many winners change by the function alone (the data's sensitivity)

and the disagreeing pixels are classified by the depth gap between the two triangles at the pixel (in 24-bit steps) and by whether the two triangles' texture keys are equal.
"""
import argparse
import copy
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, ".."))
import draw_stream_diff as D  # noqa: E402
import dsd_tris as T  # noqa: E402
import gldt_report as R  # noqa: E402


def permuted(t, perm):
    """A Tris-like copy with every per-triangle array reordered (rasterize_ids walks the arrays in index order)."""
    n = T.Tris()
    for name, val in t.__dict__.items():
        if isinstance(val, np.ndarray) and val.shape[:1] == (len(t.draw),):
            setattr(n, name, val[perm])
        else:
            setattr(n, name, val)
    return n


def rasterize_q(tris, cap, quant=24, W=D.W, H=D.H):
    """D.rasterize_ids with the interpolated depth rounded to a `quant`-bit depth buffer (the GPU compares fixed-point values: coplanar layers closer than one step tie)."""
    ids = np.full((H, W), -1, dtype=np.int32)
    zb = np.full((H, W), np.inf, dtype=np.float64)
    n = len(tris.draw)
    cur = -1
    test = wr = False
    func = 0x201
    hud = np.isin(tris.klass, ("hud-tex", "hud-flat"))
    noown = np.zeros(n, dtype=bool)
    for di in np.unique(tris.draw):
        d = cap.draws[int(di)]
        if d["en"]["blend"] and d["blend"][1] == D.GL_ONE:
            noown[tris.draw == di] = True
    noown |= tris.alpha <= 0.001
    noown |= tris.klass == "masked-dead"
    scale = float((1 << quant) - 1)
    for i in range(n):
        if hud[i] or noown[i]:
            continue
        di = int(tris.draw[i])
        if di != cur:
            cur = di
            d = cap.draws[di]
            test = bool(d["en"]["depth"])
            func = d["depth"][0]
            wr = bool(d["depth"][1]) and test
        xs, ys, z = tris.sx[i], tris.sy[i], tris.z[i]
        if not (np.isfinite(xs).all() and np.isfinite(ys).all()):
            continue
        x0, x1 = max(int(np.floor(xs.min())), 0), min(int(np.ceil(xs.max())), W)
        y0, y1 = max(int(np.floor(ys.min())), 0), min(int(np.ceil(ys.max())), H)
        if x1 <= x0 or y1 <= y0:
            continue
        (ax, bx, cx), (ay, by, cy) = xs, ys
        den = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy)
        if abs(den) < 1e-12:
            continue
        X, Y = np.meshgrid(np.arange(x0, x1) + 0.5, np.arange(y0, y1) + 0.5)
        l0 = ((by - cy) * (X - cx) + (cx - bx) * (Y - cy)) / den
        l1 = ((cy - ay) * (X - cx) + (ax - cx) * (Y - cy)) / den
        l2 = 1.0 - l0 - l1
        m = (l0 >= -1e-6) & (l1 >= -1e-6) & (l2 >= -1e-6)
        if not m.any():
            continue
        zz = l0 * z[0] + l1 * z[1] + l2 * z[2]
        zz = np.round(zz * scale) / scale if quant else zz
        sub = zb[y0:y1, x0:x1]
        if test:
            m &= {0x201: zz < sub, 0x203: zz <= sub, 0x207: np.ones_like(m)}.get(func, zz < sub)
        if not m.any():
            continue
        ids[y0:y1, x0:x1][m] = i
        if wr:
            sub[m] = zz[m]
    return ids, zb


def with_depth_func(cap, func):
    c = copy.deepcopy(cap)
    for d in c.draws:
        if d["en"]["depth"]:
            d["depth"][0] = func
    return c


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("orig")
    ap.add_argument("of")
    ap.add_argument("impl")
    ap.add_argument("if_")
    ap.add_argument("--tol", type=float, default=2.0)
    ap.add_argument("--quant", type=int, default=24, help="depth buffer bits of the rasteriser (0 = float depth)")
    a = ap.parse_args()
    co = R.load(a.orig, None if a.of == "-" else int(a.of))
    ci = R.load(a.impl, None if a.if_ == "-" else int(a.if_))
    A, B = T.extract(co), T.extract(ci)
    for t, cap in ((A, co), (B, ci)):
        su = D.sky_end(cap)
        t.klass = np.array([D.draw_class(cap, cap.draws[int(d)], int(d) == 0, str(k), int(d), su) for d, k in zip(t.draw, t.tkey)], dtype=object)
    SA, SB = D.aggregate(A), D.aggregate(B)
    pa, pb, da, db, ma, mb = D.match_all(SA, SB, a.tol, a.tol)
    partner = np.full(SB.n, -1)
    partner[pb] = pa
    QR = (lambda t, c: rasterize_q(t, c, a.quant)) if a.quant else D.rasterize_ids
    idsA, zbA = QR(A, co)
    sel = idsA >= 0
    orig_src = np.full(idsA.shape, -1)
    orig_src[sel] = SA.inv[idsA[sel]]
    zbufA = None

    # draw order of the original's batches: first appearance of every texture key among its scene draws
    order_key = {}
    for k in A.tkey:
        order_key.setdefault(str(k), len(order_key))
    rank = np.array([order_key.get(str(k), len(order_key)) for k in B.tkey])
    hud = np.isin(B.klass, ("hud-tex", "hud-flat"))
    sky = np.isin(B.klass, ("sky", "sky2d"))
    # plane-major: sky first (keeps its place), scene triangles by (rank, original order), the hud last
    key = np.where(sky, -1, np.where(hud, 10 ** 6, rank))
    perm_pm = np.argsort(key, kind="stable")

    def run(name, tris, cap, perm=None):
        ids, zbI = QR(tris, cap)
        run.zb = zbI
        if perm is not None:
            ids = np.where(ids >= 0, perm[np.clip(ids, 0, None)], -1)
        m = ids >= 0
        impl_src = np.full(ids.shape, -1)
        impl_src[m] = SB.inv[ids[m]]
        mapped = np.full(ids.shape, -2)
        mapped[m] = partner[impl_src[m]]
        both = m & sel & (mapped >= 0)
        agree = both & (mapped == orig_src)
        print("%-24s pixels with an owner on both sides: %7d   same triangle %7d (%.2f %%)   different %6d" % (name, int(both.sum()), int(agree.sum()),
                                                                                                             100.0 * agree.sum() / max(both.sum(), 1), int((both & ~agree).sum())))
        return ids, both & ~agree

    ci_leq, ci_less = with_depth_func(ci, 0x203), with_depth_func(ci, 0x201)
    run("as recorded", B, ci)
    ids_less, dis_less = run("LESS", B, ci_less)
    run("LEQUAL (forced)", B, ci_leq)
    Bp = permuted(B, perm_pm)
    run("LEQUAL, plane-major", Bp, ci_leq, perm_pm)
    ids_pm, dis_pm = run("LESS, plane-major", Bp, ci_less, perm_pm)
    # the world triangles in reverse draw order (sky first, hud last): LESS then resolves the ties the way LEQUAL does in the forward order
    # (the sky classes keep their place at the front: the ring is drawn with the depth test off, so reversing it behind the world would paint it over everything)
    sky_idx = np.where(sky & ~hud)[0]
    world_idx = np.where(~hud & ~sky)[0]
    perm_rev = np.concatenate([sky_idx, world_idx[::-1], np.where(hud)[0]])
    Br = permuted(B, perm_rev)
    run("LESS, reversed order", Br, ci_less, perm_rev)
    run("LEQUAL, reversed order", Br, ci_leq, perm_rev)
    # the original rasterised with GL_LEQUAL: how many of its own winners change by the function alone
    co_leq = with_depth_func(co, 0x203)
    idsA_leq, _ = QR(A, co_leq)
    ch = (idsA >= 0) & (idsA_leq >= 0) & (SA.inv[np.clip(idsA, 0, None)] != SA.inv[np.clip(idsA_leq, 0, None)])
    print("%-24s the original's own winners that change under GL_LEQUAL: %d of %d scene pixels (%.2f %%)" % ("original LEQUAL", int(ch.sum()), int((idsA >= 0).sum()), 100.0 * ch.sum() / max((idsA >= 0).sum(), 1)))
    # the depth gap (24-bit steps) between the two owners at the pixels LESS gets wrong
    ids_l, dis_l = run("LESS (again)", B, ci_less)
    zbB = run.zb
    if zbA is not None and zbB is not None and dis_l.any():
        gap = np.abs(zbA[dis_l] - zbB[dis_l]) * float((1 << 24) - 1)
        edges = [1, 4, 16, 64, 256, 1024, 4096]
        h = [int((gap <= e).sum()) for e in edges]
        print("  depth gap between the two owners at the %d wrong pixels (24-bit steps; 1 step = 0.6 um at 5 m, 0.02 mm at 30 m, 0.24 mm at 100 m): " % len(gap) +
              ", ".join("<= %d: %d (%.1f %%)" % (e, v, 100.0 * v / len(gap)) for e, v in zip(edges, h)) + ", more: %d" % (len(gap) - h[-1]))
    # classify the pixels the best variant still gets wrong
    for name, dis, ids in (("LESS", dis_less, ids_less), ("LESS, plane-major", dis_pm, ids_pm)):
        if not dis.any():
            continue
        ys, xs = np.nonzero(dis)
        same_key = 0
        okey = SA.tkey
        ikey = SB.tkey
        for y, x in zip(ys, xs):
            oi = orig_src[y, x]
            ii = SB.inv[ids[y, x]] if ids[y, x] >= 0 else -1
            if ii >= 0 and str(okey[oi]) == str(ikey[ii]):
                same_key += 1
        print("  %s: %d wrong pixels, %d of them between triangles of the same texture key (%.1f %%)" % (name, len(ys), same_key, 100.0 * same_key / max(len(ys), 1)))


if __name__ == "__main__":
    main()
