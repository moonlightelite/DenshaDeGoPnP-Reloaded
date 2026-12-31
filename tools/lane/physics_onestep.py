#!/usr/bin/env python3
"""One-step check of the ttTrainGo model against the ORIGINAL's per-frame registers (an independent float32 Python model of 0x1b9960).

  physics_onestep.py PROBE.csv [FORMATION JOSYARITSU] [-v] [--rd-min METRES]

PROBE.csv is an orig_physics_probe.sh log. For every pair of consecutive game frames (f, f+1) with the same notch / brake the model predicts
Speed[f+1] from Speed[f], the ORIGINAL's logged AirBrakePressBk[f+1] and Rc[f+1] (so it checks the integrator, the motor rows, the rolling / start
resistance, the weight and the brake-force term; not the pressure slew), and the residual is printed in kgf/t (residual km/h / 0.00054042373 = a
grade-equivalent, positive = the original gained more speed than the model). On a flat track a faithful model gives ~0.0005 (float32 noise);
on a slope the residual is minus the original's grade term (ttTrainGo local_48). Rows where the probe read the Speed block just before / after
a frame boundary show up as +-one-frame-increment outlier pairs (-v lists them). --rd-min restricts the pairs to RunDist >= METRES (a flat
stretch of a line whose start is sloped, e.g. Chuo 01 after the first 650 m).

Tables come from the repo (src/gamelogic/physics_dc_table.inc, physics_brake_records.inc is not needed here, physics_formation_tables.h).
"""
import csv
import os
import re
import struct
import sys

import numpy as np

f32 = np.float32
ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
K = f32(0.00054042373)    # 0x1b9960 integration step (ttTrainGo, DAT_001b9d04)


def inc_bytes(path):
    return bytes(int(x, 16) for x in re.findall(r"0x([0-9a-fA-F]{2})", open(path).read()))


DC = inc_bytes(os.path.join(ROOT, "src/gamelogic/physics_dc_table.inc"))


def ext_capa(formation):
    rows = re.findall(r"\{(\d+), (\d+), ([\d.]+)f, (\d+), (\d+), ([\d.]+)f, (\d+), (\d+), ([\d.]+)f, ([\d.]+)f\},\s*// ExtCapa (\d+)",
                      open(os.path.join(ROOT, "src/gamelogic/physics_formation_tables.h")).read())
    for r in rows:
        if int(r[10]) == formation:
            return dict(model=int(r[0]), mw=f32(float(r[2])), axles=int(r[3]), mass=f32(float(r[5])), cap=int(r[6]), roll=f32(float(r[8])))
    raise SystemExit("no ExtCapa row %d" % formation)


