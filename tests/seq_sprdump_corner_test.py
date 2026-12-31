#!/usr/bin/env python3
"""seq_sprdump_corner_test.py - the `[sprdump]` line of a per-vertex colour quad (src/render/gl_renderer.h, the `rec.corner` branch: the station-result panel's grade-bar quads of
PutGradeBase section 3, sortPoly bit 13) is read by tools/lane/seq_sprdump_cmp.py like a flat box record (src 1x1), so the Windows lane can pair it with the original's flat record.

The quads were drawn by the port but missing from the dump: the Chuo 13 walk compared by sprite dump (ev 420 .. 1260) listed two flat white quads of the original (506 x 39.4 at x 125.7 /
646.9, y 488.6, a 0.3765) as original-only; they are these quads (colour words 0xd1dcbe / 0x5f7052 and 0xb8ceda / 0x4e8cb4, alpha 0x30 * 2 / 255 = 0.3765).
Run: python3 tests/seq_sprdump_corner_test.py
"""
import os
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "tools", "lane"))
import seq_sprdump_cmp as S  # noqa: E402


def check(cond, msg):
    if not cond:
        print("FAIL:", msg)
        sys.exit(1)


def main():
    lines = [
        "[seq] f=100 swap=8000\n",
        "[sprdump] swap=8000 i=90 src=1x1 box=125.700,488.600,631.400,528.000 col=0.0627,0.0627,0.0627,0.7529 add=0 depth=0.0100\n",
        "[sprdump] swap=8000 i=104 src=1x1 box=125.700,488.571,631.429,528.000 col=0.8196,0.8627,0.7451,0.3765 add=0 depth=0.0200 corner=1\n",
        "[sprdump] swap=8000 i=105 src=1x1 box=646.900,488.571,1152.600,528.000 col=1.0000,1.0000,0.7451,0.3765 add=0 depth=0.0200 corner=1\n",
    ]
    d = tempfile.mkdtemp()
    p = os.path.join(d, "console.txt")
    with open(p, "w") as f:
        f.writelines(lines)
    seq, spr = S.parse_console(p)
    recs = spr[8000]
    check(len(recs) == 3, "the flat box and the two corner quads are all records of the swap (got %d)" % len(recs))
    corner = [r for r in recs if r["i"] in (104, 105)]
    check(len(corner) == 2, "both corner quads are parsed")
    for r in corner:
        check(r["key"] == "1x1", "a corner quad is a flat record (src 1x1)")
        check(abs(r["col"][3] - 0.3765) < 1e-4, "its colour field carries the mean corner alpha")
        check(abs((r["box"][2] - r["box"][0]) - 505.7) < 0.1, "its box is the quad's bounding box (506 px wide)")
    print("seq_sprdump_corner_test: ALL PASS")


if __name__ == "__main__":
    main()
