#!/usr/bin/env python3
"""result_dsd2d.py - 2D draw-stream diff of a station-result walk: the ORIGINAL's gate-stop snapshots (one GL ring frame per stop, <root>/<tag>/fr_N.jsonl) against the frames the
PORT recorded around the same walk ticks (DGF_GLARM + tools/lane/gldt_arm_deploy.sh: every swap in [mark - span, mark + 1] of a DGF_SHOT_SWAPS mark).

    result_dsd2d.py --orig-root DIR --impl DIR --marks marks_master.json [--tags a,b,..] [--window -4:2] [--classes FILE] [--md OUT.md] [--top 8]

The pairing is by the walk's tick, not by swap counts: marks_master.json (tools/lane/stop_walk_trace.py marks ... master; ev -> row swap -> mark of a reference run) names the swap of
the port frame that shows each original stop; the recorder frame index of the port is the swap index plus --frame-offset (default 0, `frames.log` / the [swshot] lines tell). For every
tag the frames of the window around its mark that the port recorded are scored against the original's snapshot and the best one is reported (its offset from the mark is printed: a
constant offset over a phase is the display lag, a varying one a tick phase difference).  Output: one line per tag (records, matched, exact, unmatched visible pixels of both sides),
the per-class totals over the series and, per tag, the largest unmatched / non-exact records so that fixes can be taken in descending pixel area.
"""
import argparse
import collections
import glob
import json
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, ".."))
import draw_stream_diff_2d as D  # noqa: E402
import gldt_report as R  # noqa: E402


