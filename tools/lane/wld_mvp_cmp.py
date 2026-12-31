"""mvp_cmp.py CAPDIR_A FRAME_A CAPDIR_B FRAME_B : first world draw MVP, uColor of the first draws; bit patterns and ulp difference"""
import sys
import numpy as np
import os
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import gldt_report as R


def mono(a):
    a = np.asarray(a, np.float32).view(np.int32).astype(np.int64)
    return np.where(a < 0, -(a & 0x7FFFFFFF), a)


def world_mvps(cap):
    out = []
    for i, d in enumerate(cap.draws):
        v = d.get("uni", {}).get("uMVPMatrix") or d.get("uni", {}).get("uMvp")
        if v and len(v["v"]) == 16 and abs(v["v"][15]) > 100 and d["en"]["depth"]:
            out.append((i, np.array(v["v"], np.float32), d))
    return out


if __name__ == "__main__":
    a = R.load(sys.argv[1], int(sys.argv[2]))
    b = R.load(sys.argv[3], int(sys.argv[4]))
    wa, wb = world_mvps(a), world_mvps(b)
    print("world draws with a bind-sized MVP: A %d B %d" % (len(wa), len(wb)))
    ma, mb = wa[0][1], wb[0][1]
    print("first world MVP A:", ["%08x" % x for x in ma.view(np.uint32)])
    print("first world MVP B:", ["%08x" % x for x in mb.view(np.uint32)])
    print("ulp diff:", (mono(mb) - mono(ma)).tolist())
    distinctA = {tuple(m.view(np.uint32)) for _, m, _ in wa}
    distinctB = {tuple(m.view(np.uint32)) for _, m, _ in wb}
    print("distinct bind MVPs A %d B %d" % (len(distinctA), len(distinctB)))
