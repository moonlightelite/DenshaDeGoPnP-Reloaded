#!/usr/bin/env python3
"""evl_cmp_test.py - the original's runtime event lists as a regression oracle (event-system study of 2026-11-12).

tests/oracle/orig_evlists_osaka31_leg1.json is the ORIGINAL's four group lists (game / sound / effect / taikou: 0x24-byte EVENT_TAG records) of Osaka diagram 31 at the first leg start, read from the running
original by tools/lane/orig_nat_census.sh (dump_event_lists). The port's lists (DGF_EVENT_LISTDUMP=1, `[evgrp]` lines of event_system.h atsComputeMeta) matched it bit for bit: 95 / 122 / 76 / 42 events, 0 type, 0 section and 0
absolute-position float32 bit mismatches (`python3 tools/lane/evl_cmp.py tests/oracle/orig_evlists_osaka31_leg1.json CONSOLE`). This test pins the oracle's facts and that evl_cmp.py's comparison sees a type, a section and
a one-ulp position change; it does not run the game.
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "tools", "lane"))
import evl_cmp  # noqa: E402

fail = 0


def check(cond, msg):
    global fail
    if cond:
        print("[PASS] " + msg)
    else:
        print("[FAIL] " + msg)
        fail += 1


def port_lines(orig, extra_front=0):
    """the oracle rendered as the port's [evgrp] lines (+ `extra_front` earlier events of the route walk per group, which the port lists and the original's runtime lists do not)"""
    lines = []
    for g in range(4):
        i = 0
        for k in range(extra_front):
            lines.append("[evgrp] g=%d i=%d type=0x1 sec=0 abs=%.6f rel=0.0" % (g, i, 1.0 + k))
            i += 1
        for e in orig[g]:
            lines.append("[evgrp] g=%d i=%d type=%#x sec=%d abs=%.9f rel=0.0" % (g, i, e["type"], e["sec"], e["pos"]))
            i += 1
    return lines


def load_port_from(lines, tmp):
    with open(tmp, "w") as f:
        f.write("\n".join(lines) + "\n")
    return evl_cmp.load_port(tmp)


def main():
    path = os.path.join(HERE, "oracle", "orig_evlists_osaka31_leg1.json")
    orig, blob = evl_cmp.load_orig(path)
    check(blob["nowSection"] == 7 and blob["runDir"] == 1, "the oracle: _NowSection 7, _RunDir 1 at the first leg start")
    check([len(orig[g]) for g in range(4)] == [95, 122, 76, 42], "the oracle: 95 / 122 / 76 / 42 events in the game / sound / effect / taikou lists")
    for g in range(4):
        secs = [e["sec"] for e in orig[g]]
        pos = [e["pos"] for e in orig[g]]
        check(secs == sorted(secs) and pos == sorted(pos) and secs[0] == 0 and secs[-1] == 10,
              "group %d: sections 0 .. 10 and absolute positions both non-decreasing in list order (trEvSetEventDist's forward numbering)" % g)
    check(orig[0][0]["type"] == 25 and abs(orig[0][0]["pos"] - 421.02655) < 1e-3 and orig[1][0]["type"] == 131 and orig[3][0]["type"] == 222,
          "the first events of the lists: game type 25 at 421.03 m, sound 131, taikou 222")

    tmp = os.path.join(os.environ.get("TMPDIR", "/tmp"), "evl_cmp_test_%d.txt" % os.getpid())
    try:
        # the port's lists equal the oracle (with extra route-walk events in front, as the port lists them): all clean
        port = load_port_from(port_lines(orig, extra_front=3), tmp)
        for g in range(4):
            res = evl_cmp.compare_group(orig[g], port[g])
            check(res is not None and res[0] == 3 and res[1] == len(orig[g]) and res[2:5] == (0, 0, 0), "group %d: an identical list compares clean after the 3 front events (offset 3, %d events)" % (g, len(orig[g])))
        # a wrong section, a wrong type and a one-ulp position change are each seen
        lines = port_lines(orig)
        k = next(i for i, ln in enumerate(lines) if ln.startswith("[evgrp] g=0 i=10 "))
        lines[k] = lines[k].replace("sec=", "sec=1")   # the digit 1 in front: section n -> 10 + n (never the oracle's)
        port = load_port_from(lines, tmp)
        res = evl_cmp.compare_group(orig[0], port[0])
        check(res is not None and res[3] == 1 and res[2] == 0 and res[4] == 0, "a changed section of one game event: exactly one section mismatch")
        lines = port_lines(orig)
        k = next(i for i, ln in enumerate(lines) if ln.startswith("[evgrp] g=1 i=20 "))
        lines[k] = lines[k].replace("type=0x", "type=0x1")
        port = load_port_from(lines, tmp)
        res = evl_cmp.compare_group(orig[1], port[1])
        check(res is not None and res[2] == 1, "a changed type of one sound event: exactly one type mismatch")
        e = orig[2][30]
        up = struct.unpack("<f", struct.pack("<I", struct.unpack("<I", struct.pack("<f", e["pos"]))[0] + 1))[0]
        lines = port_lines(orig)
        k = next(i for i, ln in enumerate(lines) if ln.startswith("[evgrp] g=2 i=30 "))
        lines[k] = "[evgrp] g=2 i=30 type=%#x sec=%d abs=%.9f rel=0.0" % (e["type"], e["sec"], up)
        port = load_port_from(lines, tmp)
        res = evl_cmp.compare_group(orig[2], port[2])
        check(res is not None and res[4] == 1, "a one-ulp position change of one effect event: exactly one position-bit mismatch (the absolute event frame is compared bit-exact)")
    finally:
        if os.path.exists(tmp):
            os.remove(tmp)
    if fail:
        print("%d failure(s)" % fail)
        return 1
    print("evl_cmp_test OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
