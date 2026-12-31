"""Model-level comparison of a rebuilt ALMS entry with the ARM build's entry (module W1).

The scenery models are compared as a whole, independently of how the vertices are split into blocks: every vertex
is keyed by (atlas plane id of its block, world position, normal, uv); the ARM vertices are matched to ours by plane
and position (tolerance = two quantisation steps), triangles are compared as sets of matched vertex triples.  Per
model the verdict is the strongest level that holds:

    byte-identical   the two entry byte strings are equal
    full             every ARM vertex has a match with the same plane, uv within 2 units and the same triangle SET
                     (all triangles of the ARM appear in ours and vice versa); normals may differ (reported apart)
    geometry         positions and triangle sets agree but uv / plane assignments differ
    differs          anything else
    (independent flag `structure`: same flags / material records / texture table / block count, per block the same
    plane, vertex count and index count; geometry may still differ in order and within quantisation)
"""

import math
import struct
from collections import Counter, defaultdict

try:
    from . import libalms
except ImportError:
    import libalms

_LIT = struct.unpack('<f', struct.pack('<I', 0x38000100))[0]


def _f32(x):
    return struct.unpack('<f', struct.pack('<f', x))[0]


def model_vertices(m):
    """[(block index, plane id, (x, y, z), normal, uv)] of every vertex of a libalms.AlmsModel"""
    cx, cy, cz, ext = m.sphere
    s = _f32(_f32(ext) * _LIT)
    out = []
    for bi, b in enumerate(m.blocks):
        mt = m.materials[b.material]
        slots = mt.slots
        plane = m.texture_ids[min(slots[0], len(m.texture_ids) - 1)] if (slots and m.texture_ids) else 0
        for i, p in enumerate(b.pos):
            out.append((bi, plane, (p[0] * s + cx, p[1] * s + cy, p[2] * s + cz), tuple(b.normal[i]),
                        tuple(b.uv[i]) if b.uv else (0, 0)))
    return out


def model_triangles(m):
    """[(block, i, j, k)] vertex numbers are global (block offsets applied)"""
    out = []
    base = 0
    for bi, b in enumerate(m.blocks):
        idx = b.index
        for t in range(0, len(idx) - 2, 3):
            out.append((base + idx[t], base + idx[t + 1], base + idx[t + 2]))
        base += len(b.pos)
    return out


