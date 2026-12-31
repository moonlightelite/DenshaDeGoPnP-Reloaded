// hud_speedmeter.h - the speed meter widget of the original HUD, ported from
// the original binary (Ghidra program `dgf` + BinaryNinja, cross-checked with
// the disassembly where the decompilers lose idioms).
//
//   0x1d28b8 setSpeedMeterType   0x1d28c4 setSpeedMeter   0x1d2320 __limitinit
//   0x1d2968 initSpeedMeter      0x1d3008 inSpeedMeter    0x1d303c outSpeedMeter
//   0x1d3068 freeSpeedMeter      0x1d30a8 procSpeedMeter
//   0x1d1d18 __meter_digital     0x1d2184 __meter_atc     0x1d22d0 __meter_normal
//   0x1d2558 __meter_circle      0x1d1c8c checkDisp_meter
//
// State block (original .bss 0x6d4bc8..0x6d4c97, one `_speedmeter`):
//   +0x00 speedmeter (layout type)   +0x04 &Speed  +0x08 &comLim  +0x0c &comLimNext
//   +0x10 &comAtc    +0x14 digit A   +0x18 digit B  +0x1c atc flash flag
//   +0x20 item flash +0x24 item flash counter  +0x28 state (1..4)  +0x2c atc blink
//   +0x30 fade (0..0x80)  +0x34 table row  +0x38 meter fn  +0x3c attach  +0x40 move
//   +0x44.. sprite[17]    +0x88 sprite count  alphatbl @0x6d4c58 (int[17]).
// The flash cells (+0x1c/+0x20/+0x24/+0x2c) stay in GameState (atcFlash /
// itemFlash / itemFlash2 / atcFlash2): setAtcFlash/resetAtcFlash/setItemFlash
// (0x1d290c..0x1d2958) already write them.
//
// What the layouts draw (Yamanote E231 = type 9, from gameDataAll[i]->
// train_data[0]+0x14, extracted from the ELF): the face (gamespman 4), the
// needle (vram 5, pivot 3,0x30), the hub (vram 3), the ATC marker (vram 7) and,
// through __limitinit, the limit label + digits (vram 0x31/0x30) and the
// limit pie (gamespman 0x15f + limit/5, tinted 0x1030a0).
#pragma once

// (2026-10-23) The record ops come from the cycle-free hud_recops.h FIRST
// (hud_common.h's game_loop.h include participates in an include cycle via
// the game_loop -> bg_renderer -> ... -> hud_gamesp chain; when this header
// is reached through that chain the cyclic hud_common.h include is a
// pragma-once no-op and RI/WI were undefined).
#include "hud_recops.h"
#include "hud_common.h"

#include <cmath>

