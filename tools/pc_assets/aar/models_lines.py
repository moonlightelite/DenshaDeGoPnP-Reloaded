"""Scenery model archives (``<Line>Model.aar``: aar.model) rebuilt from the PC release's area packs (modules C and W1).

One ARM entry per oki catalog model: the PS2 PDB record ``areapacNN.dat[1][slot]`` (names from
``localmod_*.h``, ids from the ELF token tables, see ``models_areas``).  Conversion (the laws of
``models_geom`` plus the block structure below, measured on the five line archives):

* ALMS entry = the whole model: ONE bounding sphere (Ritter over every vertex of every block, blocks in
  order) is the position law of all blocks; each block header repeats its own tight sphere (informational).
* texture -> atlas block: every PS2 texture of the record (``sectxmNN.dat`` index in the pass binding table)
  is a decoded image that module B placed in a plane of ``<Line>Texture[D|N]<k>.aar`` (placement maps
  ``<Line>TextureD<k>.json``).  The image can have several blocks (the same image in two planes, crops of
  its tile lattice): the block that covers the model's uv extent of the texture (smallest first) is used.
  uv = round(4096 * (x + (u - k) * tile_w - u0) / plane_w), k = floor(min u of the polygon), (x, y, tile_w,
  tile_h, u0, v0) = the block's placement record (INTERFACES.md C-UV and B.2 src_rect phase).
* one block per atlas plane the model uses, in order of first use of the plane over the model's textures
  (first use = packet order of pass 0, 1, 2); a block holds the polygons whose texture lives in that plane, in PS2
  packet order.
* material = one per distinct PS2 texture in order of first use; record ``b2 04 00 00 | index of the first
  material of the same plane | 00 00 00 11 | 0``; the texture table has one entry per material: the id of the
  material's plane (the low 24 bits of the plane entry's id in ``<Line>Texture[D|N]<k>.aar``); the block's
  material index is the first material of its plane.
* ALMS ``flags`` = 1 when pass 1 or 2 of the PS2 record is used, else 0 (98 % of YamanoteA).
* ALOD: 84 bytes (parent node, mesh id); multi-mesh models use the longer definitions (see ``models_aod``).
"""

import collections
import glob
import json
import math
import os
import re

try:
    from . import models_alms as MA
    from . import models_areas as AR
    from . import models_cars as C
    from . import models_geom as G
    from . import models_ps2 as P
except ImportError:
    import models_alms as MA
    import models_areas as AR
    import models_cars as C
    import models_geom as G
    import models_ps2 as P

MERGE_AFTER_QUANT = False   # dev switch
LATE_EXACT = os.environ.get('MA_LATE_EXACT', '1') != '0'     # dev switch: exact (unshifted) extent test for the model-driven blocks, 0 = the whole-tile shifting test of B's lattices
KEY_RAW_UV = True
KEY_SCOPE = None
DEDUPE_TRIANGLES = False
COVER_ORDER = 'plane'    # among the blocks that cover a model's uv extent: 'plane' = lowest plane first (measured better: rails 464 vs 372 of
                         # 480 full, oki block planes +1.5..4 %, Tokaido full +10 %; Chuo -4 % full), 'area' = smallest block first
PREFER_USED_PLANES = True
NORMAL_LEN_MIN = 0.75

ARCHIVE_TEXTURE_PREFIX = {'ChuoModel': 'Chuo', 'YamanoteAModel': 'YamanoteA', 'YamanoteBModel': 'YamanoteB',
                          'OsakaModel': 'Osaka', 'TokaidoModel': 'Tokaido', 'JoinModel': 'Join'}


# ---------------------------------------------------------------------------
# module B's map-atlas placements
# ---------------------------------------------------------------------------
def _fits(e0, e1, b0, b1, tile, eps):
    """does the texel interval [e0, e1] lie, after a shift by whole tiles, inside the lattice window [b0, b1]"""
    n = int(math.ceil((b0 - e0 - eps) / tile))
    return e1 + n * tile <= b1 + eps


