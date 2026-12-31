"""Train car archives (aar.section: 93 `<Car>.aar`) rebuilt from the PC release's PS2 train packs (module C).

Source: ``cddata/trm/<Car>.dat`` (the PS2 PDB car records; ``trm2`` holds the night variant of the same
geometry).  Root DAT: [0] the 50-texture TXM directory, [1..n] a DAT of PDB records each (one record per
car part; the slot count of the ARM archive = the number of root entries after [0]).

ARM archive (``Data/<Car>.aar``): per part an ``.ams`` (ALMS v10, ONE mesh block, one material per PS2
texture binding group, every material identical) and an ``.aod`` (84 byte object definition whose only
variable is the mesh id).  Ids (measured on all 93 archives): ``0x44000000 | key`` (ams) / ``0x43000000 | key``
(aod) with ``key = 0x600000 + 0x200 * rank + 0x40 * slot + 2 * part`` where ``rank`` is the position of the
archive's name in the sorted list of the 93 names (Chu02_2 = 0 ... Yam46_2 = 92), ``slot`` the root entry
(0 = first record DAT) and ``part`` the record index.  The textures of a car are the single atlas entry
``0x40000000 | (0x600000 + 0x200 * rank)`` of ``<Car>TexD.aar`` / ``<Car>TexN.aar`` (module B); every material
texture id is ``0x600000 + 0x200 * rank``.

The part names (B, BN, Bre, Bsh, Bsp, FB0, FB1, FF0, FF1, LB, LF, MB, MF, ZZ00, ...) are the authoring file names of
the source models and are not stored in the PC data: ``default_part_names`` gives the standard sequence by
record count (right for ~70 % of the slots); entry names only matter to name lookups, the engine finds the
models by id.
"""

import math
import os
import re
import struct

try:
    from . import models_alms as MA
    from . import models_geom as G
    from . import models_ps2 as P
except ImportError:      # run as plain modules (dev / tests)
    import models_alms as MA
    import models_geom as G
    import models_ps2 as P

CAR_KEY_BASE = 0x600000

# standard part name sequences by number of records in a slot (most frequent in the ARM archives)
_STD_NAMES = {
    2: ['B', 'Bsh'],
    3: ['B', 'Bsh', 'Bsp'],
    5: ['B', 'BN', 'Bre', 'Bsh', 'Bsp'],
    7: ['B', 'BN', 'Bre', 'Bsh', 'Bsp', 'ZZ00', 'ZZ01'],
    9: ['B', 'BN', 'Bre', 'Bsh', 'Bsp', 'ZZ00', 'ZZ01', 'ZZ02', 'ZZ03'],
    13: ['B', 'BN', 'Bre', 'Bsh', 'Bsp', 'FB0', 'FB1', 'FF0', 'FF1', 'LB', 'LF', 'MB', 'MF'],
    15: ['B', 'BN', 'Bre', 'Bsh', 'Bsp', 'FB0', 'FB1', 'FF0', 'FF1', 'LB', 'LF', 'MB', 'MF', 'ZZ00', 'ZZ01'],
}


# Archives whose ARM slot numbers start at 1 instead of 0 (ids = base + 0x40 * (entry index) ...): measured on the ARM
# archives; the ELF's trainmdl rows (train_tables.h, `aux`) say 0-based slots for them, the PC root entry order is the same.
# Chu29_1b additionally carries four dead 9-record slots (S03..S06: no trainmdl row uses aux > 1) that are not in the PC file.
SLOT_ORIGIN = {'Chu29_1b': 1, 'Tok32_1_1b': 1}


def default_part_names(n):
    if n in _STD_NAMES:
        return list(_STD_NAMES[n])
    base = _STD_NAMES[15] if n > 13 else _STD_NAMES[13]
    names = list(base[:min(n, len(base))])
    k = 0
    while len(names) < n:
        names.append('ZZ%02d' % k)
        k += 1
    return names


