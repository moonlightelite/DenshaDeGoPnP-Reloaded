"""mk_rain_chain_data.py - cuts tests/rain_chain_data.h (tests/rain_chain_test.cpp) from the original's Osaka 32 ring frame 1852 and the port's camera-chain dump of the same frame.

Inputs (paths are the lane scratch of the 2026-11-11 session): the original's capture /code/lane_wt/dsd/orig/o32 (tools/gldraw_trace.c ring, frame 1852: draws 264 .. 272 are the six fog and three rain draws of
Effect.aar asset 0x530000) and the first CAR line of the port's DGF_TKCHAIN_DUMP of the same frame (/code/lane_wt/trn/impl/o32x/tkc.txt: BaseVector and VP, bit-identical to the original's camera chain
there). Each object's BaseVector-relative position is VP^-1 * U * L^-1 (L = the ALMS header law of Effect.aar 0x44530000); the output header holds VP, BaseVector, the header floats, and per draw the recorded
uMVPMatrix, the recovered position and uColor.a. tools/lane/dsd_*.py show how the same recovery is done for the cars.
"""
import sys, struct
sys.path.insert(0, '/code/densha_de_go_reimplementation/.claude/worktrees/agent-abbfd69f3f73475e3/tools')
import numpy as np
import gldt_report as R

def f2b(x):
    return struct.unpack('<I', struct.pack('<f', np.float32(x)))[0]

def b2f(u):
    return struct.unpack('<f', struct.pack('<I', u))[0]

line = open('/code/lane_wt/trn/impl/o32x/tkc.txt').readline().split()
# CAR tag idx flip roll fx fy fz rx ry rz bvx bvy bvz vp[16] ...
bv = [b2f(int(x, 16)) for x in line[11:14]]
vp = [b2f(int(x, 16)) for x in line[14:30]]
VP = np.array(vp, dtype=np.float64).reshape(4, 4)   # row-major vp.m[r][c]
cap = R.load('/code/lane_wt/dsd/orig/o32', 1852)
ext = np.float32(4.08119)
scale = np.float32(ext * np.float32(b2f(0x38000100)))
off = np.array([-0.433303, -0.00458279, 0.130311])
# exact header floats of ALMS 0x44530000 (+0x0c): bytes f2d9ddbe 302b96bb 2f70053e 2299 8240
hdr = [0xbeddd9f2, 0xbb962b30, 0x3e05702f, 0x40829922]
offf = [b2f(h) for h in hdr[:3]]
extf = b2f(hdr[3])
scalef = np.float32(np.float32(extf) * np.float32(b2f(0x38000100)))
L = np.diag([float(scalef)] * 3 + [1.0])
L[:3, 3] = offf
out = []
for i in range(264, 273):
    d = cap.draws[i]
    U = np.array(d['uni']['uMVPMatrix']['v'], dtype=np.float32)   # GL order: U[c*4 + r]
    Um = U.reshape(4, 4).T.astype(np.float64)                      # Um[r][c]
    A = np.linalg.inv(VP) @ Um @ np.linalg.inv(L)
    fog = (i < 270)
    p = A[:3, 3]
    a = d['uni']['uColor']['v'][3]
    out.append((i, fog, [f2b(x) for x in p], [f2b(x) for x in U], f2b(a)))
    print(i, fog, p, 'rot cols norm', np.linalg.norm(A[:3, 0]), 'alpha', a)
with open('tests/rain_chain_data.h', 'w') as f:
    f.write('// rain_chain_data.h - cut by /code/lane_wt/lmp/py/gen_rain_test_data.py from the original\'s Osaki... Osaka 32 ring frame 1852 (the nine rain / fog draws, /code/lane_wt/dsd/orig/o32) and the port\'s chain dump of the same frame (VP, BaseVector)\n')
    f.write('#pragma once\n#include <cstdint>\nnamespace raintest {\n')
    f.write('constexpr uint32_t kBV[3] = {%s};\n' % ', '.join('0x%08x' % f2b(x) for x in bv))
    f.write('constexpr uint32_t kVP[16] = {%s};\n' % ', '.join('0x%08x' % f2b(x) for x in vp))
    f.write('constexpr uint32_t kHdr[4] = {%s};\n' % ', '.join('0x%08x' % h for h in hdr))
    f.write('struct Draw { int idx; bool fog; uint32_t rel[3]; uint32_t u[16]; uint32_t alpha; };\n')
    f.write('constexpr Draw kDraws[9] = {\n')
    for (i, fog, p, U, a) in out:
        f.write('    {%d, %s, {%s}, {%s}, 0x%08x},\n' % (i, 'true' if fog else 'false', ', '.join('0x%08x' % x for x in p), ', '.join('0x%08x' % x for x in U), a))
    f.write('};\n}  // namespace raintest\n')
print('written')
