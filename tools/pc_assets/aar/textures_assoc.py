"""Model-driven placement of the map atlas texels that the image search leaves unexplained (module T, development-time oracle tooling).

The ARM scenery models (`<Line>Model.aar`) and their PS2 source records (`cddata/mapdata/<line>_D/areapacNN.dat`) describe the same
polygons: matching the triangles by position says, for every PS2 texture (area, sectxm index) that a model draws, which texels of
which atlas plane the ARM model samples for the same surface points.  Comparing the PS2 texture (the day image, or the night image of
the same sectxm entry) with the plane texels at those points answers what the unexplained texels are WITHOUT searching for the
image, and gives the tile phase of the block directly.

`Assoc`          the triangle association of one line variant (the ARM archive is the oracle, the PC records the source)
`seed_records`   for every (area, texture, plane) whose samples on still unexplained texels agree with the day / night image
                 (rms < `thr` at the matched points) grow a block around seed windows that follow the periodic image with the
                 measured phase (`textures_place._grow_block`): new 'crop' records, `pixels_image` set when the night image fits
`python3 textures_assoc.py records ...` writes `assoc_<Line><V>.json` (records with the line plane numbers) into the extras directory.

Statistics measured with it on Tokaido D (see the note): `python3 textures_assoc.py stats`.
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

from aar import libaar, libalms  # noqa: E402
from aar import models_areas as AR  # noqa: E402
from aar import models_geom as G  # noqa: E402
from aar import models_lines as L  # noqa: E402
from aar import models_ps2 as P  # noqa: E402
from aar import models_verify as V  # noqa: E402
from aar import textures as tx  # noqa: E402
from aar import textures_build as bd  # noqa: E402
from aar import textures_oracle as orc  # noqa: E402
from aar import textures_place as pl  # noqa: E402

LINE_ARCH = {'Tokaido': 'TokaidoModel', 'Chuo': 'ChuoModel', 'YamanoteA': 'YamanoteAModel', 'YamanoteB': 'YamanoteBModel', 'Osaka': 'OsakaModel'}
# barycentric sample points of a triangle
WS = np.array([[1 / 3, 1 / 3, 1 / 3], [.6, .2, .2], [.2, .6, .2], [.2, .2, .6], [.45, .45, .1], [.1, .45, .45], [.45, .1, .45],
               [.8, .1, .1], [.1, .8, .1], [.1, .1, .8]])


def bilin_wrap(img, t, s):
    """bilinear sample of the periodic image at continuous texel coordinates (texel centres at +0.5)"""
    h, w = img.shape[:2]
    x, y = t - 0.5, s - 0.5
    x0, y0 = np.floor(x).astype(np.int64), np.floor(y).astype(np.int64)
    fx, fy = (x - x0)[:, None], (y - y0)[:, None]
    x0 %= w
    y0 %= h
    x1, y1 = (x0 + 1) % w, (y0 + 1) % h
    return img[y0, x0] * (1 - fx) * (1 - fy) + img[y0, x1] * fx * (1 - fy) + img[y1, x0] * (1 - fx) * fy + img[y1, x1] * fx * fy


def bilin_clamp(img, t, s):
    h, w = img.shape[:2]
    x, y = np.clip(t - 0.5, 0, w - 1.0001), np.clip(s - 0.5, 0, h - 1.0001)
    x0, y0 = np.floor(x).astype(np.int64), np.floor(y).astype(np.int64)
    fx, fy = (x - x0)[:, None], (y - y0)[:, None]
    return img[y0, x0] * (1 - fx) * (1 - fy) + img[y0, x0 + 1] * fx * (1 - fy) + img[y0 + 1, x0] * (1 - fx) * fy + img[y0 + 1, x0 + 1] * fx * fy


class Assoc(object):
    """triangle association of one line variant: planes, existing cells, the unexplained mask"""

    def __init__(self, pc_root, arm_data, placement_dir, line, variant, extra=()):
        self.pc_root, self.line, self.variant = pc_root, line, variant
        self.arch = LINE_ARCH[line]
        with open(os.path.join(arm_data, self.arch + '.aar'), 'rb') as f:
            self.arm = libaar.parse_aar(f.read())
        with open(os.path.join(placement_dir, '%sTexture%s.index.json' % (line, variant))) as f:
            self.idx = json.load(f)
        self.planes, self.plane_by_id, self.recs = [], {}, []
        for pi, a in enumerate(self.idx['archives']):
            p = orc.read_arm_textures(os.path.join(arm_data, a))[0]
            self.planes.append(p)
            self.plane_by_id[p['id'] & 0xffffff] = pi
            with open(os.path.join(placement_dir, a[:-4] + '.json')) as f:
                for r in json.load(f)['textures']:
                    self.recs.append(dict(r, plane=pi))
        self.recs += [dict(r) for r in extra]
        self.cov, self.unc = [], []
        for pi, p in enumerate(self.planes):
            m = bd.cell_mask(p['w'], p['h'], [r for r in self.recs if r['plane'] == pi])
            nb = p['rgb'].max(axis=2) > 8
            if p.get('alpha') is not None:
                nb |= p['alpha'] > 8
            self.cov.append(m)
            self.unc.append(nb & ~m)
        self._area, self._dat = {}, {}

    def area_records(self, packdir, area):
        k = (packdir, area)
        if k not in self._area:
            self._area[k] = AR.area_records(self.pc_root, packdir, area)
        return self._area[k]

    def pc_image(self, packdir, area, tx_, variant):
        """decoded RGBA (alpha 0..255) of the sectxm entry of the `variant` pack"""
        pd = packdir[:-2] + '_' + variant if packdir.endswith(('_D', '_N')) else packdir
        k = (pd, area)
        if k not in self._dat:
            path = os.path.join(self.pc_root, 'cddata', 'mapdata', pd, 'sectxm%02d.dat' % area)
            self._dat[k] = open(path, 'rb').read() if os.path.exists(path) else None
            if len(self._dat) > 6:
                self._dat.pop(next(iter(self._dat)))
        b = self._dat[k]
        if b is None:
            return None, None
        ents = tx.dat_entries(b)
        if tx_ >= len(ents):
            return None, None
        rgba_gs = tx.decode_txm(b, ents[tx_][0])[1]
        return tx.to_rgba8(rgba_gs), rgba_gs

    def model_tris(self, key):
        e = self.arm.by_id(0x44000000 | key)
        if e is None:
            return None
        am = libalms.parse_alms(e.data)
        verts = V.model_vertices(am)
        tris = np.array(V.model_triangles(am), dtype=np.int64)
        if len(tris) == 0:
            return None
        return (np.array([v[2] for v in verts], np.float64), np.array([v[1] for v in verts], np.int64),
                np.array([v[4] for v in verts], np.float64), tris)

    def associate(self, packdir, area, slot, key):
        """{(tx, plane id): (pc_uv [n, 2] in tile units, ar_uv [n, 2] fraction of the plane, tri_lo [m, 2], tri_hi [m, 2], tri_uv [m, 3, 2])} of one model
        (`tri_uv` = the matched ARM triangles' atlas uv, fraction of the plane)"""
        from scipy.spatial import cKDTree
        recs = self.area_records(packdir, area)
        if slot >= len(recs):
            return None
        pr = P.decode_record(recs[slot])
        raw_verts, polys, _texorder, _used = L._gather(pr)
        mt = self.model_tris(key)
        if mt is None or not polys:
            return None
        apos, aplane, auv, tris = mt
        tree = cKDTree(apos[tris].mean(axis=1))
        tx_l, tri_l = [], []
        for t_, _pa, poly, _pi in polys:
            for t in poly:
                tx_l.append(t_)
                tri_l.append(t)
        txa = np.array(tx_l, np.int64)
        P3 = np.array([[raw_verts[v][0] for v in t] for t in tri_l], np.float64)
        UV = np.array([[raw_verts[v][2] for v in t] for t in tri_l], np.float64)
        for i in range(len(UV)):                                           # the s16 overflow of +8.0 tiles
            for ax in range(2):
                vals = [int(x) for x in UV[i, :, ax]]
                if -32768 in vals and any(x >= 0 for x in vals):
                    UV[i, :, ax] = [x + 65536 if x == -32768 else x for x in vals]
        d, j = tree.query(P3.mean(axis=1), distance_upper_bound=0.02)
        idx2 = np.nonzero(np.isfinite(d))[0]
        if len(idx2) == 0:
            return None
        at = tris[j[idx2]]
        ap = apos[at]
        dm = np.linalg.norm(P3[idx2][:, :, None, :] - ap[:, None, :, :], axis=3)
        perm = dm.argmin(axis=2)
        ok = (np.sort(perm, axis=1) == np.arange(3)).all(axis=1) & (dm.min(axis=2).max(axis=1) < 0.02)
        pl3 = aplane[at]
        ok &= (pl3 == pl3[:, :1]).all(axis=1)
        idx2, at, perm, pl3 = idx2[ok], at[ok], perm[ok], pl3[ok]
        if len(idx2) == 0:
            return None
        AUV = auv[np.take_along_axis(at, perm, axis=1)] / 4096.0
        PUV = UV[idx2] / 4096.0
        txs = txa[idx2]
        out = {}
        for (t_, pid) in set(zip(txs.tolist(), pl3[:, 0].tolist())):
            sel = (txs == t_) & (pl3[:, 0] == pid)
            a_, p_ = AUV[sel], PUV[sel]
            out[(t_, pid)] = (np.einsum('sk,mkc->msc', WS, p_).reshape(-1, 2), np.einsum('sk,mkc->msc', WS, a_).reshape(-1, 2),
                              a_.min(axis=1), a_.max(axis=1), a_)
        return out

    def collect(self, log=None, max_samples=800, all_samples=False, only_images=None, keep_tris=False, extra_items=()):
        """associate every model of the line; -> (regions {(pack, area, tx, plane): dict(pc, ar, nunc, nsamp, models)}, used [bool mask per plane])"""
        plan = L.plan_models(self.arch)
        items = [(pk, ar, sl, key) for pk, ar, its in plan for sl, key in its] + list(extra_items)     # extra_items: ARM-only entries with a found PC source
        ref_id = {}
        if only_images is not None:
            for im in self.idx['images']:
                for ref in im['refs']:
                    ref_id[ref] = im['id']
        regions = {}
        used = [np.zeros(p['rgb'].shape[:2], bool) for p in self.planes]
        t0 = time.time()
        for n, (pk, ar, sl, key) in enumerate(items):
            try:
                r = self.associate(pk, ar, sl, key)
            except Exception:                                              # an undecodable record: nothing to learn from it
                continue
            if not r:
                continue
            for (t_, pid), (pcuv, aruv, tlo, thi, tuv) in r.items():
                pi = self.plane_by_id.get(pid)
                if pi is None:
                    continue
                if only_images is not None and ref_id.get('cddata/mapdata/%s/sectxm%02d.dat#%d' % (pk[:-2] + '_' + self.variant if pk.endswith(('_D', '_N')) else pk, ar, t_)) not in only_images:
                    continue
                H, W = used[pi].shape
                x0 = np.clip(np.floor(tlo[:, 0] * W).astype(int), 0, W - 1)
                x1 = np.clip(np.ceil(thi[:, 0] * W).astype(int), 1, W)
                y0 = np.clip(np.floor(tlo[:, 1] * H).astype(int), 0, H - 1)
                y1 = np.clip(np.ceil(thi[:, 1] * H).astype(int), 1, H)
                for a_, b_, c_, d_ in zip(x0, x1, y0, y1):
                    if (b_ - a_) * (d_ - c_) < 4000000:
                        used[pi][c_:d_, a_:b_] = True
                ix = np.clip((aruv[:, 0] * W).astype(int), 0, W - 1)
                iy = np.clip((aruv[:, 1] * H).astype(int), 0, H - 1)
                u = self.unc[pi][iy, ix]
                if all_samples:
                    u = np.ones_like(u)               # every matched point, covered or not (alias search)
                e = regions.setdefault((pk, ar, t_, pi), dict(pc=[], ar=[], models=0, nsamp=0, nunc=0))
                if keep_tris:
                    e.setdefault('tris', []).append(tuv.astype(np.float32))
                e['models'] += 1
                e['nsamp'] += len(u)
                e['nunc'] += int(u.sum())
                if u.any() and sum(len(x) for x in e['pc']) < max_samples:
                    e['pc'].append(pcuv[u])
                    e['ar'].append(aruv[u])
            if log and n % 2000 == 0:
                log('%d / %d models, %d regions (%.0fs)' % (n, len(items), len(regions), time.time() - t0))
        return regions, used

    def analyse(self, pk, ar, t_, pi, pc_uv, ar_uv):
        """per source variant: rms / ncc / gain of the periodic PC image against the plane at the matched points, the tile scale that
        fits best and the tile origin (ox, oy) of the plane (plane texel x shows image texel (x - ox) mod tile)"""
        plane = self.planes[pi]['rgb'].astype(np.float32)
        H, W = plane.shape[:2]
        U, Vv = ar_uv[:, 0] * W, ar_uv[:, 1] * H
        arc = bilin_clamp(plane, U, Vv)
        res = {}
        for var in 'DN':
            im, _gs = self.pc_image(pk, ar, t_, var)
            if im is None:
                continue
            h, w = im.shape[:2]
            best = None
            for sx, sy in ((1, 1), (2, 1), (1, 2), (2, 2)):
                tw_, th_ = w * sx, h * sy
                zx = np.exp(2j * np.pi * (U - pc_uv[:, 0] * tw_) / tw_).mean()
                zy = np.exp(2j * np.pi * (Vv - pc_uv[:, 1] * th_) / th_).mean()
                conc = (abs(zx) + abs(zy)) / 2
                if best is None or conc > best[0]:
                    best = (conc, sx, sy, (np.angle(zx) / (2 * np.pi) * tw_) % tw_, (np.angle(zy) / (2 * np.pi) * th_) % th_)
            conc, sx, sy, ox, oy = best
            img_s = orc.resize_bilinear(im[:, :, :3], w * sx, h * sy).astype(np.float32) if (sx, sy) != (1, 1) else im[:, :, :3].astype(np.float32)
            # the ARM blocks sit on whole plane texels, the measured phase carries the quantisation of the ARM uv (H / 4096 texels per step: 0.2 texel
            # on a 896 high plane): sampling the PS2 image at the raw uv x tile size is off by that fraction, which is a clear mismatch for fine
            # patterns (a fence mesh: rms 17 instead of 3).  The picture the ARM fetches at (U, V) is the image at (U - ox, V - oy) with whole
            # texel phases: take the best of the rounded / floor / ceil phases.
            best_r = None
            for fx in {int(np.floor(ox)), int(np.ceil(ox)), int(round(ox))}:
                for fy in {int(np.floor(oy)), int(np.ceil(oy)), int(round(oy))}:
                    pc2 = bilin_wrap(img_s, U - fx, Vv - fy)
                    r2 = float(np.sqrt(((pc2 - arc) ** 2).mean()))
                    if best_r is None or r2 < best_r[0]:
                        best_r = (r2, pc2, fx, fy)
            pcc = best_r[1]
            g1, g2 = pcc.mean(axis=1), arc.mean(axis=1)
            ncc = gain = float('nan')
            if g1.std() > 1e-3 and g2.std() > 1e-3:
                ncc = float(np.corrcoef(g1, g2)[0, 1])
                gain = float(np.polyfit(g1, g2, 1)[0])
            res[var] = dict(rms=float(np.sqrt(((pcc - arc) ** 2).mean())), ncc=ncc, gain=gain, conc=float(conc), sx=sx, sy=sy,
                            ox=float(best_r[2]), oy=float(best_r[3]), w=w, h=h)
        return res


def seed_records(A, regions, thr=10.0, grow_thr=12.0, ps=8, max_per_key=40, log=None):
    """grow blocks around the matched sample points of the regions whose day / night image explains them.  -> records (line plane numbers)"""
    out = []
    Hs = {pi: (p['rgb'].astype(np.float32), p['rgb'].max(axis=2) > 8) for pi, p in enumerate(A.planes)}
    for pi, p in enumerate(A.planes):
        if p.get('alpha') is not None:
            Hs[pi] = (Hs[pi][0], Hs[pi][1] | (p['alpha'] > 8))
    taken = [m.copy() for m in A.cov]
    keys = sorted(regions, key=lambda k: -regions[k]['nunc'])
    for n, k in enumerate(keys):
        e = regions[k]
        if not e['pc']:
            continue
        pk, ar, t_, pi = k
        pcuv, aruv = np.concatenate(e['pc']), np.concatenate(e['ar'])
        st = A.analyse(pk, ar, t_, pi, pcuv, aruv)
        if not st:
            continue
        var = min(st, key=lambda v: st[v]['rms'])
        s = st[var]
        if s['rms'] >= thr:
            continue
        im, gs = A.pc_image(pk, ar, t_, var)
        home, hgs = A.pc_image(pk, ar, t_, A.variant)                     # the image the models of this variant name
        w, h = s['w'], s['h']
        sx, sy = s['sx'], s['sy']
        T = orc.resize_bilinear(im[:, :, :3], w * sx, h * sy).astype(np.float32) if (sx, sy) != (1, 1) else im[:, :, :3].astype(np.float32)
        tw, th = T.shape[1], T.shape[0]
        P_, nb = Hs[pi]
        H, W = nb.shape
        U, Vv = aruv[:, 0] * W, aruv[:, 1] * H
        order = np.argsort(U // 16 * 100000 + Vv // 16)
        done = 0
        for j in order:
            if done >= max_per_key:
                break
            px, py = int(U[j]) - ps // 2, int(Vv[j]) - ps // 2
            if px < 0 or py < 0 or px + ps > W or py + ps > H or taken[pi][py:py + ps, px:px + ps].any():
                continue
            u0 = int(round(px - s['ox'])) % tw
            v0 = int(round(py - s['oy'])) % th
            seed = P_[py:py + ps, px:px + ps]
            ref = _block(T, px, py, px + ps, py + ps, px, py, u0, v0)
            if orc.rms(seed, ref) > grow_thr:
                continue
            blk = pl._grow_block(P_, nb, taken[pi], T, px, py, ps, u0, v0, grow_thr)
            if blk is None:
                continue
            x0, y0, x1, y1, rr = blk
            u_start, v_start = (x0 - px + u0) % tw, (y0 - py + v0) % th
            own_gs = hgs if hgs is not None else gs
            rec = dict(image=pl.image_id(own_gs), pc_source=None, pc_index=t_, plane=pi, x=int(x0), y=int(y0), w=int(x1 - x0), h=int(y1 - y0), tile_w=int(tw), tile_h=int(th),
                       nx=round((x1 - x0) / tw, 3), ny=round((y1 - y0) / th, 3), scale=[sx, sy], gutter=1, flip_v=False,
                       match_rms=round(float(rr), 2), alpha_rms=None, status='crop',
                       src_rect=[int(u_start), int(v_start), int(u_start + x1 - x0), int(v_start + y1 - y0)])
            rec['pc_source'] = 'cddata/mapdata/%s/sectxm%02d.dat' % (pk[:-2] + '_' + A.variant if pk.endswith(('_D', '_N')) else pk, ar)
            if var != A.variant:
                rec['pixels_image'] = pl.image_id(gs)
                rec['pixels_source'] = 'cddata/mapdata/%s/sectxm%02d.dat#%d' % (pk[:-2] + '_' + var if pk.endswith(('_D', '_N')) else pk, ar, t_)
            if pl.image_id(gs) == pl.image_id(own_gs):
                rec.pop('pixels_image', None)
                rec.pop('pixels_source', None)
            out.append(rec)
            taken[pi][max(0, y0 - 1):y1 + 1, max(0, x0 - 1):x1 + 1] = True
            done += 1
        if log and n % 200 == 0:
            log('%d / %d regions, %d records' % (n, len(keys), len(out)))
    return out


def _block(T, xa, ya, xb, yb, px, py, u0, v0):
    th, tw = T.shape[:2]
    ys = np.arange(ya, yb)
    xs = np.arange(xa, xb)
    return T[(ys[:, None] - py + v0) % th, (xs[None, :] - px + u0) % tw]


def _alpha_prefers_alias(A, pi, cover, images, rec, home_rgba, s, aruv, pcuv):
    """True when the ARM alpha plane at the matched points follows the alias image's alpha clearly better than the cover's painting
    (rms > 40 for the cover, < 0.6 x that for the alias): a shadow decal whose cell module B filled with an opaque flat image."""
    plane_a = A.planes[pi]['alpha'].astype(np.float32)[:, :, None]
    H, W = plane_a.shape[:2]
    arm_a = bilin_clamp(plane_a, aruv[:, 0] * W, aruv[:, 1] * H)[:, 0]
    # alias image alpha, periodic at the PS2 tile (stretched like the colour)
    al = home_rgba[:, :, 3:4].astype(np.float32)
    if (s['sx'], s['sy']) != (1, 1):
        al = orc.resize_bilinear(np.repeat(home_rgba[:, :, 3:4], 3, axis=2), home_rgba.shape[1] * s['sx'], home_rgba.shape[0] * s['sy'])[:, :, :1].astype(np.float32)
    al_s = bilin_wrap(al, pcuv[:, 0] * al.shape[1], pcuv[:, 1] * al.shape[0])[:, 0]
    # cover painting alpha at the same ARM texels
    cimg = images.get(cover.get('pixels_image') or cover['image'])
    if cimg is None:
        return False
    cb = bd.block_pixels(cimg, cover)[:, :, 3].astype(np.float32)
    cx = np.clip((aruv[:, 0] * W - cover['x']).astype(int), 0, cb.shape[1] - 1)
    cy = np.clip((aruv[:, 1] * H - cover['y']).astype(int), 0, cb.shape[0] - 1)
    cov_a = cb[cy, cx]
    e_cov = float(np.sqrt(((cov_a - arm_a) ** 2).mean()))
    e_al = float(np.sqrt(((al_s - arm_a) ** 2).mean()))
    return e_cov > 40.0 and e_al < 0.6 * e_cov


def alias_records(A, regions, thr=12.0, log=None, images=None):
    """The ARM tool merges near-identical PS2 images into ONE atlas image: a PS2 texture that nothing found in the atlas (module B's
    exact-image search, the seeded growth above) is sampled by its models inside the cell of ANOTHER image.  For every region
    (area, texture, plane) whose matched points (covered or not) fall >= 90 % into one placed cell of a different image, and whose
    day / night image fits the plane at those points (rms < `thr`; measured 2.4 .. 2.9 for the heaviest case, a 64 x 64 dark-grey
    texture next to its sibling), emit an `alias` record: the cover's geometry with the texture's own image id and reference
    (`alias_of` = the cover's image).  `compose_plane` skips aliases (the cover paints the cell); the placement indices of the
    scenery models resolve the texture to the cover's block.  -> (records, counters)"""
    import collections
    idmaps = []
    for pi, p in enumerate(A.planes):
        m = np.full((p['h'], p['w']), -1, np.int32)
        for j, r in enumerate(A.recs):
            if r['plane'] == pi and r.get('status') != 'alias':
                g = r.get('gutter', 1)
                m[max(0, r['y'] - g):r['y'] + r['h'] + g, max(0, r['x'] - g):r['x'] + r['w'] + g] = j
        idmaps.append(m)
    out, cnt, seen = [], collections.Counter(), set()
    for n, (k, e) in enumerate(regions.items()):
        if not e['pc']:
            continue
        pk, ar, t_, pi = k
        pcuv, aruv = np.concatenate(e['pc']), np.concatenate(e['ar'])
        st = A.analyse(pk, ar, t_, pi, pcuv, aruv)
        if not st:
            cnt['no image'] += 1
            continue
        var = min(st, key=lambda v: st[v]['rms'])
        if st[var]['rms'] >= thr:
            cnt['rms >= thr'] += 1
            continue
        H, W = idmaps[pi].shape
        ix = np.clip((aruv[:, 0] * W).astype(int), 0, W - 1)
        iy = np.clip((aruv[:, 1] * H).astype(int), 0, H - 1)
        ids = idmaps[pi][iy, ix]
        vals, counts = np.unique(ids, return_counts=True)
        j = int(vals[counts.argmax()])
        if j < 0 or counts.max() < 0.9 * len(ids):
            cnt['not inside one cell'] += 1
            continue
        cover = A.recs[j]
        home, home_gs = A.pc_image(pk, ar, t_, A.variant)
        if home_gs is None:
            continue
        hid = pl.image_id(home_gs)
        if cover['image'] == hid:
            cnt['cover is the image itself'] += 1
            continue
        s = st[var]
        # the ARM maps one PS2 tile onto exactly tile-size texels of the cover cell (measured: 64.00 texels per PS2 tile for a 64 x 64
        # texture inside a lattice of a 72 x 64 sibling): the record keeps the cover's rectangle and takes the texture's own tile size and
        # the phase of the measured tile origin, so W1's uv rule (x + (u - k) * tile - u0) reproduces the ARM's uv
        tw, th = s['w'] * s['sx'], s['h'] * s['sy']
        u0 = int(round(cover['x'] - s['ox'])) % tw
        v0 = int(round(cover['y'] - s['oy'])) % th
        rec = dict(cover, image=hid, plane=pi, status='alias', alias_of=cover['image'], match_rms=round(float(s['rms']), 2),
                   tile_w=int(tw), tile_h=int(th), nx=round(cover['w'] / tw, 3), ny=round(cover['h'] / th, 3), scale=[s['sx'], s['sy']],
                   src_rect=[u0, v0, u0 + cover['w'], v0 + cover['h']],
                   pc_source='cddata/mapdata/%s/sectxm%02d.dat' % (pk[:-2] + '_' + A.variant if pk.endswith(('_D', '_N')) else pk, ar), pc_index=t_)
        rec.pop('pixels_image', None)
        rec.pop('pixels_source', None)
        if images is not None and A.planes[pi].get('alpha') is not None:
            rec['repaint'] = _alpha_prefers_alias(A, pi, cover, images, rec, home, st[var], aruv, pcuv)
            if not rec['repaint']:
                rec.pop('repaint')
        key = (rec['image'], pi, rec['x'], rec['y'], rec['w'], rec['h'], tuple(rec['src_rect']), rec['tile_w'], rec['tile_h'])
        if key in seen:
            cnt['alias (duplicate)'] += 1
            continue
        seen.add(key)
        out.append(rec)
        cnt['alias'] += 1
    return out, cnt


def classify(st, thr=10.0):
    """class of one region from its `analyse` result"""
    if not st:
        return 'no image'
    rd = st['D']['rms'] if 'D' in st else 1e9
    rn = st['N']['rms'] if 'N' in st else 1e9
    if min(rd, rn) < thr:
        return 'day image' if rd <= rn else 'night image'
    b = st['D'] if rd <= rn else st['N']
    if b['ncc'] == b['ncc'] and b['ncc'] > 0.93:
        return 'same structure, other colours / misaligned'
    return 're-textured (no PC image fits)'


def cmd_alias(a):
    A = Assoc(a.pc_tree, a.arm_data, a.placement, a.line, a.variant, [])
    un = {u['image'] for u in A.idx['unplaced'] if u['reason'] != 'flat' or True}
    t0 = time.time()
    regions, _used = A.collect(log=lambda m: print(m, flush=True), max_samples=400, all_samples=True, only_images=un)
    imgs = {im['id']: im['rgba'] for im in pl.collect_images(pl.map_sources(a.pc_tree, a.line, a.variant))}
    recs, cnt = alias_records(A, regions, a.thr, images=imgs)
    out = os.path.join(a.extras, 'alias_%s%s.json' % (a.line, a.variant))
    with open(out, 'w') as f:
        json.dump(dict(line=a.line, variant=a.variant, records=recs, counters=dict(cnt)), f)
    print('%s %s: %d unplaced images, %d regions, aliases %d (%s) (%.0fs)' % (a.line, a.variant, len(un), len(regions), len(recs), dict(cnt), time.time() - t0))


def cmd_stats(a):
    extra = []
    for f in a.also:
        extra += json.load(open(f))['records']
    A = Assoc(a.pc_tree, a.arm_data, a.placement, a.line, a.variant, extra)
    regions, used = A.collect(log=lambda m: print(m, flush=True))
    tot = sum(int(u.sum()) for u in A.unc)
    tuse = sum(int((A.unc[pi] & used[pi]).sum()) for pi in range(len(A.planes)))
    print('%s %s: %d unexplained non-black texels; %d (%.1f %%) inside the uv rectangles of some matched model triangle, %d (%.1f %%) in none'
          % (a.line, a.variant, tot, tuse, 100.0 * tuse / max(1, tot), tot - tuse, 100.0 * (tot - tuse) / max(1, tot)))
    cls = {}
    for k, e in regions.items():
        if not e['pc']:
            continue
        st = A.analyse(k[0], k[1], k[2], k[3], np.concatenate(e['pc']), np.concatenate(e['ar']))
        c = cls.setdefault(classify(st), [0, 0])
        c[0] += 1
        c[1] += e['nunc']
    allhits = sum(v[1] for v in cls.values())
    for k, (n, h) in sorted(cls.items(), key=lambda kv: -kv[1][1]):
        print('  %-45s %5d (area, texture) regions, %5.1f %% of the sample points on unexplained texels' % (k, n, 100.0 * h / max(1, allhits)))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest='cmd', required=True)
    al = sub.add_parser('alias')
    al.add_argument('--pc-tree', required=True)
    al.add_argument('--arm-data', required=True)
    al.add_argument('--placement', required=True, help='the MERGED placement dir (its index lists the images still unplaced)')
    al.add_argument('--extras', required=True)
    al.add_argument('--line', required=True)
    al.add_argument('--variant', required=True)
    al.add_argument('--thr', type=float, default=12.0)
    s = sub.add_parser('stats')
    s.add_argument('--pc-tree', required=True)
    s.add_argument('--arm-data', required=True)
    s.add_argument('--placement', required=True)
    s.add_argument('--line', required=True)
    s.add_argument('--variant', required=True)
    s.add_argument('--also', nargs='*', default=[])
    s.set_defaults(fn=cmd_stats)
    r = sub.add_parser('records')
    r.add_argument('--pc-tree', required=True)
    r.add_argument('--arm-data', required=True)
    r.add_argument('--placement', required=True)
    r.add_argument('--extras', required=True)
    r.add_argument('--line', required=True)
    r.add_argument('--variant', required=True)
    r.add_argument('--also', nargs='*', default=[], help='extra record files (line plane numbers) that already explain part of the planes')
    r.add_argument('--thr', type=float, default=10.0)
    a = ap.parse_args()
    if a.cmd == 'stats':
        return cmd_stats(a)
    if a.cmd == 'alias':
        return cmd_alias(a)
    extra = []
    for f in a.also:
        extra += json.load(open(f))['records']
    A = Assoc(a.pc_tree, a.arm_data, a.placement, a.line, a.variant, extra)
    t0 = time.time()
    regions, used = A.collect(log=lambda m: print(m, flush=True))
    acct = [dict(plane=pi, unexplained=int(A.unc[pi].sum()), used_by_models=int((A.unc[pi] & used[pi]).sum())) for pi in range(len(A.planes))]
    print('association %.0fs' % (time.time() - t0), acct, flush=True)
    recs = seed_records(A, regions, thr=a.thr, log=lambda m: print(m, flush=True))
    out = os.path.join(a.extras, 'assoc_%s%s.json' % (a.line, a.variant))
    with open(out, 'w') as f:
        json.dump(dict(line=a.line, variant=a.variant, records=recs, accounting=acct), f)
    for pi, p in enumerate(A.planes):
        m1 = bd.cell_mask(p['w'], p['h'], [r_ for r_ in recs if r_['plane'] == pi])
        nb = p['rgb'].max(axis=2) > 8
        print('plane %d: unexplained non-black %.4f -> %.4f of the plane' % (pi, A.unc[pi].mean(), (A.unc[pi] & ~m1).mean()))
    print('%s %s: %d records (%.0fs)' % (a.line, a.variant, len(recs), time.time() - t0))


if __name__ == '__main__':
    main()
