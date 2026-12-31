#!/usr/bin/env python3
"""rail_bits.py RAILDUMP ORIG_DIR ORIG_FRAME [--verbose]

Bit-level check of the port's baked rail instances (DGF_RAIL_DUMP, RailModelRenderer::dumpInstances: one 'RAI1' chunk per queued instance of trRilRendRail / trRilRendRailSub)
against the original's merged world vertices (the stride-20 float positions of the DrawBind streams): every baked vertex is looked up as a 32-bit pattern triple (exact hit) and by the
nearest original vertex within 4 mm (offset in ulps per axis). Reported per instance class (main window / sub-rail span, scaled or full run, by token) and overall; instances behind
the camera (all vertices w <= 0) are counted separately (the original merges them but they cannot show).

The dump format: 'RAI1' {u32 magic, u32 token, u32 flags (bit 0 sub-rail, bit 1 scaled, bit 2 baked), u32 nvert, f32 quat[4], f32 scale[3], f32 rel[3], f32 BaseVector[3], f32 posScale,
f32 posOff[3], s16 raw[3 * nvert], f32 baked[3 * nvert]}.
"""
import collections
import os
import struct
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))
sys.path.insert(0, HERE)
import gldt_report as R  # noqa: E402

try:
    from scipy.spatial import cKDTree
except ImportError:  # pragma: no cover
    cKDTree = None


def parse_dump(path, include_culled=False):
    raw = open(path, "rb").read()
    p = 0
    out = []
    while p + 16 <= len(raw):
        magic, token, flags, nv = struct.unpack_from("<4I", raw, p)
        if magic != 0x31494152:
            raise SystemExit("bad magic %08x at %d" % (magic, p))
        p += 16
        quat = struct.unpack_from("<4f", raw, p); p += 16
        scale = struct.unpack_from("<3f", raw, p); p += 12
        rel = struct.unpack_from("<3f", raw, p); p += 12
        bv = struct.unpack_from("<3f", raw, p); p += 12
        ps = struct.unpack_from("<f", raw, p)[0]; p += 4
        po = struct.unpack_from("<3f", raw, p); p += 12
        r = np.frombuffer(raw, dtype="<i2", count=3 * nv, offset=p).reshape(nv, 3); p += 6 * nv
        b = np.frombuffer(raw, dtype="<f4", count=3 * nv, offset=p).reshape(nv, 3); p += 12 * nv
        if (flags & 8) and not include_culled:
            continue   # culled by the original's model frustum test (flag bit 3): the original does not draw it
        out.append(dict(token=token, sub=bool(flags & 1), scaled=bool(flags & 2), baked=bool(flags & 4), culled=bool(flags & 8), nv=nv, quat=quat, scale=scale, rel=rel, bv=bv, ps=ps, po=po, raw=r, baked_v=b))
    return out


def mono(a):
    a = np.asarray(a, np.float32).view(np.int32).astype(np.int64)
    return np.where(a < 0, -(a & 0x7FFFFFFF), a)


def orig_vertices(cap):
    out = []
    for d in cap.draws:
        a = cap.attr(d, "pos")
        if a is None or a["type"] != 5126 or not d["en"]["depth"] or a["stride"] != 20:
            continue
        pos = cap.verts(d, "pos")
        if pos is None or pos.shape[1] < 3:
            continue
        out.append(pos[:, :3])
    v = np.unique(np.concatenate(out), axis=0)
    return v[(np.abs(v) < 1e5).all(1)]


def first_bind_mvp(cap):
    for d in cap.draws:
        v = d.get("uni", {}).get("uMVPMatrix") or d.get("uni", {}).get("uMvp")
        if v and len(v["v"]) == 16 and abs(v["v"][15]) > 100 and d["en"]["depth"]:
            return np.array(v["v"], np.float64).reshape(4, 4).T
    return None


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    objs = parse_dump(args[0])
    cap = R.load(args[1], int(args[2]))
    ov = orig_vertices(cap)
    mvp = first_bind_mvp(cap)
    keys = set(map(tuple, ov.view(np.uint32).tolist()))
    tree = cKDTree(ov.astype(np.float64))
    print("%d instances (%d main, %d sub; %d scaled; %d baked); original merged world vertices %d" % (
        len(objs), sum(not o["sub"] for o in objs), sum(o["sub"] for o in objs), sum(o["scaled"] for o in objs), sum(o["baked"] for o in objs), len(ov)))
    cls = collections.defaultdict(lambda: np.zeros(7, int))
    tok = collections.defaultdict(lambda: np.zeros(4, int))
    for o in objs:
        v = o["baked_v"].astype(np.float32)
        h = np.c_[v.astype(np.float64), np.ones(len(v))] @ mvp.T
        front = h[:, 3] > 0
        exact = np.array([t in keys for t in map(tuple, v.view(np.uint32).tolist())])
        dd, ii = tree.query(v.astype(np.float64), k=1, distance_upper_bound=0.004)
        near = np.isfinite(dd)
        name = ("sub" if o["sub"] else "main") + (" scaled" if o["scaled"] else " full")
        if not front.any():
            name += " (behind the camera)"
        c = cls[name]
        c += np.array([1, len(v), exact.sum(), (near & ~exact).sum(), (~near).sum(), int(exact.all()), int(not near.any())])
        t = tok[o["token"]]
        t += np.array([1, len(v), exact.sum(), (~near).sum()])
        if "--verbose" in sys.argv and not exact.all() and front.any():
            print("  inst token %08x %s%s rel=(%.3f,%.3f,%.3f) scale=(%.4f,%.4f,%.4f): exact %d / %d, no counterpart %d" % (
                o["token"], "sub" if o["sub"] else "main", " scaled" if o["scaled"] else "", *o["rel"], *o["scale"], exact.sum(), len(v), (~near).sum()))
    print("\n| instance class | instances | vertices | bit-identical | within 4 mm, not identical | no counterpart | instances all-exact | instances with no counterpart at all |")
    print("|---|---:|---:|---:|---:|---:|---:|---:|")
    tot = np.zeros(7, int)
    for k, c in sorted(cls.items()):
        print("| %s | %d | %d | %d (%.1f %%) | %d | %d | %d | %d |" % (k, c[0], c[1], c[2], 100.0 * c[2] / max(c[1], 1), c[3], c[4], c[5], c[6]))
        tot += c
    print("| ALL | %d | %d | %d (%.1f %%) | %d | %d | %d | %d |" % (tot[0], tot[1], tot[2], 100.0 * tot[2] / max(tot[1], 1), tot[3], tot[4], tot[5], tot[6]))
    print("\nper token (top 12 by vertices): instances, vertices, exact, no counterpart")
    for t, c in sorted(tok.items(), key=lambda kv: -kv[1][1])[:12]:
        print("  %08x  %4d  %6d  %6d (%.1f %%)  %5d" % (t, c[0], c[1], c[2], 100.0 * c[2] / max(c[1], 1), c[3]))


if __name__ == "__main__":
    main()
