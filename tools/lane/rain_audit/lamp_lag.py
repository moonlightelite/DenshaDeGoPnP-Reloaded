import sys, struct
sys.path.insert(0, '/code/densha_de_go_reimplementation/.claude/worktrees/agent-abbfd69f3f73475e3/tools')
import numpy as np
import gldt_report as R
np.set_printoptions(precision=6, suppress=True, linewidth=200)

def b2f(u):
    return struct.unpack('<f', struct.pack('<I', u))[0]

lines = [l.split() for l in open('/code/lane_wt/trn/impl/o32x/tkc.txt') if l.startswith('CAR')]
# last frame: the lines of the last pass for tag 1 (idx 0..7)
last = {}
for p in lines:
    if p[1] == '1':
        last[int(p[2])] = p
vp = np.array([b2f(int(x, 16)) for x in lines[0][14:30]], dtype=np.float64).reshape(4, 4)
eye = np.array([-1.17568824, 2.64000006, -0.55475884])
fwd = vp[3, :3] / np.linalg.norm(vp[3, :3])
print('cars with data', sorted(last))
for idx in sorted(last):
    p = last[idx]
    M = np.array([b2f(int(x, 16)) for x in p[30:42]], dtype=np.float64).reshape(3, 4)
    d = float(fwd @ (M[:, 3] - eye))
    print('car', idx, 'origin rel', M[:, 3], 'view depth', round(d, 3))

cap = R.load('/code/lane_wt/dsd/orig/o32', 1852)
# BriZ constants
nr, fr, zmin, zmax = np.float32(0.1), np.float32(30000.0), np.float32(0.0), np.float32(1.0e6)
inv = np.float32(1.0) / (fr - nr)
m23 = (fr * zmin - zmax * nr) * inv
m22 = ((zmax - zmin) * inv) * (fr * nr)
print('m22', m22, 'm23', m23)
def z24(d):
    zs = (m22 + m23 * np.float32(d)) * (np.float32(1.0) / np.float32(d))
    return int(zs * np.float32(16.0))
Ls = {'front': 0.839192 * 3.0517578e-5 * 1.0000001, 'rear': 0.300882 * 3.0517578e-5}
Ls['front'] = float(np.float32(0.839192) * np.float32(b2f(0x38000100)))
Ls['rear'] = float(np.float32(0.300882) * np.float32(b2f(0x38000100)))
# VP is the port's chain VP (identical to the original's at this frame)
for i, kind in ((260, 'front'), (261, 'front'), (262, 'rear'), (263, 'rear')):
    d = cap.draws[i]
    U = np.array(d['uni']['uMVPMatrix']['v'], dtype=np.float64).reshape(4, 4).T
    A = np.linalg.inv(vp) @ U
    cn = [np.linalg.norm(A[:3, c]) for c in range(3)]
    s = cn[0] / Ls[kind]
    alpha = d['uni']['uColor']['v'][3]
    print(i, kind, 'col norms', np.round(cn, 9), 's = %.5f' % s, 'alpha', alpha)
    bright = kind == 'front'
    if bright:
        z = 15000 + (4.0 - s) * 85000 / 3.0
    else:
        z = 15000 + (2.0 - s) * 85000.0
    dd = 16 * float(m22) / (z - 16 * float(m23))
    print('   implied z24 %.0f  implied view depth %.3f m' % (z, dd))
