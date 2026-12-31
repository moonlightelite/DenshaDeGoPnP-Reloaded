"""PC-derived atlas layout (module P): the placement maps of the car atlases, generated from the PC data ALONE.

Until now every car model, car atlas, map atlas and scenery archive of the rebuild was built from a *placement map*
(`placement/<ARMArchive>.json`: where each decoded PC image sits in an ARM atlas) that was measured on the ARM atlases by
template matching.  This module produces the same JSON (schema of INTERFACES.md B.2, `status` = 'generated') from the PS2
data of the PC release and the packer rule of `aar.libpack`, so the builders (`textures_build`, `models.placement_uvmaps`,
`models_lines.PlacementIndex`) run unchanged and no ARM file is read.

Rules (all measured against the 186 ARM car atlases, see local/research/aar_independence_2026-11-13.md):

* the images of a car atlas are the textures of the car's trm directory (entry 0 of `cddata/trm/<Car>.dat`, 50 images; every texture is bound by
  the geometry); images that decode to the same pixels share ONE block (module B's `images[].refs`);
* a block is a tile lattice of the image, `nx` x `ny` tiles, wrapped in a 1 px clamp gutter (cell = block + 2);
* `nx` / `ny` = ceil of the folded uv extent of the geometry that binds the image (per polygon, s16 overflow undone, the repeat of a
  polygon is folded to start in the first tile: `models_geom.wrap_shift`; exact integer arithmetic in 1/4096 tile): 96.0 % of the 10,712 axes of the
  non-translucent textures that module B placed have exactly that lattice, the others mostly a larger one (the ARM tool sized it from its
  authoring model, which is not in the PC data); the block size is right for 93.2 % of the 5,962 measured blocks, the block position for 19.1 %;
* a texture whose draw packets have the GIF PRIM with alpha blending and no fog (PRIM & 0x60 == 0x40) is a 3 x 3 lattice of a 64 x 64 tile
  when the packet is Gouraud shaded (PRIM 93: 263 of 263), or when the image is not 64 x 64 (PRIM 85, 32 x 64 / 64 x 32: stretched x2 along
  its short side with a bilinear filter; 14 of 14 and 185 of 185 PRIM-85 64 x 64 textures are a single tile);
* packing: `libpack.pack` (rectangles of block + 2, height descending, width descending, then the PC texture index; MaxRects
  bottom-left; plane 2048 wide, height rounded up to 8);
* the night atlas (`<Car>TexN`) lays its blocks out exactly like the day atlas (one model serves both), the night image of a block being
  the trm2 texture that the same geometry binds (`night_map`).

Nothing here contains asset bytes or ARM-derived constants.
"""

import hashlib
import math
import os

try:
    from . import models_cars as MC
    from . import models_geom as G
    from . import models_ps2 as P
    from . import libpack
except ImportError:                                      # run as a plain script from tools/pc_assets/aar
    import models_cars as MC
    import models_geom as G
    import models_ps2 as P
    import libpack

CAR_PLANE_WIDTH = 2048
GUTTER = 1


def _tx():
    try:
        from . import textures as tx
    except ImportError:
        import textures as tx
    return tx


def image_id(rgba):
    """module B's image id: md5 of the decoded PS2 RGBA (alpha 0x80 = opaque), first 16 hex digits"""
    return hashlib.md5(rgba.tobytes()).hexdigest()[:16]


