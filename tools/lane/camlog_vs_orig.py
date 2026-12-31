#!/usr/bin/env python3
"""camlog_vs_orig.py ORIG_probe.csv IMPL.camlog [--png OUT.png] [--cv-only]

Compare the cab camera yaw of the ORIGINAL (tools/lane/orig_physics_probe.sh with CAM=1: CameraVec0/1 per game frame) with the implementation's
DGF_CAMLOG sim-frame lines (S) through the same track. The two runs have their own pacing and speed, so the comparison is in the DISTANCE domain:
for every original row (routeID, dist) the implementation's yaw is interpolated at the same (route, dist). The original's view yaw is
atan2(CameraVec1.x - CameraVec0.x, CameraVec1.z - CameraVec0.z) (base space only translates, so the direction is the world one).

Prints the difference statistics, the original's own per-frame yaw steps (a jerk in the original would show there), and the boarding block:
the original's trainsway oscillators and CameraVec0 at standstill.
"""
import bisect
import csv
import math
import re
import sys


def load_orig(path):
    rows = list(csv.DictReader(open(path)))
    out = []
    for r in rows:
        try:
            out.append({
                "frame": int(r["frame"]), "rid": int(r["rid"]), "dist": float(r["rdist"]), "speed": float(r["speed"]),
                "yaw": math.degrees(math.atan2(float(r["cv1x"]) - float(r["cv0x"]), float(r["cv1z"]) - float(r["cv0z"]))),
                "vcant": float(r["vcant"]), "vt": int(r["vt"]), "g1c": int(r["g1c"]),
                "cv0": (float(r["cv0x"]), float(r["cv0y"]), float(r["cv0z"])),
                "cv1": (float(r["cv1x"]), float(r["cv1y"]), float(r["cv1z"])),
                "sw": [float(r["sw%d" % k]) for k in range(9)], "mode": int(r.get("mode") or 0), "event": r.get("event", ""),
            })
        except (KeyError, ValueError):
            continue
    return out


def load_impl(path):
    S = []
    for line in open(path, errors="replace"):
        if line.startswith("S ") and " gc=" in line:
            kv = dict(m.groups() for m in re.finditer(r"(\w+)=(\S+)", line))
            S.append((int(kv["route"]), float(kv["dist"]), float(kv["yaw"]), float(kv["cant"])))
    return S


def unwrap(vals):
    out, off, prev = [], 0.0, None
    for v in vals:
        if prev is not None:
            d = v - prev
            if d > 180:
                off -= 360
            elif d < -180:
                off += 360
        out.append(v + off)
        prev = v
    return out


def main():
    a = sys.argv[1:]
    if len(a) < 2:
        print(__doc__)
        return 2
    O = load_orig(a[0])
    I = load_impl(a[1])
    print("original rows %d, implementation S lines %d" % (len(O), len(I)))
    if not O:
        return 1
    # the probe reads the game's memory while the game runs: a row read in the middle of GameViewProc (CameraVec0 updated, CameraVec1 not yet)
    # has |look - eye| != 15 m (the look point is 10 m + 5 m ahead of the eye by construction) and is dropped; the rows of the special views
    # (ViewType != 0: the station-result replay camera) are not the cab camera
    def good(r):
        dx = [r["cv1"][k] - r["cv0"][k] for k in range(3)]
        return r["vt"] == 0 and 14.9 < math.sqrt(sum(v * v for v in dx)) < 15.1
    n_all = len(O)
    O = [r for r in O if good(r)]
    print("original rows kept (ViewType 0, |look - eye| = 15 m, i.e. not a torn read): %d of %d" % (len(O), n_all))
    moving = [r for r in O if r["speed"] > 1.0]
    print("original ViewType values seen: %s; g1c values: %s" % (sorted({r["vt"] for r in O}), sorted({r["g1c"] for r in O})))
    # the original's own yaw steps per game frame while moving (jerk = a step off the local trend)
    ys = unwrap([r["yaw"] for r in O])
    d1 = [ys[i + 1] - ys[i] for i in range(len(ys) - 1)]
    dev = sorted((abs(d1[i] - 0.5 * (d1[i - 2] + d1[i + 2])), i) for i in range(2, len(d1) - 2) if O[i]["speed"] > 1.0)
    if dev:
        print("original: yaw deviation from the local trend per game frame while moving: median %.5f p99 %.5f max %.5f deg" % (
            dev[len(dev) // 2][0], dev[int(len(dev) * 0.99)][0], dev[-1][0]))
        for d, i in dev[-6:][::-1]:
            print("  frame %d r%d d=%.2f dev=%.4f" % (O[i + 1]["frame"], O[i + 1]["rid"], O[i + 1]["dist"], d))
    # distance-domain comparison
    by = {}
    byc = {}
    for r, d, y, c in I:
        by.setdefault(r, []).append((d, y))
        byc.setdefault(r, []).append((d, c))
    cdiffs = []
    diffs = []
    for r in moving:
        pts = by.get(r["rid"])
        if not pts:
            continue
        ds = [p[0] for p in pts]
        k = bisect.bisect_left(ds, r["dist"])
        if k <= 0 or k >= len(pts):
            continue
        (d0, y0), (d1_, y1) = pts[k - 1], pts[k]
        if d1_ == d0:
            continue
        t = (r["dist"] - d0) / (d1_ - d0)
        yi = y0 + ((y1 - y0 + 180) % 360 - 180) * t   # across the +-180 deg wrap too
        dy = (r["yaw"] - yi + 180) % 360 - 180
        diffs.append((dy, r["rid"], r["dist"], r["frame"]))
        c0, c1 = byc[r["rid"]][k - 1][1], byc[r["rid"]][k][1]
        cdiffs.append((r["vcant"] - (c0 + (c1 - c0) * t)) * 57.29578)   # deg
    if diffs:
        ad = sorted(abs(x[0]) for x in diffs)
        print("yaw original - implementation at the same (route, dist): %d samples, median |d| %.4f p99 %.4f max %.4f deg, mean %+.4f" % (
            len(ad), ad[len(ad) // 2], ad[int(len(ad) * 0.99)], ad[-1], sum(x[0] for x in diffs) / len(diffs)))
        for dy, rid, dist, fr in sorted(diffs, key=lambda x: -abs(x[0]))[:6]:
            print("  frame %d r%d d=%.2f diff %+.4f" % (fr, rid, dist, dy))
    if cdiffs:
        ac = sorted(abs(x) for x in cdiffs)
        print("cab roll (_ViewCant) original - implementation at the same (route, dist): median |d| %.4f p99 %.4f max %.4f deg (the two runs differ in speed, "
              "which sets the EMA lag)" % (ac[len(ac) // 2], ac[int(len(ac) * 0.99)], ac[-1]))
    # boarding / standstill block: anything moving while speed == 0
    still = [r for r in O if r["speed"] == 0.0]
    if still:
        cv0 = [r["cv0"] for r in still]
        span = [max(c[k] for c in cv0) - min(c[k] for c in cv0) for k in range(3)]
        amp = [(max(r["sw"][k] for r in still), min(r["sw"][k] for r in still)) for k in range(9)]
        print("original at standstill (%d rows): CameraVec0 range x/y/z = %.5f %.5f %.5f; trainsway words (max,min): %s" % (
            len(still), span[0], span[1], span[2], " ".join("%d:(%.4g,%.4g)" % (k, amp[k][0], amp[k][1]) for k in range(9))))
        print("  original ViewCant at standstill (min,max): %.6f %.6f" % (min(r["vcant"] for r in still), max(r["vcant"] for r in still)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
