#!/usr/bin/env python3
"""draw_stream_diff_2d_test.py - regression test of tools/lane/draw_stream_diff_2d.py on synthetic tools/gldraw_trace.c captures.

The 'original' draws one sprite per DrawArrays (6 vertices, aColor / aTexCoord / aPosition, uMVPMatrix ortho, uColor); the 'implementation' batches
several sprites into one draw with a pixel-space program (uMvp ortho, tex * uColor) and the other diagonal. Planted differences, all of which the diff
must report exactly:
  A  identical quad                                   -> matched, exact
  B  shifted by 0.10 px                               -> matched, near (<= 0.25 px)
  C  shifted by 0.80 px                               -> matched, off
  D  only in the original                             -> original-only
  E  only in the implementation                       -> port-only
  F  fade alpha 0.5 in the original, 0.4 in the impl  -> matched, not exact (alpha residual 0.1)
  G  blend on in the original, off in the impl        -> matched, state diff 'blend'
  H  parked off screen (x < 0) in both                -> class 'offscreen', matched
  I, J  two overlapping quads drawn in the opposite order in the implementation -> 1 draw-order conflict
  K  the same texture size, texture token differs      -> matched, token differs
  L  dither enabled in the original, disabled in the impl -> matched, state diff 'dither' (hl3 2026-11-14: dither / polygon offset / z-offset uniform are compared too)
Run: python3 tests/draw_stream_diff_2d_test.py
"""
import json
import os
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "tools", "lane"))
sys.path.insert(0, os.path.join(HERE, "..", "tools"))

try:
    import numpy as np  # noqa: E402
    import draw_stream_diff_2d as D  # noqa: E402   (needs numpy and scipy)
    import gldt_report as R  # noqa: E402
except ImportError as ex:
    print("draw_stream_diff_2d_test: SKIPPED (%s)" % ex)
    sys.exit(77)   # CMake SKIP_RETURN_CODE: the lane's python has no scipy

W, H = 1280, 720
# column-major pixel -> clip ortho (top-left origin)
ORTHO = [2.0 / W, 0, 0, 0, 0, -2.0 / H, 0, 0, 0, 0, 1, 0, -1, 1, 0, 1]


class Writer:
    def __init__(self, d):
        self.d = d
        os.makedirs(os.path.join(d, "shaders"), exist_ok=True)
        self.geo = bytearray()
        self.lines = []
        self.n = 0

    def floats(self, arr):
        off = len(self.geo)
        self.geo += np.asarray(arr, dtype="<f4").tobytes()
        return off

    def draw(self, pos, uv, prog, tex, color, blend=1, orig=False, tok="t0", dither=1):
        pos = np.asarray(pos, dtype=np.float64)
        uv = np.asarray(uv, dtype=np.float64)
        n = len(pos)
        att = [{"loc": 0, "name": "aPosition", "role": "pos", "en": 1, "size": 3, "type": 5126, "norm": 0, "stride": 12, "buf": 0, "ptr": 0,
                "geo": {"off": self.floats(pos), "n": n, "dim": 3, "v0": 0}},
               {"loc": 1, "name": "aTexCoord", "role": "uv", "en": 1, "size": 2, "type": 5126, "norm": 0, "stride": 8, "buf": 0, "ptr": 0,
                "geo": {"off": self.floats(uv), "n": n, "dim": 2, "v0": 0}}]
        if orig:
            cols = np.ones((n, 4))
            att.append({"loc": 2, "name": "aColor", "role": "color", "en": 1, "size": 4, "type": 5121, "norm": 1, "stride": 16, "buf": 0, "ptr": 0,
                        "geo": {"off": self.floats(cols), "n": n, "dim": 4, "v0": 0}})
        mvp = "uMVPMatrix" if orig else "uMvp"
        uni = {mvp: {"t": 35676, "sz": 1, "v": ORTHO}, "uColor": {"t": 35666, "sz": 1, "v": color}}
        r = {"k": "draw", "n": self.n, "f": 1, "fd": self.n, "call": "DrawArrays", "mode": 4, "count": n, "first": 0,
             "prog": prog, "vs": "v", "fs": "f", "vp": [0, 0, W, H],
             "en": {"blend": blend, "depth": 0, "cull": 0, "scissor": 0, "stencil": 0, "dither": dither, "polyoff": 0},
             "blend": [0x302, 0x303, 0x302, 0x303, 0x8006, 0x8006], "depth": [0x201, 1], "cull": [0x405, 0x901], "cmask": [1, 1, 1, 1],
             "scissor": [0, 0, 0, 0], "stencil": [0x207, 0, 1, 0, 0, 0],
             "tex": [{"u": 0, "id": 5, "w": tex[0], "h": tex[1], "ifmt": 0x1908, "fmt": 0x1908, "type": 0x1401, "cmp": 0, "lv": 1, "min": 0x2601, "mag": 0x2601,
                      "ws": 0x812f, "wt": 0x812f, "tok": tok, "sub": 0, "subtok": "0", "fboatt": 0}],
             "uni": uni, "att": att}
        self.lines.append(r)
        self.n += 1

    def close(self, orig):
        names = ["uMVPMatrix", "uColor", "s_texture"] if orig else ["uMvp", "uColor", "uTex"]
        self.lines.append({"k": "prog", "id": 1, "vs": "v", "fs": "f", "uniforms": [{"name": n, "type": 0, "size": 1, "loc": i} for i, n in enumerate(names)],
                           "attribs": []})
        with open(os.path.join(self.d, "fr_1.jsonl"), "w") as f:
            for r in self.lines:
                f.write(json.dumps(r) + "\n")
        with open(os.path.join(self.d, "geo_1.bin"), "wb") as f:
            f.write(bytes(self.geo))


