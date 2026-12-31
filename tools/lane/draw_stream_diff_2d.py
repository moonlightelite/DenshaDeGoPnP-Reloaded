#!/usr/bin/env python3
"""draw_stream_diff_2d.py - 2D (screen-space sprite / quad) draw-stream diff of an ORIGINAL and an IMPLEMENTATION GL capture of the same menu / HUD frame.

    draw_stream_diff_2d.py --orig DIR [--of N] --impl DIR [--if N] [--best] [--hud-only] [--md OUT.md] [--tol-px 4] [--classes FILE]
    draw_stream_diff_2d.py --orig DIR --impl DIR --best           # every frame of the original snapshot against every frame of the implementation series,
                                                                  # the pair with the fewest unmatched records / the smallest residual is reported
Input: two tools/gldraw_trace.c captures (fr_N.jsonl + geo_N.bin, shot_N.ppm when recorded with GLDT_SHOT=1): the original's from tools/lane/orig_gldt_2d.sh (snapshots
of the ring, snap/<name>/) or orig_gldt_inplay.sh / orig_route_multi.sh GLDT=1, the implementation's from tools/lane/impl_gldt_menu.sh / impl_gldt_run.sh.

The original draws one sprite per DrawArrays (6 vertices, two triangles, client arrays aColor / aTexCoord / aPosition, uColor, uMVPMatrix); the implementation batches several
sprites into one draw with other programs (uMvp / uResolution, tex * uColor). Both are reduced to RECORDS, one per quad (the two triangles of a sprite share two vertices) or
per triangle:  window-space corner positions (pixels, top-left origin, after MVP and viewport), texel UVs of the unit-0 texture, effective vertex colour (aColor * uColor) and
alpha, the draw's state (blend, depth, cull, scissor, stencil, colour mask, filters, wrap), the texture key (size) and content token.  The record sets are matched per texture key by
the nearest centroid (mutual, --tol-px), then the leftovers across texture keys (same rectangle, other texture / other state), then a displaced pass; every match is measured
(vertex residual over the best cyclic correspondence, UV, colour, alpha, state, texture token) and classified exact (<= 0.02 px, <= 0.02 texel, colour <= 0.5/255, same state)
/ near (<= 0.25 px) / off.  Per class: records of each side, matched / exact / near / off / displaced, original-only, port-only, and the pixels (area x alpha) each unmatched record owns.
Also reported: the order conflicts of matched records that overlap (draw order matters under blending), the state fields that differ, the texture token agreement and, with
screenshots, the image error by the class of the topmost record at the pixel.
"""
import argparse
import collections
import glob
import os
import re
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, ".."))
import dsd_tris as T  # noqa: E402
import gldt_report as R  # noqa: E402

try:
    from scipy.spatial import cKDTree
except ImportError:  # pragma: no cover
    cKDTree = None

W, H = 1280, 720
GL_ONE = 1
POS_EXACT, UV_EXACT, COL_EXACT = 0.02, 0.02, 2e-4        # colour / alpha: identical to float32 noise (a 1/255 step is 4e-3; 2/255 vs 1/128 scales differ by up to 4e-3)
POS_NEAR = 0.25
OPAQUE_TEX = {"600x420", "512x304"}      # the menu photographs (menu_bg0..3) and the title photograph page


# --------------------------------------------------------------------------- records
class Recs:
    """Records of one capture as flat arrays (n records, up to 4 corners)."""
    pass


def draw_state(cap, d, sampler=None):
    """The state fields that decide how a record is composited, as an ordered dict of short strings (compared field by field)."""
    e = d["en"]
    t0 = T.tex_of(d, 0)
    st = collections.OrderedDict()
    st["blend"] = ("1(%x,%x,%x,%x,%x)" % tuple(d["blend"][:5])) if e["blend"] else "0"
    st["depth"] = ("1/%x/%d" % (d["depth"][0], d["depth"][1])) if e["depth"] else "0"
    st["cull"] = ("1(%x)" % d["cull"][0]) if e["cull"] else "0"
    st["scissor"] = ("1%s" % list(d["scissor"])) if e["scissor"] else "0"
    st["stencil"] = ("1%s" % list(d["stencil"])) if e.get("stencil") else "0"
    st["cmask"] = "".join(str(x) for x in d["cmask"])
    # the remaining fixed-function / uniform state a 2D record can differ in (hl3 2026-11-14, item "uniform / cull / depth / blend state of every draw"): the dither and polygon-offset enables and the
    # z-offset uniform (the position / UV / colour uniforms are folded into the compared geometry, colour and UV already)
    st["dither"] = str(int(bool(e.get("dither", 0))))
    st["polyoff"] = str(int(bool(e.get("polyoff", 0))))
    zo = (d.get("uni") or {}).get("uZOffset")
    zoff = zo["v"][0] if zo is not None and isinstance(zo.get("v"), list) and zo["v"] else 0.0
    if zoff:   # only a NON-zero offset is state: the port's 2D programs have no z-offset uniform at all (the original's sprite program sets 0), which with the depth test off is no difference
        st["zoff"] = "%.4g" % zoff
    if sampler is None:
        sampler = t0 is not None and T.has_sampler(cap, d)
    if sampler:
        st["filter"] = "%x/%x" % (t0["min"], t0["mag"])
        st["wrap"] = "%x/%x" % (t0["ws"], t0["wt"])
    return st


