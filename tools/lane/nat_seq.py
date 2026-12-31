#!/usr/bin/env python3
"""nat_seq.py - the frame-sequence identity test of the natural-drive census for every dense window of an ORIGINAL hold against the port's natural run.

    nat_seq.py --run ORIGDIR --impl IMPLDIR --console IMPL.console.log --c N [--md OUT.md] [--static-tol 8]

ORIGDIR has plan/plan.json (tools/lane/nat_plan.py: dense windows with their recorder frames and live segment), dense/<w>/fr_N.jsonl[.gz]; IMPLDIR has the port's recorder frames
(fr_M.jsonl[.gz]) and IMPL.console.log its `[nat] ... swap= seg= j=` lines. Original recorder frame N is logic frame N - 1, i.e. row j = N - 1 - L_edge of its live segment; the port's sim frame
(seg, j) ended at swap S and its picture is the recorder frame M = S + c (c from tools/lane/nat_manifest.py). Both sides' consecutive frames are compared by tools/lane/nat_dense.py
(class / texture-token triangle signature per frame): the static difference, the dynamic frames and the keys that moved.
"""
import argparse
import json
import os
import re
import statistics
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import nat_dense as ND  # noqa: E402

KV = re.compile(r"(\w+)=(\S+)")


def swaps(console):
    m = {}
    for ln in open(console, errors="replace"):
        if "[nat] " not in ln:
            continue
        d = dict(KV.findall(ln))
        try:
            m[(int(d["seg"]), int(d["j"]))] = int(d["swap"])
        except (KeyError, ValueError):
            pass
    return m


def has(d, n):
    return any(os.path.exists(os.path.join(d, "fr_%d.jsonl%s" % (n, s))) for s in ("", ".gz"))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--run", required=True)
    ap.add_argument("--impl", required=True)
    ap.add_argument("--console", required=True)
    ap.add_argument("--c", type=int, required=True)
    ap.add_argument("--static-tol", type=int, default=8)
    ap.add_argument("--md", default=None)
    ap.add_argument("--full", action="store_true", help="list EVERY dynamic frame in the report (default: the first 60 of a window)")
    ap.add_argument("--csv", default=None, help="one CSV row per paired frame of every window: window, k, row j, original / port frame, signature difference, whether it moves beyond --static-tol, per-class differences")
    a = ap.parse_args()
    plan = json.load(open(os.path.join(a.run, "plan", "plan.json")))
    edges = {s_: seg["edge_L"] for s_, seg in enumerate(plan["segments"])}
    sw = swaps(a.console)
    out = []
    csv_rows = []
    csv_med = {}
    for w in plan["dense"]:
        k = w["seg"]
        odir = os.path.join(a.run, "dense", w["w"])
        n_o0 = w["first_frame"]
        cnt = w["moved"]
        j0 = n_o0 - 1 - edges[k]
        s0 = sw.get((k, j0))
        if s0 is None:
            out.append("window %s (seg %d, j %d..%d): the port has no [nat] line for its first frame" % (w["w"], k, j0, j0 + cnt - 1))
            continue
        # frames both sides have, from the start of the window on
        usable = 0
        while usable < cnt and has(odir, n_o0 + usable) and has(a.impl, s0 + a.c + usable):
            usable += 1
        if usable < 10:
            out.append("window %s: only %d paired frames available (orig %d.., port %d..)" % (w["w"], usable, n_o0, s0 + a.c))
            continue
        ns = argparse.Namespace(orig=odir, impl=a.impl, pair="%d:%d:%d" % (n_o0, s0 + a.c, usable))
        rows = ND.run(ns)
        txt = ND.report(rows, a.static_tol, a.full)
        csv_rows.extend((w["w"], k, j0, r) for r in rows if not r.get("missing"))
        csv_med[w["w"]] = statistics.median(r["diff"] for r in rows if not r.get("missing"))
        hdr = "window %s: segment %d, live rows %d..%d (original recorder frames %d..%d, port frames %d..%d, c = %+d)" % (
            w["w"], k, j0, j0 + usable - 1, n_o0, n_o0 + usable - 1, s0 + a.c, s0 + a.c + usable - 1, a.c)
        out.append(hdr + "\n" + txt)
    text = "\n\n".join(out)
    print(text)
    if a.csv:
        classes = sorted({c for (_w, _k, _j, r) in csv_rows for c in r["per"]})
        with open(a.csv, "w") as f:
            f.write("window,k,row_j,orig_frame,port_frame,diff,median,dynamic,%s\n" % ",".join("d_" + c for c in classes))
            for (wn, kk, j0_, r) in csv_rows:
                f.write("%s,%d,%d,%d,%d,%d,%d,%d,%s\n" % (wn, r["k"], j0_ + r["k"], r["no"], r["ni"], r["diff"], csv_med[wn], int(abs(r["diff"] - csv_med[wn]) > a.static_tol), ",".join(str(r["per"].get(c, 0)) for c in classes)))
    if a.md:
        open(a.md, "w").write(text + "\n")


if __name__ == "__main__":
    main()
