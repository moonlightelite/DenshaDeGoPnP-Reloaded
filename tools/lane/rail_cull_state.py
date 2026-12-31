#!/usr/bin/env python3
"""rail_cull_state.py RAIL.bin ORIG_DIR ORIG_FRAME [--vp W H] [--near N] [--sphere MODE]

The per-model frustum cull of the original (ALModelDrawGLES::Draw 0x392240 -> ALCameraImp::CheckVisibilityState 0x329478) evaluated for every instance of the port's DGF_RAIL_DUMP, against whether
the instance exists in the original's merged vertex set (every vertex a bit-exact member).

The sphere (Draw, 0x392386..0x392434): centre = the node matrix translation + the mesh's own centre (mesh +0x1c .. +0x24 = the ALMS header floats at +0x0c: the position OFFSET of
the s16 law, NOT rotated by the node) and radius = mesh +0x28 (the header float that also is the position scale: SetPosTransParam(mesh[+0x28] * 0x38000100, mesh[+0x1c .. +0x24])),
times max(|scale|) when the node carries a scale (posture byte +0x30 bit 2).  Result: 2 = outside (the model is not drawn), 1 = partial, 0 = inside.

The camera's view matrix is recovered from the original's own uMVPMatrix (first baked world draw): M = P^-1 MVP = [R | t'] with v = R * world + t' for ABSOLUTE world points; P = CalcProjection's
perspective for the given viewport and near plane (the cab: 5.0, other views 0.9).
"""
import collections
import math
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))
sys.path.insert(0, HERE)
import gldt_report as R  # noqa: E402
import rail_bits as RB  # noqa: E402

TAN_HALF_FOV = np.float32(np.uint32(0x3eba5be4).view(np.float32))
RAW_SCALE = np.float32(np.uint32(0x38000100).view(np.float32))


def projection(vpw, vph, near, far=600.0):
    n = np.float64(near)
    H = np.float64(TAN_HALF_FOV) * n
    a = (vpw / vph) * H
    l, r, b, t = -a, a, -H, H
    zmin, zmax = 1.0, 0.0
    P = np.zeros((4, 4))
    P[0, 0] = 2 * n / (r - l)
    P[1, 1] = 2 * n / (t - b)
    P[2, 2] = (zmin * far - n * zmax) / (n - far)
    P[2, 3] = ((zmin - zmax) * far * n) / (n - far)
    P[3, 2] = -1.0
    return P


def planes(vpw, vph):
    t = np.float32(TAN_HALF_FOV)
    f13 = np.float32(1.0) / t
    f16 = np.float32(1.0)
    f9 = np.float32(np.float32(vpw) / np.float32(vph))
    f10 = np.float32(1.0) / np.sqrt(f13 * f13 + f9 * f9)
    f12 = np.float32(1.0) / np.sqrt(f13 * f13 + f16 * f16)
    return dict(a=(f10 * f13, 0.0, -(f9 * f10)), b=(-f13 * f10, 0.0, -(f9 * f10)), c=(0.0, -f13 * f12, -(f16 * f12)), d=(0.0, f12 * f13, -(f16 * f12)))


def check_visibility_state(V, near, far, pl, c, r):
    """ALCameraImp::CheckVisibilityState 0x329478 (float64 here: the rule, not the rounding). V = 3x4 view matrix (rows x, y, z)."""
    x, y, z = c
    xv = V[0, 0] * x + V[0, 1] * y + V[0, 2] * z + V[0, 3]
    yv = V[1, 0] * x + V[1, 1] * y + V[1, 2] * z + V[1, 3]
    zv = V[2, 0] * x + V[2, 1] * y + V[2, 2] * z + V[2, 3]
    if not (zv - r <= -near):
        return 2
    if zv + r < -far:
        return 2
    m = 0
    if -near > zv + r:
        m |= 1
    if zv - r > -far:
        m |= 2
    sa = xv * pl["a"][0] + zv * pl["a"][2]
    if sa < -r:
        return 2
    if r < sa:
        m |= 4
    sb = xv * pl["b"][0] + zv * pl["b"][2]
    if -r > sb:
        return 2
    if r < sb:
        m |= 8
    sc = yv * pl["c"][1] + zv * pl["c"][2]
    if -r > sc:
        return 2
    if r < sc:
        m |= 0x10
    sd = yv * pl["d"][1] + zv * pl["d"][2]
    if -r > sd:
        return 2
    if not (r < sd):
        return 1
    m |= 0x20
    return 0 if m == 0x3f else 1


