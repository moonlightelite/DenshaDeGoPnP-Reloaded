#!/usr/bin/env python3
"""nat_lever_table.py - the lever table of the port's DGF_LEVER_REPLAY made from the ORIGINAL's frame-gate timeline.csv (tools/lane/orig_nat_census.sh).

    nat_lever_table.py TIMELINE.csv [-o LEVER.txt] [--live-mmm 2] [--summary]

One LIVE segment = a maximal run of timeline rows with mainMapMode (`mmm`) == 2 (Run: the cab is live, the lever is read) whose logic frames L are consecutive; one `seg <k>` block per leg
(the station-result walk and the departure intro of the next leg are other modes). Each row is `<secs> <tcnt> <notch> <brake>`: the registers AFTER the frame's update step, which are the inputs
of that step's ttTrainGo (src/gamelogic/lever_replay.h).
`--summary` prints the segments (rows, L range, clock range, lever changes) and the frames the log has no row for (an L gap inside a segment: the gate ran without `sync1` there; the gap ticks are filled
with the previous lever and the clock advanced by one tick each, so that the port's j-th live frame is the original's j-th tick).
"""
import argparse
import csv
import sys


def read_rows(path):
    with open(path, newline="") as f:
        rd = csv.DictReader(f)
        for r in rd:
            yield r


def sway_xy(r):
    """The cab sway offset the draw gets (world x, y) from the trainsway registers of a timeline row, exactly as GameViewProc 0x1dca7e..0x1dcb04 adds them (tools/lane/sway_from_caps.py, graphics/game_view.h
    gameViewSwayStep): x = out1 while osc1's amplitude is not zero; y = out3 while osc3's amplitude is not zero (a negative amplitude counts as zero), plus out2 while osc2's amplitude is not zero."""
    def f(k):
        try:
            return float(r.get(k, "0"))
        except ValueError:
            return 0.0
    amp1, out1, amp3, out3, amp2, out2 = f("amp1"), f("out1"), f("amp3"), f("out3"), f("amp2"), f("out2")
    if amp3 < 0.0:
        amp3 = 0.0
    x = out1 if amp1 != 0.0 else 0.0
    y = out3 if amp3 != 0.0 else 0.0
    if amp2 != 0.0:
        y = out2 + y
    return x, y


def row_text(r):
    sx, sy = sway_xy(r)
    return "%s %s %s %s %s %s %.9g %.9g %s" % (r["secs"], r["tcnt"], r["notch"], r["brake"], r.get("life", "-1"), r.get("acomp", "0"), sx, sy, r.get("roty", "0"))


def tails(path, segs_L, live_mmm=2, cap=12000):
    """The rows AFTER each live segment up to the next one (the dwell, the station-result walk, the departure intro of the next leg): the port's frames there carry the same row index j = (rows of the segment) + t,
    and DGF_COMP_REPLAY / DGF_SWAY_REPLAY / DGF_ROTY_REPLAY pin their roll rocking, sway offset and cloud phase from them too (the lever is not read outside a live segment). An L gap is filled with the previous row."""
    by = {}
    for r in read_rows(path):
        try:
            by[int(r["L"])] = r
        except (KeyError, ValueError):
            continue
    out = []
    for k, (lo, hi) in enumerate(segs_L):
        nxt = segs_L[k + 1][0] if k + 1 < len(segs_L) else None
        rows = []
        prev = None
        L = hi + 1
        while len(rows) < cap and (nxt is None or L < nxt):
            r = by.get(L)
            if r is None:
                if L > max(by):
                    break
                r = prev
            if r is None:
                break
            rows.append(r)
            prev = r
            L += 1
        out.append(rows)
    return out


LEVER_KEYS = ("notch", "brake")   # --raw: the CONTROLLER words (_Noch_raw 0x6d2160 / _Brake_raw 0x6d2164: `nochr` / `brker`) instead of the registers setNochBrake leaves in Notch / Brake


