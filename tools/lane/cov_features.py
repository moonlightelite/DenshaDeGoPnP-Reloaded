#!/usr/bin/env python3
"""cov_features.py - the feature catalogue of a diagram from the port's `DGF_EVENT_DUMP` lines (coverage census 2026-11-12).

    cov_features.py CONSOLE.txt [--freeze] [--max-m M]

CONSOLE.txt is the console of a sim-only port run with DGF_EVENT_DUMP=1 (`[evdump] leg start ...` followed by one `[evdump] N pos=P type=0xT sec=S` line per event of the
diagram's normalized event list; P is the CUMULATIVE marker metre of the whole diagram, the same metre the original driver's FREEZE list uses, because the original re-seats
runDist = 0 at every served stop: cumulative metre = S_leg + runDist).

Event types (src/gamelogic/event_system.h): 0x15 station marker, 0xb6 / 0xb7 roof (tunnel) band entry / exit (controlRoofEvent: OnTrainLight / OffTrainLight, rain off),
0x83 / 0x84 level crossing (controlFumikiriEvent: the bell), 0x82 ... see the header. The roof pairs are matched in position order.
With --freeze the script proposes freeze metres (before an entry, inside a long span, after an exit, before a crossing, before a station) as a comma list for FRZ_OVR.
"""
import argparse
import re
import sys

ROOF_IN, ROOF_OUT = 0xb6, 0xb7
FUMIKIRI = (0x83, 0x84)
STATION = 0x15


def load(path):
    ev = []
    for ln in open(path, errors="replace"):
        m = re.match(r"\[evdump\] (\d+) pos=([-\d.]+) type=0x([0-9a-f]+) sec=(-?\d+)", ln)
        if m:
            ev.append((float(m.group(2)), int(m.group(3), 16), int(m.group(1))))
    ev.sort()
    return ev


def roof_spans(ev):
    spans, open_ = [], None
    for p, t, _ in ev:
        if t == ROOF_IN:
            if open_ is None:
                open_ = p
        elif t == ROOF_OUT:
            if open_ is not None:
                spans.append((open_, p))
                open_ = None
    return spans


def catalogue(path, max_m=None):
    ev = load(path)
    if max_m is not None:
        ev = [e for e in ev if e[0] <= max_m]
    st = [p for p, t, _ in ev if t == STATION and p >= 0]
    spans = roof_spans(ev)
    cross = [(p, t) for p, t, _ in ev if t in FUMIKIRI]
    return {"stations": st, "roofs": spans, "crossings": cross, "n": len(ev)}


def leg_of(st, m):
    k = -1
    for i, s in enumerate(st):
        if s <= m:
            k = i
    return k


def propose(cat, lo, hi, min_roof=0.0, before=40.0):
    """freeze metres in (lo, hi): before each roof entry, inside the long ones, after the exit of the long ones, before crossings, 30 m before a station marker (the passing / stopping platform)."""
    out = []
    for a, b in cat["roofs"]:
        if b - a < min_roof or not (lo < a - before and a < hi):
            continue
        out.append((a - before, "before roof %.0f-%.0f (%.0f m)" % (a, b, b - a)))
        if b - a >= 40:
            out.append((a + (b - a) * 0.5, "inside roof %.0f-%.0f" % (a, b)))
        if b - a >= 100:
            out.append((b + 25.0, "after roof exit %.0f" % b))
    for p, t in cat["crossings"]:
        if lo < p - before < hi:
            out.append((p - before, "before crossing %.0f (0x%x)" % (p, t)))
    for s in cat["stations"]:
        if lo < s - 40 < hi:
            out.append((s - 40, "before station marker %.0f" % s))
    return sorted(out)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("console")
    ap.add_argument("--freeze", action="store_true")
    ap.add_argument("--max-m", type=float, default=None)
    ap.add_argument("--lo", type=float, default=0.0)
    ap.add_argument("--hi", type=float, default=1e9)
    ap.add_argument("--min-roof", type=float, default=0.0)
    a = ap.parse_args()
    cat = catalogue(a.console, a.max_m)
    st = cat["stations"]
    print("events %d, stations %d: %s" % (cat["n"], len(st), " ".join("%.0f" % s for s in st[:40])))
    print("roof spans (%d): %s" % (len(cat["roofs"]), ", ".join("%.0f-%.0f(%.0f)" % (x, y, y - x) for x, y in cat["roofs"])))
    print("crossings (%d): %s" % (len(cat["crossings"]), ", ".join("%.0f:0x%x" % c for c in cat["crossings"])))
    if a.freeze:
        for m, why in propose(cat, a.lo, a.hi, a.min_roof):
            print("  %8.1f  leg %d  %s" % (m, leg_of(st, m), why))


if __name__ == "__main__":
    main()
