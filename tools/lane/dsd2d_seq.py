#!/usr/bin/env python3
"""dsd2d_seq.py - tick-paired 2D draw-stream diff of a SEQUENCE: the original's gate stops (tools/lane/orig_gldt_seq.sh: snap/<tag>/ with the one presented frame of that tick,
stops.jsonl with the gate words) against implementation frames chosen by an explicit pairing (tag -> implementation swap), not a constant shift.

    dsd2d_seq.py --orig-root RUN/snap --impl DIR --map PAIRS.txt [--hud-only] [--classes FILE] [--md OUT.md] [--prefix p1_] [--tag-from a --tag-to b] [--csv OUT.csv]

PAIRS.txt: one `tag swap` per line (`#` comments). Every pair is diffed with draw_stream_diff_2d (records matched per texture size by minimum-cost assignment, exact = <= 0.02 px / 0.02 texel /
colour and alpha to 2e-4 / equal state); one table row per tick (records, matched, exact, near, off, orig-only / port-only and the visible pixels they own, image MAE when the shots exist),
the per-class totals over the series and the per-class list of ticks that are not exact. The pairing itself is made by tools/lane/seq_pair.py (state words of the gate timeline against
the port's per-sim-frame trace).
"""
import argparse
import collections
import os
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
    ap.add_argument("--impl", required=True)
    ap.add_argument("--map", required=True)
    ap.add_argument("--hud-only", action="store_true")
    ap.add_argument("--classes", default=None)
    ap.add_argument("--tol-px", type=float, default=4.0)
    ap.add_argument("--prefix", default="")
    ap.add_argument("--md", default=None)
    ap.add_argument("--csv", default=None)
    ap.add_argument("--no-shots", action="store_true")
    a = ap.parse_args()
    if a.classes:
        D.load_class_rules(a.classes)
    pairs = []
    for ln in open(a.map):
        ln = ln.split("#")[0].split()
        if len(ln) >= 2 and ln[0].startswith(a.prefix):
            pairs.append((ln[0], int(ln[1])))
    ifr = set(D.frames_of(a.impl))
    L = []
    P = L.append
    P("| tick | impl swap | orig records | port records | matched | exact | near | off | orig-only | port-only | orig-only px | port-only px | order conflicts | image MAE |")
    P("|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|")
    cls = collections.defaultdict(lambda: collections.Counter())
    bad = collections.defaultdict(list)
    csvrows = []
    n = 0
    for tag, f in pairs:
        d0 = os.path.join(a.orig_root, tag)
        fr = D.frames_of(d0)
        if not fr or f not in ifr:
            P("| %s | %d | (missing: orig %s port %s) |" % (tag, f, bool(fr), f in ifr))
            continue
        A = D.load_records(R.load(d0, fr[-1]), a.hud_only)
        B = D.load_records(R.load(a.impl, f), a.hud_only)
        d = D.diff_pair(A, B, a.tol_px)
        mae = ""
        sa = os.path.join(d0, "shot_%d.ppm" % fr[-1])
        sb = os.path.join(a.impl, "shot_%d.ppm" % f)
        if not a.no_shots and os.path.exists(sa) and os.path.exists(sb):
            mae = "%.3f" % np.abs(D.read_ppm(sa) - D.read_ppm(sb)).mean()
        uo = int((~d["ma"]).sum()); up = int((~d["mb"]).sum())
        off = int((~d["exact"] & ~d["near"] & (d["kd"] != 1)).sum())
        opx = sum(A.vis[i] for i in np.where(~d["ma"])[0]); ppx = sum(B.vis[i] for i in np.where(~d["mb"])[0])
        try:
            nconf = len(D.order_conflicts(A, d["pa"], B, d["pb"]))
        except Exception:
            nconf = -1
        P("| %s | %d | %d | %d | %d | %d | %d | %d | %d | %d | %.0f | %.0f | %d | %s |" % (tag, f, A.n, B.n, len(d["pa"]), int(d["exact"].sum()), int(d["near"].sum()), off, uo, up, opx, ppx, nconf, mae))
        csvrows.append((tag, f, A.n, B.n, len(d["pa"]), int(d["exact"].sum()), int(d["near"].sum()), off, uo, up, opx, ppx, nconf, mae))
        for r in D.table(A, B, d):
            c = cls[r["cls"]]
            for k in ("na", "nb", "matched", "exact", "near", "off", "disp", "xkey", "oonly", "ponly", "opx", "ppx"):
                c[k] += r[k]
            if r["matched"] != r["exact"] or r["oonly"] or r["ponly"]:
                bad[r["cls"]].append(tag)
        n += 1
    P("")
    P("per class over the %d ticks:" % n)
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
    P("ticks that are not exact, per class:")
    for name in sorted(bad):
        P("- %s: %s" % (name, " ".join(bad[name][:60]) + (" ..." if len(bad[name]) > 60 else "")))
    txt = "\n".join(L)
    print(txt)
    if a.md:
        with open(a.md, "a") as f:
            f.write(txt + "\n\n")
    if a.csv:
        with open(a.csv, "w") as f:
            f.write("tag,swap,orig,port,matched,exact,near,off,orig_only,port_only,orig_px,port_px,conflicts,mae\n")
            for r in csvrows:
                f.write(",".join(str(x) for x in r) + "\n")


if __name__ == "__main__":
    main()
