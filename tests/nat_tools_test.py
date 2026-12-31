#!/usr/bin/env python3
"""nat_tools_test.py - tools/lane/nat_plan.py (alignment of the two runs, keys placed by their effect, ring arming by live-edge row, rand index) and tools/lane/nat_pair.py (per-tick pairing with the
other-train snapshot lag) on a synthetic natural-drive hold."""
import csv
import json
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
LANE = os.path.join(HERE, "..", "tools", "lane")

WORDS = ["L", "t_us", "ev", "gc", "mmm", "secs", "tcnt", "notch", "brake", "speed", "rundist", "diststop", "rrp_id", "rrp_d", "acomp", "acnt", "aval", "life", "sMode", "sCnt", "sWait", "sDoor", "sys",
         "t1_rs", "t1_idx", "t1_mode", "t1_speed", "t1_pb", "t1_cum", "t1_rid", "t1_rd", "t2_rs", "t2_idx", "t2_mode", "t2_speed", "t2_pb", "t2_cum", "t2_rid", "t2_rd"]


def make_run(d):
    # intro: sMode 0 for 61 rows (the port's sMode 1 begins at its sequence frame 62), sMode 2 waiting, a Return, sMode 3, then live (mmm 2) for 40 rows, then the result walk (mmm 3)
    rows = []
    L = 100
    sys0 = 20
    secs = 1000
    def row(**kw):
        r = {w: 0 for w in WORDS}
        r.update(kw)
        return r
    # first timeline row is port frame f = 2: L0 = f_off + 2 with f_off = L_sm1 - 62
    L_sm1 = 100 + 60                                  # sMode 1 starts 60 rows after the first row (f = 62 <-> row index 60 + 2 = 62)
    for i in range(0, 200):
        Lr = L + i
        if Lr < L_sm1:
            r = row(L=Lr, mmm=1, gc="104", sMode=0)
        elif Lr < L_sm1 + 20:
            r = row(L=Lr, mmm=1, gc="104", sMode=1)
        elif Lr < L_sm1 + 60:
            r = row(L=Lr, mmm=1, gc="104", sMode=2, sCnt=61)
        elif Lr < L_sm1 + 80:
            r = row(L=Lr, mmm=1, gc="0", sMode=3)                  # the decide key (at row L_sm1 + 57) changed gc / sMode at L_sm1 + 60
        elif Lr < L_sm1 + 120:
            r = row(L=Lr, mmm=2, gc="1", sMode=4, notch=5 if Lr > L_sm1 + 90 else 0, speed=10.5 if Lr > L_sm1 + 90 else 0, secs=1000 + (Lr - L_sm1 - 80), life=90)
        else:
            r = row(L=Lr, mmm=3, gc="500", sMode=4)
        r["sys"] = sys0 + i
        r["t_us"] = Lr * 16000
        r["ev"] = -1
        r["t1_rs"] = 3 if r["mmm"] == 2 else 0
        r["t1_cum"] = 10.0 + 0.1 * (Lr - L_sm1 - 80) if r["mmm"] == 2 else 0
        r["t1_speed"] = 0.1
        r["t1_pb"] = 0.1
        r["t1_rid"] = 525
        r["t1_rd"] = 30.0 + 0.1 * (Lr - L_sm1 - 80) if r["mmm"] == 2 else 0
        rows.append(r)
    with open(os.path.join(d, "timeline.csv"), "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=WORDS)
        w.writeheader()
        for r in rows:
            w.writerow(r)
    # keys: the pre-reset menu key (sys larger than the later ones restarts), then the decide Return at row L_sm1 + 57 (sys_pre of that row)
    keys = [{"t": 1.0, "key": "Return", "sys_pre": 5000, "sys_post": 5004},
            {"t": 2.0, "key": "Return", "sys_pre": 10, "sys_post": 12},                     # sys restarted: post-reset, but before the timeline starts (sys 20) -> ignored
            {"t": 3.0, "key": "Return", "sys_pre": sys0 + (L_sm1 - L) + 57, "sys_post": sys0 + (L_sm1 - L) + 59},
            {"t": 4.0, "key": "5", "sys_pre": sys0 + 130, "sys_post": sys0 + 131}]          # a lever key: not replayed
    with open(os.path.join(d, "keys.jsonl"), "w") as f:
        for k in keys:
            f.write(json.dumps(k) + "\n")
    # rand.log: draws 0 .. 31 menu (sys 0), then one draw per tick from sys 17 (the tick before the first timeline row's sys 20 - 3 ...): R <n> <rv> <sys>
    with open(os.path.join(d, "rand.log"), "w") as f:
        for n in range(32):
            f.write("M %d 1234 0 0 0\n" % n)
        n = 45
        for s in range(sys0 - 3, sys0 + 200):
            f.write("R %d 777 %d 11 83\n" % (n, s))
            n += 1
    with open(os.path.join(d, "captures.jsonl"), "w") as f:
        L_cap = L_sm1 + 100
        f.write(json.dumps({"idx": 0, "kind": "freeze", "leg": 1, "p_marker": 12.0, "gate": {"swapno": L_cap + 1, "frame": L_cap, "snapshot": {"speed": 10.5}}, "gl": {"dir": "/x/gl/fz0"}}) + "\n")
    return L_sm1


def main():
    with tempfile.TemporaryDirectory() as d:
        L_sm1 = make_run(d)
        r = subprocess.run([sys.executable, "-I", os.path.join(LANE, "nat_plan.py"), d], capture_output=True, text=True)
        assert r.returncode == 0, r.stderr + r.stdout
        plan = json.load(open(os.path.join(d, "plan", "plan.json")))
        env = open(os.path.join(d, "plan", "env.txt")).read()
        assert plan["f_off"] == L_sm1 - 62, plan["f_off"]
        # the live edge is the first mmm 2 row (L_sm1 + 80); the capture L = L_sm1 + 100 is row j = 20 of segment 0
        cap = plan["captures"][0]
        assert (cap["seg"], cap["j"]) == (0, 20), cap
        assert "DGF_GLARM_J=0:11-21" in env, env
        # the decide Return (down at row L_sm1 + 57) is the cause of the change at L_sm1 + 60 (sMode 2 -> 3, gc 104 -> 0): the port presses it after the frame L_sm1 + 59, the (L_sm1 + 59 - first row + 1)-th
        # frame of the (mmm 1, gc 104) run, plus the frames of the port before the timeline's first row (f = 2: one)
        first_row_L = 100
        n_expect = (L_sm1 + 59) - first_row_L + 1 + 1
        assert "DGF_KEYSCRIPT=W-1.1.104.%d:enter:2" % n_expect in env, (n_expect, env)
        assert "backslash" not in env and ":5:" not in env              # the lever key is the lever log's business
        # rand: the draw stamped with the sys of port frame 2 (= the timeline's first row, sys 20 at L 100: f = 2 <-> L = f_off + 2 = 100 + 0) is index 45 + 3 = 48
        assert "DGF_RAND_SHARED=48" in env, env
        lv = open(os.path.join(d, "plan", "lever.txt")).read().splitlines()
        assert lv[1] == "seg 0" and lv[2] == "1000 0 0 0 90 0 0 0 0", lv[:3]
        # nat_pair: the other trains are compared at the SAME index by default (the gate's snapshot, ALMaterialImp::BeginProcess 0x2a6d78, runs after all update steps of the frame: row j is the
        # end of sim frame j, the same as the port's line j); --train-lag N compares with the port's line j - N (the census of 2026-11-12 used 1)
        console = os.path.join(d, "console.log")
        console_lag = os.path.join(d, "console_lag.log")
        rows = list(csv.DictReader(open(os.path.join(d, "timeline.csv"), newline="")))
        live = [x for x in rows if x["mmm"] == "2"]

        def write_log(path, lead):
            with open(path, "w") as f:
                for j in range(len(live)):
                    o = live[j]
                    # lead 0: the port's trains equal the original's row j; lead 1: the port's trains are one move ahead (its line j - 1 holds the original's row j state)
                    oc = live[min(j + lead, len(live) - 1)]
                    f.write("[nat] f=%d swap=0 seg=0 j=%d mmm=2 sMode=4 clk=%s tcnt=%s run=%s spd=%s notch=%s brake=%s rr=%s,%s comp=0.000000 ds=%s life=%s gc=1 t1=1,3,0,%s,%s,%s,%s,%s t2=0,-1,0,0,0,0,-1,0 acnt=0 aval=0.000000 rd=0 lrow=%d lerr=0\n" % (
                        j + 1, j, o["secs"], o["tcnt"], o["rundist"], o["speed"], o["notch"], o["brake"], o["rrp_id"], o["rrp_d"], o["diststop"], o["life"],
                        oc["t1_speed"], oc["t1_pb"], oc["t1_cum"], oc["t1_rid"], oc["t1_rd"], j))

        write_log(console, 0)
        write_log(console_lag, 1)
        r = subprocess.run([sys.executable, "-I", os.path.join(LANE, "nat_pair.py"), "--orig", os.path.join(d, "timeline.csv"), "--impl", console], capture_output=True, text=True)
        assert r.returncode == 0, r.stderr + r.stdout
        out = r.stdout
        assert "clock offset (port - original, ticks): +0 x40" in out, out
        assert any(("t1_cum" in ln and "tracks to the end" in ln) for ln in out.splitlines()), out
        # the same logs the other way round: a port whose trains are one move ahead does NOT track at the default lag, and does with --train-lag 1
        r = subprocess.run([sys.executable, "-I", os.path.join(LANE, "nat_pair.py"), "--orig", os.path.join(d, "timeline.csv"), "--impl", console_lag], capture_output=True, text=True)
        assert r.returncode == 0, r.stderr + r.stdout
        assert not any(("t1_cum" in ln and "tracks to the end" in ln) for ln in r.stdout.splitlines()), r.stdout
        r = subprocess.run([sys.executable, "-I", os.path.join(LANE, "nat_pair.py"), "--orig", os.path.join(d, "timeline.csv"), "--impl", console_lag, "--train-lag", "1"], capture_output=True, text=True)
        assert r.returncode == 0, r.stderr + r.stdout
        assert any(("t1_cum" in ln and "tracks to the end" in ln) for ln in r.stdout.splitlines()), r.stdout
    print("nat_tools_test OK")


if __name__ == "__main__":
    main()
