// hud_ststart.h - the station start sign of the original HUD: the dark bands that slide in from both sides at the first movement of
// every leg, with the title sprite, the station name and the passenger-load rate counting up (ProcStationStart, procGameSp 0x1d1be0 calls
// it after procTeitsuTeisoku). Ported from the original binary (Ghidra + Binary Ninja, read side by side):
//
//   0x1d91ac EntryDispStartStation   0x1d9258 ProcStationStart     0x1d8918 InProc_StationStart   0x1d8cf8 OutProc_StationStart
//   0x1d8630 DispStationName (with the RateDisp digit cells)
//
// StStartMode (GameState::stStartMode): -1 idle, 0 InProc (250 frames, DispCnt = GameState::stationStartDispCnt), 1 OutProc (25 frames,
// OutProc's DispCnt = GameState::stationStartOutCnt), then -1 again. EntryDispStartStation (native_ports.h) arms mode 0 on the first frame a
// non-lecture run moves (speed != 0) and EntryDispStartStation(-1) at every leg's startMapFunc(-1) re-arms it, so the sign shows at every
// departure.
//
// Data (ELF): stinf @0x42a270 (4 rows of 6 words: title txm, other txm, 3 positions, band reach), RateDisp::RateRGB @0x42a2d0 (3 x {R,G,B}),
// the rsp statics DispTitle_station @0x5bfd08, DispStationName @0x5bfca0, RateDisp @0x5bfcd8 (initial words below).
#pragma once

#include "hud_common.h"
#include "hud_navi.h"   // NaviLinePoly (the 0x4c-byte regpoly)

#include <cstdint>

