// hud_life.h - the life gauge (the row of ten "passenger" icons at the upper
// right) of the original HUD, ported from the original binary (Ghidra + BN).
//
//   0x1d0fd8 setLifeInfo   0x1d0fe8 initLife   0x1d11c0 inLife   0x1d11f0 outLife
//   0x1d121c freeLife      0x1d1254 procLife
//
// State block (.bss 0x6d4b18..0x6d4b93): +0x00 state (`Points`: 1 hidden/out,
// 2 sliding in, 3 shown, 4 sliding/fading out)  +0x04 fade (0..0x80)
// +0x0c hold counter  +0x14 &life (setLifeInfo)  +0x18 displayed value (damped
// +-1 per frame toward *life)  +0x1c maxLife  +0x20 attach  +0x24 move
// +0x28.. sprite[20] (+0x78 count = 0x14): sprites 0..9 are the coloured
// fills (depth 0x41, height = icon height * share / 10, anchored at the
// bottom through the attach dy), sprites 10..19 are the dark backing icons
// (depth 0x42, colour 0x0a0a0a). Texture: the 24x22 person icon, vram id 0x2b.
// alphatbl is .data (0x5bd990): {0x6c x10, 0x30 x10} (initLife overwrites the
// back row from the initial life).
// The colour of the fills is a two-piece linear ramp keyed on the DISPLAYED
// value against maxLife/2: red-ish at low life, through green, to cyan at 100.
#pragma once

#include "hud_common.h"

