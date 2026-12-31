#!/usr/bin/env python3
"""cam_timeline.py RUN_DIR [--freeze N] [--rows K]

The per-logic-frame camera / physics registers of a tools/lane/orig_cam_sync.sh run ($RUN_DIR/timeline.csv, columns of tools/lane/cam_words.h) around its freezes
($RUN_DIR/captures.jsonl `gate`): for the K rows up to and including the freeze's logic frame the position (_RunRoutePos, RunDist), speed, _RunMove, the camera
registers CameraVec0 / CameraVec1 (base space), _ViewCant, comp_addviewcant, the trainsway oscillators and the per-frame steps of the eye (|d CameraVec0|, which
must be |_RunMove| when the camera follows the position of the same frame) and of the look direction.
"""
import csv
import json
import math
import os
import sys


def load_timeline(path):
    rows = []
    with open(path) as f:
        rd = csv.DictReader(f)
        for r in rd:
            d = {}
            for k, v in r.items():
                if k is None or v is None:
                    continue
                try:
                    d[k] = int(v)
                except ValueError:
                    try:
                        d[k] = float(v)
                    except ValueError:
                        d[k] = v
            rows.append(d)
    return rows


def main():
    a = sys.argv[1:]
    run = a[0]
    want = int(a[a.index("--freeze") + 1]) if "--freeze" in a else None
    K = int(a[a.index("--rows") + 1]) if "--rows" in a else 12
    rows = load_timeline(os.path.join(run, "timeline.csv"))
    byL = {r["L"]: r for r in rows}
    print("timeline rows %d (logic frames %d .. %d)" % (len(rows), rows[0]["L"], rows[-1]["L"]))
    for line in open(os.path.join(run, "captures.jsonl")):
        c = json.loads(line)
        g = c.get("gate")
        if not g or (want is not None and c["idx"] != want):
            continue
        L = g["frame"]
        print("== capture %d (%s) swap %s logic frame %s lag %s; live runDist %.4f, snapshot rundist %.4f (%.3f m behind the live memory)" % (
            c["idx"], c["kind"], g["swapno"], L, g["lag"], c["pre"]["runDist"], g["snapshot"]["rundist"], c["pre"]["runDist"] - g["snapshot"]["rundist"]))
        prev = None
        for l in range(L - K + 1, L + 1):
            r = byL.get(l)
            if r is None:
                print("  L=%d: no row" % l)
                continue
            cv0 = (r["cv0x"], r["cv0y"], r["cv0z"])
            cv1 = (r["cv1x"], r["cv1y"], r["cv1z"])
            yaw = math.degrees(math.atan2(cv1[0] - cv0[0], cv1[2] - cv0[2]))
            step = ""
            if prev is not None:
                d = math.sqrt(sum((cv0[i] - prev[0][i]) ** 2 for i in range(3)))
                step = "d|eye|=%.4f dyaw=%+.4f" % (d, yaw - prev[1])
            print("  L=%d sec %d.%02d rrp %d/%.4f rundist %.4f speed %.3f runmove %.5f | vcant %+.6f acomp %+.6f sway amp %.4f/%.4f/%.4f out %+.5f/%+.5f/%+.5f vt %d | eye (%.3f %.3f %.3f) yaw %.4f %s" % (
                l, r["secs"], r["tcnt"], r["rrp_id"], r["rrp_d"], r["rundist"], r["speed"], r["runmove"], r["vcant"], r["acomp"],
                r["amp1"], r["amp3"], r["amp2"], r["out1"], r["out3"], r["out2"], r["vt"], cv0[0], cv0[1], cv0[2], yaw, step))
            prev = (cv0, yaw)


if __name__ == "__main__":
    main()
