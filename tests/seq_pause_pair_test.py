#!/usr/bin/env python3
"""seq_pause_pair_test.py - regression test of tools/lane/seq_pause_pair.py (the original's pause / game-over stops against the port's [pause] / [gmover] rows).

Synthetic runs:
  pause: the port opens the menu (fadeW 2 / fadeWCnt 0..3, toneFrm 1..4, cursor frame falling 15, 14, ...) and keeps two sim frames on one swap; the 'original' stops are every
         other tick of the same walk. Every stop must pair, to the swap of its tick; a stop whose tuple the port never has (tone frame 99) is reported unpaired; with --ignore-cur a
         shifted cursor phase still pairs, without it the stop does not.
  over:  the port's [gmover] rows for the standstill wait (inFrm 1..5) and the tone fade-in; the stops pair on all 19 words, an off-by-one toneFrm does not.
Run: python3 tests/seq_pause_pair_test.py
"""
import json
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
TOOL = os.path.join(HERE, "..", "tools", "lane", "seq_pause_pair.py")


def pause_row(k, swap):
    """port row k (0 based): pFunc 0, fadeW flag 2 counting 0..3 then 4, tone mode 1 frame k+1, cursor frame 15 - k"""
    return ("[pause] swap=%d loop=%d pFunc=0 menuNo=0 sel=0 selBk=0 nextSel=0 fadeW=%d/%d fadeM=2/%d tone=1/%d cur=0/%d/-1"
            % (swap, k + 1, 2 if k < 3 else 4, min(k, 3), k, k + 1, 15 - k))


def pause_stop(tag, k, cur_shift=0, tone=None):
    r = {"tag": tag, "w_p_pFunc": "0", "w_p_selMenu": "0", "w_p_fadeW": str(2 if k < 3 else 4), "w_p_fadeWCnt": str(min(k, 3)), "w_p_fadeM": "2", "w_p_fadeMCnt": str(k),
         "w_p_toneMode": "1", "w_p_toneFrm": str(k + 1 if tone is None else tone), "w_p_curFrm": str(15 - k + cur_shift), "w_p_curReg": "-1"}
    return r


def over_row(swap, loop, inf, tone_frm):
    return ("[gmover] swap=%d loop=%d main=0 title=1 cur=0 sel=0 contMde=0 contFrm=0 tone=1 toneFrm=%d in=1/%d cnt=0/0 end=0/0 tIn=%d tFl=0 tOut=0 cIn=0 cOut=0"
            % (swap, loop, tone_frm, inf, tone_frm))


def over_stop(tag, inf, tone_frm):
    return {"tag": tag, "w_go5c": "0", "w_go24": "1", "w_go2c": "0", "w_go30": "0", "w_go4c": "0", "w_goc0": "0", "w_go50": "1", "w_gobc": str(tone_frm), "w_go68": "1",
            "w_go6c": str(inf), "w_go60": "0", "w_go64": "0", "w_go48": "0", "w_go54": "0", "w_go40": str(tone_frm), "w_go00": "0", "w_go3c": "0", "w_go38": "0", "w_go28": "0"}


def run(args):
    p = subprocess.run([sys.executable, TOOL] + args, capture_output=True, text=True)
    return p.returncode, p.stdout + p.stderr


def check(cond, msg):
    if not cond:
        print("FAIL:", msg)
        sys.exit(1)


def main():
    d = tempfile.mkdtemp()
    # --- pause: 8 port rows, rows 4 and 5 share swap 204 (a double-step swap)
    swaps = [200, 201, 202, 203, 204, 204, 205, 206]
    with open(os.path.join(d, "pause.console"), "w") as f:
        f.write("noise line\n")
        for k, sw in enumerate(swaps):
            f.write(pause_row(k, sw) + "\n")
    os.makedirs(os.path.join(d, "run"), exist_ok=True)
    with open(os.path.join(d, "run", "stops.jsonl"), "w") as f:
        for k in (0, 2, 4, 6):
            f.write(json.dumps(pause_stop("pi_%d" % k, k)) + "\n")
        f.write(json.dumps({"tag": "sc_0", "w_p_pFunc": "0"}) + "\n")        # not a pause tag: ignored
    out = os.path.join(d, "pairs.json")
    rc, txt = run([os.path.join(d, "run"), os.path.join(d, "pause.console"), "--out", out])
    check(rc == 0 and "stops 4, paired 4, unpaired 0" in txt, "pause pairing: " + txt)
    pairs = json.load(open(out))
    check(pairs == {"pi_0": 200, "pi_2": 202, "pi_4": 204, "pi_6": 205}, "pause swaps %r" % pairs)
    # a stop the port never has
    with open(os.path.join(d, "run", "stops.jsonl"), "a") as f:
        f.write(json.dumps(pause_stop("pi_9", 5, tone=99)) + "\n")
    rc, txt = run([os.path.join(d, "run"), os.path.join(d, "pause.console")])
    check("paired 4, unpaired 1" in txt and "pi_9" in txt, "unpaired stop: " + txt)
    # cursor phase: shifted by one step pairs only with --ignore-cur
    with open(os.path.join(d, "run2.jsonl"), "w") as f:
        f.write(json.dumps(pause_stop("po_1", 1, cur_shift=1)) + "\n")
    os.makedirs(os.path.join(d, "run2"), exist_ok=True)
    os.replace(os.path.join(d, "run2.jsonl"), os.path.join(d, "run2", "stops.jsonl"))
    rc, txt = run([os.path.join(d, "run2"), os.path.join(d, "pause.console"), "--prefix", "po_"])
    check("paired 0, unpaired 1" in txt, "cursor shift must not pair: " + txt)
    rc, txt = run([os.path.join(d, "run2"), os.path.join(d, "pause.console"), "--prefix", "po_", "--ignore-cur"])
    check("paired 1, unpaired 0" in txt, "--ignore-cur must pair: " + txt)
    # --- game over
    with open(os.path.join(d, "over.console"), "w") as f:
        for k in range(6):
            f.write(over_row(300 + k, k + 1, 120, k + 1) + "\n")
    os.makedirs(os.path.join(d, "run3"), exist_ok=True)
    with open(os.path.join(d, "run3", "stops.jsonl"), "w") as f:
        for k in (0, 3, 5):
            f.write(json.dumps(over_stop("go_%d" % k, 120, k + 1)) + "\n")
    out = os.path.join(d, "over.json")
    rc, txt = run(["--kind", "over", os.path.join(d, "run3"), os.path.join(d, "over.console"), "--out", out])
    check("stops 3, paired 3, unpaired 0" in txt, "over pairing: " + txt)
    check(json.load(open(out)) == {"go_0": 300, "go_3": 303, "go_5": 305}, "over swaps")
    with open(os.path.join(d, "run3", "stops.jsonl"), "a") as f:
        f.write(json.dumps(over_stop("go_7", 120, 17)) + "\n")      # toneFrm the port never has
    rc, txt = run(["--kind", "over", os.path.join(d, "run3"), os.path.join(d, "over.console")])
    check("paired 3, unpaired 1" in txt and "go_7" in txt, "over unpaired: " + txt)
    print("seq_pause_pair_test: OK")


if __name__ == "__main__":
    main()