namespace dgf {
namespace hudsp {

struct LifeHud {
    int state = 0;                // 0x6d4b18 Points
    int fade = 0;                 // 0x6d4b1c
    int hold = 0;                 // 0x6d4b24
    const int* pLife = nullptr;   // 0x6d4b2c
    int disp = 0;                 // 0x6d4b30
    int maxLife = 0;              // 0x6d4b34
    void* attach = nullptr;       // 0x6d4b38
    void* move = nullptr;         // 0x6d4b3c
    void* sp[20] = {};            // 0x6d4b40..0x6d4b8c
    int nsp = 0;                  // 0x6d4b90
    int alpha[20] = {0x6c, 0x6c, 0x6c, 0x6c, 0x6c, 0x6c, 0x6c, 0x6c, 0x6c, 0x6c,
                     0x30, 0x30, 0x30, 0x30, 0x30, 0x30, 0x30, 0x30, 0x30, 0x30};   // .data 0x5bd990
};
inline LifeHud& lifeh() {
    static LifeHud m;
    return m;
}

// 0x1d0fd8 setLifeInfo(int* life, int maxLife)
inline void setLifeInfoHud(const int* life, int maxLife) {
    auto& m = lifeh();
    m.pLife = life;
    m.maxLife = maxLife;
}

inline void lifeCancelAll(LifeHud& m) {
    cancelSprAttach(&m.attach);
    cancelSprMove(&m.move);
    for (int i = 0; i < 20; ++i)
        if (m.sp[i]) cancelSprite(&m.sp[i]);
}

// 0x1d0fe8 initLife
inline void lifeInit(LifeHud& m) {
    static RegSprite sp = {0, 0, 0, 0, 0x808080, 0, -999, -999, 0x1000, 0x1000, 0};   // .data 0x5bd960
    lifeCancelAll(m);
    m.nsp = 0x14;
    m.state = 1;                       // Points = 1
    m.fade = 0;
    m.hold = 0;
    m.disp = 0;
    int remaining = m.maxLife;         // iVar10 = DAT_006d4b34 (read after the cancel loop)
    m.attach = entrySprAttachID(-1, 0x2e7, 0x39, 0x14);
    auto* g = grp(m.attach);
    m.move = g ? entrySprMoveSlowdown(&g->base_x, &g->base_y, g->base_x, g->base_y, 0.2f)
               : nullptr;
    sp.field04 = 0x41;
    int dx = 0xb4;
    for (int i = 0; i < 10; ++i) {
        void* rec = entryFastSprite(nullptr, headBig(0x2b), &sp);
        m.sp[i] = rec;
        setSprAttach(m.attach, i, rec, dx, 0);
        dx -= 0x14;
    }
    sp.field04 = 0x42;
    dx = 0xb4;
    for (int i = 10; i < 20; ++i) {
        void* rec = entryFastSprite(nullptr, headBig(0x2b), &sp);
        m.sp[i] = rec;
        setSprAttach(m.attach, i, rec, dx, 0);
        int a = 0x30;
        if (remaining < 1) a = 0;
        else remaining -= 10;
        dx -= 0x14;
        if (rec) {
            static const uint32_t kOff[4] = {0x30, 0x38, 0x40, 0x48};
            for (uint32_t off : kOff) WU(rec, off, (RU(rec, off) & 0xff000000u) | 0x0a0a0au);
        }
        m.alpha[i] = a;
    }
}

// 0x1d11c0 inLife: slide in to (443, 57)
inline void lifeIn(LifeHud& m) {
    if (m.state != 1 && m.state != 4) return;
    if (m.move) setSprMoveTo(m.move, 0x1bb, 0x39);
    m.state = 2;
}

// 0x1d11f0 outLife: slide out to (743, 57), fade
inline void lifeOut(LifeHud& m) {
    if (static_cast<unsigned>(m.state - 2) < 2u) {
        if (m.move) setSprMoveTo(m.move, 0x2e7, 0x39);
        m.state = 4;
    }
}

// 0x1d121c freeLife
inline void lifeFree(LifeHud& m) {
    lifeCancelAll(m);
    m.state = 0;
}

// 0x1d1254 procLife
inline void lifeProc(LifeHud& m) {
    auto* s = nativeGameSession();
    if (!s) return;
    const int anim = s->gameSpAnim;
    int master;                        // r10_1: the alpha base of the back row
    switch (m.state) {
    case 1:
        if (moveDone(m.move)) m.state = 4;
        [[fallthrough]];
    case 4:
        m.fade -= 8;
        if (m.fade < 0) {
            m.fade = 0;
            master = 0;
        } else {
            master = r128(anim * m.fade);
        }
        break;
    case 2:
    case 3: {
        if (m.state == 2 && moveDone(m.move)) m.state = 3;
        int target = 100;
        if (m.pLife) target = *m.pLife;
        int v;
        if (m.disp == target) {
            if (m.hold != 0) --m.hold;
            v = target;
        } else {
            if (m.hold == 0) m.hold = 0x14;
            v = (target < m.disp) ? m.disp - 1 : m.disp + 1;
        }
        if (v >= 100) v = 100;
        if (v < 0) v = 0;                                   // uVar8 & ~(v >> 31)
        const int half = m.maxLife / 2;                     // (x + (x>>31)) >> 1 == x/2
        const int fadeOld = m.fade;
        const int prod = anim * fadeOld;
        const int alphaBase = (prod < 0 ? prod + 0x7f : prod);   // r8_7 / iVar16 (not yet >> 7)
        m.disp = v;
        for (int i = 0; i < 10; ++i)
            if (m.sp[i]) WU(m.sp[i], 0x24, 0);
        SprSub* subs = grpSubs(m.attach);
        int remain = v;
        int idx = 0;
        // colour of the fills: the ramp is identical for all icons (it depends on v)
        uint32_t cr, cg, cb;
        if (v < half) {
            cr = static_cast<uint32_t>((v * -8) / half + 0x80);
            cg = static_cast<uint32_t>(((v * 0x60) / half + 0x20) << 8);
            cb = 0;
        } else {
            cr = static_cast<uint32_t>(((v - half) * -0x58) / half + 0x78);
            cb = static_cast<uint32_t>((((v - half) * 0x80) / half) << 16);
            cg = 0x8000u;
        }
        do {
            const int share = (remain < 0xb) ? remain : 10;
            void* rec = m.sp[idx];
            if (rec && subs) {
                const uint16_t* head = recHead(rec);
                const int iconH = head ? static_cast<int16_t>(head[2]) : 0;
                const int prodH = share * iconH;
                const int fillH = prodH / 10;
                const int dy = iconH - fillH;
                subs[idx].dy = (share == 10) ? dy : dy - 1;
                WU(rec, 0x24, static_cast<uint32_t>(fillH));
                const uint32_t a = static_cast<uint32_t>(r128(m.alpha[idx] * (alphaBase >> 7))) << 24;
                WU(rec, 0x30, ((cg | cb | cr) & 0xffffffu) | a);
                WU(rec, 0x34, RU(rec, 0x34));
                WU(rec, 0x38, (RU(rec, 0x38) & 0xffffffu) | a);
                WU(rec, 0x40, (RU(rec, 0x40) & 0xffffffu) | a);
                WU(rec, 0x48, (RU(rec, 0x48) & 0xffffffu) | a);
            }
            remain -= 10;
            ++idx;
            if (remain == v - 100 || remain < 0) break;
        } while (idx < 10);
        // fade up
        int newFade = fadeOld + 8;
        int base;
        if (newFade <= 0x80) base = prod + anim * 8;
        else { newFade = 0x80; base = anim << 7; }
        m.fade = newFade;
        master = r128(base);
        break;
    }
    default:
        master = r128(anim * m.fade);
        break;
    }
    // tail: the back row's alpha
    if (m.nsp > 10) {
        const int n = m.nsp - 10;
        for (int i = 0; i < n && i < 10; ++i) {
            void* rec = m.sp[10 + i];
            if (!rec) continue;
            const uint32_t a = static_cast<uint32_t>(r128(m.alpha[10 + i] * master)) << 24;
            setAlphaWords(rec, a);
        }
    }
}

}  // namespace hudsp
}  // namespace dgf
