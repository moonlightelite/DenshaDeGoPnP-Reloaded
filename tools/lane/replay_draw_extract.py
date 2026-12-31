"""replay_extract.py CAPDIR FRAME DRAW TEXDIR OUT.bin : one draw of an ORIGINAL gldt capture as a self-contained blob for the llvmpipe replayer (replay.c).
Blob: int32 nvert, npos_dim, nuv_dim, nidx, texw, texh, texbytes; float pos[nvert*npos_dim], uv[nvert*nuv_dim]; uint16 idx[nidx] (padded to 4 bytes);
float mvp[16], uColor[4], uTextureMatrix[4], uTextureTrans[2], uUVOffset[2], uZOffset; uint8 tex[texbytes]."""
import os
import struct
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))
sys.path.insert(0, HERE)
import gldt_report as R  # noqa: E402

capdir, frame, di, texdir, out = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), sys.argv[4], sys.argv[5]
c = R.load(capdir, frame)
d = c.draws[di]
pos = c.verts(d, "pos").astype("<f4")
uv = c.verts(d, "uv").astype("<f4")
idx = c.indices(d).astype("<u2")
u = d["uni"]
mvp = np.array(u["uMVPMatrix"]["v"], dtype="<f4")
col = np.array(u["uColor"]["v"], dtype="<f4")
tm = np.array(u["uTextureMatrix"]["v"], dtype="<f4")
tt = np.array(u["uTextureTrans"]["v"], dtype="<f4")
uo = np.array(u["uUVOffset"]["v"], dtype="<f4")
zo = np.array(u["uZOffset"]["v"], dtype="<f4")
t0 = d["tex"][0]
tex = open(os.path.join(texdir, t0["tok"] + ".bin"), "rb").read()
with open(out, "wb") as f:
    f.write(struct.pack("<7i", pos.shape[0], pos.shape[1], uv.shape[1], idx.shape[0], t0["w"], t0["h"], len(tex)))
    f.write(pos.tobytes())
    f.write(uv.tobytes())
    f.write(idx.tobytes())
    if (idx.shape[0] * 2) % 4:
        f.write(b"\0\0")
    for a in (mvp, col, tm, tt, uo, zo):
        f.write(a.tobytes())
    f.write(tex)
print("blob", out, "nvert", pos.shape[0], "idx", idx.shape[0], "tex", t0["w"], t0["h"], len(tex), "mvp0", mvp[:4])
