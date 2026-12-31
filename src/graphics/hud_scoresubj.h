// hud_scoresubj.h - the score-subject popup queue (the bonus / penalty caption that
// slides in at the top left: for the horn the red "X" plus 警笛過多), ported from the
// original binary (Ghidra + BN) onto the live sprite pool.
//
//   0x1d6cc1 initScoresubj   0x1d6df8 inScoresubj(idx)   0x1d6f7d outScoresubj
//   0x1d6fa1 freeScoresubj   0x1d6fec procScoresubj
//
// The state is the 24-slot SoA queue at 0x6d4dcc (GameState::scoresubj): state[24],
// fade[24], decay[24], moveA[24] (`cond`), moveB[24] (`pad`), recA[24], recB[24], count
// (0x6d506c = 0x18) and done24 (0x6d5070: the next free slot; procScoresubj clears it when all
// 24 slots have faded out). Per slot two sprites of the same caption texture: A (prio 0x50,
// colour 0x808080) and B (prio 0x51, colour 0x202020), each driven by its own slowdown move
// over the record's own +0x18/+0x1c position words.
// inScoresubj is called by subLifePoint 0x1cbb94 (idx = category + 0x2a, penalties) and by
// setBonusScore 0x1cb794 (idx = bonus type); the caption texture and the sound come from
// scoresubjdata (.data 0x429d20, 0x39 rows of {txm id, SePlay id}).
#pragma once

#include "hud_common.h"

