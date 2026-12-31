// gm_over.h - the GAME OVER overlay of the original (mainMapMode 6, gameOverMapFunc 0x1e774c), ported from the
// original binary (Ghidra and Binary Ninja read side by side for every function below).
//
//   0x1e6bbc gmOverInit      0x1e6f14 gmOverFuncMain   0x1e6a7c goFuncIn         0x1e6a2c goFuncContinue
//   0x1e69dc goFuncContSelect 0x1e6940 goFuncEnd       0x1e6b30 goFuncEndLast    0x1e6b88 gmOverCheck (game_loop.h)
//   0x1e63b8 title_wait 0x1e63bc title_flush 0x1e67dc title_in 0x1e6688 title_out (title_cursor_anim.h)
//   0x1e6464 cursor_none 0x1e6468 cursor_out 0x1e6564 cursor_in (title_cursor_anim.h)
//
// It is NOT a separate screen. gameOverMapFunc(-1) is gmOverInit and gameOverMapFunc(0) is gmOverFuncMain; the
// map mode returns 1, so GameTask (0x1e718c) keeps running the whole active frame (ttTrainGo, moveMap, RendMap,
// procGameSp, DispStationInt, the sprite chain): the running scene, the HUD and the overlay share one frame. GameTask
// enters mode 6 in the same frame in which GameCondition bit 9 (0x200, set by gmOverCheck from life <= 0) is seen
// (gmOverFlg 0 -> 1 -> setMainMapMode(6) -> 2, mode != replay); the wait for the standstill is inside goFuncIn.
//
// The state block is the original's `title_flush()::frm` at 0x6d7400 (the decompilers name it after title_flush,
// the block belongs to the game-over screen). Field map, original address -> member:
//   +0x00 title_flush frm           (Frm.ttlFlushFrame)    +0x08..+0x20 goSpm[0..6]  (sprite records)
//   +0x24 title state (ttlFunc idx) (Frm.goFunc)           +0x28 cursor_out frm      (Frm.curOutFrame)
//   +0x2c cursor state (curFunc idx)(Frm.curMode)          +0x30 sel (0 yes, 1 no)   (Frm.sel)
//   +0x34 cursor_in selbk, +0x38 cursor_in frm, +0x3c title_out frm, +0x40 title_in frm, +0x44 title_in flag (Frm)
//   +0x48 goFuncEnd mode  +0x4c contMde  +0x50 toneMode  +0x54 goFuncEnd frame  +0x58 scrnTPoly  +0x5c main state
//   +0x60 goFuncContinue mode, +0x64 its frame, +0x68 goFuncIn mode, +0x6c its frame, +0xbc toneFrm, +0xc0 contFrm
// The three dispatch tables (0x42c300 goFuncMain[5], 0x42c318 ttlFunc[4], 0x42c328 curFunc[3], Thumb bit set) were read
// by hexdump: goFuncMain = {goFuncIn, goFuncContinue, goFuncContSelect, goFuncEnd, goFuncEndLast},
// ttlFunc = {title_wait, title_in, title_flush, title_out}, curFunc = {cursor_none, cursor_in, cursor_out}.
//
// Assets: game2d_mem.dat (gamespman) ids 0x111 "Continue ?", 0x112 cursor glow, 0x113 "Game Over", 0x114 blurred
// "Game Over" (used twice), 0x115 "no", 0x116 "yes". The sprites and the dark tone box live in the same sprite and box
// pools the HUD uses, so they flow through procSprMove/Attach/Shade -> sortSprite -> the sprite batch and polyDrain.
#pragma once

#include "hud_common.h"
#include "station_int_map.h"
#include "title_cursor_anim.h"
#include "../gamelogic/native_ports.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>

