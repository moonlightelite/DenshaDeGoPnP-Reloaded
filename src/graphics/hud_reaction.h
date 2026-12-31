// hud_reaction.h - the reaction widget ("X <text>" penalty flash: for the horn
// the red X plus 警笛過多), ported from the original binary (Ghidra + BN).
//
//   0x1d5cd0 initReaction   0x1d5e04 inReaction(seq)   0x1d5e74 outReaction
//   0x1d5e94 freeReaction   0x1d5ee4 procReaction
//
// State block (.bss 0x6d4d3c..0x6d4d6c): +0x00 reaction (state: 1 hidden, 2 sliding
// in, 3 shown, 4 sliding/fading out; kept in GameState::reaction), +0x04 fade
// (0..0x80, 0x6d4d40), +0x08 frame (0x6d4d44), +0x0c entry (0x6d4d48), +0x14 the
// schedule table (0x6d4d50, set by inReaction from seq[id]), +0x18 attach
// (0x6d4d54), +0x1c move (0x6d4d58), +0x20..+0x2c the four sprites (0x6d4d5c..68),
// +0x30 count (0x6d4d6c = 4). alphatbl (.data 0x5be1b0) = {0x50, 0x60, 0x80, 0x80}.
//
// A schedule table is a run of {txm index, hold duration, ramp frames} triplets
// closed by a txm index of -1 (procReaction reads the NEXT triplet's first word
// at +0xc as the "last" flag, negative = this was the last entry).
// The seq[] pointer table is at .data 0x429cb0 (5 entries -> 0x5be304, 0x5be2a4,
// 0x5be244, 0x5be1f0, 0x5be1c0); inReaction(3) (judgeNoiseHorn) selects 0x5be1f0.
#pragma once

#include "hud_common.h"

#include <cstdlib>

