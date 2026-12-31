// fade_out_map.h - fadeOutMapFunc (mainMapMode 8, 0x1e8248) and mapFade (0x1e7f40), ported from the original binary
// (Ghidra and Binary Ninja read side by side). The game-over overlay leaves the run through this mode: goFuncEnd and
// goFuncEndLast (0x1e6940 / 0x1e6b30) call setEndMapMode(2 | 3) and setMainMapMode(8); this mode hides the HUD, holds the
// scene for 60 frames, fades the screen to black and then hands over to endMapFunc (mode 4, 0x1e7adc).
//
//   fadeOutMapFunc(-1) 0x1e8248:  fadeOutMap::mode = 0; ::frame = 0; outGameSp(); ::mode = 1; setSReplayMode(0);
//                                 fadeOutMapFunc::mode = 0; return 0
//   fadeOutMapFunc(0):  fadeOutMapFunc::mode == 0: switch (fadeOutMap::mode)
//                         0: outGameSp(); mode = 1          1: ++frame; if (frame > 0x3b) mode = 2
//                         2: if (mapFade(1) == 0) { mode = 3; RendMapOFF(); }
//                         3: endMapStation(); fadeOutMapFunc::mode = 1; return 1
//                       fadeOutMapFunc::mode == 1: setMainMapMode(4)
//   mapFade(1) 0x1e7f40:  rot = (rot + 0x60) & 0xfff; if (len == 0) { SetFlareDispFlg(0); outFade(0); len = 1; }
//                         if (checkFadeMode() == 1) { BgOffWinColor(); len = 0; procFade(); return 0; } procFade(); return 1
// outFade / checkFadeMode / procFade and mapFade itself (all three modes, the statics len / rot, the black curtain `p`, the sky
// window colour calls BgOnWinColor / BgOffWinColor) live in native_ports.h; the departure intro (startMapFunc 0x1e9968) is the
// consumer of mapFade(0) through fadeInMap (departure.h), including the fade-in of a retried run.
#pragma once

#include "../gamelogic/native_ports.h"

#include <functional>

namespace dgf {
namespace fadeout {

struct Hooks {
    std::function<void()> outGameSp;            // outGameSp (0x1d1b94)
    std::function<void(int)> setMainMapMode;    // setMainMapMode (0x1e7974)
    std::function<void()> endMapStation;        // endMapStation (0x1e768c): replay stop, SE/kanko stop, RendMapOFF, ...
};
inline Hooks& hooks() {
    static Hooks h;
    return h;
}

struct State {
    int mode = 0;          // fadeOutMap(int)::mode (0x6d74f4)
    int frame = 0;         // fadeOutMap(int)::frame (0x6d74f8)
    int funcMode = 0;      // fadeOutMapFunc(int)::mode
    // The screen after the fade-out completed: fadeOutMapFunc mode 2 ends with RendMapOFF (0x20975d) and the black fade box is
    // not drawn again, so the original shows a black screen (BgOffWinColor made the window colour black) until the next map's
    // fade-in. The host keeps drawing the 3D scene whatever _MapRendFlag says, so it holds the black itself: set when the
    // fade-out completes, cleared by the first frame of the retry's Start mode (its black curtain, startMapFunc(-1)'s fadeInMap(-1),
    // covers the screen from there on) or by the host when the run ends in the menu task (the result screen).
    bool hold = false;
};
inline State& st() {
    static State s;
    return s;
}

// mapFade(1): the screen fades to black. 1 = still fading, 0 = black (native_ports.h mapFade).
inline int mapFadeOut() { return mapFade(1); }

// fadeOutMapFunc(-1)
inline void init() {
    State& m = st();
    ensureFadeRecords();
    m.mode = 0;
    m.frame = 0;
    m.hold = false;
    if (hooks().outGameSp) hooks().outGameSp();   // outGameSp()
    m.mode = 1;
    // setSReplayMode(0): the station-replay mode is off (no host state)
    m.funcMode = 0;
}

// fadeOutMapFunc(0): returns 1 (the mode keeps the active frame)
inline int step() {
    State& m = st();
    if (m.funcMode == 0) {
        switch (m.mode) {
            case 0:
                if (hooks().outGameSp) hooks().outGameSp();
                m.mode = 1;
                break;
            case 1:
                if (++m.frame > 0x3b) m.mode = 2;           // 60 frames
                break;
            case 2:
                if (mapFadeOut() == 0) {
                    m.mode = 3;
                    RendMapOFF();                           // 0x20975d
                    m.hold = true;                          // nothing is drawn from here until the next map's fade-in
                }
                break;
            case 3:
                if (hooks().endMapStation) hooks().endMapStation();
                m.funcMode = 1;
                return 1;
            default:
                break;
        }
    } else if (m.funcMode == 1) {
        if (hooks().setMainMapMode) hooks().setMainMapMode(static_cast<int>(MainMapMode::End));   // setMainMapMode(4)
    }
    return 1;
}

}  // namespace fadeout
}  // namespace dgf
