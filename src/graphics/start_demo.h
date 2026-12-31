// start_demo.h - the start-of-run demo of the original: the loading display (a black screen with the "introduction" banner, "Yamanote Line  Diagram
// 01") and the pre-departure demo (the exterior camera over the train at its platform, the banner still up, a fade out to black), both played by
// GameTask 0x1e718c before its frame loop starts. Ported from the original binary (Ghidra + Binary Ninja, read side by side):
//
//   0x1e434c startDemo(n)  : mainFunc[n](-1); while (mainFunc[n](0)) { drawStartDemoFade(); procGameSp(); procSprMove(); procSprAttach(); procSprShade();
//                            ttDelayTask(1); }  ttDelayTask(1);   mainFunc = {play2DDemo0, play2DDemo1, playDemo, endDemo} @0x42c1b8
//   0x1ed218 MapInit  -> startDemo(-1) = initStartDemoFade (0x1e43d4)        0x1ed714 MapRead -> startDemo(0) (play2DDemo0)
//   0x1ed92c MapSet   -> startDemo(1) (play2DDemo1)                          0x1e718c GameTask -> startDemo(2) (playDemo) after initMapMainAfter
//   0x1e4148 play2DDemo0: -1: inIntroduction(line, MenuDiano or -1 for the conductor diagrams 61..64), waitMax = 0;
//                         0: waitMax = min(waitMax + 1, 300); return CdCheckFileRead() != 1      (wait for the CD reads)
//   0x1e42d0 play2DDemo1: 0: waitMax = min(waitMax + 1, 300); return !(CdCheckFileRead() == 1 && waitMax >= 300)   (at least 300 frames in all)
//   0x1e41a0 playDemo   : mode 0: cnt = 0, mode 1, changeGameViewType(3) (the exterior view), onMapTrain, setStartDemoFadeMode(2) (the black box
//                         fades away), on_seKankyo; mode 1: cnt++ and mode 2 at cnt >= 0x10e or (cnt > 0x4f and the decide / cancel pad bits);
//                         mode 2: wait for the fade-in (checkStartDemoFade), then setStartDemoFadeMode(1) (fade to black), mode 3; mode 3: wait for it,
//                         outIntroduction (the banner goes), mode 5; mode 5: initMapCamera, offMapTrain, freeStartDemoFade, clearCameraLib, RendMapOFF, done.
//                         Every frame it also runs MainGameMapCheck, GameViewProc, RendMap, procRilTrain, drawEffectAll (the scene).
//   0x1e43d4 initStartDemoFade / 0x1e443c setStartDemoFadeMode / 0x1e44b4 checkStartDemoFade / 0x1e44e4 drawStartDemoFade: the black box (fadePm, flags 0x1000,
//                         (-75, 0) .. (0x2a2, 0x1df), colour (alpha << 24) | 0x010101, depth 0x1a, 0x18 while it fades to black = in front of the banner
//                         at depth 25), fadeCol 0..0x80 moved by 2 per drawStartDemoFade.
//
// The port reads its map data in one blocking step, so the CD wait is over at once: the loading display lasts the 300 frames of waitMax (the banner
// shows from frame 2 to 299, the first and the last frame are the blank frames around the loop: no procGameSp). The demo is entered after the
// run has been started (the host's startDiagramRun) and replaces GameLoop::frame() while it plays; the departure intro (startMapFunc) begins with
// the first frame after it, as GameTask's frame loop does.
#pragma once

#include "game_view.h"
#include "hud_intro.h"
#include "hud_navi.h"   // NaviLinePoly