def clip_to_window(c, vp):
    w = c[:, 3]
    with np.errstate(divide="ignore", invalid="ignore"):
        x = vp[0] + (c[:, 0] / w * 0.5 + 0.5) * vp[2]
        y = (vp[3] if vp[3] else H) - (vp[1] + (c[:, 1] / w * 0.5 + 0.5) * vp[3])
    return x, y, w


def cyc_order(px, py):
    """Order of a convex quad's corners around its centroid (counter clockwise from the lowest angle)."""
    cx, cy = px.mean(), py.mean()
    return np.argsort(np.arctan2(py - cy, px - cx))


def load_records(cap, hud_only=False):
    """All draws of the capture reduced to quad / triangle records (see the module docstring)."""
    rec = collections.defaultdict(list)
    skipped = 0
    first_scene = None
    for di, d in enumerate(cap.draws):
        if hud_only:
            from gldt_state_diff import classify as sd_classify  # noqa: E402
            # the 2D classes draw with the depth test off; an orthographic-looking matrix with the depth test on is scene geometry in clip space (the port's ground-fill quads)
            if sd_classify(cap, d, di == 0) not in ("hud-tex", "hud-flat") or d["en"]["depth"]:
                continue
        cs = cap.clipspace(d)
        tr = cap.triangles(d)
        if cs is None or tr is None:
            skipped += 1
            continue
        c, v0 = cs
        tr = tr - v0
        ok = (tr >= 0).all(axis=1) & (tr < len(c)).all(axis=1)
        tr = tr[ok]
        if len(tr) == 0:
            continue
        n = len(c)
        vp = d.get("vp") or [0, 0, W, H]
        x, y, w = clip_to_window(c, vp)
        t0 = T.tex_of(d, 0)
        sampler = t0 is not None and T.has_sampler(cap, d) and not (t0["w"] == 1 and t0["h"] == 1)
        uvn = T.draw_uv(cap, d, n)
        if uvn is not None and sampler and len(uvn) == n:
            uv = uvn * np.array([t0["w"], t0["h"]], dtype=np.float64)
        else:
            uv = np.zeros((n, 2))
        rgb, al = T.draw_color(cap, d, n)
        tkey = T.tex_key(cap, d)
        tok = t0["tok"] if sampler else "-"
        ttype = ("%x" % t0["type"]) if sampler else "-"
        # a texture without an alpha channel (RGB, ETC1) cannot make a fragment transparent: an opaque record hides what lies under it
        topaque = (not sampler) or t0.get("ifmt") in (0x1907, 0x8D64) or t0.get("fmt") == 0x1907
        st = draw_state(cap, d, sampler)
        stk = tuple(st.items())
        # triangles -> quads: consecutive triangle pairs that share exactly two vertices (by window position and uv)
        i = 0
        while i < len(tr):
            a = tr[i]
            if not (np.isfinite(x[a]).all() and np.isfinite(y[a]).all() and (w[a] > 1e-9).all()):
                i += 1
                continue
            quad = None
            if i + 1 < len(tr):
                b = tr[i + 1]
                if np.isfinite(x[b]).all() and np.isfinite(y[b]).all() and (w[b] > 1e-9).all():
                    va = np.stack([x[a], y[a], uv[a, 0], uv[a, 1]], axis=1)
                    vb = np.stack([x[b], y[b], uv[b, 0], uv[b, 1]], axis=1)
                    eq = (np.abs(va[:, None, :] - vb[None, :, :]) < 2e-3).all(axis=2)
                    if eq.sum() == 2 and eq.any(axis=1).sum() == 2 and eq.any(axis=0).sum() == 2:
                        extra = int(np.where(~eq.any(axis=0))[0][0])
                        idx = list(a) + [b[extra]]
                        order = cyc_order(x[idx], y[idx])
                        quad = [idx[k] for k in order]
            ids = quad if quad is not None else list(a)
            rec["sx"].append(np.array(list(x[ids]) + [np.nan] * (4 - len(ids))))
            rec["sy"].append(np.array(list(y[ids]) + [np.nan] * (4 - len(ids))))
            rec["u"].append(np.array(list(uv[ids, 0]) + [np.nan] * (4 - len(ids))))
            rec["v"].append(np.array(list(uv[ids, 1]) + [np.nan] * (4 - len(ids))))
            rec["rgb"].append(np.concatenate([rgb[ids], np.full((4 - len(ids), 3), np.nan)]))
            rec["alpha"].append(np.array(list(al[ids]) + [np.nan] * (4 - len(ids))))
            rec["nc"].append(len(ids))
            rec["draw"].append(di)
            rec["tkey"].append(tkey)
            rec["tok"].append(tok)
            rec["ttype"].append(ttype)
            rec["state"].append(stk)
            rec["add"].append(bool(d["en"]["blend"] and d["blend"][1] == GL_ONE))
            rec["topaque"].append(bool(topaque))
            i += 2 if quad is not None else 1
    r = Recs()
    r.n = len(rec["draw"])
    for k in ("sx", "sy", "u", "v", "rgb", "alpha"):
        setattr(r, k, np.array(rec[k]) if r.n else np.zeros((0, 4)))
    for k in ("nc", "draw"):
        setattr(r, k, np.array(rec[k], dtype=int))
    for k in ("tkey", "tok", "ttype"):
        setattr(r, k, np.array(rec[k], dtype=object))
    r.state = rec["state"]
    r.add = np.array(rec["add"], dtype=bool)
    r.topaque = np.array(rec["topaque"], dtype=bool)
    r.skipped = skipped
    r.ndraws = len(cap.draws)
    r.cap = cap
    if r.n:
        r.bbox = np.stack([np.nanmin(r.sx, axis=1), np.nanmin(r.sy, axis=1), np.nanmax(r.sx, axis=1), np.nanmax(r.sy, axis=1)], axis=1)
        r.cen = np.stack([np.nanmean(r.sx, axis=1), np.nanmean(r.sy, axis=1), np.nanmean(r.u, axis=1), np.nanmean(r.v, axis=1)], axis=1)
        r.amean = np.nanmean(r.alpha, axis=1)
        r.area = np.zeros(r.n)
        for i in range(r.n):
            r.area[i] = clipped_area(r.sx[i], r.sy[i], r.nc[i])
        r.cls = np.array([classify(r, i) for i in range(r.n)], dtype=object)
        r.vis = visible_pixels(r)
    else:
        r.bbox = np.zeros((0, 4)); r.cen = np.zeros((0, 4)); r.amean = np.zeros(0); r.area = np.zeros(0); r.cls = np.zeros(0, dtype=object); r.vis = np.zeros(0)
    return r


