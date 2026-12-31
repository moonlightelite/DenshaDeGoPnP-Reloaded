#!/usr/bin/env python3
"""route_audit.py - masked cluster report for one original / implementation frame pair (route audit 2026-10-21).

Usage: route_audit.py ORIG.png IMPL.png NAME OUTDIR [--blk 16] [--thr 9] [--top 14] [--maskfile masks.json] [--no-sky]

What it does
  1. Builds the exclusion mask: the sky (flood fill from the top edge over the ORIGINAL's smooth pixels, plus a dilation ring: cloud phase
     follows the game clock and the BgRend frame count, not the placement), the time-phase HUD blocks (clock / passenger meter / chain counter),
     and optional extra rectangles from --maskfile ({"name": [x0, y0, x1, y1], ...}).
  2. Takes the per-pixel error D = mean |orig - impl| over the RGB channels, over the unmasked pixels only.
  3. Groups the unmasked pixels into BLK x BLK blocks, keeps the blocks whose mean error exceeds --thr, merges 8-connected blocks into clusters
     and ranks them by their summed error (the pixel impact: how much of the frame's total error the cluster carries).
  4. Writes OUTDIR/NAME_clusters.png (one row per cluster: original | implementation | 3x difference, with the cluster id), NAME_mask.png
     (the exclusion mask over the original) and NAME_heat.png (the block error map), and prints the ranked table.
  5. Placement check: 96 px patches with texture, best integer shift in [-4, 4]^2 of the implementation against the original; the share of
     patches whose best shift is (0, 0) says whether a position error (a sleeper-phase alias or a 1 px offset) is mixed into the numbers.
The classification into object types is done by looking at the crops (the table has a blank 'type' column for the report).
"""
import argparse
import json
import os

import numpy as np
from PIL import Image, ImageDraw
from scipy import ndimage as ndi

# time-phase HUD blocks (1280x720): chain counter + passenger meter + Arr./Now clocks
PHASE_HUD = {"chain_clock": (870, 0, 1280, 215)}
# the rest of the cab HUD, as tight boxes (the scene shows between them): navi strip, ATC / limit badges, speed dial + limit text + stop box + G bar,
# the 車内信号 lamp panel and the 定通ポイント panel (left). --no-hud scores them too (the HUD is ranked separately in the audit note).
HUD_BOXES = {"navi": (1075, 230, 1245, 550), "badges": (1030, 545, 1250, 700), "dial": (0, 440, 295, 665), "limit_txt": (0, 395, 215, 447),
             "stop_box": (285, 540, 575, 660), "g_bar": (0, 655, 450, 720), "lamp_panel": (45, 140, 200, 290), "teitsu_panel": (0, 85, 335, 300)}


def luma(a):
    return a[..., 0] * 0.299 + a[..., 1] * 0.587 + a[..., 2] * 0.114


def sky_mask(o):
    """Smooth pixels of the original connected to the top edge, grown by 4 px."""
    L = luma(o.astype(float))
    gx = ndi.sobel(L, axis=1) / 8.0
    gy = ndi.sobel(L, axis=0) / 8.0
    g = np.hypot(gx, gy)
    smooth = ndi.uniform_filter(g, 3) < 7.0
    lab, n = ndi.label(smooth)
    top = np.unique(lab[0:3, :])
    top = top[top > 0]
    sky = np.isin(lab, top)
    # the sky is above the horizon: drop anything that is dark (shadowed wall) or far below the first 60% of the frame
    sky &= L > 90
    sky[int(o.shape[0] * 0.62):, :] = False
    sky = ndi.binary_opening(sky, iterations=2)
    return ndi.binary_dilation(sky, iterations=4)


