#!/usr/bin/env python3
"""score_scan.py ORIG.png DIR [PATTERN]: trimmed scene error of every port frame DIR/<name>.(ppm|png) against ORIG (fit_position.py's score)."""
import glob
import os
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, "/code/densha_de_go_reimplementation/.claude/worktrees/agent-a19dd7c699a7b1a6f/tools/lane")
import fit_offset as fo  # noqa: E402
import route_audit as ra  # noqa: E402

orig = np.asarray(Image.open(sys.argv[1]).convert("RGB"))
d = sys.argv[2]
keep = ~ra.sky_mask(orig)
for x0, y0, x1, y1 in list(ra.PHASE_HUD.values()) + list(ra.HUD_BOXES.values()):
    keep[y0:y1, x0:x1] = False
rows = []
for f in sorted(glob.glob(os.path.join(d, "*.ppm")) + glob.glob(os.path.join(d, "*.png"))):
    im = np.asarray(Image.open(f).convert("RGB"))
    e = np.sort(fo.block_errors(orig, im, keep))
    k = max(1, int(len(e) * 0.6))
    rows.append((os.path.basename(f), float(e[:k].mean()), float(np.abs(orig.astype(int) - im.astype(int))[keep].mean())))
for n, t, m in rows:
    print("%-14s trimmed %.3f  masked MAE %.3f" % (n, t, m))
