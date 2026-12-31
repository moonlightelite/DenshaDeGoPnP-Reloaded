// src/graphics/free_kanjiman.h — the byte-exact port of freeKanjiman
// (Ghidra: cancelKanji), the kanjiman glyph-slot release. It is the inverse
// of the entryKanji slot allocation: it clears the slot's 0xffff empty
// sentinel back, zeroes the slot's +0xc word, and — only for temp-word slots
// (the packed code at +0xa with its 0x8000 bit CLEAR) — recovers the raw
// index (code & 0xbfff), re-stores it, and frees the matching
// tempwordChk[] byte. The caller's handle slot (*p) is then nulled.
//
// Source of truth: Ghidra program `dgf` — freeKanjiman @ 0x1e209d (Thumb
// label; the disassembly lists the entry at 0x1e209c, 22 instructions, body
// to 0x1e20d2). Raw disassembly (GROUND TRUTH) verified
// instruction-by-instruction:
//
// 001e209c: cbz r0, 0x001e20d0     │ if (p == null) return
// 001e209e: ldr r3, [r0,#0x0]      │ r3 = *p (the _kanjiman slot)
// 001e20a0: cbz r3, 0x001e20d0     │ if (*p == null) return
// 001e20a2: push {r4,r5}
// 001e20a4: movw r2, #0xffff       │ r2 = 0xffff
// 001e20a8: ldrh r5, [r3,#0xa]     │ r5 = (u16)(node+0x0a)  (packed code)
// 001e20aa: movs r4, #0x0          │ r4 = 0
// 001e20ac: strh r2, [r3,#0x6]     │ node+0x06 = 0xffff (u16)  (empty sentinel)
// 001e20ae: lsls r1, r5, #0x10     │ r1 = code << 16 (flags: N iff code >= 0x8000)
// 001e20b0: str r4, [r3,#0xc]      │ node+0x0c = 0 (u32)
// 001e20b2: bmi 0x001e20ca         │ code >= 0x8000 (permanent/kana) -> skip free
// 001e20b4: sub.w r2, r2, #0x4000  │ r2 = 0xffff - 0x4000 = 0xbfff
// 001e20b8: movw r1, #0x6548       ┐
// 001e20bc: ands r2, r5            │ r2 = 0xbfff & code (raw index)
// 001e20be: movt r1, #0x6d         │ r1 = 0x6d6548 (kanjiSys base)
// 001e20c2: add r1, r2             │ r1 = kanjiSys + idx
// 001e20c4: strh r2, [r3,#0xa]     │ node+0x0a = idx (u16)
// 001e20c6: strb.w r4, [r1,#0x90]  │ tempwordChk[idx] = 0 (byte)
//                                  │   (= 0x6d6548 + idx + 0x90 = 0x6d65d8 + idx)
// 001e20ca: pop {r4,r5}
// 001e20cc: movs r3, #0x0          │
// 001e20ce: str r3, [r0,#0x0]      │ *p = 0
// 001e20d0: bx lr
//
// Decompiler output (control flow identical to the disassembly above):
//
//   void cancelKanji(_kanjiman **p)
//   {
//     if (p && (node = *p)) {
//       (u16)(node + 6)  = 0xffff;
//       (u32)(node + 0xc) = 0;
//       if (code = (u16)(node + 10), code < 0x8000) {   // (code << 16) not N
//         idx = code & 0xbfff;
//         (u16)(node + 10) = idx;
//         tempwordChk[idx] = 0;
//       }
//       *p = 0;
//     }
//   }
//
// ── Process-global layout (32-bit ARM, verified) ────────────────────────────
//   The packed code at node+0x0a (set by entryKanji, see BLOCK_J_RENDERING.md
//   §J13): bit 0x8000 = permanent/kana glyph (no temp-slot bookkeeping, the
//   release path skips the tempwordChk free); the remaining 12 bits (mask
//   0xbfff) = the temp-word index into tempwordChk.
//   0x6d6548 +0x00  kanjiSys struct base (the same block as
//                   permanentword_txm; see init_kanji.h)
//   0x6d65d8 +0x90  tempwordChk[]   bytes — 0xd2 bytes (210), zeroed by
//                   initKanji, cleared one byte per released temp slot
//
// ── Callee side-effects ─────────────────────────────────────────────────────
//   None. freeKanjiman is pure pointer arithmetic + the global store above.
//
// ── Porting conventions (matching auto_run_init.h / free_car_event_tbl.h) ──
//  * 32-bit ARM -> C++: what is preserved byte-exactly is the BEHAVIOUR
//    (control flow + the exact sequence of operations and their arguments).
//  * The single process-global (the tempwordChk byte, addressed in the
//    original as kanjiSys base 0x6d6548 + idx + 0x90) is a SEAM: a
//    file-static inline slot pointer the host binds to the real mirror and
//    the byte-exact test binds to a fixture. An unbound seam is skipped.
//  * The node is reached THROUGH the argument (node = *p); a null p or a
//    null node yields an early return, exactly as the original's two cbz's.
//
// ── UNBOUND in the host (not live setup) ────────────────────────────────────
//  The stub dgf::freeKanjiman(void*) in native_ports.h:3286 is replaced by a
//  forwarder to impl_freeKanjiman at integration; p_kanjiSys is bound there
//  to the session's 0x6d6548 kanjiSys mirror (the +0x90 byte is
//  tempwordChk[idx]). Until then the byte-exact test
//  (tests/free_kanjiman_test.cpp) is the only consumer; it supplies a
//  fixture for every seam.
#pragma once