def compare_models(mine_bytes, arm_bytes):
    """-> dict of metrics (see module docstring)"""
    r = {'byte_identical': mine_bytes == arm_bytes}
    mine = libalms.parse_alms(mine_bytes)
    arm = libalms.parse_alms(arm_bytes)
    r['flags_equal'] = mine.flags == arm.flags
    r['nmat_equal'] = len(mine.materials) == len(arm.materials)
    r['ntex_equal'] = len(mine.texture_ids) == len(arm.texture_ids)
    r['materials_equal'] = [x.raw for x in mine.materials] == [x.raw for x in arm.materials]
    r['tex_table_equal'] = list(mine.texture_ids) == list(arm.texture_ids)
    r['tex_set_equal'] = sorted(set(mine.texture_ids)) == sorted(set(arm.texture_ids))
    r['nblk_equal'] = len(mine.blocks) == len(arm.blocks)
    mv = model_vertices(mine)
    av = model_vertices(arm)
    canon = {}
    canon_m = []
    pclass = {}
    pos_m = []
    for j, v in enumerate(mv):
        canon_m.append(canon.setdefault((v[1], v[2], v[3], v[4]), j))
        pos_m.append(pclass.setdefault(v[2], j))

    def sig(m):
        return [(len(b.pos), len(b.index), m.texture_ids[min(m.materials[b.material].slots[0], len(m.texture_ids) - 1)]
                 if (m.materials[b.material].slots and m.texture_ids) else 0) for b in m.blocks]
    r['block_sig_equal'] = sig(mine) == sig(arm)
    r['block_vertex_counts_equal'] = [len(b.pos) for b in mine.blocks] == [len(b.pos) for b in arm.blocks]
    r['block_planes_equal'] = [x[2] for x in sig(mine)] == [x[2] for x in sig(arm)]
    r['nvert'] = (len(mv), len(av))
    r['ntri'] = (len(model_triangles(mine)), len(model_triangles(arm)))
    # match ARM vertices to ours
    tol = 2.2 * max(_f32(_f32(mine.sphere[3]) * _LIT), _f32(_f32(arm.sphere[3]) * _LIT)) + 1e-5
    cs = max(tol * 2, 0.004)
    grid = defaultdict(list)
    for j, v in enumerate(mv):
        p = v[2]
        grid[(v[1], int(math.floor(p[0] / cs)), int(math.floor(p[1] / cs)), int(math.floor(p[2] / cs)))].append(j)
    amap = []
    r['unmatched'] = 0
    r['uv_exact'] = 0
    r['uv_near'] = 0
    r['normal_exact'] = 0
    r['plane_missing'] = 0
    for v in av:
        p = v[2]
        c0 = (int(math.floor(p[0] / cs)), int(math.floor(p[1] / cs)), int(math.floor(p[2] / cs)))
        best = None
        for dx in (-1, 0, 1):
            for dy in (-1, 0, 1):
                for dz in (-1, 0, 1):
                    for j in grid.get((v[1], c0[0] + dx, c0[1] + dy, c0[2] + dz), ()):
                        q = mv[j][2]
                        if abs(q[0] - p[0]) > tol or abs(q[1] - p[1]) > tol or abs(q[2] - p[2]) > tol:
                            continue
                        du = max(abs(mv[j][4][0] - v[4][0]), abs(mv[j][4][1] - v[4][1]))
                        dn = max(abs(mv[j][3][k] - v[3][k]) for k in range(3))
                        sc = du + 4 * dn + max(abs(q[0] - p[0]), abs(q[1] - p[1]), abs(q[2] - p[2])) / tol
                        if best is None or sc < best[0]:
                            best = (sc, j, du, dn)
        if best is None:
            amap.append(None)
            r['unmatched'] += 1
            continue
        amap.append(best[1])
        r['uv_exact'] += best[2] == 0
        r['uv_near'] += best[2] <= 2
        r['normal_exact'] += best[3] == 0
    at = Counter()
    atri = model_triangles(arm)
    for t in atri:
        m3 = tuple(None if amap[x] is None else canon_m[amap[x]] for x in t)
        if None not in m3:
            at[tuple(sorted(m3))] += 1
    mt = Counter(tuple(sorted(canon_m[x] for x in t)) for t in model_triangles(mine))
    r['tri_only_arm'] = sum((at - mt).values())
    r['tri_only_mine'] = sum((mt - at).values())
    r['tri_set_equal'] = r['tri_only_arm'] == 0 and r['tri_only_mine'] == 0 and r['unmatched'] == 0
    # geometry-only comparison: the same matching without the atlas plane (positions, normals, triangle sets)
    ggrid = defaultdict(list)
    for j, v in enumerate(mv):
        p = v[2]
        ggrid[(int(math.floor(p[0] / cs)), int(math.floor(p[1] / cs)), int(math.floor(p[2] / cs)))].append(j)
    gmap = []
    r['geom_unmatched'] = 0
    r['geom_normal_exact'] = 0
    for v in av:
        p = v[2]
        c0 = (int(math.floor(p[0] / cs)), int(math.floor(p[1] / cs)), int(math.floor(p[2] / cs)))
        best = None
        n_eq = False
        for dx in (-1, 0, 1):
            for dy in (-1, 0, 1):
                for dz in (-1, 0, 1):
                    for j in ggrid.get((c0[0] + dx, c0[1] + dy, c0[2] + dz), ()):
                        q = mv[j][2]
                        d = max(abs(q[0] - p[0]), abs(q[1] - p[1]), abs(q[2] - p[2]))
                        if d > tol:
                            continue
                        n_eq = n_eq or mv[j][3] == v[3]
                        if best is None or d < best[0]:
                            best = (d, j)
        if best is None:
            gmap.append(None)
            r['geom_unmatched'] += 1
            continue
        gmap.append(best[1])
        r['geom_normal_exact'] += n_eq
    # our vertices that are closer than ~1.6 quantisation steps are one position (the ARM merges source vertices that the
    # PS2 floats keep a quantum apart): union them before comparing triangle sets
    parent = list(range(len(mv)))

    def find(x):
        while parent[x] != x:
            parent[x] = parent[parent[x]]
            x = parent[x]
        return x
    mtol = 1.6 * max(_f32(_f32(mine.sphere[3]) * _LIT), _f32(_f32(arm.sphere[3]) * _LIT))
    for j, v in enumerate(mv):
        p = v[2]
        c0 = (int(math.floor(p[0] / cs)), int(math.floor(p[1] / cs)), int(math.floor(p[2] / cs)))
        for dx in (-1, 0, 1):
            for dy in (-1, 0, 1):
                for dz in (-1, 0, 1):
                    for j2 in ggrid.get((c0[0] + dx, c0[1] + dy, c0[2] + dz), ()):
                        if j2 < j:
                            q = mv[j2][2]
                            if abs(q[0] - p[0]) <= mtol and abs(q[1] - p[1]) <= mtol and abs(q[2] - p[2]) <= mtol:
                                parent[find(j)] = find(j2)
    gt = Counter()
    for t in atri:
        m3 = tuple(None if gmap[x] is None else find(gmap[x]) for x in t)
        if None not in m3:
            gt[tuple(sorted(m3))] += 1
    gm = Counter(tuple(sorted(find(x) for x in t)) for t in model_triangles(mine))
    r['geom_tri_only_arm'] = sum((gt - gm).values())
    r['geom_tri_only_mine'] = sum((gm - gt).values())
    r['geom_equal'] = r['geom_unmatched'] == 0 and r['geom_tri_only_arm'] == 0 and r['geom_tri_only_mine'] == 0
    r['uv_all_near'] = r['uv_near'] == len(av)
    r['structure'] = (r['flags_equal'] and r['materials_equal'] and r['tex_table_equal'] and r['nblk_equal']
                      and r['block_sig_equal'])
    if r['byte_identical']:
        r['verdict'] = 'byte-identical'
    elif r['geom_equal'] and r['unmatched'] == 0 and r['uv_all_near']:
        r['verdict'] = 'full'
    elif r['geom_equal']:
        r['verdict'] = 'geometry'
    else:
        r['verdict'] = 'differs'
    return r


