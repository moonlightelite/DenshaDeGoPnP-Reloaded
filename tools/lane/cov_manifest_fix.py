#!/usr/bin/env python3
"""cov_manifest_fix.py ORIGDIR MANIFEST.json [--line NAME] [--s-leg k=metres,...]: set the position label of a nat_manifest.py manifest from the gate's snapshot RunDist of every capture.

nat_manifest.py labels positions with the driver's `p_marker` (S_leg + the live RunDist word read through /proc, which is garbage in the SKIP-mode holds: 48519520); the frame-gated
snapshot (captures.jsonl gate.snapshot.rundist) is the leg-relative RunDist of the very logic frame. The cumulative marker metre = S_leg + that: S_leg of leg k comes from the
driver's log lines "leg k start: S_leg=..." (drive.log), read here.
"""
import argparse
import json
import os
import re

ap = argparse.ArgumentParser()
ap.add_argument("run")
ap.add_argument("manifest")
ap.add_argument("--line", default=None)
a = ap.parse_args()
items = json.load(open(a.manifest))
caps = {}
for ln in open(os.path.join(a.run, "captures.jsonl")):
    r = json.loads(ln)
    g = r.get("gate") or {}
    tag = os.path.basename((r.get("gl") or {}).get("dir", "").rstrip("/"))
    if tag:
        caps[tag] = (r.get("leg"), float((g.get("snapshot") or {}).get("rundist", 0.0)), r.get("kind"))
s_leg = {}
for ln in open(os.path.join(a.run, "drive.log"), errors="replace"):
    m = re.search(r"leg (\d+) start: S_leg=([-\d.]+)", ln)
    if m:
        s_leg[int(m.group(1))] = float(m.group(2))
for it in items:
    tag = os.path.basename(it["orig"]["dir"].rstrip("/"))
    if tag in caps:
        leg, rd, kind = caps[tag]
        cum = s_leg.get(leg or 1, 0.0) + rd
        it["pos"] = "%s leg %s p%.0f (leg-relative %.1f)" % (kind, leg, cum, rd)
        it["metre"] = round(cum, 1)
    if a.line:
        it["line"] = a.line
json.dump(items, open(a.manifest, "w"), indent=1)
print("fixed", len(items), "items")
