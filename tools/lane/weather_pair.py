#!/usr/bin/env python3
"""weather_pair.py ORIG_TIMELINE.csv PORT_CONSOLE [--live-mmm 2]: the rain / fog state words of the original (tools/lane/weather_extra_words.h: w_ron w_zon w_int w_rlive w_flive w_lst per logic frame)
against the port's `[nat3] wea=rainLive,fogLive,rainOn,zoneOn,lineState,intensity,...` lines (DGF_NAT_TRACE=1 DGF_NAT_WEATHER=1), paired by the live-edge row j of each segment (a `[nat3]` line belongs to the
`[nat]` line before it). Prints per segment the number of paired ticks, the first tick each word differs, how many ticks differ, and the first state-change edges of rainOn on both sides.
The particle counts (rainLive / fogLive) depend on the libc rand() phase (tools/lane/rand_pair.py); rainOn / intensity / lineState are the zone / roof / distance logic and must be exact."""
import argparse
import csv
import re
import sys

KV = re.compile(r"(\w+)=(\S+)")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("timeline")
    ap.add_argument("console")
    ap.add_argument("--live-mmm", type=int, default=2)
    a = ap.parse_args()
    osegs, cur = [], None
    for r in csv.DictReader(open(a.timeline, newline="")):
        try:
            mmm = int(r["mmm"])
        except (KeyError, ValueError):
            continue
        if mmm != a.live_mmm:
            cur = None
            continue
        if cur is None:
            cur = []
            osegs.append(cur)
        cur.append(r)
    isegs = {}
    last = None
    for ln in open(a.console, errors="replace"):
        if ln.startswith("[nat] "):
            d = dict(KV.findall(ln))
            try:
                last = (int(d["seg"]), int(d["j"]), int(d["mmm"]))
            except (KeyError, ValueError):
                last = None
        elif ln.startswith("[nat3] ") and last is not None and last[2] == a.live_mmm and last[0] >= 0:
            d = dict(KV.findall(ln))
            try:
                w = [float(x) for x in d["wea"].split(",")]
            except (KeyError, ValueError):
                continue
            isegs.setdefault(last[0], {})[last[1]] = w
            last = None
    names = ["rainLive", "fogLive", "rainOn", "zoneOn", "lineState", "intensity"]
    onames = ["w_rlive", "w_flive", "w_ron", "w_zon", "w_lst", "w_int"]
    for k, seg in enumerate(osegs):
        i = isegs.get(k, {})
        npair = 0
        first = {}
        cnt = {}
        for j, r in enumerate(seg):
            w = i.get(j)
            if w is None:
                continue
            npair += 1
            for n, on, p in zip(names, onames, w):
                if int(r[on]) != int(p):
                    cnt[n] = cnt.get(n, 0) + 1
                    first.setdefault(n, (j, int(r["L"]), int(r[on]), int(p)))
        print("segment %d: original %d rows, port rows %d, paired %d" % (k, len(seg), len(i), npair))
        for n in names:
            if n in cnt:
                j, L, o, p = first[n]
                print("  %-9s differs on %d ticks, first at j=%d (L %d): original %d, port %d" % (n, cnt[n], j, L, o, p))
            else:
                print("  %-9s equal on every paired tick" % n)
        # rainOn edges
        for side, vals in (("original", [(j, int(r["w_ron"])) for j, r in enumerate(seg)]), ("port", [(j, int(w[2])) for j, w in sorted(i.items())])):
            edges, prev = [], None
            for j, v in vals:
                if v != prev:
                    edges.append((j, v))
                    prev = v
            print("  rainOn edges %s: %s" % (side, " ".join("%d:%d" % e for e in edges[:14])))


if __name__ == "__main__":
    main()
