#!/usr/bin/env python3
"""mseq_detail.py - the records of a menu-sequence segment that are NOT exact, grouped into issues with the ticks they occur at.

    mseq_detail.py ORIG_RUN IMPL_DIR --b0 SWAP --shift S --prefixes tt,tc [--classes FILE] [--top 40] [--all-ticks]

For every stop of the segment prefixes the original's records are paired with the port frame B0 + ev + shift (tools/lane/draw_stream_diff_2d.py); every record that is not exact becomes an
ISSUE keyed by (kind, class, texture key, state / residual signature): kind = orig-only | port-only | off (position / uv / colour / alpha beyond the exact tolerance) | state (state fields) |
tex (token / size); the table lists the issue, how many records, and the ticks (ev) it occurs at as ranges, with one example (bbox, alpha). Ticks with no issue are not listed.
"""
import argparse
import collections
import os
import re
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, ".."))
import draw_stream_diff_2d as D  # noqa: E402
import gldt_report as R  # noqa: E402


def ranges(evs):
    evs = sorted(set(evs))
    out = []
    for e in evs:
        if out and e - out[-1][1] <= 6:
            out[-1][1] = e
            out[-1][2] += 1
        else:
            out.append([e, e, 1])
    return " ".join("%d" % a if a == b else "%d-%d(%d)" % (a, b, n) for a, b, n in out)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("orig")
    ap.add_argument("impl")
    ap.add_argument("--b0", type=int, required=True)
    ap.add_argument("--shift", type=int, required=True)
    ap.add_argument("--prefixes", required=True)
    ap.add_argument("--classes", default=os.path.join(HERE, "dsd2d_classes_menu.txt"))
    ap.add_argument("--top", type=int, default=40)
    ap.add_argument("--tol-px", type=float, default=4.0)
    ap.add_argument("--hud-only", action="store_true")
    a = ap.parse_args()
    D.load_class_rules(a.classes)
    snap = os.path.join(a.orig, "snap")
    want = [p if p.endswith("_") else p + "_" for p in a.prefixes.split(",")]
    ifr = set(D.frames_of(a.impl))
    issues = collections.OrderedDict()
    nstops = 0
    nmiss = 0
    totals = collections.Counter()
    for d in sorted(os.listdir(snap)):
        m = re.match(r"(.+_)(\d+)$", d)
        if not m or m.group(1) not in want:
            continue
        ev = int(m.group(2))
        fr = D.frames_of(os.path.join(snap, d))
        f = a.b0 + ev + a.shift
        if not fr or f not in ifr:
            nmiss += 1
            continue
        nstops += 1
        A = D.load_records(R.load(os.path.join(snap, d), fr[-1]), a.hud_only)
        B = D.load_records(R.load(a.impl, f), a.hud_only)
        dd = D.diff_pair(A, B, a.tol_px)
        totals["orig"] += A.n
        totals["port"] += B.n
        totals["matched"] += len(dd["pa"])
        totals["exact"] += int(dd["exact"].sum())

        def add(kind, cls, tkey, sig, ev, ex):
            key = (kind, cls, tkey, sig)
            it = issues.setdefault(key, {"n": 0, "evs": [], "ex": ex})
            it["n"] += 1
            it["evs"].append(ev)
        for i in np.where(~dd["ma"])[0]:
            add("orig-only", A.cls[i], A.tkey[i], "", ev, "bbox(%d,%d,%d,%d) a=%.3f" % (*[int(round(v)) for v in A.bbox[i]], A.amean[i]))
        for j in np.where(~dd["mb"])[0]:
            add("port-only", B.cls[j], B.tkey[j], "", ev, "bbox(%d,%d,%d,%d) a=%.3f" % (*[int(round(v)) for v in B.bbox[j]], B.amean[j]))
        for k in range(len(dd["pa"])):
            if dd["exact"][k]:
                continue
            ia, ib = dd["pa"][k], dd["pb"][k]
            sig = []
            if dd["kd"][k] == 1:
                sig.append("cross-key(%s vs %s)" % (A.tkey[ia], B.tkey[ib]))
            if dd["kd"][k] == 2:
                sig.append("displaced")
            if dd["pos"][k] > D.POS_EXACT:
                sig.append("pos")
            if dd["uv"][k] > D.UV_EXACT:
                sig.append("uv")
            if dd["col"][k] > D.COL_EXACT:
                sig.append("col")
            if dd["alp"][k] > D.COL_EXACT:
                sig.append("alpha")
            sig += list(dd["sdiff"][k])
            if dd["tokdiff"][k]:
                sig.append("tok")
            if dd["tkdiff"][k] and dd["kd"][k] != 1:
                sig.append("size")
            add("off", A.cls[ia], A.tkey[ia], ",".join(sig), ev,
                "bbox(%d,%d,%d,%d) pos %.3f uv %.3f col %.4f alp %.4f" % (*[int(round(v)) for v in A.bbox[ia]], dd["pos"][k], dd["uv"][k], dd["col"][k], dd["alp"][k]))
    print("segment %s: %d stops paired (%d without a frame), records orig %d port %d matched %d exact %d" % (",".join(want), nstops, nmiss, totals["orig"], totals["port"], totals["matched"], totals["exact"]))
    rows = sorted(issues.items(), key=lambda kv: -kv[1]["n"])
    for (kind, cls, tkey, sig), it in rows[:a.top]:
        print("%-9s %-24s %-9s %-34s n=%-4d ev %s  e.g. %s" % (kind, cls, tkey, sig, it["n"], ranges(it["evs"]), it["ex"]))
    if len(rows) > a.top:
        print("... %d more issues" % (len(rows) - a.top))


if __name__ == "__main__":
    main()
