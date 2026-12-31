#!/usr/bin/env python3
"""over_pairs_by_frame_test.py - regression test of tools/lane/over_pairs_by_frame.py (the game-over / Continue-prompt stops paired with the port's [gmover] rows BY THE TICK).

Synthetic run: go_0 at logic frame 1000, go_10 at 1010, a static stretch of the prompt (pr_0 .. pr_3 at frames 1100 .. 1103: identical state words, which the tuple walk of seq_pause_pair.py
cannot tell apart) and the port's [gmover] rows loop 1 .. 200 on swaps 500 + loop. With --off 1 the stop at logic frame F pairs with the row loop F - 1000 + 1: go_0 -> loop 1,
go_10 -> loop 11, pr_k -> loop 101 + k, each to its own swap (not one shared row). A stop beyond the port's last row is reported unpaired; --check reports the stops whose pairing
differs from a tuple-walk pairing.
Run: python3 tests/over_pairs_by_frame_test.py
"""
import json
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
TOOL = os.path.join(HERE, "..", "tools", "lane", "over_pairs_by_frame.py")


def check(cond, msg):
    if not cond:
        print("FAIL:", msg)
        sys.exit(1)


def main():
    d = tempfile.mkdtemp()
    run = os.path.join(d, "run")
    os.makedirs(run)
    stops = [("go_0", 1000), ("go_10", 1010), ("pr_0", 1100), ("pr_1", 1101), ("pr_2", 1102), ("pr_3", 1103), ("pr_999", 1400), ("p2_5", 1005)]
    with open(os.path.join(run, "stops.jsonl"), "w") as f:
        for tag, fr in stops:
            f.write(json.dumps({"tag": tag, "frame": str(fr)}) + "\n")
    con = os.path.join(d, "console")
    with open(con, "w") as f:
        f.write("noise\n")
        for loop in range(1, 201):
            f.write("[gmover] swap=%d loop=%d main=2 title=0 cur=0 sel=0\n" % (500 + loop, loop))
    out = os.path.join(d, "pairs.json")
    ref = os.path.join(d, "ref.json")
    json.dump({"go_0": 501, "go_10": 511, "pr_0": 601, "pr_1": 601, "pr_2": 601, "pr_3": 601}, open(ref, "w"))   # a tuple walk pairs the static stretch to ONE row
    p = subprocess.run([sys.executable, TOOL, run, con, "--out", out, "--check", ref], capture_output=True, text=True)
    check(p.returncode == 0, "tool failed: " + p.stdout + p.stderr)
    pairs = json.load(open(out))
    check(pairs["go_0"] == 501 and pairs["go_10"] == 511, "go_ stops pair with the row loop = frame - go_0 frame + 1: %s" % pairs)
    check([pairs["pr_%d" % k] for k in range(4)] == [601, 602, 603, 604], "static stretch pairs one row per tick: %s" % pairs)
    check("pr_999" not in pairs and "p2_5" not in pairs, "stop past the port rows / foreign tag are not paired: %s" % pairs)
    check("1 without a [gmover] row" in p.stdout, "the unpaired stop is reported: %s" % p.stdout)
    check("3 of 6 common tags differ" in p.stdout, "--check reports the static-stretch disagreement with the tuple walk: %s" % p.stdout)
    p2 = subprocess.run([sys.executable, TOOL, run, con, "--out", out, "--off", "2"], capture_output=True, text=True)
    check(json.load(open(out))["go_0"] == 502, "--off shifts the loop: %s" % p2.stdout)
    print("over_pairs_by_frame_test: ok")


if __name__ == "__main__":
    main()
