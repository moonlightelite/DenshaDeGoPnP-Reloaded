#!/usr/bin/env python3
"""nat_bitcmp.py ORIG_TIMELINE(.csv|.gz) PORT_CONSOLE [--live-mmm 2] [--skip-first N]

Bit-level (float32) comparison of the original's per-tick Speed (timeline `speed`) and _RunMove (`runmove`) against the port's [nat2] `spdk` / `rm` (%.9g of the float):
pairs the LIVE segments (mainMapMode == 2 rows) of the original with the port's segments by the row index inside the segment (nat_pair.py's pairing), prints per segment the number
of paired ticks, the number of ticks whose Speed bit pattern differs, the first such tick (and its L), and the same for _RunMove.
"""
import csv, gzip, re, struct, sys

KV = re.compile(r"(\w+)=(\S+)")


def f32(x):
    return struct.unpack("<I", struct.pack("<f", float(x)))[0]


def open_any(p):
    return gzip.open(p, "rt", newline="") if p.endswith(".gz") else open(p, newline="")


def load_orig(path, live_mmm):
    segs, cur = [], None
    for r in csv.DictReader(open_any(path)):
        try:
            mmm = int(r["mmm"])
        except (KeyError, ValueError):
            continue
        if mmm != live_mmm:
            cur = None
            continue
        if cur is None:
            cur = []
            segs.append(cur)
        cur.append(r)
    return segs


def load_port(path, live_mmm):
    segs = {}
    seg = None
    for ln in open(path, errors="replace"):
        if "[nat] " in ln:
            d = dict(KV.findall(ln))
            try:
                mmm = int(d["mmm"]); sg = int(d["seg"]); j = int(d["j"])
            except (KeyError, ValueError):
                seg = None
                continue
            seg = (sg, j) if (mmm == live_mmm and sg >= 0) else None
        elif "[nat2] " in ln and seg is not None:
            d = dict(KV.findall(ln))
            try:
                if int(d["j"]) != seg[1]:
                    continue
                segs.setdefault(seg[0], {})[seg[1]] = (d["spdk"], d["rm"])
            except (KeyError, ValueError):
                continue
    return [segs[k] for k in sorted(segs)]


def main():
    a = sys.argv[1:]
    live = 2
    if "--live-mmm" in a:
        live = int(a[a.index("--live-mmm") + 1])
    o = load_orig(a[0], live)
    p = load_port(a[1], live)
    print("segments: original %d, port %d" % (len(o), len(p)))
    for k in range(min(len(o), len(p))):
        n = 0
        bs = br = 0
        fs = fr = None
        mx = 0.0
        for j, ro in enumerate(o[k]):
            pi = p[k].get(j)
            if pi is None:
                continue
            try:
                f32(pi[0]); f32(pi[1])
            except ValueError:
                continue   # a line another thread's output cut in half
            n += 1
            if f32(ro["speed"]) != f32(pi[0]):
                bs += 1
                if fs is None:
                    fs = (j, ro["L"], ro["speed"], pi[0])
                mx = max(mx, abs(float(ro["speed"]) - float(pi[0])))
            if f32(ro["runmove"]) != f32(pi[1]):
                br += 1
                if fr is None:
                    fr = (j, ro["L"], ro["runmove"], pi[1])
        print("segment %d: original %d rows, port %d, paired %d: Speed bit-different %d (max |d| %.3g km/h) first %s; _RunMove bit-different %d first %s" % (k, len(o[k]), len(p[k]), n, bs, mx, fs, br, fr))


main()