def infer_part_names(vcounts):
    """Part names of one car slot from the vertex counts of its PS2 records (the names are authoring file names and are not in
    the PC data; the reimplementation's car loader selects parts by name: B / BN / Bre / Bsh / Bsp body, FB* / FF* light slots,
    LB LF MB MF lamp bodies, ZZ00 the sign decal, see train_model.h trainCarAmsPartDrawFlags).

    Layout of the ARM slots (measured on all 490 slots): the five body parts B BN Bre Bsh Bsp, then for the end cars a lamp
    group  FB0 FB1 (12 vertices each) FF0 FF1 [FF2 ...] (16) [L] LB LF MB MF  (MB / MF are the last equal pair of <= 8
    vertices), then the remaining records are the sign decals ZZ00 ZZ01 ...  Without the lamp group every record after the
    body parts is a ZZ decal.  By record count alone only 70 % of the names come out right; with these vertex counts 92 %
    (the rest: archives with authored odd names such as ZZA / ZZA2 / fb00 and a few lamp group shapes)."""
    n = len(vcounts)
    small = {2: ['B', 'Bsh'], 3: ['B', 'Bsh', 'Bsp'], 4: ['B', 'BN', 'Bre', 'Bsp']}
    if n in small:
        return list(small[n])
    names = ['B', 'BN', 'Bre', 'Bsh', 'Bsp'][:n]
    r = list(vcounts[5:])
    if len(r) >= 8 and r[0] == 12 and r[1] == 12:
        end = None
        for strict in (True, False):       # LB / LF normally have equal counts; a few archives author unequal ones
            for j in range(6, len(r) - 1):
                if r[j] == r[j + 1] and r[j] <= 8 and (not strict or r[j - 1] == r[j - 2]):
                    end = j
                    break
            if end is not None:
                break
        if end is not None:
            lb = end - 2
            has_l = r[lb - 1] not in (12, 16)
            nff = lb - (1 if has_l else 0) - 2
            names += ['FB0', 'FB1'] + ['FF%d' % i for i in range(nff)] + (['L'] if has_l else []) \
                + ['LB', 'LF', 'MB', 'MF'] + ['ZZ%02d' % i for i in range(len(r) - (end + 2))]
            return names
    return names + ['ZZ%02d' % i for i in range(len(r))]


_NAMES_WARNED = False


def car_part_names(archive, slot, decoded):
    """names of the records of one slot: from the original's link tables (models_carnames: the part kinds follow the car type's table and bank
    counts, 97 % of the names, 100 % with the authored spellings) when the repository's train_tables.h is reachable and a trainmdl row fits the
    record count, else `infer_part_names` from the vertex counts"""
    try:
        try:
            from . import models_carnames as N
        except ImportError:
            import models_carnames as N
        names = N.slot_names(archive, slot, len(decoded))
        if names is not None:
            return N.apply_spelling(archive, slot, names)
    except (IOError, OSError) as ex:
        global _NAMES_WARNED
        if not _NAMES_WARNED:
            _NAMES_WARNED = True
            import warnings
            warnings.warn('car part names: src/assets/train_tables.h is not reachable (%s): the names fall back to infer_part_names (95 %% of the '
                          'names, the sign parts of some slots wrong: dgf_train_sign_test needs the table rule)' % ex)
    except (ValueError, AttributeError, KeyError, IndexError):
        pass
    return infer_part_names([sum(pk.n for ps in pr.passes for pk in ps.packets) for pr in decoded])


def stem_of(archive, slot, part):
    try:
        try:
            from . import models_carnames as N
        except ImportError:
            import models_carnames as N
        return N.entry_stem(archive, slot, part)
    except Exception:
        return '%sS%02d' % (archive, slot)


def car_rank(name, all_names):
    return sorted(all_names).index(name)


def car_key_base(rank):
    return CAR_KEY_BASE + 0x200 * rank


def part_key(rank, slot, part):
    return car_key_base(rank) + 0x40 * slot + 2 * part


# ---------------------------------------------------------------------------
# ALOD (84 bytes): fixed template, the mesh id is the only variable
# ---------------------------------------------------------------------------
_ALOD_TEMPLATE_HEAD = bytes.fromhex(
    '414c4f44020002020000000000000000'    # 'ALOD' 02 00 02 02 + 8 zero bytes
    '2c0038001800' '2500'                  # property table: 0x2c, 0x38, 0x18, 0x25
    '506172656e744e6f64654944' '00'        # 'ParentNodeID\0'
    '4d6573684944' '00'                    # 'MeshID\0'
    '01000000'                             # one object
    '4e442020' '00000000' '02000000'       # 'ND  ' 0 2
    '4d442020' '02000000'                  # 'MD  ' 2
    '12001600' '00010100')                 # value offsets 0x12, 0x16, flags 00 01 01 00


def build_car_aod(mesh_key):
    """84 byte object definition of a car part whose mesh is the ams entry `0x44000000 | mesh_key`"""
    b = bytearray(_ALOD_TEMPLATE_HEAD)
    b += struct.pack('<H', 0)            # ParentNodeID value (0)
    b += struct.pack('<I', mesh_key)     # MeshID
    b += struct.pack('<H', 0)
    return bytes(b)


