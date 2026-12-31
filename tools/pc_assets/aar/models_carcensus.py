"""Census of the car uv errors (module CA, development-time oracle: reads the ARM Data).

For every ARM car part the ARM triangles are matched to the PS2 triangles (models_carfit.match_part), so every ARM vertex is paired with the
PS2 vertex instance it came from.  The converter's own uv (models_cars.convert_part with its `trace` hook) is compared with the ARM's, per
vertex, and every polygon that is not exact gets ONE reason; a part (= one ARM block) is exact when all its vertices are.

Reasons (first match wins; `INFO` = information that the PC data does not carry, `META` = decided by the ARM placement metadata, `RULE` = a PC rule fixes it):

    unplaced        the texture has no atlas block (pred (0, 0))                                   META
    const           the part is environment-mapped: every polygon of the texture sits on the block origin in the ARM     META (`part_const`)
    no record       every vertex off, and NO record of the placement map explains the polygon                          META / re-textured
    wrong block     every vertex off, another record of the SAME image explains it exactly: the ARM chooses the block per source object   META (`tx_blocks`)
    re-uv           every vertex off, no single tile origin fits (the ARM re-mapped the polygon onto other texels: baked / re-textured art) INFO
    fold            all vertices one tile off in one axis, the other axis right: the PS2 folded the polygon by floor(min), the ARM kept
                    the integer part of the source (polygons that start at exactly 0)                                      INFO
    snap            a vertex at an exact integer (raw % 4096 == 0) is off by more than 2 units: the PS2 exporter snapped a source value within a few
                    percent of an integer to it, the ARM kept the source                                                  INFO
    other           some vertices off by more than 2 units, not at an integer                                              INFO
    rounding        every vertex within 2 units (nearly always 1 unit in v): the PS2 value is floor(4096 s), the position of s inside
                    its step decides the ARM's round(); `short_decimal_offset` / `planar_source_offsets` are the rules that exist  INFO

    cd tools/pc_assets && python3 -m aar.models_carcensus --pc-root PC --arm-data ARM --placement-dir DIR [--only Chu02_2 ...] [--json OUT]
"""

import argparse
import json
import os
import sys
from collections import Counter, defaultdict

try:
    from . import models_carfit as F
    from . import models_cars as C
    from . import models_geom as G
    from . import models_ps2 as P
    from . import models as M
except ImportError:
    import models_carfit as F
    import models_cars as C
    import models_geom as G
    import models_ps2 as P
    import models as M

REASONS = ['unplaced', 'const', 'no record', 'wrong block', 're-uv', 'fold', 'snap', 'other', 'rounding']
KIND = {'unplaced': 'META', 'const': 'META', 'no record': 'META', 'wrong block': 'META', 're-uv': 'INFO', 'fold': 'INFO', 'snap': 'INFO', 'other': 'INFO',
        'rounding': 'INFO'}
VISIBLE = 2        # atlas units: an error above this moves a texel


def vertex_rows(pc_root, arm_data, name, rank, placement_dir):
    """one dict per ARM triangle vertex: key (part key), poly (PS2 polygon id), inst (PS2 vertex instance), tx, raw (PS2 uv), arm (ARM uv), pred
    (the converter's uv), blk (the chosen record's geometry), const (part_const), ku, kv (the polygon's fold)"""
    arm = F.arm_alms(arm_data, name)
    slots = C.load_car_pack(pc_root, name)
    cp = M.placement_uvmaps(os.path.join(placement_dir, name + 'TexD.json'))
    tex_key = C.car_key_base(rank)
    origin = C.SLOT_ORIGIN.get(name, 0)
    layout = C.SLOT_LAYOUT.get(name)
    jobs = []
    if layout is None:
        for s0, recs in enumerate(slots):
            jobs.append((None, s0, s0 + origin, recs, cp))
    else:
        cache = {}
        for src, s0, s in layout:
            if src is None:
                jobs.append((None, s0, s, slots[s0], cp))
            else:
                if src not in cache:
                    cache[src] = (C.load_car_pack(pc_root, src), C._borrowed(cp, src))
                ss, um = cache[src]
                jobs.append((src, s0, s, ss[s0] if s0 < len(ss) else [], um or {}))
    rows = []
    for src, s0, s, recs, um in jobs:
        for p, rec in enumerate(recs):
            key = C.part_key(rank, s, p)
            alms = arm.get(key)
            if alms is None:
                continue
            pr = P.decode_record(rec)
            tr = []
            C.convert_part(pr, um, tex_key, part_id=((s0, p) if src is None else None), trace=tr)
            tris, vinst, matches = F.match_part(pr, alms)
            blk = alms.blocks[0]
            taken = set()          # one ARM triangle per PS2 triangle where possible: coincident double-sided copies have two ARM triangles with other uv
            for ai, cand in enumerate(matches):
                av = blk.idx[3 * ai:3 * ai + 3]
                best = None
                for ti, perm in cand:
                    t = tris[ti]
                    d = 0.0
                    for j in range(3):
                        pn = G.ps2_normal(vinst[t[perm[j]]][1])
                        if pn is None:
                            continue
                        an = F._unit(blk.nrm[av[j]])
                        d += sum((pn[k] - an[k]) ** 2 for k in range(3))
                    key_ = (ti in taken, d)
                    if best is None or key_ < best[0]:
                        best = (key_, ti, perm)
                if best is None:
                    continue
                _, ti, perm = best
                taken.add(ti)
                t = tris[ti]
                T = tr[t[3]]
                for j in range(3):
                    inst = t[perm[j]]
                    vi = vinst[inst]
                    b = T['blk']
                    rows.append(dict(key=key, part_id=((s0, p) if src is None else None), poly=t[3], inst=inst, tx=vi[3], raw=vi[2], arm=tuple(blk.uv[av[j]]), pred=T['pred'].get(inst),
                                     blk=None if b is None else (b.x, b.y, b.w, b.h, b.tile_w, b.tile_h, b.u0, b.v0, b.pw, b.ph),
                                     const=T['const'], ku=T['ku'], kv=T['kv']))
    return rows, cp


