#!/usr/bin/env python3
"""dome_blob.py OUT.bin : the original's sky dome (sqa p2_252 draws 1 and 2: 48 + 480 indices, one uMVPMatrix) as a small blob for dome_tie.c.
layout: u32 ndraw; per draw: u32 nverts, u32 nidx, float pos[nverts*3], float rawuv[nverts*2] (s16 as float), u16 idx[nidx] (relative to vertex 0 of the draw's own array); float mvp[16]; float color[4]; u32 tw, th; u8 rgb[tw*th*3]"""
import struct
import sys

import numpy as np

import os
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gldt_report as R  # noqa: E402
import dsd_tex  # noqa: E402

o = R.load("/code/lane_wt/seq/sqa_full/snap/p2_252", 4502)
draws = [d for d in o.draws if d["en"]["depth"]][:2]
tok = draws[0]["tex"][0]["tok"]
data = open("/code/lane_wt/seq/sqa_full/tex/%s.bin" % tok, "rb").read()
tw, th = draws[0]["tex"][0]["w"], draws[0]["tex"][0]["h"]
rgb = dsd_tex.decode_etc1(data, tw, th)[..., :3].astype(np.uint8)
out = bytearray(struct.pack("<I", len(draws)))
for d in draws:
    pos = o.verts(d, "pos")[:, :3].astype(np.float32)
    uv = o.verts(d, "uv")[:, :2].astype(np.float32)
    idx = o.indices(d)
    v0 = o.attr(d, "pos")["geo"]["v0"]
    idx = (idx.astype(np.int64) - v0).astype(np.uint16)
    out += struct.pack("<II", len(pos), len(idx)) + pos.tobytes() + uv.tobytes() + idx.tobytes()
    if len(idx) % 2:
        out += b"\0\0"
    mvp = np.array(d["uni"]["uMVPMatrix"]["v"], np.float32)
    col = np.array(d["uni"]["uColor"]["v"], np.float32)
    out += mvp.tobytes() + col.tobytes()
out += struct.pack("<II", tw, th) + rgb.tobytes()
open(sys.argv[1], "wb").write(out)
print("dome blob", sys.argv[1], len(out), "bytes; texture", tw, th, "token", tok)
