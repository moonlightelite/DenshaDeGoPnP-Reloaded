// src/graphics/drawf_partsinit.h - the byte-exact port of
// __drawF_partsinit (0x224598), the 6-callback dispatch run when a wordmenu
// instance is torn down. It walks the instance's 7-word drawF callback slot
// array and calls slots 1-6 (slot 0, the shared defmenu default, is handled
// by the caller) as slotN(param_1, N, 1).
//
// Source of truth: Ghidra program `dgf` - __drawF_partsinit @ 0x224598
// (Thumb; the disassembly lists the entry at 0x224599, 40 instructions,
// body to 0x2245e8). Raw disassembly (GROUND TRUTH) verified
// instruction-by-instruction:
//
//   00224598: ldr r3,[r0,#0x4]      r3 = slot 1 callback
//   0022459a: push {r4,lr}
//   0022459c: mov r4,r0             r4 = param_1 (the slot-array base)
//   0022459e: cbz r3,0x002245a6     slot 1 == 0 -> skip
//   002245a0: movs r1,#0x1          part number = 1
//   002245a2: mov r2,r1             flag = 1
//   002245a4: blx r3                slot1(param_1, 1, 1)
//   ... (the same shape repeats for slots 2-5 at offsets 0x8/0xc/0x10/0x14)
//   002245d6: ldr r3,[r4,#0x18]     slot 6 callback
//   002245d8: cbz r3,0x002245e6
//   002245da: mov r0,r4
//   002245dc: movs r1,#0x6
//   002245de: movs r2,#0x1
//   002245e0: pop.w {r4,lr}
//   002245e4: bx r3                 slot6(param_1, 6, 1)   (tail call)
//   002245e6: pop {r4,pc}
//
// param_1 is the base of the instance's 7-word callback slot array
// (instance + 0x85dc; the slots span +0x85dc..+0x85f4 = slot 0..6). The
// function dispatches slots 1..6 at +0x4..+0x18 - slot 0 at +0x00 is
// NEVER touched here.
//
// Callers (verified against their disassembly; every one passes the
// slot-array base of the instance being torn down):
//   - entryWordMenu (0x22477e):      __drawF_partsinit(wordmenu + 0x85dc)
//   - cancelWordMenu (0x2248c4/938): __drawF_partsinit(wordmenu + 0x85dc)
//   - procWordMenu (0x224eee/f10, 0x2250f4): __drawF_partsinit(local_38),
//     where local_38 = 0x706748 + iVar17 (literal pool 0x224c30 = 0x706748,
//     iVar17 = 0 for instance 0, -0x85dc for instance 1).
// So the only tokens passed at runtime are:
//   instance 0 (iVar17 = 0)      : 0x706748 = W + 0x85dc
//   instance 1 (iVar17 = -0x85dc): 0x6fe16c = W
//
// Porting conventions (matching entry_word_menu.h): the arena holds the
// original's 32-bit slot words and gates the dispatch (the byte-exact `cbz`);
// the host binds the real callbacks to wordmenu::Host::slotCb[inst][N].
// Token -> instance mapping (arena base W = 0x6fe16c):
//   0x706748 (off 0x85dc) -> instance 0, slots at arena 0x85dc + N*4
//   0x6fe16c (off 0x0000) -> instance 1, slots at arena 0x0000 + N*4
// (instance 1's slot 0 is the Host's `commonCb` in entry_word_menu.h; this
// port never dispatches slot 0, so only slotCb[1][1..6] is relevant).
//
// Divergence notes (documented, host-safety only):
//  * The original does not bounds-check param_1; any other token is a no-op
//    here (prevents out-of-arena reads). Only the two runtime tokens above
//    ever occur (see the caller list).
//  * A non-zero arena slot word with an UNBOUND slotCb[inst][N] is a silent
//    skip (the codebase convention for unbound host seams), not a null call.
#pragma once

#include "entry_word_menu.h"

#include <cstddef>
#include <cstdint>

namespace dgf {

// impl_drawF_partsinit - the 6-slot dispatch (0x224598, 40 instr).
// slotBase32 = the 32-bit token of the instance's slot-array base
// (0x706748 = instance 0, 0x6fe16c = instance 1).
inline void impl_drawF_partsinit(uint32_t slotBase32) {
    using namespace gfx::wordmenu;
    auto& h = host();
    // Token -> arena offset of the slot array (0x85dc = inst 0, 0x0 = inst 1).
    const uint32_t off = slotBase32 - ADDR_W;
    if (off != 0x85dc && off != 0x0000) return;  // host-safety (see note)
    const int inst = (off == 0x85dc) ? 0 : 1;
    // Slots 1..6 at +0x4..+0x18 of the slot array (slot 0 is skipped).
    for (int n = 1; n <= 6; ++n) {
        if (rd32(h.arena, off + static_cast<std::size_t>(n) * 4) != 0 &&
            h.slotCb[inst][n]) {
            h.slotCb[inst][n](slotBase32, n, 1);
        }
    }
}

}  // namespace dgf
