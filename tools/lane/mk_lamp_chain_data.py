#!/usr/bin/env python3
"""mk_lamp_chain_data.py DUMP ORIG_DIR ORIG_FRAME OUT.h [--max N]

Cuts tests/train_lamp_chain_data.h (the regression data of trainLampNode, src/graphics/train_chain.h) from a DGF_TKCHAIN_DUMP of the port and an original capture of the same frame.

DUMP lines (bit patterns; src/render/gl_renderer.h drawTaikouTrain / drawCarMesh):
  CAR tag idx flipped rollInt  A.xyz  B.xyz  BV.xyz  VP(4x4 row-major, 16)  M(3x4 row-major, 12)
  LAMP tag idx li  scale  trans.xyz  body(3x4, 12)  M(3x4, 12)       the light-slot node of lamp li of car idx: the _lightscale value, objTransAbs's three words, the body object's world, the node
  PASS isLamp hasNode                                                 marks the RUN lines of the next additive draw (the lamp / bre pass, in queue order)
  RUN count zz  lawScale lawOff.xyz  mvp(16, GL upload order)
The i-th PASS line with isLamp = 1 belongs to the i-th LAMP line. For every RUN of such a pass the original's recorded draw (2048-wide atlas, int16 positions, additive) with the same
index count and the same 16 matrix entries is looked up; only the runs bit-identical to the original's go into the header (inputs: VP of the car, the body world, trans, scale, the part law;
expected: the original's uMVPMatrix), so the test fails when the lamp chain stops reproducing the original.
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
        bl = dr.get('blend')
        if not t0 or t0['w'] < 1024 or not a or a['type'] != 5122 or not bl or bl[1] != 1:
            continue
        m = dr['uni'].get('uMVPMatrix', {}).get('v')
        if m and len(m) == 16:
            odraws.append((i, dr['count'], [bits(x) for x in m]))
    cars = {}
    lamps = []
    cur_lamp = None
    lamp_pass_i = -1
    cases = []
    seen = set()
    for line in open(dump):
        p = line.split()
        if not p:
            continue
        if p[0] == 'CAR':
            cars[(int(p[1]), int(p[2]))] = {'VP': [int(x, 16) for x in p[14:30]]}
        elif p[0] == 'LAMP':
            lamps.append({'tag': int(p[1]), 'idx': int(p[2]), 'li': int(p[3]), 's': int(p[4], 16), 'trans': [int(x, 16) for x in p[5:8]],
                          'body': [int(x, 16) for x in p[8:20]], 'M': [int(x, 16) for x in p[20:32]]})
        elif p[0] == 'PASS':
            cur_lamp = None
            if int(p[1]) == 1:
                lamp_pass_i += 1
                if lamp_pass_i < len(lamps):
                    cur_lamp = lamps[lamp_pass_i]
        elif p[0] == 'RUN' and cur_lamp is not None:
            count = int(p[1])
            law = [int(x, 16) for x in p[3:7]]
            mvp = [int(x, 16) for x in p[7:23]]
            car = cars.get((cur_lamp['tag'], cur_lamp['idx']))
            if car is None:
                continue
            for (oi, oc, om) in odraws:
                if oc == count and om == mvp:
                    key = (tuple(cur_lamp['body']), tuple(cur_lamp['trans']), oi)
                    if key in seen:
                        break
                    seen.add(key)
                    cases.append((car['VP'], cur_lamp, law, mvp, count))
                    break
    cases = cases[:maxn]
    with open(out, 'w') as f:
        f.write('// tests/train_lamp_chain_data.h - cut by tools/lane/mk_lamp_chain_data.py from a DGF_TKCHAIN_DUMP of the port and the original capture %s frame %d: the light-slot (lamp glare) draws\n' % (os.path.basename(od.rstrip('/')), ofr))
        f.write('// whose 16 matrix entries the lamp chain (trainLampNode) reproduces bit for bit. Inputs: VP, the car\'s body object world (3x4), objTransAbs\'s three words (lateral, up, along), the _lightscale value, the lamp list law.\n')
        f.write('#pragma once\n#include <cstdint>\n\nstruct TrainLampChainCase {\n    uint32_t vp[16], body[12], trans[3], scale;\n    int count;\n    uint32_t law[4];\n    uint32_t expect[16];\n};\n\n')
        f.write('static const TrainLampChainCase kTrainLampChainCases[] = {\n')

        def arr(v):
            return '{' + ', '.join('0x%08xu' % x for x in v) + '}'
        for vp, lamp, law, mvp, count in cases:
            f.write('    {%s, %s, %s, 0x%08xu, %d, %s,\n     %s},\n' % (arr(vp), arr(lamp['body']), arr(lamp['trans']), lamp['s'], count, arr(law), arr(mvp)))
        f.write('};\n')
    print('%d cases written to %s (of %d lamp nodes, %d original additive draws)' % (len(cases), out, len(lamps), len(odraws)))


if __name__ == '__main__':
    main()
