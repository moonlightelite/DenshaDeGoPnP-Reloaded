#!/usr/bin/env python3
"""clock_visible_check.py - the visible-clock discontinuity checker of the clock regression sweep (2026-11-10).

  clock_visible_check.py CONSOLE.txt [--all] [--sweep] [--ctx N] [--min-vis X]
  (--sweep: ignore the clock write of DGF_SWEEP_LATE on the stop-judged frame, mmm 2 with TimeCtlMode 0 -> 1)

Reads the DGF_CLOCK_TRACE=1 lines ([clk], main.cpp; tools/lane/clock_trace_cmp.py has the field list) and judges the DIGITS THE HUD DRAWS, not the register:

  visible   the clock widget is on screen: diatime state 2 / 3 / 4 (hud=state/fade/...) with fade > 0 and the master HUD fade ga (gameSpAnim) > 0, drawn
            intensity fade * ga / 128 / 128 >= --min-vis (default 0.25: the slide-in's first frames, fade 8 .. 24, are a few percent alpha).
  Now / Arr the digit cells of the two rows (dig=ARR/NOW as HHMMSS); the Now row is the live clock, the Arr row the scheduled arrival.

Findings (each with the frame, the register context and the lines before it):
  BACK      the visible Now digits went back between two consecutive visible lines
  FWD       the visible Now digits advanced by more than the elapsed frames / 60 + 1.5 s (a forward step)
  REAPPEAR  the widget became visible again (after a hidden span): old = the last visible Now value, new = the first one; delta < 0 is a REAPPEAR-BACK
  ZERO      a visible Now / Arr row reads 00:00:00
  ARRCHG    the Arr row changed while the widget was visible (old -> new)
  CLK-JUMP  the register stepped by other than +1 / 0 while the widget was visible (the register view of the same thing)
--all lists every REAPPEAR (the leg table of what the player sees); without it only the findings that are not a plain REAPPEAR >= 0.
"""
import re
import sys

LINE = re.compile(r"\[clk\] f=(\d+) (?:sw=(\d+) )?clk=(\d+) tcnt=(\d+) tmode=(\d+) sched=(\d+) sSave=(\d+) sMode=(\d+) mmm=(-?\d+) srm=(-?\d+) "
                  r"stn=(-?\d+) itin=(-?\d+) gc=([0-9a-f]+) hud=(\d+)/(\d+)/(-?\d+)/(-?\d+)(?: dig=([0-9-]{6})/([0-9-]{6})(?=[ \r]|$))?(?: ga=(\d+)(?=[ \r]|$))?")


