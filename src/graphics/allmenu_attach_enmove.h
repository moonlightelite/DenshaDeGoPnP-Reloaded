// src/graphics/allmenu_attach_enmove.h — the byte-exact port of
// Allmenu_Attach_Enmove (0x21e9fd), the attach "end move" writer: starting
// from the MMenu_Gettop row, it walks the command_attach rows (stride 0x94)
// up to print_rimit rows, stamping each row's live move record with the
// accumulating y (pmenufunc[1] + i*(pmenufunc[3]+0x38)) and x = 0x2ee —
// except the ONE iteration where the counter equals the menu's sel_index
// AND state_b == 1: that iteration instead stamps the row sel_index itself
// with x = 0xfffffda8 (the "ended" marker), while still consuming the
// accumulator step.
//
// Source of truth: Ghidra program `dgf` — Allmenu_Attach_Enmove @ 0x21e9fd
// (Thumb; the disassembly lists the entry at 0x21e9fc, 48 instructions,
// body to 0x21ea86). Raw disassembly (GROUND TRUTH) verified
// instruction-by-instruction:
//
//   0021e9fc: push {r4,r5,r6,r7,r8,r9,r10,lr}
//   0021ea00: mov r8, r0          r8 = param_1 (_menuwk*)
//   0021ea02: bl 0x00219c44       ret = MMenu_Gettop(wk)
//   0021ea06: movw r3, #0x53e0  ┐
//   0021ea0a: movt r3, #0x6f    ┘ r3 = 0x6f53e0 (global base)
//   0021ea0e: ldr.w r4, [r3,#0x490]  cnt = print_rimit (0x6f5870)
//   0021ea12: add r4, r0          end = cnt + ret (UNSIGNED wrap possible)
//   0021ea14: cmp r0, r4
//   0021ea16: bge 0x0021ea86      UNSIGNED: if !(ret < end) return — the
//                                  wrap guard (a wrapped end is < ret, so
//                                  the loop is skipped)
//   0021ea18: add.w r1, r0, r0, lsl #0x3   row = ret + 8ret = 9ret
//   0021ea1c: ldr.w r12, [0x0021ea8c]  base = 0x6f32f0 (literal pool =
//                                     command_attach; pool AFTER the body)
//   0021ea20: ldr.w r6, [r3,#0x4a0]  pm3 = pmenufunc[3] (0x6f5880)
//   0021ea24: movw r9, #0xfda8   ┐
//   0021ea34: movt r9, #0xffff   ┘ r9 = 0xfffffda8 (the ended marker)
//   0021ea28: add.w r1, r0, r1, lsl #0x2   row = ret + 36ret = 37ret
//   0021ea2c: ldr.w r2, [r3,#0x498]  acc = pmenufunc[1] (0x6f5878)
//   0021ea30: ldrsh.w r5, [r8,#0xa]  target = (int16)(wk+0xa)
//   0021ea38: add.w r1, r12, r1, lsl #0x2  row = base + 148ret
//   0021ea3c: adds r6, #0x38        step = pm3 + 0x38
//   0021ea3e: movw lr, #0x2ee       (the normal x)
//   0021ea42: movs r7, #0x0         (the 0x34 stores)
//   0021ea44: mov.w r10, #0x94
//   0021ea48: b 0x0021ea60          -> loop top
//   ── loop top ──
//   0021ea60: cmp r5, r0          target == counter?
//   0021ea62: bne 0x0021ea4a      no -> normal body
//   0021ea64: ldrsh.w r3, [r8,#0x6]  state_b = (int16)(wk+0x6)  (read ONLY
//                                     in this iteration)
//   0021ea68: cmp r3, #0x1
//   0021ea6a: bne 0x0021ea4a      != 1 -> normal body
//   ── special body (counter == target && state_b == 1) ──
//   0021ea6c: mla r3, r10, r5, r12  r3 = base + 0x94*target
//   0021ea70: adds r0, #0x1         counter++
//   0021ea72: cmp r0, r4            (flags for the SIGNED blt below)
//   0021ea74: add.w r1, r1, #0x94   row += 0x94
//   0021ea78: ldr r3, [r3,#0xc]     dst = *(base + 0x94*target + 0xc)
//   0021ea7a: str r2, [r3,#0x28]    dst[0x28] = acc
//   0021ea7c: add r2, r6            acc += step
//   0021ea7e: str.w r9, [r3,#0x24]  dst[0x24] = 0xfffffda8
//   0021ea82: str r7, [r3,#0x34]    dst[0x34] = 0
//   0021ea84: blt 0x0021ea60        SIGNED: counter < end -> loop else exit
//   ── normal body ──
//   0021ea4a: ldr r3, [r1,#0xc]     dst = *(row + 0xc)
//   0021ea4c: adds r0, #0x1         counter++
//   0021ea4e: cmp r0, r4            (flags for the UNSIGNED bge below)
//   0021ea50: add.w r1, r1, #0x94   row += 0x94
//   0021ea54: str r2, [r3,#0x28]    dst[0x28] = acc
//   0021ea56: add r2, r6            acc += step
//   0021ea58: str.w lr, [r3,#0x24]  dst[0x24] = 0x2ee
//   0021ea5c: str r7, [r3,#0x34]    dst[0x34] = 0
//   0021ea5e: bge 0x0021ea86        UNSIGNED: counter >= end -> exit
//
// Note the two DIFFERENT exit compares (the decompiler renders both as the
// same signed `iVar2 < iVar6`): the normal body uses UNSIGNED bge, the
// special body SIGNED blt. The port keeps each body's condition code.
//
// Decompiler output (matches; see above for the condition-code trap):
//
//   void Allmenu_Attach_Enmove(_menuwk *param_1)
//   {
//     int iVar2 = MMenu_Gettop(param_1);
//     int iVar6 = print_rimit + iVar2;
//     if (iVar2 < iVar6) {
//       ushort uVar1 = param_1->sel_index;
//       undefined1 *puVar3 = command_attach + iVar2 * 0x94;
//       int iVar7 = pmenufunc0._12_4_ + 0x38;
//       int iVar4 = pmenufunc0._4_4_;
//       do {
//         while (((short)uVar1 == iVar2 && (param_1->state_b == 1))) {
//           iVar2 = iVar2 + 1;
//           puVar3 = puVar3 + 0x94;
//           int iVar5 = *(int *)(command_attach + (short)uVar1 * 0x94 + 0xc);
//           *(int *)(iVar5 + 0x28) = iVar4;
//           iVar4 = iVar4 + iVar7;
//           *(undefined4 *)(iVar5 + 0x24) = 0xfffffda8;
//           *(undefined4 *)(iVar5 + 0x34) = 0;
//           if (iVar6 <= iVar2) { return; }
//         }
//         int iVar5 = *(int *)(puVar3 + 0xc);
//         iVar2 = iVar2 + 1;
//         puVar3 = puVar3 + 0x94;
//         *(int *)(iVar5 + 0x28) = iVar4;
//         iVar4 = iVar4 + iVar7;
//         *(undefined4 *)(iVar5 + 0x24) = 0x2ee;
//         *(undefined4 *)(iVar5 + 0x34) = 0;
//       } while (iVar2 < iVar6);
//     }
//     return;
//   }
//
// ── Process-global layout (32-bit ARM, verified) ────────────────────────────
//   0x6f5870  print_rimit   int  — the number of rows to walk (the loop
//                                    count; end = print_rimit + ret)
//   0x6f32f0  command_attach row[0x94] — the per-row attach/move-record
//                                    array; word +0xc of a row is the live
//                                    move-record pointer. The base is a
//                                    LITERAL-POOL slot: 0x21ea8c holds
//                                    0x006f32f0 (the pool sits AFTER the
//                                    pop/pc — a classic trap).
//   0x6f5878  pmenufunc[1]   int  — Ghidra `pmenufunc0._4_4_` — the
//                                    initial y accumulator (r2)
//   0x6f5880  pmenufunc[3]   int  — Ghidra `pmenufunc0._12_4_` — the
//                                    per-row y step base (+0x38 at
//                                    0x21ea3c)
//
// The move records get the same three words the other Allmenu writers use:
// +0x24 = x, +0x28 = y, +0x34 = 0.
//
// ── Callee side-effects (verified against its disassembly) ──────────────────
//   MMenu_Gettop @ 0x219c44 (26 instructions, 0x219c44-0x219c82):
//     reads (u16)field_8@+0x8 (a), (u16)field_10@+0xa (c), (int16)field_12@
//     +0xc (b) of its argument; m = min(a,b) SIGNED; r6 = m - (m<0); half =
//     r6 asr 1; t = (int16)(c - half + (((u16)m & 1) ? 0 : 1)); clamped =
//     max(t,0); returns (m + clamped >= a) ? (int16)((u16)a - (u16)m) :
//     clamped. The decompiler's `(short)m / 2` MISRENDERS negative m (the
//     binary computes (m - (m<0)) asr 1: m=-3 -> -2, not -1). The test
//     fixture replays the disasm semantics exactly.
// Enmove's OWN observable work is therefore: the one call plus the prologue
// reads, then per loop iteration: the (conditional) state_b read, the dst
// read, the 3 stores (0x28, 0x24, 0x34 — that order in BOTH bodies) and the
// accumulator advance, in the address order above.
//
// ── Porting conventions (matching map_free.h / allmenu_arrow_psmove.h) ──────
//  * The original is a 32-bit ARM binary; the 32-bit addresses above are the
//    audit trail. What is preserved byte-exactly is the BEHAVIOUR (the exact
//    sequence of operations and their arguments, in the original's address
//    order).
//  * The one callee (MMenu_Gettop) is a SEAM — a bindable function pointer.
//    The host binds it to the real native_ports.h target; the byte-exact
//    test binds a recording fixture that replays the callee's verified
//    semantics. An unbound seam is skipped (the return falls back to 0).
//  * The process-globals are SEAMS: file-static inline slot pointers the
//    host binds to the real mirrors and the test binds to fixtures. The
//    _menuwk* parameter is passed through as-is.
//  * dst (the row's move record, the 32-bit word at row +0xc) is a HOST
//    pointer: it resolves through the command_attach shadow by ROW INDEX
//    (menu_attach_shadow.h menuRowMove; the builder
//    Entry_MenuCommandSprite_0 keeps the full pointer there), not by an
//    8-byte host read of the raw row. The loop's row pointer (base + 0x94 *
//    counter, += 0x94 per iteration) is the counter itself. dst is a
//    SprMoveEntry: the stores at +0x28 / +0x24 / +0x34 go to the named
//    fields tgtY / tgtX / done (sprmove_entry.h) — those offsets on a 32-bit
//    build, +8 on a 64-bit host (the two output pointers widen).
//
// ── UNBOUND in the host (not live) ──────────────────────────────────────────
//  The stub dgf::Allmenu_Attach_Enmove() in native_ports.h:6100 stays no-op;
//  at integration a forwarder calls impl_Allmenu_Attach_Enmove as-is (the
//  signature matches the stub: (void*)). The seams are bound there
//  (MMenu_Gettop in native_ports.h, the command_attach / print_rimit /
//  pmenufunc mirrors in the session state). Until then the byte-exact test
//  (tests/allmenu_attach_enmove_test.cpp) is the only consumer; it supplies
//  recording fixtures for every seam.
#pragma once

