"""rail_hyp_check.py HYP.bin ORIG_DIR ORIG_FRAME RAIL.bin [LO HI]

Which of the rail instances a record of the pack COULD produce (tools/lane/rail_lab.cpp: every full run, tier 0..5, baked through the DrawBind chain) exist in the ORIGINAL's merged vertex set and in the
port's DGF_RAIL_DUMP instance dump; lists the original-only ones and (LO..HI) the chain of both along a record range. local/research/rail_geometry_2026-11-11.md section 5.
"""
import sys, struct, collections, numpy as np
import os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import rail_bits as RB
import gldt_report as R
hyp, odir, ofr, dump = sys.argv[1], sys.argv[2], int(sys.argv[3]), sys.argv[4]
cap = R.load(odir, ofr)
mvp = RB.first_bind_mvp(cap)
ov = RB.orig_vertices(cap)
okeys = set(map(tuple, ov.view(np.uint32).tolist()))
objs = RB.parse_dump(dump)
pkeys = set()
for o in objs:
    pkeys.update(map(tuple, o["baked_v"].astype(np.float32).view(np.uint32).tolist()))
raw = open(hyp, "rb").read()
p = 0
H = []
while p < len(raw):
    i, sub, tier, typ, mi, nv = struct.unpack_from("<6I", raw, p); p += 24
    v = np.frombuffer(raw, dtype="<f4", count=3 * nv, offset=p).reshape(nv, 3); p += 12 * nv
    H.append((i, sub, tier, typ, mi, v))
print("%d hypotheses" % len(H))
res = collections.Counter()
orig_only = []
port_only = []
for (i, sub, tier, typ, mi, v) in H:
    t = list(map(tuple, v.view(np.uint32).tolist()))
    inO = sum(x in okeys for x in t)
    inP = sum(x in pkeys for x in t)
    fo = inO == len(t); fp = inP == len(t)
    if inO > 0.9 * len(t) and not fo: fo = inO >= len(t) - 2
    h = np.c_[v.astype(np.float64), np.ones(len(v))] @ mvp.T
    front = (h[:, 3] > 0).any()
    res[(sub, tier, fo, fp, front)] += 1
    if fo and not fp: orig_only.append((i, sub, tier, typ, mi, h[:, 3].min(), h[:, 3].max()))
print("(sub, tier, in original, in port, any vertex in front): count   [only hypotheses present in at least one]")
for k, c in sorted(res.items()):
    if k[2] or k[3]: print("  ", k, c)
print("original-only full instances (present in the original's merged set, not emitted by the port): %d" % len(orig_only))
for x in orig_only[:60]:
    print("   rec %6d %s tier %d type %d model %d  w %.1f..%.1f" % (x[0], "sub " if x[1] else "main", x[2], x[3], x[4], x[5], x[6]))
lo, hi = int(sys.argv[5]), int(sys.argv[6])
print("--- records %d..%d: hypotheses in original (O) / port (P)" % (lo, hi))
for (i, sub, tier, typ, mi, v) in H:
    if not (lo <= i < hi): continue
    t = list(map(tuple, v.view(np.uint32).tolist()))
    inO = sum(x in okeys for x in t); inP = sum(x in pkeys for x in t)
    if inO >= len(t) - 2 or inP == len(t):
        print("  rec %6d tier %d (run %d) type %d model %d : orig %s port %s" % (i, tier, [1, 2, 4, 8, 16, 32][tier], typ, mi, "YES" if inO >= len(t) - 2 else "no ", "YES" if inP == len(t) else "no"))
