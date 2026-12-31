#!/usr/bin/env python3
"""cov_tools_test.py - tools/lane/cov_features.py (the feature catalogue of a DGF_EVENT_DUMP console), cov_annot.py (feature tags of a census position), cov_table.py (coverage table +
family classes) and cov_manifest_fix.py (position labels from the gate snapshot), on a synthetic event dump / census row. Pure python (no numpy)."""
import json
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
LANE = os.path.join(HERE, "..", "tools", "lane")
sys.path.insert(0, LANE)
import cov_features as F  # noqa: E402
import cov_table as T  # noqa: E402

FAILS = []


def check(cond, msg):
    print("[%s] %s" % ("PASS" if cond else "FAIL", msg))
    if not cond:
        FAILS.append(msg)


def dump(d):
    # type codes: 0x15 station, 0xb6 / 0xb7 roof entry / exit, 0xb5 dark tunnel entry, 0x83 / 0x84 crossing; the list is NOT sorted by position (the original's normalized list is not)
    ev = [(2054.0, 0x15), (0.0, 0x15), (1933.0, 0xb6), (2058.0, 0xb7), (6061.6, 0xb5), (6129.0, 0xb7), (4190.0, 0x84), (5712.0, 0x83), (300.0, 0x82), (4288.0, 0x15)]
    p = os.path.join(d, "console.txt")
    with open(p, "w") as f:
        f.write("some log line\n")
        f.write("[evdump] leg start: runDist=0.000 route=1,2.0 events=%d runPos=0.000 distStop=2054.0\n" % len(ev))
        for i, (pos, ty) in enumerate(ev):
            f.write("[evdump] %d pos=%.2f type=0x%x sec=0\n" % (i, pos, ty))
    return p


def main():
    with tempfile.TemporaryDirectory() as d:
        p = dump(d)
        cat = F.catalogue(p)
        check(cat["stations"] == [0.0, 2054.0, 4288.0], "stations are the 0x15 events in position order")
        check(cat["roofs"] == [(1933.0, 2058.0)], "a 0xb6 / 0xb7 pair is one roof span (the 0xb5 entry is not a roof)")
        check(cat["crossings"] == [(4190.0, 0x84), (5712.0, 0x83)], "crossings are the 0x83 / 0x84 events")
        fr = F.propose(cat, 0.0, 10000.0, before=40.0)
        check(any("before roof" in w and abs(m - 1893.0) < 1e-6 for m, w in fr), "a freeze 40 m before the roof entry")
        check(any("before crossing 4190" in w and abs(m - 4150.0) < 1e-6 for m, w in fr), "a freeze 40 m before the crossing")
        check(F.leg_of(cat["stations"], 3000.0) == 1, "metre 3000 is in leg 1 (between the stations at 2054 and 4288)")
        # cov_annot.py: the tags of a position
        out = subprocess.run([sys.executable, os.path.join(LANE, "cov_annot.py"), p, "Test 01", "a:1990:freeze,b:6040:freeze,c:4150:freeze,d:2054:legstart"], capture_output=True, text=True, check=True).stdout
        a = json.loads(out)
        check(any(t.startswith("roof-inside") for t in a["a"]["feat"]), "1990 m is inside the roof 1933-2058")
        check(any(t.startswith("tunnel-ahead") for t in a["b"]["feat"]), "6040 m has the 0xb5 tunnel entry 21 m ahead")
        check(any(t.startswith("crossing-ahead") for t in a["c"]["feat"]), "4150 m has the crossing 40 m ahead")
        check("standstill" in a["d"]["feat"] and any(t.startswith("station(0") for t in a["d"]["feat"]), "a leg start at 2054 m stands at a station")
        # cov_table.py: the family classes of the shipped model name stems
        check(T.fam_class("r#tnl#") == "tunnel-structure", "r15tnl01 -> tunnel structure")
        check(T.fam_class("r#qiao#") == "bridge / viaduct / overpass" and T.fam_class("oshasi#") == "bridge / viaduct / overpass", "qiao / oshasi -> bridge")
        check(T.fam_class("t_hasira#") != "bridge / viaduct / overpass", "hasira (a pillar) is not a bridge")
        check(T.fam_class("bl_hu_st#") == "human / passengers" and T.fam_class("sd_hu_s#") == "human / passengers", "bl_hu_st / sd_hu_s -> passengers")
        check(T.fam_class("r#_st#hm#") == "platform structures", "r14_st07hm80 -> platform structures")
        check(T.fam_class("r#_bo") == "buildings / other", "r14_bo -> buildings")
        # cov_manifest_fix.py: the label from the gate snapshot and S_leg of the driver log
        run = os.path.join(d, "run")
        os.makedirs(run)
        with open(os.path.join(run, "captures.jsonl"), "w") as f:
            f.write(json.dumps({"idx": 1, "kind": "freeze", "leg": 2, "gl": {"dir": "/x/gl/fz0"}, "gate": {"snapshot": {"rundist": 650.5}}}) + "\n")
        with open(os.path.join(run, "drive.log"), "w") as f:
            f.write("13:00:00 leg 1 start: S_leg=0.000 leg_len=2054.0\n13:10:00 leg 2 start: S_leg=2054.004 leg_len=2234.0\n")
        man = os.path.join(d, "m.json")
        json.dump([{"name": "n", "pos": "garbage p48519520", "orig": {"dir": "/x/gl/fz0"}}], open(man, "w"))
        subprocess.run([sys.executable, os.path.join(LANE, "cov_manifest_fix.py"), run, man, "--line", "L"], check=True, capture_output=True)
        m = json.load(open(man))[0]
        check(abs(m["metre"] - 2704.5) < 0.01 and "p2705" in m["pos"], "the position is S_leg + the snapshot's leg-relative RunDist (2054.004 + 650.5)")
    print("ALL PASS" if not FAILS else "FAILURES: %s" % FAILS)
    return 0 if not FAILS else 1


if __name__ == "__main__":
    sys.exit(main())
