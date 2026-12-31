#!/usr/bin/env python3
"""mega_match.py frame.json oki_dump.txt [name_regex]
Match the pack's world-space oki triangles against the original's plane-batched mega draws (stride-20 float
positions in world space) and print, per matched object, the plane texture and the uv relation."""
import json
import re
import struct
import sys
from collections import defaultdict

import os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import trace_frame as tf


def fl(h):
    return struct.unpack('<f', struct.pack('<I', int(h, 16)))[0]


def load_mega(frame):
    out = []
    for d in frame:
        if d['call'] != 'glDrawElements' or d['count'] < 500 or 'dd' not in d:
            continue
        p = tf.parse_dd(d['dd'])
        a2 = [a for a in p['attrs'] if a['idx'] == 2][0]
        a1 = [a for a in p['attrs'] if a['idx'] == 1][0]
        if a2['type'] != 0x1406:
            continue
        n = p['maxi'] + 1
        vd = p['vdata']
        pos = []
        uv = []
        col = []
        for i in range(n):
            o = a2['off'] + i * a2['stride']
            pos.append(struct.unpack_from('<3f', vd, o))
            col.append(vd[o + 12:o + 15])
            o1 = a1['off'] + i * a1['stride']
            uv.append(struct.unpack_from('<2h', vd, o1))
        idx = struct.unpack('<%dH' % (len(p['idx']) // 2), p['idx'])
        t0 = d['tex'].get(0) or d['tex'].get('0') or {}
        out.append(dict(seq=d['seq'], prog=d['prog'], pos=pos, uv=uv, col=col, idx=idx,
                        tex=t0, uni=d['uni'], count=d['count']))
    return out


def key(p):
    return (round(p[0] * 20), round(p[1] * 20), round(p[2] * 20))


def main():
    frame = json.load(open(sys.argv[1]))
    flt = re.compile(sys.argv[3]) if len(sys.argv) > 3 else None
    megas = load_mega(frame)
    print('mega draws:', [(m['seq'], m['count'], m['tex'].get('name'), m['tex'].get('w'), m['tex'].get('h')) for m in megas], file=sys.stderr)
    # triangle index: sorted vertex-key triple -> (mega idx, tri idx)
    tri_index = defaultdict(list)
    for mi, m in enumerate(megas):
        for t in range(0, len(m['idx']) - 2, 3):
            ks = tuple(sorted(key(m['pos'][m['idx'][t + j]]) for j in range(3)))
            tri_index[ks].append((mi, t))
    print('indexed triangles:', len(tri_index), file=sys.stderr)
    cur = None
    recs = []
    for line in open(sys.argv[2]):
        if line.startswith('R '):
            p = line.split()
            kv = dict(x.split('=') for x in p[8:] if '=' in x)
            cur = dict(id=int(p[1]), name=p[2], mi=int(kv.get('mi', -1)), tris=[], al=float(kv['al']), lat=float(kv['lat']))
            recs.append(cur)
        elif line.startswith('T '):
            p = line.split()
            cur['tris'].append(([float(x) for x in p[1:10]], [float(x) for x in p[10:16]], p[16], int(p[17])))
    for r in recs:
        if flt and not flt.search(r['name']):
            continue
        hit = 0
        planes = defaultdict(int)
        samples = []
        for (v, uvf, tid, mat) in r['tris']:
            vs = [tuple(v[j * 3:j * 3 + 3]) for j in range(3)]
            ks = tuple(sorted(key(q) for q in vs))
            if ks in tri_index:
                hit += 1
                mi, t = tri_index[ks][0]
                m = megas[mi]
                planes[(m['tex'].get('name'), m['tex'].get('w'), m['tex'].get('h'))] += 1
                if len(samples) < 6:
                    # original uv per our vertex order
                    ou = []
                    for q in vs:
                        for j in range(3):
                            vi = m['idx'][t + j]
                            if key(m['pos'][vi]) == key(q):
                                ou.append(m['uv'][vi]); break
                    samples.append((tid, mat, uvf, ou, [m['col'][m['idx'][t + j]].hex() for j in range(3)]))
        print('REC %d %s mi=%d al=%.1f lat=%.1f tris=%d matched=%d planes=%s' % (r['id'], r['name'], r['mi'], r['al'], r['lat'], len(r['tris']), hit, dict(planes)))
        for s in samples[:3]:
            tid, mat, uvf, ou, col = s
            print('    tid=%s mat=%d ourUV(raw/4096)=%s origUV(s16)=%s col=%s' % (tid, mat, [round(x * 4096) for x in uvf], ou, col))


if __name__ == '__main__':
    main()
