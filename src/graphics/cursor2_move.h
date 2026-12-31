// src/graphics/cursor2_move.h — the byte-exact port of Cursor2_Move
// (0x220531), the menu-2 cursor reposition pass: for each of the
// menu_entrytable[type] entries of the menu, it reads the entry's type
// word (skip when <= 0xe) and, for the rest, nudges the entry's command
// position word (command_attach row k, word +8 -> cmd object, +0xc ->
// record, +0x44) toward the row target position (xyz_selection2 +0xa0 +
// (offset as a signed 16-bit halfword) * 14): value above the target steps
// DOWN by 7 (plus 133 when the gap exceeds 0x2a), value below steps UP by 7 (plus 133 when the
// gap exceeds 0x2a); an exact match leaves the word untouched.
//
// Source of truth: Ghidra program `dgf` — Cursor2_Move @ 0x220531 (Thumb;
// the disassembly lists the entry at 0x220530, 55 instructions, body to
// 0x2205ce). Raw disassembly (GROUND TRUTH) verified
// instruction-by-instruction:
//
// 00220530: push {r4,r5,r6,r7,r8,r9,r10,r11,lr}
// 00220534: movw r12, #0x6918  ┐
// 0022053c: movt r12, #0x61    ┘ r12 = 0x616918 (menu_entrytable)
// 00220538: ldrsh.w r9, [r0,#0x0]  │ type = (int16)(wk+0x0)
// 00220540: ldr.w r5, [r12,r9,lsl #0x3] │ n = menu_entrytable[type].w0
// 00220544: cmp r5, #0x0
// 00220546: ble 0x002205ce         │ n <= 0 -> return (SIGNED)
// 00220548: movw r1, #0x32f0  ┐
// 00220554: movt r1, #0x6f    │ r1 = 0x6f32f0 (command_attach row base)
// 0022054c: movs r3, #0x0      │ r3 = 0 (byte offset into arr1/arr2)
// 0022054e: movw lr, #0x9fd8  ┐
// 0022055a: movt lr, #0x61    │ lr = 0x619fd8 (xyz_selection2 base)
// 00220552: ldr r6, [r0,#0x34] │ r6 = *(wk+0x34) = arr1 (the entry-type
//                              │  int16 array, field_52; u32 pointer word)
// 00220558: mov r2, r3         │ r2 = 0 (the entry index k)
// 0022055e: mov.w r8, #0xe     │ r8 = 14 (the smlabb multiplier)
// 00220562: b 0x00220584       │ -> loop head
// ── down path (val > target) ────────────────────────────────────────────────
// 00220564: sub.w r5, r7, #0x2a   │ r5 = val - 0x2a (r5, the CACHED n, is
//                                 │  clobbered and reloaded at 0x220574)
// 00220568: cmp r4, r5            │ target < val - 0x2a?
// 0022056a: it lt
// 0022056c: sub.lt r7, #0x85      │ yes: r7 -= 0x85 (133)
// 0022056e: subs r7, #0x7         │ r7 -= 7
// 00220570: str.w r7, [r10,#0x44] │ record->+0x44 = val - 7 - (gap>0x2a ? 133)
// 00220574: ldr.w r5, [r12,r9,lsl #0x3] │ n RE-READ from menu_entrytable
// ── shared advance (skip / no-change / down) ────────────────────────────────
// 00220578: adds r2, #0x1      │ k++
// 0022057a: adds r3, #0x2      │ byte offset += 2
// 0022057c: cmp r2, r5         │ k >= n? (down: reloaded n; skip/no-change:
//                              │  CACHED n — the table is static so both
//                              │  hold the same value)
// 0022057e: add.w r1, r1, #0x94 │ row base += 0x94
// 00220582: bge 0x002205ca     │ yes -> return (pop)
// ── loop head ───────────────────────────────────────────────────────────────
// 00220584: ldrsh r4, [r6,r3]  │ entryType = (int16)(arr1 + r3) = arr1[k]
// 00220586: cmp r4, #0xe
// 00220588: ble 0x00220578     │ entryType <= 14 -> shared advance (SKIP)
// 0022058a: ldr.w r10, [r0,#0x38] │ r10 = *(wk+0x38) = arr2 (the entry-offset
//                                 │  u16 array, field_56; u32 pointer word)
// 0022058e: ldr r7, [r1,#0x8]  │ r7 = *(row + 8) — the cmd object pointer of
//                              │  row k (the FIRST row's word is at base+8)
// 00220590: ldr.w r4, [lr,#0xa0]  │ r4 = *(xyz_selection2 + 0xa0) — the row
//                                 │  target base (RE-READ every processed
//                                 │  entry)
// 00220594: ldrh.w r11, [r10,r3] │ r11 = (u16)(arr2 + r3) = arr2[k] (the
//                                 │  per-entry byte offset)
// 00220598: ldr.w r10, [r7,#0xc] │ r10 = *(cmd + 0xc) — the position record
// 0022059c: smlabb r4, r11, r8, r4 │ r4 = targetBase + SHalf(off) * 14
//                              │  — SMLABB sign-extends the LOW 16-bit
//                              │  halfword of the offset (off >= 0x8000 is
//                              │  negative; see Traps)
// 002205a0: ldr.w r7, [r10,#0x44] │ r7 = *(record + 0x44) — val
// 002205a4: cmp r7, r4         │ val vs target
// 002205a6: bgt 0x00220564     │ val > target -> down path
// 002205a8: bge 0x00220578     │ val >= target -> shared advance (NO CHANGE)
// ── up path (val < target) ──────────────────────────────────────────────────
// 002205aa: add.w r5, r7, #0x2a │ r5 = val + 0x2a
// 002205ae: adds r2, #0x1       │ k++
// 002205b0: cmp r4, r5          │ target > val + 0x2a?
// 002205b2: add.w r3, r3, #0x2  │ byte offset += 2
// 002205b6: it gt
// 002205b8: add.gt r7, #0x85    │ yes: r7 += 0x85 (133)
// 002205ba: adds r1, r1, #0x94  │ row base += 0x94
// 002205bc: adds r7, #0x7       │ r7 += 7
// 002205be: str.w r7, [r10,#0x44] │ record->+0x44 = val + 7 + (gap>0x2a ? 133)
// 002205c2: ldr.w r5, [r12,r9,lsl #0x3] │ n RE-READ from menu_entrytable
// 002205c6: cmp r2, r5
// 002205c8: blt 0x00220584     │ k < n -> loop head
// 002205ca: pop.w {r4,r5,r6,r7,r8,r9,r10,r11,pc}
// 002205ce: pop.w {r4,r5,r6,r7,r8,r9,r10,r11,pc}
//
// Decompiler output (control flow identical; one misrender noted in Traps —
// the "+0x160" vs +0xa0 field name):
//
//   void Cursor2_Move(_menuwk *wk) {
//     int type = (short)wk->type;                 // +0x00
//     int n = *(int *)(menu_entrytable + type * 8);
//     if (n < 1) return;
//     const short* arr1 = (const short *)(uintptr_t)wk->field_52;  // +0x34
//     uint8_t* row = (uint8_t *)command_attach;  // 0x6f32f0
//     for (int k = 0, boff = 0; ; ) {
//       if (*(arr1 + boff) < 0xf) { k++; boff += 2; row += 0x94; if (n <= k) return; }
//       else {
//         const ushort* arr2 = (const ushort *)(uintptr_t)wk->field_56; // +0x38
//         void* rec = *(void **)(row + 8);
//         int target = (int)(xyz_selection2 + 0xa0) + (int16)(arr2[boff]) * 14;
//         void* obj = *(void **)(rec + 0xc);
//         int val = *(int *)(obj + 0x44);
//         if (target < val) {                       // down
//           if (target < val - 0x2a) val -= 0x85;
//           *(obj + 0x44) = val - 7;
//           n = *(int *)(menu_entrytable + type * 8);  // reload
//           k++; boff += 2; row += 0x94; if (n <= k) return;
//         } else if (target <= val) {               // exact: no change
//           k++; boff += 2; row += 0x94; if (n <= k) return;
//         } else {                                  // up
//           k++; boff += 2;
//           if (val + 0x2a < target) val += 0x85;
//           row += 0x94;
//           *(obj + 0x44) = val + 7;
//           n = *(int *)(menu_entrytable + type * 8);  // reload
//           if (n <= k) return;
//         }
//       }
//     }
//   }
//
// ── Process-global layout (32-bit ARM, verified) ────────────────────────────
//   0x616918  menu_entrytable  row[8] — read: n = the w0 word of the
//                                     type*8 row (the signed row count;
//                                     `cmp #0; ble` returns on n <= 0).
//                                     RE-READ after every down/up store
//                                     (0x220574/0x2205c2); the skip and
//                                     no-change advances use the cached n.
//   0x6f32f0  command_attach   row[0x94] — read: the w2 word (+8) of row k
//                                     is the row's attach group (_sprattach*;
//                                     the host reads it from the command_attach
//                                     shadow by row index — the sibling
//                                     allmenu_arrow_* ports share it; THIS
//                                     port reads the +8 attach word, they read
//                                     the +0xc move word). Its +0xc word is the
//                                     group's sub-entry array and +0x44 of that
//                                     array = sub[4].dx (16-byte ARM entries),
//                                     which the host reads through
//                                     gfx::SprAttachGroup / SprAttachSub.
//   0x619fd8  xyz_selection2   — read: the int32 at +0xa0 (0x61a078) is the
//                                     row target base; re-read for every
//                                     processed entry.
//
// The _menuwk fields used (the parameter, not a seam): +0x00 type (int16 —
// the entrytable index), +0x34 field_52 (u32 pointer word — the entry-type
// int16 array arr1), +0x38 field_56 (u32 pointer word — the entry-offset
// u16 array arr2). The two are ADJACENT 32-bit words in the original
// packed layout, so the port reads 32-bit zero-extended words at both
// original offsets (the only self-consistent read at +0x34 and +0x38); the
// host mirror must keep arr1/arr2 addresses in their low 32 bits.
//
// ── Callee side-effects ─────────────────────────────────────────────────────
//   None — Cursor2_Move calls no function. Its observable work is exactly
//   the gate reads plus, per processed entry: the row +8 pointer read, the
//   +0xc record read, the +0x44 value read, one +0x44 store (down or up
//   only), and the entrytable reload on the down/up paths.
//
// ── Traps ───────────────────────────────────────────────────────────────────
//  * smlabb (0x22059c): SMLABB Rd,Ra,Rm,Rs = Ra + SHalf(Rm)*SHalf(Rs) —
//    the multiplier is 14 and the per-entry offset is taken as a SIGNED
//    16-bit halfword (off in [0x8000,0xffff] is negative), so
//    target = base + (int16)off * 14. The decompiler renders a plain
//    16-bit multiply (sign-extended in its int promotion — same value);
//    the trap is for an 8-bit-only reading of the offset.
//  * The target base is *(0x619fd8 + 0xa0): the disassembly says
//    `ldr.w r4, [lr,#0xa0]` with lr = 0x619fd8 (0x22054e/0x22055a). The
//    decompiler names the field "+0x160" — a misrender.
//  * The down path clobbers r5 (the cached n) with val - 0x2a (0x220564)
//    and reloads n from the table at 0x220574 before the shared advance;
//    the up path reloads at 0x2205c2. The skip / no-change paths never
//    reload. The table is static during the call, so the reloaded value
//    equals the cached one — the reloads are reproduced anyway (they are
//    observable operations in the original).
//  * The first entry pointer is at command_attach + 8 (row 0, word +2),
//    NOT at the row start; each advance moves the row base by 0x94.
//  * The 0x85 (133) step and the 7 step are two separate adds/subs in the
//    original (order: the conditional 133 first, then the flat 7); the
//    combined nv arithmetic below is exactly equivalent (2's-complement
//    add/sub are commutative).
//
// ── Porting conventions (matching map_free.h / allmenu_x_button.h) ──────────
//  * The original is a 32-bit ARM binary; the 32-bit addresses above are the
//    audit trail. What is preserved byte-exactly is the BEHAVIOUR: the exact
//    sequence of operations and their arguments, in the original's address
//    order (including the entrytable reloads).
//  * There are NO callees. The three process-globals (menu_entrytable,
//    command_attach, xyz_selection2) are SEAMS: file-static inline slot
//    pointers. The _menuwk* parameter passes through as-is (the stub is
//    `Cursor2_Move(void*)`). An unbound seam reads as the zero/null value
//    (n = 0 -> the function returns at the gate — the original always has
//    the table).
//  * Hardening (not in the original, noted per site): a null menu or a null
//    arr1 returns at the gate instead of faulting (the original would read
//    through the parameter).
//
// ── UNBOUND in the host (not live) ──────────────────────────────────────────
//  The stub dgf::Cursor2_Move(void*) in native_ports.h:6211 stays no-op; at
//  integration a forwarder calls impl_Cursor2_Move as-is (the signature
//  matches the stub: (void*)). The seams are bound there (the menu_entrytable
//  / command_attach / xyz_selection2 mirrors in the session state — the same
//  mirrors the allmenu_arrow_* ports bind). Until then the byte-exact test
//  (tests/cursor2_move_test.cpp) is the only consumer; it supplies the
//  fixtures.
#pragma once

