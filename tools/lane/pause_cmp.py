#!/usr/bin/env python3
"""pause_cmp.py ORIG_RUN_DIR PORT_SHOT_DIR PORT_CONSOLE SWAP_OFFSET [--shifts -2,-1,0,1,2]

Frame-by-frame comparison of the in-game pause menu's fade-in / settled page / fade-out against the original.
  ORIG_RUN_DIR   the output of tools/lane/orig_stop_capture.sh MODE=pause (shots.jsonl with the whole gate word snapshot of every stop, <phase>_ev<NNNN>.png)
  PORT_SHOT_DIR  the port's half-size frames sw_<mark>.ppm (DGF_SHOT_SWAPS_LIVE=1 DGF_SHOT_SWAPS_DIV=2, one sim frame per swap: DGF_FIXED_DT_MS=17)
  PORT_CONSOLE   the port's console with DGF_PAUSE_DBG=1 lines "[pause] swap=S loop=N pFunc=.. sel=.. fadeW=flg/cnt fadeM=flg/cnt tone=mode/frm cur=mbk/frm/reg"
  SWAP_OFFSET    swap - mark of the series (the first "[swshot] n=<mark> swap=<swap>" line of the console: swap - n)
For every original stop the port rows whose counters equal the stop's snapshot (p_pFunc, p_selMenu, p_fadeWCnt, p_fadeMCnt, p_toneFrm; the gate word names of tools/lane/pause_words.h)
are the candidates; the MAE (half size, whole frame, the 3D scene of both is the frozen cab view at the same standstill) of the original PNG against the candidate's frame at each shift
(display lags the logic by a tick: docs / memory note menu-tick semantics) is printed, plus the best shift over all stops. NOT yet run against a real capture (the original session was still queued).
"""
import glob
import json
import os
import re
import sys

import numpy as np
from PIL import Image

orig, port, console, off = sys.argv[1], sys.argv[2], sys.argv[3], int(sys.argv[4])
shifts = [-2, -1, 0, 1, 2]
if "--shifts" in sys.argv:
    shifts = [int(x) for x in sys.argv[sys.argv.index("--shifts") + 1].split(",")]

rows = []
for line in open(console, errors="replace"):
    m = re.search(r"\[pause\] swap=(-?\d+) loop=(\d+) pFunc=(-?\d+) menuNo=(-?\d+) sel=(-?\d+) selBk=(-?\d+) nextSel=(-?\d+) fadeW=(\d+)/(\d+) fadeM=(\d+)/(\d+) tone=(-?\d+)/(\d+)", line)
    if m:
        v = list(map(int, m.groups()))
        rows.append(dict(swap=v[0], loop=v[1], pFunc=v[2], sel=v[4], fadeWCnt=v[8], fadeMCnt=v[10], toneFrm=v[12]))

frames = {}
for f in glob.glob(os.path.join(port, "sw_*.ppm")):
    frames[int(re.search(r"sw_(\d+)", f).group(1)) + off] = f


def half_png(p):
    im = Image.open(p).convert("RGB")
    return np.asarray(im.resize((im.width // 2, im.height // 2), Image.BOX)).astype(np.float32)


def port_frame(sw):
    f = frames.get(sw)
    if not f:
        return None
    try:
        return np.asarray(Image.open(f).convert("RGB")).astype(np.float32)
    except OSError:      # a truncated last frame of a killed run
        return None


tot = {s: [] for s in shifts}
for line in open(os.path.join(orig, "shots.jsonl")):
    r = json.loads(line)
    snap, tag = r.get("snapshot", {}), r.get("tag", "")
    png = os.path.join(orig, tag + ".png")
    if not os.path.exists(png) or "p_pFunc" not in snap:
        continue
    cand = [x for x in rows if x["pFunc"] == snap["p_pFunc"] and x["sel"] == snap["p_selMenu"] and x["fadeWCnt"] == snap["p_fadeWCnt"] and x["fadeMCnt"] == snap["p_fadeMCnt"]
            and x["toneFrm"] == snap["p_toneFrm"]]
    if not cand:
        print("%-14s ev %-5s no port row with the counters pF=%s sel=%s fW=%s fM=%s tone=%s" % (tag, r.get("ev_n"), snap["p_pFunc"], snap["p_selMenu"], snap["p_fadeWCnt"], snap["p_fadeMCnt"], snap["p_toneFrm"]))
        continue
    po = half_png(png)
    best = None
    res = {}
    for s in shifts:
        m = []
        for x in cand:
            pf = port_frame(x["swap"] + 1 + s)    # the swap after the sim frame presents it
            if pf is not None and pf.shape == po.shape:
                m.append(float(np.abs(po - pf).mean()))
        if m:
            res[s] = min(m)
            tot[s].append(res[s])
    if res:
        b = min(res, key=res.get)
        print("%-14s ev %-5s candidates %2d  best shift %+d MAE %.2f  (shift 0: %s)" % (tag, r.get("ev_n"), len(cand), b, res[b], "%.2f" % res[0] if 0 in res else "-"))
print("mean MAE per shift:", {s: round(float(np.mean(v)), 3) for s, v in tot.items() if v})
