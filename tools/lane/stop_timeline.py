#!/usr/bin/env python3
"""Station-stop timeline of an IMPLEMENTATION console log (-debugdata overlay, DGF_DEBUG_PERIOD=1) or of an ORIGINAL probe.csv.

  stop_timeline.py impl CONSOLE.log          the overlay lines '[frame] speed= ... mode= staStart= cond=0x.. move=' and the
                                             '[frame] dep: ... curTime= timecnt= condBk= cond=' lines
  stop_timeline.py orig PROBE.csv            tools/lane/orig_physics_probe.sh stopsta (columns gc, gcbk, mode, srmode, stmode, tcmode)

Prints one line per change of (mode, cond, condBk) with the frame offset to the first change that sets bit 8 (0x100) in the condition word
(the judged frame: eventStopLine's GameConditionBk = (Bk & ~1) | 0x100 shows up in GameCondition one frame later), and the speed, move and
distStop at that line. The rows before the judgement are summarised by the last non-zero speeds, so the exact-zero rule can be read off.
"""
import csv
import re
import sys


def impl_rows(path):
    ov = re.compile(r"\[(\d+)\] speed=\s*([-\d.]+) km/h, notch=(-?\d+), brake=(-?\d+), runDist=\s*([-\d.]+) m, distStop=\s*([-\d.]+), "
                    r".*?mode=(-?\d+) staStart=(-?\d+) cond=0x([0-9a-f]+).*?move=\s*([-\d.]+)")
    dep = re.compile(r"\[(\d+)\] dep: staStart=(-?\d+) saveStart=(-?\d+) curTime=(-?\d+) timecnt=(-?\d+) condBk=0x([0-9a-f]+) cond=0x([0-9a-f]+)")
    rows = {}
    with open(path, "rb") as f:
        for raw in f:
            line = raw.decode("latin-1")
            m = ov.search(line)
            if m:
                fr = int(m.group(1))
                r = rows.setdefault(fr, {})
                r.update(frame=fr, speed=float(m.group(2)), dist=float(m.group(6)), mode=int(m.group(7)), sta=int(m.group(8)),
                         cond=int(m.group(9), 16), move=float(m.group(10)))
                continue
            m = dep.search(line)
            if m:
                fr = int(m.group(1))
                r = rows.setdefault(fr, {})
                r.update(frame=fr, clock=int(m.group(4)) * 60 + int(m.group(5)), bk=int(m.group(6), 16))
    out = [rows[k] for k in sorted(rows) if "mode" in rows[k]]
    for r in out:
        r.setdefault("bk", r["cond"])
        r.setdefault("clock", -1)
    return out


def orig_rows(path):
    out = []
    with open(path) as f:
        for i, r in enumerate(csv.DictReader(f)):
            if "mode" not in r or r["mode"] in (None, ""):
                continue
            out.append(dict(frame=i, speed=float(r["speed"]), dist=float(r["distStop"]), mode=int(r["mode"]), sta=int(r.get("stmode") or 0),
                            cond=int(r["gc"]), bk=int(r["gcbk"]), move=float(r["runmove"]), clock=int(r["frame"]),
                            sr=int(r.get("srmode") or 0), srf=int(r.get("srframe") or 0), tc=int(r.get("tcmode") or 0)))
    return out


def main():
    kind, path = sys.argv[1], sys.argv[2]
    rows = impl_rows(path) if kind == "impl" else orig_rows(path)
    judged = None
    last = None
    for i, r in enumerate(rows):
        key = (r["mode"], r["cond"], r["bk"], r.get("sr", 0), r["sta"], r.get("tc", 0))
        if judged is None and (r["bk"] & 0x100) and (r["cond"] & 1) and r["mode"] == 2:   # Bk has bit 8 while GameCondition still runs: the judged frame
            judged = i
            print("--- first row with GameConditionBk bit 8 (judged frame): row %d, last rows before it:" % i)
            for q in rows[max(0, i - 6):i + 1]:
                print("    f=%s speed=%.6f move=%.6f dist=%.3f cond=%#x bk=%#x mode=%d clock=%s" % (
                    q["frame"], q["speed"], q["move"], q["dist"], q["cond"], q["bk"], q["mode"], q["clock"]))
        if key != last:
            off = (i - judged) if judged is not None else None
            print("row %7d  off %-6s f=%-8s mode=%d sta=%d cond=%#05x bk=%#05x speed=%.5f dist=%.3f clock=%s%s" % (
                i, off, r["frame"], r["mode"], r["sta"], r["cond"], r["bk"], r["speed"], r["dist"], r["clock"],
                "" if kind == "impl" else " sr=%d/%d tc=%d" % (r["sr"], r["srf"], r["tc"])))
            last = key


main()
