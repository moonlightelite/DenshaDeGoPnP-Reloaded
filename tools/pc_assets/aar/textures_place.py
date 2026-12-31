"""Placement finder: where do the PC textures sit in the ARM atlas planes (module B, development-time).

Findings that shape this module (measured on the ARM texture archives, see section B of
the shared aar_work/INTERFACES.md and local/research/pc_assets_aar_textures_2026-11-12.md):

  * an atlas block is a tile lattice: the texture repeated nx x ny times (the model's UVs wrap), at
    1:1 texel scale, with a 1 px gutter that replicates the edge texels (clamp) around the whole block
    (the block + gutter is the packer's cell);
  * some tiled textures are stretched x2 along a short axis before tiling (32x64 -> 64x64, 64x32 -> 64x64);
  * many PC texture blobs decode to the same image (one image in several CLUT / texture-format variants):
    the unit of placement is the decoded image, every (file, entry) reference of it shares the blocks.

`find_blocks` returns every block of one image in all planes of a `PlaneMatcher`; `place_images` runs a
set of images against the planes and resolves clashes (a plane texel belongs to one block).
numpy + scipy.  Development-time oracle tooling: the ARM Data is read, the shipped converter does not.
"""

import hashlib
import os

import numpy as np

from . import textures as tx
from . import textures_build as bd
from . import textures_oracle as orc

SCALES = ((1, 1), (2, 1), (1, 2), (2, 2))


def spatial_std(img):
    """Mean over the colour channels of the spatial standard deviation (0 for a single-colour image of any
    colour; the plain std of the array would also count the differences between the channels)."""
    return float(np.asarray(img, np.float32).reshape(-1, img.shape[-1]).std(axis=0).mean())


class Block(dict):
    """dict(plane, x, y, w, h, tile_w, tile_h, nx, ny, sx, sy, rms, gutter=(l, r, t, b))

    x, y, w, h: the block rectangle in plane texels, gutter excluded; tile_w/tile_h: the repeating cell
    (the PC texture size times the scale); nx, ny: the tile counts (float when a partial tile ends the
    block)."""


# ---------------------------------------------------------------------------
# lattice helpers
# ---------------------------------------------------------------------------
def _suppress(cands, mind):
    keep = []
    for r, pi, x, y in cands:
        if all(not (pi == kp and max(abs(x - kx), abs(y - ky)) < mind) for _, kp, kx, ky in keep):
            keep.append((r, pi, x, y))
    return keep


def _components(pos, tw, th):
    s = set(pos)
    seen = set()
    comps = []
    for p in sorted(s):
        if p in seen:
            continue
        stack = [p]
        seen.add(p)
        comp = []
        while stack:
            q = stack.pop()
            comp.append(q)
            for d in ((tw, 0), (-tw, 0), (0, th), (0, -th)):
                n = (q[0] + d[0], q[1] + d[1])
                if n in s and n not in seen:
                    seen.add(n)
                    stack.append(n)
        comps.append(comp)
    return comps


def _dup_profile(plane, side, bx0, by0, bx1, by1, pitch):
    """rms between adjacent lines beyond one side of the bbox, for e = 0 .. pitch - 1 (e = distance of the
    candidate gutter edge from the bbox edge): entry e compares the line pair that would enclose a gutter
    at offset e.  Vectorised."""
    H, W = plane.shape[:2]
    p = plane
    if side == 0:                        # pairs (bx0 - e - 1, bx0 - e)
        lo = max(0, bx0 - pitch)
        blk = p[by0:by1, lo:bx0 + 1].astype(np.int16)
        d = blk[:, 1:] - blk[:, :-1]                    # pair k: (lo + k, lo + k + 1) -> e = bx0 - (lo + k + 1)
        v = np.sqrt((d.astype(np.float32) ** 2).mean(axis=(0, 2)))[::-1]
    elif side == 1:                      # pairs (bx1 + e - 1, bx1 + e)
        hi = min(W, bx1 + pitch)
        blk = p[by0:by1, bx1 - 1:hi].astype(np.int16)
        d = blk[:, 1:] - blk[:, :-1]
        v = np.sqrt((d.astype(np.float32) ** 2).mean(axis=(0, 2)))
    elif side == 2:                      # rows
        lo = max(0, by0 - pitch)
        blk = p[lo:by0 + 1, bx0:bx1].astype(np.int16)
        d = blk[1:] - blk[:-1]
        v = np.sqrt((d.astype(np.float32) ** 2).mean(axis=(1, 2)))[::-1]
    else:
        hi = min(H, by1 + pitch)
        blk = p[by1 - 1:hi, bx0:bx1].astype(np.int16)
        d = blk[1:] - blk[:-1]
        v = np.sqrt((d.astype(np.float32) ** 2).mean(axis=(1, 2)))
    return v


def _refine(plane, tile, x0, y0, bbox, thr, dup_thr=1.5):
    """Check the 1 px clamp gutter around the lattice bbox; where the gutter sits further out, grow the
    bbox by a partial tile (the extra lines must follow the periodic pattern).  Returns
    (bbox, (left, right, top, bottom) gutter-confirmed flags)."""
    th, tw = tile.shape[:2]
    bx0, by0, bx1, by1 = bbox
    flags = []
    for side in range(4):                      # 0 left, 1 right, 2 top, 3 bottom
        pitch = tw if side < 2 else th
        prof = _dup_profile(plane, side, bx0, by0, bx1, by1, pitch)
        hit = np.nonzero(prof <= dup_thr)[0]
        found = None
        for e in hit:
            e = int(e)
            if e >= pitch:
                break
            if e == 0:
                found = 0
                break
            if e < 2:
                continue                       # partial tiles of 1 px are indistinguishable from a flat border
            ys = np.arange(by0, by1)
            xs = np.arange(bx0, bx1)
            if side == 0:
                ok = all(orc.rms(plane[by0:by1, bx0 - k - 1], tile[(ys - y0) % th, (bx0 - k - 1 - x0) % tw]) <= thr
                         for k in range(e))
            elif side == 1:
                ok = all(orc.rms(plane[by0:by1, bx1 + k], tile[(ys - y0) % th, (bx1 + k - x0) % tw]) <= thr
                         for k in range(e))
            elif side == 2:
                ok = all(orc.rms(plane[by0 - k - 1, bx0:bx1], tile[(by0 - k - 1 - y0) % th, (xs - x0) % tw]) <= thr
                         for k in range(e))
            else:
                ok = all(orc.rms(plane[by1 + k, bx0:bx1], tile[(by1 + k - y0) % th, (xs - x0) % tw]) <= thr
                         for k in range(e))
            if ok:
                found = e
                break
        flags.append(found is not None)
        if found:
            if side == 0:
                bx0 -= found
            elif side == 1:
                bx1 += found
            elif side == 2:
                by0 -= found
            else:
                by1 += found
    return (bx0, by0, bx1, by1), tuple(flags)


def _lattice_scores(plane, tile, tiles):
    """mean rms of the sampled tiles for each integer shift in [-3, 3]^2 (None where out of range)."""
    th, tw = tile.shape[:2]
    H, W = plane.shape[:2]
    sc = {}
    for dy in range(-3, 4):
        for dx in range(-3, 4):
            tot = 0.0
            ok = True
            for (tx_, ty_) in tiles:
                xx, yy = tx_ + dx, ty_ + dy
                if xx < 0 or yy < 0 or xx + tw > W or yy + th > H:
                    ok = False
                    break
                tot += orc.rms(plane[yy:yy + th, xx:xx + tw], tile)
            if ok:
                sc[(dx, dy)] = tot / len(tiles)
    return sc


def _snap(plane, tile, x, y, r0):
    """The shift (+-3 px) of the candidate position (x, y) with the lowest rms (vectorised)."""
    from numpy.lib.stride_tricks import sliding_window_view
    th, tw = tile.shape[:2]
    H, W = plane.shape[:2]
    x0, y0 = max(0, x - 3), max(0, y - 3)
    x1, y1 = min(W, x + tw + 3), min(H, y + th + 3)
    reg = plane[y0:y1, x0:x1].astype(np.int16)
    if reg.shape[0] < th or reg.shape[1] < tw:
        return x, y, r0
    win = sliding_window_view(reg, (th, tw, 3))[:, :, 0]            # (ny, nx, th, tw, 3)
    d = win - tile.astype(np.int16)[None, None]
    sse = (d.astype(np.int32) ** 2).sum(axis=(2, 3, 4))
    k = np.unravel_index(int(np.argmin(sse)), sse.shape)
    rr = float(np.sqrt(sse[k] / float(th * tw * 3)))
    if rr < r0 - 0.05:
        return x0 + int(k[1]), y0 + int(k[0]), rr
    return x, y, r0