def segments(path, live_mmm=2):
    segs = []
    cur = None
    prevL = None
    gaps = 0
    for r in read_rows(path):
        try:
            L = int(r["L"])
            mmm = int(r["mmm"])
        except (KeyError, ValueError):
            continue
        live = mmm == live_mmm
        if not live:
            cur = None
            prevL = L
            continue
        if cur is None:
            cur = []
            segs.append(cur)
        elif prevL is not None and L > prevL + 1:
            # an L gap inside a live run (the gate ran without sync1 there: several update steps in one presented frame): the missing ticks keep the previous lever, the clock advances by
            # one tick each (tcnt 0..59), so the port's j-th live frame stays the j-th tick
            pL, psecs, ptcnt, pn, pb, pr = cur[-1]
            for k in range(L - prevL - 1):
                ptcnt += 1
                if ptcnt >= 60:
                    ptcnt = 0
                    psecs += 1
                cur.append((prevL + 1 + k, psecs, ptcnt, pn, pb, pr))
                gaps += 1
        cur.append((L, int(r["secs"]), int(r["tcnt"]), int(r[LEVER_KEYS[0]]), int(r[LEVER_KEYS[1]]), r))
        prevL = L
    return segs, gaps


def write_table(out, timeline, segs, header, live_mmm=2):
    """The table of src/gamelogic/lever_replay.h: per live segment `seg k` + one row per logic frame (<secs> <tcnt> <notch> <brake> <life> <acomp> <swayX> <swayY> <roty>), then `tail k` + the rows after it."""
    tl = tails(timeline, [(s[0][0], s[-1][0]) for s in segs], live_mmm)
    with open(out, "w") as f:
        f.write(header)
        for k, s in enumerate(segs):
            f.write("seg %d\n" % k)
            for (_L, secs, tcnt, notch, brake, _r) in s:
                f.write("%d %d %d %d %s %s %.9g %.9g %s\n" % (secs, tcnt, notch, brake, _r.get("life", "-1"), _r.get("acomp", "0"), *sway_xy(_r), _r.get("roty", "0")))
            if tl[k]:
                f.write("tail %d\n" % k)
                for r in tl[k]:
                    f.write(row_text(r) + "\n")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("timeline")
    ap.add_argument("-o", "--out", default=None)
    ap.add_argument("--live-mmm", type=int, default=2)
    ap.add_argument("--summary", action="store_true")
    ap.add_argument("--raw", action="store_true", help="the controller words nochr / brker (shim audit 2026-11-13: an UNPATCHED original's registers show the forced N0 / B9 of setNochBrake while GameCondition & 0x204; the port in REAL mode forces by itself, so it must be fed the controller)")
    a = ap.parse_args()
    global LEVER_KEYS
    if a.raw:
        LEVER_KEYS = ("nochr", "brker")
    segs, gaps = segments(a.timeline, a.live_mmm)
    if a.out:
        write_table(a.out, a.timeline, segs, "# lever table of %s (nat_lever_table.py): seg / <secs> <tcnt> <notch> <brake> <life> <acomp> <swayX> <swayY> <roty>, tail / the rows after the segment\n" % a.timeline, a.live_mmm)
    if a.summary or not a.out:
        print("segments %d, L gaps inside segments: %d frames" % (len(segs), gaps))
        for k, s in enumerate(segs):
            ch = sum(1 for i in range(1, len(s)) if (s[i][3], s[i][4]) != (s[i - 1][3], s[i - 1][4]))
            print("seg %d: %d rows, L %d..%d, clock %d:%d .. %d:%d, lever changes %d, run %s .. %s" % (
                k, len(s), s[0][0], s[-1][0], s[0][1], s[0][2], s[-1][1], s[-1][2], ch,
                s[0][5].get("rundist"), s[-1][5].get("rundist")))


if __name__ == "__main__":
    main()