def hms(t):
    t = int(t) % 86400
    return "%02d:%02d:%02d" % (t // 3600, t // 60 % 60, t % 60)


def dsecs(d):
    if d is None or "-" in d or len(d) != 6:
        return None
    return int(d[0:2]) * 3600 + int(d[2:4]) * 60 + int(d[4:6])


def dtxt(d):
    return "%s:%s:%s" % (d[0:2], d[2:4], d[4:6]) if d and "-" not in d else "--:--:--"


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
        rows.append(dict(f=int(g[0]), sw=int(g[1]) if g[1] else -1, clk=int(g[2]), tcnt=int(g[3]), tmode=int(g[4]), sched=int(g[5]), save=int(g[6]),
                         smode=int(g[7]), mmm=int(g[8]), srm=int(g[9]), stn=int(g[10]), itin=int(g[11]), gc=int(g[12], 16), dia=int(g[13]),
                         fade=int(g[14]), arr=int(g[15]), nowp=int(g[16]), dArr=g[17], dNow=g[18], ga=int(g[19]) if g[19] else 128, raw=line[i:].strip()))
    return rows


def intensity(r):
    return r["fade"] * r["ga"] / 128.0 / 128.0


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    show_all = "--all" in sys.argv
    ctx = 2
    minvis = 0.25
    for i, a in enumerate(sys.argv):
        if a == "--ctx":
            ctx = int(sys.argv[i + 1]); args = [x for x in args if x != sys.argv[i + 1]]
        if a == "--min-vis":
            minvis = float(sys.argv[i + 1]); args = [x for x in args if x != sys.argv[i + 1]]
    if not args:
        print(__doc__)
        return 2
    rows = parse(args[0])
    if not rows:
        print("no [clk] lines")
        return 1
    findings = []
    reappear = []
    last_vis = None        # the last visible row
    prev_vis = False
    prev_row = None
    lastArr = None
    for i, r in enumerate(rows):
        now = dsecs(r["dNow"])
        if r["dNow"] is None and i > 0:
            # a line whose digit cells were cut by another thread's output (dig= unreadable) tells nothing about the digits: skipped, the state carries over
            r["vis"] = prev_vis
            continue
        vis = r["dia"] in (2, 3, 4) and r["fade"] > 0 and r["ga"] > 0 and intensity(r) >= minvis
        arr = dsecs(r["dArr"])
        r["vis"] = vis
        if vis and now is not None:
            if now == 0 or (r["dArr"] and dsecs(r["dArr"]) == 0):
                findings.append(("ZERO", i, "Now %s Arr %s" % (dtxt(r["dNow"]), dtxt(r["dArr"]))))
            sweep_stop = prev_row is not None and "--sweep" in sys.argv and r["mmm"] == 2 and r["tmode"] == 1 and prev_row["tmode"] == 0
            if last_vis is not None:
                lv = dsecs(last_vis["dNow"])
                gap = r["f"] - last_vis["f"]
                if sweep_stop:
                    pass
                elif prev_vis:
                    if now < lv:
                        findings.append(("BACK", i, "visible Now %s -> %s (%+d s over %d frames)" % (dtxt(last_vis["dNow"]), dtxt(r["dNow"]), now - lv, gap)))
                    elif now - lv > gap / 60.0 + 1.5:
                        findings.append(("FWD", i, "visible Now %s -> %s (%+d s over %d frames)" % (dtxt(last_vis["dNow"]), dtxt(r["dNow"]), now - lv, gap)))
                    if lastArr is not None and arr is not None and arr != lastArr:
                        findings.append(("ARRCHG", i, "visible Arr %s -> %s (Now %s)" % (hms(lastArr), hms(arr), dtxt(r["dNow"]))))
                else:
                    reappear.append((i, last_vis, r, now - lv, gap))
                    if now < lv:
                        findings.append(("REAPPEAR-BACK", i, "after %d frames hidden: Now %s -> %s (%+d s); Arr %s -> %s" %
                                         (gap, dtxt(last_vis["dNow"]), dtxt(r["dNow"]), now - lv, dtxt(last_vis["dArr"]), dtxt(r["dArr"]))))
                    elif show_all:
                        findings.append(("REAPPEAR", i, "after %d frames hidden: Now %s -> %s (%+d s); Arr %s -> %s" %
                                         (gap, dtxt(last_vis["dNow"]), dtxt(r["dNow"]), now - lv, dtxt(last_vis["dArr"]), dtxt(r["dArr"]))))
            else:
                if show_all:
                    findings.append(("FIRST-VISIBLE", i, "Now %s Arr %s" % (dtxt(r["dNow"]), dtxt(r["dArr"]))))
            if prev_vis and prev_row is not None and not sweep_stop:
                dc = r["clk"] - prev_row["clk"]
                gapf = r["f"] - prev_row["f"]
                # a lost trace line (another thread's stderr write splitting it) leaves a gap: +n over n * 60 frames is a plain tick run
                if dc < 0 or dc > gapf / 60.0 + 1.5:
                    findings.append(("CLK-JUMP", i, "register %d -> %d (%+d s over %d frames) while visible" % (prev_row["clk"], r["clk"], dc, gapf)))
            last_vis = r
            lastArr = arr
        prev_vis = vis
        prev_row = r
    print("== %s: %d lines, f %d .. %d, %d re-appearances, %d findings" % (args[0], len(rows), rows[0]["f"], rows[-1]["f"], len(reappear), len(
        [x for x in findings if x[0] not in ("REAPPEAR", "FIRST-VISIBLE")])))
    for kind, i, text in findings:
        r = rows[i]
        print("%-13s f=%-7d mmm=%d sMode=%d stn=%d gc=%x tmode=%d  %s" % (kind, r["f"], r["mmm"], r["smode"], r["stn"], r["gc"], r["tmode"], text))
        if kind not in ("REAPPEAR", "FIRST-VISIBLE"):
            for k in range(max(0, i - ctx), i + 1):
                print("      " + rows[k]["raw"][:230])
    return 0


if __name__ == "__main__":
    sys.exit(main())
