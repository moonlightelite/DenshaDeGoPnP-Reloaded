#!/usr/bin/env python3
"""pairs_sprdump_cmp.py - per-tick RECORD comparison of the ORIGINAL's sequence stops with the PORT's own sprite records (`[sprdump]` lines of DGF_SPR_DUMP=<a>-<b>, Windows lane, no GL recorder)
for stops that are paired with port swaps by an explicit pairing (tools/lane/seq_pause_pair.py --out PAIRS.json: {tag: port swap}; pause, game over, continue prompt).

    pairs_sprdump_cmp.py --orig-snaps RUN/snap --console CONSOLE --pairs PAIRS.json [--prefix go_] [--tag-lo A --tag-hi B] [--pos-tol 0.05] [--alpha-tol 0.003] [--list] [--textured-only]

The port record of a stop is the `[sprdump]` set of the swap the pairing gives (the swap a sim frame is built in, the same one the [pause] / [gmover] line carries). Records are paired by nearest bounding box
(seq_sprdump_cmp.pair); per tick: records of both sides, pairs that move more than pos-tol px or differ in alpha by more than alpha-tol, unpaired records. --textured-only drops the flat fills (a box
under every sprite goes through the prim path and is not in the sprite dump). Prints one table row per tick and a summary; --list prints every difference.
"""
import argparse
import collections
import json
import os
import re
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, ".."))
import draw_stream_diff_2d as D  # noqa: E402
import gldt_report as R  # noqa: E402
import seq_sprdump_cmp as S  # noqa: E402


def orig_records(snap_dir, tag):
    fr = sorted(int(f[3:].split(".")[0]) for f in os.listdir(os.path.join(snap_dir, tag)) if f.startswith("fr_") and (f.endswith(".jsonl") or f.endswith(".jsonl.gz")))
    if not fr:
        return None
    n = fr[-1]
    A = D.load_records(R.load(os.path.join(snap_dir, tag), n), True)
    out = []
    for i in range(A.n):
        if A.cls[i] == "offscreen" or A.vis[i] <= 0 and A.cls[i] != "fade/flat-full":
            pass
        bb = A.bbox[i]
        key = "flat" if A.tkey[i] in ("-", "1x1") else str(A.tkey[i]).replace("tex ", "")
        out.append(dict(i=i, key=key, box=np.array([bb[0], bb[1], bb[2], bb[3]]), col=np.array([A.rgb[i][0][0], A.rgb[i][0][1], A.rgb[i][0][2], A.amean[i]]), add=int(A.add[i]), cls=str(A.cls[i]), vis=float(A.vis[i])))
    return out


