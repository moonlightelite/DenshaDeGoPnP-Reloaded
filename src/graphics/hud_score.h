// hud_score.h - the score / chain readout of the original HUD (the "0 / 0 Chain"
// group at the upper right: a 6-digit odometer for the total bonus, the "Chain"
// label, the slash, and a 3-digit chain-combo counter), ported from the original
// binary (Ghidra + BinaryNinja cross-checked).
//
//   0x1d6308 initScore   0x1d6550 procScore   0x1d64bc inScore   0x1d64ec outScore
//   0x1d6518 freeScore   0x1d62f0 setScoreInfo
//
// State block (.bss 0x6d4d70..0x6d4dc8): +0x00 score (state: 1 init, 2 sliding in,
// 3 active, 4 sliding out, 0 free)  +0x04 fade (0x6d4d74)  +0x0c &chain count
// (0x6d4d80, setScoreInfo arg2)  +0x10 &total bonus (0x6d4d84, arg1)  +0x14 shown
// value (0x6d4d88, the odometer)  +0x18 cap on the count (999)  +0x1c cap on the
// score (999999)  +0x20 attach group  +0x24 move  +0x28.. sprite[11].
//
// Sprites (attach subs): 0..5 score digits (texture 0x2c, 32-px glyphs, the
// strip offset digit*0x20), 6 "Chain" (0x29), 7 the slash (0x2a, crop 0xf0),
// 8..10 the chain-count digits (0x2a, 24-px glyphs, offset digit*0x18). The
// score digit advance is the table at 0x429cc8 (29 per digit); the count digits
// are placed by their number of digits (0xca + 0x10 steps).
#pragma once

#include "hud_common.h"