# ---------------------------------------------------------------------------
# atlas placement of the PS2 textures (module B's placement maps) and the polygon -> block choice
# ---------------------------------------------------------------------------
def _fits(e0, e1, b0, b1, tile, eps):
    """does the texel interval [e0, e1] lie, after a shift by whole tiles, inside the lattice window [b0, b1]"""
    n = int(math.ceil((b0 - e0 - eps) / tile))
    return e1 + n * tile <= b1 + eps


class CarBlock(object):
    """one atlas block of a PS2 texture: the placement record's (x, y, w, h, tile size, src_rect phase)"""
    __slots__ = ('x', 'y', 'w', 'h', 'tile_w', 'tile_h', 'u0', 'v0', 'u1', 'v1', 'pw', 'ph', 'status')

    def __init__(self, rec, pw, ph, phase=True):
        self.x, self.y, self.w, self.h = rec['x'], rec['y'], rec['w'], rec['h']
        self.tile_w, self.tile_h = rec['tile_w'], rec['tile_h']
        sr = rec.get('src_rect') or [0, 0, self.w, self.h]
        self.u0, self.v0, self.u1, self.v1 = (sr if phase else [0, 0, sr[2], sr[3]])
        self.pw, self.ph = pw, ph
        self.status = rec.get('status', '')

    def covers(self, eu0, eu1, ev0, ev1, eps=0.5):
        """extents in tile units (after the polygon's fold); a lattice that starts with a partial tile covers [u0, u1) and every
        whole-tile shift of it"""
        return (_fits(eu0 * self.tile_w, eu1 * self.tile_w, self.u0, self.u1, self.tile_w, eps) and
                _fits(ev0 * self.tile_h, ev1 * self.tile_h, self.v0, self.v1, self.tile_h, eps))

    def area(self):
        return self.w * self.h

    def uv(self, u, v, fu=0.0, fv=0.0):
        """s16 atlas uv; (u, v) = PS2 uv after the polygon's fold (1/4096 of a tile), (fu, fv) the position of the source value inside
        its PS2 step (models_geom.short_decimal_offset)"""
        au = (self.x - self.u0 + (u + fu) / 4096.0 * self.tile_w) / self.pw
        av = (self.y - self.v0 + (v + fv) / 4096.0 * self.tile_h) / self.ph
        return (max(-32768, min(32767, int(math.floor(au * 4096.0 + 0.5)))),
                max(-32768, min(32767, int(math.floor(av * 4096.0 + 0.5)))))


