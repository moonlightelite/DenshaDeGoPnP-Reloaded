// pad_prompt.h — the menu pad-prompt state procs (the 0x430740 procF
// targets): __fadein (0x202009, state 1), __draw (0x201c0d, state 2),
// __fadeout (0x201a81, state 3) + the _padexadd 0x428-byte block.
//
// The block (the original's _padexadd, per the decompiles):
//   +0x00/+0x04: the base x/y
//   +0x08..+0x267: SEVENTEEN 0x20-stride sprite-slot groups (each: x@+0,
//     y@+4, the getPadType texture column at +(padType+5)*4 — up to 12
//     TXM_HEAD* slots), reached as the walks {+8,+0x68,+0xc8,+0x128(?)} —
//     the decompiles' 17 slots: +8, +0x68, +0xc8, +0xe8, +0x108, +0x128,
//     +0x148, +0x168, +0x188, +0x1a8, +0x1c8, +0x1e8, +0x208, +0x228,
//     +0x248 (the fadein's 15 + the draw's extras)
//   +0x408: the state (1 = fadein, 2 = draw, 3 = fadeout, 0 = idle)
//   +0x40c: the pad flags (the blink gates read bits 30/31)
//   +0x414: the fade counter; +0x418: the pulse counter (mod 0x20);
//   +0x41c: the grow counter (8 max)
//
// The procs create the prompt sprites through the entrySprite1 LEDGER
// entry (the original's 0x1ac104 = entrySprite + the entry1 {ptr, 1}
// record) — the seams mirror the conductor's conventions.
#pragma once

#include <cstdint>
#include <cstddef>
#include <cstring>
#include "conductor_ui.h"  // CondRegSprite (the layout mirror)

