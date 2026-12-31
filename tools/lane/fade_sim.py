#!/usr/bin/env python3
"""fade_sim.py - the fade machine of startMapFunc's hold and fade-in phases, simulated from the decompile (independent of the C++ port), to be
laid against the original's per-frame log (frame_probe.c: dFade = dispfade 0x6d221c, dCnt = its counter 0x6d2220, sWait, sMode).

  procFade   0x1b7a78: dispfade 2 (in02): alpha = ((0x8c - cnt) << 7) / 0x8c clamped at 0 below; draw; if cnt > 0x8c: dispfade = 0 else cnt += 3
                       dispfade 4 (out02): alpha = min(0x80, (cnt << 7) / 0x8c); draw; if cnt > 0x8c: dispfade = 1 else cnt += 3
                       dispfade 1: draw the hold box; other states: nothing
  inFade(0)  0x1b7a19: if dispfade in {0, 1, 4}: dispfade = 2, cnt = 0
  mapFade    0x1e7f40: -1: len = rot = 0; draw box p; procFade; return 1
                       0: if len == 0 { inFade(0); len = 1 }; if dispfade == 0 { len = 0; procFade; return 0 } procFade; return 1
  fadeInMap  0x1e7fe5: -1: mapFade(-1); mode = 0; then the tail; 0: mode 1 -> 2 (return 1), mode 2 -> return 0, mode 0: the tail
                       tail: if mapFade(0) == 0: mode = 1; return 1
  startMapFunc prologue: while the hold lasts fadeInMap(-1) per frame; case 0 frame: fadeInMap(-1); case 1 frames: fadeInMap(0) until it returns 0.

Usage: fade_sim.py [HOLD_FRAMES]   prints per frame: frame, phase, dispfade, cnt, the black box p drawn (1/0), the fade alpha (0..128)
"""
import sys


class Fade:
    def __init__(self):
        self.dispfade = 0
        self.cnt = 0
        self.len = 0
        self.mode = 0
        self.p_drawn = 0
        self.alpha = None

    def proc_fade(self):
        if self.dispfade == 2:
            a = ((0x8c - self.cnt) << 7) // 0x8c if self.cnt <= 0x8c else 0
            self.alpha = max(0, a)
            if self.cnt > 0x8c:
                self.dispfade = 0
                return
        elif self.dispfade == 4:
            self.alpha = min(0x80, (self.cnt << 7) // 0x8c)
            if self.cnt > 0x8c:
                self.dispfade = 1
                return
        elif self.dispfade == 1:
            self.alpha = 0x80
            return
        else:
            return
        self.cnt += 3

    def in_fade(self):
        if self.dispfade in (0, 1, 4):
            self.dispfade = 2
            self.cnt = 0

    def map_fade(self, m):
        if m == -1:
            self.len = 0
            self.p_drawn = 1
            self.proc_fade()
            return 1
        if m == 0:
            if self.len == 0:
                self.in_fade()
                self.len = 1
            if self.dispfade == 0:
                self.len = 0
                self.proc_fade()
                return 0
        self.proc_fade()
        return 1

    def fade_in_map(self, p):
        if p == -1:
            self.map_fade(-1)
            self.mode = 0
        else:
            if self.mode == 1:
                self.mode = 2
                return 1
            if self.mode == 2:
                return 0
            if self.mode != 0:
                return 1
        if self.map_fade(0) == 0:
            self.mode = 1
        return 1


def main():
    hold = int(sys.argv[1]) if len(sys.argv) > 1 else 59
    f = Fade()
    print("%5s %-6s %3s %4s %2s %5s" % ("frame", "phase", "df", "cnt", "p", "alpha"))
    n = 0
    for i in range(hold):
        n += 1
        f.p_drawn = 0
        f.alpha = None
        f.fade_in_map(-1)
        print("%5d %-6s %3d %4d %2d %5s" % (n, "hold", f.dispfade, f.cnt, f.p_drawn, f.alpha))
    n += 1
    f.p_drawn = 0
    f.alpha = None
    f.fade_in_map(-1)
    print("%5d %-6s %3d %4d %2d %5s" % (n, "case0", f.dispfade, f.cnt, f.p_drawn, f.alpha))
    while True:
        n += 1
        f.p_drawn = 0
        f.alpha = None
        r = f.fade_in_map(0)
        print("%5d %-6s %3d %4d %2d %5s  fadeInMap(0)=%d mode=%d" % (n, "case1", f.dispfade, f.cnt, f.p_drawn, f.alpha, r, f.mode))
        if r == 0 or n > 400:
            break


if __name__ == "__main__":
    main()
