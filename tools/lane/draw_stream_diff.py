#!/usr/bin/env python3
"""draw_stream_diff.py - draw-stream diff of an ORIGINAL and an IMPLEMENTATION GL capture of the same in-game frame.

    draw_stream_diff.py --orig DIR [--of N] --impl DIR [--if N] [--orig-png A.png --impl-png B.png] [--out OUTDIR]
                        [--tol-px 2.0] [--tol-uv 2.0] [--md OUT.md] [--label impl_labels.txt]

Input: two tools/gldraw_trace.c captures (fr_N.jsonl + geo_N.bin; the original through tools/lane/orig_route_multi.sh GLDT=1 or
orig_gldt_inplay.sh, the implementation under LD_PRELOAD=gldt.so, see tools/lane/README.md "Draw-stream diff").

The two draw lists cannot be compared draw by draw (the original issues one DrawElements per atlas plane, the implementation many
small DrawArrays), so every draw is reduced to SCREEN-SPACE TRIANGLES (tools/lane/dsd_tris.py: window position, depth, texel UV, effective
colour, texture key, draw state) and the two triangle sets are matched per texture key by the nearest centroid in (x, y, u, v):

    matched     a triangle of the other side within --tol-px / --tol-uv (mutual nearest); its vertex-wise residuals are measured
    orig-only   original triangle with no counterpart (geometry / texture the port does not draw there)
    impl-only   implementation triangle with no counterpart (extra geometry)

Per CLASS (draw class: hud, sky, plane = opaque atlas, masked = alpha-tested EC1A atlas, prop = small textured, flat, additive) the table
gives triangles, matched, residual classes (exact <= 0.02 px, near <= 0.25 px, off > 0.25 px), unmatched triangles and the VISIBLE
pixels the unmatched triangles own in a software id buffer (the recorded depth state; alpha-tested texels still own their pixel).
Matched pairs are also compared on state (blend, depth, cull, filters, wrap, alpha reference, colour, fade): every differing field is listed.
"""
import argparse
import collections
import json
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, ".."))
import dsd_pose as PS  # noqa: E402
import dsd_tex as TX  # noqa: E402
import dsd_tris as T  # noqa: E402
import gldt_report as R  # noqa: E402
import gldt_state_diff as SD  # noqa: E402

try:
    from scipy.spatial import cKDTree
except ImportError:  # pragma: no cover
    cKDTree = None

W, H = 1280, 720
GL_ONE = 1
GL_SRC_ALPHA = 0x302


# --------------------------------------------------------------------------- draw classes and state
def sky_end(cap):
    """Index of the first scene draw that samples an atlas (width >= 1024): the world draws before it are the sky (dome and far-background rings)."""
    for i, d in enumerate(cap.draws):
        t0 = T.tex_of(d, 0)
        if t0 is not None and t0["w"] >= 1024 and T.has_sampler(cap, d) and SD.classify(cap, d, i == 0) == "world" and d["en"]["depth"]:
            return i
    return 0


def draw_class(cap, d, first, tkey, di=-1, sky_until=0):
    k = SD.classify(cap, d, first)
    if k == "sky":
        return "sky2d"
    if di >= 0 and di < sky_until and k == "world":
        return "sky"
    # the 2D classes draw with the depth test off (every hud draw of the original does); an orthographic-looking matrix with the depth
    # test on is scene geometry in clip space (the implementation's ground-fill quads)
    if k in ("hud-tex", "hud-flat") and not d["en"]["depth"]:
        return k
    add = d["blend"][1] == GL_ONE and d["en"]["blend"]
    t0 = T.tex_of(d, 0)
    if t0 is None or not T.has_sampler(cap, d):
        base = "flat3d"
    elif "+" in tkey:
        base = "masked"
        # an alpha-tested draw whose fade alpha cannot exceed the reference (mask <= 1, so mask * a <= a <= uAlphaRef) is discarded whole:
        # the original issues these draws (the far catenary strips) but they change no pixel
        ar = T.uni(d, "uAlphaRef")
        ma = T.uni(d, "uMaskAlpha")
        if ar and (ma is None or ma[0] >= 0.5) and T.draw_alpha(d) <= ar[0]:
            base = "masked-dead"
    elif t0["w"] >= 1024:
        base = "plane"
    else:
        base = "prop"
    return base + ("+add" if add else "")


def state_dict(cap, d):
    e = d["en"]
    t0 = T.tex_of(d, 0)
    t1 = T.tex_of(d, 1)
    two = T.is_two_sampler(cap, d) and t1 is not None and t1["w"] > 1
    ar = T.uni(d, "uAlphaRef")
    zo = T.uni(d, "uZOffset")
    fs, fe = T.uni(d, "uFogStart"), T.uni(d, "uFogEnd")
    st = collections.OrderedDict()
    st["blend"] = "%d(%x,%x)" % (e["blend"], d["blend"][0], d["blend"][1]) if e["blend"] else "0"
    st["depth"] = "%d/%d/%x" % (e["depth"], d["depth"][1], d["depth"][0]) if e["depth"] else "0/%d" % d["depth"][1]
    st["cull"] = "%d(%x)" % (e["cull"], d["cull"][0]) if e["cull"] else "0"
    if t0:
        st["u0filter"] = "%x/%x" % (t0["min"], t0["mag"])
        st["u0wrap"] = "%x/%x" % (t0["ws"], t0["wt"])
    if two:
        st["u1filter"] = "%x/%x" % (t1["min"], t1["mag"])
        st["u1wrap"] = "%x/%x" % (t1["ws"], t1["wt"])
    st["aref"] = ("%.4f" % ar[0]) if ar and two else "-"
    st["zoff"] = ("%.4g" % zo[0]) if zo and zo[0] else "0"
    st["polyoff"] = str(e.get("polyoff", 0))
    st["cmask"] = "".join(str(x) for x in d["cmask"])
    st["fog"] = "1" if (fs and fe and fe[0] > fs[0]) else "0"
    return st