namespace dgf {
namespace gmover {

namespace ta = dgf::tc_anim_detail;

// -- seams to the host loop ---------------------------------------------------------------------
// The world-facing side effects of the original, bound once by main.cpp. An unbound seam is skipped (headless tests).
struct Hooks {
    std::function<void(int)> setMainMapMode;   // setMainMapMode (0x1e7974); goFuncEnd/EndLast pass 8 (fadeOutMapFunc)
    std::function<void()> outGameSp;           // outGameSp (0x1d1b94): the HUD slides out
    std::function<void()> pcmStop;             // PcmStop: the BGM / announcement stream stops
    std::function<void(int)> sePlay;           // SePlay (0x20185c): SE code -> the audio path
};
inline Hooks& hooks() {
    static Hooks h;
    return h;
}

// -- the screen's state block (the 0x6d7400 block minus the Frm fields) ---------------------------------
struct Ui {
    ta::Frm frm{};                 // shared with the five animation drivers (title_cursor_anim.h)
    void* goSpm[7] = {};           // 0x6d7408..0x6d7420: title, title glow, title flash, "Continue ?", yes, no, cursor
    void* scrnTPoly = nullptr;     // 0x6d7458: the dark tone box (a poly-pool slot)
    int mainSt = 0;                // 0x6d745c: goFuncMain index (0 In, 1 Continue, 2 ContSelect, 3 End, 4 EndLast)
    int contMde = 0;               // 0x6d744c: the yes/no fade (1 in, 2 out)
    int toneMode = 0;              // 0x6d7450: 0 off, 1 fade in, 2 fade out, 3 held
    int toneFrm = 0;               // 0x6d74bc
    int contFrm = 0;               // 0x6d74c0
    int endMde = 0, endFrm = 0;    // goFuncEnd statics 0x6d7448 / 0x6d7454
    int cntMde = 0, cntFrm = 0;    // goFuncContinue statics 0x6d7460 / 0x6d7464
    int inMde = 0, inFrm = 0;      // goFuncIn statics 0x6d7468 / 0x6d746c
    bool active = false;           // gmOverInit ran and the commit (goFuncEnd/EndLast) has not
    int loop = 0;                  // debug: frames since gmOverInit
};
inline Ui& ui() {
    static Ui u;
    return u;
}

// What the screen asked for when it committed (goFuncEnd / goFuncEndLast): the endmode written by setEndMapMode and
// whether the "continue" prompt chose it. The host reads it right after the frame in which mode 8 was requested.
struct Commit {
    bool done = false;
    int endMode = 0;               // 2 = yes (retry), 3 = no / last leg (exit through the result path)
};
inline Commit& commit() {
    static Commit c;
    return c;
}

inline bool dbgOn() {
    static const bool on = std::getenv("DGF_GAMEOVER_DBG") != nullptr;
    return on;
}
// DGF_GAMEOVER_DBG's swap column: the presented swap count (set by main.cpp), so the per-sim-frame prints line up with a DGF_SHOT_SWAPS series.
inline int (*swapCountFn)() = nullptr;
inline int dbgSwap() { return swapCountFn ? swapCountFn() : -1; }

// -- small helpers --------------------------------------------------------------------------------------
using hudsp::RI;
using hudsp::RU;
using hudsp::WI;
using hudsp::WU;

// menuSe (0x20a890): SePlay(2) for id 0, 0x13 for 1, 3 for 2, 7 for 3, 8 for 4, 4 for 5, 0xf for 7, 0xc for 8 and 9.
inline void menuSe(int id) {
    static const int kSe[10] = {2, 0x13, 3, 7, 8, 4, 0, 0xf, 0xc, 0xc};   // id 6 and >9: no sound (switch default)
    if (id < 0 || id > 9 || kSe[id] == 0) return;
    if (hooks().sePlay) hooks().sePlay(kSe[id]);
}

// getMenuKey(*(getGameStatus() + 4)) (goFuncContSelect 0x1e69dc): the menu key word of the player.
inline int menuKey() {
    auto* s = nativeGameSession();
    if (!s) return 0;
    const int idx = (s->gameStatus1 >= 0 && s->gameStatus1 < 4) ? s->gameStatus1 : 0;
    const int key = getMenuKey(idx);
    s->mnkey[idx] = 0;   // the host fills edge words once per key press; one sim frame consumes them
    return key;
}

// goFuncIn 0x1e6a7c, state 1: `getStationStatus()+0x28 == 1 && GetEndStationMax() - 1 == getStationStatus()+8 + 1` skips the
// prompt: the stop of the diagram's last leg was already reached. stationStat+0x28 (0x6ec164) is 0 for a leg that has not
// been served (written 0 by trStInitMainStation 0x2107f0; read 0 at the Osaki start in the original, tools/lane/
// orig_gameover_capture.sh) and is the "stop judged" flag of the host's arrivalJudged; the stop index is the last one
// of the itinerary. The ORIG's flag is set by the stop-line judgment and never cleared mid-run (endMapFunc 0x1e7adc
// case 2 branches on it), so the host latches it the same way — the run-start latch (route_loader) and the judged
// stops keep it set through later legs.
inline bool finalLeg(const GameState& s) {
    return s.arrivalJudged && !s.runStopDist.empty() && s.itineraryIndex >= static_cast<int>(s.runStopDist.size());
}

// The alpha write of every proc: `rec[w] = (rec[w] & 0xffffff) | alpha` on the four colour words.
inline void setAlpha(void* spr, uint32_t alpha32) {
    if (!spr) return;
    hudsp::setAlphaWords(spr, alpha32);
}

// -- gmOverInit (0x1e6bbc) ----------------------------------------------------------------------------
// gmoverEntrySp()::sp (.data 0x605198, 11 words): flags 0x8000, depth 0x29, x 0, y 0, colour 0x808080, 0, crop 0/0,
// scale 0x1000 / 0x1000, rotation 0. Every sprite starts invisible: the colour words keep alpha 0 until a proc fades them in.
inline RegSprite entryDesc() {
    RegSprite sp{};
    sp.flags = 0x8000u;
    sp.field04 = 0x29;
    sp.field08 = 0;
    sp.field0c = 0;
    sp.field10 = 0x808080;
    sp.field14 = 0;
    sp.cropWidth = 0;
    sp.cropHeight = 0;
    sp.field20 = 0x1000;
    sp.field24 = 0x1000;
    sp.field28 = 0;
    return sp;
}

// `rec[w] = (rec[w] & 0xff000000) | 0x808060` on the four colour words (gmOverInit 0x1e6bbc: R 0x60, G 0x80, B 0x80).
inline void tintWords(void* spr) {
    for (uint32_t off : {0x30u, 0x38u, 0x48u, 0x40u}) WU(spr, off, (RU(spr, off) & 0xff000000u) | 0x808060u);
}

inline void* newSprite(int texId) {
    const RegSprite sp = entryDesc();
    return entrySprite(nullptr, hudsp::headMem(texId), &sp);
}

inline void bindAnimSeams() {
    ta::s_one2pi = [](int32_t a) { return dgf::one2pi(a); };                              // 0x1b1ba4
    ta::s_sinf = [](float x) { return std::sin(x); };                                      // 0x17bfec (libm sinf)
    ta::s_sePlay = [](int32_t c) { if (hooks().sePlay) hooks().sePlay(c); };               // 0x20185c SePlay
}

inline void init() {
    Ui& u = ui();
    auto* s = nativeGameSession();
    bindAnimSeams();
    ta::p_frm = &u.frm;
    ta::Frm& f = u.frm;
    // goSpm0: tex 0x113 ("Game Over"), y 0x96 (0x1e6bbc).
    u.goSpm[0] = newSprite(0x113);
    if (u.goSpm[0]) WI(u.goSpm[0], 0x1c, 0x96);
    // goSpm1: tex 0x114 (blurred glow), depth 0x2a, y 0x85, flag bit 30.
    u.goSpm[1] = newSprite(0x114);
    if (void* g = u.goSpm[1]) {
        WI(g, 0x08, 0x2a);
        WI(g, 0x1c, 0x85);
        WU(g, 0x0c, RU(g, 0x0c) | 0x40000000u);
    }
    // goSpm2: tex 0x114 again, y 0x85, depth 0x28, flag bit 30, x 0x67.
    u.goSpm[2] = newSprite(0x114);
    if (void* g = u.goSpm[2]) {
        WI(g, 0x1c, 0x85);
        WI(g, 0x08, 0x28);
        WU(g, 0x0c, RU(g, 0x0c) | 0x40000000u);
        WI(g, 0x18, 0x67);
    }
    // goSpm3: tex 0x111 ("Continue ?"), x 300, y 0xfa, tint, pivot x = width / 2.
    u.goSpm[3] = newSprite(0x111);
    if (void* g = u.goSpm[3]) {
        WI(g, 0x1c, 0xfa);
        WI(g, 0x18, 300);
        tintWords(g);
        WI(g, 0x54, RI(g, 0x20) / 2);
    }
    // goSpm4: tex 0x116 ("yes"), x 300, y 0x14a, tint, pivot = size / 2.
    u.goSpm[4] = newSprite(0x116);
    if (void* g = u.goSpm[4]) {
        tintWords(g);
        WI(g, 0x18, 300);
        WI(g, 0x54, RI(g, 0x20) / 2);
        WI(g, 0x58, RI(g, 0x24) / 2);
        WI(g, 0x1c, 0x14a);
    }
    // goSpm5: tex 0x115 ("no"), x 300, y 0x186, tint, pivot = size / 2.
    u.goSpm[5] = newSprite(0x115);
    if (void* g = u.goSpm[5]) {
        WI(g, 0x18, 300);
        WI(g, 0x1c, 0x186);
        WI(g, 0x54, RI(g, 0x20) / 2);
        tintWords(g);
        WI(g, 0x58, RI(g, 0x24) / 2);
    }
    // goSpm6: tex 0x112 (cursor glow), depth 0x2a, x 300, flag bit 30, pivot = size / 2 + (-2, +2). The cursor_in /
    // cursor_out drivers own its y, scale and alpha (the colour words keep the descriptor's 0x808080).
    u.goSpm[6] = newSprite(0x112);
    if (void* g = u.goSpm[6]) {
        WI(g, 0x08, 0x2a);
        WI(g, 0x18, 300);
        WU(g, 0x0c, RU(g, 0x0c) | 0x40000000u);
        WI(g, 0x54, RI(g, 0x20) / 2 - 2);
        WI(g, 0x58, RI(g, 0x24) / 2 + 2);
    }
    // The dark tone box: setScreenTone()::poly (0x6d7470) filled by gmOverInit: flags 0x1000 (the flat-colour box
    // path of sortPoly), depth 0x2b, corners (-0x4b, 0) .. (0x2a2, 0x1df), colour alpha 0 (goFuncIn fades it in).
    if (u.scrnTPoly) cancelPoly(&u.scrnTPoly);
    uint32_t poly[19] = {};
    poly[0] = 0x1000;
    poly[1] = 0x2b;
    poly[2] = 0xffffffb5u;     // x0 = -0x4b
    poly[3] = 0;               // y0
    poly[4] = 0;               // colour (alpha in the top byte)
    poly[5] = 0x2a2;           // x1
    poly[6] = 0;               // y1
    poly[8] = 0xffffffb5u;     // x2
    poly[9] = 0x1df;           // y2
    poly[11] = 0x2a2;          // x3
    poly[12] = 0x1df;          // y3
    u.scrnTPoly = entryFastBox(nullptr, poly);
    u.toneFrm = 0;
    u.toneMode = 0;
    u.mainSt = 0;
    f.goFunc = 0;
    u.contMde = 0;
    f.curMode = 0;
    f.sel = 0;
    // The Frm sprite slots the five animation drivers write through (title_cursor_anim.h field map).
    f.spriteTitleA = u.goSpm[0];
    f.spriteTitleB = u.goSpm[1];
    f.spriteTtlFlush = u.goSpm[2];
    f.spriteCursor = u.goSpm[6];
    StopTimeCtl();             // 0x213941: the time stops
    stopNoiseSe();
    initItem();
    u.active = true;
    commit() = Commit{};
    u.loop = 0;
    (void)s;
}

// -- the goFuncMain states ----------------------------------------------------------------------------------

// 0x1e6a7c goFuncIn: wait for the standstill, hold, then the title; later the title leaves again.
inline void goFuncIn(Ui& u, GameState& s) {
    ta::Frm& f = u.frm;
    if (u.inMde == 1) {
        // the 300 frame count runs only while the title state is title_wait (0), i.e. after title_in and title_flush
        if (f.goFunc == 0 && (++u.inFrm, u.inFrm > 299)) {
            f.goFunc = 3;                              // title_out
            int mde;
            if (finalLeg(s)) {
                u.toneMode = 2;                        // fade the dark box out
                u.mainSt = 4;                          // goFuncEndLast: no "continue" prompt on the last leg
                mde = 0;
            } else {
                mde = u.inMde + 1;
            }
            u.inMde = mde;
            u.inFrm = 0;
        }
    } else if (u.inMde == 2) {
        if (f.goFunc == 0) {                           // title_out finished
            u.inMde = 0;
            u.mainSt = 1;                              // goFuncContinue
        }
    } else if (u.inMde == 0) {
        // _RunMove == 0.0 (the train stands), then 0x78 frames (the counter only runs while it stands)
        if (s.train.runMove == 0.0f && (++u.inFrm, u.inFrm > 0x77)) {
            stopRunSe();                               // 0x1df8f4
            if (hooks().pcmStop) hooks().pcmStop();    // PcmStop
            stopKanko();                               // 0x1df22d
            ResetStartStation();                       // 0x1d9249
            ResetCarLight();                           // 0x1cc949
            if (hooks().outGameSp) hooks().outGameSp(); else outGameSp();   // 0x1d1b94
            f.goFunc = 1;                              // title_in
            u.toneMode = 1;                            // the dark box fades in
            u.inMde += 1;
        }
    }
}

// 0x1e6a2c goFuncContinue: the route panel opens, then "Continue ? yes no" fade in.
inline void goFuncContinue(Ui& u, GameState& s) {
    if (u.cntMde == 1) {
        if (++u.cntFrm > 0x1d) {                       // 30 frames after InitStationInt
            u.contMde = 1;                             // the yes/no sprites fade in (gmOverFuncMain)
            u.cntFrm = 0;
            u.cntMde = 2;
        }
    } else if (u.cntMde == 2) {
        if (u.contMde == 0) {                          // the fade-in ended
            u.mainSt = 2;                              // goFuncContSelect
            u.cntMde = 0;
            u.frm.curMode = 1;                         // cursor_in
        }
    } else if (u.cntMde == 0) {
        stint::initStationInt(s);                      // 0x1d80a4 (graphics/station_int_map.h)
        OpenStationInt();                              // 0x1d7de0: StIntDispMode = 1
        u.cntMde += 1;
    }
}

// 0x1e69dc goFuncContSelect: up/down (0x5000) toggle yes/no; decide (bit 5) commits once the cursor rests.
inline void goFuncContSelect(Ui& u) {
    const uint32_t key = static_cast<uint32_t>(menuKey());
    if (key & 0x5000u) {
        u.frm.curMode = 1;
        u.frm.sel ^= 1u;
        menuSe(0);
        return;
    }
    if (static_cast<int32_t>(key << 0x1a) < 0 && u.frm.curMode == 0) {
        u.mainSt = 3;                                  // goFuncEnd
        menuSe(2);
    }
}

// The common tail of goFuncEnd / goFuncEndLast: the original cancels goSpm[0..6] and the tone box.
inline void cancelAll(Ui& u) {
    for (void*& sp : u.goSpm) {
        if (sp) cancelSprite(&sp);
    }
    if (u.scrnTPoly) cancelPoly(&u.scrnTPoly);
}

// 0x1e6940 goFuncEnd: fade everything out, then setEndMapMode(2 = yes, 3 = no) and the fade-out map mode (8).
inline void goFuncEnd(Ui& u, GameState& s) {
    if (u.endMde == 0) {
        CloseStationInt();                             // 0x1d7df0: StIntDispMode 3 (the panel closes)
        u.frm.curMode = 2;                             // cursor_out
        u.contMde = 2;
        u.toneMode = 2;
        u.endMde += 1;
        return;
    }
    if (u.endMde == 1) {
        ++u.endFrm;
        if (u.endFrm > 0x1d && u.frm.curMode == 0 && u.contMde == 0) {
            u.endFrm = 0;
            if (u.frm.sel == 0) {
                setEndMapMode(2);                      // yes: retry (endMapFunc case 2)
                commit().endMode = 2;
            } else {
                setEndMapMode(3);                      // no: through the result path (endMapFunc case 3)
                initGameStatusContinue();              // 0x1c3dfc
                commit().endMode = 3;
            }
            s.gameConditionBk &= ~GameCond::EMERGENCY_BRAKE;   // GameConditionBk &= ~4
            commit().done = true;
            cancelAll(u);
            u.mainSt = 0;
            u.endMde = 0;
            u.active = false;
            if (hooks().setMainMapMode) hooks().setMainMapMode(static_cast<int>(MainMapMode::FadeOut));   // setMainMapMode(8)
        }
    }
}

// 0x1e6b30 goFuncEndLast: the last leg ends without the prompt, once the title has left (title state 0).
inline void goFuncEndLast(Ui& u, GameState& s) {
    if (u.frm.goFunc != 0) return;
    setEndMapMode(3);
    commit().endMode = 3;
    s.gameConditionBk &= ~GameCond::EMERGENCY_BRAKE;
    commit().done = true;
    cancelAll(u);
    u.mainSt = 0;
    u.active = false;
    if (hooks().setMainMapMode) hooks().setMainMapMode(static_cast<int>(MainMapMode::FadeOut));
}

// -- gmOverFuncMain (0x1e6f14) ------------------------------------------------------------------------------
inline void funcMain(GameState& s) {
    Ui& u = ui();
    if (!u.active) return;
    ta::p_frm = &u.frm;                                        // the drivers read the one shared block
    ++u.loop;
    // dispatch order per frame: goFuncMain[mainSt], ttlFunc[title state], the yes/no fade, curFunc[cursor], tone box
    switch (u.mainSt) {
        case 0: goFuncIn(u, s); break;
        case 1: goFuncContinue(u, s); break;
        case 2: goFuncContSelect(u); break;
        case 3: goFuncEnd(u, s); break;
        case 4: goFuncEndLast(u, s); break;
        default: break;
    }
    if (!u.active) return;                                     // committed: the sprites are gone
    switch (u.frm.goFunc) {
        case 0: break;                                         // title_wait 0x1e63b8
        case 1: ta::impl_title_in(); break;                    // 0x1e67dc
        case 2: ta::impl_title_flush(); break;                 // 0x1e63bc
        case 3: ta::impl_title_out(); break;                   // 0x1e6688
        default: break;
    }
    if (u.contMde != 0) {
        // the "Continue ? / yes / no" trio fades in (contMde 1) or out (contMde 2), staggered by 5 frames, 10 frames each
        ++u.contFrm;
        const int frm = u.contFrm;
        for (int k = 0; k < 3; ++k) {
            const int i = 5 * k;
            if (!(i < frm && frm <= i + 10)) continue;
            void* g = u.goSpm[3 + k];
            if (!g) continue;
            const int rem = frm - i;
            uint32_t a;
            if (u.contMde == 1) {
                if (frm == 1) { if (hooks().sePlay) hooks().sePlay(4); }   // SePlay(4) (0x1e6f14)
                a = static_cast<uint32_t>((rem * 0x80) / 10) << 24;
            } else if (u.contMde == 2) {
                a = static_cast<uint32_t>(0x80 - (rem * 0x80) / 10) << 24;
            } else {
                continue;
            }
            setAlpha(g, a);
        }
        if (frm > 0x13) {
            u.contFrm = 0;
            u.contMde = 0;
        }
    }
    switch (u.frm.curMode) {
        case 0: break;                                         // cursor_none 0x1e6464
        case 1: ta::impl_cursor_in(); break;                   // 0x1e6564
        case 2: ta::impl_cursor_out(); break;                  // 0x1e6468
        default: break;
    }
    // the dark tone box (alpha 0 .. 0x50 over 0x1e frames)
    if (u.toneMode != 0 && u.toneMode != 3 && u.scrnTPoly) {
        uint32_t alpha = 0;
        if (u.toneMode == 1) {
            ++u.toneFrm;
            if (u.toneFrm < 0x1e) {
                alpha = static_cast<uint32_t>((u.toneFrm * 0x50) / 0x1e) << 24;
            } else {
                u.toneFrm = 0x1e;
                alpha = 0x50000000u;
                u.toneMode = 3;
            }
        } else {
            --u.toneFrm;
            if (u.toneFrm < 1) {
                u.toneFrm = 0;
                u.toneMode = 0;
            } else {
                alpha = static_cast<uint32_t>((u.toneFrm * 0x50) / 0x1e) << 24;
            }
        }
        WU(u.scrnTPoly, 0x1c, (RU(u.scrnTPoly, 0x1c) & 0xffffffu) | alpha);
    }
    if (dbgOn()) {
        std::fprintf(stderr,
                     "[gmover] swap=%d loop=%d main=%d title=%d cur=%d sel=%u contMde=%d contFrm=%d tone=%d toneFrm=%d "
                     "in=%d/%d cnt=%d/%d end=%d/%d tIn=%u tFl=%u tOut=%u cIn=%u cOut=%u\n",
                     dbgSwap(), u.loop, u.mainSt, u.frm.goFunc, u.frm.curMode, u.frm.sel, u.contMde, u.contFrm, u.toneMode,
                     u.toneFrm, u.inMde, u.inFrm, u.cntMde, u.cntFrm, u.endMde, u.endFrm, u.frm.ttlInFrame,
                     u.frm.ttlFlushFrame, u.frm.ttlOutFrame, u.frm.curInFrame, u.frm.curOutFrame);
    }
}

// Abnormal end (the run is left by another route while the overlay is up): drop the sprites and the box.
inline void teardown() {
    Ui& u = ui();
    cancelAll(u);
    u.mainSt = 0;
    u.endMde = u.endFrm = u.cntMde = u.cntFrm = u.inMde = u.inFrm = 0;
    u.active = false;
}

}  // namespace gmover
}  // namespace dgf
