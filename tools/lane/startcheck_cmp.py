#!/usr/bin/env python3
"""startcheck_cmp.py ORIG.png PORT [SBS.png] | --best ORIG.png PORT_DIR [N]

Compare a frame of the ORIGINAL's Start Check (a PNG from tools/lane/orig_startcheck_capture.sh, 1280x720) with a frame of the port (a PPM / PNG of the
same size): MAE and the count of pixels off by more than 16 per region of the screen (the title ring and its two labels, the exam art = ellipse +
controller + arrows + label, the two cross lines, the footer ticker, everything). The optional third argument writes original | port | 4x difference side by side.

--best ORIG.png PORT_DIR [N]: list the N (default 3) frames of PORT_DIR (every *.ppm / *.png) closest to ORIG in the art region, i.e. which port frame
shows the same exam frame as the original's stop.
"""
import glob
import os
import sys

import numpy as np
from PIL import Image

# 1280 x 720 screen: the 600 x 420 menu canvas is drawn at 720 / 420 = 1.7143 and centred (x offset 125.7)
REGIONS = {
    "full": (0, 0, 1280, 720),
    "title": (126, 0, 760, 230),
    "art": (190, 130, 1090, 600),
    "vline": (632, 0, 646, 720),
    "hline": (126, 370, 1154, 384),
    "ticker": (126, 656, 1154, 720),
}


def load(path):
    return np.asarray(Image.open(path).convert("RGB")).astype(np.int16)


def region_stats(o, p):
    d = np.abs(o - p).mean(axis=2)
    out = {}
    for k, (x0, y0, x1, y1) in REGIONS.items():
        r = d[y0:y1, x0:x1]
        out[k] = (float(r.mean()), int((r > 16).sum()))
    return out, d


def main():
    a = sys.argv[1:]
    if a and a[0] == "--best":
        o = load(a[1])
        n = int(a[3]) if len(a) > 3 else 3
        scored = []
        for f in sorted(glob.glob(os.path.join(a[2], "*.ppm")) + glob.glob(os.path.join(a[2], "*.png"))):
            p = load(f)
            if p.shape != o.shape:
                continue
            x0, y0, x1, y1 = REGIONS["art"]
            scored.append((float(np.abs(o[y0:y1, x0:x1] - p[y0:y1, x0:x1]).mean()), f))
        for s, f in sorted(scored)[:n]:
            print("%8.3f %s" % (s, f))
        return
    o, p = load(a[0]), load(a[1])
    assert o.shape == p.shape, (o.shape, p.shape)
    st, d = region_stats(o, p)
    print(os.path.basename(a[0]), "vs", os.path.basename(a[1]), "|", " | ".join("%s MAE %.3f (n>16 %d)" % (k, v[0], v[1]) for k, v in st.items()))
    if len(a) > 2:
        h, w, _ = o.shape
        heat = np.clip(d * 4, 0, 255).astype(np.uint8)
        s = Image.new("RGB", (w // 2 * 3, h // 2))
        s.paste(Image.fromarray(o.astype(np.uint8)).resize((w // 2, h // 2)), (0, 0))
        s.paste(Image.fromarray(p.astype(np.uint8)).resize((w // 2, h // 2)), (w // 2, 0))
        s.paste(Image.fromarray(heat).convert("RGB").resize((w // 2, h // 2)), (w, 0))
        s.save(a[2])


if __name__ == "__main__":
    main()
