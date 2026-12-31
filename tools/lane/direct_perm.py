#!/usr/bin/env python3
"""direct_perm2.py ORIGDIR ORIGFRAME IMPLDIR IMPLFRAME [--list] : match the original's per-object (direct) draws with the implementation's by the SET of raw vertex positions (+ uv) of the triangles they draw, and print the order
of the matched draws: the inverted pairs of the implementation's order against the original's (the original's direct draws are in the order of the alpha band: slots descending)."""
import os
import sys

import numpy as np

REPO = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
sys.path.insert(0, os.path.join(REPO, "tools", "lane"))
sys.path.insert(0, os.path.join(REPO, "tools"))
import gldt_report as R  # noqa: E402


def sig(cap, d):
    tri = cap.triangles(d)
    pos = cap.verts(d, "pos")
    uv = cap.verts(d, "uv")
    if tri is None or pos is None or uv is None:
        return None
    tri = np.asarray(tri)
    v0 = 0
    try:
        cs = cap.clipspace(d)
        v0 = cs[1]
    except Exception:
        pass
    idx = (tri - v0).ravel()
    if idx.min() < 0 or idx.max() >= len(pos):
        return None
    rows = pos[idx][:, :3]
    return (len(rows), hash(np.round(rows, 3).tobytes()), hash(np.round(np.sort(rows, axis=0), 3).tobytes()))


def collect(cap):
    out = []
    for i, d in enumerate(cap.draws):
        if not d["en"]["depth"] or d["prog"] in (1, 4, 12) or d["count"] > 3000:
            continue
        try:
            s = sig(cap, d)
        except Exception:
            s = None
        if s is None:
            continue
        out.append((i, s, d["count"]))
    return out


o = R.load(sys.argv[1], int(sys.argv[2]))
p = R.load(sys.argv[3], int(sys.argv[4]))
OD, PD = collect(o), collect(p)
by = {}
for i, s, n in PD:
    by.setdefault(s[2], []).append((i, n))
used = set()
pairs = []
for i, s, n in OD:
    for (j, nj) in by.get(s[2], []):
        if j not in used:
            used.add(j)
            pairs.append((i, j, n, nj))
            break
print("original candidate draws", len(OD), "port", len(PD), "matched", len(pairs))
seq = [j for (_, j, _, _) in pairs]
inv = sum(1 for a in range(len(seq)) for b in range(a + 1, len(seq)) if seq[a] > seq[b])
tot = len(seq) * (len(seq) - 1) // 2
print("inverted pairs of the port's order against the original's: %d of %d (%.1f %%)" % (inv, tot, 100.0 * inv / max(1, tot)))
if "--list" in sys.argv:
    for (i, j, n, nj) in pairs[:150]:
        print("orig draw %4d (n%d)  port draw %4d (n%d)" % (i, n, j, nj))
