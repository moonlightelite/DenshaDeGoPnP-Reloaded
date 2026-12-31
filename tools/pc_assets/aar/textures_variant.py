"""Cross-variant pixel sources for the map atlases (module T, development-time oracle tooling).

Finding (measured, `local/research/pc_assets_aar_baked_2026-11-13.md`): some blocks of the ARM DAY map planes
hold the NIGHT picture of the PS2 texture (`sectxm<NN>.dat` entry `i` of the `_N` pack instead of the `_D`
pack) and the other way round: the day entry decodes to a picture that is up to 5x brighter (gain 0.17 .. 0.28)
and the placement finder, which only searched the planes of a variant with the images of the same variant, called
those images `no_match`.  The ARM block belongs to the model texture that names the `_D` reference (the scenery
models of day and night share their ids and uv), so a record keeps `image` = the image of the variant under
which the models see the texture and adds

    pixels_image   id of the decoded image whose texels fill the block (the other variant's twin)
    pixels_source  '<pc_source>#<index>' of that image

`textures_build.block_pixels` callers (`compose_plane`) read `rec['pixels_image']` when present.

Workflow (every command reads the ARM Data as the development-time oracle and writes extra records into --out; `merge` makes the new
placement dir; `tools/pc_assets/README.md` lists the modules):

    twin      search the unplaced images of a map line variant AND the other variant's pictures of the same sectxm entries in the planes,
              with `textures_oracle.MaskedPlaneMatcher` (the 4x4-block index holds only blocks that no placed cell covers and that are not
              near-black): `twin_<Line><V>.json`
    derive    the extra records of one variant tried on the same rectangles of the other variant's planes: `derived_<Line><V>.json`
    (textures_assoc.py records)   model-driven records: `assoc_<Line><V>.json`
    gaps-map  `textures_place.explain_gaps` on one plane (crops that fill the gaps between placed cells): `gaps_<Line><V>_<plane>.json`
    cars      the other variant's images of a car section in the unexplained part of its atlas
    gaps      `explain_gaps` on car atlases: `<Archive>.gaps.json`
    merge     placement dir + extras -> new placement dir; new records first (the car uv loaders keep the last record of an image),
              never overlapping an accepted cell, `images[]` entries added for the images the models name

"""

import argparse
import json
import os
import sys
import time

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))

from aar import textures_build as bd  # noqa: E402
from aar import textures_oracle as orc  # noqa: E402
from aar import textures_place as pl  # noqa: E402


def other_variant(v):
    return 'N' if v == 'D' else 'D'


def twin_images(pc_root, line, variant, index, images=None, other_images=None):
    """-> [dict(id, rgba, refs, own=[ids of the unplaced `variant` images that name this twin])].

    index: the line index json (`<Line>Texture<V>.index.json`).  The twin of an unplaced image is the decoded image of
    the other variant's pack at the same (area, sectxm file, entry) reference whose pixels differ."""
    other = other_variant(variant)
    own_imgs = images or pl.collect_images(pl.map_sources(pc_root, line, variant))
    oth_imgs = other_images or pl.collect_images(pl.map_sources(pc_root, line, other))
    by_key = {}
    for im in oth_imgs:
        for ref in im['refs']:
            by_key.setdefault(pl._ref_key('%s#%d' % ref), im)
    own_by_id = {im['id']: im for im in own_imgs}
    out = {}
    for u in index['unplaced']:
        if u['reason'] == 'flat':
            continue
        own = own_by_id.get(u['image'])
        if own is None:
            continue
        for ref in own['refs']:
            tw = by_key.get(pl._ref_key('%s#%d' % ref))
            if tw is not None and tw['id'] != own['id']:
                e = out.get(tw['id'])
                if e is None:
                    e = out[tw['id']] = dict(tw, own=[])
                if own['id'] not in e['own']:
                    e['own'].append(own['id'])
                break
    return list(out.values()), own_imgs, oth_imgs


def load_line(arm_data, placement_dir, index):
    """(planes [orc dict], records with the line plane number as `plane`) of one line variant."""
    planes, recs = [], []
    for pi, a in enumerate(index['archives']):
        planes += orc.read_arm_textures(os.path.join(arm_data, a))
        d = json.load(open(os.path.join(placement_dir, a[:-4] + '.json')))
        for r in d['textures']:
            recs.append(dict(r, plane=pi))
    return planes, recs


def valid_masks(planes, recs):
    """per plane: texels that are not inside a placed cell (the matcher drops the near-black blocks itself)"""
    return [~bd.cell_mask(p['w'], p['h'], [r for r in recs if r['plane'] == pi]) for pi, p in enumerate(planes)]


def candidates(pc_root, line, variant, index, with_own=True):
    """search set: the unplaced images of `variant` themselves and the other variant's twins"""
    twins, own_imgs, oth_imgs = twin_images(pc_root, line, variant, index)
    cand = list(twins)
    if with_own:
        un = {u['image'] for u in index['unplaced'] if u['reason'] != 'flat'}
        for im in own_imgs:
            if im['id'] in un:
                cand.append(dict(im, own=[im['id']], is_own=True))
    return cand, own_imgs


