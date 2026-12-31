// hud_spsign.h - the "special sign" of the original HUD: the banner that comes up at the last stop of a run (the final stop's station-result walk, sr
// mode 8: BgmPlay(0x8b7), inSpSign(0), the wait of up to 0x2a8 frames, outSpSign) and at the end of the tutorial. Ported from the original binary
// (Ghidra + Binary Ninja, read side by side):
//
//   0x1d7208 initSpSign (initGameSp: before initIntroduction)   0x1d72e4 inSpSign   0x1d7368 outSpSign   0x1d7384 freeSpSign
//   0x1d73b8 procSpSign (procGameSp: after procCameraSp, before procIntroduction; gamelogic/native_ports.h, byte-exact on the record words)
//
// Two sprites of the game2d pack (gamespman texture 0x140 + arg and 0x143 + arg: the banner and its glow; the glow's flags carry bit 30 = additive) at
// (300, 210), depth 0x28 / 0x29, colour 0x808080 with alpha 0, crop (pivot) at the middle (-999), scale 0x1000; and a full-screen box (-75..674 x 0..421,
// depth 0x2a, flags 0x1000, colour alpha 0) behind them that procSpSign fades up to alpha 0x40 (a dimmer: the engine's alpha 0x80 is opaque) while the banner zooms in
// (scale 0x400 -> 0x1000, alpha 0x10 -> 0x80 over 30 frames); outSpSign (spsign 2 or 3 -> 4) runs the same ramps backwards. The state is GameState::
// spSign (0x6d5074: 1 idle, 2 entrance, 3 shown, 4 exit), spSignT (0x6d5078), spSignSe (0x6d507c) and the three records spSignA / spSignB / spSignC
// (0x6d5080 / 0x6d5084 / 0x6d5088). The _regsprite template initSpSign()::sp @0x5be3b8 and the box template @0x5be3e8 are rebuilt from their .data
// bytes (read from the ELF): {0x8000, prio, x, y, 0x808080, 0, -999, -999, 0x1000, 0x1000, 0, 0}, {0x1000, 0x2a, corners ...}.
#pragma once

#include "hud_common.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace dgf {
namespace hudsp {

// 0x1d7208 initSpSign(): cancel what is there, build the two sprites and the dimmer, spsign = 1
inline void spsignInit(GameState& s) {
    cancelPoly(&s.spSignC);
    if (s.spSignA) cancelSprite(&s.spSignA);
    if (s.spSignB) cancelSprite(&s.spSignB);
    RegSprite sp{0x8000u, 0x28, 300, 210, 0x808080, 0, -999, -999, 0x1000, 0x1000, 0};
    s.spSign = 1;
    s.spSignT = 0;
    s.spSignA = entrySprite(nullptr, headMem(0x140), &sp);
    sp.flags = 0x40008000u;
    sp.field04 = 0x29;
    s.spSignB = entrySprite(nullptr, headMem(0x143), &sp);
    uint32_t poly[19] = {};
    poly[0] = 0x1000;
    poly[1] = 0x2a;
    poly[2] = 0xffffffb5u;     // x0 = -75
    poly[3] = 0;               // y0
    poly[4] = 0;               // colour (alpha in the top byte; the other three corner colours stay 0)
    poly[5] = 0x2a2;           // x1
    poly[6] = 0;               // y1
    poly[8] = 0xffffffb5u;     // x2
    poly[9] = 0x1a5;           // y2
    poly[11] = 0x2a2;          // x3
    poly[12] = 0x1a5;          // y3
    s.spSignC = entryFastBox(nullptr, poly);
}

// 0x1d72e4 inSpSign(arg): only from the idle (1) or the exit (4) state; the textures are re-picked (+0x140 / +0x143 + arg) with the width and the
// half-size pivot of the new head
inline void spsignIn(GameState& s, int arg) {
    if (s.spSign != 1 && s.spSign != 4) return;
    s.spSign = 2;
    s.spSignT = 0;
    s.spSignSe = arg;
    void* rec[2] = {s.spSignA, s.spSignB};
    const int id[2] = {arg + 0x140, arg + 0x143};
    for (int i = 0; i < 2; ++i) {
        if (!rec[i]) continue;
        void* head = headMem(id[i]);
        if (!head) continue;
        const uint16_t* h = static_cast<const uint16_t*>(head);
        const int w = static_cast<int16_t>(h[1]), hh = static_cast<int16_t>(h[2]);
        WU(rec[i], 0x50, spRegisterHandle(head));
        WI(rec[i], 0x20, w);
        WI(rec[i], 0x54, (w + (w >> 31)) >> 1);
        WI(rec[i], 0x58, (hh + (hh >> 31)) >> 1);
    }
}

// 0x1d7368 outSpSign()
inline void spsignOut(GameState& s) {
    if (static_cast<unsigned>(s.spSign - 2) < 2) {
        s.spSign = 4;
        s.spSignT = 0;
    }
}

// 0x1d7384 freeSpSign()
inline void spsignFree(GameState& s) {
    cancelPoly(&s.spSignC);
    if (s.spSignA) cancelSprite(&s.spSignA);
    if (s.spSignB) cancelSprite(&s.spSignB);
    s.spSign = 0;
}

}  // namespace hudsp
}  // namespace dgf
