#!/usr/bin/env python3
"""oki_bits.py OKIDUMP ORIG_CAPTURE_DIR ORIG_FRAME [--classes FILE]

Bit-level check of the port's baked oki vertices against the original's merged world geometry (the stride-20 float positions of the DrawBind streams):
every vertex the port bakes (DGF_OKI_DUMP, the 'OKI1' chunks: per object {modelIdx, world position, rotY, rotAngle, nvert} and per vertex {local, baked})
is looked up in the original's vertex set as a bit pattern (exact hit) and by the nearest original vertex within 4 mm (offset in ulps per axis).
The report is per model (exact fraction) and overall, split by the object's rotation (rotAngle == 0: the node matrix is the identity).

  oki_bits.py okidump.bin ORIG_DIR FRAME            overall and the 25 worst models
  --by-model                                        every model

The dump format (gl_renderer.h OkiDump): 'OKI2' {u32 magic, i32 modelIdx, f32 scale, f32 off[3], u32 n, u32 amsId, f32 BaseVector[3], s16 raw[3n]} precedes an object's 'OKI1'
{u32 magic, i32 modelIdx, f32 wx wy wz rotY rotAngle yoff, i32 pdbYUp shaded nvert, then nvert * f32 {lx ly lz bx by bz}} when the object is an .ams model with integers.
"""
import collections
import os
import struct
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))
import gldt_report as R  # noqa: E402

try:
    from scipy.spatial import cKDTree
except ImportError:  # pragma: no cover
    cKDTree = None


def parse_dump(path):
    raw = open(path, "rb").read()
    p = 0
    objs = []
    pend = None
    while p + 8 <= len(raw):
        magic, mi = struct.unpack_from("<II", raw, p)
        if magic == 0x324B494F:  # OKI2
            scale, o0, o1, o2 = struct.unpack_from("<4f", raw, p + 8)
            n, amsid = struct.unpack_from("<II", raw, p + 24)
            hdr = 32 if os.environ.get("OKI_DUMP_NOBV") else 44   # OKI_DUMP_NOBV=1: dumps of the first lane build, without the BaseVector
            bv = struct.unpack_from("<3f", raw, p + 32) if hdr == 44 else None
            r = np.frombuffer(raw, dtype="<i2", count=3 * n, offset=p + hdr).reshape(n, 3)
            pend = dict(scale=scale, off=(o0, o1, o2), raw=r, amsid=amsid, bv=bv)
            p += hdr + 6 * n
        elif magic == 0x314B494F:  # OKI1
            wx, wy, wz, rotY, rotA, yoff = struct.unpack_from("<6f", raw, p + 8)
            pdb, shaded, nv = struct.unpack_from("<3i", raw, p + 32)
            p += 44
            arr = np.frombuffer(raw, dtype="<f4", count=6 * nv, offset=p).reshape(nv, 6)
            p += 24 * nv
            o = dict(mi=mi, w=(wx, wy, wz), rotY=rotY, rotA=rotA, nv=nv, loc=arr[:, :3], out=arr[:, 3:], ams=None)
            if pend is not None and pend["raw"].shape[0] == nv:
                o["ams"] = pend
            pend = None
            objs.append(o)
        else:
            raise SystemExit("bad magic %08x at %d" % (magic, p))
    return objs


def family(name):
    """Name-stem family of an oki model (the archive names the original ships: tools/lane/oki_names.cpp). The stems, read from the names of the three reference frames:
    r*_bo_* = line-side buildings and objects, *_st*hm* / bl_st* / oc_bo_st* = station structures (platform houses), homnoy* = platform roofs, bl_hu / pcom*_h* / com_h = humans,
    yam_hasi* / *gard* = bridges and girders (hashi, gaado), tree* = trees, os_uekom* = plantings (hedges), *saku* = fences (saku), r*denty* = utility poles (denchu),
    *ksn* = overhead-wire (kansen) supports, *sig* / *singou* = signals, spdp* = speed plates, *grd* = ground plates, car* = train cars, Sd_ / sd_ = signs,
    dm_*kage* = shadow dummies, RL* / bl_rail = rails, ya_oudan = crossings, *mhway* / *shway* / mob_* = road objects, pcomg / com_b = common props; the C* / CE* / CBS* codes
    of the station packs stay "other" (no meaning recorded)."""
    n = name.lower()
    if n.startswith("car"):
        return "train car"
    for key, fam in (("tree", "tree"), ("uekom", "planting"), ("saku", "fence"), ("denty", "utility pole"), ("sig", "signal"), ("singou", "signal"),
                     ("spdp", "sign (speed plate)"), ("grd", "ground plate"), ("kage", "shadow"), ("hasi", "bridge / girder"), ("gard", "bridge / girder"),
                     ("homnoy", "platform roof"), ("hm", "station structure"), ("bl_st", "station structure"), ("_st", "station structure"), ("bl_hu", "human"),
                     ("_hu", "human"), ("com_h", "human"), ("ksn", "wire support"), ("sd_", "sign"), ("oudan", "crossing"), ("mhway", "road object"),
                     ("shway", "road object"), ("yahw", "road object"), ("oshw", "road object"), ("mob_", "road object"), ("rail", "rail"), ("rl", "rail"),
                     ("_bo", "building / object"), ("bld", "building / object"), ("pcom", "common prop"), ("com_", "common prop")):
        if key in n:
            return fam
    return "other"


