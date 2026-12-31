#!/usr/bin/env python3
"""mk_train_chain_data.py DUMP ORIG_DIR ORIG_FRAME OUT.h [--max N]

Cuts tests/train_chain_data.h (the regression data of src/graphics/train_chain.h) from a DGF_TKCHAIN_DUMP file of the port and an original capture of the same frame.

DUMP lines (bit patterns, tools of src/render/gl_renderer.h drawCarMesh / drawTaikouTrain):
  CAR tag idx flipped rollInt  A.xyz  B.xyz  BV.xyz  VP(4x4 row-major, 16)  M(3x4 row-major, 12)
  RUN count zz  lawScale lawOff.xyz  mvp(16, GL upload order)      (the matrices the port sent for the parts of the CAR line above it)
For every RUN the original's recorded car-part draw (2048-wide atlas, int16 positions) with the same index count and the nearest uMVPMatrix is looked up; only the runs whose 16 entries are all
bit-identical to the original's go into the header (inputs: VP, BV, A, B, roll, flipped, the part's law; expected: the original's uMVPMatrix), so the test fails when the chain stops
reproducing the original.
"""
import os
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import gldt_report as R  # noqa: E402


def bits(x):
    return struct.unpack('<I', struct.pack('<f', float(x)))[0]


def main():
    dump, od, ofr, out = sys.argv[1], sys.argv[2], int(sys.argv[3]), sys.argv[4]
    maxn = 40
    if '--max' in sys.argv:
        maxn = int(sys.argv[sys.argv.index('--max') + 1])
    cap = R.load(od, ofr)
    odraws = []
    for i, dr in enumerate(cap.draws):
        t0 = next((t for t in dr['tex'] if t['u'] == 0), None)
        a = cap.attr(dr, 'pos')
        if not t0 or t0['w'] < 1024 or not a or a['type'] != 5122:
            continue
        m = dr['uni'].get('uMVPMatrix', {}).get('v')
        if m and len(m) == 16:
            odraws.append((i, dr['count'], [bits(x) for x in m]))
    cases = []
    car = None
    seen = set()
    for line in open(dump):
        p = line.split()
        if not p:
            continue
        if p[0] == 'CAR':
            car = {'flip': int(p[3]), 'roll': int(p[4]), 'A': [int(x, 16) for x in p[5:8]], 'B': [int(x, 16) for x in p[8:11]], 'BV': [int(x, 16) for x in p[11:14]],
                   'VP': [int(x, 16) for x in p[14:30]], 'M': [int(x, 16) for x in p[30:42]]}
        elif p[0] == 'RUN' and car is not None:
            count = int(p[1])
            law = [int(x, 16) for x in p[3:7]]
            mvp = [int(x, 16) for x in p[7:23]]
            for (oi, oc, om) in odraws:
                if oc == count and om == mvp:
                    key = (tuple(car['A']), tuple(law), oi)
                    if key in seen:
                        break
                    seen.add(key)
                    cases.append((car, law, mvp, count))
                    break
    cases = cases[:maxn]
    with open(out, 'w') as f:
        f.write('// tests/train_chain_data.h - cut by tools/lane/mk_train_chain_data.py from a DGF_TKCHAIN_DUMP of the port and the original capture %s frame %d: the runs of the car chain whose\n' % (os.path.basename(od.rstrip('/')), ofr))
        f.write('// 16 matrix entries equal the original\'s recorded uMVPMatrix bit for bit. Inputs: VP, BaseVector, the car\'s route points A / B (absolute, before trRilVec2BaseVec), the roll integer, the model flag, the part law.\n')
        f.write('#pragma once\n#include <cstdint>\n\nstruct TrainChainCase {\n    uint32_t vp[16], bv[3], a[3], b[3];\n    int roll, flipped, count;\n    uint32_t law[4];\n    uint32_t expect[16];\n};\n\n')
        f.write('static const TrainChainCase kTrainChainCases[] = {\n')
        for car, law, mvp, count in cases:
            def arr(v):
                return '{' + ', '.join('0x%08xu' % x for x in v) + '}'
            f.write('    {%s, %s, %s, %s, %d, %d, %d, %s,\n     %s},\n' % (arr(car['VP']), arr(car['BV']), arr(car['A']), arr(car['B']), car['roll'], car['flip'], count, arr(law), arr(mvp)))
        f.write('};\n')
    print('%d cases written to %s' % (len(cases), out))


if __name__ == '__main__':
    main()
