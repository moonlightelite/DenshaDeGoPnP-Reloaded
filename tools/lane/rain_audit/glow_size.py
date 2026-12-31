import sys, struct
sys.path.insert(0, '/code/densha_de_go_reimplementation/.claude/worktrees/agent-abbfd69f3f73475e3/tools')
import numpy as np
import gldt_report as R
np.set_printoptions(precision=5, suppress=True, linewidth=200)
def b2f(u):
    return struct.unpack('<f', struct.pack('<I', u))[0]
lines = [l.split() for l in open('/code/lane_wt/trn/impl/o32x/tkc.txt') if l.startswith('CAR')]
vp = np.array([b2f(int(x, 16)) for x in lines[0][14:30]], dtype=np.float64).reshape(4, 4)
bv = np.array([b2f(int(x, 16)) for x in lines[0][11:14]], dtype=np.float64)
oc = R.load('/code/lane_wt/dsd/orig/o32', 1852)
ic = R.load('/code/lane_wt/lmp/impl/o32r', 243)
Ls = {'front': float(np.float32(0.839192) * np.float32(b2f(0x38000100))), 'rear': float(np.float32(0.300882) * np.float32(b2f(0x38000100)))}
def extent(P):
    # largest pairwise distance
    d = P[:, None, :] - P[None, :, :]
    return float(np.sqrt((d ** 2).sum(-1)).max())
for (oi, pi, kind) in ((260, 500, 'front'), (261, 501, 'front'), (262, 532, 'rear'), (263, 533, 'rear')):
    d = oc.draws[oi]
    P = oc.verts(d, 'pos').astype(np.float64)
    U = np.array(d['uni']['uMVPMatrix']['v'], dtype=np.float64).reshape(4, 4).T
    A = np.linalg.inv(vp) @ U
    s = np.linalg.norm(A[:3, 0]) / Ls[kind]
    world = (A[:3, :3] @ P.T).T + A[:3, 3]
    eo = extent(world)
    dp = ic.draws[pi]
    Q = ic.verts(dp, 'pos')
    Q = Q.astype(np.float64)
    ep = extent(Q[:, :3] - bv)
    print(oi, kind, 'orig s %.4f extent %.5f m' % (s, eo), '| port draw', pi, 'extent %.5f m' % ep, 'ratio port/orig %.4f' % (ep / eo), 'implied s_port %.4f' % (s * ep / eo))
    print('    orig centre', world.mean(0), 'port centre', (Q[:, :3] - bv).mean(0))
