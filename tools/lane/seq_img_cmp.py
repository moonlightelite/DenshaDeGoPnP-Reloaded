#!/usr/bin/env python3
"""seq_img_cmp.py - per-tick image comparison of the ORIGINAL's sequence stops (tools/lane/orig_gldt_seq.sh: snap/<tag>/shot_N.ppm + the 2D records of that frame) with port frames.

    seq_img_cmp.py --orig-snaps DIR --orig-shots DIR --port DIR --map tagswap.json [--prefix p1_] [--shift 0] [--csv OUT.csv]

--map: {"tag": port swap} (JSON; tools of the Windows / RPi5 lanes write `sw_<swap>.ppm` into --port). For each tag the error is measured
  * over the HUD mask: the pixels covered by a hud-only record of the ORIGINAL's frame (the sprite rectangles, tools/lane/draw_stream_diff_2d.py records) - this includes whatever the
    3D scene behind a translucent sprite does, so it is a trend / spike finder (use the record diff for exact statements);
  * over the rest of the frame (the 3D scene: another GL on the Windows lane, a different camera phase ...);
and the five HUD boxes with the largest error are listed (the 40 x 40 px cells of the mask with the highest mean abs difference) so a spike can be located at once.
"""
import argparse
import json
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, ".."))
import draw_stream_diff_2d as D  # noqa: E402
import gldt_report as R  # noqa: E402


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--orig-snaps", required=True)
    ap.add_argument("--orig-shots", required=True)
    ap.add_argument("--port", required=True)
    ap.add_argument("--map", required=True)
    ap.add_argument("--prefix", default="")
    ap.add_argument("--shift", type=int, default=0)
    ap.add_argument("--csv", default=None)
    a = ap.parse_args()
    tagswap = json.load(open(a.map))
    rows = []
    for tag in sorted(tagswap, key=lambda t: int(t.split("_")[1])):
        if not tag.startswith(a.prefix):
            continue
        sw = tagswap[tag] + a.shift
        pp = os.path.join(a.port, "sw_%05d.ppm" % sw)
        sd = os.path.join(a.orig_shots, "snap", tag)
        sp = [f for f in os.listdir(sd) if f.startswith("shot_")] if os.path.isdir(sd) else []
        if not os.path.exists(pp) or not sp:
            continue
        try:
            of = D.read_ppm(os.path.join(sd, sp[0]))
            pf = D.read_ppm(pp)
            if of.shape != pf.shape:
                continue
        except Exception as ex:      # a truncated / missing frame of an interrupted run
            print("%-8s skipped (%s)" % (tag, ex))
            continue
        d0 = os.path.join(a.orig_snaps, tag)
        fr = D.frames_of(d0)
        mask = np.zeros(of.shape[:2], dtype=bool)
        if fr:
            A = D.load_records(R.load(d0, fr[-1]), True)
            for i in range(A.n):
                bx0, by0, bx1, by1 = A.bbox[i]
                x0 = int(max(0, np.floor(bx0))); x1 = int(min(1280, np.ceil(bx1))); y0 = int(max(0, np.floor(by0))); y1 = int(min(720, np.ceil(by1)))
                if x1 > x0 and y1 > y0 and (x1 - x0) * (y1 - y0) < 600 * 400:
                    mask[y0:y1, x0:x1] = True
        diff = np.abs(of.astype(np.float32) - pf.astype(np.float32)).mean(axis=2)
        hud = float(diff[mask].mean()) if mask.any() else 0.0
        rest = float(diff[~mask].mean())
        cells = []
        for cy in range(0, 720, 40):
            for cx in range(0, 1280, 40):
                m = mask[cy:cy + 40, cx:cx + 40]
                if m.sum() > 200:
                    cells.append((float(diff[cy:cy + 40, cx:cx + 40][m].mean()), cx, cy))
        cells.sort(reverse=True)
        rows.append((tag, sw, hud, rest, float(diff.mean()), int(mask.sum()), cells[:3]))
        print("%-8s swap %4d  hud-mask MAE %6.3f  rest MAE %6.3f  all %6.3f  mask px %6d  worst cells %s" % (tag, sw, hud, rest, float(diff.mean()), int(mask.sum()),
                                                                                                         " ".join("(%d,%d):%.1f" % (cx, cy, v) for v, cx, cy in cells[:3])))
    if a.csv:
        with open(a.csv, "w") as f:
            f.write("tag,swap,hud_mae,rest_mae,all_mae,mask_px\n")
            for r in rows:
                f.write("%s,%d,%.4f,%.4f,%.4f,%d\n" % r[:6])


if __name__ == "__main__":
    main()
