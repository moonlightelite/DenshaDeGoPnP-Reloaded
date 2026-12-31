#!/usr/bin/env python3
"""pxstack.py CAPDIR FRAME X Y [X Y ...] [--ref IMG] : every triangle of every draw (T.extract: all draws, the recorded cull state applied) covering the centre of pixel (X, Y), in draw order, with the
float32 window depth, the perspective-correct texel colour x vertex colour, the fade alpha, the blend / depth state, and a one-pixel replay of the depth test (GL_LESS or LEQUAL=--leq) and the blend."""
import os
import sys

import numpy as np

REPO = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
sys.path.insert(0, os.path.join(REPO, "tools", "lane"))
sys.path.insert(0, os.path.join(REPO, "tools"))
import dsd_tex as TX  # noqa: E402
import dsd_tris as T  # noqa: E402
import gldt_report as R  # noqa: E402


def bary(sx, sy, X, Y):
    den = (sy[1] - sy[2]) * (sx[0] - sx[2]) + (sx[2] - sx[1]) * (sy[0] - sy[2])
    if abs(den) < 1e-12:
        return None
    l0 = ((sy[1] - sy[2]) * (X - sx[2]) + (sx[2] - sx[1]) * (Y - sy[2])) / den
    l1 = ((sy[2] - sy[0]) * (X - sx[2]) + (sx[0] - sx[2]) * (Y - sy[2])) / den
    return l0, l1, 1 - l0 - l1


def sample(img, u, v, wrap=False):
    h, w = img.shape[:2]
    x, y = u - 0.5, v - 0.5
    x0, y0 = int(np.floor(x)), int(np.floor(y))
    fx, fy = x - x0, y - y0
    def g(xx, yy):
        if wrap:
            return img[yy % h, xx % w].astype(float)
        return img[min(max(yy, 0), h - 1), min(max(xx, 0), w - 1)].astype(float)
    return (g(x0, y0) * (1 - fx) * (1 - fy) + g(x0 + 1, y0) * fx * (1 - fy) + g(x0, y0 + 1) * (1 - fx) * fy + g(x0 + 1, y0 + 1) * fx * fy)


def main():
    args = sys.argv[1:]
    leq = "--leq" in args
    args = [a for a in args if a != "--leq"]
    capdir, frame = args[0], int(args[1])
    pts = [(int(args[i]), int(args[i + 1])) for i in range(2, len(args) - 1, 2)]
    cap = R.load(capdir, frame)
    tr = T.extract(cap)
    texcache = {}

    def texof(d, unit):
        t = T.tex_of(d, unit)
        if t is None:
            return None
        k = t["tok"]
        if k not in texcache:
            texcache[k] = TX.read_texture(capdir, t)
        return texcache[k]
    for (px, py) in pts:
        X, Y = px + 0.5, py + 0.5
        print("== pixel (%d,%d)" % (px, py))
        zbuf = 1.0
        for i in range(tr.n):
            sx, sy = tr.sx[i], tr.sy[i]
            if sx.max() < X or sx.min() > X or sy.max() < Y or sy.min() > Y:
                continue
            b = bary(sx, sy, X, Y)
            if b is None or min(b) < -1e-9:
                continue
            di = int(tr.draw[i])
            d = cap.draws[di]
            w = tr.w[i]
            z = float(np.float32(sum(b[k] * tr.z[i][k] for k in range(3))))
            # perspective-correct uv
            iw = [b[k] / w[k] for k in range(3)]
            s = sum(iw)
            u = sum(iw[k] * tr.u[i][k] for k in range(3)) / s
            v = sum(iw[k] * tr.v[i][k] for k in range(3)) / s
            img = texof(d, 0)
            col = None
            if img is not None:
                col = sample(img, u, v)
            msk = None
            if "+" in str(tr.tkey[i]):
                mi = texof(d, 1)
                if mi is not None:
                    msk = sample(mi, u, v)
            en = d["en"]
            bl = d["blend"] if en["blend"] else None
            dep = en["depth"]
            passed = (not dep) or (z <= zbuf if leq else z < zbuf)
            print("draw %4d tri# %6d prog %-3s z %.7f w %7.2f %s%s alpha %.4f  uv(%.1f,%.1f) tex %s mask %s %s dep=%d blend=%s dm=%s %s" % (
                di, i, d.get("prog"), z, 1.0 / s, "PASS" if passed else "fail", "", float(tr.alpha[i]), u, v,
                None if col is None else [round(float(c), 1) for c in col[:4]], None if msk is None else round(float(msk[0]), 1), tr.tkey[i], int(bool(dep)), None if bl is None else (hex(bl[0]), hex(bl[1])),
                d.get("dm"), "vcol=%s" % [round(float(c), 3) for c in tr.rgb[i]]))
            if passed and dep and (bl is None or (bl[0] == 1 and bl[1] == 0) or True):
                zbuf = z if d.get("dm", 1) not in (0,) else zbuf


main()
