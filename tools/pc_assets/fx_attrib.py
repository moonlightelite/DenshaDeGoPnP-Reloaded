"""Attribution of the differences between a rebuilt tree's ALMS models and the ARM Data's (round 7, tool of the analysis; needs numpy + scipy).

    python3 tools/pc_assets/fx_attrib.py features --arm ARM_DATA --tree TREE --out FEATURES.jsonl [--jobs 3] [--archives A.aar,B.aar]
    python3 tools/pc_assets/fx_attrib.py summary FEATURES.jsonl

`features` decodes every `.ams` entry of the ARM archives whose bytes differ from the tree's and records, per entry, which decoded fields differ
and by how much (header / materials / texture table / block structure, the model sphere, vertex and triangle counts, index order, then per
matched vertex: position (raw s16 under the ARM sphere, decoded float32), uv, normal) plus the render verdict of `models_draw`.  `summary`
counts the causes per class (scenery / car section / other archive) and per drawn effect.  Nothing is written but the feature records (no payload).
"""

import argparse
import collections
import glob
import json
import math
import multiprocessing
import os
import struct
import sys

import numpy as np

_HERE = os.path.dirname(os.path.abspath(__file__))
_TOOLS = _HERE
if _TOOLS not in sys.path:
    sys.path.insert(0, _TOOLS)

from aar import libaar, libalms, models_draw as D, models_verify as V  # noqa: E402

_LIT = D._LIT
_f32 = D._f32

SCENERY = ('ChuoModel.aar', 'JoinModel.aar', 'OsakaModel.aar', 'TokaidoModel.aar', 'YamanoteAModel.aar', 'YamanoteBModel.aar')


def group_of(name):
    if name in SCENERY:
        return 'scenery:' + name[:-4]
    if name.endswith('TexD.aar') or name.endswith('TexN.aar'):
        return 'skip'
    if len(name) > 5 and name[:3] in ('Chu', 'Tok', 'Osa', 'Yam') and name[3:5].isdigit():
        return 'section'
    return 'other:' + name[:-4]


def _ulps(a, b):
    ia = struct.unpack('<i', struct.pack('<f', a))[0]
    ib = struct.unpack('<i', struct.pack('<f', b))[0]
    if ia < 0:
        ia = -2147483648 - ia
    if ib < 0:
        ib = -2147483648 - ib
    return abs(ia - ib)


def _plane(m, b):
    mt = m.materials[b.material]
    s = mt.slots
    return m.texture_ids[min(s[0], len(m.texture_ids) - 1)] if (s and m.texture_ids) else 0


def _world(m, b):
    return np.array(D.decoded_positions(m, b), np.float64).reshape(-1, 3)


