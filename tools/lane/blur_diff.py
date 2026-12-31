#!/usr/bin/env python3
"""blur_diff.py ORIG.png IMPL.png OUTPREFIX [--r 6] [--thr 6] [--top 12] [--no-hud]

Low-pass comparison of an original / implementation frame pair (route audit, Tokaido / Osaka): both frames are box-blurred (radius r), so texture
filtering and noise (the Windows GL against llvmpipe: ballast and wall textures differ at pixel level there) drop out and what is left are the
LOW-FREQUENCY differences: lighting and colour, a missing or misplaced object, a wrong plane. HUD boxes (route_audit.HUD_BOXES, PHASE_HUD) are masked
(--no-hud scores them too); the sky is NOT masked (the clouds are part of the check) but is listed apart from the scene.
Writes OUTPREFIX_clusters.png (rows: original | implementation | 3x blurred difference per cluster of 16 px blocks above --thr) and prints
the clusters ranked by summed error with the signed mean difference (impl - orig) per channel.
"""
import argparse
import os
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter
from scipy import ndimage as ndi

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import route_audit as ra  # noqa: E402


def blur(a, r):
    return np.asarray(Image.fromarray(a).filter(ImageFilter.BoxBlur(r))).astype(float)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("orig"); ap.add_argument("impl"); ap.add_argument("out")
    ap.add_argument("--r", type=int, default=6)
    ap.add_argument("--thr", type=float, default=6.0)
    ap.add_argument("--top", type=int, default=12)
    ap.add_argument("--no-hud", action="store_true")
    ap.add_argument("--keep-sky", action="store_true", help="rank the sky blocks too (default: the sky is dropped from the cluster ranking, its error is printed apart)")
    a = ap.parse_args()
    o = np.asarray(Image.open(a.orig).convert("RGB"))
    i = np.asarray(Image.open(a.impl).convert("RGB"))
    H, W = o.shape[:2]
    keep = np.ones((H, W), bool)
    for x0, y0, x1, y1 in ra.PHASE_HUD.values():
        keep[y0:y1, x0:x1] = False
    if not a.no_hud:
        for x0, y0, x1, y1 in ra.HUD_BOXES.values():
            keep[y0:y1, x0:x1] = False
    sky = ra.sky_mask(o)
    bo, bi = blur(o, a.r), blur(i, a.r)
    D = np.abs(bo - bi).mean(axis=2)
    S = (bi - bo)
    print("blurred (r=%d) MAE: scene %.3f, sky %.3f (not ranked), all kept %.3f" % (a.r, D[keep & ~sky].mean(), D[keep & sky].mean() if (keep & sky).any() else 0.0, D[keep].mean()))
    if not a.keep_sky:
        keep = keep & ~sky
    b = 16
    hb, wb = H // b, W // b
    cnt = keep[:hb * b, :wb * b].reshape(hb, b, wb, b).sum(axis=(1, 3))
    Dm = np.where(keep, D, 0.0)
    sm = Dm[:hb * b, :wb * b].reshape(hb, b, wb, b).sum(axis=(1, 3))
    bm = np.where(cnt > b * b * 0.3, sm / np.maximum(cnt, 1), 0.0)
    lab, n = ndi.label(bm > a.thr, structure=np.ones((3, 3)))
    total = sm.sum()
    cl = []
    for k in range(1, n + 1):
        ys, xs = np.nonzero(lab == k)
        x0, x1, y0, y1 = xs.min() * b, (xs.max() + 1) * b, ys.min() * b, (ys.max() + 1) * b
        msk = np.zeros((H, W), bool)
        msk[y0:y1, x0:x1] = True
        msk &= keep
        cl.append((sm[lab == k].sum(), k, x0, y0, x1, y1, len(xs), bm[lab == k].mean(), S[msk].mean(axis=0), float(sky[y0:y1, x0:x1].mean())))
    cl.sort(reverse=True)
    rows = []
    print("rank  impact%  blocks  blkMAE  signed(impl-orig RGB)      sky%  bbox")
    for r, (imp, k, x0, y0, x1, y1, nb, mm, sg, skf) in enumerate(cl[:a.top], 1):
        print("%4d  %6.2f%%  %5d  %6.1f  (%+5.1f %+5.1f %+5.1f)  %4.0f%%  (%d,%d,%d,%d)" % (r, 100 * imp / total, nb, mm, sg[0], sg[1], sg[2], 100 * skf, x0, y0, x1, y1))
        pad = 8
        X0, Y0, X1, Y1 = max(0, x0 - pad), max(0, y0 - pad), min(W, x1 + pad), min(H, y1 + pad)
        co, ci = o[Y0:Y1, X0:X1], i[Y0:Y1, X0:X1]
        cd = np.clip(np.abs(bo[Y0:Y1, X0:X1] - bi[Y0:Y1, X0:X1]) * 3, 0, 255).astype(np.uint8)
        strip = np.concatenate([co, ci, cd], axis=1)
        im = Image.fromarray(strip)
        if strip.shape[1] < 700:
            im = im.resize((strip.shape[1] * 2, strip.shape[0] * 2), Image.NEAREST)
        li = Image.new("RGB", (im.width, im.height + 14), (0, 0, 0))
        li.paste(im, (0, 14))
        ImageDraw.Draw(li).text((2, 1), "#%d rank %d impact %.1f%% bbox (%d,%d,%d,%d)" % (k, r, 100 * imp / total, x0, y0, x1, y1), fill=(255, 255, 0))
        rows.append(li)
    if rows:
        wmax = max(r.width for r in rows)
        sheet = Image.new("RGB", (wmax, sum(r.height + 4 for r in rows)), (30, 30, 30))
        yy = 0
        for r in rows:
            sheet.paste(r, (0, yy)); yy += r.height + 4
        os.makedirs(os.path.dirname(os.path.abspath(a.out)), exist_ok=True)
        sheet.save(a.out + "_clusters.png")


if __name__ == "__main__":
    main()
