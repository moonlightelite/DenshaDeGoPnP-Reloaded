// game_result.h - the "Get Credit" result screen of the original (the menu task's sub-proc 15), ported from the original
// binary (Ghidra and Binary Ninja read side by side for every function below).
//
//   0x1f05dc getcredit_play   0x1fc758 initGameResult   0x1fce78 inGameResult   0x1fce98 outGameResult
//   0x1fceb4 procGameResult   0x1fd24c freeGameResult   0x1ef620 MenuTopNeeds (the input block)
//
// MenuInit (0x1ef710) selects the screen: menu_topneeds[0] == 1 (the menu is entered after a run) and menu_topneeds[1] == 1
// -> menu_subProc_real(1, 15) = getcredit_play; [1] != 1 -> sub-proc 16 (gmenuopen_play, no result screen).
// endMapFunc (0x1e7adc) writes the block right before setRsevProc(3) / setMainMapMode(5):
//   [0] 0x6dcb2c  1 = the menu follows a run (0 = first boot, the title)
//   [1] 0x6dcb30  1 = show the result (getcredit_play), 0 = sub-proc 16
//   [2] 0x6dcb34  stations traversed (stationStat+8 + 1 - the route's first station, getStnameToAllSt_Route_direct)
//   [3] 0x6dcb38  the score (game_status+0xc = score_status+4, total_bonus)
//   [4] 0x6dcb3c  the secret flag (checkSecretDiaOpen 0x1c23d4 writes 1 when a hidden diagram opens; every endMapFunc branch
//                 and initGameResult write 0)
//   [5] 0x6dcb40  game_status+0x18 = the retry count (setStartScore 0x1cb6a4 increments it per retry); 0 = no continue used
//   [6] 0x6dcb44  the damage flag: [5] != 0 ? 1 : checkDamage() (0x1cbe08: the sum of the per-category penalty accumulators)
// The "No" answer of the game over (endmode 3) writes {1, 1, stations, score, 0, 1, 1}: the two bonus rows are always 0 there.
//
// The state block is one contiguous region of the original, 0x6e1378..0x6e1478:
//   0x6e1378 resultput (0 off, 1 built, 2 count-up, 4 slide-out)   0x6e137c cnt (the frame counter)   0x6e1380 credit-added flag
//   0x6e1384 stations*1000  0x6e1388 score  0x6e138c no-damage bonus (20000)  0x6e1390 condition bonus (5000)  0x6e1394 total
//   0x6e1398 secret flag  0x6e139c stations   0x6e13a0..0x6e1450 44 sprite slots (row r: digits 0..6 at +0x20*r, the panel at
//   slot 7)   0x6e1440 "Cr" label  0x6e1444/0x6e1448 the two station-count digits  0x6e144c the "station x 1000" label
//   0x6e1450 5 slowdown moves   0x6e1464 5 attach groups (row 0 holds 11 slots, row 4 holds 9, the others 8)
//
// Assets (all through getTxmDatHead): DAT_006dca7c = the FJ menu pack (CD file 0x16 menu_mem_fj.dat): panels 0xe2+row, the "Cr"
// label 0xe7, the station-count label 0xe8, the small digits 0xe9.., the row digits 0xf3.., the secret popup 0xfd / 0xfe;
// DAT_006dca74 = the US menu pack (CD file 0x15): 0x157 (the secret popup's second sprite).
#pragma once

#include "hud_common.h"
#include "../gamelogic/native_ports.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>

