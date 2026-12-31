// title_circle.h - the menu title's ring emblem with its trails (the original's `titcircle`): initTitCircle 0x1fe270,
// freeTitCircle 0x1fe320, changeTitCircle 0x1fe348, procTitCircle 0x1fe37c and the two patterns __pattern0 0x1fe1f0 /
// __pattern1 0x1fe230 (table changeTitCircle::patF at 0x4301b0). Ported from the Ghidra and Binary Ninja decompiles and the raw
// Thumb-2 of procTitCircle (the position store is the truncating vcvt.s32.f32, the colour channels are read as bytes of the
// 64-bit corner word).
//
// Three copies of FJ texture 0x46 (the ring; initTitCircle()::sp 0x60dca0: flags 0x8000, depth 0x46, colour 0, pivot -999/-999,
// scale 0x1000) circle around a centre that eases from the pattern's start to its end; each copy owns an 8-clone shade group
// (entrySprShade(sprite, 8), the trail). The state block is the original's 0x6e1600..0x6e1660:
//   +0x00 counter (titcircle)  +0x04 start (radius, cx, cy, alpha)  +0x14 end (radius, cx, cy, alpha)
//   +0x24 current radius  +0x28 current cx  +0x2c current cy  +0x30 current alpha  +0x34 changed flag
//   ring k at +0x20k: +0x38 R target, +0x3c G target, +0x40 B target, +0x44 alpha, +0x48 angle, +0x4c radius, +0x50 sprite,
//   +0x54 shade.
// Pattern 0 (the title appears, inTitPut path): radius 300 -> 0, centre (130,130) -> (60,55), alpha 0 -> 48 (0x1fe210..0x1fe22f).
// Pattern 1 (outTitPut): radius 0 -> 500, centre (60,55) -> (130,130), alpha 48 -> 0 (0x1fe250..0x1fe26f).
#pragma once

#include "hud_common.h"
#include "../gamelogic/native_ports.h"

#include <cmath>
#include <cstdint>
#include <functional>

