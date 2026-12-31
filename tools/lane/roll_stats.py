#!/usr/bin/env python3
"""roll_stats.py ORIG_probe.csv IMPL.camlog

The cab roll rocking (_addviewcant, comp_addviewcant) of the ORIGINAL (tools/lane/orig_physics_probe.sh CAM=1: acomp per sample, ViewType 0)
against the implementation's DGF_CAMLOG sim-frame lines (S: comp=, cnt=, vt=). The rocking depends on the getRand(2) draws of the run, so two
runs cannot be compared frame by frame; the comparison is per speed band (km/h = |_RunMove| * 216):
  * the roll amplitude: rms, 99th percentile and maximum of comp (degrees), and the amplitude relative to the speed ramp of the function,
    |comp| / ((v - 10) * 0.00011428572 rad) for v >= 20 (median and 99th percentile; a band at constant speed gives the same numbers in both runs);
  * the wave period: the mean distance between zero crossings of comp in cnt units (the function's own clock: 100-cnt cycles after every
    cnt % 500 == 200, a 200-cnt cycle after cnt % 500 == 0), which does not depend on how many samples the probe lost.
The bit-level check of the function itself against the original's frames is tests/addviewcant_replay_test.cpp.
"""
import csv
import math
import re
import sys

BANDS = [(0.5, 10), (10, 30), (30, 50), (50, 60), (60, 70)]
D = 180.0 / math.pi
RAMP = 0.00011428572


def load_orig(path):
    out = []
    for r in csv.DictReader(open(path)):
        try:
            if int(r["vt"]) != 0:
                continue
            out.append((int(r["acnt"]), float(r["speed"]), float(r["acomp"])))
        except (KeyError, ValueError):
            continue
    return out


def load_impl(path):
    out = []
    for line in open(path, errors="replace"):
        if line.startswith("S ") and " comp=" in line:
            kv = dict(m.groups() for m in re.finditer(r"(\w+)=(\S+)", line))
            if int(kv.get("vt", "0")) != 0:
                continue
            # S speed= is not km/h in every build; runMove (m/frame) * 216 is
            out.append((int(kv["cnt"]), abs(float(kv["runMove"])) * 216.0, float(kv["comp"])))
    return out


def pct(vals, q):
    vals = sorted(vals)
    return vals[min(len(vals) - 1, int(len(vals) * q))]


def stats(rows):
    res = {}
    for lo, hi in BANDS:
        sel = [r for r in rows if lo <= r[1] < hi]
        if len(sel) < 100:
            res[(lo, hi)] = None
            continue
        c = [r[2] * D for r in sel]
        rms = math.sqrt(sum(v * v for v in c) / len(c))
        norm = [abs(r[2]) / ((r[1] - 10.0) * RAMP) for r in sel if r[1] >= 20.0]
        # zero crossings in cnt units between samples that are close in cnt (a gap of a few cnt at most: a crossing inside it is still a crossing)
        zc, last = [], None
        prev = None
        for r in sel:
            if prev is not None and 0 < r[0] - prev[0] <= 6 and prev[2] != 0.0 and (r[2] > 0) != (prev[2] > 0):
                mid = (r[0] + prev[0]) / 2.0
                if last is not None and mid - last < 400:
                    zc.append(mid - last)
                last = mid
            prev = r
        res[(lo, hi)] = (len(sel), rms, pct(c, 0.99) if False else pct([abs(v) for v in c], 0.99), max(abs(v) for v in c),
                         pct(norm, 0.5) if norm else 0.0, pct(norm, 0.99) if norm else 0.0, sum(zc) / len(zc) if zc else 0.0)
    return res


def main():
    a = sys.argv[1:]
    if len(a) < 2:
        print(__doc__)
        return 2
    O = stats(load_orig(a[0]))
    I = stats(load_impl(a[1]))
    print("per band: samples, rms / p99 / max |comp| (deg), |comp| / speed ramp median / p99, mean zero-crossing distance (cnt)")
    print("%-9s | %-52s | %s" % ("km/h", "original", "implementation"))
    for b in BANDS:
        def fmt(s):
            return "n/a" if s is None else "%6d  %.3f %.3f %.3f  %.3f %.3f  %6.1f" % s
        print("%3g-%-5g | %-52s | %s" % (b[0], b[1], fmt(O[b]), fmt(I[b])))
    return 0


if __name__ == "__main__":
    sys.exit(main())