# ---------------------------------------------------------------------------
# geometry features of the textures of a PS2 record set
# ---------------------------------------------------------------------------
def polygon_extents(pr):
    """{txm index: [umax, vmax, set(prim)]} of one decoded PdbRecord: the folded uv extent of the polygons that bind the texture, in 1/4096
    tile units (integers: the lattice rule is a ceil and several extents are exactly one tile)"""
    out = {}
    for ps in pr.passes:
        for pk in ps.packets:
            bi = G.packet_binding(pk)
            if bi >= len(ps.bindings) or not pk.uv:
                continue
            tex = ps.bindings[bi][0]
            e = out.get(tex)
            if e is None:
                e = out[tex] = [0, 0, set()]
            e[2].add(pk.prim)
            for poly in G.packet_polygons(pk):
                vs = sorted(set(v for t in poly for v in t))
                us = G.unwrap_s16([pk.uv[v][0] for v in vs])
                ws = G.unwrap_s16([pk.uv[v][1] for v in vs])
                e[0] = max(e[0], max(us) - G.wrap_shift(us))
                e[1] = max(e[1], max(ws) - G.wrap_shift(ws))
    return out


def car_features(slots):
    """{txm index: [umax, vmax, prims]} over the records of a car pack (`models_cars.load_car_pack`)"""
    feat = {}
    for recs in slots:
        for rec in recs:
            for tex, (um, vm, prims) in polygon_extents(P.decode_record(rec)).items():
                e = feat.get(tex)
                if e is None:
                    feat[tex] = [um, vm, set(prims)]
                else:
                    e[0] = max(e[0], um)
                    e[1] = max(e[1], vm)
                    e[2] |= prims
    return feat


def night_map(slots_day, slots_night):
    """{day txm index: night txm index}: the texture that the night geometry binds where the day geometry binds the key (majority over the
    packets, record structures are equal in 92 of the 93 cars: None when they differ)"""
    def seq(slots):
        out = []
        for recs in slots:
            for rec in recs:
                pr = P.decode_record(rec)
                for ps in pr.passes:
                    for pk in ps.packets:
                        bi = G.packet_binding(pk)
                        out.append(ps.bindings[bi][0] if bi < len(ps.bindings) else None)
        return out
    a, b = seq(slots_day), seq(slots_night)
    if len(a) != len(b):
        return None
    votes = {}
    for x, y in zip(a, b):
        if x is None or y is None:
            continue
        c = votes.setdefault(x, {})
        c[y] = c.get(y, 0) + 1
    return {x: max(c.items(), key=lambda kv: (kv[1], -kv[0]))[0] for x, c in votes.items()}


