#!/usr/bin/env python3
"""cam_snapshot.py CAPTURES.jsonl [idx ...] : the registers of the PRESENTED frame of the freezes of tools/lane/orig_cam_sync.sh, as the port's pin words.

orig_cam_sync.sh stops the original with the frame gate (tools/lane/stop_gate.c, word set tools/lane/cam_words.h) right after the swap of the first frame whose
snapshot RunDist reaches the freeze metre; `gate.snapshot` of the capture record holds the registers of THAT logic frame (taken at the end of its update step), i.e. of
the picture on the screen - not the live memory read after the stop (`pre` / `post`), which was 8 .. 10 update steps ahead of the picture in a free-running freeze (1 step ahead with the gate's sync1 + drain).

`apply(rec)` returns a copy of the capture record whose `pre` (position, speed, clock, sky phase) and `sway` / `riltrain` dumps are rebuilt from the snapshot, so that
impl_match_batch.py (`--snapshot`) places the implementation on the picture's frame; `extra_env(rec)` adds the audit pins the snapshot makes possible:
  DGF_COMP_PIN=<rad>   comp_addviewcant (0x6d55d8), the roll rocking _addviewcant adds to _ViewCant (the port's fixed-step lanes draw none otherwise)
  DGF_SWAY_PIN=x,y     the three trainsway oscillators of the snapshot (sway_from_caps.sway_xy)
Run as a script it prints the words per capture.
"""
import json
import struct
import sys


def _f2i(x):
    return struct.unpack("<I", struct.pack("<f", x))[0]


def sway_xy(snap):
    """GameViewProc 0x1dca7e..0x1dcb04: x = out1 while osc A runs, y = out3 (osc B, amplitude clamped >= 0) + out2 (osc C) while they run."""
    amp3 = snap["amp3"]
    if amp3 < 0.0:
        amp3 = 0.0
    x = snap["out1"] if snap["amp1"] != 0.0 else 0.0
    y = 0.0
    if amp3 != 0.0:
        y = snap["out3"]
    if snap["amp2"] != 0.0:
        y = snap["out2"] + y
    return x, y


def train_pins(snap):
    out = []
    for k in (1, 2):
        rs = snap.get("t%d_rs" % k, 0)
        if rs < 1 or rs > 3:
            continue
        out.append("%d:%d:%.3f:%.3f" % (k, snap["t%d_rid" % k], snap["t%d_rd" % k], snap["t%d_cum" % k]))
    return ",".join(out) if out else "-"


def apply(rec):
    """A copy of the capture record with pre / sway / riltrain rebuilt from gate.snapshot (when there is one)."""
    g = rec.get("gate")
    if not g or "snapshot" not in g:
        return rec
    sn = g["snapshot"]
    r2 = json.loads(json.dumps(rec))
    pre = r2["pre"]
    pre.update({"speed": sn["speed"], "runDist": sn["rundist"], "distStop": sn["diststop"], "runRoute": sn["rrp_id"], "runRouteDist": sn["rrp_d"],
                "secs": sn["secs"], "tcnt": sn["tcnt"], "notch": sn["notch"], "brake": sn["brake"], "roty": sn["roty"]})
    r2["p_marker"] = rec["p_marker"] - (rec["pre"]["runDist"] - sn["rundist"])    # the marker metre of the picture
    # a sway dump in the layout sway_from_caps.py reads (0x4c bytes from 0x6d5598)
    raw = bytearray(0x4c)
    struct.pack_into("<ffi", raw, 0x10, sn["amp1"], sn["out1"], sn["ph1"])
    struct.pack_into("<ffi", raw, 0x1c, sn["amp3"], sn["out3"], sn["ph3"])
    struct.pack_into("<ffi", raw, 0x28, sn["amp2"], sn["out2"], sn["ph2"])
    r2["sway"] = raw.hex()
    # a riltrain dump with the slots' fields riltrain_dump.pins reads
    rt = bytearray(0x74 * 16)
    for k in (1, 2):
        base = 0x74 * k
        struct.pack_into("<i", rt, base + 0x28, sn.get("t%d_rs" % k, 0))
        struct.pack_into("<f", rt, base + 0x1c, sn.get("t%d_cum" % k, 0.0))
        struct.pack_into("<if", rt, base + 0x58, sn.get("t%d_rid" % k, 0), sn.get("t%d_rd" % k, 0.0))
    r2["riltrain"] = rt.hex()
    return r2


def extra_env(rec):
    g = rec.get("gate")
    if not g or "snapshot" not in g:
        return []
    return ["DGF_COMP_PIN=%.7f" % g["snapshot"]["acomp"]]


def main():
    only = set(int(a) for a in sys.argv[2:] if a.isdigit())
    for line in open(sys.argv[1]):
        r = json.loads(line)
        if only and r["idx"] not in only:
            continue
        g = r.get("gate")
        if not g:
            print("%d %s: no gate snapshot" % (r["idx"], r["kind"]))
            continue
        sn = g["snapshot"]
        sx, sy = sway_xy(sn)
        print("%d %s swap %s frame %s lag %s: marker %.3f (live %.3f, %.3f m ahead) speed %.3f route %d/%.4f acomp %.6f sway %.5f,%.5f vcant %.6f trains %s" % (
            r["idx"], r["kind"], g.get("swapno"), g.get("frame"), g.get("lag"), r["p_marker"] - (r["pre"]["runDist"] - sn["rundist"]), r["pre"]["runDist"],
            r["pre"]["runDist"] - sn["rundist"], sn["speed"], sn["rrp_id"], sn["rrp_d"], sn["acomp"], sx, sy, sn["vcant"], train_pins(sn)))


if __name__ == "__main__":
    main()
