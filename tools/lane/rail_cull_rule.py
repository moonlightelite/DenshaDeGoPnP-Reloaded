"""rail_cull_rule.py RAIL.bin ORIG_DIR ORIG_FRAME

For every instance of the port's DGF_RAIL_DUMP: present in the original's merged vertex set or not, against whether any vertex projects inside the screen through the original's own uMVPMatrix
(the per-mesh-block frustum cull of the original, local/research/rail_geometry_2026-11-11.md section 4).
"""
import sys, numpy as np
import os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import rail_bits as RB
import gldt_report as R
objs = RB.parse_dump(sys.argv[1])
cap = R.load(sys.argv[2], int(sys.argv[3]))
ov = RB.orig_vertices(cap); mvp = RB.first_bind_mvp(cap)
keys = set(map(tuple, ov.view(np.uint32).tolist()))
import collections
tab = collections.Counter()
ex = []
for o in objs:
    v = o["baked_v"].astype(np.float32)
    exact = np.array([t in keys for t in map(tuple, v.view(np.uint32).tolist())])
    h = np.c_[v.astype(np.float64), np.ones(len(v))] @ mvp.T
    w = h[:, 3]
    with np.errstate(divide="ignore", invalid="ignore"):
        x, y = h[:, 0] / w, h[:, 1] / w
    inside = (w > 0) & (np.abs(x) <= 1) & (np.abs(y) <= 1)
    near = (w > 0) & (np.abs(x) <= 1.3) & (np.abs(y) <= 1.3)
    present = exact.any()
    tab[(("sub" if o["sub"] else "main"), "onscreen" if inside.any() else ("near-screen(1.3)" if near.any() else "offscreen/behind"), "present" if present else "absent")] += 1
    if not present and inside.any():
        ex.append((o["token"], o["rel"], inside.sum(), len(v)))
for k, v in sorted(tab.items()): print(k, v)
print("absent but with on-screen vertices:", len(ex))
for e in ex[:10]: print("  %08x rel=(%.1f,%.1f,%.1f) %d of %d verts inside" % (e[0], *e[1], e[2], e[3]))
