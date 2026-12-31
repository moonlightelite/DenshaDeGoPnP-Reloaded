"""Census of the map-atlas texels no placed cell explains, by REASON (module MA, development-time oracle tooling).

For a line variant (`Tokaido D`, `Chuo N`, ...) every ARM-non-black texel outside every placed cell is one of

  match-day / match-night   a triangle of an ARM scenery model that matches a PS2 triangle of its source record (by position) samples the
                            texel, and the PS2 picture of that polygon (the day / the night image of its sectxm entry) fits the plane there
                            (rms < thr at the matched surface points): a placeable block the finders missed
  match-other-colour        same structure (correlation > 0.93) but other colours / misaligned
  match-retextured          matched polygon, no PC image of the entry fits: the ARM paints another picture on it
  arm-only-reachable        sampled only by triangles of ARM models that have NO PS2 source record but that the original can reach
                            (`models_reach` keys: rails, signal head variants, oki placements without a PC record)
  arm-only-unreachable      sampled only by triangles of ARM models nothing the original does can ask for (name-list entries)
  unused                    no ARM model triangle samples it at all (dead cells of the atlas)

Each texel gets the best explanation of all the triangles that touch it (order above).  The ARM data is the oracle; nothing derived is stored in git.

CLI: `python3 textures_census.py run --pc-tree PC --arm-data ARM --placement PLC --reach DIR --line Tokaido --variant D --out JSON [--png PREFIX]`
"""

import argparse
import json
import os
import sys
import time

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))

from aar import libalms  # noqa: E402
from aar import textures_assoc as TA  # noqa: E402

CLASSES = ['match-day', 'match-night', 'match-other-colour', 'match-retextured', 'arm-only-reachable', 'arm-only-unreachable', 'unused']
CODE = {c: i + 1 for i, c in enumerate(CLASSES)}        # label raster values: lower code = better explanation


def raster_tris(shape, tris_uv, dilate=1, scale=4):
    """boolean texel footprint of atlas triangles (uv as plane fractions, [m, 3, 2]).  The triangles are filled on a grid `scale` times
    coarser than the plane (footprints are large tiled polygons: filling them texel by texel costs minutes) and the mask is expanded
    to texels, so a texel counts as sampled when its `scale` x `scale` cell touches a triangle (the bilinear sampler reads the neighbours
    anyway); `scale=1` is exact"""
    import cv2
    h, w = shape
    ch, cw = (h + scale - 1) // scale, (w + scale - 1) // scale
    layer = np.zeros((ch, cw), np.uint8)
    if len(tris_uv) == 0:
        return np.zeros(shape, bool)
    pts = np.empty((len(tris_uv), 3, 2), np.float32)
    pts[:, :, 0] = tris_uv[:, :, 0] * w
    pts[:, :, 1] = tris_uv[:, :, 1] * h
    ext = pts.max(axis=1) - pts.min(axis=1)
    # drop degenerate / wrapped matches (a footprint wider than 2048 texels is a bad association)
    ok = (np.abs(pts) < 20000).all(axis=(1, 2)) & (ext[:, 0] < 2048) & (ext[:, 1] < 2048)
    ip = np.floor(pts[ok] / scale).astype(np.int32)
    for t in ip:                                         # one convex fill per triangle (fillPoly of a batch uses the even-odd rule: overlaps would cancel)
        cv2.fillConvexPoly(layer, t, 1)
    if dilate and scale == 1:
        layer = cv2.dilate(layer, np.ones((2 * dilate + 1, 2 * dilate + 1), np.uint8))
    full = np.repeat(np.repeat(layer, scale, axis=0), scale, axis=1)[:h, :w]
    return full > 0


