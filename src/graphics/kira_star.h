// kira_star.h - the "kira star" sparkle effect of the original's in-game HUD: two particle systems (one per item slot / bonus
// source), each a pool of 24 additive star sprites that appear around a spot of the screen, drift toward it and fade. The Enjoy items
// (funcItemSpeedChange / BrakeUp / JustTime / Rescue) start it with inKiraStar(slot, kind, ...) and stop it with outKiraStar(slot);
// judgeStopLine (exact stop), setBonusScore and the map viewer start it too.
//
// Ported from the original ELF (Ghidra and Binary Ninja pseudo-C read side by side, the arithmetic checked against the raw Thumb-2):
//
//   0x1d78cc initKiraStar   0x1d7b10 inKiraStar   0x1d7ba8 outKiraStar   0x1d7bc4 freeKiraStar
//   0x1d7c08 procKiraStar   0x1d7748 __drawstar (static, procKiraStar's animator)
//
// State: struct-of-arrays, two instances at 0x6d508c (_ZL8kirastar) and 0x6d5290, stride 0x204 (GameState::kiraStarInst[2], dgf::KiraStar in
// game_loop.h; the host struct is wider than 0x204 because its pointers are 8 bytes, only the named members are used):
//   +0x00 mode (0 = not built / 1 = idle / 2,3 = spawning / 4 = draining)   +0x04 originX  +0x08 originY  +0x0c spreadX  +0x10 spreadY
//   +0x14 kind  +0x18 live-star count of the last __drawstar  +0x1c duration limit (frames, < 0 = until outKiraStar)  +0x20 duration counter
//   +0x24+4i sprite[i]  +0x84+4i alpha[i]  +0xe4+4i age[i] (0 = free, 1.. = the frame of its life)  +0x144+4i x[i] (float)  +0x1a4+4i y[i] (float)
//
// Tables (rd.py of the ELF): size[6] at 0x429ee8 = 6000 6000 4096 4096 4096 8000 (the sprite scale, 0x1000 = 1.0), rgb[6][3] at 0x429f00
// (the colour of the kind; -1 in the first word = a random pastel), the spawn spot rows [6][4] at 0x429f48 (originX, originY, spreadX, spreadY),
// maxno[6] at 0x429fa8 = 16 16 8 8 8 24 (the spawn rate switches to the fast one while fewer than maxno/2 stars live).
//
// Included at the end of native_ports.h (the entry points are forward-declared there).
#pragma once

#include "hud_recops.h"
#include "../gamelogic/game_loop.h"

