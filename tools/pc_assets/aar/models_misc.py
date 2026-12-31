"""The model archives that are not car or line scenery archives: BG.aar / BG0.aar / BG1.aar (sky dome and mountains),
Effect.aar and Rain.aar (sun, moon, flare, rain meshes) and JoinModel.aar (module W1).

Everything here was measured against the ARM build's files (the development-time oracle) and is rebuilt from the PC release's
data only; where the PC release has no source for an entry the entry is either left out or replaced by a clearly marked
procedural stand-in (``PLACEHOLDERS``).  Numbers (entries, exactness) are in ``local/research/aar_models_misc_2026-11-12.md``.

BG (cddata/bg/bg*.dat, entries 0..2, identical in all 14 sky files)
    A blob is a PDB *pass* with the 8 corner rows of the bound box between the binding table and the DMA header
    (``decode_tdb_pass`` removes them and hands the rest to ``models_ps2.decode_pass``).  Entry 0 = dome (radius 402 = 400 * 1.005):
    binding 0 (texture 2, 25 + 3 vertices) is the 17 vertex cap = ARM block 0, binding 1 (texture 0) the 108 vertex band = block 1;
    entries 1 / 2 = the two mountain rings (40 vertex strips -> 36 vertices, 32 triangles) = ``zyama00`` / ``zyama01``.
    ARM tables (not derivable, taken from the ARM files): texture ids = keys of ``BGTexture.aar`` (bace: kao.atx 0x500000 and
    bg_evening_1.atx 0x500004; zyama00 YAMA01A 0x500013; zyama01 BILD01A 0x50000f), material records with stencil byte 0
    (bace's band material 0x10), flags 0 (bace) / 1, ALOD = 108 byte definition with Texture0ID 1.

Effect / Rain (cddata/3d/effect/Rain_pdb.dat, sun_flare_pdb.dat)
    Eight of the 23 effect meshes have a PC source (``EFFECT_PC``): rain3D050 (Rain_pdb[1]), mokumoku (Rain_pdb[0]),
    train__front_flare (Rain_pdb[2]), moon1 / moon2 / sun0 / sun1 / sun2 (sun_flare_pdb[3] / [4] / [0] / [1] / [2]).  The other
    15 (moon, sun, sun1226, sun128, sun_flare0..6, turnli0a..1b) have no PDB-decodable counterpart in cddata (3d, tref, test, trm:
    5,445 leaves fingerprinted by unique positions / triangles / bound box): stand-ins.

JoinModel (cddata/mapdata/join/areapac00/01.dat records, localmod_JOIN_00/01.h names)
    Entry ids are the original's token tables (``JOIN_TOKENS``: ELF 0x4cd8a0 area 0 / 0x4cd760 area 1, u32 per record in record
    order); ``join_key_rule`` reproduces them from the names alone.  The rail models (RL..), the 6 ``join_bw_*`` and ``join_bo_0044``
    are not records of these packs.
"""

import math
import os
import struct

try:
    from . import libalms as LA
    from . import models_areas as AR
    from . import models_geom as G
    from . import models_ps2 as P
except ImportError:                              # run as a script from tools/pc_assets/aar
    import libalms as LA
    import models_areas as AR
    import models_geom as G
    import models_ps2 as P


def _libaar():
    try:
        from . import libaar
    except ImportError:
        import libaar
    return libaar


# ---------------------------------------------------------------------------
# shared: PS2 -> ALMS for single-record effect style meshes
# ---------------------------------------------------------------------------
def snap_uv(v):
    """PS2 uv are s16 = floor(f * 4096), the ARM stores round(f * 4096).  Where f lies on the 1/100 grid (the effect textures'
    authored coordinates: 81 / 82, 245 / 246, 3317 / 3318, 3932, 4014, 4096) the rounded value is recovered; any other value is
    kept (+-1 unit at most)."""
    k = int(round(v / 40.96))
    c = 40.96 * k
    if math.floor(c) == v:
        return int(math.floor(c + 0.5))
    return v


def recover_source(z):
    """the source coordinate of a PS2 float: the PS2 exporter stored f32(src * 1.005); for hand authored meshes src is a short decimal
    (0.49875, 27.8628, 30.4 ...), recovered when rounding z / 1.005 to at most 5 decimals reproduces z; otherwise f32(z / 1.005).
    The decimal is what the ARM tool stored (f32(0.49875) = 0.49874997, one ulp below f32(f32(z) / 1.005))."""
    for d in range(0, 6):
        src = round(z / 1.005, d)
        if G.f32(src * 1.005) == z:
            return G.f32(src)
    return G.f32(G.f32(z) / G.f32(G.POS_DIV))


