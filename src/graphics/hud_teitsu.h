// hud_teitsu.h - the Teitsu/Teisoku ("定通ポイント", the speed/time check) panel of the original HUD, ported from
// the original binary (Ghidra + BN, read side by side).
//
//   0x1dafb4 procTeitsuTeisoku (TTmode dispatch)   0x1da220 InProc_TeitsuTeisoku    0x1da734 PassPointProc_TeitsuTeisoku
//   0x1db1c4 OutProc_TeitsuTeisoku                 0x1dafd8 getDispData             0x1d9758 DispTeitsuTime
//   0x1d92b8 DispTeisokuSpeed                      0x1c6e1c checkPassTime           0x1c6d80 checkPassSpeed
//
// TTmode (GameState::ttMode, set by the game logic): -1 idle, 0 InProc (the panel slides in and the three bars appear
// one after the other), 1 PassPointProc (the result panel for 300 calls, the error digits pulse), 2 OutProc (slides out
// and ends with TTmode = -1). The bars are three title sprites (gamespman ids TeitsuTxmNo[TT_Flg]: header 0xef..0xf1,
// then 0xf2/0xf5/0xf3 (time) or 0xf2/0xf4/0xf3 (speed)) with digit rows made of big-package cells 0x33 (24 px digit
// strip) and 0x2f (':' at u = 0xf0); the box behind them is a four-colour gradient poly (sortPoly bit 13).
//
// Data (ELF): TeitsuTxmNo @0x42a340 (4 words per TT_Flg), movepos @0x42a370 (16 words), PassColor @0x42a310
// (4 x {R,G,B}, stride 0xc), the four rsp statics @0x5bfd38 / 0x5bfd68 / 0x5bfda0 / 0x5bfdd0.
#pragma once