def clipped_area(px, py, nc):
    """Area of the convex polygon (nc corners, cyclic order) clipped to the screen rectangle (Sutherland-Hodgman against the four edges)."""
    poly = list(zip(px[:nc], py[:nc]))
    for axis, lim, keep_ge in ((0, 0.0, True), (0, float(W), False), (1, 0.0, True), (1, float(H), False)):
        out = []
        for k in range(len(poly)):
            p, q = poly[k], poly[(k + 1) % len(poly)]
            pin = (p[axis] >= lim) if keep_ge else (p[axis] <= lim)
            qin = (q[axis] >= lim) if keep_ge else (q[axis] <= lim)
            if pin:
                out.append(p)
            if pin != qin:
                t = (lim - p[axis]) / (q[axis] - p[axis])
                out.append((p[0] + (q[0] - p[0]) * t, p[1] + (q[1] - p[1]) * t))
        poly = out
        if len(poly) < 3:
            return 0.0
    a = 0.0
    for k in range(len(poly)):
        a += poly[k][0] * poly[(k + 1) % len(poly)][1] - poly[(k + 1) % len(poly)][0] * poly[k][1]
    return abs(a) * 0.5


# --------------------------------------------------------------------------- classes
CLASS_RULES = []   # (name, predicate(rec, i)) read from --classes FILE (python expression per line: NAME: expr using tkey, w, h, x0, y0, x1, y1, alpha, add)


def load_class_rules(path):
    for line in open(path):
        line = line.split("#")[0].strip()
        if not line or ":" not in line:
            continue
        name, expr = line.split(":", 1)
        CLASS_RULES.append((name.strip(), compile(expr.strip(), path, "eval")))


def classify(r, i):
    """Draw class of a record (screen position, texture size, alpha, blend), identical rules for both sides."""
    x0, y0, x1, y1 = r.bbox[i]
    w, h = x1 - x0, y1 - y0
    tk = r.tkey[i]
    if r.area[i] <= 0.0:
        return "offscreen"          # parked / clipped sprites: no pixel
    env = dict(tkey=tk, w=w, h=h, x0=x0, y0=y0, x1=x1, y1=y1, alpha=r.amean[i], add=bool(r.add[i]), area=r.area[i], np=np)
    for name, pred in CLASS_RULES:
        try:
            if eval(pred, {}, env):
                return name
        except Exception:
            pass
    full = w * h >= 0.8 * W * H
    if tk == "-":
        return "fade/flat-full" if full else "flat"
    if full or (w >= 0.9 * W and h >= 0.9 * H):
        return "backdrop"
    return "tex " + tk


def record_mask(R_, i):
    """(y0, y1, x0, x1, mask) of the pixels a record covers (centres inside the quad, clipped to the screen), or None."""
    nc = R_.nc[i]
    xs, ys = R_.sx[i, :nc], R_.sy[i, :nc]
    x0, x1 = max(int(np.floor(xs.min())), 0), min(int(np.ceil(xs.max())), W)
    y0, y1 = max(int(np.floor(ys.min())), 0), min(int(np.ceil(ys.max())), H)
    if x1 <= x0 or y1 <= y0:
        return None
    X, Y = np.meshgrid(np.arange(x0, x1) + 0.5, np.arange(y0, y1) + 0.5)
    m = np.zeros(X.shape, dtype=bool)
    for (p, q, r) in ([(0, 1, 2)] if nc == 3 else [(0, 1, 2), (0, 2, 3)]):
        ax, ay, bx, by, cx, cy = xs[p], ys[p], xs[q], ys[q], xs[r], ys[r]
        den = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy)
        if abs(den) < 1e-12:
            continue
        l0 = ((by - cy) * (X - cx) + (cx - bx) * (Y - cy)) / den
        l1 = ((cy - ay) * (X - cx) + (ax - cx) * (Y - cy)) / den
        l2 = 1.0 - l0 - l1
        m |= (l0 >= -1e-6) & (l1 >= -1e-6) & (l2 >= -1e-6)
    return y0, y1, x0, x1, m