def _grow(plane, tile, comp, rm, thr, max_tiles=4096):
    """Grow a lattice of verified tiles over neighbouring tiles (exact pitch) that match `tile`."""
    th, tw = tile.shape[:2]
    H, W = plane.shape[:2]
    have = set(comp)
    todo = list(comp)
    bad = set()
    def gutter_beyond(x, y, d):
        # the line just outside the tile replicates the tile's edge line: the lattice ends here
        if d == 0:                                   # right
            return x + tw < W and orc.rms(plane[y:y + th, x + tw - 1], plane[y:y + th, x + tw]) <= 1.5
        if d == 1:                                   # left
            return x - 1 >= 0 and orc.rms(plane[y:y + th, x], plane[y:y + th, x - 1]) <= 1.5
        if d == 2:                                   # below
            return y + th < H and orc.rms(plane[y + th - 1, x:x + tw], plane[y + th, x:x + tw]) <= 1.5
        return y - 1 >= 0 and orc.rms(plane[y, x:x + tw], plane[y - 1, x:x + tw]) <= 1.5

    while todo and len(have) < max_tiles:
        x, y = todo.pop()
        for d, (nx_, ny_) in enumerate(((x + tw, y), (x - tw, y), (x, y + th), (x, y - th))):
            if (nx_, ny_) in have or (nx_, ny_) in bad:
                continue
            if nx_ < 0 or ny_ < 0 or nx_ + tw > W or ny_ + th > H or gutter_beyond(x, y, d):
                bad.add((nx_, ny_))
                continue
            r = orc.rms(plane[ny_:ny_ + th, nx_:nx_ + tw], tile)
            if r < thr:
                have.add((nx_, ny_))
                rm[(nx_, ny_)] = r
                todo.append((nx_, ny_))
            else:
                bad.add((nx_, ny_))
    return sorted(have)


