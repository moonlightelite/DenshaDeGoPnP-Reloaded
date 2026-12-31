#!/usr/bin/env python3
"""fit_offset.py ORIG.png DIR NAME... : which teleport offset places the implementation best against the original?

DIR holds one impl capture per candidate offset (NAME.png, names like dp0.050 / dm0.025 = the chain offset +0.050 / -0.025 m added to the nominal
position; tools/lane/scan_offsets.sh makes them). The error of each is the TRIMMED mean (lowest 60% of the 16 px blocks) of the per-block mean abs error over the scene (sky, HUD
boxes and the clock block masked as in route_audit.py): other trains, popups and cloud-phase leftovers sit in the tail and drop out, while a
longitudinal placement error moves every near object by f * x * dz / z^2 pixels and shows in all blocks. Prints the curve and the minimum
(parabolic refinement). Placement is the tightest constraint of the audit: 0.05 m moves a side object at x = 5 m, z = 10 m by 2.5 px.
"""
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, __import__("os").path.dirname(__import__("os").path.abspath(__file__)))
import route_audit as ra  # noqa: E402


def block_errors(o, i, keep, blk=16):
    H, W = o.shape[:2]
    D = np.abs(o.astype(int) - i.astype(int)).mean(axis=2)
    hb, wb = H // blk, W // blk
    cnt = keep[:hb * blk, :wb * blk].reshape(hb, blk, wb, blk).sum(axis=(1, 3))
    sm = np.where(keep, D, 0.0)[:hb * blk, :wb * blk].reshape(hb, blk, wb, blk).sum(axis=(1, 3))
    ok = cnt > blk * blk * 0.8
    return (sm[ok] / cnt[ok])


def main():
    orig = np.asarray(Image.open(sys.argv[1]).convert("RGB"))
    d = sys.argv[2]
    names = sys.argv[3:]
    keep = ~ra.sky_mask(orig)
    for x0, y0, x1, y1 in list(ra.PHASE_HUD.values()) + list(ra.HUD_BOXES.values()):
        keep[y0:y1, x0:x1] = False
    rows = []
    for n in names:
        im = np.asarray(Image.open("%s/%s.png" % (d, n)).convert("RGB"))
        e = np.sort(block_errors(orig, im, keep))
        k = max(1, int(len(e) * 0.6))
        rows.append((float(n[2:]) * (1 if n[1] == "p" else -1), float(e[:k].mean()), float(np.median(e))))
    rows.sort()
    for off, t, m in rows:
        print("offset %+.3f m  trimmed %.3f  median %.3f" % (off, t, m))
    best = min(rows, key=lambda r: r[1])
    print("best offset %+.3f m (trimmed %.3f)" % (best[0], best[1]))
    xs = np.array([r[0] for r in rows]); ys = np.array([r[1] for r in rows])
    if len(rows) >= 3:
        c = np.polyfit(xs, ys, 2)
        if c[0] > 0:
            print("parabolic minimum %+.4f m" % (-c[1] / (2 * c[0])))


if __name__ == "__main__":
    main()
