// hud_chain.h - the chain-combo popup's sprites ("N chain" with the points of the bonus under it): the sprite half of initChainScore (0x1ccba4) and
// freeChainScore (0x1ccff4). Both decompilers agree on every call below (Ghidra `dgf`, Binary Ninja `dgf.bndb`). The state half (mode, chain history,
// the setChainScore queue) and procChainScore 0x1cd070, which animates these records, live in gamelogic/native_ports.h.
//
// Layout (GameState members, original addresses):
//   chainAttach[0] 0x6d478c  attach group A at (0x17c, 0xa0), 4 slots: the "chain" caption (3 rank digits + the word), eased by chainCfg (0x6d4794)
//   chainAttach[1] 0x6d4790  attach group B at (0x1b8, 0xdc), 21 slots: the 5 points digits (slots 4..8), each eased by its own move chainRec[n] (0x6d4798..)
//   chainSprite[1..5] 0x6d47b0..0x6d47c0  the shade groups of the five points digits (chainSprite[0] 0x6d47ac is never assigned by the original)
//   chainRecPtr[0..24] 0x6d47c4..0x6d4824  the sprite records: 0..2 rank digits, 3 the "chain" word, 4..8 the points digits, 9..24 the 16 burst particles
#pragma once

#include "hud_common.h"

namespace dgf {
namespace hudsp {

// The cancel walks of initChainScore / freeChainScore: the two attach groups, the six moves, the six shade slots and the sprite pointers 0x6d47c4..0x6d4820
// (the original's loop stops one entry short of 0x6d4824: its last particle record is never cancelled).
inline void chainSpritesCancel() {
    auto* s = nativeGameSession();
    if (!s) return;
    for (int i = 0; i < 2; ++i)
        if (s->chainAttach[i]) cancelSprAttach(&s->chainAttach[i]);
    if (s->chainCfg) cancelSprMove(&s->chainCfg);                       // 0x6d4794
    for (int i = 0; i < 5; ++i)
        if (s->chainRec[i]) cancelSprMove(&s->chainRec[i]);             // 0x6d4798..0x6d47a8
    for (int i = 0; i < 6; ++i)
        if (s->chainSprite[i]) cancelSprShade(&s->chainSprite[i]);      // 0x6d47ac..0x6d47c0
    for (int i = 0; i < 24; ++i)
        if (s->chainRecPtr[i]) cancelSprite(&s->chainRecPtr[i]);        // 0x6d47c4..0x6d4820
}

// 0x1ccba4 initChainScore, the sprite construction (initChainScore() in native_ports.h wrote the state words: mode 1, idx 0, particle mode 2)
inline void chainSpritesInit() {
    auto* s = nativeGameSession();
    if (!s) return;
    static RegSprite sp = {0, 0, 0, 0, 0x808080, 0, -999, -999, 0x1000, 0x1000, 0};   // .data 0x5bc660 (initChainScore()::sp)
    chainSpritesCancel();
    s->chainAttach[0] = entrySprAttachID(-1, 0x17c, 0xa0, 4);
    s->chainAttach[1] = entrySprAttachID(-1, 0x1b8, 0xdc, 0x15);
    auto* gA = grp(s->chainAttach[0]);
    s->chainCfg = gA ? entrySprMoveSlowdown(&gA->base_x, &gA->base_y, gA->base_x, gA->base_y, 0.2f) : nullptr;   // 0x6d4794
    sp.flags = 0;
    sp.field04 = 0x47;
    sp.field08 = 0;
    sp.field0c = 0;
    // the caption: three rank digits (txm 0x35, 0x18 wide) and the word "chain" (0x50 wide, source offset 0xf0), attach slots 0..3
    static const int kCapDx[4] = {0x2c, 0x16, 0, 0x42};
    for (int i = 0; i < 4; ++i) {
        void* r = entrySprite(nullptr, headBig(0x35), &sp);
        s->chainRecPtr[i] = r;
        if (r) {
            if (i == 3) { WI(r, 0x28, 0xf0); WI(r, 0x20, 0x50); }
            else WI(r, 0x20, 0x18);
        }
        setSprAttach(s->chainAttach[0], i, r, kCapDx[i], 0);
    }
    // the five points digits (txm 0x36, 0x28 wide), attach group B slots 4..8, each with its own slowdown move over the slot's offsets and a shade group
    static const int kDigDx[5] = {0x69, 0x40, 0x17, -0x12, -0x3b};
    for (int n = 0; n < 5; ++n) {
        void* r = entrySprite(nullptr, headBig(0x36), &sp);
        s->chainRecPtr[4 + n] = r;
        if (r) WI(r, 0x20, 0x28);
        setSprAttach(s->chainAttach[1], 4 + n, r, kDigDx[n], 0);
        SprSub* subs = grpSubs(s->chainAttach[1]);
        s->chainRec[n] = subs ? entrySprMoveSlowdown(&subs[4 + n].dx, &subs[4 + n].dy, subs[4 + n].dx, subs[4 + n].dy, 0.15f) : nullptr;   // 0x6d4798..
        s->chainSprite[1 + n] = r ? reinterpret_cast<void*>(entrySprShade(r, 6)) : nullptr;   // 0x6d47b0..
    }
    // the 16 burst particles (txm 0x2d), tinted 0x70775e, scale 0xc00, at (300, 210) under the points
    sp.flags = 0x40000000;
    sp.field08 = 300;
    sp.field0c = 0xd2;
    sp.field04 = 0x46;
    for (int k = 0; k < 16; ++k) {
        void* r = entrySprite(nullptr, headBig(0x2d), &sp);
        s->chainRecPtr[9 + k] = r;
        if (r) {
            WI(r, 0x5c, 0xc00);
            WI(r, 0x60, 0xc00);
            static const uint32_t kOff[4] = {0x30, 0x38, 0x40, 0x48};
            for (uint32_t off : kOff) WU(r, off, (RU(r, off) & 0xff000000u) | 0x70775e);
        }
    }
    std::memset(s->chainAlphaTbl, 0, sizeof(s->chainAlphaTbl));   // memset(alphatbl, 0, 100)
}

// 0x1ccff4 freeChainScore (the state word is native_ports.h's freeChainScore)
inline void chainSpritesFree() {
    chainSpritesCancel();
}

}  // namespace hudsp
}  // namespace dgf
