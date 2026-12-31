"""rail_ring_sets.py HYP.bin ORIG_DIR RAIL.bin FRAME [FRAME ...]

Per original ring frame: the full-run rail hypotheses (tools/lane/rail_lab.cpp) present in the original merged vertex set that the port dump (DGF_RAIL_DUMP) does not emit, and whether
each later frame set is a subset of the earlier ones (stale model nodes of the original only disappear: local/research/rail_geometry_2026-11-11.md section 5).
"""
import sys, struct, numpy as np
import os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import rail_bits as RB
import gldt_report as R
hyp, odir, dump = sys.argv[1:4]
frames = [int(x) for x in sys.argv[4:]]
objs = RB.parse_dump(dump)
pkeys = set()
for o in objs:
    pkeys.update(map(tuple, o["baked_v"].astype(np.float32).view(np.uint32).tolist()))
raw = open(hyp, "rb").read(); p = 0
H = []
while p < len(raw):
    i, sub, tier, typ, mi, nv = struct.unpack_from("<6I", raw, p); p += 24
    v = np.frombuffer(raw, dtype="<f4", count=3 * nv, offset=p).reshape(nv, 3); p += 12 * nv
    H.append((i, sub, tier, list(map(tuple, v.view(np.uint32).tolist()))))
oonly = {}
for fr in frames:
    cap = R.load(odir, fr)
    okeys = set(map(tuple, RB.orig_vertices(cap).view(np.uint32).tolist()))
    s = set()
    npres = 0
    for (i, sub, tier, t) in H:
        fo = sum(x in okeys for x in t) >= len(t) - 2
        fp = sum(x in pkeys for x in t) == len(t)
        if fo: npres += 1
        if fo and not fp: s.add((i, tier))
    oonly[fr] = s
    print("frame %d: original-present full-run hypotheses %d, original-only (not emitted by the port) %d" % (fr, npres, len(s)))
for a in frames:
    for b in frames:
        if a < b:
            print("  original-only(%d) subset of original-only(%d): %s   (|A - B| = %d)" % (b, a, oonly[b] <= oonly[a], len(oonly[b] - oonly[a])))
