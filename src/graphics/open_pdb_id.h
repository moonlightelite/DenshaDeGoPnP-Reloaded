// src/graphics/open_pdb_id.h — the byte-exact port of openPdbID (0x204e70),
// the PDB slot allocator. It claims a slot in the fixed 128-entry pdbctl pool
// (base 0x6e2584, 0x30-byte stride):
//   * explicit id in [0, 0x7f]: claim that slot directly;
//   * negative id: scan slots 0..0x7f for the first slot whose in-use flag
//     (+0x28) is clear, and claim it;
//   * id > 0x7f: no slot (returns 0).
// On claim it stores the load-variant word at +0x2c (FIRST) and sets the
// in-use flag at +0x28 to 1 (SECOND), then returns the slot address.
//
// ── Disassembly (0x204e70-0x204eba, 76 bytes, Thumb) ────────────────────────
//   00204e70: cmp      r0, #0           ; if id < 0
//   00204e72: push     {r4}
//   00204e74: blt      #0x204ea0        ; -> scan path
//   00204e76: cmp      r0, #0x7f        ; if id > 0x7f
//   00204e78: bls      #0x204e82        ; -> direct path
//   00204e7a: movs     r0, #0           ; return 0 (out of range)
//   00204e7c: ldr      r4, [sp], #4
//   00204e80: bx       lr
//   ; direct path (0x204e82):
//   00204e82: movw     r4, #0x2584   ┐
//   00204e86: movt     r4, #0x6e     ┘ r4 = 0x6e2584 (the pool base)
//   00204e8a: add.w    r0, r0, r0, lsl #1   r0 = id * 3
//   00204e8e: movs     r2, #1
//   00204e90: add.w    r3, r4, r0, lsl #4   r3 = 0x6e2584 + id*3*16 = 0x6e2584 + id*0x30
//   00204e94: ldr      r4, [sp], #4
//   00204e98: mov      r0, r3           ; return the slot address
//   00204e9a: str      r1, [r3, #0x2c]  ; slot[0x2c] = loadVariant (FIRST)
//   00204e9c: str      r2, [r3, #0x28]  ; slot[0x28] = 1 (SECOND)
//   00204e9e: bx       lr
//   ; scan path (0x204ea0):
//   00204ea0: movw     r4, #0x2584   ┐
//   00204ea4: movs     r0, #0        │ r0 = 0 (the slot index)
//   00204ea6: movt     r4, #0x6e     ┘ r4 = 0x6e2584 (the pool base)
//   00204eaa: mov      r3, r4        ; r3 = pool base
//   00204eac: ldr      r2, [r3, #0x28]   r2 = slot[0x28] (the in-use flag)
//   00204eae: adds     r3, #0x30      ; r3 += 0x30 (next slot)
//   00204eb0: cmp      r2, #0
//   00204eb2: beq      #0x204e8a      ; if slot[0x28] == 0, claim it
//   00204eb4: adds     r0, #1         ; r0++ (the slot index)
//   00204eb6: cmp      r0, #0x80
//   00204eb8: bne      #0x204eac      ; if r0 != 0x80, loop
//   00204eba: b        #0x204e7a      ; else (no free slot), return 0
//
// ── The pool layout (32-bit ARM, verified) ───────────────────────────────────
//   0x6e2584  _ZL6pdbctl — 128 entries of 0x30 bytes (6144 = 0x1800 bytes).
//   Slot i lives at 0x6e2584 + i*0x30. The slot is the 0x30-byte _pdbctl
//   block described in pdb_link.h (gfx::PdbCtl): inUseFlg @ +0x28,
//   loadVariant @ +0x2c.
//
// ── The porting convention ──────────────────────────────────────────────────
//   * The pool base is a bound seam (p_openPdbPool): the original's flat
//     0x6e2584 cannot be dereferenced on the 64-bit host. The host binds a
//     128-slot array of gfx::PdbCtl (0x30 bytes each); the index arithmetic
//     (i*0x30) is preserved by the array stride.
//   * The stub dgf::openPdbID(int, int) in native_ports.h:4647 returns
//     nullptr; at integration a forwarder calls impl_openPdbID (the signature
//     matches). Until then the byte-exact test (tests/open_pdb_id_test.cpp)
//     is the only consumer; it binds a recording pool fixture.
#pragma once

#include <cstdint>
#include "pdb_link.h"

namespace dgf {

// ── Global-data seams ──────────────────────────────────────────────────────
// 0x6e2584: the pdbctl POOL base. Original stride 0x30; the host binds a
// 128-slot array of gfx::PdbCtl (0x30 bytes each).
inline gfx::PdbCtl* p_openPdbPool = nullptr;
inline void bindOpenPdbPool(gfx::PdbCtl* p) { p_openPdbPool = p; }
inline void unbindOpenPdbPool() { p_openPdbPool = nullptr; }

// ── openPdbID (0x204e70) — the byte-exact port ─────────────────────────────
// Parameters: the slot id (the original's r0, int; negative = scan for a free
// slot) and the load variant (the original's r1, int; stored at +0x2c).
// Returns the slot address (the original's 0x6e2584 + i*0x30), or nullptr
// when no slot is available (id > 0x7f, or the scan finds none).
inline void* impl_openPdbID(int id, int loadVariant) {
    auto* pool = p_openPdbPool;
    if (!pool) return nullptr;  // hardening (the original would fault)

    int slotIndex;
    if (id >= 0) {
        if (id > 0x7f) return nullptr;  // 0x204e7a: out of range
        slotIndex = id;                  // the direct path
    } else {
        slotIndex = -1;
        for (int i = 0; i < 0x80; ++i) {  // the scan path
            if (pool[i].inUseFlg == 0) {  // 0x204eac: slot[0x28] == 0
                slotIndex = i;
                break;
            }
        }
        if (slotIndex < 0) return nullptr;  // 0x204eba: no free slot
    }

    auto* slot = &pool[slotIndex];
    slot->loadVariant = static_cast<uint32_t>(loadVariant);  // 0x204e9a: +0x2c FIRST
    slot->inUseFlg = 1;                                       // 0x204e9c: +0x28 SECOND
    return slot;
}

}  // namespace dgf