#include <cstddef>
#include <cstdint>

#include "menu_attach_shadow.h"  // menuRowAttach: the command_attach row's attach group (host width)
#include "sprattach_entry.h"     // gfx::SprAttachGroup / SprAttachSub (the widened attach records)

namespace dgf {

namespace cursor2_move_detail {

// ── Global-data seams (bindable slot pointers; 32-bit addresses in comments) ─
inline uint8_t* p_menuEntrytable = nullptr;  // 0x616918 (8-byte rows; w0 =
                                             //   the entry count, signed)
// 0x6f32f0 command_attach (0x94-byte rows; the word at +8 of row k is the
// attach group pointer): resolved through the shadow, menuRowAttach(k)
// (menu_attach_shadow.h) — not a seam of this header any more.
inline int32_t* p_xyzSelection2  = nullptr;  // 0x619fd8 (the row target base
                                             //   is the int32 at +0xa0)

}  // namespace cursor2_move_detail

// ── Cursor2_Move (0x220531) — the byte-exact port ───────────────────────────
// Signature matches the native_ports.h stub (void*) so the future forwarder
// calls impl_Cursor2_Move as-is. The loop processes entries k = 0 .. while
// k < n, advancing the row base by 0x94 each entry.
inline void impl_Cursor2_Move(void* wk) {
    namespace c2 = cursor2_move_detail;
    const uint8_t* w = static_cast<const uint8_t*>(wk);

    // 00220538: ldrsh.w r9, [r0,#0x0] — type = (int16)(wk+0x0).
    // Hardening: a null menu returns (the original would fault).
    if (!w) return;
    const int type = *reinterpret_cast<const int16_t*>(w);

    // 00220534/0x22053c/0x220540: n = menu_entrytable[type].w0
    int n = 0;
    if (c2::p_menuEntrytable)
        n = *reinterpret_cast<const int32_t*>(
            c2::p_menuEntrytable + static_cast<ptrdiff_t>(type) * 8);
    // 00220544/0x220546: cmp #0; ble — n <= 0 (SIGNED) -> return.
    if (n <= 0) return;

    // 00220552: ldr r6, [r0,#0x34] — arr1 = the u32 word at wk+0x34
    // (field_52), zero-extended. The original loads are 32-bit; a
    // host-width read here would overlap the +0x38 word (adjacent slots).
    // Hardening: a null arr1 returns (the original would fault).
    const int16_t* arr1 = reinterpret_cast<const int16_t*>(
        *reinterpret_cast<const uint32_t*>(w + 0x34));
    if (!arr1) return;

    // 00220548/0x220554: r1 = 0x6f32f0 (the command_attach row base; the row
    // pointer advances by 0x94 per entry, so row k is addressed by the entry
    // index k — the host resolves the row's attach group through the shadow).

    // 0022054c/0x220558: r2 (k) = 0, r3 (byte offset) = 0.
    for (int k = 0, boff = 0;;) {
        // 00220584: ldrsh r4, [r6,r3] — entryType = arr1[k].
        const int entryType = arr1[boff / 2];

        // 00220586/0x220588: cmp #0xe; ble — entryType <= 14: SKIP (the
        // shared advance with the CACHED n).
        if (entryType <= 14) {
            ++k;
            boff += 2;
            if (k >= n) return;  // 0022057c/0x220582 (row += 0x94 = row k)
            continue;
        }

        // 0022058a: ldr.w r10, [r0,#0x38] — arr2 = the u32 word at wk+0x38
        // (field_56), zero-extended (RE-READ each processed entry; the
        // value is stable, the read is the original's).
        const uint16_t* arr2 = reinterpret_cast<const uint16_t*>(
            *reinterpret_cast<const uint32_t*>(w + 0x38));
        // 0022058e: ldr r7, [r1,#0x8] — the attach group (_sprattach*, the
        // row's +8 word) of row k: the host-width pointer from the
        // command_attach shadow (the builder keeps it there).
        void* const cmd = menuRowAttach(k);
        // 00220590: ldr.w r4, [lr,#0xa0] — the row target base (RE-READ):
        // the int32 at BYTE offset 0xa0 of the xyz_selection2 base.
        const int base = c2::p_xyzSelection2
            ? *reinterpret_cast<const int32_t*>(
                  reinterpret_cast<const uint8_t*>(c2::p_xyzSelection2) + 0xa0)
            : 0;
        // 00220594: ldrh.w r11, [r10,r3] — off = arr2[k] (u16).
        const int off = arr2 ? arr2[boff / 2] : 0;
        // 00220598: ldr.w r10, [r7,#0xc] — the group's sub-entry array
        // (_sprattach + 0xc; Ghidra and BN agree, entrySprAttachID 0x20d89d /
        // setSprAttach 0x20d921). The ARM sub entries are 0x10 bytes {sprite,
        // dx, dy, flag}, so `rec + 0x44` below is sub[4].dx. On a 64-bit host
        // the group's sub_ptr (+0xc on ARM) and the sub entries are widened:
        // read them through gfx::SprAttachGroup / SprAttachSub. A group with
        // fewer than 5 subs has no sub[4] on the host (the original's array is
        // always attach1max entries long, and slot 4 of a shorter group is
        // never drawn): skipped, not an out-of-bounds write.
        int32_t* valp = nullptr;
        if (cmd) {
            auto* const grp = static_cast<gfx::SprAttachGroup*>(cmd);
            auto* const subs = static_cast<gfx::SprAttachSub*>(grp->sub_ptr);
            if (subs && grp->count > 4) valp = &subs[4].dx;
        }
        // 0022059c: smlabb — SMLABB Rd,Ra,Rm,Rs = Ra + SHalf(Rm) *
        // SHalf(Rs): the LOW 16-bit halfwords, SIGN-EXTENDED (off in
        // [0x8000,0xffff] is negative). target = base + (int16)off * 14.
        const int target = base + static_cast<int16_t>(off) * 14;

        if (valp) {
            // 002205a0: ldr.w r7, [r10,#0x44] — val (sub[4].dx).
            const int val = *valp;
            // 002205a4/0x2205a6: cmp r7, r4; bgt — val > target: DOWN.
            if (val > target) {
                // 00220564-0x220570: nv = val - 7; if (target < val - 0x2a)
                // nv -= 0x85; record->+0x44 = nv.
                int nv = val - 7;
                if (target < val - 0x2a) nv -= 0x85;
                *valp = nv;
                // 00220574: ldr.w r5, [r12,r9,lsl #3] — n RE-READ.
                if (c2::p_menuEntrytable)
                    n = *reinterpret_cast<const int32_t*>(
                        c2::p_menuEntrytable +
                        static_cast<ptrdiff_t>(type) * 8);
            } else if (val < target) {
                // 002205aa-0x2205be: nv = val + 7; if (target > val + 0x2a)
                // nv += 0x85; record->+0x44 = nv (the original increments
                // k/boff/row before the store — the store address is
                // independent of them, so the combined store is identical).
                int nv = val + 7;
                if (target > val + 0x2a) nv += 0x85;
                *valp = nv;
                // 002205c2: ldr.w r5, [r12,r9,lsl #3] — n RE-READ.
                if (c2::p_menuEntrytable)
                    n = *reinterpret_cast<const int32_t*>(
                        c2::p_menuEntrytable +
                        static_cast<ptrdiff_t>(type) * 8);
            }
            // 002205a8: bge — val == target: NO CHANGE (falls to advance).
        }
        // Shared advance (00220578/0x22057a/0x22057e for skip/no-change/
        // down; 002205ae/0x2205b2/0x2205ba for up): k++, boff += 2, row +=
        // 0x94; k >= n -> return (0022057c/0x220582 or 0x2205c6/0x2205c8).
        ++k;
        boff += 2;
        if (k >= n) return;
    }
}

}  // namespace dgf