#include <cstddef>
#include <cstdint>

#include "menu_attach_shadow.h"   // menuRowMove: the command_attach row's move pointer (host width)
#include "sprmove_entry.h"        // SprMoveEntry: tgtX / tgtY / done at the host offsets of f24 / f28 / f34

namespace dgf {

namespace allmenu_attach_enmove_detail {

// ── Function seam (original address, exact call shape) ──────────────────────
using MenuGettopFn = int (*)(void*);                   // MMenu_Gettop (0x219c45)
inline MenuGettopFn s_menuGettop = nullptr;
inline void bindMenuGettop(MenuGettopFn f) { s_menuGettop = f; }

// ── Global-data seams (bindable slot pointers; 32-bit addresses in comments) ─
inline int*     p_printRimit     = nullptr;   // 0x6f5870 (the row count)
// 0x6f32f0 command_attach (row stride 0x94; word +0xc of each row is the
// move-record pointer): resolved through the shadow, menuRowMove(row)
// (menu_attach_shadow.h) — not a seam of this header any more.
inline int*     p_pmenufunc      = nullptr;   // 0x6f5874 (the 4-word
                                              //   pmenufunc block: [0]
                                              //   0x6f5874 / [1] 0x6f5878 /
                                              //   [2] 0x6f587c / [3]
                                              //   0x6f5880)

}  // namespace allmenu_attach_enmove_detail

// ── Allmenu_Attach_Enmove (0x21e9fd) — the byte-exact port ──────────────────
// Signature matches the native_ports.h stub (void*) so the future forwarder
// calls impl_Allmenu_Attach_Enmove as-is. The operations are replayed in the
// ORIGINAL's address order; each loop body keeps the disassembly's exact
// store order (0x28, 0x24, 0x34) and its own exit condition code
// (unsigned in the normal body, signed in the special body).
inline void impl_Allmenu_Attach_Enmove(void* wk) {
    namespace ae = allmenu_attach_enmove_detail;
    const uint8_t* w = static_cast<const uint8_t*>(wk);

    // 0021ea02: bl MMenu_Gettop — ret = MMenu_Gettop(wk)
    int ret = 0;
    if (ae::s_menuGettop) ret = ae::s_menuGettop(wk);

    // 0021ea0e: ldr.w r4, [r3,#0x490] — cnt = print_rimit (0x6f5870)
    int cnt = 0;
    if (ae::p_printRimit) cnt = *ae::p_printRimit;

    // 0021ea12/0021ea14/0021ea16: end = cnt + ret (unsigned); if
    // !(ret < end unsigned) return — the wrap guard.
    const uint32_t end = static_cast<uint32_t>(cnt + ret);
    if (!(static_cast<uint32_t>(ret) < end)) return;

    // 0021ea1c: ldr.w r12, [0x21ea8c] — base = 0x6f32f0 (command_attach;
    // literal-pool loaded).
    // 0021ea20: ldr.w r6, [r3,#0x4a0] — pm3 = pmenufunc[3] (0x6f5880)
    int pm3 = 0;
    if (ae::p_pmenufunc) pm3 = ae::p_pmenufunc[3];
    // 0021ea2c: ldr.w r2, [r3,#0x498] — acc = pmenufunc[1] (0x6f5878)
    int acc = 0;
    if (ae::p_pmenufunc) acc = ae::p_pmenufunc[1];
    // 0021ea30: ldrsh.w r5, [r8,#0xa] — target = (int16)(wk+0xa)
    const int target = *reinterpret_cast<const int16_t*>(w + 0xa);

    // 0021ea38/0021ea18/0021ea28: row = base + 0x94*ret — the row pointer
    // advances by 0x94 with the counter (0x21ea50/0x21ea74), so the row index
    // IS the counter (the host resolves a row's move record by index).
    // 0021ea3c: adds r6, #0x38 — step = pm3 + 0x38
    const int step = pm3 + 0x38;

    int counter = ret;
    for (;;) {
        // ── loop top (0x21ea60) ──
        // 0021ea60: cmp r5, r0 — counter == target?
        // 0021ea64: ldrsh.w r3, [r8,#0x6] — state_b = (int16)(wk+0x6)
        // (READ ONLY when counter == target)
        // 0021ea68/0021ea6a: cmp r3, #1; bne normal
        bool special = false;
        if (counter == target)
            special = (*reinterpret_cast<const int16_t*>(w + 0x6) == 1);

        // special: 0021ea6c/0021ea78: dst = *(base + 0x94*target + 0xc)
        // normal:  0021ea4a: ldr r3, [r1,#0xc] — dst = *(row + 0xc), the
        //          row at the counter (the move record of that row, shadow)
        void* const dst = menuRowMove(special ? target : counter);
        // 0021ea70/0021ea4c: adds r0, #1 — counter++
        // (0021ea74/0021ea50: add.w r1, r1, #0x94 — row += 0x94)
        ++counter;
        if (dst) {
            auto* const mv = static_cast<SprMoveEntry*>(dst);
            // 0021ea7a/0021ea54: str r2, [r3,#0x28] — dst[0x28] = acc (tgtY, f28)
            mv->tgtY = acc;
            // 0021ea7c/0021ea56: add r2, r6 — acc += step
            acc += step;
            // 0021ea7e/0021ea58: dst[0x24] = 0xfffffda8 (special, int -600) / 0x2ee
            // (tgtX, f24)
            mv->tgtX = static_cast<int32_t>(special ? 0xfffffda8u : 0x2eeu);
            // 0021ea82/0021ea5c: str r7, [r3,#0x34] — dst[0x34] = 0 (done, f34)
            mv->done = 0;
        }
        // Exit check — the disassembly's TWO different condition codes:
        // special body: 0021ea72/0021ea84 `cmp r0, r4; blt loop` (SIGNED
        // counter < end); normal body: 0021ea4e/0021ea5e `cmp r0, r4;
        // bge exit` (UNSIGNED counter < end).
        if (special) {
            if (counter < static_cast<int>(end)) continue;
            break;
        }
        if (static_cast<uint32_t>(counter) < end) continue;
        break;
    }
}

}  // namespace dgf
