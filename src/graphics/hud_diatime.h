// hud_diatime.h - the clock widget (the "Arr." scheduled-arrival row and the
// "Now" live-clock row at the upper right) of the original HUD, ported from the
// original binary (Ghidra + BN).
//
//   0x1cdeb8 setDiatimeInfo  0x1cdecc initDiatime  0x1ce0c4 inDiatime
//   0x1ce0f4 outDiatime      0x1ce120 freeDiatime  0x1ce160 procDiatime
//   0x1cdb48 __update_drawtime (digit cells + the lateness colour)
//
// State block (.bss 0x6d4890..0x6d48ff): +0x00 state (`diatime`)  +0x04 fade
// +0x10 dirty flag (set by setDiatimeInfo, cleared by the first update)
// +0x14 scheduled time BY VALUE (seconds of day; the top "Arr." row shows it,
// refreshed only while dirty)  +0x18 &live clock (the "Now" row, refreshed every
// frame)  +0x1c attach  +0x20 move  +0x24.. sprite[18] (+0x6c count = 0x12):
// per row: label (vram 0x2e "Arr." / 0x32 "Now", 48x20), two ':' cells (vram
// 0x2f at u=0xf0, 8 wide) and six 24-px digit cells (vram 0x2f strip of 24 px
// glyphs 0-9). alphatbl (.data 0x4299f8) = 0x6c for all 18 sprites.
// Colours: the Arr. row keeps the init tint 0x419cbf; the Now row starts 0x869661
// and is re-tinted every frame by the lateness band getJudgeTimeColor(now -
// sched) from colpat (.data 0x5bc690: 4 bands x {R,G,B} bytes), unless a
// time-stop item (getUseItemNow 0/1 == 2) is active (neutral 0x686868).
#pragma once

// (2026-10-23) The record ops come from the cycle-free hud_recops.h FIRST
// (see hud_speedmeter.h's note on the hud_common.h include cycle).
#include "hud_recops.h"
#include "hud_common.h"