def pair_by_size(orec, prec, size_tol=0.6):
    """pair records whose boxes have the same size (+- size_tol px: the same sprite, whatever its texture page / source cut) by the nearest box centre; for animated sequences (the station-result popups) the
    nearest-box pairing of seq_sprdump_cmp.pair mis-pairs moving sprites; returns (pairs [(oi, pi, max corner distance)], orig_only, port_only)"""
    cand = []
    for oi, o in enumerate(orec):
        ow, oh = o["box"][2] - o["box"][0], o["box"][3] - o["box"][1]
        for pi, p in enumerate(prec):
            if (o["key"] == "flat") != (p["key"] == "1x1"):
                continue
            pw, ph = p["box"][2] - p["box"][0], p["box"][3] - p["box"][1]
            if abs(ow - pw) > size_tol or abs(oh - ph) > size_tol:
                continue
            cand.append((float(np.abs(o["box"] - p["box"]).max()), oi, pi))
    cand.sort()
    uo, up, pairs = set(), set(), []
    for d, oi, pi in cand:
        if oi in uo or pi in up:
            continue
        uo.add(oi); up.add(pi)
        pairs.append((oi, pi, d))
    return pairs, [i for i in range(len(orec)) if i not in uo], [i for i in range(len(prec)) if i not in up]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--orig-snaps", required=True)
    ap.add_argument("--console", required=True)
    ap.add_argument("--pairs", required=True)
    ap.add_argument("--prefix", default="")
    ap.add_argument("--tag-lo", type=int, default=-10 ** 9)
    ap.add_argument("--tag-hi", type=int, default=10 ** 9)
    ap.add_argument("--pos-tol", type=float, default=0.05)
    ap.add_argument("--alpha-tol", type=float, default=0.003)
    ap.add_argument("--list", action="store_true")
    ap.add_argument("--textured-only", action="store_true")
    ap.add_argument("--size-pair", action="store_true", help="pair by box size then nearest box (animated sequences) instead of the nearest box alone")
    ap.add_argument("--visible-only", action="store_true", help="ignore the records (both sides) whose box lies outside the 1280 x 720 screen")
    a = ap.parse_args()
    seq, spr = S.parse_console(a.console)
    pairs = json.load(open(a.pairs))
    rows = []
    for tag, sw in pairs.items():
        m = re.match(re.escape(a.prefix) + r"([a-z]+_)?(\d+)$", tag)
        if not tag.startswith(a.prefix) or not m:
            continue
        n = int(m.group(2))
        if not (a.tag_lo <= n <= a.tag_hi):
            continue
        rows.append((tag, n, int(sw)))
    rows.sort(key=lambda r: (re.sub(r"[0-9]+$", "", r[0]), r[1]))
    print("| tag | swap | orig | port | pairs | moved > %.2f px | alpha > %.3f | orig-only | port-only |" % (a.pos_tol, a.alpha_tol))
    print("|---|---:|---:|---:|---:|---:|---:|---:|---:|")
    tot = collections.Counter()
    exact_ticks = 0
    nticks = 0
    for tag, n, sw in rows:
        if sw not in spr:
            continue
        orec = orig_records(a.orig_snaps, tag)
        if orec is None:
            continue
        prec = spr[sw]
        if a.textured_only:
            orec = [r for r in orec if r["key"] != "flat"]
            prec = [r for r in prec if r["key"] != "1x1"]
        if a.visible_only:
            orec = [r for r in orec if r["box"][2] > 0 and r["box"][0] < 1280 and r["box"][3] > 0 and r["box"][1] < 720]
            prec = [r for r in prec if r["box"][2] > 0 and r["box"][0] < 1280 and r["box"][3] > 0 and r["box"][1] < 720]
        pr, oo, po = pair_by_size(orec, prec) if a.size_pair else S.pair(orec, prec)
        moved = [(oi, pi, d) for oi, pi, d in pr if d > a.pos_tol]
        adiff = [(oi, pi) for oi, pi, d in pr if abs(orec[oi]["col"][3] - prec[pi]["col"][3]) > a.alpha_tol]
        nticks += 1
        ok = not moved and not adiff and not oo and not po
        exact_ticks += ok
        tot.update(orig=len(orec), port=len(prec), pairs=len(pr), moved=len(moved), alpha=len(adiff), oo=len(oo), po=len(po))
        print("| %s | %d | %d | %d | %d | %d | %d | %d | %d |" % (tag, sw, len(orec), len(prec), len(pr), len(moved), len(adiff), len(oo), len(po)))
        if a.list and not ok:
            for oi, pi, d in moved:
                print("    moved %.3f px: orig %s box=%s port %s box=%s" % (d, orec[oi]["key"], np.round(orec[oi]["box"], 1), prec[pi]["key"], np.round(prec[pi]["box"], 1)))
            for oi, pi in adiff:
                print("    alpha orig %.4f port %.4f: %s box=%s" % (orec[oi]["col"][3], prec[pi]["col"][3], orec[oi]["key"], np.round(orec[oi]["box"], 1)))
            for oi in oo:
                print("    orig-only %s %s vis=%.0f box=%s a=%.3f" % (orec[oi]["cls"], orec[oi]["key"], orec[oi]["vis"], np.round(orec[oi]["box"], 1), orec[oi]["col"][3]))
            for pi in po:
                print("    port-only %s box=%s a=%.3f" % (prec[pi]["key"], np.round(prec[pi]["box"], 1), prec[pi]["col"][3]))
    print("\nticks %d, fully exact %d; totals %s" % (nticks, exact_ticks, dict(tot)))


if __name__ == "__main__":
    main()
