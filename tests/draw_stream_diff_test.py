#!/usr/bin/env python3
"""draw_stream_diff_test.py - regression test of tools/lane/draw_stream_diff.py on synthetic tools/gldraw_trace.c captures.

The two synthetic frames hold the same textured quads drawn the way the two programs batch them (the 'original' as one DrawElements
with short-style integer positions and the texture matrix, the 'implementation' as DrawArrays with float positions and normalised
UV), with planted differences. The diff must report exactly those:
  - quad A identical                         -> 2 matched triangles, exact (<= 0.02 px)
  - quad B shifted by 0.10 px in the impl     -> 2 matched triangles, near (<= 0.25 px)
  - quad C shifted by 0.60 px in the impl     -> 2 matched triangles, off (> 0.25 px)
  - triangle D only in the original           -> 1 orig-only
  - triangle E only in the implementation     -> 1 impl-only
  - blend on in the original, off in the impl  -> state diff 'blend' on the matched triangles
Run: python3 tests/draw_stream_diff_test.py
"""
import json
import os
import struct
import sys
import tempfile
import types

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "tools", "lane"))
sys.path.insert(0, os.path.join(HERE, "..", "tools"))

try:
    import numpy as np  # noqa: E402
    import draw_stream_diff as D  # noqa: E402   (needs numpy and scipy)
except ImportError as ex:
    print("draw_stream_diff_test: SKIPPED (%s)" % ex)
    sys.exit(77)   # CMake SKIP_RETURN_CODE: the lane's python has no scipy

W, H = 1280, 720
# column-major MVP: window pixel (x, y, z=0) -> clip; w = 1 + 1e-3 * z so the draw classifies as a perspective (world) draw
MVP = [1 / 640.0, 0, 0, 0, 0, -1 / 360.0, 0, 0, 0, 0, 1, 1e-3, -1, 1, 0, 1]


class Writer:
    def __init__(self, d):
        self.d = d
        os.makedirs(os.path.join(d, "shaders"), exist_ok=True)
        self.geo = bytearray()
        self.lines = []
        self.n = 0

    def add_floats(self, arr):
        off = len(self.geo)
        self.geo += np.asarray(arr, dtype="<f4").tobytes()
        return off

    def add_u32(self, arr):
        off = len(self.geo)
        self.geo += np.asarray(arr, dtype="<u4").tobytes()
        return off

    def draw(self, pos, uv, prog, tex, blend=1, elements=False, uni=None):
        pos = np.asarray(pos, dtype=np.float64)
        uv = np.asarray(uv, dtype=np.float64)
        n = len(pos)
        offp = self.add_floats(pos)
        offu = self.add_floats(uv)
        att = [
            {"loc": 0, "name": "aPosition", "role": "pos", "en": 1, "size": 3, "type": 5126, "norm": 0, "stride": 12, "buf": 0, "ptr": 0,
             "geo": {"off": offp, "n": n, "dim": 3, "v0": 0}},
            {"loc": 1, "name": "aTexCoord", "role": "uv", "en": 1, "size": 2, "type": 5126, "norm": 0, "stride": 8, "buf": 0, "ptr": 0,
             "geo": {"off": offu, "n": n, "dim": 2, "v0": 0}},
        ]
        r = {"k": "draw", "n": self.n, "f": 1, "fd": self.n, "call": "DrawElements" if elements else "DrawArrays", "mode": 4, "count": n, "first": 0,
             "prog": prog, "vs": "v", "fs": "f", "vp": [0, 0, W, H],
             "en": {"blend": blend, "depth": 1, "cull": 0, "scissor": 0, "stencil": 0, "dither": 1, "polyoff": 0},
             "blend": [0x302, 0x303, 0x302, 0x303, 0x8006, 0x8006], "depth": [0x201, 1], "cull": [0x405, 0x901], "cmask": [1, 1, 1, 1],
             "scissor": [0, 0, 0, 0], "stencil": [0x207, 0, 1, 0, 0, 0],
             "tex": [{"u": 0, "id": 5, "w": tex[0], "h": tex[1], "ifmt": 0x8d64, "fmt": 0, "type": 0, "cmp": 1, "lv": 1, "min": 0x2601, "mag": 0x2601,
                      "ws": 0x812f, "wt": 0x812f, "tok": "t", "sub": 0, "subtok": "0", "fboatt": 0}],
             "uni": uni or {}, "att": att}
        if elements:
            r["geoidx"] = {"off": self.add_u32(np.arange(n)), "n": n}
            r["itype"] = 5125
        self.lines.append(r)
        self.n += 1

    def close(self, progs):
        for p in progs:
            self.lines.append(p)
        with open(os.path.join(self.d, "fr_1.jsonl"), "w") as f:
            for r in self.lines:
                f.write(json.dumps(r) + "\n")
        with open(os.path.join(self.d, "geo_1.bin"), "wb") as f:
            f.write(bytes(self.geo))


def quad(x, y, w, h, dx=0.0, dy=0.0):
    p = [(x, y), (x + w, y), (x + w, y + h), (x, y), (x + w, y + h), (x, y + h)]
    return [(px + dx, py + dy, 0.0) for px, py in p]


def quad_uv(u, v, w, h):
    p = [(u, v), (u + w, v), (u + w, v + h), (u, v), (u + w, v + h), (u, v + h)]
    return p