# --------------------------------------------------------------------------- object labels of the implementation (DGF_DRAWLABEL)
def load_labels(path, frame, ndraws):
    """Per-draw label list of the implementation capture from a DGF_DRAWLABEL file: blocks 'F <swap> total <n>' + '<first draw> <label>' lines.
    The block whose swap number is nearest to the capture's frame (the file is written when the frame is BUILT, the recorder numbers it when it is
    PRESENTED, so the two differ by a small constant) is used; draws from `total` on (the hud job) get no label."""
    blocks, cur = [], None
    for line in open(path):
        if line.startswith("F "):
            parts = line.split()
            cur = {"swap": int(parts[1]), "total": int(parts[3]), "marks": []}
            blocks.append(cur)
        elif cur is not None and line.strip():
            i, _, lab = line.strip().partition(" ")
            cur["marks"].append((int(i), lab))
    if not blocks:
        return None, None
    best = min(blocks, key=lambda b: (abs(b["swap"] - frame), -b["total"]))
    labels = [""] * ndraws
    marks = sorted(best["marks"], key=lambda m: m[0])
    k, cur_lab = 0, "scene"
    for fd in range(min(best["total"], ndraws)):
        while k < len(marks) and marks[k][0] <= fd:
            cur_lab = marks[k][1]
            k += 1
        labels[fd] = cur_lab
    return labels, best


# --------------------------------------------------------------------------- id buffer (visible pixels per triangle)
def rasterize_ids(tris, cap, W=W, H=H):
    """Id buffer of the SCENE triangles (everything but the 2D hud classes) in draw order with the recorded depth state;
    returns (ids (H,W) int32, visible pixels per triangle; the hud triangles get their clipped screen area instead)."""
    ids = np.full((H, W), -1, dtype=np.int32)
    zb = np.full((H, W), np.inf, dtype=np.float32)
    n = len(tris.draw)
    order = np.arange(n)           # extraction keeps the draw order
    cur = -1
    test = wr = False
    func = 0x201
    hud = np.isin(tris.klass, ("hud-tex", "hud-flat"))
    # draws that do not REPLACE pixels never own them: additive blending (adds light) and fully transparent draws (uColor.a / fade 0)
    noown = np.zeros(len(tris.draw), dtype=bool)
    for di in np.unique(tris.draw):
        d = cap.draws[int(di)]
        if d["en"]["blend"] and d["blend"][1] == GL_ONE:
            noown[tris.draw == di] = True
    noown |= tris.alpha <= 0.001
    noown |= tris.klass == "masked-dead"
    for i in order:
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
        x0 = max(int(np.floor(xs.min())), 0)
        x1 = min(int(np.ceil(xs.max())), W)
        y0 = max(int(np.floor(ys.min())), 0)
        y1 = min(int(np.ceil(ys.max())), H)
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
        zz = (l0 * z[0] + l1 * z[1] + l2 * z[2]).astype(np.float32)
        sub = zb[y0:y1, x0:x1]
        if test:
            m &= {0x201: zz < sub, 0x203: zz <= sub, 0x207: np.ones_like(m)}.get(func, zz < sub)
        if not m.any():
            continue
        ids[y0:y1, x0:x1][m] = i
        if wr:
            sub[m] = zz[m]
    cnt = np.bincount(ids[ids >= 0].ravel(), minlength=n).astype(np.int64)
    hi = np.where(hud)[0]
    if len(hi):
        # a fully transparent hud draw (the fade rectangles at alpha 0) changes no pixel: weight = clipped area x alpha
        cnt[hi] = np.round(T.clipped_area(tris.sx[hi], tris.sy[hi], W, H) * np.clip(tris.alpha[hi], 0.0, 1.0)).astype(np.int64)
    return ids, cnt


# --------------------------------------------------------------------------- matching
PERMS = [(0, 1, 2), (1, 2, 0), (2, 0, 1), (0, 2, 1), (2, 1, 0), (1, 0, 2)]


def aggregate(t):
    """Source-triangle view of the pieces: a triangle that crosses the near plane was split into several pieces by the extraction (they share
    the .src id); matching works on the sources. The returned object holds the vertex arrays of the FIRST piece (exact for unclipped
    triangles), the area-weighted centroid feature (x, y, u, v) of all pieces, the piece count and the piece -> source map."""
    u, first, inv, cnt = np.unique(t.src, return_index=True, return_inverse=True, return_counts=True)
    n = len(u)
    area = T.tri_area(t.sx, t.sy) + 1e-9
    f = np.stack([t.sx.mean(1), t.sy.mean(1), t.u.mean(1), t.v.mean(1)], axis=1)
    wsum = np.bincount(inv, weights=area, minlength=n)
    feat = np.stack([np.bincount(inv, weights=f[:, k] * area, minlength=n) / wsum for k in range(4)], axis=1)
    S = T.Tris()
    for name in ("sx", "sy", "z", "w", "u", "v", "rgb", "alpha", "draw", "tkey", "klass"):
        setattr(S, name, getattr(t, name)[first])
    S.feat = feat
    S.npieces = cnt
    S.inv = inv
    S.n = n
    return S


def centroid_feats(t, idx):
    return t.feat[idx]


def vertex_residuals(a, ia, b, ib):
    """Best vertex permutation of every matched pair; returns max position error (px), max uv error (texels), perm index."""
    best_pos = np.full(len(ia), np.inf)
    best_uv = np.zeros(len(ia))
    best_p = np.zeros(len(ia), dtype=int)
    for pi, p in enumerate(PERMS):
        dpos = np.hypot(a.sx[ia] - b.sx[ib][:, p], a.sy[ia] - b.sy[ib][:, p]).max(axis=1)
        duv = np.hypot(a.u[ia] - b.u[ib][:, p], a.v[ia] - b.v[ib][:, p]).max(axis=1)
        score = dpos + 1e-3 * duv
        better = score < best_pos
        best_pos = np.where(better, score, best_pos)
        best_uv = np.where(better, duv, best_uv)
        best_p = np.where(better, pi, best_p)
    # recompute the pure position error of the chosen permutation
    dpos = np.zeros(len(ia))
    for pi, p in enumerate(PERMS):
        sel = best_p == pi
        if sel.any():
            dpos[sel] = np.hypot(a.sx[ia][sel] - b.sx[ib][sel][:, p], a.sy[ia][sel] - b.sy[ib][sel][:, p]).max(axis=1)
    # near-clipped sources have no vertex correspondence: use the centroid distance of the clipped polygons
    cl = (a.npieces[ia] > 1) | (b.npieces[ib] > 1)
    if cl.any():
        dpos[cl] = np.hypot(a.feat[ia][cl, 0] - b.feat[ib][cl, 0], a.feat[ia][cl, 1] - b.feat[ib][cl, 1])
        best_uv[cl] = np.hypot(a.feat[ia][cl, 2] - b.feat[ib][cl, 2], a.feat[ia][cl, 3] - b.feat[ib][cl, 3])
    return dpos, best_uv, best_p


