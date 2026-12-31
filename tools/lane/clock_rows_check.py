#!/usr/bin/env python3
"""clock_rows_check.py - the leg-start clock of every leg of a DGF_CLOCK_TRACE run against the schedule table (clock regression sweep, 2026-11-10).

  clock_rows_check.py CONSOLE.txt [--src src/gamelogic/line_schedule_data.h] [-v]

For every leg (a Start-mode entry, mainMapMode 1) the rule of InitTimeCtl(1) 0x213630 (TimeInitFlg 0 branch, Ghidra and Binary Ninja agree) is applied to the
clock the stop froze and to the served row's record of the schedule table (+0x08 time_adjust, +0x10 threshold, +0x14 dwell, the row = the one whose scheduled time is
the late reference gs+0x318 of the stop; a pass row of the same time never matches a stop):

    adj == 0 -> start = stop clock                           thr == 0           -> start = stop clock + adj
    late = stop clock - sched:  late < 0 -> start = clock + adj;  late > thr -> start = clock + adj - thr;  else start = sched + adj
    mapstart_DoorClose 0x1e98b8:  SaveStartNowTime = start;  clock = start - dwell  (one more second in gameMode 3)

and compares it with the trace: the clock of the first Start-mode line (start), SaveStartNowTime (sSave) and the clock at the line that wrote it (rewind).
Prints one line per leg and MISMATCH when the trace differs from the rule; also the visible step (first digit after the slide-in minus the last at the stop).
The Osaka diagram with global index 0x1e (startMapFunc case 0: clock -= 0x4b after InitTimeCtl) is accepted with that offset (reported "diagram 0x1e: -75"); a leg that
does not follow a station-result walk (a Continue after a Game Over, mainMapMode 6 before the Start mode: InitTimeCtl(1) with TimeInitFlg 1 = the seat row's time + its
adjust, endMapFunc 0x1e7adc case 2) is listed as "CONTINUE" with its clock values and is not checked against the rule (the seat row is not the stop that was served).
"""
import re
import sys

LINE = re.compile(r"\[clk\] f=(\d+) (?:sw=(-?\d+) )?clk=(\d+) tcnt=(\d+) tmode=(\d+) sched=(\d+) sSave=(\d+) sMode=(\d+) mmm=(-?\d+) srm=(-?\d+) "
                  r"stn=(-?\d+) itin=(-?\d+) gc=([0-9a-f]+) hud=(\d+)/(\d+)/(-?\d+)/(-?\d+)")