def visible_pixels(R_):
    """Pixels of every record that can still change the image: not covered by a LATER opaque record (alpha 1, no additive blend, a texture without alpha channel or none) and,
    for a BLACK record (every vertex colour 0: the port's black fills / black-tinted photographs under the real ones), only where something non-black was drawn before it
    (the frame starts from the black clear, a black record over untouched black pixels is a no-op)."""
    n = R_.n
    masks = [record_mask(R_, i) for i in range(n)]
    big = np.array([(b[2] - b[0]) >= 0.9 * W and (b[3] - b[1]) >= 0.9 * H for b in R_.bbox])
    photo = np.array([k in OPAQUE_TEX for k in R_.tkey])
    # menu photographs carry no alpha: a full-screen textured record and the photo page sizes count as opaque (the texture format of the RGBA uploads says nothing)
    opaque = (R_.amean >= 0.999) & (np.nanmin(R_.alpha, axis=1) >= 0.999) & ~R_.add & (R_.topaque | photo | (big & (R_.tkey != "-")))
    black = np.array([np.nanmax(R_.rgb[i]) <= 1e-6 for i in range(n)])
    live = [None] * n                       # the mask of the pixels each record can change (black records: only over dirty pixels)
    dirty = np.zeros((H, W), dtype=bool)
    for i in range(n):
        mk = masks[i]
        if mk is None:
            continue
        y0, y1, x0, x1, m = mk
        if black[i]:
            live[i] = m & dirty[y0:y1, x0:x1]
        else:
            live[i] = m
            if R_.amean[i] > 0.0005:
                dirty[y0:y1, x0:x1] |= m
    vis = np.zeros(n)
    covered = np.zeros((H, W), dtype=bool)
    for i in range(n - 1, -1, -1):
        mk = masks[i]
        if mk is None or live[i] is None:
            continue
        y0, y1, x0, x1, m = mk
        sub = covered[y0:y1, x0:x1]
        vis[i] = float((live[i] & ~sub).sum()) * (1.0 if R_.amean[i] > 0.0005 else 0.0)
        if opaque[i]:
            sub |= m
    return vis


# --------------------------------------------------------------------------- matching


def residuals(A, ia, B, ib):
    """Per matched pair: max corner position error (px), max uv error (texels), max colour error, max alpha error, over the best cyclic / mirrored corner correspondence."""
    n = len(ia)
    pos = np.full(n, np.inf)
    uv = np.zeros(n)
    col = np.zeros(n)
    alp = np.zeros(n)
    for k in range(n):
        a, b = ia[k], ib[k]
        nca, ncb = A.nc[a], B.nc[b]
        if nca != ncb:
            # a quad against a triangle: compare the bounding rectangles
            pos[k] = np.abs(A.bbox[a] - B.bbox[b]).max()
            uv[k] = 0.0
            col[k] = np.nanmax(np.abs(np.nanmean(A.rgb[a], axis=0) - np.nanmean(B.rgb[b], axis=0)))
            alp[k] = abs(A.amean[a] - B.amean[b])
            continue
        nc = nca
        ax, ay = A.sx[a, :nc], A.sy[a, :nc]
        au, av = A.u[a, :nc], A.v[a, :nc]
        best = (np.inf, 0, 0, 0, 0)
        for rev in (False, True):
            for s in range(nc):
                idx = [(s + (-j if rev else j)) % nc for j in range(nc)]
                bx, by = B.sx[b, idx], B.sy[b, idx]
                p = np.hypot(ax - bx, ay - by).max()
                if p < best[0]:
                    bu, bv = B.u[b, idx], B.v[b, idx]
                    best = (p, np.hypot(au - bu, av - bv).max(), np.abs(A.rgb[a, :nc] - B.rgb[b, idx]).max(), np.abs(A.alpha[a, :nc] - B.alpha[b, idx]).max(), 0)
        pos[k], uv[k], col[k], alp[k] = best[0], best[1], best[2], best[3]
    return pos, uv, col, alp


