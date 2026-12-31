#!/usr/bin/env python3
"""Compare the ORIGINAL's per-frame physics probe (tools/lane/orig_physics_probe.sh -> probe.csv) with the clean room's headless
trace (dgf_physics_trace, same input script) frame by frame.

  physics_compare.py ORIG_PROBE.csv IMPL_TRACE.csv [--shift N] [--step SEC] [--units]

  --shift N   the implementation frame f is compared with the original sample of frame f+N (the original's sample point inside a
              frame is not exactly known: 0 or +-1 frame; the best N is printed when --shift is omitted)
  --step SEC  print one comparison row every SEC seconds of game time (default 5)
  --units     also print the original's own consistency check: d(runDist)/dframe against Speed * (1/216) (Speed in km/h)

Columns of the probe: wall,frame,speed,runDist,distStop,notch,brake,gc,gsense,airbp,airbpbk,bpbk,runmove,rc,lim,event
Columns of the trace : frame,notch,brake,speedKmh,runDist,gsensor,airBrakePressBk,motorPerT,brakePerT,resist
"""
import csv
import math
import sys


def load(path):
    with open(path) as f:
        return list(csv.DictReader(f))


def main():
    args = sys.argv[1:]
    shift = None
    step = 5.0
    units = False
    pos = []
    i = 0
    while i < len(args):
        if args[i] == "--shift":
            shift = int(args[i + 1]); i += 2
        elif args[i] == "--step":
            step = float(args[i + 1]); i += 2
        elif args[i] == "--units":
            units = True; i += 1
        else:
            pos.append(args[i]); i += 1
    orig = load(pos[0])
    impl = load(pos[1])
    o = {int(r["frame"]): r for r in orig}
    t = {int(r["frame"]): r for r in impl}
    # the original probe's runDist is the leg's metres; the trace starts at 0 at its first frame
    f0 = min(o)
    od0 = float(o[f0]["runDist"])

    def compare(sh):
        err = []
        for f, r in t.items():
            q = o.get(f + sh)
            if q is None:
                continue
            err.append((float(r["speedKmh"]) - float(q["speed"])) ** 2)
        return (math.sqrt(sum(err) / len(err)), len(err)) if err else (float("inf"), 0)

    if shift is None:
        best = min(range(-3, 4), key=lambda s: compare(s)[0])
        shift = best
        print("best frame shift %+d (rms speed error by shift: %s)" % (
            best, ", ".join("%+d:%.4f" % (s, compare(s)[0]) for s in range(-3, 4))))
    print("%8s %6s %5s %5s | %9s %9s %8s | %9s %9s %8s | %7s %7s" % (
        "t[s]", "frame", "notch", "brake", "v_orig", "v_impl", "dv", "d_orig", "d_impl", "dd", "G_orig", "G_impl"))
    maxdv = 0.0
    maxdd = 0.0
    nxt = 0.0
    frames = sorted(t)
    for f in frames:
        r = t[f]
        q = o.get(f + shift)
        if q is None:
            continue
        dv = float(r["speedKmh"]) - float(q["speed"])
        dd = float(r["runDist"]) - (float(q["runDist"]) - od0)
        maxdv = max(maxdv, abs(dv)); maxdd = max(maxdd, abs(dd))
        sec = (f - frames[0]) / 60.0
        if sec >= nxt:
            nxt += step
            print("%8.1f %6d %5s %5s | %9.3f %9.3f %+8.3f | %9.2f %9.2f %+8.2f | %7.2f %7.2f" % (
                sec, f, r["notch"], r["brake"], float(q["speed"]), float(r["speedKmh"]), dv,
                float(q["runDist"]) - od0, float(r["runDist"]), dd, float(q["gsense"]), float(r["gsensor"])))
    print("max |dv| %.4f km/h   max |d dist| %.3f m" % (maxdv, maxdd))
    if units:
        # the original's own relation: runDist advances by Speed/216 metres per frame
        # Both words are read from a running game without a lock, so a pair of consecutive samples can straddle the end of a frame
        # (runDist already advanced, Speed not yet, or the reverse): the median is the robust figure, the worst the race.
        fr = sorted(o)
        errs = []
        for a, b in zip(fr, fr[1:]):
            if b - a != 1:
                continue
            ra, rb = o[a], o[b]
            d = float(rb["runDist"]) - float(ra["runDist"])
            v = float(rb["speed"])
            if v > 5.0:
                errs.append(abs(d - v / 216.0))
        errs.sort()
        if errs:
            print("original: |d(runDist) - Speed/216| over %d frames: median %.6f  90%% %.6f  worst %.5f m/frame (one frame at 55 km/h = 0.25 m)" % (
                len(errs), errs[len(errs) // 2], errs[int(len(errs) * 0.9)], errs[-1]))


if __name__ == "__main__":
    main()