namespace dgf {
namespace hudsp {

// scoresubjdata (BN memory read 0x429d20..0x429ee8): {txm id in gamespman, SePlay id}.
struct SubjRow { int32_t txm, se; };
inline constexpr SubjRow kSubjData[0x39] = {
    {0x2f, 0x52}, {0x30, 0x53}, {0x31, 0x53}, {0x32, 0x54}, {0x33, 0x54}, {0x34, 0x52},
    {0x35, 0x53}, {0x36, 0x53}, {0x37, 0x54}, {0x38, 0x54}, {0x3c, 0x52}, {0x3d, 0x53},
    {0x3e, 0x54}, {0x39, 0x52}, {0x3a, 0x53}, {0x3b, 0x54}, {0x3c, 0x52}, {0x3d, 0x53},
    {0x3e, 0x54}, {0x3f, 0x52}, {0x40, 0x52}, {0x41, 0x52}, {0x42, 0x52}, {0x43, 0x52},
    {0x44, 0x53}, {0x45, 0x53}, {0x46, 0x53}, {0x47, 0x53}, {0x48, 0x54}, {0x49, 0x52},
    {0x4a, 0x53}, {0x4b, 0x54}, {0x4c, 0x54}, {0x4d, 0x53}, {0x4e, 0x53}, {0x4f, 0x53},
    {0x50, 0x53}, {0x51, 0x53}, {0x52, 0x53}, {0x53, 0x54}, {0x54, 0x53}, {0x55, 0x53},
    {0x56, 0x3c}, {0x57, 0x3c}, {0x58, 0x3c}, {0x59, 0x3c}, {0x5a, 0x3c}, {0x5b, 0x3c},
    {0x5c, 0x3c}, {0x5d, 0x3c}, {0x5e, 0x3c}, {0x5f, 0x3c}, {0x60, 0x3c}, {0x61, 0x3c},
    {0x62, 0x3c}, {0x63, 0x3c}, {0x64, 0x3c}};

// The slot's two slowdown moves as raw 32-bit-layout entries (SprMoveEntry).
inline dgf::SprMoveEntry* subjMove(void* mv) { return static_cast<dgf::SprMoveEntry*>(mv); }
inline void subjSetF(float* dst, uint32_t bits) { std::memcpy(dst, &bits, 4); }

// 0x1d6cc1 initScoresubj
inline void subjInit() {
    auto* s = nativeGameSession();
    if (!s) return;
    auto& q = s->scoresubj;
    static RegSprite sp = {0x8000, 0, 0, 0, 0x808080, 0, -999, -999, 0x1000, 0x1000, 0};   // .data 0x5be388
    // The cleanup walk: k = 0..22 (the walk end 0x6d5008 == &recA[23] excludes slot 23).
    for (int k = 0; k < 23; ++k) {
        if (!q.recA[k]) continue;
        cancelSprite(&q.recA[k]);
        cancelSprMove(&q.cond[k]);
        cancelSprite(&q.recB[k]);
        cancelSprMove(&q.pad[k]);
        q.state[k] = 0;
    }
    q.count = 0x18;                    // 0x6d506c
    q.done24 = 0;                      // 0x6d5070
    for (int k = 0; k < 0x18; ++k) {
        sp.field04 = 0x50; sp.field10 = 0x808080; sp.field14 = 0;            // 0x1d6d46 / 0x1d6d4c
        q.recA[k] = entryFastSprite(nullptr, headMem(0x2f), &sp);
        sp.field04 = 0x51; sp.field10 = 0x20202020; sp.field14 = 0;          // 0x1d6d70 / 0x1d6d72
        q.recB[k] = entryFastSprite(nullptr, headMem(0x2f), &sp);
        auto* a = static_cast<uint8_t*>(q.recA[k]);
        auto* b = static_cast<uint8_t*>(q.recB[k]);
        q.cond[k] = a ? entrySprMoveSlowdown(a + 0x18, a + 0x1c, -0x21, -0x21, 0.2f) : nullptr;   // 0x1d6da4
        q.pad[k] = b ? entrySprMoveSlowdown(b + 0x18, b + 0x1c, -0x1d, -0x1d, 0.2f) : nullptr;    // 0x1d6dc0
        q.state[k] = 1;
        q.fade[k] = 0;
        q.decay[k] = 0;
    }
}

// 0x1d6df8 inScoresubj(idx)
inline void subjIn(int idx) {
    auto* s = nativeGameSession();
    if (!s) return;
    auto& q = s->scoresubj;
    if (static_cast<unsigned>(idx) >= 0x39u) return;      // arg1 > 0x38
    const int n = q.done24;
    if (n >= 0x18) return;
    if (q.state[n] == 1 || q.state[n] == 4) {
        auto* mA = subjMove(q.cond[n]);
        auto* mB = subjMove(q.pad[n]);
        const SubjRow row = kSubjData[idx];
        q.state[n] = 2;
        if (mA) {
            subjSetF(&mA->curX, 0xc2920000u);                // -73.0f
            subjSetF(&mA->curY, 0x430c0000u);                // 140.0f
            mA->tgtX = -0x21;
            mA->tgtY = 0xc;
            mA->done = 0;
        }
        if (mB) {
            subjSetF(&mB->curX, 0x41300000u);                // 11.0f
            subjSetF(&mB->curY, 0xc2e00000u);                // -112.0f
            mB->tgtX = -0x1d;
            mB->tgtY = 0x10;
            mB->done = 0;
        }
        void* ra = q.recA[n];
        void* rb = q.recB[n];
        if (ra) WU(ra, 0x50, spRegisterHandle(headMem(row.txm)));
        if (rb) WU(rb, 0x50, spRegisterHandle(headMem(row.txm)));
        const uint16_t* ha = ra ? recHead(ra) : nullptr;
        const uint16_t* hb = rb ? recHead(rb) : nullptr;
        if (ra) WI(ra, 0x20, ha ? static_cast<int16_t>(ha[1]) : 0);   // head +2: width
        if (rb) WI(rb, 0x20, hb ? static_cast<int16_t>(hb[1]) : 0);
        q.decay[n] = 0;
        if (row.se != 0) SePlay(row.se);
    }
    // Push the older live captions down (and out, from the 4th on).
    if (n - 1 >= 0) {
        int ty = 0x2c;
        int tx = -0x2b;
        int i = 1;
        int* st = &q.state[n - 1];
        for (int k = n - 1; i != n + 1; --k, ++i, --st, tx -= 10, ty += 0x20) {
            if (static_cast<unsigned>(*st - 2) < 3u) {
                auto* mA = subjMove(q.cond[k]);
                auto* mB = subjMove(q.pad[k]);
                if (mA) { mA->tgtX = tx;     mA->tgtY = ty;     mA->done = 0; }
                if (mB) { mB->tgtX = tx + 4; mB->tgtY = ty + 4; mB->done = 0; }
                if (i > 3) *st = 4;
            }
        }
    }
    q.done24 = n + 1;
}

// 0x1d6fa1 freeScoresubj (same 23-slot walk as initScoresubj's cleanup)
inline void subjFree() {
    auto* s = nativeGameSession();
    if (!s) return;
    auto& q = s->scoresubj;
    for (int k = 0; k < 23; ++k) {
        if (!q.recA[k]) continue;
        cancelSprite(&q.recA[k]);
        cancelSprMove(&q.cond[k]);
        cancelSprite(&q.recB[k]);
        cancelSprMove(&q.pad[k]);
        q.state[k] = 0;
    }
}

// 0x1d6fec procScoresubj
inline void subjProc() {
    auto* s = nativeGameSession();
    if (!s) return;
    auto& q = s->scoresubj;
    const int n = q.count;
    if (n <= 0) return;
    const int anim = s->gameSpAnim;                          // 0x6d4ba0
    const uint32_t full = static_cast<uint32_t>(r128(0x6c * r128(anim << 7))) << 24;   // 0x1d7024-0x1d7046
    auto alphaOf = [&](int f) { return static_cast<uint32_t>(r128(0x6c * r128(anim * f))) << 24; };
    int finishers = 0;                                       // r12
    for (int i = 0; i < n; ++i) {
        const bool condDone = moveDone(q.cond[i]);           // *(moveA + 0x34) == 1
        uint32_t a = 0;
        bool fadeIn = false, fadeOut = false;
        switch (q.state[i]) {
        case 1:                                              // 0x1d7170
            if (condDone) { ++finishers; q.state[i] = 4; }
            fadeOut = true;
            break;
        case 2:                                              // 0x1d714a
            if (++q.decay[i] > 0xb3) q.state[i] = 4;
            if (condDone) q.state[i] = 3;
            fadeIn = true;
            break;
        case 3:                                              // 0x1d705e
            if (++q.decay[i] > 0xb3) q.state[i] = 4;
            fadeIn = true;
            break;
        case 4:                                              // 0x1d71b8
            if (condDone) ++finishers;
            fadeOut = true;
            break;
        default:                                             // 0x1d71de
            a = alphaOf(q.fade[i]);
            break;
        }
        if (fadeIn) {
            const int f = q.fade[i] + 8;
            if (f <= 0x80) { q.fade[i] = f; a = alphaOf(f); }
            else           { q.fade[i] = 0x80; a = full; }
        } else if (fadeOut) {
            const int f = q.fade[i] - 8;
            if (f >= 0) { q.fade[i] = f; a = alphaOf(f); }
            else        { q.fade[i] = 0; a = 0; }
        }
        if (q.recA[i]) setAlphaWords(q.recA[i], a);
        if (q.recB[i]) setAlphaWords(q.recB[i], a);
    }
    if (finishers == 0x18) q.done24 = 0;                     // 0x1d7136
}

}  // namespace hudsp
}  // namespace dgf
