#!/usr/bin/env python3
"""camlog_report.py CAMLOG [--png OUT.png] [--top N] [--by-dist]

Report on a DGF_CAMLOG file (src/render/cam_log.h): the in-cab camera yaw per SIM frame (S lines) and per PRESENTED frame (P lines).

A camera jerk is a yaw step that the track does not explain. On a circular curve the yaw advances by a constant amount per metre, so the
SECOND difference of the yaw (per sim frame, normalised by the distance walked) is ~0; a step shows up as a spike there. For every spike the
report prints the route id, the distance on the route, the look-at kind (exact = the original's, fwd5 = the stand-in) and whether the route id
changed in that frame, which separates GEOMETRY (spikes sit at route joins / at look=fwd5 frames) from PACING (the P-line yaw delta follows the
number of sim frames the loop iteration ran).
"""
import math
import re
import sys


def parse(path):
    S, P, I = [], [], []
    for line in open(path, errors="replace"):
        if len(line) < 2 or line[0] not in "SPI" or line[1] != " ":
            continue
        kv = dict(m.groups() for m in re.finditer(r"(\w+)=(\S+)", line))
        if line[0] == "S":
            if "gc" in kv:   # a log being written can end in a partial line
                S.append(kv)
        elif line[0] == "P":
            if "center" in kv:
                P.append(kv)
        elif "wall" in kv:
            I.append(kv)
    return S, P, I


def unwrap_deg(vals):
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


def pct(sorted_vals, p):
    if not sorted_vals:
        return float("nan")
    return sorted_vals[min(len(sorted_vals) - 1, int(p * len(sorted_vals)))]


