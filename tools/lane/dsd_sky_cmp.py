#!/usr/bin/env python3
"""dsd_sky_cmp.py ORIG_DIR ORIG_FRAME IMPL_DIR IMPL_FRAME : the sky draws of two GL captures, draw by draw (tools/gldraw_trace.c rings).

The sky of the original is four direct draws at the head of the frame (BgRend 0x1a53b4, local/research/sky_chain_2026-11-11.md): the dome as two DrawElements (program 16, 512x304
atlas, 48 + 480 indices) and the BG0 / BG1 rings (program 17, 256x32 + mask, 96 indices each, uColor.a 0 and 0.75). Prints per draw the signature (program, texture, indices, vertex type,
depth / mask / blend / cull state), the 16 uMVPMatrix entries as bit patterns and whether both sides are bit-identical, uColor bits, and the raw s16 vertex sets' equality.
With the dome's euler index N solved from the matrix (the rotation of the node: tools: solve_n in the note), the two sides' azimuth difference in BgRend steps is the last line.
"""
import math
import os
import struct
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))
import gldt_report as R  # noqa: E402


def fbits(x):
    return struct.unpack("<I", struct.pack("<f", float(x)))[0]


def sky_draws(cap):
    """The dome (prog 16, 512x304) and ring (prog 17, 256x32) draws of the frame, in order."""
    out = []
    for i, d in enumerate(cap.draws):
        t0 = next((t for t in d["tex"] if t["u"] == 0), None)
        if not t0:
            continue
        sz = (t0["w"], t0["h"])
        if sz[0] >= 1024:   # the first atlas draw ends the sky (the original's programs 16 / 17 are the implementation's program 21 here: select by texture, not by program)
            break
        if sz in ((512, 304), (256, 32)):
            out.append(i)
    return out


def desc(cap, i):
    d = cap.draws[i]
    t0 = next((t for t in d["tex"] if t["u"] == 0), None)
    a = cap.attr(d, "pos")
    uu = d["uni"].get("uMVPMatrix") or d["uni"].get("uMvp") or {}
    m = uu.get("v") or [0.0] * 16
    uc = d["uni"].get("uColor", {}).get("v") or [0, 0, 0, 0]
    raw = cap.verts(d, "pos")
    return dict(i=i, prog=d["prog"], count=d["count"], tex=(t0["w"], t0["h"]), vtype=a["type"] if a else None, en=d["en"], depth=d.get("depth"), blend=d.get("blend"),
                cull=d.get("cull"), mvp=[fbits(x) for x in m], mvpf=m, color=[fbits(x) for x in uc], colorf=uc,
                raw=None if raw is None else np.asarray(raw, dtype=np.float64))


# the meshes' position law (BG.aar bace_0.ams / BG0.aar zyama00_0.ams, assets/ams_oki.h posScale / posOff): scale, offset
DOME_LAW = (0.0122074038, (-1.23204964e-05, 3.15941106e-05, -2.72338584e-05))
RING_LAW = (0.0113719245, (-0.0416073725, 37.2362747, -0.758658051))


def solve_n(dome_mvp, ring_mvp):
    """The dome's euler index N (BgRend: AssignEulerZXY(0, N, 0), N = round(roty * 10430.378)) from the two recorded matrices of one frame, in float64: the ring
    (N = 0xc000) fixes the view, the dome's rotation about Y is then the free parameter. Returns (N, max entry error of the best fit)."""
    fy = dome_mvp[1][1] / DOME_LAW[0]
    fx = fy * 9.0 / 16.0
    P = np.array([[fx, 0, 0, 0], [0, fy, 0, 0], [0, 0, -1.0084034, -5.0420170], [0, 0, -1, 0]])

    def ry(t):
        c, s = math.cos(t), math.sin(t)
        return np.array([[c, 0, s, 0], [0, 1, 0, 0], [-s, 0, c, 0], [0, 0, 0, 1]])

    def tr(x, y, z):
        m = np.eye(4)
        m[:3, 3] = [x, y, z]
        return m

    def law(l):
        m = np.diag([l[0], l[0], l[0], 1.0])
        m[:3, 3] = l[1]
        return m

    Pi = np.linalg.inv(P)
    vr = Pi @ ring_mvp @ np.linalg.inv(law(RING_LAW)) @ np.linalg.inv(tr(0, -15, 0) @ ry(1.5 * math.pi))
    Ld = np.linalg.inv(law(DOME_LAW))
    best = None
    for n in range(-34000, 34001):
        v = Pi @ dome_mvp @ Ld @ np.linalg.inv(tr(0, -15, 0) @ ry(n * 2 * math.pi / 65536))
        err = np.abs(v - vr).max()
        if best is None or err < best[1]:
            best = (n, err)
    return best


