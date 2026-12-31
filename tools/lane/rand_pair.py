#!/usr/bin/env python3
"""rand_pair.py - the libc rand() stream of a natural-drive hold: per logic tick the original's draw count (rand.log, the `sys` stamp of tools/lane/rand_log.c) against the port's
(the `rd=` field of the `[nat]` lines of DGF_NAT_TRACE: libcrand::stream().drawn after the sim frame).

    rand_pair.py RUNDIR PORT_CONSOLE [--mmm 2] [--first N] [--csv out.csv]

The two streams are the same glibc seed-1 sequence, so a draw is the same draw when the counts agree; the first tick where the cumulative counts differ is where a consumer draws differently
(the rain / fog spawn, the cloud phase, the cab sway trigger, ...). The pairing is by the live-edge row j of each segment (seg k of the original = the k-th run of rows with mmm 2 ... as nat_pair.py).
Output: per segment the paired ticks, the first tick the cumulative offset (port - original) changes, the offset histogram and the first 12 changes with both sides' draw values.
"""
import argparse
import collections
import csv
import re
import sys

KV = re.compile(r"(\w+)=(\S+)")


def load_rand(path):
    """{sys: [(idx, rv, caller)]}"""
    by_sys = collections.defaultdict(list)
    for ln in open(path, errors="replace"):
        p = ln.split()
        if len(p) >= 4 and p[0] == "R":
            try:
                by_sys[int(p[3])].append((int(p[1]), int(p[2]), p[11] if len(p) > 11 else ""))
            except ValueError:
                pass
    return by_sys


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("rundir")
    ap.add_argument("console")
    ap.add_argument("--mmm", type=int, default=2, help="live mainMapMode (the nat_pair.py default)")
    ap.add_argument("--csv", default=None)
    a = ap.parse_args()
    by_sys = load_rand(a.rundir + "/rand.log")
    # cumulative index at the end of every sys tick
    max_idx = {}
    run = -1
    for s in sorted(by_sys):
        run = max(run, max(i for i, _, _ in by_sys[s]))
        max_idx[s] = run
    rows = list(csv.DictReader(open(a.rundir + "/timeline.csv", newline="")))
    # original segments (live mmm)
    osegs, cur = [], None
    for r in rows:
        if int(r["mmm"]) != a.mmm:
            cur = None
            continue
        if cur is None:
            cur = []
            osegs.append(cur)
        cur.append(r)
    isegs = {}
    for ln in open(a.console, errors="replace"):
        if "[nat] " not in ln:
            continue
        d = dict(KV.findall(ln))
        try:
            mmm, sg, j, rd = int(d["mmm"]), int(d["seg"]), int(d["j"]), int(d["rd"])
        except (KeyError, ValueError):
            continue
        if mmm != a.mmm or sg < 0:
            continue
        isegs.setdefault(sg, {})[j] = rd
    out = csv.writer(open(a.csv, "w", newline="")) if a.csv else None
    if out:
        out.writerow(["seg", "j", "L", "sys", "idx_o", "idx_i", "off", "n_o"])
    # the original's index at the END of tick row j (draws stamped with that sys); the port's rd after the same frame
    for k, seg in enumerate(osegs):
        i = isegs.get(k, {})
        offs = collections.Counter()
        changes = []
        last_off = None
        npair = 0
        prev_idx = None
        for j, r in enumerate(seg):
            s = int(r["sys"])
            idx_o = max_idx.get(s)
            if idx_o is None:
                # a tick without a draw keeps the previous cumulative index
                idx_o = prev_idx
            if idx_o is None:
                continue
            prev_idx = idx_o
            rd = i.get(j)
            if rd is None:
                continue
            npair += 1
            off = rd - (idx_o + 1)      # rd = number of draws made, idx is 0-based
            offs[off] += 1
            if out:
                out.writerow([k, j, r["L"], s, idx_o, rd, off, len(by_sys.get(s, []))])
            if off != last_off:
                changes.append((j, int(r["L"]), s, idx_o + 1, rd, off, len(by_sys.get(s, []))))
                last_off = off
        print("segment %d: original %d rows, port rows %d, paired %d" % (k, len(seg), len(i), npair))
        print("  offset (port draws - original draws) histogram: %s" % dict(offs.most_common(8)))
        for c in changes[:14]:
            print("  change at j=%d L=%d sys=%d: original draws %d, port draws %d, offset %+d (original draws this tick: %d)" % c)


if __name__ == "__main__":
    main()
