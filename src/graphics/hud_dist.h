// hud_dist.h - the distance-to-next-stop box of the original HUD (the station
// name / approach icon and the metre readout), ported from the original binary
// (Ghidra + BinaryNinja cross-checked).
//
//   0x1ce2d0 __update_distmeter  0x1ce814 initDist        0x1cecc8 procDist
//   0x1cec38 inDist              0x1cec68 outDist        0x1cec90 freeDist
//   0x1ce7b8 outDistInfo         0x1ce7e0 setDistPassRange 0x1ce7fc setDistInfo
//   0x1cebe4 inDistInfo          0x1e9800 setMapDistInfo  0x1d1cac checkDisp_dist
//
// State block (.bss 0x6d4900..0x6d4944): +0x00 distmeter (1 init, 2 sliding in,
// 3 active, 4 sliding out, 0 free)  +0x04 fade  +0x08 mode (setDistInfo arg1)
// +0x0c line (time_zone_policy_04)  +0x10 station key  +0x14 threshold
// (setDistPassRange(v) = v + 0.01)  +0x18 &_DistNext  +0x1c attach group
// +0x20 move  +0x24.. sprite[7] (0x6d4944 = 7).
//
// Attach subs (the update writes their dx): 0 station/approach icon, 1 the
// second icon ("!" / approach text), 2 ones digit, 3 tens, 4 hundreds, 5
// thousands (each right-aligned at 0x75 by the num_width table), 6 the unit.
// The sprites use entryFastSprite (no crop). Colours: rec 0/1 are tinted once
// at init (0x606060 / 0x707070); digits and unit (rec 2..6) take the state
// colour (colour index from the approach state) every update.
#pragma once

#include "hud_common.h"