def cmd_twin(a):
    line, variant = a.line, a.variant
    index = json.load(open(os.path.join(a.placement, '%sTexture%s.index.json' % (line, variant))))
    planes, recs = load_line(a.arm_data, a.placement, index)
    for f in a.also or []:
        recs += json.load(open(f))['records']
    cand, own_imgs = candidates(a.pc_tree, line, variant, index, with_own=not a.twins_only)
    print('%s %s: %d unplaced, %d candidate images (%d twins)' % (line, variant, len(index['unplaced']), len(cand),
                                                               sum(1 for c in cand if not c.get('is_own'))), flush=True)
    matcher = orc.MaskedPlaneMatcher([p['rgb'] for p in planes], valid_masks(planes, recs))
    print('index blocks: %d' % len(matcher.feat), flush=True)
    os.makedirs(a.out, exist_ok=True)
    ck = os.path.join(a.out, '.twin_%s%s.json' % (line, variant))
    t0 = time.time()

    def prog(n, tot):
        if n % 50 == 0:
            print('  %d/%d (%.0fs)' % (n, tot, time.time() - t0), flush=True)
    part = tuple(int(x) for x in a.part.split('/')) if a.part else None
    res = pl.place_images(planes, cand, pl.SCALES if a.all_scales else pl.SCALES[:1], prog, crops=False, checkpoint=ck, part=part,
                          escalate='first', matcher=matcher)
    if res is None:
        print('slice %s written (%.0fs)' % (a.part, time.time() - t0))
        return
    newrecs, unplaced = res
    cand_by_id = {t['id']: t for t in cand}
    own_by_id = {im['id']: im for im in own_imgs}
    keep = []
    for r in newrecs:
        x0, y0, x1, y1 = r['x'] - 1, r['y'] - 1, r['x'] + r['w'] + 1, r['y'] + r['h'] + 1
        if any(e['plane'] == r['plane'] and x0 < e['x'] + e['w'] + 1 and e['x'] - 1 < x1 and y0 < e['y'] + e['h'] + 1 and e['y'] - 1 < y1
               for e in recs):
            continue                                              # never overlap an existing cell
        keep.append(r)
    out = []
    for r in keep:
        tw = cand_by_id[r['image']]
        for oid in tw['own']:
            ref = own_by_id[oid]['refs'][0]
            rr = dict(r, image=oid, pc_source=ref[0], pc_index=ref[1])
            if not tw.get('is_own'):
                rr.update(pixels_image=tw['id'], pixels_source='%s#%d' % tw['refs'][0])
            out.append(rr)
    json.dump(dict(line=line, variant=variant, records=out),
              open(os.path.join(a.out, 'twin_%s%s.json' % (line, variant)), 'w'))
    placed = {r['image'] for r in out}
    for pi, p in enumerate(planes):
        m0 = bd.cell_mask(p['w'], p['h'], [r for r in recs if r['plane'] == pi])
        m1 = bd.cell_mask(p['w'], p['h'], [r for r in out if r['plane'] == pi])
        nb = p['rgb'].max(axis=2) > 8
        print('plane %d: uncovered non-black %.4f -> %.4f' % (pi, (nb & ~m0).mean(), (nb & ~(m0 | m1)).mean()))
    print('%s %s: %d records for %d unplaced images, %d with the twin pixels (%.0fs)' % (
        line, variant, len(out), len(placed), sum(1 for r in out if 'pixels_image' in r), time.time() - t0))


def car_candidates(pc_root, archive, others=None, unplaced=()):
    """cars: the archive's own unplaced images (the masked index finds dark / flat ones the plain index misses), the images of
    the other variant of the same section (trm <-> trm2: a day atlas may hold the night picture of a texture), plus the images
    of `others` (every other section) that are not equal to an image of the archive"""
    sec, v = archive[:-8], archive[-5]
    own = pl.collect_images(pl.car_sources(pc_root, sec, v == 'N'))
    oth = pl.collect_images(pl.car_sources(pc_root, sec, v == 'D'))
    ids = {im['id'] for im in own}
    cand = []
    seen = set()
    for im in own:
        if im['id'] in unplaced:
            seen.add(im['id'])
            cand.append(dict(im, own=[im['id']], is_own=True))
    for im in oth + list(others or []):
        if im['id'] in ids or im['id'] in seen:
            continue
        seen.add(im['id'])
        cand.append(dict(im, own=[], is_other=True))
    return cand, own