namespace dgf {
namespace kira {

inline constexpr int kInstances = 2;  // 0x6d508c, 0x6d5290 (loop end 0x6d54f4 at 0x1d7dd8)
inline constexpr int kStars = 24;     // 0x18: the sprite pool of an instance (the 0x60-byte loop spans, 0x1d78ee / 0x1d7ba2)
inline constexpr int kKinds = 6;

enum Mode : int { kModeNone = 0, kModeIdle = 1, kModeSpawn = 2, kModeActive = 3, kModeDrain = 4 };

inline constexpr int kSize[kKinds] = {6000, 6000, 4096, 4096, 4096, 8000};                     // 0x429ee8
inline constexpr int kRgb[kKinds][3] = {{128, 128, 32}, {111, 76, 108}, {128, 128, 128},      // 0x429f00
                                        {32, 64, 128},  {128, 64, 64},  {-1, -1, -1}};
inline constexpr int kSpot[kKinds][4] = {{47, 36, 90, 50},   {565, 66, 100, 20}, {538, 120, 85, 15},  // 0x429f48
                                         {12, 320, 40, 40},  {12, 320, 40, 40},  {300, 210, 150, 105}};
inline constexpr int kMaxNo[kKinds] = {16, 16, 8, 8, 8, 24};                                    // 0x429fa8

inline constexpr float kDrift = 0.05f;  // 0x3d4ccccd at 0x1d78c8: how much of the distance to the spot a star covers per frame
inline constexpr int kLife = 16;        // cmp r1,#16 at 0x1d7788: a star lives 16 frames after its spawn frame

// The regsprite template initKiraStar()::sp (0x5be438): additive (flags bit 30), depth 0x3c, grey 0x808080, centre pivot, scale 1.0.
inline RegSprite makeTemplate() {
    RegSprite sp = {};
    sp.flags = 0x40000000u;
    sp.field04 = 0x3c;
    sp.field08 = 0;
    sp.field0c = 0;
    sp.field10 = 0x808080;
    sp.field14 = 0;
    sp.cropWidth = -999;
    sp.cropHeight = -999;
    sp.field20 = 0x1000;
    sp.field24 = 0x1000;
    sp.field28 = 0;
    return sp;
}

// round-toward-zero /16 of a non-negative-or-negative product, as the original codes it (bics / asr #32 / movcs): x / 16 truncating toward zero.
inline int div16(int x) { return (x < 0 ? x + 15 : x) >> 4; }

}  // namespace kira

// 0x1d7748 __drawstar(_kirastar*): the per-frame animator of one instance, over its 24 star slots (skipping a missing sprite and a free slot,
// age 0). A star of age a (1 = its spawn frame) gets alpha (15 - a) * 8 and age a + 1. While a + 1 <= 16 it also moves, is rescaled and recoloured:
//   x += (spriteX - originX) * 0.05f (float, the float cell keeps the fraction), the sprite takes the truncated float: a star creeps 5 % of its
//   distance toward the spot per frame; scale = size - size * (a + 1) / 16; colour = rgb[kind] (a random 0x7f - rand(0x40) per channel when the
//   table's first word is negative, kind 5).
// At a + 1 > 16 the slot is freed (age 0; the alpha word keeps its last value, which is 0). Returns the number of stars it moved (also stored at +0x18).
inline int __drawstar(void* inst) {
    auto* B = static_cast<KiraStar*>(inst);
    if (!B) return 0;
    int count = 0;
    for (int i = 0; i < kira::kStars; ++i) {
        void* sp = B->sprite[i];
        if (!sp) continue;                                  // 0x1d7776
        const int age = B->spawned[i];                      // [B+0xe4+4i]
        if (age == 0) continue;                             // 0x1d7782
        const int next = age + 1;
        int alpha = (15 - age) * 8;                         // rsb r3,r3,#15; lsl #3
        if (next > kira::kLife) alpha = 0;
        B->spawned[i] = next;
        if (next > kira::kLife) {                           // 0x1d779c: the slot is freed; the alpha word is left as it was
            B->spawned[i] = 0;
            continue;
        }
        ++count;                                            // 0x1d77a2
        const int sx = static_cast<int>(hudsp::RU(sp, 0x18));  // the star's current position (ints)
        const int sy = static_cast<int>(hudsp::RU(sp, 0x1c));
        const float dx = static_cast<float>(sx - B->originX);
        const float dy = static_cast<float>(sy - B->originY);
        float fx = B->fx[i];
        float fy = B->fy[i];
        const float stepX = dx * kira::kDrift;              // vmla.f32: multiply, round, add, round (not fused)
        fx = fx + stepX;
        B->fx[i] = fx;
        const float stepY = dy * kira::kDrift;
        fy = fy + stepY;
        B->fy[i] = fy;
        hudsp::WU(sp, 0x18, static_cast<uint32_t>(static_cast<int32_t>(fx)));  // vcvt.s32.f32 (toward zero)
        hudsp::WU(sp, 0x1c, static_cast<uint32_t>(static_cast<int32_t>(fy)));
        const int kind = B->kind;
        const int size = kira::kSize[kind];
        const int scale = size - kira::div16(size * next);  // 0x1d77f8..0x1d7810
        hudsp::WU(sp, 0x60, static_cast<uint32_t>(scale));
        hudsp::WU(sp, 0x5c, static_cast<uint32_t>(scale));
        B->alpha[i] = alpha;                                // str.w r0,[r8,#132]
        int r = kira::kRgb[kind][0];
        int g = kira::kRgb[kind][1];
        int b = kira::kRgb[kind][2];
        if (r < 0) {                                        // 0x1d7898: three getRand(0x40) in the order R, G, B
            r = 0x7f - getRand(0x40);
            g = 0x7f - getRand(0x40);
            b = 0x7f - getRand(0x40);
        }
        const uint32_t rgb = (static_cast<uint32_t>(b) << 16) | (static_cast<uint32_t>(g) << 8) | static_cast<uint32_t>(r);
        static const uint32_t kOff[4] = {0x30, 0x38, 0x40, 0x48};  // the odd words (+0x34 ..) are written back unchanged
        for (uint32_t off : kOff) hudsp::WU(sp, off, (hudsp::RU(sp, off) & 0xff000000u) | rgb);
    }
    B->spawnGate = count;                                   // str.w r5,[sl,#24]
    return count;
}

// 0x1d78cc initKiraStar(): (initGameSp) throw away the sprites of both instances, then build 24 additive star sprites per instance from
// texture 0x2d of the big package (DAT_006d4b98), alpha 0, mode 1 (idle).
//   Quirk kept from the binary: the per-sprite clears of age / x / y run at the SAME word of the instance every time (age[n], x[n], y[n] for
//   instance n: the compiler hoisted the index), so a second initKiraStar leaves the other slots' stale ages and positions alone; only the
//   alpha words are cleared per sprite.
inline void initKiraStar() {
    auto* s = nativeGameSession();
    if (!s) return;
    for (int n = 0; n < kira::kInstances; ++n) {
        KiraStar& B = s->kiraStarInst[n];
        for (int i = 0; i < kira::kStars; ++i)
            if (B.sprite[i]) cancelSprite(&B.sprite[i]);        // 0x1d78e8 / 0x1d7906
        B.mode = kira::kModeNone;                           // str.w r2,[sl] / str.w fp,[sl,#516]
    }
    const RegSprite tmpl = kira::makeTemplate();
    void* const tex = getTxmDatHead(s->spManTxmBig, 0x2d);
    for (int n = 0; n < kira::kInstances; ++n) {
        KiraStar& B = s->kiraStarInst[n];
        B.mode = kira::kModeIdle;                           // str.w r3(=1),[sl,#-96]
        for (int i = 0; i < kira::kStars; ++i) {
            B.sprite[i] = entrySprite(nullptr, tex, &tmpl);  // 0x1b1724
            B.alpha[i] = 0;
            B.spawned[n] = 0;
            B.fx[n] = 0.0f;
            B.fy[n] = 0.0f;
        }
    }
}

// 0x1d7b10 inKiraStar(int slot, int kind, int duration): start the star burst of instance `slot` (only from idle (1) or draining (4)):
// mode = 2, the spot of the kind, kind, duration (a negative one runs until outKiraStar), counter 0; all alphas and ages are cleared.
inline void inKiraStar(int slot, int kind, int duration) {
    auto* s = nativeGameSession();
    if (!s || slot < 0 || slot >= kira::kInstances) return;
    KiraStar& B = s->kiraStarInst[slot];
    if (B.mode != kira::kModeIdle && B.mode != kira::kModeDrain) return;  // 0x1d7b32 / 0x1d7b36
    if (kind < 0 || kind >= kira::kKinds) return;                          // (the original indexes its tables unchecked: kinds 0..5 are all it is given)
    B.mode = kira::kModeSpawn;
    B.originX = kira::kSpot[kind][0];
    B.originY = kira::kSpot[kind][1];
    B.spreadX = kira::kSpot[kind][2];
    B.spreadY = kira::kSpot[kind][3];
    B.kind = kind;
    B.durationLimit = duration;
    B.durationCnt = 0;
    for (int i = 0; i < kira::kStars; ++i) B.alpha[i] = 0;    // memset(B+0x84, 0, 0x60)
    for (int i = 0; i < kira::kStars; ++i) B.spawned[i] = 0;  // memset(B+0xe4, 0, 0x60)
}

// 0x1d7ba8 outKiraStar(int slot): spawning/active (2, 3) -> draining (4): no new stars, the live ones play out.
inline void outKiraStar(int slot) {
    auto* s = nativeGameSession();
    if (!s || slot < 0 || slot >= kira::kInstances) return;
    KiraStar& B = s->kiraStarInst[slot];
    if (static_cast<unsigned>(B.mode - 2) <= 1u) B.mode = kira::kModeDrain;
}

// 0x1d7bc4 freeKiraStar(): (freeGameSp) cancel every star sprite, both instances back to mode 0.
inline void freeKiraStar() {
    auto* s = nativeGameSession();
    if (!s) return;
    for (int n = 0; n < kira::kInstances; ++n) {
        KiraStar& B = s->kiraStarInst[n];
        for (int i = 0; i < kira::kStars; ++i)
            if (B.sprite[i]) cancelSprite(&B.sprite[i]);
        B.mode = kira::kModeNone;
    }
}

// 0x1d7c08 procKiraStar(): the per-frame driver (procGameSp).
//  - modes 2/3 (unless GameCondition bit 1 = pause): every free star slot (sprite present, age 0) spawns with probability 1/8 (1/32 once at least
//    maxno/2 stars live, the count of the last __drawstar) at a random spot (getRandom(spread) + origin, x then y), scale size[kind], alpha 0x80,
//    age 1; then __drawstar; then the duration (not counted while the limit is negative); reaching the limit -> mode 4.
//  - mode 4 (also during pause): __drawstar; no star left -> mode 1.
//  - every mode, every sprite: alpha = round(alpha[i] * gameSpAnim / 128) (truncating) into the four colour words' top byte.
inline void procKiraStar() {
    auto* s = nativeGameSession();
    if (!s) return;
    for (int n = 0; n < kira::kInstances; ++n) {
        KiraStar& B = s->kiraStarInst[n];
        if (B.mode >= 2) {
            if (B.mode <= 3) {
                if ((s->gameCondition & 2) == 0) {  // lsls r3,#30 / bmi (0x1d7d08): GameCondition bit 1 = PAUSE skips the whole block
                    for (int i = 0; i < kira::kStars; ++i) {
                        void* sp = B.sprite[i];
                        if (!sp || B.spawned[i] != 0) continue;
                        const int kind = B.kind;
                        const int half = kira::kMaxNo[kind] / 2;  // add r3,r3,r3,lsr #31; asr #1
                        const int range = (B.spawnGate < half) ? 8 : 32;
                        if (getRand(range) != 0) continue;
                        const int x = getRandom(B.spreadX) + B.originX;  // x first (0x1d7d52), then y (0x1d7d66)
                        hudsp::WU(sp, 0x18, static_cast<uint32_t>(x));
                        const int y = getRandom(B.spreadY) + B.originY;
                        hudsp::WU(sp, 0x1c, static_cast<uint32_t>(y));
                        B.fx[i] = static_cast<float>(static_cast<int32_t>(hudsp::RU(sp, 0x18)));  // vcvt.f32.s32 of the stored ints
                        B.fy[i] = static_cast<float>(static_cast<int32_t>(hudsp::RU(sp, 0x1c)));
                        const uint32_t size = static_cast<uint32_t>(kira::kSize[kind]);
                        hudsp::WU(sp, 0x60, size);
                        hudsp::WU(sp, 0x5c, size);
                        B.alpha[i] = 0x80;
                        B.spawned[i] = 1;
                    }
                    __drawstar(&B);  // the result is not used here
                    if (B.durationLimit >= 0) {
                        B.durationCnt += 1;
                        if (B.durationLimit <= B.durationCnt) B.mode = kira::kModeDrain;
                    }
                }
            } else if (B.mode == kira::kModeDrain) {
                if (__drawstar(&B) == 0) B.mode = kira::kModeIdle;
            }
        }
        for (int i = 0; i < kira::kStars; ++i) {  // 0x1d7c54: the alpha epilogue, every mode
            void* sp = B.sprite[i];
            if (!sp) continue;
            int prod = B.alpha[i] * s->gameSpAnim;  // mul.w r3,r3,r9 (r9 = [0x6d4b94+12] = gameSpAnim 0x6d4ba0)
            if (prod < 0) prod += 0x7f;
            const uint32_t a = static_cast<uint32_t>(prod >> 7) << 24;
            static const uint32_t kOff[4] = {0x30, 0x38, 0x40, 0x48};
            for (uint32_t off : kOff) hudsp::WU(sp, off, (hudsp::RU(sp, off) & 0x00ffffffu) | a);
        }
    }
}

}  // namespace dgf