def arm_model_triangles(arm_aar, plane_by_id, keys=None):
    """{key: [(plane index, uv [m, 3, 2] plane fractions)]} of every ARM ams entry (all of them, or `keys`)"""
    out = {}
    for e in arm_aar.entries:
        if (e.id >> 24) != 0x44:
            continue
        key = e.id & 0xffffff
        if keys is not None and key not in keys:
            continue
        m = libalms.parse_alms(e.data)
        per = {}
        for b in m.blocks:
            if not b.uv or not b.index:
                continue
            mt = m.materials[b.material]
            slots = mt.slots
            pid = m.texture_ids[min(slots[0], len(m.texture_ids) - 1)] if (slots and m.texture_ids) else 0
            pi = plane_by_id.get(pid & 0xffffff)
            if pi is None:
                continue
            uv = np.array(b.uv, np.float64) / 4096.0
            idx = np.array(b.index, np.int64)
            idx = idx[:len(idx) // 3 * 3].reshape(-1, 3)
            per.setdefault(pi, []).append(uv[idx])
        if per:
            out[key] = [(pi, np.concatenate(v)) for pi, v in per.items()]
    return out


def reach_keys(reach_dir, arch):
    p = os.path.join(reach_dir, arch + '.reach.json')
    with open(p) as f:
        d = json.load(f)
    return {int(k, 16) for k in d['reachable']}


def extra_items(extra_dir, arch):
    """(packdir, area, slot, key) of the ARM-only entries whose PC source record was found (W1-B `extra_sources/<Archive>.json`, dev time)"""
    with open(os.path.join(extra_dir, arch + '.json')) as f:
        rows = json.load(f)['rows']
    return [(r['src'][1], int(r['src'][2]), int(r['src'][3]), int(r['key'])) for r in rows if r.get('src') and r['src'][0] == 'areapac']


def run(pc_tree, arm_data, placement, reach_dir, line, variant, thr=10.0, log=print, extra=(), cache=None, with_sources=None):
    import pickle
    A = TA.Assoc(pc_tree, arm_data, placement, line, variant, list(extra))
    reach = reach_keys(reach_dir, A.arch)
    t0 = time.time()
    if cache and os.path.exists(cache):
        with open(cache, 'rb') as f:
            regions = pickle.load(f)
    else:
        regions, used = A.collect(log=log, max_samples=800, keep_tris=True, extra_items=extra_items(with_sources, A.arch) if with_sources else ())
        if cache:
            with open(cache, 'wb') as f:
                pickle.dump(regions, f, protocol=4)
    log('association %.0fs, %d regions' % (time.time() - t0, len(regions)))
    labels = [np.zeros(p['rgb'].shape[:2], np.uint8) for p in A.planes]
    groups = {}                                           # (plane, code) -> [triangle arrays]
    rc, sts = {}, {}
    for k, e in regions.items():
        if not e['pc']:
            continue                                      # every sample point of this region is explained already: nothing to classify
        st = A.analyse(k[0], k[1], k[2], k[3], np.concatenate(e['pc']), np.concatenate(e['ar']))
        c = TA.classify(st, thr)
        cls = {'day image': 'match-day', 'night image': 'match-night', 'no image': 'match-retextured',
               're-textured (no PC image fits)': 'match-retextured'}.get(c, 'match-other-colour')
        rc[k] = cls
        sts[k] = st
        groups.setdefault((k[3], CODE[cls]), []).extend(e.get('tris', []))
    log('regions classified %.0fs' % (time.time() - t0))
    if cache:
        with open(cache + '.rc', 'wb') as f:
            pickle.dump(rc, f, protocol=4)
        with open(cache + '.st', 'wb') as f:
            pickle.dump(sts, f, protocol=4)
    arm_tris = arm_model_triangles(A.arm, A.plane_by_id)
    log('ARM triangles %.0fs, %d models' % (time.time() - t0, len(arm_tris)))
    for key, lst in arm_tris.items():
        code = CODE['arm-only-reachable'] if key in reach else CODE['arm-only-unreachable']
        for pi, tri in lst:
            groups.setdefault((pi, code), []).append(tri)
    for (pi, code), lst in sorted(groups.items(), key=lambda kv: -kv[0][1]):      # worst explanation first: better ones overwrite
        m = raster_tris(labels[pi].shape, np.concatenate(lst))
        labels[pi][m] = code
    log('rasterised %.0fs' % (time.time() - t0))
    res = dict(line=line, variant=variant, planes=[], regions=len(regions))
    tot = {c: 0 for c in CLASSES}
    cells = 0
    for pi, p in enumerate(A.planes):
        unc = A.unc[pi]
        lab = labels[pi]
        row = dict(archive=A.idx['archives'][pi], plane_texels=int(unc.size), cell_texels=int(A.cov[pi].sum()), unexplained=int(unc.sum()), by_class={})
        for c in CLASSES:
            n = int((unc & (lab == CODE[c])).sum()) if c != 'unused' else int((unc & (lab == 0)).sum())
            row['by_class'][c] = n
            tot[c] += n
        cells += row['cell_texels']
        res['planes'].append(row)
    res['total'] = tot
    res['unexplained'] = sum(r['unexplained'] for r in res['planes'])
    res['plane_texels'] = sum(r['plane_texels'] for r in res['planes'])
    res['cell_texels'] = cells
    res['regions_by_class'] = {c: sum(1 for v in rc.values() if v == c) for c in CLASSES[:4]}
    res['seconds'] = round(time.time() - t0)
    return res, A, labels, regions, rc


def unplaced_why(pc_root, archive, placement_dir, region_class, variant='D'):
    """Why does a placed scenery model stand on a texture without an atlas block?  For every unplaced (sectxm, texture index) of
    `models_reach.unplaced_use` (weighted by the placements of the models that use it) the census class of its association region
    (`region_class`: {(packdir, area, texture index): class}), 'flat' for a single-colour image, 'no matched triangle' when no ARM
    triangle of any model that uses it matched a PS2 triangle (so nothing says where the ARM keeps it).
    -> (Counter {class: weighted placements}, Counter {class: textures}, details [(src, tx, weight, class)])"""
    import collections
    import re
    from aar import models_reach as R
    from aar import textures as tx_
    use, _models, total = R.unplaced_use(pc_root, archive, placement_dir, variant)
    byw, byn, det = collections.Counter(), collections.Counter(), []
    cache = {}
    for (src, tx), w in use.most_common():
        m = re.match(r'cddata/mapdata/([^/]+)/sectxm(\d+)\.dat$', src)
        pk, ar = m.group(1), int(m.group(2))
        cls = region_class.get((pk, ar, tx))
        if cls is None:
            b = cache.get(src)
            if b is None:
                with open(os.path.join(pc_root, src), 'rb') as f:
                    b = cache[src] = f.read()
            ents = tx_.dat_entries(b)
            flat = False
            if tx < len(ents):
                g = tx_.decode_txm(b, ents[tx][0])[1]
                flat = bool((g == g[0, 0]).all())
            cls = 'flat image' if flat else 'no matched triangle'
        byw[cls] += w
        byn[cls] += 1
        det.append((src, tx, w, cls))
    return byw, byn, det, total


def txm_index_plane(buf, off):
    """(index plane uint8 [h, w], palette uint8 [n, 4]) of a T4 / T8 TXM entry, None for direct-colour formats"""
    from aar import textures as tx_
    h = tx_.txm_header(buf, off)
    fmt = h.fmt & 0x3f
    if fmt not in (tx_.PSM_T4, tx_.PSM_T8):
        return None
    w, ht = h.w, h.h
    cbytes = h.cw * h.ch * tx_._clut_bytes_per_entry(h.cfmt) if (h.cw and h.ch) else 0
    img_off = off + 16 + ((cbytes + 15) & ~15)
    pal = tx_._decode_clut(buf, off + 16, h)
    if fmt == tx_.PSM_T8:
        idx = np.frombuffer(buf, np.uint8, w * ht, img_off).reshape(ht, w)
    else:
        raw = np.frombuffer(buf, np.uint8, (w * ht + 1) // 2, img_off)
        idx = np.empty(raw.size * 2, np.uint8)
        idx[0::2] = raw & 15
        idx[1::2] = raw >> 4
        idx = idx[:w * ht].reshape(ht, w)
    return idx, pal


def clut_variants(pc_root, refs, universe_dirs):
    """Is an unplaced texture a CLUT variant of another texture (same index plane, another palette)?  `refs` = [(src, tx)];
    `universe_dirs` = pack directories (cddata/mapdata/<dir>) whose sectxm files are searched.  -> {(src, tx): [(src2, tx2, same_palette)]}"""
    import glob
    import hashlib
    from aar import textures as tx_
    index = {}
    for d in universe_dirs:
        for path in sorted(glob.glob(os.path.join(pc_root, 'cddata', 'mapdata', d, 'sectxm*.dat'))):
            src = os.path.relpath(path, pc_root).replace(os.sep, '/')
            with open(path, 'rb') as f:
                b = f.read()
            for i, (off, _sz) in enumerate(tx_.dat_entries(b)):
                try:
                    r = txm_index_plane(b, off)
                except Exception:
                    continue
                if r is None:
                    continue
                idx, pal = r
                key = (idx.shape, hashlib.sha1(idx.tobytes()).hexdigest())
                index.setdefault(key, []).append((src, i, hashlib.sha1(pal.tobytes()).hexdigest()))
    out = {}
    want = set(refs)
    for key, lst in index.items():
        hit = [x for x in lst if (x[0], x[1]) in want]
        if not hit:
            continue
        for (s1, t1, p1) in hit:
            out[(s1, t1)] = [(s2, t2, p2 == p1) for (s2, t2, p2) in lst if (s2, t2) != (s1, t1)]
    return out


def cmd_why(a):
    """model side: why do placed models stand on textures without an atlas block (needs `run --cache` for the line's D variant)"""
    import collections
    import pickle
    rc = pickle.load(open(a.cache + '.rc', 'rb'))
    best = {}
    for (pk, ar, t_, _pi), c in rc.items():
        k = (pk, ar, t_)
        if k not in best or CODE[c] < CODE[best[k]]:
            best[k] = c
    arch = TA.LINE_ARCH[a.line]
    byw, byn, det, total = unplaced_why(a.pc_tree, arch, a.placement, best)
    print('%s: placements on models with an unplaced texture, by reason of the texture (placements of all placed models %d):' % (arch, total))
    wsum = sum(byw.values())
    for c, w in byw.most_common():
        print('  %-24s %7d placements (%5.1f %%), %5d textures' % (c, w, 100.0 * w / max(1, wsum), byn[c]))
    # CLUT variants among the unplaced textures
    un = [(s_, t_) for (s_, t_, _w, _c) in det]
    dirs = sorted({s_.split('/')[2] for s_, _t in un})
    univ = sorted({d_ for d_ in dirs} | {d_[:-2] + '_N' for d_ in dirs if d_.endswith('_D')})
    var = clut_variants(a.pc_tree, un, univ)
    placed_refs = set()
    import re
    import json as _json
    import glob
    for f in glob.glob(os.path.join(a.placement, '%sTexture%s*.json' % (a.line, a.variant))):
        if f.endswith('.index.json'):
            continue
        d = _json.load(open(f))
        for im in d.get('images', []):
            for ref in im.get('refs', []):
                s_, _, i_ = ref.rpartition('#')
                placed_refs.add((s_, int(i_)))
    cnt = collections.Counter()
    for (s_, t_, w, c) in det:
        lst = var.get((s_, t_), [])
        other_pal = [x for x in lst if not x[2]]
        placed_other = [x for x in other_pal if (x[0], x[1]) in placed_refs]
        cnt['unplaced'] += w
        if other_pal:
            cnt['has an index-plane twin with another palette'] += w
        if placed_other:
            cnt['... and the twin has an atlas block'] += w
    print('  CLUT variants (same index plane, other palette, any sectxm of the pack, day or night): %s' % dict(cnt))


def cmd_whycls(a):
    cmd_why(a)


def cmd_table(a):
    """per archive / class table of census JSON files"""
    tot = {c: 0 for c in CLASSES}
    for fn in a.json:
        with open(fn) as f:
            d = json.load(f)
        print('%s %s: %d unexplained, %.2f %% of the plane texels, %.2f %% of the cell texels' % (
            d['line'], d['variant'], d['unexplained'], 100.0 * d['unexplained'] / d['plane_texels'], 100.0 * d['unexplained'] / max(1, d['cell_texels'])))
        for p in d['planes']:
            u, c = p['unexplained'], p['cell_texels']
            print('   %-26s %8d texels  %6.2f %% of cells  %s' % (p['archive'], u, 100.0 * u / max(1, c),
                  ' '.join('%s %.0f' % (k.replace('arm-only-', 'ao-').replace('match-', 'm-'), 100.0 * v / max(1, u)) for k, v in p['by_class'].items())))
        for k, v in d['total'].items():
            tot[k] += v
    u = sum(tot.values())
    print('total %d: ' % u + ', '.join('%s %.1f %%' % (k, 100.0 * v / max(1, u)) for k, v in tot.items()))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest='cmd', required=True)
    r = sub.add_parser('run')
    r.add_argument('--pc-tree', required=True)
    r.add_argument('--arm-data', required=True)
    r.add_argument('--placement', required=True)
    r.add_argument('--reach', required=True, help='directory of <Archive>.reach.json (models_reach census)')
    r.add_argument('--line', required=True)
    r.add_argument('--variant', required=True)
    r.add_argument('--out', required=True)
    r.add_argument('--with-sources', default=None, help='directory of extra_sources/<Archive>.json: also associate the ARM-only entries whose PC source record was found')
    r.add_argument('--labels', default=None, help='write the label rasters (one uint8 plane per atlas plane, codes = CLASSES index + 1) to this .npz')
    r.add_argument('--cache', default=None, help='pickle of the association (regions): written when missing, read when present (the association is the slow part)')
    t = sub.add_parser('table')
    t.add_argument('json', nargs='+')
    w = sub.add_parser('why')
    w.add_argument('--pc-tree', required=True)
    w.add_argument('--placement', required=True)
    w.add_argument('--line', required=True)
    w.add_argument('--variant', default='D')
    w.add_argument('--cache', required=True, help='the pickle written by `run --cache` (its .rc side file holds the region classes)')
    a = ap.parse_args()
    if a.cmd == 'table':
        return cmd_table(a)
    if a.cmd == 'why':
        return cmd_why(a)
    res, _A, labels, _regions, _rc = run(a.pc_tree, a.arm_data, a.placement, a.reach, a.line, a.variant, log=lambda m: print(m, flush=True), cache=a.cache, with_sources=a.with_sources)
    if a.labels:
        np.savez_compressed(a.labels, **{'p%d' % i: lb for i, lb in enumerate(labels)})
    with open(a.out, 'w') as f:
        json.dump(res, f, indent=1)
    u = res['unexplained']
    print('%s %s: %d unexplained non-black texels (%.2f %% of the plane texels, %.2f %% of the cell texels)' % (
        a.line, a.variant, u, 100.0 * u / res['plane_texels'], 100.0 * u / max(1, res['cell_texels'])))
    for c in CLASSES:
        print('  %-22s %9d  %5.1f %%' % (c, res['total'][c], 100.0 * res['total'][c] / max(1, u)))


if __name__ == '__main__':
    main()