def load_names(path):
    out = {}
    if path:
        for line in open(path):
            i, _, n = line.rstrip("\n").partition("\t")
            out[int(i)] = n
    return out


def mono(a):
    a = np.asarray(a, np.float32).view(np.int32).astype(np.int64)
    return np.where(a < 0, -(a & 0x7FFFFFFF), a)


def orig_vertices(cap):
    out = []
    for d in cap.draws:
        a = cap.attr(d, "pos")
        if a is None or a["type"] != 5126 or a["stride"] != 20 or not d["en"]["depth"]:
            continue
        pos = cap.verts(d, "pos")
        if pos is None or pos.shape[1] < 3:
            continue
        out.append(pos[:, :3])
    v = np.unique(np.concatenate(out), axis=0)
    return v[(np.abs(v) < 1e5).all(1)]


def exact_by_model(objs, keys, tree):
    """model index -> [vertices, bit-exact hits, paired within 4 mm] of a dump against the original's vertex keys."""
    per = collections.defaultdict(lambda: [0, 0, 0])
    for o in objs:
        out = o["out"].astype(np.float32)
        hit = np.fromiter(((int(a), int(b), int(c)) in keys for a, b, c in out.view(np.uint32)), bool, count=len(out))
        dd, _ = tree.query(out.astype(np.float64), k=1, distance_upper_bound=0.004)
        pm = per[o["mi"]]
        pm[0] += len(out); pm[1] += int(hit.sum()); pm[2] += int(np.isfinite(dd).sum())
    return per


