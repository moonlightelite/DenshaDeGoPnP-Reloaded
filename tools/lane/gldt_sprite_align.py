#!/usr/bin/env python3
"""sprite_align.py ORIG_DIR IMPL_DIR
Align the 2D draw lists of an original and an implementation gldt capture by their texture sizes (difflib) and compare the blend
func of every matched pair; lists the draws with a blend mismatch, and the unmatched draws on each side."""
import difflib
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import gldt_report as g


def seq(d):
    cap = g.load(d)
    out = []
    for i, r in enumerate(cap.draws):
        if r["call"] != "DrawArrays" or r["en"]["depth"] != 0:
            continue
        t = r["tex"][0] if r["tex"] else None
        try:
            bb = [round(float(x), 1) for x in cap.bbox(r)]
        except Exception:
            bb = None
        out.append(dict(i=i, tex=(t["w"], t["h"]) if t else None, blend=tuple(r["blend"][:2]), bbox=bb))
    return out


so, si = seq(sys.argv[1]), seq(sys.argv[2])
a = [s["tex"] for s in so]
b = [s["tex"] for s in si]
sm = difflib.SequenceMatcher(None, a, b, autojunk=False)
matched = 0
bad = []
for blk in sm.get_matching_blocks():
    for k in range(blk.size):
        x, y = so[blk.a + k], si[blk.b + k]
        matched += 1
        if x["blend"][1] != y["blend"][1]:
            bad.append((x, y))
print("original 2D draws %d, impl 2D draws %d, matched by texture size %d" % (len(so), len(si), matched))
print("blend mismatches among the matched draws: %d" % len(bad))
for x, y in bad:
    print("  orig #%d %s %s %s | impl #%d %s %s %s" % (x["i"], x["tex"], x["blend"], x["bbox"], y["i"], y["tex"], y["blend"], y["bbox"]))
un_o = [so[i] for i in range(len(so)) if all(not (blk.a <= i < blk.a + blk.size) for blk in sm.get_matching_blocks())]
un_i = [si[i] for i in range(len(si)) if all(not (blk.b <= i < blk.b + blk.size) for blk in sm.get_matching_blocks())]
print("unmatched original draws: %d, unmatched impl draws: %d" % (len(un_o), len(un_i)))
print("  additive among unmatched orig:", [(s["i"], s["tex"]) for s in un_o if s["blend"][1] == 1])
print("  additive among unmatched impl:", [(s["i"], s["tex"]) for s in un_i if s["blend"][1] == 1])
