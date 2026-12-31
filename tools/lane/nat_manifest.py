#!/usr/bin/env python3
"""nat_manifest.py - pair the ring captures of a natural-drive ORIGINAL hold with the frames of the port's natural run, calibrate the frame offset, write the census manifest.

    nat_manifest.py --run ORIGDIR --impl IMPLDIR --console IMPL.console.log [--name-prefix y01] [--line "Yamanote 01"] [--c N] [--out MANIFEST.json]

ORIGDIR = a tools/lane/orig_nat_census.sh output with plan/plan.json (tools/lane/nat_plan.py); IMPLDIR = tools/lane/impl_nat.sh output (fr_N.jsonl[.gz], geo_N.bin, shot_N.ppm, labels.txt),
IMPL.console.log its console log (DGF_NAT_TRACE `[nat] ... swap=S seg=k j=J` lines).

Pairing: the original capture is logic frame L of live segment seg (j = L - L_edge); the port's sim frame (seg, j) ended at swap S; the picture of that sim frame is the recorder frame
N = S + c (c a small constant of the port's pipeline). c is CALIBRATED per run on the moving captures: for every candidate frame N of a capture's window the whole-frame MAE of the port's
shot against the original's shot is computed, the best N gives c = N - S; the mode over the captures is used (a standstill capture cannot calibrate: all its frames agree). --c overrides.
Output: a census_diff.py manifest (name, line, pos, kind, speed, orig {dir, frame}, impl {dir, frame, labels}).
"""
import argparse
import collections
import gzip
import json
import os
import re
import sys

import numpy as np

KV = re.compile(r"(\w+)=(\S+)")


def read_ppm(path):
    op = gzip.open if path.endswith(".gz") else open
    with op(path, "rb") as f:
        data = f.read()
    m = re.match(rb"P6\s+(\d+)\s+(\d+)\s+(\d+)\s", data)
    w, h = int(m.group(1)), int(m.group(2))
    return np.frombuffer(data[m.end():], dtype=np.uint8, count=w * h * 3).reshape(h, w, 3)


def find(d, stem):
    for suf in ("", ".gz"):
        p = os.path.join(d, stem + suf)
        if os.path.exists(p):
            return p
    return None


def load_nat_lines(console):
    """(seg, j) -> swap of the `[nat]` line (end of that sim frame)."""
    m = {}
    for ln in open(console, errors="replace"):
        if "[nat] " not in ln:
            continue
        d = dict(KV.findall(ln))
        try:
            m[(int(d["seg"]), int(d["j"]))] = int(d["swap"])
        except (KeyError, ValueError):
            continue
    return m


def impl_frames(impl):
    out = set()
    for f in os.listdir(impl):
        mm = re.match(r"fr_(\d+)\.jsonl(\.gz)?$", f)
        if mm:
            out.add(int(mm.group(1)))
    return out


def ensure_plain(d, n):
    import subprocess
    for stem in ("fr_%d.jsonl", "geo_%d.bin", "shot_%d.ppm"):
        f = os.path.join(d, stem % n)
        if not os.path.exists(f) and os.path.exists(f + ".gz"):
            subprocess.run(["gunzip", "-kf", f + ".gz"], check=False)


def mae(a, b):
    return float(np.abs(a.astype(np.int16) - b.astype(np.int16)).mean())


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--run", required=True)
    ap.add_argument("--impl", required=True)
    ap.add_argument("--console", required=True)
    ap.add_argument("--name-prefix", default="nat")
    ap.add_argument("--line", default="")
    ap.add_argument("--c", type=int, default=None)
    ap.add_argument("--out", default=None)
    a = ap.parse_args()
    plan = json.load(open(os.path.join(a.run, "plan", "plan.json")))
    nat = load_nat_lines(a.console)
    have = impl_frames(a.impl)
    cands = collections.OrderedDict()
    votes = collections.Counter()
    notes = []
    for c in plan["captures"]:
        S = nat.get((c["seg"], c["j"]))
        if S is None:
            notes.append("%s: the port has no [nat] line for seg %d j %d" % (c["tag"], c["seg"], c["j"]))
            continue
        od = os.path.join(a.run, "gl", c["tag"])
        osh = find(od, "shot_%d.ppm" % c["swapno"])
        best = None
        if osh and (c.get("speed") or 0) > 1.0:
            o_img = read_ppm(osh)
            for N in sorted(have):
                if abs(N - S) > 8:
                    continue
                ish = find(a.impl, "shot_%d.ppm" % N)
                if not ish:
                    continue
                e = mae(o_img, read_ppm(ish))
                if best is None or e < best[0]:
                    best = (e, N)
            if best:
                votes[best[1] - S] += 1
                notes.append("%s (seg %d j %d, %.1f km/h): swap %d, best frame %d (c %+d, whole-frame MAE %.3f)" % (c["tag"], c["seg"], c["j"], c["speed"], S, best[1], best[1] - S, best[0]))
        cands[c["tag"]] = (c, S)
    c_use = a.c if a.c is not None else (votes.most_common(1)[0][0] if votes else 1)
    notes.append("frame offset c = %+d (votes %s)" % (c_use, dict(votes)))
    items = []
    for tag, (c, S) in cands.items():
        N = S + c_use
        if N not in have:
            notes.append("%s: recorder frame %d not recorded by the port" % (tag, N))
            continue
        ensure_plain(a.impl, N)
        items.append({"name": "%s_%s" % (a.name_prefix, tag), "line": a.line, "pos": "%s leg %s p%.0f" % (c["kind"], c.get("leg"), c["p_marker"] or 0), "kind": c["kind"], "speed": c.get("speed"),
                      "orig": {"dir": os.path.join(a.run, "gl", tag), "frame": c["swapno"]},
                      "impl": {"dir": a.impl, "frame": N, "labels": os.path.join(a.impl, "labels.txt")}})
    out = a.out or os.path.join(a.impl, "manifest.json")
    json.dump(items, open(out, "w"), indent=1)
    print("\n".join(notes))
    print("manifest %s: %d items" % (out, len(items)))


if __name__ == "__main__":
    main()