namespace dgf {
namespace hudsp {

struct StStartRow {
    int32_t txm;      // +0x00: the title texture (gamespman id)
    int32_t txmAlt;   // +0x04: DispStationName's sprite of a StStartType != 0 sign
    int32_t a;        // +0x08: the title's resting x (InProc) / its reach
    int32_t b;        // +0x0c: the station name's resting x
    int32_t c;        // +0x10: the title's start offset
    int32_t d;        // +0x14: the lower bands' reach
};
// stinf @0x42a270
inline const StStartRow& stinfRow(int type) {
    static const StStartRow t[4] = {{0xfe, 0, 0xcc, 0xbd, 0xc0, 0x99},
                                    {0xfa, 0xfb, 0xc8, 0x94, 0xc8, 0x82},
                                    {0xfa, 0xfc, 0xc8, 0x94, 0xc8, 0x96},
                                    {0xfa, 0xfd, 0xc8, 0x94, 0xc8, 0xbe}};
    return t[type < 0 ? 0 : (type > 3 ? 3 : type)];
}

// the rsp statics: {flags, prio, x, y, colour, hi, 0, 0, scale, scale, 0}
inline RegSprite ssRsp(uint32_t colour) {
    return RegSprite{0x8000u, 0x37, 200, 100, static_cast<int32_t>(colour), 0, 0, 0, 0x1000, 0x1000, 0};
}

// One band: a flat quad (flags 0x1000, sortPoly's 4-vertex path) with the colour 0x46141414 on every corner; depth = prio.
inline void ssBand(int prio, int x0, int y0, int x1, int y1, int x2, int y2, int x3, int y3) {
    NaviLinePoly p = {};
    const uint32_t col = 0x46141414u;
    p.w[0] = 0x1000u;
    p.w[1] = static_cast<uint32_t>(prio);
    p.w[2] = static_cast<uint32_t>(x0);  p.w[3] = static_cast<uint32_t>(y0);  p.w[4] = col;
    p.w[5] = static_cast<uint32_t>(x1);  p.w[6] = static_cast<uint32_t>(y1);  p.w[7] = col;
    p.w[8] = static_cast<uint32_t>(x2);  p.w[9] = static_cast<uint32_t>(y2);  p.w[10] = col;
    p.w[11] = static_cast<uint32_t>(x3); p.w[12] = static_cast<uint32_t>(y3); p.w[13] = col;
    entryFastBox1(nullptr, &p);
}

// the schedule row of the station the train stands at (stationStatus + 8)
inline int ssStationKey(const GameState& st) {
    if (st.runStopKeys.empty()) return 0;
    int i = st.stationIndex;
    if (i < 0) i = 0;
    if (i >= static_cast<int>(st.runStopKeys.size())) i = static_cast<int>(st.runStopKeys.size()) - 1;
    return st.runStopKeys[static_cast<size_t>(i)];
}
inline int ssStationRate(const GameState& st) {   // schedule[stationStatus + 8].rate_display_value_0c
    if (st.runStopRate.empty()) return 0;
    int i = st.stationIndex;
    if (i < 0) i = 0;
    if (i >= static_cast<int>(st.runStopRate.size())) i = static_cast<int>(st.runStopRate.size()) - 1;
    return st.runStopRate[static_cast<size_t>(i)];
}

// RateDisp::RateRGB @0x42a2d0: the colour band of the load (< 0x33, < 0x51, above)
inline void ssRateColour(int idx, uint32_t& r, uint32_t& g, uint32_t& b) {
    static const uint32_t t[3][3] = {{0x56, 0x7e, 0x7e}, {0x80, 0x80, 0x4c}, {0x80, 0x4b, 0x4b}};
    idx = idx < 0 ? 0 : (idx > 2 ? 2 : idx);
    r = t[idx][0]; g = t[idx][1]; b = t[idx][2];
}

// 0x1d8630 DispStationName(x, y, dispCnt)
inline void ssDispStationName(GameState& st, int x, int y, int dispCnt) {
    if (st.stStartType != 0) {   // a sign of another type shows its picture instead of the station
        RegSprite r = ssRsp(0x80808080u);
        r.field08 = x; r.field0c = y;
        entryFastSprite1(nullptr, headMem(stinfRow(st.stStartType).txmAlt), &r);
        return;
    }
    RegSprite name = ssRsp(0x80808080u);
    name.field08 = x; name.field0c = y;
    entryFastSprite1(nullptr, headMem(dgf::getStationTxmNo(st.timeZonePolicy04, ssStationKey(st), 1)), &name);
    // the rate: 0 while the sign opens, random digits (getRand(1000)) while the load counts up, then the schedule row's rate
    int rate, idx;
    if (dispCnt < 0x51 && st.stStartMode != 1) {
        idx = 0;
        if (dispCnt < 0x1f) rate = 0;
        else rate = getRand(1000);
    } else {
        rate = ssStationRate(st);
        idx = rate < 0x33 ? 0 : (rate < 0x51 ? 1 : 2);
    }
    uint32_t cr, cg, cb;
    ssRateColour(idx, cr, cg, cb);
    RegSprite r = ssRsp(0);
    r.field08 = x + 0x6f; r.field0c = y + 2;
    r.field10 = static_cast<int32_t>(0x80000000u | (cb << 16) | (cg << 8) | cr);
    r.field14 = 0;
    entryFastSprite1(nullptr, headMem(0x109), &r);   // the load label
    r.field08 += 0x3c;
    const int hund = rate / 100, tens = (rate % 100) / 10, ones = (rate % 100) % 10;
    for (int i = 0; i < 4; ++i) {
        if (i == 3) { entryFastSprite1(nullptr, headMem(0x10a), &r); }      // the percent sign
        else if (i == 0) { if (hund != 0) entryFastSprite1(nullptr, headMem(hund + 0xff), &r); }
        else if (i == 1) {
            // the tens digit: shown when non-zero, and as a 0 below a hundreds digit (rate + 99 > 198, i.e. rate >= 100)
            if (tens != 0 || rate + 99 > 0xc6) entryFastSprite1(nullptr, headMem(tens + 0xff), &r);
        } else { entryFastSprite1(nullptr, headMem(ones + 0xff), &r); }     // the ones digit, always
        r.field08 += 0x10;
    }
}

// 0x1d8918 InProc_StationStart(1)
inline void ssInProc(GameState& st) {
    int& disp = st.stationStartDispCnt;
    const StStartRow& row = stinfRow(st.stStartType);
    // the upper bands slide in over the first ten frames
    {
        const int n = disp > 9 ? 10 : disp;
        const int a = (n * 0x223) / 10;
        ssBand(0x41, -0x4b, 0x86, a - 0x4c, 0x86, -0x4b, 0xb7, a - 0x7e, 0xb7);
        ssBand(0x42, -0x4b, 0x8c, a - 0x46, 0x8c, -0x4b, 0xbd, a - 0x78, 0xbd);
        const int b = -((n * 0x106) / 10);
        ssBand(0x43, b + 0x2ee, 0x86, 0x2ed, 0x86, b + 0x2bc, 0xb7, 0x2ed, 0xb7);
        ssBand(0x44, b + 0x2f4, 0x8c, 0x2ed, 0x8c, b + 0x2c2, 0xbd, 0x2ed, 0xbd);
    }
    if (disp > 10) {
        int n = disp - 10;
        if (n > 9) n = 10;
        const int a = ((row.d + 0x4b) * n) / 10;
        ssBand(0x41, -0x4b, 0xc2, a - 0x4c, 0xc2, -0x4b, 0xe1, a - 0x6a, 0xe1);
        ssBand(0x42, -0x4b, 0xc8, a - 0x46, 0xc8, -0x4b, 0xe7, a - 0x64, 0xe7);
        const int b = -(((0x2de - row.d) * n) / 10);
        ssBand(0x43, b + 0x2ee, 0xc2, 0x2ed, 0xc2, b + 0x2d0, 0xe1, 0x2ed, 0xe1);
        ssBand(0x44, b + 0x2f4, 0xc8, 0x2ed, 0xc8, b + 0x2d6, 0xe7, 0x2ed, 0xe7);
        if (disp > 0xe) {
            const int m = disp < 0x1a ? disp - 0xf : 10;
            const int x = (m * (row.a + row.c)) / 10 - row.c;
            void* head = headMem(row.txm);
            RegSprite t = ssRsp(0x80808080u);
            t.field08 = x; t.field0c = 0x8e; t.field04 = 0x37;
            entryFastSprite1(nullptr, head, &t);
            t.field04 = 0x38; t.field0c = 0x91; t.field08 = x + 3; t.field10 = static_cast<int32_t>(0x32808080u); t.field14 = 0;
            entryFastSprite1(nullptr, head, &t);
            if (disp > 0x13) {
                const int k = disp < 0x1f ? disp - 0x14 : 10;
                ssDispStationName(st, 0x2ee - (k * (0x2ee - row.b)) / 10, st.dMesOffset + 199, disp);
            }
        }
    }
    const int last = st.stStartType == 3 ? 0x190 : 0xfa;
    if (disp < last) ++disp;
    else st.stStartMode = 1;   // DispBonusInfo::rsp + 0x60 (StStartMode) = 1: the exit
}

// 0x1d8cf8 OutProc_StationStart(1)
inline void ssOutProc(GameState& st) {
    int& disp = st.stationStartOutCnt;
    const StStartRow& row = stinfRow(st.stStartType);
    int x41, x41b, x42, x42b, x43, x43b, x44, x44b;   // the upper bands' moving corners
    if (disp < 5) {
        x41 = 0x18c; x41b = 0x15a; x42 = 0x192; x42b = 0x160;
        x43 = 0x1e8; x43b = 0x1b6; x44 = 0x1ee; x44b = 0x1bc;
    } else if (disp < 0x10) {
        const int s = -(((disp - 5) * 0x223) / 10);
        const int t = -(((0xf - disp) * 0x106) / 10);
        x41 = s + 0x18c; x41b = s + 0x15a; x42 = s + 0x192; x42b = s + 0x160;
        x43 = t + 0x2ee; x43b = t + 0x2bc; x44 = t + 0x2f4; x44b = t + 0x2c2;
    } else {
        x41 = -0x97; x41b = -0xc9; x42 = -0x91; x42b = -0xc3;
        x43 = 0x2ee; x43b = 0x2bc; x44 = 0x2f4; x44b = 0x2c2;
    }
    ssBand(0x41, -0x4b, 0x86, x41, 0x86, -0x4b, 0xb7, x41b, 0xb7);
    ssBand(0x42, -0x4b, 0x8c, x42, 0x8c, -0x4b, 0xbd, x42b, 0xbd);
    ssBand(0x43, x43, 0x86, 0x2ed, 0x86, x43b, 0xb7, 0x2ed, 0xb7);
    ssBand(0x44, x44, 0x8c, 0x2ed, 0x8c, x44b, 0xbd, 0x2ed, 0xbd);
    int p, q;   // the lower bands: p = how far they have gone out on the left, q = how much of the right ones remains
    if (disp < 0xf) { q = 10; p = 0; }
    else if (disp < 0x1a) { p = disp - 0xf; q = 0x19 - disp; }
    else { p = 10; q = 0; }
    const int a = row.d - (p * (row.d + 0x4b)) / 10;
    ssBand(0x41, -0x4b, 0xc2, a - 0x4c, 0xc2, -0x4b, 0xe1, a - 0x6a, 0xe1);
    ssBand(0x42, -0x4b, 0xc8, a - 0x46, 0xc8, -0x4b, 0xe7, a - 0x64, 0xe7);
    const int b = -((q * (0x2de - row.d)) / 10);
    ssBand(0x43, b + 0x2ee, 0xc2, 0x2ed, 0xc2, b + 0x2d0, 0xe1, 0x2ed, 0xe1);
    ssBand(0x44, b + 0x2f4, 0xc8, 0x2ed, 0xc8, b + 0x2d6, 0xe7, 0x2ed, 0xe7);
    if (disp < 10) {
        const int u = 10 - disp;
        const int s = (disp * 0x18c) / 10;
        void* head = headMem(row.txm);
        RegSprite t = ssRsp(0x80808080u);
        t.field08 = 0xcc - s; t.field0c = 0x8e; t.field04 = 0x37;
        entryFastSprite1(nullptr, head, &t);
        t.field04 = 0x38; t.field0c = 0x91; t.field10 = static_cast<int32_t>(0x32808080u); t.field14 = 0; t.field08 = 0xcf - s;
        entryFastSprite1(nullptr, head, &t);
        ssDispStationName(st, 0x2ee - (u * 0x231) / 10, st.dMesOffset + 199, disp);
    }
    if (disp < 0x19) ++disp;
    else st.stStartMode = -1;   // StStartMode = -1: the sign is over
}

// 0x1d9258 ProcStationStart: StStartFunc[StStartMode](1)
inline void ssProc(GameState& st) {
    if (st.stStartMode == 0) ssInProc(st);
    else if (st.stStartMode == 1) ssOutProc(st);
}

}  // namespace hudsp
}  // namespace dgf
