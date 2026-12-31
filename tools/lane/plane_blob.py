#!/usr/bin/env python3
"""plane_blob.py K OUT.bin : merged plane draw K (0..4) of the Osaki start (geometry of y01_3298, state / MVP / colour of the sqa frame p2_252, ETC1 payload of the sqa tex dir) as a dome_tie.c blob"""
import struct
import sys
import os

import numpy as np

pass
import os
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gldt_report as R  # noqa: E402
import dsd_tex  # noqa: E402
import wld_cmp as W  # noqa: E402

k = int(sys.argv[1])
oy = R.load("/code/lane_wt/vtxprec/orig/y01_3298", 3298)
OD = W.orig_draws(oy)
x = OD[k]
d = x["d"]
# raw uv (s16) of the original draw
rawuv = oy.verts(d, "uv")[:, :2].astype(np.float32)
pos = x["pos"].astype(np.float32)
tri = x["tri"].reshape(-1).astype(np.int64)
assert tri.max() < 65536
tex = d["tex"][0]
data = open("/code/lane_wt/seq/sqa_full/tex/%s.bin" % tex["tok"], "rb").read()
rgb = dsd_tex.decode_etc1(data, tex["w"], tex["h"])[..., :3].astype(np.uint8)
o2 = R.load("/code/lane_wt/seq/sqa_full/snap/p2_252", 4502)
d2 = [dd for dd in o2.draws if dd["call"] == "DrawElements" and dd["prog"] in (7, 16, 17) and any(a.get("stride") == 20 for a in dd["att"] if a.get("en"))][k]
mvp = np.array(d2["uni"]["uMVPMatrix"]["v"], np.float32)
col = np.array(d2["uni"]["uColor"]["v"], np.float32)
out = bytearray(struct.pack("<I", 1))
out += struct.pack("<II", len(pos), len(tri)) + pos.tobytes() + rawuv.tobytes() + tri.astype(np.uint16).tobytes()
if len(tri) % 2:
    out += b"\0\0"
out += mvp.tobytes() + col.tobytes()
out += struct.pack("<II", tex["w"], tex["h"]) + rgb.tobytes()
open(sys.argv[2], "wb").write(out)
print("plane blob", k, len(pos), "verts", len(tri), "indices; texture", tex["w"], tex["h"], len(out))