def dc_power(model, row, speed):
    """DC_MotorPower 0x1b9d40 + the secondary interpolation."""
    r = DC[model * 0x7A4:(model + 1) * 0x7A4]
    force = struct.unpack_from("<%df" % (13 * 36), r, 4)
    sec = list(struct.unpack_from("<15f", r, 0x754)) + list(struct.unpack_from("<f", r, 0x790))
    maxf, fallback = struct.unpack_from("<ff", r, 0x794)
    samp = lambda i: f32(force[(row - 1) * 36 + i])
    speed = f32(speed)
    if speed >= 0:
        base = min(int(speed) // 10, 34)
    else:
        base, speed = 0, f32(0)
    nxt = base + 1
    while nxt > 0:
        c = samp(nxt)
        if c >= f32(0.01) or c <= f32(-0.01):
            break
        base -= 1
        nxt = base + 1
    if base < 0:
        base, nxt = 0, 1
    fo = samp(base)
    if fo < 0:
        fo = f32(fallback)
    else:
        fo = fo + (samp(nxt) - fo) * f32(0.1) * (speed - f32(base) * f32(10.0))
        if fo > f32(maxf):
            fo = f32(maxf)
        if fo < 0:
            return f32(0)
    idx = int((fo - f32(50.0)) * f32(0.02))
    if idx < 0:
        return f32(0)
    if idx < 15:
        nx, sb = idx + 1, f32(idx) * f32(50.0)
    else:
        idx, nx, sb = 14, 15, f32(700.0)
    lo = f32(sec[idx])
    return lo + (fo - f32(50.0) - sb) * f32(0.02) * (f32(sec[nx]) - lo)


def pressure_check(rows, model):
    """BrakeFunc_E 0x1b9005 (the air-brake pressure slew) on the original's logged brake level and Speed series against its logged
    AirBrakePressBk; after a gap in the frame numbers the state is resynchronised on the logged value and that frame is skipped."""
    br = inc_bytes(os.path.join(ROOT, "src/gamelogic/physics_brake_records.inc"))
    bl, bu, ba, bb = [f32(x) for x in struct.unpack("<4f", br[model * 16:(model + 1) * 16])]   # speedLower, speedUpper, pressA, pressB
    resist = [f32(float(x)) for x in re.findall(r"([\d.]+)f", re.search(r"kPressResist\[10\] = \{(.*?)\};", open(
        os.path.join(ROOT, "src/gamelogic/physics.h")).read(), re.S).group(1))]
    press, prev, errs = f32(99999.0), None, []
    for r in rows:
        f = int(r["frame"])
        if prev is not None and f != prev + 1:
            press, prev = f32(float(r["airbp"])), f
            continue
        prev = f
        v = abs(f32(float(r["speed"])))
        level = max(0, min(9, int(r["brake"])))
        bk = bb
        if bu <= v:
            bk = (ba - bl) + v if ba == bb else ba + ((v - bl) / (bl - bu)) * (ba - bb)
        tgt = (f32(1) + f32(5.0)) * f32(0.1666666716337204) * resist[level] * bk
        step = ba * f32(0.006666666828095913)
        nxt = tgt
        if press != f32(99999.0):
            if press <= tgt:
                nxt = press
                if tgt != press:
                    press = press + step
                    nxt = tgt
                    if press < tgt:
                        errs.append(abs(float(press) - float(r["airbpbk"])))
                        continue
            else:
                press = press - step * f32(1.5)
                if tgt < press:
                    errs.append(abs(float(press) - float(r["airbpbk"])))
                    continue
        press = nxt
        errs.append(abs(float(press) - float(r["airbpbk"])))
    a = np.array(errs)
    print("BrakeFunc_E pressure on the logged brake level / Speed: %d contiguous frames, |AirBrakePressBk model - original| median %.5f; "
          "fraction < 0.01: %.4f; > 1.0: %d (a one-step difference = the brake register read one frame off the pressure it produced)" % (
              len(a), np.median(a), float((a < 0.01).mean()), int((a > 1.0).sum())))


def gsensor_check(rows):
    """setGsensor(0) 0x1b9620 on the original's logged Speed series against its logged GSensePower (G = smoothed |d(Speed/216)| * 80000,
    stop-jolt below 0.2 m/frame, cap 100, smoothing 0.4); resynchronised on the logged value after a gap in the frame numbers."""
    k2 = f32(0.00462963013)    # 0x3B97B427 = 1/216 (DAT_001b96e0)
    g, pre, prev, errs = f32(0), f32(0), None, []
    for r in rows:
        f = int(r["frame"])
        v = f32(float(r["speed"]))
        if prev is not None and f != prev + 1:
            g, pre, prev = f32(float(r["gsense"])), v * k2, f
            continue
        f2 = v * k2
        d3 = f2 - pre
        if d3 < 0:
            f4 = d3 * f32(-80000.0)
            if f2 < f32(0.2):
                f4 = f4 + (f32(0.2) - f2) * f4 * f32(10.0)
        else:
            f4 = d3 * f32(80000.0)
        f4 = min(f4, f32(100.0))
        g = g + (f4 - g) * f32(0.4)
        pre, prev = f2, f
        errs.append(abs(float(g) - float(r["gsense"])))
    a = np.array(errs)
    print("G-sensor on the logged Speed series: %d frames, |G model - G original| median %.4f p90 %.4f; fraction < 0.05: %.4f" % (
        len(a), np.median(a), np.percentile(a, 90), float((a < 0.05).mean())))


def main():
    args = [a for a in sys.argv[1:] if a != "-v"]
    verbose = "-v" in sys.argv
    rd_min = 0.0
    if "--rd-min" in args:
        i = args.index("--rd-min")
        rd_min = float(args[i + 1])
        del args[i:i + 2]
    formation = int(args[1]) if len(args) > 1 else 23
    josy = float(args[2]) if len(args) > 2 else 80.0
    e = ext_capa(formation)
    weight = e["mass"] + f32(f32(josy) * f32(0.0007)) * f32(e["cap"])
    t = (f32(e["axles"]) * f32(0.00624) - f32(0.00624)) + f32(0.028)
    rows = [r for r in csv.DictReader(open(args[0])) if r["gc"] == "1"]
    byf = {int(r["frame"]): r for r in rows}
    res, cats = [], {}
    for f in sorted(byf):
        a, b = byf[f], byf.get(f + 1)
        if b is None:
            continue
        na, ba = int(a["notch"]), int(a["brake"])
        if (na, ba) != (int(b["notch"]), int(b["brake"])) or float(a["runDist"]) < rd_min:
            continue
        v = f32(float(a["speed"]))
        if v <= 0.0:
            continue
        ar = abs(v) * f32(1.055)
        run = (f32(1.32) + ar * f32(0.0164) + ar * ar * t / weight) * e["roll"]
        start = (f32(3.5) - abs(v)) * f32(1.1428572) if abs(v) <= f32(3.5) else f32(0)
        resist = run + start + f32(float(b["rc"]))
        motor = dc_power(e["model"], min(5, na), v) * e["mw"] * f32(1.3) if ba <= 0 and na > 0 else f32(0)
        bt = (f32(e["axles"]) * f32(0.5) * f32(float(b["airbpbk"])) / weight) * K
        pred = v + (motor / weight - resist) * K
        if bt != 0:
            pred = pred - bt
        r = (float(b["speed"]) - float(pred)) / float(K)
        res.append(r)
        key = "P%d" % na if ba <= 0 and na > 0 else ("B%d" % ba if ba > 0 else "N")
        cats.setdefault(key, []).append(r)
        if verbose and abs(r) > 0.01:
            print("outlier f=%d n=%d b=%d v=%.4f next=%s residual %+.3f kgf/t" % (f, na, ba, float(v), b["speed"], r))
    arr = np.abs(np.array(res))
    print("formation %d josyaritsu %.0f -> TrnAllWeight %.4f t; %d frame pairs" % (formation, josy, float(weight), len(arr)))
    print("|residual| kgf/t: median %.5f p90 %.5f p95 %.5f; fraction < 0.002: %.4f (%d of %d)" % (
        np.median(arr), np.percentile(arr, 90), np.percentile(arr, 95), float((arr < 0.002).mean()), int((arr < 0.002).sum()), len(arr)))
    for k in sorted(cats):
        a = np.abs(np.array(cats[k]))
        print("  %-3s n=%5d median %.5f  fraction < 0.002: %.4f" % (k, len(a), np.median(a), float((a < 0.002).mean())))
    pressure_check(rows, e["model"])
    gsensor_check(rows)


if __name__ == "__main__":
    main()
