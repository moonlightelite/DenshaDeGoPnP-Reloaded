#!/usr/bin/env python3
"""gldt_diffcap.py A_DIR B_DIR A.png B.png [--af N] [--bf N] [--thr 6]

Compare two captures of the SAME scene made by the same draw list (an A/B pair of one build with different state
toggles). Draws are matched by their index in the frame (the draw lists must have the same length; the tool says
so otherwise). Prints
  * per state field: how many draws differ (blend/depth/cull/filters/wrap/uniform values ...),
  * the pixels that changed between the two screenshots (|diff| > thr in any channel), attributed through B's id
    buffer to the draws that own them, and aggregated per changed state field.
No extra lane run is needed to attribute a change that came from several toggles at once.
"""
import argparse
import collections
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gldt_idbuf as IB  # noqa: E402
import gldt_report as R  # noqa: E402


def fields(cap, d):
    e = d["en"]
    f = collections.OrderedDict()
    f["blend_en"] = e["blend"]
    f["blend_fn"] = tuple(d["blend"])
    f["depth_en"] = e["depth"]
    f["depth_mask"] = d["depth"][1]
    f["depth_fn"] = d["depth"][0]
    f["cull_en"] = e["cull"]
    f["cull_mode"] = d["cull"][0]
    for t in d["tex"]:
        f["tex%d_min" % t["u"]] = t["min"]
        f["tex%d_mag" % t["u"]] = t["mag"]
        f["tex%d_wrap" % t["u"]] = (t["ws"], t["wt"])
        f["tex%d_lv" % t["u"]] = t["lv"]
    for k, v in d.get("uni", {}).items():
        val = v.get("v")
        if val is not None and len(val) <= 4:
            f["u_" + k] = tuple(round(x, 5) if isinstance(x, float) else x for x in val)
    return f


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("a_dir")
    ap.add_argument("b_dir")
    ap.add_argument("a_png")
    ap.add_argument("b_png")
    ap.add_argument("--af", type=int, default=None)
    ap.add_argument("--bf", type=int, default=None)
    ap.add_argument("--thr", type=int, default=6)
    a = ap.parse_args()
    from PIL import Image
    ca, cb = R.load(a.a_dir, a.af), R.load(a.b_dir, a.bf)
    print("A frame %d: %d draws; B frame %d: %d draws" % (ca.frame, len(ca.draws), cb.frame, len(cb.draws)))
    n = min(len(ca.draws), len(cb.draws))
    if len(ca.draws) != len(cb.draws):
        print("WARNING: draw lists differ in length; comparing the first %d draws" % n)
    chg = collections.Counter()
    per_draw = []
    for i in range(n):
        fa, fb = fields(ca, ca.draws[i]), fields(cb, cb.draws[i])
        ch = [k for k in set(fa) | set(fb) if fa.get(k) != fb.get(k)]
        for k in ch:
            chg[k] += 1
        per_draw.append(ch)
    print("\nstate fields that differ (draws):")
    for k, v in chg.most_common():
        print("  %-26s %d" % (k, v))
    A = np.asarray(Image.open(a.a_png).convert("RGB")).astype(np.int16)
    B = np.asarray(Image.open(a.b_png).convert("RGB")).astype(np.int16)
    diff = (np.abs(A - B).max(axis=2) > a.thr)
    tot = int(diff.sum())
    print("\nscreenshots: %d of %d pixels differ by more than %d (MAE %.3f)" % (tot, diff.size, a.thr, float(np.abs(A - B).mean())))
    if tot == 0:
        return
    ids, _ = IB.render(cb, B.shape[1], B.shape[0])
    own = ids[diff]
    byfield = collections.Counter()
    bydraw = collections.Counter()
    unowned = int((own < 0).sum())
    for n_, c in zip(*np.unique(own[own >= 0], return_counts=True)):
        bydraw[int(n_)] = int(c)
        for k in per_draw[int(n_)] if int(n_) < len(per_draw) else []:
            byfield[k] += int(c)
        if int(n_) < len(per_draw) and not per_draw[int(n_)]:
            byfield["(no state difference on the owning draw)"] += int(c)
    print("changed pixels owned by no draw: %d" % unowned)
    print("changed pixels by state field of the owning draw (a pixel counts for every field its draw changed):")
    for k, v in byfield.most_common(14):
        print("  %-44s %d" % (k, v))
    print("\ntop owning draws (B index, changed px, class, texture, changed fields):")
    for n_, c in bydraw.most_common(12):
        d = cb.draws[n_]
        t0 = next((t for t in d["tex"] if t["u"] == 0), None)
        print("  draw %-5d %7d  %-9s tex0=%s  %s" % (d["fd"], c, R.prog_label(cb, d), ("%dx%d" % (t0["w"], t0["h"])) if t0 else "-", ",".join(sorted(per_draw[n_]))[:90] if n_ < len(per_draw) else ""))


if __name__ == "__main__":
    main()