namespace dgf {
namespace hudsp {

// Isprinf table (.data 0x429a68): flags, depth, package (0 gamespman / 1 big),
// texture index, dx, dy. Seven rows, 0x18 bytes each.
struct DistRow {
    uint32_t flags;
    int32_t depth;
    int32_t pkg;
    int32_t tex;
    int32_t dx;
    int32_t dy;
};
inline const DistRow* distRows() {
    static const DistRow rows[7] = {
        {0x8000, 65, 0, 12, 0, 0},   {0, 65, 1, 20, 124, 4}, {0, 65, 1, 21, 88, 30},
        {0, 65, 1, 21, 59, 30},      {0, 65, 1, 21, 30, 30}, {0, 65, 1, 21, 1, 30},
        {0, 65, 1, 33, 121, 30},
    };
    return rows;
}
// alphatbl (.data 0x429b10): per-sprite alpha weights.
inline const int32_t* distAlpha() {
    static const int32_t a[7] = {128, 120, 96, 96, 96, 96, 96};
    return a;
}
// num_width (0x429a40): the digit advance used by the position math.
inline int distNumWidth(int digit) {
    static const int32_t w[10] = {27, 27, 27, 27, 27, 27, 27, 27, 27, 27};
    return w[digit];
}
// colpat (.data 0x5bc700..0x5bc72c): the state colour, one 12-byte stride per
// state, applied as bits 16..23 (0x5bc708), 8..15 (0x5bc704) and 0..7 (0x5bc700).
inline uint32_t distStateColour(int state) {
    static const uint8_t bits16[4] = {0x74, 0xa6, 0x1e, 0x21};
    static const uint8_t bits8[4] = {0x7e, 0x9c, 0x95, 0x53};
    static const uint8_t bits0[4] = {0x54, 0x40, 0x95, 0xbd};
    return (static_cast<uint32_t>(bits16[state]) << 16) |
           (static_cast<uint32_t>(bits8[state]) << 8) | bits0[state];
}

struct DistHud {
    int state = 0;                  // 0x6d4900 distmeter
    int fade = 0;                   // 0x6d4904
    int mode = 0;                   // 0x6d4908
    int line = 0;                   // 0x6d490c
    int station = 0;                // 0x6d4910
    float thr = 0.0f;               // 0x6d4914
    const float* live = nullptr;    // 0x6d4918 (&_DistNext)
    void* attach = nullptr;         // 0x6d491c
    void* move = nullptr;           // 0x6d4920
    void* sp[7] = {};               // 0x6d4924..0x6d493c
    int spdX = 0, spdY = 0, spdX2 = 0, spdY2 = 0;   // SPDIST_X / Y / X2 / Y2
};
inline DistHud& dish() {
    static DistHud m;
    return m;
}

// The 16-bit width of a TXM head (the short at +2).
inline int distHeadW(const void* head) {
    return head ? static_cast<int>(static_cast<int16_t>(static_cast<const uint16_t*>(head)[1])) : 0;
}
inline void distSetRec(void* rec, void* head) {
    if (!rec) return;
    WU(rec, 0x50, spRegisterHandle(head));
    WI(rec, 0x20, distHeadW(head));
}

inline void distCancelAll(DistHud& m) {
    cancelSprAttach(&m.attach);
    cancelSprMove(&m.move);
    for (auto& p : m.sp)
        if (p) cancelSprite(&p);
}

// 0x1ce814 initDist(arg1, arg2): arg2 -1 = the in-run variant (from
// inDistInfo), 0/1 = the start variant (initGameSp: conductor flag).
inline int distInit(DistHud& m, int arg1, int arg2) {
    if (arg1 == 0 && static_cast<unsigned>(m.state - 2) < 2u) return 0;
    distCancelAll(m);
    if (arg2 == -1) {
        m.spdX2 = m.spdX + 0xc0;
    } else if (arg2 == 0) {
        m.spdX = 0x5f;
        m.spdY = 0x13c;
        m.spdX2 = 0x11f;
    } else {
        m.spdX2 = 0x81;
        m.spdY = 0x156;
        m.spdX = -0x3f;
    }
    m.state = 1;
    m.spdY2 = m.spdY;
    m.fade = 0;
    m.attach = entrySprAttachID(-1, m.spdX2, m.spdY, 7);
    auto* g = grp(m.attach);
    m.move = g ? entrySprMoveSlowdown(&g->base_x, &g->base_y, g->base_x, g->base_y, 0.2f)
               : nullptr;
    const DistRow* rows = distRows();
    for (int i = 0; i < 7; ++i) {
        const DistRow& row = rows[i];
        RegSprite sp = {row.flags, row.depth, 0, 0, 0x808080, 0, -999, -999, 0x1000, 0x1000, 0};
        void* tex = row.pkg == 0 ? headMem(row.tex) : headBig(row.tex);
        m.sp[i] = entryFastSprite(nullptr, tex, &sp);
        setSprAttach(m.attach, i, m.sp[i], row.dx, row.dy);
    }
    // The per-mode icon / text of records 0 and 1 (the switch in initDist).
    void* head0 = nullptr;
    void* head1 = nullptr;
    int dx0 = 0, dx1 = 0;
    switch (m.mode) {
    case 0:
        head0 = headMem(dgf::getStationTxmNo(m.line, m.station, 0));
        head1 = headBig(0x22);
        dx0 = 0x30;
        break;
    case 1:
        head0 = headMem(dgf::getStationTxmNo(m.line, m.station, 0));
        head1 = headBig(0x23);
        dx0 = 0x30;
        break;
    case 6:
        head0 = headMem(0xf);
        head1 = headBig(0x14);
        dx1 = 0x7e;
        break;
    case 7:
        head0 = headMem(0xc);
        head1 = headBig(0x14);
        dx1 = 0x7c;
        break;
    case 8:
        head0 = headMem(0xd);
        head1 = headBig(0x14);
        dx1 = 0x6c;
        break;
    case 9:
        head0 = headMem(0xe);
        head1 = headBig(0x14);
        dx1 = 0x6c;
        break;
    case 2:
        head0 = headMem(0xb);
        head1 = headBig(0x14);
        dx0 = -0x22;
        dx1 = 0x58;
        break;
    case 5:
        head0 = headMem(0x10);
        head1 = headBig(0x14);
        dx0 = -0x22;
        dx1 = 0x58;
        break;
    default:   // 4 and the rest: "approaching" + "!"
        head0 = headMem(10);
        head1 = headBig(0x14);
        dx0 = -0x22;
        dx1 = 0x58;
        break;
    }
    if (auto* sub = grpSubs(m.attach)) {
        sub[0].dx = dx0;
        sub[1].dx = dx1;
    }
    distSetRec(m.sp[0], head0);
    distSetRec(m.sp[1], head1);
    static const uint32_t kOff[4] = {0x30, 0x38, 0x40, 0x48};
    for (uint32_t off : kOff) {
        if (m.sp[0]) WU(m.sp[0], off, (RU(m.sp[0], off) & 0xff000000u) | 0x606060u);
        if (m.sp[1]) WU(m.sp[1], off, (RU(m.sp[1], off) & 0xff000000u) | 0x707070u);
    }
    return 1;
}

// 0x1cec38 inDist: slide in to (SPDIST_X, SPDIST_Y) when free or fading out.
inline void distIn(DistHud& m) {
    if (m.state != 1 && m.state != 4) return;
    setSprMoveTo(m.move, m.spdX, m.spdY);
    m.state = 2;
}
// 0x1cec68 outDist and 0x1ce7b8 outDistInfo: slide out to (SPDIST_X2, SPDIST_Y2).
inline void distOut(DistHud& m) {
    if (static_cast<unsigned>(m.state - 2) < 2u) {
        setSprMoveTo(m.move, m.spdX2, m.spdY2);
        m.state = 4;
    }
}
// 0x1cec90 freeDist.
inline void distFree(DistHud& m) {
    distCancelAll(m);
    m.state = 0;
}

// 0x1ce2d0 __update_distmeter: the value readout, the unit, the approach icon
// and the state colour, from the live distance (*live, metres).
inline void distUpdate(DistHud& m) {
    if (!m.live) return;
    auto* sub = grpSubs(m.attach);
    if (!sub || !m.sp[6]) return;
    // The value in centimetres (float * 100, truncated), its magnitude.
    int v = static_cast<int>(*m.live * 100.0f);
    if (v < 0) v = -v;
    // The unit (record 6): "m" (0x21) for the special modes 6..9 or from 10 m
    // (v > 999), else 0x20; from 10 m the readout is in whole metres.
    const bool km = static_cast<unsigned>(m.mode - 6) < 4u || v > 999;
    void* unit = headBig(km ? 0x21 : 0x20);
    distSetRec(m.sp[6], unit);
    if (km) v /= 100;
    // The digits: ones always, the others while non-zero (leading zeros blank).
    const int tens = v / 10;
    distSetRec(m.sp[2], headBig((v % 10) + 0x15));
    sub[2].dx = 0x75 - distNumWidth(v % 10);
    if (tens != 0) {
        const int t1 = tens % 10;
        distSetRec(m.sp[3], headBig(t1 + 0x15));
        sub[3].dx = sub[2].dx - distNumWidth(t1);
        const int hundreds = tens / 10;
        if (hundreds != 0) {
            const int h1 = hundreds % 10;
            distSetRec(m.sp[4], headBig(h1 + 0x15));
            sub[4].dx = sub[3].dx - distNumWidth(h1);
            const int thousands = hundreds / 10;
            if (thousands != 0) {
                const int k1 = thousands % 10;
                distSetRec(m.sp[5], headBig(k1 + 0x15));
                sub[5].dx = sub[4].dx - distNumWidth(k1);
            } else {
                WI(m.sp[5], 0x20, 0);
            }
        } else {
            WI(m.sp[4], 0x20, 0);
            WI(m.sp[5], 0x20, 0);
        }
    } else {
        WI(m.sp[3], 0x20, 0);
        WI(m.sp[4], 0x20, 0);
        WI(m.sp[5], 0x20, 0);
    }
    // The approach state (mode 0 or 4 only): 0 = the station name (mode 0) or
    // "approaching" + "!" (mode 4) while the stop is still ahead; 1/2/3 = the
    // arrival band ("approaching" -0.01 < d, "approaching" d <= -0.01, the
    // overshot text d <= -threshold). The index also picks the colour.
    int cidx = 0;
    if ((m.mode & ~4) == 0) {
        const float dist = *m.live;
        if (m.thr < dist) {
            if (m.mode == 0) {
                void* h0 = headMem(dgf::getStationTxmNo(m.line, m.station, 0));
                distSetRec(m.sp[0], h0);
                sub[0].dx = 0x30;
                // record 1 keeps its head (the width is re-read from it)
                if (m.sp[1]) WI(m.sp[1], 0x20, distHeadW(spResolveHandle(RU(m.sp[1], 0x50))));
            } else {
                distSetRec(m.sp[0], headMem(10));
                distSetRec(m.sp[1], headBig(0x14));
                sub[0].dx = -0x22;
                sub[1].dx = 0x58;
            }
        } else {
            void* h0;
            if (dist <= -m.thr) {
                cidx = 3;
                h0 = headMem(0x12);       // "overshot"
            } else if (-0.01f < dist) {
                cidx = 1;
                h0 = headMem(0x11);       // "approaching"
            } else {
                cidx = 2;
                h0 = headMem(0x11);
            }
            distSetRec(m.sp[0], h0);
            sub[0].dx = 0;
            if (m.sp[1]) WI(m.sp[1], 0x20, 0);
        }
    }
    // The state colour on records 2..6 (alpha byte kept).
    const uint32_t rgb = distStateColour(cidx);
    static const uint32_t kOff[4] = {0x30, 0x38, 0x40, 0x48};
    for (int i = 2; i <= 6; ++i) {
        void* r = m.sp[i];
        if (!r) continue;
        for (uint32_t off : kOff) WU(r, off, (RU(r, off) & 0xff000000u) | rgb);
    }
}

// 0x1cecc8 procDist: the fade clock (state-dependent), the update in the
// sliding and active states, and the per-sprite alpha epilogue.
inline void distProc(DistHud& m) {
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
        distUpdate(m);
        m.fade += 8;
        if (m.fade > 0x80) m.fade = 0x80;
        break;
    case 3:
        distUpdate(m);
        m.fade += 8;
        if (m.fade > 0x80) m.fade = 0x80;
        break;
    default:
        break;
    }
    const int master = r128(s->gameSpAnim * m.fade);
    const int32_t* alpha = distAlpha();
    for (int i = 0; i < 7; ++i) {
        void* rec = m.sp[i];
        if (!rec) continue;
        setAlphaWords(rec, static_cast<uint32_t>(r128(alpha[i] * master)) << 24);
    }
}

// 0x1cebe4 inDistInfo(arg1, mode, line, station, live): when the distance box
// is shown, store the info, init (arg2 -1) and slide in if init succeeded.
inline int distInDistInfo(DistHud& m, int arg1, int mode, int line, int station,
                          const float* live) {
    if (!checkDisp_dist()) return 0;
    m.mode = mode;
    m.line = line;
    m.station = station;
    m.live = live;
    int r = distInit(m, arg1, -1);
    if (r == 1 && (m.state == 1 || m.state == 4)) {
        setSprMoveTo(m.move, m.spdX, m.spdY);
        m.state = 2;
        r = 2;
    }
    return r;
}

// 0x1ce7e0 setDistPassRange(v): the approach threshold.
inline void distSetPassRange(DistHud& m, float v) { m.thr = v + 0.01f; }

// 0x1e9800 setMapDistInfo(): the display mode from the game mode and the stop
// status, then inDistInfo (checkDisp_dist) or setDistInfo + initDist(1, -1).
// The station is getStNameNo(current station index + 1) (stationStat +0x08),
// the line is time_zone_policy_04; the live distance is _DistNext.
inline void distSetMapInfoWith(DistHud& m, const float* live, int mode, int tz, int st) {
    if (!checkDisp_dist()) {
        m.mode = mode;
        m.line = tz;
        m.station = st;
        m.live = live;
        distInit(m, 1, -1);
        return;
    }
    distInDistInfo(m, 1, mode, tz, st, live);
}

// The mode and the station come from the route tables (hudFeedsStep's rule, the
// next station of activeStation): runStationSeqMode is the stop flag that
// getStationStop(next key) gives in the original, and runStationSeqKeys is the
// station name key that getStNameNo gives (the port's stubs return the wrong
// values here, which showed "pass" and another station's name).
inline void distSetMapInfo(DistHud& m, const float* live) {
    auto* s = nativeGameSession();
    if (!s) return;
    const int next = s->activeStation + 1;
    const bool stops = next >= static_cast<int>(s->runStationSeqMode.size()) ||
                       s->runStationSeqMode[next] != 0;
    int mode;
    if (s->gameMode == GameMode::Conductor) mode = stops ? 3 : 5;
    else if (s->gameMode == GameMode::Conductor2) mode = stops ? 4 : 5;
    else mode = stops ? 0 : 1;
    const int st = (next >= 0 && next < static_cast<int>(s->runStationSeqKeys.size()))
                       ? s->runStationSeqKeys[next]
                       : 0;
    distSetMapInfoWith(m, live, mode, s->timeZonePolicy04, st);
}

}  // namespace hudsp
}  // namespace dgf
