#!/usr/bin/env python3
"""lamp_law.py RUNDIR [PORT_CONSOLE]: the crossing-lamp counter law of the ORIGINAL from a hold run with the live-list words of tools/lane/evs_extra_words.h (ml<k>m / ml<k>s / ml<k>f: model id /
sequence_index / frame_index of tag k%2 of the stage row k//2's MAP_OKI_ANIM_TAG list, read through [0x6cbe28]; rflag = RendMap's `_MapRendFlag`), and (optional) the port's `[nat4]` lines
(DGF_NAT_TRACE=1 DGF_MAPANIM=1 DGF_MAPANIM_SIM=1) against it.

Every shipped tag is a two-state loop (map_anim_stage.h): sequence 0 for 31 MapAnimMod calls (frame_index 0..30), sequence 1 for 31, then back: phase p = 31 * sequence_index + frame_index mod 62.
Prints: the list the run uses (the one whose counter moves), the step histogram of p per tick (split by rflag and by mode `mmm`), p at the first row / first live row, whether (p - number of rflag rows so
far) is constant (the counter advances once per RendMap call from the first row on), and with a port console the per-live-tick comparison of p."""
import csv
import re
import sys
from collections import Counter


def phase(r, k):
    try:
        return 31 * int(r["ml%ds" % k]) + int(r["ml%df" % k])
    except (KeyError, ValueError):
        return None


def main():
    run = sys.argv[1].rstrip("/")
    rows = list(csv.DictReader(open(run + "/timeline.csv", newline="")))
    ks = [k for k in range(8) if ("ml%df" % k) in rows[0]]
    if not ks:
        print("no ml<k>f words in the timeline: the run was made without the live-list words")
        return
    moving = [k for k in ks if len({phase(r, k) for r in rows}) > 1]
    print("rows %d, live-list words %s, lists whose counter moves: %s" % (len(rows), ks, moving))
    for k in moving:
        mid = Counter(r["ml%dm" % k] for r in rows).most_common(2)
        print("list word %d (stage row %d, tag %d): model ids %s" % (k, k // 2, k % 2, mid))
        p = [phase(r, k) for r in rows]
        hist = Counter()
        hist_flag = {}
        for i in range(1, len(rows)):
            if p[i] is None or p[i - 1] is None:
                continue
            d = (p[i] - p[i - 1]) % 62
            hist[d] += 1
            hist_flag.setdefault((rows[i].get("rflag"), rows[i].get("mmm")), Counter())[d] += 1
        print("  step of p per row (mod 62): %s" % hist.most_common(6))
        for key in sorted(hist_flag, key=str):
            print("    rflag %s mmm %s: %s" % (key[0], key[1], hist_flag[key].most_common(4)))
        first_live = next((i for i, r in enumerate(rows) if r.get("mmm") == "2"), None)
        print("  p at row 0 = %s (seq %s frame %s), at the first live row %s = %s" % (p[0], rows[0]["ml%ds" % k], rows[0]["ml%df" % k], first_live, p[first_live] if first_live is not None else None))
        cnt = 0
        offs = Counter()
        for i, r in enumerate(rows):
            if r.get("rflag") == "1":
                cnt += 1
            offs[(p[i] - cnt) % 62] += 1
        print("  (p - rows with rflag so far) mod 62: %s  (one value = the counter advanced once per rflag row from row 0 on)" % offs.most_common(4))
        wraps = [i for i in range(1, len(rows)) if rows[i]["ml%ds" % k] != rows[i - 1]["ml%ds" % k]]
        print("  sequence changes: %d, gaps %s" % (len(wraps), Counter(b - a for a, b in zip(wraps, wraps[1:])).most_common(4)))
        if len(sys.argv) > 2:
            live = []
            for r in rows:   # the first contiguous run of live rows (segment 0)
                if r.get("mmm") == "2":
                    live.append(r)
                elif live:
                    break
            pat =re.compile(r"\[nat4\] j=(\d+) ma0=(-?\d+),(-?\d+),(-?\d+) ma1=(-?\d+),(-?\d+),(-?\d+) rflag=(-?\d+)")
            want = k % 2
            port = {}
            nat = re.compile(r"\[nat\] f=\d+ swap=\d+ seg=(-?\d+) j=(\d+) mmm=(-?\d+)")
            last_live = None   # (seg, j) of the last [nat] line when it was a live row (mmm 2): the [nat4] line of the same frame follows it
            seg_j = {}
            for ln in open(sys.argv[2], errors="replace"):
                mn = nat.search(ln)
                if mn:
                    last_live = (int(mn.group(1)), int(mn.group(2))) if mn.group(3) == "2" else None
                    continue
                m = pat.search(ln)
                if m and last_live is not None and last_live[0] == 0:
                    g = [int(x) for x in m.groups()]
                    s_, f_ = (g[2], g[3]) if want == 0 else (g[5], g[6])
                    port.setdefault(last_live[1], 31 * s_ + f_)   # segment 0 only: the original's live rows of the first segment, paired by index like nat_pair.py
                    last_live = None
            bad = [j for j in range(len(live)) if j in port and phase(live[j], k) != port[j]]
            both = sum(1 for j in range(len(live)) if j in port)
            print("  port [nat4] vs original: %d live rows paired, p differs on %d rows (first %s); first live rows original %s port %s" % (
                both, len(bad), bad[:6], [phase(live[j], k) for j in range(3)], [port.get(j) for j in range(3)]))


if __name__ == "__main__":
    main()
