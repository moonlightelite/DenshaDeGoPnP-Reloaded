#!/usr/bin/env python3
"""ats_compare.py ORIG_CAPTURES.jsonl PORT_CONSOLE.log [BLOCK_TAG [CAPTURE_IDX]] : the original's atsSig records at the first live frame (or capture CAPTURE_IDX) against the port's
[atsdump] block of mapstart_DoorClose (or BLOCK_TAG: "change" = the dump written whenever a record input changed; the LAST such block whose t= is at or before the capture's clock).

ORIG_CAPTURES.jsonl: orig_route_multi.sh output (the "hud" field, HUDREGS default on); PORT_CONSOLE.log: a port run with DGF_EVENT_DUMP=1."""
import json
import re
import struct
import sys

tag = sys.argv[3] if len(sys.argv) > 3 else "mapstart_DoorClose"
cap_idx = int(sys.argv[4]) if len(sys.argv) > 4 else 0
r = None
for l in open(sys.argv[1]):
    rr = json.loads(l)
    if rr["idx"] == cap_idx:
        r = rr
        break
cap_secs = r["pre"]["secs"]
ats = bytes.fromhex(r["hud"]["ats"])
orig = []
for i in range(64):
    idx, typ, a8, ac, a10, chain, ev = struct.unpack_from("<iiiiiiI", ats, 8 + 0x1c * i)
    if chain == 0 and i >= 3:
        break
    orig.append((typ, a8, ac, a10, chain))

port = []
block = None
for line in open(sys.argv[2], errors="replace"):
    if "[atsdump]" in line and (" %s " % tag) in line:
        m_t = re.search(r" t=(-?\d+)", line)
        if tag == "change" and m_t and int(m_t.group(1)) > cap_secs:
            block = None
            continue
        if tag == "probe" and m_t and int(m_t.group(1)) != cap_secs:   # DGF_ATS_PROBE blocks: the one evaluated at the capture's clock
            block = None
            continue
        block = []
        port = block
        continue
    m = re.search(r"\[atsdump\]\s+rec\s+(\d+) idx=\d+ type=(-?\d+) a8=(-?\d+) ac=(-?\d+) a10=(-?\d+) chain=(-?\d+)", line)
    if m and block is not None:
        block.append(tuple(int(m.group(k)) for k in range(2, 7)))
    elif block is not None and "[atsdump]" not in line:
        block = None

n = max(len(orig), len(port))
same_tc = 0
same_all = 0
diffs = []
for i in range(n):
    o = orig[i] if i < len(orig) else None
    p = port[i] if i < len(port) else None
    if o and p and o[0] == p[0] and o[4] == p[4]:
        same_tc += 1
    if o == p:
        same_all += 1
    else:
        diffs.append("rec %2d orig %s port %s" % (i, o, p))
print("records: orig %d port %d; type+chain equal %d; all fields equal %d" % (len(orig), len(port), same_tc, same_all))
print("fields = (type, a8, ac, a10, chain)")
for d in diffs:
    print("  " + d)