class TexBlock(object):
    """one atlas block of a decoded PC image (a placement record of module B)"""
    __slots__ = ('plane', 'plane_id', 'x', 'y', 'w', 'h', 'tile_w', 'tile_h', 'u0', 'v0', 'u1', 'v1', 'pw', 'ph', 'status', 'late')

    def __init__(self, plane, plane_id, rec, pw, ph):
        self.plane = plane
        self.plane_id = plane_id
        self.x, self.y, self.w, self.h = rec['x'], rec['y'], rec['w'], rec['h']
        self.tile_w, self.tile_h = rec['tile_w'], rec['tile_h']
        sr = rec.get('src_rect') or [0, 0, self.w, self.h]
        self.u0, self.v0, self.u1, self.v1 = sr
        self.pw, self.ph = pw, ph
        self.status = rec.get('status', '')
        # model-driven blocks (module MA, the only 'crop' records with a 0 px gutter) fill gaps next to older blocks of the same image: a model takes one only when no
        # older block covers its extent (an older block is the cell the ARM ties the model to, measured: the exact-uv count drops when the footprint crops compete)
        self.late = rec.get('gutter', 1) == 0 and self.status == 'crop'

    def key(self):
        return (self.plane, self.x, self.y, self.w, self.h, self.u0, self.v0)

    def covers(self, ext, eps=0.5):
        """ext = (u0, v0, u1, v1) in texels of the tile (stretch applied); phase aware: a lattice that starts with a
        partial tile covers [u0, u1) and every whole-tile shift of it"""
        eu0, ev0, eu1, ev1 = ext
        if self.late and LATE_EXACT:
            # a model-driven block (module MA) keeps the lattice origin of its polygons (u0 = x - origin): the uv are NOT shifted by whole tiles, so the
            # model's extent must lie inside the window as it is
            return eu0 >= self.u0 - eps and eu1 <= self.u1 + eps and ev0 >= self.v0 - eps and ev1 <= self.v1 + eps
        return (_fits(eu0, eu1, self.u0, self.u1, self.tile_w, eps) and
                _fits(ev0, ev1, self.v0, self.v1, self.tile_h, eps))

    def area(self):
        return self.w * self.h


class PlacementIndex(object):
    """Index of the placement maps ``<Line>Texture<D|N><k>.json`` (module B) of one scenery archive:
    (pc_source, pc_index) -> [TexBlock].  The plane id is the low 24 bits of the plane's atlas entry id (``entry_id``)."""

    def __init__(self, placement_dir, archive, variant='D'):
        prefix = ARCHIVE_TEXTURE_PREFIX[archive]
        self.blocks = {}
        self.planes = []
        pat = re.compile(r'Texture%s(\d+)\.json$' % variant)
        files = sorted((int(pat.search(f).group(1)), f) for f in glob.glob(os.path.join(placement_dir, '%sTexture%s*.json' % (prefix, variant)))
                       if pat.search(f))
        if not files:
            raise IOError('no placement maps %sTexture%s<k>.json in %s' % (prefix, variant, placement_dir))
        for fi, (_, path) in enumerate(files):
            with open(path) as f:
                pl = json.load(f)
            plane = pl['planes'][0]
            if 'entry_id' not in plane:
                raise KeyError('placement %s: plane without entry_id (module B must provide the atlas entry id)' % path)
            self.planes.append(plane)
            refs = {im['id']: im.get('refs', []) for im in pl.get('images', [])}
            for t in pl['textures']:
                if t.get('status') == 'cell':                       # a cell of an image no model names (module MA): paints the atlas, never a uv target
                    continue
                tb = TexBlock(fi, plane['entry_id'] & 0xffffff, t, plane['width'], plane['height'])
                for ref in refs.get(t.get('image'), []) + ['%s#%d' % (t['pc_source'], t['pc_index'])]:
                    src, _, idx = ref.rpartition('#')
                    lst = self.blocks.setdefault((src, int(idx)), [])
                    if all(b.key() != tb.key() for b in lst):
                        lst.append(tb)

    def candidates(self, src, tx):
        return self.blocks.get((src, tx), [])


def rank_blocks(cands, ext_tile):
    """the blocks of an image ordered by preference for a model whose uv extent of the texture is `ext_tile` (tile
    units): the blocks that cover the extent first (lowest plane first, see COVER_ORDER), then the others (largest lattice
    first)"""
    if not cands:
        return []
    tw, th = cands[0].tile_w, cands[0].tile_h
    ext = (ext_tile[0] * tw, ext_tile[1] * th, ext_tile[2] * tw, ext_tile[3] * th)
    if COVER_ORDER == 'plane':
        cov = sorted((b for b in cands if b.covers(ext)), key=lambda b: (b.late, b.plane, b.y, b.x))
    else:
        cov = sorted((b for b in cands if b.covers(ext)), key=lambda b: (b.late, b.area(), b.plane, b.y, b.x))
    rest = sorted((b for b in cands if not b.covers(ext)), key=lambda b: (-b.w * b.h, b.plane, b.y, b.x))
    return cov + rest