def hms(t):
    t %= 86400
    return "%02d:%02d:%02d" % (t // 3600, t // 60 % 60, t % 60)


def load_tables(path):
    src = open(path).read()
    tabs = {}
    for m in re.finditer(r"static const ExtractedScheduleEntry k(\w+)\[\] = \{(.*?)\n\};", src, re.S):
        rows = []
        for r in re.finditer(r"\{\s*(-?\d+),\s*(-?\d+),\s*(\d+),\s*(\d+),\s*(\d+),\s*(-?\d+),\s*(-?\d+),\s*(-?\d+),\s*(-?\d+),\s*(-?\d+),\s*(-?\d+)\s*\}", m.group(2)):
            k, mode, h, mi, s, adj, rate, thr, dw, door, cam = map(int, r.groups())
            rows.append(dict(key=k, mode=mode, t=h * 3600 + mi * 60 + s, adj=adj, thr=thr, dw=dw))
        if rows:
            tabs[m.group(1)] = rows
    return tabs


def parse(path):
    rows = []
    for line in open(path, errors="replace"):
        i = line.find("[clk] f=")
        if i < 0:
            continue
        m = LINE.match(line[i:].rstrip("\r\n"))
        if not m:
            continue
        g = m.groups()
        rows.append(dict(f=int(g[0]), clk=int(g[2]), tcnt=int(g[3]), tmode=int(g[4]), sched=int(g[5]), save=int(g[6]), smode=int(g[7]), mmm=int(g[8]), stn=int(g[10]),
                         dia=int(g[13]), fade=int(g[14]), arr=int(g[15]), now=int(g[16])))
    return rows


def legs(rows):
    out = []
    prev = None
    for i, r in enumerate(rows):
        if r["mmm"] == 1 and prev is not None and prev != 1:
            out.append(i)
        prev = r["mmm"]
    return out


def after_walk(rows, li):
    """True when the Start-mode entry at rows[li] follows a served stop (the station-result walk, mainMapMode 3, or the conductor's door window 10 -> 8 -> 4),
    False after a game over (mainMapMode 6 on the way from the Run, endMapFunc case 2) and for a first start."""
    j = li - 1
    seen = set()
    while j > 0 and rows[j]["mmm"] != 2:
        seen.add(rows[j]["mmm"])
        j -= 1
    return 6 not in seen and (3 in seen or 10 in seen)


def rule(C, sched, adj, thr):
    if thr == 0:
        return C + adj
    late = C - sched
    if late < 0:
        return C + adj
    if thr < late:
        return C + adj - thr
    return sched + adj


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("-")]
    verbose = "-v" in sys.argv
    srcp = "src/gamelogic/line_schedule_data.h"
    if "--src" in sys.argv:
        srcp = sys.argv[sys.argv.index("--src") + 1]
        args = [a for a in args if a != srcp]
    if not args:
        print(__doc__)
        return 2
    tabs = load_tables(srcp)
    # the Yamanote tables live in schedule.h (authored); the extractor output covers the other lines and YAM_A00/A01.. as well
    rows = parse(args[0])
    if not rows:
        print("no [clk] lines")
        return 1
    times = {r["sched"] for r in rows if r["mmm"] in (1, 2)}
    best, bestn = None, -1
    for n, t in tabs.items():
        ts = {r["t"] for r in t}
        hit = len(times & ts)
        if hit > bestn:
            best, bestn = n, hit
    print("== %s: table %s (%d of %d scheduled times found), %d legs" % (args[0], best, bestn, len(times), len(legs(rows))))
    tab = tabs.get(best, [])
    bad = 0
    for li in legs(rows):
        # the stop: the last line of the Run before the walk / the Start entry, with the frozen clock
        j = li - 1
        while j > 0 and rows[j]["mmm"] != 2:
            j -= 1
        k = j
        if not after_walk(rows, li):
            w0 = li
            while w0 < len(rows) and rows[w0]["smode"] < 3:
                w0 += 1
            r0 = rows[min(w0, len(rows) - 1)]
            print("  f=%-7d CONTINUE / restart (previous mode %d): clock %s -> start %s save %s rewind %s (not rule-checked)" % (
                rows[li]["f"], rows[li - 1]["mmm"], hms(rows[li - 1]["clk"]), hms(rows[li]["clk"]), hms(r0["save"]), hms(r0["clk"])))
            continue
        stop = rows[li - 1]     # the last line before the Start mode (the clock InitTimeCtl(1) reads)
        pre = rows[k]           # a Run line of this leg (its sched = the served stop's time)
        C = stop["clk"]
        sched = pre["sched"]
        cand = [r for r in tab if r["t"] == sched and r["mode"] == 1]
        if not cand:
            cand = [r for r in tab if r["t"] == sched]
        if not cand:
            print("  leg at f=%d: no table row with time %s" % (rows[li]["f"], hms(sched)))
            continue
        row = cand[0]
        start = rows[li]
        # first line with a new SaveStartNowTime
        w = li
        while w < len(rows) and not (rows[w]["smode"] == 3 and rows[w]["save"] != start["save"]):   # (an overtake scene, sMode 10, runs before mapstart_DoorClose)
            w += 1
        rew = rows[min(w, len(rows) - 1)]
        exp_start = rule(C, sched, row["adj"], row["thr"])
        exp_rew = exp_start - row["dw"]
        late = C - sched
        # the visible values: the last Now digits shown at the stop vs the first after the slide-in (clock of the rewind line)
        net = rew["clk"] - C
        off = 0
        ok = start["clk"] == exp_start and rew["save"] == start["clk"] and rew["clk"] in (exp_rew, exp_rew - 1)
        if not ok and start["clk"] == exp_start - 75 and rew["save"] == start["clk"] and rew["clk"] in (exp_rew - 75, exp_rew - 76):
            ok, off = True, -75   # startMapFunc case 0: diagram_global_index 0x1e: clock -= 0x4b
        flag = "" if ok else "  MISMATCH (rule: start %s save %s rewind %s)" % (hms(exp_start), hms(exp_start), hms(exp_rew))
        if off:
            flag = "  (diagram 0x1e: -75)"
        if not ok:
            bad += 1
        if verbose or not ok or net < 0:
            print("  f=%-7d row %2d t=%s adj=%d thr=%d dwell=%d | stop %s late %+d | start %s save %s rewind %s | visible step %+d s%s%s" % (
                rows[li]["f"], tab.index(row), hms(sched), row["adj"], row["thr"], row["dw"], hms(C), late, hms(start["clk"]), hms(rew["save"]),
                hms(rew["clk"]), net, "  NEGATIVE" if net < 0 else "", flag))
    print("  %d legs, %d mismatches" % (len(legs(rows)), bad))
    return 0


if __name__ == "__main__":
    sys.exit(main())
