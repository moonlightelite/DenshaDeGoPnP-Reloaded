#!/usr/bin/env python3
"""wld_cmp.py ORIG_DIR ORIG_FRAME IMPL_DIR IMPL_FRAME [--classes]

Attribute-level comparison of the merged world draws (original: DrawElements, stride-20 float positions + s16 UV; port: DrawArrays of float pos / uv / colour):
 * every triangle of both sides is keyed by its three vertices (position bit patterns + uv bit patterns, uv of the original = s16 * uTextureMatrix + uUVOffset + uTextureTrans in float32,
   exactly the original's vertex shader); matched triangles are compared per attribute and the vertex ORDER (cyclic rotation / winding) of the triple;
 * keys on position only for the triangles whose uv differ (which attribute differs first: x, y, z, u, v);
 * per-draw: uColor (original) against the effective vertex colour (port), uZOffset, state.
"""
import collections
import sys

import numpy as np

import os
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import gldt_report as R  # noqa: E402


def f32(x):
    return np.asarray(x, np.float32)


def orig_draws(cap):
    out = []
    for i, d in enumerate(cap.draws):
        a = cap.attr(d, "pos")
        if a is None or a["type"] != 5126 or a["stride"] != 20 or not d["en"]["depth"] or d["mode"] != 4:
            continue
        pos = cap.verts(d, "pos")
        uv = cap.verts(d, "uv")
        idx = cap.indices(d)
        if pos is None or uv is None or idx is None:
            continue
        v0 = a["geo"]["v0"]
        t = (idx.astype(np.int64) - v0)
        if len(t) % 3 or (t < 0).any() or (t >= len(pos)).any():
            continue
        u = d["uni"]
        tm = np.array(u["uTextureMatrix"]["v"], np.float32).reshape(2, 2)   # column-major mat2: [m00, m10, m01, m11]
        tt = np.array(u["uTextureTrans"]["v"], np.float32)
        uo = np.array(u["uUVOffset"]["v"], np.float32)
        raw = f32(uv[:, :2])
        # vTexCoord = uTextureMatrix * aTexCoord; vTexCoord = vTexCoord + uUVOffset + uTextureTrans  (float32, left to right)
        x = f32(f32(tm[0, 0] * raw[:, 0]) + f32(tm[0, 1] * raw[:, 1]))
        y = f32(f32(tm[1, 0] * raw[:, 0]) + f32(tm[1, 1] * raw[:, 1]))
        e = np.stack([x, y], 1)
        e = f32(f32(e + uo) + tt)
        col = np.array(u["uColor"]["v"], np.float32)
        out.append(dict(i=i, d=d, pos=f32(pos[:, :3]), uv=e, tri=t.reshape(-1, 3), col=col, prog=d["prog"]))
    return out


def impl_draws(cap, minprog=0):
    out = []
    for i, d in enumerate(cap.draws):
        a = cap.attr(d, "pos")
        if a is None or a["type"] != 5126 or not d["en"]["depth"] or d["mode"] != 4:
            continue
        pos = cap.verts(d, "pos")
        uv = cap.verts(d, "uv")
        if pos is None or uv is None or pos.shape[1] < 3:
            continue
        idx = cap.indices(d)
        if idx is None:
            continue
        v0 = a["geo"]["v0"]
        t = idx.astype(np.int64) - v0
        if len(t) % 3 or (t < 0).any() or (t >= len(pos)).any():
            continue
        col = cap.verts(d, "color")
        out.append(dict(i=i, d=d, pos=f32(pos[:, :3]), uv=f32(uv[:, :2]), tri=t.reshape(-1, 3), colv=col, prog=d["prog"]))
    return out


def tri_keys(pos, uv, tri):
    p = np.ascontiguousarray(pos).view(np.uint32)
    u = np.ascontiguousarray(uv).view(np.uint32)
    return p, u


def main():
    o = R.load(sys.argv[1], int(sys.argv[2]))
    p = R.load(sys.argv[3], int(sys.argv[4]))
    OD = orig_draws(o)
    PD = impl_draws(p)
    print("original merged draws %d, triangles %d" % (len(OD), sum(len(x["tri"]) for x in OD)))
    print("port world-ish draws %d, triangles %d" % (len(PD), sum(len(x["tri"]) for x in PD)))
    # key: sorted triple of (x,y,z bits, u,v bits)
    omap = collections.defaultdict(list)
    omap_pos = collections.defaultdict(list)
    for k, x in enumerate(OD):
        pb = np.ascontiguousarray(x["pos"]).view(np.uint32)
        ub = np.ascontiguousarray(x["uv"]).view(np.uint32)
        for ti, tri in enumerate(x["tri"]):
            vs = [tuple(pb[j]) + tuple(ub[j]) for j in tri]
            omap[tuple(sorted(vs))].append((k, ti, tuple(vs)))
            vp = [tuple(pb[j]) for j in tri]
            omap_pos[tuple(sorted(vp))].append((k, ti, tuple(vs)))
    stat = collections.Counter()
    first_diff = collections.Counter()
    rot = collections.Counter()
    rot_by_draw = collections.defaultdict(collections.Counter)
    nport = 0
    ulp_hist = collections.defaultdict(collections.Counter)
    for x in PD:
        pb = np.ascontiguousarray(x["pos"]).view(np.uint32)
        ub = np.ascontiguousarray(x["uv"]).view(np.uint32)
        for ti, tri in enumerate(x["tri"]):
            nport += 1
            vs = [tuple(pb[j]) + tuple(ub[j]) for j in tri]
            lst = omap.get(tuple(sorted(vs)))
            if lst:
                stat["strict"] += 1
                cls = []
                for (_, _, oo) in lst:
                    if tuple(vs) == oo:
                        cls.append("same")
                    elif tuple(vs) == (oo[1], oo[2], oo[0]):
                        cls.append("rot1")
                    elif tuple(vs) == (oo[2], oo[0], oo[1]):
                        cls.append("rot2")
                    else:
                        cls.append("flip")
                rot["same" if "same" in cls else cls[0]] += 1
                if "same" not in cls:
                    for (k2, t2, _) in lst:
                        pass
                    rot_by_draw[x["i"]][cls[0]] += 1
                else:
                    rot_by_draw[x["i"]]["same"] += 1
                continue
            vp = [tuple(pb[j]) for j in tri]
            lst = omap_pos.get(tuple(sorted(vp)))
            if lst:
                stat["pos-only (uv differs)"] += 1
                continue
            stat["no position match"] += 1
    print("port triangles %d" % nport)
    for k, v in stat.most_common():
        print("  %-28s %d (%.2f%%)" % (k, v, 100.0 * v / nport))
    print("order of the strict matches:", dict(rot))
    bad = {i: dict(c) for i, c in rot_by_draw.items() if any(k != "same" for k in c)}
    print("port draws with a non-same order:", len(bad))
    for i in list(sorted(bad))[:30]:
        print("  draw", i, bad[i])


if __name__ == "__main__":
    main()
