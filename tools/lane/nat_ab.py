#!/usr/bin/env python3
"""nat_ab.py MANIFEST.json DEF_DIR LEQ_DIR [--out table.md] : the GL_LESS risk check of the natural-drive replay.
For every manifest position: the original's ring shot (orig dir/shot_<frame>.ppm[.gz]), the port's shot of the SAME frame number in DEF_DIR (default, GL_LESS) and LEQ_DIR (DGF_GL_DEPTH_LEQUAL=1).
Printed per position: pixels that differ between the two port frames (the data's sensitivity to the depth function), and on exactly those pixels how many are closer to the original in def / leq / equal and the summed
absolute error (sum over channels) of each against the original. Whole-frame differing pixel counts against the original (def, leq) are listed too."""
import gzip
import os
import re
import sys
import json

import numpy as np


def read_ppm(path):
    op = gzip.open if path.endswith(".gz") else open
    with op(path, "rb") as f:
        data = f.read()
    m = re.match(rb"P6\s+(\d+)\s+(\d+)\s+(\d+)\s", data)
    w, h = int(m.group(1)), int(m.group(2))
    return np.frombuffer(data[m.end():], dtype=np.uint8, count=w * h * 3).reshape(h, w, 3).astype(np.int32)


def find(d, stem):
    for suf in ("", ".gz"):
        p = os.path.join(d, stem + suf)
        if os.path.exists(p):
            return p
    return None


def main():
    man = json.load(open(sys.argv[1]))
    ddef, dleq = sys.argv[2], sys.argv[3]
    rows = []
    for it in man:
        o = find(it["orig"]["dir"], "shot_%d.ppm" % it["orig"]["frame"])
        f = it["impl"]["frame"]
        a = find(ddef, "shot_%d.ppm" % f)
        b = find(dleq, "shot_%d.ppm" % f)
        if not (o and a and b):
            rows.append((it["name"], "missing (orig %s def %s leq %s)" % (bool(o), bool(a), bool(b))))
            continue
        O, A, B = read_ppm(o), read_ppm(a), read_ppm(b)
        dab = np.abs(A - B).max(axis=2)
        m = dab > 0
        n = int(m.sum())
        eA = np.abs(A - O).sum(axis=2)
        eB = np.abs(B - O).sum(axis=2)
        closerA = int((eA[m] < eB[m]).sum())
        closerB = int((eB[m] < eA[m]).sum())
        wholeA = int((np.abs(A - O).max(axis=2) > 0).sum())
        wholeB = int((np.abs(B - O).max(axis=2) > 0).sum())
        rows.append((it["name"], n, closerA, closerB, int(eA[m].sum()), int(eB[m].sum()), wholeA, wholeB, (np.argwhere(m)[:6][:, ::-1].tolist())))
    print("| position | px differing def vs leq | closer to the original: def (LESS) | leq (LEQUAL) | sum abs err on those px def | leq | whole-frame differing px def | leq | first pixels (x,y) |")
    print("|---|---:|---:|---:|---:|---:|---:|---:|---|")
    for r in rows:
        if len(r) == 2:
            print("| %s | %s |" % r)
        else:
            print("| %s | %d | %d | %d | %d | %d | %d | %d | %s |" % r)


main()
