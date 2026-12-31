// src/graphics/set_map_tex_trans.h — the byte-exact port of SetMapTexTrans
// (0x1ef30d), the map texture-transition setup pass. It clears ALL ten
// 12-byte MapTexTransData slots by passing each slot's first word to
// cancelTxmTrans, then — when GetStageTransTexNum() is POSITIVE (signed) —
// re-arms the first `count` slots: slot i's first word is replaced with
// entryTxmTransDAT(_SectionTextureDatHead, i). The remaining 8 bytes of a
// slot are never touched (the clear pass only passes the word's ADDRESS to
// cancelTxmTrans; the re-arm pass writes only the word).
//
// Source of truth: Ghidra program `dgf` — SetMapTexTrans @ 0x1ef30d (Thumb;
// the disassembly lists the entry at 0x1ef30c, 26 instructions, body to
// 0x1ef354). Raw disassembly (GROUND TRUTH) verified
// instruction-by-instruction:
//
//   001ef30c: push {r4,r5,r6,r7,r8,lr}
//   001ef310: movw r6, #0xc9e8  ┐
//   001ef314: movt r6, #0x6d    ┘ r6 = 0x6dc9e8 (&MapTexTransData)
//   001ef318: mov  r4, r6            r4 = base (loop cursor)
//   001ef31a: add.w r5, r6, #0x78    r5 = 0x6dca60 (&menuinfo) — the loop
//                                    TERMINATOR (a pointer COMPARISON, not a
//                                    count)
//   ┌─ 001ef31e: mov  r0, r4        r0 = the CURRENT slot (word address)
//   │  001ef320: adds r4, #0xc       cursor += 0xc (12-byte slot)
//   │  001ef322: bl   0x00214470      cancelTxmTrans(r0)  [BEFORE the +0xc
//   │                                  value, the pre-increment address]
//   └  001ef326: cmp  r4, r5
//      001ef328: bne  0x001ef31e       10 slots: 0x6dc9e8 .. 0x6dca5c
//   001ef32a: bl   0x001a0f48        r0 = GetStageTransTexNum()
//   001ef32e: subs.w r8, r0, #0x0    r8 = count (copy, flags set)
//   001ef332: ble  0x001ef354        count <= 0 (SIGNED) → done
//   001ef334: movs r5, #0x0           r5 = i*0xc (offset accumulator) = 0
//   001ef336: movw r7, #0x568   ┐
//   001ef33c: movt r7, #0x6f   ┘ r7 = 0x6f0568 (&_SectionTextureDatHead)
//   001ef33a: mov  r4, r5             r4 = i = 0
//   ┌─ 001ef340: mov  r1, r4          r1 = i
//   │  001ef342: ldr  r0, [r7,#0x0]   r0 = _SectionTextureDatHead  (RE-READ
//   │                                   every pass — a literal-pool ldr)
//   │  001ef344: adds r4, #0x1         i++
//   │  001ef346: bl   0x0021436c       u32 = entryTxmTransDAT(head, i_old)
//   │  001ef34a: cmp  r8, r4           count > i_new?
//   │  001ef34c: str  r0, [r6,r5]      *(base + i_old*0xc) = u32  (ONE word)
//   │  001ef34e: add.w r5, r5, #0xc    offset += 0xc
//   └  001ef352: bgt  0x001ef340        count > i_new → loop
//   001ef354: pop.w {r4,r5,r6,r7,r8,pc}
//
// Decompiler (control flow identical):
//   do { cancelTxmTrans(&slot->trans_manager); slot = slot + 1; }
//   while (slot != &menuinfo);                       // 10 × 12-byte slots
//   int count = GetStageTransTexNum();
//   if (count > 0)
//     for (int i = 0; i < count; i++)
//       *(u32*)(&MapTexTransData + i*0xc) =
//           entryTxmTransDAT(_SectionTextureDatHead, i);
//
// ── Process-global layout (32-bit ARM, verified) ───────────────────────────
//   0x6dc9e8  MapTexTransData — 10 slots of 12 bytes (0x78 total, ends at
//             0x6dca5f). Slot i's first word (a trans-manager pointer) is
//             what cancelTxmTrans receives the ADDRESS of and what the
//             re-arm pass overwrites.
//   0x6dca60  menuinfo       — the slot AFTER the table; used purely as the
//             pointer-comparison terminator (base + 0x78). Never deref'd
//             here.
//   0x6f0568  _SectionTextureDatHead — a u32 pointer word, re-read every
//             re-arm iteration (the ldr is INSIDE the loop).
//
// ── Callee side-effects (verified) ─────────────────────────────────────────
//   cancelTxmTrans @ 0x214470:       (void* transManagerWordAddr) — cancels
//     the transition manager referenced by the slot's first word.
//   GetStageTransTexNum @ 0x1a0f48:  () -> int32 — the section-texture
//     record count for the active read bank (SIGNED; the gate is `ble`, so
//     negative or zero skips the re-arm).
//   entryTxmTransDAT @ 0x21436c:     (void* sectionTextureDatHead, int i)
//     -> u32 — creates the manager; the returned word is stored into slot i.
//
// ── Porting conventions (matching maptxm.h / cursor2_move.h) ───────────────
//  * The original is a 32-bit ARM binary; the 32-bit addresses above are the
//    audit trail. What is preserved byte-exactly is the BEHAVIOUR: the exact
//    sequence of operations and their arguments, in the original's order.
//  * The three callees are SEAMS (bindable function pointers); unbound seams
//    are skipped (the original always calls; the bindings are the wiring).
//  * The two data globals (the slot table, the section-head pointer word)
//    are SEAMS: file-static inline slot pointers. An unbound table returns
//    early (hardening — the original's table is static BSS and always
//    present).
//
// ── UNBOUND in the host (not live render) ──────────────────────────────────
//  The stub dgf::SetMapTexTrans() in native_ports.h:4636 stays no-op; at
//  integration a forwarder calls impl_SetMapTexTrans as-is (the signature
//  matches the stub: ()). The seams are bound there (the MapTexTransData
//  mirror, the _SectionTextureDatHead mirror, and the three callees). Until
//  then the byte-exact test (tests/set_map_tex_trans_test.cpp) is the only
//  consumer; it supplies the fixtures.

