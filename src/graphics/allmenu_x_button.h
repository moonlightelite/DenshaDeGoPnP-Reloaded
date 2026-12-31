// src/graphics/allmenu_x_button.h — the byte-exact port of Allmenu_x_button
// (0x21f76d), the X-button entry copy: unless the menu's state_b == 1, it
// copies the menu_entrytable[type] row-count worth of int32 words from
// param_2 into the half-word buffer whose address is the menu's field_56
// (u32 @ +0x38), truncating each to int16. The loop RE-READS type and the
// row count every iteration (the original re-fetches both from memory
// inside the loop body — a mid-copy mutation of either changes the bound).
//
// Source of truth: Ghidra program `dgf` — Allmenu_x_button @ 0x21f76d
// (Thumb; the disassembly lists the entry at 0x21f76c, 23 instructions,
// body to 0x21f7aa). Raw disassembly (GROUND TRUTH) verified
// instruction-by-instruction:
//
//   0021f76c: ldrsh.w r3, [r0,#0x6]   state_b = (int16)(wk+0x6)
//   0021f770: cmp r3, #0x1
//   0021f772: beq 0x0021f7aa          == 1 -> return
//   0021f774: ldrsh.w r3, [r0,#0x0]   type = (int16)(wk+0x0)
//   0021f778: push {r4,r5}
//   0021f77a: movw r5, #0x6918  ┐
//   0021f77e: movt r5, #0x61    ┘ r5 = 0x616918 (menu_entrytable)
//   0021f782: ldr.w r3, [r5,r3,lsl #0x3]  n = menu_entrytable[type].w0
//   0021f786: cmp r3, #0x0
//   0021f788: ble 0x0021f7a8         n <= 0 -> return
//   0021f78a: ldr r2, [r0,#0x38]      dst32 = *(u32*)(wk+0x38) (field_56)
//   0021f78c: subs r1, #0x4           src = param_2 - 1 (word) — offsets
//   0021f78e: movs r3, #0x0           i = 0
//   0021f790: subs r2, #0x2           dst16 = dst32 - 2 (halfword) — the
//                                     two pre-subtracts cancel the post-
//                                     increments below, so iteration i
//                                     reads param_2[i] and writes dst16[i]
//   loop:
//   0021f792: ldr.w r4, [r1,#0x4]!    v = src[i]; r1 += 4
//   0021f796: adds r3, #0x1           i++
//   0021f798: strh r4, [r2,#0x2]!     dst16[i] = (int16)v; r2 += 2
//   0021f79c: ldrsh.w r4, [r0,#0x0]   type' = (int16)(wk+0x0) (RE-READ)
//   0021f7a0: ldr.w r4, [r5,r4,lsl #0x3]  n' = menu_entrytable[type'].w0
//                                     (RE-READ)
//   0021f7a4: cmp r4, r3             n' > i?
//   0021f7a6: bgt 0x0021f792         yes -> loop else exit
//   0021f7a8: pop {r4,r5}
//   0021f7aa: bx lr
//
// Decompiler output (matches; the do-while renders the pre-subtracted
// pointers):
//
//   void Allmenu_x_button(_menuwk *param_1, int *param_2)
//   {
//     if ((param_1->state_b != 1) &&
//         (0 < *(int *)(menu_entrytable + (short)param_1->type * 8))) {
//       int *piVar1 = param_2 + -1;
//       int iVar3 = 0;
//       undefined2 *puVar2 = (undefined2 *)(param_1->field_56 - 2);
//       do {
//         piVar1 = piVar1 + 1;
//         iVar3 = iVar3 + 1;
//         puVar2 = puVar2 + 1;
//         *puVar2 = (short)*piVar1;
//       } while (iVar3 < *(int *)(menu_entrytable + (short)param_1->type * 8));
//     }
//     return;
//   }
//
// ── Process-global layout (32-bit ARM, verified) ────────────────────────────
//   0x616918  menu_entrytable row[8] — per-menu-type row table; w0 = the row
//                                    count n (SIGNED: `cmp #0; ble` — a
//                                    non-positive count returns early).
//                                    Re-read every loop iteration together
//                                    with type.
//
// The _menuwk fields used: +0x6 state_b (int16; == 1 disables the copy),
// +0x0 type (int16; the entrytable index), +0x38 field_56 (u32; the
// destination int16 buffer pointer). The destination buffer is a parameter-
// adjacent mirror (the menu's own slot), not a process global — no seam.
//
// ── Callee side-effects ─────────────────────────────────────────────────────
//   None — Allmenu_x_button calls no function. Its observable work is
//   exactly the gate reads plus, per copied element: read param_2[i], write
//   dst16[i], re-read type, re-read the table word, compare.
//
// ── Porting conventions (matching map_free.h / allmenu_arrow_psmove.h) ──────
//  * The original is a 32-bit ARM binary; the 32-bit addresses above are the
//    audit trail. What is preserved byte-exactly is the BEHAVIOUR (the exact
//    sequence of operations and their arguments, in the original's address
//    order).
//  * There are NO callees. The one process-global (menu_entrytable) is a
//    SEAM: a file-static inline slot pointer the host binds to the real
//    mirror and the test binds to a fixture. The _menuwk*/int* parameters
//    are passed through as-is. An unbound seam makes the count read fall
//    back to 0 (the loop never runs — the original always has the table).
//
// ── UNBOUND in the host (not live) ──────────────────────────────────────────
//  The stub dgf::Allmenu_x_button() in native_ports.h:3824 stays no-op; at
//  integration a forwarder calls impl_Allmenu_x_button as-is (the signature
//  matches the stub: (void*, int*)). The seam is bound there (the
//  menu_entrytable mirror in the session state). Until then the byte-exact
//  test (tests/allmenu_x_button_test.cpp) is the only consumer; it supplies
//  the recording fixture.
#pragma once

