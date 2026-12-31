#!/usr/bin/env python3
"""dsd_okid_cmp.py ORIG_DIR ORIG_FRAME OKID_LOG SWAP [IMPL_DIR IMPL_FRAME]

The distance-faded oki objects (state alpha < 1: the original's unbaked direct draws, uMVPMatrix = VP * A * L, src/graphics/oki_direct.h) of an original GL capture against the
implementation's `DGF_OKID_LOG` file of the same start frame (one `OKD` line per direct object of the frame SWAP: model, placement, alpha bits and the uMVPMatrix the
implementation computed, `OKF` = the frame's VP / camera block / BaseVector).

  original direct draws   the draws with an int16 position stream (GL_SHORT, stride 13), split by their uMVPMatrix: the implementation's OKD matrices, the overhead-wire strips (the
                          implementation capture's direct wire draws, when IMPL_DIR is given), everything else (sky, trains, headlight, unmatched)
  match                   16 / 16 bit-identical uMVPMatrix entries (+0 == -0) and, per matched draw, the bit-identical uColor.a (the OKD alpha against the draw's uniform)

Prints the number of implementation objects that found their original draws, the original draws no object explains (their program / count / alpha / texture), and the
alpha bit identity. `--cases FILE` writes the matched objects as a C++ header for tests/oki_direct_test.cpp (tests/oki_direct_data.h).
"""
import os
import struct
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))
import gldt_report as R  # noqa: E402


def fbits(x):
    return struct.unpack("<I", struct.pack("<f", float(x)))[0]


def same(a, b):
    return all(x == y or ((x | y) & 0x7fffffff) == 0 for x, y in zip(a, b))