class CarPlacement(dict):
    """The placement of one car atlas as the uv converter uses it.

    As a dict it is the legacy {txm index: models_geom.UvMap} (the LAST record of every image, kept for old callers / tests); the
    converter itself calls `choose(tx, extent)`: every PS2 texture has a LIST of blocks (the records of its image; an image that is
    placed several times, as a lattice and as crops, has several), and a polygon takes the one that covers its folded uv extent.
    `tx_blocks` (optional key of the placement map written by `models_carfit`): per texture the records the ARM's own models use, in
    preference order; without it the records of the image are the candidates."""

    def __init__(self, placement, phase=True, rule=None):
        dict.__init__(self)
        pl = placement
        self.pw, self.ph = pl['planes'][0]['width'], pl['planes'][0]['height']
        self.rule = rule or CHOOSE_RULE
        recs = pl['textures']
        blocks = [CarBlock(t, self.pw, self.ph, phase) for t in recs]
        by_image = {}
        for i, t in enumerate(recs):
            if t.get('image'):
                by_image.setdefault(t['image'], []).append(i)
            u0, v0 = (t['src_rect'][0], t['src_rect'][1]) if (phase and t.get('src_rect')) else (0, 0)
            self[t['pc_index']] = G.UvMap.from_placement(t['x'] - u0, t['y'] - v0, t['tile_w'], t['tile_h'], self.pw, self.ph)
        self.cands = {}
        for t in recs:      # a record's own texture index first
            self.cands.setdefault(t['pc_index'], [])
        for i, t in enumerate(recs):
            self.cands[t['pc_index']].append(blocks[i])
        for im in pl.get('images', ()):
            idxs = by_image.get(im.get('id'))
            if not idxs:
                continue
            for ref in im.get('refs', ()):
                tx = int(ref[1] if isinstance(ref, (list, tuple)) else str(ref).rsplit('#', 1)[-1])
                if tx not in self.cands:          # a texture index that decodes to an already placed image uses that image's blocks
                    self.cands[tx] = [blocks[i] for i in idxs]
                    self.setdefault(tx, self[recs[idxs[-1]]['pc_index']])
        self.image_blocks = dict((im_id, [blocks[i] for i in idxs]) for im_id, idxs in by_image.items())      # every record of an image (also an image that this archive's own pack lacks)
        self.source_path = None
        self.image_refs = {}
        for im in pl.get('images', ()):
            refs = [int(str(r).rsplit('#', 1)[-1]) for r in im.get('refs', ())]
            if refs:
                self.image_refs[im['id']] = refs[0]
        self.listed = {}
        tb = pl.get('tx_blocks')
        if tb:
            for tx, lst in tb.items():
                self.cands[int(tx)] = [blocks[i] for i in lst]
                self.listed[int(tx)] = True
        self.flags = pl.get('tx_flags') or {}
        # `uv_exc` (optional, ARM-DERIVED metadata of the completed maps, see models_carcensus.exceptions): {"slot:part": {"poly:instance": [u, v]}}, the
        # ARM's uv of the vertices that no rule of the PC data reproduces
        self.uv_exc = {}
        for k, d in (pl.get('uv_exc') or {}).items():
            sl, pa = k.split(':')
            self.uv_exc[(int(sl), int(pa))] = dict(((int(kk.split(':')[0]), int(kk.split(':')[1])), tuple(v)) for kk, v in d.items())
        self.part_const = set()
        for k, txs in (pl.get('part_const') or {}).items():
            sl, pa = k.split(':')
            for tx in txs:
                self.part_const.add((int(sl), int(pa), int(tx)))

    def choose(self, tx, eu0, ev0, eu1, ev1):
        """block of texture `tx` for a polygon with the folded uv extent (eu0, ev0, eu1, ev1) in tile units; None = unplaced"""
        cands = self.cands.get(tx)
        if not cands:
            return None
        if len(cands) == 1:
            return cands[0]
        rule = self.rule
        if rule == 'auto':          # an explicit per-texture block list (tx_blocks, usage order): its first block; else the largest covering block
            rule = 'listed' if self.listed.get(tx) else 'largest'
        if rule == 'listed':
            return cands[0]
        cov = [b for b in cands if b.covers(eu0, eu1, ev0, ev1)]
        if not cov:
            return max(cands, key=lambda b: (b.area(), -cands.index(b)))
        if rule == 'smallest':
            return min(cov, key=lambda b: (b.area(), cands.index(b)))
        if rule == 'largest':
            return max(cov, key=lambda b: (b.area(), -cands.index(b)))
        return cov[0]


CHOOSE_RULE = 'auto'
MERGE_QUANT = True      # also merge vertices that are equal after the s16 position quantisation
RETARGET_SIGN = True     # sign copies take the first copy's vertices / triangles (retarget_sign_copy)
PLANAR = True           # box-projected uv axes use their exact float source (models_geom.planar_source_offsets)
USE_UV_EXC = True       # apply the optional `uv_exc` table of the placement map (ARM-derived metadata; absent from every PC-only map)
PLANAR_PARTIAL = 0.5    # also use it for the vertices that the projection reproduces in groups that fit at least this fraction (None = off; +32 uv-exact blocks)
KEY_MODE = None        # vertex merge key: None = (position, s8 normal, atlas uv); 'raw' adds the raw PS2 normal and uv
SRC_DIGITS = 2         # models_geom.short_decimal_offset (0 = plain PS2 value, None = f = 0.5 everywhere)


# ---------------------------------------------------------------------------
# part conversion
# ---------------------------------------------------------------------------
class PartResult(object):
    __slots__ = ('alms', 'nverts', 'ntris', 'verts', 'tris')