# ---------------------------------------------------------------------------
# archive level
# ---------------------------------------------------------------------------
_ARCH = {}


def _entry_task(eid):
    mine = _ARCH['mine'].get(eid)
    arm = _ARCH['arm'][eid]
    if mine is None:
        return eid, None
    try:
        return eid, compare_models(mine.data, arm.data)
    except Exception as ex:          # a model that does not parse is a finding, not a crash
        return eid, {'verdict': 'error', 'error': repr(ex)}


def verify_model_archive(mine_bytes, arm_bytes, libaar, jobs=1):
    """Compare a rebuilt scenery model archive with the ARM file -> Counter of per-archive metrics.

    Counters: ids / names / aod bytes, per-model verdicts (byte-identical, full, geometry, differs, error), the
    independent `structure` flag, vertex-level totals (vertices of the ARM, matched, uv exact / near, normals exact)."""
    mine = libaar.parse_aar(mine_bytes)
    arm = libaar.parse_aar(arm_bytes)
    t = Counter()
    t['file bytes identical'] += mine_bytes == arm_bytes
    mi = dict((e.id, e) for e in mine.entries)
    ai = dict((e.id, e) for e in arm.entries)
    t['entries arm'] = len(ai)
    t['entries mine'] = len(mi)
    t['entries in both'] = len(set(mi) & set(ai))
    t['entries only in arm'] = len(set(ai) - set(mi))
    t['entries only in mine'] = len(set(mi) - set(ai))
    amss = [i for i in ai if (i >> 24) == 0x44]
    for i in ai:
        m = mi.get(i)
        if m is None:
            continue
        t['names equal'] += m.name == ai[i].name
        t['names equal (case-insensitive)'] += m.name.lower() == ai[i].name.lower()
        if (i >> 24) == 0x43:
            t['aod in both'] += 1
            t['aod identical'] += m.data == ai[i].data
    _ARCH['mine'] = mi
    _ARCH['arm'] = ai
    if jobs > 1:
        import multiprocessing
        with multiprocessing.get_context('fork').Pool(jobs) as pool:
            results = list(pool.imap_unordered(_entry_task, amss, chunksize=16))
    else:
        results = [_entry_task(i) for i in amss]
    for eid, r in results:
        if r is None:
            continue
        t['ams compared'] += 1
        t['verdict ' + r['verdict']] += 1
        if r['verdict'] == 'error':
            continue
        for f in ('structure', 'geom_equal', 'uv_all_near', 'flags_equal', 'tex_table_equal', 'nblk_equal', 'block_sig_equal',
                  'block_planes_equal', 'materials_equal'):
            t[f] += bool(r[f])
        t['vertices arm'] += r['nvert'][1]
        t['vertices mine'] += r['nvert'][0]
        t['vertices matched (plane + position)'] += r['nvert'][1] - r['unmatched']
        t['vertices uv exact'] += r['uv_exact']
        t['vertices uv within 2'] += r['uv_near']
        t['vertices normal exact'] += r['geom_normal_exact']
        t['triangles arm'] += r['ntri'][1]
        t['triangles mine'] += r['ntri'][0]
    _ARCH.clear()
    return t