def top_records(A, B, d, n):
    """The n largest orig-only / port-only / non-exact matched records by visible pixel weight: (kind, class, bbox, alpha, weight, why)."""
    out = []
    for i in np.where(~d["ma"])[0]:
        out.append(("orig-only", A.cls[i], A.vis[i], i, None))
    for j in np.where(~d["mb"])[0]:
        out.append(("port-only", B.cls[j], B.vis[j], j, None))
    for k, (a, b) in enumerate(zip(d["pa"], d["pb"])):
        if not d["exact"][k]:
            why = []
            if d["pos"][k] > D.POS_EXACT: why.append("pos %.3f" % d["pos"][k])
            if d["uv"][k] > D.UV_EXACT: why.append("uv %.3f" % d["uv"][k])
            if d["col"][k] > D.COL_EXACT: why.append("col %.4f" % d["col"][k])
            if d["alp"][k] > D.COL_EXACT: why.append("alpha %.4f" % d["alp"][k])
            if d["sdiff"][k]: why.append("state " + ",".join(d["sdiff"][k]))
            if d["kd"][k] != 0: why.append("displaced" if d["kd"][k] == 2 else "cross-key")
            out.append(("match", A.cls[a], A.vis[a], a, ", ".join(why)))
    out.sort(key=lambda t: -t[2])
    res = []
    for kind, cls, vis, idx, why in out[:n]:
        R_ = B if kind == "port-only" else A
        bb = R_.bbox[idx]
        res.append("%s %s vis=%.0f a=%.3f bbox=(%.1f,%.1f)-(%.1f,%.1f) tex=%s %s" % (kind, cls, vis, float(R_.amean[idx]), bb[0], bb[1], bb[2], bb[3], R_.tkey[idx], why or ""))
    return res


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--orig-root", required=True)
    ap.add_argument("--impl", required=True)
    ap.add_argument("--marks", required=True)
    ap.add_argument("--tags", default=None)
    ap.add_argument("--window", default="-4:2")
    ap.add_argument("--frame-offset", type=int, default=0)
    ap.add_argument("--classes", default=None)
    ap.add_argument("--tol-px", type=float, default=4.0)
    ap.add_argument("--hud-only", action="store_true")
    ap.add_argument("--md", default=None)
    ap.add_argument("--top", type=int, default=6)
    ap.add_argument("--swap-shift", type=int, default=0, help="added to every mark (the port run's walk base minus the reference run's, when DGF_SHOT_SWAPS_REL was not used)")
    a = ap.parse_args()
    if a.classes:
        D.load_class_rules(a.classes)
    marks = {m["tag"]: m for m in json.load(open(a.marks))}
    tags = a.tags.split(",") if a.tags else [t for t in marks if os.path.isdir(os.path.join(a.orig_root, t))]
    lo, hi = (int(x) for x in a.window.split(":"))
    ifr = set(D.frames_of(a.impl))
    irec = {}

    def impl_rec(f):
        if f not in irec:
            irec[f] = D.load_records(R.load(a.impl, f), a.hud_only)
        return irec[f]

    L = []
    P = L.append
    P("| tag | ev | port swap | rec offset | orig rec | port rec | matched | exact | near | off | orig-only | port-only | orig-only px | port-only px | image MAE |")
    P("|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|")
    cls = collections.defaultdict(collections.Counter)
    detail = []
    for tag in tags:
        if tag not in marks:
            continue
        od = os.path.join(a.orig_root, tag)
        ofr = D.frames_of(od)
        if not ofr:
            continue
        of = ofr[-1]
        A = D.load_records(R.load(od, of), a.hud_only)
        mk = marks[tag]["mark"] + a.swap_shift
        cands = [f for f in range(mk + lo + a.frame_offset, mk + hi + 1 + a.frame_offset) if f in ifr]
        if not cands:
            P("| %s | %s | %d | - | %d | - | no port frame in the window |" % (tag, marks[tag].get("ev", ""), mk, A.n))
            continue
        best = None
        for f in cands:
            B = impl_rec(f)
            d = D.diff_pair(A, B, a.tol_px)
            s = D.score(d, A, B)
            if best is None or s < best[0]:
                best = (s, f, B, d)
        s, f, B, d = best
        mae = ""
        sa = os.path.join(od, "shot_%d.ppm" % of)
        sb = os.path.join(a.impl, "shot_%d.ppm" % f)
        if os.path.exists(sa) and os.path.exists(sb):
            mae = "%.3f" % np.abs(D.read_ppm(sa) - D.read_ppm(sb)).mean()
        uo = int((~d["ma"]).sum()); up = int((~d["mb"]).sum())
        off = int((~d["exact"] & ~d["near"] & (d["kd"] != 1)).sum())
        P("| %s | %s | %d | %+d | %d | %d | %d | %d | %d | %d | %d | %d | %.0f | %.0f | %s |" % (
            tag, marks[tag].get("ev", ""), mk, f - a.frame_offset - mk, A.n, B.n, len(d["pa"]), int(d["exact"].sum()), int(d["near"].sum()), off, uo, up,
            sum(A.vis[i] for i in np.where(~d["ma"])[0]), sum(B.vis[j] for j in np.where(~d["mb"])[0]), mae))
        for r in D.table(A, B, d):
            c = cls[r["cls"]]
            for k in ("na", "nb", "matched", "exact", "near", "off", "disp", "xkey", "oonly", "ponly", "opx", "ppx"):
                c[k] += r[k]
        detail.append((tag, f, top_records(A, B, d, a.top)))
    P("")
    P("per class over the series:")
    P("")
    P("| class | orig | port | matched | exact | near | off | displaced | cross-key | orig-only | port-only | orig-only px | port-only px |")
    P("|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|")
    allc = collections.Counter()
    for name in sorted(cls):
        c = cls[name]
        P("| %s | %d | %d | %d | %d | %d | %d | %d | %d | %d | %d | %.0f | %.0f |" % (name, c["na"], c["nb"], c["matched"], c["exact"], c["near"], c["off"], c["disp"], c["xkey"], c["oonly"], c["ponly"], c["opx"], c["ppx"]))
        allc.update(c)
    P("| **all** | %d | %d | %d | %d | %d | %d | %d | %d | %d | %d | %.0f | %.0f |" % tuple(allc[k] for k in ("na", "nb", "matched", "exact", "near", "off", "disp", "xkey", "oonly", "ponly", "opx", "ppx")))
    P("")
    P("largest differences per tag (descending visible-pixel weight):")
    P("")
    for tag, f, lines in detail:
        if not lines:
            continue
        P("- %s (port frame %d):" % (tag, f))
        for ln in lines:
            P("    - " + ln)
    txt = "\n".join(L)
    print(txt)
    if a.md:
        with open(a.md, "w") as fh:
            fh.write(txt + "\n")


if __name__ == "__main__":
    main()