def assign_match(A, ia, B, ib, tol, wuv=0.0, walpha=0.0):
    """Minimum-cost assignment of the records of one group (scipy linear_sum_assignment): cost = centroid distance (px) + wuv * uv distance + walpha * |alpha difference|
    + a tiny draw-order term (identical copies pair in draw order); pairs further apart than tol are not allowed. Returns the matched index arrays of A and B."""
    if len(ia) == 0 or len(ib) == 0:
        return np.zeros(0, dtype=int), np.zeros(0, dtype=int)
    from scipy.optimize import linear_sum_assignment
    fa, fb = A.cen[ia], B.cen[ib]
    # position distance: the larger of the centroid distance and the bounding-box (L-inf) distance: rotated copies of one sprite (the three title rings) share a centroid
    # but not a box
    dpos = np.maximum(np.hypot(fa[:, None, 0] - fb[None, :, 0], fa[:, None, 1] - fb[None, :, 1]),
                      np.abs(A.bbox[ia][:, None, :] - B.bbox[ib][None, :, :]).max(axis=2))
    duv = np.hypot(fa[:, None, 2] - fb[None, :, 2], fa[:, None, 3] - fb[None, :, 3])
    dal = np.abs(A.amean[ia][:, None] - B.amean[ib][None, :])
    big = 1e9
    cost = dpos + wuv * duv + walpha * dal + 1e-5 * np.abs(ia[:, None] / max(A.n, 1) - ib[None, :] / max(B.n, 1))
    cost[dpos > tol] = big
    # keep the dense problem small: rows / columns without any feasible partner drop out
    rows = np.where((cost < big).any(axis=1))[0]
    cols = np.where((cost < big).any(axis=0))[0]
    if len(rows) == 0 or len(cols) == 0:
        return np.zeros(0, dtype=int), np.zeros(0, dtype=int)
    sub = cost[np.ix_(rows, cols)]
    r, c = linear_sum_assignment(sub)
    ok = sub[r, c] < big
    return ia[rows[r[ok]]], ib[cols[c[ok]]]


def match_all(A, B, tol):
    """Returns pairs (ia, ib, kind) kind in {0 same texture key and position within tol, 1 cross-key (same rectangle, other texture), 2 displaced (same key, up to 12 x tol)}."""
    ma = np.zeros(A.n, dtype=bool)
    mb = np.zeros(B.n, dtype=bool)
    out = []
    keys = sorted(set(A.tkey) & set(B.tkey))
    for k in keys:
        ia = np.where((A.tkey == k) & ~ma)[0]
        ib = np.where((B.tkey == k) & ~mb)[0]
        pa, pb = assign_match(A, ia, B, ib, tol, wuv=0.25 if k != "-" else 0.0, walpha=100.0)
        ma[pa] = mb[pb] = True
        out.append((pa, pb, 0))
    # same key, wider window (the draw moved / is another animation phase)
    for k in keys:
        ia = np.where((A.tkey == k) & ~ma)[0]
        ib = np.where((B.tkey == k) & ~mb)[0]
        pa, pb = assign_match(A, ia, B, ib, tol * 12, wuv=0.0, walpha=100.0)
        ma[pa] = mb[pb] = True
        out.append((pa, pb, 2))
    # across texture keys: same rectangle (corner box within 2 x tol) with the same effective colour and alpha, textured vs flat or another texture
    ia = np.where(~ma)[0]
    ib = np.where(~mb)[0]
    if len(ia) and len(ib):
        from scipy.optimize import linear_sum_assignment
        fa, fb = A.bbox[ia], B.bbox[ib]
        dbox = np.abs(fa[:, None, :] - fb[None, :, :]).max(axis=2)
        ca = np.nan_to_num(np.nanmean(A.rgb[ia], axis=1)); cb = np.nan_to_num(np.nanmean(B.rgb[ib], axis=1))
        dcol = np.abs(ca[:, None, :] - cb[None, :, :]).max(axis=2)
        dal = np.abs(A.amean[ia][:, None] - B.amean[ib][None, :])
        big = 1e9
        cost = np.where((dbox <= tol * 2) & (dcol <= 2.0 / 255.0 + 1e-6) & (dal <= 2.0 / 255.0 + 1e-6), dbox, big)
        rows = np.where((cost < big).any(axis=1))[0]
        cols = np.where((cost < big).any(axis=0))[0]
        if len(rows) and len(cols):
            sub = cost[np.ix_(rows, cols)]
            r, c = linear_sum_assignment(sub)
            ok = sub[r, c] < big
            pa, pb = ia[rows[r[ok]]], ib[cols[c[ok]]]
            ma[pa] = mb[pb] = True
            out.append((pa, pb, 1))
    cat = lambda l: np.concatenate(l) if l else np.zeros(0, dtype=int)  # noqa: E731
    pa = cat([o[0] for o in out]); pb = cat([o[1] for o in out]); kd = cat([np.full(len(o[0]), o[2]) for o in out])
    return pa, pb, kd, ma, mb


def state_diff(A, a, B, b):
    sa, sb = dict(A.state[a]), dict(B.state[b])
    return [k for k in sorted(set(sa) | set(sb)) if sa.get(k) != sb.get(k)]


# --------------------------------------------------------------------------- painter id buffer (topmost record per pixel) for the screenshot error attribution
def paint_ids(R_, order_alpha_min=0.001):
    ids = np.full((H, W), -1, dtype=np.int32)
    for i in range(R_.n):
        if R_.amean[i] <= order_alpha_min or R_.add[i]:
            continue
        nc = R_.nc[i]
        xs, ys = R_.sx[i, :nc], R_.sy[i, :nc]
        x0, x1 = max(int(np.floor(xs.min())), 0), min(int(np.ceil(xs.max())), W)
        y0, y1 = max(int(np.floor(ys.min())), 0), min(int(np.ceil(ys.max())), H)
        if x1 <= x0 or y1 <= y0:
            continue
        X, Y = np.meshgrid(np.arange(x0, x1) + 0.5, np.arange(y0, y1) + 0.5)
        m = np.zeros(X.shape, dtype=bool)
        tris = [(0, 1, 2)] if nc == 3 else [(0, 1, 2), (0, 2, 3)]
        for (p, q, r) in tris:
            ax, ay, bx, by, cx, cy = xs[p], ys[p], xs[q], ys[q], xs[r], ys[r]
            den = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy)
            if abs(den) < 1e-12:
                continue
            l0 = ((by - cy) * (X - cx) + (cx - bx) * (Y - cy)) / den
            l1 = ((cy - ay) * (X - cx) + (ax - cx) * (Y - cy)) / den
            l2 = 1.0 - l0 - l1
            m |= (l0 >= -1e-6) & (l1 >= -1e-6) & (l2 >= -1e-6)
        ids[y0:y1, x0:x1][m] = i
    return ids


