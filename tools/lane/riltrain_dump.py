#!/usr/bin/env python3
"""riltrain_dump.py CAPTURES.jsonl : the original's other-train table at every capture of orig_route_multi.sh (route audit, Tokaido / Osaka).

The driver copy of the audit dumps 16 records of 0x74 bytes at 0x6d1618 (`_riltrain` array, entryRilTrain 0x1b5774): +0 index, +4 negTrainId, +8 moveMode,
+0x10 speed (m/frame), +0x14 posParamA, +0x18 posParamB (the running speed, km/h * 1/216), +0x1c cumDist (metres travelled), +0x24 accelPhase, +0x28 runState,
+0x58 route[0] = {routeID, dist} (the train's head), +0x70 trainType. Prints the slots that look used (runState != 0), with the player's _RunRoutePos for reference.
"""
import json
import struct
import sys


def pins(rec):
    """`slot:route:dist:cum,...` of the live other trains (slots 1 and 2, runState 1..3) of one capture: the argument of DGF_TRAIN_PIN."""
    raw = rec.get("riltrain")
    if not raw:
        return ""
    b = bytes.fromhex(raw)
    out = []
    for k in (1, 2):
        w = b[k * 0x74:(k + 1) * 0x74]
        if len(w) < 0x74:
            continue
        state = struct.unpack_from("<i", w, 0x28)[0]
        if state < 1 or state > 3:
            continue
        cum = struct.unpack_from("<f", w, 0x1c)[0]
        rid, rd = struct.unpack_from("<if", w, 0x58)
        out.append("%d:%d:%.3f:%.3f" % (k, rid, rd, cum))
    return ",".join(out) if out else "-"   # "-": the table had no live other train (DGF_TRAIN_PIN=- removes the port's)


def main():
    for line in open(sys.argv[1]):
        r = json.loads(line)
        raw = r.get("riltrain")
        pre = r["pre"]
        print("cap %d %s p=%.1f  game secs %d tcnt %d  player route %d/%.2f  runDist %.1f" % (
            r["idx"], r["kind"], r["p_marker"], pre["secs"], pre["tcnt"], pre["runRoute"], pre["runRouteDist"], pre["runDist"]))
        if not raw:
            print("   (no riltrain dump)")
            continue
        b = bytes.fromhex(raw)
        for k in range(len(b) // 0x74):
            w = b[k * 0x74:(k + 1) * 0x74]
            idx, neg, mode = struct.unpack_from("<iii", w, 0)
            speed, pa, pb, cum = struct.unpack_from("<ffff", w, 0x10)
            accel = struct.unpack_from("<f", w, 0x24)[0]
            state = struct.unpack_from("<i", w, 0x28)[0]
            rid, rd = struct.unpack_from("<if", w, 0x58)
            ttype = struct.unpack_from("<i", w, 0x70)[0]
            if state == 0 and idx == 0 and neg == 0:
                continue
            print("   slot %2d idx %d neg %d mode %d runState %d speed %.4f pA %.2f pB %.4f cum %.2f accel %.2f route %d/%.2f type %d" % (
                k, idx, neg, mode, state, speed, pa, pb, cum, accel, rid, rd, ttype))


if __name__ == "__main__":
    main()
