#!/usr/bin/env python3
"""Frame comparison of the progressive integration trees (T0 = known-good, T1..Tn = one aar class swapped).

    aar_val_compare.py ROOT --ref T0 [--also ARM] [--crops DIR] [--top 3] [--csv OUT.csv] [TREE ...]

ROOT/<tree>/<scenario>.{ppm,png}: one frame per scenario and tree.  For every tree (default: all subdirectories) and scenario
the md5 of the frame, whether it equals the reference tree's, the MAE / number of differing pixels / pixels above 8 levels
against the reference (and against --also, e.g. the ARM-data tree), the bounding boxes of the largest difference clusters
and, with --crops, a side-by-side image (reference | tree | amplified difference) of the biggest cluster.
numpy + Pillow only.
"""

import argparse
import csv
import glob
import hashlib
import os
import sys

import numpy as np
from PIL import Image


def load(path):
    return np.asarray(Image.open(path).convert('RGB')).astype(np.int16)


def md5(path):
    with open(path, 'rb') as f:
        return hashlib.md5(f.read()).hexdigest()


def frames(d):
    out = {}
    for p in sorted(glob.glob(os.path.join(d, '*'))):
        b, e = os.path.splitext(os.path.basename(p))
        if e.lower() in ('.ppm', '.png') and b not in out:
            out[b] = p
    return out


def clusters(diff_mask, n=3, cell=32):
    """greedy bounding boxes of the densest cells of a difference mask"""
    h, w = diff_mask.shape
    gh, gw = (h + cell - 1) // cell, (w + cell - 1) // cell
    pad = np.zeros((gh * cell, gw * cell), bool)
    pad[:h, :w] = diff_mask
    g = pad.reshape(gh, cell, gw, cell).sum(axis=(1, 3))
    boxes = []
    g = g.copy()
    for _ in range(n):
        if g.max() <= 0:
            break
        gy, gx = np.unravel_index(int(g.argmax()), g.shape)
        # grow over 4-connected non-empty cells
        seen = {(gy, gx)}
        stack = [(gy, gx)]
        while stack:
            y, x = stack.pop()
            for dy, dx in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                yy, xx = y + dy, x + dx
                if 0 <= yy < gh and 0 <= xx < gw and (yy, xx) not in seen and g[yy, xx] > 0:
                    seen.add((yy, xx))
                    stack.append((yy, xx))
        ys = [s[0] for s in seen]
        xs = [s[1] for s in seen]
        boxes.append((min(xs) * cell, min(ys) * cell, min(w, (max(xs) + 1) * cell), min(h, (max(ys) + 1) * cell),
                      int(sum(g[s] for s in seen))))
        for s in seen:
            g[s] = 0
    return boxes


def crop_image(ref, img, box, out, scale=2):
    x0, y0, x1, y1 = box[:4]
    pad = 16
    x0, y0, x1, y1 = max(0, x0 - pad), max(0, y0 - pad), min(ref.shape[1], x1 + pad), min(ref.shape[0], y1 + pad)
    a = ref[y0:y1, x0:x1].astype(np.int16)
    b = img[y0:y1, x0:x1].astype(np.int16)
    d = np.clip(np.abs(a - b) * 4, 0, 255)
    strip = np.concatenate([a, b, d], axis=1).astype(np.uint8)
    im = Image.fromarray(strip)
    im = im.resize((im.width * scale, im.height * scale), Image.NEAREST)
    os.makedirs(os.path.dirname(out), exist_ok=True)
    im.save(out)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('root')
    ap.add_argument('--ref', required=True)
    ap.add_argument('--also', default='')
    ap.add_argument('--crops')
    ap.add_argument('--top', type=int, default=3)
    ap.add_argument('--csv')
    ap.add_argument('trees', nargs='*')
    a = ap.parse_args(argv)
    trees = a.trees or sorted(d for d in os.listdir(a.root) if os.path.isdir(os.path.join(a.root, d)))
    ref_frames = frames(os.path.join(a.root, a.ref))
    also_frames = frames(os.path.join(a.root, a.also)) if a.also else {}
    rows = []
    print('%-8s %-26s %-8s %-9s %9s %8s %8s  %s' % ('tree', 'scenario', 'md5', 'vs ' + a.ref, 'MAE', 'diff px', '>8 lev', 'largest clusters (x0,y0,x1,y1,n)'
                                                    + ('  | MAE vs ' + a.also if a.also else '')))
    for t in trees:
        fr = frames(os.path.join(a.root, t))
        for sc in sorted(set(fr) | set(ref_frames)):
            p = fr.get(sc)
            r = ref_frames.get(sc)
            if p is None:
                print('%-8s %-26s no frame' % (t, sc))
                rows.append((t, sc, '', 'missing', '', '', '', ''))
                continue
            m = md5(p)[:8]
            if r is None:
                print('%-8s %-26s %-8s (no reference)' % (t, sc, m))
                continue
            same = md5(p) == md5(r)
            if same:
                print('%-8s %-26s %-8s %-9s %9.4f %8d %8d' % (t, sc, m, 'IDENTICAL', 0.0, 0, 0))
                rows.append((t, sc, m, 'identical', 0.0, 0, 0, ''))
                continue
            A, B = load(r), load(p)
            if A.shape != B.shape:
                print('%-8s %-26s %-8s shape %s vs %s' % (t, sc, m, A.shape, B.shape))
                rows.append((t, sc, m, 'shape', '', '', '', ''))
                continue
            d = np.abs(A - B).max(axis=2)
            mae = float(np.abs(A - B).mean())
            nd, n8 = int((d > 0).sum()), int((d > 8).sum())
            boxes = clusters(d > 8, a.top)
            extra = ''
            if a.also and sc in also_frames:
                C = load(also_frames[sc])
                if C.shape == B.shape:
                    extra = '  | %.4f' % float(np.abs(C - B).mean())
            print('%-8s %-26s %-8s %-9s %9.4f %8d %8d  %s%s' % (t, sc, m, 'differs', mae, nd, n8,
                                                                 ' '.join('(%d,%d,%d,%d,%d)' % b for b in boxes), extra))
            rows.append((t, sc, m, 'differs', round(mae, 4), nd, n8, ';'.join('%d,%d,%d,%d,%d' % b for b in boxes)))
            if a.crops and boxes:
                crop_image(A.astype(np.uint8), B.astype(np.uint8), boxes[0], os.path.join(a.crops, '%s_%s.png' % (t, sc)))
    if a.csv:
        with open(a.csv, 'w', newline='') as f:
            w = csv.writer(f)
            w.writerow(['tree', 'scenario', 'md5_8', 'status', 'mae', 'diff_px', 'gt8_px', 'clusters'])
            w.writerows(rows)
    return 0


if __name__ == '__main__':
    sys.exit(main())