def _vertex(pos, n16, uv16, uv_fn=None, face_normal=None):
    n = G.ps2_normal(n16) if n16 is not None else None
    if n is None:
        n = face_normal if face_normal is not None else (0.0, 0.0, 1.0)
    uv = tuple(uv16) if uv16 is not None else (0, 0)
    if uv_fn is not None:
        uv = uv_fn(uv)
    return (pos, G.s8_normal(n), uv)


def packet_triangles_vertices(pk, uv_fn=None, pos_fn=None):
    """[(vertex, vertex, vertex)] of one decoded packet, vertex = (pos f32 / 1.005, s8 normal, s16 uv)"""
    pos_fn = pos_fn or (lambda c: G.f32(G.f32(c) / G.f32(G.POS_DIV)))
    pos = [tuple(pos_fn(c) for c in p) for p in pk.pos]
    out = []
    for poly in G.packet_polygons(pk):
        for (a, b, c) in poly:
            fn = G.face_normal(pos[a], pos[b], pos[c])
            out.append(tuple(_vertex(pos[v], pk.nrm[v] if pk.nrm else None, pk.uv[v] if pk.uv else None, uv_fn, fn)
                             for v in (a, b, c)))
    return out


def build_model(groups, tex_ids, materials, flags, colour=None):
    """libalms.AlmsModel from [(material index, [(vertex, vertex, vertex), ...])]: one block per group; vertices in order of first
    appearance (identical vertices merged), one Ritter sphere over all vertices (blocks in order) as the position law, every block
    carries the Ritter sphere of its own vertices (one block: the model sphere).
    materials = [libalms.AlmsMaterial]; colour = u16 RGBA4444 for every vertex (kind 15) or None."""
    blocks = []
    allpts = []
    for mat, tris in groups:
        key2id = {}
        verts = []
        idx = []
        for t in tris:
            for v in t:
                i = key2id.get(v)
                if i is None:
                    i = len(verts)
                    key2id[v] = i
                    verts.append(v)
                idx.append(i)
        blocks.append((mat, verts, idx))
        allpts += [v[0] for v in verts]
    centre, radius = G.ritter(allpts)
    # a centre coordinate of a mesh that lies in the plane k = 0 is -0.0 in the ARM files (mokumoku, moon2, train__front_flare)
    centre = tuple(-0.0 if (c == 0.0 and all(p[k] == 0.0 for p in allpts)) else G.f32(c) for k, c in enumerate(centre))
    radius = G.f32(radius)
    out = []
    for mat, verts, idx in blocks:
        pts = [v[0] for v in verts]
        raw = G.quantize(pts, centre, radius)
        if len(blocks) == 1:
            sph = centre + (radius,)
        else:
            bc, br = G.ritter(pts)
            sph = tuple(G.f32(c) for c in bc) + (G.f32(br),)
        out.append(LA.AlmsBlock(mat, raw, [v[1] for v in verts], [v[2] for v in verts], idx, sph,
                                colour=None if colour is None else [colour] * len(verts)))
    return LA.AlmsModel(centre + (radius,), materials, tex_ids, out, flags)


def make_alod(key):
    """the 108 byte definition of BG / Effect / Rain meshes (ParentNodeID, Texture0ID = 1, MeshID)"""
    return LA.build_alod(LA.make_model_alod([key], texture0_id=1))


def _mat(slot, byte1=0x04, stencil=0x00):
    return LA.AlmsMaterial.make(slot, 0xb2, byte1, stencil)


# ---------------------------------------------------------------------------
# BG
# ---------------------------------------------------------------------------
def decode_tdb_pass(blob):
    """a bg model blob: [flags, count, bindings, pad to 16][8 corner rows][DMA header][VIF stream] -> models_ps2.Pass"""
    q = (2 + 6 * blob[1] + 15) & ~15
    return P.decode_pass(blob[:q] + blob[q + 128:])


# PROVENANCE (derived from the ARM build's files, small hand-checked tables, no asset bytes): keys / texture ids / material records / flags are read from the
# ARM BG*.aar directories and ALMS headers (BGTexture.aar keys 0x500000 + k); the geometry is the PC's cddata/bg model blobs.
# name -> (archive, key, bg entry, texture ids, materials (slot, byte1, stencil), flags, one block per binding index)
BG_MODELS = {
    'bace': ('BG', 0x500000, 0, (0x500000, 0x500004), ((0, 0x04, 0x00), (1, 0x04, 0x10)), 0, True),
    'zyama00': ('BG0', 0x500001, 1, (0x500013, 0x500013), ((0, 0x04, 0x00), (0, 0x04, 0x00)), 1, False),
    'zyama01': ('BG1', 0x500002, 2, (0x50000f, 0x50000f), ((0, 0x04, 0x00), (0, 0x04, 0x00)), 1, False),
}
BG_SOURCE = os.path.join('cddata', 'bg', 'bgNoon1.dat')       # the 14 sky files carry identical model blobs