def convert_part(pr, uvmaps, tex_key, flags=1, part_id=None, packets=None, trace=None):
    """PdbRecord -> Alms (one block).

    pr       models_ps2.PdbRecord
    uvmaps   {txm index: models_geom.UvMap} (the atlas placement of every PS2 texture of the car)
    tex_key  the car's atlas id (low 24 bits, e.g. 0x600200)
    part_id  (slot index, part index) of the record: the placement's `part_const` (parts whose polygons of a texture all sit on the
             block origin in the ARM, an authoring fact) is looked up with it
    packets  None = every packet of the record; a (include, set of packet indices) pair converts only (include=True) or all but
             (include=False) those packets (the second mesh of a split part, see PART_SPLIT)
    """
    # 1. gather polygons (groups of triangles that share the uv wrap) with their vertex attributes
    raw_verts = []          # (pos f64, n16, uv16, tx)
    polys = []              # [[(a, b, c), ...], ...] global vertex ids
    groups = set()
    texset = []
    pkid = -1
    for pa, ps in enumerate(pr.passes):
        for pk in ps.packets:
            pkid += 1
            if packets is not None and ((pkid in packets[1]) != packets[0]):
                continue
            b = G.packet_binding(pk)
            tx = ps.bindings[b][0] if b < len(ps.bindings) else None
            base = len(raw_verts)
            for i in range(pk.n):
                x, y, z = pk.pos[i]
                pos = tuple(G.f32(G.f32(c) / G.f32(G.POS_DIV)) for c in (x, y, z))
                raw_verts.append((pos, pk.nrm[i] if pk.nrm else (0, 0, 4096), pk.uv[i] if pk.uv else (0, 0), tx, pkid))
            for poly in G.packet_polygons(pk):
                polys.append([(base + t[0], base + t[1], base + t[2]) for t in poly])
            groups.add((pa, b))          # one material per (pass, texture binding): 81 % of the ARM material counts (59.8 % with the primitive type in the key)
            if tx is not None and tx not in texset:
                texset.append(tx)
    # box-projected uv (environment layer): the source floats are known from the positions
    planar = {}
    if PLANAR:
        bytx = {}
        for vi, v in enumerate(raw_verts):
            bytx.setdefault(v[3], []).append(vi)
        for tx, idxs in bytx.items():
            for ax in (0, 1):
                fr = G.planar_source_offsets([raw_verts[i][0] for i in idxs], [raw_verts[i][2][ax] for i in idxs],
                                             bbox=[v[0] for v in raw_verts] if PLANAR == 'part' else None, partial=PLANAR_PARTIAL)
                if fr is not None:
                    for i, f in zip(idxs, fr):
                        if f is not None:
                            planar[(i, ax)] = f
    # 2. per-polygon uv wrap + vertex records (first-appearance order, identical vertices merged)
    key2id = {}
    verts = []       # (pos, normal s8, uv)
    new_tris = []
    poly_attr = []          # per polygon: [(position, s8 normal, uv)] of its vertices (retarget_sign_copy)
    legacy = not hasattr(uvmaps, 'choose')
    exc = None
    if USE_UV_EXC and not legacy and part_id is not None and packets is None:
        exc = getattr(uvmaps, 'uv_exc', {}).get(tuple(part_id))
    for pi, poly in enumerate(polys):
        vs = sorted(set(v for t in poly for v in t))
        tx = raw_verts[vs[0]][3]
        us = G.unwrap_s16([raw_verts[v][2][0] for v in vs])      # an s16 value -32768 next to a non-negative one is +8.0 tiles
        ws = G.unwrap_s16([raw_verts[v][2][1] for v in vs])
        ku = G.wrap_shift(us)
        kv = G.wrap_shift(ws)
        puv = dict((v, (us[i], ws[i])) for i, v in enumerate(vs))
        blk = None
        if not legacy:
            blk = uvmaps.choose(tx, (min(us) - ku) / 4096.0, (min(ws) - kv) / 4096.0, (max(us) - ku) / 4096.0, (max(ws) - kv) / 4096.0)
        um = uvmaps.get(tx) if legacy else None
        const = (not legacy) and part_id is not None and (part_id[0], part_id[1], tx) in uvmaps.part_const
        if trace is not None:        # dev-time census (models_carcensus): per polygon the chosen block and the predicted uv of every vertex instance
            trace.append(dict(tx=tx, blk=blk, ku=ku, kv=kv, const=const, vs=vs, puv=puv, pred={}, fu={}, fw={}))
        for (a, b, c) in poly:
            v3 = [raw_verts[a], raw_verts[b], raw_verts[c]]
            fn = G.face_normal(v3[0][0], v3[1][0], v3[2][0])
            ids = []
            for vk, v in zip((a, b, c), v3):
                u, w = puv[vk]
                if blk is not None and const:
                    uv = blk.uv(0, 0)
                elif blk is not None:
                    fu = planar.get((vk, 0))
                    fw = planar.get((vk, 1))
                    if fu is None:
                        fu = G.short_decimal_offset(u, SRC_DIGITS) if SRC_DIGITS is not None else 0.5
                    if fw is None:
                        fw = G.short_decimal_offset(w, SRC_DIGITS) if SRC_DIGITS is not None else 0.5
                    uv = blk.uv(u - ku, w - kv, fu, fw)
                elif um is not None:
                    uv = um.apply(u - ku, w - kv)
                else:
                    uv = (0, 0)
                if trace is not None:
                    trace[-1]['pred'][vk] = uv
                    if blk is not None and not const:
                        trace[-1]['fu'][vk], trace[-1]['fw'][vk] = fu, fw
                if exc is not None and (pi, vk) in exc:
                    uv = exc[(pi, vk)]
                n = G.ps2_normal(v[1])
                if n is None:
                    n = fn if fn is not None else (0.0, 0.0, 1.0)
                key = (v[0], G.s8_normal(n), uv)
                kk = key
                if KEY_MODE == 'raw':
                    kk = key + (v[1], (u, w))          # source vertices that differ in raw normal or raw uv stay apart
                elif KEY_MODE == 'rawn':
                    kk = key + (v[1],)
                elif KEY_MODE == 'rawuv':
                    kk = key + ((u, w),)
                elif KEY_MODE == 'pk':
                    kk = key + (v[4],)
                elif KEY_MODE == 'rawpk':
                    kk = key + (v[1], (u, w), v[4])
                vid = key2id.get(kk)
                if vid is None:
                    vid = len(verts)
                    key2id[kk] = vid
                    verts.append(key)
                ids.append(vid)
            new_tris.append(tuple(ids))
        poly_attr.append([verts[vid] for t in new_tris[-len(poly):] for vid in t])
    new_tris = G.orient_to_normals(new_tris, verts)
    # 3. sphere and quantisation (vertices in first-appearance order); merge vertices equal after quantisation
    pts = [v[0] for v in verts]
    centre, radius = G.ritter(pts)
    centre = tuple(G.f32(c) for c in centre)
    radius = G.f32(radius)
    raw = G.quantize(pts, centre, radius)
    merged = {}
    order = []
    remap = []
    for i, v in enumerate(verts):
        k = (raw[i], v[1], v[2]) if MERGE_QUANT else i
        j = merged.get(k)
        if j is None:
            j = len(order)
            merged[k] = j
            order.append(i)
        remap.append(j)
    blk = MA.Block()
    blk.kind = 13
    blk.mat = 0
    blk.off = centre
    blk.scale = radius
    blk.raw_pos = [raw[i] for i in order]
    blk.nrm = [verts[i][1] for i in order]
    blk.uv = [verts[i][2] for i in order]
    idx = []
    for t in new_tris:
        for v in t:
            idx.append(remap[v])
    blk.idx = idx
    a = MA.Alms()
    a.flags = flags
    a.off = centre
    a.scale = radius
    ntex = len(texset)
    nmat = len(groups)
    a.materials = [MA.Material.standard(0) for _ in range(max(nmat, 1))]
    a.tex_ids = [tex_key] * max(ntex, 1)
    a.blocks = [blk]
    res = PartResult()
    res.alms = a
    res.nverts = len(blk.raw_pos)
    res.ntris = len(idx) // 3
    res.verts = poly_attr
    return res


