#!/usr/bin/env python3
"""Frame A/B metrics: original capture vs implementation capture.

Usage: ab_frame_metrics.py ORIG.png IMPL.png OUTPREFIX [--tile 40] [--top 12]

Writes:
  OUTPREFIX.json        global + per-tile metrics, grayness, mean colours
  OUTPREFIX_heat.png    per-pixel absolute difference (gain x4)
  OUTPREFIX_sbs.png     original | implementation, worst tiles outlined

Both captures must have the same size (1280x720 for the menu and in-game A/B).
A mismatch is an error unless --allow-resize is given, which resizes the
implementation frame and records impl_resized=true in the JSON.

grayness = mean over pixels of |R-G| + |G-B|. A pure grayscale frame scores 0;
the colour-loss defect reported for the in-game scene shows up as a value
near 0 on the implementation side while the original scores well above 0.
identical_tiles_pct = share of tiles whose mean absolute difference is below 0.5.
"""
import argparse
import json

import numpy as np
from PIL import Image, ImageDraw


def load(path):
    return Image.open(path).convert("RGB")


def grayness(a):
    f = a.astype(np.int16)
    return float(np.mean(np.abs(f[..., 0] - f[..., 1]) + np.abs(f[..., 1] - f[..., 2])))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("orig")
    ap.add_argument("impl")
    ap.add_argument("out")
    ap.add_argument("--tile", type=int, default=40)
    ap.add_argument("--top", type=int, default=12)
    ap.add_argument("--allow-resize", action="store_true")
    args = ap.parse_args()

    o = load(args.orig)
    i = load(args.impl)
    resized = False
    if i.size != o.size:
        if not args.allow_resize:
            raise SystemExit(
                f"size mismatch: orig {o.size} vs impl {i.size} "
                "(pass --allow-resize to compare anyway)")
        i = i.resize(o.size, Image.LANCZOS)
        resized = True

    A = np.asarray(o).astype(np.int16)
    B = np.asarray(i).astype(np.int16)
    D = np.abs(A - B)
    H, W = D.shape[:2]
    mae = float(D.mean())
    rmse = float(np.sqrt(((A - B) ** 2).mean()))
    psnr = float(20 * np.log10(255.0 / rmse)) if rmse > 0 else float("inf")
    d_pix = D.sum(axis=2) / 3.0

    t = args.tile
    tiles = []
    for ty in range(H // t):
        for tx in range(W // t):
            blk = d_pix[ty * t:(ty + 1) * t, tx * t:(tx + 1) * t]
            tiles.append({"x": tx * t, "y": ty * t, "mad": round(float(blk.mean()), 3)})
    worst = sorted(tiles, key=lambda r: -r["mad"])[: args.top]

    result = {
        "orig": args.orig,
        "impl": args.impl,
        "orig_size": list(o.size),
        "impl_size": list(Image.open(args.impl).size),
        "impl_resized": resized,
        "mae": round(mae, 3),
        "rmse": round(rmse, 3),
        "psnr_db": round(psnr, 2),
        "grayness_orig": round(grayness(A), 3),
        "grayness_impl": round(grayness(B), 3),
        "mean_rgb_orig": [round(float(v), 2) for v in A.reshape(-1, 3).mean(axis=0)],
        "mean_rgb_impl": [round(float(v), 2) for v in B.reshape(-1, 3).mean(axis=0)],
        "identical_tiles_pct": round(100.0 * sum(1 for r in tiles if r["mad"] < 0.5) / len(tiles), 2),
        "tile_px": t,
        "worst_tiles": worst,
    }
    with open(args.out + ".json", "w") as f:
        json.dump(result, f, indent=2)

    heat = np.clip(D * 4, 0, 255).astype(np.uint8)
    Image.fromarray(heat).save(args.out + "_heat.png")

    sbs = Image.new("RGB", (W * 2 + 8, H), (255, 0, 255))
    sbs.paste(o, (0, 0))
    sbs.paste(i, (W + 8, 0))
    dr = ImageDraw.Draw(sbs)
    for r in worst:
        x, y = r["x"], r["y"]
        dr.rectangle([x, y, x + t - 1, y + t - 1], outline=(255, 0, 0))
        dr.rectangle([W + 8 + x, y, W + 8 + x + t - 1, y + t - 1], outline=(255, 0, 0))
    sbs.save(args.out + "_sbs.png")

    keys = ("mae", "rmse", "psnr_db", "grayness_orig", "grayness_impl",
            "identical_tiles_pct", "impl_resized")
    print(json.dumps({k: result[k] for k in keys}))


if __name__ == "__main__":
    main()
