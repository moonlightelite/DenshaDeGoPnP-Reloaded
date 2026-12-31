#!/usr/bin/env python3
"""census_manifest.py - MANIFEST.json for tools/lane/census_diff.py from frame-gated original runs (tools/lane/orig_route_census.sh / orig_cam_sync.sh) and the
matching port runs (tools/lane/impl_match_batch.py --gldt):

    census_manifest.py OUT.json  NAME:LINELABEL:ORIG_RUN_DIR:IMPL_RUN_DIR  [NAME:...]

ORIG_RUN_DIR holds captures.jsonl and the ring copies (gl/<tag>/ or <tag>/ with fr_N.jsonl[.gz], geo_N.bin[.gz], shot_N.ppm[.gz]); IMPL_RUN_DIR is the
impl_match_batch.py OUTDIR (gl/c<idx>/ with the port's recorder frames and labels.txt). One manifest item per capture that carries a gate record (the frame
gate's swap number names the presented frame). The item name is NAME_<kind><metres> (e.g. y01c0_freeze1000).
"""
import json
import os
import sys


def main():
    out = sys.argv[1]
    items = []
    for spec in sys.argv[2:]:
        name, line, odir, idir = spec.split(":", 3)
        for l in open(os.path.join(odir, "captures.jsonl")):
            r = json.loads(l)
            g = r.get("gate")
            if not g:
                continue
            tag = g["tag"]
            od = None
            for cand in (os.path.join(odir, "gl", tag), os.path.join(odir, tag)):
                if os.path.isdir(cand):
                    od = cand
                    break
            idx = r["idx"]
            idr = os.path.join(idir, "gl", "c%03d" % idx)
            if od is None or not os.path.isdir(idr):
                print("skip %s idx %d: original ring %s / port capture %s missing" % (name, idx, od, idr), file=sys.stderr)
                continue
            snap = g.get("snapshot", {})
            sp = snap.get("speed", 0.0)
            items.append({"name": "%s_%s%d" % (name, r["kind"], int(round(r["p_marker"]))), "line": line, "kind": r["kind"],
                          "pos": "p%.0f (leg %s)" % (r["p_marker"], r.get("leg", 1)), "order": r["p_marker"], "speed": float(sp) if sp is not None else None,
                          "orig": {"dir": od, "frame": int(g["swapno"])}, "impl": {"dir": idr, "frame": None, "labels": os.path.join(idr, "labels.txt")}})
    json.dump(items, open(out, "w"), indent=1)
    print("%d items -> %s" % (len(items), out))


if __name__ == "__main__":
    main()
