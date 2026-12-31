"""Entries of the scenery model archives that are not in the oki token tables (module W1-B).

``<Line>Model.aar`` holds, besides the models of the oki catalog (``models_lines``), entries that the original's
token tables do not index: the rail models ``RL<nn><A-D>00`` (every line), signal head variants, shared
platform / wall / sign models, extra meshes of multi-mesh models and a large set of models that the PS2 area packs
do not contain at all.  Where the PC release has a source for such an entry it is converted with the same laws as the
oki models (``models_lines.convert_model``); this module finds that source.

Rail models (RL), measured on all five line archives:

* source = ``map.dat`` entry [2] of the line's D pack (``_RailModelDatTag``, decoded with ``models_ps2.decode_record``):
  ``ModelWork[4 * type + lod]``, lod 0..3 = A..D; their textures are ``map.dat`` entry [1] (``_TextureWork``), images that
  also occur in the line's ``sectxmNN.dat`` and are therefore placed by module B (looked up by decoded image id).
* ARM names ``RL<nn><A-D>00_0.ams`` / ``RL<nn><A-D>00.aod``; the ARM type number ``nn`` is the tool's own numbering of the
  rail models (not the ModelWork index): ``RAIL_TYPES`` lists, per archive, the type numbers that exist in the ARM
  and the ModelWork type each one is converted from (``None`` = the ARM has the type, the PC release has no such
  record).  Alignment found by monotone matching of geometry (triangle / vertex counts, bounding box) and texture planes
  of all 124 (115) rail entries against the 120 (108) ModelWork records.
* ids: ``0x44000000 | base | 8 * (4 * rank + lod)``, ``rank`` = position of the type number in the sorted list of the archive's
  type numbers, ``base`` per archive (``RAIL_BASE``: the ARM tool numbers each name list as one group, ids are
  group << 16 | 8 * rank in strcmp order of the upper-cased names: measured on all 15 groups of the five archives).
"""

import glob
import hashlib
import json
import os
import re

try:
    from . import models_alms as MA
    from . import models_areas as AR
    from . import models_cars as C
    from . import models_geom as G
    from . import models_lines as L
    from . import models_ps2 as P
except ImportError:
    import models_alms as MA
    import models_areas as AR
    import models_cars as C
    import models_geom as G
    import models_lines as L
    import models_ps2 as P

LINE_PACK = {'YamanoteAModel': 'yamanoteA_D', 'YamanoteBModel': 'yamanoteB_D', 'ChuoModel': 'chuoA_D',
             'OsakaModel': 'osakaA_D', 'TokaidoModel': 'tokaido_D', 'JoinModel': 'join'}

# PROVENANCE of LINE_PACK / RAIL_BASE / RAIL_TYPES / RAIL_DUPLICATES: names and keys of the RL entries are read from the ARM line archives' directories
# (group 0x17 / 0x25 / 0x33 / 0x46 / 0x82, key = base + 8 * (4 * rank + lod)); the type alignment with map.dat[2] ModelWork records was found by
# comparing geometry and texture planes of every entry (ARM files as the dev-time oracle). Small metadata tables, no asset bytes.
RAIL_BASE = {'YamanoteAModel': 0x170000, 'YamanoteBModel': 0x170000, 'ChuoModel': 0x250000,
             'OsakaModel': 0x330000, 'TokaidoModel': 0x460000, 'JoinModel': 0x820000}

_YAM = [(t, t) for t in range(28)] + [(29, 28), (30, 29), (31, None)]
RAIL_TYPES = {
    'YamanoteAModel': _YAM,
    'YamanoteBModel': _YAM,
    'OsakaModel': _YAM,
    'JoinModel': _YAM,       # join/map.dat[2] has the same 30 types; ARM RL00..27, 29, 30, 31 at key 0x820000 + 8 * (4 * rank + lod)
    # Chuo: ModelWork has 27 types (108 records); the ARM has RL29 without a PC record
    'ChuoModel': [(t, t) for t in range(27)] + [(29, None)],
    # Tokaido: 31 ARM types (RL00..RL30), 30 ModelWork types: RL13 has no record of its own (its geometry equals other types)
    'TokaidoModel': [(t, t) for t in range(13)] + [(13, None)] + [(t, t - 1) for t in range(14, 31)],
}


