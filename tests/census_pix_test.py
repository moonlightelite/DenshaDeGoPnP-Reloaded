#!/usr/bin/env python3
"""census_pix_test.py - regression test of tools/lane/census_pix.py: the pixel census of an original screenshot against a port capture.

The port capture is the synthetic one of draw_stream_diff_test.py (one oki-labelled draw of three quads A / B / C, id=0000000a = bld12_a.ams); the 'original' screenshot is the
port's shot with a planted difference over quad C (a colour shift of 60 levels): the census must report exactly that blob, attribute it to the port label `oki`, the family
`bld#_a`, and report nothing for the unchanged quads A and B. A second item with the planted difference where the port draws nothing must say `port: nothing`.
Run: python3 tests/census_pix_test.py
"""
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
    from PIL import Image  # noqa: E402
    import census_diff_test as CT  # noqa: E402
    import census_pix as CP  # noqa: E402
except ImportError as ex:
    print("census_pix_test: SKIPPED (%s)" % ex)
    sys.exit(77)


def main():
    tmp = tempfile.mkdtemp(prefix="censuspix_test_", dir=os.environ.get("TMPDIR") or os.getcwd())
    od, idir = CT.build(tmp)
    # the port's shot: noise (so that the sky mask does not swallow the frame), the same noise in the 'original'
    rng = np.random.RandomState(7)
    base = rng.randint(20, 200, size=(720, 1280, 3)).astype("uint8")
    Image.fromarray(base).save(os.path.join(idir, "shot_1.ppm"))
    orig = base.copy()
    orig[100:140, 500:550] = np.clip(orig[100:140, 500:550].astype(int) + 60, 0, 255)     # quad C of the port capture (x 500..550, y 100..140; quads A and B sit under the audit HUD box of the left panel)
    orig[300:340, 700:760] = np.clip(orig[300:340, 700:760].astype(int) + 60, 0, 255)     # where the port draws nothing
    Image.fromarray(orig).save(os.path.join(tmp, "orig.png"))
    names = os.path.join(tmp, "names.tsv")
    with open(names, "w") as f:
        f.write("10\tbld12_a.ams\n")
    out = os.path.join(tmp, "out")
    os.makedirs(out)
    it = {"name": "t_mid100", "line": "Test", "pos": "p100", "kind": "mid", "order": 100, "orig_png": os.path.join(tmp, "orig.png"),
          "impl": {"dir": idir, "frame": None, "labels": os.path.join(idir, "labels.txt")}}
    row = CP.run_item(it, out, CP.CD.load_names(names))
    by = row["by_label"]
    assert by.get("oki", 0) >= 1800 and by.get("port: nothing", 0) >= 2000, by           # quad B 50 x 40 = 2000 px, the empty box 60 x 40 = 2400 px (the quad's edge pixels vary)
    assert row["by_family"].get("bld#_a", 0) >= 1800, row["by_family"]
    labs = [b["label"][0][0] for b in row["blobs"]]
    assert "oki" in labs and "port: nothing" in labs, row["blobs"]
    assert row["px_gt12"] < 4800, row["px_gt12"]          # nothing else differs
    assert os.path.exists(os.path.join(out, "crops", "t_mid100_b0.png"))
    # the placement gate: the planted frame is placed (scene drawn, patches at (0,0)); the same screenshot shifted by 3 px is NOT placed
    assert row["placed"] and row["scene_tris"] > 0 and row["grid_ratio"] is not None and row["grid_ratio"] > 0.9, (row["placed"], row["grid_ratio"], row["not_placed_reason"])
    Image.fromarray(np.roll(base, 3, axis=1)).save(os.path.join(tmp, "orig_shifted.png"))
    it2 = dict(it, name="t_shift", orig_png=os.path.join(tmp, "orig_shifted.png"), orig_distStop=100.0)
    row2 = CP.run_item(it2, out, CP.CD.load_names(names))
    assert not row2["placed"] and "patch shifts" in row2["not_placed_reason"], row2["not_placed_reason"]
    # the table renders it
    ns = types.SimpleNamespace(outdir=out, md=os.path.join(tmp, "t.md"))
    import contextlib
    import io
    buf = io.StringIO()
    with contextlib.redirect_stdout(buf):
        CP.cmd_table(ns)
    assert "t_mid100" in buf.getvalue() and "bld#_a" in buf.getvalue(), buf.getvalue()
    print("census_pix_test: OK", by)


if __name__ == "__main__":
    base = os.environ.get("TMPDIR") or os.getcwd()
    try:
        main()
    finally:
        for n in os.listdir(base):
            if n.startswith("censuspix_test_") or n.startswith("census_test_") or n.startswith("dsd_test_"):
                shutil.rmtree(os.path.join(base, n), ignore_errors=True)