def choose_block(cands, ext_tile, used_planes=()):
    """the block of an image that serves a model's uv extent: the best ranked block, preferring (among the blocks
    that cover the extent) a plane that the model already uses (the ARM packs a model's textures into as few planes
    as it can: measured 84 % -> see the notes)"""
    ranked = rank_blocks(cands, ext_tile)
    if not ranked:
        return None
    tw, th = ranked[0].tile_w, ranked[0].tile_h
    ext = (ext_tile[0] * tw, ext_tile[1] * th, ext_tile[2] * tw, ext_tile[3] * th)
    covering = [b for b in ranked if b.covers(ext)]
    if any(not b.late for b in covering):
        covering = [b for b in covering if not b.late]
    pool = covering if covering else ranked[:1]
    if PREFER_USED_PLANES and used_planes:
        for b in pool:
            if b.plane in used_planes:
                return b
    return pool[0]


def block_uv(b, u16, v16, ku, kv):
    """s16 atlas uv of one vertex: (u16, v16) = PS2 uv (1/4096 of a tile), (ku, kv) the polygon's repeat fold
    (multiples of 4096).  A block whose lattice starts with a partial tile (src_rect phase u0, v0) maps texel 0 of
    the tile to x - u0 (measured: the ARM does not shift polygons by a tile into the window)"""
    tu = (u16 - ku) / 4096.0 * b.tile_w
    tv = (v16 - kv) / 4096.0 * b.tile_h
    au = (b.x + tu - b.u0) / b.pw
    av = (b.y + tv - b.v0) / b.ph
    return (max(-32768, min(32767, int(math.floor(au * 4096.0 + 0.5)))),
            max(-32768, min(32767, int(math.floor(av * 4096.0 + 0.5)))))


# ---------------------------------------------------------------------------
# conversion of one record
# ---------------------------------------------------------------------------
class AreaResolver(object):
    """texture -> atlas block for the textures of one area (``sectxmNN.dat``) from a PlacementIndex"""

    def __init__(self, placements, src):
        self.placements = placements
        self.src = src

    @property
    def fallback_id(self):
        """tex id given to a texture without a placement (it must name a real atlas entry: the first plane of the line)"""
        return self.placements.planes[0]['entry_id'] & 0xffffff if self.placements.planes else 0

    def candidates(self, tx):
        return self.placements.candidates(self.src, tx)

    def choose(self, tx, ext_tile, used_planes=()):
        return choose_block(self.candidates(tx), ext_tile, used_planes)


def _gather(pr):
    """-> (raw vertices [(pos, n16, uv16)], polygons [(tx, pass, [(a, b, c)])], textures in first-use order, used passes)"""
    raw_verts = []
    polys = []
    texorder = []
    used = [False, False, False]
    for pa, ps in enumerate(pr.passes):
        for pi, pk in enumerate(ps.packets):
            used[pa] = True
            bi = G.packet_binding(pk)
            tx = ps.bindings[bi][0] if bi < len(ps.bindings) else None
            base = len(raw_verts)
            for i in range(pk.n):
                pos = tuple(G.f32(G.f32(c) / G.f32(G.POS_DIV)) for c in pk.pos[i])
                raw_verts.append((pos, pk.nrm[i] if pk.nrm else (0, 0, 4096), pk.uv[i] if pk.uv else (0, 0)))
            if tx not in texorder:
                texorder.append(tx)
            for poly in G.packet_polygons(pk):
                polys.append((tx, pa, [(base + t[0], base + t[1], base + t[2]) for t in poly], pi))
    return raw_verts, polys, texorder, used