def read_ppm(path):
    from PIL import Image
    return np.asarray(Image.open(path).convert("RGB")).astype(np.int32)


# --------------------------------------------------------------------------- report
def pct(a, b):
    return "%5.1f%%" % (100.0 * a / b) if b else "   - "


def order_conflicts(A, pa, B, pb):
    """Matched records that overlap on screen (bounding boxes share more than 4 px^2, both visible) but are drawn in the other order (draw order matters under blending).
    Returns a list of (i, j) index pairs into pa / pb."""
    m = len(pa)
    out = []
    if m < 2:
        return out
    bb = A.bbox[pa]
    vis = A.amean[pa] > 0.001
    for i in range(m):
        if not vis[i]:
            continue
        ox = np.minimum(bb[:, 2], bb[i, 2]) - np.maximum(bb[:, 0], bb[i, 0])
        oy = np.minimum(bb[:, 3], bb[i, 3]) - np.maximum(bb[:, 1], bb[i, 1])
        ov = (ox > 0) & (oy > 0) & (ox * oy > 4.0) & vis
        for j in np.where(ov & (np.arange(m) > i))[0]:
            if (pa[i] < pa[j]) != (pb[i] < pb[j]):
                out.append((i, j))
    return out


def diff_pair(A, B, tol, out=None, shots=None, verbose=True):
    """Compute the diff of two record sets; returns a dict with everything the report prints."""
    res = collections.OrderedDict()
    pa, pb, kd, ma, mb = match_all(A, B, tol)
    pos, uv, col, alp = residuals(A, pa, B, pb)
    sdiff = [state_diff(A, a, B, b) for a, b in zip(pa, pb)]
    # a different upload FORMAT (the original's 4444 sprites against the port's expanded 8888) has another token for the same texels: reported apart from a content difference
    fmtdiff = np.array([A.tok[a] != "-" and B.tok[b] != "-" and A.ttype[a] != B.ttype[b] for a, b in zip(pa, pb)], dtype=bool)
    tokdiff = np.array([(A.tok[a] != B.tok[b]) and A.tok[a] != "-" and B.tok[b] != "-" and A.ttype[a] == B.ttype[b] for a, b in zip(pa, pb)], dtype=bool)
    tkdiff = np.array([A.tkey[a] != B.tkey[b] for a, b in zip(pa, pb)], dtype=bool)
    exact = (pos <= POS_EXACT) & (uv <= UV_EXACT) & (col <= COL_EXACT) & (alp <= COL_EXACT) & np.array([len(s) == 0 for s in sdiff], dtype=bool) & ~tkdiff & (kd == 0)
    near = ~exact & (pos <= POS_NEAR) & (kd == 0)
    res.update(pa=pa, pb=pb, kd=kd, pos=pos, uv=uv, col=col, alp=alp, sdiff=sdiff, tokdiff=tokdiff, fmtdiff=fmtdiff, tkdiff=tkdiff, exact=exact, near=near, ma=ma, mb=mb)
    return res


def table(A, B, d):
    """Per class rows."""
    pa, pb = d["pa"], d["pb"]
    classes = sorted(set(A.cls) | set(B.cls))
    rows = []
    for c in classes:
        sa = np.where(A.cls == c)[0]
        sb = np.where(B.cls == c)[0]
        # matched pairs are assigned to the original's class
        sel = np.isin(pa, sa)
        ex = int((d["exact"] & sel).sum()); nr = int((d["near"] & sel).sum())
        off = int((~d["exact"] & ~d["near"] & sel & (d["kd"] == 0)).sum())
        disp = int((sel & (d["kd"] == 2)).sum()); xk = int((sel & (d["kd"] == 1)).sum())
        uo = [i for i in sa if not d["ma"][i]]
        up = [j for j in sb if not d["mb"][j]]
        rows.append(dict(cls=c, na=len(sa), nb=len(sb), matched=int(sel.sum()), exact=ex, near=nr, off=off, disp=disp, xkey=xk, oonly=len(uo), ponly=len(up),
                         opx=float(sum(A.vis[i] for i in uo)), ppx=float(sum(B.vis[j] for j in up))))
    return rows


