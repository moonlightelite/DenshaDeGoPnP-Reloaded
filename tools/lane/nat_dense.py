#!/usr/bin/env python3
"""nat_dense.py - the FRAME-SEQUENCE identity test of the natural-drive census: the per-frame draw stream of a dense window of the ORIGINAL against the port's, tick by tick.

    nat_dense.py --orig DIR --orig-offset K --impl DIR --impl-frames F0:F1 --pair "N_o0:N_i0:COUNT" [--out OUT.csv] [--md OUT.md] [--static-tol T]
    nat_dense.py selftest

Both sides are tools/gldraw_trace.c captures (fr_N.jsonl or .gz) of CONSECUTIVE frames recorded with the draws swallowed (GLDT_SKIP_LOG: the draw stream is logged, nothing is rasterised); the pairing
of frames is given as `N_o0:N_i0:COUNT` = recorder frame N_o0 + k of the original is the picture of the same tick as recorder frame N_i0 + k of the port, k = 0 .. COUNT - 1 (the caller derives it
from the timeline's logic frame L and the port's `[nat] seg= j=` lines, tools/lane/nat_seq.sh).

Per frame every draw is reduced to (class, texture token, triangles): class = hud / hud+add (depth test off) | scene classes plane (atlas texture >= 1024 wide) / masked (two-sampler alpha test) /
prop (other textured) / flat (untextured), `+add` for additive blend; triangles from the draw mode and vertex count. The two frames' (class, texture) -> triangle maps are compared:
    diff(frame) = sum over keys |tri_orig - tri_impl|,   per class too.
The granularity of the draws differs (the original: one DrawElements per atlas plane, the port: small DrawArrays), the triangle counts per texture key do not. A constant per-key difference
(`static`, the median over the window) is a content difference of the two machines (a missing / extra object class); the DYNAMIC part is what moves relative to the median: the frames whose diff
differs from the window's median by more than --static-tol triangles are listed with the keys that changed (a door opens, a lamp changes colour, a train enters, an LOD tier flips).
"""
import argparse
import collections
import gzip
import json
import os
import statistics
import sys

GL_ONE = 1


def open_frame(d, n):
    for nm, op in (("fr_%d.jsonl" % n, open), ("fr_%d.jsonl.gz" % n, gzip.open)):
        p = os.path.join(d, nm)
        if os.path.exists(p):
            return op(p, "rt")
    return None


def tris(mode, count):
    if mode == 4:
        return count // 3
    if mode in (5, 6):
        return max(count - 2, 0)
    return 0


def classify(d):
    en = d.get("en", {})
    blend = d.get("blend", [0, 0])
    add = bool(en.get("blend")) and len(blend) > 1 and blend[1] == GL_ONE
    tex = d.get("tex", [])
    t0 = tex[0] if tex else None
    if not en.get("depth"):
        base = "hud"
    elif t0 is None:
        base = "flat"
    else:
        ar = (d.get("uni", {}).get("uAlphaRef") or {}).get("v", [0])
        two = len(tex) > 1 and tex[1].get("w", 0) > 1
        if two:
            base = "masked"
        elif t0.get("w", 0) >= 1024:
            base = "plane"
        else:
            base = "prop"
    return base + ("+add" if add else "")


def frame_signature(d, n):
    """(class, tex token) -> triangles of one frame; also the draw count and the world-draw colour words (uColor of the first draws of every class)."""
    f = open_frame(d, n)
    if f is None:
        return None
    sig = collections.Counter()
    ndraw = 0
    for ln in f:
        if not ln.startswith('{"k":"draw"'):
            continue
        try:
            dr = json.loads(ln)
        except ValueError:
            continue
        ndraw += 1
        cls = classify(dr)
        tex = dr.get("tex", [])
        tok = tex[0].get("tok", "-") if tex else "-"
        sig[(cls, tok)] += tris(dr.get("mode", 4), dr.get("count", 0))
    f.close()
    return sig, ndraw


def compare(so, si):
    keys = set(so) | set(si)
    per = collections.Counter()
    changed = {}
    for k in keys:
        a, b = so.get(k, 0), si.get(k, 0)
        if a != b:
            per[k[0]] += abs(a - b)
            changed[k] = (a, b)
    return per, changed


def run(a):
    n_o0, n_i0, cnt = (int(x) for x in a.pair.split(":"))
    rows = []
    for k in range(cnt):
        so = frame_signature(a.orig, n_o0 + k)
        si = frame_signature(a.impl, n_i0 + k)
        if so is None or si is None:
            rows.append({"k": k, "no": n_o0 + k, "ni": n_i0 + k, "missing": True})
            continue
        per, changed = compare(so[0], si[0])
        rows.append({"k": k, "no": n_o0 + k, "ni": n_i0 + k, "diff": sum(per.values()), "per": dict(per), "changed": changed, "draws_o": so[1], "draws_i": si[1]})
    return rows