def main():
    od, of, idr, iff = sys.argv[1], int(sys.argv[2]), sys.argv[3], int(sys.argv[4])
    oc, ic = R.load(od, of), R.load(idr, iff)
    ol, il = [desc(oc, i) for i in sky_draws(oc)], [desc(ic, i) for i in sky_draws(ic)]
    print("original: %d sky draws %s" % (len(ol), [(d["i"], d["prog"], d["count"]) for d in ol]))
    print("impl    : %d sky draws %s" % (len(il), [(d["i"], d["prog"], d["count"]) for d in il]))
    used = set()
    for o in ol:
        best = None
        for k, m in enumerate(il):
            if k in used or m["tex"] != o["tex"]:
                continue
            if m["count"] == o["count"] or (best is None):
                best = k
                if m["count"] == o["count"]:
                    break
        if best is None:
            print("draw %d (prog %d tex %s n %d): no counterpart in the implementation" % (o["i"], o["prog"], o["tex"], o["count"]))
            continue
        used.add(best)
        m = il[best]
        same = sum(1 for a, b in zip(o["mvp"], m["mvp"]) if a == b)
        print("draw %d <-> %d  prog %d tex %s  indices %d / %d  vtype %s / %s  uMVP bits equal %d / 16  uColor bits equal %s  state: depth %s / %s blend-en %s / %s cull-en %s / %s" % (
            o["i"], m["i"], o["prog"], o["tex"], o["count"], m["count"], o["vtype"], m["vtype"], same, o["color"] == m["color"], o["depth"], m["depth"], o["en"]["blend"],
            m["en"]["blend"], o["en"]["cull"], m["en"]["cull"]))
        if same != 16:
            print("      orig uMVP", " ".join("%08x" % x for x in o["mvp"]))
            print("      impl uMVP", " ".join("%08x" % x for x in m["mvp"]))
        if o["raw"] is not None and m["raw"] is not None and o["raw"].shape == m["raw"].shape:
            print("      raw vertex arrays equal: %s (%d vertices)" % (bool(np.array_equal(o["raw"], m["raw"])), len(o["raw"])))
        else:
            print("      vertex arrays: orig %s impl %s (an indexed vertex list against the port's triangle soup is expected)" % (None if o["raw"] is None else o["raw"].shape, None if m["raw"] is None else m["raw"].shape))
    for k, m in enumerate(il):
        if k not in used:
            print("impl draw %d (prog %d tex %s n %d): no counterpart in the original" % (m["i"], m["prog"], m["tex"], m["count"]))
    # the azimuth state: N of each side and the difference in BgRend calls (a step is 1.638 index units at rate 1, 2.184 at rate 2)
    ns = []
    for side in (ol, il):
        dome = next((d for d in side if d["tex"] == (512, 304)), None)
        ring = next((d for d in side if d["tex"] == (256, 32)), None)
        if dome is None or ring is None:
            ns.append(None)
            continue
        dm = np.array(dome["mvpf"], dtype=np.float64).reshape(4, 4).T
        rm = np.array(ring["mvpf"], dtype=np.float64).reshape(4, 4).T
        ns.append(solve_n(dm, rm))
    if all(n is not None for n in ns):
        print("euler index N: original %d (fit error %.2g)  implementation %d (fit error %.2g)  orig - impl = %d index units = %.1f calls at rate 1, %.1f at rate 2 (roty %.6f / %.6f)" % (
            ns[0][0], ns[0][1], ns[1][0], ns[1][1], ns[0][0] - ns[1][0], (ns[0][0] - ns[1][0]) / 1.6383, (ns[0][0] - ns[1][0]) / 2.1844, ns[0][0] / 10430.378, ns[1][0] / 10430.378))


if __name__ == "__main__":
    main()
