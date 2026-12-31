#!/usr/bin/env python3
"""dsd_wire_cmp.py ORIG_DIR ORIG_FRAME IMPL_DIR IMPL_FRAME

The overhead-wire strips of an original GL capture against the implementation's, strip by strip (tools/gldt_report.py captures).
  original strip   the prog-7 draws with the int16 position stream and uAlphaRef 0.50196 whose uMVPMatrix is equal (block 0 = 12 indices, block 1 = 6): the direct draws
                   (alpha < 1); the alpha-1 strips are inside the plane's merged draw and are not separable here
  implementation   the texlit draws with uMaskAlpha = 1 and uAlphaRef 0.50196 (src/render/gl_renderer.h wire pass): one draw per strip and plane. With the exact chain the
                   positions are raw s16 values and uMvp is the strip's own matrix (direct); with DGF_WIRE_CHAIN_LEGACY=1 they are absolute world floats and uMvp is the world matrix
Pairing: nearest centroid of the strip's screen-space vertices (px) within 6 px, equal alpha within 0.02. Reported: pairs, alpha bit-identical (1 - uFadeOut against uColor.a),
uMVPMatrix bit-identical (direct implementation draws only), and the screen-position error of the strip's vertices (the implementation's triangles against the original's nearest).
"""
import sys
import os

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))
import gldt_report as R  # noqa: E402


def f32bits(x):
    return np.float32(x).view(np.uint32)


def screen_of(cap, d):
    cs = cap.clipspace(d)
    if cs is None:
        return None
    c, v0 = cs
    w = c[:, 3]
    ok = w > 1e-6
    x = (c[:, 0] / np.where(ok, w, 1) * 0.5 + 0.5) * 1280.0
    y = (0.5 - c[:, 1] / np.where(ok, w, 1) * 0.5) * 720.0
    return np.stack([x, y], axis=1), ok, c


def orig_strips(cap):
    by = {}
    for i, d in enumerate(cap.draws):
        a = cap.attr(d, "pos")
        if a is None or a["type"] != 5122 or d["prog"] != 7:
            continue
        ar = d["uni"].get("uAlphaRef", {}).get("v", [0])[0]
        if abs(ar - 0.50196) > 1e-3 or d["count"] not in (12, 6):
            continue
        m = tuple(d["uni"]["uMVPMatrix"]["v"])
        by.setdefault(m, []).append(i)
    out = []
    for m, idx in by.items():
        pts = []
        for i in idx:
            r = screen_of(cap, cap.draws[i])
            if r is None:
                continue
            xy, ok, _ = r
            pts.append(xy[ok])
        if not pts:
            continue
        pts = np.concatenate(pts)
        out.append({"mvp": np.array(m, np.float32), "alpha": np.float32(cap.draws[idx[0]]["uni"]["uColor"]["v"][3]), "draws": idx, "pts": pts})
    return out


def impl_strips(cap):
    out = []
    for i, d in enumerate(cap.draws):
        u = d["uni"]
        if "uMaskAlpha" not in u or abs(u["uMaskAlpha"]["v"][0] - 1.0) > 1e-6:
            continue
        ar = u.get("uAlphaRef", {}).get("v", [0])[0]
        if abs(ar - 0.50196) > 1e-3 or d["call"] != "DrawArrays":
            continue
        pos = cap.verts(d, "pos")
        if pos is None:
            continue
        r = screen_of(cap, d)
        if r is None:
            continue
        xy, ok, c = r
        raw = np.abs(pos).max() > 2000.0 and np.abs(pos).max() < 40000.0 and np.all(pos == np.round(pos))
        out.append({"mvp": np.array(u["uMvp"]["v"], np.float32), "alpha": np.float32(1.0) - np.float32(u["uFadeOut"]["v"][0]), "direct": bool(raw), "pts": xy[ok], "draw": i})
    return out


def main():
    co = R.load(sys.argv[1], int(sys.argv[2]))
    ci = R.load(sys.argv[3], int(sys.argv[4]))
    O, I = orig_strips(co), impl_strips(ci)
    print("original direct strips %d, implementation strip draws %d (direct %d)" % (len(O), len(I), sum(s["direct"] for s in I)))
    used = set()
    pairs = []
    for o in O:
        oc = o["pts"].mean(axis=0)
        best, bd = None, 1e9
        for k, s in enumerate(I):
            if k in used:
                continue
            if abs(float(s["alpha"]) - float(o["alpha"])) > 0.02:
                continue
            d = np.hypot(*(s["pts"].mean(axis=0) - oc))
            if d < bd:
                best, bd = k, d
        if best is not None and bd < 6.0:
            used.add(best)
            pairs.append((o, I[best]))
    print("paired %d of %d original strips" % (len(pairs), len(O)))
    a_ok = sum(1 for o, s in pairs if f32bits(o["alpha"]) == f32bits(s["alpha"]))
    m_ok = sum(1 for o, s in pairs if s["direct"] and np.array_equal(o["mvp"].view(np.uint32), s["mvp"].view(np.uint32)))
    ndir = sum(1 for o, s in pairs if s["direct"])
    print("alpha bit-identical %d / %d ; uMVPMatrix bit-identical %d / %d direct pairs" % (a_ok, len(pairs), m_ok, ndir))
    errs = []
    for o, s in pairs:
        # each implementation vertex against the nearest original vertex of the strip
        d = np.hypot(s["pts"][:, None, 0] - o["pts"][None, :, 0], s["pts"][:, None, 1] - o["pts"][None, :, 1]).min(axis=1)
        errs.append(d)
    if errs:
        e = np.concatenate(errs)
        print("vertex position error (px) of the paired strips: p50 %.4f p90 %.4f max %.4f ; vertices within 0.02 px: %.1f %% of %d" % (np.percentile(e, 50), np.percentile(e, 90), e.max(), 100.0 * np.mean(e <= 0.02), len(e)))


if __name__ == "__main__":
    main()
