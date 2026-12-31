#!/usr/bin/env python3
"""gldt_state_diff.py ORIG_DIR IMPL_DIR [--of N] [--if N] [--md OUT.md] - GL state classes of two captures side by side.

Draws are grouped into comparable CLASSES by what they are, not by program ids:
  sky      full-screen textured quad drawn first with the depth test off
  world    perspective 3D draws (perspective MVP), textured or flat
  hud-tex  orthographic textured draws (sprites, fonts, panels)
  hud-flat orthographic flat-colour draws (rects, text pixels)
For every class and side the table lists the state signature (blend enable and function, depth test/mask/
function, cull, stencil/scissor, texture filter and wrap, alpha reference) with the draw counts, so a state
that the original never uses (or always uses) is visible at a glance.
"""
import argparse
import collections
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gldt_report as R  # noqa: E402


def is_ortho(cap, d):
    m = cap.mvp(d)
    if m is not None:
        return abs(m[3, 3] - 1.0) < 1e-6 and abs(m[3, 0]) < 1e-9 and abs(m[3, 1]) < 1e-9 and abs(m[3, 2]) < 1e-9
    res, _ = cap.uniform(d, "uResolution")
    return bool(res)


def classify(cap, d, first):
    textured = any(t["u"] == 0 for t in d["tex"]) and R.prog_label(cap, d) not in ("flat2d", "flat3d", "flat2d-mvp")
    if is_ortho(cap, d):
        if first and not d["en"]["depth"] and d["count"] == 6 and textured:
            bb = cap.bbox(d, clip_to_view=True)
            vp = d.get("vp") or [0, 0, 1280, 720]
            if bb is None or (bb[2] - bb[0] > 0.9 * vp[2] and bb[3] - bb[1] > 0.9 * vp[3]):
                return "sky"
        return "hud-tex" if textured else "hud-flat"
    return "world"


def sig(cap, d):
    e = d["en"]
    t0 = next((t for t in d["tex"] if t["u"] == 0), None)
    t1 = next((t for t in d["tex"] if t["u"] == 1), None)
    ar, _ = cap.uniform(d, "uAlphaRef")
    return (
        "blend=%d(%x,%x/%x,%x)" % (e["blend"], d["blend"][0], d["blend"][1], d["blend"][2], d["blend"][3]),
        "depth=%d mask=%d func=%x" % (e["depth"], d["depth"][1], d["depth"][0]),
        "cull=%d(%x)" % (e["cull"], d["cull"][0]),
        "scissor=%d stencil=%d" % (e["scissor"], e["stencil"]),
        "tex0=%s" % ("-" if not t0 else "min%x/mag%x/wrap%x,%x%s" % (t0["min"], t0["mag"], t0["ws"], t0["wt"], "/cmp" if t0.get("cmp") else "")),
        "tex1=%s" % ("-" if not t1 else "%dx%d min%x/mag%x/wrap%x,%x" % (t1["w"], t1["h"], t1["min"], t1["mag"], t1["ws"], t1["wt"])),
        "aref=%s" % (("%.3f" % ar[0]) if ar else "-"),
    )


def classes(cap):
    out = collections.OrderedDict()
    for i, d in enumerate(cap.draws):
        c = classify(cap, d, i == 0)
        out.setdefault(c, collections.OrderedDict()).setdefault((d["call"],) + sig(cap, d), []).append(d)
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("orig")
    ap.add_argument("impl")
    ap.add_argument("--of", type=int, default=None)
    ap.add_argument("--if", dest="iff", type=int, default=None)
    ap.add_argument("--md", default=None)
    a = ap.parse_args()
    co = R.load(a.orig, a.of)
    ci = R.load(a.impl, a.iff)
    clo, cli = classes(co), classes(ci)
    lines = []
    lines.append("original frame %d: %d draws; implementation frame %d: %d draws\n" % (co.frame, len(co.draws), ci.frame, len(ci.draws)))
    for cls in ["sky", "world", "hud-tex", "hud-flat"]:
        lines.append("### class `%s`: original %d draws, implementation %d draws\n" % (cls, sum(len(v) for v in clo.get(cls, {}).values()), sum(len(v) for v in cli.get(cls, {}).values())))
        for side, cl in (("original", clo), ("implementation", cli)):
            lines.append("**%s**\n" % side)
            lines.append("| draws | call | blend | depth | cull | scissor/stencil | tex0 | tex1 | alpha ref |")
            lines.append("|---:|---|---|---|---|---|---|---|---|")
            for k, v in sorted(cl.get(cls, {}).items(), key=lambda kv: -len(kv[1])):
                lines.append("| %d | %s | %s |" % (len(v), k[0], " | ".join(k[1:])))
            lines.append("")
    txt = "\n".join(lines)
    print(txt)
    if a.md:
        open(a.md, "w").write(txt + "\n")


if __name__ == "__main__":
    main()
