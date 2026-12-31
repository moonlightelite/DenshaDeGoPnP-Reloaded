#!/usr/bin/env python3
"""rail_hyp_diff.py HYP.bin ORIG_DIR ORIG_FRAME RAIL.bin [--list N] [--csv OUT]

Per rail record: which LOD tiers (full runs, tools/lane/rail_lab.cpp hypotheses: record i, tier t = run of 1 / 2 / 4 / 8 / 16 / 32 records baked through the DrawBind chain) exist in the
ORIGINAL's merged world vertex set and which the port's DGF_RAIL_DUMP emits.  A hypothesis counts as present in a set when every vertex (all but two, for the original: stale / clipped
triangles) is a bit-exact member.  Reports the original-only and port-only hypotheses (record, source main / sub, tier, type) split by whether any vertex projects inside the screen through
the original's own uMVPMatrix (on-screen differences are the visible ones), and the tier shift of records that both sets cover at different tiers.

The record numbers are indices into the rail_lab table (main RailTable then SubRailTable of the pack).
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
import rail_bits as RB  # noqa: E402


def load_hyp(path):
    raw = open(path, "rb").read()
    p = 0
    H = []
    while p < len(raw):
        i, sub, tier, typ, mi, nv = struct.unpack_from("<6I", raw, p)
        p += 24
        v = np.frombuffer(raw, dtype="<f4", count=3 * nv, offset=p).reshape(nv, 3)
        p += 12 * nv
        H.append((i, sub, tier, typ, mi, v))
    return H


def keyset(v):
    return set(map(tuple, np.asarray(v, np.float32).view(np.uint32).tolist()))


def present_masks(H, okeys, pkeys):
    out = []
    for (i, sub, tier, typ, mi, v) in H:
        t = list(map(tuple, v.view(np.uint32).tolist()))
        inO = sum(x in okeys for x in t)
        inP = sum(x in pkeys for x in t)
        out.append((inO >= len(t) - 2, inP == len(t)))
    return out


def screen_inside(mvp, v):
    h = np.c_[v.astype(np.float64), np.ones(len(v))] @ mvp.T
    w = h[:, 3]
    with np.errstate(divide="ignore", invalid="ignore"):
        x, y = h[:, 0] / w, h[:, 1] / w
    return bool(((w > 0) & (np.abs(x) <= 1.0) & (np.abs(y) <= 1.0)).any()), bool((w > 0).any())


def analyse(H, cap, objs):
    mvp = RB.first_bind_mvp(cap)
    okeys = keyset(RB.orig_vertices(cap))
    pkeys = set()
    for o in objs:
        pkeys.update(keyset(o["baked_v"]))
    pm = present_masks(H, okeys, pkeys)
    rows = []
    for (h, (fo, fp)) in zip(H, pm):
        if not (fo or fp):
            continue
        i, sub, tier, typ, mi, v = h
        ins, front = screen_inside(mvp, v)
        rows.append(dict(rec=i, sub=bool(sub), tier=tier, type=typ, model=mi, inO=fo, inP=fp, onscreen=ins, front=front))
    return rows


def summarise(rows, title, nlist=40, out=sys.stdout):
    c = collections.Counter()
    for r in rows:
        key = ("both" if r["inO"] and r["inP"] else "orig-only" if r["inO"] else "port-only")
        c[(key, "on-screen" if r["onscreen"] else "front" if r["front"] else "behind")] += 1
    print("== " + title, file=out)
    for k in sorted(c):
        print("  %-10s %-9s %d" % (k[0], k[1], c[k]), file=out)
    # tier shifts: records that have a tier present in both sets but the sets of tiers differ
    byrec = collections.defaultdict(lambda: ([], []))
    for r in rows:
        if r["inO"]:
            byrec[(r["rec"], r["sub"])][0].append(r["tier"])
        if r["inP"]:
            byrec[(r["rec"], r["sub"])][1].append(r["tier"])
    shift = collections.Counter()
    for k, (a, b) in byrec.items():
        if a and b and set(a) != set(b):
            shift[(tuple(sorted(a)), tuple(sorted(b)))] += 1
    if shift:
        print("  records covered by both at different tier sets (orig tiers -> port tiers): %d" % sum(shift.values()), file=out)
        for k, n in shift.most_common(12):
            print("    %s -> %s : %d" % (k[0], k[1], n), file=out)
    n = 0
    for r in sorted(rows, key=lambda r: (r["rec"], r["tier"])):
        if r["inO"] != r["inP"] and (r["onscreen"] or r["front"]):
            print("  %-9s rec %6d %s tier %d type %d model %d %s" % (
                "orig-only" if r["inO"] else "port-only", r["rec"], "sub " if r["sub"] else "main", r["tier"], r["type"], r["model"], "ON-SCREEN" if r["onscreen"] else "front"), file=out)
            n += 1
            if n >= nlist:
                print("  ...", file=out)
                break


def main():
    a = [x for x in sys.argv[1:] if not x.startswith("--")]
    nlist = 40
    if "--list" in sys.argv:
        nlist = int(sys.argv[sys.argv.index("--list") + 1])
        a = [x for x in a if x != str(nlist)]
    H = load_hyp(a[0])
    cap = R.load(a[1], int(a[2]))
    objs = RB.parse_dump(a[3])
    rows = analyse(H, cap, objs)
    summarise(rows, "%s frame %s vs %s" % (a[1], a[2], a[3]), nlist)


if __name__ == "__main__":
    main()