def cmd_cars(a):
    """search the other variant's images (with --universe every car image of the tree) in the unexplained part of the car atlases"""
    import glob
    names = a.only or sorted(os.path.basename(p)[:-5] + '.aar' for p in glob.glob(os.path.join(a.placement, '*Tex[DN].json')))
    universe = []
    if a.universe:
        seen = set()
        secs = sorted(os.path.basename(p)[:-4] for p in glob.glob(os.path.join(a.pc_tree, 'cddata', 'trm', '*.dat')))
        for sec in secs:
            for night in (False, True):
                for im in pl.collect_images(pl.car_sources(a.pc_tree, sec, night)):
                    if im['id'] not in seen and pl.spatial_std(im['rgba'][:, :, :3]) >= 1.0:
                        seen.add(im['id'])
                        universe.append(im)
        print('universe: %d car images' % len(universe), flush=True)
    os.makedirs(a.out, exist_ok=True)
    for arch in names:
        d = json.load(open(os.path.join(a.placement, arch[:-4] + '.json')))
        planes = orc.read_arm_textures(os.path.join(a.arm_data, arch))
        recs = [dict(r) for r in d['textures']]
        cand, own = car_candidates(a.pc_tree, arch, universe, {u['image'] for u in d['unplaced'] if u['reason'] != 'flat'})
        un = valid_masks(planes, recs)
        frac = sum(int(m.sum()) for m in un) / float(sum(m.size for m in un))
        if frac < a.min_frac:
            continue
        matcher = orc.MaskedPlaneMatcher([p['rgb'] for p in planes], un)
        t0 = time.time()
        newrecs, _ = pl.place_images(planes, cand, pl.SCALES[:1], None, crops=False, escalate='first', matcher=matcher)
        keep = []
        for r in newrecs:
            x0, y0, x1, y1 = r['x'] - 1, r['y'] - 1, r['x'] + r['w'] + 1, r['y'] + r['h'] + 1
            if any(e['plane'] == r['plane'] and x0 < e['x'] + e['w'] + 1 and e['x'] - 1 < x1 and y0 < e['y'] + e['h'] + 1 and e['y'] - 1 < y1
                   for e in recs):
                continue
            keep.append(r)
        by_id = {c['id']: c for c in cand}
        out = [r if by_id[r['image']].get('is_own') else
               dict(r, pixels_image=r['image'], pixels_source='%s#%d' % (r['pc_source'], r['pc_index'])) for r in keep]
        p0 = planes[0]
        m1 = bd.cell_mask(p0['w'], p0['h'], keep)
        m0 = bd.cell_mask(p0['w'], p0['h'], recs)
        nb = p0['rgb'].max(axis=2) > 8
        json.dump(dict(archive=arch, records=out), open(os.path.join(a.out, arch[:-4] + '.twin.json'), 'w'))
        print('%s: unexplained %.4f -> %.4f, %d records (%d candidates, %.0fs)' % (
            arch, (nb & ~m0).mean(), (nb & ~(m0 | m1)).mean(), len(keep), len(cand), time.time() - t0), flush=True)


def cmd_gaps(a):
    """second residual pass (`textures_place.explain_gaps`) over car atlases: gaps and strips between placed cells that are crops of the
    section's own / other-variant images"""
    import glob
    names = a.only or sorted(os.path.basename(p)[:-5] + '.aar' for p in glob.glob(os.path.join(a.placement, '*Tex[DN].json')))
    os.makedirs(a.out, exist_ok=True)
    for arch in names:
        d = json.load(open(os.path.join(a.placement, arch[:-4] + '.json')))
        planes = orc.read_arm_textures(os.path.join(a.arm_data, arch))
        sec, v = arch[:-8], arch[-5]
        own = pl.collect_images(pl.car_sources(a.pc_tree, sec, v == 'N'))
        ids = {i['id'] for i in own}
        imgs = own + [i for i in pl.collect_images(pl.car_sources(a.pc_tree, sec, v == 'D')) if i['id'] not in ids]
        recs = [dict(r) for r in d['textures']]
        t0 = time.time()
        new = []
        for pi, p in enumerate(planes):
            mine = [r for r in recs if r['plane'] == pi]
            for r in pl.explain_gaps(p['rgb'], p.get('alpha'), mine, imgs, thr=a.thr, neighbours=a.neighbours):
                r['plane'] = pi
                ref = (r['pc_source'], r['pc_index'])
                if r['image'] not in ids:
                    r['pixels_image'] = r['image']
                    r['pixels_source'] = '%s#%d' % ref
                new.append(r)
        p0 = planes[0]
        m0 = bd.cell_mask(p0['w'], p0['h'], recs)
        m1 = bd.cell_mask(p0['w'], p0['h'], new)
        nb = p0['rgb'].max(axis=2) > 8
        json.dump(dict(archive=arch, records=new), open(os.path.join(a.out, arch[:-4] + '.gaps.json'), 'w'))
        print('%s: uncovered/cells %.4f -> %.4f, %d records (%.0fs)' % (
            arch, (nb & ~m0).sum() / max(1, m0.sum()), (nb & ~(m0 | m1)).sum() / max(1, (m0 | m1).sum()), len(new), time.time() - t0), flush=True)