def main():
    args = sys.argv[1:]
    if not args:
        print(__doc__)
        return 2
    path = args[0]
    png = None
    top = 12
    if "--png" in args:
        png = args[args.index("--png") + 1]
    if "--top" in args:
        top = int(args[args.index("--top") + 1])
    S, P, I = parse(path)
    print("%s: %d S lines, %d P lines, %d I lines" % (path, len(S), len(P), len(I)))
    if S:
        yaw = unwrap_deg([float(s["yaw"]) for s in S])
        dist = [float(s["dist"]) for s in S]
        route = [int(s["route"]) for s in S]
        look = [s["look"] for s in S]
        n_fwd5 = sum(1 for x in look if x == "fwd5")
        n_chg = sum(1 for a, b in zip(route, route[1:]) if a != b)
        print("sim frames: %d, route changes: %d, look=fwd5 frames: %d (%.1f%%)" % (len(S), n_chg, n_fwd5, 100.0 * n_fwd5 / len(S)))
        # per-step yaw delta (deg) and its deviation from the neighbours' trend
        d1 = [yaw[i + 1] - yaw[i] for i in range(len(yaw) - 1)]
        dev = []
        for i in range(2, len(d1) - 2):
            trend = 0.5 * (d1[i - 2] + d1[i + 2])
            dev.append((abs(d1[i] - trend), i))
        mags = sorted(abs(x) for x in d1)
        print("yaw delta per sim frame (deg): median %.5f p99 %.5f max %.5f" % (pct(mags, 0.5), pct(mags, 0.99), mags[-1]))
        devs = sorted((d for d, _ in dev))
        print("deviation from the local trend (deg): median %.6f p99 %.5f max %.5f" % (pct(devs, 0.5), pct(devs, 0.99), devs[-1]))
        thr = 0.15   # deg in one 16 ms step: ~3 px at 1280 px / 71 deg; a trend deviation above it is a visible step
        n_spike = sum(1 for d, _ in dev if d > thr)
        print("steps above %.2f deg off the local trend: %d" % (thr, n_spike))
        print("worst %d (frame n, route, dist, speed, look, dyaw, deviation, route changed):" % top)
        for d, i in sorted(dev, reverse=True)[:top]:
            print("  n=%-6s r%-5d d=%9.2f v=%6.2f %-5s dyaw=%+.4f dev=%.4f %s" % (
                S[i + 1]["n"], route[i + 1], dist[i + 1], float(S[i + 1]["speed"]), look[i + 1], d1[i], d,
                "ROUTE-CHANGE" if route[i] != route[i + 1] else ""))
    if S:
        # the cab roll (cant EMA, rad): frozen runs while the train moves, and the catch-up steps after them
        cant = [float(s["cant"]) for s in S]
        spd = [float(s["speed"]) for s in S]
        runs, i = [], 0
        while i < len(cant):
            j = i
            while j + 1 < len(cant) and cant[j + 1] == cant[i]:
                j += 1
            # a run that contains a route change = the roll stood still across a route join (a constant cant plateau does not)
            if j - i + 1 >= 4 and min(spd[i:j + 1]) > 1.0 and cant[i] != 0.0 and any(route[k] != route[k - 1] for k in range(i + 1, j + 1)):
                runs.append((i, j))
            i = j + 1
        dc = [abs(cant[k + 1] - cant[k]) * 57.29578 for k in range(len(cant) - 1)]
        print("cab roll: runs frozen across a route join (>= 4 frames, moving): %d, total %d frames; max roll step %.4f deg per frame" % (
            len(runs), sum(j - i + 1 for i, j in runs), max(dc) if dc else 0.0))
        for i, j in runs[:6]:
            print("  frozen n=%s..%s r%s d=%.2f..%.2f cant=%.5f rad" % (S[i]["n"], S[j]["n"], S[i]["route"], float(S[i]["dist"]), float(S[j]["dist"]), cant[i]))
    if P:
        yawp = unwrap_deg([float(p["yaw"]) for p in P])
        steps = [int(p["steps"]) for p in P]
        dp = [yawp[i + 1] - yawp[i] for i in range(len(yawp) - 1)]
        by = {}
        for k, d in zip(steps[1:], dp):
            by.setdefault(k, []).append(abs(d))
        print("presented frames: %d" % len(P))
        for k in sorted(by):
            v = sorted(by[k])
            print("  frames that ran %d sim step(s): n=%-6d |dyaw| median %.5f max %.5f deg" % (k, len(v), pct(v, 0.5), v[-1]))
    if I:
        by = {}
        for it in I:
            by[int(it["steps"])] = by.get(int(it["steps"]), 0) + 1
        tot = sum(by.values())
        print("sim steps per loop iteration: " + ", ".join("%d: %d (%.1f%%)" % (k, by[k], 100.0 * by[k] / tot) for k in sorted(by)))
        dts = sorted(float(it["dt"]) for it in I)
        print("deltaMs per iteration: min %.2f median %.2f p99 %.2f max %.2f" % (dts[0], pct(dts, 0.5), pct(dts, 0.99), dts[-1]))
    if png and S:
        import matplotlib
        matplotlib.use("Agg")
        import matplotlib.pyplot as plt
        fig, ax = plt.subplots(2, 1, figsize=(14, 7), sharex=True)
        x = [float(s["dist"]) + 0.0 for s in S]
        ax[0].plot(range(len(yaw)), yaw, lw=0.8)
        ax[0].set_ylabel("yaw (deg)")
        ax[1].plot(range(1, len(yaw)), d1, lw=0.6)
        for i in range(1, len(S)):
            if route[i] != route[i - 1]:
                ax[1].axvline(i, color="r", lw=0.4, alpha=0.5)
            if look[i] == "fwd5":
                ax[1].axvspan(i - 0.5, i + 0.5, color="orange", alpha=0.3, lw=0)
        ax[1].set_ylabel("yaw delta per sim frame (deg)")
        ax[1].set_xlabel("sim frame (red = route change, orange = look-at fell back to fwd5)")
        fig.tight_layout()
        fig.savefig(png, dpi=90)
        print("wrote", png)
    return 0


if __name__ == "__main__":
    sys.exit(main())