namespace dgf {
namespace gameresult {

using hudsp::RI;
using hudsp::RU;
using hudsp::WI;
using hudsp::WU;

// -- seams to the host --------------------------------------------------------------------------------------------------
struct Hooks {
    std::function<void*(int)> fjHead;      // getTxmDatHead(DAT_006dca7c, id): the FJ menu pack (menu_mem_fj.dat)
    std::function<void*(int)> usHead;      // getTxmDatHead(DAT_006dca74, id): the US menu pack (menu_mem_us.dat)
    std::function<void(int)> sePlay;       // SePlay (0x20185c): SE code -> the audio path
};
inline Hooks& hooks() {
    static Hooks h;
    return h;
}

// menuSe (0x20a890): SePlay(2) for id 0, 0x13 for 1, 3 for 2, 7 for 3, 8 for 4, 4 for 5, 0xf for 7, 0xc for 8 and 9; ids 6 and
// above 9 play nothing (the switch default).
inline void menuSe(int id) {
    static const int kSe[10] = {2, 0x13, 3, 7, 8, 4, 0, 0xf, 0xc, 0xc};
    if (id < 0 || id > 9 || kSe[id] == 0) return;
    if (hooks().sePlay) hooks().sePlay(kSe[id]);
}

// -- MenuTopNeeds (0x1ef620 returns &menu_topneeds, 0x6dcb2c) ---------------------------------------------------------------
struct TopNeeds {
    int32_t w[7] = {};
};
inline TopNeeds& topNeeds() {
    static TopNeeds t;
    return t;
}

// endMapFunc (0x1e7adc, Ghidra and Binary Ninja agree) writes the block just before setRsevProc(3) / setMainMapMode(5):
// case 3 (the "No" answer of the game over; the non-clear branch with iVar10 = 1) writes {1, 1, stations, score, 0, 1, 1}.
inline void setTopNeedsNo(int stations, int score) {
    TopNeeds& t = topNeeds();
    t.w[0] = 1; t.w[1] = 1; t.w[2] = stations; t.w[3] = score; t.w[4] = 0; t.w[5] = 1; t.w[6] = 1;
}
// The branch of a run that ends without the "no" answer (iVar10 == 0: the diagram ran to its last station): [5] = game_status+0x18
// (the retries), [6] = [5] != 0 ? 1 : checkDamage(), [4] = 0 (setClearData -> checkSecretDiaOpen then writes 1 when a hidden
// diagram opened, 0x1c23d4: `secret`).
inline void setTopNeedsRunEnd(int stations, int score, int retries, int damage, int secret) {
    TopNeeds& t = topNeeds();
    t.w[0] = 1; t.w[1] = 1; t.w[2] = stations; t.w[3] = score;
    t.w[4] = secret != 0 ? 1 : 0;
    t.w[5] = retries;
    t.w[6] = retries != 0 ? 1 : damage;
}

// -- the state block ---------------------------------------------------------------------------------------------------------
constexpr int kRows = 5;
constexpr int kDigits = 7;
struct State {
    int resultput = 0;                 // 0x6e1378
    int cnt = 0;                       // 0x6e137c
    int flag = 0;                      // 0x6e1380 (1 = the total was credited)
    int award[kRows] = {};             // 0x6e1384..0x6e1394
    int secret = 0;                    // 0x6e1398
    int stations = 0;                  // 0x6e139c
    void* spr[44] = {};                // 0x6e13a0..0x6e144c: row r -> spr[8r + 0..6] digits, spr[8r + 7] panel; 40 = 0xe7, 41, 42, 43
    void* move[kRows] = {};            // 0x6e1450
    void* attach[kRows] = {};          // 0x6e1464
};
inline State& state() {
    static State s;
    return s;
}

// initGameResult()::sp (0x60d7a0, the static _regsprite: flags 0x8000, depth 0x51, colour 0x80808080, pivot -999/-999 = the
// centre, scale 0x1000/0x1000).
inline RegSprite spResult() {
    RegSprite r{};
    r.flags = 0x8000;
    r.field04 = 0x51;
    r.field08 = 0;
    r.field0c = 0;
    r.field10 = static_cast<int32_t>(0x80808080u);
    r.field14 = 0;
    r.cropWidth = -999;
    r.cropHeight = -999;
    r.field20 = 0x1000;
    r.field24 = 0x1000;
    r.field28 = 0;
    return r;
}

inline int headWidth(const void* head) {
    return head ? static_cast<int>(static_cast<const int16_t*>(head)[1]) : 0;   // the short at +2 (0x1fc758: head +2)
}

// "(word & 0xff000000) | colour" on the four colour words, the odd words zeroed (the q8 mask lanes {0xff000000, 0, 0xff000000, 0}
// of 0x1fc758: vand.i64 with 0xff000000 per 64-bit half).
inline void tintZeroOdd(void* r, uint32_t colour) {
    static const uint32_t kOff[4] = {0x30, 0x38, 0x40, 0x48};
    for (uint32_t off : kOff) {
        WU(r, off, (RU(r, off) & 0xff000000u) | colour);
        WU(r, off + 4, 0);
    }
}
// The same colour write that leaves the odd words as they are (the last four sprites of initGameResult, 0x1fc758).
inline void tintKeepOdd(void* r, uint32_t colour) {
    static const uint32_t kOff[4] = {0x30, 0x38, 0x40, 0x48};
    for (uint32_t off : kOff) WU(r, off, (RU(r, off) & 0xff000000u) | colour);
}

inline void* makeSprite(int headId, bool fj, const RegSprite& sp) {
    void* head = fj ? (hooks().fjHead ? hooks().fjHead(headId) : nullptr) : (hooks().usHead ? hooks().usHead(headId) : nullptr);
    if (!head) return nullptr;
    return entrySprite(nullptr, head, &sp);
}

// Free a slot's sprite (cancelSprite 0x1b15cc: record +4 = 0).
inline void cancelSlot(void** slot) {
    cancelSprite(slot);
}

// cancelSprAttach (0x20d914) plus the host-owned sub-entry array of the widened attach group (the port allocates it in
// entrySprAttachID).
inline void cancelAttachGroup(void** slot) {
    if (!slot || !*slot) return;
    auto* g = static_cast<dgf::gfx::SprAttachGroup*>(*slot);
    if (g->sub_ptr) {
        std::free(g->sub_ptr);
        g->sub_ptr = nullptr;
    }
    cancelSprAttach(slot);
}

// -- freeGameResult (0x1fd24c) and the cancel loop at the head of initGameResult (0x1fc758) ---------------------------------------
inline void cancelAll() {
    State& s = state();
    for (int i = 0; i < kRows; ++i) {            // 0x6e1450..0x6e1464: cancelSprMove, then cancelSprAttach(slot + 5 words)
        cancelSprMove(&s.move[i]);
        cancelAttachGroup(&s.attach[i]);
    }
    for (int i = 0; i < 44; ++i) cancelSlot(&s.spr[i]);   // 0x6e13a0..0x6e1450: cancelSprite
}

// freeGameResult (0x1fd24c): the cancels, then resultput = 0 and the counter = 0.
inline void freeGameResult() {
    cancelAll();
    State& s = state();
    s.resultput = 0;
    s.cnt = 0;
}

// -- initGameResult (0x1fc758) ------------------------------------------------------------------------------------------------
// Builds the five rows (an attach group each, sliding in from the right), their panels and seven digit sprites, then the "Cr"
// label and the station-count readout. Reads menu_topneeds. Returns false when a head is missing (headless host).
inline bool initGameResult() {
    State& s = state();
    TopNeeds& tn = topNeeds();
    cancelAll();
    s.stations = tn.w[2];                              // DAT_006e139c = topneeds[2]
    s.secret = tn.w[4];                                // DAT_006e1398 = topneeds[4]
    s.award[0] = s.stations * 1000;                    // DAT_006e1384
    s.award[1] = tn.w[3];                              // DAT_006e1388 = the score
    s.award[2] = tn.w[6] == 0 ? 20000 : 0;             // DAT_006e138c: no damage
    s.award[3] = tn.w[5] == 0 ? 5000 : 0;              // DAT_006e1390: no retry
    s.award[4] = s.award[3] + s.award[1] + s.award[0] + s.award[2];   // DAT_006e1394
    s.resultput = 0;
    s.cnt = 0;
    tn.w[4] = 0;                                       // *(topneeds + 0x10) = 0
    const RegSprite sp = spResult();
    bool ok = true;
    int attachX = 0x352, attachY = 0x8c;               // local_70 / local_6c
    for (int row = 0; row < kRows; ++row) {
        // The attach group: row 0 holds 11 slots, row 4 holds 9, the rest 8 (entrySprAttachID(-1, x, y, n)).
        const int slots = row == 0 ? 0xb : (row == 4 ? 9 : 8);
        void* group = entrySprAttachID(-1, attachX, attachY, slots);
        s.attach[row] = group;
        auto* g = static_cast<dgf::gfx::SprAttachGroup*>(group);
        if (!g) { ok = false; attachX -= 0x28; attachY += 0x32; continue; }
        // entrySprMoveSlowdown(group, group + 4, *group, group[1], 0.2): the target is the start position (the row waits off
        // screen until procGameResult retargets it).
        s.move[row] = entrySprMoveSlowdown(&g->base_x, &g->base_y, g->base_x, g->base_y, 0.2f);   // 0x3e4ccccd
        // The panel (FJ 0xe2 + row), sub-slot 7 at the group origin.
        void* panel = makeSprite(0xe2 + row, true, sp);
        s.spr[row * 8 + 7] = panel;
        if (panel) {
            setSprAttach(group, 7, panel, 0, 0);
            tintZeroOdd(panel, row == 4 ? 0x107884u : 0x706436u);
        } else {
            ok = false;
        }
        // Seven digit sprites (FJ 0xf3), sub-slots 0..6 at x = 300 - 0x12 * j; row 4 is tinted 0x107884, the others 0x706454.
        for (int j = 0; j < kDigits; ++j) {
            void* d = makeSprite(0xf3, true, sp);
            s.spr[row * 8 + j] = d;
            if (!d) { ok = false; continue; }
            setSprAttach(group, j, d, 300 - 0x12 * j, 0);
            tintZeroOdd(d, row == 4 ? 0x107884u : 0x706454u);
        }
        // The digit textures of the award (units first): shown when it is the units digit or the remaining value is non-zero,
        // else the width is 0 (hidden).
        int v = s.award[row];
        for (int j = 0; j < kDigits; ++j) {
            void* d = s.spr[row * 8 + j];
            if (d && (j < 1 || v % 10 != 0 || v != 0)) {
                void* head = hooks().fjHead ? hooks().fjHead(v % 10 + 0xf3) : nullptr;   // getTxmDatHead(FJ, digit + 0xf3)
                if (head) {
                    WU(d, 0x50, spRegisterHandle(head));
                    WI(d, 0x20, headWidth(head));
                }
            } else if (d) {
                WI(d, 0x20, 0);
            }
            v /= 10;
        }
        attachX -= 0x28;
        attachY += 0x32;
    }
    // The "Cr" label (FJ 0xe7) on the last row's group, slot 8 at (0x14c, 0).
    s.spr[40] = makeSprite(0xe7, true, sp);
    if (s.spr[40]) {
        setSprAttach(s.attach[4], 8, s.spr[40], 0x14c, 0);
        tintKeepOdd(s.spr[40], 0x107884u);
    } else {
        ok = false;
    }
    // Row 0's station-count readout: two small digits (FJ 0xe9 + digit) at (0xb9, 0x14) and (0xad, 0x14) and the label 0xe8 at
    // (0xf0, 0x14), slots 8..10 of the first row's group.
    s.spr[41] = makeSprite(0xe9, true, sp);
    if (s.spr[41]) { setSprAttach(s.attach[0], 8, s.spr[41], 0xb9, 0x14); tintKeepOdd(s.spr[41], 0x706454u); } else ok = false;
    s.spr[42] = makeSprite(0xe9, true, sp);
    if (s.spr[42]) { setSprAttach(s.attach[0], 9, s.spr[42], 0xad, 0x14); tintKeepOdd(s.spr[42], 0x706454u); } else ok = false;
    s.spr[43] = makeSprite(0xe8, true, sp);
    if (s.spr[43]) { setSprAttach(s.attach[0], 10, s.spr[43], 0xf0, 0x14); tintKeepOdd(s.spr[43], 0x706454u); } else ok = false;
    const int units = s.stations % 10;
    const int tens = s.stations / 10;
    if (s.spr[41]) {
        void* head = hooks().fjHead ? hooks().fjHead(units + 0xe9) : nullptr;
        if (head) { WU(s.spr[41], 0x50, spRegisterHandle(head)); WI(s.spr[41], 0x20, headWidth(head)); }
    }
    if (s.spr[42]) {
        const int t10 = tens % 10;
        if (t10 == 0 && tens == 0) {
            WI(s.spr[42], 0x20, 0);
        } else {
            void* head = hooks().fjHead ? hooks().fjHead(t10 + 0xe9) : nullptr;
            if (head) { WU(s.spr[42], 0x50, spRegisterHandle(head)); WI(s.spr[42], 0x20, headWidth(head)); }
        }
    }
    s.resultput = 1;
    s.cnt = 0;
    s.flag = 0;
    return ok;
}

// inGameResult (0x1fce78): the count-up starts (from the built state 1 or from the slide-out state 4).
inline void inGameResult() {
    State& s = state();
    if (s.resultput != 1 && s.resultput != 4) return;
    s.resultput = 2;
    s.cnt = 0;
}

// outGameResult (0x1fce98): states 2 and 3 become the slide-out (4).
inline void outGameResult() {
    State& s = state();
    if (static_cast<unsigned>(s.resultput - 2) <= 1u) {
        s.resultput = 4;
        s.cnt = 0;
    }
}

// __resultputin(_resultput*)::p (0x60d7d0): the per-row highlight band, a four-colour box (flags 0x2000 = per-vertex colours,
// depth 0x51). entryFastBox1 copies the 19-word template into the box pool.
struct BandPoly {
    uint32_t w[19];
};
inline BandPoly bandPoly() {
    BandPoly p{};
    p.w[0] = 0x2000;        // 0x60d7d0
    p.w[1] = 0x51;          // 0x60d7d4
    return p;
}

// __secretput(_resultput*)::rsp (0x60d820): flags 0x8000, depth 0x52, colour 0x00808080, pivot -999/-999, scale 0x1000.
inline RegSprite secretRsp() {
    RegSprite r{};
    r.flags = 0x8000;
    r.field04 = 0x52;
    r.field08 = 0;
    r.field0c = 0;
    r.field10 = 0x00808080;
    r.field14 = 0;
    r.cropWidth = -999;
    r.cropHeight = -999;
    r.field20 = 0x1000;
    r.field24 = 0x1000;
    r.field28 = 0;
    return r;
}

// The per-vertex colour words of one one-frame sprite record (the 0x80107884-style fills of 0x1fceb4: even words = the colour,
// odd words = the high word).
inline void fillColour(void* r, uint32_t lo, uint32_t hi) {
    static const uint32_t kOff[4] = {0x30, 0x38, 0x40, 0x48};
    for (uint32_t off : kOff) {
        WU(r, off, lo);
        WU(r, off + 4, hi);
    }
}

// -- procGameResult (0x1fceb4) ----------------------------------------------------------------------------------------------
// Returns 1 on the frame the screen is over (resultput set to 0), else 0.
inline int procGameResult() {
    State& s = state();
    if (s.resultput == 2) {
        // Five rows; row r reveals at cnt = 0x10 * r (the last one at 0x68). t = the row's local time.
        for (int row = 0; row < kRows; ++row) {
            int t = s.cnt - 0x10 * row;
            if (row == 4) t -= 0x28;
            if (t < 0) continue;
            uint32_t colour = row == 4 ? 0xaff8ffu : 0xffeedeu;
            if (t == 0) {
                // setSprMoveTo(move[row], 0xfa - 0x28 * row, 0x8c + 0x32 * row), menuSe(6) (no sound)
                setSprMoveTo(s.move[row], 0xfa - 0x28 * row, 0x8c + 0x32 * row);
                menuSe(6);
            } else if (t == 0x32 && row == 4) {
                // The total is credited once (playerdata += total; menuSe(5) = SePlay(4)).
                if (auto* gs = nativeGameSession()) gs->save.credits += s.award[4];
                menuSe(5);
                s.flag = 1;
            } else if (t > 0x3c) {
                continue;                              // the band is over
            }
            // The highlight band: x 0..599, y 0x91 + 0x32 * row .. 0x9f + 0x32 * row, black at the left, `colour` at the right.
            // procGameResult (0x1fceb4, decompiles and disassembly: `rsb lr, r11, #0x3c; lsl lr, lr, #7; ... / 0x3c`) writes the
            // alpha ((0x3c - t) * 0x80) / 0x3c into the four colour words and stops at t > 0x3b, but the original's frames show
            // the band at full opacity (the right end stays at 250 and the gradient does not change between t = 1 and t = 57)
            // and for 61 frames (t = 0 .. 0x3c; result_orig/Z_dense: a band is on screen at the frame with label cnt 60 and
            // gone at 61). The captured GL draw tables agree (result_orig/gl/B s2_c024, s2_c060, s2_c110: every band draw is a
            // flat2d-mvp quad with vertex alpha min = max = 1.0, rect x 125.7 .. 1152.6, y 248.6 + 85.7 row, 24 px high): the alpha
            // does not reach the screen. The mechanism is not found (the capture agent's note reports a one-picture hold of
            // one-shot ledger entries, which could make the 61st frame a property of the box lifetime and not of `t > 0x3b`;
            // the constant alpha stays unexplained). The host draws what was measured: opaque (alpha 0x80), 61 frames.
            BandPoly p = bandPoly();
            const uint32_t alpha = 0x80u << 24;
            p.w[2] = 0;                                         // x0 (+0x08)
            p.w[3] = 0x91 + 0x32 * row;                         // y0 (+0x0c)
            p.w[4] = alpha;                                     // colour0 (+0x10)
            p.w[5] = 599;                                       // x1 (+0x14)
            p.w[6] = p.w[3];                                    // y1 (+0x18)
            p.w[7] = colour | alpha;                            // colour1 (+0x1c)
            p.w[8] = 0;                                         // x2 (+0x20)
            p.w[9] = 0x9f + 0x32 * row;                         // y2 (+0x24)
            p.w[10] = alpha;                                    // colour2 (+0x28)
            p.w[11] = 599;                                      // x3 (+0x2c)
            p.w[12] = p.w[9];                                   // y3 (+0x30)
            p.w[13] = colour | alpha;                           // colour3 (+0x34)
            entryFastBox1(nullptr, p.w);
        }
        // After the rows: once the total is credited a decide / cancel key (menu key mask 0x60) ends the count-up, else it ends
        // after 0x3e9 frames.
        if (s.flag == 1 && (getMenuKey(0) & 0x60) != 0) {
            s.resultput = 4;
            s.cnt = 0;
            return 0;
        }
        s.cnt += 1;
        if (s.cnt > 0x3e8) {
            s.resultput = 4;
            s.cnt = 0;
        }
        return 0;
    }
    if (s.resultput != 4) return 0;
    // State 4: the rows slide back out to the right, one every eight frames.
    if (s.cnt == 0) setSprMoveTo(s.move[0], 0x352, 0x8c);
    if (s.cnt == 8) setSprMoveTo(s.move[1], 0x32a, 0xbe);
    if (s.cnt == 0x10) setSprMoveTo(s.move[2], 0x302, 0xf0);
    if (s.cnt == 0x18) setSprMoveTo(s.move[3], 0x2da, 0x122);
    if (s.cnt == 0x20) setSprMoveTo(s.move[4], 0x2b2, 0x154);
    const int cnt = s.cnt + 1;
    s.cnt = cnt;
    if (s.secret != 0) {
        // The secret popup (a diagram opened): menuSe(8) on the first frame, the panel 0xfd (FJ) grows from 3.0x to 1.0x over 20
        // frames at (0x136, 200), then from frame 0x1e the 0xfe (FJ) and 0x157 (US) sprites fade in.
        if (cnt == 1) menuSe(8);
        RegSprite rsp = secretRsp();
        int scale = 0x1000;
        if (cnt <= 0x14) {
            const int64_t x = static_cast<int64_t>(cnt << 13);
            scale = 0x3000 - static_cast<int>((x * 0x66666667LL) >> 35);   // smull 0x66666667 then asr #3 on the high word
        }
        rsp.field08 = 0x136;
        rsp.field0c = 200;
        rsp.field20 = scale;
        rsp.field24 = scale;
        void* head = hooks().fjHead ? hooks().fjHead(0xfd) : nullptr;
        if (head) {
            void* r = entrySprite1Ledger(nullptr, head, &rsp);
            if (r) fillColour(r, 0x80107884u, 0);
        }
        if (cnt <= 0x1d) return 0;
        int a = (cnt - 0x1e) * 2;
        if (a > 0x80) a = 0x80;
        rsp.field08 = 200;
        rsp.field0c = 0xe6;
        head = hooks().fjHead ? hooks().fjHead(0xfe) : nullptr;
        if (head) {
            void* r = entryFastSprite1(nullptr, head, &rsp);
            if (r) fillColour(r, 0x706454u | (static_cast<uint32_t>(a) << 24), 0);
        }
        rsp.field08 = 0x78;
        rsp.field0c = 0xe8;
        head = hooks().usHead ? hooks().usHead(0x157) : nullptr;
        if (head) {
            void* r = entryFastSprite1(nullptr, head, &rsp);
            if (r) fillColour(r, 0x808080u | (static_cast<uint32_t>(a) << 24), 0);
        }
        if (cnt <= 0x64) return 0;
        if ((getMenuKey(0) & 0x60) == 0 && cnt <= 0x12c) return 0;
    }
    if (cnt <= 0x50) return 0;
    s.resultput = 0;
    return 1;
}

// -- getcredit_play (0x1f05dc), the sub-proc that owns the screen -----------------------------------------------------------------
// getcredit_play(1) (the sub-proc entry) clears initchk (getcredit_play(int)::initchk, 0x6dcb7c). Every frame getcredit_play(0)
// waits for the menu pack (checkTxmDat(DAT_006dca7c) == 1), builds the screen once (endLoadPut, inCredit, inTitPut(0xb),
// entryExplainMsg(5), entryMenuPadPut(0xb), initGameResult, inGameResult), then runs procGameResult. When that returns 1:
// cancelExplainMsg, freeGameResult, then optiondata+0x48 (autosave) != 1 -> MMenu_Open(menuwk[0]) (the menu the run started
// from opens again), else subprocess 0x11 / saveload_choice(1).
struct PlayHooks {
    std::function<void()> onInit;     // endLoadPut, inCredit, inTitPut(0xb), entryExplainMsg(5), entryMenuPadPut(0xb)
    std::function<void()> onExit;     // cancelExplainMsg
};
inline PlayHooks& playHooks() {
    static PlayHooks h;
    return h;
}
enum class PlayResult { Running = 0, OpenMenu = 1, SaveLoad = 2 };
struct Play {
    bool initchk = false;             // 0x6dcb7c
    bool initFrame = false;           // the frame in which the screen was built (host side effects ran in onInit)
};
inline Play& play() {
    static Play p;
    return p;
}
inline void getCreditPlayEnter() {
    play() = Play{};
}
inline PlayResult getCreditPlay(bool packReady, int autosave) {
    Play& p = play();
    p.initFrame = false;
    if (!p.initchk && packReady) {
        if (playHooks().onInit) playHooks().onInit();
        initGameResult();
        inGameResult();
        p.initchk = true;
        p.initFrame = true;
    }
    if (procGameResult() != 1) return PlayResult::Running;
    if (playHooks().onExit) playHooks().onExit();
    freeGameResult();
    return autosave != 1 ? PlayResult::OpenMenu : PlayResult::SaveLoad;
}

}  // namespace gameresult
}  // namespace dgf
