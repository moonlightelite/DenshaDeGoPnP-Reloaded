#!/usr/bin/env python3
"""nat_lever_table_test.py - tools/lane/nat_lever_table.py on a synthetic timeline.csv: live (mmm 2) runs become segments, a pause / result walk splits them, an L gap is filled and counted."""
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
TOOL = os.path.join(HERE, "..", "tools", "lane", "nat_lever_table.py")

ROWS = [
    # L, mmm, secs, tcnt, notch, brake, rundist
    (10, 1, 50, 0, 0, 9, 0.0),     # intro
    (11, 1, 50, 0, 0, 9, 0.0),
    (12, 2, 100, 0, 0, 0, 0.0),    # live
    (13, 2, 100, 1, 5, 0, 0.1),
    (14, 2, 100, 2, 5, 0, 0.2),
    (15, 7, 100, 2, 5, 0, 0.2),    # pause menu: not live
    (16, 2, 100, 3, 5, 0, 0.3),    # resumed: a new segment
    (18, 2, 100, 5, 0, 3, 0.4),    # L 17 missing: the gap tick is filled (previous lever, clock + 1)
    (19, 3, 100, 6, 0, 9, 0.4),    # result walk
]


def main():
    with tempfile.TemporaryDirectory() as d:
        tl = os.path.join(d, "timeline.csv")
        with open(tl, "w") as f:
            f.write("L,t_us,ev,mmm,secs,tcnt,notch,brake,rundist,life,acomp\n")
            for (L, mmm, secs, tcnt, notch, brake, rd) in ROWS:
                f.write("%d,%d,-1,%d,%d,%d,%d,%d,%g,%d,%g\n" % (L, L * 16000, mmm, secs, tcnt, notch, brake, rd, 100 - L, L * 0.001))
        out = os.path.join(d, "lever.txt")
        r = subprocess.run([sys.executable, "-I", TOOL, tl, "-o", out, "--summary"], capture_output=True, text=True)
        assert r.returncode == 0, r.stderr
        txt = open(out).read().splitlines()
        assert txt[0].startswith("#")
        body = txt[1:]
        # columns: secs tcnt notch brake life acomp swayX swayY roty (the synthetic timeline has no sway / roty registers: 0); `tail k` = the rows after the segment up to the next live one (the pause row L 15
        # after segment 0; the result-walk row L 19 after segment 1), which carry the same pins outside the live frames
        assert body == ["seg 0", "100 0 0 0 88 0.012 0 0 0", "100 1 5 0 87 0.013 0 0 0", "100 2 5 0 86 0.014 0 0 0", "tail 0", "100 2 5 0 85 0.015 0 0 0",
                        "seg 1", "100 3 5 0 84 0.016 0 0 0", "100 4 5 0 84 0.016 0 0 0", "100 5 0 3 82 0.018 0 0 0", "tail 1", "100 6 0 9 81 0.019 0 0 0"], body
        assert "segments 2" in r.stdout and "L gaps inside segments: 1" in r.stdout, r.stdout
    # the sway offset rule of GameViewProc 0x1dca7e..0x1dcb04: an oscillator counts only while its amplitude is not zero (a stale out of a finished one is not applied; a negative osc3 amplitude is cleared first)
    sys.path.insert(0, os.path.dirname(TOOL))
    import nat_lever_table as T
    assert T.sway_xy({"amp1": "0", "out1": "0.5", "amp3": "0", "out3": "0.4", "amp2": "0", "out2": "0.0133"}) == (0.0, 0.0)
    assert T.sway_xy({"amp1": "0.02", "out1": "0.5", "amp3": "-1", "out3": "0.4", "amp2": "0.15", "out2": "0.0133"}) == (0.5, 0.0133)
    assert T.sway_xy({"amp1": "0", "out1": "0.5", "amp3": "0.1", "out3": "0.4", "amp2": "0.15", "out2": "0.0133"}) == (0.0, 0.0133 + 0.4)
    print("nat_lever_table_test OK")


if __name__ == "__main__":
    main()
