// hud_intro.h - the "introduction" banner of the original HUD: the line title and the diagram number ("Yamanote Line  Diagram  01") that fade
// in over the black loading screen and stay through the pre-departure demo. Ported from the original binary (Ghidra + Binary Ninja, read side
// by side):
//
//   0x1cfe78 initIntroduction (initGameSp, 0x1d1898)   0x1cff4c inIntroduction (play2DDemo0 0x1e4148)   0x1d00b8 outIntroduction (playDemo 0x1e41a0)
//   0x1d00f8 procIntroduction (procGameSp: after procSpSign, native_ports.h)
//
// Four fast sprites (gamespman textures 0x1d2 + line = the line title, 0x1d6 = the "Diagram" word, 0x1c8 + digit twice = the number) are made
// hidden (record flags +0xc bit 31) at the HUD init; inIntroduction shows them (the flags are cleared), swaps the textures (+0x50) and sets the
// x positions (+0x18; the y, 180, comes from the sprite template). Its state is GameState::intro (introsp 0x6d4a40: 1 hidden, 2 fading in, 3 held,
// 4 fading out; the counter 0x6d4a44: -45 at inIntroduction = 45 frames of delay, then +1 per proc up to 0x80). procIntroduction scales the alpha
// by gameSpAnim (the HUD fade clock).
//
// Data (ELF): xpos2 @0x429b48 {64, 105, 51, 81}, wpos2 @0x429b58 {280, 198, 306, 248} (the sign without a diagram number: the line title and the
// word at 0x1d7), xpos @0x429b68 {34, 75, 21, 51}, wpos @0x429b78 {286, 204, 312, 254} (indexed by the line: Yamanote, Chuo, Osaka, Tokaido);
// the sprite template initIntroduction()::sp @0x5bd7f0 {0x8000, prio 25, x, y 180, colour 0x808080, 0, -999, -999, 0x1000, 0x1000, 0}.
#pragma once

#include "hud_common.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace dgf {
namespace hudsp {

// procGameSp is skipped on the frames the original's startDemo loop does not call it (the blank frames around the loading and demo loops).
inline bool& introProcSkip() {
    static bool v = false;
    return v;
}

inline RegSprite introTemplate(int x) {
    return RegSprite{0x8000u, 25, x, 180, 0x808080, 0, -999, -999, 0x1000, 0x1000, 0};
}

// 0x1cfe78 initIntroduction()
inline void introInit(GameState& s) {
    Intro& in = s.intro;
    void** old[4] = {&in.rec0, &in.rec1, &in.rec2, &in.rec3};
    for (void** p : old) cancelSprite(p);
    static const int kX[4] = {0x22, 0x140, 0x1fe, 0x216};
    static const int kTxm[4] = {0x1d2, 0x1d6, 0x1c8, 0x1c8};
    for (int i = 0; i < 4; ++i) {
        const RegSprite sp = introTemplate(kX[i]);
        *old[i] = entryFastSprite(nullptr, headMem(kTxm[i]), &sp);
    }
    in.frame = 0;
    in.mode = 1;
    for (void** p : old)
        if (*p) WU(*p, 0xc, RU(*p, 0xc) | 0x80000000u);
}

// 0x1cff4c inIntroduction(line, diagram): diagram < 0 = no number
inline void introIn(GameState& s, int line, int diagram) {
    Intro& in = s.intro;
    void* r[4] = {in.rec0, in.rec1, in.rec2, in.rec3};
    static const int kXpos2[4] = {64, 105, 51, 81}, kWpos2[4] = {280, 198, 306, 248};
    static const int kXpos[4] = {34, 75, 21, 51}, kWpos[4] = {286, 204, 312, 254};
    if (line < 0) line = 0;
    if (line > 3) line = 3;
    if (diagram < 0) {
        for (int i = 0; i < 2; ++i) if (r[i]) WU(r[i], 0xc, RU(r[i], 0xc) & 0x7fffffffu);
        for (int i = 2; i < 4; ++i) if (r[i]) WU(r[i], 0xc, RU(r[i], 0xc) | 0x80000000u);
        if (r[0]) WU(r[0], 0x50, spRegisterHandle(headMem(line + 0x1d2)));
        if (r[1]) WU(r[1], 0x50, spRegisterHandle(headMem(0x1d7)));
        if (r[0]) WI(r[0], 0x18, kXpos2[line]);
        in.mode = 2;
        in.frame = 0;
        if (r[1]) WI(r[1], 0x18, kWpos2[line] + kXpos2[line]);
        return;
    }
    for (int i = 0; i < 4; ++i) if (r[i]) WU(r[i], 0xc, RU(r[i], 0xc) & 0x7fffffffu);
    if (r[0]) WU(r[0], 0x50, spRegisterHandle(headMem(line + 0x1d2)));
    if (r[1]) WU(r[1], 0x50, spRegisterHandle(headMem(0x1d6)));
    if (r[2]) WU(r[2], 0x50, spRegisterHandle(headMem(diagram / 10 + 0x1c8)));
    if (r[3]) WU(r[3], 0x50, spRegisterHandle(headMem(diagram % 10 + 0x1c8)));
    const int x1 = kWpos[line] + kXpos[line];
    if (std::getenv("DGF_INTRO_DBG")) {
        for (int i = 0; i < 4; ++i)
            if (r[i])
                std::fprintf(stderr, "[intro] rec%d flags=%08x c30=%08x c38=%08x c40=%08x c48=%08x tex=%08x w=%d h=%d x=%d y=%d prio=%d\n", i, RU(r[i], 0xc), RU(r[i], 0x30),
                             RU(r[i], 0x38), RU(r[i], 0x40), RU(r[i], 0x48), RU(r[i], 0x50), RI(r[i], 0x20), RI(r[i], 0x24), RI(r[i], 0x18), RI(r[i], 0x1c), RI(r[i], 0x08));
    }
    in.mode = 2;
    in.frame = -45;   // 0xffffffd3
    if (r[0]) WI(r[0], 0x18, kXpos[line]);
    if (r[1]) WI(r[1], 0x18, x1);
    if (r[2]) WI(r[2], 0x18, x1 + 0xbe);
    if (r[3]) WI(r[3], 0x18, x1 + 0xd6);
}

// 0x1d00b8 outIntroduction(): hide at once
inline void introOut(GameState& s) {
    Intro& in = s.intro;
    in.mode = 1;
    in.frame = 0;
    void* r[4] = {in.rec0, in.rec1, in.rec2, in.rec3};
    for (void* p : r) if (p) WU(p, 0xc, RU(p, 0xc) | 0x80000000u);
}

// 0x1d02c8 freeIntroduction(): the four records go
inline void introFree(GameState& s) {
    Intro& in = s.intro;
    void** p[4] = {&in.rec0, &in.rec1, &in.rec2, &in.rec3};
    for (void** q : p) cancelSprite(q);
    in.mode = 0;
    in.frame = 0;
}

}  // namespace hudsp
}  // namespace dgf
