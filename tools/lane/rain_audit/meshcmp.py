import sys
sys.path.insert(0, '/code/densha_de_go_reimplementation/.claude/worktrees/agent-abbfd69f3f73475e3/tools')
import numpy as np
import gldt_report as R
cap = R.load('/code/lane_wt/dsd/orig/o32', 1852)
raw = np.fromfile('/code/lane_wt/lmp/rain_raw.bin', dtype='<i2').reshape(-1, 3).astype(np.float32)
uv = np.fromfile('/code/lane_wt/lmp/rain_uv.bin', dtype='<f4').reshape(-1, 2) * 4096.0
same = []
for i in range(264, 273):
    d = cap.draws[i]
    P = cap.verts(d, 'pos')
    U = cap.verts(d, 'uv')
    same.append((i, bool((P == raw).all()), bool(np.abs(U - uv).max() < 1e-3), float(np.abs(U - uv).max())))
print(same)
