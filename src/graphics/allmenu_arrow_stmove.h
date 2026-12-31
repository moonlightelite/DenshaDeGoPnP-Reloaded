// src/graphics/allmenu_arrow_stmove.h — the byte-exact port of
// Allmenu_Arrow_Stmove (0x21ec19), the arrow "start move" driver: it checks
// the menu's field28 against the two rand_cursor globals (modulo 100) and,
// for each match, writes one command_attach move record (row t for the first
// cursor, row t+1 for the second) with the interpolated targets from the
// pmenufunc block. The first branch, if it fires, FALLS THROUGH to the
// second gate (0x21ecda/0x21ed64 -> 0x21ec4a): both branches can run in one
// call.
//
// Source of truth: Ghidra program `dgf` — Allmenu_Arrow_Stmove @ 0x21ec19
// (Thumb; the disassembly lists the entry at 0x21ec18, 103 instructions,
// body to 0x21ed70). Raw disassembly (GROUND TRUTH), verified
// instruction-by-instruction (the two %100 magic blocks are elided as
// "MOD100" — they are pure compute, no memory traffic):
//
//   0021ec18: push {r4,r5,r6,r7,r8,lr}
//   0021ec1c: movw r4, #0x53e0  ┐
//   0021ec20: movt r4, #0x6f    ┘ r4 = 0x6f53e0 (global base)
//   0021ec2e: ldr.w r3, [r4,#0x610]  gA = rand_cursor[0] (0x6f59f0)
//   0021ec32: mov r5, r0          r5 = param_1 (_menuwk*)
//   0021ec34: ldrsh.w r2, [r0,#0x1c]  f28 = (int16)(wk+0x1c)
//   0021ec38..0021ec42: MOD100 gA    (r1 = 0x51EB851F, r6 = 0x64)
//   0021ec46: cmp r2, r3         f28 == gA % 100?
//   0021ec48: beq 0x0021ec76     -> branch A
//   ── branch B gate (shared: first pass AND the loop-back from A) ──
//   0021ec4a: ldr.w r3, [r4,#0x614]  gB = rand_cursor[1] (0x6f59f4)
//   0021ec4e..0021ec6a: MOD100 gB
//   0021ec6e: cmp r2, r3         f28 == gB % 100?   (r2 = f28: the initial
//                                  read on the first pass, the RE-READ at
//                                  0x21eca4 when branch A ran)
//   0021ec70: beq 0x0021ecdc     -> branch B
//   0021ec72: pop.w {r4,r5,r6,r7,r8,pc}   return (no match)
//   ── branch A (gA % 100 == f28) ──
//   0021ec76: bl 0x00219c44       retA = MMenu_Gettop(wk)
//   0021ec7a: ldr.w r3, [r4,#0x610]  gA = rand_cursor[0] (RE-READ)
//   0021ec7e: mov.w r12, #0x94
//   0021ec82: ldrsh.w r1, [r5,#0x0]   type = (int16)(wk+0x0)
//   0021ec86: movs r7, #0x0
//   0021ec88: ldr r6, [0x0021ed74]    base = 0x6f32f0 (literal pool =
//                                     command_attach; pool AFTER the body)
//   0021ec8a: cmp r3, #0x63      flags: gA <= 99 (SURVIVES to 0x21ecb4 —
//                                     movw/ldrsh in between do not set
//                                     flags; the decompiler renders it
//                                     `< 100`)
//   0021ec8c: movw r3, #0x6918  ┐
//   0021ec90: movt r3, #0x61    ┘ 0x616918 (menu_entrytable)
//   0021ec94: ldrsh.w r2, [r5,#0xa]   sel = (int16)(wk+0xa)
//   0021ec98: ldr.w r3, [r3,r1,lsl #0x3]  t = menu_entrytable[type].w0
//   0021ec9c: rsb r8, r0, r2         dA = sel - retA
//   0021eca0: rsb lr, r2, r0         dB = retA - sel
//   0021eca4: ldrsh.w r2, [r5,#0x1c]  f28 = (int16)(wk+0x1c) (RE-READ; the
//                                     value the B gate below compares)
//   0021eca8: mla r12, r12, r3, r6   rowA = base + 0x94*t
//   0021ecac: ldr.w r6, [r4,#0x4a0]  pm3 = pmenufunc[3] (0x6f5880)
//   0021ecb0: add.w r6, r6, #0x38    stepA = pm3 + 0x38
//   0021ecb4: ble 0x0021ed40         (gA <= 99) -> A2 else A1
//   A1 (gA > 99):                   A2 (gA <= 99):
//   0021ecb6: ldr r0,[r4,#0x498]    0021ed40: ldr r1,[r4,#0x498]
//   0021ecba: ldr r1,[r4,#0x49c]    0021ed44: ldr r0,[r4,#0x49c]
//   0021ecbe: ldr r3,[r12,#0xc]     0021ed48: ldr r3,[r12,#0xc]
//   0021ecc2: mla r6, r6, r8, r0    0021ed4c: mla r6, r6, r8, r1
//   0021ecc6: ldr r0,[r4,#0x494]    0021ed50: ldr r1,[r4,#0x494]
//   0021ecca: str r7,[r3,#0x34]     0021ed54: str r7,[r3,#0x34]
//   0021eccc: mla lr, r1, lr, r0    0021ed56: mla lr, r0, lr, r1
//   0021ecd0: sub.w r0, r6, #0x14   0021ed5a: add.w r0, r6, #0x14
//   0021ecd4: str r0,[r3,#0x28]     0021ed5e: str r0,[r3,#0x28]
//   0021ecd6: str.w lr, [r3,#0x24]  0021ed60: str.w lr, [r3,#0x24]
//   0021ecda: b 0x0021ec4a          0021ed64: b 0x0021ec4a
//   (A1/A2 read order: pm1, pm2, dstA, pm0 — identical in both; the only
//    difference is the 0x14 sign on the 0x28 store)
//   ── branch B (gB % 100 == f28) ──
//   0021ecdc: mov r0, r5
//   0021ecde: bl 0x00219c44         retB = MMenu_Gettop(wk)
//   0021ece2: ldr.w r3, [r4,#0x614]  gB = rand_cursor[1] (RE-READ)
//   0021ece6: movs r2, #0x94
//   0021ece8: ldrsh.w r6, [r5,#0x0]   type = (int16)(wk+0x0)
//   0021ecec: ldrsh.w r1, [r5,#0xa]   sel = (int16)(wk+0xa)
//   0021ecf0: cmp r3, #0x63      flags: gB <= 99 (survives to 0x21ed30)
//   0021ecf2: movw r3, #0x6918  ┐
//   0021ecf6: movt r3, #0x61    ┘ 0x616918
//   0021ecfa: ldr.w r5, [r4,#0x4a0]  pm3 = pmenufunc[3]
//   0021ecfe: ldr.w r8, [r3,r6,lsl #0x3]  t = menu_entrytable[type].w0
//   0021ed02: rsb r12, r0, r1        dA = sel - retB
//   0021ed06: ldr.w r3, [r4,#0x494]  pm0 = pmenufunc[0]
//   0021ed0a: sub.w r1, r0, r1       dB = retB - sel
//   0021ed0e: ldr.w lr, [r4,#0x498]  pm1 = pmenufunc[1]
//   0021ed12: add.w r5, r5, #0x38    stepB = pm3 + 0x38
//   0021ed16: ldr.w r7, [r4,#0x49c]  pm2 = pmenufunc[2]
//   0021ed1a: mov.w r6, #0x0
//   0021ed1e: mla r2, r8, r2, r2    offB = 0x94*(t+1)
//   0021ed22: ldr r0, [0x0021ed74]  base = 0x6f32f0 (literal pool)
//   0021ed24: mla r1, r7, r1, r3    v24 = pm2*dB + pm0
//   0021ed28: add r2, r0             rowB = base + 0x94*(t+1)
//   0021ed2a: mla r5, r5, r12, lr   v28 = stepB*dA + pm1
//   0021ed2e: ldr r3, [r2,#0xc]      dstB = *(rowB + 0xc)
//                                     = *(base + 0x94*t + 0xa0)
//   0021ed30: bgt 0x0021ed66         (gB > 99) -> B1 else B2
//   B2 (gB <= 99):                   B1 (gB > 99):
//   0021ed32: add.w r2, r5, #0x14   0021ed66: sub.w r2, r5, #0x14
//   0021ed36: str r1,[r3,#0x24]     0021ed6a: str r1,[r3,#0x24]
//   0021ed38: str r2,[r3,#0x28]     0021ed6c: str r2,[r3,#0x28]
//   0021ed3a: str r6,[r3,#0x34]     0021ed6e: str r6,[r3,#0x34]
//   0021ed3c: pop.w {r4,r5,r6,r7,r8,pc}  0021ed70: b 0x0021ec72 (return)
//
// The MOD100 blocks (0x21ec38-0x21ec42, 0x21ec4e-0x21ec6a):
//   smull {hi,lo}, 0x51EB851F, x; asrs lo, x, #31;
//   hi = (hi asr 5) - lo;   result = x - 0x64*hi
// is GCC's magic for C TRUNCATED x % 100 (verified: x=-1 -> -1, x=-150 ->
// -50, x=199 -> 99, x=100 -> 0) — identical to C++ `x % 100`, NOT the floor
// mod (x=-1 would be 99 there). The port uses plain `%`.
//
// Decompiler output (confirms the structure; the decompiler renders the
// `< 100` gates and hoists the table reads — the disasm order above is
// authoritative for the op sequence):
//
//   void Allmenu_Arrow_Stmove(_menuwk *param_1)
//   {
//     int iVar4 = (int)(short)param_1->field_28;
//     if (iVar4 == (int)rand_cursor % 100) {
//       int iVar3 = MMenu_Gettop(param_1);
//       undefined4 uVar2 = pmenufunc0._8_4_;
//       undefined4 uVar1 = pmenufunc0._0_4_;
//       int iVar6 = (short)param_1->sel_index - iVar3;
//       iVar3 = iVar3 - (short)param_1->sel_index;
//       iVar4 = (int)(short)param_1->field_28;
//       int iVar5 = *(int *)(command_attach +
//                       *(int *)(menu_entrytable + (short)param_1->type * 8)
//                       * 0x94 + 0xc);
//       iVar6 = (pmenufunc0._12_4_ + 0x38) * iVar6 + pmenufunc0._4_4_;
//       *(undefined4 *)(iVar5 + 0x34) = 0;
//       *(int *)(iVar5 + 0x28) = iVar6 + (rand_cursor < 100 ? 0x14 : -0x14);
//       *(int *)(iVar5 + 0x24) = uVar2 * iVar3 + uVar1;
//     }
//     if (iVar4 == rand_cursor._4_4_ % 100) {
//       int iVar4 = MMenu_Gettop(param_1);
//       int iVar3 = pmenufunc0._8_4_ * (iVar4 - (short)param_1->sel_index)
//                   + pmenufunc0._0_4_;
//       int iVar6 = (pmenufunc0._12_4_ + 0x38)
//                   * ((short)param_1->sel_index - iVar4)
//                   + pmenufunc0._4_4_;
//       int iVar4 = *(int *)(command_attach +
//                       *(int *)(menu_entrytable + (short)param_1->type * 8)
//                       * 0x94 + 0xa0);
//       *(int *)(iVar4 + 0x24) = iVar3;
//       *(int *)(iVar4 + 0x28) = iVar6 + (rand_cursor._4_4_ < 100 ? 0x14 : -0x14);
//       *(undefined4 *)(iVar4 + 0x34) = 0;
//     }
//     return;
//   }
//
// ── Process-global layout (32-bit ARM, verified) ────────────────────────────
//   0x6f59f0  rand_cursor[0]  int  — the first ring cursor; gate A =
//   0x6f59f4  rand_cursor[1]  int  — the second ring cursor; gate B. Both
//                                    are RE-READ inside their branch (0x21ec7a
//                                    / 0x21ece2) — the re-read value drives
//                                    the <100 offset sign.
//   0x6f32f0  command_attach  row[0x94] — the per-row attach/move-record
//                                    array; word +0xc of a row is the live
//                                    move-record pointer (dstA/dstB). The
//                                    literal pool at 0x21ed74 (shared shape
//                                    with the Psmove/Enmove pools) holds
//                                    0x006f32f0 — a LITERAL-POOL-PLACED-AFTER
//                                    -THE-BODY trap.
//   0x616918  menu_entrytable row[8] — per-menu-type row table; w0 = the row
//                                    count t. Branch A targets row t, branch
//                                    B targets row t+1 (0x94*(t+1)+0xc =
//                                    0x94*t+0xa0).
//   0x6f5874  pmenufunc[0]   int  — Ghidra `pmenufunc0._0_4_` — v24 addend
//   0x6f5878  pmenufunc[1]   int  — Ghidra `pmenufunc0._4_4_` — v28 addend
//   0x6f587c  pmenufunc[2]   int  — Ghidra `pmenufunc0._8_4_` — v24 multiplier
//   0x6f5880  pmenufunc[3]   int  — Ghidra `pmenufunc0._12_4_` — v28 multiplier
//                                    base (+0x38)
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
// Stmove's OWN observable work is therefore: up to two calls (MMenu_Gettop)
// plus the gate/body reads and the 3+3 (or 3-only) stores, in the address
// order above. No other process-global is touched.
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
//  * dstA / dstB (the rows' move records, the 32-bit word at row +0xc) are
//    HOST pointers: they resolve through the command_attach shadow by ROW
//    INDEX (menu_attach_shadow.h menuRowMove; the builder
//    Entry_MenuCommandSprite_0 keeps the full pointer there), not by an
//    8-byte host read of the raw row. They are SprMoveEntry records: the
//    stores at +0x24 / +0x28 / +0x34 go to the named fields tgtX / tgtY /
//    done (sprmove_entry.h) — those offsets on a 32-bit build, +8 on a
//    64-bit host (the two output pointers widen).
//
// ── UNBOUND in the host (not live) ──────────────────────────────────────────
//  The stub dgf::Allmenu_Arrow_Stmove() in native_ports.h:7401 stays no-op;
//  at integration a forwarder calls impl_Allmenu_Arrow_Stmove as-is (the
//  signature matches the stub: (void*)). The seams are bound there
//  (MMenu_Gettop in native_ports.h, the command_attach / menu_entrytable /
//  pmenufunc / rand_cursor mirrors in the session state). Until then the
//  byte-exact test (tests/allmenu_arrow_stmove_test.cpp) is the only
//  consumer; it supplies recording fixtures for every seam.
#pragma once

