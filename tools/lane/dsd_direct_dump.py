#!/usr/bin/env python3
"""dsd_direct_dump.py SETS_ROOT CAMDATA.txt BVBITS.txt DIRECT_OUT MERGED_OUT

Input of tools/lane/dsd_wire_lab.cpp: the direct (int16 position) draws and the merged wire-strip vertices of the original's frame-synchronous ring frames.
  SETS_ROOT   a directory with one sub-directory per capture set (t44c_fz0, t44c_fz1, y01b_fz0, c13b_fz0, c13b_fz1: the gunzipped fz* directories of
              tools/lane/orig_cam_sync.sh runs: fr_N.jsonl + geo_N.bin), the set names starting with t44 / y01 / c13 (the lab maps the prefix to the line)
  CAMDATA.txt one line per frame: swap cv0x cv0y cv0z cv1x cv1y cv1z mrx mry vcant acomp m0..m15 (tests/al_camera_chain_data.h is cut from the same file)
  BVBITS.txt  "BVBITS swap matches bitsx bitsy bitsz" (the BaseVector that reproduces the world matrix's translation column)
DIRECT_OUT: per frame "F swap set", "R" camera registers, "B" BaseVector, and one "D" line per draw whose position attribute is int16 (the object-local direct draws).
MERGED_OUT: per frame the vertices of the merged (stride-20 float, prog 7) triangles that carry the wire texture signature (u 900..1300, v >= 4000).
"""
import os
import struct
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))
import gldt_report as R  # noqa: E402


def fbits(x):
    return struct.unpack("<I", struct.pack("<f", float(x)))[0]


def main():
    root, camf, bvf, dout, mout = sys.argv[1:6]
    cam = {}
    for line in open(camf):
        p = line.split()
        cam[int(p[0])] = p[1:11]
    bv = {}
    for line in open(bvf):
        p = line.split()
        if p and p[0] == "BVBITS":
            bv[int(p[1])] = (int(p[2]), p[3:6])
    fd, fm = open(dout, "w"), open(mout, "w")
    for s in sorted(os.listdir(root)):
        d = os.path.join(root, s)
        if not os.path.isdir(d):
            continue
        for fr in sorted(int(f[3:-6]) for f in os.listdir(d) if f.startswith("fr_") and f.endswith(".jsonl")):
            if fr not in cam:
                continue
            cap = R.load(d, fr)
            ok, b = bv.get(fr, (0, ["0", "0", "0"]))
            fd.write("F %d %s\nR %s\nB %d %s\n" % (fr, s, " ".join(cam[fr]), ok, " ".join(b)))
            fm.write("F %d %s\n" % (fr, s))
            for i, dr in enumerate(cap.draws):
                a = cap.attr(dr, "pos")
                if a is None:
                    continue
                if a["type"] == 5122:
                    m = dr["uni"].get("uMVPMatrix", {}).get("v")
                    if not m or len(m) != 16:
                        continue
                    col = dr["uni"].get("uColor", {}).get("v", [0, 0, 0, 0])
                    ar = dr["uni"].get("uAlphaRef", {}).get("v", [0])[0]
                    fd.write("D %d %d %d %d %d %d %d %08x %s | %s |\n" % (
                        i, dr["prog"], dr["count"], dr["en"]["depth"], dr["en"]["blend"], dr["en"]["cull"], a["geo"]["n"], fbits(ar),
                        " ".join("%08x" % fbits(x) for x in col), " ".join("%08x" % fbits(x) for x in m)))
                elif a["type"] == 5126 and a["stride"] == 20 and dr["prog"] == 7:
                    pos, uv = cap.verts(dr, "pos"), cap.verts(dr, "uv")
                    idx = cap.indices(dr).astype(np.int64) - a["geo"]["v0"]
                    for tri in idx.reshape(-1, 3):
                        u = uv[tri]
                        if u[:, 0].min() >= 900 and u[:, 0].max() <= 1300 and u[:, 1].min() >= 4000:
                            for vi in tri:
                                fm.write("M %d %08x %08x %08x %g %g\n" % (i, fbits(pos[vi][0]), fbits(pos[vi][1]), fbits(pos[vi][2]), uv[vi][0], uv[vi][1]))
                            fm.write("T\n")
    fd.close()
    fm.close()


if __name__ == "__main__":
    main()