namespace dgf {
namespace hudsp {

// spdmetertbl (0x5bda28): {float max km/h, int minAngle, int maxAngle} per type
// (angles are 12-bit turns: 0x1000 = 360 deg, 0 = pointing up).
struct SpdTblRow {
    float   vmax;
    int32_t minAng;
    int32_t maxAng;
};
inline const SpdTblRow* spdMeterTbl() {
    static const SpdTblRow t[10] = {
        {0.0f, 0, 0},
        {120.0f, -1566, 1530}, {140.0f, -1566, 1530}, {160.0f, -1566, 1530},
        {150.0f, -1566, 1250}, {220.0f, -1566, 1530}, {120.0f, -1566, 1530},
        {160.0f, -1566, 1530}, {120.0f, -1566, 1530}, {140.0f, -1566, 1530}};
    return t;
}

struct SpeedMeterHud {
    int type = 0;                         // 0x6d4bc8 speedmeter
    const float* pSpeed = nullptr;        // 0x6d4bcc
    const float* pLim = nullptr;          // 0x6d4bd0
    const float* pLimNext = nullptr;      // 0x6d4bd4
    const float* pAtc = nullptr;          // 0x6d4bd8
    int digA = 0;                         // 0x6d4bdc
    int digB = 0;                         // 0x6d4be0
    int state = 0;                        // 0x6d4bf0
    int fade = 0;                         // 0x6d4bf8
    const SpdTblRow* tbl = nullptr;       // 0x6d4bfc
    void (*fn)(SpeedMeterHud&, float) = nullptr;   // 0x6d4c00
    void* attach = nullptr;               // 0x6d4c04 (SprAttachGroup*)
    void* move = nullptr;                 // 0x6d4c08 (SprMoveEntry*)
    void* sp[17] = {};                    // 0x6d4c0c..0x6d4c4c
    int nsp = 0;                          // 0x6d4c50
    int alpha[20] = {};                   // alphatbl 0x6d4c58
};
inline SpeedMeterHud& smh() {
    static SpeedMeterHud m;
    return m;
}

// 0x1d28b8 setSpeedMeterType(int): the layout type of initSpeedMeter.
inline void setSpeedMeterTypeHud(int v) { smh().type = v; }

// 0x1d28c4 setSpeedMeter(int type, float* speed, float* lim, float* limNext, float* atc)
inline void setSpeedMeterHud(int type, const float* speed, const float* lim,
                             const float* limNext, const float* atc) {
    auto& m = smh();
    if (static_cast<unsigned>(type) < 10u) m.type = type;
    if (speed) m.pSpeed = speed;
    if (lim) m.pLim = lim;
    if (limNext) m.pLimNext = limNext;
    if (atc) m.pAtc = atc;
}

// 0x1d1c8c checkDisp_meter(): lecture mode always shows; otherwise optiondata+0.
inline bool checkDispMeter() {
    auto* s = nativeGameSession();
    if (!s) return false;
    if (s->gameStatus0 == 1) return true;
    return s->save.options.flag_00 != 0;
}

// ---------------------------------------------------------------------------
// The four per-frame meter functions (the 0x6d4c00 function pointer).
// ---------------------------------------------------------------------------

// The needle ease shared by __meter_normal (0x1d22d0) and __meter_atc
// (0x1d2184): target = (int)(speed * (maxAng - minAng) / max) + minAng
// (vcvt.s32.f32 truncates), needle.rot = (int)(cur + (target - cur) * 0.5).
inline void smEaseNeedle(const SpeedMeterHud& m, void* needle, float speed) {
    const SpdTblRow& t = *m.tbl;
    const float span = static_cast<float>(t.maxAng - t.minAng);
    const int target = static_cast<int>((speed * span) / t.vmax) + t.minAng;
    const float cur = static_cast<float>(RI(needle, 0x64));
    const float d = static_cast<float>(target) - cur;
    WI(needle, 0x64, static_cast<int>(cur + d * 0.5f));
}

// 0x1d22d0 __meter_normal (types 1,2,3,7): the needle only (sprite[13]).
inline void smMeterNormal(SpeedMeterHud& m, float speed) {
    if (!m.tbl || !m.sp[13]) return;
    smEaseNeedle(m, m.sp[13], speed);
}

// 0x1d2184 __meter_atc (types 6,8,9): the needle (sprite[13]) eases to the
// speed; the ATC marker (sprite[15]) jumps to the ATC limit angle and, while
// the ATC flash flag (0x6d4be4) is 1, pulses its colour with the 60-frame
// counter (0x6d4bf4), otherwise sits at the neutral 0x808080.
inline void smMeterAtc(SpeedMeterHud& m, float speed) {
    auto* s = nativeGameSession();
    if (!s || !m.tbl || !m.sp[13] || !m.sp[15]) return;
    const SpdTblRow& t = *m.tbl;
    const float atc = m.pAtc ? *m.pAtc : 0.0f;
    const float span = static_cast<float>(t.maxAng - t.minAng);
    void* needle = m.sp[13];
    void* marker = m.sp[15];
    smEaseNeedle(m, needle, speed);
    const int tgtAtc = t.minAng + static_cast<int>((span * atc) / t.vmax);   // 0x1d21c4..0x1d21da
    WI(marker, 0x64, tgtAtc);
    int cnt = s->atcFlash2;                                                  // 0x6d4bf4
    static const uint32_t kOff[4] = {0x30, 0x38, 0x40, 0x48};
    if (s->atcFlash == 1) {                                                  // [r0,#0x1c] == 1
        const uint32_t v = static_cast<uint32_t>((cnt * 0x80) / 0x3c);
        const uint32_t rgb = (v << 16) | (v << 8) | v;
        for (uint32_t off : kOff) WU(marker, off, (RU(marker, off) & 0xff000000u) | rgb);
    } else {
        for (uint32_t off : kOff) WU(marker, off, (RU(marker, off) & 0xff000000u) | 0x808080u);
    }
    ++cnt;
    if (cnt > 0x3c) cnt = 0;
    s->atcFlash2 = cnt;
}

// 0x1d1d18 __meter_digital (type 0): the three big digits (sprite[13..15],
// 0x20 px strip cells) + their x spacing, and the colour band against the
// limit: gold 0x6c6040 (no limit / below), teal 0x2c7878 (limit-3 <= v < limit+1),
// blue 0x202464 (over).
inline void smMeterDigital(SpeedMeterHud& m, float speed) {
    if (!m.sp[13] || !m.sp[14] || !m.sp[15] || !m.sp[12] || !m.attach) return;
    void* r13 = m.sp[13];
    void* r14 = m.sp[14];
    void* r15 = m.sp[15];
    const int v = static_cast<int>(speed);
    WU(r13, 0x20, 0x20);
    const int q = v / 10;
    WI(r13, 0x28, (v % 10) * 0x20);
    if (q == 0) {
        WU(r14, 0x20, 0);
        WU(r15, 0x20, 0);
    } else {
        WI(r14, 0x28, (q % 10) * 0x20);
        WU(r14, 0x20, 0x20);
        const int h = (q / 10) % 10;
        if (h != 0 || q / 10 != 0) {
            WI(r15, 0x28, h * 0x20);
            WU(r15, 0x20, 0x20);
        } else {
            WU(r15, 0x20, 0);
        }
    }
    SprSub* subs = grpSubs(m.attach);
    if (subs) {
        if (speed < 10.0f) {
            subs[0xd].dx = 0x28;
        } else if (speed < 100.0f) {
            subs[0xd].dx = 0x38;
            subs[0xe].dx = 0x1c;
        } else {
            subs[0xd].dx = 0x44;
            subs[0xe].dx = 0x28;
            subs[0xf].dx = 0xc;
        }
    }
    const float lim = m.pLim ? *m.pLim : 0.0f;
    uint32_t rgb = 0x6c6040u;
    if (0.0f < lim) {
        const float d = speed - lim;
        if (d >= -3.0f) rgb = (d < 1.0f) ? 0x2c7878u : 0x202464u;
    }
    static const uint32_t kOff[4] = {0x30, 0x38, 0x40, 0x48};
    void* recs[4] = {m.sp[12], r13, r14, r15};
    for (void* r : recs)
        for (uint32_t off : kOff) WU(r, off, (RU(r, off) & 0xff000000u) | rgb);
}

// 0x1d2558 __meter_circle (types 4,5): three 10 px digits (sprite[14..16]) and
// the pie polygons of the sweep. The polygons go through entryFastBox1; in
// this ARM build the box pool's emission path is dead (poly_sort.h:
// WinGetCommonPacket returns 0), so they are built for fidelity of state only.
inline void smMeterCircle(SpeedMeterHud& m, float speed) {
    auto* s = nativeGameSession();
    if (!s || !m.tbl || !m.sp[14] || !m.sp[15] || !m.sp[16] || !m.move) return;
    const SpdTblRow& t = *m.tbl;
    int poly[19];                        // _regpoly (memset 0x4c)
    std::memset(poly, 0, sizeof(poly));
    const int v = static_cast<int>(speed);
    poly[0] = 0x1000;
    void* d0 = m.sp[14];
    void* d1 = m.sp[15];
    void* d2 = m.sp[16];
    WU(d0, 0x20, 10);
    const int q = v / 10;
    WI(d0, 0x28, (v % 10) * 10);
    if (q == 0) {
        WU(d1, 0x20, 0);
        WU(d2, 0x20, 0);
    } else {
        WI(d1, 0x28, (q % 10) * 10);
        WU(d1, 0x20, 10);
        const int h = (q / 10) % 10;
        if (h != 0 || q / 10 != 0) {
            WU(d2, 0x20, 10);
            WI(d2, 0x28, h * 10);
        } else {
            WU(d2, 0x20, 0);
        }
    }
    const int master = r128(gameSpAnim() * m.fade);
    float sp2 = speed;
    float factor = 0.0f;
    float fsub = 0.0f;
    if (master < 0x69) {
        sp2 = 0.0f;
    } else {
        factor = 0.041666668f;
        fsub = static_cast<float>(master - 0x68);
    }
    if (master > 0x68) {
        sp2 = sp2 * factor;
        sp2 = sp2 * fsub;
    }
    poly[4] = static_cast<int32_t>(0x80207080u);
    const float span = static_cast<float>(t.maxAng - t.minAng);
    const int ang = static_cast<int>((sp2 * span) / t.vmax) + t.minAng;      // uVar8
    float px = 0.0f, pz = 0.0f;
    getTransPosXZ(&px, &pz, one2pi(t.minAng), 54.0f);
    poly[1] = 0x4b;
    poly[8] = 0;
    poly[9] = 0;
    poly[2] = static_cast<int>(px);
    poly[3] = static_cast<int>(pz);
    if (ang < -0x400) {
        getTransPosXZ(&px, &pz, one2pi(ang), 54.0f);
        poly[5] = static_cast<int>(px);
        poly[6] = static_cast<int>(pz);
        poly[11] = poly[5];
        poly[12] = poly[6];
    } else {
        poly[6] = 0;
        getTransPosXZ(&px, &pz, one2pi(ang & (ang >> 31)), 54.0f);
        poly[5] = -0x36;
        poly[11] = static_cast<int>(px);
        poly[12] = static_cast<int>(pz);
    }
    auto* mv = static_cast<dgf::SprMoveEntry*>(m.move);
    int baseX = *mv->pX + 0x3a;
    int baseY = *mv->pY + 0x3a;
    poly[2] += baseX;  poly[5] += baseX;  poly[8] += baseX;  poly[11] += baseX;
    poly[3] += baseY;  poly[6] += baseY;  poly[9] += baseY;  poly[12] += baseY;
    entryFastBox1(nullptr, poly);
    if (ang >= 0) {
        poly[2] = 0;
        poly[8] = 0;
        poly[9] = 0;
        poly[3] = -0x36;
        int py = 0;
        if (ang < 0x400) {
            getTransPosXZ(&px, &pz, one2pi(ang), 54.0f);
            poly[5] = static_cast<int>(px);
            py = static_cast<int>(pz);
            poly[11] = poly[5];
            poly[12] = py;
        } else {
            py = 0;
            int a2 = 0x800;
            if (ang < 0x801) a2 = ang;
            getTransPosXZ(&px, &pz, one2pi(a2), 54.0f);
            poly[5] = 0x36;
            poly[11] = static_cast<int>(px);
            poly[12] = static_cast<int>(pz);
        }
        baseX = *mv->pX + 0x3a;
        baseY = *mv->pY + 0x3a;
        poly[2] += baseX;  poly[5] += baseX;  poly[8] += baseX;  poly[11] += baseX;
        poly[3] += baseY;  poly[6] = baseY + py;  poly[9] += baseY;  poly[12] += baseY;
        entryFastBox1(nullptr, poly);
    }
}

// ---------------------------------------------------------------------------
// __limitinit (0x1d2320): the limit digits / "limit" label / pie for the
// current limit (k = 0) and the next limit (k = 1).
// ---------------------------------------------------------------------------
inline void smLimitInit(SpeedMeterHud& m, int param_1) {
    static RegSprite sp = {0, 0, 0, 0, 0x808080, 0, 0, 0, 0x1000, 0x1000, 0};   // .data 0x5bd9f8
    static const int limspno[2] = {0, 6};                                       // 0x429b90
    for (int k = 0; k < 2; ++k) {
        sp.field04 = 0x46;
        sp.flags = 0;
        const int base = limspno[k];
        void* rec;
        if (k == 0) {
            sp.field10 = 0x4068cc;
            rec = entryFastSprite(nullptr, headBig(0x31), &sp);
            m.sp[base] = rec;
            if (rec) WU(rec, 0x24, 0x11);
        } else {
            sp.field10 = 0x2ca4c2;
            rec = entryFastSprite(nullptr, headBig(0x31), &sp);
            m.sp[base] = rec;
            if (rec) {
                WU(rec, 0x2c, 0x11);
                WU(rec, 0x24, 0x11);
            }
        }
        setSprAttach(m.attach, base, rec, 0, -0x15);
        rec = entryFastSprite(nullptr, headBig(0x30), &sp);
        m.sp[base + 1] = rec;
        if (rec) {
            WU(rec, 0x28, 0xf0);
            WU(rec, 0x20, 0x20);
        }
        setSprAttach(m.attach, base + 1, rec, 0, -0x18);
        sp.flags = 0;
        for (int j = 0; j < 3; ++j) {
            rec = entryFastSprite(nullptr, headBig(0x30), &sp);
            m.sp[base + 2 + j] = rec;
            if (rec) {
                WU(rec, 0x28, 0);
                WU(rec, 0x20, 0x18);
            }
            setSprAttach(m.attach, base + 2 + j, rec, 0, -0x18);
        }
        if (param_1 != 0) {
            sp.flags = 0x8000;
            sp.field04 = k + 0x48;
            sp.field10 = 0x1030a0;
            rec = entryFastSprite(nullptr, headMem(0x146), &sp);
            m.sp[base + 5] = rec;
            setSprAttach(m.attach, base + 5, rec, 0, 0);
        }
        for (int a = 0; a <= 5; ++a) m.alpha[base + a] = 0;
    }
}

// ---------------------------------------------------------------------------
// initSpeedMeter (0x1d2968)
// ---------------------------------------------------------------------------
inline void smInitCommon(SpeedMeterHud& m, int count) {
    m.nsp = count;
    m.attach = entrySprAttachID(-1, -0xb0, 0x184, count);
    auto* g = grp(m.attach);
    m.move = g ? entrySprMoveSlowdown(&g->base_x, &g->base_y, g->base_x, g->base_y, 0.2f)
               : nullptr;
}

inline void smCancelAll(SpeedMeterHud& m) {
    cancelSprAttach(&m.attach);
    cancelSprMove(&m.move);
    for (int i = 0; i < 17; ++i)
        if (m.sp[i]) cancelSprite(&m.sp[i]);
}

inline void smInit(SpeedMeterHud& m) {
    static RegSprite sp = {0, 0, 0, 0, 0x808080, 0, -1, -1, 0x1000, 0x1000, 0};   // .data 0x5bdaa0
    smCancelAll(m);
    if (m.type == 0) {
        m.tbl = nullptr;
        m.fade = 0;
        m.state = 1;
        smInitCommon(m, 0x10);
        sp.field04 = 0x46;
        for (int i = 0xd; i != 0x10; ++i) {
            sp.flags = 0;
            void* rec = entryFastSprite(nullptr, headBig(0xe), &sp);
            m.sp[i] = rec;
            if (rec) {
                WU(rec, 0x28, 0);
                WU(rec, 0x20, 0x20);
            }
            setSprAttach(m.attach, i, rec, 8, 0x16);
        }
        sp.field04 = 0x47;
        sp.flags = 0;
        void* rec = entryFastSprite(nullptr, headBig(0xd), &sp);
        m.sp[0xc] = rec;
        setSprAttach(m.attach, 0xc, rec, 0x21, 0x4c);
        for (int i = 12; i <= 15; ++i) m.alpha[i] = 0x70;
        smLimitInit(m, m.type);
        m.fn = smMeterDigital;
        return;
    }
    m.fade = 0;
    m.state = 1;
    m.tbl = &spdMeterTbl()[m.type];
    switch (m.type) {
    case 1: case 2: case 3: case 7: {
        smInitCommon(m, 0xf);
        int vramNeedle, gsm;
        if (m.type == 7) { vramNeedle = 8; gsm = 7; }
        else if (m.type == 1) { vramNeedle = 5; gsm = 0; }
        else { gsm = (m.type == 2) ? 3 : 6; vramNeedle = 5; }
        sp.field04 = 0x4b;
        sp.flags = 0x8000;
        sp.cropWidth = 0;
        sp.cropHeight = 0;
        void* face = entryFastSprite(nullptr, headMem(gsm), &sp);
        m.sp[0xc] = face;
        setSprAttach(m.attach, 0xc, face, 0, 0);
        sp.flags = 0;
        sp.cropHeight = (m.type == 7) ? 0x36 : 0x30;
        sp.field04 = 0x47;
        sp.cropWidth = 3;
        void* needle = entrySprite(nullptr, headBig(vramNeedle), &sp);
        m.sp[0xd] = needle;
        setSprAttach(m.attach, 0xd, needle, 0x39, 0x39);
        sp.cropWidth = -999;
        sp.cropHeight = -999;
        sp.flags = 0;
        sp.field04 = 0x46;
        void* hub = entrySprite(nullptr, headBig(3), &sp);
        m.sp[0xe] = hub;
        setSprAttach(m.attach, 0xe, hub, 0x3d, 0x3a);
        if (face) colorWords(face, 0x606060, 0x484848, 0x484848, 0x303030);
        if (hub) colorWords(hub, 0x606060, 0x303030, 0x303030, 0);
        m.alpha[14] = 0x80; m.alpha[13] = 0x80; m.alpha[12] = 0x80;
        smLimitInit(m, m.type);
        m.fn = smMeterNormal;
        return;
    }
    case 4: case 5: {
        smInitCommon(m, 0x11);
        const int gsm = (m.type == 4) ? 5 : 8;
        sp.field04 = 0x4b;
        sp.flags = 0x4000;
        int r8 = 0x42;
        sp.cropWidth = 0;
        sp.cropHeight = 0;
        void* face = entryFastSprite(nullptr, headMem(gsm), &sp);
        m.sp[0xc] = face;
        setSprAttach(m.attach, 0xc, face, 0, 0);
        sp.field04 = 0x4c;
        sp.flags = 0;
        sp.cropWidth = 0;
        sp.cropHeight = 0;
        void* ring = entrySprite(nullptr, headBig(0xa), &sp);
        m.sp[0xd] = ring;
        setSprAttach(m.attach, 0xd, ring, 0x12, 0x16);
        for (int i = 0xe; i != 0x11; ++i) {
            sp.flags = 0;
            sp.field04 = 0x49;
            void* rec = entryFastSprite(nullptr, headBig(0xb), &sp);
            m.sp[i] = rec;
            if (rec) {
                WU(rec, 0x20, 0x10);
                WU(rec, 0x28, 0);
            }
            setSprAttach(m.attach, i, rec, r8, 0x54);
            r8 -= 0xd;
        }
        if (face) colorWords(face, 0x606060, 0x393939, 0x393939, 0x131313);
        for (int i = 12; i <= 16; ++i) m.alpha[i] = 0x80;
        smLimitInit(m, m.type);
        m.fn = smMeterCircle;
        return;
    }
    case 6: case 8: case 9: {
        smInitCommon(m, 0x10);
        int gsm, vramNeedle, vramMarker;
        if (m.type == 8) { gsm = 2; vramMarker = 6; vramNeedle = 5; }
        else if (m.type == 6) { vramMarker = 6; gsm = 1; vramNeedle = 4; }
        else { vramMarker = 7; gsm = 4; vramNeedle = 5; }
        sp.field04 = 0x4b;
        sp.flags = 0x8000;
        sp.cropWidth = 0;
        sp.cropHeight = 0;
        void* face = entryFastSprite(nullptr, headMem(gsm), &sp);
        m.sp[0xc] = face;
        setSprAttach(m.attach, 0xc, face, 0, 0);
        sp.cropHeight = 0x30;
        sp.flags = 0;
        sp.field04 = 0x47;
        sp.cropWidth = 3;
        void* needle = entrySprite(nullptr, headBig(vramNeedle), &sp);
        m.sp[0xd] = needle;
        setSprAttach(m.attach, 0xd, needle, 0x39, 0x39);
        sp.cropWidth = -999;
        sp.cropHeight = -999;
        sp.flags = 0;
        sp.field04 = 0x46;
        void* hub = entrySprite(nullptr, headBig(3), &sp);
        m.sp[0xe] = hub;
        setSprAttach(m.attach, 0xe, hub, 0x3d, 0x3a);
        sp.cropWidth = 7;
        sp.cropHeight = 0x3a;
        sp.flags = 0x40000000;
        sp.field04 = 0x46;
        void* marker = entrySprite(nullptr, headBig(vramMarker), &sp);
        m.sp[0xf] = marker;
        setSprAttach(m.attach, 0xf, marker, 0x39, 0x3a);
        if (face) colorWords(face, 0x606060, 0x484848, 0x484848, 0x303030);
        if (hub) colorWords(hub, 0x606060, 0x303030, 0x303030, 0);
        for (int i = 12; i <= 15; ++i) m.alpha[i] = 0x80;
        smLimitInit(m, m.type);
        m.fn = smMeterAtc;
        return;
    }
    default:
        return;
    }
}

// 0x1d3008 inSpeedMeter: (re)start the slide-in toward (-48, 260).
inline void smIn(SpeedMeterHud& m) {
    if (m.state != 1 && m.state != 4) return;
    m.state = 2;
    if (m.move) setSprMoveTo(m.move, -48, 0x104);
}

// 0x1d303c outSpeedMeter: slide back out to (-176, 388) and fade.
inline void smOut(SpeedMeterHud& m) {
    if (static_cast<unsigned>(m.state - 2) < 2u) {
        m.state = 4;
        if (m.move) setSprMoveTo(m.move, -176, 0x184);
    }
}

// 0x1d3068 freeSpeedMeter
inline void smFree(SpeedMeterHud& m) {
    smCancelAll(m);
    m.state = 0;
}

// ---------------------------------------------------------------------------
// procSpeedMeter (0x1d30a8)
// ---------------------------------------------------------------------------
inline void smProc(SpeedMeterHud& m) {
    auto* s = nativeGameSession();
    if (!s) return;
    const int anim = s->gameSpAnim;
    float speed = m.pSpeed ? *m.pSpeed : 0.0f;
    if (m.tbl && speed > m.tbl->vmax) speed = m.tbl->vmax;   // vcmpe/vmov.hi
    auto* mv = static_cast<dgf::SprMoveEntry*>(m.move);
    switch (m.state) {
    case 1:
        if (mv && mv->done == 1) m.state = 4;
        [[fallthrough]];
    case 4:
        m.fade -= 8;
        if (m.fade < 0) m.fade = 0;
        break;
    case 2:
        if (mv && mv->done == 1) m.state = 3;
        m.fade += 8;
        if (m.fade > 0x80) m.fade = 0x80;
        if (m.fn) m.fn(m, speed);
        break;
    case 3: {
        m.fade += 8;
        if (m.fade > 0x80) m.fade = 0x80;
        if (m.fn) m.fn(m, speed);
        static const int limspno[2] = {0, 6};                       // 0x429b98
        int target[2];
        target[0] = m.pLim ? static_cast<int>(*m.pLim) : 0;        // (int)*DAT_006d4bd0
        target[1] = m.pLimNext ? static_cast<int>(*m.pLimNext) : 0;
        int loc60 = -0x20, loc48 = -0x50, loc44 = -0x44, loc40 = -0x34;
        SprSub* subs = grpSubs(m.attach);
        for (int k = 0; k < 2; ++k) {
            const int tv = target[k];
            const int base = limspno[k];
            int* cur;
            bool fadeIn;
            if (k == 0) {
                cur = &m.digA;
                fadeIn = (tv != 0);
            } else {
                cur = &m.digB;
                if (tv == 0) fadeIn = false;
                else if (m.digA > 0x86 || target[1] < target[0]) fadeIn = true;
                else fadeIn = false;
            }
            int a;
            if (fadeIn) {                                           // LAB_001d327a
                a = m.alpha[base] + 8;
                if (a < 0x61) {
                    m.alpha[base] = a;
                } else {
                    a = 0x60;
                    m.alpha[base] = 0x60;
                }
                const int c = *cur;
                if (tv != c) {
                    if (tv < c) {
                        a = m.alpha[base];
                        *cur = c - 5;
                        if (c - 5 < tv) *cur = tv;
                    } else {
                        *cur = c + 5;
                        if (tv < c + 5) *cur = tv;
                        a = m.alpha[base];
                    }
                }
            } else {                                                // LAB_001d340a
                a = m.alpha[base] - 8;
                if (a < 0) {
                    a = 0;
                    m.alpha[base] = 0;
                    *cur = 0x87;
                } else {
                    m.alpha[base] = a;
                }
            }
            m.alpha[base + 1] = a;
            const int base3 = base + 3, base4 = base + 4;
            m.alpha[base + 2] = m.alpha[base];
            m.alpha[base3] = m.alpha[base];
            m.alpha[base4] = m.alpha[base];
            a = m.alpha[base];
            if (subs) {
                subs[base].dx = loc60 - 0x62 + a;
                if (k == 0) {
                    // dy = -(alphatbl[6] / 4): the compiler's signed /4 (0x1d3696..0x1d36ae)
                    const int a6 = m.alpha[6];
                    const int dy = -((a6 < 0 ? a6 + 3 : a6) >> 2);
                    subs[base].dy = dy - 0x15;
                    const int dy2 = dy - 0x18;
                    subs[base + 1].dx = loc60 + a;  subs[base + 1].dy = dy2;
                    subs[base + 2].dx = loc40 + a;  subs[base + 2].dy = dy2;
                    subs[base3].dx = loc44 + a;     subs[base3].dy = dy2;
                    subs[base4].dx = a + loc48;     subs[base4].dy = dy2;
                } else {
                    subs[base + 1].dx = loc60 + a;
                    subs[base + 2].dx = loc40 + a;
                    subs[base3].dx = loc44 + a;
                    subs[base4].dx = a + loc48;
                }
            }
            // the digits (sprites base+2 / base+3 / base+4): ones, tens, hundreds
            void* r2 = m.sp[base + 2];
            void* r3 = m.sp[base3];
            void* r4 = m.sp[base4];
            const int val = *cur;
            if (r2) {
                WU(r2, 0x20, 0x18);
                const int q = val / 10;
                WI(r2, 0x28, (val % 10) * 0x18);
                if (q == 0) {
                    if (r3) WU(r3, 0x20, 0);
                    if (r4) WU(r4, 0x20, 0);
                } else {
                    if (r3) {
                        WI(r3, 0x28, (q % 10) * 0x18);
                        WU(r3, 0x20, 0x18);
                    }
                    const int h = (q / 10) % 10;
                    if (h == 0 && q / 10 == 0) {
                        if (r4) WU(r4, 0x20, 0);
                    } else if (r4) {
                        WI(r4, 0x28, h * 0x18);
                        WU(r4, 0x20, 0x18);
                    }
                }
            }
            // the pie / circle art (sprite[base+5], 0x6d4c20 + base*4): swapped to the
            // style-and-limit specific head
            void* pie = m.sp[base + 5];
            if (pie) {
                if (*cur == 0x87) {
                    m.alpha[base + 5] = 0;
                } else {
                    int idx = *cur / 5;
                    m.alpha[base + 5] = m.alpha[base] / 2;
                    switch (m.type) {
                    case 1: case 6: case 8: idx += 0x145; break;
                    case 2: case 9: idx += 0x15f; break;
                    case 3: case 7: idx += 0x193; break;
                    case 4: idx += 0x179; break;
                    case 5: idx += 0x1ad; break;
                    default: idx -= 1;
                    }
                    WU(pie, 0x50, spRegisterHandle(headMem(idx)));
                }
            }
            loc60 += 0x40;
            loc40 += 0x40;
            loc44 += 0x40;
            loc48 += 0x40;
        }
        // the overspeed warning icon
        if (s->itemFlash != 0) {
            if (s->itemFlash2 < 0x3d) {
                void* face = m.sp[0xc];
                const uint16_t* head = face ? recHead(face) : nullptr;
                if (face && head && subs) {
                    auto* g = grp(m.attach);
                    // __itemflush(_speedmeter*)::sp (.data 0x5bdad0): crop -1 = centred
                    static RegSprite w = {0, 0, 0, 0, 0x808080, 0, -1, -1, 0x1000, 0x1000, 0};
                    w.field10 = static_cast<int32_t>(RU(face, 0x30));
                    w.field14 = static_cast<int32_t>(RU(face, 0x34));
                    const int w0 = static_cast<int16_t>(head[1]);
                    const int h0 = static_cast<int16_t>(head[2]);
                    w.field08 = g->base_x + subs[0xc].dx + ((w0 + (w0 >> 31)) >> 1);
                    w.field0c = g->base_y + subs[0xc].dy + ((h0 + (h0 >> 31)) >> 1);
                    w.field04 = RI(face, 0x08) - 1;
                    w.flags = RU(face, 0x0c) & 0xc000u;
                    void* ic = entrySprite1(nullptr, const_cast<uint16_t*>(head), &w);
                    if (ic) {
                        const int sc = (m.type == 0) ? 0x1800 : 0x1100;
                        WI(ic, 0x60, sc);
                        WI(ic, 0x5c, sc);
                        const int prod = anim * (0x80 - (s->itemFlash2 * 0x80) / 0x3c);
                        const uint32_t v = static_cast<uint32_t>(r128(prod));
                        const uint32_t word = (v << 24) | 0x606060u;
                        WU(ic, 0x30, word); WU(ic, 0x34, 0);
                        WU(ic, 0x38, word); WU(ic, 0x3c, 0);
                        WU(ic, 0x40, word); WU(ic, 0x44, 0);
                        WU(ic, 0x48, word); WU(ic, 0x4c, 0);
                    }
                }
            }
            ++s->itemFlash2;
            if (s->itemFlash2 > 0x77) s->itemFlash2 = 0;
        }
        break;
    }
    default:
        break;
    }
    // epilogue: alpha = round(alphatbl[i] * round(anim*fade/128) / 128) in the
    // high byte of the four colour words, every live sprite of the widget.
    const int master = r128(anim * m.fade);
    for (int i = 0; i < m.nsp && i < 17; ++i) {
        void* rec = m.sp[i];
        if (!rec) continue;
        const uint32_t a = static_cast<uint32_t>(r128(m.alpha[i] * master)) << 24;
        setAlphaWords(rec, a);
    }
}

}  // namespace hudsp
}  // namespace dgf
