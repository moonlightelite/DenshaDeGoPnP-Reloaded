#!/usr/bin/env python3
"""category_report.py MANIFEST.tsv [--out table.md] : error mass of a set of frame pairs split by cause (route audit 2026-10-21).

MANIFEST lines (tab separated): NAME  ORIG.png  IMPL.png  MASK.json|-   (MASK.json = {"name": [x0, y0, x1, y1]} rectangles; the key decides the
category: train* = other train (time phase), popup*/banner*/horn*/topleft* = HUD overlay state, anything else = other masked region).
For every pair the full-frame error D = mean |orig - impl| over RGB is split over disjoint categories, in this priority:
  hud_phase (clock, chain counter, passenger meter) > hud_state (dial, limit text, stop box, G bar, navi strip, badges, lamp / teitsu panels, popups,
  banner, horn icon, top-left penalty text) > train (other train rectangles) > sky (flood-filled smooth sky of the original, 4 px ring) > scene.
Prints the mass share per category and its mean error, per pair and averaged over the pairs: the share is the pixel impact of the cause.
"""
import json
import sys

import numpy as np
from PIL import Image

import os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import route_audit as ra  # noqa: E402

CATS = ["hud_phase", "hud_state", "train", "sky", "scene"]
# the HUD split into the elements the audit table names (disjoint boxes inside the phase block and the state boxes)
HUD_PARTS = {"chain/speed digits": (1085, 0, 1280, 100), "passenger meter": (880, 95, 1240, 142), "Arr/Now clocks": (870, 142, 1280, 215),
             "dial (notch/brake gauge)": (0, 440, 295, 665), "limit label": (0, 395, 215, 447), "stop box": (285, 540, 575, 660),
             "G bar": (0, 655, 450, 720), "navi strip": (1075, 230, 1245, 550), "ATC/limit badges": (1030, 545, 1250, 700),
             "lamp panel": (45, 140, 200, 290), "teitsu panel": (0, 85, 335, 300)}


def split(o, i, mask):
    H, W = o.shape[:2]
    D = np.abs(o.astype(int) - i.astype(int)).mean(axis=2)
    cat = np.full((H, W), 4, np.int8)                      # scene
    cat[ra.sky_mask(o)] = 3
    for k, (x0, y0, x1, y1) in mask.items():
        if k.startswith("train"):
            cat[y0:y1, x0:x1] = 2
    for k, (x0, y0, x1, y1) in mask.items():
        if not k.startswith("train"):
            cat[y0:y1, x0:x1] = 1
    for x0, y0, x1, y1 in ra.HUD_BOXES.values():
        cat[y0:y1, x0:x1] = 1
    for x0, y0, x1, y1 in ra.PHASE_HUD.values():
        cat[y0:y1, x0:x1] = 0
    out = []
    for c in range(5):
        m = cat == c
        out.append((float(D[m].sum()), int(m.sum()), float(D[m].mean()) if m.any() else 0.0))
    return out, float(D.sum())


def main():
    rows = [l.rstrip("\n").split("\t") for l in open(sys.argv[1]) if l.strip() and not l.startswith("#")]
    parts_tot = {k: 0.0 for k in HUD_PARTS}; parts_tot["popups/icons (named masks)"] = 0.0; grand = 0.0
    print("%-22s %8s  " % ("pair", "fullMAE") + "  ".join("%-17s" % c for c in CATS))
    shares = []
    for name, op, ip, mp in rows:
        o = np.asarray(Image.open(op).convert("RGB")); i = np.asarray(Image.open(ip).convert("RGB"))
        mask = json.load(open(mp)) if mp != "-" else {}
        res, total = split(o, i, mask)
        sh = [r[0] / total for r in res]
        shares.append(sh)
        D = np.abs(o.astype(int) - i.astype(int)).mean(axis=2)
        grand += D.sum()
        used = np.zeros(D.shape, bool)
        for k, (x0, y0, x1, y1) in HUD_PARTS.items():
            m = np.zeros(D.shape, bool); m[y0:y1, x0:x1] = True; m &= ~used; used |= m
            parts_tot[k] += D[m].sum()
        pm = np.zeros(D.shape, bool)
        for k, (x0, y0, x1, y1) in mask.items():
            if not k.startswith("train"):
                pm[y0:y1, x0:x1] = True
        pm &= ~used
        parts_tot["popups/icons (named masks)"] += D[pm].sum()
        print("%-22s %8.2f  " % (name, total / (o.shape[0] * o.shape[1])) + "  ".join("%5.1f%% (mean %5.1f)" % (100 * s, r[2]) for s, r in zip(sh, res)))
    sh = np.mean(shares, axis=0)
    print("%-22s %8s  " % ("MEAN SHARE", "") + "  ".join("%5.1f%%            " % (100 * s) for s in sh))
    print("\nHUD elements, share of the summed full-frame error mass of all pairs:")
    for k, v in sorted(parts_tot.items(), key=lambda kv: -kv[1]):
        print("  %-30s %5.1f%%" % (k, 100 * v / grand))


if __name__ == "__main__":
    main()
