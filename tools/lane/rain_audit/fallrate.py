import sys
sys.path.insert(0, '/code/densha_de_go_reimplementation/.claude/worktrees/agent-abbfd69f3f73475e3/tools')
import numpy as np
import gldt_report as R
b = np.array([-0.433303, -0.00458279, 0.130311, 4.08119], dtype=np.float64)
s = b[3] / 32767.0
L = np.diag([s, s, s, 1.0]); L[:3, 3] = b[:3]
rows = {}
for fr in range(1849, 1857):
    cap = R.load('/code/lane_wt/dsd/orig/o32', fr)
    W = None
    for i, dr in enumerate(cap.draws):
        a = cap.attr(dr, 'pos')
        if a and a['type'] == 5126 and a['stride'] == 20 and dr['prog'] in (7, 16):
            W = np.array(dr['uni']['uMVPMatrix']['v'], dtype=np.float64).reshape(4, 4).T
            break
    Winv = np.linalg.inv(W)
    for i, dr in enumerate(cap.draws):
        t0 = next((t for t in dr['tex'] if t['u'] == 0), None)
        if not t0 or t0['w'] != 128 or dr['count'] != 600:
            continue
        U = np.array(dr['uni']['uMVPMatrix']['v'], dtype=np.float64).reshape(4, 4).T
        M = Winv @ U @ np.linalg.inv(L)
        a = dr['uni']['uColor']['v'][3]
        rows.setdefault(fr, []).append((i, round(float(a), 4), M[0, 3], M[1, 3], M[2, 3]))
# track objects by (x, z) key
tracks = {}
for fr, lst in rows.items():
    for (i, a, x, y, z) in lst:
        key = (round(x, 2), round(z, 2))
        tracks.setdefault(key, {})[fr] = (i, a, y)
for key, d in sorted(tracks.items()):
    frs = sorted(d)
    ys = [d[f][2] for f in frs]
    dys = np.diff(ys) / np.diff(frs)
    print(key, 'alpha', d[frs[0]][1], 'frames', frs[0], '-', frs[-1], 'dy/swap', np.round(dys, 3).tolist(), 'draw idx', [d[f][0] for f in frs])