def features(pd, ad):
    """-> dict of per-entry facts of the PC bytes `pd` against the ARM bytes `ad` (both parse as ALMS)"""
    p = libalms.parse_alms(pd)
    q = libalms.parse_alms(ad)
    F = {}
    F['nv_arm'] = sum(len(b.pos) for b in q.blocks)
    F['nv_pc'] = sum(len(b.pos) for b in p.blocks)
    F['nt_arm'] = sum(len(b.index) // 3 for b in q.blocks)
    F['nt_pc'] = sum(len(b.index) // 3 for b in p.blocks)
    F['nblk_arm'], F['nblk_pc'] = len(q.blocks), len(p.blocks)
    F['f_flags'] = p.flags != q.flags
    F['f_nmat'] = len(p.materials) != len(q.materials)
    F['f_mat'] = [m.raw for m in p.materials] != [m.raw for m in q.materials]
    F['f_tex'] = p.texture_ids != q.texture_ids
    F['f_tex_set'] = sorted(set(p.texture_ids)) != sorted(set(q.texture_ids))
    F['f_nblk'] = len(p.blocks) != len(q.blocks)
    F['stride_arm'] = sorted({b.stride() for b in q.blocks})
    F['stride_pc'] = sorted({b.stride() for b in p.blocks})
    # sphere
    ext = max(abs(q.sphere[3]), 1e-30)
    F['sph_eq'] = p.sphere == q.sphere
    F['sph_dc'] = max(abs(p.sphere[k] - q.sphere[k]) for k in range(3)) / ext
    F['sph_de'] = abs(p.sphere[3] - q.sphere[3]) / ext
    F['sph_ulp_e'] = _ulps(p.sphere[3], q.sphere[3])
    F['ext_arm'] = q.sphere[3]
    # blocks
    F['blk_plane_eq'] = [_plane(p, b) for b in p.blocks] == [_plane(q, b) for b in q.blocks]
    F['blk_nv_eq'] = [len(b.pos) for b in p.blocks] == [len(b.pos) for b in q.blocks]
    same_nblk = len(p.blocks) == len(q.blocks)
    F['idx_eq'] = same_nblk and all(x.index == y.index for x, y in zip(p.blocks, q.blocks))
    F['bsph_eq'] = same_nblk and all(x.sphere == y.sphere for x, y in zip(p.blocks, q.blocks))
    # the render verdict
    F['draw'] = D.signature_diff(D.draw_signature(p), D.draw_signature(q)) or 'identical'
    # the geometric verdict of the old comparison (full / geometry / differs)
    F['verdict'] = V.compare_models(pd, ad)['verdict']
    # vertex matching: ARM vertex -> PC vertex of the same plane within 2.2 quantisation steps (as models_verify)
    sc_q = _f32(_f32(q.sphere[3]) * _LIT)
    sc_p = _f32(_f32(p.sphere[3]) * _LIT)
    tol = 2.2 * max(sc_p, sc_q) + 1e-5
    # per plane id: PC vertices
    pv = collections.defaultdict(list)       # plane -> list of (global index, world, uv, nrm, rawp)
    for bi, b in enumerate(p.blocks):
        pl = _plane(p, b)
        W = _world(p, b)
        for i in range(len(b.pos)):
            pv[pl].append((W[i], tuple(b.uv[i]) if b.uv else (0, 0), tuple(b.normal[i]), tuple(b.pos[i])))
    trees = {}
    from scipy.spatial import cKDTree
    for pl, lst in pv.items():
        trees[pl] = (cKDTree(np.array([x[0] for x in lst])), lst)
    st = collections.Counter()
    for bi, b in enumerate(q.blocks):
        pl = _plane(q, b)
        W = _world(q, b)
        tr = trees.get(pl)
        for i in range(len(b.pos)):
            st['v'] += 1
            if tr is None:
                st['unmatched'] += 1
                st['unmatched_plane'] += 1
                continue
            cand = tr[0].query_ball_point(W[i], tol)
            if not cand:
                st['unmatched'] += 1
                continue
            uq = tuple(b.uv[i]) if b.uv else (0, 0)
            nq = tuple(b.normal[i])
            best = None
            for j in cand:
                w, up, npc, rp = tr[1][j]
                du = max(abs(up[0] - uq[0]), abs(up[1] - uq[1]))
                dn = max(abs(npc[k] - nq[k]) for k in range(3))
                d = float(np.max(np.abs(w - W[i])))
                sc = du + 4 * dn + d / tol
                if best is None or sc < best[0]:
                    best = (sc, du, dn, d, rp, w)
            _, du, dn, d, rp, w = best
            st['matched'] += 1
            st['uv_eq'] += du == 0
            st['uv_d1'] += 0 < du <= 1
            st['uv_d2'] += 1 < du <= 2
            st['uv_big'] += du > 2
            st['n_eq'] += dn == 0
            st['pos_float_eq'] += d == 0.0
            ds = d / sc_q if sc_q > 0 else 0.0          # world distance of the matched vertices in quantisation steps of the ARM sphere
            st['dp_0' if d == 0.0 else 'dp_le_half' if ds <= 0.5 else 'dp_le_1' if ds <= 1.0 else 'dp_le_2' if ds <= 2.0 else 'dp_gt_2'] += 1
            # PC world position quantised with the ARM sphere
            rq = [int(round((w[k] - q.sphere[k]) / sc_q)) for k in range(3)]
            araw = tuple(b.pos[i])
            st['pos_requant_eq'] += tuple(rq) == araw
            if F['sph_eq']:
                st['pos_raw_eq'] += tuple(rp) == araw
    F['m'] = dict(st)
    return F


_G = {}


def _task(a):
    name, eid, pd, ad = a
    try:
        f = features(pd, ad)
    except Exception as ex:      # noqa: BLE001
        f = {'error': repr(ex)[:200]}
    f['archive'], f['id'] = name, eid
    return f


def cmd_features(a):
    names = a.archives.split(',') if a.archives else [os.path.basename(p) for p in sorted(glob.glob(os.path.join(a.arm, '*.aar')))]
    out = open(a.out, 'w')
    ctx = multiprocessing.get_context('fork')
    for n in names:
        if group_of(n) == 'skip':
            continue
        tp = os.path.join(a.tree, n)
        if not os.path.exists(tp):
            print('missing in tree', n, file=sys.stderr)
            continue
        arm = libaar.parse_aar(open(os.path.join(a.arm, n), 'rb').read())
        tre = libaar.parse_aar(open(tp, 'rb').read())
        tm = {e.id: e for e in tre.entries}
        jobs = []
        nsame = 0
        for e in arm.entries:
            if not e.name.endswith('.ams'):
                continue
            te = tm.get(e.id)
            if te is None:
                out.write(json.dumps({'archive': n, 'id': e.id, 'missing_in_tree': True}) + '\n')
                continue
            if te.data == e.data:
                nsame += 1
                continue
            jobs.append((n, e.id, te.data, e.data))
        if a.sample:
            jobs = jobs[::a.sample]
        with ctx.Pool(a.jobs) as pool:
            for f in pool.imap_unordered(_task, jobs, chunksize=16):
                out.write(json.dumps(f) + '\n')
        out.flush()
        print('%-24s ams identical %5d differing %5d' % (n, nsame, len(jobs)), flush=True)
    out.close()


def _cause_flags(f):
    """the set of causes of one entry (see summary)"""
    c = []
    if f['f_flags'] or f['f_nmat'] or f['f_mat'] or f['f_tex'] or f['f_nblk']:
        c.append('struct')
    if f['nv_arm'] != f['nv_pc']:
        c.append('nvert')
    if not f['idx_eq']:
        c.append('index')
    if not f['sph_eq']:
        c.append('sphere')
    m = f['m']
    if m.get('matched', 0) < m.get('v', 0):
        c.append('unmatched')
    if m.get('uv_d1', 0) + m.get('uv_d2', 0) + m.get('uv_big', 0):
        c.append('uv')
    if m.get('pos_float_eq', 0) < m.get('matched', 0):
        c.append('pos')
    if m.get('n_eq', 0) < m.get('matched', 0):
        c.append('normal')
    return c


def cmd_summary(a):
    rows = [json.loads(l) for l in open(a.file)]
    rows = [r for r in rows if 'error' not in r and 'missing_in_tree' not in r]
    by = collections.defaultdict(list)
    for r in rows:
        by[group_of(r['archive'])].append(r)
    cls = collections.defaultdict(list)
    for g, lst in by.items():
        cls[g.split(':')[0]].extend(lst)
    for g, lst in sorted(by.items()) + sorted(cls.items()):
        n = len(lst)
        nv = sum(r['nv_arm'] for r in lst)
        print('== %s: %d differing entries, %d ARM vertices' % (g, n, nv))
        print('   verdict:', dict(collections.Counter(r['verdict'] for r in lst)))
        print('   draw   :', dict(collections.Counter(r['draw'] for r in lst)))
        cnt = collections.Counter()
        only = collections.Counter()
        for r in lst:
            cs = _cause_flags(r)
            for c in cs:
                cnt[c] += 1
            only[tuple(cs)] += 1
        print('   entries with cause:', dict(cnt.most_common()))
        print('   cause sets:', [(k, v) for k, v in only.most_common(12)])
        mm = collections.Counter()
        for r in lst:
            for k, v in r['m'].items():
                mm[k] += v
        print('   vertices (ARM):', dict(mm))
        sph = collections.Counter()
        for r in lst:
            if r['sph_eq']:
                sph['equal'] += 1
            elif r['sph_dc'] < 1e-6 and r['sph_de'] < 1e-6:
                sph['ulp-level (<1e-6 of the radius)'] += 1
            elif r['sph_dc'] < 1e-3 and r['sph_de'] < 1e-3:
                sph['small (<1e-3)'] += 1
            else:
                sph['large'] += 1
        print('   sphere:', dict(sph))


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    sub = ap.add_subparsers(dest='cmd', required=True)
    f = sub.add_parser('features')
    f.add_argument('--arm', required=True)
    f.add_argument('--tree', required=True)
    f.add_argument('--out', required=True)
    f.add_argument('--jobs', type=int, default=3)
    f.add_argument('--archives')
    f.add_argument('--sample', type=int, default=0, help='only every N-th differing entry (a quick survey)')
    s = sub.add_parser('summary')
    s.add_argument('file')
    a = ap.parse_args(argv)
    {'features': cmd_features, 'summary': cmd_summary}[a.cmd](a)


if __name__ == '__main__':
    main()
