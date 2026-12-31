#!/usr/bin/env python3
"""mseq_texcmp.py - texture CLASS decode check: every texture payload the ORIGINAL uploaded during a menu hold (tex/<token>.bin + uploads.log, tools/lane/orig_gldt_menuseq.sh TEX_ALL=1) against
the port's uploads of the same size (a port run with GLDT_TEXDUMP=1, tools/lane/mseq_port.sh TEX=1).

    mseq_texcmp.py ORIG_RUN PORT_DIR [--min-px 64] [--csv OUT.csv]

For each distinct original token (w x h, upload type RGBA 4444 / RGBA 8888; compressed ETC1 uploads are skipped): the original image is expanded to RGBA8 (4444: nibble x 17) and compared with
every distinct port payload of the same size; the best candidate's result is reported as EXACT (all texels equal), NEAR-4444 (equal once the port's channels are cut to 4 bits: the port holds
more bits than the original uploaded: v >> 4 == the original's nibble: the RGB / alpha of a T8 source that ConvTextureUse16 packs; a rendering difference of up to 15 levels), or the mean / max
difference of the best candidate (a decode difference), or NONE (no port texture of that size). A summary by (size, type) class is printed first.
"""
import argparse
import collections
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import dsd_tex as T  # noqa: E402


def table(d):
    out = {}
    for tid, lst in T.load_upload_table(d).items():
        for u in lst:
            if u["how"] != "tex":
                continue
            out.setdefault(u["tok"], u)
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("orig")
    ap.add_argument("port")
    ap.add_argument("--min-px", type=int, default=64)
    ap.add_argument("--csv", default=None)
    a = ap.parse_args()
    ot, pt = table(a.orig), table(a.port)
    port_by_size = collections.defaultdict(list)
    cache = {}

    def load(d, tok, u):
        key = (d, tok)
        if key not in cache:
            cache[key] = T.read_texture(d, dict(u, cmp=False, tok=tok))
        return cache[key]
    for tok, u in pt.items():
        if os.path.exists(os.path.join(a.port, "tex", tok + ".bin")):
            port_by_size[(u["w"], u["h"])].append(tok)
    rows = []
    for tok, u in sorted(ot.items(), key=lambda kv: (kv[1]["w"] * kv[1]["h"], kv[0])):
        if u["w"] * u["h"] < a.min_px or u["type"] not in (0x8033, 0x1401):
            continue
        if not os.path.exists(os.path.join(a.orig, "tex", tok + ".bin")):
            continue
        img = load(a.orig, tok, u)
        if img is None:
            continue
        best = None
        for ptok in port_by_size.get((u["w"], u["h"]), []):
            pimg = load(a.port, ptok, pt[ptok])
            if pimg is None or pimg.shape != img.shape:
                continue
            d = np.abs(img.astype(np.int32) - pimg.astype(np.int32))
            n4 = ((pimg.astype(np.int32) >> 4) * 17)
            d4 = np.abs(img.astype(np.int32) - n4)
            cand = (float(d.mean()), int(d.max()), float(d4.mean()), int(d4.max()), ptok)
            if best is None or cand[0] < best[0]:
                best = cand
        if best is None:
            res = "NONE"
        elif best[1] == 0:
            res = "EXACT"
        elif best[3] == 0 and u["type"] == 0x8033:
            res = "NEAR-4444"
        else:
            res = "DIFF"
        rows.append((u["w"], u["h"], "4444" if u["type"] == 0x8033 else "8888", tok, res, best))
    cls = collections.defaultdict(collections.Counter)
    for w, h, ty, tok, res, best in rows:
        cls[("%dx%d" % (w, h), ty)][res] += 1
    print("original tokens compared: %d" % len(rows))
    tot = collections.Counter(r[4] for r in rows)
    print("EXACT %d  NEAR-4444 %d  DIFF %d  NONE %d" % (tot["EXACT"], tot["NEAR-4444"], tot["DIFF"], tot["NONE"]))
    print()
    print("| size | type | EXACT | NEAR-4444 | DIFF | NONE |")
    print("|---|---|---:|---:|---:|---:|")
    for (sz, ty), c in sorted(cls.items(), key=lambda kv: (-(kv[1]["DIFF"] + kv[1]["NEAR-4444"] + kv[1]["NONE"]), kv[0])):
        print("| %s | %s | %d | %d | %d | %d |" % (sz, ty, c["EXACT"], c["NEAR-4444"], c["DIFF"], c["NONE"]))
    print()
    print("not exact, best port candidate (size type token: mean / max abs diff, the 4-bit-cut mean / max):")
    for w, h, ty, tok, res, best in rows:
        if res in ("DIFF", "NEAR-4444"):
            print("  %dx%d %s %s %s: %.2f / %d, 4-bit %.2f / %d (port %s)" % (w, h, ty, tok, res, best[0], best[1], best[2], best[3], best[4]))
    if a.csv:
        with open(a.csv, "w") as f:
            f.write("w,h,type,token,result,mean,max,mean4,max4,port\n")
            for w, h, ty, tok, res, best in rows:
                f.write("%d,%d,%s,%s,%s,%s\n" % (w, h, ty, tok, res, ",".join(str(x) for x in best) if best else ",,,,"))


if __name__ == "__main__":
    main()
