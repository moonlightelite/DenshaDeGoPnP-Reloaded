#!/usr/bin/env python3
"""frame_seq_shift.py DIR [--rows A:B] [--cols A:B] [--glob 'sw_*.ppm']

For a series of captures (DGF_SHOT_SWAPS / DGF_FRAMES PPMs, sorted by name) print, per consecutive pair, the mean absolute difference of the
chosen row band and the global translation (dx, dy in pixels, phase correlation, sub-pixel by parabola) that best maps the first onto the
second. A camera that does not move gives (0, 0) and a difference that only comes from animated objects; a camera shake shows as a
non-zero, changing shift. The row band defaults to the upper two thirds (the 3D scene; the HUD sits below).
"""
import glob
import os
import sys

import numpy as np


def read_ppm(path):
    with open(path, "rb") as f:
        data = f.read()
    # P6\nW H\n255\n
    parts = data.split(b"\n", 3)
    assert parts[0] == b"P6", path
    w, h = map(int, parts[1].split())
    return np.frombuffer(parts[3], dtype=np.uint8)[: w * h * 3].reshape(h, w, 3)


def gray(a):
    return a.astype(np.float64) @ np.array([0.299, 0.587, 0.114])


def shift(a, b):
    fa, fb = np.fft.fft2(a - a.mean()), np.fft.fft2(b - b.mean())
    r = fa * np.conj(fb)
    r /= np.abs(r) + 1e-9
    c = np.real(np.fft.ifft2(r))
    iy, ix = np.unravel_index(np.argmax(c), c.shape)
    h, w = c.shape

    def refine(vm, v0, vp):
        d = vm - 2 * v0 + vp
        return 0.0 if d == 0 else 0.5 * (vm - vp) / d

    sy = refine(c[(iy - 1) % h, ix], c[iy, ix], c[(iy + 1) % h, ix])
    sx = refine(c[iy, (ix - 1) % w], c[iy, ix], c[iy, (ix + 1) % w])
    dy = iy + sy
    dx = ix + sx
    if dy > h / 2:
        dy -= h
    if dx > w / 2:
        dx -= w
    return dx, dy, c[iy, ix]


def main():
    args = sys.argv[1:]
    if not args:
        print(__doc__)
        return 2
    d = args[0]
    pat = "sw_*.ppm"
    r0 = r1 = None
    c0 = c1 = None
    if "--cols" in args:
        c0, c1 = map(int, args[args.index("--cols") + 1].split(":"))
    if "--glob" in args:
        pat = args[args.index("--glob") + 1]
    if "--rows" in args:
        r0, r1 = map(int, args[args.index("--rows") + 1].split(":"))
    files = sorted(glob.glob(os.path.join(d, pat)), key=lambda p: int("".join(c for c in os.path.basename(p) if c.isdigit()) or 0))
    if len(files) < 2:
        print("need at least 2 frames in", d)
        return 1
    prev = None
    print("%-14s %9s %8s %8s %6s" % ("frame", "MAE", "dx", "dy", "peak"))
    for f in files:
        img = read_ppm(f)
        h = img.shape[0]
        a, b = (r0, r1) if r0 is not None else (0, int(h * 2 / 3))
        g = gray(img[a:b, c0:c1] if c0 is not None else img[a:b])
        if prev is not None:
            mae = np.abs(g - prev).mean()
            dx, dy, pk = shift(prev, g)
            print("%-14s %9.4f %8.2f %8.2f %6.2f" % (os.path.basename(f), mae, dx, dy, pk))
        prev = g
    return 0


if __name__ == "__main__":
    sys.exit(main())
