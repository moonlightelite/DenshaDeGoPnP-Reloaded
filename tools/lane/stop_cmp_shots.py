#!/usr/bin/env python3
"""stop_cmp_shots.py KIND SHOT_DIR ORIG_RUN_DIR [OUT_PREFIX] [MASK_JSON]

Pixel comparison of an implementation's half-size shot series (DGF_SHOT_SWAPS_DIV=2, sw_<mark>.ppm, see stop_walk_trace.py) with the original's shots
of the same station-stop chain (ORIG_RUN_DIR/<tag>.png, 1280x720, box-downscaled by 2 with the filter of DGF_SHOT_SWAPS_DIV; ORIG_RUN_DIR/post/marks_<KIND>.json
pairs them). Per shot: MAE (0..255), the share of pixels off by more than 24 in any channel, and the MAE of three bands (half-size rows 0-120 top,
120-250 middle, 250-360 panel). MASK_JSON = {"rects": [[x0,y0,x1,y1,"why"], ...]} in half-size pixels: those rectangles are left out (the HUD clock,
the score counters: regions that differ by the time phase, not by the walk).
OUT_PREFIX "-" = no files. With OUT_PREFIX: <prefix>_metrics.csv and sheets <prefix>_sheet_NN.png (rows: original | implementation | |diff| x2, four shots a sheet)."""
import csv
import json
import os
import sys

import numpy as np
from PIL import Image

kind, shots, orig = sys.argv[1], sys.argv[2], sys.argv[3]
prefix = sys.argv[4] if len(sys.argv) > 4 and sys.argv[4] != '-' else None
mask_rects = json.load(open(sys.argv[5]))['rects'] if len(sys.argv) > 5 else []
marks = json.load(open(os.path.join(orig, 'post', 'marks_%s.json' % kind)))
MARK_OFFSET = int(os.environ.get('MARK_OFFSET', '0'))   # the swap of the judged frame of this build minus the one of the marks file (master's shorter departure: 288 - 1610)


def half(im):
    a = np.asarray(im.convert('RGB')).astype(np.uint32)
    h, w, _ = a.shape
    a = a[:h // 2 * 2, :w // 2 * 2]
    return ((a[0::2, 0::2] + a[1::2, 0::2] + a[0::2, 1::2] + a[1::2, 1::2]) // 4).astype(np.uint8)


rows, sheet = [], []
for m in marks:
    tag, ev, mark = m['tag'], m['ev'], m['mark']
    p = os.path.join(shots, 'sw_%05d.ppm' % (mark + MARK_OFFSET))
    po = os.path.join(orig, tag + '.png')
    if not (os.path.exists(p) and os.path.exists(po)):
        continue
    a = half(Image.open(po))
    b = np.asarray(Image.open(p).convert('RGB'))
    if a.shape != b.shape:
        continue
    keep = np.ones(a.shape[:2], bool)
    for x0, y0, x1, y1, *_ in mask_rects:
        keep[y0:y1, x0:x1] = False
    df = np.abs(a.astype(int) - b.astype(int))
    dm = df * keep[:, :, None]
    n = max(1, int(keep.sum()))
    reg = {}
    for name, (y0, y1) in dict(top=(0, 120), mid=(120, 250), panel=(250, 360)).items():
        k = keep[y0:y1]
        reg[name] = float((df[y0:y1] * k[:, :, None]).sum() / (3 * max(1, int(k.sum()))))
    rows.append(dict(tag=tag, ev=ev, mark=mark, mae=float(dm.sum() / (3 * n)), bad=float(((dm.max(axis=2) > 24) & keep).sum() / n), **reg))
    if prefix:
        sheet.append((tag, ev, a, b, df))
if prefix and rows:
    with open(prefix + '_metrics.csv', 'w', newline='') as f:
        w = csv.DictWriter(f, fieldnames=list(rows[0].keys()))
        w.writeheader()
        w.writerows(rows)
    per = 4
    for si in range(0, len(sheet), per):
        chunk = sheet[si:si + per]
        H, W, _ = chunk[0][2].shape
        img = np.zeros((H * len(chunk), W * 3, 3), np.uint8)
        for i, (tag, ev, a, b, df) in enumerate(chunk):
            img[i * H:(i + 1) * H, 0:W] = a
            img[i * H:(i + 1) * H, W:2 * W] = b
            img[i * H:(i + 1) * H, 2 * W:3 * W] = np.clip(df * 2, 0, 255).astype(np.uint8)
        Image.fromarray(img).save('%s_sheet_%02d.png' % (prefix, si // per))
        with open('%s_sheet_%02d.txt' % (prefix, si // per), 'w') as f:
            f.write(' '.join('%s(ev%d)' % (c[0], c[1]) for c in chunk))
for r in rows:
    print('%-10s ev%-5d mae=%6.2f bad=%5.3f top=%6.2f mid=%6.2f panel=%6.2f' % (r['tag'], r['ev'], r['mae'], r['bad'], r['top'], r['mid'], r['panel']))
