"""Model-driven blocks (module MA, development-time oracle tooling): placement records for the unexplained map-atlas texels that the
ARM scenery models sample and whose PS2 picture (day or night image of the polygon's sectxm entry) fits them.

Module T's `textures_assoc.seed_records` grows blocks from 8 x 8 seeds that follow the periodic image; it stops at every texel where the
fit breaks (a gutter, a black patch, a neighbouring crop) and misses the larger part of what the models sample (Tokaido D: 72 % of the
model-sampled remainder).  Here the footprint is given by the models themselves: for a region (area, PS2 texture, plane) the ARM
triangles matched to the PS2 triangles (`textures_assoc.Assoc.collect(keep_tris=True)`) cover exactly the cell texels the ARM samples.
Inside that footprint the periodic image at the measured phase (`Assoc.analyse`: tile scale, origin) predicts the plane texel by texel;
the agreeing, still unexplained texels are decomposed into maximal rectangles (every record is a plain `crop` record of the schema).

`python3 textures_mdb.py records ...` writes `mdb_<Line><V>.json` (records with line plane numbers) next to module T's extras;
`textures_variant.py merge` reads it (the ARM-only entries / re-textured polygons stay what they were).
"""

import argparse
import json
import os
import pickle
import sys
import time

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))

from aar import textures_assoc as TA  # noqa: E402
from aar import textures_census as TC  # noqa: E402
from aar import textures_oracle as orc  # noqa: E402
from aar import textures_place as pl  # noqa: E402


def largest_rectangle(mask):
    """(area, y0, x0, y1, x1) of the largest all-True rectangle of a boolean matrix (histogram method, O(h * w))"""
    h, w = mask.shape
    heights = np.zeros(w, np.int32)
    best = (0, 0, 0, 0, 0)
    for y in range(h):
        heights = np.where(mask[y], heights + 1, 0)
        stack = []
        for x in range(w + 1):
            cur = heights[x] if x < w else 0
            start = x
            while stack and stack[-1][1] >= cur:
                sx, sh = stack.pop()
                area = sh * (x - sx)
                if area > best[0]:
                    best = (area, y - sh + 1, sx, y + 1, x)
                start = sx
            stack.append((start, cur))
    return best


def decompose(mask, min_area=48, max_rects=40, free=None):
    """cover of a boolean mask by rectangles: [(y0, x0, y1, x1)].  Each connected component whose bounding box is (nearly) full and lies
    inside `free` is one rectangle (fast path); the others are covered greedily by their largest all-True rectangles."""
    from scipy import ndimage
    lab, n = ndimage.label(mask, structure=np.ones((3, 3)))
    out = []
    if n == 0:
        return out
    objs = ndimage.find_objects(lab)
    for i, sl in enumerate(objs, start=1):
        comp = lab[sl] == i
        area = int(comp.sum())
        if area < min_area:
            continue
        h, w = comp.shape
        if h >= 4 and w >= 4 and area >= 0.9 * h * w and (free is None or free[sl].all()):
            out.append((sl[0].start, sl[1].start, sl[0].stop, sl[1].stop))
            continue
        m = comp.copy()
        n_here = 0
        while n_here < max_rects:
            ar, y0, x0, y1, x1 = largest_rectangle(m)
            if ar < min_area or (y1 - y0) < 4 or (x1 - x0) < 4:
                break
            out.append((sl[0].start + y0, sl[1].start + x0, sl[0].start + y1, sl[1].start + x1))
            m[y0:y1, x0:x1] = False
            n_here += 1
    return out