# ---------------------------------------------------------------------------
# archive assembly
# ---------------------------------------------------------------------------
def _libaar():
    try:
        from . import libaar
    except ImportError:
        import libaar
    return libaar


def load_car_pack(pc_root, name, night=False):
    """root DAT entries of cddata/trm[2]/<name>.dat -> [[record bytes of slot 0], [slot 1], ...]"""
    sub = 'trm2' if night else 'trm'
    path = os.path.join(pc_root, 'cddata', sub, name + '.dat')
    with open(path, 'rb') as f:
        buf = f.read()
    ents = P.dat_split(buf)
    slots = []
    for e in ents[1:]:
        slots.append(P.dat_split(e) if e[:4] == b'DAT\x00' else [])
    return slots


def uv_usage(slots):
    """per PS2 texture (txm index): the UV extent of the geometry that uses it, after the per-polygon repeat wrap,
    in texture units (1.0 = one tile): {txm: [umin, umax, vmin, vmax, vertex count]} (module B's input for the tile
    lattice / crop of the atlas block)"""
    ext = {}
    for recs in slots:
        for rec in recs:
            pr = P.decode_record(rec)
            for ps in pr.passes:
                for pk in ps.packets:
                    bi = G.packet_binding(pk)
                    if bi >= len(ps.bindings) or not pk.uv:
                        continue
                    tx = ps.bindings[bi][0]
                    e = ext.setdefault(tx, [1e9, -1e9, 1e9, -1e9, 0])
                    for poly in G.packet_polygons(pk):
                        vs = sorted(set(v for t in poly for v in t))
                        ku = G.wrap_shift([pk.uv[v][0] for v in vs])
                        kv = G.wrap_shift([pk.uv[v][1] for v in vs])
                        for v in vs:
                            u = (pk.uv[v][0] - ku) / 4096.0
                            w = (pk.uv[v][1] - kv) / 4096.0
                            e[0] = min(e[0], u)
                            e[1] = max(e[1], u)
                            e[2] = min(e[2], w)
                            e[3] = max(e[3], w)
                            e[4] += 1
    return ext


