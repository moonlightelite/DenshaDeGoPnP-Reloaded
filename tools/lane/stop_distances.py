#!/usr/bin/env python3
"""Fixed-step stopping distances of an original probe (orig_physics_probe.sh ... stop) next to the headless replay of the same inputs.

  stop_distances.py PROBE.csv TRACE.csv

The probe's `event` column carries "<label> from <v> km/h, runDist <d>" when the brake step is applied and "<label> standstill runDist <d>" when
the train has stopped (labels B3, B5, B2 ...). The distances are the original's RunDist difference; the replay's is its own RunDist difference
between the same two frames (no route geometry).
"""
import csv
import re
import sys


def main():
    probe = [r for r in csv.DictReader(open(sys.argv[1])) if r["gc"] == "1"]
    trace = {int(r["frame"]): r for r in csv.DictReader(open(sys.argv[2]))}
    start = {}
    for r in probe:
        for ev in r["event"].split("|"):
            m = re.match(r"(\w+) from ([\d.]+) km/h, runDist ([\d.]+)", ev)
            if m:
                start[m.group(1)] = (int(r["frame"]), float(m.group(2)), float(m.group(3)))
            m = re.match(r"(\w+) standstill runDist ([\d.]+)", ev)
            if m and m.group(1) in start:
                f0, v0, d0 = start[m.group(1)]
                f1 = int(r["frame"])
                d1 = float(m.group(2))
                t0 = trace.get(f0)
                t1 = trace.get(f1)
                ti = ("%.1f" % (float(t1["runDist"]) - float(t0["runDist"]))) if t0 and t1 else "n/a"
                print("%s: from %.2f km/h  original %.1f m in %.1f s   replay %s m" % (
                    m.group(1), v0, d1 - d0, (f1 - f0) / 60.0, ti))


if __name__ == "__main__":
    main()