def match_group(a, ia, b, ib, tol_px, tol_uv, scale_uv=1.0):
    """Mutual-nearest-centroid matching inside one texture-key group. ia / ib are the triangle indices of the group.
    Returns two index arrays (pairs in a, in b)."""
    if len(ia) == 0 or len(ib) == 0:
        return np.zeros(0, dtype=int), np.zeros(0, dtype=int)
    fa = centroid_feats(a, ia)
    fb = centroid_feats(b, ib)
    w = np.array([1.0, 1.0, tol_px / tol_uv * scale_uv, tol_px / tol_uv * scale_uv])
    ta, tb = cKDTree(fa * w), cKDTree(fb * w)
    da, ja = tb.query(fa * w)
    db, jb = ta.query(fb * w)
    mutual = (jb[ja] == np.arange(len(ia))) & (da <= tol_px)
    pa = np.where(mutual)[0]
    return ia[pa], ib[ja[pa]]


def group_key(t):
    """Matching group of every triangle: the texture key, prefixed by the 2D hud family (a hud quad never matches scene geometry)."""
    fam = np.where(np.isin(t.klass, ("hud-tex", "hud-flat")), "h:", "s:")
    return np.char.add(fam.astype(str), t.tkey.astype(str)).astype(object)


def match_all(a, b, tol_px, tol_uv):
    pa_all, pb_all = [], []
    matched_a = np.zeros(len(a.draw), dtype=bool)
    matched_b = np.zeros(len(b.draw), dtype=bool)
    ga, gb = group_key(a), group_key(b)
    keys = sorted(set(ga) & set(gb))
    for key in keys:
        ia = np.where(ga == key)[0]
        ib = np.where(gb == key)[0]
        pa, pb = match_group(a, ia, b, ib, tol_px, tol_uv)
        matched_a[pa] = True
        matched_b[pb] = True
        pa_all.append(pa)
        pb_all.append(pb)
    # second chance: remaining triangles of the same key, a much wider window ("displaced")
    disp_a, disp_b = [], []
    for key in keys:
        ia = np.where((ga == key) & ~matched_a)[0]
        ib = np.where((gb == key) & ~matched_b)[0]
        pa, pb = match_group(a, ia, b, ib, tol_px * 10, tol_uv * 10)
        matched_a[pa] = True
        matched_b[pb] = True
        disp_a.append(pa)
        disp_b.append(pb)
    # flat 2D rectangles (fades, boxes, bars) are matched per DRAW by their bounding rectangle and colour: the two programs tessellate the same quad
    # differently (2 triangles against 4), so triangle centroids cannot pair them
    def rects(t, matched):
        out = {}
        for i in np.where(np.isin(t.klass, ("hud-flat", "hud-tex")) & (t.tkey == "-") & ~matched)[0]:
            out.setdefault(int(t.draw[i]), []).append(i)
        res = []
        for dr, l in out.items():
            l = np.array(l)
            vis = l[t.alpha[l] > 1e-3]          # fully transparent triangles of the draw change no pixel: they take no part in the rectangle
            if len(vis) == 0:
                continue
            l = vis
            res.append((dr, l, np.array([t.sx[l].min(), t.sy[l].min(), t.sx[l].max(), t.sy[l].max()]), np.append(t.rgb[l].mean(axis=0), t.alpha[l].mean())))
        return res
    ra, rb = rects(a, matched_a), rects(b, matched_b)
    used = set()
    rect_a, rect_b = [], []
    for dr, la, ba, ca in ra:
        for k, (dr2, lb, bb, cb) in enumerate(rb):
            if k in used:
                continue
            if np.abs(ba - bb).max() <= 1.0 and np.abs(ca - cb).max() <= 2.0 / 255.0:
                used.add(k)
                rect_a.append(la)
                rect_b.append(lb)
                break
    for la, lb in zip(rect_a, rect_b):
        matched_a[la] = True
        matched_b[lb] = True
        disp_a.append(la)
        disp_b.append(lb)
    cat = lambda l: np.concatenate(l) if l else np.zeros(0, dtype=int)  # noqa: E731
    return cat(pa_all), cat(pb_all), cat(disp_a), cat(disp_b), matched_a, matched_b


# --------------------------------------------------------------------------- report
def pct(x, n):
    return "%5.1f%%" % (100.0 * x / n) if n else "    - "


def clusters(mask_img, min_px=40, grid=16):
    """Connected blobs of a boolean image (coarse: dilated on a grid) -> list of (px, x0, y0, x1, y1)."""
    from scipy import ndimage
    if not mask_img.any():
        return []
    dil = ndimage.binary_dilation(mask_img, iterations=3)
    lab, nl = ndimage.label(dil)
    out = []
    for k in range(1, nl + 1):
        sel = (lab == k) & mask_img
        px = int(sel.sum())
        if px < min_px:
            continue
        ys, xs = np.nonzero(sel)
        out.append((px, int(xs.min()), int(ys.min()), int(xs.max()) + 1, int(ys.max()) + 1))
    out.sort(reverse=True)
    return out


def class_of_all(cap, t):
    cache = {}
    su = sky_end(cap)
    out = np.empty(len(t.draw), dtype=object)
    for i in range(len(t.draw)):
        di = int(t.draw[i])
        if di not in cache:
            cache[di] = draw_class(cap, cap.draws[di], di == 0, str(t.tkey[i]), di, su)
        out[i] = cache[di]
    return out