#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace dgf {
inline void on_seKankyo(int station);   // sound/kankyo.h (0x1e122c)
inline void outGuideAll();              // native_ports.h (0x1cfab8)
namespace startdemo {

// DGF_START_DEMO: unset = the demo plays for every normal run start (the original plays it for every normal run start — GameTask's
// startDemo loops run before the frame loop, menu start and the -autostart harness shortcut alike; the attract proc plays none of it
// and never calls begin); 0 = never (the A/B harness's old fast timeline).
inline bool wanted() {
    const char* e = std::getenv("DGF_START_DEMO");
    return !(e != nullptr && e[0] == '0');
}

struct State {
    bool active = false;
    int phase = 0;        // 1 loading (play2DDemo0 / play2DDemo1), 2 the demo (playDemo), 3 the tail
    int loadFrame = 0;    // frames since the loading display began (1 = the blank frame after play2DDemo0's empty loop)
    int waitMax = 0;      // play2DDemo_sub::waitMax 0x6d67e4
    int mode = 0;         // playDemo::mode 0x6d67e8
    int cnt = 0;          // playDemo::cnt 0x6d67ec
    int line = 0, diagram = -1;
    int frame = 0;        // demo frames (diagnostics)
};
inline State& st() {
    static State s;
    return s;
}
inline bool active() { return st().active; }

// the fade box (initStartDemoFade / setStartDemoFadeMode): the _regpoly at 0x5c8c90 is rebuilt from the same numbers.
// The colour sits in ALL FOUR colour slots (the ORIG's .data image and every other box writer: procFade's w[4]=w[7]=w[10]=w[13],
// the mapFade curtain, the letterbox bars) — sortPoly's 4-colour path reads the fill colour at record +0x1c = word 7, so a box
// with only w[4] set draws with colour (0,0,0,0) (the demo's white void, 2026-11-03).
inline void fadeBox(GameState& s, int prio, uint32_t colour) {
    hudsp::NaviLinePoly p = {};
    p.w[0] = 0x1000u;
    p.w[1] = static_cast<uint32_t>(prio);
    p.w[2] = static_cast<uint32_t>(-75); p.w[3] = 0;     p.w[4] = colour;
    p.w[5] = 0x2a2;                      p.w[6] = 0;
    p.w[7] = colour;
    p.w[8] = static_cast<uint32_t>(-75); p.w[9] = 0x1df;
    p.w[10] = colour;
    p.w[11] = 0x2a2;                     p.w[12] = 0x1df;
    p.w[13] = colour;
    for (int i = 0; i < 14 && i < 19; ++i) s.demoFadeRegpoly[i] = p.w[i];
    s.fadePm = entryFastBox(nullptr, p.w);
}

// 0x1e43d4 initStartDemoFade(): a fully black box (alpha 0x80), mode 0
inline void initFade(GameState& s) {
    s.fadeMode = 0;
    s.fadeCol = 0x80;
    s.fadeDist = 0x1a;
    fadeBox(s, 0x1a, 0x80010101u);
}
// 0x1e443c setStartDemoFadeMode(mode): 2 = the fade-in of the scene (box depth 0x1a, behind the banner), else the fade to black (0x18, in front of it)
inline void setFadeMode(GameState& s, int mode) {
    cancelPoly(&s.fadePm);
    s.fadeDist = mode == 2 ? 0x1a : 0x18;
    fadeBox(s, s.fadeDist, (static_cast<uint32_t>(s.fadeCol) << 24) | 0x010101u);
    s.fadeMode = mode;
}
// 0x1e44b4 checkStartDemoFade(): 1 while the fade is still running
inline int checkFade(const GameState& s) {
    if (s.fadeMode == 1) return s.fadeCol > 0x7f ? 0 : 1;
    if (s.fadeMode != 2) return 0;
    return s.fadeCol <= 0 ? 0 : 1;
}
// 0x1e44e4 drawStartDemoFade(): one step of the fade; writes the alpha into the box's colour word (+0x1c)
inline void drawFade(GameState& s) {
    void* pm = s.fadePm;
    if (!pm) return;
    int v;
    if (s.fadeMode == 1) {
        v = s.fadeCol + 2;
        if (v > 0x80) {
            s.fadeCol = 0x80;
            hudsp::WU(pm, 0x1c, (hudsp::RU(pm, 0x1c) & 0xffffffu) | 0x80000000u);
            return;
        }
    } else if (s.fadeMode != 2) {
        hudsp::WU(pm, 0x1c, (hudsp::RU(pm, 0x1c) & 0xffffffu) | (static_cast<uint32_t>(s.fadeCol) << 24));
        return;
    } else {
        v = s.fadeCol - 2;
        if (v < 0) {
            s.fadeCol = 0;
            return;
        }
    }
    s.fadeCol = v;
    hudsp::WU(pm, 0x1c, (hudsp::RU(pm, 0x1c) & 0xffffffu) | (static_cast<uint32_t>(v) << 24));
}
// 0x1e4430 freeStartDemoFade()
inline void freeFade(GameState& s) { cancelPoly(&s.fadePm); }

// changeGameViewType (0x1dc230): ViewType and userViewType
inline void changeGameViewType(GameState& s, int v) {
    s.viewType = v;
    s.userViewType = v;
    s.viewTypeNative = v;   // the cab is native ViewType 0 (changeGameViewType stores the argument)
}

// MapInit's startDemo(-1) + play2DDemo0(-1): the black box and the banner (the line and the diagram number of the menu row; the conductor
// diagrams 61..64 have none). Called once the run is started.
inline void begin(GameState& s, int line, int diagram) {
    State& d = st();
    d = State{};
    d.active = true;
    d.phase = 1;
    d.line = line;
    d.diagram = diagram;
    initFade(s);
    s.timeCtlMode = 1;
    hudsp::introProcSkip() = true;
}

inline bool decideHeld(const GameState& s) { return s.atsAckKey != 0 || s.atsAckJust != 0 || s.departureAutoDecide; }

// One sim frame in place of GameLoop::frame(). The frame's draw calls (drawStartDemoFade, procGameSp, the sprite procs) follow in the host's sim body.
inline void frame(GameState& s) {
    State& d = st();
    if (!d.active) return;
    hudsp::introProcSkip() = false;
    if (d.phase == 1) {
        ++d.loadFrame;
        if (d.loadFrame == 1) {              // play2DDemo0(0) ends the loop at once, startDemo's ttDelayTask(1): a blank frame
            d.waitMax = 1;
            hudsp::introProcSkip() = true;
            return;
        }
        if (d.loadFrame == 2) {
            hudsp::introIn(s, d.line, d.diagram);   // the HUD (initGameSp) is up since frame 1; inIntroduction before the first proc
            // The signal guide badges (limit / ATC): the port's event priming of the run start queued them; the original's events only fire in the
            // frame loop, so nothing is on screen during the demo. They slide out here (the loading display covers it) and come back with the
            // frame loop's first events.
            outGuideAll();
        }
        d.waitMax = d.waitMax + 1 > 300 ? 300 : d.waitMax + 1;
        if (d.waitMax >= 300) {              // play2DDemo1 returns 0: the loop ends, one blank frame; then playDemo(-1)
            d.phase = 2;
            d.mode = 0;
            d.cnt = 0;
            hudsp::introProcSkip() = true;
            return;
        }
        drawFade(s);
        return;
    }
    if (d.phase == 2) {
        ++d.frame;
        bool done = false;
        switch (d.mode) {
        case 0:
            d.cnt = 0;
            d.mode = 1;
            changeGameViewType(s, 3);
            setFadeMode(s, 2);
            on_seKankyo(s.stationIndex);
            [[fallthrough]];
        case 1: {
            ++d.cnt;
            if (d.cnt >= 0x10e || (d.cnt > 0x4f && decideHeld(s))) {
                d.mode = 2;
                d.cnt = 0;
            }
            break;
        }
        case 2:
            if (!checkFade(s)) {
                d.mode = 3;
                setFadeMode(s, 1);
            }
            break;
        case 3:
            if (!checkFade(s)) {
                hudsp::introOut(s);
                d.mode = 5;
            }
            break;
        case 5:
            // initMapCamera (0x1e79b4): the game mode's own view; offMapTrain; freeStartDemoFade; clearCameraLib; RendMapOFF
            changeGameViewType(s, (s.gameMode == GameMode::Conductor || s.gameMode == GameMode::Replay) ? 3 : 0);
            freeFade(s);
            done = true;
            break;
        default:
            break;
        }
        if (!done && s.route.binding != nullptr) outerViewStartFrame(s);   // GameViewProc of the demo frame (the exterior camera)
        if (done) {
            // playDemo(0) returned 0: the loop ends and its ttDelayTask(1) is this frame (no fade draw, no procGameSp); GameTask's frame loop
            // (the departure intro) takes over with the next one.
            d.active = false;
            d.phase = 0;
            hudsp::introProcSkip() = true;
        } else {
            drawFade(s);
        }
    }
}

}  // namespace startdemo
}  // namespace dgf
