#!/usr/bin/env python3
"""intro_shots_bywait.py - picture comparison of the departure intro by morimori_wait.

  intro_shots_bywait.py list ORIG_RUN_DIR [--step N]                 the original's thumbnails: sWait of each, thinned to every Nth (default 1)
  intro_shots_bywait.py swaps ORIG_RUN_DIR [--lag L] W...            the implementation's DGF_SHOT_SWAPS list for those sWait values (swap = sWait - L + 1)
  intro_shots_bywait.py compare ORIG_RUN_DIR IMPL_DIR IMPL_LOG [--lag L] [--sheet out.png]
                                                                      mean absolute difference (0..255, 160x90 thumbnails) of every original thumbnail
                                                                      that has an implementation thumbnail of the same sWait; --sheet writes a side-by-side
                                                                      sheet of the worst few

ORIG_RUN_DIR holds fp.log and shots/f######.ppm (tools/lane/orig_intro_frames.sh); IMPL_DIR holds sw_#####.ppm (DGF_SHOT_SWAPS with
DGF_SHOT_SWAPS_DIV=8) and IMPL_LOG is the implementation's stderr with [start] f=N fc=C lines (DGF_START_TRACE) and [swshot] lines. The original's game
frame is its startMapFunc morimori_wait, which advances by one per game frame; the implementation's [start] line f=N carries sWait = N - 1.
The original's presenter runs behind the game thread: its thumbnail of sWait w shows the game frame w - L with L = 5 on the lane (tools/lane/intro_lag.py
measures it: the best-matching implementation picture of every thumbnail of the fade-in and the panel is 5 frames earlier); --lag 5 pairs them so.
"""
import os
import re
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import intro_timeline as tl  # noqa: E402


def read_ppm(path):
    with open(path, "rb") as f:
        assert f.readline().strip() == b"P6"
        w, h = map(int, f.readline().split())
        f.readline()
        return np.frombuffer(f.read(), dtype=np.uint8).reshape(h, w, 3).astype(np.int32)


def orig_shots(run):
    """sWait -> (thumbnail path, the row), the first thumbnail of each sWait (mainMapMode 1 or 2 rows only)."""
    out = {}
    for r in tl.parse_orig(run + "/fp.log"):
        if r.get("kind") != "S" or "shot" not in r or int(r.get("mmm", "-1")) not in (1, 2):
            continue
        w = int(r.get("sWait", "0"))
        if w not in out:
            out[w] = (run + "/shots/" + r["shot"], r)
    return out


def impl_by_wait(impl_dir, log):
    """sWait -> sw_#####.ppm: the [start] line f=N (sWait = N - 1) of the sim frame submitted as swap fc + 1."""
    byfc = {}
    for line in open(log, errors="replace"):
        m = re.search(r"\[start\] f=(\d+) fc=(\d+) .* sWait=(\d+)", line)
        if m:
            byfc[int(m.group(2))] = int(m.group(3))
    out = {}
    for line in open(log, errors="replace"):
        m = re.search(r"\[swshot\] n=(\d+) swap=(\d+) -> (\S+)", line)
        if m and (int(m.group(2)) - 1) in byfc:
            out[byfc[int(m.group(2)) - 1]] = impl_dir + "/" + m.group(3).split("/")[-1]
    return out


def main(argv):
    if len(argv) < 3:
        print(__doc__)
        return 2
    cmd, run = argv[1], argv[2]
    if cmd == "list":
        step = 1
        if "--step" in argv:
            step = int(argv[argv.index("--step") + 1])
        shots = orig_shots(run)
        ws = sorted(shots)
        print(" ".join(str(w) for w in ws[::step]))
        print("# %d thumbnails" % len(ws))
    elif cmd == "swaps":
        lag = int(argv[argv.index("--lag") + 1]) if "--lag" in argv else 0
        ws = [a for i, a in enumerate(argv[3:], start=3) if a != "--lag" and argv[i - 1] != "--lag"]
        print(",".join(str(max(1, int(w) - lag + 1)) for w in ws))
    elif cmd == "compare":
        impl_dir, log = argv[3], argv[4]
        lag = int(argv[argv.index("--lag") + 1]) if "--lag" in argv else 0
        shots = orig_shots(run)
        impl = impl_by_wait(impl_dir, log)
        rows = []
        for w in sorted(shots):
            if (w - lag) in impl and os.path.exists(impl[w - lag]):
                a = read_ppm(shots[w][0])
                b = read_ppm(impl[w - lag])
                if a.shape != b.shape:
                    continue
                rows.append((w, float(np.abs(a - b).mean()), shots[w][0], impl[w - lag]))
        for w, mae, _, _ in rows:
            print("sWait=%d mae=%.2f" % (w, mae))
        if rows:
            print("compared %d pictures: mean %.2f, max %.2f (sWait %d)" % (len(rows), sum(r[1] for r in rows) / len(rows), max(r[1] for r in rows),
                                                                         max(rows, key=lambda r: r[1])[0]))
        if "--sheet" in argv and rows:
            from PIL import Image
            worst = sorted(rows, key=lambda r: -r[1])[:6]
            sheet = Image.new("RGB", (320, 90 * len(worst)))
            for k, (w, mae, a, b) in enumerate(worst):
                sheet.paste(Image.fromarray(read_ppm(a).astype(np.uint8)), (0, 90 * k))
                sheet.paste(Image.fromarray(read_ppm(b).astype(np.uint8)), (160, 90 * k))
            sheet.save(argv[argv.index("--sheet") + 1])
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
