#!/usr/bin/env python3
"""cov_table.py - the COVERAGE TABLE of the coverage census (2026-11-12): feature x line x position -> matched / exact / original-only / port-only counts, pixels, MAE.

    cov_table.py ANNOT.json OUTDIR[,OUTDIR...] [--md OUT.md]

OUTDIR = census_diff.py run output (one <name>.json per position, the draw-stream census row). ANNOT.json maps a census position name to its feature tags:
    {"c23_fz3": {"line": "Chuo 23", "feat": ["roof-lit", "tunnel"], "note": "...", "metre": 5530}, ...}
Feature tags are chosen from the event list of the position (cov_features.py: roof pair 0xb6/0xb7, true tunnel 0xb5, crossing 0x83/0x84, station) and from the oki families the PORT drew
in the frame (the labelled draws: bridge / crossing / platform / human families by name stem, FEATURE_FAMILIES below).

Per position the table gives the scene classes together (plane + masked: the 3D world; sky dome and HUD apart): triangles of both sides, matched, exact (<= 0.02 px), off (> 0.25 px),
original-only, port-only, the visible pixels the unmatched triangles own, and the whole-frame MAE; per feature family the port's oki triangles of that family (matched / exact / port-only).
"""
import argparse
import collections
import json
import os
import re
import sys

# oki model family name stems (tools/lane/census_diff.py family(): digits -> '#') of the feature classes the census asked for
FEATURE_FAMILIES = collections.OrderedDict([
    # stems of tools/lane/census_diff.py family() (digits -> '#'), checked against the shipped model archives (names_*Model.tsv of oki_names.cpp)
    ("tunnel-structure", r"tnl"),
    ("bridge / viaduct / overpass", r"qiao|oshasi|yam_hasi|(^|_)hasi#|rikkyou|_over_|kouka|(^|_)r#kou#|dm_r#_bridge"),
    ("crossing / intersection", r"fumi|cross|kousa"),
    ("human / passengers", r"(^|_)hu_|human"),
    ("platform structures", r"st#hm|sthm|bl_st#|homn|stbenchi|(^|_)r#st#|oc_bo_st"),
    ("signals", r"singou|a#sig|spdp"),
    ("catenary poles / wires", r"ksn|kasen|hashira"),
    ("walls / fences / ground", r"wall|saku|fence|(^|_)grd|gardrail|fm_"),
    ("vegetation", r"tree"),
])


def fam_class(fam):
    for k, rx in FEATURE_FAMILIES.items():
        if re.search(rx, fam):
            return k
    return "buildings / other"


def load_rows(outdirs):
    rows = {}
    for d in outdirs:
        for f in sorted(os.listdir(d)):
            if f.endswith(".json"):
                r = json.load(open(os.path.join(d, f)))
                rows[r["name"]] = r
    return rows


def scene_totals(r):
    tot = collections.Counter()
    for k, v in r["classes"].items():
        if k.startswith("hud") or k in ("sky", "sky2d"):
            continue
        for n in ("ta", "tb", "m", "ex", "of", "oo", "io", "vo", "vi"):
            tot[n] += v[n]
    return tot


def family_totals(r):
    agg = collections.OrderedDict()
    for fam, v in r.get("oki_families", {}).items():
        c = fam_class(fam)
        e = agg.setdefault(c, collections.Counter())
        for n in ("tb", "m", "ex", "off", "io", "vm", "vi"):
            e[n] += v[n]
    return agg


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("annot")
    ap.add_argument("outdirs")
    ap.add_argument("--md", default=None)
    a = ap.parse_args()
    annot = json.load(open(a.annot))
    rows = load_rows(a.outdirs.split(","))
    L = []
    P = L.append
    P("# Coverage table (feature x line x position)\n")
    P("Scene classes together (plane + masked); `exact` = within 0.02 px, `off` = matched but more than 0.25 px apart, `oo` / `io` = original-only / port-only triangles, `vis oo / io` the "
      "pixels they own, MAE = whole-frame mean absolute error (shots of the same logic frame).\n")
    P("| position | line | feature(s) | metre | tris o / i | matched | exact | off | oo | io | vis px oo / io | MAE |")
    P("|---|---|---|---:|---|---:|---:|---:|---:|---:|---|---:|")
    for name in annot:
        r = rows.get(name)
        an = annot[name]
        if r is None:
            P("| %s | %s | %s | %s | (no census row) | | | | | | | |" % (name, an.get("line", ""), ", ".join(an.get("feat", [])), an.get("metre", "")))
            continue
        t = scene_totals(r)
        P("| %s | %s | %s | %s | %d / %d | %d | %d | %d | %d | %d | %d / %d | %s |" % (
            name, an.get("line", r.get("line", "")), ", ".join(an.get("feat", [])), an.get("metre", ""), t["ta"], t["tb"], t["m"], t["ex"], t["of"], t["oo"], t["io"], t["vo"], t["vi"],
            "%.2f" % r["err"]["mae_full"] if r.get("err") else ""))
    P("")
    P("## Port oki triangles by feature family (name stems), per position\n")
    P("| position | family class | port tris | matched | exact | off | port-only | vis px matched | vis px port-only |")
    P("|---|---|---:|---:|---:|---:|---:|---:|---:|")
    for name in annot:
        r = rows.get(name)
        if r is None:
            continue
        for c, e in family_totals(r).items():
            P("| %s | %s | %d | %d | %d | %d | %d | %d | %d |" % (name, c, e["tb"], e["m"], e["ex"], e["off"], e["io"], e["vm"], e["vi"]))
    out = "\n".join(L) + "\n"
    if a.md:
        open(a.md, "w").write(out)
    else:
        sys.stdout.write(out)


if __name__ == "__main__":
    main()
