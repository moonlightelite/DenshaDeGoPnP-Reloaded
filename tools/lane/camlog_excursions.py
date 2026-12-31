#!/usr/bin/env python3
"""camlog_excursions.py CAMLOG [--thr DEG]

Look for the camera events a frame-to-frame shift series shows as ONE spike (the Windows verification's 'single-frame excursion', e.g. dx = -16 px at
one frame of a curve window): in the DGF_CAMLOG presented-frame (P) yaw series
  * a STEP   = one large yaw change that stays (look-at fallback at a route join, a camera cut);
  * an EXCURSION = a large change that is undone by the next presented frame (two big opposite deltas: a pose built from inconsistent state);
and checks every P line against the S line of the sim frame it drew (P.n): their yaw / eye must be equal - a difference means the draw saw other
state than the sim step it followed (a pack swap between the two, a failed sample, a stale position).
Each event is printed with the run distance (the sum of the sim frames' runMove), the route and the look-at kind.
"""
import re
import sys


def kvs(line):
    return dict(m.groups() for m in re.finditer(r"(\w+)=(\S+)", line))


def main():
    a = sys.argv[1:]
    if not a:
        print(__doc__)
        return 2
    thr = float(a[a.index("--thr") + 1]) if "--thr" in a else 0.3
    S = {}
    rd = 0.0
    P = []
    for line in open(a[0], errors="replace"):
        if line.startswith("S ") and " gc=" in line:
            k = kvs(line)
            rd += abs(float(k["runMove"]))
            k["rd"] = rd
            S[int(k["n"])] = k
        elif line.startswith("P ") and " center=" in line:
            P.append(kvs(line))
    print("%d P lines, %d S lines" % (len(P), len(S)))
    # P vs S consistency
    bad = 0
    shown = 0
    for p in P:
        s = S.get(int(p["n"]))
        if s is None or "eye" not in s:
            continue
        dy = (float(p["yaw"]) - float(s["yaw"]) + 180) % 360 - 180
        de = max(abs(float(x) - float(y)) for x, y in zip(p["eye"].split(","), s["eye"].split(",")))
        if abs(dy) > 0.002 or de > 0.002 or p["look"] != s["look"]:
            bad += 1
            if shown < 12:
                shown += 1
                print("  P != S at loop %s n %s: route %s dist %s  yaw P %s S %s  look P %s S %s  eye diff %.4f" % (
                    p["loop"], p["n"], p["route"], p["dist"], p["yaw"], s["yaw"], p["look"], s["look"], de))
    print("P lines whose pose differs from the sim state they drew: %d" % bad)
    nf = sum(1 for p in P if p["look"] == "fwd5")
    print("P lines drawn with the forward-5 m look-at stand-in: %d" % nf)
    # steps and excursions in the presented yaw series (the cab only: wide=0)
    d = []
    prev = None
    for p in P:
        if p.get("wide") == "1":
            prev = None
            continue
        y = float(p["yaw"])
        if prev is not None:
            d.append(((y - prev + 180) % 360 - 180, p))
        prev = y
    steps = exc = 0
    for i, (di, p) in enumerate(d):
        if abs(di) < thr:
            continue
        undone = i + 1 < len(d) and abs(d[i + 1][0] + di) < 0.35 * abs(di)
        s = S.get(int(p["n"]), {})
        kind = "EXCURSION (undone next frame)" if undone else "step"
        if undone:
            exc += 1
        else:
            steps += 1
        if steps + exc <= 20:
            print("  %-29s loop %-6s steps %-2s dyaw %+.3f deg  route %s dist %s  run %.1f m  look %s" % (
                kind, p["loop"], p["steps"], di, p["route"], p["dist"], s.get("rd", 0.0), p["look"]))
    print("yaw changes > %.2f deg between presented frames: %d steps, %d excursions" % (thr, steps, exc))
    return 0


if __name__ == "__main__":
    sys.exit(main())
