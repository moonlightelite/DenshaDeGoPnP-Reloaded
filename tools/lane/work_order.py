#!/usr/bin/env python3
"""work_order.py KEYLOG SWAP [CAPDIR FRAME] : the emission order of the held oki runs of one swap as a sequence of works (plane texture GL id << 32 | mask+1), with the number of runs per work, the number of rail runs ('rail pl=') and, when a
port recorder capture is given, the size of each work's texture; plus the first run indices of each work."""
import os
import sys

path, swap = sys.argv[1], int(sys.argv[2])
sizes = {}
if len(sys.argv) >= 5:
    REPO = "/code/densha_de_go_reimplementation/.claude/worktrees/agent-a0148b9cec883055e"
    sys.path.insert(0, os.path.join(REPO, "tools"))
    import gldt_report as R  # noqa: E402
    cap = R.load(sys.argv[3], int(sys.argv[4]))
    for d in cap.draws:
        for t in d["tex"]:
            sizes[t["id"]] = "%dx%d" % (t["w"], t["h"])
cur = None
runs = []
for line in open(path):
    if line.startswith("F "):
        a = line.split()
        cur = int(a[1]) == swap
        continue
    if cur:
        a = line.split(None, 5)
        if len(a) < 6 or not a[0].isdigit():
            continue
        # i obj slot=S masked=M work=W tag
        kv = {}
        for tok in line.split():
            if "=" in tok:
                k, v = tok.split("=", 1)
                kv[k] = v
        runs.append((int(a[0]), int(a[1]), int(kv.get("slot", "-1")), kv.get("masked"), int(kv["work"], 16), "rail" in line))
print("runs", len(runs), "rail runs", sum(1 for r in runs if r[5]))
seq = []
for r in runs:
    w = r[4]
    if not seq or seq[-1][0] != w:
        seq.append([w, 0, r[0], 0])
    seq[-1][1] += 1
    seq[-1][3] += 1 if r[5] else 0
for w, n, first, nr in seq:
    texid = w >> 32
    print("work %s mask+1=%d tex %s: %d runs (%d rail) from run %d" % (hex(w), w & 0xffffffff, sizes.get(texid, "?"), n, nr, first))