# ---------------------------------------------------------------------------
# blocks
# ---------------------------------------------------------------------------
def lattice(img_w, img_h, ext_u, ext_v, prims):
    """(tile_w, tile_h, nx, ny, scale) of a block"""
    translucent = any((p & 0x60) == 0x40 for p in prims)
    if translucent and (any(p & 0x08 for p in prims if (p & 0x60) == 0x40) or (img_w, img_h) != (64, 64)):
        return 64, 64, 3, 3, [64 // img_w if 64 % img_w == 0 else 1, 64 // img_h if 64 % img_h == 0 else 1]
    nx = max(1, -(-int(ext_u) // 4096))
    ny = max(1, -(-int(ext_v) // 4096))
    return img_w, img_h, nx, ny, [1, 1]


def read_car_images(pc_tree, section, night=False):
    """[(txm index, rgba_gs)] of the 50-texture directory of cddata/trm[2]/<section>.dat"""
    tx = _tx()
    rel = 'cddata/%s/%s.dat' % ('trm2' if night else 'trm', section)
    with open(os.path.join(pc_tree, rel), 'rb') as f:
        b = f.read()
    o0 = tx.dat_entries(b)[0][0]
    return rel, [(i, tx.decode_txm(b, o0 + o)[1]) for i, (o, s) in enumerate(tx.dat_entries(b, o0))]


def car_blocks(pc_tree, section, night=False):
    """(pc_source, blocks) of a car atlas: dicts(key, idxs, id, rgba, tile_w, tile_h, nx, ny, scale, w, h, img_w, img_h) from the PC geometry.
    Night (`night=True`): only the decoded trm2 images with the texture indices that share them (`car_layout` places them like the day blocks)."""
    rel, imgs = read_car_images(pc_tree, section, night)
    by_img = {}
    order = []
    for idx, rgba in imgs:
        k = image_id(rgba) + '%dx%d' % (rgba.shape[1], rgba.shape[0])
        if k not in by_img:
            by_img[k] = dict(id=image_id(rgba), idxs=[], rgba=rgba)
            order.append(k)
        by_img[k]['idxs'].append(idx)
    if night:
        return rel, [by_img[k] for k in order]
    slots = MC.load_car_pack(pc_tree, section)
    feat = car_features(slots)
    blocks = []
    for k in order:
        e = by_img[k]
        um = vm = 0
        prims = set()
        for i in e['idxs']:
            f = feat.get(i)
            if f:
                um, vm = max(um, f[0]), max(vm, f[1])
                prims |= f[2]
        h_, w_ = e['rgba'].shape[:2]
        tw, th, nx, ny, sc = lattice(w_, h_, um, vm, prims)
        blocks.append(dict(key=min(e['idxs']), idxs=e['idxs'], id=e['id'], rgba=e['rgba'], tile_w=tw, tile_h=th, nx=nx, ny=ny, scale=sc,
                           w=tw * nx, h=th * ny, img_w=w_, img_h=h_))
    return rel, blocks


def pack_blocks(blocks, width=CAR_PLANE_WIDTH):
    """-> (placed list parallel to blocks, plane height)"""
    placed, heights = libpack.pack([(b['key'], b['w'], b['h']) for b in blocks], width, gutter=GUTTER)
    return placed, heights[0] if heights else 8


def _record(b, p, plane_w, pc_source, plane=0, line_plane=None):
    r = dict(image=b['id'], pc_source=pc_source, pc_index=b['key'], plane=plane, x=p.x, y=p.y, w=b['w'], h=b['h'], tile_w=b['tile_w'],
             tile_h=b['tile_h'], nx=float(b['nx']), ny=float(b['ny']), scale=list(b['scale']), gutter=GUTTER, flip_v=False, match_rms=None,
             alpha_rms=None, status='generated', src_rect=[0, 0, b['w'], b['h']])
    if line_plane is not None:
        r['line_plane'] = line_plane
    return r


def _plane_format(blocks):
    for b in blocks:
        if (b['rgba'][:, :, 3] < 0x80).any():
            return 'EC1A'
    return 'ETC1'


def car_layout(pc_tree, section, entry_name=None, entry_id=None):
    """(day placement map, night placement map) of one car section, in module B's JSON schema (the night one only when trm2 exists).
    entry_name / entry_id: the atlas entry (rule: `textures_ids.car_entry`); defaults are filled by the caller"""
    rel, blocks = car_blocks(pc_tree, section)
    placed, height = pack_blocks(blocks)
    out = []
    for night in (False, True):
        if night:
            slots_d = MC.load_car_pack(pc_tree, section)
            slots_n = MC.load_car_pack(pc_tree, section, night=True)
            nm = night_map(slots_d, slots_n)
            nrel, nblocks = car_blocks(pc_tree, section, night=True)
            n_by_idx = {}
            for nb in nblocks:
                for i in nb['idxs']:
                    n_by_idx[i] = nb
            recs = []
            images = []
            seen_img = set()
            for b, p in zip(blocks, placed):
                ni = nm.get(b['key']) if nm else None
                nb = n_by_idx.get(ni if ni is not None else b['key'])
                if nb is None:
                    continue
                recs.append(_record(dict(b, id=nb['id'], key=nb['idxs'][0] if ni is None else ni), p, CAR_PLANE_WIDTH, nrel))
                if nb['id'] not in seen_img:
                    seen_img.add(nb['id'])
                    images.append(dict(id=nb['id'], w=nb['rgba'].shape[1], h=nb['rgba'].shape[0], refs=['%s#%d' % (nrel, i) for i in nb['idxs']]))
            src = nrel
        else:
            recs = [_record(b, p, CAR_PLANE_WIDTH, rel) for b, p in zip(blocks, placed)]
            images = [dict(id=b['id'], w=b['img_w'], h=b['img_h'], refs=['%s#%d' % (rel, i) for i in b['idxs']]) for b in blocks]
            src = rel
        out.append(dict(archive='%sTex%s.aar' % (section, 'N' if night else 'D'),
                        planes=[dict(entry=entry_name or '%s_%s.atx' % (section, 'N' if night else 'D'), index=0, entry_id=(entry_id or 0) & 0xffffff,
                                     entry_id_full=entry_id or 0, width=CAR_PLANE_WIDTH, height=height, format=_plane_format(blocks))],
                        images=images, textures=recs, unplaced=[], generated=True))
    return out[0], out[1]


# ---------------------------------------------------------------------------
# map atlases (<Line>Texture<D|N><k>.aar)
# ---------------------------------------------------------------------------
MAP_PLANE_WIDTH = 4096
MAP_PLANE_MAX_HEIGHT = 4096
# ARM line name -> (the PC cddata/mapdata areas whose sectxm textures feed it (day / night suffix added), the model archive of the line)
MAP_LINES = {'YamanoteA': (['yamanoteA'], 'YamanoteAModel'), 'YamanoteB': (['yamanoteB'], 'YamanoteBModel'), 'Osaka': (['osakaA', 'osakaB'], 'OsakaModel'),
             'Tokaido': (['tokaido'], 'TokaidoModel'), 'Chuo': (['chuoA'], 'ChuoModel'), 'Join': (['join'], None)}
# the plane-id prefixes of the lines: the id namespaces of the ARM tree (`textures_ids` documents them since W2; keeping them avoids collisions with the car,
# sky, effect and ui texture ids); the counters below them are synthetic
LINE_ID_PREFIX = {'YamanoteA': 0x100000, 'YamanoteB': 0x110000, 'Chuo': 0x200000, 'Osaka': 0x300000, 'Tokaido': 0x400000, 'Join': 0x800000}


def map_sources(pc_tree, line, variant):
    """[(pc_source, [(index, rgba_gs)])] of every sectxm file of the line (D or N)"""
    tx = _tx()
    srcs = []
    for area in MAP_LINES[line][0]:
        d = os.path.join(pc_tree, 'cddata', 'mapdata', area if line == 'Join' else '%s_%s' % (area, variant))
        for fn in sorted(os.listdir(d)):
            if fn.lower().startswith('sectxm') and fn.lower().endswith('.dat'):
                with open(os.path.join(d, fn), 'rb') as f:
                    b = f.read()
                srcs.append(('cddata/mapdata/%s/%s' % (os.path.basename(d), fn), [(i, tx.decode_txm(b, o)[1]) for i, (o, s) in enumerate(tx.dat_entries(b))]))
    return srcs


def ref_key(src, idx):
    """('cddata/mapdata/yamanoteA_D/sectxm05.dat', 14) -> 'yamanoteA/sectxm05.dat#14' (day / night agnostic)"""
    parts = src.split('/')
    area = parts[-2]
    if area.endswith('_D') or area.endswith('_N'):
        area = area[:-2]
    return '%s/%s#%d' % (area, parts[-1], idx)


def line_packs(pc_tree, line):
    """[(pack dir, number of areas)] of the day packs of a line"""
    arch = MAP_LINES[line][1]
    if arch is not None:
        try:
            from . import models_areas as AR
        except ImportError:
            import models_areas as AR
        return [(packdir, len(AR.oki_tokens(table))) for packdir, table in AR.ARCHIVE_PACKS[arch]]
    d = os.path.join(pc_tree, 'cddata', 'mapdata', 'join')
    return [('join', len([f for f in os.listdir(d) if f.lower().startswith('areapac') and f.lower().endswith('.dat')]))]


def rail_pack(line):
    """the pack whose map.dat[2] ModelWork records are the rail models of the line (models_extra.LINE_PACK)"""
    return {'YamanoteA': 'yamanoteA_D', 'YamanoteB': 'yamanoteB_D', 'Chuo': 'chuoA_D', 'Osaka': 'osakaA_D', 'Tokaido': 'tokaido_D', 'Join': 'join'}[line]


def line_features(pc_tree, line):
    """{'<day pc_source>#<txm index>': [umax, vmax, prims]} (umax, vmax in 1/4096 tile units: the folded extent over every record of the line's area
    packs and its rail models (`map.dat[2]`, textures `map.dat[1]`), `polygon_extents`) of the textures of a line"""
    try:
        from . import models_areas as AR
    except ImportError:
        import models_areas as AR
    out = {}

    def add(src, recs):
        for rec in recs:
            for tex, (um, vm, prims) in polygon_extents(P.decode_record(rec)).items():
                k = '%s#%d' % (src, tex)
                e = out.get(k)
                if e is None:
                    out[k] = [um, vm, set(prims)]
                else:
                    e[0], e[1] = max(e[0], um), max(e[1], vm)
                    e[2] |= prims

    for packdir, n_areas in line_packs(pc_tree, line):
        for area in range(n_areas):
            add('cddata/mapdata/%s/sectxm%02d.dat' % (packdir, area), AR.area_records(pc_tree, packdir, area))
    pack = rail_pack(line)
    with open(os.path.join(pc_tree, 'cddata', 'mapdata', pack, 'map.dat'), 'rb') as f:
        ents = P.dat_split(f.read())
    add('cddata/mapdata/%s/map.dat' % pack, P.dat_split(ents[2]))
    return out


def rail_sources(pc_tree, line, variant):
    """[(pc_source, [(index, rgba_gs)])] of the rail textures (`map.dat` entry [1]) of the line's rail pack"""
    tx = _tx()
    pack = rail_pack(line)
    if variant == 'N' and pack.endswith('_D'):
        pack = pack[:-2] + '_N'
    path = os.path.join(pc_tree, 'cddata', 'mapdata', pack, 'map.dat')
    with open(path, 'rb') as f:
        ents = P.dat_split(f.read())
    b = ents[1]
    return [('cddata/mapdata/%s/map.dat' % pack, [(i, tx.decode_txm(b, o)[1]) for i, (o, s) in enumerate(tx.dat_entries(b))])]


def line_blocks(pc_tree, line, features, variant='D'):
    """Blocks of the images of a line: [dict(key, refs [(src, idx)], id, rgba, tile_w, tile_h, nx, ny, scale, w, h, cls)] in first-seen order of the
    decoded images (module B's `collect_images`: every sectxm texture of the line's packs, then the rail textures); the block of an image is the
    lattice covering the folded uv extent over every reference"""
    blocks = {}
    order = []
    for src, texs in map_sources(pc_tree, line, variant) + rail_sources(pc_tree, line, variant):
        for idx, rgba in texs:
            k = image_id(rgba) + '%dx%d' % (rgba.shape[1], rgba.shape[0])
            b = blocks.get(k)
            if b is None:
                b = blocks[k] = dict(id=image_id(rgba), rgba=rgba, refs=[], um=0, vm=0, prims=set(), img_w=rgba.shape[1], img_h=rgba.shape[0])
                order.append(k)
            b['refs'].append((src, idx))
            f = features.get('%s#%d' % (src.replace('_N/', '_D/'), idx))
            if f:
                b['um'], b['vm'] = max(b['um'], f[0]), max(b['vm'], f[1])
                b['prims'] |= f[2]
    out = []
    for k in order:
        b = blocks[k]
        tw, th, nx, ny, sc = lattice(b['img_w'], b['img_h'], b['um'], b['vm'], ())
        cls = 'EC1A' if (b['rgba'][:, :, 3] < 0x80).any() else 'ETC1'
        out.append(dict(key=b['refs'][0], refs=b['refs'], id=b['id'], rgba=b['rgba'], tile_w=tw, tile_h=th, nx=nx, ny=ny, scale=sc, w=tw * nx, h=th * ny,
                        img_w=b['img_w'], img_h=b['img_h'], cls=cls))
    return out


def map_images(pc_tree, line, variant):
    """{image id: rgba_gs} of every texture a map atlas of the line (D or N) can contain: the sectxm packs and the rail textures (`map.dat[1]`)"""
    out = {}
    for src, texs in map_sources(pc_tree, line, variant) + rail_sources(pc_tree, line, variant):
        for idx, rgba in texs:
            out.setdefault(image_id(rgba), rgba)
    return out


def _ref_sort_key(ref):
    import re
    m = re.match(r'.*/sectxm(\d+)\.dat$', ref[0])
    return (ref[0].split('/')[-2].rsplit('_', 1)[0], int(m.group(1)) if m else 0, ref[1])


def pack_line(blocks):
    """-> (placed list parallel to blocks, [(cls, height)] per plane)  (`libpack.pack_classes`: one global sort, planes per class opened on demand)"""
    return libpack.pack_classes([(_ref_sort_key(b['key']), b['w'], b['h'], b['cls']) for b in blocks], MAP_PLANE_WIDTH, MAP_PLANE_MAX_HEIGHT, GUTTER)


def plane_entry(line, k, counter=None):
    """(entry name, full entry id) of plane k of a map atlas: names are the ARM rule (`MergeImage.atx`, `MergeImage_00k.atx`); the id is
    SYNTHETIC: line prefix | counter (default 0 for plane 0, 0x100 + k for the others), unique inside the line (the ARM counters are authoring-tool
    metadata that the PC data does not carry, see `textures_ids`)"""
    name = 'MergeImage.atx' if k == 0 else 'MergeImage_%03d.atx' % k
    return name, 0x40000000 | LINE_ID_PREFIX[line] | (counter if counter is not None else (0 if k == 0 else 0x100 + k))


def _map_record(b, p, line_plane, src=None, idx=None, image=None):
    ref = (src, idx) if src is not None else b['refs'][0]
    r = dict(image=image or b['id'], pc_source=ref[0], pc_index=ref[1], plane=0, x=p.x, y=p.y, w=b['w'], h=b['h'], tile_w=b['tile_w'], tile_h=b['tile_h'],
             nx=float(b['nx']), ny=float(b['ny']), scale=list(b['scale']), gutter=GUTTER, flip_v=False, match_rms=None, alpha_rms=None, status='generated',
             src_rect=[0, 0, b['w'], b['h']], line_plane=line_plane)
    return r


def line_layout(pc_tree, line, features=None, log=None):
    """{archive file name: placement map dict} of the map atlases of a line: `<Line>TextureD<k>.aar` and `<Line>TextureN<k>.aar`, one placement map (one
    plane) each, from the PC data alone.  Night images take the position of the day block of the same (area, sectxm file, entry) reference."""
    if features is None:
        features = line_features(pc_tree, line)
    dblocks = line_blocks(pc_tree, line, features, 'D')
    placed, planes = pack_line(dblocks)
    by_ref = {}
    for bi, b in enumerate(dblocks):
        for src, idx in b['refs']:
            by_ref.setdefault(ref_key(src, idx), bi)
    out = {}
    nblocks = line_blocks(pc_tree, line, features, 'N') if line != 'Join' else []      # Join has no night atlases
    for variant in (('D',) if line == 'Join' else ('D', 'N')):
        recs = [[] for _ in planes]
        imgs = [{} for _ in planes]
        if variant == 'D':
            for b, p in zip(dblocks, placed):
                recs[p.plane].append(_map_record(b, p, p.plane))
                imgs[p.plane][b['id']] = dict(id=b['id'], w=b['img_w'], h=b['img_h'], refs=['%s#%d' % r for r in b['refs']])
        else:
            taken = {}
            nmiss = nconf = nsize = 0
            for nb in nblocks:
                targets = []
                for src, idx in nb['refs']:
                    bi = by_ref.get(ref_key(src, idx))
                    if bi is not None and bi not in targets:
                        targets.append(bi)
                if not targets:
                    nmiss += 1
                    continue
                for bi in targets:
                    if bi in taken:
                        nconf += 1
                        continue
                    taken[bi] = nb['id']
                    nsize += (nb['img_w'], nb['img_h']) != (dblocks[bi]['img_w'], dblocks[bi]['img_h'])
                    p = placed[bi]
                    recs[p.plane].append(_map_record(dblocks[bi], p, p.plane, nb['refs'][0][0], nb['refs'][0][1], nb['id']))
                    imgs[p.plane].setdefault(nb['id'], dict(id=nb['id'], w=nb['img_w'], h=nb['img_h'], refs=['%s#%d' % r for r in nb['refs']]))
            if log:
                log('%s N: %d night images without a day block, %d blocks claimed twice, %d night images of another size than the day image' % (
                    line, nmiss, nconf, nsize))
        for k, (cls, height) in enumerate(planes):
            name, eid = plane_entry(line, k)
            arch = '%sTexture%s%d.aar' % (line, variant, k)
            out[arch] = dict(archive=arch, planes=[dict(entry=name, index=0, entry_id=eid & 0xffffff, entry_id_full=eid, width=MAP_PLANE_WIDTH, height=height,
                                                        format=cls, line_plane=k)],
                             images=list(imgs[k].values()), textures=recs[k], unplaced=[], generated=True)
    return out


def pad_planes(lay, line, variant, n_wanted):
    """Add empty marked stand-in planes (4096 x 8, no blocks) until the line has `n_wanted` plane files of `variant` (the ARM tree has more plane files
    than the PC-derived layout needs for some lines: the ARM atlases carry cropped / baked blocks that the PC data does not describe)"""
    have = sorted(int(a.rsplit(variant, 1)[1][:-4]) for a in lay if a.startswith('%sTexture%s' % (line, variant)))
    for k in range(len(have), n_wanted):
        name, eid = plane_entry(line, k)
        arch = '%sTexture%s%d.aar' % (line, variant, k)
        lay[arch] = dict(archive=arch, planes=[dict(entry=name, index=0, entry_id=eid & 0xffffff, entry_id_full=eid, width=MAP_PLANE_WIDTH, height=8,
                                                    format='ETC1', line_plane=k)], images=[], textures=[], unplaced=[], generated=True, stand_in=True)
    return lay


def apply_plane_ids(lay, plane_ids):
    """Replace the synthetic plane entry names / ids of a line's maps by `plane_ids` = {archive: [entry name, full entry id]} (optional ARM metadata:
    `arm_metadata.gen_plane_ids`); archives not in the table keep the synthetic id"""
    for arch, d in lay.items():
        t = plane_ids.get(arch)
        if t:
            d['planes'][0].update(entry=t[0], entry_id=t[1] & 0xffffff, entry_id_full=t[1])
    return lay


def old_osaka_stand_in(lay):
    """`OsakaTextureD.aar` is an older, unreferenced layout of the Osaka day textures (6 planes of other sizes, 43 MB) that the original never loads
    and that the PC data cannot reproduce (the older art has no PC counterpart).  Stand-in: ONE archive holding the six planes of the final Osaka
    day layout (same images, same placement), as a marked substitute of the file the manifest expects."""
    planes, recs, images = [], [], {}
    for k in range(6):
        d = lay.get('OsakaTextureD%d.aar' % k)
        if d is None:
            break
        p = dict(d['planes'][0], index=k)
        planes.append(p)
        for t in d['textures']:
            recs.append(dict(t, plane=k))
        for im in d['images']:
            images[im['id']] = im
    return dict(archive='OsakaTextureD.aar', planes=planes, images=list(images.values()), textures=recs, unplaced=[], generated=True, stand_in=True)


def write_layouts(pc_tree, out_dir, only=None, plane_counts=None, plane_ids=None, log=print):
    """Write every placement map of the PC-derived layout into `out_dir` (cars: `<Car>TexD.json` / `TexN.json`; maps: `<Line>Texture<D|N><k>.json`).
    plane_counts: {archive file name: ...} of the expected map atlas files (the manifest names): missing planes are added as empty stand-ins;
    plane_ids: optional {archive: [entry name, id]} (ARM metadata) replacing the synthetic plane ids."""
    import json
    import re
    try:
        from . import textures_ids as ids
    except ImportError:
        import textures_ids as ids
    os.makedirs(out_dir, exist_ok=True)
    written = []

    def dump(name, d):
        with open(os.path.join(out_dir, name + '.json'), 'w') as f:
            json.dump(d, f, separators=(',', ':'))
        written.append(name)

    sections = sorted(fn[:-4] for fn in os.listdir(os.path.join(pc_tree, 'cddata', 'trm')) if fn.endswith('.dat'))
    for sec in sections:
        if only and sec not in only:
            continue
        name, eid = ids.car_entry(pc_tree, sec + 'TexD.aar')
        day, night = car_layout(pc_tree, sec, name, eid)
        dump(sec + 'TexD', day)
        nname, neid = ids.car_entry(pc_tree, sec + 'TexN.aar')
        night['planes'][0].update(entry=nname, entry_id=neid & 0xffffff, entry_id_full=neid)
        dump(sec + 'TexN', night)
        log('%s: %d blocks, plane 2048 x %d %s' % (sec, len(day['textures']), day['planes'][0]['height'], day['planes'][0]['format']))
    for line in MAP_LINES:
        if only and line not in only:
            continue
        lay = line_layout(pc_tree, line, log=log)
        for variant in (('D',) if line == 'Join' else 'DN'):
            n = 0
            for a in plane_counts or ():
                m = re.match(r'^%sTexture%s(\d+)\.aar$' % (line, variant), a)
                if m:
                    n = max(n, int(m.group(1)) + 1)
            pad_planes(lay, line, variant, n)
        if plane_ids:
            apply_plane_ids(lay, plane_ids)
        if line == 'Osaka':
            lay['OsakaTextureD.aar'] = old_osaka_stand_in(lay)
        for arch, d in sorted(lay.items()):
            dump(arch[:-4], d)
        log('%s: %d plane files, blocks %d' % (line, len(lay), sum(len(d['textures']) for d in lay.values())))
    return written


def layout_version():
    """sha1 over the sources the layout depends on (a cache key for the generated maps)"""
    import hashlib
    h = hashlib.sha1()
    d = os.path.dirname(os.path.abspath(__file__))
    for fn in ('layout_pc.py', 'libpack.py', 'models_geom.py', 'models_ps2.py', 'models_cars.py', 'models_areas.py', 'models_lines.py', 'textures.py', 'textures_ids.py'):
        with open(os.path.join(d, fn), 'rb') as f:
            h.update(fn.encode() + f.read())
    return h.hexdigest()[:16]


def main(argv=None):
    import argparse
    ap = argparse.ArgumentParser(description='PC-derived atlas layout: placement maps from the PC data alone')
    ap.add_argument('--pc-tree', required=True)
    ap.add_argument('--out', required=True, help='directory for the placement maps (NOT the ARM-derived `placement/`)')
    ap.add_argument('--only', nargs='*', help='car sections and / or lines (YamanoteA Chuo ...)')
    a = ap.parse_args(argv)
    write_layouts(a.pc_tree, a.out, a.only)
    return 0


if __name__ == '__main__':
    import sys
    sys.exit(main())
