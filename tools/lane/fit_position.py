#!/usr/bin/env python3
"""fit_position.py TAG ORIG.png P OUTDIR [--sel 0:1] [--offset 1237.05] [--coarse 0.6] : place the implementation against one original capture.

The teleport chain of a position is P + offset, but the chain space drifts by a few centimetres to decimetres along a line (the 6989 m capture of
the audit needs +0.2 m; a step of the camera shows between two renders 2 cm apart there), and one sleeper cell is 1.25 m, so the position of a
pair is FITTED: Mac-lane renders at chain offsets -coarse..+coarse in 0.1 m steps (tools/lane/scan_offsets.sh), the minimum of the trimmed scene
error (fit_offset.py) is refined with 0.02 m steps in +-0.1 m around it, and the best frame is kept as OUTDIR/fit_<P>.png. Prints the offset.
"""
import glob
import os
import subprocess
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import fit_offset as fo  # noqa: E402
import route_audit as ra  # noqa: E402


def scan(tag, sel, p, offs, d, base):
    subprocess.run([os.path.join(HERE, "scan_offsets.sh"), tag, d, sel, "%.3f" % p] + ["%.3f" % o for o in offs],
                   check=True, env=dict(os.environ, OFFSET=str(base)), capture_output=True)


def score(orig, keep, path):
    im = np.asarray(Image.open(path).convert("RGB"))
    e = np.sort(fo.block_errors(orig, im, keep))
    k = max(1, int(len(e) * 0.6))
    return float(e[:k].mean())


def name(o):
    return ("dp" if o >= 0 else "dm") + "%.3f" % abs(o)


def main():
    a = [x for x in sys.argv[1:] if not x.startswith("--")]
    opt = {}
    for k in ("--sel", "--offset", "--coarse"):
        if k in sys.argv:
            opt[k] = sys.argv[sys.argv.index(k) + 1]
    tag, origp, p, out = a[0], a[1], float(a[2]), a[3]
    sel = opt.get("--sel", "0:1")
    base = float(opt.get("--offset", "1237.05"))
    coarse = float(opt.get("--coarse", "0.6"))
    os.makedirs(out, exist_ok=True)
    orig = np.asarray(Image.open(origp).convert("RGB"))
    keep = ~ra.sky_mask(orig)
    for x0, y0, x1, y1 in list(ra.PHASE_HUD.values()) + list(ra.HUD_BOXES.values()):
        keep[y0:y1, x0:x1] = False
    tmp = os.path.join(out, "scan_%05d" % round(p * 10))
    res = {}
    n = int(round(coarse / 0.1))
    offs = [round(0.1 * k, 3) for k in range(-n, n + 1)]
    scan(tag, sel, p, offs, tmp, base)
    for o in offs:
        res[o] = score(orig, keep, os.path.join(tmp, name(o) + ".png"))
    best = min(res, key=res.get)
    fine = [round(best + 0.02 * k, 3) for k in range(-5, 6) if k != 0]
    scan(tag, sel, p, fine, tmp, base)
    for o in fine:
        res[o] = score(orig, keep, os.path.join(tmp, name(o) + ".png"))
    best = min(res, key=res.get)
    ordered = sorted(res.items())
    print("P %.3f: best offset %+.3f m, trimmed error %.3f (offset 0: %.3f; worst of the scan %.3f)" % (p, best, res[best], res.get(0.0, float("nan")), max(res.values())))
    print("  curve: " + " ".join("%+.2f:%.1f" % (o, e) for o, e in ordered))
    Image.open(os.path.join(tmp, name(best) + ".png")).save(os.path.join(out, "fit_%05d.png" % round(p * 10)))
    with open(os.path.join(out, "fit_offsets.txt"), "a") as f:
        f.write("%.3f %+.3f %.3f %.3f\n" % (p, best, res[best], res.get(0.0, float("nan"))))
    for f in glob.glob(os.path.join(tmp, "d*.png")):
        os.remove(f)


if __name__ == "__main__":
    main()
