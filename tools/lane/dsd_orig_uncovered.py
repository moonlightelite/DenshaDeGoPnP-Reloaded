#!/usr/bin/env python3
"""dsd_orig_uncovered.py CAPTURE_DIR FRAME [CAPTURE_DIR FRAME ...]

Per original capture: the pixels of the lower 3D area (y >= 330) that NO scene triangle covers in the software id buffer (draw_stream_diff.py's rasteriser: recorded depth state, hud classes
left out), i.e. where the original's black clear colour (0, 0, 0, 0) would show. At the six reference frames (Tokaido 44, Osaka 32, Yamanote 01, Chuo 13, Yamanote 6, Yamanote 2) it is 0:
the original has no counterpart of the port's ground-fill cover (local/research/rail_geometry_2026-11-11.md section 8).
"""
import os
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))
sys.path.insert(0, HERE)
import draw_stream_diff as D  # noqa: E402
import dsd_tris as T  # noqa: E402
import gldt_report as R  # noqa: E402


def main():
    args = sys.argv[1:]
    for d, fr in zip(args[0::2], args[1::2]):
        fr = int(fr)
        cap = R.load(d, fr)
        t = T.extract(cap)
        su = D.sky_end(cap)
        cache = {}
        t.klass = np.empty(len(t.draw), dtype=object)
        for i in range(len(t.draw)):
            di = int(t.draw[i])
            if di not in cache:
                cache[di] = D.draw_class(cap, cap.draws[di], di == 0, str(t.tkey[i]), di, su)
            t.klass[i] = cache[di]
        ids, _ = D.rasterize_ids(t, cap)
        unc = ids < 0
        reg = np.zeros_like(unc)
        reg[330:, :] = True
        n = int((unc & reg).sum())
        # the whole frame as well (the exterior views see the sky and the horizon in the upper half): bands of 120 rows
        bands = ["%d-%d:%d" % (y, y + 120, int(unc[y:y + 120].sum())) for y in range(0, 720, 120)]
        print("%s frame %d: %d uncovered pixels in y >= 330 (%.2f %% of the area); whole frame %d (bands %s)" % (os.path.basename(os.path.normpath(d)), fr, n, 100.0 * n / reg.sum(), int(unc.sum()), " ".join(bands)))


if __name__ == "__main__":
    main()
