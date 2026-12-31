"""rail_sim_scan.py HYP.bin ORIG_DIR ORIG_FRAME NAME=ARGS ...

For each NAME=ARGS (the arguments of tools/lane/rail_sim.cpp without the output file; RAIL_SIM = the binary): re-run the port emitters with that LOD viewpoint and report how many instances are
all-exact against the original and how much of the original-present full-run hypothesis set (tools/lane/rail_lab.cpp) is covered (local/research/rail_geometry_2026-11-11.md section 5).
"""
import sys, struct, subprocess, numpy as np
import os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import rail_bits as RB
import gldt_report as R
hyp, odir, ofr = sys.argv[1], sys.argv[2], int(sys.argv[3])
cap = R.load(odir, ofr)
ov = RB.orig_vertices(cap)
okeys = set(map(tuple, ov.view(np.uint32).tolist()))
mvp = RB.first_bind_mvp(cap)
raw = open(hyp, "rb").read(); p = 0
UO = set()
while p < len(raw):
    i, sub, tier, typ, mi, nv = struct.unpack_from("<6I", raw, p); p += 24
    v = np.frombuffer(raw, dtype="<f4", count=3 * nv, offset=p).reshape(nv, 3); p += 12 * nv
    t = list(map(tuple, v.view(np.uint32).tolist()))
    if sum(x in okeys for x in t) >= nv - 2:
        UO.update(t)
print("original-present full-run hypotheses: %d unique vertices" % len(UO))
cmds = sys.argv[4:]
for c in cmds:
    name, args = c.split("=", 1)
    out = "scan_%s.bin" % name
    subprocess.run([os.environ.get("RAIL_SIM", "./rail_sim")] + args.split() + [out], stderr=subprocess.DEVNULL, check=True)
    objs = RB.parse_dump(out)
    sv = set()
    n_all = n_ex = n_front_absent = 0
    for o in objs:
        t = list(map(tuple, o["baked_v"].astype(np.float32).view(np.uint32).tolist()))
        sv.update(t)
        ex = sum(x in okeys for x in t)
        h = np.c_[o["baked_v"].astype(np.float64), np.ones(len(t))] @ mvp.T
        front = (h[:, 3] > 0).any()
        n_all += 1
        if ex == len(t): n_ex += 1
        elif ex == 0 and front: n_front_absent += 1
    cov = len(UO & sv) / max(len(UO), 1)
    print("%-12s instances %d, all-exact %d, no-vertex-exact & in front %d ; original-present vertices covered %.1f %%" % (name, len(objs), n_ex, n_front_absent, 100 * cov))
