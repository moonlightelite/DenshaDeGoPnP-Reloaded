#!/usr/bin/env python3
"""pair_words_test.py - tools/lane/nat_pair.py compares the speed-limit / ATS / condition words of the port's `[nat3]` line with the original's timeline columns (lim0..2, comlim, comlimn, speedlim,
comatc, sigchk, atstop, gc) and counts the ticks beyond tolerance; tools/lane/pair_cmp.py reads two such outputs side by side. Synthetic hold: 6 live ticks, the port's comlimn differs on 2 ticks and
its atstop on 1 (the event-system study of 2026-11-12: the ATS announce one tick late, the limit announce early)."""
import csv
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
LANE = os.path.join(HERE, "..", "tools", "lane")

COLS = ["L", "t_us", "ev", "gc", "mmm", "secs", "tcnt", "notch", "brake", "speed", "rundist", "diststop", "rrp_id", "rrp_d", "acomp", "acnt", "aval", "life", "stn", "atstmp", "atshit", "atschk", "atsctm",
        "atsfrm", "lim0", "lim1", "lim2", "comlim", "comlimn", "speedlim", "comatc", "sigchk", "atstop", "amp1", "out1", "ph1", "amp3", "out3", "ph3", "amp2", "out2", "ph2", "t1_rs", "t2_rs"]


def main():
    d = tempfile.mkdtemp()
    rows = []
    for j in range(6):
        r = {c: 0 for c in COLS}
        r.update(L=100 + j, mmm=2, gc="1", secs=1000, tcnt=j, rundist=10.0 + j, diststop=500.0 - j, rrp_id=7, rrp_d=3.0 + j, life=90, lim0=60, comlim=60, comlimn=70 if j >= 4 else 0, speedlim=11, atstop=1 if j >= 3 else 0)
        rows.append(r)
    with open(os.path.join(d, "timeline.csv"), "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=COLS)
        w.writeheader()
        for r in rows:
            w.writerow(r)
    lines = []
    for j in range(6):
        comlimn = 70 if j >= 6 else 0
        if j in (4, 5):
            comlimn = 0                                   # the port announces later: 2 ticks differ
        atstop = 1 if j >= 4 else 0                       # the port's ATS announce one tick late: 1 tick differs
        lines.append("[nat] f=%d swap=0 seg=0 j=%d mmm=2 sMode=4 clk=1000 tcnt=%d run=%.4f spd=0.00000 notch=0 brake=0 rr=7,%.3f comp=0.000000 ds=%.3f life=90 gc=1 t1=0,-1,0,0,0,0,-1,0 t2=0,-1,0,0,0,0,-1,0 "
                     "acnt=0 aval=0.000000 rd=0 lrow=%d lerr=0 sw=0,0,0,0,0,0,0,0,0 swo=0,0 rp=0 ats=0,0,0,0,0" % (j, j, j, 10.0 + j, 3.0 + j, 500.0 - j, j))
        lines.append("[nat3] j=%d lim=60,0,0 comlim=60 comlimn=%d speedlim=11 comatc=0 sigchk=0 atstop=%d gcbk=1 stn=0 nowsec=0" % (j, comlimn, atstop))
    with open(os.path.join(d, "console.txt"), "w") as f:
        f.write("\n".join(lines) + "\n")
    out = subprocess.run([sys.executable, os.path.join(LANE, "nat_pair.py"), "--orig", os.path.join(d, "timeline.csv"), "--impl", os.path.join(d, "console.txt")], capture_output=True, text=True)
    txt = out.stdout
    ok = True

    def check(cond, msg):
        nonlocal ok
        print("[%s] %s" % ("PASS" if cond else "FAIL", msg))
        ok = ok and cond

    check(out.returncode == 0, "nat_pair.py runs on the synthetic hold")
    check("paired 6" in txt, "all 6 ticks are paired")
    check("n_comlimn" in txt and "2 ticks beyond" in txt, "n_comlimn: the 2 ticks of the early announce are counted")
    check([l for l in txt.splitlines() if "n_atstop" in l and "1 ticks beyond" in l], "n_atstop: the 1 tick of the late announce is counted")
    check([l for l in txt.splitlines() if "n_lim0" in l and "tracks to the end" in l], "n_lim0 tracks")
    check([l for l in txt.splitlines() if "n_gc" in l and "tracks to the end" in l], "the hex gc words (1 and 1) track")
    # pair_cmp: before / after
    a = os.path.join(d, "a.txt")
    b = os.path.join(d, "b.txt")
    open(a, "w").write("segment 0: original 6 rows, port 6 rows, paired 6\n  n_comlimn max |d| 70  mean 1  first beyond tolerance at tick 4 (original 70, port 0), 14 ticks beyond\n  n_lim0 max |d| 0  mean 0  tracks to the end\n")
    open(b, "w").write("segment 0: original 6 rows, port 6 rows, paired 6\n  n_comlimn max |d| 70  mean 1  first beyond tolerance at tick 4 (original 70, port 0), 1 ticks beyond\n  n_lim0 max |d| 0  mean 0  tracks to the end\n")
    c = subprocess.run([sys.executable, os.path.join(LANE, "pair_cmp.py"), a, b], capture_output=True, text=True).stdout
    check("14 ticks from 4" in c and "1 ticks from 4" in c and "better" in c, "pair_cmp.py reports 14 ticks -> 1 tick as better and leaves the tracking words out")
    print("ALL PASS" if ok else "FAILURES")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
