#!/usr/bin/env python3
"""oki_order_cmp.py MODE ORIG_DIR ORIG_FRAME KEYLOG SWAP [DRAW]

The order of the original's merged world draws against the port's per-object oki draws (local/research/scene_leftovers_2026-11-13.md section 3).
KEYLOG = the port's DGF_OKI_KEYLOG file ('P' lines: one per oki draw in production order: swap, object index, masked, clip-w key, tag with mi / pl / id / bit patterns / n / v0 / slot / hu / dsc); SWAP = the
frame of the log that shows the same scene as the original's ring frame (same camera). Every port draw is placed in the original's merged draw that holds the bit pattern of its FIRST vertex (position x y z); the
original's position of an object is its triangle index there.
  cmp    ORIG_DIR ORIG_FRAME KEYLOG SWAP        per merged draw: inverted pairs of several candidate submission orders (port loop order, reversed, depth, slots descending, alpha class + slots descending)
  groups ORIG_DIR ORIG_FRAME KEYLOG SWAP        per colour draw 0..4: the objects in the original's order, M = the object also has a masked draw (the alpha-band class)
  disp   ORIG_DIR ORIG_FRAME KEYLOG SWAP DRAW   rank displacement of every object between the predicted order (alpha class, slots descending, production order) and the original's, largest first
"""
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, ".."))
import gldt_report as R  # noqa: E402
import wld_cmp as W  # noqa: E402


def parse_p(path, swap):
    out = []
    for line in open(path):
        if not line.startswith("P "):
            continue
        a = line.split(None, 5)
        if int(a[1]) != swap:
            continue
        tag = dict(kv.split("=") for kv in a[5].split())
        out.append((int(a[2]), int(a[3]), float(a[4]), tag))
    return out


def vertex_index(cap):
    OD = W.orig_draws(cap)
    maps = []
    for x in OD:
        pb = np.ascontiguousarray(x["pos"]).view(np.uint32)
        d = {}
        for ti, t in enumerate(x["tri"]):
            for j in t:
                d.setdefault(tuple(pb[j]), []).append(ti)
        maps.append(d)
    return OD, maps


def place(plist, maps, only_draw=None):
    """per merged draw: {object index: (original triangle index, slot, depth key)}"""
    per = [dict() for _ in maps]
    for oi, masked, key, tag in plist:
        v0 = tuple(int(h, 16) for h in tag["v0"].split(","))
        for k, d in enumerate(maps):
            if only_draw is not None and k != only_draw:
                continue
            tl = d.get(v0)
            if tl:
                per[k].setdefault(oi, (min(tl), int(tag.get("slot", "0")), key, int(tag.get("rec", "-1"))))
                break
    return per


def inversions(order, pos):
    inv = n = 0
    for i in range(len(order)):
        for j in range(i + 1, len(order)):
            n += 1
            if pos[order[i]] > pos[order[j]]:
                inv += 1
    return inv, n


def main():
    mode, od, of, logp, swap = sys.argv[1], sys.argv[2], int(sys.argv[3]), sys.argv[4], int(sys.argv[5])
    plist = parse_p(logp, swap)
    cap = R.load(od, of)
    OD, maps = vertex_index(cap)
    masked_objs = {oi for oi, m, key, tag in plist if m}
    per = place(plist, maps)
    if mode == "cmp":
        cands = {
            "oi asc (port loop)": lambda oi, s, k, r: oi,
            "oi desc": lambda oi, s, k, r: -oi,
            "depth far first": lambda oi, s, k, r: -k,
            "slot desc, oi asc": lambda oi, s, k, r: (-s, oi),
            "alpha class, slot desc, oi": lambda oi, s, k, r: (1 if oi in masked_objs else 0, -s, oi),
            "alpha class, slot desc, rec, oi": lambda oi, s, k, r: (1 if oi in masked_objs else 0, -s, r, oi),
        }
        for k in range(len(OD)):
            items = {oi: v for oi, v in per[k].items()}
            print("original draw %d (%d triangles): %d port objects placed" % (k, len(OD[k]["tri"]), len(items)))
            if len(items) < 2:
                continue
            pos = {oi: v[0] for oi, v in items.items()}
            for name, f in cands.items():
                order = sorted(items, key=lambda oi: f(oi, items[oi][1], items[oi][2], items[oi][3]))
                inv, n = inversions(order, pos)
                print("   %-32s inverted pairs %5d of %6d = %5.2f %%" % (name, inv, n, 100.0 * inv / max(1, n)))
                if name.startswith("alpha class, slot desc, rec") and inv and "--pairs" in sys.argv:
                    tags = {}
                    for o2, m2, k2, t2 in plist:
                        tags.setdefault(o2, t2)
                    for i in range(len(order)):
                        for j in range(i + 1, len(order)):
                            if pos[order[i]] > pos[order[j]]:
                                a, b = order[i], order[j]
                                print("      predicted %d (slot %d rec %d mi %s dsc %s) before %d (slot %d rec %d mi %s dsc %s); the original has them the other way" % (
                                    a, items[a][1], items[a][3], tags[a]["mi"], tags[a].get("dsc"), b, items[b][1], items[b][3], tags[b]["mi"], tags[b].get("dsc")))
    elif mode == "groups":
        for k in range(min(5, len(OD))):
            items = per[k]
            order = sorted(items, key=lambda oi: items[oi][0])
            print("draw %d (%d objects), original order, M = the object also has a masked draw:" % (k, len(order)))
            print("   " + "".join("M" if oi in masked_objs else "." for oi in order))
    elif mode == "disp":
        k = int(sys.argv[6])
        items = per[k]
        pred = sorted(items, key=lambda oi: (1 if oi in masked_objs else 0, -items[oi][1], items[oi][3], oi))
        orig = sorted(items, key=lambda oi: items[oi][0])
        rp = {oi: i for i, oi in enumerate(pred)}
        ro = {oi: i for i, oi in enumerate(orig)}
        tags = {}
        for oi, m, key, tag in plist:
            tags.setdefault(oi, tag)
        print("objects %d; oi slot mi n predicted-rank original-rank (original - predicted)" % len(items))
        for oi in sorted(items, key=lambda oi: -abs(rp[oi] - ro[oi]))[:30]:
            t = tags[oi]
            print("%4d %4d mi=%s n=%s  %3d %3d  %+d" % (oi, items[oi][1], t["mi"], t["n"], rp[oi], ro[oi], ro[oi] - rp[oi]))
    else:
        print(__doc__)
        sys.exit(2)


main()
