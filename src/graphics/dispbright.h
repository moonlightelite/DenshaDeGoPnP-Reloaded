// src/graphics/dispbright.h — the byte-exact port of DispBright (0x17ca45),
// the two-sprite brightness HUD draw: it clamps param_2 into 0..5 (an
// UNSIGNED compare), derives two brightness values by signed division
// ((clamp << 7) / 5 and (clamp << 5) / 5), widens each into a 64-bit pair
// with a NEON chain (vdup.32 -> vshr.s64 #0x20 -> vshl.I64 #0x18 == sign-
// extend to 64 bits, then << 24 with 64-bit wrap), splits the 64-bit result
// into the sprite's two colour words (low | 0x808080 / low | 0x104040, high
// | 0), and pushes two _regsprite records (24-byte stack-local statics at
// 0x5bc628) through getTxmDatHead(gamespman, 0x119 / 0x117) +
// entryFastSprite1(0, head, &rsp) — the second call a Thumb tail `b.w`.
//
// Source of truth: Ghidra program `dgf` — DispBright @ 0x17ca45 (Thumb; the
// disassembly lists the entry at 0x17ca44, 68 instructions, body to
// 0x17cb21). Raw disassembly (GROUND TRUTH) verified instruction-by-
// instruction:
//
//   0017ca44: push {r3,r4,r5,r6,r7,r8,r9,r10,r11,lr}
//   0017ca48: movs r6, #0x5          │ r6 = 5
//   0017ca4a: cmp r6, r1             │ cmp 5, param_2
//   0017ca4c: mov r8, r0             │ r8 = param_1
//   0017ca4e: it ge                  │ UNSIGNED condition (GE = CF=0):
//   0017ca50: mov.ge r6, r1          │ if (5u >= (u32)param_2) r6 = param_2
//   0017ca52: movs r1, #0x5          │ r1 = 5
//   0017ca54: lsls r0, r6, #0x7      │ r0 = clamp << 7
//   0017ca56: movw r10, #0x4b94      ┐
//   0017ca5a: movw r4, #0x8080       │ r4 = 0x8080 (low half of 0x808080)
//   0017ca5e: blx 0x0017c1c8         │ __aeabi_idiv(r6<<7, 5) -> r0 = a1
//   0017ca62: vdup.32 d16, r0        │ d16 = {a1, a1} (two 32-bit lanes)
//   0017ca66: movw r9, #0xc5f8       ┐
//   0017ca6a: movt r9, #0x5b         │ r9 = 0x5bc5f8 (rsp static at r9+0x30)
//   0017ca6e: movt r10, #0x6d        │ r10 = 0x6d4b94 (gamespman slot)
//   0017ca72: vshr.s64 d16, d16, #0x20 │ d16 = (int64)d16 >> 32
//   0017ca76: movt r4, #0x80         │ r4 = 0x808080 (first sprite mask)
//   0017ca7a: vshl.I64 d17, d16, #0x18 │ d17 = (int64)d16 << 24 (64-bit wrap)
//   0017ca7e: movs r5, #0x0
//   0017ca80: vmov r2, r3, d17       │ r2 = d17 low32; r3 = d17 high32
//   0017ca84: add.w r11, r9, #0x30   │ r11 = 0x5bc628 (&rsp, the static)
//   0017ca88: orrs r2, r4            │ r2 = d17[0] | 0x808080
//   0017ca8a: orrs r3, r5            │ r3 = d17[1] | 0
//   0017ca8c: ldr.w r0, [r10,#0x0]   │ r0 = gamespman = [0x6d4b94]
//   0017ca90: movw r1, #0x119
//   0017ca94: strd r2, r3, [r9,#0x40]│ rsp[+16] = d17[0]|0x808080;
//   0017ca98: mov.w r5, #0x8000      │ rsp[+20] = d17[1]
//   0017ca9c: bl 0x00213ffc          │ getTxmDatHead(gamespman, 0x119) -> r0
//   0017caa0: movs r4, #0x5a
//   0017caa2: movs r3, #0x31
//   0017caa4: mov r2, r11            │ r2 = &rsp
//   0017caa6: mov r1, r0             │ r1 = head
//   0017caa8: movs r0, #0x0          │ r0 = 0 (H_WIN)
//   0017caaa: str.w r3, [r9,#0x34]   │ rsp[+4]  = 0x31
//   0017caae: str.w r5, [r9,#0x30]   │ rsp[+0]  = 0x8000
//   0017cab2: movs r7, #0x0
//   0017cab4: str.w r4, [r9,#0x3c]   │ rsp[+12] = 0x5a
//   0017cab8: str.w r8, [r9,#0x38]   │ rsp[+8]  = param_1
//   0017cabc: bl 0x001ac0c4          │ entryFastSprite1(0, head, &rsp)
//   0017cac0: lsls r0, r6, #0x5      │ r0 = clamp << 5
//   0017cac2: movs r1, #0x5
//   0017cac4: movw r6, #0x4040       ┐
//   0017cac8: blx 0x0017c1c8         │ __aeabi_idiv(clamp<<5, 5) -> r0 = a2
//   0017cacc: vdup.32 d16, r0
//   0017cad0: movt r6, #0x10         │ r6 = 0x104040 (second sprite mask)
//   0017cad4: ldr.w r0, [r10,#0x0]   │ gamespman RE-READ
//   0017cad8: movw r1, #0x117
//   0017cadc: vshr.s64 d16, d16, #0x20
//   0017cae0: vshl.I64 d17, d16, #0x18
//   0017cae4: vmov r4, r5, d17       │ r4 = d17[0]; r5 = d17[1]
//   0017cae8: orrs r4, r6            │ r4 = d17[0] | 0x104040
//   0017caea: orrs r5, r7            │ r5 = d17[1] | 0
//   0017caec: strd r4, r5, [r9,#0x40]│ rsp[+16] = d17[0]|0x104040;
//   0017caf0: sub.w r6, r8, #0x2     │ r6 = param_1 - 2
//   0017caf4: bl 0x00213ffc          │ getTxmDatHead(gamespman, 0x117) -> r0
//   0017caf8: mov.w r3, #0x8000      ┐
//   0017cafc: movs r5, #0x63         │ r5 = 0x63 (99)
//   0017cafe: movt r3, #0x4000       │ r3 = 0x40008000
//   0017cb02: movs r4, #0x30
//   0017cb04: mov r1, r0
//   0017cb06: mov r2, r11            │ r2 = &rsp
//   0017cb08: str.w r6, [r9,#0x38]   │ rsp[+8]  = param_1 - 2
//   0017cb0c: movs r0, #0x0
//   0017cb0e: str.w r3, [r9,#0x30]   │ rsp[+0]  = 0x40008000
//   0017cb12: str.w r5, [r9,#0x3c]   │ rsp[+12] = 0x63
//   0017cb16: str.w r4, [r9,#0x34]   │ rsp[+4]  = 0x30
//   0017cb1a: pop.w {r3,r4,r5,r6,r7,r8,r9,r10,r11,lr}
//   0017cb1e: b.w 0x001ac0c4         │ TAIL CALL entryFastSprite1(0, head,
//                                     &rsp)
//
// ── Decode facts ───────────────────────────────────────────────────────────
//   * The clamp is an UNSIGNED compare: `cmp r6, r1; it ge; mov.ge r6, r1`
//     (GE = CF=0). r6 = ((u32)param_2 <= 5u) ? param_2 : 5. The decompiler
//     rendered it as the SIGNED `param_2 < 6` — that differs for negative
//     param_2 (e.g. -1): the hardware keeps 5, the decompiler would feed
//     -1 into the division. The disassembly is ground truth: negative
//     param_2 clamps to 5.
//   * The NEON chain: vdup.32 d16, a => the 64-bit lane = (u32)a in BOTH
//     halves; vshr.s64 #0x20 => arithmetic 64-bit >> 32 = sign-extend a to
//     64 bits; vshl.I64 #0x18 => arithmetic 64-bit << 24 (wrap mod 2^64).
//     Net: d17 = (uint64_t)(int64_t)a << 24. vmov rD, rDn, d17 splits it:
//     r2 = low32 (| mask -> rsp[+16]), r3 = high32 (| 0 -> rsp[+20]).
//     In the reachable range a1 in {0,25,51,76,102,128}, a2 in
//     {0,6,12,19,25,32} the high32 is always 0 — but the port keeps the
//     general 64-bit semantics.
//   * __aeabi_idiv (0x17c1c8): signed 32-bit division, truncate toward
//     zero — C++ int32_t / does exactly this.
//   * Store order (locked by the test): sprite 1: [rsp+16,rsp+20] (strd) ->
//     getTxm -> rsp[+4] -> rsp[+0] -> rsp[+12] -> rsp[+8] -> entryFast;
//     sprite 2: [rsp+16,rsp+20] (strd) -> rsp[+8] -> getTxm -> rsp[+0] ->
//     rsp[+12] -> rsp[+4] -> entryFast (tail b.w).
//   * gamespman ([0x6d4b94]) is read ONCE per getTxmDatHead call (0x17ca8c,
//     0x17cad4).
//
// ── Process-globals (seams) ────────────────────────────────────────────────
//   0x6d4b94  gamespman  void* — the sprite-manager handle slot
//   0x5bc628  rsp        u32[6] — the function-local static _regsprite
//                                   (the symbol _ZZL10DispBrightiiE3rsp)
//
// ── Porting conventions (matching auto_run_init.h / map_read.h) ───────────
//  * Byte-exact = the behaviour: the control flow + the exact operation
//    sequence and arguments.
//  * The two callees + __aeabi_idiv: the divisions are C++ / (identical
//    semantics); getTxmDatHead / entryFastSprite1 are SEAMS (bindable
//    function pointers), null-guarded when unbound.
//  * The two process-globals are bindable slot pointers; the test binds
//    fixtures, the host binds the production mirrors at integration.
//
// ── UNBOUND in the host (not live setup) ──────────────────────────────────
//  The stub dgf::DispBright(int, int) in native_ports.h:6688 is replaced by
//  a forwarder to impl_DispBright at integration; the seams are bound
//  there. Until then the byte-exact test (tests/dispbright_test.cpp) is
//  the only consumer.
#pragma once

