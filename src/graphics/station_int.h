// src/graphics/station_int.h — the byte-exact port of the original's
// DispStationInt (0x1d8218 Thumb, 0x1d8219..0x1d85e0).
//
// The station-interface overlay: a 3-state fade/sprite machine on the
// state block 0x6d5494, driving the sprite layer's fetch (0x213ffc),
// draw (0x1ac0c4), and rect/BLT (0x1ac01c) primitives.
//
// Source of truth: local/research/dumps/station_int_decode.md (the full
// register-level decode: every division chain, branch condition,
// literal-pool word, stack slot, and store order derived per
// instruction). The sprite layer is bindable seams per the established
// convention; the state words are the byte-exact mirror.
#pragma once

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace dgf {
namespace gfx {

// ── The state block (the 0x6d5494 mirror — every consumed word) ────────────
struct StationIntState {
    uint32_t state = 0;       // +0x00 (0 idle / 1 fade / 2 draw)
    uint32_t substate = 0;    // +0x04 (the walk gate: {2,3} -> return;
                              //   ==2 applies the -0x5a draw offset)
    uint32_t bound = 0;       // +0x08 (the item-color bound)
    uint32_t pad0c[2] = {};   // +0x0c..0x13
    uint32_t view14 = 0;      // +0x14 (the /30 quotient source + the
                              //   mod-60 color band)
    uint32_t counter = 0;     // +0x18 (0x34 = the state transition)
    uint32_t pad1c[2] = {};   // +0x1c..0x23
    uint32_t view24 = 0;      // +0x24 (the item-color compare bound)
    uint32_t bound28 = 0;     // +0x28 (the item-color compare bound)
    uint32_t selector = 0;    // +0x2c (the slot-table selector)
    uint32_t pad30 = 0;       // +0x30
    uint32_t scratch[14] = {};// +0x34..0x6b (the rect scratch, 0x6d54c8)
};

// The draw desc (the original builds it at 0x5be468) and the rect desc
// (the scratch at 0x6d54c8 = the state block + 0x34).
struct StationSpriteDesc {
    uint32_t f00 = 0;
    uint32_t f04 = 0;         // 0x28 on the draw path; the rect width field
    uint32_t f08 = 0;
    uint32_t f0c = 0;
    uint32_t color[2] = {};   // the pair at +0x10
};

// ── The sprite-layer seams ──────────────────────────────────────────────────
// 0x213ffc: handle -> the fetched record. The fetched-record contract:
//   +0x04 the null gate (0 -> the completion check),
//   +0x08 the completion-limit base ((v+8)*30-2),
//   +0x14 the item cursor (incremented per frame),
//   +0x1c the completion increment target.
// 0x1ac0c4: the sprite draw (r0=0, r1=fetched, r2=desc) — the
//   three-argument contract (confirmed; r4 is callee-saved).
// 0x1ac01c: the rect/BLT (r0=0, r1=the scratch tag 0x6d54c8, r2=desc) —
//   the terminal tail call.
inline void* (*s_stationFetch)(uint32_t handle) = nullptr;
inline void (*s_stationDraw)(uint32_t zero, void* sprite, const void* desc) = nullptr;
inline void (*s_stationRect)(uint32_t zero, uint32_t tag, const void* desc) = nullptr;

// ── The slot record (the 0x429fc0 + selector*4 layout) ─────────────────────
struct StationSlot {
    uint32_t pad000[78] = {};    // +0x000..0x137 (0x138 bytes)
    uint32_t items = 0;          // +0x138 (the item-record host pointer)
    uint32_t pad13c[81] = {};  // +0x13c..0x27f
    uint32_t f280 = 0;           // +0x280
    uint32_t pad284[3] = {};     // +0x284..0x28f
    uint32_t f290 = 0;           // +0x290
    uint32_t pad294[3] = {};     // +0x294..0x29f
    uint32_t f2a0 = 0;           // +0x2a0
};

// The slot table (the original's 0x429fc0, indexed by the selector). The
// original builds it in InitStationInt (0x1d80a5); the clean-room has not
// yet ported that producer, so the table is not produced in production.
// The seam defaults to a zeroed table, under which the body's item walk is
// dormant (items == 0) and only the state machine, the rect passes, and the
// main-draw run (the SAFE degradation, the comMem-null pattern). Bind the
// real table (a contiguous StationSlot array, the selector as a direct
// index) once InitStationInt lands.
inline const StationSlot* s_stationSlotTbl = nullptr;
inline const StationSlot (&defaultStationSlotTable())[16] {
    static StationSlot slots[16] = {};
    return slots;
}
inline const StationSlot* stationSlotTable() {
    return s_stationSlotTbl ? s_stationSlotTbl : defaultStationSlotTable();
}
inline void BindStationSlotTable(const StationSlot* tbl) { s_stationSlotTbl = tbl; }

// The item record (the +0x138 target): the items at +0x00, stride 0x1c,
// terminated by a 0xffffffff first word. The item fields:
//   +0x00 the terminator/window (the -0x2e0/-0x303 low-byte range test)
//   +0x0c y, +0x10 x, +0x14 width, +0x18 the color-band compare
struct StationItem {
    uint32_t w00 = 0;         // +0x00 (the range-test word)
    uint32_t w04 = 0;         // +0x04
    uint32_t w08 = 0;         // +0x08
    uint32_t y = 0;           // +0x0c
    uint32_t x = 0;           // +0x10
    uint32_t width = 0;       // +0x14
    uint32_t color = 0;       // +0x18
    uint32_t pad1c = 0;       // +0x1c
};

static_assert(offsetof(StationIntState, state) == 0x00, "state @ +0x00");
static_assert(offsetof(StationIntState, substate) == 0x04, "substate @ +0x04");
static_assert(offsetof(StationIntState, bound) == 0x08, "bound @ +0x08");
static_assert(offsetof(StationIntState, view14) == 0x14, "view14 @ +0x14");
static_assert(offsetof(StationIntState, counter) == 0x18, "counter @ +0x18");
static_assert(offsetof(StationIntState, view24) == 0x24, "view24 @ +0x24");
static_assert(offsetof(StationIntState, bound28) == 0x28, "bound28 @ +0x28");
static_assert(offsetof(StationIntState, selector) == 0x2c, "selector @ +0x2c");
static_assert(offsetof(StationIntState, scratch) == 0x34, "the scratch @ +0x34");
static_assert(offsetof(StationSlot, items) == 0x138, "items @ +0x138");
static_assert(offsetof(StationSlot, f280) == 0x280, "f280 @ +0x280");
static_assert(offsetof(StationSlot, f290) == 0x290, "f290 @ +0x290");
static_assert(offsetof(StationSlot, f2a0) == 0x2a0, "f2a0 @ +0x2a0");
static_assert(sizeof(StationSlot) == 0x2a4, "the slot record is 0x2a4 bytes");

// The fade/gray color composition (the vdup/vshr/vshl/vmov chain):
// out = (lowWord | (a << 24), a >> 8). The fade paths OR 0x6464; the
// item-walk paths OR 0x8080 and pre-pack 0x80808080 as the identity.
inline void stationComposeColor(uint32_t a, uint32_t lowWord, uint32_t out[2]) {
    out[0] = lowWord | (a << 24);
    out[1] = a >> 8;
}

// ── The rect passes (0x1d8318-0x1d83a8) — the TERMINAL tail calls ──────────
inline void stationWalk(StationIntState& st) {
    uint32_t r8, r2;
    if (st.state == 2) {                                   // 0x1d851c
        r8 = 0x156;
        r2 = 0x4f;
    } else if (st.state == 1) {                            // 0x1d8582
        uint32_t v = st.counter * 3;
        if (v >= 0x50) v = 0x50;
        r2 = v - 1;
        r8 = 0x1a6 - v;
    } else {                                               // 0x1d8330
        int32_t v = 0x50 - static_cast<int32_t>(st.counter) * 6;
        if (v < 0) v = 0;                                  // the bic clamp
        r2 = static_cast<uint32_t>(v) - 1;
        r8 = 0x1a6 - static_cast<uint32_t>(v);
    }
    // The rect scratch — the raw store image (0x1d8362-0x1d839e).
    uint32_t w[14] = {};
    w[0] = 0x1000;        // +0x34
    w[1] = 0x28;          // +0x38
    w[2] = 0xffffffb5u;   // +0x3c  (-0x4b)
    w[4] = 0x80000000u;   // +0x44
    w[5] = 0x2a2;         // +0x48
    w[7] = 0x80000000u;   // +0x50
    w[8] = 0xffffffb5u;   // +0x54
    w[9] = r2;            // +0x58
    w[10] = 0x80000000u;  // +0x5c
    w[11] = 0x2a2;        // +0x60
    w[12] = r2;           // +0x64
    w[13] = 0x80000000u;  // +0x68
    w[3] = 0;             // +0x40 (pass 1)
    w[6] = 0;             // +0x4c (pass 1)
    if (s_stationRect) s_stationRect(0, 0x6d54c8u, w);
    // Pass 2 (0x1d8386-0x1d83a8): the x base r8; the 0x1a5 fields; the
    // tail call ends the frame.
    w[3] = r8;            // +0x40
    w[6] = r8;            // +0x4c
    w[9] = 0x1a5;         // +0x58
    w[12] = 0x1a5;        // +0x64
    if (s_stationRect) s_stationRect(0, 0x6d54c8u, w);
}

// ── The station item-record host registry ──────────────────────────────────
// The +0x138 slot word is a u32 token (the flat 32-bit pointer in the
// original); the producers register the host pointer and store the token
// (the pdb data-tag pattern: idempotent, growable, token 0 = null).
inline std::vector<std::pair<const void*, uint32_t>>& stationItemsTable() {
    static std::vector<std::pair<const void*, uint32_t>> table;
    return table;
}
inline uint32_t stationItemsRegister(const void* host) {
    if (host == nullptr) return 0;
    auto& table = stationItemsTable();
    for (size_t i = 0; i < table.size(); ++i)
        if (table[i].first == host) return table[i].second;
    const uint32_t token = static_cast<uint32_t>(table.size() + 1);
    table.push_back({host, token});
    return token;
}
inline void* stationItemsResolve(uint32_t token) {
    auto& table = stationItemsTable();
    return (token == 0 || token > table.size()) ? nullptr
        : const_cast<void*>(table[token - 1].first);
}
inline void stationItemsReset() { stationItemsTable().clear(); }

// The walk exit = 0x1d8312: the substate {2,3} -> return; else the rects.
inline void stationWalkExitGate(StationIntState& st) {
    if (st.substate - 2 <= 1) return;
    stationWalk(st);
}

// ── The item walk (0x1d83be-0x1d8524) — the state-2 draw path's loop ───────
// rec = the fetched record; itemsRec = the slot's +0x138 record (the
// items at +0x00, stride 0x1c, 0xffffffff-terminated). The per-frame
// cursor (rec+0x14, incremented by the caller) drives the mod-30
// dispatch; the loop visits every item (the per-item draw), ending at
// the terminator -> the rect passes.
inline void stationItemWalk(StationIntState& st, void* recVoid, void* itemsVoid,
                            const StationSpriteDesc& desc) {
    auto* rec = static_cast<uint32_t*>(recVoid);
    auto* itemsRec = static_cast<uint32_t*>(itemsVoid);
    const uint32_t rem = rec[0x14 / 4] % 30u;              // Site A
    const uint32_t q = rec[0x14 / 4] / 30u;                // [sp+0x10] = the cursor/30
    const uint32_t* it = itemsRec;                         // the item walk
    for (;;) {
        if (it[0] + 1 == 0) { stationWalkExitGate(st); return; }  // the terminator
        const StationItem& item =
            *reinterpret_cast<const StationItem*>(it);
        uint32_t color[2];
        bool skip = false;
        if (rem == 0) {                                    // 0x1d83fc
            if (item.color > q || item.color > st.bound) {
                if (q <= st.bound) {                       // 0x1d859a
                    color[0] = 0x80808080u; color[1] = 0;
                } else {
                    // Site B (0x1d840e): (view14 - 30*bound) / 60.
                    const uint32_t v = st.view14 - 30u * st.bound;
                    stationComposeColor(v / 60u, 0x8080u, color);
                }
            } else {
                color[0] = 0x80808080u; color[1] = 0;
            }
        } else if (rem == 3) {                             // 0x1d854c Site C
            const uint32_t rem60 = st.view14 % 60u;
            stationComposeColor((rem60 << 8) / 30u, 0x8080u, color);
        } else {
            if (item.color > st.bound28) {                 // 0x1d8504
                skip = true;                               // -> the loop control
            } else if (item.color > st.view24) {           // 0x1d850c
                const uint32_t rem60 = st.view14 % 60u;
                stationComposeColor((rem60 << 8) / 30u, 0x8080u, color);
            } else {                                       // 0x1d8510
                color[0] = 0x80808080u; color[1] = 0;
            }
        }
        if (!skip) {
            // The per-item draw (0x1d8478-0x1d84da): the fetch with the
            // state word as the handle; the geometry variant 2|0 from the
            // 0x1d84a8: cmp (w-0x303),3 / it hi / cmp.hi (w-0x2e0),1 /
            // ite ls — the OR of the two unsigned ranges.
            const uint32_t w = item.w00;
            const bool inWindow =
                ((w - 0x303u) <= 3u) || ((w - 0x2e0u) <= 1u);
            const uint32_t variant = inWindow ? 2u : 0u;
            const void* sprite = s_stationFetch ? s_stationFetch(st.state) : nullptr;
            StationSpriteDesc d2;
            d2.f04 = 0x28 - item.width;
            d2.f08 = item.y + desc.f08 - variant;          // 0x1d84c8
            d2.f0c = item.x + desc.f0c - variant;          // 0x1d84ce
            d2.color[0] = color[0];
            d2.color[1] = color[1];
            if (s_stationDraw) s_stationDraw(0, const_cast<void*>(sprite), &d2);
        }
        it += 7;                                           // the 0x1c stride (7 words)
    }
    // The walk exit -> the rect passes (0x1d84ee-0x1d84f0 -> 0x1d8312).
    stationWalk(st);
}

// ── The per-frame body (0x1d8219) ───────────────────────────────────────────
inline void dispStationInt(StationIntState& st, const StationSlot* slotTable,
                           uint32_t fetchHandle) {
    const uint32_t state = st.state;
    if (state == 0) return;                                // 0x1d8228

    uint32_t colorPair[2];
    bool draw = false;
    StationSpriteDesc desc;

    if (state == 2) {                                      // 0x1d8294
        colorPair[0] = 0x80646464u;                        // the pool 0x1d85dc
        colorPair[1] = 0;
        draw = true;
    } else {
        const uint32_t old = st.counter;
        st.counter = old + 1;                              // 0x1d8234
        if (st.counter == 0x34) {                          // 0x1d8236
            st.counter = 0;                                // 0x1d8276
            if (state == 1) {
                st.state = 2;                              // the ite eq arm
                colorPair[0] = 0x80646464u;                // the beq -> the draw
                colorPair[1] = 0;
                draw = true;
            } else {
                st.state = 0;                              // the ite ne arm
                return;
            }
        } else if (state == 1) {                           // 0x1d8286
            if (st.counter > 0x14) {                       // the raw cmp r2,#0x14 (the NEW counter)
                const int32_t a = (static_cast<int32_t>(old) - 0x13) << 2;
                if (a <= 0x80) {
                    stationComposeColor(static_cast<uint32_t>(a), 0x6464u, desc.color);
                    colorPair[0] = desc.color[0];
                    colorPair[1] = desc.color[1];
                    draw = true;
                } else {
                    stationWalk(st);                       // the terminal rects
                    return;
                }
            } else {
                stationWalk(st);
                return;
            }
        } else {                                           // 0x1d823c
            const int32_t a = (15 - static_cast<int32_t>(old)) << 3;
            if (a <= 0) {
                stationWalk(st);
                return;
            }
            stationComposeColor(static_cast<uint32_t>(a), 0x6464u, desc.color);
            colorPair[0] = desc.color[0];
            colorPair[1] = desc.color[1];
            draw = true;
        }
    }

    if (!draw) return;

    // ── The draw path (0x1d829a) ────────────────────────────────────────
    const StationSlot& slot = slotTable[st.selector];
    desc.f04 = 0x28;
    desc.f08 = slot.f280;
    desc.f0c = slot.f290 - (st.substate == 2 ? 0x5a : 0);  // 0x1d82b8 (substate)
    desc.color[0] = colorPair[0];
    desc.color[1] = colorPair[1];
    void* fetched = s_stationFetch ? s_stationFetch(fetchHandle) : nullptr;
    if (s_stationDraw) s_stationDraw(0, fetched, &desc);

    // ── The tail dispatch (0x1d8302-0x1d8316): state==2 -> the item tail
    // directly (no substate check); state!=2 -> the substate {2,3} returns,
    // else the rect passes. ─────────────────────────────────────────────
    if (st.state == 2) {
        if (fetched != nullptr && slot.items != 0) {
            auto* rec = static_cast<uint32_t*>(fetched);
            rec[0x14 / 4] += 1;                            // 0x1d83b4
            // The +0x138 slot word holds the item-record TOKEN (the
            // registry convention — the u32 field cannot hold a 64-bit
            // host pointer); resolve once for both branches.
            auto* items = static_cast<uint32_t*>(stationItemsResolve(slot.items));
            if (rec[0x4 / 4] == 0) {                       // 0x1d83b8
                // The completion (0x1d8524): the limit ((v+8)*30-2); the
                // marker path -> the rects DIRECTLY (0x1d85b8 b 0x1d8318,
                // bypassing the substate gate); the quotient path -> the
                // item loop.
                const uint32_t v = rec[0x8 / 4];
                const uint32_t lim = (v + 8) * 30 - 2;
                if (rec[0x14 / 4] >= lim) {
                    rec[0x14 / 4] = 0xffffffffu;           // 0x1d85b2
                    rec[0x1c / 4] += 1;                    // 0x1d85b6
                    stationWalk(st);                       // 0x1d85b8 -> 0x1d8318
                    return;
                }
                stationItemWalk(st, rec, items, desc);     // -> the loop
                return;
            }
            // 0x1d83be: the SENTINEL = the items record's [0] (== -1 ->
            // 0x1d8312, the substate gate) — NOT the fetched rec[0].
            if (items == nullptr || items[0] + 1 == 0) {
                stationWalkExitGate(st);
                return;
            }
            stationItemWalk(st, rec, items, desc);
            return;                                        // the loop's exits gate
        }
        stationWalk(st);                                   // the state-2 no-record -> the rects
        return;
    }
    if (st.substate - 2 <= 1) return;                      // {2,3} -> return
    stationWalk(st);                                       // the terminal rects
}

}  // namespace gfx
}  // namespace dgf
