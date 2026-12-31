#!/usr/bin/env python3
"""census_manifest_pix.py - MANIFEST.json for tools/lane/census_pix.py from an original run's captures.jsonl + PNGs (no GL ring) and the matching
tools/lane/impl_match_batch.py --gldt output directory:

    census_manifest_pix.py OUT.json NAME:LINELABEL:ORIG_RUN_DIR:IMPL_RUN_DIR[:KINDS]  [...]

KINDS (default `legstart,legs,mid`): the capture kinds kept; moving captures (`free`, SIGSTOP freezes: the picture lags the registers by 8 .. 10 update steps) and the HUD-free
platform `stop` camera are not placed by the harness and are left out. ORIG_RUN_DIR holds captures.jsonl and the cap_*.png files; IMPL_RUN_DIR the impl_match_batch OUTDIR
(gl/c<idx>/ ...). Item name = NAME_<kind><marker metres>.
"""
import json
import os
import sys


def main():
    out = sys.argv[1]
    items = []
    for spec in sys.argv[2:]:
        parts = spec.split(":")
        name, line, odir, idir = parts[:4]
        kinds = set((parts[4] if len(parts) > 4 else "legstart,legs,mid").split(","))
        for l in open(os.path.join(odir, "captures.jsonl")):
            r = json.loads(l)
            if r["kind"] not in kinds:
                continue
            png = os.path.join(odir, r["file"])
            idr = os.path.join(idir, "gl", "c%03d" % r["idx"])
            if not os.path.exists(png) or not os.path.isdir(idr):
                print("skip %s idx %d (%s)" % (name, r["idx"], "no png" if not os.path.exists(png) else "no port capture"), file=sys.stderr)
                continue
            items.append({"name": "%s_%s%d" % (name, r["kind"][:5], int(round(r["p_marker"]))), "line": line, "kind": r["kind"], "pos": "p%.0f (leg %s)" % (r["p_marker"], r.get("leg", 1)),
                          "order": r["p_marker"], "orig_png": png, "orig_distStop": r.get("pre", {}).get("distStop"),
                          "port_console": os.path.join(idir, "c%03d.console.log" % r["idx"]), "impl": {"dir": idr, "frame": None, "labels": os.path.join(idr, "labels.txt")}})
    json.dump(items, open(out, "w"), indent=1)
    print("%d items -> %s" % (len(items), out))


if __name__ == "__main__":
    main()
