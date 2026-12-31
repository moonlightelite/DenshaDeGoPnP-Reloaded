#!/usr/bin/env python3
"""sheet helper: intro_sheet.py [--lag L] ORIG_RUN_DIR IMPL_DIR IMPL_LOG OUT.png W... : the original's thumbnail (left) and the implementation's (right) for each sWait."""
import os
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import intro_shots_bywait as sb  # noqa: E402

args = sys.argv[1:]
lag = 0
if "--lag" in args:
    k = args.index("--lag")
    lag = int(args[k + 1])
    del args[k:k + 2]
run, impl_dir, log, out = args[0:4]
ws = [int(x) for x in args[4:]]
shots = sb.orig_shots(run)
impl = sb.impl_by_wait(impl_dir, log)
cols = 2
tiles = []
for w in ws:
    if w in shots and (w - lag) in impl:
        a = sb.read_ppm(shots[w][0]).astype(np.uint8)
        b = sb.read_ppm(impl[w - lag]).astype(np.uint8)
        d = np.abs(a.astype(int) - b.astype(int)).clip(0, 255).astype(np.uint8) * 4
        t = np.concatenate([a, b, d], axis=1)
        im = Image.fromarray(t)
        tiles.append(im)
        print(w)
rows = len(tiles)
sheet = Image.new("RGB", (480 * cols, 90 * ((rows + cols - 1) // cols)))
for i, t in enumerate(tiles):
    sheet.paste(t, ((i % cols) * 480, (i // cols) * 90))
sheet.save(out)