# the ARM lists a few D-lod rail models a second time in the wall group (key >> 16 == 0x27) of Chuo: (key, type, lod)
RAIL_DUPLICATES = {'ChuoModel': [(0x270588, 9, 3), (0x270590, 10, 3)]}


def rail_key(archive, type_number, lod):
    """resource key (low 24 bits of the ams / aod id) of rail model RL<type_number><lod>00"""
    types = [t for t, m in RAIL_TYPES[archive]]
    return RAIL_BASE[archive] + 8 * (4 * types.index(type_number) + lod)


def rail_name(type_number, lod):
    return 'RL%02d%s00' % (type_number, 'ABCD'[lod])


# ---------------------------------------------------------------------------
# texture lookup by decoded image id (module B's placement maps)
# ---------------------------------------------------------------------------
def image_id(rgba_gs):
    """module B's image id: md5 of the decoded PS2 RGBA bytes, first 16 hex digits"""
    return hashlib.md5(rgba_gs.tobytes()).hexdigest()[:16]


class ImageIndex(object):
    """Placement blocks of a line's map atlas by decoded image id: ``blocks[image id] -> [models_lines.TexBlock]``
    (reads the same ``<Line>Texture<D|N><k>.json`` files as ``models_lines.PlacementIndex``)."""

    def __init__(self, placement_dir, archive, variant='D'):
        prefix = L.ARCHIVE_TEXTURE_PREFIX[archive]
        self.blocks = {}
        pat = re.compile(r'Texture%s(\d+)\.json$' % variant)
        files = sorted((int(pat.search(f).group(1)), f)
                       for f in glob.glob(os.path.join(placement_dir, '%sTexture%s*.json' % (prefix, variant))) if pat.search(f))
        if not files:
            raise IOError('no placement maps %sTexture%s<k>.json in %s' % (prefix, variant, placement_dir))
        for fi, (_, path) in enumerate(files):
            with open(path) as f:
                pl = json.load(f)
            plane = pl['planes'][0]
            for t in pl['textures']:
                if t.get('status') == 'cell':                       # module MA: cells of images no model names are never a uv target
                    continue
                tb = L.TexBlock(fi, plane['entry_id'] & 0xffffff, t, plane['width'], plane['height'])
                lst = self.blocks.setdefault(t['image'], [])
                if all(b.key() != tb.key() for b in lst):
                    lst.append(tb)

    def resolver(self, tex_images, chooser=None):
        """resolver object for ``models_lines.convert_model`` (``candidates(tx)`` / ``choose(tx, ext, used_planes)``);
        tex_images = {texture index: image id}; chooser(candidates, extent) picks the block of an image
        (default ``choose_first``)"""
        return _ImageResolver(self.blocks, tex_images, chooser or choose_first)


class _ImageResolver(object):
    def __init__(self, blocks, tex_images, chooser):
        self.blocks = blocks
        self.tex_images = tex_images
        self.chooser = chooser
        ids = [b.plane_id for lst in blocks.values() for b in lst[:1]]
        self.fallback_id = min(ids) if ids else 0

    def candidates(self, tx):
        iid = self.tex_images.get(tx)
        return self.blocks.get(iid) or [] if iid else []

    def choose(self, tx, ext, used_planes=()):
        cands = self.candidates(tx)
        return self.chooser(cands, ext) if cands else None

    __call__ = choose


def choose_first(cands, ext_tile):
    """block of an image that serves a uv extent: among the blocks that cover it the one in the LOWEST plane (then
    lowest y, x); nothing covers it: the largest lattice.  Measured on the rail models (the same images sit in several
    planes): 464 of 480 rail models with the ARM's planes and uv (smallest covering block, ``models_lines.choose_block``:
    372; largest: 392)."""
    tw, th = cands[0].tile_w, cands[0].tile_h
    ext = (ext_tile[0] * tw, ext_tile[1] * th, ext_tile[2] * tw, ext_tile[3] * th)
    cov = [b for b in cands if b.covers(ext)]
    if cov:
        return min(cov, key=lambda b: (b.late, b.plane, b.y, b.x))
    return max(cands, key=lambda b: (not b.late, b.w * b.h, -b.plane, -b.y, -b.x))


def _read(path):
    with open(path, 'rb') as f:
        return f.read()