def ring_pose(a_args):
    """--ring-pose: the camera pose difference of EVERY recorded frame of the original against one implementation frame (the original's ring frames drift
    while the train creeps or the intro bobs the camera: compare against the frame whose pose is closest to the port's)."""
    ci = R.load(a_args.impl, a_args.iff)
    B = T.extract(ci)
    B.klass = class_of_all(ci, B)
    SB = aggregate(B)
    print("implementation %s frame %d" % (a_args.impl, ci.frame))
    print("| original frame | pose t (m) x / y / z | rotation (deg) x / y / z | residual p50 before / after (px) | matched scene triangles |")
    print("|---:|---|---|---|---:|")
    for f in R.Cap(a_args.orig).frames_available:
        co = R.load(a_args.orig, f)
        A = T.extract(co)
        A.klass = class_of_all(co, A)
        SA = aggregate(A)
        pa, pb, da, db, ma, mb = match_all(SA, SB, a_args.tol_px, a_args.tol_uv)
        dpos, duv, perm = vertex_residuals(SA, pa, SB, pb)
        fx, fy = PS.focal_terms(co)
        sel = np.isin(SA.klass[pa], ("plane", "masked")) & (dpos < 2.0)
        pose = PS.pose_between(SA, pa[sel], SB, pb[sel], perm[sel], fx, fy)
        if pose is None:
            print("| %d | (too few matches) | | | %d |" % (f, int(sel.sum())))
            continue
        print("| %d | %+.4f / %+.4f / %+.4f | %+.4f / %+.4f / %+.4f | %.4f / %.4f | %d |" % (f, *pose["t"], *pose["r"], np.percentile(pose["before"], 50), np.percentile(pose["after"], 50), int(sel.sum())))


