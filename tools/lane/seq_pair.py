#!/usr/bin/env python3
"""seq_pair.py - pair the stops of tools/lane/orig_gldt_seq.sh with the implementation's per-sim-frame state lines by the STATE WORDS (not by swap counts).

    seq_pair.py intro --orig RUN --impl-log CONSOLE [--shift S] [--out PAIRS.txt] [--tags p1_,p2_]

`intro`: the original stop's gate words (stops.jsonl: w_mmm w_sMode w_sCnt w_sWait w_sDoor w_pf_mode w_pf_work w_si_disp w_si_mode w_si_max w_si_mapcnt w_si_open w_si_end w_si_rdisp
w_secs w_tcnt w_tcmode) against the port's `[start] f=.. swap=..` lines (DGF_START_TRACE: mmm sMode sCnt sWait sDoor dFade dCnt stInt stMode maxDisp mapCnt openCnt dispEnd routeCnt clk tcnt
tmode swap).  The two runs share one tick sequence from the first frame after the taikou read hold on (the port's read lands 0 ticks after its request in a fixed-step run, the original's
is I/O time), so the pairing finds the CONSTANT frame offset c (port f = original logic frame L + c) that makes the most stops agree on every word, over the stops whose sMode >= 1, and reports
the agreement per word.  The output pairs `tag swap` use the port's swap number of that sim frame plus --shift (the display lag between the two pipelines; dsd2d_seq.py is run for
several shifts and the best is kept).  A word that differs is a state difference of the two machines, reported before any picture is compared.
"""
import argparse
import collections
import json
import re
import sys

KV = re.compile(r"(\w+)=(\S+)")
MAP = [("w_mmm", "mmm"), ("w_sMode", "sMode"), ("w_sCnt", "sCnt"), ("w_sWait", "sWait"), ("w_sDoor", "sDoor"), ("w_pf_mode", "dFade"), ("w_pf_work", "dCnt"),
       ("w_si_disp", "stInt"), ("w_si_mode", "stMode"), ("w_si_max", "maxDisp"), ("w_si_mapcnt", "mapCnt"), ("w_si_open", "openCnt"), ("w_si_end", "dispEnd"),
       ("w_si_rdisp", "routeCnt"), ("w_secs", "clk"), ("w_tcnt", "tcnt"), ("w_tcmode", "tmode")]


def num(v):
    try:
        return int(float(v))
    except ValueError:
        return v


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("kind", choices=["intro"])
    ap.add_argument("--orig", required=True)
    ap.add_argument("--impl-log", required=True)
    ap.add_argument("--shift", type=int, default=0)
    ap.add_argument("--out", default=None)
    ap.add_argument("--tags", default="")
    ap.add_argument("--range", type=int, default=600)
    a = ap.parse_args()
    stops = []
    for ln in open(a.orig + "/stops.jsonl"):
        r = json.loads(ln)
        if a.tags and not any(r["tag"].startswith(t) for t in a.tags.split(",")):
            continue
        stops.append(r)
    port = {}
    for ln in open(a.impl_log, errors="replace"):
        # `[start]` lines (the full word set, the intro only) and `[seq]` lines (mmm sMode sCnt clk tcnt, every sequence frame including the live ones after the departure)
        m = re.search(r"\[(start|seq)\] ", ln)
        if not m:
            continue
        d = {k: num(v) for k, v in KV.findall(ln)}
        if "f" in d and "swap" in d:
            if m.group(1) == "seq" and d["f"] in port:
                port[d["f"]].setdefault("swap", d["swap"])
                continue
            port.setdefault(d["f"], {}).update(d)
    if not port:
        sys.exit("no [start] lines with swap= in %s" % a.impl_log)

    def agree(r, p):
        return sum(1 for ow, pw in MAP if ow in r and pw in p and num(r[ow]) == p[pw])
    sel = [r for r in stops if num(r.get("w_sMode", "0")) >= 1 or num(r.get("w_mmm", "0")) == 2]
    best = None
    for c in range(-a.range, a.range + 1):
        tot = 0
        for r in sel:
            p = port.get(int(r["frame"]) + c)
            if p:
                tot += agree(r, p)
        if best is None or tot > best[0]:
            best = (tot, c)
    tot, c = best
    print("constant offset c = %d (port f = orig frame + c): %d of %d word agreements over %d stops" % (c, tot, len(sel) * len(MAP), len(sel)))
    per = collections.Counter()
    n = 0
    out = []
    for r in stops:
        p = port.get(int(r["frame"]) + c)
        if not p:
            continue
        n += 1
        for ow, pw in MAP:
            if ow in r and pw in p and num(r[ow]) == p[pw]:
                per[pw] += 1
        out.append("%s %d   # f=%d %s" % (r["tag"], p["swap"] + a.shift, p["f"], " ".join("%s=%s" % (pw, p[pw]) for _, pw in MAP[:7] if pw in p)))
    print("paired %d of %d stops; per word agreement:" % (n, len(stops)))
    for ow, pw in MAP:
        print("  %-9s %d / %d" % (pw, per[pw], n))
    if a.out:
        with open(a.out, "w") as f:
            f.write("\n".join(out) + "\n")


if __name__ == "__main__":
    main()
