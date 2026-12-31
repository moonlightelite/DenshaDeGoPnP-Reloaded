// sway_pin.h - DGF_SWAY_TRIGGER_CNT (audit tooling, default OFF): pin the departure's cab-sway trigger to the ticks the ORIGINAL fired it.
//
// What the "settling eye of the departure intro" is (intro camera audit, 2026-11-11): the original's cab camera at the Yamanote 01 start (GL ring 3296 .. 3303 of
// `orig_dsd_y01`) moves 16.5 mm in height and ~34 mm along the view axis over 8 presented frames, while the port's fixed-step lane holds one pose. That motion is
// osc C of the `trainsway` block (0x6d55c0 amp / 0x6d55c4 out / 0x6d55c8 phase), started by `set_cantrange` 0x1dd084 (amp = 0x3e051eb8 = 0.13, out = phase = 0):
// startMapFunc 0x1e9968 case 3 (and case 9) calls it when `getRand(0x80) == 0` while `yurasi_cnt < 1` (then yurasi_cnt = 0x3c), every tick the doors are open and the
// departure waits (Ghidra and Binary Ninja agree, the second read in local/research/intro_camera_2026-11-11.md). GameViewProc 0x1dc358 then steps the oscillator
// every tick: out += (amp * sin((phase - 5000) * 3.14 / 5000) - out) * 0.3, phase += 100, a period (100 ticks) ends with amp *= 0.5. The port has had these
// statement for statement since ENGINE_DIVERGENCE V32; against the ring they agree to 0.05 mm RMS with ONE trigger 44 ticks before ring frame 3296 and 5 ticks per
// ring frame (tests/intro_sway_test.cpp). What the port cannot do is fire at the original's tick: the trigger is a draw of libc's rand() stream, whose position at the
// dwell depends on the host (the original's own stream starts after 32 .. 114 library draws) and on every consumer before it, and the fixed-step lanes draw no sway
// (game_view.h, DGF_CAB_SWAY) so that their static references (orig_p0.png, the gate md5s) stay comparable.
//
// For a frame-exact comparison of ONE original run the trigger ticks are read from that run's per-tick record instead (tools/lane/stop_gate.c timeline with the camera
// words of tools/lane/cam_words.h and the startMapFunc words): a trigger is the row where amp2 (0x6d55c0) = 0.13 first shows with ph2 (0x6d55c8) = 100 (set_cantrange in
// the tick's startMapFunc, the oscillator's first step in the same tick's GameViewProc); startMapFunc::cnt (0x6d7970, `sCnt`) of that row is the pin value.
//   DGF_SWAY_TRIGGER_CNT=<cnt>[,<cnt>...]   the startMapFunc::cnt values (as the snapshot of a tick shows them, i.e. after the tick's `cnt` update) at which case 3 calls
//                                           set_cantrange. The random draw `getRand(0x80)` is still taken whenever yurasi_cnt < 1 (the stream stays as it is), but its
//                                           outcome and the cooldown are ignored: the pinned ticks are the only triggers. Setting the variable also draws the sway in the
//                                           fixed-step lanes (DGF_CAB_SWAY=0 still switches the draw off).
// Nothing changes without the variable. Case 9 (the conductor modes) does not advance `cnt` and is not pinned.
#pragma once

#include <cstdlib>
#include <vector>

namespace dgf {
namespace swaypin {

// "12,57,203" -> {12, 57, 203}; separators are ',' / ' ' / ';'; anything else ends the list; negative values are dropped (cnt >= 2 in case 3)
inline std::vector<int> parseList(const char* s) {
    std::vector<int> out;
    if (!s) return out;
    const char* p = s;
    while (*p) {
        while (*p == ',' || *p == ' ' || *p == ';') ++p;
        if (!*p) break;
        char* end = nullptr;
        const long v = std::strtol(p, &end, 10);
        if (end == p) break;
        if (v >= 0 && v < 100000000) out.push_back(static_cast<int>(v));
        p = end;
    }
    return out;
}

inline const std::vector<int>& list() {
    static const std::vector<int> v = parseList(std::getenv("DGF_SWAY_TRIGGER_CNT"));
    return v;
}
inline bool active() { return !list().empty(); }
inline bool firesIn(const std::vector<int>& l, int cnt) {
    for (int v : l)
        if (v == cnt) return true;
    return false;
}
inline bool fires(int cnt) { return firesIn(list(), cnt); }

}  // namespace swaypin
}  // namespace dgf