def run(a_args):
    co = R.load(a_args.orig, a_args.of)
    ci = R.load(a_args.impl, a_args.iff)
    A = T.extract(co)
    B = T.extract(ci)
    if len(A.draw) == 0 or len(B.draw) == 0:
        raise SystemExit("no triangles")
    # classes per triangle
    def cls_of(cap, t):
        cache = {}
        su = sky_end(cap)
        out = np.empty(len(t.draw), dtype=object)
        for i in range(len(t.draw)):
            di = int(t.draw[i])
            if di not in cache:
                cache[di] = draw_class(cap, cap.draws[di], di == 0, str(t.tkey[i]), di, su)
            out[i] = cache[di]
        return out
    A.klass = cls_of(co, A)
    B.klass = cls_of(ci, B)
    # visible pixels (piece level), then everything else on the source triangles
    idsA, cntA_p = rasterize_ids(A, co)
    idsB, cntB_p = rasterize_ids(B, ci)
    PA, PB = A, B
    A, B = aggregate(PA), aggregate(PB)
    cntA = np.bincount(A.inv, weights=cntA_p, minlength=A.n).astype(np.int64)
    cntB = np.bincount(B.inv, weights=cntB_p, minlength=B.n).astype(np.int64)
    pa, pb, da, db, ma, mb = match_all(A, B, a_args.tol_px, a_args.tol_uv)
    dpos, duv, perm = vertex_residuals(A, pa, B, pb)
    L = []
    P = L.append
    P("# draw-stream diff: original %s frame %d (%d draws, %d triangles)  vs  implementation %s frame %d (%d draws, %d triangles)\n" % (
        os.path.basename(a_args.orig.rstrip("/")), co.frame, len(co.draws), len(A.draw), os.path.basename(a_args.impl.rstrip("/")), ci.frame, len(ci.draws), len(B.draw)))
    P("back-face culled by the recorded cull state (dropped, they raster nothing): original %d triangles, implementation %d\n" % (PA.culled, PB.culled))
    P("matching: per texture key (unit-0 size [+ mask plane size]), mutual nearest centroid in (x,y,u,v) within %.1f px / %.1f texels; "
      "displaced = second pass within %.0f px / %.0f texels\n" % (a_args.tol_px, a_args.tol_uv, a_args.tol_px * 10, a_args.tol_uv * 10))

    classes = sorted(set(A.klass) | set(B.klass))
    P("## 1. per class: triangles and matching (visible px = pixels the triangles own in the software id buffer)\n")
    P("| class | draws o/i | tris o/i | matched | exact<=0.02px | near<=0.25px | off>0.25px | displaced | orig-only | impl-only | vis px matched | vis px orig-only | vis px impl-only |")
    P("|---|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|")
    tot = collections.Counter()
    summary = collections.OrderedDict()
    for k in classes:
        sa = A.klass == k
        sb = B.klass == k
        pm = np.isin(pa, np.where(sa)[0])
        ex = int(((dpos <= 0.02) & pm).sum())
        ne = int(((dpos > 0.02) & (dpos <= 0.25) & pm).sum())
        of = int(((dpos > 0.25) & pm).sum())
        nd = int(np.isin(da, np.where(sa)[0]).sum())
        oo = np.where(sa & ~ma)[0]
        io = np.where(sb & ~mb)[0]
        vm = int(cntA[np.where(sa & ma)[0]].sum())
        vo = int(cntA[oo].sum())
        vi = int(cntB[io].sum())
        dra = len(set(A.draw[sa].tolist()))
        drb = len(set(B.draw[sb].tolist()))
        P("| %s | %d / %d | %d / %d | %d | %d | %d | %d | %d | %d | %d | %d | %d | %d |" % (k, dra, drb, sa.sum(), sb.sum(), pm.sum(), ex, ne, of, nd, len(oo), len(io), vm, vo, vi))
        row = dict(draws_o=dra, draws_i=drb, ta=int(sa.sum()), tb=int(sb.sum()), m=int(pm.sum()), ex=ex, ne=ne, of=of, d=nd,
                   oo=len(oo), io=len(io), vm=vm, vo=vo, vi=vi)
        summary[k] = row
        for name, v in row.items():
            if name not in ("draws_o", "draws_i"):
                tot[name] += int(v)
    P("| **all** | %d / %d | %d / %d | %d | %d | %d | %d | %d | %d | %d | %d | %d | %d |\n" % (len(co.draws), len(ci.draws), tot["ta"], tot["tb"], tot["m"], tot["ex"], tot["ne"], tot["of"], tot["d"], tot["oo"], tot["io"], tot["vm"], tot["vo"], tot["vi"]))
    P("visible pixels in the id buffers: original %d, implementation %d of %d (%.1f%% / %.1f%% of the frame)\n" % (
        int((idsA >= 0).sum()), int((idsB >= 0).sum()), W * H, 100.0 * (idsA >= 0).sum() / (W * H), 100.0 * (idsB >= 0).sum() / (W * H)))

    # residual distributions of the matched triangles per class
    P("## 2. residuals of the matched triangles (max over the 3 vertices, px / texels)\n")
    P("| class | matched | pos p50 | pos p90 | pos max | uv p50 | uv p90 | uv max |")
    P("|---|---:|---:|---:|---:|---:|---:|---:|")
    for k in classes:
        pm = np.isin(pa, np.where(A.klass == k)[0])
        if not pm.any():
            continue
        P("| %s | %d | %.4f | %.4f | %.3f | %.4f | %.4f | %.3f |" % (k, pm.sum(), *np.percentile(dpos[pm], [50, 90, 100]), *np.percentile(duv[pm], [50, 90, 100])))
    P("")

    # state differences of matched pairs
    P("## 3. state of the matched triangles: fields that differ (original value -> implementation value: triangles)\n")
    sd_o = {}
    sd_i = {}
    colerr = collections.defaultdict(list)
    diffs = collections.defaultdict(collections.Counter)
    for x, y in zip(pa, pb):
        do, di = int(A.draw[x]), int(B.draw[y])
        if do not in sd_o:
            sd_o[do] = state_dict(co, co.draws[do])
        if di not in sd_i:
            sd_i[di] = state_dict(ci, ci.draws[di])
        so, si = sd_o[do], sd_i[di]
        k = A.klass[x]
        for f in so:
            if f in si and so[f] != si[f]:
                diffs[(k, f)][(so[f], si[f])] += 1
            elif f not in si:
                pass
        colerr[k].append((np.abs(A.rgb[x] - B.rgb[y]).max(), abs(A.alpha[x] - B.alpha[y])))
    P("| class | field | orig -> impl | triangles |")
    P("|---|---|---|---:|")
    for (k, f), c in sorted(diffs.items()):
        for (vo, vi), n in c.most_common(6):
            P("| %s | %s | %s -> %s | %d |" % (k, f, vo, vi, n))
    P("")
    P("colour of the matched triangles (effective vertex rgb = aColor * uColor.rgb; alpha = uColor.a or 1 - uFadeOut): max |drgb| p50/p99/max, max |dalpha|:\n")
    P("| class | rgb p50 | rgb p99 | rgb max | alpha max | triangles with rgb diff > 1/255 | with alpha diff > 1/255 |")
    P("|---|---:|---:|---:|---:|---:|---:|")
    for k in classes:
        if k not in colerr:
            continue
        e = np.array(colerr[k])
        P("| %s | %.4f | %.4f | %.4f | %.4f | %d | %d |" % (k, np.percentile(e[:, 0], 50), np.percentile(e[:, 0], 99), e[:, 0].max(), e[:, 1].max(), int((e[:, 0] > 1 / 255.).sum()), int((e[:, 1] > 1 / 255.).sum())))
    P("")

    # unmatched blobs
    P("## 4. unmatched geometry as screen blobs (visible pixels; the overlay PNGs show them)\n")
    maP, mbP = ma[A.inv], mb[B.inv]
    for side, ids, cnt, matched, t in (("original-only", idsA, cntA, maP, PA), ("implementation-only", idsB, cntB, mbP, PB)):
        owner_un = np.zeros(ids.shape, dtype=bool)
        sel = ids >= 0
        owner_un[sel] = ~matched[ids[sel]]
        cl = clusters(owner_un)
        P("**%s**: %d visible px in %d blobs (>= 40 px)\n" % (side, int(owner_un.sum()), len(cl)))
        P("| blob px | bbox x0,y0,x1,y1 | classes (px) | texture keys (px) |")
        P("|---:|---|---|---|")
        for px, x0, y0, x1, y1 in cl[:a_args.blobs]:
            reg = ids[y0:y1, x0:x1]
            ok = owner_un[y0:y1, x0:x1] & (reg >= 0)
            tri = reg[ok]
            kc = collections.Counter(t.klass[tri].tolist())
            tc = collections.Counter(t.tkey[tri].tolist())
            P("| %d | %d,%d,%d,%d | %s | %s |" % (px, x0, y0, x1, y1, ", ".join("%s %d" % kv for kv in kc.most_common(3)), ", ".join("%s %d" % kv for kv in tc.most_common(3))))
        P("")

    P("unmatched 2D hud triangles (grouped per draw; px = clipped screen area):\n")
    P("| side | draw | class | texture key | tris | bbox x0,y0,x1,y1 | px |")
    P("|---|---:|---|---|---:|---|---:|")
    for side, cap, t, matched, cnt in (("orig", co, A, ma, cntA), ("impl", ci, B, mb, cntB)):
        hudun = np.where(~matched & np.isin(t.klass, ("hud-tex", "hud-flat")))[0]
        per = collections.OrderedDict()
        for i in hudun:
            per.setdefault(int(t.draw[i]), []).append(i)
        rows = []
        for di, idx in per.items():
            idx = np.array(idx)
            rows.append((int(cnt[idx].sum()), di, t.klass[idx[0]], t.tkey[idx[0]], len(idx),
                         (int(t.sx[idx].min()), int(t.sy[idx].min()), int(t.sx[idx].max()), int(t.sy[idx].max()))))
        for px, di, kl, tk, n, bb in sorted(rows, reverse=True)[:a_args.blobs * 2]:
            P("| %s | %d | %s | %s | %d | %d,%d,%d,%d | %d |" % (side, di, kl, tk, n, bb[0], bb[1], bb[2], bb[3], px))
    P("")

    # pixel error attribution: which class owns the pixels where the two screenshots differ
    if a_args.orig_png and a_args.impl_png and os.path.exists(a_args.orig_png) and os.path.exists(a_args.impl_png):
        from PIL import Image
        ia = np.asarray(Image.open(a_args.orig_png).convert("RGB").resize((W, H))).astype(np.int32)
        ib = np.asarray(Image.open(a_args.impl_png).convert("RGB").resize((W, H))).astype(np.int32)
        err = np.abs(ia - ib).mean(axis=2)
        P("## 6. screenshot error by the class that owns the pixel in the ORIGINAL's id buffer (scene classes only; the hud is the rest)\n")
        P("full frame MAE %.4f (%d of %d pixels differ by more than 8/255 in some channel)\n" % (err.mean(), int((np.abs(ia - ib).max(axis=2) > 8).sum()), W * H))
        P("| owner class (orig id buffer) | px | MAE inside | share of the summed error | px with error > 8 |")
        P("|---|---:|---:|---:|---:|")
        tot_err = err.sum()
        own = np.full((H, W), "", dtype=object)
        sel = idsA >= 0
        own[sel] = PA.klass[idsA[sel]]
        own[~sel] = "(no scene pixel: hud / cleared)"
        for k in sorted(set(own.ravel().tolist())):
            m = own == k
            e = err[m]
            P("| %s | %d | %.3f | %.1f%% | %d |" % (k, int(m.sum()), e.mean(), 100.0 * e.sum() / tot_err if tot_err else 0.0, int((e > 8).sum())))
        # by the texture key too (the largest error owners)
        tk = np.full((H, W), "", dtype=object)
        tk[sel] = PA.tkey[idsA[sel]]
        rows = []
        for k in sorted(set(tk[sel].ravel().tolist())):
            m = tk == k
            rows.append((err[m].sum(), k, int(m.sum()), err[m].mean()))
        rows.sort(reverse=True)
        P("")
        P("| owner texture key (orig) | px | MAE inside | share of the summed error |")
        P("|---|---:|---:|---:|")
        for esum, k, n, me in rows[:12]:
            P("| %s | %d | %.3f | %.1f%% |" % (k, n, me, 100.0 * esum / tot_err if tot_err else 0.0))
        P("")

    # camera pose difference from the matched scene vertices
    P("## 7. camera pose difference (a rigid motion of the original's camera-space vertices that best explains the implementation's window positions)\n")
    try:
        fx, fy = PS.focal_terms(co)
        sel = np.isin(A.klass[pa], ("plane", "masked")) & (dpos < 2.0)
        pose = PS.pose_between(A, pa[sel], B, pb[sel], perm[sel], fx, fy)
    except Exception as ex:  # pragma: no cover - diagnostics must never break the table
        pose = None
        P("pose fit failed: %r\n" % (ex,))
    if pose:
        b, a = pose["before"], pose["after"]
        P("projection focal terms fx %.5f fy %.5f; %d vertex pairs (plane + masked, matched within 2 px)\n" % (fx, fy, pose["n"]))
        P("| quantity | value |")
        P("|---|---|")
        P("| translation t (m): x right / y up / z forward | %+.4f / %+.4f / %+.4f |" % tuple(pose["t"]))
        P("| rotation r (deg): about x / y / z | %+.4f / %+.4f / %+.4f |" % tuple(pose["r"]))
        P("| residual before the fit (px) p50 / p90 / p99 | %.4f / %.4f / %.4f |" % tuple(np.percentile(b, [50, 90, 99])))
        P("| residual after the fit (px) p50 / p90 / p99 | %.4f / %.4f / %.4f |" % tuple(np.percentile(a, [50, 90, 99])))
        P("")
        res_pose = {"t": pose["t"].tolist(), "r": pose["r"].tolist(), "p50_before": float(np.percentile(b, 50)), "p50_after": float(np.percentile(a, 50))}
        # per class, with the fitted camera motion applied to the original (removes a harness offset such as the original creeping on a grade)
        aft = PS.residual_after(A, pa, B, pb, perm, fx, fy, pose["t"], pose["r"])
        P("pose-compensated residuals per class (max over the 3 vertices, px):\n")
        P("| class | matched (unclipped) | exact <= 0.02 | <= 0.25 | > 0.25 | p50 | p90 | max |")
        P("|---|---:|---:|---:|---:|---:|---:|---:|")
        for k in classes:
            if k.startswith("hud"):
                continue
            m = np.isin(pa, np.where(A.klass == k)[0]) & np.isfinite(aft)
            if not m.any():
                continue
            e = aft[m]
            P("| %s | %d | %d | %d | %d | %.4f | %.4f | %.3f |" % (k, m.sum(), int((e <= 0.02).sum()), int(((e > 0.02) & (e <= 0.25)).sum()), int((e > 0.25).sum()), *np.percentile(e, [50, 90, 100])))
        P("")
        # the residual by view depth: float32 rounding of the port's absolute world coordinates (|x|, |z| ~ 1e4 m: a 1 mm step) shows as an error that grows as 1/w
        P("pose-compensated residual by the nearest vertex's view depth w (scene classes; an error growing towards the camera is float32 rounding of large world coordinates):\n")
        P("| w (m) | triangles | p50 px | p90 px | max px |")
        P("|---|---:|---:|---:|---:|")
        wmin = A.w[pa].min(axis=1)
        okm = np.isfinite(aft) & np.isin(A.klass[pa], ("plane", "masked"))
        for lo, hi in ((0, 10), (10, 30), (30, 80), (80, 200), (200, 1e9)):
            m = okm & (wmin >= lo) & (wmin < hi)
            if m.any():
                P("| %g .. %s | %d | %.4f | %.4f | %.3f |" % (lo, "inf" if hi > 1e8 else "%g" % hi, m.sum(), *np.percentile(aft[m], [50, 90, 100])))
        P("")
    else:
        res_pose = None
        aft = None

    # sky phase: the dome mesh is the same on both sides (bace_0.ams), its azimuth depends on BgRend()::roty (one fixed step per BgRend call, so on how many
    # frames each side rendered); triangles are paired by their texel UV (exact) and the yaw about the camera's vertical axis that turns the original's view
    # directions into the implementation's is the phase difference
    P("## 9. sky dome phase (BgRend()::roty): yaw of the implementation's dome against the original's\n")
    try:
        from scipy.spatial import cKDTree as KD
        fx, fy = PS.focal_terms(co)
        best = None
        for key in sorted(set(A.tkey[np.isin(A.klass, ("sky",))]) & set(B.tkey[np.isin(B.klass, ("sky",))])):
            ia = np.where((A.tkey == key) & (A.klass == "sky") & (A.npieces == 1))[0]
            ib = np.where((B.tkey == key) & (B.klass == "sky") & (B.npieces == 1))[0]
            if len(ia) < 20 or len(ib) < 20:
                continue
            d, j = KD(B.feat[ib][:, 2:4]).query(A.feat[ia][:, 2:4])
            ok = d < 0.05
            if ok.sum() < 20:
                continue
            if best is None or ok.sum() > best[0]:
                best = (ok.sum(), key, ia[ok], ib[j[ok]])
        if best:
            n, key, ia, ib = best
            num = den = 0.0
            for v in range(3):
                for src, idx in ((A, ia), (B, ib)):
                    pass
                da = np.stack([(2 * A.sx[ia][:, v] / W - 1) / fx, np.ones(len(ia)), np.zeros(len(ia))], axis=1)
                dxa, dza = (2 * A.sx[ia][:, v] / W - 1) / fx, np.ones(len(ia))
                dxb, dzb = (2 * B.sx[ib][:, v] / W - 1) / fx, np.ones(len(ib))
                # yaw angle of each direction in the camera XZ plane (x right, z forward); the difference is the rotation about the vertical axis
                ang_a = np.arctan2(dxa, dza)
                ang_b = np.arctan2(dxb, dzb)
                num += float(np.sum(ang_a - ang_b))
                den += len(ia)
            theta = num / den
            P("%d dome triangles paired by UV (texture %s); mean view-azimuth difference original - implementation = %+.5f rad = %+.4f deg = %+.1f BgRend steps (0.00015707963 rad each)\n"
              % (n, key, theta, np.degrees(theta), theta / 0.00015707963))
            P("(small-angle estimate from the screen x of the dome vertices; set DGF_SKY_ROTY on the implementation to its current roty -/+ this value and repeat)\n")
        else:
            P("(no dome triangles paired by UV)\n")
    except Exception as ex:  # pragma: no cover
        P("sky phase failed: %r\n" % (ex,))

    # object labels of the implementation: per label how much of its geometry the original has (matched), what is extra, what it owns on screen
    if a_args.labels:
        P("## 10. per object label of the implementation (DGF_DRAWLABEL): the original's triangles take the label of the implementation triangle they match\n")
        labs, blk = load_labels(a_args.labels, ci.frame, len(ci.draws))
        if labs is None:
            P("(no label blocks in %s)\n" % a_args.labels)
        else:
            P("label block: built at swap %d (capture frame %d), %d scene draws labelled\n" % (blk["swap"], ci.frame, blk["total"]))
            lab_b = np.array([labs[int(d)] if int(d) < len(labs) else "" for d in B.draw], dtype=object)
            coarse = np.array([l.split(" ")[0] if l else "(hud)" for l in lab_b], dtype=object)
            matchedB = mb.copy()
            pm_lab = collections.Counter()
            P("| label | impl draws | impl tris | matched | impl-only | vis px of matched | vis px of impl-only | exact <= 0.02 px | > 0.25 px |")
            P("|---|---:|---:|---:|---:|---:|---:|---:|---:|")
            for lab in sorted(set(coarse.tolist())):
                m = coarse == lab
                mm = m & matchedB
                io = m & ~matchedB
                pmask = np.isin(pb, np.where(m)[0])
                P("| %s | %d | %d | %d | %d | %d | %d | %d | %d |" % (lab, len(set(B.draw[m].tolist())), int(m.sum()), int(mm.sum()), int(io.sum()), int(cntB[mm].sum()), int(cntB[io].sum()),
                                                                        int(((dpos <= 0.02) & pmask).sum()), int(((dpos > 0.25) & pmask).sum())))
            # per oki model: the models with the most impl-only visible pixels and the largest pose-compensated error
            oki = np.array([str(l).startswith("oki ") for l in lab_b])
            if oki.any():
                P("")
                P("oki models (model index, texture plane) with the most implementation-only visible pixels, then the most matched triangles more than 0.25 px off:\n")
                P("| label | impl tris | matched | impl-only | vis px impl-only | matched > 0.25 px off |")
                P("|---|---:|---:|---:|---:|---:|")
                rows = []
                for lab in set(lab_b[oki].tolist()):
                    m = lab_b == lab
                    io = m & ~matchedB
                    off = int(((dpos > 0.25) & np.isin(pb, np.where(m)[0])).sum())
                    rows.append((int(cntB[io].sum()), off, lab, int(m.sum()), int((m & matchedB).sum()), int(io.sum())))
                for vis, off, lab, n, nm, ni in sorted(rows, reverse=True)[:a_args.blobs]:
                    P("| %s | %d | %d | %d | %d | %d |" % (lab, n, nm, ni, vis, off))
                P("")
                for vis, off, lab, n, nm, ni in sorted(rows, key=lambda r: (-r[1], -r[0]))[:a_args.blobs]:
                    if off:
                        P("| %s | %d | %d | %d | %d | %d |" % (lab, n, nm, ni, vis, off))
                # exactness per oki model: matched triangles more than 0.02 px off (the exact-match fraction of the oki class is the sum of these)
                P("")
                P("oki models with matched triangles more than 0.02 px off (the objects that keep the oki class below 100 % exact):\n")
                P("| label | matched | > 0.02 px | > 0.25 px |")
                P("|---|---:|---:|---:|")
                rows2 = []
                for lab in set(lab_b[oki].tolist()):
                    m = lab_b == lab
                    pm_ = np.isin(pb, np.where(m)[0])
                    inex = int(((dpos > 0.02) & pm_).sum())
                    if inex:
                        rows2.append((inex, lab, int((m & matchedB).sum()), int(((dpos > 0.25) & pm_).sum())))
                for inex, lab, nm, off in sorted(rows2, reverse=True)[:a_args.blobs]:
                    P("| %s | %d | %d | %d |" % (lab, nm, inex, off))
            # pixel error by implementation label (impl id buffer owner)
            if a_args.orig_png and a_args.impl_png and os.path.exists(a_args.orig_png) and os.path.exists(a_args.impl_png):
                from PIL import Image
                ia_ = np.asarray(Image.open(a_args.orig_png).convert("RGB").resize((W, H))).astype(np.int32)
                ib_ = np.asarray(Image.open(a_args.impl_png).convert("RGB").resize((W, H))).astype(np.int32)
                err_ = np.abs(ia_ - ib_).mean(axis=2)
                lab_piece = np.array([coarse[i] for i in B.inv], dtype=object)
                own = np.full((H, W), "", dtype=object)
                sel = idsB >= 0
                own[sel] = lab_piece[idsB[sel]]
                own[~sel] = "(hud / cleared)"
                P("")
                P("screenshot error by the label that owns the pixel in the IMPLEMENTATION's id buffer:\n")
                P("| label | px | MAE inside | share of the summed error |")
                P("|---|---:|---:|---:|")
                tot_ = err_.sum()
                for lab in sorted(set(own.ravel().tolist())):
                    m = own == lab
                    P("| %s | %d | %.3f | %.1f%% |" % (lab, int(m.sum()), err_[m].mean(), 100.0 * err_[m].sum() / tot_ if tot_ else 0.0))
            P("")

    # texture content parity (needs the payload dumps of both captures: <capture>/tex/<token>.bin)
    P("## 8. texture content parity (the textures the matched triangles sample: original payload decoded vs implementation payload)\n")
    if os.path.isdir(os.path.join(a_args.orig, "tex")) and os.path.isdir(os.path.join(a_args.impl, "tex")):
        pairs = collections.Counter()
        for x, y in zip(pa, pb):
            if A.klass[x].startswith("hud"):
                continue
            do, di = co.draws[int(A.draw[x])], ci.draws[int(B.draw[y])]
            for unit in (0, 1):
                to, ti = T.tex_of(do, unit), T.tex_of(di, unit)
                if to is None or ti is None or (unit == 1 and "+" not in str(A.tkey[x])):
                    continue
                pairs[(unit, to["tok"], ti["tok"])] += 1
        tex_o = {}
        tex_i = {}
        for d in co.draws:
            for t in d["tex"]:
                tex_o[t["tok"]] = t
        for d in ci.draws:
            for t in d["tex"]:
                tex_i[t["tok"]] = t
        P("| unit | orig texture (id, size, format) | impl texture (id, size, format) | triangles | identical texels | MAE (RGB) | max |")
        P("|---:|---|---|---:|---:|---:|---:|")
        for (unit, to_, ti_), n in pairs.most_common(a_args.textures):
            to, ti = tex_o[to_], tex_i[ti_]
            fo = "ETC1" if to.get("cmp") else "%x/%x" % (to["fmt"], to["type"])
            fi = "ETC1" if ti.get("cmp") else "%x/%x" % (ti["fmt"], ti["type"])
            if (to["w"], to["h"]) == (1, 1) or (ti["w"], ti["h"]) == (1, 1):
                continue
            a_img = TX.read_texture(a_args.orig, to)
            b_img = TX.read_texture(a_args.impl, ti)
            if a_img is not None and b_img is not None and a_img.shape != b_img.shape:
                P("| %d | %d %dx%d %s | %d %dx%d %s | %d | SIZE DIFFERS | | |" % (unit, to["id"], to["w"], to["h"], fo, ti["id"], ti["w"], ti["h"], fi, n))
                continue
            c = TX.compare(a_img, b_img)
            if c is None:
                P("| %d | %d %dx%d %s | %d %dx%d %s | %d | (payload not decoded) | | |" % (unit, to["id"], to["w"], to["h"], fo, ti["id"], ti["w"], ti["h"], fi, n))
            else:
                P("| %d | %d %dx%d %s | %d %dx%d %s | %d | %.4f%% | %.4f | %d |" % (unit, to["id"], to["w"], to["h"], fo, ti["id"], ti["w"], ti["h"], fi, n, 100.0 * c["same"], c["mae"], c["max"]))
        P("")
    else:
        P("(no <capture>/tex dumps on one side: record the implementation with TEXDUMP=1 tools/lane/impl_gldt_run.sh)\n")

    # draw order
    P("## 5. draw order: runs of classes in draw order (draws; first draw index)\n")
    for side, cap, t in (("original", co, A), ("implementation", ci, B)):
        runs = []
        seen = set()
        for i in range(len(t.draw)):
            di = int(t.draw[i])
            if di in seen:
                continue
            seen.add(di)
            if runs and runs[-1][0] == t.klass[i]:
                runs[-1][1] += 1
            else:
                runs.append([t.klass[i], 1, di])
        P("**%s** (%d runs): %s\n" % (side, len(runs), "  ".join("%s x%d@%d" % (r[0], r[1], r[2]) for r in runs[:40])))

    txt = "\n".join(L)
    if a_args.md:
        with open(a_args.md, "w") as f:
            f.write(txt + "\n")
    print(txt)

    if a_args.out:
        os.makedirs(a_args.out, exist_ok=True)
        save_overlays(a_args, co, ci, A, B, idsA, idsB, ma[A.inv], mb[B.inv])
        np.savez_compressed(os.path.join(a_args.out, "match.npz"), pa=pa, pb=pb, da=da, db=db, ma=ma, mb=mb, dpos=dpos, duv=duv)
    return {"classes": summary, "total": dict(tot), "co": co, "ci": ci, "A": A, "B": B, "match": (pa, pb, da, db, ma, mb, dpos, duv),
            "pose": res_pose, "state_diffs": {"%s|%s" % k: {"%s>%s" % vv: n for vv, n in c.items()} for k, c in diffs.items()},
            # the visible-pixel counts per aggregated triangle and the id buffers (route census, tools/lane/census_diff.py)
            "cntA": cntA, "cntB": cntB, "idsA": idsA, "idsB": idsB, "PA": PA, "PB": PB, "aft": aft}