def txm_image_ids(buf):
    """{index: image id} of every TXM of a DAT pack (needs numpy through ``aar.textures``)"""
    try:
        from . import textures as T
    except ImportError:
        import textures as T
    return dict((i, image_id(T.decode_txm(buf, o)[1])) for i, (o, s) in enumerate(T.dat_entries(buf)))


def area_tex_images(pc_root, pack, area):
    """{texture index: image id} of ``cddata/mapdata/<pack>/sectxmNN.dat``"""
    return txm_image_ids(_read(os.path.join(pc_root, 'cddata', 'mapdata', pack, 'sectxm%02d.dat' % area)))


def map_dat(pc_root, pack):
    """the 8 logical entries of ``cddata/mapdata/<pack>/map.dat``"""
    return P.dat_split(_read(os.path.join(pc_root, 'cddata', 'mapdata', pack, 'map.dat')))


# ---------------------------------------------------------------------------
# rail models
# ---------------------------------------------------------------------------
def rail_entries(pc_root, archive, images, log=None):
    """Yield (kind, id, entry name, bytes) of every rail model of a line archive that has a PC source.

    images  ImageIndex of the archive's map atlas.  Types without a ModelWork record (``RAIL_TYPES`` None) are skipped
            (see the module docstring); the ids of the others do not depend on them being skipped."""
    pack = LINE_PACK[archive]
    ents = map_dat(pc_root, pack)
    tex_images = txm_image_ids(ents[1])
    work = P.dat_split(ents[2])
    resolve = images.resolver(tex_images)
    for tnum, mtype in RAIL_TYPES[archive]:
        if mtype is None:
            continue
        for lod in range(4):
            i = 4 * mtype + lod
            if i >= len(work):
                continue
            key = rail_key(archive, tnum, lod)
            nm = rail_name(tnum, lod)
            alms = L.convert_model(P.decode_record(work[i]), resolve)
            data = MA.build_alms(alms)
            yield ('ams', 0x44000000 | key, nm + '_0.ams', data)
            yield ('aod', 0x43000000 | key, nm + '.aod', C.build_car_aod(key))
            for dkey, dtype, dlod in RAIL_DUPLICATES.get(archive, []):
                if (dtype, dlod) == (tnum, lod):
                    yield ('ams', 0x44000000 | dkey, nm + '_0.ams', data)
                    yield ('aod', 0x43000000 | dkey, nm + '.aod', C.build_car_aod(dkey))


# ---------------------------------------------------------------------------
# geometry fingerprints and the pool of every PDB record of the PC release
# ---------------------------------------------------------------------------
def _f32(x):
    import struct
    return struct.unpack('<f', struct.pack('<f', x))[0]


def record_fingerprint(pr):
    """(triangles, unique positions, (lo xyz), (hi xyz)) of a decoded PdbRecord, positions divided by 1.005 (the ARM law)"""
    pts = set()
    tri = 0
    lo = [1e30] * 3
    hi = [-1e30] * 3
    for ps in pr.passes:
        for pk in ps.packets:
            try:
                tris = G.packet_triangles(pk)
            except ValueError:
                continue
            tri += len(tris)
            for i in set(v for t in tris for v in t):
                p = tuple(_f32(_f32(c) / _f32(G.POS_DIV)) for c in pk.pos[i])
                pts.add(tuple(round(c, 3) for c in p))
                for k in range(3):
                    lo[k] = min(lo[k], p[k])
                    hi[k] = max(hi[k], p[k])
    return (tri, len(pts), tuple(round(x, 3) for x in lo), tuple(round(x, 3) for x in hi))


def alms_fingerprint(m):
    """the same fingerprint of a parsed ``libalms.AlmsModel`` (dequantised positions)"""
    import struct
    lit = struct.unpack('<f', struct.pack('<I', 0x38000100))[0]
    s = _f32(_f32(m.sphere[3]) * lit)
    cx, cy, cz = m.sphere[:3]
    pts = set()
    tri = 0
    lo = [1e30] * 3
    hi = [-1e30] * 3
    for b in m.blocks:
        tri += len(b.index) // 3
        for i in set(b.index):
            p = (b.pos[i][0] * s + cx, b.pos[i][1] * s + cy, b.pos[i][2] * s + cz)
            pts.add(tuple(round(c, 3) for c in p))
            for k in range(3):
                lo[k] = min(lo[k], p[k])
                hi[k] = max(hi[k], p[k])
    return (tri, len(pts), tuple(round(x, 3) for x in lo), tuple(round(x, 3) for x in hi))


