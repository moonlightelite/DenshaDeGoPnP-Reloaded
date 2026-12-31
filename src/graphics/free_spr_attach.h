// src/graphics/free_spr_attach.h — the byte-exact port of freeSprAttach
// (0x20d869), the sprite-attach pool release. It is the teardown mirror of
// initSprAttach (0x20d801): every attach-group's `count` field is zeroed,
// then the pool itself is XfreeN'd and the group count reset to 0.
//
// Source of truth: Ghidra program `dgf` — freeSprAttach @ 0x20d869 (Thumb
// label; the disassembly lists the entry at 0x20d868, 19 instructions, code
// 0x20d868-0x20d895, literal pool at 0x20d898). Raw disassembly (GROUND
// TRUTH) verified instruction-by-instruction:
//
//   0020d868: push {r4,lr}
//   0020d86a: movw r4, #0xc118  ┐
//   0020d86e: movt r4, #0x6e    │ r4 = 0x6ec118 (the count/pool block base)
//   0020d872: ldr r2, [r4,#0x0]   r2 = sprattachmax (0x6ec118)
//   0020d874: cmp r2, #0x0
//   0020d876: ble 0x0020d88a      if (sprattachmax <= 0) signed -> skip loop
//   0020d878: ldr r3, [r4,#0x4]   r3 = sprattach pool base (0x6ec11c)
//   0020d87a: movs r1, #0x0       r1 = 0
//   0020d87c: add.w r2, r3, r2, lsl #0x4   r2 = pool + count*0x10 (loop end)
//   0020d880: cbz r3, 0x0020d884  if (elem == 0) skip the store
//   0020d882: str r1, [r3,#0x8]   *(elem + 8) = 0   (zero the group's count)
//   0020d884: adds r3, #0x10      elem += 0x10
//   0020d886: cmp r3, r2
//   0020d888: bne 0x0020d880
//   0020d88a: ldr r0, [0x0020d898]  r0 = literal 0x6ec11c = &sprattach (pool)
//   0020d88c: bl 0x001ad340      XfreeN(&sprattach)
//   0020d890: movs r3, #0x0
//   0020d892: str r3, [r4,#0x0]   sprattachmax = 0   (0x6ec118)
//   0020d894: pop {r4,pc}
//
// Decompiler output (identical op order):
//
//   void freeSprAttach(void)
//   {
//     if (0 < sprattachmax) {
//       int* end = (int*)(sprattach + sprattachmax * 0x10);
//       for (int* cur = sprattach; cur != end; cur += 0x10)
//         if (cur != 0) *(int*)(cur + 8) = 0;   // the group's `count` field
//     }
//     XfreeN((void **)&sprattach);
//     sprattachmax = 0;
//   }
//
// ── Process-global layout (32-bit ARM, verified) ────────────────────────────
//   0x6ec118  sprattachmax  int32 — number of attach-groups (Ghidra symbol
//                                    _ZL12sprattachmax); read (signed cmp),
//                                    nulled at the end
//   0x6ec11c  sprattach     ptr   — the pool of 0x10-byte attach-group records
//                                    (Ghidra symbol _ZL9sprattach); freed by
//                                    XfreeN (the literal at 0x20d898 = 0x6ec11c)
//
// Each 0x10-byte group record (cf. SprAttachGroup in sprite_system.h) has its
// `count` field at +0x08 — the word the loop zeroes for every non-null element
// before the pool is freed. The element-address null check (cbz) is defensive:
// with a live pool the elements are never null; it is preserved byte-exact.
//
// ── Callee side-effects (verified against its disassembly) ──────────────────
//   XfreeN @ 0x1ad340:  void XfreeN(void** p) { void* q = *p;
//                        if (q) { free(q); *p = 0; } }   // nulls the slot only
//                        when the entry was non-null; the end state is 0 either
//                        way. The free + null of the pool is this callee's
//                        side-effect — carried by the seam (host: the real
//                        native_ports.h XfreeN; test: a recording fixture that
//                        leaves the slot untouched so the impl's own stores are
//                        the only writes).
//
// ── Porting conventions (matching free_car_event_tbl.h / map_free.h) ─────────
//  * The original is a 32-bit ARM binary; the 32-bit addresses above are the
//    audit trail. What is preserved byte-exactly is the BEHAVIOUR (control
//    flow + the exact sequence of operations and their arguments). Pointer
//    arithmetic uses uintptr_t so the port works against the host's real
//    (64-bit) pool buffer while preserving the original's stride/offsets.
//  * XfreeN is a STATIC function: a SEAM — a bindable function pointer. The
//    host binds it to the real native_ports.h XfreeN; the byte-exact test
//    binds a recording fixture. An unbound seam is skipped.
//  * The two process-globals are SEAMS: file-static inline slot pointers the
//    host binds to the real mirrors and the test binds to fixtures.
//
// ── UNBOUND in the host (not live teardown) ─────────────────────────────────
//  The stub dgf::freeSprAttach() in native_ports.h:3234 is replaced by a
//  forwarder to impl_freeSprAttach at integration; the seams are bound there
//  (the real native_ports.h XfreeN, and the session/module mirrors for the
//  two globals). Until then the byte-exact test (tests/free_spr_attach_test.cpp)
//  is the only consumer; it supplies a recording fixture for XfreeN and
//  fixture slots for the globals.
#pragma once