# Slot layout of archives whose ARM slot numbers are not the PC root order (PROVENANCE: the ARM archives).  Chu29_1b: the ARM file holds the six
# slots S01..S06 of the Chu29_1 family: S01 = its own first slot, S02..S05 = the middle cars of Chu29_1a (the PS2 pack of Chu29_1b only holds the cars
# that differ: its two slots), S06 = its own second slot.  (The ELF trainmdl rows of Chu29_1b use aux 0 and 1 only.)  Entries: (source archive or None
# for the archive itself, slot index in the source pack, ARM slot number).
SLOT_LAYOUT = {'Chu29_1b': [(None, 0, 1), ('Chu29_1a', 2, 2), ('Chu29_1a', 3, 3), ('Chu29_1a', 4, 4), ('Chu29_1a', 5, 5), (None, 1, 6)]}

# Parts the ARM authored as two meshes (a multi-node ALOD, ids key and key + 1): (archive, slot index, part index) -> packet indices (over the
# record's packets in pass order) of the FIRST mesh (`..._0.ams`); the other packets are the second mesh (`..._1.ams`).  PROVENANCE: Tok06_3
# S00_B_0 holds the four quads (16 vertices, one texture) of packet 2; it is the only split part of the 5,287 (measured).
PART_SPLIT = {('Tok06_3', 0, 0): (2,)}


def _borrowed(uvmaps, src_name):
    """a CarPlacement whose texture indices are those of the pack of `src_name` (slots borrowed from a sibling archive): every source index
    is mapped through the decoded image it stands for to the index(es) of this archive's atlas; None when the sibling's map is not reachable"""
    path = getattr(uvmaps, 'source_path', None)
    if path is None or not hasattr(uvmaps, 'image_refs'):
        return None
    spath = os.path.join(os.path.dirname(path), src_name + 'TexD.json')
    if not os.path.exists(spath):
        return None
    import json
    with open(spath) as f:
        sp = json.load(f)
    out = CarPlacement.__new__(CarPlacement)
    dict.__init__(out)
    for k in ('pw', 'ph', 'rule', 'listed', 'part_const', 'flags', 'source_path', 'image_refs', 'image_blocks'):
        setattr(out, k, getattr(uvmaps, k))
    out.cands = {}
    out.part_const = set()
    out.listed = {}
    for im in sp.get('images', ()):
        dst = uvmaps.image_refs.get(im['id'])
        if dst is None:
            # art of the sibling pack that this archive's pack does not hold (the ARM atlas has it: the gap pass places it): its blocks by image id
            blks = uvmaps.image_blocks.get(im['id'])
            if blks:
                for ref in im.get('refs', ()):
                    out.cands[int(str(ref).rsplit('#', 1)[-1])] = list(blks)
            continue
        for ref in im.get('refs', ()):
            tx = int(str(ref).rsplit('#', 1)[-1])
            out.cands[tx] = uvmaps.cands.get(dst, [])
            if dst in uvmaps:
                out[tx] = uvmaps[dst]
    return out


def part_entries(name, rank, slots, uvmaps, part_names=None, flags=1, pc_root=None):
    """[(kind, id, entry name, bytes)] for every part of a car archive ('ams' / 'aod'); uvmaps = CarPlacement (or {txm index: UvMap})"""
    tex_key = car_key_base(rank)
    out = []
    origin = SLOT_ORIGIN.get(name, 0)
    layout = SLOT_LAYOUT.get(name)
    if layout is None or pc_root is None:
        layout = [(None, s0, s0 + origin) for s0 in range(len(slots))]
    cache = {}
    for src, s0, s in layout:
        if src is None:
            recs, um = slots[s0], uvmaps
        else:
            if src not in cache:
                cache[src] = (load_car_pack(pc_root, src), _borrowed(uvmaps, src))
            sslots, um = cache[src]
            if um is None:
                um = {}
            recs = sslots[s0] if s0 < len(sslots) else []
        decoded = [P.decode_record(rec) for rec in recs]
        names = part_names[s0] if (part_names and src is None) else car_part_names(src or name, s0, decoded)
        canon = {}
        for p, pr in enumerate(decoded):
            key = part_key(rank, s, p)
            pname = names[p] if p < len(names) else 'P%02d' % p
            nm = '%s_%s' % (stem_of(name, s, pname), pname)
            pid = (s0, p) if src is None else None
            split = PART_SPLIT.get((name, s0, p)) if src is None else None
            sign = (names[p] if p < len(names) else '').lower().startswith('z')
            if split is None:
                res = convert_part(pr, um, tex_key, flags=flags, part_id=pid)
                alms = res.alms
                if sign:
                    if 'ref' not in canon:
                        canon['ref'] = res
                    elif RETARGET_SIGN:
                        alms = retarget_sign_copy(canon['ref'], res) or alms
                out.append(('ams', 0x44000000 | key, nm + '_0.ams', MA.build_alms(alms)))
                out.append(('aod', 0x43000000 | key, nm + '.aod', build_car_aod(key)))
            else:
                a0 = convert_part(pr, um, tex_key, flags=flags, part_id=pid, packets=(True, split))
                a1 = convert_part(pr, um, tex_key, flags=flags, part_id=pid, packets=(False, split))
                out.append(('ams', 0x44000000 | key, nm + '_0.ams', MA.build_alms(a0.alms)))
                out.append(('ams', 0x44000000 | (key + 1), nm + '_1.ams', MA.build_alms(a1.alms)))
                out.append(('aod', 0x43000000 | key, nm + '.aod', build_split_aod([key, key + 1])))
    return out