namespace dgf {
namespace hudsp {

struct ScoreHud {
    int state = 0;                       // 0x6d4d70 score
    int fade = 0;                        // 0x6d4d74
    int unk78 = 0;                       // 0x6d4d78 (written 0 by initScore)
    const int* pCount = nullptr;         // 0x6d4d80
    const int* pScore = nullptr;         // 0x6d4d84
    int shown = 0;                       // 0x6d4d88 (odometer)
    int maxCount = 999;                  // 0x6d4d8c
    int maxScore = 999999;               // 0x6d4d90
    void* attach = nullptr;              // 0x6d4d94
    void* move = nullptr;                // 0x6d4d98
    void* sp[11] = {};                   // 0x6d4d9c..0x6d4dc4
};
inline ScoreHud& scoh() {
    static ScoreHud m;
    return m;
}

// 0x1d62f0 setScoreInfo(score, count, scoreCap, countCap).
inline void setScoreInfoHud(ScoreHud& m, const int* score, const int* count, int scoreCap, int countCap) {
    m.pScore = score;
    m.pCount = count;
    m.maxScore = scoreCap;
    m.maxCount = countCap;
}

// The digit advance table (0x429cc8): 29 per digit.
inline int scoreNumWidth(int digit) {
    static const int32_t w[10] = {29, 29, 29, 29, 29, 29, 29, 29, 29, 29};
    return w[digit];
}
// The per-sprite alpha weights: procScore's alphatbl is the literal at 0x1d6ca8
// = 0x429cf0, eleven words of 0x80 (opaque). The count cells 8..10 are opaque too.
inline const int32_t* scoreAlpha() {
    static const int32_t a[11] = {128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128};
    return a;
}

inline void scoreCancelAll(ScoreHud& m) {
    cancelSprAttach(&m.attach);
    cancelSprMove(&m.move);
    for (auto& p : m.sp)
        if (p) cancelSprite(&p);
}

// 0x1d6308 initScore. The static RegSprite keeps its ELF initial words (colour
// 0x808080, crop -999/-999, scale 0x1000); only the flags word is zeroed and the
// depth is 0x41. The six digit cells draw getRand(10) << 5 (the original's RNG
// draws, in order, which the odometer overwrites on the first active frame).
inline void scoreInit(ScoreHud& m) {
    static RegSprite sp = {0, 0x41, 0, 0, 0x808080, 0, -999, -999, 0x1000, 0x1000, 0};
    scoreCancelAll(m);
    m.state = 1;
    m.unk78 = 0;
    m.fade = 0;
    m.shown = 0;
    m.attach = entrySprAttachID(-1, 0x26c, 6, 0xb);
    auto* g = grp(m.attach);
    m.move = g ? entrySprMoveSlowdown(&g->base_x, &g->base_y, g->base_x, g->base_y, 0.2f)
               : nullptr;
    int dx = 0;
    for (int i = 0; i < 6; ++i) {
        m.sp[i] = entryFastSprite(nullptr, headBig(0x2c), &sp);
        const int draw = dgf::getRand(10);
        if (m.sp[i]) {
            WI(m.sp[i], 0x28, draw << 5);
            WI(m.sp[i], 0x20, 0x20);
        }
        setSprAttach(m.attach, i, m.sp[i], dx, 0);
        dx += 0x23;
    }
    m.sp[6] = entryFastSprite(nullptr, headBig(0x29), &sp);
    setSprAttach(m.attach, 6, m.sp[6], 0xca, 0x1e);
    m.sp[7] = entryFastSprite(nullptr, headBig(0x2a), &sp);
    if (m.sp[7]) {
        WI(m.sp[7], 0x28, 0xf0);
        WI(m.sp[7], 0x20, 0x18);
    }
    setSprAttach(m.attach, 7, m.sp[7], 0xb8, 8);
    int cx = 0xea;
    for (int i = 8; i <= 10; ++i) {
        m.sp[i] = entryFastSprite(nullptr, headBig(0x2a), &sp);
        if (m.sp[i]) {
            WI(m.sp[i], 0x28, 0xc0);
            WI(m.sp[i], 0x20, 0x18);
        }
        setSprAttach(m.attach, i, m.sp[i], cx, 8);
        cx -= 0x10;
    }
}

// 0x1d64bc inScore: slide in to (420, 6) from the free or fading-out state.
inline void scoreIn(ScoreHud& m) {
    if (m.state != 1 && m.state != 4) return;
    setSprMoveTo(m.move, 0x1a4, 6);
    m.state = 2;
}

// 0x1d64ec outScore: slide out to (620, 6) from the sliding-in or active state.
inline void scoreOut(ScoreHud& m) {
    if (static_cast<unsigned>(m.state - 2) < 2u) {
        setSprMoveTo(m.move, 0x26c, 6);
        m.state = 4;
    }
}

// 0x1d6518 freeScore.
inline void scoreFree(ScoreHud& m) {
    scoreCancelAll(m);
    m.state = 0;
}

// The shared body of procScore's states 2 and 3: the odometer step toward the
// total bonus (steps of 1/10/100/1000 by the remaining gap), the six score digits,
// and the 3-digit chain counter (the chain count, clamped to the cap).
inline void scoreUpdate(ScoreHud& m) {
    if (!m.pScore || !m.pCount) return;
    auto* sub = grpSubs(m.attach);
    if (!sub) return;
    const int target = *m.pScore;
    if (target != m.shown) {
        const int diff = target - m.shown;
        int step;
        if (static_cast<unsigned>(diff + 9) < 0x13u) step = 1;
        else if (static_cast<unsigned>(diff + 99) < 199u) step = 10;
        else if (static_cast<unsigned>(diff + 9999) < 19999u) step = 100;
        else step = 1000;
        if (target < m.shown) step = -step;
        m.shown += step;
    }
    int v = m.shown;
    if (v < 0) v = 0;
    else if (v > m.maxScore) v = m.maxScore;
    // The ones digit (sprite 0) and its sub-position; then the higher digits,
    // each hidden when it and all higher digits are zero.
    const int w0 = scoreNumWidth(v % 10);
    WI(m.sp[0], 0x28, (v % 10) * 0x20);
    WI(m.sp[0], 0x20, 0x20);
    sub[0].dx = 0xaf - w0;
    int x = 0xaf - w0;
    int n = v / 10;                 // the value above digit k (k = 1..5)
    bool hide = false;
    for (int k = 1; k <= 5; ++k) {
        if (n == 0) hide = true;    // nothing above: this digit and the higher ones are blank
        if (hide) {
            WI(m.sp[k], 0x20, 0);
            continue;
        }
        const int d = n % 10;
        WI(m.sp[k], 0x20, 0x20);
        WI(m.sp[k], 0x28, d * 0x20);
        x -= scoreNumWidth(d);
        sub[k].dx = x;
        n /= 10;
    }
    // The chain counter: clamp to the cap, digits by count of digits (0..2).
    int cnt = *m.pCount;
    int idx;
    if (cnt < 0) {
        cnt = 0;
        idx = 0;
    } else {
        if (cnt > m.maxCount) cnt = m.maxCount;
        idx = cnt < 10 ? 0 : (cnt < 100 ? 1 : 2);
    }
    for (int k = 0; k <= idx; ++k) sub[8 + idx - k].dx = 0xca + 0x10 * k;
    WI(m.sp[8], 0x20, 0x18);
    WI(m.sp[8], 0x28, (cnt % 10) * 0x18);
    const int tens = cnt / 10;
    if (tens % 10 == 0 && tens == 0) {
        WI(m.sp[9], 0x20, 0);
        WI(m.sp[10], 0x20, 0);
    } else {
        WI(m.sp[9], 0x20, 0x18);
        WI(m.sp[9], 0x28, (tens % 10) * 0x18);
        const int hund = (tens / 10) % 10;
        if (hund == 0 && tens / 10 == 0) {
            WI(m.sp[10], 0x20, 0);
        } else {
            WI(m.sp[10], 0x20, 0x18);
            WI(m.sp[10], 0x28, hund * 0x18);
        }
    }
}

// 0x1d6550 procScore: the fade clock, the odometer and digits (states 2/3), and
// the per-sprite alpha epilogue.
inline void scoreProc(ScoreHud& m) {
    auto* s = nativeGameSession();
    if (!s) return;
    switch (m.state) {
    case 1:
        if (moveDone(m.move)) m.state = 4;
        [[fallthrough]];
    case 4:
        m.fade -= 8;
        if (m.fade < 0) m.fade = 0;
        break;
    case 2:
        if (moveDone(m.move)) m.state = 3;
        scoreUpdate(m);
        m.fade += 8;
        if (m.fade > 0x80) m.fade = 0x80;
        break;
    case 3:
        scoreUpdate(m);
        m.fade += 8;
        if (m.fade > 0x80) m.fade = 0x80;
        break;
    default:
        break;
    }
    const int master = r128(s->gameSpAnim * m.fade);
    const int32_t* alpha = scoreAlpha();
    for (int i = 0; i < 11; ++i) {
        void* rec = m.sp[i];
        if (!rec) continue;
        setAlphaWords(rec, static_cast<uint32_t>(r128(alpha[i] * master)) << 24);
    }
}

}  // namespace hudsp
}  // namespace dgf
