#!/usr/bin/env python3
"""multi_marks.py CAPS.jsonl [CAPS2.jsonl ...] [--kinds mid,freeze,stop] [--min M] [--max M]

Prints `MARKS=<m1,m2,...> ROTYS=<r1,r2,...>` for tools/lane/impl_route_multi.sh: the marker metres (p_marker) of the captures of the original run(s)
(orig_route_multi.sh captures.jsonl, kinds mid / freeze / stop, not the leg starts) sorted ascending, with each capture's cloud phase (BgRend()::roty).
Captures of several runs of the same diagram are merged; marks closer than 0.5 m keep the first.
"""
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import sway_from_caps as sw  # noqa: E402
import riltrain_dump as rt  # noqa: E402


def main():
    files = [a for a in sys.argv[1:] if not a.startswith("--") and not a.replace(".", "").isdigit()]
    kinds = {"mid", "freeze", "stop"}
    lo, hi = -1e9, 1e9
    if "--kinds" in sys.argv:
        kinds = set(sys.argv[sys.argv.index("--kinds") + 1].split(","))
        files = [f for f in files if f != sys.argv[sys.argv.index("--kinds") + 1]]
    if "--min" in sys.argv:
        lo = float(sys.argv[sys.argv.index("--min") + 1]); files = [f for f in files if f != sys.argv[sys.argv.index("--min") + 1]]
    if "--max" in sys.argv:
        hi = float(sys.argv[sys.argv.index("--max") + 1]); files = [f for f in files if f != sys.argv[sys.argv.index("--max") + 1]]
    rows = []
    for f in files:
        for line in open(f):
            r = json.loads(line)
            if r["kind"] in kinds and lo <= r["p_marker"] <= hi:
                x, y, _ = sw.sway_xy(r) if "sway" in r else (0.0, 0.0, None)
                rows.append((r["p_marker"], r["pre"].get("roty", 0.0), x, y, rt.pins(r)))
    rows.sort()
    out = []
    for p, ry, x, y, tp in rows:
        if out and abs(p - out[-1][0]) < 0.5:
            continue
        out.append((p, ry, x, y, tp))
    print("MARKS=%s ROTYS=%s SWAYS=%s TRAINPINS=%s" % (",".join("%.3f" % p for p, _, _, _, _ in out), ",".join("%.6f" % ry for _, ry, _, _, _ in out),
                                                     ",".join("%.5f,%.5f" % (x, y) for _, _, x, y, _ in out), ";".join(tp for _, _, _, _, tp in out)))


if __name__ == "__main__":
    main()