def convert_model(pr, resolver, flags=None, transparent=True, order_fn=None, stats=None):
    """PdbRecord -> Alms.

    resolver   AreaResolver-like: ``candidates(tx)`` -> [TexBlock] of a PS2 texture (its index in the area's sectxm) and
               ``choose(tx, ext_tile, used_planes)`` -> TexBlock | None, the block for a model whose uv extent of the
               texture is ext_tile (tile units) and that already uses `used_planes`; None = the image has no placement
               (the vertices get uv (0, 0) and the resolver's ``fallback_id`` as texture id)
    """
    raw_verts, polys, texorder, used = _gather(pr)
    if order_fn is not None:
        texorder = order_fn(pr, texorder)
    # fold per polygon (after undoing the s16 overflow of +8.0 tiles), uv extent per texture
    ext = {}
    folds = []
    puv = []
    for tx, pa, poly, pi in polys:
        vs = sorted(set(v for t in poly for v in t))
        us = G.unwrap_s16([raw_verts[v][2][0] for v in vs])
        ws = G.unwrap_s16([raw_verts[v][2][1] for v in vs])
        ku = G.wrap_shift(us)
        kv = G.wrap_shift(ws)
        folds.append((ku, kv))
        puv.append(dict((v, (us[i], ws[i])) for i, v in enumerate(vs)))
        fu = [(x - ku) / 4096.0 for x in us]
        fv = [(x - kv) / 4096.0 for x in ws]
        e = ext.get(tx)
        if e is None:
            ext[tx] = [min(fu), min(fv), max(fu), max(fv)]
        else:
            ext[tx] = [min(e[0], min(fu)), min(e[1], min(fv)), max(e[2], max(fu)), max(e[3], max(fv))]
    # texture -> block: the textures with a single candidate plane first, then the others by number of planes; the
    # latter prefer planes that the model already uses
    blk = {}
    used_planes = set()
    nplanes = dict((tx, len(set(b.plane for b in resolver.candidates(tx)))) for tx in texorder)
    for tx in sorted(texorder, key=lambda t: (min(nplanes[t], 2), texorder.index(t))):
        blk[tx] = resolver.choose(tx, ext[tx], used_planes)
        if blk[tx] is not None:
            used_planes.add(blk[tx].plane)
    if stats is not None:
        stats['models'] += 1
        n_un = sum(1 for tx in texorder if blk[tx] is None)
        stats['textures'] += len(texorder)
        stats['textures without a placement'] += n_un
        stats['models with an unplaced texture'] += n_un > 0
        if not polys:
            stats['models without geometry'] += 1
    # blocks = planes in order of first use over the textures
    plane_order = []
    for tx in texorder:
        key = blk[tx].plane if blk[tx] is not None else None
        if key not in plane_order:
            plane_order.append(key)
    block_polys = dict((k, []) for k in plane_order)
    for (tx, pa, poly, pi), fold, pu in zip(polys, folds, puv):
        key = blk[tx].plane if blk[tx] is not None else None
        block_polys[key].append((tx, poly, fold, pu, (pa, pi)))
    blocks = []
    for key in plane_order:
        key2id = {}
        verts = []
        tris = []
        seen_tri = set()
        for tx, poly, (ku, kv), pu, scope in block_polys[key]:
            b = blk[tx]
            vs = sorted(set(v for t in poly for v in t))
            for (a, bb, c) in poly:
                v3 = [raw_verts[a], raw_verts[bb], raw_verts[c]]
                fn = G.face_normal(v3[0][0], v3[1][0], v3[2][0])
                ids = []
                for vk, v in zip((a, bb, c), v3):
                    uv = block_uv(b, pu[vk][0], pu[vk][1], ku, kv) if b is not None else (0, 0)
                    n = G.ps2_normal(v[1])
                    if n is None:
                        n = fn if fn is not None else (0.0, 0.0, 1.0)
                    elif NORMAL_LEN_MIN is not None and fn is not None and \
                            math.sqrt(sum((c / 4096.0) ** 2 for c in v[1])) < NORMAL_LEN_MIN:
                        n = fn
                    k = (v[0], G.s8_normal(n), uv)
                    kk = k + (v[2], v[1]) if KEY_RAW_UV else k     # raw uv and raw normal: the ARM merges source vertices
                    if KEY_SCOPE == 'packet':
                        kk = kk + (scope,)
                    elif KEY_SCOPE == 'pass':
                        kk = kk + (scope[0],)
                    elif KEY_SCOPE == 'tx':
                        kk = kk + (tx,)
                    vid = key2id.get(kk)
                    if vid is None:
                        vid = len(verts)
                        key2id[kk] = vid
                        verts.append(k)
                    ids.append(vid)
                t3 = tuple(ids)
                if DEDUPE_TRIANGLES:
                    if DEDUPE_TRIANGLES == 'pos':
                        t3k = tuple(v[0] for v in v3)
                    else:
                        t3k = t3
                    r = min((t3k, t3k[1:] + t3k[:1], t3k[2:] + t3k[:2]))
                    if r in seen_tri:
                        continue
                    seen_tri.add(r)
                tris.append(t3)
        tris = G.orient_to_normals(tris, verts)
        blocks.append((key, verts, tris))
    # one sphere for the whole entry, vertices of the blocks in order
    allpts = [v[0] for _, verts, _t in blocks for v in verts]
    centre, radius = G.ritter(allpts)
    centre = tuple(G.f32(c) for c in centre)
    radius = G.f32(radius)
    a = MA.Alms()
    a.off = centre
    a.scale = radius
    a.flags = flags if flags is not None else (1 if (used[1] or used[2]) else 0)
    tex_index = {}      # plane key -> first material index of the plane
    plane_tex_id = {}
    for mi, tx in enumerate(texorder):
        b = blk[tx]
        key = b.plane if b is not None else None
        pid = b.plane_id if b is not None else getattr(resolver, 'fallback_id', 0)
        tex_index.setdefault(key, mi)
        plane_tex_id[key] = pid
        a.materials.append(MA.Material.standard(tex_index[key], transparent=transparent))
        a.tex_ids.append(pid)
    for key, verts, tris in blocks:
        pts = [v[0] for v in verts]
        raw = G.quantize(pts, centre, radius)
        bc, br = G.ritter(pts)
        bk = MA.Block()
        bk.kind = 13
        bk.mat = tex_index[key]
        bk.off = tuple(G.f32(c) for c in bc)
        bk.scale = G.f32(br)
        merged = {}
        order = []
        remap = []
        for i, v in enumerate(verts):
            k = (raw[i], v[1], v[2]) if MERGE_AFTER_QUANT else (i,)
            j = merged.get(k)
            if j is None:
                j = len(order)
                merged[k] = j
                order.append(i)
            remap.append(j)
        bk.raw_pos = [raw[i] for i in order]
        bk.nrm = [verts[i][1] for i in order]
        bk.uv = [verts[i][2] for i in order]
        bk.idx = [remap[v] for t in tris for v in t]
        a.blocks.append(bk)
    return a


