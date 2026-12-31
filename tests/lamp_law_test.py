#!/usr/bin/env python3
"""lamp_law_test.py - tools/lane/lamp_law.py on a synthetic hold: the crossing-lamp counter of the original (two-state loop, 31 + 31 MapAnimMod calls, one call per RendMap with _MapRendFlag set) as the
live-list words ml<k>m / ml<k>s / ml<k>f of tools/lane/evs_extra_words.h record it, and the port's `[nat4]` lines (DGF_MAPANIM_SIM) against it (event-system study of 2026-11-12, item 6)."""
import csv
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
TOOL = os.path.join(HERE, "..", "tools", "lane", "lamp_law.py")

fail = 0


def check(cond, msg):
    global fail
    if cond:
        print("[PASS] " + msg)
    else:
        print("[FAIL] " + msg)
        fail += 1


def main():
    d = tempfile.mkdtemp()
    cols = ["L", "mmm", "rflag", "ml0m", "ml0s", "ml0f", "ml1m", "ml1s", "ml1f", "ml2m", "ml2s", "ml2f"]
    rows = []
    p = 40                       # the phase at row 0 (31 * sequence + frame)
    for i in range(130):
        rflag = 0 if 60 <= i < 65 else 1   # five rows without a RendMap call (the counter stands still)
        if i > 0 and rflag:
            p = (p + 1) % 62
        rows.append({"L": i, "mmm": 4 if i < 30 else 2, "rflag": rflag, "ml0m": 443, "ml0s": p // 31, "ml0f": p % 31, "ml1m": 444, "ml1s": p // 31, "ml1f": p % 31, "ml2m": 9559, "ml2s": 0, "ml2f": 0})
    with open(os.path.join(d, "timeline.csv"), "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=cols)
        w.writeheader()
        for r in rows:
            w.writerow(r)
    live = [r for r in rows if r["mmm"] == 2]
    lines = []
    for j, r in enumerate(live):
        q = 31 * r["ml0s"] + r["ml0f"]
        if j >= 90:
            q = (q + 3) % 62     # the last ten live ticks of the "port" are three calls ahead
        lines.append("[nat] f=%d swap=0 seg=0 j=%d mmm=2 sMode=4" % (j, j))
        lines.append("[nat4] j=%d ma0=443,%d,%d ma1=444,%d,%d rflag=1" % (j, q // 31, q % 31, q // 31, q % 31))
    con = os.path.join(d, "console.txt")
    with open(con, "w") as f:
        f.write("\n".join(lines) + "\n")
    out = subprocess.run([sys.executable, "-I", TOOL, d, con], capture_output=True, text=True).stdout
    print(out)
    check("lists whose counter moves: [0, 1]" in out, "the two tags of the stage row move, the static list word 2 does not")
    check("rflag 0 mmm 2: [(0, 5)]" in out, "the five rows without RendMap have step 0")
    check("rflag 1 mmm 2: [(1, 95)]" in out and "rflag 1 mmm 4: [(1, 29)]" in out, "every row with RendMap steps by 1, in the intro (mmm 4) and live (mmm 2) rows")
    check("p at row 0 = 40" in out, "p at row 0 = 40 (sequence 1, frame 9)")
    check("(p - rows with rflag so far) mod 62: [(39, 130)]" in out, "(p - rows with rflag so far) is the single constant 39 over all 130 rows: one advance per RendMap call from row 0 on")
    check("sequence changes: " in out, "the wrap gaps are reported")
    check("100 live rows paired, p differs on 10 rows (first [90, 91, 92, 93, 94, 95])" in out, "the port's phase is compared per live tick: 10 rows 3 calls ahead are found")
    if fail:
        print("%d failure(s)" % fail)
        return 1
    print("lamp_law_test OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