def main():
    a = [x for x in sys.argv[1:] if not x.startswith("--")]
    vpw, vph, near = 1280, 720, 5.0
    if "--vp" in sys.argv:
        i = sys.argv.index("--vp")
        vpw, vph = int(sys.argv[i + 1]), int(sys.argv[i + 2])
        a = [x for x in a if x not in (sys.argv[i + 1], sys.argv[i + 2])]
    if "--near" in sys.argv:
        near = float(sys.argv[sys.argv.index("--near") + 1])
        a = [x for x in a if x != sys.argv[sys.argv.index("--near") + 1]]
    mode = "plain"
    if "--sphere" in sys.argv:
        mode = sys.argv[sys.argv.index("--sphere") + 1]
        a = [x for x in a if x != mode]
    objs = RB.parse_dump(a[0])
    cap = R.load(a[1], int(a[2]))
    ov = RB.orig_vertices(cap)
    okeys = set(map(tuple, ov.view(np.uint32).tolist()))
    mvp = RB.first_bind_mvp(cap)
    P = projection(vpw, vph, near)
    M = np.linalg.inv(P) @ mvp   # v = M[:3,:3] world + M[:3,3] (w row = (0,0,0,1) up to rounding)
    V = M[:3, :]
    pl = planes(vpw, vph)
    tab = collections.Counter()
    bad = []
    for o in objs:
        v = o["baked_v"].astype(np.float32)
        exact = np.array([t in okeys for t in map(tuple, v.view(np.uint32).tolist())])
        present = bool(exact.mean() > 0.5) if len(exact) else False
        rel = np.array(o["rel"], np.float64)
        bv = np.array(o["bv"], np.float64)
        off = np.array(o["po"], np.float64)
        rad = float(np.float32(o["ps"]) / RAW_SCALE)
        if o["scaled"] and mode != "noscale":
            rad *= float(max(abs(s) for s in o["scale"]))
        if mode == "rot":
            q = np.array(o["quat"], np.float64)
            x, y, z, w = q / np.linalg.norm(q)
            Rm = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)], [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)], [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])
            sc = np.array(o["scale"], np.float64) if o["scaled"] else np.ones(3)
            centre = rel + Rm @ (sc * off) + bv
        elif mode == "zero":
            centre = rel + bv
        else:
            centre = rel + off + bv
        if mode == "r2":
            rad *= math.sqrt(3.0)
        st = check_visibility_state(V, near, 600.0, pl, centre, rad)
        key = ("sub" if o["sub"] else "main", "present" if present else "absent", {0: "inside", 1: "partial", 2: "outside"}[st])
        key = key + ("scaled" if o["scaled"] else "full",)
        tab[key] += 1
        if (st == 2) == present:
            bad.append((o["token"], o["sub"], present, st, rel, rad, exact.sum(), len(exact)))
    for k, n in sorted(tab.items()):
        print("%-5s %-8s state %-8s %-6s %d" % (k[0], k[1], k[2], k[3], n))
    print("mismatches (outside but present / not outside but absent): %d of %d" % (len(bad), len(objs)))
    for b in bad[:25]:
        print("  tok %08x %s present=%s state=%d rel=(%.2f %.2f %.2f) r=%.2f exact %d/%d" % (b[0], "sub" if b[1] else "main", b[2], b[3], *b[4], b[5], b[6], b[7]))


if __name__ == "__main__":
    main()
