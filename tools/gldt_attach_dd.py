#!/usr/bin/env python3
"""gldt_attach_dd.py FRAME_DIR FRAME DD_DIR

Attach the vertex and index data of the glxtrace_dd draw dumps (draw_<seq>.bin, written by the buildings agent's
tracing run next to a glxtrace.c call trace; reader: scratchpad/buildings/an/ddread.py) to the frame fr_FRAME.jsonl that
tools/gldt_from_glxtrace.py made from that call trace (its draws carry the trace sequence number "seq").
Writes geo_FRAME.bin and rewrites fr_FRAME.jsonl so that tools/gldt_report.py / gldt_idbuf.py / gldt_align.py see the
same structure as a tools/gldraw_trace.c capture: att[].geo blocks with decoded float vertices and geoidx.

Dump header (little endian u32): magic 'DGDR', seq, prog, mode, count, type, stride, maxIdx, nattr, minPtr; then nattr x
(idx, size, type, norm, stride, offset), then idxBytes, vtxBytes, the index data and the vertex data (client memory from the
lowest attribute pointer on). Attribute roles are inferred from the layout: 4 x UNSIGNED_BYTE normalised = colour,
3 components = position, 2 components = uv.
"""
import json
import os
import struct
import sys

import numpy as np

DT = {0x1400: np.int8, 0x1401: np.uint8, 0x1402: np.int16, 0x1403: np.uint16, 0x1406: np.float32}


def read_dump(path):
    raw = open(path, "rb").read()
    h = struct.unpack_from("<10I", raw, 0)
    if h[0] != 0x52444744:
        return None
    seq, prog, mode, count, itype, stride, maxi, nat, minp = h[1:10]
    off = 40
    attrs = []
    for _ in range(nat):
        a = struct.unpack_from("<6I", raw, off)
        off += 24
        attrs.append(dict(idx=a[0], size=a[1], type=a[2], norm=a[3], stride=a[4], offset=a[5]))
    idxb, vtxb = struct.unpack_from("<2I", raw, off)
    off += 8
    idt = np.uint16 if itype == 0x1403 else (np.uint8 if itype == 0x1401 else np.uint32)
    idx = np.frombuffer(raw, dtype=idt, count=count, offset=off)
    off += idxb
    vtx = raw[off:off + vtxb]
    return dict(seq=seq, prog=prog, mode=mode, count=count, itype=itype, stride=stride, maxidx=maxi, attrs=attrs, idx=idx, vtx=vtx, minptr=minp)


def decode(d, a):
    dt = np.dtype(DT[a["type"]])
    n = d["maxidx"] + 1
    stride = a["stride"] if a["stride"] else a["size"] * dt.itemsize
    vtx = d["vtx"]
    need = (n - 1) * stride + a["offset"] + a["size"] * dt.itemsize
    if need > len(vtx):
        n = max((len(vtx) - a["offset"] - a["size"] * dt.itemsize) // stride + 1, 0)
    out = np.zeros((n, a["size"]), dtype=np.float32)
    for c in range(a["size"]):
        col = np.ndarray(shape=(n,), dtype=dt, buffer=vtx, offset=a["offset"] + c * dt.itemsize, strides=(stride,))
        v = col.astype(np.float32)
        if a["norm"]:
            if dt == np.uint8:
                v /= 255.0
            elif dt == np.int8:
                v = np.maximum(v / 127.0, -1.0)
            elif dt == np.uint16:
                v /= 65535.0
            elif dt == np.int16:
                v = np.maximum(v / 32767.0, -1.0)
        out[:, c] = v
    return out


def sampled_token(raw_idx, count, itype):
    """The glxtrace.c GLXTRACE_SAMPLED token of an index buffer: 0x<size>@s<fnv-sample>."""
    n = len(raw_idx)
    h = 1469598103934665603
    M = (1 << 64) - 1
    def mix(h, b):
        return ((h ^ b) * 1099511628211) & M
    for i in range(min(n, 64)):
        h = mix(h, raw_idx[i])
    for i in range(n - 64 if n > 64 else 64, n):
        h = mix(h, raw_idx[i])
    step = n // 4096 or 1
    for i in range(0, n, step):
        h = mix(h, raw_idx[i])
    for i in range(4):
        h = mix(h, (n >> (8 * i)) & 0xFF)
    return "0x%x@s%016x" % (n, h)


def role(a):
    if a["size"] == 4 and a["type"] == 0x1401 and a["norm"]:
        return "color"
    if a["size"] == 3:
        return "pos"
    if a["size"] == 2:
        return "uv"
    return "other"


def main():
    frame_dir, frame, dd = sys.argv[1], int(sys.argv[2]), sys.argv[3]
    # --drop 149,150: draw indices (fd) whose dump is known to be stale (dynamic vertex data that changed after the
    # first occurrence the dump run kept): their geometry is not attached
    drop = set()
    for arg in sys.argv[4:]:
        if arg.startswith("--drop="):
            drop = {int(x) for x in arg[7:].split(",") if x}
    path = os.path.join(frame_dir, "fr_%d.jsonl" % frame)
    recs = [json.loads(l) for l in open(path)]
    geo = open(os.path.join(frame_dir, "geo_%d.bin" % frame), "wb")
    off = 0
    nd = 0
    miss = 0
    # the dump run writes each distinct draw once (its first occurrence), so a later frame is matched by the
    # sampled hash of the index data (the call trace's token) and the program
    byTok = {}
    for fn in sorted(os.listdir(dd)):
        if not fn.startswith("draw_"):
            continue
        dd0 = read_dump(os.path.join(dd, fn))
        if dd0 is None:
            continue
        tok = sampled_token(dd0["idx"].tobytes(), dd0["count"], dd0["itype"])
        byTok.setdefault((tok, dd0["prog"], dd0["minptr"]), dd0)
        byTok.setdefault((tok, dd0["prog"]), dd0)
    for r in recs:
        if r.get("k") != "draw" or r["call"] != "DrawElements" or r["fd"] in drop:
            continue
        ptrs = [a["ptr"] for a in r.get("att", []) if a.get("en") and a.get("ptr")]
        d = byTok.get((r.get("itok", ""), r["prog"], min(ptrs) if ptrs else 0)) or byTok.get((r.get("itok", ""), r["prog"]))
        if d is None:
            miss += 1
            continue
        new_att = []
        for a in d["attrs"]:
            arr = decode(d, a)
            blob = arr.astype("<f4").tobytes()
            geo.write(blob)
            new_att.append({"loc": a["idx"], "name": "?", "role": role(a), "en": 1, "size": a["size"], "type": a["type"], "norm": a["norm"],
                            "stride": a["stride"], "buf": 0, "ptr": 0,
                            "geo": {"off": off, "n": int(arr.shape[0]), "dim": int(a["size"]), "v0": 0}})
            off += len(blob)
        for old in r.get("att", []):
            if not old.get("en"):
                new_att.append(old)
        r["att"] = new_att
        ib = d["idx"].astype("<u4").tobytes()
        geo.write(ib)
        r["geoidx"] = {"off": off, "n": int(len(d["idx"]))}
        off += len(ib)
        r["vmin"], r["vmax"] = 0, int(d["maxidx"])
        nd += 1
    geo.close()
    with open(path, "w") as f:
        for r in recs:
            f.write(json.dumps(r, separators=(",", ":")) + "\n")
    print("attached geometry to %d draws (%d without a dump), geo %d bytes" % (nd, miss, off))


if __name__ == "__main__":
    main()