namespace dgf {
namespace hudsp {

// DGF_REACTION (default on; =0 opts out) switches the widget. With the knob off nothing here runs.
inline bool reactionKnob() {
    static const bool on = [] {
        return knobDefaultOn("DGF_REACTION");   // default on; DGF_REACTION=0 opts out
    }();
    return on;
}

// The schedule tables, read from the ELF .data (BN memory read 0x5be1c0..0x5be330).
struct ReactionEntry { int32_t txm, duration, total; };
// seq[0] = 0x5be304
inline constexpr ReactionEntry kReactionSeq0[] = {
    {0xb2, 0x14, 0x1e}, {0xb3, 1, 0x14}, {0xb4, 1, 0x14}, {0xb3, 1, 0x14},
    {0xb4, 1, 0x14}, {0xb5, 0x3c, 0x1e}, {-1, 0, 0}};
// seq[1] = 0x5be2a4
inline constexpr ReactionEntry kReactionSeq1[] = {
    {0xb6, 0x14, 0x1e}, {0xb7, 1, 0x1e}, {0xb6, 1, 0x1e}, {0xb7, 1, 0x1e},
    {0xb6, 1, 0x1e}, {0xb7, 1, 0x1e}, {0xb6, 0x3c, 0x1e}, {-1, 0, 0}};
// seq[2] = 0x5be244
inline constexpr ReactionEntry kReactionSeq2[] = {
    {0xb8, 0x14, 0x1e}, {0xb9, 5, 0x1e}, {0xba, 5, 0x1e}, {0xbb, 5, 0x1e},
    {0xbc, 5, 0x1e}, {0xbd, 5, 0x1e}, {0xb8, 0x3c, 0x1e}, {-1, 0, 0}};
// seq[3] = 0x5be1f0 (the horn)
inline constexpr ReactionEntry kReactionSeq3[] = {
    {0xbe, 0x14, 0x1e}, {0xbf, 1, 0x1e}, {0xbe, 1, 0x1e}, {0xbf, 1, 0x1e},
    {0xbe, 1, 0x1e}, {0xbf, 0x3c, 0x1e}, {-1, 0, 0}};
// seq[4] = 0x5be1c0
inline constexpr ReactionEntry kReactionSeq4[] = {
    {0xc0, 0x14, 0x2d}, {0xc1, 0x14, 0x2d}, {0xc2, 0x3c, 0x2d}, {-1, 0, 0}};
inline const ReactionEntry* reactionSeq(int id) {
    switch (id) {
    case 0: return kReactionSeq0;
    case 1: return kReactionSeq1;
    case 2: return kReactionSeq2;
    case 3: return kReactionSeq3;
    case 4: return kReactionSeq4;
    }
    return nullptr;   // the original indexes seq[] unchecked; the callers pass 0..4
}

struct ReactionHud {
    int fade = 0;                      // 0x6d4d40
    int frame = 0;                     // 0x6d4d44
    int entry = 0;                     // 0x6d4d48
    const ReactionEntry* tbl = nullptr;  // 0x6d4d50
    void* attach = nullptr;            // 0x6d4d54
    void* move = nullptr;              // 0x6d4d58
    void* sp[4] = {};                  // 0x6d4d5c, 0x6d4d60, 0x6d4d64, 0x6d4d68
    int count = 0;                     // 0x6d4d6c
    int alpha[4] = {0x50, 0x60, 0x80, 0x80};   // .data 0x5be1b0 alphatbl
};
inline ReactionHud& reah() {
    static ReactionHud m;
    return m;
}

inline void reactionCancelAll(ReactionHud& m) {
    cancelSprAttach(&m.attach);
    cancelSprMove(&m.move);
    for (int i = 0; i < 4; ++i)
        if (m.sp[i]) cancelSprite(&m.sp[i]);
}

// 0x1d5cd0 initReaction
inline void reactionInit(ReactionHud& m) {
    auto* s = nativeGameSession();
    if (!s) return;
    static RegSprite sp = {0, 0, 0, 0, 0x808080, 0, -999, -999, 0x1000, 0x1000, 0};   // .data 0x5be180
    reactionCancelAll(m);
    m.count = 4;                       // 0x6d4d6c = 4
    s->reaction = 1;
    m.fade = 0;
    m.entry = 0;
    m.frame = 0;
    m.attach = entrySprAttachID(-1, 0x31d, 0xb6, 4);
    auto* g = grp(m.attach);
    m.move = g ? entrySprMoveSlowdown(&g->base_x, &g->base_y, g->base_x, g->base_y, 0.2f)
               : nullptr;
    static const int kTxm[4] = {0xb0, 0xb1, 0xb2, 0xb2};     // 0x1d5cd0 getTxmDatHead ids
    static const int kPrio[4] = {0x52, 0x51, 0x50, 0x50};    // 0x1d5cd0 sp+4 (data_5be184)
    for (int i = 0; i < 4; ++i) {
        sp.flags = 0x8000;             // 0x1d5cd0 initReaction()::sp = 0x8000
        sp.field04 = kPrio[i];
        m.sp[i] = entrySprite(nullptr, headMem(kTxm[i]), &sp);
        setSprAttach(m.attach, i, m.sp[i], 0, 0);
    }
}

// 0x1d5e04 inReaction(seq): re-arm from state 1..4 and restart the slide-in.
inline void reactionIn(ReactionHud& m, int seqId) {
    auto* s = nativeGameSession();
    if (!s) return;
    if (static_cast<unsigned>(s->reaction - 1) > 3u) return;   // 3 < reaction - 1U
    s->reaction = 2;
    auto* mv = static_cast<dgf::SprMoveEntry*>(m.move);
    if (mv) {
        const uint32_t cx = 0x44474000u, cy = 0x43360000u;      // 797.0f, 182.0f (0x1d5e04)
        std::memcpy(&mv->curX, &cx, 4);
        std::memcpy(&mv->curY, &cy, 4);
        mv->tgtX = checkDisp_navi() ? 0x1f1 : 0x259;            // 0x1d5e04 (navi strip shown: 0x1f1)
        mv->done = 0;                                           // *(move + 0x34) = 0
        mv->tgtY = 0xb6;                                        // *(move + 0x28) = 0xb6
    }
    m.tbl = reactionSeq(seqId);        // DAT_006d4d50 = seq[id]
    m.alpha[2] = 0;                    // alphatbl._8_4_ = 0
    m.alpha[3] = 0;                    // alphatbl._12_4_ = 0
    m.frame = 0;
    m.entry = 0;
}

// 0x1d5e74 outReaction: slide out to (0x31d, 0xb6), state 4.
inline void reactionOut(ReactionHud& m) {
    auto* s = nativeGameSession();
    if (!s) return;
    if (static_cast<unsigned>(s->reaction - 2) > 1u) return;
    auto* mv = static_cast<dgf::SprMoveEntry*>(m.move);
    if (mv) {
        mv->tgtX = 0x31d;
        mv->tgtY = 0xb6;
        mv->done = 0;
    }
    s->reaction = 4;
}

// 0x1d5e94 freeReaction
inline void reactionFree(ReactionHud& m) {
    reactionCancelAll(m);
    if (auto* s = nativeGameSession()) s->reaction = 0;
}

// 0x1d5ee4 procReaction
inline void reactionProc(ReactionHud& m) {
    auto* s = nativeGameSession();
    if (!s) return;
    switch (s->reaction) {
    case 2:
        if (moveDone(m.move)) s->reaction = 3;
        [[fallthrough]];
    case 3: {
        auto* mv = static_cast<dgf::SprMoveEntry*>(m.move);
        if (mv) mv->tgtX = checkDisp_navi() ? 0x1f1 : 0x259;   // *(move+0x24)
        const ReactionEntry* e = m.tbl ? m.tbl + m.entry : nullptr;
        const int total = e ? e->total : 0;
        const bool paused = (s->gameCondition & 2) != 0;      // GameCondition << 0x1e < 0
        int frame = m.frame;
        bool advance = true;       // reaches LAB_001d5f7a
        if (frame < total) {
            if (frame == 0) {
                if (m.sp[2]) WU(m.sp[2], 0x50, spRegisterHandle(headMem(e->txm)));
                if (m.entry > 0) {
                    if (m.sp[3]) {
                        WI(m.sp[3], 0x20, 0x50);
                        WU(m.sp[3], 0x50, spRegisterHandle(headMem(e[-1].txm)));
                    }
                    m.alpha[3] = 0x80;
                    m.alpha[2] = 0x80;
                    m.alpha[3] = 0x80 - (frame << 7) / total;
                } else {
                    m.alpha[3] = frame;
                    if (m.sp[3]) WI(m.sp[3], 0x20, 0);
                    m.alpha[2] = (frame << 7) / total;
                }
            } else if (m.entry > 0) {
                m.alpha[3] = 0x80 - (frame << 7) / total;
            } else {
                m.alpha[2] = (frame << 7) / total;
            }
        } else if (frame - total < e->duration) {
            // hold: wait out the entry's duration
        } else {
            m.entry += 1;
            m.frame = -1;
            frame = -1;
            if (e[1].txm < 0) {    // *(entry + 0xc) < 0: the last entry
                advance = false;
                if (static_cast<unsigned>(s->reaction - 2) < 2u) {
                    s->reaction = 4;
                    if (mv) {
                        mv->tgtX = 0x31d;
                        mv->tgtY = 0xb6;
                        mv->done = 0;
                    }
                }
            }
        }
        if (advance && !paused) m.frame = frame + 1;
        m.fade += 8;
        if (m.fade > 0x80) m.fade = 0x80;
        break;
    }
    case 4:
        if (moveDone(m.move)) s->reaction = 1;
        [[fallthrough]];
    case 1:
        m.fade -= 8;
        if (m.fade < 0) m.fade = 0;
        break;
    default:
        break;
    }
    // Epilogue: baseAlpha = gameSpAnim * fade / 128; icon i alpha = alphatbl[i] * baseAlpha / 128.
    const int base = r128(s->gameSpAnim * m.fade);
    for (int i = 0; i < 4 && i < m.count; ++i)
        if (m.sp[i])
            setAlphaWords(m.sp[i], static_cast<uint32_t>(r128(m.alpha[i] * base)) << 24);
}

}  // namespace hudsp
}  // namespace dgf
