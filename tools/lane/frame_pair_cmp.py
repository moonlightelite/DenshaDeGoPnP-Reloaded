#!/usr/bin/env python3
"""pair_cmp.py ORIG IMPL [OUT_SBS.png]  full-frame and per-region MAE of an original / impl frame pair, optional side-by-side + heat.
Regions: the scene (everything), the panel area (the route map: x 400..1000, y 90..560 at 1280x720), the top and bottom letterbox bars."""
import sys
import numpy as np
from PIL import Image

o = Image.open(sys.argv[1]).convert("RGB")
i = Image.open(sys.argv[2]).convert("RGB")
assert o.size == i.size, (o.size, i.size)
O = np.asarray(o).astype(np.int16)
I = np.asarray(i).astype(np.int16)
d = np.abs(O - I).mean(axis=2)
regions = {"full": (0, 0, 1280, 720), "panel": (400, 100, 1010, 560), "bar_top": (0, 0, 1280, 120), "bar_bottom": (0, 600, 1280, 720)}
parts = []
for k, (x0, y0, x1, y1) in regions.items():
    r = d[y0:y1, x0:x1]
    parts.append("%s MAE %.3f (n>16 %d)" % (k, r.mean(), int((r > 16).sum())))
print(sys.argv[1].split("/")[-1], "vs", sys.argv[2].split("/")[-1], "|", " | ".join(parts))
if len(sys.argv) > 3:
    heat = Image.fromarray(np.clip(d * 4, 0, 255).astype(np.uint8)).convert("RGB")
    w, h = o.size
    s = Image.new("RGB", (w // 2 * 3, h // 2))
    s.paste(o.resize((w // 2, h // 2)), (0, 0))
    s.paste(i.resize((w // 2, h // 2)), (w // 2, 0))
    s.paste(heat.resize((w // 2, h // 2)), (w, 0))
    s.save(sys.argv[3])
