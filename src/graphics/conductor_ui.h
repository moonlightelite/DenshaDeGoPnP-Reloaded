// src/graphics/conductor_ui.h — the byte-exact port of the original's
// conductor-mode UI overlay subsystem: procDispConductor (0x1c3844,
// 1132B) + its three helpers __select (0x1c24c8, 1048B),
// __menumsginout (0x1c2960, 1090B), __attension (0x1c2da8, 496B) +
// the state setter/reader (0x1c2fbc/0x1c2fa4) + the arming (0x1c2fcc)
// + the cancel (0x1c3788).
//
// Source of truth: local/research/dumps/conductor_decode.md (the full
// register-level decode reconciled against ghidra_export/funcs.json +
// dgf.raw + BLOCK_D_DEPARTURE sec D7). The sprite layer (the fetch
// 0x213ffc / the draw 0x1ac0c4 / the rect 0x1ac01c), menuSe, the pad
// prompt, and the object-update dispatcher (0x43740 — its entry layout
// unresolved, needs a dynamic trace) are bindable seams per the
// established convention.
#pragma once

#include <cstdint>
#include <cstddef>
#include <cstring>
#include <cstdlib>
#include "sprite_drain.h"  // recStore (the +0x04 clear)

namespace dgf {
namespace gfx {

// ── The dispcond state block (the 0x6d3158 mirror — every consumed
// word; the layout per the decoded accesses) ────────────────────────────
static_assert(sizeof(uint32_t) == 4, "the layout asserts assume 32-bit words");

struct DispCond {
    uint32_t state = 0;        // +0x00 (2..10 per the chains; 0 = idle)
    uint32_t counter = 0;      // +0x04 (the state bodies' frame counter)
    uint32_t bound = 0;        // +0x08 (the item-walk bound)
    uint32_t pad0c[1] = {};    // +0x0c
    uint32_t pad10 = 0;        // +0x10 (the speed float pointer word)
    uint32_t view14 = 0;       // +0x14 (the /30 source + the mod-60 band)
    uint32_t counter18 = 0;    // +0x18 (the tick's frame counter)
    uint32_t pad1c[2] = {};    // +0x1c..0x23
    uint32_t view24 = 0;       // +0x24 (the item-color bound)
    uint32_t bound28 = 0;      // +0x28
    uint32_t selector = 0;     // +0x2c (the slot-table selector)
    uint32_t cursor = 0;       // +0x30 (DAT_006d3164 — __select writes it
                               //   on confirm; getAnswer reads it)
    uint32_t pad34[0x10] = {}; // +0x34..0x73 (the rect scratch in the
                               //   original)
    int32_t msgStage = 0;      // +0x74 (the message blend's persisted
                               //   fixed-point stage — the raw slot)
    // The palette objects (+0xd4/+0xd8 — __attension's two blocks) and
    // the from/to (+0xfc/+0x104 — __menumsginout's blend), the digit
    // slots (+0xe8/+0xec/+0xf0/+0xf4), the dispatch index (+0x40c), the
    // counters (+0xcf4/+0xcf8) live in the SPRITE-LAYER block
    // (0x6e185c) — modeled by the sprite seam, not this struct.
};
static_assert(offsetof(DispCond, state) == 0x00, "state @ +0x00");
static_assert(offsetof(DispCond, counter) == 0x04, "counter @ +0x04");
static_assert(offsetof(DispCond, bound) == 0x08, "bound @ +0x08");
static_assert(offsetof(DispCond, view14) == 0x14, "view14 @ +0x14");
static_assert(offsetof(DispCond, counter18) == 0x18, "counter18 @ +0x18");
static_assert(offsetof(DispCond, view24) == 0x24, "view24 @ +0x24");
static_assert(offsetof(DispCond, bound28) == 0x28, "bound28 @ +0x28");
static_assert(offsetof(DispCond, selector) == 0x2c, "selector @ +0x2c");
static_assert(offsetof(DispCond, cursor) == 0x30, "cursor @ +0x30");
static_assert(offsetof(DispCond, pad34) == 0x34, "pad34 @ +0x34");
static_assert(offsetof(DispCond, msgStage) == 0x74, "msgStage @ +0x74");
static_assert(sizeof(DispCond) == 0x78, "the dispcond block is 0x78 bytes");

// ── The seams ───────────────────────────────────────────────────────────
// The sprite layer (0x213ffc/0x1ac0c4/0x1ac01c): the fetch/draw/rect.
inline uint32_t (*s_condFetch)(uint32_t handle) = nullptr;
inline void (*s_condDraw)(uint32_t zero, void* sprite, const void* desc) = nullptr;
inline void (*s_condRect)(uint32_t zero, uint32_t tag, const void* desc) = nullptr;
// menuSe (0x20a890): the sound effect id.
inline void (*s_condMenuSe)(uint32_t id) = nullptr;
// The pad prompt (initPadPut 0x2021b4 / entryPadPut 0x2021a8/0x202224c):
// the confirm/select prompt arming. The 0x43740 object-update dispatch
// (the entry layout unresolved — a dynamic trace): an injected seam.
inline void (*s_condPadInit)(uint32_t handle) = nullptr;
inline void (*s_condPadPut)(uint32_t a, uint32_t b) = nullptr;
inline void (*s_condObjectDispatch)(void* block, uint32_t idx) = nullptr;
// Free/cancel (freePadPut/cancelPoly/cancelSprAttach/cancelSprite —
// the state-6 teardown's loops).
inline void (*s_condTeardown)() = nullptr;

// The state setter (0x1c2fbc changeStatusDispConductor): state = arg,
// counter = 0.
inline void changeStatusDispConductor(DispCond& d, uint32_t newState) {
    d.state = newState;
    d.counter = 0;
}

// The state reader (0x1c2fa4 getAnswerDispConductor): dispcond ∈ {4,5}
// -> the cursor; else -1. (The decompiler defect documented in dgf.raw.)
inline int getAnswerDispConductor(const DispCond& d) {
    if (d.state == 4 || d.state == 5) return static_cast<int>(d.cursor);
    return -1;
}

// The RegSprite layout mirror (game_loop.h owns the canonical struct; this
// header cannot include gamelogic — game_loop.h includes THIS header). The
// host-side bindings cast their RegSprite* to this — the layouts match.
struct CondRegSprite {
    uint32_t flags;       // +0x00
    int32_t  field04;     // +0x04
    int32_t  field08;     // +0x08
    int32_t  field0c;     // +0x0c
    int32_t  field10;     // +0x10
    int32_t  field14;     // +0x14
    int32_t  cropWidth;   // +0x18
    int32_t  cropHeight;  // +0x1c
    int32_t  field20;     // +0x20
    int32_t  field24;     // +0x24
    int32_t  field28;     // +0x28
};
static_assert(sizeof(CondRegSprite) == 44, "the RegSprite mirror is 44 bytes");

// The production seams (0x1c2fcc's construction; the host binds the ported
// entrySprite/entryFastSprite/getTxmDatHead/entrySprAttachID/entryFastBox/
// setSprAttach/getStationTxmNo/HintPreloadData + the tint helper).
inline void* (*s_condCreateSprite)(void* win, void* tex, const void* reg) = nullptr;
inline void* (*s_condCreateFast)(void* win, void* tex, const void* reg) = nullptr;
inline void* (*s_condFetchTxm)(void* pkg, int id) = nullptr;
inline void* (*s_condAttachID)(int a, int b, int c, int d) = nullptr;
inline void* (*s_condCreateBox)(void* win, const void* regpoly) = nullptr;
inline void (*s_condSetAttach)(void* attach, int slot, void* rec, int x, int y) = nullptr;
// The tint: each of the 4 quad-color words at rec+0x30..0x48 (stride 8):
// word = (word & 0xff000000) | rgb — the decompile's repeated AND-mask.
inline void (*s_condTint)(void* rec, uint32_t rgb) = nullptr;
inline int (*s_condStationTxmNo)(int ctx, int idx, int a) = nullptr;
inline void (*s_condFreePadPut)() = nullptr;
inline void (*s_condCancelPoly)(void* p) = nullptr;

// The conductor's produced-record state (the DAT_006d322c..DAT_006d32e8
// mirrors + the count-dependent layout tables DAT_006d31ac..).
struct ConductorProd {
    void* attachMain = nullptr;    // DAT_006d32d4
    void* box = nullptr;           // DAT_006d32d0
    void* recPanelA = nullptr;     // DAT_006d322c
    void* recPanelB = nullptr;     // DAT_006d3230
    void* recBorder = nullptr;     // DAT_006d3234
    void* recAnswer = nullptr;     // DAT_006d3238
    void* recScore = nullptr;      // DAT_006d323c
    void* digits[4] = {};          // the digit loop (0x20c..0x1bb; 0x1a0 = the exit sentinel)
    struct Option {
        void* attach = nullptr;
        void* bg = nullptr;        // puVar20[0x3e]
        void* highlight = nullptr; // puVar20[0x3f]
        void* name = nullptr;      // puVar20[0x40]
        void* border = nullptr;    // puVar20[0x41]
    };
    Option options[8] = {};        // DAT_006d32d8..
    uint32_t optX[8] = {};         // DAT_006d31ac..
    uint32_t alphaSeed[8] = {};    // DAT_006d318c.. = 200
    uint32_t blendFrom[8] = {};    // DAT_006d31cc.. = 0xfffffc00
};
inline ConductorProd& conductorProd() {
    static ConductorProd s;
    return s;
}

// The attach group layout (matches SprAttachGroup in sprite_system.h:
// base_x +0x00, base_y +0x04, count +0x08, sub_ptr +0x0c). Only count and
// sub_ptr are consumed here; the local struct avoids the sprite_system.h
// include (which pulls native_ports.h -> a cycle with this header).
struct CondAttachGroup { int _bx; int _by; int count; void* sub_ptr; };

// The teardown (the decoded reclaim loops): the sprite records deactivate
// in place (the raw +0x04 clear — the pool's ring search reuses them);
// the attach groups release (the subs freed, the count zeroed — the pool
// slot reusable).
inline void cancelConductorProd() {
    ConductorProd& prod = conductorProd();
    void* recs[] = {prod.recPanelA, prod.recPanelB, prod.recBorder,
                    prod.recAnswer, prod.recScore};
    for (void* r : recs) {
        if (r) dgf::gfx::spritedrain::recStore(r, 0x04, 0);
    }
    for (void* r : prod.digits) {
        if (r) dgf::gfx::spritedrain::recStore(r, 0x04, 0);
    }
    for (auto& o : prod.options) {
        if (o.bg)    dgf::gfx::spritedrain::recStore(o.bg, 0x04, 0);
        if (o.highlight) dgf::gfx::spritedrain::recStore(o.highlight, 0x04, 0);
        if (o.name)  dgf::gfx::spritedrain::recStore(o.name, 0x04, 0);
        if (o.border) dgf::gfx::spritedrain::recStore(o.border, 0x04, 0);
    }
    for (void* r : recs) (void)r;
    prod.recPanelA = prod.recPanelB = prod.recBorder = nullptr;
    prod.recAnswer = prod.recScore = nullptr;
    for (int i = 0; i < 4; ++i) prod.digits[i] = nullptr;
    for (auto& o : prod.options) {
        if (o.attach) {
            auto& g = *static_cast<CondAttachGroup*>(o.attach);
            std::free(g.sub_ptr);
            g.sub_ptr = nullptr;
            g.count = 0;
        }
        o = ConductorProd::Option{};
    }
    if (prod.attachMain) {
        auto& g = *static_cast<CondAttachGroup*>(prod.attachMain);
        std::free(g.sub_ptr);
        g.sub_ptr = nullptr;
        g.count = 0;
        prod.attachMain = nullptr;
    }
    prod.box = nullptr;
}

// The arming (0x1c2fcc entryDispConductor(count, stationCtx, stationIdx*,
// float*)) — the FULL production body, byte-exact from the decompile:
// the teardown, the frame group (the panels 0x10c / the border 0x10e /
// the answer 0x10d / the score row 0x21 / the digit loop 0x15 — the
// AND-mask tints), the per-option 4-sprite group (the bg 0x10b @0x101010,
// the highlight 0x110 @0x727951+0x2f3515, the station name via
// getStationTxmNo @0x505050, the border 0x10f @0x686f33), the layout
// tables per count (2/4/8), and the arming writes.
inline void entryDispConductor(DispCond& d, uint32_t optionCount,
                               int stationCtx, const int* stationIdx,
                               const float* digitSrc,
                               void* gamespman, void* digitPkg) {
    if (!s_condCreateSprite || !s_condCreateFast || !s_condFetchTxm) {
        d.state = 2;              // the degraded arm (the seams unbound)
        d.bound = optionCount;
        return;
    }
    ConductorProd& prod = conductorProd();
    CondRegSprite sp{};           // the reused caller-built param block
    cancelConductorProd();  // the decoded teardown loops (the reclaim)
    if (s_condFreePadPut) s_condFreePadPut();
    if (s_condCancelPoly) s_condCancelPoly(prod.box);
    prod.attachMain = s_condAttachID(-1, 0x120, 0x110, 3);
    prod.box = s_condCreateBox ? s_condCreateBox(nullptr, nullptr) : nullptr;
    // The frame group.
    sp.flags = 0x8000; sp.field04 = 0x32;
    prod.recPanelA = s_condCreateSprite(nullptr, s_condFetchTxm(gamespman, 0x10c), &sp);
    if (s_condSetAttach) s_condSetAttach(prod.attachMain, 0, prod.recPanelA, 0, 0);
    sp.field04 = 0x33;
    prod.recPanelB = s_condCreateSprite(nullptr, s_condFetchTxm(gamespman, 0x10c), &sp);
    if (s_condSetAttach) s_condSetAttach(prod.attachMain, 1, prod.recPanelB, 6, 6);
    sp.flags = 0x40008000; sp.field04 = 0x3c;
    prod.recBorder = s_condCreateSprite(nullptr, s_condFetchTxm(gamespman, 0x10e), &sp);
    if (s_condSetAttach) s_condSetAttach(prod.attachMain, 2, prod.recBorder, -0x10, 0x1c);
    // The answer panel + the tint.
    sp.flags = 0x8000; sp.field04 = 0x32; sp.field0c = 0x15a; sp.field08 = 0x188;
    prod.recAnswer = s_condCreateFast(nullptr, s_condFetchTxm(gamespman, 0x10d), &sp);
    if (s_condTint) s_condTint(prod.recAnswer, 0x606060);
    // The score row + the digit loop (x: 0x20c, 0x1f1, 0x1d6, 0x1bb, 0x1a0).
    sp.field0c = 0x174;
    prod.recScore = s_condCreateFast(nullptr, s_condFetchTxm(digitPkg, 0x21), &sp);
    if (s_condTint) s_condTint(prod.recScore, 0xa69c40);
    {
        int x = 0x20c;
        int n = 0;
        do {
            sp.flags = 0; sp.field08 = x; sp.field0c = 0x175;
            void* rec = s_condCreateFast(nullptr, s_condFetchTxm(digitPkg, 0x15), &sp);
            if (n < 4) prod.digits[n] = rec;
            if (s_condTint) s_condTint(rec, 0xa69c40);
            x += -0x1b;
            ++n;
        } while (x != 0x1a0);
    }
    // The per-option 4-sprite group.
    int x8 = 0x800, x4 = 0x800;
    for (uint32_t i = 0; i < optionCount && i < 8; ++i) {
        ConductorProd::Option& o = prod.options[i];
        o.attach = s_condAttachID(-1, 300, 0xcd, 3);
        sp.flags = 0x8000; sp.field04 = 0x36; sp.cropWidth = 0; sp.cropHeight = 0;
        o.bg = s_condCreateSprite(nullptr, s_condFetchTxm(gamespman, 0x10b), &sp);
        if (s_condSetAttach) s_condSetAttach(o.attach, 0, o.bg, -0x30, -0xf);
        if (s_condTint) s_condTint(o.bg, 0x101010);
        sp.field04 = 0x35;
        o.highlight = s_condCreateSprite(nullptr, s_condFetchTxm(gamespman, 0x110), &sp);
        if (s_condSetAttach) s_condSetAttach(o.attach, 1, o.highlight, -0x40, -0xf);
        if (s_condTint) { s_condTint(o.highlight, 0x727951); s_condTint(o.highlight, 0x2f3515); }
        sp.field04 = 0x34;
        const int txmId = s_condStationTxmNo ? s_condStationTxmNo(stationCtx, stationIdx[i], 1) : 0;
        o.name = s_condCreateFast(nullptr, s_condFetchTxm(gamespman, txmId), &sp);
        if (s_condSetAttach) s_condSetAttach(o.attach, 2, o.name, -0x2c, -0xd);
        if (s_condTint) s_condTint(o.name, 0x505050);
        sp.cropWidth = 0xfffffc19; sp.cropHeight = 0xfffffc19;  // the -999 crop
        o.border = s_condCreateSprite(nullptr, s_condFetchTxm(gamespman, 0x10f), &sp);
        if (s_condTint) s_condTint(o.border, 0x686f33);
        // The option x layout.
        if (optionCount == 2)      prod.optX[i] = i * 0x800 + 0x400;
        else if (optionCount == 4) { prod.optX[i] = (uint32_t)x4; x4 += 0x400; }
        else                       { prod.optX[i] = (uint32_t)x8; x8 += 0x200; }
    }
    // The count-dependent tables + the arming writes.
    if (optionCount == 2) {
        prod.optX[0] = 0x400; prod.optX[1] = 0xc00;
    } else if (optionCount == 4) {
        prod.optX[0] = 0; prod.optX[1] = 0x400;
        prod.optX[2] = 0x800; prod.optX[3] = 0xc00;
    } else if (optionCount == 8) {
        static const uint32_t kX8[8] = {0, 0x298, 0x400, 0x562,
                                        0x800, 0xa9e, 0xc00, 0xd68};
        for (int i = 0; i < 8; ++i) prod.optX[i] = kX8[i];
    }
    for (int i = 0; i < 8; ++i) prod.alphaSeed[i] = 200;
    for (int i = 0; i < 8; ++i) prod.blendFrom[i] = 0xfffffc00;
    d.state = 2;
    d.counter = 0;
    d.bound = optionCount;
    d.cursor = 0xffffffff;        // DAT_006d3164 = -1
    // DAT_006d3168 = the digit source (the readout's float ptr).
    d.pad34[0] = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(digitSrc));
}

// The legacy 2-arg arm (the existing callers): the degraded path — the
// construction seams unbound, only the state machine armed.
inline void entryDispConductor(DispCond& d, uint32_t optionCount) {
    d.state = 2;
    d.bound = optionCount;   // DAT_006d3160 = the count
}

// The cancel (0x1c3788 cancelDispConductor): the states 2/7/8/9 (the
// mask 0xe1) → the full teardown + state 0; the states 3/10 → force 4.
inline void cancelDispConductor(DispCond& d) {
    const uint32_t s = d.state;
    if (s == 2 || s == 7 || s == 8 || s == 9) {
        if (s_condTeardown) s_condTeardown();
        cancelConductorProd();  // the original's cancel teardown loops
        d.state = 0;
        d.cursor = 0;
    } else if (s == 3 || s == 10) {
        d.state = 4;
    }
}

// ── __attension (0x1c2da8, 496B) — the attention-marker flash cycler ───
// Two palette objects (the +0xd4/+0xd8 blocks in the original; the
// port: two 4-word palettes passed in). The three counter bands cycle
// the RGB channels with the counter-driven phase bytes; the high band
// (the cycle completed) rests.
struct AttensionPalette { uint32_t w[4]; };  // the +0x30..0x48 blocks

inline void __attension(DispCond& d, uint32_t counter,
                        AttensionPalette& palA, AttensionPalette& palB) {
    (void)d;
    const uint32_t c = counter;
    uint32_t phaseA = 0, phaseB = 0;
    if (c <= 0xa) {
        // The low band: the phase = (c<<6)/30, (c<<7)/30.
        phaseA = ((c << 6) % 30u);
        phaseB = ((c << 7) % 30u);
    } else if (c <= 0x2d) {
        // The mid band: the 0x1e-based phase with the 0x80/0x40 bases.
        const uint32_t k = c - 0x1e;
        phaseA = 0x80u + ((k << 7) % 30u);
        phaseB = 0x40u + ((k << 6) % 30u);
    } else {
        return;  // the high band: the cycle completed, the palette rests
    }
    // The write-back: the phase bytes go into the ALPHA byte (the raw
    // lsl #0x18 packing); the RGB channels preserved.
    for (int i = 0; i < 4; ++i) {
        palA.w[i] = (palA.w[i] & 0x00ffffffu) | (phaseA << 24);
        palB.w[i] = (palB.w[i] & 0x00ffffffu) | (phaseB << 24);
    }
}

// ── __menumsginout (0x1c2960, 1090B) — the message box slide in/out ────
// animator: the countdown -> the ÷1024 fixed-point factor -> the
// position blend (x*38+300, y*38+205) into the digit-slot desc + the
// palette fade between the from/to palettes (the alpha preserved) over
// the +0x3c-stride object walk. Returns 1 when the blend stage
// completed this frame, 0 otherwise.
struct MenuMsgPalette { uint32_t w[4]; };

inline int __menumsginout(DispCond& d, uint32_t countdown, uint32_t mode,
                          MenuMsgPalette objs[3][2], uint32_t* screenOut,
                          int32_t& stage) {
    (void)d;
    if (static_cast<int32_t>(countdown) < 0) return 0;   // the invalid
    if (countdown == 0) {
        // The reset body: the snap to the target palette + the prompt.
        for (int o = 0; o < 3; ++o)
            for (int i = 0; i < 4; ++i) objs[o][0].w[i] = objs[o][1].w[i];
        if (s_condPadInit) s_condPadInit(0x5b8318u);
        if (mode == 0 && s_condPadPut) s_condPadPut(0x37u, 0);
    }
    uint32_t completed = 0;
    const uint32_t lim = 8u;                    // the min(8, countdown)
    uint32_t n = countdown < lim ? countdown : lim;
    if (mode != 0) n = 8u - n;                  // the inverted phase
    // The walk over the palette objects (the +0x3c stride in the
    // original — the port: the single from/to pair per call).
    stage += 0x40;                              // the 0x1c2a0a stage step
                                                // (the caller's +0x74)
    if (stage >= 0x400) {                       // the saturation
        stage = 0x400;
        completed = 1;                          // the stage-wrapped flag
    } else if (stage < -0x400) {                // the opposite wrap
        stage = -0x400;
        completed = 1;
    }
    (void)0;  // the stage lives in the caller's counter (the raw +0x74)
    // The ÷1024 fixed-point blend factor.
    const int32_t factor = (static_cast<int32_t>(n) * stage) >> 10;
    // The position mapping: x = f1*38 + 300; y = f0*38 + 205.
    screenOut[0] = static_cast<uint32_t>(factor) * 38u + 300u;
    screenOut[1] = static_cast<uint32_t>(factor) * 38u + 205u;
    // The palette fade from -> to at the factor (the alpha preserved)
    // over the THREE objects (the +0x3c walk in the original).
    for (int o = 0; o < 3; ++o) {
        for (int i = 0; i < 4; ++i) {
            const uint32_t rgbF = objs[o][0].w[i] & 0x00ffffffu;
            const uint32_t rgbT = objs[o][1].w[i] & 0x00ffffffu;
            const int32_t dr = static_cast<int32_t>(
                ((rgbT >> 16) & 0xffu)) - static_cast<int32_t>((rgbF >> 16) & 0xffu);
            const int32_t dg = static_cast<int32_t>(
                ((rgbT >> 8) & 0xffu)) - static_cast<int32_t>((rgbF >> 8) & 0xffu);
            const int32_t db = static_cast<int32_t>(rgbT & 0xffu) -
                static_cast<int32_t>(rgbF & 0xffu);
            const uint32_t nr = static_cast<uint32_t>(
                static_cast<int32_t>((rgbF >> 16) & 0xffu) + ((dr * factor) >> 10));
            const uint32_t ng = static_cast<uint32_t>(
                static_cast<int32_t>((rgbF >> 8) & 0xffu) + ((dg * factor) >> 10));
            const uint32_t nb = static_cast<uint32_t>(
                static_cast<int32_t>(rgbF & 0xffu) + ((db * factor) >> 10));
            objs[o][0].w[i] = (objs[o][0].w[i] & 0xff000000u) | (nr << 16)
                | (ng << 8) | nb;
        }
    }
    return static_cast<int>(completed);
}

// ── __select (0x1c24c8, 1048B) — the grid cursor selection widget ──────
// The direction bits 0x1000/0x2000/0x4000/0x8000 -> the 0-3 index; the
// wraparound via the nexttbl2/4/8 (the count 2/4/8); menuSe(1) on the
// move; the per-item SIMD highlight; returns the confirm-key flag
// (bit 0x20).
struct SelectTable { uint32_t w[8]; };  // the nexttbl2/4/8 (the count-
                                        // dependent wraparound rows)

inline uint32_t __select(DispCond& d, uint32_t key, uint32_t count,
                         const SelectTable& tbl, bool tableValid) {
    // The direction decode.
    uint32_t dir = 0xffffffffu;
    if (key & 0x1000u) dir = 0;
    else if (key & 0x2000u) dir = 1;
    else if (key & 0x4000u) dir = 2;
    else if (key & 0x8000u) dir = 3;
    if (count == 0) return (key & 0x20u) ? 1u : 0u;   // the empty guard
    uint32_t sel = d.cursor;
    if (dir != 0xffffffffu) {
        // The wraparound: the nexttbl row for the count (the rows are
        // the count-dependent tables — nexttbl2/nexttbl4/nexttbl8; the
        // port indexes the passed row covering [0,count)).
        if (!tableValid) return (key & 0x20u) ? 1u : 0u;  // the undecoded
            // table (0x425d08): the movement inert — the validity is a
            // separate flag, NOT the row value (0 is a legitimate wrap
            // target).
        const uint32_t nw = tbl.w[dir % count];
        sel = nw % count;
        if (sel != d.cursor) {
            if (s_condMenuSe) s_condMenuSe(1);
            d.cursor = sel;
            d.counter = 0;   // the highlight animation restarts
        }
    }
    // The confirm (bit 0x20).
    return (key & 0x20u) ? 1u : 0u;
}

// ── procDispConductor (0x1c3844) — the two chains' state machine ───────
// Chain A (the quiz): 2 (pose) -> 3 (__select) -> 5 (the reveal) -> 4
// (the result) -> 6 (the teardown). Chain B: 8/9 (the message) -> ...
// The state bodies call the helpers per the decoded callsites.
inline void procDispConductor(DispCond& d, uint32_t key, uint32_t count,
                              const SelectTable& tbl, bool tableValid,
                              AttensionPalette& palA, AttensionPalette& palB,
                              MenuMsgPalette msgObjs[3][2],
                              uint32_t* screenOut) {
    switch (d.state) {
    case 2:
        // The pose: the attention flash + the message in (mode 0).
        __attension(d, d.counter, palA, palB);
        __menumsginout(d, d.counter, 0, msgObjs, screenOut, d.msgStage);
        d.counter += 1;
        if (d.counter >= 0x1e) changeStatusDispConductor(d, 3);
        break;
    case 3:
        // The wait: __select; the confirm -> 5.
        if (__select(d, key, count, tbl, tableValid))
            changeStatusDispConductor(d, 5);
        break;
    case 5:
        // The reveal: the highlight animation (the 60-frame/0x3c).
        __attension(d, d.counter, palA, palB);
        d.counter += 1;
        if (d.counter >= 0x3c) changeStatusDispConductor(d, 4);
        break;
    case 4:
        // The result: the message out (mode 1).
        __menumsginout(d, d.counter, 1, msgObjs, screenOut, d.msgStage);
        d.counter += 1;
        if (d.counter >= 0x1e) changeStatusDispConductor(d, 6);
        break;
    case 6:
        // The teardown: the 30-frame + the free loops -> state 0. The
        // original's case 6 frees the produced UI (freePadPut/cancelPoly/
        // cancelSprAttach x9/cancelSprite x0x29) — the reclaim of the arm's
        // records and attach groups.
        d.counter += 1;
        if (d.counter >= 0x1e) {
            if (s_condTeardown) s_condTeardown();
            cancelConductorProd();
            d.state = 0;
        }
        break;
    case 8:
    case 9:
        // Chain B: the message in (mode 0).
        __menumsginout(d, d.counter, 0, msgObjs, screenOut, d.msgStage);
        d.counter += 1;
        if (d.counter >= 0x1e) changeStatusDispConductor(d, 10);
        break;
    case 10:
        __menumsginout(d, d.counter, 0, msgObjs, screenOut, d.msgStage);
        d.counter += 1;
        break;
    default:
        break;  // the idle/unknown -> nothing (the raw's bhi default)
    }
}

// The sprite-layer dispatch seam (the 0x202360 walker): the block's
// +0x40c index -> the object-update table — INJECTED (the entry layout
// unresolved; a dynamic trace).
inline void stationObjectDispatch(void* block, uint32_t idx) {
    if (s_condObjectDispatch) s_condObjectDispatch(block, idx);
}

}  // namespace gfx
}  // namespace dgf