def main():
    argv = sys.argv[1:]
    before = None
    if "--before" in argv:   # --before DUMP: the same frame with DGF_OKI_AMS=0 (no 'OKI2' chunks): the per-family table gets a before column
        k = argv.index("--before")
        before = argv[k + 1]
        del argv[k:k + 2]
    names = {}
    if "--names" in argv:   # --names a.tsv,b.tsv (ids are unique per archive; pass the line's own file)
        k = argv.index("--names")
        for f in argv[k + 1].split(","):
            names.update(load_names(f))
        del argv[k:k + 2]
    args = [a for a in argv if not a.startswith("--")]
    objs = parse_dump(args[0])
    cap = R.load(args[1], int(args[2]))
    ov = orig_vertices(cap)
    print("objects %d (with integers %d), vertices %d; original merged vertices %d" % (len(objs), sum(o["ams"] is not None for o in objs), sum(o["nv"] for o in objs), len(ov)))
    keys = {(int(a), int(b), int(c)) for a, b, c in ov.view(np.uint32)}
    tree = cKDTree(ov.astype(np.float64))
    per = collections.defaultdict(lambda: [0, 0, 0, 0])   # model -> [vertices, exact hits, paired within 4 mm, rot0 vertices]
    fam = collections.defaultdict(lambda: [0, 0, 0, 0, 0])   # family -> [objects, vertices, exact hits, paired within 4 mm, > 1 mm paired]
    desync = 0
    tot = collections.Counter()
    ulph = collections.Counter()
    for o in objs:
        out = o["out"].astype(np.float32)
        hit = np.fromiter(((int(a), int(b), int(c)) in keys for a, b, c in out.view(np.uint32)), bool, count=len(out))
        dd, ii = tree.query(out.astype(np.float64), k=1, distance_upper_bound=0.004)
        ok = np.isfinite(dd)
        rot0 = o["rotA"] == 0.0
        for tag, sel in (("rot0", rot0), ("rot", not rot0)):
            if not sel:
                continue
            tot[tag + "_n"] += len(out)
            tot[tag + "_exact"] += int(hit.sum())
            tot[tag + "_paired"] += int(ok.sum())
        if o["ams"] is not None:   # the baked vertex against the earlier placement w + RotY * local: more than 1.5 mm = the integers and the local floats disagree
            cs, sn = np.float32(np.cos(o["rotA"])), np.float32(np.sin(o["rotA"]))
            L = o["loc"].astype(np.float64)
            W = np.array(o["w"], np.float64)
            ref = np.stack([W[0] + L[:, 0] * cs + L[:, 2] * sn, W[1] + L[:, 1], W[2] - L[:, 0] * sn + L[:, 2] * cs], 1)
            # the original quantises the angle to 1/65536 of a turn (sceVu0RotMatrixY 0x199514, table sine): up to 4.8e-5 rad of the lateral radius on top of 1.5 mm of rounding
            rad = np.hypot(L[:, 0], L[:, 2])
            desync += int((np.abs(out.astype(np.float64) - ref).max(1) > 1.5e-3 + 4.9e-5 * rad).sum())
        nm = names.get(o["ams"]["amsid"], "?") if o["ams"] is not None else "(no integers)"
        fm = fam[family(nm) if names else "-"]
        fm[0] += 1; fm[1] += len(out); fm[2] += int(hit.sum()); fm[3] += int(ok.sum())
        if ok.any():
            fm[4] += int((np.abs(out[ok].astype(np.float64) - ov[ii[ok]]).max(1) > 1e-3).sum())
        pm = per[o["mi"]]
        pm[0] += len(out); pm[1] += int(hit.sum()); pm[2] += int(ok.sum()); pm[3] += len(out) if rot0 else 0
        if ok.any():
            u = mono(out[ok]) - mono(ov[ii[ok]].astype(np.float32))
            for ax in range(3):
                for k in np.clip(u[:, ax], -3, 3):
                    ulph[(rot0, ax, int(k))] += 1
    for tag in ("rot0", "rot"):
        n = tot[tag + "_n"]
        if n:
            print("%-5s vertices %7d  bit-exact in the original set %6.2f %%  paired within 4 mm %6.2f %%" % (tag, n, 100.0 * tot[tag + "_exact"] / n, 100.0 * tot[tag + "_paired"] / n))
    for r0 in (True, False):
        for ax in range(3):
            h = {k: ulph[(r0, ax, k)] for k in range(-3, 4)}
            print("  %s axis %d ulp difference (clipped +-3): %s" % ("rot0" if r0 else "rot ", ax, h))
    if before and names:
        bo = parse_dump(before)
        bper = exact_by_model(bo, keys, tree)
        mi_fam = {}
        for o in objs:
            if o["ams"] is not None:
                mi_fam[o["mi"]] = family(names.get(o["ams"]["amsid"], "?"))
        bf = collections.defaultdict(lambda: [0, 0])
        for mi, (n, e, pr) in bper.items():
            f = mi_fam.get(mi, "other")
            bf[f][0] += n; bf[f][1] += e
        print("exact vertices by family, before (DGF_OKI_AMS=0) -> after:")
        for k_, (no, nv, e, pr, big) in sorted(fam.items(), key=lambda kv: -kv[1][1]):
            n0, e0 = bf.get(k_, [0, 0])
            print("  %-20s vertices %7d   exact %6.2f %% -> %6.2f %%" % (k_, nv, 100.0 * e0 / max(n0, 1), 100.0 * e / max(nv, 1)))
    print("baked vertices outside 1.5 mm + 4.9e-5 rad of the radius from w + RotY * local (desync of the integers): %d" % desync)
    if names:
        print("per name-stem family: objects  vertices  exact %  paired %  paired > 1 mm")
        for k, (no, nv, e, pr, big) in sorted(fam.items(), key=lambda kv: -kv[1][1]):
            print("  %-20s %5d %8d  %6.2f  %6.2f  %5d" % (k, no, nv, 100.0 * e / max(nv, 1), 100.0 * pr / max(nv, 1), big))
    rows = sorted(per.items(), key=lambda kv: -kv[1][0])
    show = rows if "--by-model" in sys.argv else rows[:25]
    print("per model (most vertices first): model  vertices  exact %  paired %")
    for mi, (n, e, pr, r0) in show:
        print("  %4d %7d  %6.2f  %6.2f" % (mi, n, 100.0 * e / n, 100.0 * pr / n))


if __name__ == "__main__":
    main()