#include <cstddef>
#include <cstdint>

namespace dgf {

namespace allmenu_x_button_detail {

// ── Global-data seam (bindable slot pointer; 32-bit address in comment) ────
inline uint8_t* p_menuEntrytable = nullptr;   // 0x616918 (8-byte rows; w0 =
                                              //   the row count, signed)

}  // namespace allmenu_x_button_detail

// ── Allmenu_x_button (0x21f76d) — the byte-exact port ───────────────────────
// Signature matches the native_ports.h stub (void*, int*) so the future
// forwarder calls impl_Allmenu_x_button as-is. The loop body re-reads type
// and the row count every iteration, exactly like the disasm.
inline void impl_Allmenu_x_button(void* wk, int* src) {
    namespace xb = allmenu_x_button_detail;
    uint8_t* w = static_cast<uint8_t*>(wk);

    // 0021f76c/0021f770/0021f772: if state_b == 1 return
    if (*reinterpret_cast<const int16_t*>(w + 0x6) == 1) return;

    // 0021f774: ldrsh.w r3, [r0,#0x0] — type = (int16)(wk+0x0)
    int type = *reinterpret_cast<const int16_t*>(w);

    // 0021f782: ldr.w r3, [r5,r3,lsl #0x3] — n = menu_entrytable[type].w0
    int n = 0;
    if (xb::p_menuEntrytable)
        n = *reinterpret_cast<int*>(xb::p_menuEntrytable + static_cast<ptrdiff_t>(type) * 8);

    // 0021f786/0021f788: if (n <= 0) return
    if (n <= 0) return;

    // 0021f78a: ldr r2, [r0,#0x38] — dst32 = *(u32*)(wk+0x38) (field_56);
    // the pre-subtract -2 / post-increment +2 make iteration i write the
    // half-word at dst32 + 2*i.
    int16_t* dst = *reinterpret_cast<int16_t**>(w + 0x38);

    // 0021f78c-0021f7a6: the copy loop. The original increments the
    // counter BEFORE the bound compare (0021f796 `adds r3,#1` precedes the
    // 0021f7a4 `cmp`), so the body stores exactly n elements — not n+1.
    int i = 0;
    for (;;) {
        // 0021f792: ldr.w r4, [r1,#0x4]! — v = src[i]
        const int v = src[i];
        // 0021f796: adds r3, #0x1 — counter++ (before the bound compare)
        ++i;
        // 0021f798: strh r4, [r2,#0x2]! — dst[i-1] = (int16)v
        if (dst) dst[i - 1] = static_cast<int16_t>(v);
        // 0021f79c: ldrsh.w r4, [r0,#0x0] — type RE-READ
        const int type2 = *reinterpret_cast<const int16_t*>(w);
        // 0021f7a0: ldr.w r4, [r5,r4,lsl #0x3] — n' = entrytable[type'].w0
        // RE-READ
        int n2 = 0;
        if (xb::p_menuEntrytable)
            n2 = *reinterpret_cast<int*>(xb::p_menuEntrytable + static_cast<ptrdiff_t>(type2) * 8);
        // 0021f7a4/0021f7a6: cmp r4, r3; bgt loop — continue while
        // n' > i (i already incremented)
        if (!(n2 > i)) break;
    }
}

}  // namespace dgf