#include <cstddef>
#include <cstdint>

#include "menu_attach_shadow.h"   // menuRowMove: the command_attach row's move pointer (host width)
#include "sprmove_entry.h"        // SprMoveEntry: tgtX / tgtY / done at the host offsets of f24 / f28 / f34

namespace dgf {

namespace allmenu_arrow_stmove_detail {

// ── Function seam (original address, exact call shape) ──────────────────────
using MenuGettopFn = int (*)(void*);                   // MMenu_Gettop (0x219c45)
inline MenuGettopFn s_menuGettop = nullptr;
inline void bindMenuGettop(MenuGettopFn f) { s_menuGettop = f; }

// The original's %100 magic (see the doc block): C truncated mod.
inline int mod100(int x) { return x % 100; }

// ── Global-data seams (bindable slot pointers; 32-bit addresses in comments) ─
inline int*     p_randCursor     = nullptr;   // 0x6f59f0 (two ints: [0]
                                              //   0x6f59f0, [1] 0x6f59f4)
// 0x6f32f0 command_attach (row stride 0x94; word +0xc of each row is the
// move-record pointer): resolved through the shadow, menuRowMove(row)
// (menu_attach_shadow.h) — not a seam of this header any more.
inline uint8_t* p_menuEntrytable = nullptr;   // 0x616918 (8-byte rows; w0 =
                                              //   the row count)
inline int*     p_pmenufunc      = nullptr;   // 0x6f5874 (the 4-word
                                              //   pmenufunc block: [0]
                                              //   0x6f5874 / [1] 0x6f5878 /
                                              //   [2] 0x6f587c / [3]
                                              //   0x6f5880)

}  // namespace allmenu_arrow_stmove_detail

// ── Allmenu_Arrow_Stmove (0x21ec19) — the byte-exact port ───────────────────
// Signature matches the native_ports.h stub (void*) so the future forwarder
// calls impl_Allmenu_Arrow_Stmove as-is. The operations are replayed in the
// ORIGINAL's address order: gate A (gA, f28) -> branch A body (if matched) ->
// gate B (gB) -> branch B body (if matched).
inline void impl_Allmenu_Arrow_Stmove(void* wk) {
    namespace st = allmenu_arrow_stmove_detail;
    const uint8_t* w = static_cast<const uint8_t*>(wk);

    // ── gate A (0x21ec2e/0x21ec34/0x21ec38-0x21ec48) ──
    // 0021ec2e: ldr.w r3, [r4,#0x610] — gA = rand_cursor[0]
    int gA = 0;
    if (st::p_randCursor) gA = st::p_randCursor[0];
    // 0021ec34: ldrsh.w r2, [r0,#0x1c] — f28 = (int16)(wk+0x1c)
    int f28 = *reinterpret_cast<const int16_t*>(w + 0x1c);

    if (f28 == st::mod100(gA)) {
        // 0021ec76: bl MMenu_Gettop — retA = MMenu_Gettop(wk)
        int retA = 0;
        if (st::s_menuGettop) retA = st::s_menuGettop(wk);
        // 0021ec7a: ldr.w r3, [r4,#0x610] — gA RE-READ (drives the sign)
        if (st::p_randCursor) gA = st::p_randCursor[0];
        // 0021ec82: ldrsh.w r1, [r5,#0x0] — type = (int16)(wk+0x0)
        const int type = *reinterpret_cast<const int16_t*>(w);
        // 0021ec94: ldrsh.w r2, [r5,#0xa] — sel = (int16)(wk+0xa)
        const int sel = *reinterpret_cast<const int16_t*>(w + 0xa);
        // 0021ec98: ldr.w r3, [r3,r1,lsl #0x3] — t = entrytable[type].w0
        int t = 0;
        if (st::p_menuEntrytable)
            t = *reinterpret_cast<int*>(st::p_menuEntrytable + static_cast<ptrdiff_t>(type) * 8);
        // 0021eca4: ldrsh.w r2, [r5,#0x1c] — f28 RE-READ (the value the
        // B gate below compares against gB % 100)
        f28 = *reinterpret_cast<const int16_t*>(w + 0x1c);
        // 0021ecac: ldr.w r6, [r4,#0x4a0] — pm3 = pmenufunc[3]
        int pm3 = 0;
        if (st::p_pmenufunc) pm3 = st::p_pmenufunc[3];
        // 0021ecb6/0x21ed40: ldr [r4,#0x498] — pm1 = pmenufunc[1]
        int pm1 = 0;
        if (st::p_pmenufunc) pm1 = st::p_pmenufunc[1];
        // 0021ecba/0x21ed44: ldr [r4,#0x49c] — pm2 = pmenufunc[2]
        int pm2 = 0;
        if (st::p_pmenufunc) pm2 = st::p_pmenufunc[2];
        // 0021ecbe/0x21ed48: ldr r3, [r12,#0xc] — dstA = *(base+0x94*t+0xc)
        // = the row t's move record (the host-width shadow of the row's +0xc word)
        void* const dstA = menuRowMove(t);
        auto* const mvA = static_cast<SprMoveEntry*>(dstA);
        // 0021ecc2/0x21ed4c: v28 = (pm3+0x38)*(sel-retA) + pm1
        const int v28 = (pm3 + 0x38) * (sel - retA) + pm1;
        // 0021ecc6/0x21ed50: ldr [r4,#0x494] — pm0 = pmenufunc[0]
        int pm0 = 0;
        if (st::p_pmenufunc) pm0 = st::p_pmenufunc[0];
        // 0021ecca/0x21ed54: str r7, [r3,#0x34] — dstA[0x34] = 0 (done, f34)
        if (dstA) mvA->done = 0;
        // 0021eccc/0x21ed56: v24 = pm2*(retA-sel) + pm0
        const int v24 = pm2 * (retA - sel) + pm0;
        // 0021ecd0-0x21ecd4 / 0021ed5a-0x21ed5e: dstA[0x28] = v28 - 0x14
        // when gA > 99 (A1, `sub`), v28 + 0x14 when gA <= 99 (A2, `add`)  (tgtY, f28)
        if (dstA)
            mvA->tgtY = (gA > 99) ? v28 - 0x14 : v28 + 0x14;
        // 0021ecd6/0x21ed60: str.w lr, [r3,#0x24] — dstA[0x24] = v24 (tgtX, f24)
        if (dstA) mvA->tgtX = v24;
    }

    // ── gate B (0x21ec4a/0x21ec4e-0x21ec70) — always reached, both on the
    //    first pass and after branch A (the 0x21ecda/0x21ed64 loop-back) ──
    // 0021ec4a: ldr.w r3, [r4,#0x614] — gB = rand_cursor[1]
    int gB = 0;
    if (st::p_randCursor) gB = st::p_randCursor[1];

    if (f28 == st::mod100(gB)) {
        // 0021ecde: bl MMenu_Gettop — retB = MMenu_Gettop(wk)
        int retB = 0;
        if (st::s_menuGettop) retB = st::s_menuGettop(wk);
        // 0021ece2: ldr.w r3, [r4,#0x614] — gB RE-READ (drives the sign)
        if (st::p_randCursor) gB = st::p_randCursor[1];
        // 0021ece8: ldrsh.w r6, [r5,#0x0] — type = (int16)(wk+0x0)
        const int type = *reinterpret_cast<const int16_t*>(w);
        // 0021ecec: ldrsh.w r1, [r5,#0xa] — sel = (int16)(wk+0xa)
        const int sel = *reinterpret_cast<const int16_t*>(w + 0xa);
        // 0021ecfa: ldr.w r5, [r4,#0x4a0] — pm3 = pmenufunc[3]
        int pm3 = 0;
        if (st::p_pmenufunc) pm3 = st::p_pmenufunc[3];
        // 0021ecfe: ldr.w r8, [r3,r6,lsl #0x3] — t = entrytable[type].w0
        int t = 0;
        if (st::p_menuEntrytable)
            t = *reinterpret_cast<int*>(st::p_menuEntrytable + static_cast<ptrdiff_t>(type) * 8);
        // 0021ed06: ldr.w r3, [r4,#0x494] — pm0 = pmenufunc[0]
        int pm0 = 0;
        if (st::p_pmenufunc) pm0 = st::p_pmenufunc[0];
        // 0021ed0e: ldr.w lr, [r4,#0x498] — pm1 = pmenufunc[1]
        int pm1 = 0;
        if (st::p_pmenufunc) pm1 = st::p_pmenufunc[1];
        // 0021ed16: ldr.w r7, [r4,#0x49c] — pm2 = pmenufunc[2]
        int pm2 = 0;
        if (st::p_pmenufunc) pm2 = st::p_pmenufunc[2];
        // 0021ed24: v24 = pm2*(retB-sel) + pm0
        const int v24 = pm2 * (retB - sel) + pm0;
        // 0021ed2a: v28 = (pm3+0x38)*(sel-retB) + pm1
        const int v28 = (pm3 + 0x38) * (sel - retB) + pm1;
        // 0021ed2e: ldr r3, [r2,#0xc] — dstB = *(base+0x94*(t+1)+0xc)
        // = *(base + 0x94*t + 0xa0)  (0x94 + 0xc = 0xa0)
        // = the row t+1's move record (shadow)
        void* const dstB = menuRowMove(t + 1);
        auto* const mvB = static_cast<SprMoveEntry*>(dstB);
        // 0021ed36/0x21ed6a: str r1, [r3,#0x24] — dstB[0x24] = v24 (tgtX, f24)
        if (dstB) mvB->tgtX = v24;
        // 0021ed38/0x21ed6c: dstB[0x28] = v28 - 0x14 when gB > 99 (B1),
        // v28 + 0x14 when gB <= 99 (B2)  (tgtY, f28)
        if (dstB)
            mvB->tgtY = (gB > 99) ? v28 - 0x14 : v28 + 0x14;
        // 0021ed3a/0x21ed6e: str r6, [r3,#0x34] — dstB[0x34] = 0 (done, f34)
        if (dstB) mvB->done = 0;
    }
}

}  // namespace dgf