def tri(x, y, s, dx=0.0):
    return [(x + dx, y, 0.0), (x + s + dx, y, 0.0), (x + dx, y + s, 0.0)]


def main():
    # the captures go under the working directory (the build dir under ctest) unless TMPDIR says otherwise: the lane's /tmp is a 2 GB tmpfs other jobs fill
    tmp = tempfile.mkdtemp(prefix="dsd_test_", dir=os.environ.get("TMPDIR") or os.getcwd())
    od, idir = os.path.join(tmp, "orig"), os.path.join(tmp, "impl")
    wo, wi = Writer(od), Writer(idir)
    TEX = (4096, 4096)
    uo = {"uMVPMatrix": {"t": 35676, "sz": 1, "v": MVP}, "uColor": {"t": 35666, "sz": 1, "v": [0.9, 0.9, 0.8, 1.0]},
          "uTextureMatrix": {"t": 35674, "sz": 1, "v": [1 / 4096.0, 0, 0, 1 / 4096.0]}, "uTextureTrans": {"t": 35664, "sz": 1, "v": [0, 0]},
          "uUVOffset": {"t": 35664, "sz": 1, "v": [0, 0]}}
    ui = {"uMvp": {"t": 35676, "sz": 1, "v": MVP}, "uTex": {"t": 35678, "sz": 1, "v": [0]}, "uColor": {"t": 35666, "sz": 1, "v": [0.9, 0.9, 0.8, 1.0]}}
    # original: integer texel UV (the texture matrix scales it), blend on
    quads = [("A", 100, 100, 50, 40, 0.0), ("B", 300, 100, 50, 40, 0.10), ("C", 500, 100, 50, 40, 0.60)]
    pos_o, uv_o, pos_i, uv_i = [], [], [], []
    for i, (name, x, y, w, h, shift) in enumerate(quads):
        pos_o += quad(x, y, w, h)
        pos_i += quad(x, y, w, h, dx=shift)
        q = quad_uv(1000 + 100 * i, 2000, 64, 32)
        uv_o += q
        uv_i += [(u / 4096.0, v / 4096.0) for u, v in q]
    # orig-only triangle D, impl-only triangle E (same texture key, far apart)
    pos_o += tri(800, 300, 30)
    uv_o += [(3000, 100), (3030, 100), (3000, 130)]
    pos_i += tri(900, 500, 30)
    uv_i += [(3500 / 4096.0, 300 / 4096.0), (3530 / 4096.0, 300 / 4096.0), (3500 / 4096.0, 330 / 4096.0)]
    wo.draw(pos_o, uv_o, 1, TEX, blend=1, elements=True, uni=uo)
    wi.draw(pos_i, uv_i, 2, TEX, blend=0, elements=False, uni=ui)
    po = {"k": "prog", "id": 1, "vs": "v", "fs": "f", "uniforms": [{"name": n, "type": 0, "size": 1, "loc": i} for i, n in enumerate(
        ["uMVPMatrix", "uColor", "uTextureMatrix", "uTextureTrans", "uUVOffset", "s_texture"])], "attribs": []}
    pi = {"k": "prog", "id": 2, "vs": "v", "fs": "f", "uniforms": [{"name": n, "type": 0, "size": 1, "loc": i} for i, n in enumerate(
        ["uMvp", "uColor", "uTex"])], "attribs": []}
    wo.close([po])
    wi.close([pi])

    lab = os.path.join(tmp, "labels.txt")
    with open(lab, "w") as f:
        f.write("F 1 total 1\n0 oki mi=7 pl=2\n")
    args = types.SimpleNamespace(orig=od, of=None, impl=idir, iff=None, orig_png=None, impl_png=None, out=None, md=None, tol_px=2.0, tol_uv=2.0, blobs=4, textures=4, labels=lab)
    import contextlib
    import io
    buf = io.StringIO()
    with contextlib.redirect_stdout(buf):
        res = D.run(args)
    c = res["classes"]
    assert "plane" in c, c.keys()
    p = c["plane"]
    assert p["ta"] == 7, p                    # 3 quads x 2 triangles + 1
    assert p["tb"] == 7, p
    assert p["m"] == 6, p
    assert p["ex"] == 2, p                    # quad A
    assert p["ne"] == 2, p                    # quad B, 0.10 px
    assert p["of"] == 2, p                    # quad C, 0.60 px
    assert p["oo"] == 1 and p["io"] == 1, p
    sd = res["state_diffs"]
    assert any(k.startswith("plane|blend") for k in sd), sd
    text = buf.getvalue()
    assert "orig-only" in text and "impl-only" in text
    # the object label table: the one implementation draw is the oki model 7 on plane 2; 6 of its 7 triangles matched, 1 is extra
    assert "## 10." in text and "| oki | 1 | 7 | 6 | 1 |" in text, text[text.find("## 10."):text.find("## 10.") + 600]
    print("draw_stream_diff_test: OK", p)


if __name__ == "__main__":
    import shutil
    try:
        main()
    finally:
        for d in [os.path.join(os.environ.get("TMPDIR") or os.getcwd(), n) for n in os.listdir(os.environ.get("TMPDIR") or os.getcwd()) if n.startswith("dsd_test_")]:
            shutil.rmtree(d, ignore_errors=True)
