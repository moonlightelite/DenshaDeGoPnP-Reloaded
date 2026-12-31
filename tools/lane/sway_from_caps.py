#!/usr/bin/env python3
"""sway_from_caps.py CAPS.jsonl [idx ...]

The cab sway offset (world x, y) of the original at each capture of orig_route_multi.sh (route audit, Tokaido / Osaka), from the `sway` register dump
(0x4c bytes from 0x6d5598: _addviewcant statics 0x6d55a0 / 0x6d55a4, trainsway 0x6d55a8..0x6d55c8):
  osc1 (A) amp 0x6d55a8, out 0x6d55ac, phase 0x6d55b0   -> x
  osc3 (B) amp 0x6d55b4, out 0x6d55b8, phase 0x6d55bc   -> y (while its amplitude is not zero)
  osc2 (C) amp 0x6d55c0, out 0x6d55c4, phase 0x6d55c8   -> y += out2 (while its amplitude is not zero)
exactly as GameViewProc 0x1dca7e..0x1dcb04 adds them to the run position (graphics/game_view.h gameViewSwayStep). Prints one line per capture:
`idx kind p x y` and, with `--pin`, `DGF_SWAY_PIN=x,y` words.
"""
import json
import struct
import sys


def sway_xy(rec):
    raw = bytes.fromhex(rec["sway"])
    amp1, out1, _ph1 = struct.unpack_from("<ffi", raw, 0x10)
    amp3, out3, _ph3 = struct.unpack_from("<ffi", raw, 0x1c)
    amp2, out2, _ph2 = struct.unpack_from("<ffi", raw, 0x28)
    if amp3 < 0.0:
        amp3 = 0.0
    x = out1 if amp1 != 0.0 else 0.0
    y = 0.0
    if amp3 != 0.0:
        y = out3
    if amp2 != 0.0:
        y = out2 + y
    return x, y, (amp1, amp3, amp2)


def main():
    only = set(int(a) for a in sys.argv[2:] if a.isdigit())
    for line in open(sys.argv[1]):
        r = json.loads(line)
        if only and r["idx"] not in only:
            continue
        if "sway" not in r:
            print("%d %s p=%.1f: no sway dump" % (r["idx"], r["kind"], r["p_marker"]))
            continue
        x, y, amps = sway_xy(r)
        print("%d %s p=%.3f x=%.5f y=%.5f amps(osc1,osc3,osc2)=%s" % (r["idx"], r["kind"], r["p_marker"], x, y, amps))


if __name__ == "__main__":
    main()
