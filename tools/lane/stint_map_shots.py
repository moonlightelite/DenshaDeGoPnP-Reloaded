#!/usr/bin/env python3
"""map_shots.py CONSOLE_LOG  -> for every [swshot] line the latest [stint] state printed before it."""
import re
import sys

last = None
for line in open(sys.argv[1], errors="replace"):
    m = re.search(r"\[stint\] f=(\d+) staStart=(\d+) stInt=(\d+) imode=(\d+) open=(\d+) map=(-?\d+)", line)
    if m:
        last = tuple(int(x) for x in m.groups())
        continue
    m = re.search(r"\[swshot\] n=(\d+) swap=(\d+)", line)
    if m and last:
        f, sta, st, im, op, mp = last
        print("swap %3d  <- f=%4d staStart=%d stInt=%d open=%2d map=%3d" % (int(m.group(1)), f, sta, st, op, mp))