#include <cstdint>

namespace dgf {

namespace free_kanjiman_detail {

// ── Global-data seams (bindable slot pointers; 32-bit addresses in comments) ─
inline uint8_t* p_kanjiSys = nullptr;  // 0x6d6548 (the tempwordChk byte is
                                       // 0x6d6548 + idx + 0x90 = 0x6d65d8+idx)

}  // namespace free_kanjiman_detail

// ── freeKanjiman (0x1e209d) — the byte-exact port ───────────────────────────
// The argument is the caller's handle slot: p points at a stored _kanjiman*
// (the native_ports.h stub types it void*). The original's two cbz guards map
// to the null checks below.
inline void impl_freeKanjiman(void* p) {
    namespace fk = free_kanjiman_detail;

    // 001e209c: cbz r0 -> return
    if (p == nullptr) return;

    // 001e209e: ldr r3,[r0,#0] — node = *p
    uint8_t* node = *static_cast<uint8_t**>(p);

    // 001e20a0: cbz r3 -> return
    if (node == nullptr) return;

    // 001e20ac: strh r2,[r3,#0x6] — node+0x06 = 0xffff (the empty sentinel)
    *reinterpret_cast<uint16_t*>(node + 0x06) = 0xffff;

    // 001e20a8: ldrh r5,[r3,#0xa] — the packed code (read before the store
    // below; the original loads it at 0x1e20a8, before strh 0xffff)
    const uint16_t code = *reinterpret_cast<const uint16_t*>(node + 0x0a);

    // 001e20b0: str r4,[r3,#0xc] — node+0x0c = 0
    *reinterpret_cast<uint32_t*>(node + 0x0c) = 0;

    // 001e20ae/001e20b2: lsls r1,code,#16; bmi -> skip
    // (code << 16) is negative iff code >= 0x8000 (permanent/kana).
    if (code < 0x8000) {
        // 001e20b4/001e20bc: r2 = 0xffff - 0x4000; r2 &= code — idx = code & 0xbfff
        const uint16_t idx = static_cast<uint16_t>(code & 0xbfff);

        // 001e20c4: strh r2,[r3,#0xa] — node+0x0a = idx
        *reinterpret_cast<uint16_t*>(node + 0x0a) = idx;

        // 001e20b8/0x1e20c2/0x1e20c6: strb 0,[0x6d6548 + idx + 0x90]
        // tempwordChk[idx] = 0
        if (fk::p_kanjiSys) {
            fk::p_kanjiSys[static_cast<uint32_t>(idx) + 0x90] = 0;
        }
    }

    // 001e20ce: str r3,[r0,#0] — *p = 0
    *static_cast<uint8_t**>(p) = nullptr;
}

}  // namespace dgf
