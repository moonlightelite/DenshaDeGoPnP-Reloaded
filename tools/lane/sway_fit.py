#!/usr/bin/env python3
"""sway_fit.py orig PROBE.csv | impl IMPL.camlog

The cab sway of the cab camera (GameViewProc oscillators): fit the eye displacement against the oscillator output, so the ORIGINAL's probe
(tools/lane/orig_physics_probe.sh with CAM=1: CameraVec0 and the trainsway block per game frame) and the implementation's DGF_CAMLOG
(S lines: eye=, sway=) can be compared number for number.

Standstill rows only (speed 0, the eye offset is then a constant rotated by the sway tilt). The rest eye is the one of the rows with all three
oscillator amplitudes zero. For each row with the y oscillator (osc C amp / out at 0x6d55c0/c4) active the displacement d = eye - rest is fitted as
d = k * outY (least squares through the origin, one k per axis) and the residual is printed.
"""
import csv
import re
import sys


def load_orig(path):
    rows = []
    for r in csv.DictReader(open(path)):
        try:
            if float(r["speed"]) != 0.0:
                continue
            sw = [float(r["sw%d" % k]) for k in range(9)]
            rows.append(((float(r["cv0x"]), float(r["cv0y"]), float(r["cv0z"])), sw[0], sw[3], sw[6], sw[4] + sw[7] * 0.0, sw[7]))
        except (KeyError, ValueError):
            continue
    # (eye, ampA, ampB, ampC, outB, outC)
    return rows


def load_impl(path):
    rows = []
    for line in open(path, errors="replace"):
        if not line.startswith("S ") or " amp=" not in line:
            continue
        kv = dict(m.groups() for m in re.finditer(r"(\w+)=(\S+)", line))
        if float(kv["speed"]) != 0.0:
            continue
        eye = tuple(map(float, kv["eye"].split(",")))
        sy = float(kv["sway"].split(",")[1])
        amp = list(map(float, kv["amp"].split(",")))
        rows.append((eye, amp[0], amp[1], amp[2], 0.0, sy))
    return rows


def main():
    if len(sys.argv) != 3 or sys.argv[1] not in ("orig", "impl"):
        print(__doc__)
        return 2
    rows = load_orig(sys.argv[2]) if sys.argv[1] == "orig" else load_impl(sys.argv[2])
    rest = [r for r in rows if r[1] == 0.0 and r[2] == 0.0 and r[3] == 0.0]
    act = [r for r in rows if r[3] != 0.0 and r[1] == 0.0 and r[2] == 0.0]
    print("%s: %d standstill rows, %d at rest, %d with osc C running" % (sys.argv[1], len(rows), len(rest), len(act)))
    if not rest or not act:
        return 1
    e0 = [sorted(r[0][k] for r in rest)[len(rest) // 2] for k in range(3)]
    print("rest eye (median): %.5f %.5f %.5f; spread at rest: %s" % (
        e0[0], e0[1], e0[2], " ".join("%.5f" % (max(r[0][k] for r in rest) - min(r[0][k] for r in rest)) for k in range(3))))
    num = [0.0] * 3
    den = 0.0
    for eye, _, _, _, _, oy in act:
        for k in range(3):
            num[k] += (eye[k] - e0[k]) * oy
        den += oy * oy
    kfit = [n / den for n in num]
    res = [max(abs((eye[k] - e0[k]) - kfit[k] * oy) for eye, _, _, _, _, oy in act) for k in range(3)]
    mx = max(abs(r[5]) for r in act)
    print("displacement per unit sway y (d_eye / out): x %+.5f  y %+.5f  z %+.5f   (max |out| %.4f, max residual %.2e %.2e %.2e)" % (
        kfit[0], kfit[1], kfit[2], mx, res[0], res[1], res[2]))
    print("largest displacement seen: %.4f m" % max(sum((eye[k] - e0[k]) ** 2 for k in range(3)) ** 0.5 for eye, *_ in act))
    return 0


if __name__ == "__main__":
    sys.exit(main())
