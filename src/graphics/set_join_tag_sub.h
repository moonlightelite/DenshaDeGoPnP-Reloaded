// src/graphics/set_join_tag_sub.h — the byte-exact port of setJoinTag_sub
// (0x1c13fd), the join-stop RAIL_TRIG slot allocator + EVENT_TAG stamp: it
// finds the first of the 9 join-stop slots (0x6d2ed8, 0x38 stride) whose
// (short) flag at slot+4 is -1 (checked in slot order 0..8), returns if
// none, then (1) copies the 3×0x10 RAIL_TRIG records + the two tail words
// from the source rail into the slot, (2) moves the slot's route position
// by sign * (f4 + f5) with RilMoveRoute (sign = -1.0f when the source
// rail's line_direction (s16 @ +6) is nonzero, +1.0f otherwise; f4+f5 in
// one RN add, the multiply in a SECOND RN step — no FMA), (3) rewrites
// slot.dist/routeID from the moved pair, slot+0x30 = param_1 (OVERWRITING
// the just-copied tail word), and slot flag = 0x16 (s16 "in use"), and
// (4) stamps the EVENT_TAG (param_2) with the disassembly store order:
// +0x08 s16 = 0x16, +0x18 f32 = RilGetRoutePosDistForword({StartRoute
// (0x6f0428), 0.0f}, {newRid, newDist}), +0x20 s32 = (int)slot, +0x0c s32 =
// param_1, +0x00 s16 = 0, +0x02 s16 = 0, +0x04 s32 = 0, +0x10 s32 = -1,
// +0x14 s32 = -1.
//
// Source of truth: Ghidra program `dgf` — setJoinTag_sub @ 0x1c13fd (Thumb;
// the disassembly lists the entry at 0x1c13fc, 116 instructions, body to
// 0x1c1534). Raw disassembly (GROUND TRUTH) verified
// instruction-by-instruction. KEY DECODE FACTS:
//
//   * Args: r0 = param_1 (int), r1 = evtag (EVENT_TAG*), r2 = rail
//     (RAIL_TRIG*), s0 = f4 (float), s1 = f5 (float).
//   * Slot search (001c1410..001c1468): flag[i] = (int16)(0x6d2ed8 + 4 +
//     i*0x38) for i = 0..8; the first flag == -1 wins (the chain is a flat
//     if/else with one `beq` per slot at 001c1428/001c1430/.../001c1468);
//     no free slot -> epilogue (001c146a) with NO side effects.
//   * Slot base (001c1472/001c147a): rsb + lsl idiom -> 0x6d2ed8 + slot*0x38
//     (7*slot << 3 = slot*0x38).
//   * Copy (001c1480..001c14b8): 3×16-byte blocks rail -> slot, then
//     [slot+0x30] = *(rail+0x30), [slot+0x34] = *(rail+0x34). [slot+0x30]
//     is LATER overwritten by param_1 (001c14e2) — only [slot+0x34] keeps
//     its copied value.
//   * Floats: 001c14b2 vadd.f32 s0,s0,s1 (f4+f5, RN); 001c14be vmul.f32
//     s0,s15,s0 (sign*(...), RN). sign from 001c1418/22: s15 = (rail+6
//     s16 != 0) ? -1.0f (0xbf800000) : 1.0f (0x3f800000). Ported as
//     `sign * (f4 + f5)` — two RN steps, -ffp-contract=off.
//   * RilMoveRoute (001c14c6) receives pos = {slot.routeID (s32 @slot+8),
//     slot.dist (f32 @slot+0xc)} read BEFORE the call (001c14ba/bc) and
//     delta in s0; the moved pair is read back from sp (001c14ce/d0).
//   * Slot stores after the move (disasm order 001c14dc..001c14e6):
//     [slot+0xc] = newDist, [slot+0x30] = param_1, [slot+8] = newRid,
//     [slot+4] = 0x16 (strh).
//   * RilGetRoutePosDistForword (001c14f4) args: local_48 = {*(0x6f0428)
//     StartRoute, 0.0f}, local_30 = {newRid, newDist} (built at
//     001c14ea..001c14f0, i.e. AFTER the slot stores).
//   * EVENT_TAG stores (001c14fe..001c1512) in disasm order: +8 (s16 0x16),
//     +0x18 (f32 d), +0x20 (s32 slot), +0xc (s32 param_1), +0 (s16 0), +2
//     (s16 0), +4 (s32 0), +0x10 (s32 -1), +0x14 (s32 -1).
//
// ── Process-global layout (32-bit ARM, verified) ────────────────────────────
//   0x6d2ed8  join-stop slot table: 9 × 0x38 bytes. Slot layout:
//                +0x00..+0x2f  3 × 0x10 RAIL_TRIG records (copied)
//                +0x30         s32  (copied tail, then OVERWRITTEN: param_1)
//                +0x34         s32  (copied tail)
//                +0x04         s16  flag (-1 free, 0x16 in use)
//                +0x08/+0x0c   routeID (s32) / dist (f32) of record 0
//   0x6f0428  StartRoute       s32 — READ once
//
// ── Callee side-effects (verified against their disassembly / stubs) ────────
//   RilMoveRoute @ 0x208310: void(ROUTE_POS* pos, float delta) — moves
//     {routeID, dist} in place by the signed delta.
//   RilGetRoutePosDistForword @ 0x209104: float(const ROUTE_POS* a, const
//     ROUTE_POS* b) — forward distance between two {routeID, dist} pairs.
//
// ── Porting conventions (matching check_event_lecture.h / auto_run_init.h) ──
//  * The 2 callees are SEAMS (bindable function pointers); unbound = skip
//    (the moved pair stays as-read; the distance is 0.0f).
//  * The 2 process-globals are SEAMS: p_joinSlotTable (char* base of the
//    9×0x38 table), p_startRoute (int32*).
//  * Hardening (not in the original, noted per site): a null slot table or
//    null rail/evtag skips the work; the original would fault.
//
// ── UNBOUND in the host (not live yet) ──────────────────────────────────────
//  The stub dgf::setJoinTag_sub(int, void*, void*, float, float) in
//  native_ports.h:7215 is replaced by a forwarder to impl_setJoinTag_sub at
//  integration.
#pragma once