namespace dgf {
namespace titcircle {

using hudsp::RI;
using hudsp::RU;
using hudsp::WI;
using hudsp::WU;

struct Hooks {
    std::function<void*(int)> fjHead;   // getTxmDatHead(DAT_006dca7c, id)
};
inline Hooks& hooks() {
    static Hooks h;
    return h;
}

struct Ring {
    int tr = 0x50, tg = 0x73, tb = 0x6e;   // +0x38 / +0x3c / +0x40: the colour the ring fades to (R, G, B)
    int alpha = 0;                          // +0x44
    int angle = 0;                          // +0x48
    int radius = 0x20;                      // +0x4c
    void* spr = nullptr;                    // +0x50
    void* shade = nullptr;                  // +0x54
};
struct State {
    int cnt = 0;                  // +0x00 titcircle
    int p0[4] = {};               // +0x04 start: radius, cx, cy, alpha
    int p1[4] = {};               // +0x14 end
    int cur[4] = {};              // +0x24 radius, +0x28 cx, +0x2c cy, +0x30 alpha
    int changed = 0;              // +0x34
    Ring ring[3];
};
inline State& st() {
    static State s;
    return s;
}

// __pattern0 / __pattern1 (the literal pools at 0x1fe210 and 0x1fe250)
inline void pattern(int n) {
    State& s = st();
    static const int kP[2][8] = {{300, 130, 130, 0, 0, 60, 55, 48}, {0, 60, 55, 48, 500, 130, 130, 0}};
    for (int i = 0; i < 4; ++i) { s.p0[i] = kP[n & 1][i]; s.p1[i] = kP[n & 1][4 + i]; }
}

// freeTitCircle (0x1fe320): every ring that owns a sprite releases its shade group and the sprite.
inline void freeTitCircle() {
    State& s = st();
    for (Ring& r : s.ring) {
        if (r.spr) {
            cancelSprShade(&r.shade);
            cancelSprite(&r.spr);
        }
    }
}

// initTitCircle (0x1fe270)
inline void initTitCircle() {
    State& s = st();
    freeTitCircle();   // the first loop of the original cancels the live rings
    s.changed = 0;
    s.cnt = 0x1e;
    for (int k = 0; k < 3; ++k) {
        Ring& r = s.ring[k];
        r.tb = 0x6e;
        r.tr = 0x50;
        r.tg = 0x73;
        r.alpha = 0;
        r.radius = 0x20;
        r.angle = (k * 0x1000) / 3;
        RegSprite sp{};
        sp.flags = 0x8000;
        sp.field04 = 0x46;
        sp.field10 = 0;
        sp.cropWidth = -999;
        sp.cropHeight = -999;
        sp.field20 = 0x1000;
        sp.field24 = 0x1000;
        void* head = hooks().fjHead ? hooks().fjHead(0x46) : nullptr;
        r.spr = head ? entrySprite(nullptr, head, &sp) : nullptr;
        r.shade = nullptr;
        if (r.spr) {
            r.shade = reinterpret_cast<void*>(entrySprShade(r.spr, 8));
            shadeAlpha(r.shade, 0, 0);
        }
    }
}

// The rings are created once per menu session (__init_fj) and procTitCircle steps their colour 4 per tick toward (tr, tg, tb) for as long as
// the menu lives, so by the time a title is put the colour is long settled. A page that creates the engine late (the host builds the pages
// one by one) starts from the settled colour.
inline void settleColour() {
    for (Ring& r : st().ring)
        if (r.spr) WU(r.spr, 0x30, static_cast<uint32_t>(r.tr) | (static_cast<uint32_t>(r.tg) << 8) | (static_cast<uint32_t>(r.tb) << 16));
}

// changeTitCircle (0x1fe348)
inline void changeTitCircle(int n) {
    State& s = st();
    pattern(n);
    s.changed = 1;
    s.cnt = 0;
    for (int i = 0; i < 4; ++i) s.cur[i] = s.p0[i];
}

inline int stepToward(int cur, int target, int step) {
    if (cur == target) return cur;
    if (cur < target) { cur += step; return cur >= target ? target : cur; }
    cur -= step;
    return cur < target ? target : cur;
}

// shadeSetLocate (0x20e4f5) on the host's shade group: every clone record takes (x, y) (+0x18 / +0x1c). The shared gfx::shadeSetLocate
// reads the original's 32-bit layout (count at +0xdc, slots at +0x7c, stride 4) and finds no clones in the host's group (8-byte
// slots), so the clones stayed at the sprite's creation position (0, 0): a dim ring quarter in the top-left corner for the first
// frames, which the original (every clone relocated on the first procTitCircle) does not show.
inline void locateShade(void* shade, int x, int y) {
    auto* g = static_cast<shade_detail::Group*>(shade);
    if (!g) return;
    for (int k = 0; k < g->count && k < 24; ++k) {
        if (!g->rec[k]) continue;
        WI(g->rec[k], 0x18, x);
        WI(g->rec[k], 0x1c, y);
    }
}

// procTitCircle (0x1fe37c)
inline void procTitCircle() {
    State& s = st();
    int r6 = s.p1[0];                       // the radius after this frame's step
    if (s.p1[0] != s.cur[0]) {
        if (s.p1[0] > s.cur[0]) { r6 = s.cur[0] + 0xc; if (s.p1[0] < r6) r6 = s.p1[0]; }
        else { r6 = s.cur[0] - 0xc; if (s.p1[0] > r6) r6 = s.p1[0]; }
        s.cur[0] = r6;
    }
    if (s.p1[3] != s.cur[3]) s.cur[3] = stepToward(s.cur[3], s.p1[3], 4);   // alpha, 4 per frame
    if (s.p1[0] != s.p0[0]) {               // the centre follows the radius between the two patterns
        const int span = s.p1[0] - s.p0[0];
        const int aspan = span < 0 ? -span : span;
        int done = r6 - s.p0[0];
        if (done < 0) done = -done;
        s.cur[1] = (done * (s.p1[1] - s.p0[1])) / aspan + s.p0[1];
        s.cur[2] = ((s.p1[2] - s.p0[2]) * done) / aspan + s.p0[2];
    }
    for (Ring& r : s.ring) {
        void* spr = r.spr;
        if (!spr) continue;
        r.alpha = s.cur[3] > 0x80 ? 0x80 : s.cur[3];
        r.radius = s.cur[0];
        int a = r.angle + r.radius * 4;
        if (a >= 0x1000) a &= 0xfff;
        // getTransPosXZ (0x1b1ce4): sincosf(ang, &sin, &cos); *x = sin * r; *z = -(cos * r) (disassembly: vmul s15 = [sp+4] (sin)
        // * r -> *x, vnmul s16 = -([sp] (cos) * r) -> *z; BN and Ghidra agree). The shared host getTransPosXZ returns the
        // transposed pair (x = r cos, z = -r sin; the speedometer pie and the TOP adapter ring are verified against it), so the
        // ring takes its two outputs swapped: the original's frames put the rings at (R sin, -R cos) around the centre.
        float xs = 0, zs = 0;
        getTransPosXZ(&xs, &zs, one2pi(a), static_cast<float>(r.radius));
        const float x = -zs;                            // r * sin(ang)
        const float y = -xs;                            // -(r * cos(ang))
        WI(spr, 0x18, static_cast<int32_t>(x));   // vcvt.s32.f32 (0x1fe474 / 0x1fe478: truncation toward zero, no roundf), then the int field
        WI(spr, 0x1c, static_cast<int32_t>(y));   // (mg_tt oLine / oMus / oOpt ring heads: every coordinate truncated, e.g. 273.93 -> 273, -189.8 -> -189)
        WI(spr, 0x64, r.angle);
        WI(spr, 0x18, s.cur[1] + RI(spr, 0x18));
        WI(spr, 0x1c, s.cur[2] + RI(spr, 0x1c));
        const uint32_t lo = RU(spr, 0x30);
        const int cr = stepToward(static_cast<int>(lo & 0xff), r.tr, 4);
        const int cg = stepToward(static_cast<int>((lo >> 8) & 0xff), r.tg, 4);
        const int cb = stepToward(static_cast<int>((lo >> 16) & 0xff), r.tb, 4);
        const uint32_t col = (static_cast<uint32_t>(r.alpha) << 24) | static_cast<uint32_t>(cr) |
                             (static_cast<uint32_t>(cg) << 8) | (static_cast<uint32_t>(cb) << 16);
        static const uint32_t kOff[4] = {0x30, 0x38, 0x40, 0x48};
        for (uint32_t off : kOff) { WU(spr, off, col); WU(spr, off + 4, 0); }
        shadeRGB(r.shade, cr, cg, cb, 0);
        const int c = s.cnt > 0x1e ? 0x1e : s.cnt;
        shadeAlpha(r.shade, ((0x1e - c) * 0x80) / 0x1e, 1);
        if (s.changed == 1) locateShade(r.shade, RI(spr, 0x18), RI(spr, 0x1c));
    }
    if (s.changed == 1) s.changed = 0;
    s.cnt += 1;
}

}  // namespace titcircle
}  // namespace dgf
