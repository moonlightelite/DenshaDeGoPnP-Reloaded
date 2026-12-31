#!/usr/bin/env python3
"""ats_dump_orig_hud.py CAPTURES.jsonl : decode the 'hud' field of orig_route_multi.sh captures (the original's atsSig / limit / guide words)."""
import json
import struct
import sys

for line in open(sys.argv[1]):
    r = json.loads(line)
    h = r.get("hud")
    if not h:
        print("no hud field in capture", r.get("idx"))
        continue
    ats = bytes.fromhex(h["ats"])
    lim = bytes.fromhex(h["lim"])
    gd = bytes.fromhex(h["guide"])
    print("== capture %s %s p=%s" % (r["idx"], r["kind"], r["p_marker"]))
    sigChk, atsTop = struct.unpack_from("<ii", ats, 0)
    print("sigChk %d atsTop %d" % (sigChk, atsTop))
    for i in range(64):
        idx, typ, a8, ac, a10, chain, ev = struct.unpack_from("<iiiiiiI", ats, 8 + 0x1c * i)
        if chain == 0 and i >= 3:
            break
        print("  rec %2d idx=%d type=%d a8=%d ac=%d a10=%d chain=%d ev=0x%x" % (i, idx, typ, a8, ac, a10, chain, ev))
    print("  words at +0x700..: " + " ".join("%d" % w for w in struct.unpack_from("<10i", ats, 0x700)))
    f = lambda off: struct.unpack_from("<f", lim, off)[0]
    i4 = lambda off: struct.unpack_from("<i", lim, off)[0]
    print("lim: lim[0..2]=%g %g %g comLim=%g lim_n[0..2]=%g %g %g comLimNext=%g speedLimit=%d b_Frm=%d comAtc=%g" % (
        f(0x20), f(0x24), f(0x28), f(0x2c), f(0x30), f(0x34), f(0x38), f(0x3c), i4(0x40), i4(0x44), f(0x48)))
    g = struct.unpack("<46i", gd[:46 * 4])
    print("guide state[3]=%s pending[3]=%s fade[3]=%s blink[3]=%s countdown[3]=%s counter[3]=%s flag[3]=%s" % (g[0:3], g[3:6], g[6:9], g[9:12], g[12:15], g[15:18], g[18:21]))
    print("guide targetPtr[3]=0x%x 0x%x 0x%x" % tuple(struct.unpack_from("<3I", gd, 0x6c)))
