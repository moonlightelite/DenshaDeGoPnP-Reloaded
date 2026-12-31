#!/usr/bin/env python3
"""Compare two probe.csv layouts of the same constant-notch launch: the original's (orig_physics_probe.sh) and the implementation's full-game
run (impl_console_to_csv.py of an impl_physics_probe.py run) - both with the real route geometry, so grade and curve resistance act.

  probe_vs_probe.py ORIG.csv IMPL.csv [--frames 0,60,300,600,900,1200] [--rc-step 50]

The two runs are aligned on the first frame with Speed > 0.005 km/h (the departure moment); the table gives Speed / RunDist / GSensePower
at the same number of frames after it, and the original's Rc register next to the implementation's `curve` (rc column) at matched RunDist.
"""
import csv
import sys


def load(path, live_only=True):
    rows = list(csv.DictReader(open(path)))
    rows = [r for r in rows if (r.get("gc") == "1" or not live_only)]
    return rows


def aligned(rows):
    start = next(i for i, r in enumerate(rows) if float(r["speed"]) > 0.005)
    return rows[start:]


def main():
    args = sys.argv[1:]
    frames = [0, 1, 60, 300, 600, 900, 1200, 1320]
    rc_step = 50.0
    pos = []
    i = 0
    while i < len(args):
        if args[i] == "--frames":
            frames = [int(x) for x in args[i + 1].split(",")]; i += 2
        elif args[i] == "--rc-step":
            rc_step = float(args[i + 1]); i += 2
        else:
            pos.append(args[i]); i += 1
    o = aligned(load(pos[0]))
    m = aligned([r for r in load(pos[1], live_only=False)])
    ob = {int(r["frame"]) - int(o[0]["frame"]): r for r in o}
    mb = {int(r["frame"]) - int(m[0]["frame"]): r for r in m}
    print("%7s | %9s %9s %8s | %9s %9s %8s | %7s %7s" % ("frames", "v_orig", "v_impl", "dv", "d_orig", "d_impl", "dd", "G_orig", "G_impl"))
    for f in frames:
        a = ob.get(f) or ob.get(f + 1) or ob.get(f - 1)
        b = mb.get(f) or mb.get(f + 1) or mb.get(f - 1)
        if not a or not b:
            continue
        d0o = float(o[0]["runDist"]); d0m = float(m[0]["runDist"])
        print("%7d | %9.3f %9.3f %+8.3f | %9.2f %9.2f %+8.2f | %7.2f %7.2f" % (
            f, float(a["speed"]), float(b["speed"]), float(b["speed"]) - float(a["speed"]),
            float(a["runDist"]) - d0o, float(b["runDist"]) - d0m, (float(b["runDist"]) - d0m) - (float(a["runDist"]) - d0o),
            float(a["gsense"] or 0), float(b["gsense"] or 0)))
    # curve resistance (original Rc register) against the implementation's curve term at matched run distance
    print("\n%8s | %9s %9s" % ("runDist", "Rc_orig", "curve_impl"))
    nxt = 0.0
    j = 0
    d0o = float(o[0]["runDist"]); d0m = float(m[0]["runDist"])
    mm = [(float(r["runDist"]) - d0m, r) for r in m]
    for r in o:
        d = float(r["runDist"]) - d0o
        if d < nxt:
            continue
        nxt = d + rc_step
        while j + 1 < len(mm) and mm[j + 1][0] < d:
            j += 1
        if j < len(mm):
            print("%8.1f | %9.4f %9s" % (d, float(r["rc"]), mm[j][1]["rc"] or "n/a"))


if __name__ == "__main__":
    main()
