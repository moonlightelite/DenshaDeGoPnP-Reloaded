#!/usr/bin/env python3
"""mask_key_eval.py OKIDUMP ORIGDIR OFRAME ODRAW PORTRING PFRAME : which sort key reproduces the original's masked-batch order?

Objects of the port's oki dump (mi, placement, rotation, baked vertices, ALMS bounds) are matched to the original's batch by the bit pattern of their first baked vertex; candidate keys (view depth of
a point through the port ring's world view-projection) are scored by the number of object pairs they put in the opposite order to the original's index order (far to near)."""
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))
sys.path.insert(0, HERE)
import draw_stream_diff as D  # noqa: E402
import dsd_tris as T  # noqa: E402
import gldt_report as R  # noqa: E402
import oki_bits as OB  # noqa: E402

dump, od, of, odraw, pdir, pf = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4]), sys.argv[5], int(sys.argv[6])
objs = OB.parse_dump(dump)
co = R.load(od, of)
cp = R.load(pdir, pf)
d9 = co.draws[odraw]
pos9 = co.verts(d9, "pos")
tri9 = co.triangles(d9)
v0 = next(a["geo"]["v0"] for a in d9["att"] if a.get("geo") and a.get("role") == "pos")
first_pos = {}
for k, t in enumerate(tri9):
    for vi in t:
        j = int(vi) - v0
        if j not in first_pos:
            first_pos[j] = k
key9 = {}
for j in range(len(pos9)):
    key9.setdefault(pos9[j][:3].tobytes(), j)
# the port ring's world view-projection: the uMVP of any masked draw
su = D.sky_end(cp)
mvp = None
for di, d in enumerate(cp.draws):
    t0 = T.tex_of(d, 0)
    if t0 is not None and T.has_sampler(cp, d) and D.draw_class(cp, d, di == 0, T.tex_key(cp, d), di, su) == "masked":
        mvp = cp.mvp(d)
        break
assert mvp is not None
W = mvp[3]


def depth(p):
    return float(W[:3] @ np.asarray(p, dtype=np.float64) + W[3])


rows = []
for o in objs:
    out = o["out"]
    if len(out) == 0:
        continue
    hit = key9.get(np.asarray(out[0], dtype=np.float32).tobytes())
    hits = []
    for q in range(min(len(out), 12)):
        j = key9.get(np.asarray(out[q], dtype=np.float32).tobytes())
        if j is not None and j in first_pos:
            hits.append(first_pos[j])
    if not hits:
        continue
    ams = o["ams"]
    off = np.array(ams["off"], dtype=np.float64) if ams else np.zeros(3)
    w3 = np.array(o["w"], dtype=np.float64)
    ang = o["rotA"]
    ca, sa = np.cos(ang), np.sin(ang)
    Roff = np.array([ca * off[0] + sa * off[2], off[1], -sa * off[0] + ca * off[2]])     # a rotation about y (sign convention unverified: tested both)
    Roff2 = np.array([ca * off[0] - sa * off[2], off[1], sa * off[0] + ca * off[2]])
    out64 = out.astype(np.float64)
    rows.append(dict(mi=o["mi"], pos=min(hits), K_T=depth(w3), K_TC=depth(w3 + off), K_TR1=depth(w3 + Roff), K_TR2=depth(w3 + Roff2), K_AABB=depth((out64.min(axis=0) + out64.max(axis=0)) / 2),
                     K_mean=depth(out64.mean(axis=0)), rot=ang, has_ams=bool(ams)))
print("objects in the dump:", len(objs), " matched to the original batch:", len(rows), " with ALMS bounds:", sum(r["has_ams"] for r in rows))
tot = 0
for key in ("K_T", "K_TC", "K_TR1", "K_TR2", "K_AABB", "K_mean"):
    order = sorted(range(len(rows)), key=lambda i: -rows[i][key])      # far to near
    ps = np.array([rows[i]["pos"] for i in order])
    inv = 0
    pairs = 0
    for a in range(len(ps)):
        inv += int((ps[a] > ps[a + 1:]).sum())
        pairs += len(ps) - a - 1
    print("%-7s far-to-near: %5d inverted pairs of %d (%.2f%%)" % (key, inv, pairs, 100.0 * inv / max(pairs, 1)))