def cmd_derive(a):
    """records of the other variant's planes derived to this variant: every extra record (twin / gaps) of `--from-variant` is tried
    on the same rectangle of the `--variant` planes with the image of the same sectxm reference (and the pixel source of the
    original record); accepted below `--tol` rms"""
    import glob
    line, variant = a.line, a.variant
    src = other_variant(variant) if not a.from_variant else a.from_variant
    sidx = json.load(open(os.path.join(a.placement, '%sTexture%s.index.json' % (line, src))))
    didx = json.load(open(os.path.join(a.placement, '%sTexture%s.index.json' % (line, variant))))
    planes = []
    for arch in didx['archives']:
        planes += orc.read_arm_textures(os.path.join(a.arm_data, arch))
    srecs = []
    for fn in ['twin_%s%s.json' % (line, src)] + sorted(os.path.basename(f) for f in glob.glob(os.path.join(a.out, 'gaps_%s%s_*.json' % (line, src)))):
        f = os.path.join(a.out, fn)
        if os.path.exists(f):
            srecs += json.load(open(f))['records']
    s_imgs = pl.collect_images(pl.map_sources(a.pc_tree, line, src))
    d_imgs = pl.collect_images(pl.map_sources(a.pc_tree, line, variant))
    s_by_id = {i['id']: i for i in s_imgs}
    d_by_key = {}
    for im in d_imgs:
        for ref in im['refs']:
            d_by_key.setdefault(pl._ref_key('%s#%d' % ref), im)
    d_by_id = {i['id']: i for i in d_imgs}
    out, tried = [], 0
    for r in srecs:
        simg = s_by_id.get(r['image'])
        if simg is None:
            continue
        own = None
        for ref in simg['refs']:
            own = d_by_key.get(pl._ref_key('%s#%d' % ref))
            if own is not None:
                break
        if own is None:
            continue
        pl_img = planes[r['plane']]['rgb']
        cands = [own]
        pid = r.get('pixels_image')
        if pid and pid in s_by_id:
            cands.append(s_by_id[pid])                    # the source variant's pixel source on the other variant's plane
        if pid and pid in d_by_id and d_by_id[pid] is not own:
            cands.append(d_by_id[pid])
        best = None
        for c in cands:
            blk = bd.block_pixels(c['rgba'], r)[:256, :256, :3]
            if r['y'] + blk.shape[0] > pl_img.shape[0] or r['x'] + blk.shape[1] > pl_img.shape[1]:
                continue
            e = orc.rms(pl_img[r['y']:r['y'] + blk.shape[0], r['x']:r['x'] + blk.shape[1]], blk)
            if best is None or e < best[0]:
                best = (e, c)
        tried += 1
        if best is not None and best[0] < a.tol:
            ref = own['refs'][0]
            rr = dict(r, image=own['id'], pc_source=ref[0], pc_index=ref[1], status='derived', match_rms=round(float(best[0]), 2))
            rr.pop('pixels_image', None)
            rr.pop('pixels_source', None)
            if best[1] is not own:
                rr['pixels_image'] = best[1]['id']
                rr['pixels_source'] = '%s#%d' % best[1]['refs'][0]
            out.append(rr)
    json.dump(dict(line=line, variant=variant, records=out), open(os.path.join(a.out, 'derived_%s%s.json' % (line, variant)), 'w'))
    print('%s %s: %d of %d records of the %s planes derived' % (line, variant, len(out), tried, src))


def cmd_gaps_map(a):
    """`explain_gaps` on one plane of a map line variant: candidates = every image of the variant plus the other variant's twins of the
    variant's unplaced images; the existing records of the plane = base placement + the twin search result"""
    line, variant, pi = a.line, a.variant, a.plane
    index = json.load(open(os.path.join(a.placement, '%sTexture%s.index.json' % (line, variant))))
    arch = index['archives'][pi]
    plane = orc.read_arm_textures(os.path.join(a.arm_data, arch))[0]
    d = json.load(open(os.path.join(a.placement, arch[:-4] + '.json')))
    recs = [dict(r, plane=0) for r in d['textures']]
    for tf in [os.path.join(a.out, 'twin_%s%s.json' % (line, variant))] + list(a.also or []):
        if os.path.exists(tf):
            recs += [dict(r, plane=0) for r in json.load(open(tf))['records'] if r['plane'] == pi]
    twins, own_imgs, oth_imgs = twin_images(a.pc_tree, line, variant, index)
    imgs = list(own_imgs) + list(twins)
    own_ids = {i['id'] for i in own_imgs}
    t0 = time.time()
    new = pl.explain_gaps(plane['rgb'], plane.get('alpha'), recs, imgs, thr=a.thr, max_blocks=a.max_blocks, neighbours=a.neighbours)
    out = []
    by_id = {t['id']: t for t in twins}
    by_ref = {}
    for im in own_imgs:
        for ref in im['refs']:
            by_ref[pl._ref_key('%s#%d' % ref)] = im['id']
    for r in new:
        r['plane'] = pi
        if r['image'] not in own_ids and r['image'] in by_id:
            tw = by_id[r['image']]
            for oid in tw['own']:
                ref = next(im for im in own_imgs if im['id'] == oid)['refs'][0]
                out.append(dict(r, image=oid, pc_source=ref[0], pc_index=ref[1], pixels_image=tw['id'], pixels_source='%s#%d' % tw['refs'][0]))
        else:
            out.append(r)
    json.dump(dict(line=line, variant=variant, plane=pi, records=out), open(os.path.join(a.out, 'gaps_%s%s_%d.json' % (line, variant, pi)), 'w'))
    nb = plane['rgb'].max(axis=2) > 8
    m0 = bd.cell_mask(plane['w'], plane['h'], recs)
    m1 = bd.cell_mask(plane['w'], plane['h'], new)
    print('%s plane %d: uncovered/cells %.4f -> %.4f, %d records (%.0fs)' % (
        arch, pi, (nb & ~m0).sum() / max(1, m0.sum()), (nb & ~(m0 | m1)).sum() / max(1, (m0 | m1).sum()), len(out), time.time() - t0))


