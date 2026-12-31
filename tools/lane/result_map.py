#!/usr/bin/env python3
"""result_map.py ORIG_SHOTS.jsonl PORT_CONSOLE.log [--lag 1] [--out marks.json] [--tags a,b]

Pairs the stops of the ORIGINAL's dense station-result capture (tools/lane/orig_stop_shots.py: shots.jsonl, one line per stop with the gate's snapshot words of the presented
logic frame) with the rows of the PORT's walk trace (DGF_WALK_TRACE=1: "[walk] n= swap= srmode= srframe= fo=mode/frame gstate= gframe= dfade= dwork= ..." printed at the END of sim
frame n) by the STATE counters, never by swap counts or the gate's ev (a free-run stretch of the original counts frames, not ticks):

    original word      port field
    srmode             srmode            (shortReplayMapFunc mode)
    srframe            srframe
    fow_mode/_frame    fo=mode/frame     (fadeOutMap_wait)
    gs_state/_frame    gstate / gframe   (gradestg 0x6d40f8 / 0x6d40fc)
    pf_mode/pf_work    dfade / dwork     (procFade 0x6d221c / 0x6d2220)

The key is matched from the most specific (all seven) to the least (srmode + the counter words that differ); a stop that no row matches is reported. The output is the marks file of
tools/lane/result_dsd2d.py ({tag, ev, row, mark}): `mark` = the swap of the row + --lag (the swap that PRESENTS the state of sim frame n: the display lags the logic by one swap in the
port, tools/lane/stop_walk_trace.py). Rows that share one swap (two sim frames in one loop) are reported by their last row.
"""
import argparse
import json
import re
import sys


def port_rows(log):
    rows = []
    for line in open(log, "rb"):
        line = line.decode("latin-1")
        if "[walk] n=" not in line:
            continue
        d = dict(re.findall(r"(\w+)=(\S+)", line.split("[walk]", 1)[1]))
        fm, ff = d.get("fo", "0/0").split("/")
        rows.append(dict(n=int(d["n"]), swap=int(d["swap"]), srmode=int(d["srmode"]), srframe=int(d["srframe"]), fow_mode=int(fm), fow_frame=int(ff),
                         gs_state=int(d["gstate"]), gs_frame=int(d["gframe"]), pf_mode=int(d["dfade"]), pf_work=int(d["dwork"]), mmm=int(d["mmm"])))
    # a walk that restarts (n back to 0) is a second stop: keep the first
    out = []
    for r in rows:
        if out and r["n"] == 0:
            break
        out.append(r)
    return out


KEYS = ("srmode", "srframe", "fow_mode", "fow_frame", "gs_state", "gs_frame", "pf_mode", "pf_work")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("shots")
    ap.add_argument("console")
    ap.add_argument("--lag", type=int, default=1)
    ap.add_argument("--out", default=None)
    ap.add_argument("--tags", default=None)
    a = ap.parse_args()
    rows = port_rows(a.console)
    want = set(a.tags.split(",")) if a.tags else None
    res, missing = [], []
    for ln in open(a.shots):
        s = json.loads(ln)
        tag = s["tag"]
        if want and tag not in want:
            continue
        w = s["snapshot"]
        orig = {k: int(w[k]) for k in KEYS if k in w}
        best = None
        for drop in ((), ("srframe",), ("srframe", "fow_frame", "fow_mode"), ("srframe", "pf_mode", "pf_work")):
            ks = [k for k in KEYS if k not in drop]
            hit = [r for r in rows if all(r[k] == orig[k] for k in ks)]
            if hit:
                best = (hit[-1], drop)
                break
        if best is None:
            missing.append(tag)
            continue
        r, drop = best
        res.append(dict(tag=tag, ev=s.get("ev_n"), row=r["n"], mark=r["swap"] + a.lag, relaxed=list(drop), words=orig))
    if a.out:
        json.dump(res, open(a.out, "w"), indent=1)
    print("%d of %d stops paired with a port row; unpaired: %s" % (len(res), len(res) + len(missing), ",".join(missing) or "-"))
    for r in res[:5] + res[-3:]:
        print("  ", r["tag"], "row", r["row"], "mark", r["mark"], "relaxed", r["relaxed"])


if __name__ == "__main__":
    main()
