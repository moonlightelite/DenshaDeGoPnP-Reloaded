#!/usr/bin/env python3
"""shimaudit_cmp.py - summarise the gate timeline.csv of an ORIGINAL hold for the shim audit (local/research/shim_audit_2026-11-13.md).

    shimaudit_cmp.py TIMELINE.csv [--label NAME] [--json OUT.json]

Per hold it prints
  * the segments of (gc, mmm, sMode): first / last logic row L, `sys` tick, the number of rows and the wall time (t_us) they took (= ticks per second of the lane);
  * every maximal window of rows with (gc & 0x204) != 0 (the forced path of setNochBrake 0x200630) with the lever words seen in it:
    the distinct (notch, brake, dnoch, dbrake, hardbrk) tuples with their row counts, the speed at the first / last row, the AirBrakePress (airbp, when the
    timeline has it) at the first / last row;
  * the PCM / lecture words (bgmend, pcmflag, pcmlist, lectst, lectpcm, lectman) as the list of their changes (rows where one of them changes), when present.
It reads only the columns it finds; the patched baselines (evs_t44p) have no airbp / pcm columns.
"""
import argparse
import csv
import json
import sys


def fnum(x):
    try:
        return float(x)
    except (TypeError, ValueError):
        return None


def hexi(x):
    try:
        return int(x, 16)
    except (TypeError, ValueError):
        try:
            return int(x)
        except (TypeError, ValueError):
            return None


def load(path):
    with open(path, newline="") as f:
        return list(csv.DictReader(f))


def segments(rows):
    out = []
    prev = None
    for r in rows:
        key = (r.get("gc"), r.get("mmm"), r.get("sMode"))
        if key != prev:
            out.append({"key": key, "L0": int(r["L"]), "sys0": r.get("sys"), "t0": int(r["t_us"]), "rows": 0})
            prev = key
        out[-1]["rows"] += 1
        out[-1]["L1"] = int(r["L"])
        out[-1]["sys1"] = r.get("sys")
        out[-1]["t1"] = int(r["t_us"])
    return out


def forced_windows(rows):
    wins = []
    cur = None
    for r in rows:
        gc = hexi(r.get("gc"))
        on = gc is not None and (gc & 0x204) != 0
        if on:
            if cur is None:
                cur = {"L0": int(r["L"]), "gc0": r.get("gc"), "tuples": {}, "speed0": fnum(r.get("speed")), "airbp0": fnum(r.get("airbp")), "rows": 0}
            t = (r.get("notch"), r.get("brake"), r.get("dnoch"), r.get("dbrake"), r.get("hardbrk"))
            cur["tuples"][t] = cur["tuples"].get(t, 0) + 1
            cur["rows"] += 1
            cur["L1"] = int(r["L"])
            cur["gc1"] = r.get("gc")
            cur["speed1"] = fnum(r.get("speed"))
            cur["airbp1"] = fnum(r.get("airbp"))
        elif cur is not None:
            wins.append(cur)
            cur = None
    if cur is not None:
        wins.append(cur)
    return wins


def pcm_changes(rows, cols):
    cols = [c for c in cols if rows and c in rows[0]]
    out = []
    prev = None
    for r in rows:
        k = tuple(r.get(c) for c in cols)
        if k != prev:
            out.append((int(r["L"]), r.get("sys"), dict(zip(cols, k))))
            prev = k
    return cols, out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("timeline")
    ap.add_argument("--label", default="")
    ap.add_argument("--json", default="")
    ap.add_argument("--pcm-max", type=int, default=60)
    a = ap.parse_args()
    rows = load(a.timeline)
    print("== %s: %d rows, columns %d" % (a.label or a.timeline, len(rows), len(rows[0]) if rows else 0))
    segs = segments(rows)
    print("-- segments (gc, mmm, sMode): L0..L1, sys0..sys1, rows, wall s, ticks/s")
    for s in segs:
        wall = (s["t1"] - s["t0"]) / 1e6
        tps = (s["rows"] / wall) if wall > 0 else 0.0
        if s["rows"] >= 30 or s["key"][0] in ("104", "5", "205", "4", "100"):
            print("   gc=%s mmm=%s sMode=%s  L %d..%d  sys %s..%s  rows %d  wall %.1f s  %.1f ticks/s" % (
                s["key"][0], s["key"][1], s["key"][2], s["L0"], s["L1"], s["sys0"], s["sys1"], s["rows"], wall, tps))
    wins = forced_windows(rows)
    print("-- windows with (gc & 0x204) != 0")
    for w in wins:
        print("   L %d..%d gc %s..%s rows %d  speed %s -> %s km/h  airbp %s -> %s" % (
            w["L0"], w["L1"], w["gc0"], w["gc1"], w["rows"], w["speed0"], w["speed1"], w["airbp0"], w["airbp1"]))
        for t, n in sorted(w["tuples"].items(), key=lambda kv: -kv[1])[:6]:
            print("      (notch,brake,dnoch,dbrake,hardbrk)=%s  rows %d" % (t, n))
    cols, ch = pcm_changes(rows, ["bgmend", "pcmflag", "pcmlist", "lastpcm", "lectst", "lectpcm", "lectman"])
    if cols:
        print("-- changes of %s (first %d)" % (cols, a.pcm_max))
        for L, sy, d in ch[:a.pcm_max]:
            print("   L %d sys %s %s" % (L, sy, d))
    if a.json:
        json.dump({"segments": segs, "windows": [{k: (v if k != "tuples" else {",".join(map(str, t)): n for t, n in v.items()}) for k, v in w.items()} for w in wins]}, open(a.json, "w"), indent=1)


if __name__ == "__main__":
    sys.exit(main())
