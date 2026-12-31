#!/usr/bin/env python3
"""start_scene_cmp.py OUTDIR [ORIG_DIR] : the verdicts of tools/lane/start_scene_check.sh.

For every OUTDIR/sL_R/f.ppm (the implementation start frame at swap 150 of -autostart=L:R): the scene area's mean luma and standard deviation (a frame whose
3D scene is missing is one flat colour behind the HUD: std < 8), the rain streak leak (a count of pixels of exactly (230, 237, 245) = the streak colour 0.9 0.93 0.96 of the
rain pass in gl_renderer.h; before 1a2b112e the Yamanote 2 start drew the stop box's 'm' glyph cell as a 1990 pixel opaque pale rectangle of it, a clean frame has
none: verdict STREAK from 200 pixels), and, when ORIG_DIR holds the original's start frame of the same diagram (Yamanote row R of
line 0 = ydR.png, line 1 / 2 / 3 row R = sc_L{L}R{R}.png), the scene MAE against it with the HUD masked out. Exit 1 on a blank frame or a MAE above MAE_MAX."""
import glob
import os
import sys
import numpy as np
from PIL import Image

OUT = sys.argv[1]
ORIG = sys.argv[2] if len(sys.argv) > 2 else "/code/lane_wt/audit_scratch/orig_starts"
MAE_MAX = float(os.environ.get("MAE_MAX", "14"))
# the HUD boxes (cmp_starts.py of the route audit): clock panel, arrival / now rows, navi strip, dial, lamps, limit label, G bar, badges ...
BOXES = [(1085, 0, 1280, 100), (880, 95, 1240, 142), (870, 142, 1280, 215), (0, 440, 295, 665), (0, 395, 215, 447), (285, 540, 575, 660),
         (0, 655, 450, 720), (1075, 230, 1245, 550), (1030, 545, 1250, 700), (45, 140, 200, 290), (0, 85, 335, 300)]
mask = np.ones((720, 1280), bool)
for x0, y0, x1, y1 in BOXES:
    mask[y0:y1, x0:x1] = False


def orig_name(L, R):
    return "yd%s.png" % R if L == "0" else "sc_L%sR%s.png" % (L, R)


bad = 0
print("%-8s %-9s %9s %8s %9s %8s  %s" % ("case", "verdict", "luma", "std", "scene MAE", "streakpx", "original frame"))
for d in sorted(glob.glob(os.path.join(OUT, "s*_*/f.ppm"))):
    name = os.path.basename(os.path.dirname(d))
    L, R = name[1:].split("_")
    f = np.asarray(Image.open(d).convert("RGB")).astype(float)
    roi = f[150:535, 340:870]   # the scene area free of the HUD boxes
    luma = roi @ np.array([0.299, 0.587, 0.114])
    verdict = "ok"
    if luma.std() < 8.0:
        verdict = "BLANK"
        bad += 1
    streak = int(((f[:, :, 0] == 230) & (f[:, :, 1] == 237) & (f[:, :, 2] == 245)).sum())
    if streak >= 200 and verdict == "ok":
        verdict = "STREAK"
        bad += 1
    mae = ""
    op = os.path.join(ORIG, orig_name(L, R))
    note = "-"
    if os.path.exists(op):
        o = np.asarray(Image.open(op).convert("RGB")).astype(float)
        e = np.abs(o - f).mean(axis=2)[mask].mean()
        mae = "%.2f" % e
        note = os.path.basename(op)
        if e > MAE_MAX and verdict == "ok":
            verdict = "MAE"
            bad += 1
    print("%-8s %-9s %9.1f %8.1f %9s %8d  %s" % (name, verdict, luma.mean(), luma.std(), mae, streak, note))
sys.exit(1 if bad else 0)
