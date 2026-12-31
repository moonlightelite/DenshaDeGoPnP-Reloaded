#!/usr/bin/env python3
"""shift_field.py ORIG.png IMPL.png [--patch 64] [--rng 3] : sub-pixel shift vector of the implementation against the original per textured patch.

For every patch of the scene (sky, HUD boxes and the clock block masked as in route_audit.py) the integer shift in [-rng, rng]^2 with the lowest
mean abs luma error is refined by a parabola through the neighbours. A rigid placement error shows as one common vector, a camera roll as a
(dx, dy) = (-w * y, w * x) field about the frame centre, a field-of-view or distance error as a radial field (s * x, s * y). The least-squares fit
of tx, ty, w, s over the patches is printed together with the residual; its numbers tell which of them the frame pair carries.
"""
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, __import__("os").path.dirname(__import__("os").path.abspath(__file__)))
import route_audit as ra  # noqa: E402


def refine(c0, cm, cp):
    den = cm - 2 * c0 + cp
    return 0.5 * (cm - cp) / den if den > 1e-9 else 0.0


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    patch = int(sys.argv[sys.argv.index("--patch") + 1]) if "--patch" in sys.argv else 64
    rng = int(sys.argv[sys.argv.index("--rng") + 1]) if "--rng" in sys.argv else 3
    args = [a for a in args if not a.lstrip("-").replace(".", "").isdigit()]
    o = np.asarray(Image.open(args[0]).convert("RGB"))
    i = np.asarray(Image.open(args[1]).convert("RGB"))
    keep = ~ra.sky_mask(o)
    for x0, y0, x1, y1 in list(ra.PHASE_HUD.values()) + list(ra.HUD_BOXES.values()):
        keep[y0:y1, x0:x1] = False
    Lo, Li = ra.luma(o.astype(float)), ra.luma(i.astype(float))
    H, W = Lo.shape
    pts = []
    at_border = 0   # patches whose best shift lies on the edge of the search window: dropped from the fit (a large near-field shift looks like this)
    for y in range(rng + 2, H - patch - rng - 2, patch // 2):
        for x in range(rng + 2, W - patch - rng - 2, patch // 2):
            if keep[y:y + patch, x:x + patch].mean() < 0.95:
                continue
            a = Lo[y:y + patch, x:x + patch]
            if a.std() < 14:
                continue
            E = np.full((2 * rng + 1, 2 * rng + 1), np.inf)
            for dy in range(-rng, rng + 1):
                for dx in range(-rng, rng + 1):
                    E[dy + rng, dx + rng] = np.abs(a - Li[y + dy:y + dy + patch, x + dx:x + dx + patch]).mean()
            by, bx = np.unravel_index(np.argmin(E), E.shape)
            if 0 < by < 2 * rng and 0 < bx < 2 * rng:
                sx = bx - rng + refine(E[by, bx], E[by, bx - 1], E[by, bx + 1])
                sy = by - rng + refine(E[by, bx], E[by - 1, bx], E[by + 1, bx])
            else:
                at_border += 1
                continue
            pts.append((x + patch / 2 - W / 2, y + patch / 2 - H / 2, sx, sy, E[rng, rng], E[by, bx]))
    if len(pts) < 6:
        print("too few textured scene patches (%d)" % len(pts))
        return
    P = np.array(pts)
    if at_border:
        print("WARNING: %d patches (of %d) have their best shift on the border of the +-%d px search window and are NOT in the fit: raise --rng (a camera 2 m off along the track shifts the near field by tens of px)" % (at_border, at_border + len(pts), rng))
    x, y, sx, sy = P[:, 0], P[:, 1], P[:, 2], P[:, 3]
    # model: sx = tx - w*y + s*x ; sy = ty + w*x + s*y
    A = np.zeros((2 * len(P), 4)); b = np.zeros(2 * len(P))
    A[0::2, 0] = 1; A[0::2, 2] = -y; A[0::2, 3] = x; b[0::2] = sx
    A[1::2, 1] = 1; A[1::2, 2] = x; A[1::2, 3] = y; b[1::2] = sy
    sol, *_ = np.linalg.lstsq(A, b, rcond=None)
    res = b - A @ sol
    print("%d patches; median shift (%.2f, %.2f) px; fit tx %.2f ty %.2f roll %.5f rad (%.3f deg) scale %.5f; rms residual %.2f px (raw rms %.2f)" % (
        len(P), np.median(sx), np.median(sy), sol[0], sol[1], sol[2], np.degrees(sol[2]), sol[3], np.sqrt((res ** 2).mean()), np.sqrt((b ** 2).mean())))
    print("patch error at 0 shift %.2f, at the best shift %.2f (mean)" % (P[:, 4].mean(), P[:, 5].mean()))
    for r in P[np.argsort(-np.hypot(sx, sy))][:8]:
        print("  patch centre (%+5.0f,%+5.0f): shift (%+.2f, %+.2f)  err0 %.1f -> %.1f" % (r[0], r[1], r[2], r[3], r[4], r[5]))


if __name__ == "__main__":
    main()