def cmd_fill(a):
    """generated blocks for the images that no cell of the ARM atlas holds (the ARM art of their polygons has no PC source, or the
    models of the line draw them nowhere the finders could prove): the image, tiled to cover the uv extent its models use
    (`uvusage_lines`), goes into EMPTY space of a day plane (no cell, black in the ARM plane of both variants) and, at the same rectangle
    (the night models share the day uv), the night image of the same sectxm entry into the night plane.  Records: `status` 'generated',
    `generated` true: they are not ARM-measured, `bd.cell_mask` skips them (verification counts only measured cells).
    The picture is the PS2 one (the ARM shows other art there or none the matcher could pin down): a stand-in that is closer to the ARM
    atlas than black / uv (0, 0)."""
    import math
    line = a.line
    archive = {'Tokaido': 'TokaidoModel', 'Chuo': 'ChuoModel', 'YamanoteA': 'YamanoteAModel', 'YamanoteB': 'YamanoteBModel', 'Osaka': 'OsakaModel'}[line]
    usage = json.load(open(os.path.join(a.uvusage, archive + '.json')))['images']
    idx = {v: json.load(open(os.path.join(a.placement, '%sTexture%s.index.json' % (line, v)))) for v in 'DN'}
    planes = {v: [] for v in 'DN'}
    recs = {v: [] for v in 'DN'}
    for v in 'DN':
        for pi, arch in enumerate(idx[v]['archives']):
            planes[v].append(orc.read_arm_textures(os.path.join(a.arm_data, arch))[0])
            for r in json.load(open(os.path.join(a.placement, arch[:-4] + '.json')))['textures']:
                recs[v].append(dict(r, plane=pi))
    nplanes = len(planes['D'])
    blocked, integ, nonbl = [], [], []
    for pi in range(nplanes):
        b = np.zeros(planes['D'][pi]['rgb'].shape[:2], bool)
        for v in 'DN':
            p = planes[v][pi]
            b |= bd.cell_mask(p['w'], p['h'], [r for r in recs[v] if r['plane'] == pi])
            b |= p['rgb'].max(axis=2) > 8
            if p.get('alpha') is not None:
                b |= p['alpha'] > 8
        blocked.append(b)
    alpha_plane = [planes['D'][pi].get('alpha') is not None for pi in range(nplanes)]
    imgs = {v: pl.collect_images(pl.map_sources(a.pc_tree, line, v)) for v in 'DN'}
    by_id = {v: {im['id']: im for im in imgs[v]} for v in 'DN'}
    n_by_key = {}
    for im in imgs['N']:
        for ref in im['refs']:
            n_by_key.setdefault(pl._ref_key('%s#%d' % ref), im)
    todo = []
    for u in idx['D']['unplaced']:
        im = by_id['D'].get(u['image'])
        if im is None:
            continue
        ext = None
        for ref in im['refs']:
            e = usage.get('%s#%d' % ref)
            if e is not None:
                ext = e if ext is None else [min(ext[0], e[0]), min(ext[1], e[1]), max(ext[2], e[2]), max(ext[3], e[3]), ext[4] + e[4]]
        if ext is None:
            continue                                         # no model draws it: no block needed
        todo.append((im, ext, u))
    todo.sort(key=lambda t: -(t[0]['w'] * t[0]['h']))
    out = []
    skipped = 0
    for im, ext, u in todo:
        tw, th = im['w'], im['h']
        nx = max(1, min(6, int(math.ceil(ext[2] - math.floor(ext[0]) - 1e-6))))
        ny = max(1, min(6, int(math.ceil(ext[3] - math.floor(ext[1]) - 1e-6))))
        w, h = nx * tw, ny * th
        has_alpha = bool((im['rgba'][:, :, 3] < 0x80).any())
        placed = False
        order = sorted(range(nplanes), key=lambda pi: blocked[pi].mean())
        for pi in order:
            if has_alpha and not alpha_plane[pi]:
                continue
            H, W = blocked[pi].shape
            if w + 2 > W or h + 2 > H:
                continue
            I = np.pad(blocked[pi].astype(np.int32).cumsum(0).cumsum(1), ((1, 0), (1, 0)))
            h2, w2 = h + 2, w + 2
            S = I[h2:, w2:] - I[:-h2, w2:] - I[h2:, :-w2] + I[:-h2, :-w2]
            ys, xs = np.nonzero(S == 0)
            if len(ys) == 0:
                continue
            k = int(np.argmin(ys * 100000 + xs))             # first fit, row-major
            y0, x0 = int(ys[k]), int(xs[k])
            ref = im['refs'][0]
            base = dict(plane=pi, x=x0 + 1, y=y0 + 1, w=w, h=h, scale=[1, 1], gutter=1, flip_v=False, match_rms=None, alpha_rms=None,
                        status='generated', generated=True, src_rect=[0, 0, w, h])
            out.append(dict(base, image=im['id'], pc_source=ref[0], pc_index=ref[1], tile_w=tw, tile_h=th, nx=nx, ny=ny))
            nim = n_by_key.get(pl._ref_key('%s#%d' % ref))
            if nim is not None and nim['id'] != im['id']:
                # the night picture at the same rectangle: its own tile size (the night pack of an entry has the size of the day one)
                nref = nim['refs'][0]
                out.append(dict(base, image=nim['id'], pc_source=nref[0], pc_index=nref[1], tile_w=nim['w'], tile_h=nim['h'],
                                nx=round(w / float(nim['w']), 3), ny=round(h / float(nim['h']), 3), variant='N'))
            blocked[pi][y0:y0 + h2, x0:x0 + w2] = True
            placed = True
            break
        skipped += not placed
    json.dump(dict(line=line, records=out, skipped=skipped), open(os.path.join(a.out, 'fill_%s.json' % line), 'w'))
    print('%s: %d unplaced images drawn by models, %d generated blocks (%d day, %d night), %d without free space (%.0f%% of the plane texels free)' % (
        line, len(todo), len(out), sum(1 for r in out if r.get('variant') != 'N'), sum(1 for r in out if r.get('variant') == 'N'), skipped,
        100.0 * (1 - np.mean([b.mean() for b in blocked]))))