# ---------------------------------------------------------------------------
# entry enumeration (ids from the ELF token tables, names from localmod_*.h)
# ---------------------------------------------------------------------------
def tex_source(packdir, area):
    return 'cddata/mapdata/%s/sectxm%02d.dat' % (packdir, area)


def polygon_extents(pr):
    """{tx: [u0, v0, u1, v1]} the folded uv extent (tile units) of every PS2 texture of a record: the per-polygon repeat is
    folded like convert_model does, so an extent of 2.88 means 2.88 tiles of the image are used"""
    raw_verts, polys, texorder, used = _gather(pr)
    ext = {}
    for tx, pa, poly, pi in polys:
        vs = sorted(set(v for t in poly for v in t))
        us = G.unwrap_s16([raw_verts[v][2][0] for v in vs])
        ws = G.unwrap_s16([raw_verts[v][2][1] for v in vs])
        ku, kv = G.wrap_shift(us), G.wrap_shift(ws)
        fu = [(x - ku) / 4096.0 for x in us]
        fv = [(x - kv) / 4096.0 for x in ws]
        e = ext.get(tx)
        if e is None:
            ext[tx] = [min(fu), min(fv), max(fu), max(fv)]
        else:
            ext[tx] = [min(e[0], min(fu)), min(e[1], min(fv)), max(e[2], max(fu)), max(e[3], max(fv))]
    return ext


def uv_usage(pc_root, archive):
    """per-image uv usage of a line archive over EVERY record of every area pack (input for the atlas packer: the size of
    a tile lattice block must cover the extent): {'<pc_source>#<txm index>': [u0, v0, u1, v1, models]} in tile units"""
    out = {}
    for packdir, table in AR.ARCHIVE_PACKS[archive]:
        for area in range(len(AR.oki_tokens(table))):
            src = tex_source(packdir, area)
            for rec in AR.area_records(pc_root, packdir, area):
                for tx, e in polygon_extents(P.decode_record(rec)).items():
                    k = '%s#%d' % (src, tx)
                    o = out.get(k)
                    if o is None:
                        out[k] = [e[0], e[1], e[2], e[3], 1]
                    else:
                        o[0], o[1] = min(o[0], e[0]), min(o[1], e[1])
                        o[2], o[3] = max(o[2], e[2]), max(o[3], e[3])
                        o[4] += 1
    return out


def plan_models(archive, only_keys=None):
    """work list of an archive: [(packdir, area, [(slot, key), ...])] with every token at its first (area, slot)"""
    seen = set()
    plan = []
    for packdir, table in AR.ARCHIVE_PACKS[archive]:
        for area, tok in enumerate(AR.oki_tokens(table)):
            items = []
            for slot, t in enumerate(tok):
                key = t & 0xffffff
                if key in seen or key == 0:
                    continue
                if only_keys is not None and key not in only_keys:
                    continue
                seen.add(key)
                items.append((slot, key))
            if items:
                plan.append((packdir, area, items))
    return plan


