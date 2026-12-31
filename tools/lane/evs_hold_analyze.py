#!/usr/bin/env python3
"""evs_hold_analyze.py RUNDIR: the event-system hold of the ORIGINAL (tools/lane/orig_nat_census.sh with the words of tools/lane/evs_extra_words.h, NOBRAKE_M = a deliberate stop-line overrun).

  item 5 (EB lever): per tick the condition words gc (GameCondition 0x6d74cc) and gcbk (GameConditionBk 0x6d74d0), the lever registers notch / brake (0x6d1a44 / 0x6d1a3c) and the setNochBrake
         outputs dnoch / dbrake / hardbrk (0x6e17b8 / bc / c4): setNochBrake's forced path (GameCondition & 0x204) writes Notch = 0, Brake = brakeMax = 9 and Dnoch = 0 / Dbrake = 9 in the same
         frame, the unforced path Dnoch = min(Notch, 5) / Dbrake = Brake. The rows of the first ATS-emergency frames and the statistics tell which one the original runs.
  item 6 (map animation): the counters of the Tokaido tags (mat0s / mat0f / mat1s / mat1f = sequence_index / frame_index of the two crossing-lamp tags) and RendMap's flag rflag per tick:
         how often the counter advances (once per RendMap call, MapAnimModAll 0x1ef094), the first row's values, the wrap law (31 frames of sequence 0, 31 of sequence 1).
  item 1 (event cursors): _NowSection (nowsec) and the head cursor of the game group as an index into the list (egp - egl) / 0x24 (evlists_leg1.json holds the list).
"""
import csv
import sys
from collections import Counter


def rows_of(path):
    segs, cur = [], None
    for r in csv.DictReader(open(path, newline="")):
        if r.get("mmm") != "2":
            cur = None
            continue
        if cur is None:
            cur = []
            segs.append(cur)
        cur.append(r)
    return segs


def hx(v):
    try:
        return int(v, 16)
    except (TypeError, ValueError):
        return 0


def main():
    run = sys.argv[1].rstrip("/")
    allrows = list(csv.DictReader(open(run + "/timeline.csv", newline="")))
    segs = rows_of(run + "/timeline.csv")
    live = [r for s in segs for r in s]
    print("rows %d, live rows %d, live segments %d" % (len(allrows), len(live), len(segs)))
    # ---- item 5
    first = None
    for i, r in enumerate(live):
        if hx(r["gc"]) & 4:
            first = i
            break
    if first is None:
        print("item 5: no row with the ATS emergency bit (gc & 4): the run did not overrun")
    else:
        print("item 5: first row with gc & 4: live index %d, L %s" % (first, live[first]["L"]))
        for r in live[max(0, first - 3):first + 8]:
            print("   L %s sys %s gc %s gcbk %s notch %s brake %s dnoch %s dbrake %s hardbrk %s speed %.2f ds %.1f atstmp %s atshit %s atsfrm %s" % (
                r["L"], r.get("sys"), r["gc"], r.get("gcbk"), r["notch"], r["brake"], r.get("dnoch"), r.get("dbrake"), r.get("hardbrk"), float(r["speed"]), float(r["diststop"]), r["atstmp"], r["atshit"], r["atsfrm"]))
        cnt = Counter()
        for r in live[first:]:
            cnt[(hx(r["gc"]) & 4 != 0, hx(r.get("gcbk", "0")) & 4 != 0, r["notch"], r["brake"], r.get("dnoch"), r.get("dbrake"), r.get("hardbrk"))] += 1
        print("   (gc&4, gcbk&4, notch, brake, dnoch, dbrake, hardbrk) over the rows from there:")
        for k, v in cnt.most_common(10):
            print("     %s  x %d" % (k, v))
        dis = sum(1 for r in live[first:] if r.get("dbrake") is not None and r.get("dbrake") != r["brake"])
        print("   rows where dbrake != brake after the overrun: %d of %d" % (dis, len(live) - first))
    # ---- item 6
    names = [nm for nm in ("mat0f", "mat1f", "mac0f") if nm in live[0]]
    for k in range(8):   # the LIVE stage lists (stop_gate.c rd_maplist): rows (time modes) 0..3, tags 0 / 1
        if "ml%df" % k in live[0] and int(live[0].get("ml%dm" % k, "-1")) >= 0:
            print("item 6: live list %d (time mode row %d, tag %d): model id %s" % (k, k // 2, k % 2, live[0]["ml%dm" % k]))
            names.append("ml%df" % k)
    for nm in names:
        s_nm = nm[:-1] + "s"
        v = [int(r[nm]) for r in live]
        sq = [int(r[s_nm]) for r in live]
        d = Counter()
        for a, b in zip(v, v[1:]):
            d[b - a] += 1
        print("item 6: %s first %d seq %d; frame-index step histogram %s" % (nm, v[0], sq[0], d.most_common(6)))
        rf = Counter(r.get("rflag") for r in live)
        print("   rflag over the live rows: %s" % dict(rf))
        # rows where the counter did not advance although the clock did
        still = [i for i in range(1, len(v)) if v[i] == v[i - 1] and sq[i] == sq[i - 1]]
        print("   rows with no advance: %d (first %s)" % (len(still), still[:10]))
        wraps = [i for i in range(1, len(v)) if sq[i] != sq[i - 1]]
        gaps = Counter(b - a for a, b in zip(wraps, wraps[1:]))
        print("   sequence changes: %d, gaps between them %s" % (len(wraps), gaps.most_common(6)))
    # ---- item 1
    if "nowsec" in live[0]:
        c = Counter(r["nowsec"] for r in live)
        print("item 1: _NowSection over the live rows %s" % dict(c))
    if "egp" in live[0] and "egl" in live[0]:
        idx = []
        for r in live:
            try:
                idx.append((int(r["egp"], 16) - int(r["egl"], 16)) // 0x24)
            except ValueError:
                idx.append(-1)
        ch = [(i, idx[i]) for i in range(1, len(idx)) if idx[i] != idx[i - 1]]
        print("   game-group head cursor: %d changes, last %s" % (len(ch), ch[-5:]))


if __name__ == "__main__":
    main()
