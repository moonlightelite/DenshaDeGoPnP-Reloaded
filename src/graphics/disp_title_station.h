// src/graphics/disp_title_station.h — the byte-exact port of
// DispTitle_station (0x17cb29), the station-title two-sprite draw: it looks
// up the station's TXM id from the stinf table (stinf[0x18 * StStartType]
// from the 0x42a270 array, StStartType from 0x6d5514), fetches the head
// with getTxmDatHead(gamespman, id) (gamespman from 0x6d4b94), then fills
// the function-local static sprite record (24 bytes at 0x5bfd00..0x5bfd17;
// the pointer passed to entryFastSprite1 is 0x5bfd08 = base + 8, i.e. the
// record's own bytes are written 8 BELOW the passed base too) and calls
// entryFastSprite1(0, head, &base) twice — the second call a Thumb tail
// `b.w`. The second sprite advances x by +3, rewrites the two colour words
// to 0x32808080 / 0 and bumps the two small words 0x8e -> 0x91 and
// 0x37 -> 0x38.
//
// Source of truth: Ghidra program `dgf` — DispTitle_station @ 0x17cb29
// (Thumb; the disassembly lists the entry at 0x17cb28, 44 instructions,
// code body to 0x17cbb5; an 8-byte LITERAL POOL follows at 0x17cbb8 —
// DATA, not instructions). Raw disassembly (GROUND TRUTH) verified
// instruction-by-instruction:
//
//   0017cb28: movw r2, #0x5514
//   0017cb2c: push {r3,r4,r5,r6,r7,r8,r9,lr}
//   0017cb30: movt r2, #0x6d         │ r2 = 0x6d5514 (StStartType slot)
//   0017cb34: movs r4, #0x18         │ r4 = 0x18 (the stinf stride)
//   0017cb36: mov r7, r0             │ r7 = param_1
//   0017cb38: movw r3, #0xa270
//   0017cb3c: ldr r1, [r2,#0x0]      │ r1 = [0x6d5514] = StStartType
//   0017cb3e: movw r2, #0x4b94
//   0017cb42: movt r2, #0x6d         │ r2 = 0x6d4b94 (gamespman slot)
//   0017cb46: movt r3, #0x42         │ r3 = 0x42a270 (the stinf array)
//   0017cb4a: ldr r0, [r2,#0x0]      │ r0 = gamespman
//   0017cb4c: movw r6, #0xfc70
//   0017cb50: movt r6, #0x5b         │ r6 = 0x5bfc70 (rsp base at r6+0x98)
//   0017cb54: movs r5, #0x0          │ r5 = 0 (first strd's high word)
//   0017cb56: mul r2, r4, r1         │ r2 = (u32)(0x18 * StStartType) (low 32)
//   0017cb5a: mov.w r4, #0x80808080  │ r4 = 0x80808080 (first strd, IMMEDIATE)
//   0017cb5e: add.w r8, r6, #0x98    │ r8 = 0x5bfd08 (&rsp, the passed base)
//   0017cb62: ldr r1, [r3,r2]        │ r1 = [0x42a270 + 0x18*StStartType]
//   0017cb64: bl 0x00213ffc          │ pT = getTxmDatHead(gamespman, r1) -> r0
//   0017cb68: strd r4, r5, [r6,#0xa8]│ rsp[+0] = 0x80808080; rsp[+4] = 0
//   0017cb6c: mov r9, r0             │ r9 = pT
//   0017cb6e: adr r5, [0x17cbb8]     │ r5 = the literal pool address
//   0017cb70: ldrd r4, r5, [r5,#0x0] │ r4 = [0x17cbb8] = 0x32808080 (lit4);
//   0017cb74: mov.w lr, #0x8e        │ r5 = [0x17cbbc] = 0 (lit5); lr = 0x8e
//   0017cb78: movs r3, #0x37         │ r3 = 0x37
//   0017cb7a: mov r2, r8             │ r2 = &rsp
//   0017cb7c: mov r1, r9             │ r1 = pT
//   0017cb7e: movs r0, #0x0          │ r0 = 0
//   0017cb80: str.w r7, [r6,#0xa0]   │ rsp[-8] = param_1
//   0017cb84: str.w lr, [r6,#0xa4]   │ rsp[-4] = 0x8e (lr REPURPOSED as data)
//   0017cb88: str.w r3, [r6,#0x9c]   │ rsp[+4] = 0x37 (OVERWRITES the strd 0)
//   0017cb8c: bl 0x001ac0c4          │ entryFastSprite1(0, pT, &rsp)
//   0017cb90: add.w lr, r7, #0x3     │ lr = param_1 + 3
//   0017cb94: movs r3, #0x38         │ r3 = 0x38
//   0017cb96: movs r7, #0x91         │ r7 = 0x91
//   0017cb98: mov r2, r8             │ r2 = &rsp
//   0017cb9a: mov r1, r9             │ r1 = pT
//   0017cb9c: str.w lr, [r6,#0xa0]   │ rsp[-8] = param_1 + 3
//   0017cba0: strd r4, r5, [r6,#0xa8]│ rsp[+0] = 0x32808080 (lit4);
//   0017cba4: movs r0, #0x0          │ rsp[+4] = 0 (lit5)
//   0017cba6: str.w r7, [r6,#0xa4]   │ rsp[-4] = 0x91
//   0017cbaa: str.w r3, [r6,#0x9c]   │ rsp[+4] = 0x38 (OVERWRITES the strd 0)
//   0017cbae: pop.w {r3,r4,r5,r6,r7,r8,r9,lr}
//   0017cbb2: b.w 0x001ac0c4         │ TAIL CALL entryFastSprite1(0, pT, &rsp)
//
//   LITERAL POOL (data, hexdump-verified):
//     0x17cbb8: 80 80 80 32  => 0x32808080 (lit4)
//     0x17cbbc: 00 00 00 00  => 0 (lit5)
//
// ── Decode facts ───────────────────────────────────────────────────────────
//   * `mul r2, r4, r1` is the 16-bit Thumb 32x32->low-32 UNSIGNED multiply:
//     off = (u32)(0x18 * StStartType) mod 2^32. (The decompiler rendered a
//     spurious __aeabi_idiv here — a constprop artifact; the disassembly
//     shows two plain muls.)
//   * lr is REPURPOSED as a data register (mov.w lr, #0x8e / add.w lr,
//     r7, #0x3) — the real return address was saved by the push and is
//     restored by the final pop; the tail `b.w` never touches lr.
//   * The first strd's low word is the IMMEDIATE 0x80808080 (mov.w); the
//     literal pool (0x32808080 / 0) is loaded ONCE (ldrd at 0x17cb70) and
//     supplies ONLY the second strd.
//   * Write order, sprite 1: strd[+0,+4] (0x80808080/0) -> literal load ->
//     [-8] = param_1 -> [-4] = 0x8e -> [+4] = 0x37 (overwrite) -> call.
//     Sprite 2: [-8] = param_1+3 -> strd[+0,+4] (lit4/0) -> [-4] = 0x91 ->
//     [+4] = 0x38 (overwrite) -> tail call.
//   * The pointer passed to entryFastSprite1 is 0x5bfd08 (r8 = r6 + 0x98);
//     the record's own words [-8]/[-4] (0x5bfd00/0x5bfd04) sit 8 bytes
//     BELOW it (adjacent static storage in the original), while [+0]/[+4]
//     (0x5bfd08/0x5bfd0c) are the first two words of the passed base.
//   * param_2 (r1 at entry) is NEVER read — r1 is overwritten at 0x17cb3c
//     before any use.
//
// ── Process-globals (seams) ────────────────────────────────────────────────
//   0x6d5514  StStartType  int  — the station start-type index
//   0x6d4b94  gamespman    void* — the sprite-manager handle slot
//   0x42a270  stinf        u32[] — station-info array, stride 0x18 (6 words);
//                                   word read = the TXM id
//   0x5bfd08  rsp          u32[6] — the function-local static sprite record
//                                   (the symbol _ZZL17DispTitle_stationiiE3rsp;
//                                   the port models it at the PASSED base
//                                   0x5bfd08, with the function's own writes
//                                   at [-2], [-1], [0], [1])
//
// ── Porting conventions (matching auto_run_init.h / map_read.h) ───────────
//  * Byte-exact = the behaviour: the control flow + the exact operation
//    sequence, arguments and store order.
//   getTxmDatHead / entryFastSprite1 are SEAMS (bindable function
//    pointers), null-guarded when unbound.
//  * The four process-globals are bindable slot pointers; the test binds
//    fixtures, the host binds the production mirrors at integration.
//
// ── UNBOUND in the host (not live setup) ──────────────────────────────────
//  The stub dgf::DispTitle_station(int, int) in native_ports.h:6130 is
//  replaced by a forwarder to impl_DispTitle_station at integration; the
//  seams are bound there. Until then the byte-exact test
//  (tests/disp_title_station_test.cpp) is the only consumer.
#pragma once

