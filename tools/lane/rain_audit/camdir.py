import sys
sys.path.insert(0, '/code/densha_de_go_reimplementation/.claude/worktrees/agent-abbfd69f3f73475e3/tools')
import numpy as np
import gldt_report as R
np.set_printoptions(precision=6, suppress=True, linewidth=200)
cap = R.load(sys.argv[1], int(sys.argv[2]))
for i, dr in enumerate(cap.draws):
    a = cap.attr(dr, 'pos')
    if a and a['type'] == 5126 and a['stride'] == 20 and dr['prog'] in (7, 16):
        m = dr['uni'].get('uMVPMatrix', {}).get('v')
        W = np.array(m, dtype=np.float64).reshape(4, 4).T
        break
print('W rows')
print(W)
f = W[3, :3]
print('row3 (= -zview rows) norm', np.linalg.norm(f), 'dir', f / np.linalg.norm(f))
r0 = W[0, :3]
print('row0 dir', r0 / np.linalg.norm(r0))
r1 = W[1, :3]
print('row1 dir', r1 / np.linalg.norm(r1))
