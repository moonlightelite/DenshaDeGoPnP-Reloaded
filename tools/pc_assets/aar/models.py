"""Module C driver: rebuild model archives from the PC release's data, verify against the ARM files.

    python3 models.py cars  --pc-root /path/to/cab_files --placement-dir DIR --out OUT_DIR
                            [--only Chu02_3 ...] [--verify-against ARM_DATA] [--uv-usage DIR]

``scenery``   the five line archives ``<Line>Model.aar`` (aar.model) from ``cddata/mapdata/<line>_D/areapacNN.dat`` and the
              map-atlas placements (``<Line>TextureD<k>.json``); ``--jobs N`` worker processes
``bg`` / ``effect`` / ``rain`` / ``join``  BG.aar / BG0.aar / BG1.aar, Effect.aar, Rain.aar, JoinModel.aar (``models_misc``)
``uvusage-scenery``  per-image uv usage (tile units, folded) over every record of the line's area packs: input for the
              atlas packer (``<out>/<Archive>.json``)
``cars``      the 93 car archives (aar.section) from ``cddata/trm/*.dat`` and the atlas placement maps of module B
              (``<Car>TexD.json``, schema in INTERFACES.md).  Deterministic.
``--verify-against ARM_DATA``  per archive: entries identical / ids / names / ALOD bytes / ALMS functional metrics
              (vertex count, triangle count, triangle SET equality under vertex matching, position, uv and normal
              agreement, material and texture table sizes).  The ARM files are only read for this comparison.

Library use (``import aar.models``): ``build_cars``, ``verify_car_archive``, ``placement_uvmaps``.
"""

import json
import math
import os
import struct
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

LIT = struct.unpack('<f', struct.pack('<I', 0x38000100))[0]


def car_names(pc_root):
    return sorted(f[:-4] for f in os.listdir(os.path.join(pc_root, 'cddata', 'trm')) if f.lower().endswith('.dat'))


PHASE = True        # W2: honour the tile phase / crop origin of the placement records (src_rect), see placement_uvmaps


def placement_uvmaps(placement_json, phase=None):
    """module B's placement map (<Car>TexD.json) -> models_cars.CarPlacement (a {txm index: UvMap} dict that also carries every
    texture's list of atlas blocks; the UV of a PS2 texture is (x + u * tile_w) / plane_w with u in tile units, see INTERFACES.md C-UV).

    phase (default: PHASE): a record whose lattice starts INSIDE the tile (a partial first tile, or a crop that starts at texel u0 of the
    tile: `src_rect` = [u0, v0, ...]) has its first whole tile at x - u0, not at x: u_atlas = x + (u_texel - u0)."""
    if phase is None:
        phase = PHASE
    with open(placement_json) as f:
        pl = json.load(f)
    cp = C.CarPlacement(pl, phase=phase)
    cp.source_path = os.path.abspath(placement_json)
    return cp


def build_cars(pc_root, placement_dir, out_dir, only=None, log=print):
    names = car_names(pc_root)
    os.makedirs(out_dir, exist_ok=True)
    done = []
    for rank, name in enumerate(names):
        if only and name not in only:
            continue
        pj = os.path.join(placement_dir, name + 'TexD.json')
        if not os.path.exists(pj):
            log('%s: no placement map %s, skipped' % (name, pj))
            continue
        data = C.build_car_archive(pc_root, name, rank, placement_uvmaps(pj))
        with open(os.path.join(out_dir, name + '.aar'), 'wb') as f:
            f.write(data)
        done.append(name)
        log('%s: %d bytes' % (name, len(data)))
    return done


# ---------------------------------------------------------------------------
# verification
# ---------------------------------------------------------------------------
def _deq(a, blk):
    s = G.f32(a.scale) * LIT
    return [tuple(p[k] * s + a.off[k] for k in range(3)) for p in blk.raw_pos]