def read_log(path, swap):
    hdr = None
    objs = []
    cur = None
    for line in open(path):
        p = line.split()
        if not p:
            continue
        if p[0] == "OKF":
            cur = int(p[1])
            if cur == swap:
                hdr = [int(x, 16) for x in p[2:]]
        elif p[0] == "OKD" and int(p[1]) == swap:
            objs.append({
                "oi": int(p[2]), "mi": int(p[3]), "amsId": int(p[4], 16), "dsc": int(p[5]),
                "pos": [int(x, 16) for x in p[6:9]], "rotY": int(p[9], 16), "scale": int(p[10], 16),
                "off": [int(x, 16) for x in p[11:14]], "alpha": int(p[14], 16), "mvp": [int(x, 16) for x in p[15:31]],
            })
    return hdr, objs


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    cases_out = None
    if "--cases" in sys.argv:
        cases_out = sys.argv[sys.argv.index("--cases") + 1]
        args = [a for a in args if a != cases_out]
    odir, ofr, log, swap = args[0], int(args[1]), args[2], int(args[3])
    cap = R.load(odir, ofr)
    hdr, objs = read_log(log, swap)
    print("implementation: %d direct oki objects at swap %d" % (len(objs), swap))
    wire = set()
    if len(args) >= 6:
        ci = R.load(args[4], int(args[5]))
        for d in ci.draws:
            u = d["uni"]
            if "uMvp" in u and "uMaskAlpha" in u and abs(u["uMaskAlpha"]["v"][0] - 1.0) < 1e-6 and d["call"] == "DrawArrays":
                pos = ci.verts(d, "pos")
                if pos is not None and len(pos) and np.abs(pos).max() > 2000.0 and np.all(pos == np.round(pos)):
                    wire.add(tuple(fbits(x) for x in u["uMvp"]["v"]))
    odraws = []
    for i, d in enumerate(cap.draws):
        a = cap.attr(d, "pos")
        if a is None or a["type"] != 5122:
            continue
        m = d["uni"].get("uMVPMatrix", {}).get("v")
        if not m or len(m) != 16:
            continue
        uc = d["uni"].get("uColor", {}).get("v", [0, 0, 0, 0])
        t0 = next((t for t in d["tex"] if t["u"] == 0), None)
        odraws.append({"i": i, "prog": d["prog"], "count": d["count"], "alpha": fbits(uc[3]), "mvp": [fbits(x) for x in m], "tex": (t0["w"], t0["h"]) if t0 else None})
    print("original: %d direct draws (int16 positions)" % len(odraws))
    byobj = {}
    used = set()
    for k, o in enumerate(objs):
        hits = [d for d in odraws if same(d["mvp"], o["mvp"])]
        byobj[k] = hits
        for d in hits:
            used.add(d["i"])
    found = sum(1 for k in byobj if byobj[k])
    a_ok = sum(1 for k, o in enumerate(objs) for d in byobj[k] if d["alpha"] == o["alpha"])
    a_n = sum(len(byobj[k]) for k in byobj)
    print("implementation objects whose uMVPMatrix is bit-identical to original draws: %d / %d  (draws: %d; uColor.a bit-identical on %d of them)" % (found, len(objs), a_n, a_ok))
    wire_hits = [d for d in odraws if d["i"] not in used and tuple(d["mvp"]) in wire]
    rest = [d for d in odraws if d["i"] not in used and tuple(d["mvp"]) not in wire]
    print("original draws explained by the implementation's wire strips: %d ; not explained: %d" % (len(wire_hits), len(rest)))
    kinds = {}
    for d in rest:
        key = (d["prog"], d["tex"], "a<1" if struct.unpack("<f", struct.pack("<I", d["alpha"]))[0] < 1.0 else "a=1")
        kinds.setdefault(key, []).append(d)
    for key, lst in sorted(kinds.items(), key=lambda kv: -len(kv[1])):
        print("   prog %d tex %s %s: %d draws (e.g. draw %d count %d)" % (key[0], key[1], key[2], len(lst), lst[0]["i"], lst[0]["count"]))
    miss = [k for k in byobj if not byobj[k]]
    if miss:
        print("implementation objects with NO identical original draw: %d (first: %s)" % (len(miss), [(objs[k]["mi"], objs[k]["oi"]) for k in miss[:8]]))
        # approximate pairing (a frame whose camera is not bit-identical, e.g. the rocking Yamanote 01 intro): the nearest original draw by the relative matrix difference
        def fl(bits):
            return np.array([struct.unpack("<f", struct.pack("<I", b))[0] for b in bits], dtype=np.float64)
        om = [(d, fl(d["mvp"])) for d in odraws]
        rel = []
        for k in miss:
            m = fl(objs[k]["mvp"])
            best = min(((np.abs(m - dm).max() / max(np.abs(m).max(), 1e-12), d) for d, dm in om), key=lambda t: t[0])
            rel.append((best[0], k, best[1]))
        rel.sort(key=lambda t: t[0])
        print("approximate pairing of the %d unmatched objects (max |dM| / max |M| to the nearest original draw): %s" % (len(rel), ", ".join("%.1e" % r[0] for r in rel)))
        within = [r for r in rel if r[0] < 2e-3]
        print("  within 2e-3: %d objects, uColor.a bit-identical to the paired draw's: %d" % (len(within), sum(1 for r in within if r[2]["alpha"] == objs[r[1]]["alpha"])))
    if cases_out and hdr is not None:
        with open(cases_out, "w") as f:
            f.write("// cut by tools/lane/dsd_okid_cmp.py from %s frame %d and %s (swap %d)\n" % (os.path.basename(odir), ofr, os.path.basename(log), swap))
            f.write("{%d, {%s}, {%s}, {%s}, {%s}, {%s}},\n" % (swap, ", ".join("0x%08x" % x for x in hdr[0:16]), ", ".join("0x%08x" % x for x in hdr[16:25]),
                                                               ", ".join("0x%08x" % x for x in hdr[25:28]), "", ""))
            for k, o in enumerate(objs):
                if not byobj[k]:
                    continue
                d = byobj[k][0]
                f.write("{%d, 0x%08x, %d, {%s}, 0x%08x, 0x%08x, {%s}, 0x%08x, {%s}},\n" % (
                    swap, o["amsId"], o["dsc"], ", ".join("0x%08x" % x for x in o["pos"]), o["rotY"], o["scale"], ", ".join("0x%08x" % x for x in o["off"]),
                    d["alpha"], ", ".join("0x%08x" % x for x in d["mvp"])))


if __name__ == "__main__":
    main()
