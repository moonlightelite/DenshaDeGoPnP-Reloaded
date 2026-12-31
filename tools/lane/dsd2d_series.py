#!/usr/bin/env python3
"""dsd2d_series.py - tick-exact 2D draw-stream diff of a series: the original's gate stops (tools/lane/orig_gldt_2d.sh MODE trans: snap/<prefix><n>/ with one presented frame each)
against the implementation's consecutive swaps.

    dsd2d_series.py --orig-root DIR/snap --prefix tt_ --impl DIR --base SWAP [--shifts -4:8] [--classes FILE] [--md OUT.md] [--ticks 0,5,10..]

Stop n of the original pairs with the implementation swap BASE + n + s, where BASE is the swap of the tick that consumed the key and s the (small, constant) display lag of the
two pipelines.  Every shift in --shifts is scored over all stops (sum of unmatched visible pixels + 50 x not exact matched records + alpha / position residual) and the best one is
reported, with one line per stop (records, matched, exact, unmatched pixels of both sides, image MAE when the shot_N.ppm files exist) and the per-class totals over the series.
"""
import argparse
import collections
import glob
import os
import re
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, ".."))
import draw_stream_diff_2d as D  # noqa: E402
import gldt_report as R  # noqa: E402


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--orig-root", required=True)
    ap.add_argument("--prefix", required=True)
    ap.add_argument("--impl", required=True)
    ap.add_argument("--base", type=int, required=True)
    ap.add_argument("--shifts", default="-3:6")
    ap.add_argument("--classes", default=None)
    ap.add_argument("--tol-px", type=float, default=4.0)
    ap.add_argument("--ticks", default=None, help="comma list of stop numbers (default: all)")
    ap.add_argument("--md", default=None)
    ap.add_argument("--shift", type=int, default=None, help="use this shift instead of searching")
    a = ap.parse_args()
    if a.classes:
        D.load_class_rules(a.classes)
    stops = {}
    for d in glob.glob(os.path.join(a.orig_root, a.prefix + "*")):
        m = re.match(re.escape(a.prefix) + r"(\d+)$", os.path.basename(d))
        if m:
            stops[int(m.group(1))] = d
    ticks = sorted(stops)
    if a.ticks:
        want = set(int(x) for x in a.ticks.split(","))
        ticks = [t for t in ticks if t in want]
    lo, hi = (int(x) for x in a.shifts.split(":"))
    shifts = [a.shift] if a.shift is not None else list(range(lo, hi + 1))
    ifr = set(D.frames_of(a.impl))
    orec = {}
    for t in ticks:
        fr = D.frames_of(stops[t])
        if fr:
            orec[t] = (fr[-1], D.load_records(R.load(stops[t], fr[-1])))
    irec = {}

    def impl_rec(f):
        if f not in irec:
            irec[f] = D.load_records(R.load(a.impl, f))
        return irec[f]
    results = {}
    for s in shifts:
        tot = 0.0
        res = {}
        ok = True
        for t in ticks:
            if t not in orec:
                continue
            f = a.base + t + s
            if f not in ifr:
                ok = False
                break
            A = orec[t][1]
            B = impl_rec(f)
            d = D.diff_pair(A, B, a.tol_px)
            res[t] = (f, A, B, d)
            tot += D.score(d, A, B)
        if ok:
            results[s] = (tot, res)
            print("shift %+d: total score %.0f" % (s, tot))
    if not results:
        raise SystemExit("no shift has all frames")
    best = min(results, key=lambda s: results[s][0])
    tot, res = results[best]
    L = []
    P = L.append
    P("### series %s%s: original stops vs implementation swap %d + n %+d" % (a.prefix, "*", a.base, best))
    P("")
    P("| stop | impl swap | orig records | port records | matched | exact | near | off | orig-only | port-only | orig-only px | port-only px | image MAE |")
    P("|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|")
    cls = collections.defaultdict(lambda: collections.Counter())
    for t in sorted(res):
        f, A, B, d = res[t]
        mae = ""
        sa = os.path.join(stops[t], "shot_%d.ppm" % orec[t][0])
        sb = os.path.join(a.impl, "shot_%d.ppm" % f)
        if os.path.exists(sa) and os.path.exists(sb):
            mae = "%.3f" % np.abs(D.read_ppm(sa) - D.read_ppm(sb)).mean()
        uo = int((~d["ma"]).sum()); up = int((~d["mb"]).sum())
        off = int((~d["exact"] & ~d["near"] & (d["kd"] != 1)).sum())
        P("| %d | %d | %d | %d | %d | %d | %d | %d | %d | %d | %.0f | %.0f | %s |" % (t, f, A.n, B.n, len(d["pa"]), int(d["exact"].sum()), int(d["near"].sum()), off, uo, up,
                                                                                     sum(A.vis[i] for i in np.where(~d["ma"])[0]), sum(B.vis[i] for i in np.where(~d["mb"])[0]), mae))
        for r in D.table(A, B, d):
            c = cls[r["cls"]]
            for k in ("na", "nb", "matched", "exact", "near", "off", "disp", "xkey", "oonly", "ponly", "opx", "ppx"):
                c[k] += r[k]
    P("")
    P("per class over the %d stops:" % len(res))
    P("")
    P("| class | orig | port | matched | exact | near | off | displaced | cross-key | orig-only | port-only | orig-only px | port-only px |")
    P("|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|")
    allc = collections.Counter()
    for name in sorted(cls):
        c = cls[name]
        P("| %s | %d | %d | %d | %d | %d | %d | %d | %d | %d | %d | %.0f | %.0f |" % (name, c["na"], c["nb"], c["matched"], c["exact"], c["near"], c["off"], c["disp"], c["xkey"], c["oonly"], c["ponly"], c["opx"], c["ppx"]))
        allc.update(c)
    P("| **all** | %d | %d | %d | %d | %d | %d | %d | %d | %d | %d | %.0f | %.0f |" % tuple(allc[k] for k in ("na", "nb", "matched", "exact", "near", "off", "disp", "xkey", "oonly", "ponly", "opx", "ppx")))
    txt = "\n".join(L)
    print(txt)
    if a.md:
        with open(a.md, "a") as f:
            f.write(txt + "\n\n")


if __name__ == "__main__":
    main()