namespace dgf {
namespace gfx {

// The block size: the walks end at +0x428, but the fade edges memset
// +0x41c..+0x450 (0x34 bytes) and the per-slot grow counters span
// +0x41c+4*15 = +0x458 — the block is at least 0x460.
inline constexpr uint32_t kPadexSize = 0x460;
inline constexpr int kPadSlotCount = 15;   // the fadein/fadeout walk count

// The _padexadd block (the raw 0x428-byte image; the defined-behavior
// access through the byte helpers).
struct PadexBlock {
    uint8_t b[kPadexSize] = {};
};
inline PadexBlock& padexBlock() {
    static PadexBlock s;
    return s;
}
inline uint32_t padexGet(const PadexBlock& p, uint32_t off) {
    uint32_t v = 0;
    std::memcpy(&v, p.b + off, sizeof(v));
    return v;
}
inline void padexSet(PadexBlock& p, uint32_t off, uint32_t v) {
    std::memcpy(p.b + off, &v, sizeof(v));
}
inline uint32_t padexGetSafe(const PadexBlock& p, int32_t off) {
    if (off < 0 || off > (int32_t)sizeof(PadexBlock) - 4) return 0;
    uint32_t v = 0;
    std::memcpy(&v, p.b + off, sizeof(v));
    return v;
}
inline uint32_t recGet(const void* rec, uint32_t off) {
    uint32_t v = 0;
    std::memcpy(&v, static_cast<const std::byte*>(rec) + off, sizeof(v));
    return v;
}

// The seams (the host binds: the ledger creator + the pad type).
inline void* (*s_padCreateSprite)(void* win, void* tex, const void* reg) = nullptr;
inline int (*s_padGetType)() = 0;
// The raw slot handle -> the host TXM_HEAD* (the sidecar rehydration;
// the binding layer owns the sidecar access — the layering).
inline void* (*s_padResolveTex)(uint32_t handle) = nullptr;

// The fadein/fadeout/draw slot strides (the decompiles' local tables).
inline const uint32_t kPadexSlots[kPadSlotCount] = {
    0x8, 0x68, 0xc8, 0xe8, 0x108, 0x128, 0x148, 0x168,
    0x188, 0x1a8, 0x1c8, 0x1e8, 0x208, 0x228, 0x248};

// The quad-color tint (the AND-mask: word = (word & 0xff000000) | rgb) —
// the raw-record helper form shared with the drain.
inline void padexTint(uint8_t* rec, uint32_t rgb) {
    for (uint32_t off = 0x30; off <= 0x48; off += 8) {
        uint32_t v;
        std::memcpy(&v, rec + off, 4);
        v = (v & 0xff000000u) | rgb;
        std::memcpy(rec + off, &v, 4);
    }
}

// __fadein (0x202009): the 20-frame fade-in. Per slot with a texture at
// the (padType+5)*4 column: create at (x + base_x + the fade spread,
// y + base_y), the fade alpha ((i<<7)/0x14 << 16 into the color words).
// The counter +1; at > 0x14: the state -> 2, the counter 0, the +0x41c
// region cleared (0x34 bytes).
inline void padFadein(PadexBlock& p, int param2) {
    const int32_t baseX = (int32_t)padexGet(p, 0x00);
    const int32_t baseY = (int32_t)padexGet(p, 0x04);
    const int padType = s_padGetType ? s_padGetType() : 0;
    int32_t i = (int32_t)padexGet(p, 0x414);
    const uint32_t texCol = (uint32_t)(padType + 5) * 4;
    for (int n = 0; n < kPadSlotCount; ++n) {
        uint8_t* slot = p.b + kPadexSlots[n];
        uint32_t texHandle = 0;
        std::memcpy(&texHandle, slot + texCol, 4);
        if (texHandle != 0) {
            // The handle -> the host TXM_HEAD* (the raw slots store 32-bit
            // handles; passing &handle would hand the creator a stack
            // temporary as the texture pointer).
            void* tex = s_padResolveTex ? s_padResolveTex(texHandle) : nullptr;
            if (!tex) continue;   // unregistered: the safe skip
            int32_t sx = (int32_t)padexGet(p, kPadexSlots[n]);
            int32_t sy = (int32_t)padexGet(p, kPadexSlots[n] + 4);
            // The reg: {flags=param2, field04=y, field08=x+spread, ...} —
            // the decompile: rsp._8 = x + base + spread(0x1e - i*0x1e/0x14);
            // rsp._12 = y + base; rsp._4 = param2.
            CondRegSprite reg{};
            reg.flags = (uint32_t)param2;
            reg.field04 = (uint32_t)sy;
            reg.field08 = (uint32_t)(sx + baseX + (0x1e - (i * 0x1e) / 0x14));
            reg.field0c = (uint32_t)sy + (uint32_t)baseY;
            if (s_padCreateSprite) {
                uint8_t* rec = static_cast<uint8_t*>(
                    s_padCreateSprite(nullptr, tex, &reg));
                if (rec) {
                    const uint32_t alpha =
                        (uint32_t)(((i << 7) / 0x14) * 0x1000000);
                    for (uint32_t off = 0x30; off <= 0x48; off += 8) {
                        uint32_t v;
                        std::memcpy(&v, rec + off, 4);
                        v = (v & 0x00ffffffu) | alpha;
                        std::memcpy(rec + off, &v, 4);
                    }
                }
            }
        }
    }
    i += 1;
    padexSet(p, 0x414, (uint32_t)i);
    if (i > 0x14) {
        padexSet(p, 0x408, 2);
        padexSet(p, 0x414, 0);
        std::memset(p.b + 0x41c, 0, 0x34);
    }
}

// __fadeout (0x201a81): the 32-frame fade-out — the same walk, the alpha
// ((0x20 - i) * 0x4000000), the x spread (i*0x1e)>>5. At > 0x20: the
// state -> 0, the counter 0, the +0x41c clear.
inline void padFadeout(PadexBlock& p, int param2) {
    const int32_t baseX = (int32_t)padexGet(p, 0x00);
    const int32_t baseY = (int32_t)padexGet(p, 0x04);
    const int padType = s_padGetType ? s_padGetType() : 0;
    int32_t i = (int32_t)padexGet(p, 0x414);
    const uint32_t texCol = (uint32_t)(padType + 5) * 4;
    for (int n = 0; n < kPadSlotCount; ++n) {
        uint8_t* slot = p.b + kPadexSlots[n];
        uint32_t texHandle = 0;
        std::memcpy(&texHandle, slot + texCol, 4);
        if (texHandle != 0) {
            void* tex = s_padResolveTex ? s_padResolveTex(texHandle) : nullptr;
            if (!tex) continue;
            int32_t sx = (int32_t)padexGet(p, kPadexSlots[n]);
            int32_t sy = (int32_t)padexGet(p, kPadexSlots[n] + 4);
            int32_t spread = i * 0x1e;
            if (spread < 0) spread += 0x1f;
            spread = spread >> 5;
            CondRegSprite reg{};
            reg.flags = 0xffffffffu;   // the decompile's DAT_0060e1c0
            reg.field04 = (uint32_t)sy;
            reg.field08 = (uint32_t)(sx + baseX + spread);
            reg.field0c = (uint32_t)sy + (uint32_t)baseY;
            if (s_padCreateSprite) {
                uint8_t* rec = static_cast<uint8_t*>(
                    s_padCreateSprite(nullptr, tex, &reg));
                if (rec) {
                    const uint32_t alpha =
                        (uint32_t)((0x20 - i) * 0x4000000);
                    for (uint32_t off = 0x30; off <= 0x48; off += 8) {
                        uint32_t v;
                        std::memcpy(&v, rec + off, 4);
                        v = (v & 0x00ffffffu) | alpha;
                        std::memcpy(rec + off, &v, 4);
                    }
                }
            }
        }
    }
    i += 1;
    padexSet(p, 0x414, (uint32_t)i);
    if (i > 0x20) {
        padexSet(p, 0x408, 0);
        padexSet(p, 0x414, 0);
        std::memset(p.b + 0x41c, 0, 0x34);
    }
}

// __draw (0x201c0d): the per-frame draw. The two row groups: the main
// slots +8 and +0x68 each span THREE 0x20 sub-slots (+8/+0x28/+0x48,
// +0x68/+0x88/+0xa8) — the walk's +0x20 pre-advance + the -0x20/-0x1c
// reads = the slot heads. The tex = slot+0x14 + padType*4. The blink
// gates: the k==1 skipped unless the flags bit31; the k==2 unless bit30.
// The pulse: the alpha ((0x20-pulse)<<26) + the scale (pulse*0x30+0x1000).
// The k==0 shadow pair (0x80282828). Then the bottom box walk (+0xc8..
// +0x248, the 0x80808080 + the shadow pairs). Then the grow-in walk (the
// per-slot counters at +0x41c+4i, the <<9 scale, the 8 cap, the
// 0x8050805c outer + the 0x801a2a1e inner), the frame counters +1.
inline void padDraw(PadexBlock& p, int param2) {
    const int32_t baseX = (int32_t)padexGet(p, 0x00);
    const int32_t baseY = (int32_t)padexGet(p, 0x04);
    const int padType = s_padGetType ? s_padGetType() : 0;
    const uint32_t flags = padexGet(p, 0x40c);
    const uint32_t pulse = padexGet(p, 0x418) % 0x20;
    const uint32_t pulseAlpha = (0x20 - pulse) * 0x4000000u;
    const uint32_t pulseScale = pulse * 0x30 + 0x1000;
    const uint32_t group0[3] = {0x8, 0x28, 0x48};
    const uint32_t group1[3] = {0x68, 0x88, 0xa8};
    for (int row = 0; row < 2; ++row) {
        const uint32_t* slots = (row == 0) ? group0 : group1;
        for (int k = 0; k < 3; ++k) {
            const uint32_t slot = slots[k];
            uint32_t texHandle = 0;
            std::memcpy(&texHandle, p.b + slot + 0x14 + (uint32_t)padType * 4, 4);
            if (texHandle == 0) continue;
            void* tex = s_padResolveTex ? s_padResolveTex(texHandle) : nullptr;
            if (!tex) continue;
            if (k == 1 && ((int32_t)flags >= 0)) continue;
            if (k == 2 && ((int32_t)(flags << 2) >= 0)) continue;
            if (!s_padCreateSprite) continue;
            CondRegSprite reg{};
            reg.field08 = (uint32_t)((int32_t)padexGet(p, slot) + baseX);
            reg.field0c = (uint32_t)((int32_t)padexGet(p, slot + 4) + baseY);
            reg.flags = (uint32_t)(param2 + 2 - k);
            reg.field10 = 0x80808080u;
            reg.cropWidth = 0x80808080u;
            uint8_t* rec = static_cast<uint8_t*>(
                s_padCreateSprite(nullptr, tex, &reg));
            if (!rec) continue;
            if (k == 0) {
                // The shadow pair.
                CondRegSprite r2{};
                r2.field08 = (uint32_t)(recGet(rec, 0x18) + 4);
                r2.field0c = (uint32_t)(recGet(rec, 0x1c) + 4);
                r2.flags = (uint32_t)(recGet(rec, 0x08) + 1);
                r2.field10 = 0x80282828u;
                s_padCreateSprite(nullptr, tex, &r2);
            }
            for (uint32_t off = 0x30; off <= 0x48; off += 8) {
                uint32_t v;
                std::memcpy(&v, rec + off, 4);
                v = (v & 0x00ffffffu) | pulseAlpha;
                std::memcpy(rec + off, &v, 4);
            }
            std::memcpy(rec + 0x5c, &pulseScale, 4);
            std::memcpy(rec + 0x60, &pulseScale, 4);
        }
    }
    // The bottom box walk: the main slots +0xc8..+0x248 (0x20 stride).
    for (uint32_t slot = 0xc8; slot <= 0x248; slot += 0x20) {
        uint32_t texHandle = 0;
        std::memcpy(&texHandle, p.b + slot + 0x14 + (uint32_t)padType * 4, 4);
        if (texHandle == 0) continue;
        void* tex = s_padResolveTex ? s_padResolveTex(texHandle) : nullptr;
        if (!tex) continue;
        if (!s_padCreateSprite) continue;
        CondRegSprite reg{};
        reg.flags = 0xffffffffu;
        reg.field08 = (uint32_t)((int32_t)padexGet(p, slot) + baseX);
        reg.field0c = (uint32_t)((int32_t)padexGet(p, slot + 4) + baseY);
        reg.field10 = 0x80808080u;
        uint8_t* rec = static_cast<uint8_t*>(
            s_padCreateSprite(nullptr, tex, &reg));
        if (!rec) continue;
        CondRegSprite r2{};
        r2.field08 = (uint32_t)(recGet(rec, 0x18) + 4);
        r2.field0c = (uint32_t)(recGet(rec, 0x1c) + 4);
        r2.flags = (uint32_t)(recGet(rec, 0x08) + 1);
        r2.field10 = 0x80282828u;
        s_padCreateSprite(nullptr, tex, &r2);
    }
    // The grow-in walk: the per-slot counters (+0x41c + 4*slotIdx), the
    // <<9 scale (the write + the growth read-modify with the 8 cap), the
    // 0x8050805c outer + the 0x801a2a1e inner.
    const uint32_t growSlots[kPadSlotCount] = {
        0x8, 0x68, 0xc8, 0xe8, 0x108, 0x128, 0x148, 0x168,
        0x188, 0x1a8, 0x1c8, 0x1e8, 0x208, 0x228, 0x248};
    for (int n = 0; n < kPadSlotCount; ++n) {
        const uint32_t slot = growSlots[n];
        const uint32_t counterOff = 0x41c + (uint32_t)n * 4;
        if (counterOff + 4 > 0x450) continue;  // the counter region ends at
                                               // +0x450 (the 13-word memset)
        uint32_t texHandle = 0;
        std::memcpy(&texHandle, p.b + slot + 0x14 + (uint32_t)padType * 4, 4);
        if (texHandle == 0) continue;
        void* tex = s_padResolveTex ? s_padResolveTex(texHandle) : nullptr;
        if (!tex) continue;
        if (!s_padCreateSprite) continue;
        const uint32_t counter = padexGet(p, counterOff);
        CondRegSprite reg{};
        reg.flags = (uint32_t)param2;
        reg.field08 = (uint32_t)((int32_t)padexGet(p, slot) + baseX);
        reg.field0c = (uint32_t)((int32_t)padexGet(p, slot + 4) + baseY);
        reg.field10 = 0x8050805cu;
        uint8_t* rec = static_cast<uint8_t*>(
            s_padCreateSprite(nullptr, tex, &reg));
        if (!rec) continue;
        const uint32_t alpha = counter << 0x1c;
        for (uint32_t off = 0x30; off <= 0x48; off += 8) {
            uint32_t v;
            std::memcpy(&v, rec + off, 4);
            v = (v & 0x00ffffffu) | alpha;
            std::memcpy(rec + off, &v, 4);
        }
        const uint32_t scale = counter << 9;
        std::memcpy(rec + 0x5c, &scale, 4);
        CondRegSprite r2{};
        r2.flags = (uint32_t)(recGet(rec, 0x08) + 1);
        r2.field08 = (uint32_t)(recGet(rec, 0x18) + 2);
        r2.field0c = (uint32_t)(recGet(rec, 0x1c) + 2);
        r2.field10 = 0x801a2a1eu;
        s_padCreateSprite(nullptr, tex, &r2);
        int32_t grown = (int32_t)counter + 1;
        if (grown > 8) grown = 8;
        padexSet(p, counterOff, (uint32_t)grown);
    }
    padexSet(p, 0x414, (padexGet(p, 0x414) + 1 < 0x10000u) ? padexGet(p, 0x414) + 1 : 0);
    padexSet(p, 0x418, (padexGet(p, 0x418) + 1 < 0x10000u) ? padexGet(p, 0x418) + 1 : 0);
}

}  // namespace gfx
}  // namespace dgf