def _merge_records(base_recs, new_recs, planes_shape):
    """base + the new records that do not overlap an accepted cell (plane-local numbers in both lists); returns (kept new, dropped)"""
    masks = {}
    for r in base_recs:
        m = masks.get(r['plane'])
        if m is None:
            m = masks[r['plane']] = np.zeros(planes_shape[r['plane']], bool)
        g = r.get('gutter', 1)
        m[max(0, r['y'] - g):r['y'] + r['h'] + g, max(0, r['x'] - g):r['x'] + r['w'] + g] = True
    kept, dropped = [], 0
    for r in new_recs:
        m = masks.get(r['plane'])
        if m is None:
            m = masks[r['plane']] = np.zeros(planes_shape[r['plane']], bool)
        g = r.get('gutter', 1)
        sl = (slice(max(0, r['y'] - g), r['y'] + r['h'] + g), slice(max(0, r['x'] - g), r['x'] + r['w'] + g))
        if m[sl].any():
            dropped += 1
            continue
        m[sl] = True
        kept.append(r)
    return kept, dropped


def night_variant_records(pc_root, sec, recs, night_map, night_maps=None):
    """The day records of a car section's gap pass on the NIGHT atlas: the D and N atlases of a section have one block layout, the N cell holds
    the picture of the trm2 pack.  A record that names another section's picture (`pixels_source` in cddata/trm/) takes the same entry of the
    trm2 pack; a record of the section's own texture takes the night texture (`night_map`: {day index: night index} of
    models_carfit.night_texture_map; the two directories can be ordered differently, also in the other section a picture is taken from:
    `night_maps` = {section: map}, filled on demand).  Records without a night picture are dropped."""
    out = []
    if night_maps is None:
        night_maps = {}
    for r in recs:
        nr = dict(r)
        ps = r.get('pixels_source')
        if ps:
            path, idx = ps.rsplit('#', 1)
            if '/trm/' not in path:
                continue
            osec = os.path.basename(path)[:-4]
            if osec not in night_maps:
                from aar import models_carfit as cf
                night_maps[osec] = cf.night_texture_map(pc_root, osec)
            n = night_maps[osec].get(int(idx))
            if n is None:
                continue
            nr['pixels_source'] = '%s#%d' % (path.replace('/trm/', '/trm2/'), n)
        else:
            n = night_map.get(r['pc_index'])
            if n is None:
                continue
            nr['pc_source'] = 'cddata/trm2/%s.dat' % sec
            nr['pc_index'] = n
            nr['pixels_source'] = '%s#%d' % (nr['pc_source'], n)
        try:
            nr['pixels_image'] = pl.image_id(bd.ref_image(pc_root, nr['pixels_source']))
        except (IOError, OSError, IndexError, ValueError):
            continue
        out.append(nr)
    return out


def cmd_derive_night(a):
    """<Archive>TexD.{twin,gaps}.json of --extras -> <Archive>TexN.{twin,gaps}.nd.json (night_variant_records)"""
    import glob
    from aar import models_carfit as cf
    night_maps = {}
    for fn in sorted(glob.glob(os.path.join(a.extras, '*TexD.*.json'))):
        base = os.path.basename(fn)
        arch = base.split('TexD.')[0]
        kind = base.split('TexD.')[1]
        d = json.load(open(fn))
        recs = night_variant_records(a.pc_tree, arch, d['records'], cf.night_texture_map(a.pc_tree, arch), night_maps)
        json.dump(dict(archive=arch + 'TexN.aar', records=recs), open(os.path.join(a.extras, '%sTexN.%s' % (arch, kind.replace('.json', '.nd.json'))), 'w'))
        print('%s: %d of %d records on the night atlas' % (base, len(recs), len(d['records'])))