#include "hud_common.h"
#include "hud_navi.h"   // NaviLinePoly (the 0x4c-byte regpoly)
#include "../gamelogic/event_system.h"
#include "../gamelogic/teitsu_data.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace dgf {
namespace hudsp {

// DGF_TT_NATIVE (default ON, =0 opts out): the native Teitsu panel replaces the hand-drawn legacy one.
inline bool teitsuNativeKnob() {
    static const bool on = [] {
        const char* v = std::getenv("DGF_TT_NATIVE");
        return !(v != nullptr && v[0] == '0');
    }();
    return on;
}

struct TeitsuHud {
    // InProc / OutProc function statics (0x6d5544 / 0x6d554c / 0x6d555c / 0x6d5560) and PassPoint's DispCnt (0x6d5558)
    int inDispcnt = 0, inDmode = 0;
    int ppDispCnt = 0;
    int outDispcnt = 0, outDmode = 0;
    void* titlespm = nullptr;      // the header sprite (titlespm)
    void* titleshade = nullptr;    // its shade group (titleshade)
    // getDispData statics
    int dispDataCnt = 0;
    float runm = 0.0f;
    int passDiff = 0, passSpeed = 0, passExpect = 0, targetTime = 0;
    // the record of the armed challenge (ttdtbl, set by SetTeitsuTeisokuDataTbl); -1 = none latched
    int rec = -1;
    // the four rsp statics ({flags, prio, x, y, colour, hi, pivotX, pivotY, scaleX, scaleY, rot}, .data 0x5bfd38 ...)
    RegSprite rspSpeed{0x8000u, 0, 200, 100, static_cast<int32_t>(0x80808080u), 0, 0, 0, 0x1000, 0x1000, 0};   // 0x5bfd38
    RegSprite rspTime{0x8000u, 0, 200, 100, static_cast<int32_t>(0x80808080u), 0, 0, 0, 0x1000, 0x1000, 0};    // 0x5bfd68
    RegSprite rspIn{0x8000u, 0x46, 200, 100, static_cast<int32_t>(0x80808080u), 0, 0, 0, 0x1000, 0x1000, 0};   // 0x5bfda0
    RegSprite rspTitle{0x8000u, 0x46, 200, 100, static_cast<int32_t>(0x80808080u), 0, 0, 0, 0x1000, 0x1000, 0}; // 0x5bfdd0
};
inline TeitsuHud& tth() {
    static TeitsuHud m;
    return m;
}

// The "t" sentinel of the original: the address of a string literal, which is only ever compared for equality and is
// larger than 359999 (the original clamps PassExpectTime > 359999 to it).
constexpr int kTtDash = 0x7fffff;
constexpr int kTtDiffMax = 0x176f;     // 5999, the clamp of PassDiff

inline int ttMovepos(int i) {
    static const int t[16] = {0xe0, 0xc0, 0xa0, 0x80, 0x60, 0x40, 0x30, 0x20, 0x18, 0x10, 0x08, 0x04, 0x02, 0x01, 0x00, 0x00};
    return t[i < 0 ? 0 : (i > 15 ? 15 : i)];
}
// TeitsuTxmNo (0x42a340): [TT_Flg][0..3]
inline int ttTxm(int ttFlg, int k) {
    static const int t[3][4] = {{0xef, 0xf2, 0xf5, 0xf3}, {0xf0, 0xf2, 0xf4, 0xf3}, {0xf1, 0xf2, 0xf4, 0xf3}};
    return t[ttFlg < 0 ? 0 : (ttFlg > 2 ? 2 : ttFlg)][k];
}
// PassColor (0x42a310): idx -> {R, G, B}
inline void ttPassColor(int idx, uint32_t& r, uint32_t& g, uint32_t& b) {
    static const uint32_t t[4][3] = {{0xbd, 0x5d, 0x49}, {0x95, 0x95, 0x1e}, {0x95, 0x95, 0x1e}, {0x40, 0x9c, 0xa6}};
    idx = idx < 0 ? 0 : (idx > 3 ? 3 : idx);
    r = t[idx][0]; g = t[idx][1]; b = t[idx][2];
}
// checkPassTime 0x1c6e1c: judgeTbl row (profile) +0x158/+0x15c/+0x160 bands {3,1,0} (scoring.h passTimeBand)
inline int ttCheckPassTime(const GameState& st, int err) {
    const int profile = judgeProfile(st.diaStatus20);
    const int* b = kJudgeTimingProfiles[profile].passTimeBand;
    if (b[0] < err || err < -b[0]) return 0;
    if (err > b[1] || err < -b[1]) return 1;
    if (err <= b[2] && err >= -b[2]) return 3;
    return 2;
}
// checkPassSpeed 0x1c6d80: judgeTbl +0x14c/+0x150/+0x154 floats {2,1,0}, each + 1.0 (the dual-verified native port)
inline int ttCheckPassSpeed(const GameState& st, float e) {
    const float v = std::fabs(e);
    const float* pb = kJudgeTbl[judgeProfile(st.diaStatus20)].passSpeedBand;   // judgeTbl row (Enjoy flag) +0x14c: {2,1,0} in both ELF rows
    if (v >= pb[0] + 1.0f) return 0;
    if (v >= pb[1] + 1.0f) return 1;
    if (v >= pb[2] + 1.0f) return 2;
    return 3;
}

inline const TeitsuRecord* ttRec(const TeitsuHud& m) {
    return (m.rec >= 0 && m.rec < kTeitsuRecordCount) ? &kTeitsuRecords[m.rec] : nullptr;
}
inline int ttFlgOf(const TeitsuHud& m) {
    const TeitsuRecord* r = ttRec(m);
    return r ? r->ttFlg : 0;
}

// GetStartTime(stationStatus + 8): the scheduled departure of the current station (ScheduleStop arrival + dwell, the
// first station without dwell); the time-challenge target is that plus the record's target seconds.
inline int ttStartTime(const GameState& st) {
    int fallback = st.scheduledTime;
    if (!st.runStopDepart.empty()) {
        const int i = st.stationIndex < 0 ? 0
                      : (st.stationIndex >= static_cast<int>(st.runStopDepart.size()) ? static_cast<int>(st.runStopDepart.size()) - 1
                                                                                      : st.stationIndex);
        fallback = st.runStopDepart[static_cast<size_t>(i)];
    }
    return st.getStartTimeActive(fallback);   // GetStartTime(stationStatus + 8): the ACTIVE row (passes step it), see GameState::getStartTimeActive
}

// 0x1dafd8 getDispData(arg): -1 reset, -2 PassDiff, -3 PassExpectTime = now, 0 target, 1 expected, 2 difference.
inline int ttGetDispData(const GameState& st, TeitsuHud& m, int arg) {
    if (arg == -1) {
        m.dispDataCnt = 0; m.runm = 0.0f; m.passDiff = 0; m.passSpeed = 0; m.passExpect = 0;
        return 0;
    }
    if (arg == -2) return m.passDiff;
    if (arg == -3) { m.passExpect = st.currentTime; return 1; }
    const TeitsuRecord* rec = ttRec(m);
    const int tgt = rec ? rec->target : 0;
    if (ttFlgOf(m) == 0) {
        if (st.ttMode == 0) {
            const float dist = st.teitsusokuDist;                                  // GetTeitsusokuDist
            if (m.dispDataCnt == (m.dispDataCnt / 0x3c) * 0x3c || dist < 50.0f) {
                if ((st.gameCondition & 2) == 0) m.runm = std::fabs(st.train.runMove);   // GameCondition bit 1 clear: |_RunMove|
                if (m.runm == 0.0f) m.passExpect = kTtDash;                         // stopped: "t"
                else
                    m.passExpect = static_cast<int>((dist / m.runm + static_cast<float>(st.currentTime * 0x3c) +
                                                     static_cast<float>(st.timecnt)) * 0.016666668f);
            }
        }
        int ex = m.passExpect;
        if (ex > 359999) ex = kTtDash;
        if (arg == 1) return ex;
        if (arg == 2) {
            if (ex == kTtDash) return ex;
            m.passDiff = ex - m.targetTime;
            if (m.passDiff >= 5999) m.passDiff = kTtDiffMax;
            return m.passDiff;
        }
        if (arg == 0) {
            m.targetTime = ttStartTime(st) + tgt;                                  // GetStartTime(station) + ttdtbl[3]
            ++m.dispDataCnt;
            return m.targetTime;
        }
        return 0;
    }
    if (st.ttMode == 0) m.passSpeed = static_cast<int>(st.train.speedKmh());
    if (arg == 1) return m.passSpeed;
    if (arg == 2) { m.passDiff = m.passSpeed - tgt; return m.passDiff; }
    if (arg == 0) { ++m.dispDataCnt; return tgt; }
    return 0;
}

// -- the digit rows ----------------------------------------------------------
// 0x1d9758 DispTeitsuTime(arg1, x, y, val, arg5, anim) for arg1 = 0 (the 指定 / 予想 rows) and arg1 = 1 (the 誤差 row).
inline void ttDispTime(const GameState& st, TeitsuHud& m, int arg1, int x, int y, int val, int arg5, int anim) {
    RegSprite& r = m.rspTime;
    const int A = gameSpAnim();
    void* h33 = headBig(0x33);
    void* h2f = headBig(0x2f);
    const int av = val < 0 ? -val : val;
    r.field04 = 0x46;
    const int a1 = r128(A * ((anim << 7) / 0xf));
    int hh = 0, mm = 0, ss = 0;
    uint32_t colour;
    if (arg1 != 0) {
        uint32_t cr, cg, cb;
        ttPassColor(ttCheckPassTime(st, av), cr, cg, cb);
        r.field0c = y;
        r.field24 = r.field20 = (anim << 12) / 0x1e + 0x1000;
        colour = (cb << 16) | (cg << 8) | cr | (static_cast<uint32_t>(a1) << 24);
        if (val != 0) {
            r.field10 = static_cast<int32_t>(colour); r.field14 = 0; r.cropWidth = 8; r.cropHeight = 0xa;
        }
        r.field08 = x;
        mm = av / 0x3c;
        if (mm >= 0x63) mm = 0x63;
        ss = (av == kTtDash) ? 0x3b : (av % 0xe10) % 0x3c;
    } else {
        colour = (static_cast<uint32_t>(a1) << 24) | (arg5 ? 0x759259u : 0x32819bu);
        r.field08 = x; r.field0c = y;
        r.field24 = r.field20 = (anim << 12) / 0x1e + 0x1000;
        if (val == kTtDash) { hh = mm = ss = 0x63; }
        else { hh = av / 0xe10; const int rem = av % 0xe10; mm = rem / 0x3c; ss = rem % 0x3c; }
    }
    const bool dash = (val == kTtDash || val == kTtDiffMax);
    for (int i = 0; i < 8; ++i) {
        if (arg1 != 0 && i <= 2) continue;
        if (i == 2 || i == 5) {                                   // ':' (vram 0x2f at u = 0xf0, 8 x 12)
            r.field14 = 0; r.cropWidth = 6; r.field10 = static_cast<int32_t>(colour); r.cropHeight = 0xa;
            void* rec = entryFastSprite1(nullptr, h2f, &r);
            if (rec) { WU(rec, 0x24, 0xc); WU(rec, 0x28, 0xf0); WU(rec, 0x2c, 7); WU(rec, 0x20, 8); WI(rec, 0x1c, RI(rec, 0x1c) + 8); }
            r.field08 += 8;
            continue;
        }
        r.cropWidth = 0xc; r.field10 = static_cast<int32_t>(colour); r.field14 = 0; r.cropHeight = 0xa;
        void* rec = entryFastSprite1(nullptr, h33, &r);
        if (rec) {
            WU(rec, 0x20, 0x18);
            int d = 0;
            switch (i) {
            case 0: d = hh / 10; break;
            case 1: d = hh % 10; break;
            case 3: d = mm / 10; break;
            case 4: d = mm % 10; break;
            case 6: d = ss / 10; break;
            default: d = ss % 10; break;
            }
            WI(rec, 0x28, dash ? 0x140 : d * 0x18);
        }
        r.field08 += 0x12;
    }
    if (arg1 != 0 && val != 0 && st.train.speed != 0.0f) {       // the late/early arrow (0xf9 late, 0xf8 early)
        void* head = headMem(val <= 0 ? 0xf8 : 0xf9);
        r.cropHeight = 0xb; r.cropWidth = 0x16;
        r.field08 += 0xc; r.field0c -= 2;
        entryFastSprite1(nullptr, head, &r);
    }
}

// 0x1d92b8 DispTeisokuSpeed(arg1, x, y, val, arg5, anim) for arg1 = 0 / 1.
inline void ttDispSpeed(const GameState& st, TeitsuHud& m, int arg1, int x, int y, int val, int arg5, int anim) {
    RegSprite& r = m.rspSpeed;
    const int A = gameSpAnim();
    void* h33 = headBig(0x33);
    const int av = val < 0 ? -val : val;
    r.field08 = x; r.field0c = y;
    const int a1 = r128(A * ((anim << 7) / 0xf));
    int hund, tens, ones;
    if (arg1 == 0) {
        r.field04 = 0x46;
        r.field10 = static_cast<int32_t>((static_cast<uint32_t>(a1) << 24) | (arg5 ? 0x759259u : 0x32819bu));
        r.field14 = 0;
        r.field24 = r.field20 = (anim << 12) / 0x1e + 0x1000;
        hund = av / 100; tens = (av % 100) / 10; ones = (av % 100) % 10;
    } else {
        r.field04 = 0x46;
        int idx = ttCheckPassSpeed(st, static_cast<float>(av));
        if (ttFlgOf(m) == 2 && val == -1) idx = 3;
        uint32_t cr, cg, cb;
        ttPassColor(idx, cr, cg, cb);
        r.field24 = r.field20 = (anim << 12) / 0x1e + 0x1000;
        r.field10 = static_cast<int32_t>((cb << 16) | (cg << 8) | cr | (static_cast<uint32_t>(a1) << 24));
        r.field14 = 0;
        r.field08 -= 0x12;
        if (val != 0) {                                           // the +/- sign glyph (cell 0xee / 0xfe of 0x33)
            r.cropWidth = 8; r.cropHeight = 0xa;
            void* rec = entryFastSprite1(nullptr, h33, &r);
            if (rec) { WU(rec, 0x20, 0x10); WI(rec, 0x28, val <= 0 ? 0xfe : 0xee); }
        }
        r.field08 += 0x12;
        hund = av / 100; tens = (av % 100) / 10; ones = (av % 100) % 10;
    }
    for (int i = 0; i < 3; ++i) {
        r.cropWidth = 0xc; r.cropHeight = 0xa;
        void* rec = entryFastSprite1(nullptr, h33, &r);
        if (rec) { WU(rec, 0x20, 0x18); WI(rec, 0x28, (i == 0 ? hund : (i == 1 ? tens : ones)) * 0x18); }
        r.field08 += 0x12;
    }
    r.cropHeight = 0xa; r.cropWidth = 0x19;
    void* rec = entryFastSprite1(nullptr, h33, &r);                // "km/h"
    if (rec) { WI(rec, 0x28, 0x10e); WU(rec, 0x20, 0x32); }
    (void)arg5;
}

// The panel box (a four-colour poly, flags 0x2000: v0 (-75, 108) v1 (right, 108) v2 (-75, 131) v3 (right, 131)), the
// colours are the TT_Flg theme with the fade alpha on the left edge only.
inline void ttBox(const GameState& st, int ttFlg, int right, int alphaWord) {
    (void)st;
    uint32_t c0, c1, c2, c3;
    if (ttFlg) { c0 = 0xf8e484u; c1 = 0x7f7f36u; c2 = 0x7f7f36u; c3 = 0x2c2c14u; }
    else       { c0 = 0x84e4f8u; c1 = 0x367f7fu; c2 = 0x367f7fu; c3 = 0x142c2cu; }
    const uint32_t a = static_cast<uint32_t>(alphaWord) << 24;
    NaviLinePoly p = {};
    p.w[0] = 0x2000u;
    p.w[1] = 0x50u;
    p.w[2] = static_cast<uint32_t>(-0x4b);  p.w[3] = 0x6c;  p.w[4] = c0 | a;
    p.w[5] = static_cast<uint32_t>(right);  p.w[6] = 0x6c;  p.w[7] = c1;
    p.w[8] = static_cast<uint32_t>(-0x4b);  p.w[9] = 0x83;  p.w[10] = c2 | a;
    p.w[11] = static_cast<uint32_t>(right); p.w[12] = 0x83; p.w[13] = c3;
    entryFastBox1(nullptr, &p);
}

// "rec[+0x30/0x38/0x40/0x48] = alpha<<24 | (rec & 0xffffff)" on the title sprite, then shadeAlpha(titleshade, alpha, 1)
inline void ttTitleAlpha(TeitsuHud& m, int alpha) {
    if (m.titlespm) setAlphaWords(m.titlespm, static_cast<uint32_t>(alpha) << 24);
    shadeAlpha(m.titleshade, alpha, 1);
}

// Latch the armed record (SetTeitsuTeisokuDataTbl) and reset the display statics (InitTeitsuTeisoku).
inline void ttLatch(GameState& st, TeitsuHud& m) {
    if (m.rec >= 0) return;
    m.rec = st.teitsuRecIdx >= 0 ? st.teitsuRecIdx : -1;
    if (m.rec < 0) return;
    ttGetDispData(st, m, -1);
    m.inDispcnt = m.inDmode = 0;
    m.ppDispCnt = 0;
    m.outDispcnt = m.outDmode = 0;
}

// The common call of one bar: title sprite (ledger), then its digit row.
inline void ttBar(GameState& st, TeitsuHud& m, int k, int x, int y, uint32_t colour, int dataIdx, int rowArg1, int rowArg5,
                  int anim) {
    RegSprite& t = m.rspTitle;
    t.field0c = y; t.field08 = x; t.field10 = static_cast<int32_t>(colour); t.field14 = 0;
    void* rec = entryFastSprite1(nullptr, headMem(ttTxm(ttFlgOf(m), k)), &t);
    const int v = ttGetDispData(st, m, dataIdx);
    const int rx = rec ? RI(rec, 0x18) : 0;
    const int ry = rec ? RI(rec, 0x1c) : 0;
    if (ttFlgOf(m) != 0) ttDispSpeed(st, m, rowArg1, rx + 0x3c, ry - 2, v, rowArg5, anim);
    else ttDispTime(st, m, rowArg1, rx + 0x3c, ry - 2, v, rowArg5, anim);
}

// 0x1da220 InProc_TeitsuTeisoku
inline void ttInProc(GameState& st, TeitsuHud& m) {
    const int A = gameSpAnim();
    const int flg = ttFlgOf(m);
    int entryAlpha = 0;
    int boxRight;
    if (m.inDmode == 0) {
        const int d = m.inDispcnt;
        entryAlpha = r128(A * ((d << 7) / 0xf));
        if (d == 0) {
            RegSprite& s = m.rspIn;
            s.field08 = 0xc1; s.field0c = 0x6c;
            s.field10 = static_cast<int32_t>((static_cast<uint32_t>(entryAlpha) << 24) | (flg ? 0x2d2615u : 0x1a2d33u));
            s.field14 = 0;
            m.titlespm = entryFastSprite(nullptr, headMem(ttTxm(flg, 0)), &s);
            m.titleshade = reinterpret_cast<void*>(entrySprShade(m.titlespm, 0xa));
        }
        m.inDispcnt = d + 1;
        if (m.titlespm) WI(m.titlespm, 0x18, 0xc1 - ((d << 8) / 0xf));
        if (m.inDispcnt == 0xf) { m.inDmode += 1; m.inDispcnt = 0; }
        ttGetDispData(st, m, 0); ttGetDispData(st, m, 1); ttGetDispData(st, m, 2);
        boxRight = ((d << 8) / 0xf) - 0x4c;
    } else if (m.inDmode == 1) {
        const int d3 = m.inDispcnt > 0xf ? 0xf : m.inDispcnt;
        int a = r128(A * ((d3 << 7) / 0xf));
        ttBar(st, m, 1, ttMovepos(d3) - 0x21, 0x8c, (static_cast<uint32_t>(a) << 24) | 0x205c72u, 0, 0, 0, d3);
        int d1 = m.inDispcnt;
        if (d1 > 9) {
            int d9 = d1 - 0xa;
            if (d9 >= 0xf) d9 = 0xf;
            a = r128(A * ((d9 << 7) / 0xf));
            ttBar(st, m, 2, ttMovepos(d9) - 0x30, 0xa5, (static_cast<uint32_t>(a) << 24) | 0x546236u, 1, 0, 1, d9);
            d1 = m.inDispcnt;
            if (d1 > 0x13) {
                int d5 = d1 - 0x14;
                if (d5 >= 0xf) d5 = 0xf;
                a = r128(A * ((d5 << 7) / 0xf));
                ttBar(st, m, 3, ttMovepos(d5) - 0x3f, 0xc3, (static_cast<uint32_t>(a) << 24) | 0x205c72u, 2, 1, 0, d5);
            }
        }
        m.inDispcnt += 1;
        entryAlpha = A;
        if (m.titlespm) WI(m.titlespm, 0x18, -0x3f);
        if (m.inDispcnt - 1 == 0x27) SetEntryLecture(flg == 0 ? 0x39 : 0x3e);
        boxRight = 0xb4;
    } else {
        boxRight = -0x4c;
        entryAlpha = A;
    }
    ttBox(st, flg, boxRight, A);
    ttTitleAlpha(m, entryAlpha);
}

// 0x1da734 PassPointProc_TeitsuTeisoku
inline void ttPassPoint(GameState& st, TeitsuHud& m) {
    const int A = gameSpAnim();
    const int flg = ttFlgOf(m);
    const uint32_t a24 = static_cast<uint32_t>(A) << 24;
    m.ppDispCnt += 1;
    const uint32_t c1 = 0x205c72u | a24;
    RegSprite& t = m.rspTitle;
    // bar 1 (指定)
    t.field0c = 0x8c; t.field08 = -0x21; t.field10 = static_cast<int32_t>(c1); t.field14 = 0;
    void* rec = entryFastSprite1(nullptr, headMem(ttTxm(flg, 1)), &t);
    int v = ttGetDispData(st, m, 0);
    if (flg) ttDispSpeed(st, m, 0, (rec ? RI(rec, 0x18) : 0) + 0x3c, (rec ? RI(rec, 0x1c) : 0) - 2, v, 0, 0xf);
    else     ttDispTime(st, m, 0, (rec ? RI(rec, 0x18) : 0) + 0x3c, (rec ? RI(rec, 0x1c) : 0) - 2, v, 0, 0xf);
    // bar 2 (予想)
    t.field10 = static_cast<int32_t>(0x546236u | a24); t.field14 = 0; t.field08 = -0x30; t.field0c = 0xa5;
    rec = entryFastSprite1(nullptr, headMem(ttTxm(flg, 2)), &t);
    v = ttGetDispData(st, m, 1);
    if (!flg) ttDispTime(st, m, 0, (rec ? RI(rec, 0x18) : 0) + 0x3c, (rec ? RI(rec, 0x1c) : 0) - 2, v, 1, 0xf);
    else      ttDispSpeed(st, m, 0, (rec ? RI(rec, 0x18) : 0) + 0x3c, (rec ? RI(rec, 0x1c) : 0) - 2, v, 1, 0xf);
    // bar 3 (誤差)
    t.field14 = 0; t.field10 = static_cast<int32_t>(c1); t.field08 = -0x3f; t.field0c = 0xc3;
    rec = entryFastSprite1(nullptr, headMem(ttTxm(flg, 3)), &t);
    const int pulse = m.ppDispCnt % 0x1e;
    v = ttGetDispData(st, m, 2);
    const int bx = (rec ? RI(rec, 0x18) : 0) + 0x3c, by = (rec ? RI(rec, 0x1c) : 0) - 2;
    const int av = v < 0 ? -v : v;
    const int pa = r128(A * (0x80 - (pulse * 0x80) / 0x1e));      // the pulse overlay fades 1 -> 0 while it grows 1 -> 2
    const int pscale = (pulse * 0x1000) / 0x1e + 0x1000;
    if (flg == 0) {
        ttDispTime(st, m, 1, bx, by, v, 0, 0xf);
        void* h33 = headBig(0x33);
        void* h2f = headBig(0x2f);
        RegSprite& r = m.rspTime;
        r.field04 = 0x45;
        uint32_t cr, cg, cb;
        ttPassColor(ttCheckPassTime(st, av), cr, cg, cb);
        r.field24 = r.field20 = pscale;
        const uint32_t col = (cb << 16) | (cg << 8) | cr | (static_cast<uint32_t>(pa) << 24);
        if (v != 0) { r.field14 = flg; r.cropWidth = 8; r.cropHeight = 10; r.field10 = static_cast<int32_t>(col); }
        int mm = av / 0x3c;
        if (mm > 0x62) mm = 99;
        const int ss = (av == kTtDash) ? 0x3b : (av % 0xe10) % 0x3c;
        r.field08 = bx; r.field0c = by;
        const bool dash = (v == kTtDash || v == kTtDiffMax);
        for (int i = 3; i < 8; ++i) {
            if (i == 5) {
                r.cropWidth = 6; r.field14 = 0; r.cropHeight = 10; r.field10 = static_cast<int32_t>(col);
                void* c = entrySprite1(nullptr, h2f, &r);
                if (c) { WU(c, 0x28, 0xf0); WU(c, 0x2c, 7); WU(c, 0x24, 0xc); WI(c, 0x18, RI(c, 0x18) + 6); WU(c, 0x20, 8); WI(c, 0x1c, RI(c, 0x1c) + 0x11); }
                r.field08 += 8;
                continue;
            }
            r.field14 = 0; r.cropWidth = 0xc; r.cropHeight = 10; r.field10 = static_cast<int32_t>(col);
            void* c = entrySprite1(nullptr, h33, &r);
            if (c) {
                WU(c, 0x20, 0x18); WI(c, 0x1c, RI(c, 0x1c) + 9); WI(c, 0x18, RI(c, 0x18) + 0xc);
                int d = (i == 3) ? mm / 10 : (i == 4) ? mm % 10 : (i == 6) ? ss / 10 : ss % 10;
                WI(c, 0x28, dash ? 0x140 : d * 0x18);
            }
            r.field08 += 0x12;
        }
        if (v != 0 && st.train.speed != 0.0f) {
            void* head = headMem(v < 1 ? 0xf8 : 0xf9);
            r.cropWidth = 0x16; r.field08 += 0xc; r.field0c -= 2; r.cropHeight = 0xb;
            void* c = entrySprite1(nullptr, head, &r);
            if (c) { WI(c, 0x18, RI(c, 0x18) + 0x16); WI(c, 0x1c, RI(c, 0x1c) + 10); }
        }
    } else {
        ttDispSpeed(st, m, 1, bx, by, v, 0, 0xf);
        void* h33 = headBig(0x33);
        RegSprite& r = m.rspSpeed;
        r.field04 = 0x45;
        r.field08 = bx; r.field0c = by;
        int idx = ttCheckPassSpeed(st, static_cast<float>(av));
        if (flg == 2 && v == -1) idx = 3;
        uint32_t cr, cg, cb;
        ttPassColor(idx, cr, cg, cb);
        r.field08 -= 0x12;
        r.field24 = r.field20 = pscale;
        r.field10 = static_cast<int32_t>((cb << 16) | (cg << 8) | cr | (static_cast<uint32_t>(pa) << 24));
        r.field14 = 0;
        if (v != 0) {
            r.cropWidth = 8; r.cropHeight = 10;
            void* c = entrySprite1(nullptr, h33, &r);
            if (c) { WU(c, 0x20, 0x10); WI(c, 0x28, v <= 0 ? 0xfe : 0xee); WI(c, 0x18, RI(c, 0x18) + 8); WI(c, 0x1c, RI(c, 0x1c) + 9); }
        }
        int x = r.field08 + 0x12;
        const int digit[3] = {av / 100, (av % 100) / 10, (av % 100) % 10};
        for (int i = 0; i < 3; ++i) {
            r.field08 = x;
            r.cropWidth = 0xc; r.cropHeight = 10;
            void* c = entrySprite1(nullptr, h33, &r);
            if (c) { WU(c, 0x20, 0x18); WI(c, 0x18, RI(c, 0x18) + 0xc); WI(c, 0x1c, RI(c, 0x1c) + 9); WI(c, 0x28, digit[i] * 0x18); }
            x += 0x12;
        }
        r.field08 = x;
        r.cropWidth = 0x19; r.cropHeight = 10;
        void* c = entrySprite1(nullptr, h33, &r);
        if (c) { WI(c, 0x28, 0x10e); WU(c, 0x20, 0x32); WI(c, 0x18, RI(c, 0x18) + 0x19); WI(c, 0x1c, RI(c, 0x1c) + 9); }
    }
    ttBox(st, flg, 0xb4, A);
    ttTitleAlpha(m, A);
    if (m.ppDispCnt == 0x12c) st.ttMode = 2;
}

// 0x1db1c4 OutProc_TeitsuTeisoku
inline void ttOutProc(GameState& st, TeitsuHud& m) {
    const int A = gameSpAnim();
    const int flg = ttFlgOf(m);
    int entryAlpha = A;
    int boxRight = 0xb4;
    if (m.outDmode == 0) {
        const int d2 = m.outDispcnt > 0xf ? 0xf : m.outDispcnt;
        const int mp = ttMovepos(0xf - d2);
        const int alpha = r128(A * (0x80 - (d2 << 7) / 0xf));
        const uint32_t a24 = static_cast<uint32_t>(alpha) << 24;
        RegSprite& t = m.rspTitle;
        t.field14 = 0; t.field08 = mp - 0x21; t.field0c = 0x8c; t.field10 = static_cast<int32_t>(a24 | 0x205c72u);
        void* rec = entryFastSprite1(nullptr, headMem(ttTxm(flg, 1)), &t);
        int v = ttGetDispData(st, m, 0);
        int rx = rec ? RI(rec, 0x18) : 0, ry = rec ? RI(rec, 0x1c) : 0;
        if (flg) ttDispSpeed(st, m, 0, rx + 0x3c, ry - 2, v, 0, 0xf - d2);
        else     ttDispTime(st, m, 0, rx + 0x3c, ry - 2, v, 0, 0xf - d2);
        t.field10 = static_cast<int32_t>(a24 | 0x546236u); t.field14 = 0; t.field08 = mp - 0x30; t.field0c = 0xa5;
        rec = entryFastSprite1(nullptr, headMem(ttTxm(flg, 2)), &t);
        v = ttGetDispData(st, m, 1);
        rx = rec ? RI(rec, 0x18) : 0; ry = rec ? RI(rec, 0x1c) : 0;
        if (!flg) ttDispTime(st, m, 0, rx + 0x3c, ry - 2, v, 1, 0xf - d2);
        else      ttDispSpeed(st, m, 0, rx + 0x3c, ry - 2, v, 1, 0xf - d2);
        t.field14 = 0; t.field08 = mp - 0x3f; t.field0c = 0xc3; t.field10 = static_cast<int32_t>(a24 | 0x205c72u);
        rec = entryFastSprite1(nullptr, headMem(ttTxm(flg, 3)), &t);
        v = ttGetDispData(st, m, 2);
        rx = rec ? RI(rec, 0x18) : 0; ry = rec ? RI(rec, 0x1c) : 0;
        if (!flg) ttDispTime(st, m, 1, rx + 0x3c, ry - 2, v, 0, 0xf - d2);
        else      ttDispSpeed(st, m, 1, rx + 0x3c, ry - 2, v, 0, 0xf - d2);
        m.outDispcnt += 1;
        if (m.titlespm) WI(m.titlespm, 0x18, -0x3f);
        if (m.outDispcnt == 0xf) m.outDmode = 1;
        entryAlpha = A;
        boxRight = 0xb4;
    } else {
        if (m.outDmode == 1) {
            const int d1 = m.outDispcnt;
            m.outDispcnt = d1 - 1;
            if (m.titlespm) WI(m.titlespm, 0x18, 0xc1 - ((d1 << 8) / 0xf));
            entryAlpha = r128(A * ((d1 << 7) / 0xf));
            boxRight = ((d1 << 8) / 0xf) - 0x4c;
            if (d1 == 1) {
                cancelSprite(&m.titlespm);
                cancelSprShade(&m.titleshade);
                m.outDispcnt = 0;
                if (!m.titlespm) {
                    m.inDispcnt = m.inDmode = m.outDmode = 0;
                    st.ttMode = -1; st.ttModePrev = -1; st.ttDispCnt = 0;
                    m.rec = -1;
                    return;
                }
            }
        } else if (!m.titlespm) {
            m.inDispcnt = m.inDmode = m.outDmode = 0;
            st.ttMode = -1; st.ttModePrev = -1; st.ttDispCnt = 0;
            m.rec = -1;
            return;
        }
    }
    ttBox(st, flg, boxRight, A);
    ttTitleAlpha(m, entryAlpha);
}

// 0x1dafb4 procTeitsuTeisoku (called from procGameSp after procKiraStar).
inline void ttProc(GameState& st) {
    if (!teitsuNativeKnob()) return;
    TeitsuHud& m = tth();
    if (st.ttMode < 0 || st.ttMode > 2) return;
    ttLatch(st, m);
    if (m.rec < 0) return;
    switch (st.ttMode) {
    case 0: ttInProc(st, m); break;
    case 1: ttPassPoint(st, m); break;
    default: ttOutProc(st, m); break;
    }
}

// hudStop / the run end: release the header sprite and its shade.
inline void ttFree() {
    TeitsuHud& m = tth();
    if (m.titlespm) cancelSprite(&m.titlespm);
    if (m.titleshade) cancelSprShade(&m.titleshade);
    m.titlespm = nullptr; m.titleshade = nullptr;
    m.inDispcnt = m.inDmode = m.outDispcnt = m.outDmode = m.ppDispCnt = 0;
    m.rec = -1;
}

}  // namespace hudsp
}  // namespace dgf
