"""mk_abl.py FEATURES.jsonl TREE ARM_DATA OUTDIR CLASS [CLASS...]

Ablation archives of a pack-built tree: the tree's scenery model archives with the ARM entry for every differing `.ams` entry of the given classes.  FEATURES.jsonl is the output of
`tools/pc_assets/fx_attrib.py features` (one record per differing entry).  Classes of a scenery entry:

  approx   verdict `geometry` (positions and triangle sets equal, uv / plane differ: the `pc-approximate` models)
  full_a   verdict `full`, same structure / vertex count / index list / uv: only the sphere, the s16 positions (and normals, block spheres) differ
  full_b   as full_a, and a vertex uv differs (rounding, +-1)
  full_c   index list (triangle / vertex order) or vertex count differs, structure equal
  full_d   structure differs (flags, material records, texture table, block count)
  all      every class

Writes OUTDIR/<archive>.aar for every archive that has an entry of the classes (JoinModel.aar excluded: the Join archive is its own variant).  No payload is kept anywhere else.
"""
import collections
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', '..', 'pc_assets'))
from aar import libaar  # noqa: E402


def klass(r):
    if r['verdict'] == 'geometry':
        return 'approx'
    if r['verdict'] != 'full':
        return 'other'
    st = r['f_flags'] or r['f_nmat'] or r['f_mat'] or r['f_tex'] or r['f_nblk']
    m = r['m']
    uvd = m.get('uv_d1', 0) + m.get('uv_d2', 0) + m.get('uv_big', 0)
    if st:
        return 'full_d'
    if not r['idx_eq'] or r['nv_arm'] != r['nv_pc']:
        return 'full_c'
    return 'full_b' if uvd else 'full_a'


def main(argv):
    feat, tree, arm, out = argv[:4]
    want_classes = set(argv[4:])
    os.makedirs(out, exist_ok=True)
    want = collections.defaultdict(set)
    cnt = collections.Counter()
    for line in open(feat):
        r = json.loads(line)
        if 'error' in r or 'missing_in_tree' in r or not r['archive'].endswith('Model.aar') or r['archive'] == 'JoinModel.aar':
            continue
        k = klass(r)
        cnt[(r['archive'], k)] += 1
        if k in want_classes or 'all' in want_classes:
            want[r['archive']].add(r['id'])
    for k, v in sorted(cnt.items()):
        print(k, v)
    for name, ids in want.items():
        a = libaar.parse_aar(open(os.path.join(arm, name), 'rb').read())
        t = libaar.parse_aar(open(os.path.join(tree, name), 'rb').read())
        am = {e.id: e for e in a.entries}
        n = 0
        for i, e in enumerate(t.entries):
            if e.id in ids:
                t.entries[i] = am[e.id]
                n += 1
        open(os.path.join(out, name), 'wb').write(libaar.build_aar(t))
        print(name, 'replaced', n)


if __name__ == '__main__':
    main(sys.argv[1:])
