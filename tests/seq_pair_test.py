#!/usr/bin/env python3
"""seq_pair_test.py - regression test of tools/lane/seq_pair.py (state-word pairing of the original's gate stops with the port's [start] trace lines).

A synthetic intro: the port runs sMode 1 for 5 frames, 2 for 8 (sCnt 1..8), 3 afterwards; the 'original' stops are the same sequence shifted by a constant frame offset (the
original's logic frame L = port f + 37, a different taikou read hold) and sampled every 2nd tick. The pairing must find c = -37 for every stop, paired with the port swap + shift.
Run: python3 tests/seq_pair_test.py
"""
import json
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
TOOL = os.path.join(HERE, "..", "tools", "lane", "seq_pair.py")


def port_row(f):
    mode = 1 if f <= 5 else 2 if f <= 13 else 3
    cnt = 0 if f <= 5 else f - 5 if f <= 13 else 0
    return dict(f=f, mmm=1, sMode=mode, sCnt=cnt, sWait=59, sDoor=-1 if mode >= 2 else 0, dFade=0, dCnt=0, stInt=1 if mode == 2 else 0, stMode=0, maxDisp=11, mapCnt=cnt * 3,
                openCnt=cnt, dispEnd=0, routeCnt=cnt, clk=52260, tcnt=0, tmode=1, swap=100 + f)


def main():
    d = tempfile.mkdtemp()
    with open(os.path.join(d, "console.log"), "w") as f:
        for fr in range(1, 30):
            r = port_row(fr)
            f.write("[start] " + " ".join("%s=%s" % kv for kv in r.items()) + "\n")
    with open(os.path.join(d, "stops.jsonl"), "w") as f:
        for fr in range(2, 28, 2):
            r = port_row(fr)
            rec = {"tag": "p1_%d" % fr, "frame": fr + 37, "ev_n": fr}
            for ow, pw in [("w_mmm", "mmm"), ("w_sMode", "sMode"), ("w_sCnt", "sCnt"), ("w_sWait", "sWait"), ("w_sDoor", "sDoor"), ("w_pf_mode", "dFade"), ("w_pf_work", "dCnt"),
                           ("w_si_disp", "stInt"), ("w_si_mode", "stMode"), ("w_si_max", "maxDisp"), ("w_si_mapcnt", "mapCnt"), ("w_si_open", "openCnt"), ("w_si_end", "dispEnd"),
                           ("w_si_rdisp", "routeCnt"), ("w_secs", "clk"), ("w_tcnt", "tcnt"), ("w_tcmode", "tmode")]:
                rec[ow] = str(r[pw])
            f.write(json.dumps(rec) + "\n")
    out = os.path.join(d, "pairs.txt")
    p = subprocess.run([sys.executable, TOOL, "intro", "--orig", d, "--impl-log", os.path.join(d, "console.log"), "--shift", "2", "--out", out, "--range", "100"], capture_output=True, text=True)
    sys.stdout.write(p.stdout)
    assert p.returncode == 0, p.stderr
    assert "constant offset c = -37" in p.stdout, p.stdout
    lines = [ln.split("#")[0].split() for ln in open(out)]
    assert len(lines) == 13, len(lines)
    for tag, swap in lines:
        fr = int(tag.split("_")[1])
        assert int(swap) == 100 + fr + 2, (tag, swap)
    for w in ("sMode", "sCnt", "openCnt", "clk"):
        assert "  %-9s 13 / 13" % w in p.stdout, w
    print("seq_pair_test: OK")


if __name__ == "__main__":
    main()
