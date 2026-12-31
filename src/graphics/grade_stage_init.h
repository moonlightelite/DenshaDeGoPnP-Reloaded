// grade_stage_init.h - the grade stage of the station-result walk: initGradeStg (0x1c4318) and procGradeStg (0x1c50c8), ported from the
// original binary. Ghidra and Binary Ninja pseudo-C were read side by side for both; the NEON colour arithmetic of procGradeStg
// and every compare's signedness come from the BN disassembly (0x1c50c8..), where `cmp r5,#0x5a; bhi` / `cmp r10,#0x3c; bhi` are unsigned.
//
// What the screen is (shortReplayMapFunc mode 4 calls initGradeStg when its frame counter equals 0x14; procGradeStg runs every active frame
// after procGameSp, before DispStationInt / procSprMove):
//   * the grade bar __putgradebase(min(frame, 0x14)) (grade_stage.h, entryFastBox1 boxes, one picture each);
//   * eight sprite attach groups that slide in from off screen (0x6d421c..: attach[g], g = 0..7, slowdown moves move[g] at 0x6d41fc.., factor
//     0.2) over a 43-slot sprite pool (0x6d4150..):
//       attach[0] (2 slots)  sprites 0 / 1 = 0xd9 panel + shadow             attach[4] (2) sprites 26 / 27 = 0xda panel + shadow
//       attach[1] (10)       sprites 2..11: 0xd4 panel, 0xc4, 0xc5, 0xc6, 0xd7, 0xd1 (sign), 4 digits (0xc7)   = the stop-time readout
//       attach[2] (6)        sprites 12..17: 0xd5 panel, 0xd1 (sign), 0xc3 (unit label), 3 digits             = the stop position (cm / m)
//       attach[3] (8)        sprites 18..25: 0xd6 panel, 0xd3 (label), 6 digits                                = the score total
//       attach[5..7] (5 each) the three right-hand rows: sprite groups subj[k] = 0x1c / 0x21 / 0x26 (0xeb icon, 0xd2 sign, 3 digits 0xc7)
//     The rows show the 15 per-category penalty sums (gradestg+0x18.. = score+0xc0..) as five pages of three, 0x51 frames apart (column j
//     six frames after column j - 1), then the total of them (page 5, the middle row only).
//   * the gamespman TXM heads (getTxmDatHead(gamespman, id)): the same 2D package as the HUD.
//
// State words (all the original's): gradestg 0x6d40f8 state (0 off, 1 leaving, 3 shown), 0x6d40fc frame counter, 0x6d4100 (zeroed), 0x6d4104 =
// GetStopStationTime() - game_status+0x318 (the stop's lateness in seconds), 0x6d4108 dist_stop_cm (setStopLine), 0x6d410c chain total (sum of the 42
// bonus accumulators), 0x6d4110.. 15 penalty sums, 0x6d414c their floored sum. The state / frame / cm / chain / sums live in GameState (game_loop.h
// gradeStg*, native_ports.h chkGradeStgStay / chkGradeStgExec / exitGradeStg read them); the sprite pools, 0x6d4100 and 0x6d4104 here.
#pragma once

#include "hud_common.h"
#include "grade_stage.h"        // PutGradeBase, RegPoly
#include "grade_stage_proc.h"   // stageInfoResult

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>

