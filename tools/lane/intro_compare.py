#!/usr/bin/env python3
"""intro_compare.py - picture-by-picture comparison of the departure intro: the original's frame_probe thumbnails against the
implementation's DGF_SHOT_SWAPS thumbnails (DGF_SHOT_SWAPS_DIV, the same box filter), aligned on game frame 1 = the first frame of
startMapFunc (mainMapMode 1).

  intro_compare.py ORIG_RUN_DIR IMPL_DIR IMPL_CONSOLE_LOG [--first N] [--shift S]

ORIG_RUN_DIR holds fp.log and shots/f######.ppm (tools/lane/orig_intro_frames.sh); IMPL_DIR holds sw_#####.ppm and IMPL_CONSOLE_LOG is the
implementation's stderr with [start] f=N lines (DGF_START_TRACE) and [swshot] n=.. lines. Prints, per game frame, the mean luma of both
thumbnails and their mean absolute difference (0..255), plus a coarse description (black / scene / bars).
"""
import re
import sys

import numpy as np


def read_ppm(path):
    with open(path, "rb") as f:
        assert f.readline().strip() == b"P6"
        w, h = map(int, f.readline().split())
        f.readline()
        return np.frombuffer(f.read(), dtype=np.uint8).reshape(h, w, 3).astype(np.int32)


def luma(a):
    return float((0.299 * a[:, :, 0] + 0.587 * a[:, :, 1] + 0.114 * a[:, :, 2]).mean())


def orig_frames(run):
    """game frame k (1-based, k = 1 the first swap with mainMapMode 1) -> thumbnail path. A frame's picture is the swap that presented it; the
    swaps whose counters did not move are the same game frame (intro_timeline.game_frames), the picture of the first of them is used."""
    sys.path.insert(0, __import__("os").path.dirname(__import__("os").path.abspath(__file__)))
    import intro_timeline as tl
    rows = tl.parse_orig(run + "/fp.log")
    fr, _how = tl.game_frames(rows)
    i0 = tl.first_start(fr)
    out = {}
    if i0 is None:
        return out
    for k, r in enumerate(fr[i0:], start=1):
        if "shot" in r:
            out[k] = run + "/shots/" + r["shot"]
    return out


def impl_frames(impl_dir, log):
    """game frame f -> sw_#####.ppm. The trace line [start] f=N fc=C is printed at the end of sim frame N when the main thread has submitted C frames
    before it; the capture of swap S shows the S-th submitted frame (the 1:1 submit / present order of the fixed-step run), i.e. fc = S - 1."""
    byfc = {}
    for line in open(log, errors="replace"):
        m = re.search(r"\[start\] f=(\d+) fc=(\d+)", line)
        if m:
            byfc[int(m.group(2))] = int(m.group(1))
    out = {}
    for line in open(log, errors="replace"):
        m = re.search(r"\[swshot\] n=(\d+) swap=(\d+) -> (\S+)", line)
        if m and (int(m.group(2)) - 1) in byfc:
            out[byfc[int(m.group(2)) - 1]] = impl_dir + "/" + m.group(3).split("/")[-1]
    return out


def main():
    if len(sys.argv) < 4:
        print(__doc__)
        return 2
    run, impl_dir, log = sys.argv[1:4]
    first = int(sys.argv[sys.argv.index("--first") + 1]) if "--first" in sys.argv else 1
    shift = int(sys.argv[sys.argv.index("--shift") + 1]) if "--shift" in sys.argv else 0
    o = orig_frames(run)
    i = impl_frames(impl_dir, log)
    print("# orig thumbnails: %d, impl thumbnails: %d" % (len(o), len(i)))
    print("%5s %8s %8s %8s" % ("f", "lumaO", "lumaI", "mae"))
    for k in sorted(o):
        if k < first:
            continue
        kk = k + shift
        if kk not in i:
            continue
        a, b = read_ppm(o[k]), read_ppm(i[kk])
        if a.shape != b.shape:
            print("%5d shape %s vs %s" % (k, a.shape, b.shape))
            continue
        print("%5d %8.1f %8.1f %8.2f" % (k, luma(a), luma(b), float(np.abs(a - b).mean())))
    return 0


if __name__ == "__main__":
    sys.exit(main())