def find_blocks(matcher, tpl_rgb, scales=SCALES, thr=14.0, ext_thr=14.0, escalate=True):
    """Blocks of the image `tpl_rgb` (uint8 (h, w, 3)) in the planes of `matcher`.

    The scales are tried in order (the unscaled image first) until one of them yields a confirmed block;
    the candidates of all scales tried are returned (overlap resolution picks between them)."""
    h0, w0 = tpl_rgb.shape[:2]
    out = []
    for (sx, sy) in scales:
        tile = tpl_rgb if (sx, sy) == (1, 1) else orc.resize_bilinear(tpl_rgb, w0 * sx, h0 * sy)
        th, tw = tile.shape[:2]
        if spatial_std(tile) < 1.0:
            return []                                    # flat: no information to locate it
        res = matcher.find(tile, thr=thr)
        if not res and escalate and (escalate is True or (sx, sy) == (1, 1)):
            res = matcher.find(tile, anchors=10, radius=40.0, knn=64, thr=thr)
        if not res:
            continue
        tile_std = spatial_std(tile)
        res = _suppress(res, max(2, min(tw, th) // 2))
        blocks = []
        for pi in sorted({r[1] for r in res}):
            plane = matcher.planes[pi]
            pr = [(r, x, y) for r, p, x, y in res if p == pi]
            rm = {(x, y): r for r, x, y in pr}
            # the index is 4-aligned: snap every seed to the shift (+-3 px) with the lowest rms, then join the
            # seeds into lattices of exact pitch and grow them over tiles the index lookup (limited to the
            # nearest neighbours) did not return
            seeds = {}
            for r, x, y in pr:
                bx, by, br = _snap(plane, tile, x, y, r)
                seeds[(bx, by)] = min(br, seeds.get((bx, by), 1e9))
            rm = dict(seeds)
            for comp in _components(list(seeds), tw, th):
                comp = _grow(plane, tile, comp, rm, thr)
                xs = [p[0] for p in comp]
                ys = [p[1] for p in comp]
                bx0, by0 = min(xs), min(ys)
                bx1, by1 = max(xs) + tw, max(ys) + th
                nxl = (bx1 - bx0) // tw
                nyl = (by1 - by0) // th
                sc = _lattice_scores(plane, tile, comp[:6])
                if sc:
                    best = min(sc.values())
                    near = [k for k, v in sc.items() if v <= best * 1.05 + 0.3]
                else:
                    near = [(0, 0)]
                pick = None
                Hh, Ww = plane.shape[:2]
                for (dx, dy) in near:
                    if bx0 + dx < 0 or by0 + dy < 0 or bx1 + dx > Ww or by1 + dy > Hh:
                        continue
                    rb, g = _refine(plane, tile, bx0 + dx, by0 + dy,
                                    (bx0 + dx, by0 + dy, bx1 + dx, by1 + dy), ext_thr)
                    key = (sum(g), -abs(dx) - abs(dy))
                    if pick is None or key > pick[0]:
                        pick = (key, rb, g, dx, dy)
                if pick is None:
                    pick = (None, (bx0, by0, bx1, by1), (False, False, False, False), 0, 0)
                _, (ex0, ey0, ex1, ey1), gut, pdx, pdy = pick
                # a partial tile at the left / top end of the block moves the lattice: the first full tile starts
                # at (bx0 + pdx, by0 + pdy), the block at (ex0, ey0)
                phase = ((tw - (bx0 + pdx - ex0)) % tw, (th - (by0 + pdy - ey0)) % th)
                blocks.append(Block(
                    plane=pi, x=ex0, y=ey0, w=ex1 - ex0, h=ey1 - ey0, tile_w=tw, tile_h=th,
                    nx=(ex1 - ex0) / tw, ny=(ey1 - ey0) / th, sx=sx, sy=sy,
                    rms=float(np.mean([rm[p] for p in comp])), full=len(comp) == nxl * nyl, gutter=gut,
                    std=tile_std, phase=phase))
        out += blocks
        if any(classify(bl) == 'confirmed' for bl in blocks):
            break
    return out


def classify(block):
    """'confirmed' = all four gutters found; 'probable' = rms below 14 with a gutter on two sides;
    'rejected' otherwise."""
    g = sum(block['gutter'])
    if block['rms'] > 0.5 * block.get('std', 1e9):
        return 'rejected'          # a match must explain most of the image variance (black / low-contrast images match anything)
    if g == 4 and block['rms'] < 30:
        return 'confirmed'
    if g >= 2 and block['rms'] < 14:
        return 'probable'
    return 'rejected'


_RANK = {'confirmed': 0, 'confirmed_loose': 1, 'probable': 2, 'crop': 3, 'flat': 4}


def resolve_overlaps(recs, rank=None):
    """Atlas blocks cannot overlap: keep candidates greedily by (status rank, rms) and drop those whose
    cell (block + gutter) intersects an accepted cell of the same plane.  A candidate with exactly the
    rectangle of an accepted block (another image decoding to the same blocks) is kept as an alias."""
    rk = dict(_RANK)
    rk.update(rank or {})
    order = sorted(range(len(recs)), key=lambda i: (rk[recs[i]['status']], recs[i].get('match_rms', 0.0)))
    acc = []
    keep = set()
    for i in order:
        r = recs[i]
        x0, y0, x1, y1 = r['x'] - 1, r['y'] - 1, r['x'] + r['w'] + 1, r['y'] + r['h'] + 1
        clash = False
        for (pl_, ax0, ay0, ax1, ay1, o) in acc:
            if pl_ == r['plane'] and x0 < ax1 and ax0 < x1 and y0 < ay1 and ay0 < y1:
                o_ = recs[o]
                if (r['x'], r['y'], r['w'], r['h']) == (o_['x'], o_['y'], o_['w'], o_['h']):
                    r['shares_block_with'] = o_['image']
                else:
                    clash = True
                    break
        if not clash:
            acc.append((r['plane'], x0, y0, x1, y1, i))
            keep.add(i)
    return [recs[i] for i in sorted(keep)]


def _alpha_rms(plane_alpha, b, rgba):
    if plane_alpha is None:
        return None
    a = np.minimum(255, rgba[:, :, 3].astype(np.int32) * 2).astype(np.uint8)[:, :, None]
    a = orc.resize_bilinear(np.repeat(a, 3, axis=2), int(b['tile_w']), int(b['tile_h']))[:, :, 0]
    pu, pv = b.get('phase', (0, 0))
    if pu or pv:
        a = np.roll(a, (-int(pv), -int(pu)), axis=(0, 1))   # the block starts inside the tile
    reg =plane_alpha[b['y']:b['y'] + a.shape[0], b['x']:b['x'] + a.shape[1]]
    if reg.shape != a.shape:
        return None
    return round(orc.rms(reg, a), 2)


def place_images(planes, images, scales=SCALES, progress=None, crops=True, fixed=None, residual_images=None,
                 checkpoint=None, escalate=True, part=None, matcher=None):
    """Locate the decoded `images` in the decoded `planes` (read_arm_textures output).

    images: [dict(id, rgba (gs alpha), refs [(pc_source, pc_index)])].
    fixed: records already accepted (kept, and cells that no candidate may overlap), e.g. the day layout
    of a night plane set.  Returns (records incl. `fixed`, unplaced).  A record: dict(image, pc_source,
    pc_index, plane, x, y, w, h, tile_w, tile_h, nx, ny, scale, gutter, flip_v, match_rms, alpha_rms,
    status, src_rect).  After the image search, `explain_residual` explains what is left of every plane
    (tile lattices the index lookup missed, crops, flat regions)."""
    recs, unplaced = [], []
    import glob
    import json
    parts = sorted(glob.glob(checkpoint + '.part*of*')) if checkpoint else []
    if checkpoint and os.path.exists(checkpoint):
        with open(checkpoint) as f:
            ck = json.load(f)
        recs, unplaced = ck['recs'], ck['unplaced']
        images_todo = []
    elif part is None and parts and len(parts) == int(parts[0].rsplit('of', 1)[1]):
        # the image search was split over processes (`part`): merge the raw part results
        for pf in parts:
            with open(pf) as f:
                ck = json.load(f)
            recs += ck['recs']
            unplaced += ck['unplaced']
        images_todo = []
    elif part is not None:
        images_todo = images[part[0]::part[1]]
    else:
        images_todo = images
    if matcher is None and images_todo:
        matcher = orc.PlaneMatcher([p['rgb'] for p in planes])
    elif not images_todo:
        matcher = None
    for n, im in enumerate(images_todo):
        rgba = im['rgba']
        h, w = rgba.shape[:2]
        rgb = rgba[:, :, :3]
        ref = im['refs'][0]
        base = dict(image=im['id'], pc_source=ref[0], pc_index=ref[1])
        if spatial_std(rgb) < 1.0:
            unplaced.append(dict(base, w=w, h=h, reason='flat'))
            continue
        found = []
        for b in find_blocks(matcher, rgb, scales, escalate=escalate):
            c = classify(b)
            if c == 'probable':
                a = _alpha_rms(planes[b['plane']].get('alpha'), b, rgba)
                if a is not None and a > 40:
                    continue                             # the alpha plane disagrees: a false positive
            if c != 'rejected':
                found.append((b, c))
        if not found:
            # ETC1-hostile content (saturated text on white, ...): loose rms, but only blocks whose four
            # gutter lines are confirmed, and not more than four of them
            loose = [(b, 'confirmed_loose') for b in find_blocks(matcher, rgb, scales[:1], thr=60.0, escalate=escalate)
                     if all(b['gutter']) and b['rms'] < 60 and b['rms'] <= 0.5 * b['std']]
            if 0 < len(loose) <= 4:
                found = loose
        if not found:
            unplaced.append(dict(base, w=w, h=h, reason='no_match'))
            continue
        for b, c in found:
            recs.append(dict(
                base, plane=b['plane'], x=int(b['x']), y=int(b['y']), w=int(b['w']), h=int(b['h']),
                tile_w=int(b['tile_w']), tile_h=int(b['tile_h']), nx=round(b['nx'], 3), ny=round(b['ny'], 3),
                scale=[b['sx'], b['sy']], gutter=1, flip_v=False, match_rms=round(b['rms'], 2),
                alpha_rms=_alpha_rms(planes[b['plane']].get('alpha'), b, rgba), status=c,
                src_rect=[int(b['phase'][0]), int(b['phase'][1]), int(b['phase'][0] + b['w']), int(b['phase'][1] + b['h'])]))
        if progress:
            progress(n, len(images))
    if part is not None:
        with open('%s.part%dof%d' % (checkpoint, part[0], part[1]), 'w') as f:     # raw search results of this slice
            json.dump(dict(recs=recs, unplaced=unplaced), f)
        return None
    recs = resolve_overlaps(list(fixed or []) + recs, rank={'derived': -1})
    if checkpoint and (images_todo is images or parts) and not os.path.exists(checkpoint):
        with open(checkpoint, 'w') as f:                # stage 1 (the image search) is the slow part: keep it
            json.dump(dict(recs=recs, unplaced=unplaced), f)
    if crops:
        prepared = prepare_residual(residual_images or images)
        for pi, p in enumerate(planes):
            mine = [r for r in recs if r['plane'] == pi]
            for c in explain_residual(p['rgb'], p.get('alpha'), mine, None, prepared=prepared):
                c['plane'] = pi
                c['alpha_rms'] = None
                recs.append(c)
    placed = {r['image'] for r in recs}
    unplaced = [u for u in unplaced if u['image'] not in placed]
    for im in images:
        if im['id'] not in placed and not any(u['image'] == im['id'] for u in unplaced):
            ref = im['refs'][0]
            unplaced.append(dict(image=im['id'], pc_source=ref[0], pc_index=ref[1], w=im['rgba'].shape[1],
                                 h=im['rgba'].shape[0], reason='overlap_rejected'))
    return recs, unplaced


# ---------------------------------------------------------------------------
# PC texture sources
# ---------------------------------------------------------------------------
def _read(path):
    with open(path, 'rb') as f:
        return f.read()


def image_id(rgba):
    return hashlib.md5(rgba.tobytes()).hexdigest()[:16]


def collect_images(sources):
    """sources: [(pc_source, [(pc_index, rgba_gs)])] -> unique decoded images, first-seen order:
    [dict(id, rgba, refs=[(pc_source, pc_index)], w, h)]."""
    uniq = {}
    for src, texs in sources:
        for idx, rgba in texs:
            k = image_id(rgba) + '%dx%d' % rgba.shape[:2][::-1]
            e = uniq.get(k)
            if e is None:
                uniq[k] = dict(id=image_id(rgba), rgba=rgba, refs=[(src, idx)], w=rgba.shape[1], h=rgba.shape[0])
            else:
                e['refs'].append((src, idx))
    return list(uniq.values())


def car_sources(pc_root, section, night):
    """[(pc_source, [(index, rgba_gs)])] of the 50-texture directory (entry 0) of cddata/trm[2]/<section>.dat."""
    rel = 'cddata/%s/%s.dat' % ('trm2' if night else 'trm', section)
    b = _read(os.path.join(pc_root, rel))
    o0 = tx.dat_entries(b)[0][0]
    return [(rel, [(i, tx.decode_txm(b, o0 + o)[1]) for i, (o, s) in enumerate(tx.dat_entries(b, o0))])]


def sectxm_sources(pc_root, area):
    """[(pc_source, [(index, rgba_gs)])] for every cddata/mapdata/<area>/sectxmNN.dat."""
    d = os.path.join(pc_root, 'cddata', 'mapdata', area)
    out = []
    for fn in sorted(os.listdir(d)):
        if fn.lower().startswith('sectxm') and fn.lower().endswith('.dat'):
            b = _read(os.path.join(d, fn))
            out.append(('cddata/mapdata/%s/%s' % (area, fn),
                        [(i, tx.decode_txm(b, o)[1]) for i, (o, s) in enumerate(tx.dat_entries(b))]))
    return out


def place_archive(arm_data, archive, sources, scales=SCALES, progress=None, checkpoint=None, part=None, escalate=True):
    """Placement map dict of one ARM texture archive against PC `sources`.  checkpoint / part: as `place_images`
    (stage 1 = the image search is kept in `checkpoint`, `part` = (K, N) runs slice K of N and returns None; run again
    without `part` after all N slices exist to merge them)."""
    planes = orc.read_arm_textures(os.path.join(arm_data, archive))
    images = collect_images(sources)
    res = place_images(planes, images, scales, progress, checkpoint=checkpoint, part=part, escalate=escalate)
    if res is None:
        return None
    recs, unplaced = res
    return dict(
        archive=archive,
        planes=[dict(entry=p['entry'], index=i, entry_id=p['id'] & 0xffffff, entry_id_full=p['id'], width=p['w'],
                     height=p['h'], format=p['fourcc'].decode())
                for i, p in enumerate(planes)],
        images=[dict(id=im['id'], w=im['w'], h=im['h'], refs=['%s#%d' % r for r in im['refs']]) for im in images],
        textures=recs, unplaced=unplaced)


# ---------------------------------------------------------------------------
# map atlases (aar.texture): <Line>Texture<D|N><k>.aar, k = plane index
# ---------------------------------------------------------------------------
# ARM line name -> the PC cddata/mapdata area directories whose sectxm textures feed it (day / night suffix added)
MAP_LINES = {
    'YamanoteA': ['yamanoteA'],
    'YamanoteB': ['yamanoteB'],
    'Osaka': ['osakaA', 'osakaB'],
    'Tokaido': ['tokaido'],
    'Chuo': ['chuoA'],
    'Join': ['join'],
}


def map_archives(arm_data, line, variant):
    """['<Line>Texture<D|N><k>.aar'] in plane order (those that exist)."""
    out = []
    for k in range(16):
        n = '%sTexture%s%d.aar' % (line, variant, k)
        if os.path.exists(os.path.join(arm_data, n)):
            out.append(n)
    return out


def map_sources(pc_root, line, variant):
    srcs = []
    for a in MAP_LINES[line]:
        area = a if line == 'Join' else '%s_%s' % (a, variant)
        srcs += sectxm_sources(pc_root, area)
    return srcs


def place_line(pc_root, arm_data, line, variant, progress=None, scales=SCALES, checkpoint=None, part=None):
    """Placement of every unique sectxm image of the line against all planes of the line.

    Returns (index dict, {archive: per-archive map dict}); plane numbers in the records are global within
    the line (the archive's position in the list)."""
    archives = map_archives(arm_data, line, variant)
    planes = []
    for a in archives:
        planes += orc.read_arm_textures(os.path.join(arm_data, a))
    images = collect_images(map_sources(pc_root, line, variant))
    # map planes: the stretched scales are rare (9 of 3,394 blocks in Yamanote A D), the escalated lookup is only run unscaled
    res = place_images(planes, images, scales, progress, checkpoint=checkpoint, escalate='first', part=part)
    if res is None:
        return None, None                                  # a slice of the search was written; merge with a later run
    recs, unplaced = res
    return finish_line(line, variant, archives, planes, images, recs, unplaced)


def finish_line(line, variant, archives, planes, images, recs, unplaced):
    imd = {im['id']: im for im in images}
    per = {}
    for pi, a in enumerate(archives):
        mine = [dict(r, plane=0, line_plane=pi) for r in recs if r['plane'] == pi]
        used = sorted({r['image'] for r in mine})
        per[a] = dict(
            archive=a,
            planes=[dict(entry=planes[pi]['entry'], index=0, entry_id=planes[pi]['id'] & 0xffffff,
                         entry_id_full=planes[pi]['id'], width=planes[pi]['w'], height=planes[pi]['h'],
                         format=planes[pi]['fourcc'].decode(), line_plane=pi)],
            images=[dict(id=i, w=imd[i]['w'], h=imd[i]['h'], refs=['%s#%d' % r for r in imd[i]['refs']]) for i in used],
            textures=mine)
    cover = []
    for pi, p in enumerate(planes):
        m = np.zeros((p['h'], p['w']), bool)
        for r in recs:
            if r['plane'] == pi:
                g = r.get('gutter', 1)
                m[max(0, r['y'] - g):r['y'] + r['h'] + g, max(0, r['x'] - g):r['x'] + r['w'] + g] = True
        nb = (p['rgb'].max(axis=2) > 8)
        if p.get('alpha') is not None:
            nb |= p['alpha'] > 8
        cover.append(dict(cells=round(float(m.mean()), 4), nonblack=round(float(nb.mean()), 4),
                          nonblack_uncovered=round(float((nb & ~m).mean()), 4)))
    index = dict(
        line=line, variant=variant, archives=archives,
        images=[dict(id=im['id'], w=im['w'], h=im['h'], refs=['%s#%d' % r for r in im['refs']]) for im in images],
        unplaced=unplaced, plane_cell_coverage=cover,
        n_images=len(images), n_images_placed=len({r['image'] for r in recs}), n_blocks=len(recs))
    return index, per


# ---------------------------------------------------------------------------
# archives whose entries are single images (BGTexture.aar, Effect.aar): entry <-> PC texture
# ---------------------------------------------------------------------------
def bg_sources(pc_root):
    """[(pc_source, [(index, rgba_gs)])] of the sky / placard textures inside cddata/bg/bg*.dat: the
    texture directories are the nested 'DAT' entries 3 (512x304 sky), 4 (64x64) and 5..7 (256x32)."""
    out = []
    d = os.path.join(pc_root, 'cddata', 'bg')
    for fn in sorted(os.listdir(d)):
        if not fn.lower().endswith('.dat'):
            continue
        b = _read(os.path.join(d, fn))
        texs = []
        for i, (o, s) in enumerate(tx.dat_entries(b)):
            sub = b[o:o + s]
            if sub[:4] != tx.DAT_MAGIC:
                continue
            try:
                inner = tx.dat_entries(sub)
                h = tx.txm_header(sub, inner[0][0])
                if (h.fmt & 0x3f) in (tx.PSM_T4, tx.PSM_T8) and h.w * h.h > 0 and len(inner) == 1:
                    texs.append((i, tx.decode_txm(sub, inner[0][0])[1]))
            except (tx.TextureError, IndexError, ValueError):
                pass
        out.append(('cddata/bg/%s' % fn, texs))
    return out


def effect_sources(pc_root):
    """[(pc_source, [(index, rgba_gs)])] of the PS2 effect texture packs (rain, sun/flare, effall) and
    the TXM files under cddata/test."""
    out = []
    for rel in ('cddata/3d/effect/rain_txm.dat', 'cddata/3d/effect/sun_flare_txm.dat', 'cddata/tref/effall_txm.dat',
                'cddata/test/car_txm.dat'):
        b = _read(os.path.join(pc_root, rel))
        out.append((rel, [(i, tx.decode_txm(b, o)[1]) for i, (o, s) in enumerate(tx.dat_entries(b))]))
    d = os.path.join(pc_root, 'cddata', 'test')
    for fn in sorted(os.listdir(d)):
        if fn.lower().endswith('.txm'):
            b = _read(os.path.join(d, fn))
            out.append(('cddata/test/%s' % fn, [(0, tx.decode_txm(b)[1])]))
    return out


def place_singles(arm_data, archive, sources, ok_rms=6.0, loose_rms=14.0):
    """For every image entry of `archive`, the best same-size PC texture (rgb rms; the alpha plane is
    compared too when the entry has one).  Returns a placement-map dict: one 'plane' per entry, matched
    entries as full-image blocks, the others under `arm_only`."""
    ents = []
    d, al = orc.read_alar(os.path.join(arm_data, archive))
    for e in al:
        b = orc.alar_entry(d, e)
        if b[:4] == b'ALTX':
            im = orc.decode_alig(b, orc.altx_image_offset(b))
        elif b[:4] == b'ALIG':
            im = orc.decode_alig(b, 0)
        else:
            continue
        im['entry'] = e['name']
        im['id'] = e['id']
        ents.append(im)
    cands = [(src, i, rgba) for src, texs in sources for i, rgba in texs]
    planes, recs, arm_only = [], [], []
    for pi, im in enumerate(ents):
        planes.append(dict(entry=im['entry'], index=pi, entry_id=im['id'] & 0xffffff, entry_id_full=im['id'],
                           width=im['w'], height=im['h'], format=im['fourcc'].decode()))
        best = None
        for src, i, rgba in cands:
            if rgba.shape[:2] != (im['h'], im['w']):
                continue
            a8 = np.minimum(255, rgba[:, :, 3].astype(np.int32) * 2).astype(np.float32)
            ar = None
            if im['alpha'] is not None:
                ar = float(np.sqrt(((a8 - im['alpha']) ** 2).mean()))
                if ar > 40:
                    continue                           # the alpha plane disagrees
                w = (im['alpha'].astype(np.float32) / 255.0)[:, :, None]       # weight the colours by the ARM alpha
                d2 = (rgba[:, :, :3].astype(np.float32) - im['rgb']) ** 2
                r = float(np.sqrt((w * d2).sum() / (3.0 * w.sum()))) if w.sum() >= 1.0 else orc.rms(rgba[:, :, :3], im['rgb'])
            else:
                r = orc.rms(rgba[:, :, :3], im['rgb'])
            if best is None or r < best[0]:
                best = (r, src, i, ar)
        accept = False
        if best is not None:
            std = spatial_std(im['rgb'])
            accept = best[0] <= loose_rms and best[0] <= 0.5 * std      # low-contrast images match anything
            if not accept and best[0] <= 40 and std > 20:
                # saturated colours: the ETC1 error alone can exceed `loose_rms` (kao: 16.4 against the 13.7
                # of our own encoder on the source) -> accept when the match is within the ETC1 floor
                cand = [c for c in cands if c[0] == best[1] and c[1] == best[2]][0][2]
                from . import textures_etc1 as e1
                dec = e1.decode_etc1(e1.encode_etc1(cand[:, :, :3]), im['w'], im['h'])
                floor = orc.rms(dec, cand[:, :, :3])
                accept = best[0] <= 1.4 * floor + 3.0
        if accept:
            recs.append(dict(image=None, pc_source=best[1], pc_index=best[2], plane=pi, x=0, y=0, w=im['w'], h=im['h'],
                             tile_w=im['w'], tile_h=im['h'], nx=1.0, ny=1.0, scale=[1, 1], gutter=0, flip_v=False,
                             match_rms=round(best[0], 2), alpha_rms=None if best[3] is None else round(best[3], 2),
                             status='confirmed' if best[0] <= ok_rms else 'probable'))
        else:
            arm_only.append(dict(entry=im['entry'], w=im['w'], h=im['h'], format=im['fourcc'].decode(),
                                 best_rms=None if best is None else round(best[0], 2),
                                 best_source='%s#%d' % (best[1], best[2]) if best else None))
    return dict(archive=archive, planes=planes, textures=recs, arm_only=arm_only)


# ---------------------------------------------------------------------------
# night planes: the packer lays out <Line>TextureN<k> exactly like <Line>TextureD<k>
# ---------------------------------------------------------------------------
def _ref_key(ref):
    """'cddata/mapdata/yamanoteA_D/sectxm05.dat#14' -> 'yamanoteA/sectxm05.dat#14' (day/night agnostic)."""
    path, idx = ref.rsplit('#', 1)
    parts = path.split('/')
    area = parts[-2]
    if area.endswith('_D') or area.endswith('_N'):
        area = area[:-2]
    return '%s/%s#%s' % (area, parts[-1], idx)


def place_line_variant(pc_root, arm_data, line, variant, base_index, base_per, progress=None, scales=SCALES, tol=14.0,
                       residual=False):
    """Placement of the `variant` ('N') planes of `line`, derived from the already placed day planes.

    For every night image whose (area, sectxm file, entry) reference also names a placed day image, the
    day blocks are tried first: the night image must match the night plane at the day image's blocks (rms
    below `tol` on the first tile).  The images that fail, or have no day twin, go through the full search
    together; the derived blocks win clashes.  The residual pass is off by default: whatever the day layout
    does not explain (baked images, unmatched content) is not explained for the night planes either."""
    archives = map_archives(arm_data, line, variant)
    planes = []
    for a in archives:
        planes += orc.read_arm_textures(os.path.join(arm_data, a))
    images = collect_images(map_sources(pc_root, line, variant))
    day_by_key = {}
    for im in base_index['images']:
        for r in im['refs']:
            day_by_key.setdefault(_ref_key(r), im['id'])
    day_blocks = {}
    for per in base_per.values():
        for t in per['textures']:
            day_blocks.setdefault(t['image'], []).append(t)
    recs, rest, derived = [], [], 0
    for im in images:
        rgba = im['rgba']
        rgb = rgba[:, :, :3]
        blocks = None
        for src, idx in im['refs']:
            did = day_by_key.get(_ref_key('%s#%d' % (src, idx)))
            if did is not None and did in day_blocks:
                blocks = day_blocks[did]
                break
        ok = blocks is not None
        if ok:
            for b in blocks:
                # the whole block as the night image would fill it (stretch, tiling, crop phase) against the plane
                blk = bd.block_pixels(rgba, b)[:256, :256, :3]
                p = planes[b['line_plane']]['rgb']
                if b['x'] + blk.shape[1] > p.shape[1] or b['y'] + blk.shape[0] > p.shape[0] or \
                        orc.rms(p[b['y']:b['y'] + blk.shape[0], b['x']:b['x'] + blk.shape[1]], blk) > tol:
                    ok = False
                    break
        if ok:
            ref = im['refs'][0]
            for b in blocks:
                recs.append(dict(b, image=im['id'], pc_source=ref[0], pc_index=ref[1], plane=b['line_plane'],
                                 status='derived', alpha_rms=None))
            derived += 1
        else:
            rest.append(im)
    allrecs, unplaced = place_images(planes, rest, scales, progress, crops=residual, fixed=recs, residual_images=images,
                                     escalate='first')
    placed = {r['image'] for r in allrecs}
    for im in rest:
        if im['id'] not in placed and not any(u['image'] == im['id'] for u in unplaced):
            ref = im['refs'][0]
            unplaced.append(dict(image=im['id'], pc_source=ref[0], pc_index=ref[1], w=im['w'], h=im['h'],
                                 reason='overlap_rejected'))
    idx, per = finish_line(line, variant, archives, planes, images, allrecs, unplaced)
    idx['derived_from_day'] = derived
    return idx, per


# ---------------------------------------------------------------------------
# crops: blocks that hold only a part of an image (the used UV region), found by explaining what is left
# ---------------------------------------------------------------------------
def _window_mean_range(T, ps):
    """Per-channel (min, max) of the means of every ps x ps window of the periodic image `T`."""
    th, tw = T.shape[:2]
    ry, rx = int(np.ceil((th + ps) / th)) + 1, int(np.ceil((tw + ps) / tw)) + 1
    E = np.tile(T, (ry, rx, 1))[:th + ps, :tw + ps]
    c = np.pad(E.cumsum(0).cumsum(1), ((1, 0), (1, 0), (0, 0)))
    box = (c[ps:ps + th, ps:ps + tw] - c[0:th, ps:ps + tw] - c[ps:ps + th, 0:tw] + c[0:th, 0:tw]) / float(ps * ps)
    return box.min(axis=(0, 1)), box.max(axis=(0, 1))


def _best_patch_match(patch, images, cache, good=4.0):
    """The image (and the phase inside its periodic extension) whose texture best explains `patch`
    (uint8 (p, p, 3)).  Images whose window-mean range cannot contain the patch mean are skipped (one
    vectorised test); the survivors are correlated best-mean-first and the search stops at an rms below
    `good`.  Returns (rms, image_index, u, v) with (u, v) the texel of the image at the patch's top-left."""
    from scipy.signal import fftconvolve
    P = patch.astype(np.float32)
    ps = P.shape[0]
    tot = float((P ** 2).sum())
    pm = P.mean(axis=(0, 1))
    key = ('range', ps)
    if key not in cache:
        lo = np.empty((len(images), 3), np.float32)
        hi = np.empty((len(images), 3), np.float32)
        sd = np.empty((len(images), 3), np.float32)
        inv = np.zeros(len(images), bool)
        for k, im in enumerate(images):
            lo[k], hi[k] = _window_mean_range(im['rgb_f'], ps)
            th_, tw_ = im['rgb_f'].shape[:2]
            inv[k] = (ps % tw_ == 0) and (ps % th_ == 0)            # every window covers whole periods
            sd[k] = im['rgb_f'].reshape(-1, 3).std(axis=0)
        cache[key] = (lo, hi, sd, inv)
    lo, hi, sd, inv = cache[key]
    ok_mask = ((pm >= lo - 10) & (pm <= hi + 10)).all(axis=1)
    psd = P.reshape(-1, 3).std(axis=0)
    # a window of whole periods has the image's own colour statistics (ETC1 only blurs a little)
    std_ok = (np.abs(psd - sd) <= 0.35 * sd + 6.0).all(axis=1)
    ok = np.nonzero(ok_mask & (std_ok | ~inv))[0]
    # nearest window-mean first: a well explained patch is usually found within the first few
    mid = (lo[ok] + hi[ok]) * 0.5
    ok = ok[np.argsort(np.abs(mid - pm).sum(axis=1))]
    best = (1e9, -1, 0, 0)
    for k in ok[:250]:
        T = images[k]['rgb_f']
        th, tw = T.shape[:2]
        ry, rx = int(np.ceil((ps + th) / th)) + 1, int(np.ceil((ps + tw) / tw)) + 1
        E = np.tile(T, (ry, rx, 1))
        corr = sum(fftconvolve(E[:, :, c], P[::-1, ::-1, c], mode='valid') for c in range(3))
        I = np.pad(np.cumsum(np.cumsum((E ** 2).sum(axis=2), 0), 1), ((1, 0), (1, 0)))
        win = I[ps:, ps:] - I[:-ps, ps:] - I[ps:, :-ps] + I[:-ps, :-ps]
        ssd = (win - 2 * corr + tot) / (ps * ps * 3)
        j = np.unravel_index(int(np.argmin(ssd)), ssd.shape)
        r = float(np.sqrt(max(ssd[j], 0.0)))
        if r < best[0]:
            best = (r, int(k), int(j[1]) % tw, int(j[0]) % th)
            if r < good:
                break
    return best


def prepare_residual(images):
    """Candidate set of `explain_residual` (float copies of the textured images, the single-colour images and a cache
    of per-image window statistics); build it once and pass it for every plane of a line."""
    cand, flats = [], []
    for im in images:
        if spatial_std(im['rgba'][:, :, :3]) < 1.0:
            flats.append(im)
        else:
            cand.append(dict(im, rgb_f=im['rgba'][:, :, :3].astype(np.float32)))
    return dict(cand=cand, flats=flats, cache={})


def explain_residual(plane_rgb, plane_alpha, records, images, thr=12.0, min_area=48, ps=None, max_iter=400,
                     gutter=1, prepared=None):
    """Find crop / lattice blocks in the part of the plane that `records` leave unexplained.

    Every connected unexplained region is explained from a seed patch: the patch is matched against the
    periodic extension of the candidate images, then the rectangle around it grows while the plane keeps
    following the periodic image (accepted cells are barriers); the outer clamp-gutter lines are trimmed.
    images: [dict(id, rgba, refs)].  Returns new records (status 'crop', plane 0): block rectangle,
    `src_rect` [u0, v0, u1, v1] in image texels (periodic beyond the image), tile_w / tile_h = the image
    size (scale 1)."""
    from scipy import ndimage
    H, W = plane_rgb.shape[:2]
    taken = np.zeros((H, W), bool)
    for r in records:
        g = r.get('gutter', 1)
        taken[max(0, r['y'] - g):r['y'] + r['h'] + g, max(0, r['x'] - g):r['x'] + r['w'] + g] = True
    nb = plane_rgb.max(axis=2) > 8
    if plane_alpha is not None:
        nb |= plane_alpha > 8
    if prepared is None:
        prepared = prepare_residual(images)
    cand, flats, cache = prepared['cand'], prepared['flats'], prepared['cache']
    out = []
    P = plane_rgb.astype(np.float32)
    rounds = 0
    stalled = np.zeros((H, W), bool)          # components that could not be explained (kept out of the next rounds)
    while rounds < max_iter:
        rounds += 1
        un = nb & ~taken & ~stalled
        if not un.any():
            break
        un = ndimage.binary_opening(un, structure=np.ones((3, 3)))
        lab, n = ndimage.label(un)
        if n == 0:
            break
        areas = ndimage.sum(un, lab, index=np.arange(1, n + 1))
        order = [int(k) + 1 for k in np.argsort(-areas) if areas[k] >= min_area]
        if not order:
            break
        progressed = False
        for k in order[:40]:
            comp = (lab == k) & ~taken
            if comp.sum() < min_area:
                continue
            inner = ndimage.binary_erosion(comp, structure=np.ones((3, 3)), iterations=2)
            iy, ix = np.nonzero(inner)
            if len(iy) == 0:
                stalled |= comp
                continue
            psz = ps or (64 if inner.sum() > 64 * 64 * 4 else 32 if inner.sum() > 32 * 32 * 3 else 16)
            seeds_c = []
            step = max(1, len(iy) // 120)
            for j in range(0, len(iy), step):
                cy, cx = int(iy[j]), int(ix[j])
                y0_, x0_ = cy - psz // 2, cx - psz // 2
                if y0_ < 0 or x0_ < 0 or y0_ + psz > H or x0_ + psz > W or not comp[y0_:y0_ + psz, x0_:x0_ + psz].all():
                    continue
                seeds_c.append((spatial_std(P[y0_:y0_ + psz, x0_:x0_ + psz]), x0_, y0_))
            seeds_c.sort(reverse=True)
            tried = []
            # a large region merges several blocks: patches at its edges straddle two of them and match nothing, so
            # besides the most textured patches also try the deepest interior points (far from every edge)
            ys_c, xs_c = np.nonzero(comp)
            ya, yb, xa, xb = ys_c.min(), ys_c.max() + 1, xs_c.min(), xs_c.max() + 1
            depth = ndimage.distance_transform_edt(np.pad(comp[ya:yb, xa:xb], 1))[1:-1, 1:-1]
            for _ in range(3):
                dy_, dx_ = np.unravel_index(int(np.argmax(depth)), depth.shape)
                if depth[dy_, dx_] < psz // 2 + 1:
                    break
                y0_, x0_ = ya + dy_ - psz // 2, xa + dx_ - psz // 2
                if y0_ >= 0 and x0_ >= 0 and y0_ + psz <= H and x0_ + psz <= W:
                    tried.append((x0_, y0_))
                depth[max(0, dy_ - psz):dy_ + psz, max(0, dx_ - psz):dx_ + psz] = 0
            for sd, x0_, y0_ in seeds_c:
                if all(abs(x0_ - tx_) >= psz or abs(y0_ - ty_) >= psz for tx_, ty_ in tried):
                    tried.append((x0_, y0_))
                if len(tried) >= 5:
                    break
            best = (seeds_c[0]) if seeds_c else None
            blk = None
            if tried:                                          # explain the region from the images (seeds: interior + textured)
                for (px, py) in tried:
                    r, ki, u0, v0 = _best_patch_match(plane_rgb[py:py + psz, px:px + psz], cand, cache)
                    if r > thr or ki < 0:
                        continue
                    blk = _grow_block(P, nb, taken, cand[ki]['rgb_f'], px, py, psz, u0, v0, thr)
                    if blk is not None:
                        break
            if blk is None and flats and seeds_c:
                # a flat-coloured region: a block of a single-colour image (the position does not change the
                # picture, but the cell belongs to the layout); the region of similar colour around the flattest
                # patch must be a filled rectangle
                fl = min(seeds_c)
                if fl[0] < 4.0 and _flat_block(P, comp, fl[1], fl[2], psz, flats, gutter, out, taken, ndimage):
                    progressed = True
                    continue
            if blk is None:
                stalled |= comp
                continue
            x0, y0, x1, y1, rr = blk
            T = cand[ki]['rgb_f']
            th, tw = T.shape[:2]
            u_start = (x0 - px + u0) % tw
            v_start = (y0 - py + v0) % th
            ref = cand[ki]['refs'][0]
            out.append(dict(image=cand[ki]['id'], pc_source=ref[0], pc_index=ref[1], plane=0, x=int(x0), y=int(y0),
                            w=int(x1 - x0), h=int(y1 - y0), tile_w=int(tw), tile_h=int(th),
                            nx=round((x1 - x0) / tw, 3), ny=round((y1 - y0) / th, 3), scale=[1, 1], gutter=gutter,
                            flip_v=False, match_rms=round(rr, 2), alpha_rms=None, status='crop',
                            src_rect=[int(u_start), int(v_start), int(u_start + x1 - x0), int(v_start + y1 - y0)]))
            taken[max(0, y0 - gutter):y1 + gutter, max(0, x0 - gutter):x1 + gutter] = True
            progressed = True
        if not progressed:
            break
    return out


def _match_candidates(patch, cands, good=4.0):
    """`_best_patch_match` without the statistics prefilter for a short candidate list (the images of the cells next to a gap):
    -> (rms, index into cands, u, v)"""
    from scipy.signal import fftconvolve
    P = patch.astype(np.float32)
    ps = P.shape[0]
    tot = float((P ** 2).sum())
    best = (1e9, -1, 0, 0)
    for k, im in enumerate(cands):
        T = im['rgb_f']
        th, tw = T.shape[:2]
        ry, rx = int(np.ceil((ps + th) / th)) + 1, int(np.ceil((ps + tw) / tw)) + 1
        E = np.tile(T, (ry, rx, 1))
        corr = sum(fftconvolve(E[:, :, c], P[::-1, ::-1, c], mode='valid') for c in range(3))
        I = np.pad(np.cumsum(np.cumsum((E ** 2).sum(axis=2), 0), 1), ((1, 0), (1, 0)))
        win = I[ps:, ps:] - I[:-ps, ps:] - I[ps:, :-ps] + I[:-ps, :-ps]
        ssd = (win - 2 * corr + tot) / (ps * ps * 3)
        j = np.unravel_index(int(np.argmin(ssd)), ssd.shape)
        r = float(np.sqrt(max(ssd[j], 0.0)))
        if r < best[0]:
            best = (r, k, int(j[1]) % tw, int(j[0]) % th)
            if r < good:
                break
    return best


def explain_gaps(plane_rgb, plane_alpha, records, images, thr=12.0, psizes=(48, 32, 24, 16, 12, 8), min_area=40, gutter=1,
                 prepared=None, max_seeds=60, max_blocks=600, neighbours=96, global_min_ps=32, max_global=200, max_tries=800):
    """Second residual pass: the unexplained rectangles that `explain_residual` cannot seed (narrow gaps and strips between
    placed cells: its seed patch is as large as the whole connected region allows, 64 / 32 / 16 px, and a region that
    merges many gaps never offers a window of that size).  For every patch size in `psizes` (large first) the windows that
    lie fully inside the unexplained non-black texels are tried (most textured first, on a grid of half a patch) against the
    periodic extensions of the images; the first window explained at rms < thr is grown as in `explain_residual`
    (`_grow_block`) and recorded as a 'crop' block.  `neighbours` > 0: a window is first tried against the images of the placed
    cells within that many texels (a gap beside a crop of an image is usually another crop of the same image: a handful of
    candidates instead of thousands); only windows of at least `global_min_ps` texels (at most `max_global` of them per plane) fall
    back to every image.  Returns the new records (plane 0, `status` 'crop')."""
    H, W = plane_rgb.shape[:2]
    taken = np.zeros((H, W), bool)
    for r in records:
        g = r.get('gutter', 1)
        taken[max(0, r['y'] - g):r['y'] + r['h'] + g, max(0, r['x'] - g):r['x'] + r['w'] + g] = True
    nb = plane_rgb.max(axis=2) > 8
    if plane_alpha is not None:
        nb |= plane_alpha > 8
    if prepared is None:
        prepared = prepare_residual(images)
    cand, cache = prepared['cand'], prepared['cache']
    P = plane_rgb.astype(np.float32)
    out = []
    if not cand:
        return out
    by_id = {c['id']: i for i, c in enumerate(cand)}
    recs_n = [(r['x'] - 1, r['y'] - 1, r['x'] + r['w'] + 1, r['y'] + r['h'] + 1, r.get('pixels_image') or r['image']) for r in records]
    rbox = np.array([b[:4] for b in recs_n], np.int64).reshape(-1, 4)
    rimg = [b[4] for b in recs_n]
    n_global = [0]

    def near_candidates(px, py, ps):
        if not neighbours or len(rbox) == 0:
            return []
        m = (rbox[:, 0] < px + ps + neighbours) & (rbox[:, 2] > px - neighbours) & (rbox[:, 1] < py + ps + neighbours) & (rbox[:, 3] > py - neighbours)
        seen, res = set(), []
        for j in np.nonzero(m)[0]:
            iid = rimg[j]
            if iid not in seen and iid in by_id:
                seen.add(iid)
                res.append(by_id[iid])
        return res

    def integral(a):
        return np.pad(a.cumsum(0).cumsum(1), ((1, 0), (1, 0)))

    def box(I, ps):
        return I[ps:, ps:] - I[:-ps, ps:] - I[ps:, :-ps] + I[:-ps, :-ps]

    gray = P.mean(axis=2).astype(np.float64)
    Ig, Ig2 = integral(gray), integral(gray ** 2)
    for ps in psizes:
        if ps > min(H, W):
            continue
        var = np.maximum(box(Ig2, ps) / (ps * ps) - (box(Ig, ps) / (ps * ps)) ** 2, 0.0)      # texture of every window (top-left index)
        failed = np.zeros((H - ps + 1, W - ps + 1), bool)
        tries = 0
        while len(out) < max_blocks and tries < max_tries:
            full = box(integral((nb & ~taken).astype(np.int32)), ps) == ps * ps
            full &= ~failed
            full &= var > 4.0
            ys, xs = np.nonzero(full[::max(1, ps // 2), ::max(1, ps // 2)])
            if len(ys) == 0:
                break
            ys, xs = ys * max(1, ps // 2), xs * max(1, ps // 2)
            order = np.argsort(-var[ys, xs])[:max_seeds]
            progressed = False
            for k in order:
                py, px = int(ys[k]), int(xs[k])
                patch = plane_rgb[py:py + ps, px:px + ps]
                r, ki, u0, v0 = 1e9, -1, 0, 0
                near = near_candidates(px, py, ps)
                if near:
                    rr_, kk, u0, v0 = _match_candidates(patch, [cand[i] for i in near])
                    if kk >= 0:
                        r, ki = rr_, near[kk]
                if (ki < 0 or r > thr) and (not neighbours or (ps >= global_min_ps and n_global[0] < max_global)):
                    n_global[0] += 1
                    r, ki, u0, v0 = _best_patch_match(patch, cand, cache)
                blk = None
                if ki >= 0 and r <= thr:
                    blk = _grow_block(P, nb, taken, cand[ki]['rgb_f'], px, py, ps, u0, v0, thr)
                tries += 1
                if blk is None:
                    # the windows that overlap a failed one mostly fail as well (same unexplained texture)
                    failed[max(0, py - ps // 2):py + ps // 2 + 1, max(0, px - ps // 2):px + ps // 2 + 1] = True
                    if tries >= max_tries:
                        break
                    continue
                x0, y0, x1, y1, rr = blk
                T = cand[ki]['rgb_f']
                th, tw = T.shape[:2]
                u_start = (x0 - px + u0) % tw
                v_start = (y0 - py + v0) % th
                ref = cand[ki]['refs'][0]
                out.append(dict(image=cand[ki]['id'], pc_source=ref[0], pc_index=ref[1], plane=0, x=int(x0), y=int(y0),
                                w=int(x1 - x0), h=int(y1 - y0), tile_w=int(tw), tile_h=int(th),
                                nx=round((x1 - x0) / tw, 3), ny=round((y1 - y0) / th, 3), scale=[1, 1], gutter=gutter,
                                flip_v=False, match_rms=round(rr, 2), alpha_rms=None, status='crop',
                                src_rect=[int(u_start), int(v_start), int(u_start + x1 - x0), int(v_start + y1 - y0)]))
                taken[max(0, y0 - gutter):y1 + gutter, max(0, x0 - gutter):x1 + gutter] = True
                progressed = True
                break
            if not progressed and len(order) < max_seeds:
                break
    return out


def _flat_block(P, comp, fx, fy, psz, flats, gutter, out, taken, ndimage):
    """Explain the similar-colour rectangle around the flat patch (fx, fy, psz x psz) of `comp` by a
    single-colour image; appends the record to `out` and marks `taken`.  Returns True on success."""
    col = np.median(P[fy:fy + psz, fx:fx + psz].reshape(-1, 3), axis=0)
    sim = comp & (np.abs(P - col).max(axis=2) < 12.0)
    l2, n2 = ndimage.label(sim)
    seed_lab = int(l2[fy + psz // 2, fx + psz // 2])
    if not seed_lab:
        return False
    reg = l2 == seed_lab
    ys_, xs_ = np.nonzero(reg)
    bx0, bx1, by0, by1 = int(xs_.min()), int(xs_.max()) + 1, int(ys_.min()), int(ys_.max()) + 1
    rw, rh = bx1 - bx0, by1 - by0
    if reg.sum() < 0.95 * rw * rh or rw < 8 or rh < 8:
        return False
    col = P[by0:by1, bx0:bx1].reshape(-1, 3).mean(axis=0)
    fb = None
    for fim in flats:
        fim_h, fim_w = fim['rgba'].shape[:2]
        fc = fim['rgba'][0, 0, :3].astype(np.float32)
        dist = float(np.abs(fc - col).max())
        # the similar-colour region is the block (the gutter ring blends with the black outside in the ETC1
        # blocks) or the whole cell
        as_block = (rw % fim_w == 0) and (rh % fim_h == 0)
        as_cell = ((rw - 2 * gutter) % fim_w == 0) and ((rh - 2 * gutter) % fim_h == 0)
        key = (dist, 0 if (as_block or as_cell) else 1, -fim_w * fim_h)
        if fb is None or key < fb[0]:
            fb = (key, fim, as_block or not as_cell)
    if fb is None or fb[0][0] > 10.0:
        return False
    fim = fb[1]
    fim_h, fim_w = fim['rgba'].shape[:2]
    g_ = 0 if fb[2] else gutter
    ref = fim['refs'][0]
    bw, bh = rw - 2 * g_, rh - 2 * g_
    out.append(dict(image=fim['id'], pc_source=ref[0], pc_index=ref[1], plane=0, x=int(bx0 + g_), y=int(by0 + g_),
                    w=int(bw), h=int(bh), tile_w=int(fim_w), tile_h=int(fim_h), nx=round(bw / fim_w, 3),
                    ny=round(bh / fim_h, 3), scale=[1, 1], gutter=gutter, flip_v=False, match_rms=round(fb[0][0], 2),
                    alpha_rms=None, status='flat', src_rect=[0, 0, int(bw), int(bh)]))
    taken[max(0, by0 - gutter):by1 + gutter, max(0, bx0 - gutter):bx1 + gutter] = True
    return True


def _block_xy(T, xa, xb, ya, yb, px, py, u0, v0):
    th, tw = T.shape[:2]
    ys = np.arange(ya, yb)
    xs = np.arange(xa, xb)
    return T[(ys[:, None] - py + v0) % th, (xs[None, :] - px + u0) % tw]


def _grow_block(P, nb, taken, T, px, py, ps, u0, v0, thr):
    """Grow the seed rectangle (px, py, ps x ps) over the plane while it follows the periodic image T
    (texel (u0, v0) at the seed's top-left).  Returns (x0, y0, x1, y1, rms) or None."""
    H, W = P.shape[:2]
    x0, y0, x1, y1 = px, py, px + ps, py + ps
    lim = thr * 1.3

    def ok(xa, xb, ya, yb):
        if xa < 0 or ya < 0 or xb > W or yb > H:
            return False
        if taken[ya:yb, xa:xb].any() or not nb[ya:yb, xa:xb].any():
            return False
        return orc.rms(P[ya:yb, xa:xb], _block_xy(T, xa, xb, ya, yb, px, py, u0, v0)) < lim

    grew = True
    while grew:
        grew = False
        for step in (16, 4, 1):               # big steps over large tiled blocks first, then refine
            while ok(x0 - step, x0, y0, y1):
                x0 -= step
                grew = True
            while ok(x1, x1 + step, y0, y1):
                x1 += step
                grew = True
            while ok(x0, x1, y0 - step, y0):
                y0 -= step
                grew = True
            while ok(x0, x1, y1, y1 + step):
                y1 += step
                grew = True
    # the outermost line on each side may be the clamp gutter (a duplicate of the line inside it)
    if x1 - x0 > 4 and orc.rms(P[y0:y1, x1 - 1], P[y0:y1, x1 - 2]) <= 1.5:
        x1 -= 1
    if x1 - x0 > 4 and orc.rms(P[y0:y1, x0], P[y0:y1, x0 + 1]) <= 1.5:
        x0 += 1
    if y1 - y0 > 4 and orc.rms(P[y1 - 1, x0:x1], P[y1 - 2, x0:x1]) <= 1.5:
        y1 -= 1
    if y1 - y0 > 4 and orc.rms(P[y0, x0:x1], P[y0 + 1, x0:x1]) <= 1.5:
        y0 += 1
    rr = orc.rms(P[y0:y1, x0:x1], _block_xy(T, x0, x1, y0, y1, px, py, u0, v0))
    if (x1 - x0) * (y1 - y0) < 48 or rr > thr * 1.5:
        return None
    return x0, y0, x1, y1, rr


def fix_block_phases(planes, records, images):
    """Re-derive the tile phase (`src_rect`) of the lattice blocks of `records`.

    Placement maps made before the phase was recorded assume that every block starts at texel 0 of its tile;
    a block that was extended by a partial tile on its left / top side starts inside the tile.  The whole tiles
    of the block (counted from its origin) are averaged into one period and circularly correlated with the
    (stretched) tile; the best few phases are rendered and compared with the plane, and the best replaces the
    recorded one when it fits clearly better.  Single-tile blocks are skipped (a lattice whose two partial
    tiles add up to a whole tile has a whole-tile extent and a non-zero phase too).
    Records are updated in place; returns the number changed.
    planes: read_arm_textures output; images: {image id: rgba (PS2 alpha)}."""
    changed = 0
    for r in records:
        if r.get('status') in ('crop', 'flat') or r.get('tile_w') is None:
            continue
        tw, th = int(r['tile_w']), int(r['tile_h'])
        if r['w'] == tw and r['h'] == th:
            continue                                    # one whole tile: phase 0
        img = images.get(r['image'])
        if img is None:
            continue
        sx, sy = r.get('scale', [1, 1])
        T = tx.to_rgba8(img)[:, :, :3]
        if (sx, sy) != (1, 1):
            T = orc.resize_bilinear(T, T.shape[1] * sx, T.shape[0] * sy)
        if T.shape[:2] != (th, tw):
            continue
        plane = planes[r['plane']]['rgb']
        ref = plane[r['y']:r['y'] + r['h'], r['x']:r['x'] + r['w']]
        nxt, nyt = r['w'] // tw, r['h'] // th
        if nxt < 1 or nyt < 1:
            continue
        # one period of the plane content: F[a, b] = T[(a + v) % th, (b + u) % tw] for the block's phase (u, v)
        F = ref[:nyt * th, :nxt * tw].astype(np.float32).reshape(nyt, th, nxt, tw, 3).mean(axis=(0, 2))
        Tf = T.astype(np.float32)
        corr = sum(np.fft.ifft2(np.fft.fft2(Tf[:, :, c]) * np.conj(np.fft.fft2(F[:, :, c]))).real for c in range(3))
        cands = []
        for o in np.argsort(-corr, axis=None)[:64]:
            jy, jx = np.unravel_index(int(o), corr.shape)
            c = (int(jx), int(jy))
            if c not in cands:
                cands.append(c)
            if len(cands) >= 4:
                break
        cur = r.get('src_rect') or [0, 0, r['w'], r['h']]
        cu, cv = cur[0] % tw, cur[1] % th

        def err(u, v):
            q = dict(r, src_rect=[u, v, u + r['w'], v + r['h']])
            return orc.rms(ref, bd.block_pixels(img, q)[:, :, :3])
        e0 = err(cu, cv)
        best = (e0, cu, cv)
        for u, v in set(cands) - {(cu, cv)}:
            e = err(u, v)
            if e < best[0]:
                best = (e, u, v)
        if best[0] < 0.8 * e0 - 0.5:
            r['src_rect'] = [best[1], best[2], best[1] + r['w'], best[2] + r['h']]
            r['match_rms_block'] = round(float(best[0]), 2)
            changed += 1
    return changed