def phase_groups(pcuv, aruv, W, H, tw, th, min_share=0.08, max_groups=3):
    """whole-texel tile phases of the matched sample pairs: plane texel (x, y) shows tile texel ((x - ox) % tw, (y - oy) % th).  The pairs of one
    block agree on (ox, oy) up to the quantisation of the ARM uv (H / 4096 texels per step); a region whose image sits in several cells of the
    plane (crops of one image) has several.  -> [(ox, oy, n)] largest group first (groups with at least `min_share` of the pairs)"""
    U, V = aruv[:, 0] * W, aruv[:, 1] * H
    px = np.rint((U - pcuv[:, 0] * tw) % tw).astype(np.int64) % tw
    py = np.rint((V - pcuv[:, 1] * th) % th).astype(np.int64) % th
    key = px * th + py
    vals, counts = np.unique(key, return_counts=True)
    order = np.argsort(-counts)
    raw = []
    for i in order[:max_groups * 4]:
        if counts[i] < max(5, min_share * len(key)):
            break
        raw.append((int(vals[i] // th), int(vals[i] % th), int(counts[i])))
    merged = []
    for ox, oy, n in raw:                              # neighbours within one texel are one block (the uv quantisation spreads it over two phases)
        for j, (mx, my, mn) in enumerate(merged):
            if min(abs(ox - mx), tw - abs(ox - mx)) <= 1 and min(abs(oy - my), th - abs(oy - my)) <= 1:
                merged[j] = (mx, my, mn + n)
                break
        else:
            merged.append((ox, oy, n))
    merged.sort(key=lambda t: -t[2])
    return merged[:max_groups]


def stretched_tile(rgba_gs, sx, sy):
    from aar import textures as tx
    img = tx.to_rgba8(rgba_gs)[:, :, :3]
    if (sx, sy) != (1, 1):
        img = orc.resize_bilinear(img, img.shape[1] * sx, img.shape[0] * sy)
    return img


def footprint_clusters(tri, W, H, gap=24):
    """connected clusters of the triangles' texel footprints (a region whose image sits in several distant cells of the plane): [tri subset]"""
    import cv2
    from scipy import ndimage
    S = 8
    cw, ch = (W + S - 1) // S, (H + S - 1) // S
    layer = np.zeros((ch, cw), np.uint8)
    pts = np.stack([tri[:, :, 0] * W / S, tri[:, :, 1] * H / S], axis=2)
    for t in np.floor(pts).astype(np.int32):
        cv2.fillConvexPoly(layer, t, 1)
    k = max(1, gap // S)
    layer = cv2.dilate(layer, np.ones((2 * k + 1, 2 * k + 1), np.uint8))
    lab, n = ndimage.label(layer)
    cx = np.clip((tri[:, :, 0].mean(axis=1) * W / S).astype(int), 0, cw - 1)
    cy = np.clip((tri[:, :, 1].mean(axis=1) * H / S).astype(int), 0, ch - 1)
    ids = lab[cy, cx]
    return [tri[ids == i] for i in range(1, n + 1) if (ids == i).any()]


def _cluster_records(A, k, tri, T, s, var, gs, hgs, phases, taken, tol, min_unc):
    import cv2
    pk, ar, t_, pi = k
    th, tw = T.shape[:2]
    plane = A.planes[pi]['rgb']
    H, W = plane.shape[:2]
    px = tri[:, :, 0] * W
    py = tri[:, :, 1] * H
    x0 = max(0, int(np.floor(px.min())) - 2)
    y0 = max(0, int(np.floor(py.min())) - 2)
    x1 = min(W, int(np.ceil(px.max())) + 3)
    y1 = min(H, int(np.ceil(py.max())) + 3)
    if x1 - x0 > 1536 or y1 - y0 > 1536 or x1 <= x0 or y1 <= y0:
        return []
    layer = np.zeros((y1 - y0, x1 - x0), np.uint8)
    pts = np.stack([px - x0, py - y0], axis=2).astype(np.float32)
    for t in np.floor(pts).astype(np.int32):
        cv2.fillConvexPoly(layer, t, 1)
    layer = cv2.dilate(layer, np.ones((3, 3), np.uint8)) > 0
    win = plane[y0:y1, x0:x1].astype(np.int16)
    nb = (plane[y0:y1, x0:x1].max(axis=2) > 8)
    if A.planes[pi].get('alpha') is not None:
        nb |= A.planes[pi]['alpha'][y0:y1, x0:x1] > 8
    free = ~taken[y0:y1, x0:x1]
    unc = nb & free
    if int((layer & unc).sum()) < min_unc:
        return []
    ys = np.arange(y0, y1)[:, None]
    xs = np.arange(x0, x1)[None, :]
    own_gs = hgs if hgs is not None else gs
    out = []
    used = np.zeros_like(free)
    for (gx, gy, _n) in phases:
        best = None
        for dx in (-1, 0, 1):
            for dy in (-1, 0, 1):
                ox, oy = gx + dx, gy + dy
                pred = T[(ys - oy) % th, (xs - ox) % tw].astype(np.int16)
                err = np.abs(win - pred).max(axis=2)
                sc = float(err[layer & unc].mean())
                if best is None or sc < best[0]:
                    best = (sc, ox, oy, err)
        sc, ox, oy, err = best
        # the lattice origin of the polygons of this cluster: the ARM folds every polygon so that its first vertex lies in the first tile of
        # its block (`models_lines.block_uv`, k = floor(min u)), so the smallest ARM uv of the cluster is inside the first tile and the origin is
        # the tile boundary (phase ox, oy) at or left of it; a record maps uv with x - u0, so u0 = x - origin keeps the model uv exact whatever
        # rectangle of the cluster a model picks (and never lets a polygon sample outside the cluster)
        xl = ox + tw * int(np.floor((px.min() - ox + 0.75) / tw))
        yl = oy + th * int(np.floor((py.min() - oy + 0.75) / th))
        cand = layer & free & ~used & (err < tol)
        cand = cv2.morphologyEx(cand.astype(np.uint8), cv2.MORPH_CLOSE, np.ones((5, 5), np.uint8)) > 0       # bridge single-texel disagreements (ETC1 noise)
        cand &= layer & free & ~used
        cand[:, :max(0, xl - x0)] = False                                  # nothing of the lattice lies left of / above its origin (u0, v0 >= 0)
        cand[:max(0, yl - y0), :] = False
        if int((cand & unc).sum()) < min_unc:
            continue
        for (ry0, rx0, ry1, rx1) in decompose(cand, free=free & ~used):
            sub_unc = unc[ry0:ry1, rx0:rx1] & ~used[ry0:ry1, rx0:rx1]
            if int(sub_unc.sum()) < min_unc // 2:
                continue
            pred_blk = T[(ys[ry0:ry1] - oy) % th, (xs[:, rx0:rx1] - ox) % tw].astype(np.float32)
            rms = float(np.sqrt(((win[ry0:ry1, rx0:rx1].astype(np.float32) - pred_blk) ** 2)[sub_unc].mean()))
            if rms > 12.0:
                continue
            X0, Y0 = x0 + rx0, y0 + ry0
            w_, h_ = rx1 - rx0, ry1 - ry0
            u_start, v_start = X0 - xl, Y0 - yl
            rec = dict(image=pl.image_id(own_gs), pc_source='cddata/mapdata/%s/sectxm%02d.dat' % (pk[:-2] + '_' + A.variant if pk.endswith(('_D', '_N')) else pk, ar),
                       pc_index=t_, plane=pi, x=int(X0), y=int(Y0), w=int(w_), h=int(h_), tile_w=int(tw), tile_h=int(th),
                       nx=round(w_ / tw, 3), ny=round(h_ / th, 3), scale=[s['sx'], s['sy']], gutter=0, flip_v=False,
                       match_rms=round(rms, 2), alpha_rms=None, status='crop', src_rect=[int(u_start), int(v_start), int(u_start + w_), int(v_start + h_)])
            if var != A.variant:
                rec['pixels_image'] = pl.image_id(gs)
                rec['pixels_source'] = 'cddata/mapdata/%s/sectxm%02d.dat#%d' % (pk[:-2] + '_' + var if pk.endswith(('_D', '_N')) else pk, ar, t_)
            if pl.image_id(gs) == pl.image_id(own_gs):
                rec.pop('pixels_image', None)
                rec.pop('pixels_source', None)
            out.append(rec)
            taken[Y0:Y0 + h_, X0:X0 + w_] = True
            used[ry0:ry1, rx0:rx1] = True
    return out


def region_records(A, k, e, st, cls, taken, tol=24.0, min_unc=48):
    """records of one region (see the module docstring); `taken` (bool plane mask, updated) holds the cells placed so far.  -> [record]"""
    pk, ar, t_, pi = k
    var = 'D' if cls == 'match-day' else 'N'
    if 'D' in st and 'N' in st:
        var = min(st, key=lambda v: st[v]['rms'])
    s = st[var]
    im, gs = A.pc_image(pk, ar, t_, var)
    _home, hgs = A.pc_image(pk, ar, t_, A.variant)
    if im is None:
        return []
    T = stretched_tile(gs, s['sx'], s['sy'])
    th, tw = T.shape[:2]
    H, W = A.planes[pi]['rgb'].shape[:2]
    tri = np.concatenate(e['tris'])
    ext = np.maximum(np.ptp(tri[:, :, 0], axis=1) * W, np.ptp(tri[:, :, 1], axis=1) * H)
    tri = tri[ext < 2048]
    if not len(tri):
        return []
    phases = phase_groups(np.concatenate(e['pc']), np.concatenate(e['ar']), W, H, tw, th) or [(int(round(s['ox'])) % tw, int(round(s['oy'])) % th, 1)]
    out = []
    for sub in footprint_clusters(tri, W, H):
        out += _cluster_records(A, k, sub, T, s, var, gs, hgs, phases, taken, tol, min_unc)
    return out


def mdb_records(A, regions, rc, sts, log=print, tol=24.0):
    taken = [m.copy() for m in A.cov]
    out = []
    keys = [k for k in regions if rc.get(k) in ('match-day', 'match-night') and regions[k].get('tris')]
    keys.sort(key=lambda k: -regions[k]['nunc'])
    t0 = time.time()
    for n, k in enumerate(keys):
        out += region_records(A, k, regions[k], sts[k], rc[k], taken[k[3]], tol=tol)
        if n % 500 == 0:
            log('%d / %d regions, %d records (%.0fs)' % (n, len(keys), len(out), time.time() - t0))
    return out


def cmd_records(a):
    extra = []
    for f in a.also:
        extra += json.load(open(f))['records']
    A = TA.Assoc(a.pc_tree, a.arm_data, a.placement, a.line, a.variant, extra)
    base = a.cache
    with open(base, 'rb') as f:
        regions = pickle.load(f)
    with open(base + '.rc', 'rb') as f:
        rc = pickle.load(f)
    with open(base + '.st', 'rb') as f:
        sts = pickle.load(f)
    recs = mdb_records(A, regions, rc, sts, log=lambda m: print(m, flush=True), tol=a.tol)
    out = os.path.join(a.extras, 'mdb_%s%s.json' % (a.line, a.variant))
    with open(out, 'w') as f:
        json.dump(dict(line=a.line, variant=a.variant, records=recs), f)
    from aar import textures_build as bd
    before = after = 0
    for pi, p in enumerate(A.planes):
        m1 = bd.cell_mask(p['w'], p['h'], [r for r in recs if r['plane'] == pi])
        before += int(A.unc[pi].sum())
        after += int((A.unc[pi] & ~m1).sum())
    print('%s %s: %d records; unexplained non-black texels %d -> %d (%.2f %% of the plane texels)' % (
        a.line, a.variant, len(recs), before, after, 100.0 * after / sum(p['w'] * p['h'] for p in A.planes)))


def cmd_check(a):
    """compose the records of `mdb_<Line><V>.json` alone and compare with the ARM planes over the new cells (rms, share within 12 levels)"""
    from aar import textures_build as bd
    recs = json.load(open(os.path.join(a.extras, '%s_%s%s.json' % (a.prefix, a.line, a.variant))))['records']
    A = TA.Assoc(a.pc_tree, a.arm_data, a.placement, a.line, a.variant, [])
    imgs = {im['id']: im['rgba'] for im in pl.collect_images(pl.map_sources(a.pc_tree, a.line, a.variant))}
    imgs = bd.with_extra_images(a.pc_tree, recs, imgs)
    if a.prefix == 'cells':
        for r in recs:
            r['image'] = r['pixels_image']
    tot_n = tot_se = tot_ok = 0
    for pi, p in enumerate(A.planes):
        rs = [r for r in recs if r['plane'] == pi]
        if not rs:
            continue
        rgb, _al = bd.compose_plane(p['w'], p['h'], rs, imgs, with_alpha=False)
        m = bd.cell_mask(p['w'], p['h'], rs)
        d = rgb[m].astype(np.float32) - p['rgb'][m].astype(np.float32)
        n = int(m.sum())
        tot_n += n
        tot_se += float((d ** 2).sum())
        tot_ok += int((np.abs(d).max(axis=1) <= 12).sum())
        print('plane %d: %d records, %d texels, rms %.2f, within 12 levels %.3f' % (pi, len(rs), n, float(np.sqrt((d ** 2).mean())), float((np.abs(d).max(axis=1) <= 12).mean())))
    print('total: %d texels, rms %.2f, within 12 levels %.3f' % (tot_n, (tot_se / max(1, tot_n * 3)) ** 0.5, tot_ok / max(1, tot_n)))


# ---------------------------------------------------------------------------
# cells of images that no model names: the ARM atlas holds a block for EVERY texture of its tool's image list (also textures of models that the
# archive does not contain, second blocks of images that decode alike, pictures of other lines); module B's finder places each decoded image once
# ---------------------------------------------------------------------------
def line_universe(pc_tree, lines=('Tokaido', 'Chuo', 'Osaka', 'YamanoteA', 'YamanoteB', 'Join')):
    """every distinct decoded image of every line and variant: {(w, h): [(ref (path, index), rgb uint8)]} (PS2 alpha 0x80 -> 255)"""
    from aar import textures as tx
    uni, seen = {}, set()
    for ln in lines:
        for v in 'DN':
            try:
                ims = pl.collect_images(pl.map_sources(pc_tree, ln, v))
            except Exception:
                continue
            for im in ims:
                if im['id'] in seen:
                    continue
                seen.add(im['id'])
                rgb = tx.to_rgba8(im['rgba'])[:, :, :3]
                uni.setdefault((rgb.shape[1], rgb.shape[0]), []).append((im['id'], im['refs'][0], rgb))
    return uni


def _corner_sig(rgb, n=16):
    g = rgb[:n, :n].astype(np.float32).mean(axis=2)
    return g.reshape(n // 2, 2, n // 2, 2).mean(axis=(1, 3)).ravel()


def cell_records(A, planes_taken, uni, thr=12.0, min_area=600, log=print, max_rounds=60, orients=True):
    """fill the unexplained texels with whole cells whose picture is an image of the universe: a cell starts at the top-left corner of the
    unexplained component (a tile lattice with phase 0, 1 px gutter), the corner window is matched against the top-left 16 x 16 patch of every
    universe image (grey 8 x 8 signature), the best few are grown with module B's `_grow_block`.  -> [record] (line plane numbers)"""
    from aar import textures_build as bd
    sigs, meta = [], []
    for (w, h), lst in uni.items():
        if min(w, h) < 16:
            continue
        for iid, ref, rgb in lst:
            for o in range(8) if orients else (0,):
                sigs.append(_corner_sig(bd.orient_image(rgb, o)))
                meta.append((iid, ref, rgb, o))
    S = np.stack(sigs).astype(np.float32)
    S2 = (S * S).sum(axis=1)
    out = []
    from scipy import ndimage
    import cv2
    for pi, p in enumerate(A.planes):
        rgb = p['rgb']
        nb = rgb.max(axis=2) > 8
        if p.get('alpha') is not None:
            nb |= p['alpha'] > 8
        taken = planes_taken[pi]
        failed = set()                                                   # corners that matched no image: not tried again
        P32 = rgb.astype(np.float32)
        for rnd in range(max_rounds):
            unc = nb & ~taken
            m = cv2.morphologyEx(unc.astype(np.uint8), cv2.MORPH_CLOSE, np.ones((5, 5), np.uint8)) > 0
            lab, n = ndimage.label(m)
            if not n:
                break
            sizes = ndimage.sum(unc, lab, range(1, n + 1))
            objs = ndimage.find_objects(lab)
            found = 0
            for i, sl in enumerate(objs, start=1):
                if sizes[i - 1] < min_area:
                    continue
                y0, x0 = sl[0].start, sl[1].start
                comp = lab[sl] == i
                # the first row-major texel of the component is the top-left corner of its first cell
                ys, xs = np.nonzero(comp)
                top = ys.min()
                cx = x0 + int(xs[ys == top].min())
                cy = y0 + int(top)
                if (cx, cy) in failed:
                    continue
                done = False
                for dy in (0, 1, 2):
                    for dx in (0, 1, 2):
                        px, py = cx + dx, cy + dy
                        if px + 16 > rgb.shape[1] or py + 16 > rgb.shape[0]:
                            continue
                        q = rgb[py:py + 16, px:px + 16].astype(np.float32).mean(axis=2).reshape(8, 2, 8, 2).mean(axis=(1, 3)).ravel()
                        if q.std() < 3:
                            continue                                       # flat corner: any image fits, nothing to learn
                        d = np.sqrt(np.maximum(S2 - 2.0 * (S @ q) + float(q @ q), 0.0) / q.size)
                        for j in np.argsort(d)[:6]:
                            if d[j] > 20:
                                break
                            iid, ref, img0, o = meta[j]
                            img = bd.orient_image(img0, o)
                            T = img.astype(np.float32)
                            blk = pl._grow_block(P32, nb, taken, T, px, py, 16, 0, 0, thr)
                            if blk is None:
                                continue
                            bx0, by0, bx1, by1, rr = blk
                            if (bx1 - bx0) * (by1 - by0) < 300:
                                continue
                            th, tw = img.shape[:2]
                            u_start, v_start = (bx0 - px) % tw, (by0 - py) % th
                            rec = dict(image=iid, pc_source=ref[0], pc_index=int(ref[1]), plane=pi, x=int(bx0), y=int(by0), w=int(bx1 - bx0), h=int(by1 - by0),
                                       tile_w=int(tw), tile_h=int(th), nx=round((bx1 - bx0) / tw, 3), ny=round((by1 - by0) / th, 3), scale=[1, 1], gutter=0,
                                       flip_v=False, match_rms=round(float(rr), 2), alpha_rms=None, status='cell',
                                       src_rect=[int(u_start), int(v_start), int(u_start + bx1 - bx0), int(v_start + by1 - by0)],
                                       pixels_image=iid, pixels_source='%s#%d' % (ref[0], ref[1]))
                            if o:
                                rec['orient'] = int(o)
                            out.append(rec)
                            taken[max(0, by0 - 1):by1 + 1, max(0, bx0 - 1):bx1 + 1] = True
                            found += 1
                            done = True
                            break
                        if done:
                            break
                    if done:
                        break
                if not done:
                    failed.add((cx, cy))
            log('plane %d round %d: %d cells (%d records)' % (pi, rnd, found, len(out)))
            if not found:
                break
    return out


def cmd_cells(a):
    from aar import textures_build as bd
    extra = []
    for f in a.also:
        extra += json.load(open(f))['records']
    A = TA.Assoc(a.pc_tree, a.arm_data, a.placement, a.line, a.variant, extra)
    t0 = time.time()
    uni = line_universe(a.pc_tree)
    log = lambda m: print(m, flush=True)
    log('universe %d images (%.0fs)' % (sum(len(v) for v in uni.values()), time.time() - t0))
    taken = [m.copy() for m in A.cov]
    recs = cell_records(A, taken, uni, thr=a.thr, log=log)
    out = os.path.join(a.extras, 'cells_%s%s.json' % (a.line, a.variant))
    with open(out, 'w') as f:
        json.dump(dict(line=a.line, variant=a.variant, records=recs), f)
    before = after = 0
    for pi, p in enumerate(A.planes):
        m1 = bd.cell_mask(p['w'], p['h'], [r for r in recs if r['plane'] == pi])
        before += int(A.unc[pi].sum())
        after += int((A.unc[pi] & ~m1).sum())
    print('%s %s: %d cell records; unexplained non-black texels %d -> %d (%.2f %% of the plane texels) (%.0fs)' % (
        a.line, a.variant, len(recs), before, after, 100.0 * after / sum(p['w'] * p['h'] for p in A.planes), time.time() - t0))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest='cmd', required=True)
    r = sub.add_parser('records')
    r.add_argument('--pc-tree', required=True)
    r.add_argument('--arm-data', required=True)
    r.add_argument('--placement', required=True)
    r.add_argument('--extras', required=True)
    r.add_argument('--line', required=True)
    r.add_argument('--variant', required=True)
    r.add_argument('--cache', required=True, help='the pickle written by `textures_census.py run --cache` (+ .rc, .st)')
    r.add_argument('--also', nargs='*', default=[])
    r.add_argument('--tol', type=float, default=24.0)
    k = sub.add_parser('cells')
    k.add_argument('--pc-tree', required=True)
    k.add_argument('--arm-data', required=True)
    k.add_argument('--placement', required=True)
    k.add_argument('--extras', required=True)
    k.add_argument('--line', required=True)
    k.add_argument('--variant', required=True)
    k.add_argument('--also', nargs='*', default=[], help='extra record files that already explain part of the planes (mdb_*.json)')
    k.add_argument('--thr', type=float, default=12.0)
    c = sub.add_parser('check')
    c.add_argument('--pc-tree', required=True)
    c.add_argument('--arm-data', required=True)
    c.add_argument('--placement', required=True)
    c.add_argument('--extras', required=True)
    c.add_argument('--line', required=True)
    c.add_argument('--variant', required=True)
    c.add_argument('--prefix', default='mdb', help='records file prefix: mdb | cells')
    a = ap.parse_args()
    if a.cmd == 'check':
        return cmd_check(a)
    if a.cmd == 'cells':
        return cmd_cells(a)
    cmd_records(a)


if __name__ == '__main__':
    main()
