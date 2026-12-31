#!/usr/bin/env python3
"""Screenshot intersection analysis: original vs implementation.

Quantifies the pixel-level intersection (agreement) and deviation between
two same-moment screenshots, e.g. a departure frame of the original game
and the clean-room's departure capture.

Usage: screenshot_intersection.py <orig.png> <impl.png> [--out prefix]

Outputs:
  - identical/near pixel fractions + mean |d| per channel
  - 60 px row-band breakdown (mean |d|, identical %, near %)
  - region classification by local texture ratio (noise/mess detection)
  - region mean-colour signature (sky / skyline / platform / track / cab)
  - deviation heatmap <prefix>_deviation.png (16x downsample)
  - JSON stats to <prefix>_stats.json
"""
import sys, json, argparse
import numpy as np
from PIL import Image
from scipy import ndimage

def local_std(g, size=7):
    k = np.ones((size, size)) / (size * size)
    m = ndimage.convolve(g, k, mode='nearest')
    m2 = ndimage.convolve(g * g, k, mode='nearest')
    return np.sqrt(np.clip(m2 - m * m, 0, None))

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('orig'); ap.add_argument('impl')
    ap.add_argument('--out', default='pair')
    a = ap.parse_args()
    o = np.asarray(Image.open(a.orig).convert('RGB'), dtype=np.int16)
    i = np.asarray(Image.open(a.impl).convert('RGB'), dtype=np.int16)
    if o.shape != i.shape:
        print(f"size mismatch {o.shape} vs {i.shape}; resizing impl to orig")
        i = np.asarray(Image.open(a.impl).convert('RGB').resize((o.shape[1], o.shape[0])), dtype=np.int16)
    h, w, _ = o.shape
    d = np.abs(o - i)
    ident = (d.max(axis=2) == 0)
    near = (d.max(axis=2) <= 12)
    stats = {
        'size': [w, h],
        'identical_pct': round(float(ident.mean() * 100), 3),
        'near_pct': round(float(near.mean() * 100), 3),
        'mean_d': round(float(d.mean()), 2),
        'mean_d_ch': [round(float(d[:, :, c].mean()), 1) for c in range(3)],
        'bands': [],
        'regions': {},
    }
    for y0 in range(0, h, 60):
        stats['bands'].append({
            'y': [y0, min(y0 + 60, h)],
            'mean_d': round(float(d[y0:y0 + 60].mean()), 1),
            'identical_pct': round(float(ident[y0:y0 + 60].mean() * 100), 2),
            'near_pct': round(float(near[y0:y0 + 60].mean() * 100), 2),
        })
    go = o.astype(np.float32); gi = i.astype(np.float32)
    so, si = local_std(go.mean(axis=2)), local_std(gi.mean(axis=2))
    for (y0, y1, name) in [(0, 90, 'sky'), (90, 200, 'skyline'), (200, 340, 'platform'),
                           (340, 430, 'track'), (430, h, 'cab')]:
        y1 = min(y1, h)
        ro, ri = so[y0:y1].mean(), si[y0:y1].mean()
        co = go[y0:y1].reshape(-1, 3).mean(axis=0)
        ci = gi[y0:y1].reshape(-1, 3).mean(axis=0)
        stats['regions'][name] = {
            'y': [y0, y1],
            'orig_local_std': round(float(ro), 2),
            'impl_local_std': round(float(ri), 2),
            'texture_ratio': round(float(ri / ro), 2) if ro > 1e-6 else None,
            'orig_mean_rgb': [round(float(x)) for x in co],
            'impl_mean_rgb': [round(float(x)) for x in ci],
        }
    dev = (d.mean(axis=2) / 255 * 255).astype(np.uint8)
    Image.fromarray(dev, 'L').resize((w // 2, h // 2)).save(f"{a.out}_deviation.png")
    with open(f"{a.out}_stats.json", 'w') as f:
        json.dump(stats, f, indent=1)
    print(json.dumps(stats, indent=1))

if __name__ == '__main__':
    main()