def print_report(label, A, B, d, shotA=None, shotB=None, md=None, top=12):
    L = []
    P = L.append
    P("### %s" % label)
    P("")
    P("original: %d draws -> %d records (%d undecodable draws); port: %d draws -> %d records (%d undecodable)" % (A.ndraws, A.n, A.skipped, B.ndraws, B.n, B.skipped))
    pa, pb = d["pa"], d["pb"]
    P("matched %d (same texture key %d, displaced %d, cross-key rectangle %d); exact %d, near %d; original-only %d; port-only %d" %
      (len(pa), int((d["kd"] == 0).sum()), int((d["kd"] == 2).sum()), int((d["kd"] == 1).sum()), int(d["exact"].sum()), int(d["near"].sum()),
       int((~d["ma"]).sum()), int((~d["mb"]).sum())))
    P("")
    P("(px columns = pixels the unmatched records can still change: covered by no later opaque record)")
    P("| class | orig | port | matched | exact | near | off | displaced | cross-key | orig-only | port-only | orig-only px | port-only px |")
    P("|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|")
    tot = collections.Counter()
    for r in table(A, B, d):
        P("| %s | %d | %d | %d | %d | %d | %d | %d | %d | %d | %d | %.0f | %.0f |" % (r["cls"], r["na"], r["nb"], r["matched"], r["exact"], r["near"], r["off"], r["disp"], r["xkey"], r["oonly"], r["ponly"], r["opx"], r["ppx"]))
        for k in ("na", "nb", "matched", "exact", "near", "off", "disp", "xkey", "oonly", "ponly", "opx", "ppx"):
            tot[k] += r[k]
    P("| **all** | %d | %d | %d | %d | %d | %d | %d | %d | %d | %d | %.0f | %.0f |" % tuple(tot[k] for k in ("na", "nb", "matched", "exact", "near", "off", "disp", "xkey", "oonly", "ponly", "opx", "ppx")))
    P("")
    if len(pa):
        sel = d["kd"] == 0
        if sel.any():
            P("vertex residual of the same-key matches (px): p50 %.4f  p99 %.4f  max %.4f; uv (texels): p50 %.4f max %.4f; colour: max %.5f; alpha: max %.5f" % (
                np.percentile(d["pos"][sel], 50), np.percentile(d["pos"][sel], 99), d["pos"][sel].max(), np.percentile(d["uv"][sel], 50), d["uv"][sel].max(),
                d["col"][sel].max(), d["alp"][sel].max()))
        sc = collections.Counter()
        for s in d["sdiff"]:
            for f in s:
                sc[f] += 1
        if sc:
            P("state fields that differ on matched records: " + ", ".join("%s %d" % kv for kv in sc.most_common()))
        P("texture payload token differs (same upload format) on %d, upload format differs (4444 / 8888: other token, same texels once expanded) on %d, of %d matched textured records; texture size differs on %d" % (
            int(d["tokdiff"].sum()), int(d["fmtdiff"].sum()), int((np.array([A.tok[a] != "-" for a in pa])).sum()), int(d["tkdiff"].sum())))
        tk = collections.Counter()
        for k in np.where(d["tokdiff"])[0]:
            tk[(A.cls[pa[k]], A.tkey[pa[k]], A.tok[pa[k]][:8], B.tok[pb[k]][:8])] += 1
        if tk:
            P("texture payload differences in the same format (class, size, original token, port token: records): " + "; ".join("%s %s %s/%s: %d" % (c, z, ta, tb, n) for (c, z, ta, tb), n in tk.most_common(8)))
        oc = order_conflicts(A, pa, B, pb)
        P("draw-order conflicts among overlapping matched records: %d" % len(oc))
        if oc:
            cc = collections.Counter(tuple(sorted((A.cls[pa[i]], A.cls[pa[j]]))) for i, j in oc)
            P("  by class pair: " + "; ".join("%s / %s: %d" % (a, b, n) for (a, b), n in cc.most_common(6)))
    P("")
    # not exact matched records, worst first
    bad = np.where(~d["exact"] & (d["kd"] != 1))[0]
    if len(bad):
        P("worst matched records (class, texture, original bbox, pos px / uv / colour / alpha, state diff):")
        for k in bad[np.argsort(-d["pos"][bad])][:top]:
            a = pa[k]
            P("  - %s %s bbox(%d,%d,%d,%d) pos %.3f uv %.3f col %.4f alp %.4f %s%s%s" % (A.cls[a], A.tkey[a], *[int(round(v)) for v in A.bbox[a]], d["pos"][k], d["uv"][k], d["col"][k], d["alp"][k],
                                                                    ",".join(d["sdiff"][k]), " TOK" if d["tokdiff"][k] else "", " disp" if d["kd"][k] == 2 else ""))
    for side, S, m in (("original-only", A, d["ma"]), ("port-only", B, d["mb"])):
        un = np.where(~m)[0]
        if len(un):
            P("%s records (%d), largest first:" % (side, len(un)))
            for i in un[np.argsort(-S.vis[un])][:top]:
                P("  - draw %d %s %s bbox(%d,%d,%d,%d) alpha %.3f add=%d area %.0f visible %.0f" % (S.draw[i], S.cls[i], S.tkey[i], *[int(round(v)) for v in S.bbox[i]], S.amean[i], S.add[i], S.area[i], S.vis[i]))
    if shotA and shotB and os.path.exists(shotA) and os.path.exists(shotB):
        ia, ib = read_ppm(shotA), read_ppm(shotB)
        diff = np.abs(ia - ib).sum(axis=2)
        P("")
        P("screenshots: MAE %.4f per channel, %d differing pixels (any channel), %d pixels with sum diff > 24" % (np.abs(ia - ib).mean(), int((diff > 0).sum()), int((diff > 24).sum())))
        ids = paint_ids(A)
        cls_of = np.where(ids >= 0, 0, -1)
        names = sorted(set(A.cls))
        P("image error by the class of the original's topmost record at the pixel:")
        P("| class | pixels | differing | sum diff > 24 | mean abs diff |")
        P("|---|---:|---:|---:|---:|")
        for c in names + ["(none)"]:
            if c == "(none)":
                m = ids < 0
            else:
                m = np.isin(ids, np.where(A.cls == c)[0])
            n = int(m.sum())
            if n == 0:
                continue
            P("| %s | %d | %d | %d | %.3f |" % (c, n, int((diff[m] > 0).sum()), int((diff[m] > 24).sum()), np.abs(ia - ib)[m].mean()))
    txt = "\n".join(L)
    print(txt)
    if md:
        with open(md, "a") as f:
            f.write(txt + "\n\n")