def bg_pass(pc_root, entry):
    with open(os.path.join(pc_root, BG_SOURCE), 'rb') as f:
        ents = P.dat_split(f.read())
    return decode_tdb_pass(P.dat_split(ents[entry])[0])


SKY_V_SCALE = 512.0 / 304.0       # the band's PS2 v is in units of a 512 texel texture, the ARM sky images are 512 x 304


def _bg_uv_fn(name, binding):
    if name == 'bace' and binding == 1:
        return lambda uv: (uv[0], int(math.floor((uv[1] + 0.5) * SKY_V_SCALE + 0.5)))
    return None


def bg_packet_triangles(pk, uv_fn=None):
    """the triangles of a bg packet: every strip quad (q0 q1 q2 q3) becomes the fan around q1, (q1 q3 q2) (q1 q2 q0) (the BG meshes
    came from another authoring path than the cars: their ARM index lists follow this fan, measured on all 3 meshes)"""
    pos = [tuple(G.f32(G.f32(c) / G.f32(G.POS_DIV)) for c in p) for p in pk.pos]

    def vert(v, fn):
        return _vertex(pos[v], pk.nrm[v] if pk.nrm else None, pk.uv[v] if pk.uv else None, uv_fn, fn)
    out = []
    for poly in G.packet_polygons(pk):
        if len(poly) == 2:
            (c, a, b), (c2, b2, d) = poly[0], poly[1]
            order = [(b, d, c), (b, c, a)]
        else:
            order = [poly[0]]
        quad = []
        for (x, y, z) in order:
            fn = G.face_normal(pos[x], pos[y], pos[z])
            quad.append((vert(x, fn), vert(y, fn), vert(z, fn)))
        out.append(quad)
    return out


def convert_bg(pc_root, name):
    arch, key, entry, tex, mats, flags, by_binding = BG_MODELS[name]
    ps = bg_pass(pc_root, entry)
    groups = {}
    for pk in ps.packets:
        b = G.packet_binding(pk) if by_binding else 0
        groups.setdefault(b, []).extend(bg_packet_triangles(pk, _bg_uv_fn(name, b)))
    glist = [(i, [t for q in groups[b] for t in q]) for i, b in enumerate(sorted(groups))]
    # the sky meshes are seen from the INSIDE and the reimplementation back-face culls: every triangle of the ARM dome and rings faces the
    # model centre (cross . (centroid - centre) < 0 for 16 + 160 / 32 / 32 of 16 + 160 / 32 / 32 triangles), while the PS2 strip order
    # leaves ~ 40 % of ours facing outward (the car rotation convention does not hold for these decorated strips).  Orient every
    # triangle inward.  Integration test, Windows lane: BG.aar as first built = black sky (MAE 23.6 against the ARM tree); all triangles
    # reversed (G5) = 0.03 on the start frame but still holes at other azimuths: per-triangle orientation is the rule.
    allp = [v[0] for _, tris in glist for t in tris for v in t]
    cen = [sum(p[k] for p in allp) / float(len(allp)) for k in range(3)]
    fixed = []
    for i, tris in glist:
        out = []
        for t in tris:
            a_, b_, c_ = (v[0] for v in t)
            u = [b_[k] - a_[k] for k in range(3)]
            w = [c_[k] - a_[k] for k in range(3)]
            n = (u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0])
            d = sum(n[k] * ((a_[k] + b_[k] + c_[k]) / 3.0 - cen[k]) for k in range(3))
            out.append((t[0], t[2], t[1]) if d > 0 else t)
        fixed.append((i, out))
    glist = fixed
    return build_model(glist, list(tex), [_mat(*m) for m in mats], flags)


def bg_entries(pc_root, archive):
    """[(id, entry name, data)] of BG.aar / BG0.aar / BG1.aar"""
    out = []
    for name, spec in sorted(BG_MODELS.items(), key=lambda kv: kv[1][1]):
        if spec[0] != archive:
            continue
        m = convert_bg(pc_root, name)
        out.append((0x44000000 | spec[1], name + '_0.ams', LA.build_alms(m)))
        out.append((0x43000000 | spec[1], name + '.aod', make_alod(spec[1])))
    return out


# ---------------------------------------------------------------------------
# Effect / Rain
# ---------------------------------------------------------------------------
EFFECT_SOURCES = {'rain': os.path.join('cddata', '3d', 'effect', 'Rain_pdb.dat'),
                  'flare': os.path.join('cddata', '3d', 'effect', 'sun_flare_pdb.dat')}
