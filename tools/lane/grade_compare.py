#!/usr/bin/env python3
"""The original's grade resistance against the implementation's, along the run.

  grade_compare.py ORIG_PROBE.csv IMPL.csv [FORMATION JOSY] [--bin 25]

CurveGradeRegist's grade (ttTrainGo local_48) is not a register, but ttTrainGo is deterministic: with everything else modelled
(tools/lane/physics_onestep.py: motor rows, rolling/start resistance, Rc, brake force from the logged pressure) the one-step residual of the
original's Speed is minus its grade term. Per frame: grade_orig = -(Speed[f+1] - predicted) / 0.00054042373 (kgf/t, + = uphill); the median over
the frames of each RunDist bin is printed next to the implementation's `grade` column (impl_console_to_csv.py of a DGF_DEBUG_PERIOD=1 run) at the
same RunDist. Use it on a stretch with slopes (Yamanote row 02 starts on the A map, packs 12-14).
"""
import csv
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from physics_onestep import K, dc_power, ext_capa, f32  # noqa: E402


def main():
    args = [a for a in sys.argv[1:]]
    binw = 25.0
    if "--bin" in args:
        i = args.index("--bin")
        binw = float(args[i + 1])
        del args[i:i + 2]
    formation = int(args[2]) if len(args) > 2 else 23
    josy = float(args[3]) if len(args) > 3 else 80.0
    e = ext_capa(formation)
    weight = e["mass"] + f32(f32(josy) * f32(0.0007)) * f32(e["cap"])
    t = (f32(e["axles"]) * f32(0.00624) - f32(0.00624)) + f32(0.028)
    rows = [r for r in csv.DictReader(open(args[0])) if r["gc"] == "1"]
    byf = {int(r["frame"]): r for r in rows}
    pts = []   # (runDist, grade-equivalent)
    for f in sorted(byf):
        a, b = byf[f], byf.get(f + 1)
        if b is None:
            continue
        na, ba = int(a["notch"]), int(a["brake"])
        if (na, ba) != (int(b["notch"]), int(b["brake"])):
            continue
        v = f32(float(a["speed"]))
        if v <= 0.0:
            continue
        ar = abs(v) * f32(1.055)
        run = (f32(1.32) + ar * f32(0.0164) + ar * ar * t / weight) * e["roll"]
        start = (f32(3.5) - abs(v)) * f32(1.1428572) if abs(v) <= f32(3.5) else f32(0)
        resist = run + start + f32(float(b["rc"]))
        motor = dc_power(e["model"], min(5, na), v) * e["mw"] * f32(1.3) if ba <= 0 and na > 0 else f32(0)
        bt = (f32(e["axles"]) * f32(0.5) * f32(float(b["airbpbk"])) / weight) * K
        pred = v + (motor / weight - resist) * K
        if bt != 0:
            pred = pred - bt
        pts.append((float(a["runDist"]), -(float(b["speed"]) - float(pred)) / float(K)))
    impl = [(float(r["runDist"]), float(r["grade"])) for r in csv.DictReader(open(args[1])) if r.get("grade")]
    if not pts or not impl:
        print("no data")
        return
    impl_d = np.array([x[0] for x in impl])
    impl_g = np.array([x[1] for x in impl])
    od = np.array([p[0] for p in pts])
    og = np.array([p[1] for p in pts])
    print("%9s | %10s %10s | %8s %5s" % ("runDist", "orig grade", "impl grade", "diff", "n"))
    errs = []
    lo = 0.0
    while lo < od.max():
        sel = (od >= lo) & (od < lo + binw)
        sel_i = (impl_d >= lo) & (impl_d < lo + binw)
        if sel.sum() >= 5 and sel_i.sum() >= 1:
            go = float(np.median(og[sel]))
            gi = float(np.mean(impl_g[sel_i]))
            errs.append(go - gi)
            print("%4.0f-%4.0f | %10.3f %10.3f | %+8.3f %5d" % (lo, lo + binw, go, gi, go - gi, int(sel.sum())))
        lo += binw
    if errs:
        a = np.abs(np.array(errs))
        print("bins %d: |orig - impl| median %.3f max %.3f kgf/t" % (len(a), np.median(a), a.max()))


if __name__ == "__main__":
    main()