def fingerprints_match(a, b, tol=0.004):
    return (a[0] == b[0] and a[1] == b[1] and all(abs(a[2][k] - b[2][k]) < tol and abs(a[3][k] - b[3][k]) < tol for k in range(3)))


POOL_PACKS = ['yamanoteA_D', 'yamanoteB_D', 'chuoA_D', 'osakaA_D', 'osakaB_D', 'tokaido_D', 'join']


class PdbPool(object):
    """Fingerprint index of every PDB record of the area packs (``areapacNN.dat`` entry [1]) and of the rail model
    directories (``map.dat`` entry [2]) of the D packs: ``by_shape[(triangles, positions)] -> [(loc, lo, hi)]`` with
    ``loc = ('areapac', pack, area, slot)`` or ``('mapdat', pack, 0, index)``.  Building it decodes ~121,000 records
    (a few minutes); ``cache`` (a file path) keeps the result between runs."""

    def __init__(self, pc_root, packs=None, cache=None):
        import pickle
        self.pc_root = pc_root
        self.by_shape = {}
        if cache and os.path.exists(cache):
            with open(cache, 'rb') as f:
                self.by_shape = pickle.load(f)
            return
        for pack in (packs or POOL_PACKS):
            d = os.path.join(pc_root, 'cddata', 'mapdata', pack)
            for i, rec in enumerate(P.dat_split(map_dat(pc_root, pack)[2])):
                self._add(('mapdat', pack, 0, i), rec)
            for fn in sorted(os.listdir(d)):
                if fn.startswith('areapac') and fn.endswith('.dat'):
                    area = int(fn[7:-4])
                    for i, rec in enumerate(P.dat_split(P.dat_split(_read(os.path.join(d, fn)))[1])):
                        self._add(('areapac', pack, area, i), rec)
        if cache:
            with open(cache, 'wb') as f:
                pickle.dump(self.by_shape, f)

    def _add(self, loc, rec):
        try:
            fp = record_fingerprint(P.decode_record(rec))
        except Exception:
            return
        if fp[0]:
            self.by_shape.setdefault((fp[0], fp[1]), []).append((loc, fp[2], fp[3]))

    def find(self, fp):
        """locations whose record has the fingerprint ``fp`` (triangle / position counts equal, bounding box within 4 mm)"""
        return [loc for loc, lo, hi in self.by_shape.get((fp[0], fp[1]), []) if fingerprints_match(fp, (fp[0], fp[1], lo, hi))]


def source_record(pc_root, loc):
    """(record bytes, {texture index: image id}) of a pool location"""
    kind, pack, area, idx = loc
    if kind == 'mapdat':
        ents = map_dat(pc_root, pack)
        return P.dat_split(ents[2])[idx], txm_image_ids(ents[1])
    d = os.path.join(pc_root, 'cddata', 'mapdata', pack)
    recs = P.dat_split(P.dat_split(_read(os.path.join(d, 'areapac%02d.dat' % area)))[1])
    return recs[idx], area_tex_images(pc_root, pack, area)


def convert_source(pc_root, loc, images, chooser=None):
    """ALMS bytes of the PDB record at pool location ``loc``, textures placed through the ImageIndex ``images``"""
    rec, tex_images = source_record(pc_root, loc)
    return MA.build_alms(L.convert_model(P.decode_record(rec), images.resolver(tex_images, chooser)))


