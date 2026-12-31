"""Development-time completion of the car atlas placement maps from the ARM car models (module C2).

The placement maps of module B say where a decoded PC image sits in an ARM car atlas; they were found by matching atlas pixels.  Three
kinds of texture are missed by that search or attributed to the wrong block: single-colour and tiny images (`unplaced: flat`), art the ARM
re-coloured (`no_match`: the baked body sides), and images that the ARM atlas holds several times (every PS2 texture index has its own
block even when two indices decode to the same image).  The ARM models know the answer: every polygon of a texture lands in ONE block of the
atlas and ``uv = (x - u0 + (u - k) * tile_w) / plane_w`` (INTERFACES.md C-UV).  This module

  1. matches every ARM triangle of a car archive to the PS2 triangle with the same three positions (the ARM triangle SET is the PS2 set),
  2. per texture: finds which records of its image explain which polygons (tolerance of the PS2 floor() quantisation), keeps those as the
     texture's own block list (`tx_blocks`), and fits NEW records (status `uvfit`) for the polygons no record explains: with the tile size
     of the image (stretch included), the block origin of every vertex is  X = U - (u - k) * tile_w  and clusters at integer texels,
  3. writes a completed placement map: the original records + the new ones (inserted FIRST so that module B's confirmed cells win where
     they overlap), `tx_blocks`, `tx_flags` (textures whose polygons all collapse onto the block origin in the ARM: environment-mapped
     body parts, see `part_flags`).

The result is ARM-derived metadata exactly like the placement maps themselves (kept outside git); the ARM Data is a development-time oracle
only.  The model converter (`models_cars.CarPlacement`) and the atlas builder (module B) read the completed maps.

    cd tools/pc_assets && python3 -m aar.models_carfit --pc-root PC --arm-data ARM --placement-in DIR --placement-out DIR [--only Chu02_2 ...] [--pixel-check]
"""

import argparse
import copy
import json
import math
import os
import sys
from collections import Counter, defaultdict

try:
    from . import models_alms as MA
    from . import models_cars as C
    from . import models_geom as G
    from . import models_ps2 as P
except ImportError:
    import models_alms as MA
    import models_cars as C
    import models_geom as G
    import models_ps2 as P

LIT = 0.0
TOL = 1.5            # atlas units: tolerance of the structural test (PS2 floor() quantisation + rounding)


# ---------------------------------------------------------------------------
# ARM triangle <-> PS2 triangle matching
# ---------------------------------------------------------------------------
def ps2_triangles(pr):
    """-> (triangles [(i, j, k, polygon id)], vertex instances [(pos, n16, uv16, tx, packet id)]) of a PdbRecord"""
    vinst, tris = [], []
    polyid = 0
    pkid = 0
    for pa, ps in enumerate(pr.passes):
        for pk in ps.packets:
            b = G.packet_binding(pk)
            tx = ps.bindings[b][0] if b < len(ps.bindings) else None
            base = len(vinst)
            for i in range(pk.n):
                pos = tuple(G.f32(G.f32(c) / G.f32(G.POS_DIV)) for c in pk.pos[i])
                vinst.append((pos, pk.nrm[i] if pk.nrm else (0, 0, 4096), pk.uv[i] if pk.uv else (0, 0), tx, pkid))
            for poly in G.packet_polygons(pk):
                for t in poly:
                    tris.append((base + t[0], base + t[1], base + t[2], polyid))
                polyid += 1
            pkid += 1
    return tris, vinst


