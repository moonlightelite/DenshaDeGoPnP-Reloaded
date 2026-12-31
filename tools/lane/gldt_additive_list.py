#!/usr/bin/env python3
"""gldt_additive_list.py DIR [FRAME] : the additive (blend dst = ONE) draws of a gldraw_trace.c capture with their screen bbox, texture and colour
uniforms (the sun flare of a frame: the ghost sprites, the flare billboards, the veil), one row per draw, so an original and an implementation
trace of the same frame can be laid side by side (route audit, Tokaido / Osaka).
"""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import gldt_report as R  # noqa: E402


def main():
    cap = R.load(sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else None)
    print("frame %d: %d draws" % (cap.frame, len(cap.draws)))
    for i, d in enumerate(cap.draws):
        bl = d.get("blend") or [0] * 6
        if not (d.get("en", {}).get("blend") and bl[1] == 1):
            continue
        t0 = next((t for t in d.get("tex", []) if t.get("u") == 0), None)
        try:
            bb = cap.bbox(d)
        except Exception:
            bb = None
        uni = d.get("uni") or {}
        col = uni.get("uColor", {}).get("v") if isinstance(uni.get("uColor"), dict) else None
        print("%3d %-12s prog %-3s cnt %-4d bbox %s tex %s colour %s" % (
            i, d.get("call"), d.get("prog"), d.get("count", 0),
            ("[%.1f,%.1f,%.1f,%.1f]" % tuple(bb)) if bb else "-",
            ("%dx%d id%d" % (t0["w"], t0["h"], t0["id"])) if t0 else "-",
            ("(%.3f,%.3f,%.3f,%.3f)" % tuple(col[:4])) if col else "-"))


if __name__ == "__main__":
    main()
