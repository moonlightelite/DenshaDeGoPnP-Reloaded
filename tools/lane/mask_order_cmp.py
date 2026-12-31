#!/usr/bin/env python3
"""mask_order_cmp.py ORIGDIR OFRAME ODRAW IMPLDIR IFRAME : the port's masked per-object draws against the original's masked batch (one draw, index order)

Matches by the bit pattern of the world position of a draw's first vertex (the port's baked oki vertices are bit-exact members of the original's merged set). Prints the original index position of
every matched port draw in the PORT's draw order, the Kendall inversions, and the (view depth, draw count) of the port draws that are out of order against far-to-near."""
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))
sys.path.insert(0, HERE)
import draw_stream_diff as D  # noqa: E402
import dsd_tris as T  # noqa: E402
import gldt_report as R  # noqa: E402

od, of, odraw, idr, iff = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), sys.argv[4], int(sys.argv[5])
co, ci = R.load(od, of), R.load(idr, iff)
d9 = co.draws[odraw]
pos9 = co.verts(d9, "pos")
tri9 = co.triangles(d9)
v0 = next(a["geo"]["v0"] for a in d9["att"] if a.get("geo") and a.get("role") == "pos")
first_pos = {}
for k, t in enumerate(tri9):                         # index order position of the first triangle that uses each vertex
    for vi in t:
        j = int(vi) - v0
        if j not in first_pos:
            first_pos[j] = k
key9 = {}
for j in range(len(pos9)):
    key9.setdefault(pos9[j][:3].tobytes(), j)
su = D.sky_end(ci)
rows = []
for di, d in enumerate(ci.draws):
    t0 = T.tex_of(d, 0)
    if t0 is None or not T.has_sampler(ci, d):
        continue
    cls = D.draw_class(ci, d, di == 0, T.tex_key(ci, d), di, su)
    if cls != "masked":
        continue
    p = ci.verts(d, "pos")
    if p is None or len(p) == 0:
        continue
    tri = ci.triangles(d)
    if tri is None or len(tri) == 0:
        continue
    pv0 = next(a["geo"]["v0"] for a in d["att"] if a.get("geo") and a.get("role") == "pos")
    hit = []
    for t in tri[:6]:
        j = key9.get(p[int(t[0]) - pv0][:3].tobytes())
        if j is not None and j in first_pos:
            hit.append(first_pos[j])
    cs = ci.clipspace(d)
    wmin = float(np.min(cs[0][:, 3])) if cs else float("nan")
    rows.append((di, d.get("count", 0), min(hit) if hit else -1, wmin))
print("port masked draws:", len(rows), "matched to the original batch:", sum(1 for r in rows if r[2] >= 0))
m = [r for r in rows if r[2] >= 0]
inv = 0
tot = 0
for a in range(len(m)):
    for b in range(a + 1, len(m)):
        tot += 1
        if m[a][2] > m[b][2]:
            inv += 1
print("Kendall inversions (port order vs original index order): %d of %d pairs (%.1f%%)" % (inv, tot, 100.0 * inv / max(tot, 1)))
print("first 40 port draws (port draw idx, count, original index position, min view w):")
for r in m[:40]:
    print("  %4d %5d %6d %7.1f" % r)
