#!/usr/bin/env python3
"""walk_region_cmp.py ORIG_RUN_DIR SHOT_DIR MARKS [--region NAME=x0,y0,x1,y1 ...] [TAG ...]

Per-region brightness comparison of an implementation's half-size station-walk shot series (DGF_SHOT_SWAPS_DIV=2, sw_<mark>.ppm, see stop_cmp_shots.py)
against the original's shots of the same walk (ORIG_RUN_DIR/<tag>.png, 1280x720). MARKS = post/marks_master.json of the original run (or a csv with
tag,ev,mark columns, e.g. a stop_cmp_shots.py _metrics.csv). Without TAG every pair is printed as one line per region.

The original's shot is reduced exactly like the implementation's shot writer reduces its own (sum of 2x2 // 4, truncating): a rounding box filter reads
as a uniform ratio of about 0.99 and looks like a lighting residual (found 2026-11-10, local/research/station_stop_chain_2026-10-27.md section 7).

Regions are half-size pixels (x0,y0,x1,y1). The defaults are the platform floor in front of the replay camera (floor_near, floor_far), the roof strip,
the player train and the far ballast of the Yamanote 01 / Chuo 13 first-stop walks (roof_strip contains the score / Chain block, train the clock text rectangle
of tools/lane/stop_cmp_shots.py's HUD mask: their errors include HUD pixels); pass --region for another station. Output per region: the mean of the
original, of the implementation, their ratio (impl / orig) and the mean absolute error (0..255 per channel)."""
import csv
import json
import os
import sys

import numpy as np
from PIL import Image

DEFAULT_REGIONS = {
    'floor_near': (0, 200, 270, 240),
    'floor_far': (0, 150, 280, 200),
    'roof_strip': (0, 0, 640, 40),
    'train': (330, 60, 560, 200),
    'ballast_far': (330, 330, 640, 360),
}


def half_trunc(im):
    a = np.asarray(im.convert('RGB')).astype(np.uint32)
    h, w, _ = a.shape
    a = a[:h // 2 * 2, :w // 2 * 2]
    return ((a[0::2, 0::2] + a[1::2, 0::2] + a[0::2, 1::2] + a[1::2, 1::2]) // 4).astype(float)


def main(argv):
    if len(argv) < 3:
        print(__doc__)
        return 2
    orig, shots, marks = argv[:3]
    regions = {}
    tags = []
    rest = argv[3:]
    i = 0
    while i < len(rest):
        if rest[i] == '--region':
            name, box = rest[i + 1].split('=')
            regions[name] = tuple(int(v) for v in box.split(','))
            i += 2
        else:
            tags.append(rest[i])
            i += 1
    if not regions:
        regions = DEFAULT_REGIONS
    rows = json.load(open(marks)) if marks.endswith('.json') else list(csv.DictReader(open(marks)))
    for r in rows:
        tag, ev, mark = r['tag'], int(r['ev']), int(r['mark'])
        if tags and tag not in tags:
            continue
        po = os.path.join(orig, tag + '.png')
        ps = os.path.join(shots, 'sw_%05d.ppm' % mark)
        if not (os.path.exists(po) and os.path.exists(ps)):
            continue
        a = half_trunc(Image.open(po))
        b = np.asarray(Image.open(ps).convert('RGB')).astype(float)
        if a.shape != b.shape:
            continue
        out = []
        for name, (x0, y0, x1, y1) in regions.items():
            ra, rb = a[y0:y1, x0:x1], b[y0:y1, x0:x1]
            out.append('%s %.1f/%.1f r=%.3f mae=%.2f' % (name, ra.mean(), rb.mean(), rb.mean() / max(1e-6, ra.mean()), np.abs(ra - rb).mean()))
        print('%-11s ev%-5d mark %-5d | %s' % (tag, ev, mark, ' | '.join(out)))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