def convert_area(pc_root, placements, packdir, area, items, stats=None):
    """[(kind, id, name, bytes)] of the models `items` ([(slot, key)]) of one area pack"""
    recs = AR.area_records(pc_root, packdir, area)
    names = AR.local_names(pc_root, packdir, area)
    resolver = AreaResolver(placements, tex_source(packdir, area))
    out = []
    for slot, key in items:
        if slot >= len(recs):
            if stats is not None:
                stats['models without a PS2 record'] += 1
            continue
        nm = names.get(slot, 'slot%d' % slot).lower()
        alms = convert_model(P.decode_record(recs[slot]), resolver, stats=stats)
        if not alms.blocks:
            # a record without packets (7 Osaka signal heads): no ALMS of the ARM corpus has zero blocks, so none is emitted
            # (``models_extra.empty_record_entries`` takes the same-name record of another pack)
            if stats is not None:
                stats['models without geometry (not emitted)'] += 1
            continue
        out.append(('ams', 0x44000000 | key, nm + '_0.ams', MA.build_alms(alms)))
        out.append(('aod', 0x43000000 | key, nm + '.aod', C.build_car_aod(key)))
    return out


_POOL_STATE = {}


def _pool_task(task):
    st = collections.Counter()
    res = convert_area(_POOL_STATE['pc_root'], _POOL_STATE['placements'], task[0], task[1], task[2], st)
    return res, st


def model_entries(pc_root, archive, placements, jobs=1, only_keys=None, stats=None):
    """Yield (kind, id, entry name, bytes) for every oki catalog model of a scenery archive.

    archive     'YamanoteAModel' | 'YamanoteBModel' | 'ChuoModel' | 'OsakaModel' | 'TokaidoModel'
    placements  PlacementIndex of the archive's texture planes
    jobs        worker processes (fork) over the area packs

    One ams / aod pair per distinct token (the first (area, slot) that carries it; the other areas hold the same
    geometry with their own texture indices, identical results measured).  The aod is the 84 byte single-mesh
    definition (the 56 multi-mesh models of the five archives are emitted as single-mesh models).
    """
    plan = plan_models(archive, only_keys)
    if jobs > 1:
        import multiprocessing
        _POOL_STATE['pc_root'] = pc_root
        _POOL_STATE['placements'] = placements
        with multiprocessing.get_context('fork').Pool(jobs) as pool:
            for res, st in pool.imap(_pool_task, plan, chunksize=1):
                if stats is not None:
                    stats.update(st)
                for e in res:
                    yield e
    else:
        for packdir, area, items in plan:
            for e in convert_area(pc_root, placements, packdir, area, items, stats):
                yield e


def build_model_archive(pc_root, archive, placements, jobs=1, only_keys=None, stats=None, extra=(), variants=True):
    """bytes of the rebuilt ``<archive>.aar`` (a scenery model archive) from a PlacementIndex; ``extra`` = more
    (kind, id, name, bytes) entries (the rail / alias entries of ``models_extra``); ``variants`` adds the signal head variants the
    original asks for (``models_reach.sig_variants``: ``token + 8 * animNo`` of the heads of the line's stage list, copies of the base head)"""
    try:
        from . import libaar
        from . import models_reach as RE
    except ImportError:
        import libaar
        import models_reach as RE
    entries = []
    flags = 0xc0 if libaar.is_model_archive(archive + '.aar') else 0x80
    seen = set()
    base_entries = list(model_entries(pc_root, archive, placements, jobs, only_keys, stats))
    vent = RE.variant_entries(base_entries + list(extra), RE.sig_variants(pc_root, archive), taken=[e[1] for e in base_entries]) \
        if variants and only_keys is None else []
    if stats is not None:
        stats['signal head variants'] += len(vent) // 2
    for kind, eid, nm, data in base_entries + vent + list(extra):
        if eid in seen:
            continue
        seen.add(eid)
        wrap = libaar.default_wrap(archive + '.aar', nm)
        entries.append(libaar.AarEntry.from_data(eid, nm, data, wrap=wrap, flags=flags))
    a = libaar.Aar(entries, whole_allz=False, hi_flag=0x80000000 if flags == 0xc0 else 0)
    a.sort()
    return libaar.build_aar(a)