def frames_of(dirp):
    return sorted(int(os.path.basename(f)[3:-6]) for f in glob.glob(os.path.join(dirp, "fr_*.jsonl")))


def score(d, A, B):
    """Lower is better: unmatched pixel weight + a share of the residual."""
    uo = float(sum(A.vis[i] for i in np.where(~d["ma"])[0]))
    up = float(sum(B.vis[j] for j in np.where(~d["mb"])[0]))
    resid = float(np.minimum(d["pos"], 50).sum())
    # blink / fade phases: an alpha residual weighs by the matched record's area
    ares = float(sum(A.vis[a] * d["alp"][k] for k, a in enumerate(d["pa"])))
    return uo + up + 50.0 * (len(d["pa"]) - int(d["exact"].sum())) + resid + ares


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--orig", required=True)
    ap.add_argument("--impl", required=True)
    ap.add_argument("--of", type=int, default=None)
    ap.add_argument("--if", dest="iff", type=int, default=None)
    ap.add_argument("--best", action="store_true", help="pair every original frame with every implementation frame, report the best pair per original frame")
    ap.add_argument("--hud-only", action="store_true")
    ap.add_argument("--tol-px", type=float, default=4.0)
    ap.add_argument("--classes", default=None, help="class rules file: NAME: python expression over tkey, w, h, x0, y0, x1, y1, alpha, add, area")
    ap.add_argument("--md", default=None)
    ap.add_argument("--label", default=None)
    ap.add_argument("--top", type=int, default=12)
    ap.add_argument("--impl-frames", default=None, help="--best: restrict the implementation frames to A-B (inclusive)")
    ap.add_argument("--max-orig", type=int, default=3, help="--best: number of original frames (the newest) to pair")
    a = ap.parse_args()
    if cKDTree is None:
        raise SystemExit("scipy is required")
    if a.classes:
        load_class_rules(a.classes)
    ofr = frames_of(a.orig)
    ifr = frames_of(a.impl)
    if a.impl_frames:
        lo, hi = (int(x) for x in a.impl_frames.split("-"))
        ifr = [f for f in ifr if lo <= f <= hi]
    if not ofr or not ifr:
        raise SystemExit("no frames in %s / %s" % (a.orig, a.impl))
    cache_i = {}
    def rec_i(f):
        if f not in cache_i:
            cache_i[f] = load_records(R.load(a.impl, f), a.hud_only)
        return cache_i[f]
    if a.best:
        ofs = [a.of] if a.of is not None else ofr[-a.max_orig:]
        best_overall = None
        for of in ofs:
            A = load_records(R.load(a.orig, of), a.hud_only)
            cands = [a.iff] if a.iff is not None else ifr
            scored = []
            for f in cands:
                B = rec_i(f)
                d = diff_pair(A, B, a.tol_px)
                scored.append((score(d, A, B), f, d, B))
            scored.sort(key=lambda t: t[0])
            s, f, d, B = scored[0]
            print("original frame %d: best implementation frame %d (score %.0f); runner-ups %s" % (of, f, s, ", ".join("%d:%.0f" % (t[1], t[0]) for t in scored[1:4])))
            lab = a.label or os.path.basename(os.path.normpath(a.orig))
            print_report("%s - original frame %d vs implementation frame %d" % (lab, of, f), A, B, d,
                         os.path.join(a.orig, "shot_%d.ppm" % of), os.path.join(a.impl, "shot_%d.ppm" % f), a.md, a.top)
        return
    of = a.of if a.of is not None else ofr[-1]
    f = a.iff if a.iff is not None else ifr[-1]
    A = load_records(R.load(a.orig, of), a.hud_only)
    B = rec_i(f)
    d = diff_pair(A, B, a.tol_px)
    lab = a.label or "%s vs %s" % (os.path.basename(os.path.normpath(a.orig)), os.path.basename(os.path.normpath(a.impl)))
    print_report("%s - original frame %d vs implementation frame %d" % (lab, of, f), A, B, d,
                 os.path.join(a.orig, "shot_%d.ppm" % of), os.path.join(a.impl, "shot_%d.ppm" % f), a.md, a.top)


if __name__ == "__main__":
    main()