def exceptions(rows):
    """The ARM uv of every vertex that the rules do not reproduce, as the `uv_exc` table of a completed placement map:
    {"slot:part": {"polygon:instance": [u, v]}} ((slot, part) = the PC pack's slot index and record index, as `part_const`).  This is ARM-DERIVED
    metadata (it copies the oracle's answer for the vertices where the PC data does not decide it): keep it outside git, report it apart."""
    out = {}
    for r in rows:
        if r['pred'] is not None and r['pred'] != r['arm'] and r['part_id'] is not None:
            out.setdefault('%d:%d' % r['part_id'], {})['%d:%d' % (r['poly'], r['inst'])] = list(r['arm'])
    return out


def _explainers(cp, tx, rs):
    """records of the texture's image that reproduce every vertex of the polygon within 2 units (an exact block choice)"""
    out = []
    for b in cp.cands.get(tx, ()):
        ok = True
        for r in rs:
            au = (b.x - b.u0 + (r['raw'][0] - r['ku']) / 4096.0 * b.tile_w) / b.pw * 4096.0
            av = (b.y - b.v0 + (r['raw'][1] - r['kv']) / 4096.0 * b.tile_h) / b.ph * 4096.0
            if abs(au - r['arm'][0]) > 2.0 or abs(av - r['arm'][1]) > 2.0:
                ok = False
                break
        if ok:
            out.append(b)
    return out


def classify_polygon(rs, cp):
    """reason of one polygon (rows of its vertices) or None when exact"""
    r0 = rs[0]
    if all(r['pred'] == r['arm'] for r in rs):
        return None
    if r0['blk'] is None:
        return 'unplaced'
    if r0['const']:
        return 'const'
    big = [r for r in rs if abs(r['pred'][0] - r['arm'][0]) > VISIBLE or abs(r['pred'][1] - r['arm'][1]) > VISIBLE]
    if not big:
        return 'rounding'
    x, y, w, h, tw, th, u0, v0, pw, ph = r0['blk']
    if len(big) == len(rs):
        ex = _explainers(cp, r0['tx'], rs)
        if ex:
            return 'wrong block'
        # a whole-tile shift in one axis with the other axis right = the lost integer part of the source
        for ax, tile, pl in ((0, tw, pw), (1, th, ph)):
            devs = [(r['arm'][ax] - r['pred'][ax]) * pl / 4096.0 / tile for r in rs]
            m = round(sum(devs) / len(devs))
            other = 1 - ax
            if m != 0 and all(abs(d - m) < 0.05 for d in devs) and all(abs(r['arm'][other] - r['pred'][other]) <= VISIBLE for r in rs):
                return 'fold'
        # one tile origin for every vertex, but in no record: a block the placement map lacks
        xs = [r['arm'][0] * pw / 4096.0 - (r['raw'][0] - r['ku']) / 4096.0 * tw for r in rs]
        ys = [r['arm'][1] * ph / 4096.0 - (r['raw'][1] - r['kv']) / 4096.0 * th for r in rs]
        if max(xs) - min(xs) < 1.0 and max(ys) - min(ys) < 1.0:
            return 'no record'
        return 're-uv'
    # part of the polygon off: whole-tile shifts of the vertices at integers, or snapped integer vertices
    if all(r['raw'][0] % 4096 == 0 or r['raw'][1] % 4096 == 0 for r in big):
        for ax, tile, pl in ((0, tw, pw), (1, th, ph)):
            devs = [(r['arm'][ax] - r['pred'][ax]) * pl / 4096.0 / tile for r in big]
            if all(abs(d - round(d)) < 0.05 and round(d) != 0 for d in devs):
                return 'fold'
        return 'snap'
    return 'other'