def retarget_sign_copy(ref, cp):
    """The sign copies ZZ00 .. of a slot are one mesh with different uv cells: in the ARM they share positions, sphere, vertex order and index
    stream exactly (the engine selects a copy by its ordinal; its own tests compare the decoded copies vertex for vertex), while the PS2 records
    of the copies have their own strip order and the noise of separate exports.  Rebuilds copy `cp` (a PartResult) on the geometry of the first
    copy `ref`: every triangle of the first copy is looked up, by its three positions (+-1 step of the first copy's sphere), in one polygon of the
    copy and takes that polygon's normals and uv.  Returns the new Alms, or None when a triangle is not found or a vertex would get two uv."""
    a = ref.alms
    blk = a.blocks[0]
    inv = 32767.0 / a.scale if a.scale > 0 else 0.0
    c = a.off
    rawpos = {}
    for k, q in enumerate(blk.raw_pos):
        rawpos.setdefault(q, []).append(k)

    def key_of(p):
        q = tuple(int(math.floor((p[k] - c[k]) * inv + 0.5)) for k in range(3))
        for dx in (0, -1, 1):
            for dy in (0, -1, 1):
                for dz in (0, -1, 1):
                    if (q[0] + dx, q[1] + dy, q[2] + dz) in rawpos:
                        return (q[0] + dx, q[1] + dy, q[2] + dz)
        return None
    polys = []
    for pa in cp.verts:
        d = {}
        for pos, nrm, uv in pa:
            kk = key_of(pos)
            if kk is None:
                return None
            d[kk] = (nrm, uv)
        polys.append(d)
    got = {}
    for t in range(0, len(blk.idx), 3):
        tri = blk.idx[t:t + 3]
        keys = [blk.raw_pos[v] for v in tri]
        hit = None
        for d in polys:
            if all(k in d for k in keys):
                hit = d
                break
        if hit is None:
            return None
        for v, k in zip(tri, keys):
            val = hit[k]
            if got.setdefault(v, val) != val:
                return None
    b = MA.Block()
    b.kind, b.mat, b.off, b.scale = blk.kind, blk.mat, blk.off, blk.scale
    b.raw_pos = list(blk.raw_pos)
    b.idx = list(blk.idx)
    b.nrm = [got[v][0] if v in got else blk.nrm[v] for v in range(len(blk.raw_pos))]
    b.uv = [got[v][1] if v in got else blk.uv[v] for v in range(len(blk.raw_pos))]
    out = MA.Alms()
    out.flags, out.off, out.scale = a.flags, a.off, a.scale
    out.materials = list(cp.alms.materials)
    out.tex_ids = list(cp.alms.tex_ids)
    out.blocks = [b]
    return out


def build_split_aod(keys):
    """multi-node object definition of a split part: a root node and one (node, mesh) pair per mesh key (libalms.make_model_alod)"""
    try:
        from . import libalms
    except ImportError:
        import libalms
    return libalms.build_alod(libalms.make_model_alod(list(keys)))


def build_car_archive(pc_root, name, rank, uvmaps, part_names=None, flags=1):
    """bytes of the rebuilt <name>.aar"""
    libaar = _libaar()
    slots = load_car_pack(pc_root, name)
    entries = []
    for kind, eid, nm, data in part_entries(name, rank, slots, uvmaps, part_names, flags, pc_root=pc_root):
        wrap = libaar.default_wrap(name + '.aar', nm)
        entries.append(libaar.AarEntry.from_data(eid, nm, data, wrap=wrap))
    a = libaar.Aar(entries, whole_allz=libaar.is_whole_allz_name(name + '.aar'), hi_flag=0)
    a.sort()
    return libaar.build_aar(a)
