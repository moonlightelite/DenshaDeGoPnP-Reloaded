#!/usr/bin/env python3
"""intro_bywait.py - compare the ORIGINAL's start-of-run readouts (frame_probe.c log) with the implementation's DGF_START_TRACE by morimori_wait.

  intro_bywait.py ORIG_fp.log IMPL_console.log [--all]

The lane's original renders slower than it runs the game (a swap every ~5 game frames), so the rows of the two timelines are not frame-aligned; but every row
carries startMapFunc's morimori_wait (sWait), which advances by one per game frame, so a row of the original is compared with the implementation's last
[start] line of the same sWait. Columns compared: sMode sCnt dFade dCnt stInt mapCnt openCnt dispEnd secs/clk tcnt tmode (every row both timelines have: the original's
rows while mainMapMode is 1 or 2, the implementation's [start] lines). Prints the differing rows (or every row with --all) and a summary.
"""
import re
import sys

KV = re.compile(r"(\w+)=(\S+)")
COLS = [("sMode", "sMode"), ("sCnt", "sCnt"), ("dFade", "dFade"), ("dCnt", "dCnt"), ("stInt", "stInt"), ("mapCnt", "mapCnt"), ("openCnt", "openCnt"),
        ("dispEnd", "dispEnd"), ("secs", "clk"), ("tcnt", "tcnt"), ("tmode", "tmode"), ("sDoor", "sDoor"), ("sSave", "sSave")]


def parse(path, tag):
    rows = []
    for line in open(path, errors="replace"):
        parts = line.split()
        if tag == "orig":
            if len(parts) < 4 or parts[0] != "S":
                continue
        elif "[start]" not in line:
            continue
        rows.append(dict(KV.findall(line)))
    return rows


def main(argv):
    if len(argv) < 3:
        print(__doc__)
        return 2
    orig = parse(argv[1], "orig")
    impl = parse(argv[2], "impl")
    show_all = "--all" in argv
    last = {}
    for r in impl:
        if int(r.get("mmm", "-1")) in (1, 2) and "sWait" in r:
            last[int(r["sWait"])] = r
    n = bad = 0
    seen = set()
    for r in orig:
        if int(r.get("mmm", "-1")) not in (1, 2) or "sWait" not in r:
            continue
        w = int(r["sWait"])
        if w in seen or w not in last:
            continue
        seen.add(w)
        i = last[w]
        diffs = []
        for oc, ic in COLS:
            if oc in r and ic in i and r[oc] != i[ic]:
                diffs.append("%s %s/%s" % (oc, r[oc], i[ic]))
        n += 1
        if diffs:
            bad += 1
        if diffs or show_all:
            print("sWait=%d: %s" % (w, ", ".join(diffs) if diffs else "same"))
    print("compared %d rows, %d differ" % (n, bad))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