#include <cstdint>

namespace dgf {

namespace free_spr_attach_detail {

// ── Function seam (original address, exact call shape) ──────────────────────
using XfreeNFn = void (*)(void**);                  // 0x1ad341 XfreeN(void**)
inline XfreeNFn s_xfreeN = nullptr;
inline void bindXfreeN(XfreeNFn f) { s_xfreeN = f; }

// ── Global-data seams (bindable slot pointers; 32-bit addresses in comments) ─
inline int32_t* p_sprattachmax = nullptr;           // 0x6ec118 (Ghidra _ZL12sprattachmax)
inline void**   p_sprattach    = nullptr;           // 0x6ec11c (Ghidra _ZL9sprattach)

}  // namespace free_spr_attach_detail

// ── freeSprAttach (0x20d869) — the byte-exact port ──────────────────────────
// The operations in the ORIGINAL's address order. No parameter: the original
// reads only process-globals (never the session), so the impl takes none (the
// native_ports.h forwarder calls impl_freeSprAttach() as-is).
inline void impl_freeSprAttach() {
    namespace d = free_spr_attach_detail;

    // 0020d872: ldr r2,[r4,#0] — count = sprattachmax (0x6ec118)
    const int32_t count = d::p_sprattachmax ? *d::p_sprattachmax : 0;

    // 0020d874/0020d876: cmp r2,#0; ble — the loop runs only when count > 0
    // (a SIGNED compare). 0020d878: r3 = sprattach pool base (0x6ec11c).
    if (count > 0 && d::p_sprattach) {
        const uintptr_t pool = reinterpret_cast<uintptr_t>(*d::p_sprattach);
        // 0020d87c: add.w r2, r3, r2, lsl #4 — end = pool + count*0x10
        const uintptr_t end = pool + static_cast<uintptr_t>(static_cast<uint32_t>(count)) * 0x10u;
        for (uintptr_t elem = pool; elem != end; elem += 0x10u) {
            // 0020d880: cbz r3 — skip the store for a null element (defensive).
            if (elem != 0) {
                // 0020d882: str r1,[r3,#8] — *(elem + 8) = 0 (the group count).
                *reinterpret_cast<uint32_t*>(elem + 8u) = 0;
            }
        }
    }

    // 0020d88a/0020d88c: ldr r0,[0x20d898](=0x6ec11c); bl XfreeN —
    // XfreeN(&sprattach): free the pool + null the slot (0x6ec11c).
    if (d::s_xfreeN && d::p_sprattach) d::s_xfreeN(d::p_sprattach);

    // 0020d890/0020d892: movs r3,#0; str r3,[r4,#0] — sprattachmax = 0.
    if (d::p_sprattachmax) *d::p_sprattachmax = 0;
}

}  // namespace dgf