def report(rows, tol, full=False):
    ok = [r for r in rows if not r.get("missing")]
    miss = [r["k"] for r in rows if r.get("missing")]
    lines = []
    lines.append("frames paired %d of %d (missing: %s)" % (len(ok), len(rows), miss[:10]))
    if not ok:
        return "\n".join(lines)
    med = statistics.median(r["diff"] for r in ok)
    lines.append("static difference (median over the window): %d triangles; min %d max %d" % (med, min(r["diff"] for r in ok), max(r["diff"] for r in ok)))
    classes = sorted({c for r in ok for c in r["per"]})
    for c in classes:
        vals = [r["per"].get(c, 0) for r in ok]
        lines.append("  class %-10s median %d  min %d  max %d" % (c, statistics.median(vals), min(vals), max(vals)))
    dyn = [r for r in ok if abs(r["diff"] - med) > tol]
    lines.append("dynamic frames (|diff - median| > %d): %d of %d" % (tol, len(dyn), len(ok)))
    prev = None
    for r in (dyn if full else dyn[:60]):
        lines.append("  k=%d (orig frame %d, port frame %d): diff %d (%+d vs median); classes %s" % (r["k"], r["no"], r["ni"], r["diff"], r["diff"] - med,
                                                                                                    ", ".join("%s %d" % kv for kv in sorted(r["per"].items()))))
    if len(dyn) > 60 and not full:
        lines.append("  ... %d more" % (len(dyn) - 60))
    return "\n".join(lines)


def selftest():
    import tempfile
    with tempfile.TemporaryDirectory() as d:
        def w(dirn, n, draws):
            os.makedirs(dirn, exist_ok=True)
            with open(os.path.join(dirn, "fr_%d.jsonl" % n), "w") as f:
                f.write('{"k":"clear","f":%d}\n' % n)
                for dr in draws:
                    f.write(json.dumps(dict(dr, k="draw")).replace('{"k": "draw"', '{"k":"draw"', 1) + "\n")

        def draw(mode, count, tokw, tok, depth=1, blend=(770, 771), second=False):
            tex = [{"u": 0, "w": tokw, "h": 256, "tok": tok}]
            if second:
                tex.append({"u": 1, "w": 2048, "h": 264, "tok": "m"})
            return {"k": "draw", "mode": mode, "count": count, "en": {"depth": depth, "blend": 1}, "blend": list(blend), "tex": tex}
        o, i = os.path.join(d, "o"), os.path.join(d, "i")
        for k in range(5):
            base = [draw(4, 300, 2048, "A"), draw(4, 90, 256, "B"), draw(4, 30, 2048, "M", second=True), draw(5, 6, 64, "H", depth=0)]
            w(o, 100 + k, base + ([draw(4, 60, 256, "SIG")] if k != 3 else []))
            # the port draws the same content in other draw granularity (A split in two draws), and misses the signal lamp in frames 1 .. 2
            w(i, 200 + k, [draw(4, 150, 2048, "A"), draw(4, 150, 2048, "A")] + base[1:] + ([draw(4, 60, 256, "SIG")] if k not in (1, 2) else []))
        a = argparse.Namespace(orig=o, impl=i, pair="100:200:5")
        rows = run(a)
        assert [r["diff"] for r in rows] == [0, 20, 20, 20, 0], [r["diff"] for r in rows]
        # per class: SIG (prop) 60 vertices = 20 triangles
        assert rows[1]["per"] == {"prop": 20}, rows[1]["per"]
        txt = report(rows, 5)
        assert "static difference" in txt and "dynamic frames" in txt
        # frame 3: the original has no SIG, the port has: the key difference is recorded with both counts
        assert rows[3]["changed"][("prop", "SIG")] == (0, 20), rows[3]["changed"]
        assert rows[1]["changed"][("prop", "SIG")] == (20, 0), rows[1]["changed"]
    print("nat_dense selftest OK")


def main():
    if len(sys.argv) > 1 and sys.argv[1] == "selftest":
        selftest()
        return
    ap = argparse.ArgumentParser()
    ap.add_argument("--orig", required=True)
    ap.add_argument("--impl", required=True)
    ap.add_argument("--pair", required=True, help="N_o0:N_i0:COUNT")
    ap.add_argument("--static-tol", type=int, default=8)
    ap.add_argument("--out", default=None)
    ap.add_argument("--md", default=None)
    a = ap.parse_args()
    rows = run(a)
    txt = report(rows, a.static_tol)
    print(txt)
    if a.md:
        open(a.md, "w").write(txt + "\n")
    if a.out:
        with open(a.out, "w") as f:
            f.write("k,orig_frame,impl_frame,diff,draws_o,draws_i,classes\n")
            for r in rows:
                if r.get("missing"):
                    f.write("%d,%d,%d,,,,missing\n" % (r["k"], r["no"], r["ni"]))
                else:
                    f.write("%d,%d,%d,%d,%d,%d,%s\n" % (r["k"], r["no"], r["ni"], r["diff"], r["draws_o"], r["draws_i"], ";".join("%s=%d" % kv for kv in sorted(r["per"].items()))))


if __name__ == "__main__":
    main()
