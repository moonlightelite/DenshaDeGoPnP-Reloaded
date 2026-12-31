import struct, sys
import numpy as np
pass
import os
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gldt_report as R
import dsd_tex
import wld_cmp as W
oy = R.load("/code/lane_wt/vtxprec/orig/y01_3298", 3298)
OD = W.orig_draws(oy)
x = OD[5]; d = x["d"]
rawuv = oy.verts(d, "uv")[:, :2].astype(np.float32)
pos = x["pos"].astype(np.float32)
tri = x["tri"].reshape(-1).astype(np.int64)
print("masked draw", len(pos), "verts", len(tri), "indices")
assert tri.max() < 65536
t0, t1 = d["tex"][0], d["tex"][1]
rgb = dsd_tex.decode_etc1(open("/code/lane_wt/seq/sqa_full/tex/%s.bin" % t0["tok"], "rb").read(), t0["w"], t0["h"])[..., :3].astype(np.uint8)
m = dsd_tex.decode_etc1(open("/code/lane_wt/seq/sqa_full/tex/%s.bin" % t1["tok"], "rb").read(), t1["w"], t1["h"])[..., :3].astype(np.uint8)
o2 = R.load("/code/lane_wt/seq/sqa_full/snap/p2_252", 4502)
d2 = [dd for dd in o2.draws if dd["call"] == "DrawElements" and dd["prog"] in (7, 16, 17) and any(a.get("stride") == 20 for a in dd["att"] if a.get("en"))][5]
mvp = np.array(d2["uni"]["uMVPMatrix"]["v"], np.float32); col = np.array(d2["uni"]["uColor"]["v"], np.float32)
out = bytearray(struct.pack("<I", 1))
out += struct.pack("<II", len(pos), len(tri)) + pos.tobytes() + rawuv.tobytes() + tri.astype(np.uint16).tobytes()
if len(tri) % 2: out += b"\0\0"
out += mvp.tobytes() + col.tobytes()
out += struct.pack("<II", t0["w"], t0["h"]) + rgb.tobytes()
out += struct.pack("<II", t1["w"], t1["h"]) + m.tobytes()
open("/code/lane_wt/wld/mask5.bin", "wb").write(out)
print("mask blob", len(out))
