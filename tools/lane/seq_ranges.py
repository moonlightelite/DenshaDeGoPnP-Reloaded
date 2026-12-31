#!/usr/bin/env python3
"""seq_ranges.py STOPS.jsonl [--offset N] [--prefix p1_,p2_] [--min-ev A] [--max-ev B]

Prints the DGF_GLARM_F string (port, tools/lane/impl_seq.sh) that records exactly the sequence frames f = ev + OFFSET of the stops that tools/lane/orig_gldt_seq.sh made (stops.jsonl:
tag, ev_n; one phase = one tag prefix), as `a-b:step` runs.  OFFSET 2 is the departure intro's (original ev 0 = the first frame of the plan's arming; f = 1 is the first frame of
startMapFunc: the two timelines agree tick for tick, measured with seq_pair.py).
"""
import argparse
import json


def runs(vals):
    vals = sorted(set(vals))
    out = []
    i = 0
    while i < len(vals):
        j = i
        if i + 1 < len(vals):
            st = vals[i + 1] - vals[i]
            j = i + 1
            while j + 1 < len(vals) and vals[j + 1] - vals[j] == st:
                j += 1
            if j - i < 2:      # runs shorter than 3: single frames
                out.append("%d" % vals[i]); i += 1; continue
            out.append("%d-%d:%d" % (vals[i], vals[j], st) if st > 1 else "%d-%d" % (vals[i], vals[j]))
            i = j + 1
        else:
            out.append("%d" % vals[i]); i += 1
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("stops")
    ap.add_argument("--offset", type=int, default=2)
    ap.add_argument("--frame-offset", type=int, default=None, help="f = the stop's logic frame + this (the constant offset of seq_pair.py; use it for phases whose ev is not the intro's, e.g. p2_)")
    ap.add_argument("--prefix", default="p1_")
    ap.add_argument("--min-ev", type=int, default=0)
    ap.add_argument("--max-ev", type=int, default=10 ** 9)
    a = ap.parse_args()
    evs = []
    for ln in open(a.stops):
        r = json.loads(ln)
        if any(r["tag"].startswith(p) for p in a.prefix.split(",")):
            ev = int(r["ev_n"])
            if a.min_ev <= ev <= a.max_ev:
                evs.append(int(r["frame"]) + a.frame_offset if a.frame_offset is not None else ev + a.offset)
    print(",".join(runs(evs)))


if __name__ == "__main__":
    main()