#include <cstddef>
#include <cstdint>

namespace dgf {

namespace set_join_tag_sub_detail {

// ── Function seams (original addresses, exact call shapes) ──────────────────
// pos is an 8-byte pair: pos[0] = routeID (s32), pos[1] = dist (f32 bits).
using RilMoveRouteFn = void (*)(int32_t* pos, float delta);  // 0x208310
inline RilMoveRouteFn s_rilMoveRoute = nullptr;
inline void bindRilMoveRoute(RilMoveRouteFn f) { s_rilMoveRoute = f; }

using RilGetRoutePosDistForwordFn =
    float (*)(const int32_t* a, const int32_t* b);  // 0x209104
inline RilGetRoutePosDistForwordFn s_rilGetRoutePosDistForword = nullptr;
inline void bindRilGetRoutePosDistForword(RilGetRoutePosDistForwordFn f) {
    s_rilGetRoutePosDistForword = f;
}

// ── Global-data seams (32-bit addresses in comments) ────────────────────────
inline char* p_joinSlotTable = nullptr;  // 0x6d2ed8 (9 × 0x38)
inline int32_t* p_startRoute = nullptr;  // 0x6f0428

// The flat slot search (001c1410..001c1468): first i in 0..8 with
// (int16)(table + 4 + i*0x38) == -1, else -1.
inline int32_t findFreeSlot(const char* tab) {
    for (int32_t i = 0; i <= 8; ++i) {
        if (*reinterpret_cast<const int16_t*>(tab + 4 + i * 0x38) == -1)
            return i;
    }
    return -1;
}

}  // namespace set_join_tag_sub_detail

// ── setJoinTag_sub (0x1c13fd) — the byte-exact port ─────────────────────────
inline void impl_setJoinTag_sub(int32_t param1, void* evtag, void* rail,
                                float f4, float f5) {
    namespace d = set_join_tag_sub_detail;
    if (!d::p_joinSlotTable || !rail || !evtag) return;  // hardening

    // 001c1404: r5 = (int16)(rail + 6) = line_direction
    const int16_t lineDir = *reinterpret_cast<int16_t*>(
        static_cast<char*>(rail) + 6);
    // 001c1418..001c1422: sign = (lineDir != 0) ? -1.0f : 1.0f
    const float sign = (lineDir != 0) ? -1.0f : 1.0f;

    // 001c1410..001c1468: the flat 9-slot search
    const int32_t slot = d::findFreeSlot(d::p_joinSlotTable);
    if (slot < 0) return;  // 001c146a: no free slot -> return
    char* sb = d::p_joinSlotTable + slot * 0x38;
    const char* rs = static_cast<const char*>(rail);

    // 001c1480..001c14a6: copy 3×0x10 RAIL_TRIG records rail -> slot
    for (int k = 0; k < 3; ++k) {
        const char* s = rs + k * 0x10;
        char* t = sb + k * 0x10;
        *reinterpret_cast<int32_t*>(t) = *reinterpret_cast<const int32_t*>(s);
        *reinterpret_cast<int32_t*>(t + 4) =
            *reinterpret_cast<const int32_t*>(s + 4);
        *reinterpret_cast<int32_t*>(t + 8) =
            *reinterpret_cast<const int32_t*>(s + 8);
        *reinterpret_cast<int32_t*>(t + 0xc) =
            *reinterpret_cast<const int32_t*>(s + 0xc);
    }
    // 001c14a8..001c14b8: tail words
    *reinterpret_cast<int32_t*>(sb + 0x30) =
        *reinterpret_cast<const int32_t*>(rs + 0x30);
    *reinterpret_cast<int32_t*>(sb + 0x34) =
        *reinterpret_cast<const int32_t*>(rs + 0x34);

    // 001c14b2: s0 = f4 + f5 (RN) ; 001c14be: s0 = sign * s0 (RN)
    const float delta = sign * (f4 + f5);

    // 001c14ba/001c14bc: pos = { slot.routeID, slot.dist } (pre-move)
    int32_t pos[2];
    pos[0] = *reinterpret_cast<int32_t*>(sb + 8);
    *reinterpret_cast<float*>(&pos[1]) = *reinterpret_cast<float*>(sb + 0xc);
    // 001c14c6: bl RilMoveRoute(pos, delta)
    if (d::s_rilMoveRoute) d::s_rilMoveRoute(pos, delta);

    // 001c14ca/001c14d6: StartRoute = *(0x6f0428)
    const int32_t startRoute = d::p_startRoute ? *d::p_startRoute : 0;
    // 001c14ce/001c14d0: the moved pair
    const int32_t newRid = pos[0];
    const float newDist = *reinterpret_cast<float*>(&pos[1]);

    // 001c14dc..001c14e6: slot stores (disasm order)
    *reinterpret_cast<float*>(sb + 0xc) = newDist;
    *reinterpret_cast<int32_t*>(sb + 0x30) = param1;  // overwrites the tail
    *reinterpret_cast<int32_t*>(sb + 8) = newRid;
    *reinterpret_cast<int16_t*>(sb + 4) = 0x16;

    // 001c14ea..001c14f0: local_48 = {StartRoute, 0.0f}, local_30 =
    // {newRid, newDist}
    int32_t l48[2] = {startRoute, 0};
    int32_t l30[2] = {newRid, 0};
    *reinterpret_cast<float*>(&l30[1]) = newDist;
    // 001c14f4: d = RilGetRoutePosDistForword(local_48, local_30)
    float dist = 0.0f;
    if (d::s_rilGetRoutePosDistForword) {
        dist = d::s_rilGetRoutePosDistForword(l48, l30);
    }

    // 001c14f8..001c1512: EVENT_TAG stores (disasm order)
    char* e = static_cast<char*>(evtag);
    *reinterpret_cast<int16_t*>(e + 8) = 0x16;
    *reinterpret_cast<float*>(e + 0x18) = dist;
    *reinterpret_cast<int32_t*>(e + 0x20) =
        static_cast<int32_t>(reinterpret_cast<uintptr_t>(sb) & 0xffffffffu);
    *reinterpret_cast<int32_t*>(e + 0xc) = param1;
    *reinterpret_cast<int16_t*>(e + 0) = 0;
    *reinterpret_cast<int16_t*>(e + 2) = 0;
    *reinterpret_cast<int32_t*>(e + 4) = 0;
    *reinterpret_cast<int32_t*>(e + 0x10) = -1;
    *reinterpret_cast<int32_t*>(e + 0x14) = -1;
}

}  // namespace dgf