# the 8 PC sourced meshes: name -> (source, record, pass order, uv transform name)
EFFECT_PC = {
    'rain3D050': ('rain', 1, (2, 1, 0), None),
    'mokumoku': ('rain', 0, (0, 1, 2), 'mokumoku'),
    'train__front_flare': ('rain', 2, (0, 1, 2), None),
    'moon1': ('flare', 3, (0, 1, 2), None),
    'moon2': ('flare', 4, (0, 1, 2), None),
    'sun0': ('flare', 0, (0, 1, 2), None),
    'sun1': ('flare', 1, (0, 1, 2), None),
    'sun2': ('flare', 2, (0, 1, 2), None),
}
_UV = {None: None,
       # the ARM texture of mokumoku repeats 1 x 1 where the PS2 one repeats 2 x 3: u / 2, v - 2 tiles (measured)
       'mokumoku': lambda uv: (uv[0] // 2, uv[1] - 8192)}

# PROVENANCE (ARM Effect.aar / Rain.aar directory and ALMS headers; texture slots = keys of the ARM .aig / .atx entries): the catalog,
# EFFECT_AIG_ORDER, EFFECT_SPLITS and PLACEHOLDERS below are measurements of the ARM files, not PC data.
# Effect.aar's catalog (slot j = key 0x530000 + 0x10 * j): name, texture slots (keys of the .aig entries), ALMS flags, materials
# ((slot index into the texture table, byte1)), colour kind (RGBA4444 0x8888 on every vertex)
EFFECT_CATALOG = [
    ('rain3D050', (0, 0, 0), 1, ((0, 4), (0, 4), (0, 4)), False),
    ('mokumoku', (1,), 1, ((0, 4),), False),
    ('moon', (2,), 1, ((0, 4),), True),
    ('moon1', (3,), 1, ((0, 4),), True),
    ('moon2', (4,), 1, ((0, 4),), False),
    ('sun', (5,), 0, ((0, 4),), False),
    ('sun0', (6,), 1, ((0, 4),), True),
    ('sun1', (7,), 1, ((0, 4), (0, 0)), False),
    ('sun1226', (8, 6), 1, ((0, 4), (1, 4)), True),
    ('sun128', (9,), 1, ((0, 4),), True),
    ('sun2', (10,), 1, ((0, 4),), False),
    ('sun_flare0', (5,), 0, ((0, 4),), False),
    ('sun_flare1', (12, 12, 12, 12), 0, ((0, 4),) * 4, False),
    ('sun_flare2', (13,), 0, ((0, 4),), False),
    ('sun_flare3', (14, 14, 14, 14), 0, ((0, 4),) * 4, False),
    ('sun_flare4', (15, 15, 15, 15), 0, ((0, 4),) * 4, False),
    ('sun_flare5', (16,), 0, ((0, 4),), False),
    ('sun_flare6', (17,), 0, ((0, 4),), False),
    ('train__front_flare', (18,), 0, ((0, 4),), False),
    ('turnli0a', (19,), 0, ((0, 4), (0, 0)), False),
    ('turnli0b', (20,), 0, ((0, 4),), False),
    ('turnli1a', (21,), 0, ((0, 4), (0, 0)), False),
    ('turnli1b', (20, 21), 0, ((0, 4), (1, 4), (1, 0)), False),
]
# the catalog slot j of the texture slots above: 0 rain32 1 rainn 2 moon0 3 moon1 4 moon2 5 sun 6 sun2 7 sun3 8 sun1 9 sun128 10 sun5
# 11 sun4 (no .aig) 12 sun_flare1 13 sun_flare3 14 sun_flare4 15 sun_flare5 16 sun_flare6 17 sun_flare7 18 train__front_flare 19 turnli0
# 20 turnli1 21 turnli2; the slot of a texture is the order of the ARM tool's own image list (not derivable)
EFFECT_AIG_ORDER = ['rain32', 'rainn', 'moon0', 'moon1', 'moon2', 'sun', 'sun2', 'sun3', 'sun1', 'sun128', 'sun5', 'sun4',
                    'sun_flare1', 'sun_flare3', 'sun_flare4', 'sun_flare5', 'sun_flare6', 'sun_flare7', 'train__front_flare',
                    'turnli0', 'turnli1', 'turnli2']
# stand-in shapes for the meshes without a PC source: name -> (half width, half height, z, double sided)  (marked placeholders: the
# sizes are those of the ARM entries, the PC release has nothing comparable; the textures are placeholders / substitutes too)
PLACEHOLDERS = {
    'moon': (31.1, 31.31, 0.56, False),
    'sun': (30.4, 30.0, 0.0, True),
    'sun1226': (82.61, 88.47, -0.5, False),
    'sun128': (78.12, 78.13, 0.0, False),
    'sun_flare0': (30.4, 30.0, 0.0, True),
    'sun_flare1': (30.49, 29.99, 0.0, False),
    'sun_flare2': (30.61, 30.11, 0.0, True),
    'sun_flare3': (30.61, 30.11, 0.0, False),
    'sun_flare4': (30.61, 30.11, 0.0, False),
    'sun_flare5': (30.61, 30.11, 0.0, True),
    'sun_flare6': (30.61, 30.11, 0.0, True),
    'turnli0a': (0.07, 0.5, 0.0, False),
    'turnli0b': (0.18, 0.17, 0.13, False),
    'turnli1a': (0.1, 0.08, 0.0, False),
    'turnli1b': (0.2, 0.2, 0.0, False),
}


# ARM blocks that the PS2 record does not carry: name -> [(material, triangle ranges of the PS2 triangle order)] (sun1: six 3 triangle strips,
# strips 0, 2, 3 form the block with the alpha blend material, strips 1, 4, 5 the other; measured)
EFFECT_SPLITS = {'sun1': [(0, ((0, 3), (6, 9), (9, 12))), (1, ((3, 6), (12, 15), (15, 18)))]}


def effect_key(j):
    return 0x530000 + 0x10 * j


def _quad(hx, hy, z, double_sided):
    """two triangles (four for a double sided quad) of the strip rotation of the PS2 quads: (+,+), (-,+), (-,-), (+,-)"""
    pp, mp, mm, pm = (hx, hy, z), (-hx, hy, z), (-hx, -hy, z), (hx, -hy, z)
    uvs = {pp: (4096, 0), mp: (0, 0), mm: (0, 4096), pm: (4096, 4096)}
    nz = (0, 0, 64)
    tri = lambda a, b, c, n: tuple((tuple(G.f32(x) for x in p), n, uvs[p]) for p in (a, b, c))
    out = [tri(pp, mp, mm, nz), tri(pp, mm, pm, nz)]
    if double_sided:
        nb = (0, 0, -64)
        out += [tri(pp, mm, mp, nb), tri(pp, pm, mm, nb)]
    return out


def effect_pc_model(pc_root, name, rec_cache=None):
    """libalms.AlmsModel of a PC sourced effect mesh"""
    src, rec, order, uvname = EFFECT_PC[name]
    path = os.path.join(pc_root, EFFECT_SOURCES[src])
    if rec_cache is not None and path in rec_cache:
        ents = rec_cache[path]
    else:
        with open(path, 'rb') as f:
            ents = P.dat_split(f.read())
        if rec_cache is not None:
            rec_cache[path] = ents
    pr = P.decode_record(ents[rec])
    uv_fn = _UV[uvname]
    snap = lambda uv: (snap_uv(uv[0]), snap_uv(uv[1]))
    tris = []
    for pa in order:
        for pk in pr.passes[pa].packets:
            tris += packet_triangles_vertices(pk, (lambda uv: uv_fn(snap(uv))) if uv_fn else snap, recover_source)
    return tris


def convert_effect(pc_root, name, rec_cache=None):
    """libalms.AlmsModel of one Effect.aar mesh (name from EFFECT_CATALOG); the second return value is 'pc' or 'placeholder'"""
    row = [r for r in EFFECT_CATALOG if r[0] == name][0]
    _, texslots, flags, mats, colour = row
    tex = [effect_key(j) for j in texslots]
    materials = [_mat(s, b) for s, b in mats]
    col = 0x8888 if colour else None
    if name in EFFECT_PC:
        tris = effect_pc_model(pc_root, name, rec_cache)
        origin = 'pc'
    else:
        hx, hy, z, dbl = PLACEHOLDERS[name]
        tris = _quad(hx, hy, z, dbl)
        origin = 'placeholder'
    groups = [(0, tris)]
    if name in EFFECT_SPLITS and name in EFFECT_PC:
        groups = [(mat, [t for a, b in ranges for t in tris[a:b]]) for mat, ranges in EFFECT_SPLITS[name]]
    return build_model(groups, tex, materials, flags, col), origin


def effect_model_entries(pc_root, names=None, key_of=None):
    """[(id, entry name, data, origin)] ams / aod pairs of the catalog (key = 0x530000 + 0x10 j)"""
    cache = {}
    out = []
    for j, row in enumerate(EFFECT_CATALOG):
        name = row[0]
        if names is not None and name not in names:
            continue
        key = key_of(name) if key_of else effect_key(j)
        m, origin = convert_effect(pc_root, name, cache)
        out.append((0x44000000 | key, name + '_0.ams', LA.build_alms(m), origin))
        out.append((0x43000000 | key, name + '.aod', make_alod(key), origin))
    return out


# Rain.aar: the two rain meshes of the catalog with the texture keys of that archive's .atx entries (rain32 0x530000, rainn 0x530001)
RAIN_MODELS = (('rain3D050', 0x530000, (0x530000, 0x530000, 0x530000)), ('mokumoku', 0x530010, (0x530001,)))


def rain_model_entries(pc_root):
    cache = {}
    out = []
    for name, key, tex in RAIN_MODELS:
        m, origin = convert_effect(pc_root, name, cache)
        m.texture_ids = list(tex)
        out.append((0x44000000 | key, name + '_0.ams', LA.build_alms(m), origin))
        out.append((0x43000000 | key, name + '.aod', make_alod(key), origin))
    return out


# ---------------------------------------------------------------------------
# JoinModel
# ---------------------------------------------------------------------------
# PROVENANCE: token tables of the original ELF (data, NOT read through Ghidra / Binary Ninja: located by a byte search for the key sequence and
# validated against all 169 ARM entry names of JoinModel.aar); same kind of data as src/assets/oki_line_tokens.h (also extracted from the ELF).
# token tables of the original (ELF 0x4cd8a0 = area 0 / localmod_JOIN_00, 0x4cd760 = area 1 / localmod_JOIN_01): key (low 24 bits of the
# entry ids 0x44.. / 0x43..) of every PDB record, in record order
JOIN_TOKENS = {
    0: tuple(int(x, 16) for x in (
        '800000 800008 800010 800018 800020 800028 800030 800038 8000f8 800040 800048 800050 800058 800060 800068 800070 800100 '
        '800078 800080 800088 800090 800098 810000 810008 810010 810018 810020 810028 810030 810050 810058 810060 810068 810070 '
        '810078 810080 810088 810090 810098 8100a0 8100a8 8100b0 8100b8 8100c0 8100c8 8100d0 8100d8 8100e0 8100e8 8100f0 8100f8 '
        '810100 810108 810110 810118 810120 810128 810130 810138 810140 810148 810150 810158 810168 810170 810178 8000a0 8000a8 '
        '8000b0 8000c8 8000d0 8000d8 8000b8 8000c0 8000e0 8000e8 8000f0 800108 800110 800118 800120 800128 800130 800138 800140 '
        '800148 800150 800158 800160').split()),
    1: tuple(int(x, 16) for x in (
        '800000 800008 800010 800018 800020 800030 800038 8000f8 800040 800048 800050 800058 800060 800068 800070 800100 800078 '
        '800080 800088 800090 800098 810000 810008 810010 810018 810020 810028 810030 810038 810040 810048 810050 810058 810060 '
        '810068 810070 810078 810080 810088 810090 810098 8100c0 8100c8 8100d0 8100d8 8100e0 8100e8 8100f0 810110 810118 810120 '
        '810128 810130 810150 810158 810168 810170 810178 8000a0 8000a8 8000b0 8000c8 8000d0 8000d8 8000b8 8000c0 8000e0 8000e8 '
        '800108 800110 800118 800120 800128 800130 800138 800140 800148 800150 800158 800160').split()),
}
# the 14 names that the ARM tool appended (sorted) after the 31 sorted others in key group 0x80
JOIN_LATE_NAMES = ('CF041B', 'COM_B077', 'R11KSN04S', 'R11KSN05S', 'R11KSN06L', 'R1605OK04', 'R1606OK05', 'R5KMN34', 'R5KMN35',
                   'RB0100A', 'RB0501', 'RCID004', 'TREE012_A', 'TREE013_L2')
JOIN_PACK = 'join'


def join_names(pc_root, area):
    """{slot: UPPER CASE name} of localmod_JOIN_<area>.h"""
    return dict((i, n.upper()) for i, n in AR.local_names(pc_root, JOIN_PACK, area).items())


def join_key_rule(pc_root):
    """{UPPER NAME: key} derived from the PC names alone: JOIN_BO_<n> = 0x810000 + 8 n; the others 0x800000 + 8 rank, rank in the
    ASCII order of the upper case names ('_' sorts after the letters), the 14 JOIN_LATE_NAMES after the rest"""
    names = set()
    for area in (0, 1):
        names |= set(join_names(pc_root, area).values())
    keys = {}
    rest = sorted(n for n in names if not n.startswith('JOIN_BO_') and n not in JOIN_LATE_NAMES)
    rest += sorted(n for n in names if n in JOIN_LATE_NAMES)
    for r, n in enumerate(rest):
        keys[n] = 0x800000 + 8 * r
    for n in names:
        if n.startswith('JOIN_BO_'):
            keys[n] = 0x810000 + 8 * int(n[8:])
    return keys


def join_resolver(placements, area):
    """the texture resolver of models_lines.convert_model for the area's textures (sectxmNN.dat); with ``join_entries`` the only
    coupling to models_lines (an ``AreaResolver`` where that module has one, else a plain ``resolve(tx, extent)`` callable)"""
    try:
        from . import models_lines as L
    except ImportError:
        import models_lines as L
    src = L.tex_source(JOIN_PACK, area)
    if hasattr(L, 'AreaResolver'):
        return L.AreaResolver(placements, src)
    return lambda tx, ext: L.choose_block(placements.candidates(src, tx), ext)


def join_entries(pc_root, placements, only_keys=None):
    """[(id, entry name, data)] of the 92 models of JoinModel.aar that have a PC record (one ams / aod pair per distinct token,
    the first area that holds it)."""
    try:
        from . import models_lines as L
        from . import models_cars as C
        from . import models_alms as MA
    except ImportError:
        import models_lines as L
        import models_cars as C
        import models_alms as MA
    seen = set()
    out = []
    for area in (0, 1):
        recs = AR.area_records(pc_root, JOIN_PACK, area)
        names = AR.local_names(pc_root, JOIN_PACK, area)
        resolve = join_resolver(placements, area)
        for slot, tok in enumerate(JOIN_TOKENS[area]):
            if tok in seen or slot >= len(recs):
                continue
            if only_keys is not None and tok not in only_keys:
                continue
            seen.add(tok)
            nm = names.get(slot, 'slot%d' % slot).lower()
            alms = L.convert_model(P.decode_record(recs[slot]), resolve)
            out.append((0x44000000 | tok, nm + '_0.ams', MA.build_alms(alms)))
            out.append((0x43000000 | tok, nm + '.aod', C.build_car_aod(tok)))
    return out


# ---------------------------------------------------------------------------
# archives
# ---------------------------------------------------------------------------
def build_archive(archive_name, entries, extra=()):
    """bytes of ``<archive_name>.aar`` from [(id, name, data)] (+ extra AarEntry objects): container rules of module A"""
    libaar = _libaar()
    ents = [libaar.AarEntry.from_data(i, n, d, wrap=libaar.default_wrap(archive_name + '.aar', n), flags=0xc0 if libaar.is_model_archive(archive_name + '.aar') else 0x80)
            for i, n, d in entries]
    ents += list(extra)
    a = libaar.Aar(ents, whole_allz=libaar.is_whole_allz_name(archive_name + '.aar'),
                   hi_flag=0x80000000 if libaar.is_model_archive(archive_name + '.aar') else 0)
    a.sort()
    return libaar.build_aar(a)


def build_bg_archive(pc_root, archive):
    """BG.aar / BG0.aar / BG1.aar"""
    return build_archive(archive, bg_entries(pc_root, archive))


def build_effect_archive(pc_root, textures=True, quality='fast'):
    """Effect.aar: the 23 mesh pairs (8 from the PC data, 15 stand-ins) and, with textures=True, module B's 22 .atx / 21 .aig
    entries (keys: .atx 0x530000 + rank in the ASCII order of the names, .aig 0x530000 + 0x10 * slot of EFFECT_AIG_ORDER)"""
    ents = [(i, n, d) for i, n, d, _o in effect_model_entries(pc_root)]
    extra = effect_texture_entries(pc_root, quality) if textures else []
    return build_archive('Effect', ents, extra)


def build_rain_archive(pc_root, textures=True, quality='fast'):
    """Rain.aar: rain3D050 + mokumoku, rain32.atx / rainn.atx (keys 0x530000 / 0x530001)"""
    ents = [(i, n, d) for i, n, d, _o in rain_model_entries(pc_root)]
    extra = []
    if textures:
        extra = [e for e in effect_texture_entries(pc_root, quality) if e.name in ('rain32.atx', 'rainn.atx')]
        keys = {'rain32.atx': 0x40530000, 'rainn.atx': 0x40530001}
        libaar = _libaar()
        extra = [libaar.AarEntry.from_data(keys[e.name], e.name, e.data, wrap=False, flags=0x80) for e in extra]
    return build_archive('Rain', ents, extra)


def build_join_archive(pc_root, placements, placement_dir=None, rails=True):
    """JoinModel.aar: the 92 models that have a PC record (of 223 entry pairs) plus, with ``rails`` and a ``placement_dir``, the
    120 rail models RL.. of ``join/map.dat[2]`` (``models_extra.rail_entries``; RL31 has no record).  The remaining entries
    (``join_bo_0044``, ``join_bw_0000..0005``, RL31A-D) have no PC source."""
    entries = list(join_entries(pc_root, placements))
    if rails and placement_dir:
        try:
            from . import models_extra as X
        except ImportError:
            import models_extra as X
        have = set(i for i, n, d in entries)
        images = X.ImageIndex(placement_dir, 'JoinModel', 'D')
        entries += [(i, n, d) for k, i, n, d in X.rail_entries(pc_root, 'JoinModel', images) if i not in have]
    return build_archive('JoinModel', entries)


def effect_texture_entries(pc_root, quality='fast'):
    """module B's Effect images as AarEntry objects (needs numpy and the textures modules)"""
    try:
        from . import textures_special as TS
    except ImportError:
        import textures_special as TS
    libaar = _libaar()
    atx_names = sorted(n for n, kind, *_ in TS.effect_entries(pc_root) if kind == 'atx')
    out = []
    for name, kind, rgba, fourcc, origin in TS.effect_entries(pc_root):
        data = TS.entry_bytes(rgba, fourcc, kind, quality)
        if kind == 'atx':
            key = 0x40000000 | (0x530000 + atx_names.index(name))
            fn = name + '.atx'
        else:
            key = 0x42000000 | effect_key(EFFECT_AIG_ORDER.index(name))
            fn = name + '.aig'
        out.append(libaar.AarEntry.from_data(key, fn, data, wrap=libaar.default_wrap('Effect.aar', fn), flags=0x80))
    return out


# ---------------------------------------------------------------------------
# verification against the ARM archive
# ---------------------------------------------------------------------------
def verify_archive(mine_bytes, arm_bytes):
    """per ARM entry of the model kinds (0x44 ams, 0x43 aod): {name: verdict}; verdicts: missing, byte-identical, aod-differs,
    and for ams models_verify's verdict (full / geometry / differs) plus 'structure' when the entry structure is equal"""
    libaar = _libaar()
    try:
        from . import models_verify as V
    except ImportError:
        import models_verify as V
    mine = libaar.parse_aar(mine_bytes)
    arm = libaar.parse_aar(arm_bytes)
    mi = dict((e.id, e) for e in mine.entries)
    res = {}
    for e in arm.entries:
        t = e.id >> 24
        if t not in (0x44, 0x43):
            continue
        m = mi.get(e.id)
        if m is None:
            res[e.name] = 'missing'
        elif m.data == e.data:
            res[e.name] = 'byte-identical'
        elif t == 0x43:
            res[e.name] = 'aod-differs'
        else:
            r = V.compare_models(m.data, e.data)
            res[e.name] = r['verdict'] + ('+structure' if r['structure'] else '')
    return res


def main(argv=None):
    import argparse
    import sys
    ap = argparse.ArgumentParser(description='BG / Effect / Rain / Join model archives from the PC release')
    ap.add_argument('what', choices=['bg', 'effect', 'rain', 'join'])
    ap.add_argument('--pc-root', required=True)
    ap.add_argument('--out', required=True, help='output directory')
    ap.add_argument('--placement-dir', help='module B placement maps (join)')
    ap.add_argument('--no-textures', action='store_true')
    ap.add_argument('--verify-against', help='ARM Data directory')
    a = ap.parse_args(argv)
    os.makedirs(a.out, exist_ok=True)
    jobs = []
    if a.what == 'bg':
        jobs = [(n, build_bg_archive(a.pc_root, n)) for n in ('BG', 'BG0', 'BG1')]
    elif a.what == 'effect':
        jobs = [('Effect', build_effect_archive(a.pc_root, not a.no_textures))]
    elif a.what == 'rain':
        jobs = [('Rain', build_rain_archive(a.pc_root, not a.no_textures))]
    else:
        try:
            from . import models_lines as L
        except ImportError:
            import models_lines as L
        jobs = [('JoinModel', build_join_archive(a.pc_root, L.PlacementIndex(a.placement_dir, 'JoinModel', 'D'), a.placement_dir))]
    for name, data in jobs:
        with open(os.path.join(a.out, name + '.aar'), 'wb') as f:
            f.write(data)
        print('%s.aar: %d bytes' % (name, len(data)))
        if a.verify_against:
            with open(os.path.join(a.verify_against, name + '.aar'), 'rb') as f:
                arm = f.read()
            from collections import Counter
            res = verify_archive(data, arm)
            print('  ', dict(Counter(res.values())))
    return 0


if __name__ == '__main__':
    import sys
    sys.exit(main())