#include <cstdint>

namespace dgf {

namespace dispbright_detail {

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
inline void**     p_gamespman = nullptr;  // 0x6d4b94
// 0x5bc628 recBright: the 44-byte _regsprite static shared by DispBright and
// the car-light bright handlers (car_light_funcs.h, recLight+0x30). Bound to
// its own storage here so the bright handlers never reach entryFastSprite1
// with a null record (the 2026-10-17 crash at logic frame 60 after the
// departure BrightCarLight call). Only the car-light handlers call it today.
inline uint32_t   recBrightWords[11] = {};
inline uint32_t*  p_rsp       = recBrightWords;  // 0x5bc628 (44 bytes, bound)

// ── The NEON chain (vdup.32 / vshr.s64 #0x20 / vshl.I64 #0x18 / vmov) ────
// d17 = (uint64_t)(int64_t)a << 24; lo = d17 & 0xffffffff (-> rsp[+16]
// after the mask OR), hi = d17 >> 32 (-> rsp[+20]).
inline void neonBrightWords(int32_t a, uint32_t& lo, uint32_t& hi) {
    const uint64_t v =
        static_cast<uint64_t>(static_cast<int64_t>(a)) << 24;
    lo = static_cast<uint32_t>(v);
    hi = static_cast<uint32_t>(v >> 32);
}

}  // namespace dispbright_detail

// ── DispBright (0x17ca45) — the byte-exact port ───────────────────────────
inline void impl_DispBright(int32_t param_1, int32_t param_2) {
    namespace d = dispbright_detail;

    // 0017ca48..50: r6 = (5u >= (u32)param_2) ? param_2 : 5 — the UNSIGNED
    // clamp (it ge / mov.ge).
    const int32_t clamp =
        (static_cast<uint32_t>(param_2) <= 5u) ? param_2 : 5;

    // 0017ca54/5e: a1 = (clamp << 7) / 5 (__aeabi_idiv — C++ / is
    // byte-identical: signed, truncate toward zero)
    const int32_t a1 = (clamp << 7) / 5;
    uint32_t lo = 0, hi = 0;
    d::neonBrightWords(a1, lo, hi);

    // 0017ca8c: gamespman = [0x6d4b94] (read once per fetch)
    void* gamespman = d::p_gamespman ? *d::p_gamespman : nullptr;

    // 0017ca94: strd r2, r3, [rsp, +16] — FIRST sprite colour words
    if (d::p_rsp) {
        d::p_rsp[4] = lo | 0x808080u;  // rsp+16
        d::p_rsp[5] = hi | 0u;         // rsp+20
    }
    // 0017ca9c: bl getTxmDatHead(gamespman, 0x119)
    void* head = d::s_getTxmDatHead ? d::s_getTxmDatHead(gamespman, 0x119)
                                    : nullptr;
    // 0017caaa/ae/b4/b8: rsp[+4] = 0x31; rsp[+0] = 0x8000; rsp[+12] = 0x5a;
    // rsp[+8] = param_1
    if (d::p_rsp) {
        d::p_rsp[1] = 0x31;
        d::p_rsp[0] = 0x8000;
        d::p_rsp[3] = 0x5a;
        d::p_rsp[2] = static_cast<uint32_t>(param_1);
    }
    // 0017cabc: bl entryFastSprite1(0, head, &rsp)
    if (d::s_entryFastSprite1)
        d::s_entryFastSprite1(
            nullptr, head,
            d::p_rsp ? reinterpret_cast<void*>(d::p_rsp) : nullptr);

    // 0017cac0/c8: a2 = (clamp << 5) / 5
    const int32_t a2 = (clamp << 5) / 5;
    d::neonBrightWords(a2, lo, hi);

    // 0017caec: strd — SECOND sprite colour words
    if (d::p_rsp) {
        d::p_rsp[4] = lo | 0x104040u;  // rsp+16
        d::p_rsp[5] = hi | 0u;         // rsp+20
    }
    // 0017cb08: rsp[+8] = param_1 - 2
    if (d::p_rsp) d::p_rsp[2] = static_cast<uint32_t>(param_1 - 2);
    // 0017cad4/caf4: gamespman RE-READ; bl getTxmDatHead(gamespman, 0x117)
    gamespman = d::p_gamespman ? *d::p_gamespman : nullptr;
    head = d::s_getTxmDatHead ? d::s_getTxmDatHead(gamespman, 0x117)
                              : nullptr;
    // 0017cb0e/12/16: rsp[+0] = 0x40008000; rsp[+12] = 0x63; rsp[+4] = 0x30
    if (d::p_rsp) {
        d::p_rsp[0] = 0x40008000;
        d::p_rsp[3] = 0x63;
        d::p_rsp[1] = 0x30;
    }
    // 0017cb1e: b.w entryFastSprite1(0, head, &rsp) — the TAIL call
    if (d::s_entryFastSprite1)
        d::s_entryFastSprite1(
            nullptr, head,
            d::p_rsp ? reinterpret_cast<void*>(d::p_rsp) : nullptr);
}

}  // namespace dgf
