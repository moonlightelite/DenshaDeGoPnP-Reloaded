#!/usr/bin/env python3
"""census_diff_test.py - regression test of tools/lane/census_diff.py (the along-route census rows) on the synthetic captures of draw_stream_diff_test.py.

Builds the same planted pair (quads A exact / B near / C off, a triangle only in the original and one only in the implementation, the implementation's draw
labelled `oki mi=7 pl=2 id=0000000a`, archive entry 10 = bld12_a.ams), with the original's frame GZIPPED the way the frame-gated copies of tools/lane/orig_route_census.sh are, and checks that
`census_diff.py run` produces the census row (class counts, the per-label table, the per-family table with a names file, the original-only list by texture key)
and that `census_diff.py table` renders it. Run: python3 tests/census_diff_test.py
"""
import contextlib
import gzip
import io
import json
import os
import shutil
import sys
import tempfile
import types

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "..", "tools", "lane"))
sys.path.insert(0, os.path.join(HERE, "..", "tools"))

try:
    import numpy as np  # noqa: E402
    import draw_stream_diff_test as DT  # noqa: E402
    import census_diff as C  # noqa: E402
except ImportError as ex:
    print("census_diff_test: SKIPPED (%s)" % ex)
    sys.exit(77)


def build(tmp):
    od, idir = os.path.join(tmp, "orig"), os.path.join(tmp, "impl")
    wo, wi = DT.Writer(od), DT.Writer(idir)
    TEX = (4096, 4096)
    MVP = DT.MVP
    uo = {"uMVPMatrix": {"t": 35676, "sz": 1, "v": MVP}, "uColor": {"t": 35666, "sz": 1, "v": [0.9, 0.9, 0.8, 1.0]},
          "uTextureMatrix": {"t": 35674, "sz": 1, "v": [1 / 4096.0, 0, 0, 1 / 4096.0]}, "uTextureTrans": {"t": 35664, "sz": 1, "v": [0, 0]},
          "uUVOffset": {"t": 35664, "sz": 1, "v": [0, 0]}}
    ui = {"uMvp": {"t": 35676, "sz": 1, "v": MVP}, "uTex": {"t": 35678, "sz": 1, "v": [0]}, "uColor": {"t": 35666, "sz": 1, "v": [0.9, 0.9, 0.8, 1.0]}}
    quads = [("A", 100, 100, 50, 40, 0.0), ("B", 300, 100, 50, 40, 0.10), ("C", 500, 100, 50, 40, 0.60)]
    pos_o, uv_o, pos_i, uv_i = [], [], [], []
    for i, (name, x, y, w, h, shift) in enumerate(quads):
        pos_o += DT.quad(x, y, w, h)
        pos_i += DT.quad(x, y, w, h, dx=shift)
        q = DT.quad_uv(1000 + 100 * i, 2000, 64, 32)
        uv_o += q
        uv_i += [(u / 4096.0, v / 4096.0) for u, v in q]
    pos_o += DT.tri(800, 300, 30)
    uv_o += [(3000, 100), (3030, 100), (3000, 130)]
    pos_i += DT.tri(900, 500, 30)
    uv_i += [(3500 / 4096.0, 300 / 4096.0), (3530 / 4096.0, 300 / 4096.0), (3500 / 4096.0, 330 / 4096.0)]
    wo.draw(pos_o, uv_o, 1, TEX, blend=1, elements=True, uni=uo)
    wi.draw(pos_i, uv_i, 2, TEX, blend=0, elements=False, uni=ui)
    po = {"k": "prog", "id": 1, "vs": "v", "fs": "f", "uniforms": [{"name": n, "type": 0, "size": 1, "loc": i} for i, n in enumerate(
        ["uMVPMatrix", "uColor", "uTextureMatrix", "uTextureTrans", "uUVOffset", "s_texture"])], "attribs": []}
    pi = {"k": "prog", "id": 2, "vs": "v", "fs": "f", "uniforms": [{"name": n, "type": 0, "size": 1, "loc": i} for i, n in enumerate(
        ["uMvp", "uColor", "uTex"])], "attribs": []}
    wo.close([po])
    wi.close([pi])
    with open(os.path.join(idir, "labels.txt"), "w") as f:
        f.write("F 1 total 1\n0 oki mi=7 pl=2 id=0000000a\n")
    # the original's frame gzipped, as the frame-gated copies are
    for n in ("fr_1.jsonl", "geo_1.bin"):
        with open(os.path.join(od, n), "rb") as src, gzip.open(os.path.join(od, n + ".gz"), "wb") as dst:
            dst.write(src.read())
        os.unlink(os.path.join(od, n))
    return od, idir


def main():
    tmp = tempfile.mkdtemp(prefix="census_test_", dir=os.environ.get("TMPDIR") or os.getcwd())
    od, idir = build(tmp)
    names = os.path.join(tmp, "names.tsv")
    with open(names, "w") as f:
        f.write("10\tbld12_a.ams\n11\tsig03.ams\n")
    manifest = os.path.join(tmp, "manifest.json")
    json.dump([{"name": "t_freeze100", "line": "Test", "pos": "p100 (leg 1)", "kind": "freeze", "speed": 55.0, "order": 100,
                "orig": {"dir": od, "frame": 1}, "impl": {"dir": idir, "frame": None, "labels": os.path.join(idir, "labels.txt")}}], open(manifest, "w"))
    out = os.path.join(tmp, "out")
    ns = types.SimpleNamespace(manifest=manifest, outdir=out, names=names, only=None)
    buf = io.StringIO()
    with contextlib.redirect_stdout(buf):
        C.cmd_run(ns)
    assert "FAILED" not in buf.getvalue(), buf.getvalue()
    row = json.load(open(os.path.join(out, "t_freeze100.json")))
    p = row["classes"]["plane"]
    assert (p["ta"], p["tb"], p["m"], p["ex"], p["ne"], p["of"], p["oo"], p["io"]) == (7, 7, 6, 2, 2, 2, 1, 1), p
    assert row["impl_frame"] == 1 and row["orig_frame"] == 1
    lab = row["labels"]["oki"]
    assert (lab["tb"], lab["m"], lab["io"]) == (7, 6, 1), lab
    fam = row["oki_families"]["bld#_a"]
    assert fam["models"] == [7] and (fam["tb"], fam["m"], fam["io"], fam["ex"]) == (7, 6, 1, 2), fam
    assert row["orig_only_by_tkey"] and row["orig_only_by_tkey"][0][1] == 1, row["orig_only_by_tkey"]
    assert row["impl_only_by_tkey"] and row["impl_only_by_tkey"][0][1] == 1
    assert C.family("bl_hu_st07_01_0.ams") == "bl_hu_st#" and C.family("r14_bo_00_0081_0.ams") == "r#_bo" and C.family("R14_st07hm80_0.ams") == "r#_st#hm#"
    # the table renders the position and the class / label / family rows
    tns = types.SimpleNamespace(outdir=out, md=os.path.join(tmp, "t.md"), sort="name")
    buf = io.StringIO()
    with contextlib.redirect_stdout(buf):
        C.cmd_table(tns)
    text = buf.getvalue()
    assert "t_freeze100" in text and "| plane |" in text and "| bld#_a |" in text and "| oki |" in text, text
    print("census_diff_test: OK", p)


if __name__ == "__main__":
    base = os.environ.get("TMPDIR") or os.getcwd()
    try:
        main()
    finally:
        for n in os.listdir(base):
            if n.startswith("census_test_") or n.startswith("dsd_test_"):
                shutil.rmtree(os.path.join(base, n), ignore_errors=True)