def empty_record_entries(pc_root, archive, images, log=None):
    """Yield (kind, id, entry name, bytes) for the oki tokens whose own PS2 record has no geometry (Osaka a0sig31 / 41 / 51 / c1 /
    s31 / s41 / sc1: 176 byte records without packets; the ARM has meshes for them and no ALMS of the corpus has zero blocks): the
    record of the SAME NAME in another pack (the signal heads of the Chuo pack; first non-empty one in POOL_PACKS order, lowest area
    first), converted with the textures placed through ``images`` (the image ids bridge the packs)."""
    own = []
    for pack, table in AR.ARCHIVE_PACKS[archive]:
        for area, toks in enumerate(AR.oki_tokens(table)):
            recs = AR.area_records(pc_root, pack, area)
            names = AR.local_names(pc_root, pack, area)
            for slot, t in enumerate(toks):
                if t & 0xffffff and slot < len(recs):
                    pr = P.decode_record(recs[slot])
                    if not any(ps.packets for ps in pr.passes):
                        own.append((t & 0xffffff, names.get(slot, '').lower()))
    if not own:
        return
    wanted = set(n for _, n in own if n)
    found = {}
    for pack in POOL_PACKS:
        d = os.path.join(pc_root, 'cddata', 'mapdata', pack)
        n_areas = len([f for f in os.listdir(d) if f.startswith('areapac')])
        for area in range(n_areas):
            names = AR.local_names(pc_root, pack, area)
            todo = [(i, nm.lower()) for i, nm in names.items() if nm.lower() in wanted and nm.lower() not in found]
            if not todo:
                continue
            recs = AR.area_records(pc_root, pack, area)
            for i, nm in todo:
                if i < len(recs) and any(ps.packets for ps in P.decode_record(recs[i]).passes):
                    found[nm] = ('areapac', pack, area, i)
    seen = set()
    for key, nm in own:
        if key in seen or nm not in found:
            continue
        seen.add(key)
        data = convert_source(pc_root, found[nm], images)
        yield ('ams', 0x44000000 | key, nm + '_0.ams', data)
        yield ('aod', 0x43000000 | key, nm + '.aod', C.build_car_aod(key))


# ---------------------------------------------------------------------------
# the other ARM-only entries: found by geometry (dev time, needs the ARM entry), converted from the PC record
# ---------------------------------------------------------------------------
_VERDICT_RANK = {'byte-identical': 3, 'full': 2, 'geometry': 1, 'differs': 0}


def _rank(r):
    return (_VERDICT_RANK[r['verdict']], r['uv_exact'] - 2 * r['unmatched'])


def find_sources(pc_root, entries, pool, images, local_names=None, max_candidates=24, mypack=None, log=None):
    """Source table of ARM-only entries (the development-time oracle: the ARM entry supplies the fingerprint and the
    final choice among candidates).

    entries       iterable of (key, entry name, ams bytes) of the ARM entries to explain
    pool          PdbPool;  images  ImageIndex of the archive's map atlas
    local_names   {pool location: lower-case localmod name} (candidates whose name equals the entry's stem come first)
    Returns rows ``{key, name, ncand, verdict, src, structure, name_equal, default_verdict}`` where ``src`` is the pool
    location (list) of the candidate whose conversion agrees best with the ARM entry (``models_verify.compare_models``),
    ``verdict`` the level reached ('no PC source' when no record has the entry's geometry), and ``default_verdict`` the
    level of the first candidate in the preference order (name equal, same pack, lowest area): what an ARM-free
    choice would give."""
    try:
        from . import libalms
        from . import models_verify as V
    except ImportError:
        import libalms
        import models_verify as V
    rows = []
    local_names = local_names or {}
    for key, name, data in entries:
        fp = alms_fingerprint(libalms.parse_alms(data))
        stem = re.sub(r'_\d+\.ams$', '', name).lower()
        locs = pool.find(fp)
        locs.sort(key=lambda loc: (0 if local_names.get(loc) == stem else 1, 0 if loc[1] == mypack else 1, loc[2], loc[3]))
        row = {'key': key, 'name': name, 'ncand': len(locs)}
        best = None
        for n, loc in enumerate(locs[:max_candidates]):
            try:
                r = V.compare_models(convert_source(pc_root, loc, images), data)
            except Exception:
                continue
            if n == 0:
                row['default_verdict'] = r['verdict']
            if best is None or _rank(r) > _rank(best[1]):
                best = (loc, r)
            if r['verdict'] in ('byte-identical', 'full'):
                break
        if best:
            row.update(src=list(best[0]), verdict=best[1]['verdict'], structure=bool(best[1]['structure']),
                       name_equal=local_names.get(best[0]) == stem)
        else:
            row['verdict'] = 'no PC source' if not locs else 'no convertible source'
        rows.append(row)
        if log:
            log(row)
    return rows


