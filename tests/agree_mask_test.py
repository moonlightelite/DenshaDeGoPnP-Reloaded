#!/usr/bin/env python3
"""agree_mask_test.py - regression test of tools/lane/agree_mask.py, orig_tick_match.py and series_cmp.py (the start-frame residual method, local/research/start_frame_residual_2026-11-12.md).

Synthetic 1280 x 720 frames: original A is flat grey; original B differs from A in a "cloud" box and a "life" box (harness phase); the port differs from A in the cloud box (phase, must be
excluded), in a "fence" box that lies on pixels where A and B agree (must be counted: 40 x 20 px, 30 levels) and in one pixel of the life box (excluded). agree_mask must report exactly the
fence pixels, orig_tick_match must report 0.00 for a stop equal to the reference and a positive error for a stop that differs in the badge box, series_cmp must find the best swap.
Run: python3 tests/agree_mask_test.py   (numpy + scipy + PIL; exit 77 without them)
"""
import json
import os
import re
import subprocess
import sys
import tempfile

try:
    import numpy as np
    from PIL import Image
    import scipy  # noqa: F401
except ImportError:
    sys.exit(77)

HERE = os.path.dirname(os.path.abspath(__file__))
LANE = os.path.join(HERE, "..", "tools", "lane")


def save(path, arr):
    Image.fromarray(arr.astype(np.uint8)).save(path)


def run(*argv):
    return subprocess.run([sys.executable, "-I"] + list(argv), capture_output=True, text=True, check=True).stdout


def main():
    d = tempfile.mkdtemp()
    a = np.full((720, 1280, 3), 100, np.uint8)
    b = a.copy()
    b[100:200, 100:300] = 160          # clouds differ between the originals
    b[95:130, 900:1200] = 40           # life icons differ between the originals
    port = a.copy()
    port[100:200, 100:300] = 130       # port clouds: harness phase, excluded
    port[400:420, 500:540] = 130       # fence box on agreeing pixels: 800 px, 30 levels
    port[110, 1000] = 0                # inside the life box: excluded
    save(os.path.join(d, "a.png"), a)
    save(os.path.join(d, "b.png"), b)
    save(os.path.join(d, "p.png"), port)
    out = run(os.path.join(LANE, "agree_mask.py"), os.path.join(d, "a.png"), os.path.join(d, "b.png"), os.path.join(d, "p.png"))
    m = re.search(r"differing px (\d+), >2: (\d+), >8: (\d+), >32: (\d+)", out)
    assert m and (int(m.group(1)), int(m.group(2)), int(m.group(3)), int(m.group(4))) == (800, 800, 800, 0), out
    assert re.search(r"x\s+498\.\.\s+542 y\s+398\.\.\s*422", out), out
    expect_agree = 1280 * 720 - 100 * 200 - 35 * 300
    assert ("pixels where both originals agree: %d of 921600" % expect_agree) in out, out

    # orig_tick_match: a run directory with two stops (sMode 3): one equals the reference, one differs in the badge box
    run_dir = os.path.join(d, "run")
    os.makedirs(os.path.join(run_dir, "shots", "snap", "p2_0"))
    os.makedirs(os.path.join(run_dir, "shots", "snap", "p2_6"))
    ref = a.copy()
    other = a.copy()
    other[560:600, 1050:1200] = 200
    save(os.path.join(run_dir, "shots", "snap", "p2_0", "shot_1.ppm"), ref)
    save(os.path.join(run_dir, "shots", "snap", "p2_6", "shot_7.ppm"), other)
    with open(os.path.join(run_dir, "stops.jsonl"), "w") as f:
        f.write(json.dumps({"tag": "p2_0", "w_sCnt": "480", "w_sMode": "3", "w_secs": "52248", "w_tcnt": "0"}) + "\n")
        f.write(json.dumps({"tag": "p2_6", "w_sCnt": "486", "w_sMode": "3", "w_secs": "52248", "w_tcnt": "6"}) + "\n")
    out = run(os.path.join(LANE, "orig_tick_match.py"), os.path.join(d, "a.png"), run_dir)
    lines = [ln for ln in out.splitlines() if ln.startswith("p2_")]
    assert len(lines) == 2 and "badges=0.00" in lines[0], out
    err = float(re.search(r"badges=([0-9.]+)", lines[1]).group(1))
    assert err > 1.0, out

    # series_cmp: swap 2 equals the reference, swap 1 and 3 differ in the clock box
    sd = os.path.join(d, "series")
    os.makedirs(sd)
    for n, v in ((1, 90), (2, 100), (3, 110)):
        f = a.copy()
        f[150:200, 900:1200] = v
        save(os.path.join(sd, "sw_%05d.ppm" % n), f)
    out = run(os.path.join(LANE, "series_cmp.py"), os.path.join(d, "a.png"), sd, "--rois", "clocks")
    assert "clocks=0.0000@2" in out, out
    print("agree_mask_test: all checks passed")


if __name__ == "__main__":
    main()
