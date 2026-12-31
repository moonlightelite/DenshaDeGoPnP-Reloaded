#!/usr/bin/env python3
"""evl_cmp.py EVLISTS.json CONSOLE [--group g]: the ORIGINAL's runtime event lists (tools/lane/orig_nat_census.sh dump_event_lists: evlists_<tag>.json, 0x24-byte EVENT_TAG records of the game / sound / effect /
taikou / main lists) against the port's group lists (`[evgrp]` lines of DGF_EVENT_LISTDUMP=1, event_system.h atsComputeMeta): per group the counts, and per index the type, the section (+4) and the absolute
position (+0x18, compared as raw float32 bits: the proof of the absolute event frame, DGF_EVENT_ABS)."""
import json
import re
import struct
import sys


def load_orig(path):
    blob = json.load(open(path))
    out = {}
    for gi, nm in enumerate(("game", "sound", "effect", "taikou")):
        ent = blob["lists"][nm]
        raw = bytes.fromhex(ent.get("hex", ""))
        recs = []
        for k in range(ent["max"]):
            w = raw[k * 0x24:(k + 1) * 0x24]
            if len(w) < 0x24:
                break
            _, sec, typ, _, aux, cls, idn, pos, dist, ptr = struct.unpack("<iihhiiifiI", w)
            recs.append({"type": typ, "sec": sec, "pos": pos, "posbits": struct.unpack("<I", w[0x18:0x1c])[0], "cls": cls, "id": idn})
        out[gi] = recs
    return out, blob


def load_port(path):
    out = {0: [], 1: [], 2: [], 3: []}
    pat = re.compile(r"\[evgrp\] g=(\d+) i=(\d+) type=(0x[0-9a-f]+|0) sec=(-?\d+) abs=(\S+) rel=(\S+)")
    for ln in open(path, errors="replace"):
        m = pat.search(ln)
        if m:
            g = int(m.group(1))
            out[g].append({"type": int(m.group(3), 16), "sec": int(m.group(4)), "pos": float(m.group(5)), "rel": float(m.group(6))})
    return out


def compare_group(o, p):
    """One group: the original's records o against the port's p. Returns None when the original's first event is not in the port's list, else
    (alignment offset, compared count, type mismatches, section mismatches, position-bit mismatches, first mismatches, port events after the offset)."""
    # the port's lists hold more events than the original's (the port lists the whole route walk, the original's runtime lists start at their first event): align on the first original event
    # (same type and absolute position to 1 mm), then compare index by index
    off = None
    for k in range(len(p)):
        if o and p[k]["type"] == o[0]["type"] and abs(p[k]["pos"] - o[0]["pos"]) < 0.001:
            off = k
            break
    if off is None:
        return None
    p = p[off:]
    n = min(len(o), len(p))
    bad_t = bad_s = bad_p = 0
    first = []
    for i in range(n):
        if o[i]["type"] != p[i]["type"]:
            bad_t += 1
            if len(first) < 5:
                first.append((i, "type", o[i]["type"], p[i]["type"]))
            continue
        if o[i]["sec"] != p[i]["sec"]:
            bad_s += 1
            if len(first) < 5:
                first.append((i, "section", o[i]["sec"], p[i]["sec"]))
        pb = struct.unpack("<I", struct.pack("<f", p[i]["pos"]))[0]
        if pb != o[i]["posbits"]:
            bad_p += 1
            if len(first) < 5:
                first.append((i, "pos", "%.6f" % o[i]["pos"], "%.6f" % p[i]["pos"]))
    return off, n, bad_t, bad_s, bad_p, first, len(p)


def main():
    orig, blob = load_orig(sys.argv[1])
    port = load_port(sys.argv[2])
    only = int(sys.argv[sys.argv.index("--group") + 1]) if "--group" in sys.argv else None
    print("original: nowSection %s runDir %s" % (blob.get("nowSection"), blob.get("runDir")))
    for g in range(4):
        if only is not None and g != only:
            continue
        o, p = orig[g], port[g]
        res = compare_group(o, p)
        if res is None:
            print("group %d: the original's first event (type %#x at %.4f) is not in the port's list" % (g, o[0]["type"] if o else 0, o[0]["pos"] if o else 0.0))
            continue
        off, n, bad_t, bad_s, bad_p, first, np_ = res
        print("group %d: original %d events, port %d after the alignment offset %d; compared %d: type mismatches %d, section mismatches %d, absolute position bit mismatches %d" % (g, len(o), np_, off, n, bad_t, bad_s, bad_p))
        for x in first:
            print("   first mismatches: %s" % (x,))


if __name__ == "__main__":
    main()
