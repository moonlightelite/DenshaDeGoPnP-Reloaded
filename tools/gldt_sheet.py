#!/usr/bin/env python3
"""gldt_sheet.py ALIGN_DIR ORIG.png IMPL.png OUT_PREFIX [--top 24] [--per-sheet 8]

Contact sheets from a gldt_align.py output directory: for the largest original draws (visible pixels) one row
each: [original crop of the draw's visible bbox with the region tinted | implementation crop of the same box |
absolute difference x4], labelled with the draw index, texture class, state and the MAE. Written to
OUT_PREFIX_N.png (N = sheet number)."""
import argparse
import csv
import os
import sys

import numpy as np


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("align_dir")
    ap.add_argument("orig_png")
    ap.add_argument("impl_png")
    ap.add_argument("out_prefix")
    ap.add_argument("--top", type=int, default=24)
    ap.add_argument("--per-sheet", type=int, default=8)
    ap.add_argument("--tile", type=int, default=300)
    a = ap.parse_args()
    from PIL import Image, ImageDraw
    ids = np.load(os.path.join(a.align_dir, "orig_ids.npy"))
    oimg = Image.open(a.orig_png).convert("RGB").resize((ids.shape[1], ids.shape[0]))
    iimg = Image.open(a.impl_png).convert("RGB").resize((ids.shape[1], ids.shape[0]))
    rows = list(csv.DictReader(open(os.path.join(a.align_dir, "orig_draws.csv"))))
    rows = [r for r in rows if int(r["visible_px"]) > 0]
    rows.sort(key=lambda r: -int(r["visible_px"]))
    rows = rows[: a.top]
    T = a.tile
    sheets = []
    for s0 in range(0, len(rows), a.per_sheet):
        chunk = rows[s0:s0 + a.per_sheet]
        sheet = Image.new("RGB", (T * 3 + 8, (T + 22) * len(chunk)), (20, 20, 20))
        dr = ImageDraw.Draw(sheet)
        for k, r in enumerate(chunk):
            n = None
            x0, y0, x1, y1 = [int(v) for v in r["vbbox"].split(",")]
            # find the id-buffer index of this draw: rows are in draw order so idx == fd position
            idx = int(r["idx"])
            m = ids == idx
            pad = 6
            bx0, by0, bx1, by1 = max(x0 - pad, 0), max(y0 - pad, 0), min(x1 + pad, ids.shape[1]), min(y1 + pad, ids.shape[0])
            ocrop = np.asarray(oimg)[by0:by1, bx0:bx1].astype(np.float32)
            icrop = np.asarray(iimg)[by0:by1, bx0:bx1].astype(np.float32)
            mc = m[by0:by1, bx0:bx1]
            ot = ocrop.copy()
            ot[mc] = ot[mc] * 0.6 + np.array([255, 0, 255], dtype=np.float32) * 0.4
            diff = np.clip(np.abs(ocrop - icrop) * 4, 0, 255)
            h, w = ocrop.shape[:2]
            sc = min(T / max(w, 1), T / max(h, 1))
            size = (max(int(w * sc), 1), max(int(h * sc), 1))
            for j, arr in enumerate((ot, icrop, diff)):
                tile = Image.fromarray(arr.astype(np.uint8)).resize(size, Image.NEAREST)
                sheet.paste(tile, (j * (T + 4), k * (T + 22) + 20))
            dr.text((4, k * (T + 22) + 4), "draw %s %s %s px=%s mae=%s tex=%s | state B%s D%s/%s C%s col=%s aref=%s" % (
                r["idx"], r["call"], r["class"], r["visible_px"], r["mae"], r["tex0"][:40], r["blend"], r["depth"], r["dmask"], r["cull"], r["uColor"], r["uAlphaRef"]), fill=(255, 255, 0))
        path = "%s_%d.png" % (a.out_prefix, len(sheets))
        sheet.save(path)
        sheets.append(path)
    print("\n".join(sheets))


if __name__ == "__main__":
    sys.exit(main())