def quad(x, y, w, h, dx=0.0, dy=0.0, diag=0):
    a, b, c, d = (x, y), (x + w, y), (x + w, y + h), (x, y + h)
    tr = [a, b, c, a, c, d] if diag == 0 else [a, b, d, b, c, d]
    return [(px + dx, py + dy, 0.0) for px, py in tr]


def quad_uv(w, h, diag=0):
    a, b, c, d = (0.0, 0.0), (1.0, 0.0), (1.0, 1.0), (0.0, 1.0)
    return [a, b, c, a, c, d] if diag == 0 else [a, b, d, b, c, d]


def main():
    tmp = tempfile.mkdtemp(prefix="dsd2d_test_", dir=os.environ.get("TMPDIR") or os.getcwd())
    od, idir = os.path.join(tmp, "orig"), os.path.join(tmp, "impl")
    wo, wi = Writer(od), Writer(idir)
    TEX = (24, 22)
    white = [1.0, 1.0, 1.0, 1.0]
    # (name, x, y, w, h, orig dx, orig alpha, impl dx, impl alpha, impl blend, token difference)
    quads = [("A", 100, 100, 50, 40, 0.0, 1.0, 0.0, 1.0, 1, 0),
             ("B", 300, 100, 50, 40, 0.0, 1.0, 0.10, 1.0, 1, 0),
             ("C", 500, 100, 50, 40, 0.0, 1.0, 0.80, 1.0, 1, 0),
             ("F", 700, 100, 50, 40, 0.0, 0.5, 0.0, 0.4, 1, 0),
             ("G", 900, 100, 50, 40, 0.0, 1.0, 0.0, 1.0, 0, 0),
             ("H", -300, 300, 50, 40, 0.0, 1.0, 0.0, 1.0, 1, 0),
             ("K", 100, 300, 50, 40, 0.0, 1.0, 0.0, 1.0, 1, 1),
             ("L", 700, 300, 50, 40, 0.0, 1.0, 0.0, 1.0, 1, 0)]
    impl_batch_pos, impl_batch_uv = [], []
    for name, x, y, w, h, dxo, ao, dxi, ai, bl, tokd in quads:
        wo.draw(quad(x, y, w, h, dxo), quad_uv(w, h), 1, TEX, [1, 1, 1, ao], orig=True)
        if name in ("A", "B", "H"):
            impl_batch_pos += quad(x, y, w, h, dxi, diag=1)       # batched, the other diagonal
            impl_batch_uv += quad_uv(w, h, 1)
        else:
            wi.draw(quad(x, y, w, h, dxi, diag=1), quad_uv(w, h, 1), 1, TEX, [1, 1, 1, ai], blend=bl, tok="t1" if tokd else "t0", dither=0 if name == "L" else 1)
    # D only in the original
    wo.draw(quad(1000, 400, 50, 40), quad_uv(50, 40), 1, TEX, white, orig=True)
    # E only in the implementation
    wi.draw(quad(1000, 500, 50, 40), quad_uv(50, 40), 1, TEX, white)
    # I, J overlapping: original order I then J, implementation J then I
    wo.draw(quad(200, 500, 60, 60), quad_uv(60, 60), 1, TEX, white, orig=True)
    wo.draw(quad(230, 530, 60, 60), quad_uv(60, 60), 1, TEX, white, orig=True)
    wi.draw(quad(230, 530, 60, 60), quad_uv(60, 60), 1, TEX, white)
    wi.draw(quad(200, 500, 60, 60), quad_uv(60, 60), 1, TEX, white)
    wi.draw(impl_batch_pos, impl_batch_uv, 1, TEX, white)
    wo.close(True)
    wi.close(False)
    A = D.load_records(R.load(od, 1))
    B = D.load_records(R.load(idir, 1))
    ok = True

    def check(what, got, want):
        nonlocal ok
        flag = "ok " if got == want else "FAIL"
        if got != want:
            ok = False
        print("%s %-52s got %s want %s" % (flag, what, got, want))

    check("original records (quads, 2 triangles each)", A.n, 8 + 1 + 2)
    check("implementation records", B.n, 5 + 1 + 2 + 3)
    d = D.diff_pair(A, B, 4.0)
    check("matched pairs", len(d["pa"]), 10)
    check("original-only records", int((~d["ma"]).sum()), 1)
    check("port-only records", int((~d["mb"]).sum()), 1)
    by = {}
    for a, b, ex, nr, st, td in zip(d["pa"], d["pb"], d["exact"], d["near"], d["sdiff"], d["tokdiff"]):
        by[(round(float(A.bbox[a][0])), round(float(A.bbox[a][1])))] = (bool(ex), bool(nr), tuple(st), bool(td))
    check("A exact", by[(100, 100)][0], True)
    check("B near, not exact", by[(300, 100)][:2], (False, True))
    check("C neither exact nor near", by[(500, 100)][:2], (False, False))
    check("F not exact (alpha 0.5 against 0.4)", by[(700, 100)][0], False)
    check("G state diff", by[(900, 100)][2], ("blend",))
    check("L state diff (dither enable)", by[(700, 300)][2], ("dither",))
    check("K token differs", by[(100, 300)][3], True)
    check("H class", sorted(set(A.cls[a] for a in d["pa"] if A.bbox[a][0] < 0)), ["offscreen"])
    check("draw-order conflicts", len(D.order_conflicts(A, d["pa"], B, d["pb"])), 1)
    rows = {r["cls"]: r for r in D.table(A, B, d)}
    check("class table rows sum to the matched pairs", sum(r["matched"] for r in rows.values()), 10)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
