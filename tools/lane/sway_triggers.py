#!/usr/bin/env python3
"""sway_triggers.py TIMELINE.csv [--first-cnt-tick]  : the cab-sway triggers of ONE original run, as the DGF_SWAY_TRIGGER_CNT pin for the port (src/gamelogic/sway_pin.h).

TIMELINE.csv is the frame gate's per-logic-frame record (tools/lane/stop_gate.c `timeline 1`) built with the camera words of tools/lane/cam_words.h (amp2 = trainsway osc C
amplitude 0x6d55c0, ph2 = its phase 0x6d55c8) AND the startMapFunc words of the default set (sCnt = startMapFunc::cnt 0x6d7970, sMode 0x6d7978). A snapshot is taken after the tick's
update, so the tick in which startMapFunc case 3 calls set_cantrange (amp2 = 0x3e051eb8 = 0.13, out2 = ph2 = 0) and GameViewProc steps osc C once shows amp2 = 0.13 with ph2 = 100.
(ph2 = 100 with a smaller amp2 is the first tick of a later period; it is not a trigger.)  The sCnt of that row is the value DGF_SWAY_TRIGGER_CNT takes: the port compares it with
its startMapFunc::cnt at the trigger site (after the tick's cnt update, like the snapshot).

Prints one line per trigger (logic frame L, sCnt, sMode, the oscillator's out2) and the pin word.  Rows whose sMode is not 3 are reported (the pin covers case 3 only).
"""
import csv
import sys


def num(x):
    try:
        return float(x)
    except ValueError:
        return float(int(x, 16))


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    rows = list(csv.DictReader(open(sys.argv[1])))
    need = ("amp2", "ph2", "sCnt")
    miss = [k for k in need if k not in rows[0]]
    if miss:
        print("missing column(s) %s (have %s ...)" % (miss, list(rows[0])[:12]))
        return 1
    trig = []
    for r in rows:
        a, p = num(r["amp2"]), num(r["ph2"])
        if p == 100 and abs(a - 0.13) < 1e-6:
            trig.append(r)
    cnts = []
    for r in trig:
        mode = r.get("sMode", "?")
        print("trigger: L=%s sCnt=%s sMode=%s out2=%s ph2=%s%s" % (r["L"], r["sCnt"], mode, r.get("out2", "?"), r["ph2"], "" if mode in ("3", "?") else "  (NOT case 3: not pinnable)"))
        if mode in ("3", "?"):
            cnts.append(int(num(r["sCnt"])))
    print("DGF_SWAY_TRIGGER_CNT=%s" % ",".join(str(c) for c in cnts))
    return 0


if __name__ == "__main__":
    sys.exit(main())
