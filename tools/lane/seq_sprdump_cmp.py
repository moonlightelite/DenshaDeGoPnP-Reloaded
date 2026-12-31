#!/usr/bin/env python3
"""seq_sprdump_cmp.py - per-tick RECORD comparison of the ORIGINAL's sequence stops (tools/lane/orig_gldt_seq.sh: snap/<tag>/ 2D draw records) with the PORT's own sprite records
(`[sprdump]` lines of DGF_SPR_DUMP=<a>-<b>, src/render/gl_renderer.h) from a plain console log: no GL recorder, so it runs on the Windows lane.

    seq_sprdump_cmp.py --orig-snaps DIR --console CONSOLE [--prefix p1_] [--ev-lo A --ev-hi B] [--ev-to-f 2] [--pos-tol 0.05] [--alpha-tol 0.003] [--list]

The port record of original tick ev is the swap of sequence frame f = ev + ev-to-f (the `[seq] f=.. swap=..` lines, DGF_START_TRACE=1): the swap index is gSwapCount while the frame is
drawn. A swap shared by two sim frames holds the picture of the later one (reported as `shared`, the earlier tick has no picture of its own).
A record is paired by the nearest bounding box (ties: equal size key; the original's key is its texture size, the port's the source rectangle); per
tick: records on each side, pairs whose box moves more than pos-tol px or whose alpha differs by more than alpha-tol, unpaired records. --list prints every difference.
"""
import argparse
import collections
import os
import re
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, ".."))
import draw_stream_diff_2d as D  # noqa: E402
import gldt_report as R  # noqa: E402

SPR = re.compile(r"\[sprdump\] swap=(\d+) i=(\d+) src=(\d+)x(\d+) box=([-\d.]+),([-\d.]+),([-\d.]+),([-\d.]+) col=([-\d.]+),([-\d.]+),([-\d.]+),([-\d.]+) add=(\d) depth=([-\d.]+)")
SEQ = re.compile(r"\[seq\] f=(\d+) swap=(\d+)")


def parse_console(path):
    seq = {}
    spr = collections.defaultdict(list)
    for ln in open(path, errors="replace"):
        m = SEQ.search(ln)
        if m:
            seq[int(m.group(1))] = int(m.group(2))
            continue
        m = SPR.search(ln)
        if m:
            g = m.groups()
            spr[int(g[0])].append(dict(i=int(g[1]), key="%sx%s" % (g[2], g[3]), box=np.array([float(g[4]), float(g[5]), float(g[6]), float(g[7])]),
                                       col=np.array([float(g[8]), float(g[9]), float(g[10]), float(g[11])]), add=int(g[12]), depth=float(g[13])))
    return seq, spr