#pragma once

#include <cstddef>
#include <cstdint>

namespace dgf {

namespace set_map_tex_trans_detail {

// The MapTexTransData table: 10 slots of 0xc bytes (the original layout; the
// terminator &menuinfo sits at base + 0x78). The port walks it by BYTE offset
// exactly as the disassembly does (the +0xc stride and the one-word stores).
constexpr uint32_t kSlotCount = 10;
constexpr uint32_t kSlotStride = 0xc;
constexpr uint32_t kTableBytes = kSlotCount * kSlotStride;  // 0x78

// 0x6dc9e8: the MapTexTransData slot table (0x78 bytes).
inline uint8_t* p_mapTexTransData = nullptr;
inline void bindMapTexTransData(uint8_t* p) { p_mapTexTransData = p; }

// 0x6f0568: the _SectionTextureDatHead pointer word (holds the head BY
// VALUE; the original re-reads it every re-arm iteration).
inline void** p_sectionTextureDatHead = nullptr;
inline void bindSectionTextureDatHead(void** slot) {
    p_sectionTextureDatHead = slot;
}

// cancelTxmTrans @ 0x214470: (void* transManagerWordAddr).
using CancelTxmTransFn = void (*)(void* transManagerWordAddr);
inline CancelTxmTransFn s_cancelTxmTrans = nullptr;
inline void bindCancelTxmTrans(CancelTxmTransFn f) { s_cancelTxmTrans = f; }

// GetStageTransTexNum @ 0x1a0f48: () -> int32 (SIGNED gate: <= 0 skips).
using GetStageTransTexNumFn = int32_t (*)();
inline GetStageTransTexNumFn s_getStageTransTexNum = nullptr;
inline void bindGetStageTransTexNum(GetStageTransTexNumFn f) {
    s_getStageTransTexNum = f;
}

// entryTxmTransDAT @ 0x21436c: (void* sectionTextureDatHead, int i) -> u32
// (the word stored into slot i's first word).
using EntryTxmTransDatFn = uint32_t (*)(void* sectionTextureDatHead, int i);
inline EntryTxmTransDatFn s_entryTxmTransDat = nullptr;
inline void bindEntryTxmTransDat(EntryTxmTransDatFn f) {
    s_entryTxmTransDat = f;
}

}  // namespace set_map_tex_trans_detail

// ── SetMapTexTrans (0x1ef30d) — the byte-exact port ────────────────────────
// No parameters (the stub is `SetMapTexTrans()`). The original reads only
// process-globals, so the impl takes no GameState*.
inline void impl_SetMapTexTrans() {
    namespace st = set_map_tex_trans_detail;

    // Hardening: an unbound table returns (the original's table is static
    // BSS and always present).
    if (!st::p_mapTexTransData) return;

    // ── CLEAR pass: 10 × 12-byte slots, cancelTxmTrans(&slot.w0) ──────────
    // 001ef31e/20/22: do { r0 = p; p += 0xc; cancelTxmTrans(r0); } while
    // (p != base + 0x78). The address passed is the PRE-increment value:
    // base + 0x0, base + 0xc, ..., base + 0x6c (exactly 10 slots; the
    // sentinel at base + 0x78 is &menuinfo — compared, never called on).
    for (uint32_t off = 0; off < st::kTableBytes; off += st::kSlotStride) {
        if (st::s_cancelTxmTrans)
            st::s_cancelTxmTrans(st::p_mapTexTransData + off);
    }

    // ── RE-ARM pass: gated on the SIGNED count ────────────────────────────
    // 001ef32a: bl GetStageTransTexNum — count (001ef32e/32: subs #0; ble →
    // count <= 0 skips; a NEGATIVE count skips too).
    const int32_t count =
        st::s_getStageTransTexNum ? st::s_getStageTransTexNum() : 0;
    if (count > 0) {
        for (int32_t i = 0; i < count; ++i) {
            // 001ef342: ldr r0,[r7] — _SectionTextureDatHead RE-READ every
            // pass (the ldr is inside the loop).
            void* head = st::p_sectionTextureDatHead
                             ? *st::p_sectionTextureDatHead
                             : nullptr;
            // 001ef340/344/346: r1 = i_old; i++; u32 =
            // entryTxmTransDAT(head, i_old).
            const uint32_t u =
                st::s_entryTxmTransDat ? st::s_entryTxmTransDat(head, i) : 0;
            // 001ef34c: str r0,[r6,r5] — ONE 32-bit word into slot i
            // (base + i*0xc); the slot's other 8 bytes are untouched.
            *reinterpret_cast<uint32_t*>(
                st::p_mapTexTransData + static_cast<uint32_t>(i) *
                                            st::kSlotStride) = u;
        }
    }
    // (no flush, no other epilogue — the original pops here)
}

}  // namespace dgf
