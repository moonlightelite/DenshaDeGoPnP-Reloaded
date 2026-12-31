#!/usr/bin/env python3
"""Turn the implementation's -debugdata console log (DGF_DEBUG_PERIOD=1: one overlay line per sim frame) into the probe.csv column
layout of tools/lane/orig_physics_probe.sh, so dgf_physics_trace (frame,notch,brake) and physics_compare.py read it unchanged.

  impl_console_to_csv.py console.log > impl_probe.csv

Only frames of the Run mode (mode=2) with staStart=4 are kept; the frame number is the sim frame counter of the overlay.
"""
import re
import sys

RE = re.compile(r"\[(\d+)\] speed=\s*([-\d.]+) km/h, notch=(-?\d+), brake=(-?\d+), runDist=\s*([-\d.]+) m, distStop=\s*([-\d.]+), "
                r"life=(-?\d+)/100, gsensor=\s*([-\d.]+).*?mode=(-?\d+) staStart=(-?\d+) cond=(0x[0-9a-f]+) motor=\s*([-\d.]+) resist=\s*([-\d.]+)"
                r"(?: move=\s*([-\d.]+) grade=\s*([-\d.]+) curve=\s*([-\d.]+))?")


def main():
    print("wall,frame,speed,runDist,distStop,notch,brake,gc,gsense,airbp,airbpbk,bpbk,runmove,rc,lim,event,grade")
    seen = set()
    for line in open(sys.argv[1], errors="replace"):
        m = RE.search(line)
        if not m:
            continue
        fr, v, n, b, rd, ds, life, g, mode, sta, cond, motor, resist, move, grade, curve = m.groups()
        if int(mode) != 2 or int(sta) != 4 or fr in seen:
            continue
        seen.add(fr)
        print("0,%s,%s,%s,%s,%s,%s,%d,%s,,,,%s,%s,,life=%s,%s" % (fr, v, rd, ds, n, b, int(cond, 16), g, move or "", curve or "", life,
                                                                     grade or ""))


if __name__ == "__main__":
    main()