#include <cstdint>

namespace dgf {

namespace disp_title_station_detail {

// getTxmDatHead(gamespman, id) -> TXM_HEAD (0x213ffc)
using GetTxmDatHeadFn = void* (*)(void* gamespman, int32_t id);
inline GetTxmDatHeadFn s_getTxmDatHead = nullptr;
inline void bindGetTxmDatHead(GetTxmDatHeadFn f) { s_getTxmDatHead = f; }

// entryFastSprite1(hwin, txmHead, sprite) (0x1ac0c4)
using EntryFastSprite1Fn = void (*)(void* hwin, void* txmHead, void* sprite);
inline EntryFastSprite1Fn s_entryFastSprite1 = nullptr;
inline void bindEntryFastSprite1(EntryFastSprite1Fn f) {
    s_entryFastSprite1 = f;
}

// ── Global-data seams (bindable slot pointers) ────────────────────────────
inline int32_t*   p_stStartType = nullptr;  // 0x6d5514
inline void**     p_gamespman   = nullptr;  // 0x6d4b94
inline uint32_t*  p_stinf       = nullptr;  // 0x42a270 (stride 0x18 = 6 words)
inline uint32_t*  p_rsp         = nullptr;  // 0x5bfd08 (the passed base;
                                            // writes at [-2], [-1], [0], [1])

// The literal pool (0x17cbb8..0x17cbbf) — constants, not a seam:
inline constexpr uint32_t lit4 = 0x32808080u;  // [0x17cbb8]
inline constexpr uint32_t lit5 = 0u;            // [0x17cbbc]

}  // namespace disp_title_station_detail

// ── DispTitle_station (0x17cb29) — the byte-exact port ────────────────────
inline void impl_DispTitle_station(int32_t param_1, int32_t param_2) {
    namespace d = disp_title_station_detail;
    (void)param_2;  // r1 at entry is never read (overwritten at 0x17cb3c)

    // 0017cb3c: ldr r1, [0x6d5514] — StStartType
    const int32_t startType = d::p_stStartType ? *d::p_stStartType : 0;
    // 0017cb4a: ldr r0, [0x6d4b94] — gamespman
    void* gamespman = d::p_gamespman ? *d::p_gamespman : nullptr;
    // 0017cb56: mul r2, r4, r1 — (u32)(0x18 * StStartType), low 32 bits
    const uint32_t off = 0x18u * static_cast<uint32_t>(startType);
    // 0017cb62: ldr r1, [0x42a270 + off] — the TXM id
    const int32_t txmId = d::p_stinf ? d::p_stinf[off >> 2] : 0;
    // 0017cb64: bl getTxmDatHead(gamespman, txmId)
    void* pT = d::s_getTxmDatHead ? d::s_getTxmDatHead(gamespman, txmId)
                                  : nullptr;

    // ── Sprite 1 ──────────────────────────────────────────────────────────
    if (d::p_rsp) {
        // 0017cb68: strd r4, r5, [r6,#0xa8] — rsp[+0] = 0x80808080 (the
        // IMMEDIATE from mov.w r4); rsp[+4] = 0
        d::p_rsp[0] = 0x80808080u;
        d::p_rsp[1] = 0u;
        // 0017cb70: ldrd r4, r5, [0x17cbb8] — lit4 = 0x32808080, lit5 = 0
        // (loaded between the strd and the first call; used by sprite 2)
        // 0017cb80: str r7, [r6,#0xa0] — rsp[-8] = param_1
        d::p_rsp[-2] = static_cast<uint32_t>(param_1);
        // 0017cb84: str lr, [r6,#0xa4] — rsp[-4] = 0x8e (lr = 0x8e constant)
        d::p_rsp[-1] = 0x8eu;
        // 0017cb88: str r3, [r6,#0x9c] — rsp[+4] = 0x37 (overwrites the 0)
        d::p_rsp[1] = 0x37u;
    }
    // 0017cb8c: bl entryFastSprite1(0, pT, &rsp)
    if (d::s_entryFastSprite1)
        d::s_entryFastSprite1(
            nullptr, pT,
            d::p_rsp ? reinterpret_cast<void*>(d::p_rsp) : nullptr);

    // ── Sprite 2 ──────────────────────────────────────────────────────────
    if (d::p_rsp) {
        // 0017cb9c: str lr, [r6,#0xa0] — rsp[-8] = param_1 + 3
        d::p_rsp[-2] = static_cast<uint32_t>(param_1 + 3);
        // 0017cba0: strd r4, r5, [r6,#0xa8] — rsp[+0] = 0x32808080 (lit4);
        // rsp[+4] = 0 (lit5)
        d::p_rsp[0] = d::lit4;
        d::p_rsp[1] = d::lit5;
        // 0017cba6: str r7, [r6,#0xa4] — rsp[-4] = 0x91
        d::p_rsp[-1] = 0x91u;
        // 0017cbaa: str r3, [r6,#0x9c] — rsp[+4] = 0x38 (overwrites the 0)
        d::p_rsp[1] = 0x38u;
    }
    // 0017cbb2: b.w entryFastSprite1(0, pT, &rsp) — the TAIL call
    if (d::s_entryFastSprite1)
        d::s_entryFastSprite1(
            nullptr, pT,
            d::p_rsp ? reinterpret_cast<void*>(d::p_rsp) : nullptr);
}

}  // namespace dgf
