#!/usr/bin/env python3
"""result_cmp.py ORIG IMPL [OUT.png] [--box x0,y0,x1,y1]

Compare one frame of the original (PNG/PPM, 1280x720) with one frame of the implementation (the same size): the mean absolute
error over the whole frame and over the menu canvas (columns 127..1153), the number of pixels that differ by more than 8 in
any channel, and a side-by-side picture (original | implementation | difference x4) written to OUT.png.
Run with `python3 -I` (Pillow + numpy)."""
import sys

import numpy as np
from PIL import Image


def load(p):
    return np.asarray(Image.open(p).convert("RGB")).astype(int)


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    box = None
    for i, a in enumerate(sys.argv):
        if a == "--box":
            box = [int(v) for v in sys.argv[i + 1].split(",")]
            args = [x for x in args if x != sys.argv[i + 1]]
    if len(args) < 2:
        print(__doc__)
        return 2
    o, m = load(args[0]), load(args[1])
    if o.shape != m.shape:
        print("size mismatch", o.shape, m.shape)
        return 3
    d = np.abs(o - m)
    cv = d[:, 127:1154]
    print("full frame: MAE %.3f  max %d  px>8: %d" % (d.mean(), d.max(), int((d.max(axis=2) > 8).sum())))
    print("canvas    : MAE %.3f  max %d  px>8: %d" % (cv.mean(), cv.max(), int((cv.max(axis=2) > 8).sum())))
    if box:
        x0, y0, x1, y1 = box
        b = d[y0:y1, x0:x1]
        print("box %s: MAE %.3f  max %d  px>8: %d" % (box, b.mean(), b.max(), int((b.max(axis=2) > 8).sum())))
    if len(args) > 2:
        diff = np.clip(d * 4, 0, 255).astype(np.uint8)
        w = o.shape[1]
        h = o.shape[0]
        sheet = np.zeros((h // 2, w // 2 * 3, 3), np.uint8)
        for k, im in enumerate((o.astype(np.uint8), m.astype(np.uint8), diff)):
            sheet[:, k * (w // 2):(k + 1) * (w // 2)] = np.asarray(Image.fromarray(im).resize((w // 2, h // 2)))
        Image.fromarray(sheet).save(args[2])
        print("wrote", args[2])
    return 0


if __name__ == "__main__":
    sys.exit(main())