def pair(orec, prec, bytes_key=False):
    """greedy nearest-box pairing (the original's key is its TEXTURE size, the port's the source rectangle size: they differ for sprites cut out of a page, so the box decides; with
    bytes_key=True the size keys must also be equal); returns (pairs, orig_only, port_only)"""
    pairs, oo = [], []
    free = {i: p for i, p in enumerate(prec)}
    cand = []
    for oi, o in enumerate(orec):
        for pi, p in free.items():
            if (o["key"] == "flat") != (p["key"] == "1x1"):      # the original's untextured fills ('-') are the port's 1x1 white texture: never pair a fill with a textured sprite
                continue
            if not bytes_key or p["key"] == o["key"]:
                cand.append((float(np.abs(o["box"] - p["box"]).max()) + (0.0 if p["key"] == o["key"] else 1e-3), oi, pi))
    cand.sort()
    uo, up = set(), set()
    for d, oi, pi in cand:
        if oi in uo or pi in up:
            continue
        uo.add(oi); up.add(pi)
        pairs.append((oi, pi, d))
    oo = [oi for oi in range(len(orec)) if oi not in uo]
    po = [pi for pi in range(len(prec)) if pi not in up]
    return pairs, oo, po


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--orig-snaps", required=True)
    ap.add_argument("--console", required=True)
    ap.add_argument("--prefix", default="p1_")
    ap.add_argument("--ev-lo", type=int, default=0)
    ap.add_argument("--ev-hi", type=int, default=10 ** 9)
    ap.add_argument("--ev-to-f", type=int, default=2)
    ap.add_argument("--stops", default=None, help="stops.jsonl of the original run: with --frame-off the sequence frame of a tag is its logic frame + frame-off (phases whose ev base differs, e.g. p2_)")
    ap.add_argument("--frame-off", type=int, default=-3616)
    ap.add_argument("--pos-tol", type=float, default=0.05)
    ap.add_argument("--alpha-tol", type=float, default=0.003)
    ap.add_argument("--list", action="store_true")
    ap.add_argument("--min-box", type=float, default=0.0, help="ignore records with an area below this (px^2)")
    a = ap.parse_args()
    seq, spr = parse_console(a.console)
    tags = []
    for t in os.listdir(a.orig_snaps):
        m = re.match(re.escape(a.prefix) + r"(\d+)$", t)
        if m and a.ev_lo <= int(m.group(1)) <= a.ev_hi:
            tags.append((int(m.group(1)), t))
    tags.sort()
    fofl = {}
    if a.stops:
        import json
        for ln in open(a.stops):
            r = json.loads(ln)
            fofl[r["tag"]] = int(r["frame"]) + a.frame_off
    tot = collections.Counter()
    perkey = collections.defaultdict(collections.Counter)
    print("| ev | f | swap | orig | port | pairs | moved > %.2f px | alpha > %.3f | orig-only | port-only |" % (a.pos_tol, a.alpha_tol))
    print("|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|")
    for ev, t in tags:
        f = fofl[t] if a.stops and t in fofl else ev + a.ev_to_f
        if f not in seq:
            continue
        sw = seq[f]
        shared = (f + 1 in seq and seq[f + 1] == sw)
        if sw not in spr:
            continue
        if shared:
            print("| %d | %d | %d | (shared swap with f+1: the picture is f+1's) |" % (ev, f, sw))
            continue
        d0 = os.path.join(a.orig_snaps, t)
        fr = D.frames_of(d0)
        if not fr:
            continue
        A = D.load_records(R.load(d0, fr[-1]), True)
        orec = []
        for i in range(A.n):
            b = A.bbox[i]
            if (b[2] - b[0]) * (b[3] - b[1]) < a.min_box:
                continue
            orec.append(dict(key=str(A.tkey[i]), box=np.array(b, dtype=float), col=np.array([float(np.nanmean(A.rgb[i][:, 0])), float(np.nanmean(A.rgb[i][:, 1])), float(np.nanmean(A.rgb[i][:, 2])), float(A.amean[i])]),
                             add=int(A.add[i]), i=i))
        prec = [p for p in spr[sw] if (p["box"][2] - p["box"][0]) * (p["box"][3] - p["box"][1]) >= a.min_box]
        # records that are not sized as a rectangle of one texture (the flat fills: tkey '-') pair by box only: give both sides the same key
        for o in orec:
            if o["key"] == "-":
                o["key"] = "flat"
        pairs, oo, po = pair(orec, prec)
        moved = [(oi, pi, d) for oi, pi, d in pairs if d > a.pos_tol]
        adif = [(oi, pi, abs(orec[oi]["col"][3] - prec[pi]["col"][3])) for oi, pi, d in pairs if abs(orec[oi]["col"][3] - prec[pi]["col"][3]) > a.alpha_tol]
        print("| %d | %d | %d | %d | %d | %d | %d | %d | %d | %d |" % (ev, f, sw, len(orec), len(prec), len(pairs), len(moved), len(adif), len(oo), len(po)))
        for oi, pi, d in moved: perkey[orec[oi]["key"]]["moved"] += 1
        for oi, pi, d in adif: perkey[orec[oi]["key"]]["alpha"] += 1
        for oi in oo: perkey[orec[oi]["key"]]["oo"] += 1
        for pi in po: perkey[prec[pi]["key"]]["po"] += 1
        tot["ticks"] += 1; tot["orig"] += len(orec); tot["port"] += len(prec); tot["pairs"] += len(pairs); tot["moved"] += len(moved); tot["alpha"] += len(adif); tot["oo"] += len(oo); tot["po"] += len(po)
        if a.list:
            for oi, pi, d in moved:
                o, p = orec[oi], prec[pi]
                print("    moved   %-8s orig box %s  port box %s  d=%.3f  alpha %.3f / %.3f" % (o["key"], np.round(o["box"], 2).tolist(), np.round(p["box"], 2).tolist(), d, o["col"][3], p["col"][3]))
            for oi, pi, dd in adif:
                o, p = orec[oi], prec[pi]
                print("    alpha   %-8s box %s  alpha orig %.4f port %.4f  rgb orig %s port %s" % (o["key"], np.round(o["box"], 1).tolist(), o["col"][3], p["col"][3], np.round(o["col"][:3], 3).tolist(), np.round(p["col"][:3], 3).tolist()))
            for oi in oo:
                o = orec[oi]
                print("    orig-only %-8s box %s alpha %.4f" % (o["key"], np.round(o["box"], 1).tolist(), o["col"][3]))
            for pi in po:
                p = prec[pi]
                print("    port-only %-8s box %s alpha %.4f" % (p["key"], np.round(p["box"], 1).tolist(), p["col"][3]))
    print()
    print("per original size key (moved / alpha / orig-only / port-only):")
    for k, c in sorted(perkey.items(), key=lambda kv: -(kv[1]["moved"] + kv[1]["alpha"] + kv[1]["oo"] + kv[1]["po"])):
        if c["moved"] + c["alpha"] + c["oo"] + c["po"]:
            print("  %-10s %4d %4d %4d %4d" % (k, c["moved"], c["alpha"], c["oo"], c["po"]))
    print("totals over %d ticks: orig %d, port %d, pairs %d, moved %d, alpha %d, orig-only %d, port-only %d" % (tot["ticks"], tot["orig"], tot["port"], tot["pairs"], tot["moved"], tot["alpha"], tot["oo"], tot["po"]))


if __name__ == "__main__":
    main()
