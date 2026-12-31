#!/usr/bin/env python3
"""route_walk.py - walk the ORIGINAL's route graph from a snapshot's route-table dump.

The run snapshot (tools/hud_data/run_orig_hud.sh, S0a) stores the live RouteTable (0x4c-byte records at [0x6f04e4]) and the
PointPack link bits ([0x6e6ca0+0x44], 8 bytes per route).  This reproduces RilGetRoutePosDistForword (0x209104) and
RilForwordRoute (0x207ecd) in float32 so a (routeId, dist) can be computed for 'travelled N metres from the start'.

  python3 -I route_walk.py SNAP.pkl            # verify 2054.0037 (Osaki marker -> Shinagawa marker) and print waypoints
  python3 -I route_walk.py SNAP.pkl pos 534    # route position 534 m after the Osaki marker
"""
import pickle, struct, sys
import numpy as np

f32 = np.float32


class Routes:
    def __init__(self, snap_path):
        d = pickle.load(open(snap_path, "rb"))
        blob = None
        for k, v in d["ranges"].items():
            if isinstance(k, tuple) and k[0] == "routes":
                blob = v
            if isinstance(k, tuple) and k[0] == "linkbits":
                self.bits = v
        self.blob = blob
        self.n = len(blob) // 0x4c
        self.mode = struct.unpack("<i", d["ranges"][0x6ec000][0x208:0x20c])[0]   # _CurrentPoint (0x6ec208)

    def rec(self, rid):
        o = rid * 0x4c
        a = struct.unpack_from("<6f6iH H 2i 4f", self.blob, o)  # start xyz, end xyz, bw0,bw1,fw0,fw1,railStart,railEnd, pointCount, pad, tags, 4 floats
        return {"fw0": a[8], "fw1": a[9], "pc": a[12], "edge0": a[17 + 0 - 0], "edgeraw": a}

    def length(self, rid):
        o = rid * 0x4c
        pc = struct.unpack_from("<h", self.blob, o + 0x30)[0]
        return f32(pc - 1) * f32(1.25)

    def link(self, rid):
        """(next route id, edge distance) at the current point mode (RilForwordRoute branch rule)."""
        o = rid * 0x4c
        fw0, fw1 = struct.unpack_from("<ii", self.blob, o + 0x20)
        e0, e1 = struct.unpack_from("<2f", self.blob, o + 0x44)
        if self.mode == 0:
            return fw0, f32(e0)
        mask = struct.unpack_from("<I", self.bits, rid * 8 + 4)[0] if hasattr(self, "bits") else 0
        branch0 = (mask >> ((self.mode - 1) & 31)) & 1
        return (fw0, f32(e0)) if branch0 else (fw1, f32(e1))

    def dist_forward(self, a, b):
        """RilGetRoutePosDistForword(a, b), a/b = (rid, dist). -1.0 when unreachable."""
        if a[0] == b[0]:
            return f32(b[1]) - f32(a[1]) + f32(0.0)
        acc = f32(0.0)
        rid = a[0]
        for _ in range(self.n + 2):
            nxt, edge = self.link(rid)
            if nxt < 0:
                return f32(-1.0)
            acc = f32(acc + f32(self.length(rid) + edge))
            if nxt == b[0]:
                return f32(f32(b[1]) - f32(a[1])) + acc
            rid = nxt
        return f32(-1.0)

    def advance(self, a, metres):
        """RilForwordRoute: move (rid, dist) forward by `metres` along the links (no negative moves)."""
        rid, dist = a[0], f32(a[1]) + f32(metres)
        for _ in range(self.n + 2):
            length = self.length(rid)
            if not (length < dist):
                return (rid, float(dist))
            excess = f32(dist - length)
            nxt, edge = self.link(rid)
            if nxt < 0:
                return None
            dist = f32(excess - edge) if excess > edge else f32(0.0)   # transition edge consumed
            rid = nxt
        return None


def main():
    r = Routes(sys.argv[1])
    osaki = (2336, 20.790239334106445)
    shin = (671, 186.04388427734375)
    print("routes", r.n, "mode", r.mode, "dist Osaki->Shinagawa", float(r.dist_forward(osaki, shin)))
    if len(sys.argv) > 3 and sys.argv[2] == "pos":
        for m in sys.argv[3:]:
            print(m, r.advance(osaki, float(m)))
    else:
        for m in (34.0, 60.0, 100.0, 200.0, 400.0, 500.0, 534.0, 540.0, 1000.0, 1900.0, 2000.0, 2040.0):
            p = r.advance(osaki, m)
            chk = float(r.dist_forward(osaki, p)) if p else None
            print("%7.1f m -> %s  check dist %s" % (m, p, chk))


if __name__ == "__main__":
    main()