def compare_blocks(mine, arm, mb, ab):
    """vertex matching (position within 2 quantisation steps, nearest uv / normal) and set comparison of two blocks"""
    tol = max(0.0008, 2.2 * max(arm.scale, mine.scale) / 32767.0)
    cs = max(0.004, 2 * tol)
    mp, ap = _deq(mine, mb), _deq(arm, ab)
    grid = defaultdict(list)
    for j, p in enumerate(mp):
        grid[tuple(int(math.floor(c / cs)) for c in p)].append(j)
    amap = []
    r = {'nv': (len(mb.raw_pos), len(ab.raw_pos)), 'nt': (len(mb.idx) // 3, len(ab.idx) // 3),
         'unmatched': 0, 'maxpos': 0.0, 'uvmax': 0, 'nrm_eq': 0}
    for i, p in enumerate(ap):
        cell = tuple(int(math.floor(c / cs)) for c in p)
        best = None
        for dx in (-1, 0, 1):
            for dy in (-1, 0, 1):
                for dz in (-1, 0, 1):
                    for j in grid.get((cell[0] + dx, cell[1] + dy, cell[2] + dz), ()):
                        dp = max(abs(mp[j][k] - p[k]) for k in range(3))
                        if dp > tol:
                            continue
                        du = max(abs(mb.uv[j][0] - ab.uv[i][0]), abs(mb.uv[j][1] - ab.uv[i][1])) if ab.uv else 0
                        dn = max(abs(mb.nrm[j][k] - ab.nrm[i][k]) for k in range(3))
                        sc = dp / tol * 0.3 + du * 0.3 + dn * 0.1
                        if best is None or sc < best[0]:
                            best = (sc, j, dp, du, dn)
        if best is None:
            amap.append(None)
            r['unmatched'] += 1
            continue
        amap.append(best[1])
        r['maxpos'] = max(r['maxpos'], best[2])
        r['uvmax'] = max(r['uvmax'], best[3])
        r['nrm_eq'] += best[4] == 0
    at = Counter()
    for t in range(0, len(ab.idx) - 2, 3):
        m = tuple(amap[v] for v in ab.idx[t:t + 3])
        if None not in m:
            at[tuple(sorted(m))] += 1
    mt = Counter(tuple(sorted(mb.idx[t:t + 3])) for t in range(0, len(mb.idx) - 2, 3))
    r['tri_only_arm'] = sum((at - mt).values())
    r['tri_only_mine'] = sum((mt - at).values())
    r['geometry_identical'] = (mb.idx == ab.idx and mb.raw_pos == ab.raw_pos and mb.nrm == ab.nrm and mb.uv == ab.uv)
    return r


def verify_car_archive(mine_bytes, arm_bytes, libaar):
    """compare a rebuilt car archive with the ARM file: returns a metrics Counter"""
    mine = libaar.parse_aar(mine_bytes)
    arm = libaar.parse_aar(arm_bytes)
    t = Counter()
    mi = {e.id: e for e in mine.entries}
    ai = {e.id: e for e in arm.entries}
    t['file bytes identical'] += mine_bytes == arm_bytes
    t['entries mine'] = len(mi)
    t['entries arm'] = len(ai)
    t['ids identical'] += set(mi) == set(ai)
    t['directory order identical'] += [e.id for e in mine.entries] == [e.id for e in arm.entries]
    for i, e in ai.items():
        m = mi.get(i)
        if m is None:
            t['entries missing'] += 1
            continue
        t['names equal'] += m.name == e.name
        if (i >> 24) == 0x43:
            t['aod'] += 1
            t['aod identical'] += m.data == e.data
        elif (i >> 24) == 0x44:
            t['ams'] += 1
            ident = m.data == e.data
            t['ams identical'] += ident
            a = MA.parse_alms(e.data)
            b = MA.parse_alms(m.data)
            t['header flags equal'] += a.flags == b.flags
            t['nmat equal'] += len(a.materials) == len(b.materials)
            t['ntex equal'] += len(a.tex_ids) == len(b.tex_ids)
            t['tex ids equal'] += a.tex_ids[:1] == b.tex_ids[:1]
            t['nblk equal'] += len(a.blocks) == len(b.blocks)
            if len(a.blocks) == len(b.blocks):
                for ab, mb in zip(a.blocks, b.blocks):
                    r = compare_blocks(b, a, mb, ab)
                    t['blocks'] += 1
                    t['block vertex count equal'] += r['nv'][0] == r['nv'][1]
                    t['block triangle count equal'] += r['nt'][0] == r['nt'][1]
                    t['block triangle set equal'] += r['tri_only_arm'] == 0 and r['tri_only_mine'] == 0
                    t['block uv exact'] += r['uvmax'] == 0
                    t['block geometry identical'] += r['geometry_identical']
                    t['vertices arm'] += r['nv'][1]
                    t['vertices unmatched'] += r['unmatched']
                    t['vertices normal exact'] += r['nrm_eq']
                    t['max position error um'] = max(t['max position error um'], int(r['maxpos'] * 1e6))
    return t


def verdict(t):
    """one word per archive: byte-identical | entry-identical | functional | ids-differ | missing-entries
    (functional = same entry ids, every part has the ARM's triangle count in each block; geometry equivalent to
    within quantisation, uv bounded by the placement maps)"""
    if t['file bytes identical']:
        return 'byte-identical'
    if t['ams'] and t['ams identical'] == t['ams'] and t['aod identical'] == t['aod'] and t['ids identical']:
        return 'entry-identical'
    if not t['ids identical']:
        return 'missing-entries' if t['entries missing'] else 'ids-differ'
    if t['blocks'] and t['block triangle count equal'] == t['blocks']:
        return 'functional'
    return 'differs'


SCENERY_ARCHIVES = ['YamanoteAModel', 'YamanoteBModel', 'ChuoModel', 'OsakaModel', 'TokaidoModel']


def build_scenery(pc_root, placement_dir, out_dir, only=None, jobs=1, variant='D', log=print, rails=False, extra_tables=None):
    """the five line model archives (``<Line>Model.aar``, aar.model) from the PC area packs and module B's map-atlas
    placements; returns {archive: stats Counter}"""
    try:
        from . import models_lines as L
    except ImportError:
        import models_lines as L
    os.makedirs(out_dir, exist_ok=True)
    res = {}
    for archive in SCENERY_ARCHIVES:
        if only and archive not in only:
            continue
        try:
            pl = L.PlacementIndex(placement_dir, archive, variant)
        except (IOError, KeyError) as ex:
            log('%s: skipped (%s)' % (archive, ex))
            continue
        st = Counter()
        extra = []
        if rails or extra_tables:
            try:
                from . import models_extra as X
            except ImportError:
                import models_extra as X
            images = X.ImageIndex(placement_dir, archive, variant)
            if rails:
                extra += list(X.rail_entries(pc_root, archive, images))
                extra += list(X.empty_record_entries(pc_root, archive, images))
            if extra_tables:
                tpath = os.path.join(extra_tables, archive + '.json')
                if os.path.exists(tpath):
                    with open(tpath) as f:
                        extra += list(X.alias_entries(pc_root, json.load(f)['rows'], images))
        st['extra entries'] = len(extra)
        data = L.build_model_archive(pc_root, archive, pl, jobs=jobs, stats=st, extra=extra)
        with open(os.path.join(out_dir, archive + '.aar'), 'wb') as f:
            f.write(data)
        log('%s: %d bytes, %d models, %d without a placed texture, %d signal head variants' % (archive, len(data), st['models'], st['models with an unplaced texture'],
                                                                                   st['signal head variants']))
        res[archive] = st
    return res


def _print_scenery_table(archive, t):
    n = t['ams compared'] or 1
    print('%s' % archive)
    print('  entries: ARM %d, rebuilt %d, in both %d (only ARM %d, only rebuilt %d); names equal %d (case-insensitive %d); aod identical %d of %d' % (
        t['entries arm'], t['entries mine'], t['entries in both'], t['entries only in arm'], t['entries only in mine'], t['names equal'],
        t['names equal (case-insensitive)'], t['aod identical'], t['aod in both']))
    print('  ams compared %d: byte-identical %d, full (geometry + plane + uv) %d, geometry only %d, differs %d, error %d; structure-identical %d' % (
        t['ams compared'], t['verdict byte-identical'], t['verdict full'], t['verdict geometry'], t['verdict differs'], t['verdict error'], t['structure']))
    print('  geometry equal %d (%.1f %%); tex table equal %d, block planes equal %d, block count equal %d, materials equal %d, flags equal %d' % (
        t['geom_equal'], 100.0 * t['geom_equal'] / n, t['tex_table_equal'], t['block_planes_equal'], t['nblk_equal'], t['materials_equal'], t['flags_equal']))
    va = t['vertices arm'] or 1
    print('  vertices: ARM %d, rebuilt %d; matched by plane + position %.2f %%, uv exact %.2f %%, uv within 2 %.2f %%, normal exact %.2f %%; triangles ARM %d, rebuilt %d' % (
        t['vertices arm'], t['vertices mine'], 100.0 * t['vertices matched (plane + position)'] / va, 100.0 * t['vertices uv exact'] / va,
        100.0 * t['vertices uv within 2'] / va, 100.0 * t['vertices normal exact'] / va, t['triangles arm'], t['triangles mine']))


def main(argv=None):
    import argparse
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('what', choices=['cars', 'scenery', 'uvusage-scenery', 'bg', 'effect', 'rain', 'join'])
    ap.add_argument('--pc-root', required=True)
    ap.add_argument('--placement-dir', help='module B placement maps (required for cars, scenery, join)')
    ap.add_argument('--out', required=True)
    ap.add_argument('--only', nargs='*', help='car names (cars) or archives such as YamanoteAModel (scenery)')
    ap.add_argument('--verify-against')
    ap.add_argument('--uv-usage', help='write the per-image UV usage json files (input of module B) to this directory')
    ap.add_argument('--no-phase', action='store_true', help='ignore the src_rect tile phase / crop origin of the placement records (the pre-W2 behaviour)')
    ap.add_argument('--jobs', type=int, default=1, help='worker processes (scenery build and verification)')
    ap.add_argument('--with-rails', action='store_true', help='scenery: add the RL rail models (map.dat[2], PC data only)')
    ap.add_argument('--extra-tables', help='scenery: directory of <Archive>.json source tables (models_extra find): adds the alias entries '
                                           '(ARM-only models whose geometry sits in another record; ids / names are ARM metadata)')
    a = ap.parse_args(argv)
    global PHASE
    PHASE = not a.no_phase
    try:
        from . import libaar
    except ImportError:
        import libaar
    if a.what in ('bg', 'effect', 'rain', 'join'):
        try:
            from . import models_misc as X
        except ImportError:
            import models_misc as X
        args = [a.what, '--pc-root', a.pc_root, '--out', a.out]
        if a.placement_dir:
            args += ['--placement-dir', a.placement_dir]
        if a.verify_against:
            args += ['--verify-against', a.verify_against]
        return X.main(args)
    if a.what in ('cars', 'scenery') and not a.placement_dir:
        ap.error('--placement-dir is required for %s' % a.what)
    if a.what == 'uvusage-scenery':
        try:
            from . import models_lines as L
        except ImportError:
            import models_lines as L
        os.makedirs(a.out, exist_ok=True)
        for archive in SCENERY_ARCHIVES:
            if a.only and archive not in a.only:
                continue
            u = L.uv_usage(a.pc_root, archive)
            with open(os.path.join(a.out, archive + '.json'), 'w') as f:
                json.dump({'archive': archive, 'unit': 'tile', 'images': u}, f)
            print('%s: %d images' % (archive, len(u)))
        return 0
    if a.what == 'scenery':
        built = build_scenery(a.pc_root, a.placement_dir, a.out, a.only, a.jobs, rails=a.with_rails, extra_tables=a.extra_tables)
        if a.verify_against:
            try:
                from . import models_verify as V
            except ImportError:
                import models_verify as V
            for archive in built:
                with open(os.path.join(a.out, archive + '.aar'), 'rb') as f:
                    mine = f.read()
                with open(os.path.join(a.verify_against, archive + '.aar'), 'rb') as f:
                    arm = f.read()
                _print_scenery_table(archive, V.verify_model_archive(mine, arm, libaar, jobs=a.jobs))
        return 0
    if a.uv_usage:
        os.makedirs(a.uv_usage, exist_ok=True)
        for name in car_names(a.pc_root):
            if a.only and name not in a.only:
                continue
            u = C.uv_usage(C.load_car_pack(a.pc_root, name))
            d = {'archive': name, 'pc_source': 'cddata/trm/%s.dat' % name,
                 'images': {str(k): {'umin': v[0], 'umax': v[1], 'vmin': v[2], 'vmax': v[3], 'vertices': v[4]} for k, v in sorted(u.items())}}
            with open(os.path.join(a.uv_usage, name + '.json'), 'w') as f:
                json.dump(d, f, indent=0)
    done = build_cars(a.pc_root, a.placement_dir, a.out, a.only)
    if a.verify_against:
        total = Counter()
        for name in done:
            with open(os.path.join(a.out, name + '.aar'), 'rb') as f:
                mine = f.read()
            with open(os.path.join(a.verify_against, name + '.aar'), 'rb') as f:
                arm = f.read()
            t = verify_car_archive(mine, arm, libaar)
            print('%-10s %-16s entries %d/%d  ids==%s  aod %d/%d  ams identical %d/%d  tri-set %d/%d blocks  vertex-count %d/%d  uv-exact %d/%d' % (
                name, verdict(t), t['entries mine'], t['entries arm'], bool(t['ids identical']), t['aod identical'], t['aod'], t['ams identical'], t['ams'],
                t['block triangle set equal'], t['blocks'], t['block vertex count equal'], t['blocks'], t['block uv exact'], t['blocks']))
            for k, v in t.items():
                if k == 'max position error um':
                    total[k] = max(total[k], v)
                else:
                    total[k] += v
        print('TOTAL', dict(total))
    return 0


if __name__ == '__main__':
    sys.exit(main())