def alias_entries(pc_root, rows, images, chooser=None):
    """Yield (kind, id, entry name, bytes) for the rows of a source table that have a ``src`` (see ``find_sources``).
    An ``_0`` mesh also gets its 84 byte single-mesh definition; extra meshes (``_1`` ...) belong to the multi-mesh
    definition of their parent and have none here."""
    for r in rows:
        if not r.get('src'):
            continue
        key = r['key']
        yield ('ams', 0x44000000 | key, r['name'], convert_source(pc_root, tuple(r['src']), images, chooser))
        m = re.match(r'(.*)_0\.ams$', r['name'])
        if m:
            yield ('aod', 0x43000000 | key, m.group(1) + '.aod', C.build_car_aod(key))


# ---------------------------------------------------------------------------
# command line
# ---------------------------------------------------------------------------
def _summarise(entries, arm, verify):
    """counters of the generated (kind, id, name, bytes) entries against the ARM archive's entries"""
    from collections import Counter
    c = Counter()
    for kind, eid, nm, data in entries:
        e = arm.by_id(eid) if arm is not None else None
        c[kind + ' generated'] += 1
        if e is None:
            c[kind + ' id not in the ARM'] += 1
            continue
        c[kind + ' name equal'] += e.name == nm
        if kind == 'aod':
            c['aod identical'] += e.data == data
        else:
            r = verify.compare_models(data, e.data)
            c['ams ' + r['verdict']] += 1
            c['ams structure-identical'] += bool(r['structure'])
    return c


def main(argv=None):
    import argparse
    import sys
    try:
        from . import libaar
        from . import models_verify as V
    except ImportError:
        import libaar
        import models_verify as V
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('what', choices=['rails', 'find', 'aliases'])
    ap.add_argument('--pc-root', required=True)
    ap.add_argument('--placement-dir', required=True)
    ap.add_argument('--archive', required=True, choices=sorted(LINE_PACK))
    ap.add_argument('--table', help='source table (json); written by `find`, read by `aliases`')
    ap.add_argument('--arm-data', help='ARM Data directory (find: fingerprints; others: --verify-against)')
    ap.add_argument('--verify-against', help='ARM Data directory: compare the generated entries')
    ap.add_argument('--pool-cache', help='pickle cache of the PDB record pool')
    a = ap.parse_args(argv)
    images = ImageIndex(a.placement_dir, a.archive, 'D')
    arm = None
    arm_dir = a.verify_against or a.arm_data
    if arm_dir:
        with open(os.path.join(arm_dir, a.archive + '.aar'), 'rb') as f:
            arm = libaar.parse_aar(f.read())
    if a.what == 'rails':
        c = _summarise(rail_entries(a.pc_root, a.archive, images), arm, V)
        print(a.archive, dict(c))
        return 0
    if a.what == 'find':
        if arm is None:
            ap.error('find needs --arm-data')
        pool = PdbPool(a.pc_root, cache=a.pool_cache)
        own = set()
        for pd, tb in AR.ARCHIVE_PACKS[a.archive]:
            for ar in AR.oki_tokens(tb):
                own.update(t & 0xffffff for t in ar)
        names = {}
        for pack in POOL_PACKS:
            d = os.path.join(a.pc_root, 'cddata', 'mapdata', pack)
            for area in range(len([f for f in os.listdir(d) if f.startswith('areapac')])):
                for idx, nm in AR.local_names(a.pc_root, pack, area).items():
                    names[('areapac', pack, area, idx)] = nm.lower()
        todo = [(e.id & 0xffffff, e.name, e.data) for e in arm.entries
                if (e.id >> 24) == 0x44 and (e.id & 0xffffff) not in own and not re.match(r'RL\d\d[A-D]00_0\.ams$', e.name)]
        rows = find_sources(a.pc_root, todo, pool, images, names, mypack=LINE_PACK[a.archive])
        with open(a.table, 'w') as f:
            json.dump({'archive': a.archive, 'rows': rows}, f)
        from collections import Counter
        print(a.archive, dict(Counter(r['verdict'] for r in rows)))
        return 0
    with open(a.table) as f:
        rows = json.load(f)['rows']
    print(a.archive, dict(_summarise(alias_entries(a.pc_root, rows, images), arm, V)))
    return 0


if __name__ == '__main__':
    import sys
    sys.exit(main())