def shift_grid(o, i, keep, patch=96, rng=4):
    """Best integer shift of the implementation against the original per textured patch (scene area only)."""
    Lo, Li = luma(o.astype(float)), luma(i.astype(float))
    H, W = Lo.shape
    res = []
    for y in range(40, H - patch - 40, patch):
        for x in range(0, W - patch, patch):
            if keep[y:y + patch, x:x + patch].mean() < 0.9:
                continue
            a = Lo[y:y + patch, x:x + patch]
            if a.std() < 12:
                continue
            best = None
            e0 = None
            for dy in range(-rng, rng + 1):
                for dx in range(-rng, rng + 1):
                    yy, xx = y + dy, x + dx
                    if yy < 0 or xx < 0 or yy + patch > H or xx + patch > W:
                        continue
                    e = np.abs(a - Li[yy:yy + patch, xx:xx + patch]).mean()
                    if dx == 0 and dy == 0:
                        e0 = e
                    if best is None or e < best[0]:
                        best = (e, dx, dy)
            res.append((x, y, e0, best))
    return res


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("orig"); ap.add_argument("impl"); ap.add_argument("name"); ap.add_argument("out")
    ap.add_argument("--blk", type=int, default=16)
    ap.add_argument("--thr", type=float, default=9.0)
    ap.add_argument("--top", type=int, default=14)
    ap.add_argument("--maskfile", default="")
    ap.add_argument("--no-sky", action="store_true")
    ap.add_argument("--no-hud", action="store_true", help="do not mask the cab HUD boxes (score the HUD too)")
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    o = np.asarray(Image.open(a.orig).convert("RGB"))
    i = np.asarray(Image.open(a.impl).convert("RGB"))
    H, W = o.shape[:2]
    keep = np.ones((H, W), bool)
    if not a.no_sky:
        keep &= ~sky_mask(o)
    for x0, y0, x1, y1 in PHASE_HUD.values():
        keep[y0:y1, x0:x1] = False
    if not a.no_hud:
        for x0, y0, x1, y1 in HUD_BOXES.values():
            keep[y0:y1, x0:x1] = False
    if a.maskfile:
        for k, (x0, y0, x1, y1) in json.load(open(a.maskfile)).items():
            if not k.startswith("_"):
                keep[y0:y1, x0:x1] = False
    D = np.abs(o.astype(int) - i.astype(int)).mean(axis=2)
    Dm = np.where(keep, D, 0.0)
    total = Dm.sum()
    print("%s: kept %.1f%% of the frame, masked MAE %.3f, full-frame MAE %.3f" % (a.name, 100 * keep.mean(), D[keep].mean(), D.mean()))

    b = a.blk
    hb, wb = H // b, W // b
    cnt = keep[:hb * b, :wb * b].reshape(hb, b, wb, b).sum(axis=(1, 3))
    sm = Dm[:hb * b, :wb * b].reshape(hb, b, wb, b).sum(axis=(1, 3))
    bm = np.where(cnt > b * b * 0.3, sm / np.maximum(cnt, 1), 0.0)
    hot = bm > a.thr
    lab, n = ndi.label(hot, structure=np.ones((3, 3)))
    clusters = []
    for k in range(1, n + 1):
        ys, xs = np.nonzero(lab == k)
        x0, x1, y0, y1 = xs.min() * b, (xs.max() + 1) * b, ys.min() * b, (ys.max() + 1) * b
        impact = sm[lab == k].sum()
        clusters.append((impact, k, x0, y0, x1, y1, len(xs), bm[lab == k].mean()))
    clusters.sort(reverse=True)

    # outputs: heat map, mask overlay
    heat = np.clip(bm * 8, 0, 255).astype(np.uint8)
    Image.fromarray(heat).resize((wb * 4, hb * 4), Image.NEAREST).save(os.path.join(a.out, a.name + "_heat.png"))
    ov = o.copy()
    ov[~keep] = (ov[~keep] * 0.3 + np.array([120, 0, 120]) * 0.7).astype(np.uint8)
    Image.fromarray(ov).save(os.path.join(a.out, a.name + "_mask.png"))

    rows = []
    print("rank id  impact%   blocks  meanBlkMAE  bbox (x0,y0,x1,y1)")
    shown = clusters[:a.top]
    for r, (imp, k, x0, y0, x1, y1, nb, mm) in enumerate(shown, 1):
        print("%4d %3d  %6.2f%%  %5d  %8.1f   (%d,%d,%d,%d)" % (r, k, 100 * imp / total, nb, mm, x0, y0, x1, y1))
        pad = 12
        X0, Y0, X1, Y1 = max(0, x0 - pad), max(0, y0 - pad), min(W, x1 + pad), min(H, y1 + pad)
        co, ci = o[Y0:Y1, X0:X1], i[Y0:Y1, X0:X1]
        cd = np.clip(np.abs(co.astype(int) - ci.astype(int)) * 3, 0, 255).astype(np.uint8)
        strip = np.concatenate([co, ci, cd], axis=1)
        sc = 2 if strip.shape[1] < 700 else 1
        im = Image.fromarray(strip)
        if sc > 1:
            im = im.resize((strip.shape[1] * sc, strip.shape[0] * sc), Image.NEAREST)
        lab_im = Image.new("RGB", (im.width, im.height + 14), (0, 0, 0))
        lab_im.paste(im, (0, 14))
        ImageDraw.Draw(lab_im).text((2, 1), "%s #%d rank %d impact %.1f%% bbox (%d,%d,%d,%d)" % (a.name, k, r, 100 * imp / total, x0, y0, x1, y1), fill=(255, 255, 0))
        rows.append(lab_im)
    if rows:
        wmax = max(r.width for r in rows)
        sheet = Image.new("RGB", (wmax, sum(r.height + 4 for r in rows)), (30, 30, 30))
        yy = 0
        for r in rows:
            sheet.paste(r, (0, yy)); yy += r.height + 4
        sheet.save(os.path.join(a.out, a.name + "_clusters.png"))
    top_share = sum(c[0] for c in shown) / total
    print("top %d clusters carry %.1f%% of the masked error sum; %d clusters in all" % (len(shown), 100 * top_share, len(clusters)))

    sg = shift_grid(o, i, keep)
    if sg:
        zero = sum(1 for (_, _, _, bst) in sg if bst[1] == 0 and bst[2] == 0)
        e0 = np.median([e for (_, _, e, _) in sg]); eb = np.median([bst[0] for (_, _, _, bst) in sg])
        print("placement: %d textured patches, best shift (0,0) in %d (%.0f%%); median patch MAE %.2f at 0 shift, %.2f at the best shift" % (
            len(sg), zero, 100.0 * zero / len(sg), e0, eb))
        off = [(x, y, bst[1], bst[2]) for (x, y, _, bst) in sg if (bst[1], bst[2]) != (0, 0)]
        if off:
            print("  shifted patches (x, y, dx, dy): " + "  ".join("(%d,%d,%+d,%+d)" % t for t in off[:12]))


if __name__ == "__main__":
    main()