namespace dgf {
namespace gradestg {

using hudsp::RI;
using hudsp::RU;
using hudsp::WI;
using hudsp::WU;

constexpr int kGroups = 8;
constexpr int kSprites = 43;

// -- the original's rodata (ELF tables, symbols of the dgf binary) --------------------------------------------------------------
// xy2 0x425e40: the off-screen start of each group (x, y); xy 0x425ef0: where it slides to.
inline constexpr int kXy2[kGroups][2] = {{-394, 287}, {-372, 316}, {-372, 345}, {-372, 374}, {710, 287}, {732, 315}, {732, 344}, {732, 373}};
inline constexpr int kXy[kGroups][2] = {{6, 287}, {28, 316}, {28, 345}, {28, 374}, {310, 287}, {332, 315}, {332, 344}, {332, 373}};
inline constexpr int kAthno[kGroups] = {2, 10, 6, 8, 2, 5, 5, 5};              // initGradeStg()::athno 0x425e80: slots per group
inline constexpr int kStopTimeNoX[4] = {0x79, 0x6a, 0x52, 0x43};               // initGradeStg()::stoptime_no_x 0x425ea0
inline constexpr int kSubj[3] = {0x1c, 0x21, 0x26};                            // subj 0x425eb0: first sprite slot of each right-hand row
inline constexpr int kAth[3] = {5, 6, 7};                                      // ath 0x425ec0: the attach group of each right-hand row
inline constexpr int kAthTbl[kGroups] = {0, 4, 1, 2, 3, 5, 6, 7};              // __stat_show::athtbl 0x425ed0: slide-in order

// -- seams ------------------------------------------------------------------------------------------------------------------------
struct Hooks {
    std::function<void*(int)> head;       // getTxmDatHead(gamespman, id); default: the HUD's package
    std::function<void()> inScore;        // 0x1d64bd
    std::function<void()> inLife;         // 0x1d11c1
    std::function<void()> outScore;       // 0x1d64ed
    std::function<void()> outLife;        // 0x1d11f1
    std::function<void(int)> lifeDamage;  // setLifePointDamage 0x1cbde4 (default: the native port)
};
inline Hooks& hooks() {
    static Hooks h;
    return h;
}
inline void* getHead(int id) { return hooks().head ? hooks().head(id) : hudsp::headMem(id); }

// -- state ------------------------------------------------------------------------------------------------------------------------
struct Pools {
    void* spr[kSprites] = {};     // 0x6d4150..0x6d41fc
    void* move[kGroups] = {};     // 0x6d41fc..0x6d421c
    void* attach[kGroups] = {};   // 0x6d421c..0x6d423c
    int word4100 = 0;             // 0x6d4100
    int stopDiff = 0;             // 0x6d4104
};
inline Pools& pools() {
    static Pools p;
    return p;
}
inline RegPoly& regpoly() {   // __putgradebase(int)::p, 0x6d40ac (a function-local static: it persists between calls)
    static RegPoly p;
    return p;
}

// cancelSprAttach (0x20d914) plus the host-owned sub-entry array of the widened attach group.
inline void cancelGroup(void** slot) {
    if (!slot || !*slot) return;
    auto* g = static_cast<hudsp::SprGroup*>(*slot);
    if (g->sub_ptr) {
        std::free(g->sub_ptr);
        g->sub_ptr = nullptr;
    }
    cancelSprAttach(slot);
}
// The two cancel loops (initGradeStg, procGradeStg state 1 at the last frame, freeGradeStg 0x1c5b08).
inline void cancelPools() {
    Pools& P = pools();
    for (int i = 0; i < kGroups; ++i) {         // 0x6d41fc..0x6d421c: cancelSprMove(move[i]); cancelSprAttach(attach[i])
        cancelSprMove(&P.move[i]);
        cancelGroup(&P.attach[i]);
    }
    for (int i = 0; i < kSprites; ++i) cancelSprite(&P.spr[i]);   // 0x6d4150..0x6d41fc
}

// -- record helpers (the original's raw sprite record words) --------------------------------------------------------------------
inline int headWidthOf(const void* rec) {   // *(short*)(*(rec + 0x50) + 2)
    const uint16_t* h = hudsp::recHead(rec);
    return h ? static_cast<int>(static_cast<int16_t>(h[1])) : 0;
}
inline void setHead(void* rec, int id) {    // *(rec + 0x50) = getTxmDatHead(gamespman, id)
    void* h = getHead(id);
    if (rec && h) WU(rec, 0x50, spRegisterHandle(h));
}
// "(word & 0xff000000) | colour" on the four colour words, the odd words as they are (0x1c4318: the 0x727860 tints).
inline void tintKeepOdd(void* r, uint32_t colour) {
    static const uint32_t kOff[4] = {0x30, 0x38, 0x40, 0x48};
    for (uint32_t off : kOff) WU(r, off, (RU(r, off) & 0xff000000u) | colour);
}
// the same with the colour in the low 32 bits and 0 in the odd words OR-ed in (procGradeStg's vdup / vshr.u64 #0x20: hi lane 0): the odd
// words are unchanged.
inline void colourWords(void* r, uint32_t colour) { tintKeepOdd(r, colour); }
// "(word & 0xffffff) | alpha" on the four colour words, the odd words as they are.
inline void alphaWords(void* r, uint32_t alphaShifted) {
    static const uint32_t kOff[4] = {0x30, 0x38, 0x40, 0x48};
    for (uint32_t off : kOff) WU(r, off, (RU(r, off) & 0xffffffu) | alphaShifted);
}
inline hudsp::SprSub* subsOf(void* group) { return hudsp::grpSubs(group); }
// entryFastBox1 (0x1ac01c) for __putgradebase's boxes: the native immediate-mode box (one picture), not the menu seam of proc_model_menu.h.
inline void boxThunk(void* win, const void* poly) { entryFastBox1(win, const_cast<void*>(poly)); }

// The static `initGradeStg()::sp` (0x5b87a0, .data): flags 0x8000, depth +4 = 0x28, colour +0x10 = 0x80808080, all else 0.
inline RegSprite spInit() {
    RegSprite r{};
    r.flags = 0x8000;
    r.field04 = 0x28;
    r.field10 = static_cast<int32_t>(0x80808080u);
    return r;
}

// getJudgeTimeColor (0x1c6410, Ghidra and BN agree) with the stop-station branch (getStationStop(...) == 1: the grade stage only runs at a stop):
//   profile = DiaStatus+0x20, tier = DiaStatus+0x14; late onset (judgeTbl +0x118 + tier * 4 = {15, 15, 10, 10, 6}):
//   t >= onset -> 2; band = arrival_time_grade_band[tier][0] ({10, 10, 8, 8, 5}); t > band -> 1; t >= -band -> 0; else 3.
// (The HUD clock's native getJudgeTimeColor (native_ports.h, scoring.h judgeTimeColorBand) has the same bands since a45d7850: late onset, then the
// arrival band of the next stop or the station band of a passed one. This copy is the stop-station branch only.)
inline int judgeTimeColor(int t, int tier) {
    static const int kLateOnset[5] = {15, 15, 10, 10, 6};   // judgeTbl 0x426078 (profile 0) and 0x426254 (profile 1): identical
    static const int kBand[5] = {10, 10, 8, 8, 5};          // 0x426014 + tier * 0x14 (profile 0), 0x4261f0 (profile 1): identical
    if (tier < 0 || tier > 4) tier = 0;
    if (t >= kLateOnset[tier]) return 2;
    const int band = kBand[tier];
    if (t > band) return 1;
    if (t >= -band) return 0;
    return 3;
}

}  // namespace gradestg

// -- initGradeStg (0x1c4318) ---------------------------------------------------------------------------------------------------------
inline void initGradeStg() {
    using namespace gradestg;
    GameState* s = nativeGameSession();
    if (!s) return;
    Pools& P = pools();
    cancelPools();
    s->gradeStgFrame = 0;                      // 0x6d40fc
    P.word4100 = 0;                            // 0x6d4100
    s->gradeStgState = 3;                      // gradestg
    P.stopDiff = GetStopStationTime() - s->scheduledTime;   // 0x6d4104 = GetStopStationTime() - game_status+0x318 (data_6d3610)
    stageInfoResult(s->stationIndex > 0 ? s->stationIndex - 1 : 0);   // the host's served-stops counter was advanced at the arrival: this leg's ordinal
    // The eight attach groups and their slowdown moves (factor 0.2, target = the start).
    for (int g = 0; g < kGroups; ++g) {
        void* grp = entrySprAttachID(-1, kXy2[g][0], kXy2[g][1], kAthno[g]);
        P.attach[g] = grp;
        auto* a = static_cast<hudsp::SprGroup*>(grp);
        P.move[g] = a ? entrySprMoveSlowdown(&a->base_x, &a->base_y, a->base_x, a->base_y, 0.2f) : nullptr;   // 0x3e4ccccd
    }
    RegSprite sp = spInit();
    auto mk = [&](int id) -> void* {
        void* h = getHead(id);
        return h ? entryFastSprite(nullptr, h, &sp) : nullptr;
    };
    auto put = [&](int slotIdx, void* group, int sub, void* spr, int dx, int dy) {
        P.spr[slotIdx] = spr;
        if (spr) setSprAttach(group, sub, spr, dx, dy);
    };
    // attach[0]: the panel 0xd9 (0x80c0c0c0, depth 0x28) and its shadow (0x60101010, depth 0x29, offset 2, 2)
    sp.field10 = static_cast<int32_t>(0x80c0c0c0u); sp.field14 = 0; sp.field04 = 0x28;
    put(0, P.attach[0], 0, mk(0xd9), 0, 0);
    sp.field10 = 0x60101010; sp.field14 = 0; sp.field04 = 0x29;
    put(1, P.attach[0], 1, mk(0xd9), 2, 2);
    // attach[4]: 0xda panel and shadow, stored at pool slots 26 / 27 (0x6d41b8 / 0x6d41bc)
    sp.field10 = static_cast<int32_t>(0x80c0c0c0u); sp.field14 = 0; sp.field04 = 0x28;
    put(26, P.attach[4], 0, mk(0xda), 0, 0);
    sp.field04 = 0x29; sp.field14 = 0; sp.field10 = 0x60101010;
    put(27, P.attach[4], 1, mk(0xda), 2, 2);
    // attach[1]: the stop-time readout
    sp.field10 = static_cast<int32_t>(0x80707070u); sp.field14 = 0; sp.field04 = 0x28;
    put(2, P.attach[1], 0, mk(0xd4), 0, 0);
    put(3, P.attach[1], 1, mk(0xc4), 0x64, 0);
    if (P.spr[3]) tintKeepOdd(P.spr[3], 0x727860u);
    put(4, P.attach[1], 2, mk(0xc5), 0x8b, 0);
    put(5, P.attach[1], 3, mk(0xc6), 0xbe, 0);
    put(6, P.attach[1], 4, mk(0xd7), 0x93, 0);
    put(7, P.attach[1], 5, mk(0xd1), 0x37, 0);
    if (P.spr[7]) tintKeepOdd(P.spr[7], 0x727860u);
    for (int k = 0; k < 4; ++k) {
        put(8 + k, P.attach[1], 6 + k, mk(0xc7), kStopTimeNoX[k], 0);
        if (P.spr[8 + k]) tintKeepOdd(P.spr[8 + k], 0x727860u);
    }
    // attach[2]: the stop position
    sp.field10 = static_cast<int32_t>(0x80707070u); sp.field14 = 0;
    put(12, P.attach[2], 0, mk(0xd5), 0, 0);
    put(13, P.attach[2], 1, mk(0xd1), 0x37, 1);
    if (P.spr[13]) tintKeepOdd(P.spr[13], 0x727860u);
    put(14, P.attach[2], 2, mk(0xc3), 0x74, 4);
    if (P.spr[14]) {
        WI(P.spr[14], 0x28, 0xd);
        WI(P.spr[14], 0x20, 0x12);
    }
    for (int k = 0; k < 3; ++k) {
        put(15 + k, P.attach[2], 3 + k, mk(0xc7), 0x61 - 0xf * k, 1);
        if (P.spr[15 + k]) tintKeepOdd(P.spr[15 + k], 0x727860u);
    }
    // attach[3]: the score total
    sp.field10 = static_cast<int32_t>(0x80707070u); sp.field14 = 0;
    put(18, P.attach[3], 0, mk(0xd6), 0, 0);
    put(19, P.attach[3], 1, mk(0xd3), 0xa6, 4);
    for (int k = 0; k < 6; ++k) {
        put(20 + k, P.attach[3], 2 + k, mk(0xc7), 0x94 - 0xf * k, 1);
        if (P.spr[20 + k]) tintKeepOdd(P.spr[20 + k], 0x727860u);
    }
    // the three right-hand rows: icon (0x606060), sign and three digits (0x2a6ea0, alpha 0: hidden until procGradeStg fades them in)
    for (int k = 0; k < 3; ++k) {
        const int sj = kSubj[k];
        sp.field14 = 0;
        sp.field10 = 0x606060;
        put(sj, P.attach[kAth[k]], 0, mk(0xeb), 0, 0);
        sp.field14 = 0;
        sp.field10 = 0x2a6ea0;
        put(sj + 1, P.attach[kAth[k]], 1, mk(0xd2), 0xc3, 2);
        for (int m = 0; m < 3; ++m) put(sj + 2 + m, P.attach[kAth[k]], 2 + m, mk(0xc7), 0xfc - 0xf * m, 2);
    }
    // -- the numbers ------------------------------------------------------------------------------------------------------------------
    // the score total (attach[3]): |chain_total| clamped to 999999, its digits right-aligned
    int n = s->gradeStgChainTotal;
    if (n < 0) n = -n;
    if (n >= 999999) n = 999999;
    int labelX, base;
    if (n < 10) { labelX = 0x55; base = -0x2c; }
    else if (n < 100) { labelX = 0x64; base = -0x1d; }
    else if (n < 1000) { labelX = 0x73; base = -0xe; }
    else if (n < 10000) { labelX = 0x82; base = 1; }
    else if (n < 100000) { labelX = 0x91; base = 0x10; }
    else { labelX = 0x9f; base = 0x1e; }
    if (hudsp::SprSub* sub = subsOf(P.attach[3])) {
        sub[1].dx = labelX;           // +0x14
        sub[3].dx = base + 0x60;      // +0x34
        sub[2].dx = base + 0x6f;      // +0x24
        sub[7].dx = base + 0x24;      // +0x74
        sub[6].dx = base + 0x33;      // +0x64
        sub[5].dx = base + 0x42;      // +0x54
        sub[4].dx = base + 0x51;      // +0x44
    }
    {
        int v = n;
        for (int d = 0; d < 6; ++d) {
            void* r = P.spr[20 + d];
            if (!r) { v /= 10; continue; }
            if (d == 0 || v != 0) {
                WI(r, 0x20, headWidthOf(r));
                setHead(r, v % 10 + 0xc7);
            } else {
                WI(r, 0x20, 0);
            }
            v /= 10;
        }
    }
    // the stop position (attach[2]): |dist_stop_cm| clamped to 99999; from 1000 on the unit label shows the metre glyph (u offset 0xd, width 0x12)
    const int cm = s->gradeStgDistStopCm;
    int a = cm < 0 ? -cm : cm;
    if (a >= 0x1869f) a = 0x1869f;
    void* unit = P.spr[14];
    if (a >= 0x3e8) {
        if (unit) { WI(unit, 0x28, 0xd); WI(unit, 0x20, 0x12); }
        a /= 100;
    } else if (unit) {
        WI(unit, 0x28, 0);
        WI(unit, 0x20, headWidthOf(unit));
    }
    if (void* sign = P.spr[13]) {
        if (cm != 0) {
            WI(sign, 0x20, headWidthOf(sign));
            setHead(sign, cm < 0 ? 0xd2 : 0xd1);
        } else {
            WI(sign, 0x20, 0);
        }
    }
    {
        int v = a;
        for (int d = 0; d < 3; ++d) {
            void* r = P.spr[15 + d];
            if (!r) { v /= 10; continue; }
            if (d == 0 || v != 0) {
                WI(r, 0x20, headWidthOf(r));
                setHead(r, v % 10 + 0xc7);
            } else {
                WI(r, 0x20, 0);
            }
            v /= 10;
        }
    }
    {
        int p2, p3, p4, p5;
        if (a < 10) { p2 = 0x56; p3 = 0x43; p4 = 0x34; p5 = 0x25; }
        else if (a < 100) { p2 = 0x65; p3 = 0x52; p4 = 0x43; p5 = 0x34; }
        else { p2 = 0x74; p3 = 0x61; p4 = 0x52; p5 = 0x43; }
        if (hudsp::SprSub* sub = subsOf(P.attach[2])) {
            sub[2].dx = p2;   // +0x24
            sub[3].dx = p3;   // +0x34
            sub[4].dx = p4;   // +0x44
            sub[5].dx = p5;   // +0x54
        }
    }
    // the stop time (attach[1]): seconds -> MMSS decimal (s + s / 60 * 40), the colour sprites of getJudgeTimeColor
    const int diff = P.stopDiff;
    int mmss = diff < 0 ? -diff : diff;
    mmss = mmss + (mmss / 0x3c) * 0x28;
    const int color = judgeTimeColor(diff, s->diaDiffTier);
    if (color != 0) {
        const int sgn = color == 3 ? 0xd7 : 0xd8;
        if (void* r = P.spr[4]) WI(r, 0x20, headWidthOf(r));
        if (void* r = P.spr[5]) WI(r, 0x20, headWidthOf(r));
        if (void* r = P.spr[6]) {
            WI(r, 0x20, headWidthOf(r));
            setHead(r, sgn);
        }
    } else {
        for (int i = 4; i <= 6; ++i)
            if (void* r = P.spr[i]) WI(r, 0x20, 0);
    }
    if (void* r = P.spr[7]) {
        if (diff != 0) {
            setHead(r, diff > 0 ? 0xd1 : 0xd2);
            WI(r, 0x20, headWidthOf(r));
        } else {
            WI(r, 0x20, 0);
        }
    }
    for (int d = 0; d < 4; ++d) {            // the four digits: units first; from 9960 (0x26e8) on every digit is the 0xd2 glyph
        void* r = P.spr[8 + d];
        int id = 0xd2;
        if (mmss < 0x26e8) {
            id = mmss % 10 + 0xc7;
            mmss /= 10;
        }
        if (r) setHead(r, id);
    }
}

// -- procGradeStg (0x1c50c8) ---------------------------------------------------------------------------------------------------------
inline void procGradeStg() {
    using namespace gradestg;
    GameState* s = nativeGameSession();
    if (!s) return;
    Pools& P = pools();
    auto setMoveTarget = [](void* mv, int x, int y) {   // *(mv + 0x24) = x; *(mv + 0x28) = y; *(mv + 0x34) = 0
        if (!mv) return;
        auto* e = static_cast<SprMoveEntry*>(mv);
        e->tgtX = x;
        e->tgtY = y;
        e->done = 0;
    };
    if (s->gradeStgState == 1) {
        if (s->gradeStgFrame == 0x1c) {
            // the exit: the HUD's score and life slide out, the eight groups slide back to the start (xy2)
            if (hooks().outScore) hooks().outScore(); else outScore();
            if (hooks().outLife) hooks().outLife(); else outLife();
            for (int g = 0; g < kGroups; ++g) setMoveTarget(P.move[g], kXy2[g][0], kXy2[g][1]);
        }
        int f = s->gradeStgFrame;
        if (f >= 0x14) f = 0x14;
        PutGradeBase(f, regpoly(), &boxThunk);
        s->gradeStgFrame = s->gradeStgFrame - 1;
        if (s->gradeStgFrame != 0) return;
        cancelPools();
        s->gradeStgState = 0;
        s->gradeStgFrame = 0;
        return;
    }
    if (s->gradeStgState != 3) return;
    // the key (bit 5 of denkeyP[0] / denkeyP[1]): the counter runs three at a time once it is a multiple of 3
    if (s->resultSkipHeld) {
        s->gradeStgFrame += (s->gradeStgFrame % 3 == 0) ? 3 : 1;
    } else {
        s->gradeStgFrame += 1;
    }
    const int frame = s->gradeStgFrame;
    PutGradeBase(frame >= 0x14 ? 0x14 : frame, regpoly(), &boxThunk);
    if (frame < 0x14) return;
    const int t = frame - 0x15;
    if (t % 9 == 0) {
        bool slide;
        if (static_cast<unsigned>(frame - 0xd) < 0x11u) {
            if (hooks().inScore) hooks().inScore(); else inScore();
            if (hooks().inLife) hooks().inLife(); else inLife();
            slide = true;
        } else {
            slide = !(t > 0x47);
        }
        if (slide) {
            const int g = kAthTbl[t / 9];
            setMoveTarget(P.move[g], kXy[g][0], kXy[g][1]);
        }
    }
    // the fifteen penalty sums, row-major (page i, column j)
    const int sums[15] = {s->gradeStgSubjC0, s->gradeStgSubjC4, s->gradeStgSubjC8, s->gradeStgSubjCc, s->gradeStgSubjD0,
                          s->gradeStgSubjD4, s->gradeStgSubjD8, s->gradeStgSubjDc, s->gradeStgSubjE0, s->gradeStgSubjE4,
                          s->gradeStgSubjE8, s->gradeStgSubjEc, s->gradeStgSubjF0, s->gradeStgSubjF4, s->gradeStgSubjF8};
    int fadeBase = (frame - 0x33) * 0x40;     // local_44
    int alphaBase = t * 0x80;                 // local_40
    int tI = t;                               // local_54 (compared as unsigned)
    for (int i = 0; i < 6; ++i) {
        if (static_cast<unsigned>(tI) <= 0x5au) {
            if (i == 5) {
                // the last page: the manner-penalty total in the middle row (group subj[1]), at the page's frame 0 the digits are set up
                if (tI == 0) {
                    void* icon = P.spr[kSubj[1]];            // 0x6d41d4
                    if (icon) setHead(icon, 0xea);
                    void* sign = P.spr[kSubj[1] + 1];        // 0x6d41d8
                    if (s->gradeStgMannerPenaltyTotal != 0) {
                        if (sign) {
                            WI(sign, 0x20, headWidthOf(sign));
                            setHead(sign, 0xd2);
                        }
                    } else if (sign) {
                        WI(sign, 0x20, 0);
                    }
                    int v = s->gradeStgMannerPenaltyTotal;
                    if (v < 0) v = -v;
                    if (v >= 0x3e7) v = 999;
                    const int adj = v <= 9 ? -0xf : (v > 0x63 ? 0xf : 0);
                    if (hudsp::SprSub* sub = subsOf(P.attach[6])) {
                        sub[2].dx = adj + 0xde;
                        sub[3].dx = adj + 0xcf;
                        sub[4].dx = adj + 0xc0;
                    }
                    for (int j = 0; j < 3; ++j) {
                        void* r = P.spr[kSubj[1] + 2 + j];     // 0x6d41dc ..
                        const int dgt = v % 10;
                        if (r) {
                            if (j <= 0 || dgt != 0 || v != 0) {
                                WI(r, 0x20, headWidthOf(r));
                                setHead(r, dgt + 0xc7);
                            } else {
                                WI(r, 0x20, v);                // v == 0 here: the width goes to 0
                            }
                        }
                        v /= 10;
                    }
                    if (s->diaStatus20 == 1) {                 // getDiaStatus()+0x20 (data_6d3650) == 1
                        if (hooks().lifeDamage) hooks().lifeDamage(s->gradeStgMannerPenaltyTotal);
                        else setLifePointDamage(s->gradeStgMannerPenaltyTotal);
                    }
                }
                const uint32_t alpha = static_cast<uint32_t>((tI << 7) / 0x5a) << 24;
                for (int k = 0; k < 5; ++k) {                  // pool[28 + k] hidden, [33 + k] faded in, [38 + k] hidden
                    if (void* r0 = P.spr[kSubj[0] + k]) alphaWords(r0, 0);
                    if (void* r1 = P.spr[kSubj[1] + k]) alphaWords(r1, alpha);
                    if (void* r2 = P.spr[kSubj[2] + k]) alphaWords(r2, 0);
                }
                return;
            }
            int r8 = fadeBase;
            int r10 = tI;
            int r11 = alphaBase;
            for (int j = 0; j < 3; ++j) {
                if (static_cast<unsigned>(r10) <= 0x3cu) {
                    const int sj = kSubj[j];
                    if (r10 == 0) {
                        // the page starts: icon 0xdb + 3 i + j, the sign / digits of the sum, the row slides in from its start
                        void* icon = P.spr[sj];
                        if (icon) setHead(icon, 3 * i + j + 0xdb);
                        const int val = sums[3 * i + j];
                        void* sign = P.spr[sj + 1];
                        if (val != 0) {
                            if (sign) {
                                WI(sign, 0x20, headWidthOf(sign));
                                setHead(sign, 0xd2);
                            }
                        } else if (sign) {
                            WI(sign, 0x20, r10);               // r10 == 0
                        }
                        int v = val < 0 ? -val : val;
                        if (v >= 0x3e7) v = 999;
                        const int adj = v <= 9 ? -0xf : (v > 0x63 ? 0xf : 0);
                        if (hudsp::SprSub* sub = subsOf(P.attach[kAth[j]])) {
                            sub[2].dx = adj + 0xde;
                            sub[3].dx = adj + 0xcf;
                            sub[4].dx = adj + 0xc0;
                        }
                        for (int k = 0; k < 3; ++k) {
                            void* r = P.spr[sj + 2 + k];
                            const int dgt = v % 10;
                            if (r) {
                                if (k <= 0 || dgt != 0 || v != 0) {
                                    WI(r, 0x20, headWidthOf(r));
                                    setHead(r, dgt + 0xc7);
                                } else {
                                    WI(r, 0x20, v);
                                }
                            }
                            v /= 10;
                        }
                        const int ag = kAth[j];
                        if (void* mv = P.move[ag]) {
                            auto* e = static_cast<SprMoveEntry*>(mv);
                            e->curX = static_cast<float>(kXy2[ag][0]);   // *puVar11 = float(xy2[ag].x)
                            e->tgtX = kXy[ag][0];                        // puVar11[9]
                            e->done = 0;                                 // puVar11[0xd]
                        }
                        // falls through to the alpha write of the ramp below, with the alpha 0 of frame 0
                        const uint32_t alpha0 = static_cast<uint32_t>(r11 / 0x1e) << 24;
                        for (int k = 0; k < 5; ++k)
                            if (void* r = P.spr[sj + k]) alphaWords(r, alpha0);
                    } else if (r10 > 0x1e) {
                        // the colour fade: grey c on the icon, the orange c on the sign and the digits (c = 0xc0 - (t - 0x1e) * 0x40 / 0x1e)
                        const int c = 0xc0 - r8 / 0x1e;
                        const uint32_t grey = static_cast<uint32_t>(c) * 0x10000u | static_cast<uint32_t>(c) * 0x100u | static_cast<uint32_t>(c);
                        const uint32_t orange = static_cast<uint32_t>((c * 0x79) >> 7) | (static_cast<uint32_t>(c >> 2) << 16) |
                                                (static_cast<uint32_t>((c * 0x55) >> 7) << 8);
                        if (void* r = P.spr[sj]) colourWords(r, grey);
                        for (int k = 1; k < 5; ++k)
                            if (void* r = P.spr[sj + k]) colourWords(r, orange);
                    } else {
                        // the alpha ramp: (t * 0x80 / 0x1e) << 24 on the five sprites
                        const uint32_t alpha = static_cast<uint32_t>(r11 / 0x1e) << 24;
                        for (int k = 0; k < 5; ++k)
                            if (void* r = P.spr[sj + k]) alphaWords(r, alpha);
                    }
                }
                r10 -= 6;
                r8 -= 0x180;
                r11 -= 0x300;
            }
        }
        tI -= 0x51;
        fadeBase -= 0x1440;
        alphaBase -= 0x2880;
    }
}

}  // namespace dgf
