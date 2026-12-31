#!/usr/bin/env python3
"""rail_whatif.py HYP.bin ORIG_DIR ORIG_FRAME DATADIR MAPDIR PACK BVX BVY BVZ CURSOR [--slots a,b,c] [--cursors a,b,c] [--vp W H] [--near N] [--sim BIN] [--keep DIR]

What-if scan of the rail LOD inputs against ONE original frame: for every (cursor, sight slot) pair the port's emitters (tools/lane/rail_sim2.cpp) are re-run with the view matrix recovered from the
original's own uMVPMatrix (M = P^-1 MVP = [R | t'], view = R * (rail - BaseVector) + (R * BaseVector + t')) and scored against the original's merged world vertex set and the full-run hypothesis table
(tools/lane/rail_lab.cpp): instances all-exact, instances with no exact vertex, original-present hypotheses covered by the emitted instances, original-only / port-only hypothesis counts.
The row with the best coverage names the cursor / slot the original used.
"""
import os
import subprocess
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))
sys.path.insert(0, HERE)
import gldt_report as R  # noqa: E402
import rail_bits as RB  # noqa: E402
import rail_cull_state as CS  # noqa: E402
import rail_hyp_diff as HD  # noqa: E402


def main():
    a = [x for x in sys.argv[1:] if not x.startswith("--")]
    opt = {}
    i = 1
    while i < len(sys.argv):
        if sys.argv[i] in ("--slots", "--cursors", "--sim", "--keep", "--near", "--viewtype", "--shifts"):
            opt[sys.argv[i]] = sys.argv[i + 1]
            a = [x for x in a if x != sys.argv[i + 1]]
            i += 2
        elif sys.argv[i] == "--vp":
            opt["--vp"] = (int(sys.argv[i + 1]), int(sys.argv[i + 2]))
            a = [x for x in a if x not in (sys.argv[i + 1], sys.argv[i + 2])]
            i += 3
        else:
            i += 1
    hyp, odir, ofr, data, md, pack = a[0], a[1], int(a[2]), a[3], a[4], a[5]
    bv = [float(a[6]), float(a[7]), float(a[8])]
    cursor0 = int(a[9])
    vpw, vph = opt.get("--vp", (1280, 720))
    near = float(opt.get("--near", "5.0"))
    sim = opt.get("--sim", "/code/lane_wt/rcl/bin/rail_sim2")
    keep = opt.get("--keep", "/code/lane_wt/rcl/whatif")
    os.makedirs(keep, exist_ok=True)
    cap = R.load(odir, ofr)
    mvp = RB.first_bind_mvp(cap)
    M = np.linalg.inv(CS.projection(vpw, vph, near)) @ mvp
    Rm = M[:3, :3]
    t0 = M[:3, 3] + Rm @ np.array(bv)
    fwd = -Rm[2, :]   # the camera looks along -z of the view space: the world forward axis
    shifts = [float(x) for x in opt["--shifts"].split(",")] if "--shifts" in opt else [0.0]
    H = HD.load_hyp(hyp)
    ov = RB.orig_vertices(cap)
    okeys = set(map(tuple, ov.view(np.uint32).tolist()))
    # original-present hypotheses (every vertex but two)
    present = []
    for (i_, sub, tier, typ, mi, v) in H:
        tt = list(map(tuple, v.view(np.uint32).tolist()))
        if sum(x in okeys for x in tt) >= len(tt) - 2:
            present.append((i_, sub, tier, typ, mi, tt))
    print("%d original-present full-run hypotheses" % len(present))
    cursors = [int(x) for x in opt["--cursors"].split(",")] if "--cursors" in opt else [cursor0]
    slots = [int(x) for x in opt["--slots"].split(",")] if "--slots" in opt else [(cursor0 >> 4) - 3]
    print("%8s %6s %7s | %9s %9s %9s | %7s %9s %9s" % ("cursor", "slot", "shift", "instances", "all-exact", "no-exact", "covered", "orig-only", "port-only"))
    for cu, sl, sh in [(c_, s_, h_) for c_ in cursors for s_ in slots for h_ in shifts]:
        if True:
            t = t0 - Rm @ (sh * fwd)
            mat = os.path.join(keep, "mat.txt")
            with open(mat, "w") as f:
                # the window view matrix (camera + 0x30, sceVu0CameraMatrix: x right, y DOWN, z forward) from the AL LookAt matrix (x right, y up, z backward): rows x, -y, -z
                Vw = np.c_[Rm, t] * np.array([[1.0], [-1.0], [-1.0]])
                f.write(" ".join("%.9g" % x for x in Vw.reshape(-1)))
            out = os.path.join(keep, "sim_%d_%d.bin" % (cu, sl))
            subprocess.run([sim, data, md, pack, "%.6f" % bv[0], "%.6f" % bv[1], "%.6f" % bv[2], str(cu), str(sl), mat, out, opt.get("--viewtype", "0")], stderr=subprocess.DEVNULL, check=True)
            objs = RB.parse_dump(out)
            pkeys = set()
            n_all = n_none = 0
            for o in objs:
                tt = list(map(tuple, o["baked_v"].astype(np.float32).view(np.uint32).tolist()))
                pkeys.update(tt)
                ex = sum(x in okeys for x in tt)
                if ex == len(tt):
                    n_all += 1
                elif ex == 0:
                    n_none += 1
            cov = oo = 0
            for (i_, sub, tier, typ, mi, tt) in present:
                inP = sum(x in pkeys for x in tt) == len(tt)
                cov += inP
                oo += (not inP)
            # port-only: hypotheses fully in the port set but not original-present
            po = 0
            for (i_, sub, tier, typ, mi, v) in H:
                tt = list(map(tuple, v.view(np.uint32).tolist()))
                if sum(x in pkeys for x in tt) == len(tt) and not sum(x in okeys for x in tt) >= len(tt) - 2:
                    po += 1
            print("%8d %6d %7.2f | %9d %9d %9d | %7d %9d %9d" % (cu, sl, sh, len(objs), n_all, n_none, cov, oo, po))


if __name__ == "__main__":
    main()