namespace dgf {
namespace hudsp {

struct DiatimeHud {
    int state = 0;                // 0x6d4890 diatime
    int fade = 0;                 // 0x6d4894
    int dirty = 0;                // 0x6d48a0
    int sched = 0;                // 0x6d48a4 (by value)
    const int* pNow = nullptr;    // 0x6d48a8
    void* attach = nullptr;       // 0x6d48ac
    void* move = nullptr;         // 0x6d48b0
    void* sp[18] = {};            // 0x6d48b4..0x6d48f8
    int nsp = 0;                  // 0x6d48fc
    int alpha[20] = {0x6c, 0x6c, 0x6c, 0x6c, 0x6c, 0x6c, 0x6c, 0x6c, 0x6c, 0x6c,
                     0x6c, 0x6c, 0x6c, 0x6c, 0x6c, 0x6c, 0x6c, 0x6c, 27, 27};   // .data 0x4299f8
};
inline DiatimeHud& diah() {
    static DiatimeHud m;
    return m;
}

// 0x1cdeb8 setDiatimeInfo(int scheduled, int* live)
inline void setDiatimeInfoHud(int sched, const int* live) {
    auto& m = diah();
    m.sched = sched;
    m.dirty = 1;
    if (live) m.pNow = live;
}

inline void diaCancelAll(DiatimeHud& m) {
    cancelSprAttach(&m.attach);
    cancelSprMove(&m.move);
    for (int i = 0; i < 18; ++i)
        if (m.sp[i]) cancelSprite(&m.sp[i]);
}

// 0x1cdecc initDiatime
inline void diaInit(DiatimeHud& m) {
    static RegSprite sp = {0, 0, 0, 0, 0x808080, 0, -999, -999, 0x1000, 0x1000, 0};   // .data 0x5bc6d0
    static const int tbl[6] = {0, 18, 43, 61, 86, 104};                                // .data 0x4299e0
    diaCancelAll(m);
    m.state = 1;
    m.fade = 0;
    m.nsp = 0x12;
    m.attach = entrySprAttachID(-1, 0x24f, 0x56, 0x12);
    auto* g = grp(m.attach);
    m.move = g ? entrySprMoveSlowdown(&g->base_x, &g->base_y, g->base_x, g->base_y, 0.2f)
               : nullptr;
    int vramLabel = 0x2e;
    int dy = 0;
    sp.flags = 0;
    int base = 0;
    sp.field04 = 0x41;
    sp.field10 = 0x419cbf;
    int dx = 0;
    bool second = false;
    for (;;) {
        sp.field14 = 0;
        void* rec = entryFastSprite(nullptr, headBig(vramLabel), &sp);
        m.sp[base] = rec;
        if (rec) { WU(rec, 0x20, 0x30); WU(rec, 0x24, 0x14); }
        setSprAttach(m.attach, base, rec, dx, dy);
        rec = entryFastSprite(nullptr, headBig(0x2f), &sp);
        m.sp[base + 1] = rec;
        if (rec) { WU(rec, 0x24, 0x14); WU(rec, 0x20, 8); WU(rec, 0x28, 0xf0); }
        setSprAttach(m.attach, base + 1, rec, dx + 0x57, dy);
        rec = entryFastSprite(nullptr, headBig(0x2f), &sp);
        m.sp[base + 2] = rec;
        if (rec) { WU(rec, 0x24, 0x14); WU(rec, 0x28, 0xf0); WU(rec, 0x20, 8); }
        setSprAttach(m.attach, base + 2, rec, dx + 0x81, dy);
        for (int k = 0; k < 6; ++k) {
            rec = entryFastSprite(nullptr, headBig(0x2f), &sp);
            m.sp[base + 3 + k] = rec;
            if (rec) WU(rec, 0x20, 0x18);
            setSprAttach(m.attach, base + 3 + k, rec, tbl[k] + 0x33 + dx, dy);
        }
        if (second) break;
        sp.field10 = 0x869661;
        second = true;
        vramLabel = 0x32;
        base = 9;
        dx = -0x14;
        dy = 0x18;
    }
}

// 0x1ce0c4 inDiatime: slide in to (463, 86)
inline void diaIn(DiatimeHud& m) {
    if (m.state != 1 && m.state != 4) return;
    if (m.move) setSprMoveTo(m.move, 0x1cf, 0x56);
    m.state = 2;
}

// 0x1ce0f4 outDiatime: slide out to (591, 86)
inline void diaOut(DiatimeHud& m) {
    if (static_cast<unsigned>(m.state - 2) < 2u) {
        if (m.move) setSprMoveTo(m.move, 0x24f, 0x56);
        m.state = 4;
    }
}

// 0x1ce120 freeDiatime
inline void diaFree(DiatimeHud& m) {
    diaCancelAll(m);
    m.state = 0;
}

// the digit cells of one row: hh mm ss of (t % 86400)
inline void diaDigits(void* const* d, int t) {
    const int v = t % 0x15180;
    const int mm = (v / 0x3c) % 0x3c;
    const int hh = v / 0xe10;
    if (d[0]) WI(d[0], 0x28, (hh / 10) * 0x18);
    if (d[1]) WI(d[1], 0x28, (hh % 10) * 0x18);
    if (d[2]) WI(d[2], 0x28, (mm / 10) * 0x18);
    if (d[3]) WI(d[3], 0x28, (mm % 10) * 0x18);
    if (d[4]) WI(d[4], 0x28, ((v % 0x3c) / 10) * 0x18);
    if (d[5]) WI(d[5], 0x28, ((v % 0x3c) % 10) * 0x18);
}

// 0x1cdb48 __update_drawtime
inline void diaUpdate(DiatimeHud& m) {
    if (m.dirty == 1) {
        diaDigits(&m.sp[3], m.sched);       // the scheduled row, only while dirty
        m.dirty = 0;
    }
    const int now = m.pNow ? *m.pNow : 0;
    diaDigits(&m.sp[12], now);              // the live row, every frame
    // the lateness tint of the live row (sprites 9..17): colpat (.data 0x5bc690)
    static const uint8_t colpat[4][3] = {{0x40, 0x9c, 0xa6}, {0x95, 0x95, 0x1e},
                                         {0xbd, 0x5d, 0x49}, {0x61, 0x96, 0x86}};
    uint32_t rgb;
    if (getUseItemNow(0) != 2 && getUseItemNow(1) != 2) {
        int band = getJudgeTimeColor(now - m.sched);
        if (band < 0) band = 0;
        if (band > 3) band = 3;
        rgb = (static_cast<uint32_t>(colpat[band][2]) << 16) |
              (static_cast<uint32_t>(colpat[band][1]) << 8) | colpat[band][0];
    } else {
        rgb = 0x686868u;                    // DAT_005bc6c0..c8 = 0x68 x3
    }
    static const uint32_t kOff[4] = {0x30, 0x38, 0x40, 0x48};
    for (int i = 9; i < 18; ++i) {
        void* rec = m.sp[i];
        if (!rec) continue;
        for (uint32_t off : kOff) WU(rec, off, (RU(rec, off) & 0xff000000u) | rgb);
    }
}

// 0x1ce160 procDiatime
inline void diaProc(DiatimeHud& m) {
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
        diaUpdate(m);
        m.fade += 8;
        if (m.fade > 0x80) m.fade = 0x80;
        break;
    case 3:
        diaUpdate(m);
        m.fade += 8;
        if (m.fade > 0x80) m.fade = 0x80;
        break;
    default:
        break;
    }
    const int master = r128(s->gameSpAnim * m.fade);
    for (int i = 0; i < m.nsp && i < 18; ++i) {
        void* rec = m.sp[i];
        if (!rec) continue;
        setAlphaWords(rec, static_cast<uint32_t>(r128(m.alpha[i] * master)) << 24);
    }
}

}  // namespace hudsp
}  // namespace dgf
