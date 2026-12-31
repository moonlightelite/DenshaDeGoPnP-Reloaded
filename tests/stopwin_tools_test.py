#!/usr/bin/env python3
"""stopwin_tools_test.py - the stop-window census tools (2026-11-12): the STOPWIN block of tools/lane/orig_nat_census.sh (plan lines, hold logic), tools/lane/weather_extra_words.h (word list
well-formed, no name clash with the nat word set) and tools/lane/rand_pair.py (per-tick libc rand() draw counts, original against port) on a synthetic hold. Pure python."""
import csv
import os
import re
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
LANE = os.path.join(HERE, "..", "tools", "lane")
FAILS = []


def check(cond, msg):
    print("[%s] %s" % ("PASS" if cond else "FAIL", msg))
    if not cond:
        FAILS.append(msg)


def driver_block():
    """The STOPWIN definitions of the driver (from the `# STOPWIN=` comment to the DENSE comment) as executable python."""
    txt = open(os.path.join(LANE, "orig_nat_census.sh")).read()
    a = txt.index("SW_EVS = sorted(")
    b = txt.index("# DENSE=a:N[,a:N...]")
    return txt[a:b]


def test_plan_lines():
    env = {"STOPWIN": "60,215,900", "STOPWIN_PRE": "14"}
    old = dict(os.environ)
    os.environ.update(env)
    try:
        ns = {"os": os, "re": re, "time": time, "leg_no": 0}
        exec(driver_block(), ns)
    finally:
        os.environ.clear()
        os.environ.update(old)
    lines = ns["sw_plan_lines"]()
    check(lines[0] == "arm gc 0x100 301", "leg 0 (before the first departure) uses the leg-1 token: %r" % lines[0])
    check("rule EV 46 swp1_0" in lines and "rule EV 60 swa1_0" in lines, "ring 0: pre-rule 14 frames before, ring rule at ev 60")
    check("rule EV 201 swp1_1" in lines and "rule EV 215 swa1_1" in lines and "rule EV 886 swp1_2" in lines and "rule EV 900 swa1_2" in lines, "rings 1 and 2")
    check(not any(l.startswith("glarm") or l.endswith(" gl") for l in lines), "no gate-owned GL arming (the driver owns the arm file)")
    ns["leg_no"] = 3
    check(ns["sw_plan_lines"]()[0] == "arm gc 0x100 303" and "swa3_2" in " ".join(ns["sw_plan_lines"]()), "leg 3: own token and tags (a new token re-arms the gate)")
    check(ns["sw_hold"](3) is True, "the walk is held (no Return) while the rings are pending")
    ns["SW_DONE"][3] = True
    check(ns["sw_hold"](3) is False, "released once the last ring is taken")
    # arming that never fires: the Return skip resumes after STOPWIN_ARM_TMO
    ns["SW_T0"][4] = time.time() - 100
    check(ns["sw_hold"](4) is False, "no rule fired 45 s into the standstill: Returns resume")
    ns["SW_T0"][5] = time.time()
    check(ns["sw_hold"](5) is True, "a fresh standstill is held")


def test_words_file():
    p = os.path.join(LANE, "weather_extra_words.h")
    txt = open(p).read()
    names = re.findall(r'\{"([A-Za-z0-9_]+)",\s*(0x[0-9a-f]+),\s*\'([ifx])\'\}', txt)
    check(len(names) == 12, "12 weather words: %d" % len(names))
    base = ""
    for f in ("cam_words.h", "nat_extra_words.h"):
        base += open(os.path.join(LANE, f)).read()
    base_names = set(re.findall(r'\{"([A-Za-z0-9_]+)",\s*0x[0-9a-f]+', base))
    check(not ({n for n, _, _ in names} & base_names), "no name clash with the nat word set")
    check(all(0x6d43d0 <= int(a, 16) <= 0x6d4420 for _, a, _ in names), "addresses inside the 0x6d43d0 .. 0x6d4420 weather block")


def test_rand_pair():
    with tempfile.TemporaryDirectory() as d:
        # original: 4 live rows (mmm 2), sys 10..13; draws per tick 1, 3, 1, 1 (cumulative 1, 4, 5, 6)
        with open(os.path.join(d, "timeline.csv"), "w", newline="") as f:
            w = csv.writer(f)
            w.writerow(["L", "mmm", "sys"])
            for i in range(4):
                w.writerow([100 + i, 2, 10 + i])
        idx = 0
        with open(os.path.join(d, "rand.log"), "w") as f:
            for tick, n in enumerate([1, 3, 1, 1]):
                for _ in range(n):
                    f.write("R %d %d %d 0 0 0xffffffff 6 0 1 0 0x1b1c9d 0x0 0x0 0x0 0\n" % (idx, 1000 + idx, 10 + tick))
                    idx += 1
        # port: the same draws, except tick 3 draws one more
        con = os.path.join(d, "console.txt")
        with open(con, "w") as f:
            cum = 0
            for j, n in enumerate([1, 3, 1, 2]):
                cum += n
                f.write("[nat] f=%d swap=0 seg=0 j=%d mmm=2 sMode=4 rd=%d clk=1 tcnt=1\n" % (j, j, cum))
        out = subprocess.run([sys.executable, os.path.join(LANE, "rand_pair.py"), d, con], capture_output=True, text=True).stdout
        check("paired 4" in out, "4 paired ticks: %s" % out.splitlines()[0] if out else "no output")
        check("{0: 3, 1: 1}" in out, "offset histogram: three equal ticks and one tick with the port one draw ahead")
        check("change at j=3" in out and "offset +1" in out, "the first change is reported at j=3")


def main():
    test_plan_lines()
    test_words_file()
    test_rand_pair()
    print("ALL PASS" if not FAILS else "FAILED: %d" % len(FAILS))
    return 1 if FAILS else 0


if __name__ == "__main__":
    sys.exit(main())