def match_part(pr, alms):
    """ARM triangles (of the one block of `alms`) -> candidate PS2 triangles.  Returns (tris, vinst, matches) where matches[i] is a list of
    (ps2 triangle index, perm) for ARM triangle i (ARM vertex j is the PS2 vertex t[perm[j]])."""
    tris, vinst = ps2_triangles(pr)
    blk = alms.blocks[0]
    c, r = alms.off, alms.scale
    inv = 32767.0 / r
    grid = defaultdict(list)
    for i, v in enumerate(vinst):
        q = tuple(int(math.floor((v[0][k] - c[k]) * inv + 0.5)) for k in range(3))
        grid[q].append(i)

    def cands(q):
        out = set()
        for dx in (-1, 0, 1):
            for dy in (-1, 0, 1):
                for dz in (-1, 0, 1):
                    out.update(grid.get((q[0] + dx, q[1] + dy, q[2] + dz), ()))
        return out
    vc = [cands(q) for q in blk.raw_pos]
    inst2tri = defaultdict(list)
    for ti, t in enumerate(tris):
        for v in t[:3]:
            inst2tri[v].append(ti)
    perms = ((0, 1, 2), (0, 2, 1), (1, 0, 2), (1, 2, 0), (2, 0, 1), (2, 1, 0))
    res = []
    for ai in range(len(blk.idx) // 3):
        a, b, cc = blk.idx[3 * ai:3 * ai + 3]
        sets = (vc[a], vc[b], vc[cc])
        cand = set()
        for v in sets[0]:
            for ti in inst2tri.get(v, ()):
                vs = tris[ti][:3]
                for perm in perms:
                    if vs[perm[0]] in sets[0] and vs[perm[1]] in sets[1] and vs[perm[2]] in sets[2]:
                        cand.add((ti, perm))
        res.append(cand)
    return tris, vinst, res


def _unit(n):
    l = math.sqrt(sum(c * c for c in n)) or 1.0
    return tuple(c / l for c in n)


class Poly(object):
    """one source polygon of a texture with the ARM's uv of its vertices"""
    __slots__ = ('key', 'slot', 'part', 'poly', 'tx', 'us', 'ws', 'ku', 'kv', 'arm', 'pk')


def archive_polygons(pc_root, name, arm_parts):
    """[Poly] of a car archive: PS2 polygons (the unit of the uv fold) matched to ARM triangles.  arm_parts: {key: Alms}"""
    rank = sorted(f[:-4] for f in os.listdir(os.path.join(pc_root, 'cddata', 'trm')) if f.endswith('.dat')).index(name)
    slots = C.load_car_pack(pc_root, name)
    origin = C.SLOT_ORIGIN.get(name, 0)
    out = []
    for s0, recs in enumerate(slots):
        for p, rec in enumerate(recs):
            key = C.part_key(rank, s0 + origin, p)
            alms = arm_parts.get(key)
            if alms is None:
                continue
            pr = P.decode_record(rec)
            tris, vinst, matches = match_part(pr, alms)
            blk = alms.blocks[0]
            polys = {}
            for ai, cand in enumerate(matches):
                av = blk.idx[3 * ai:3 * ai + 3]
                best = None
                for ti, perm in cand:
                    t = tris[ti]
                    d = 0.0
                    for j in range(3):
                        pn = G.ps2_normal(vinst[t[perm[j]]][1])
                        if pn is None:
                            continue
                        an = _unit(blk.nrm[av[j]])
                        d += sum((pn[k] - an[k]) ** 2 for k in range(3))
                    if best is None or d < best[0]:
                        best = (d, ti, perm)
                if best is None:
                    continue
                _, ti, perm = best
                t = tris[ti]
                pl = polys.get(t[3])
                if pl is None:
                    pl = polys[t[3]] = dict(vs={}, txs=set(), pk=vinst[t[0]][4])
                for j in range(3):
                    vi = vinst[t[perm[j]]]
                    pl['vs'].setdefault((t[perm[j]], tuple(blk.uv[av[j]])), (vi[2], tuple(blk.uv[av[j]])))
                    pl['txs'].add(vi[3])
            for pid, pl in sorted(polys.items()):
                if len(pl['txs']) != 1:
                    continue
                po = Poly()
                po.key, po.slot, po.part, po.poly, po.pk = key, s0, p, pid, pl['pk']
                po.tx = next(iter(pl['txs']))
                vals = list(pl['vs'].values())
                raw_u = [v[0][0] for v in vals]
                raw_v = [v[0][1] for v in vals]
                po.us, po.ws = G.unwrap_s16(raw_u), G.unwrap_s16(raw_v)
                po.ku, po.kv = G.wrap_shift(po.us), G.wrap_shift(po.ws)
                po.arm = [v[1] for v in vals]
                out.append(po)
    return out


# ---------------------------------------------------------------------------
# fitting
# ---------------------------------------------------------------------------
def poly_consistent(po, blk, f=0.5):
    """does the polygon's ARM uv agree with the block (tolerance TOL atlas units, source offset f in the PS2 step)"""
    for u, w, (au, av) in zip(po.us, po.ws, po.arm):
        eu = blk.uv(u - po.ku, w - po.kv, f, f)
        if abs(eu[0] - au) > TOL or abs(eu[1] - av) > TOL:
            return False
    return True


def vote_origin(po, tile_w, tile_h, pw, ph):
    """(X, Y, spread_x, spread_y) of the tile origin (texels) implied by every vertex of the polygon for a given tile size"""
    xs = [au * pw / 4096.0 - (u - po.ku) / 4096.0 * tile_w for u, (au, av) in zip(po.us, po.arm)]
    ys = [av * ph / 4096.0 - (w - po.kv) / 4096.0 * tile_h for w, (au, av) in zip(po.ws, po.arm)]
    return sum(xs) / len(xs), sum(ys) / len(ys), max(xs) - min(xs), max(ys) - min(ys)


def fit_archive(pc_root, name, arm_parts, placement, log=None, min_polys=2):
    """-> (completed placement dict, report dict)"""
    pl = copy.deepcopy(placement)
    plane = pl['planes'][0]
    pw, ph = plane['width'], plane['height']
    polys = archive_polygons(pc_root, name, arm_parts)
    recs = pl['textures']
    imgs = {im['id']: im for im in pl['images']}
    ref2img = {}
    for im in pl['images']:
        for ref in im['refs']:
            ref2img[int(ref.rsplit('#', 1)[1])] = im
    unpl = {u['pc_index']: u for u in pl.get('unplaced', ())}
    byimg = defaultdict(list)
    for i, t in enumerate(recs):
        byimg[t['image']].append(i)
    blocks = [C.CarBlock(t, pw, ph) for t in recs]
    by_tx = defaultdict(list)
    for po in polys:
        by_tx[po.tx].append(po)
    rep = Counter()
    new_recs = []
    tx_blocks = {}
    tx_flags = {}
    part_const = defaultdict(Counter)       # (slot, part, tx) -> {'const': polygons collapsed onto the block origin, 'all': polygons}
    for tx, plist in sorted(by_tx.items(), key=lambda kv: (kv[0] is None, kv[0])):
        if tx is None:
            continue
        im = ref2img.get(tx)
        un = unpl.get(tx)
        cand_idx = list(byimg.get(im['id'], [])) if im else []
        # records explaining polygons
        count = Counter()
        unexpl = []
        for po in plist:
            ok = [i for i in cand_idx if poly_consistent(po, blocks[i])]
            for i in ok:
                count[i] += 1
            if not ok:
                unexpl.append(po)
        used = [i for i, _ in count.most_common()]
        rep['polygons'] += len(plist)
        rep['explained by a record of the image'] += len(plist) - len(unexpl)
        # polygons that collapse onto the block origin (environment mapped): flag, not a block
        resid = []
        nconst = 0
        for po in plist:
            part_const[(po.slot, po.part, tx)]['all'] += 1
        for po in unexpl:
            if len(set(po.arm)) == 1 and len(set(po.us)) + len(set(po.ws)) > 2:
                nconst += 1
                part_const[(po.slot, po.part, tx)]['const'] += 1
            else:
                resid.append(po)
        if nconst:
            tx_flags.setdefault(str(tx), {})['const_polygons'] = nconst
            rep['polygons collapsed onto one texel'] += nconst
        # new blocks for the rest
        if resid:
            if cand_idx:
                tw, th = recs[cand_idx[0]]['tile_w'], recs[cand_idx[0]]['tile_h']
                sc = recs[cand_idx[0]]['scale']
                src = 'record'
            elif im is not None:
                tw, th = im['w'], im['h']
                sc = [1, 1]
                src = 'image'
            else:
                rep['polygons of a texture without image info'] += len(resid)
                continue
            clusters = defaultdict(list)
            for po in resid:
                X, Y, sx, sy = vote_origin(po, tw, th, pw, ph)
                if sx < 0.75 and sy < 0.75 and abs(X - round(X)) < 0.35 and abs(Y - round(Y)) < 0.35:
                    clusters[(int(round(X)), int(round(Y)))].append(po)
            nfit = 0
            for (X, Y), plst in sorted(clusters.items(), key=lambda kv: -len(kv[1])):
                if len(plst) < min_polys and len(clusters) > 1 and len(resid) > 3:
                    continue
                eu1 = max((u - po.ku) / 4096.0 for po in plst for u in po.us)
                ev1 = max((w - po.kv) / 4096.0 for po in plst for w in po.ws)
                nx = max(1, int(math.ceil(eu1 - 1e-6)))
                ny = max(1, int(math.ceil(ev1 - 1e-6)))
                psrc = recs[cand_idx[0]]['pc_source'] if cand_idx else (un['pc_source'] if un else 'cddata/trm/%s.dat' % name)
                rec = dict(image=(im['id'] if im else None), pc_source=psrc, pc_index=tx, plane=0, x=X, y=Y, w=nx * tw, h=ny * th, tile_w=tw, tile_h=th, nx=float(nx), ny=float(ny),
                           scale=sc, gutter=1, flip_v=False, match_rms=None, alpha_rms=None, status='uvfit', src_rect=[0, 0, nx * tw, ny * th])
                blk = C.CarBlock(rec, pw, ph)
                good = [po for po in plst if poly_consistent(po, blk)]
                if not good:
                    continue
                nfit += len(good)
                new_recs.append((tx, rec, len(good)))
            rep['polygons fitted to a new record (%s tile)' % src] += nfit
            rep['polygons not explained'] += len(resid) - nfit
        tx_blocks[tx] = used
    # assemble: new records first
    first = [r for _, r, _ in new_recs]
    pl['textures'] = first + recs
    shift = len(first)
    tb = {}
    for tx, used in tx_blocks.items():
        lst = [shift + i for i in used]
        for k, (t2, rec, n) in enumerate(new_recs):
            if t2 == tx:
                lst.append(k)
        if lst:
            tb[str(tx)] = lst
    pl['tx_blocks'] = tb
    pl['tx_flags'] = tx_flags
    # parts whose polygons of a texture all sit on the block origin in the ARM (a per-part authoring fact; see the note)
    pc = {}
    for (slot, part, tx), c in sorted(part_const.items()):
        if c['const'] * 2 > c['all'] and c['const'] >= 4:
            pc.setdefault('%d:%d' % (slot, part), []).append(tx)
    pl['part_const'] = pc
    pl['fit_report'] = dict(rep)
    return pl, rep


def night_texture_map(pc_root, name):
    """{day texture index: night texture index} of a car: the day (`trm`) and night (`trm2`) packs have the same geometry (92 of 93 archives), and
    the same polygons bind the day texture d and the night texture n; the two directories can be ordered differently (Chu09_1: day 6 / 7 / 8 =
    night 5 / 6 / 7)"""
    day = C.load_car_pack(pc_root, name)
    night = C.load_car_pack(pc_root, name, night=True)
    votes = defaultdict(Counter)
    for sd, sn in zip(day, night):
        for rd, rn in zip(sd, sn):
            pd, pn = P.decode_record(rd), P.decode_record(rn)
            for ps_d, ps_n in zip(pd.passes, pn.passes):
                if len(ps_d.packets) != len(ps_n.packets):
                    continue
                for kd, kn in zip(ps_d.packets, ps_n.packets):
                    bd, bn = G.packet_binding(kd), G.packet_binding(kn)
                    if bd < len(ps_d.bindings) and bn < len(ps_n.bindings):
                        votes[ps_d.bindings[bd][0]][ps_n.bindings[bn][0]] += 1
    return dict((d, c.most_common(1)[0][0]) for d, c in votes.items())


def night_overlay(pc_root, name, day_completed, night_placement):
    """the night placement map completed with the day map's new records (`uvfit`): same block, the night texture index / image of the same
    polygons.  Returns (placement dict, number of records added)"""
    nm = night_texture_map(pc_root, name)
    pl = copy.deepcopy(night_placement)
    ref2img = {}
    for im in pl['images']:
        for ref in im['refs']:
            ref2img[int(ref.rsplit('#', 1)[1])] = im
    have = set((r['x'], r['y'], r['w'], r['h']) for r in pl['textures'])
    add = []
    for r in day_completed['textures']:
        if r.get('status') != 'uvfit':
            continue
        ntx = nm.get(r['pc_index'])
        im = ref2img.get(ntx)
        if ntx is None or im is None:
            continue
        nr = dict(r)
        nr.update(image=im['id'], pc_source='cddata/trm2/%s.dat' % name, pc_index=ntx)
        add.append(nr)
    done = set(r['pc_index'] for r in add)
    pl['textures'] = add + pl['textures']
    pl['unplaced'] = [u for u in pl.get('unplaced', ()) if u['pc_index'] not in done]
    return pl, len(add)


def pixel_check(pc_root, arm_data, name, placement, night, max_rms=60.0):
    """dev time (numpy): the new `uvfit` records of a placement map are annotated with their rms against the ARM atlas (first tile, opaque texels);
    a record is dropped when that rms is above max_rms AND the ARM atlas is almost black there while the image is bright (Tok19_3N: three records
    at rms 115 - 172 where the ARM night atlas is empty).  Returns (placement, [(pc_index, rms)] dropped)."""
    import numpy as np
    try:
        from . import textures as T
        from . import textures_oracle as O
        from . import textures_place as TP
    except ImportError:         # run as a plain script: the package `aar` must be importable (tools/pc_assets on sys.path)
        from aar import textures as T
        from aar import textures_oracle as O
        from aar import textures_place as TP
    ims = O.read_arm_textures(os.path.join(arm_data, '%sTex%s.aar' % (name, 'N' if night else 'D')))
    rgb = ims[0]['rgb']
    pcs = {}
    for _, lst in TP.car_sources(pc_root, name, night):
        for i, rgba in lst:
            pcs[i] = T.to_rgba8(rgba)
    keep, dropped = [], []
    for r in placement['textures']:
        if r.get('status') == 'uvfit':
            t = pcs.get(r['pc_index'])
            if t is not None:
                sx, sy = r['scale']
                if (sx, sy) != (1, 1):
                    t = O.resize_bilinear(t, t.shape[1] * sx, t.shape[0] * sy)
                h, w = t.shape[:2]
                x0, y0 = r['x'], r['y']
                m = t[:, :, 3] > 200
                if m.any() and y0 + h <= rgb.shape[0] and x0 + w <= rgb.shape[1]:
                    reg = rgb[y0:y0 + h, x0:x0 + w].astype(np.float32)
                    rms = float(np.sqrt(((reg - t[:, :, :3].astype(np.float32))[m] ** 2).mean()))
                    r['match_rms'] = round(rms, 2)
                    # dropped: the ARM atlas holds (almost) nothing there while the image is bright (a night layout that differs from the day one);
                    # a different livery / darker night art (rms up to ~70 on the baked sides) is kept: the car side must not be black
                    if rms > max_rms and float(reg[m].mean()) < 10.0 and float(t[:, :, :3][m].astype(np.float32).mean()) > 30.0:
                        dropped.append((r['pc_index'], rms))
                        continue
        keep.append(r)
    placement['textures'] = keep
    return placement, dropped


def arm_alms(arm_data, name):
    try:
        from . import libaar
    except ImportError:
        import libaar
    with open(os.path.join(arm_data, name + '.aar'), 'rb') as f:
        a = libaar.parse_aar(f.read())
    return dict((e.id & 0xffffff, MA.parse_alms(e.data)) for e in a.entries if (e.id >> 24) == 0x44)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--pc-root', required=True)
    ap.add_argument('--arm-data', required=True)
    ap.add_argument('--placement-in', required=True)
    ap.add_argument('--placement-out', required=True)
    ap.add_argument('--only', nargs='*')
    ap.add_argument('--pixel-check', action='store_true', help='numpy: annotate the new records with their rms against the ARM atlas and drop the night records that do not look like the ARM night atlas')
    a = ap.parse_args(argv)
    names = sorted(f[:-4] for f in os.listdir(os.path.join(a.pc_root, 'cddata', 'trm')) if f.endswith('.dat'))
    os.makedirs(a.placement_out, exist_ok=True)
    tot = Counter()
    for name in names:
        if a.only and name not in a.only:
            continue
        with open(os.path.join(a.placement_in, name + 'TexD.json')) as f:
            placement = json.load(f)
        pl, rep = fit_archive(a.pc_root, name, arm_alms(a.arm_data, name), placement)
        if a.pixel_check:
            pl, _ = pixel_check(a.pc_root, a.arm_data, name, pl, False, max_rms=1e9)
        with open(os.path.join(a.placement_out, name + 'TexD.json'), 'w') as f:
            json.dump(pl, f)
        npath = os.path.join(a.placement_in, name + 'TexN.json')
        if os.path.exists(npath):
            with open(npath) as f:
                npl, nadd = night_overlay(a.pc_root, name, pl, json.load(f))
            if a.pixel_check:
                npl, dropped = pixel_check(a.pc_root, a.arm_data, name, npl, True)
                nadd -= len(dropped)
                rep['night records dropped by the pixel check'] = len(dropped)
            with open(os.path.join(a.placement_out, name + 'TexN.json'), 'w') as f:
                json.dump(npl, f)
            rep['night records added'] = nadd
        tot.update(rep)
        print(name, dict(rep))
    print('TOTAL', dict(tot))
    return 0


if __name__ == '__main__':
    sys.exit(main())
