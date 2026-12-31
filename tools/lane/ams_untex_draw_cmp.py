#!/usr/bin/env python3
"""ams_untex_draw_cmp.py ORIG_DIR ORIG_FRAME ORIG_DRAW IMPL_DIR IMPL_FRAME

The untextured .ams draw of a recorded frame of the original (ORIG_DRAW: its own DrawElements, aTexCoord a constant, texture unit 0 unbound; found with ams_untex_lookup.py / tricmp) against the
port's draw(s) of the same triangles: every port draw whose unit-0 texture is the 1x1 black texel (GLRenderer::blackTex_). Triangles are compared by their three world positions as 32-bit patterns
(the original's merged DrawBind vertices against the port's baked ones), unordered and ordered, and the draw state / colour inputs are listed.
"""
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))
import gldt_report as R  # noqa: E402


def tris_of(cap, d):
    pos = cap.verts(d, "pos")
    idx = cap.indices(d)
    if pos is None or idx is None:
        return None
    idx = idx.astype(np.int64) - int(d.get("vmin", 0))
    if idx.min() < 0 or idx.max() >= len(pos):
        return None
    n = len(idx) // 3
    return pos[idx[: 3 * n], :3].astype(np.float32).reshape(n, 3, 3)


def key(t):
    return tuple(sorted(tuple(int(b) for b in v.view(np.uint32)) for v in t))


def main():
    od, of, oi, idr, iff = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), sys.argv[4], int(sys.argv[5])
    o = R.load(od, of)
    p = R.load(idr, iff)
    ot = tris_of(o, o.draws[oi])
    print("original draw %d: %d triangles, prog %d, state blend %s depth %s cull %s" % (oi, len(ot), o.draws[oi]["prog"], o.draws[oi]["blend"][:2], o.draws[oi]["depth"], o.draws[oi]["cull"]))
    okeys = {key(t): i for i, t in enumerate(ot)}
    cand = []
    for i, d in enumerate(p.draws):
        t0 = [t for t in d["tex"] if t["u"] == 0]
        if not t0 or not (t0[0]["w"] == 1 and t0[0]["h"] == 1):
            continue
        tr = tris_of(p, d)
        if tr is None or len(tr) == 0:
            continue
        cand.append((i, tr))
    print("port draws on a 1x1 unit-0 texture with float positions: %s" % [(i, len(t)) for i, t in cand])
    pall = [t for _, t in cand]
    pt = np.concatenate(pall) if pall else np.zeros((0, 3, 3), np.float32)
    pkeys = {}
    for j, t in enumerate(pt):
        pkeys.setdefault(key(t), []).append(j)
    hit = sum(1 for k in okeys if k in pkeys)
    print("original triangles: %d; port triangles on the 1x1 texel: %d; original triangles whose 3 world positions are bit-identical to a port triangle: %d" % (len(okeys), len(pt), hit))
    for i, _ in cand:
        d = p.draws[i]
        print("port draw %d: prog %s blend %s depth %s cull %s uni %s" % (i, d.get("prog"), str(d.get("blend"))[:40], d.get("depth"), d.get("cull"), {k: v.get("v") for k, v in d.get("uni", {}).items() if k in ("uColor", "uAlphaRef")}))


if __name__ == "__main__":
    main()