def census(pc_root, arm_data, names, placement_dir, log=None):
    """-> dict with per-reason part counts, exclusive counts, vertex rows and visible rows, exact parts, ..."""
    all_names = M.car_names(pc_root)
    parts = defaultdict(set)          # (archive, key) -> reasons
    nparts = set()
    vrows = Counter()
    vvis = Counter()
    nrows = 0
    nexact_rows = 0
    for name in names:
        rank = all_names.index(name)
        rows, cp = vertex_rows(pc_root, arm_data, name, rank, placement_dir)
        polys = defaultdict(list)
        for r in rows:
            polys[(r['key'], r['poly'])].append(r)
            nparts.add((name, r['key']))
        nrows += len(rows)
        for (key, poly), rs in polys.items():
            why = classify_polygon(rs, cp)
            nexact_rows += sum(1 for r in rs if r['pred'] == r['arm'])
            if why is None:
                continue
            parts[(name, key)].add(why)
            bad = [r for r in rs if r['pred'] != r['arm']]
            vrows[why] += len(bad)
            vvis[why] += sum(1 for r in bad if abs(r['pred'][0] - r['arm'][0]) > VISIBLE or abs(r['pred'][1] - r['arm'][1]) > VISIBLE)
        if log:
            log('%s: %d vertex rows' % (name, len(rows)))
    out = dict(parts=len(nparts), exact_parts=len(nparts) - len(parts), vertex_rows=nrows, exact_rows=nexact_rows, reasons={})
    for why in REASONS:
        affected = [k for k, s in parts.items() if why in s]
        only = [k for k in affected if len(parts[k]) == 1]
        out['reasons'][why] = dict(kind=KIND[why], parts=len(affected), only=len(only), vertex_rows=vrows[why], visible_rows=vvis[why])
    return out


def format_table(res):
    lines = ['parts %d, exact %d (%.1f %%); vertex rows %d, exact %d (%.2f %%)' % (
        res['parts'], res['exact_parts'], 100.0 * res['exact_parts'] / res['parts'], res['vertex_rows'], res['exact_rows'],
        100.0 * res['exact_rows'] / res['vertex_rows'])]
    lines.append('%-12s %-5s %8s %9s %12s %13s' % ('reason', 'class', 'parts', 'only this', 'vertex rows', 'visible rows'))
    for why in REASONS:
        r = res['reasons'][why]
        lines.append('%-12s %-5s %8d %9d %12d %13d' % (why, r['kind'], r['parts'], r['only'], r['vertex_rows'], r['visible_rows']))
    return '\n'.join(lines)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--pc-root', required=True)
    ap.add_argument('--arm-data', required=True)
    ap.add_argument('--placement-dir', required=True)
    ap.add_argument('--only', nargs='*')
    ap.add_argument('--json')
    ap.add_argument('--write-exc', help='directory: write copies of the placement maps with the `uv_exc` table (ARM-derived metadata, outside git)')
    ap.add_argument('--set', nargs='*', default=[], help='module settings NAME=VALUE (models_cars / models_geom), e.g. PLANAR_PARTIAL=0.5')
    a = ap.parse_args(argv)
    import ast
    for s in a.set:
        k, v = s.split('=', 1)
        mod = G if hasattr(G, k) and not hasattr(C, k) else C
        setattr(mod, k, ast.literal_eval(v))
    names = a.only or M.car_names(a.pc_root)
    if a.write_exc:
        os.makedirs(a.write_exc, exist_ok=True)
        allnames = M.car_names(a.pc_root)
        for name in names:
            rows, _ = vertex_rows(a.pc_root, a.arm_data, name, allnames.index(name), a.placement_dir)
            for sfx in ('D', 'N'):
                pj = os.path.join(a.placement_dir, '%sTex%s.json' % (name, sfx))
                if os.path.exists(pj):
                    with open(pj) as f:
                        pl = json.load(f)
                    if sfx == 'D':
                        pl['uv_exc'] = exceptions(rows)
                    with open(os.path.join(a.write_exc, os.path.basename(pj)), 'w') as f:
                        json.dump(pl, f)
            print('%s: %d exceptions' % (name, sum(len(v) for v in exceptions(rows).values())), file=sys.stderr)
        return 0
    res = census(a.pc_root, a.arm_data, names, a.placement_dir, log=lambda s: print(s, file=sys.stderr))
    print(format_table(res))
    if a.json:
        with open(a.json, 'w') as f:
            json.dump(res, f, indent=1)
    return 0


if __name__ == '__main__':
    sys.exit(main())