def remap_record_indices(d, shift):
    """The completed car maps of module C2 name records by INDEX (`tx_blocks`: {texture index: [record indices]}, the blocks the ARM's own
    models use, in usage order).  New records are inserted FIRST, so every stored index moves by `shift`; the other completion keys
    (`tx_flags`, `part_const`) are keyed by texture index and need nothing."""
    tb = d.get('tx_blocks')
    if tb and shift:
        d['tx_blocks'] = dict((k, [i + shift for i in lst]) for k, lst in tb.items())
    return d


def cmd_merge(a):
    """placement dir + the extra records of this module -> a new placement dir (the maps' `textures` gain the records, `images` the
    image entries the models need, the line index the placed / unplaced counts)"""
    import glob
    import shutil
    if os.path.abspath(a.placement) == os.path.abspath(a.out):
        raise SystemExit('--out must differ from --placement')
    shutil.copytree(a.placement, a.out, dirs_exist_ok=True)
    # maps
    for ip in sorted(glob.glob(os.path.join(a.placement, '*Texture[DN].index.json'))):
        idx = json.load(open(ip))
        line, variant = idx['line'], idx['variant']
        extra, alias = [], []
        for fn in ['twin_%s%s.json' % (line, variant), 'derived_%s%s.json' % (line, variant), 'assoc_%s%s.json' % (line, variant), 'mdb_%s%s.json' % (line, variant), 'cells_%s%s.json' % (line, variant)] + sorted(os.path.basename(f) for f in glob.glob(os.path.join(a.extras, 'gaps_%s%s_*.json' % (line, variant)))):
            f = os.path.join(a.extras, fn)
            if os.path.exists(f):
                extra += json.load(open(f))['records']
        fa = os.path.join(a.extras, 'alias_%s%s.json' % (line, variant))
        if os.path.exists(fa):
            alias = json.load(open(fa))['records']
        if not extra and not alias and not os.path.exists(os.path.join(a.extras, 'fill_%s.json' % line)):
            continue
        per = {}
        shapes = {}
        for pi, arch in enumerate(idx['archives']):
            d = json.load(open(os.path.join(a.placement, arch[:-4] + '.json')))
            per[arch] = d
            shapes[pi] = (d['planes'][0]['height'], d['planes'][0]['width'])
        base = [dict(t, plane=t['line_plane']) for d in per.values() for t in d['textures']]
        kept, dropped = _merge_records(base, extra, shapes)
        kept = kept + alias                              # aliases share the cell of their cover record on purpose
        ff = os.path.join(a.extras, 'fill_%s.json' % line)
        if os.path.exists(ff):
            gen = [dict((k_, v_) for k_, v_ in r.items() if k_ != 'variant') for r in json.load(open(ff))['records']
                   if (r.get('variant') == 'N') == (variant == 'N')]
            gk, gdrop = _merge_records(base + [r for r in kept if r.get('status') != 'alias'], gen, shapes)
            kept = kept + gk
            print('%s %s: +%d generated blocks (%d dropped as overlapping)' % (line, variant, len(gk), gdrop))
        imgs = {im['id']: im for im in idx['images']}
        for pi, arch in enumerate(idx['archives']):
            d = per[arch]
            mine = [dict(r, plane=0, line_plane=pi) for r in kept if r['plane'] == pi]
            d['textures'] = mine + d['textures']          # new records first: the car uv loaders keep the LAST record of an image (the main lattice)
            have = {im['id'] for im in d['images']}
            for r in mine:
                if r['image'] not in have and r['image'] in imgs:
                    im = imgs[r['image']]
                    d['images'].append(dict(id=im['id'], w=im['w'], h=im['h'], refs=im['refs']))
                    have.add(r['image'])
            d['extra_records'] = len(mine)
            json.dump(d, open(os.path.join(a.out, arch[:-4] + '.json'), 'w'), indent=1)
        placed = {t['image'] for d in per.values() for t in d['textures'] if t.get('status') != 'cell'}      # cells of images no model names do not place an image
        idx['unplaced'] = [u for u in idx['unplaced'] if u['image'] not in placed]
        idx['n_images_placed'] = len(placed)
        idx['n_blocks'] = sum(len(d['textures']) for d in per.values())
        idx['extra_records'] = len(kept)
        json.dump(idx, open(os.path.join(a.out, os.path.basename(ip)), 'w'))
        print('%s %s: +%d records (%d dropped as overlapping)' % (line, variant, len(kept), dropped))
    # cars (not with --maps-only: the completed car maps of module C2 are the car placement)
    for pj in ([] if a.maps_only else sorted(glob.glob(os.path.join(a.placement, '*Tex[DN].json')))):
        arch = os.path.basename(pj)[:-5] + '.aar'
        extra = []
        for suffix in ('.twin.json', '.gaps.json', '.twin.nd.json', '.gaps.nd.json'):      # searched on this atlas first, then the day records carried over (`derive-night`)
            f = os.path.join(a.extras, arch[:-4] + suffix)
            if os.path.exists(f):
                extra += json.load(open(f))['records']
        if not extra:
            continue
        d = json.load(open(pj))
        shapes = {i: (p['height'], p['width']) for i, p in enumerate(d['planes'])}
        kept, dropped = _merge_records(d['textures'], extra, shapes)
        d['textures'] = kept + d['textures']          # new records first: placement_uvmaps keeps the LAST record of an image
        remap_record_indices(d, len(kept))
        have = {im['id'] for im in d['images']}
        sec, v = arch[:-8], arch[-5]
        own = {im['id']: im for im in pl.collect_images(pl.car_sources(a.pc_tree, sec, v == 'N'))}
        for r in kept:
            if r['image'] in own and r['image'] not in have:
                im = own[r['image']]
                d['images'].append(dict(id=im['id'], w=im['w'], h=im['h'], refs=['%s#%d' % ref for ref in im['refs']]))
                have.add(r['image'])
        placed = {t['image'] for t in d['textures']}
        d['unplaced'] = [u for u in d['unplaced'] if u['image'] not in placed]
        d['extra_records'] = len(kept)
        json.dump(d, open(os.path.join(a.out, arch[:-4] + '.json'), 'w'), indent=1)
        print('%s: +%d records (%d dropped)' % (arch, len(kept), dropped))


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest='cmd', required=True)
    p = sub.add_parser('twin')
    p.add_argument('--pc-tree', required=True)
    p.add_argument('--arm-data', required=True)
    p.add_argument('--placement', required=True)
    p.add_argument('--out', required=True)
    p.add_argument('--line', required=True)
    p.add_argument('--variant', required=True)
    p.add_argument('--part')
    p.add_argument('--all-scales', action='store_true')
    p.add_argument('--twins-only', action='store_true')
    p.add_argument('--also', nargs='*', help='record files (line plane numbers) that already explain part of the planes')
    p.set_defaults(fn=cmd_twin)
    q = sub.add_parser('cars')
    q.add_argument('--pc-tree', required=True)
    q.add_argument('--arm-data', required=True)
    q.add_argument('--placement', required=True)
    q.add_argument('--out', required=True)
    q.add_argument('--only', nargs='*')
    q.add_argument('--universe', action='store_true')
    q.add_argument('--min-frac', type=float, default=0.004)
    q.set_defaults(fn=cmd_cars)
    g = sub.add_parser('gaps')
    g.add_argument('--pc-tree', required=True)
    g.add_argument('--arm-data', required=True)
    g.add_argument('--placement', required=True)
    g.add_argument('--out', required=True)
    g.add_argument('--only', nargs='*')
    g.add_argument('--thr', type=float, default=12.0)
    g.add_argument('--neighbours', type=int, default=0)
    g.set_defaults(fn=cmd_gaps)
    fl = sub.add_parser('fill')
    fl.add_argument('--pc-tree', required=True)
    fl.add_argument('--arm-data', required=True)
    fl.add_argument('--placement', required=True, help='the merged placement dir')
    fl.add_argument('--out', required=True)
    fl.add_argument('--line', required=True)
    fl.add_argument('--uvusage', required=True, help='dir of <Line>Model.json: per-image uv usage (models.py uvusage-scenery)')
    fl.set_defaults(fn=cmd_fill)
    dv = sub.add_parser('derive')
    dv.add_argument('--pc-tree', required=True)
    dv.add_argument('--arm-data', required=True)
    dv.add_argument('--placement', required=True)
    dv.add_argument('--out', required=True)
    dv.add_argument('--line', required=True)
    dv.add_argument('--variant', required=True)
    dv.add_argument('--from-variant')
    dv.add_argument('--tol', type=float, default=14.0)
    dv.set_defaults(fn=cmd_derive)
    gm = sub.add_parser('gaps-map')
    gm.add_argument('--pc-tree', required=True)
    gm.add_argument('--arm-data', required=True)
    gm.add_argument('--placement', required=True)
    gm.add_argument('--out', required=True)
    gm.add_argument('--line', required=True)
    gm.add_argument('--variant', required=True)
    gm.add_argument('--plane', type=int, required=True)
    gm.add_argument('--thr', type=float, default=12.0)
    gm.add_argument('--neighbours', type=int, default=96)
    gm.add_argument('--also', nargs='*')
    gm.add_argument('--max-blocks', type=int, default=2500)
    gm.set_defaults(fn=cmd_gaps_map)
    dn = sub.add_parser('derive-night')
    dn.add_argument('--pc-tree', required=True)
    dn.add_argument('--extras', required=True)
    dn.set_defaults(fn=cmd_derive_night)
    m = sub.add_parser('merge')
    m.add_argument('--pc-tree', required=True)
    m.add_argument('--placement', required=True)
    m.add_argument('--extras', required=True)
    m.add_argument('--out', required=True)
    m.add_argument('--maps-only', action='store_true', help='leave the car maps alone')
    m.set_defaults(fn=cmd_merge)
    a = ap.parse_args()
    a.fn(a)


if __name__ == '__main__':
    main()