def save_overlays(a_args, co, ci, A, B, idsA, idsB, ma, mb):
    from PIL import Image
    for side, png, ids, matched in (("orig", a_args.orig_png, idsA, ma), ("impl", a_args.impl_png, idsB, mb)):
        if png and os.path.exists(png):
            base = np.asarray(Image.open(png).convert("RGB").resize((W, H))).astype(np.float32) * 0.45
        else:
            base = np.zeros((H, W, 3), dtype=np.float32)
        sel = ids >= 0
        un = np.zeros((H, W), dtype=bool)
        un[sel] = ~matched[ids[sel]]
        out = base.copy()
        out[un] = out[un] * 0.2 + np.array([255, 40, 40] if side == "orig" else [40, 120, 255], dtype=np.float32) * 0.8
        Image.fromarray(out.astype(np.uint8)).save(os.path.join(a_args.out, "unmatched_%s.png" % side))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--orig", required=True)
    ap.add_argument("--of", type=int, default=None)
    ap.add_argument("--impl", required=True)
    ap.add_argument("--if", dest="iff", type=int, default=None)
    ap.add_argument("--orig-png", default=None)
    ap.add_argument("--impl-png", default=None)
    ap.add_argument("--out", default=None)
    ap.add_argument("--md", default=None)
    ap.add_argument("--tol-px", type=float, default=2.0)
    ap.add_argument("--tol-uv", type=float, default=2.0)
    ap.add_argument("--blobs", type=int, default=12)
    ap.add_argument("--labels", default=None, help="DGF_DRAWLABEL file of the implementation run (object labels per draw)")
    ap.add_argument("--textures", type=int, default=12, help="how many texture pairs section 8 compares (most triangles first)")
    ap.add_argument("--ring-pose", action="store_true", help="print the pose difference of every original frame against the implementation frame and exit")
    a = ap.parse_args()
    if a.ring_pose:
        ring_pose(a)
        return
    run(a)


if __name__ == "__main__":
    main()
