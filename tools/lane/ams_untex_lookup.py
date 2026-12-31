#!/usr/bin/env python3
"""ams_untex_lookup.py WORLD.txt CAPTURE_DIR FRAME [LINEDIR ...]

Looks the world vertices of the placed untextured .ams blocks (tools/lane/ams_untex_world.cpp output) up in a recorded frame of the ORIGINAL: the original's merged world vertex set
(DrawBind-baked absolute positions, the stride-20 float streams, as dsd_bits.py) and its unbaked direct draws (int16 attribute streams, stride 9 for these blocks: the raw integers).
Prints, per placement (entry, area, slot), how many of its vertices are members of the frame's merged set within 4 mm, and how many bit-exact. A placement with hits is drawn by the
original at that frame; a placement of the frame's own window without any hit is not (culled or absent).
"""
import collections
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))
import gldt_report as R  # noqa: E402
import dsd_bits as B  # noqa: E402
from scipy.spatial import cKDTree  # noqa: E402


def main():
    world, capdir, frame = sys.argv[1], sys.argv[2], int(sys.argv[3])
    only = set(sys.argv[4:])
    cap = R.load(capdir, frame)
    ov = B.merged_world_vertices(cap, False)
    print("original merged world vertices: %d" % len(ov))
    rows = []
    for ln in open(world):
        f = ln.split()
        if only and f[0] not in only:
            continue
        rows.append((f[0], int(f[1]), int(f[2]), f[3], f[4], float(f[8]), float(f[9]), float(f[10])))
    pts = np.array([[r[5], r[6], r[7]] for r in rows], np.float64)
    t = cKDTree(ov.astype(np.float64))
    dd, ii = t.query(pts, k=1, distance_upper_bound=0.004)
    hit = np.isfinite(dd)
    by = collections.OrderedDict()
    for r, h, d in zip(rows, hit, dd):
        k = (r[0], r[1], r[2], r[4])
        e = by.setdefault(k, [0, 0, 0.0])
        e[0] += 1
        e[1] += int(h)
        e[2] = max(e[2], d if h else 0.0)
    print("candidate vertices %d, within 4 mm of a merged vertex: %d" % (len(rows), hit.sum()))
    for k, (n, h, mx) in by.items():
        if h:
            print("  HIT  %-12s area %3d slot %4d %-26s %d / %d vertices (max %.2f mm)" % (k[0], k[1], k[2], k[3], h, n, mx * 1000))


if __name__ == "__main__":
    main()
