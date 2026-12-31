// src/graphics/clear_framebuffer.h — the byte-exact port of
// clearFrameBufferRGB24 (0x1c2121), the RGB24 framebuffer fill: it allocates a
// 0xa000-byte aligned scratch buffer, tiles its first 0x7800 bytes with the
// repeating (R,G,B) 3-byte pattern (10240 RGB24 pixels), then frees the buffer
// and returns void.
//
// Source of truth: Ghidra program `dgf` — clearFrameBufferRGB24 @ 0x1c2120
// (Thumb entry 0x1c2121, 78 instructions, body 0x1c2120..0x1c2234). The adjacent
// `clearFrameBuffer` @ 0x1c211c is a 1-instruction `bx lr` stub (no body);
// clearFrameBufferRGB24 is the real implementation. Raw disassembly (GROUND
// TRUTH) verified instruction-by-instruction against the raw bytes:
//
//   001c2120: push {r4,r5,r6,lr}
//   001c2122: mov r5, r2            r5 = param_3
//   001c2124: sub sp, #0x30         48-byte stack scratch (the pattern block)
//   001c2126: mov r4, r0            r4 = param_1
//   001c2128: mov r6, r1            r6 = param_2
//   001c212a: movs r2, #0x10        ┐
//   001c212c: movs r1, #0x0         │
//   001c212e: mov.w r0, #0xa000     │ XmallocAlign(0xa000, (char*)0, 0x10)
//   001c2132: bl 0x001ad2d8         ┘ XmallocAlign — r0 = buffer
//   001c2136: uxtb r4, r4           A = param_1 & 0xff
//   001c2138: uxtb r2, r5           C = param_3 & 0xff
//   001c213a: uxtb r1, r6           B = param_2 & 0xff
//   001c213c..001c2210: (48 strb.w, one per byte of the scratch)
//     the scratch sp+0x00..sp+0x2f is the repeating (A,B,C) pattern:
//       sp+(3k+0) = A   sp+(3k+1) = B   sp+(3k+2) = C   for k = 0..15
//     (every offset is written exactly once; verified against the raw bytes —
//      e.g. 0x1c213c strb r4,[sp,#0x21] … 0x1c220e strb r4,[sp,#0x0f])
//   001c21b2: vldr.64 d20, [sp,#0x20]  ┐
//   001c21b6: vldr.64 d21, [sp,#0x28]  │ load the three 16-byte quarters of
//   001c21ca: vldr.64 d18, [sp,#0x10]  │ the scratch into the NEON regs
//   001c21ce: vldr.64 d19, [sp,#0x18]  │
//   001c2212: vld1.64 {d16,d17},[sp:64]┘  d16d17=scratch[0x00..0x0f],
//                                         d18d19=scratch[0x10..0x1f],
//                                         d20d21=scratch[0x20..0x2f]
//   001c2216: mov r2, r3            ┐
//   001c2218: add.w r1, r3, #0x20   │ the fill loop (640 iterations):
//   001c221c: adds r3, #0x30        │   write the 48-byte block at r3
//   001c221e: cmp r3, r5            │   (6 consecutive qwords, the (A,B,C)
//   001c2220: vst1.8 {d16,d17},[r2] │    pattern tiled), then r3 += 0x30,
//   001c2224: vst1.8 {d18,d19},[r2] │    stop when r3 == r0 + 0x7800.
//   001c2228: vst1.8 {d20,d21},[r1] ┘  (verified via P-code: 6 8-byte STOREs
//                                       at r3+0x00,+0x08,+0x10,+0x18,+0x20,
//                                       +0x28 — the full block, each qword once)
//   001c222c: bne 0x001c2216
//   001c222e: add sp, #0x30
//   001c2230: pop.w {r4,r5,r6,lr}
//   001c2234: b.w 0x001ad35c        Xfree(r0 = buffer)  (TAIL CALL, returns void)
//
// Decompiler output (matches the disassembly: alloc -> fill -> free -> void):
//
//   void clearFrameBufferRGB24(int p1, int p2, int p3)
//   {
//     void* buf = XmallocAlign(0xa000, (char*)0, 0x10);
//     uint8_t A = p1 & 0xff, B = p2 & 0xff, C = p3 & 0xff;
//     for (uint8_t* end = buf + 0x7800; buf != end; buf += 48)
//       for (int i = 0; i < 48; i++) buf[i] = (i%3==0)?A : (i%3==1)?B : C;
//     Xfree(buf);
//   }
//
// ── The fill pattern (the byte-exact contract) ──────────────────────────────
//   * Allocation: XmallocAlign(0xa000, (char*)0, 0x10) — 0xa000 (40960) bytes,
//     16-byte (0x10) aligned. The 2nd arg (a char* tag slot) is 0, the 3rd (the
//     alignment) is 0x10.
//   * The fill covers EXACTLY [0, 0x7800) = 30720 bytes = 10240 RGB24 pixels,
//     as 640 iterations of a 48-byte (16-pixel) NEON block. Bytes [0x7800,
//     0xa000) of the allocation are NEVER written (left as the allocator's
//     residue) — the loop bound is 0x7800, not 0xa000.
//   * Within the covered range, byte i = {A,B,C}[i mod 3], i.e. the interleaved
//     RGB24 pattern  A=param_1, B=param_2, C=param_3  repeated per pixel.
//   * Free: Xfree(buffer) — a TAIL CALL (b.w 0x1ad35c); the function returns
//     void (the buffer is NOT returned to the caller).
//
// ── Callee side-effects (verified against their disassembly) ────────────────
//   XmallocAlign @ 0x1ad2d9:  void* XmallocAlign(unsigned n, char*, int align)
//                          — AL-heap aligned alloc (native_ports.h:2962 →
//                          std::malloc(n)). Returns the buffer pointer in r0.
//   Xfree @ 0x1ad35c:  void Xfree(void* p) { (*ALHeapBaseImp::FreeFunc)(p); }
//                          — the plain AL-heap free.
// clearFrameBufferRGB24's OWN observable work is therefore exactly: the
// XmallocAlign(0xa000,0,0x10) call, the fill of [0,0x7800) with the (A,B,C)
// pattern, and the Xfree(buffer) tail call — in this order, returning void.
//
// ── Porting conventions (matching map_free.h / map_init.h) ───────────────────
//  * The original is a 32-bit ARM binary; the 32-bit addresses above are the
//    audit trail. What is preserved byte-exactly is the BEHAVIOUR (control flow
//    + the exact sequence of operations and their arguments). There are no float
//    ops here (the fill is integer/NEON byte stores), and no process-globals are
//    touched — the buffer is a local allocation.
//  * The two heap calls are SEAMS: bindable function pointers (the map_free.h
//    pattern). The host binds them to the real native_ports.h XmallocAlign /
//    Xfree; the byte-exact test (tests/clear_framebuffer_test.cpp) binds
//    recording fixtures. An unbound seam is skipped (the original always calls;
//    the bindings are the port's wiring); a null allocation also skips the fill
//    and free (host-safety — the original would fault on a null, the port does
//    not).
//  * The NEON 48-byte block is reproduced as a byte fill over the identical
//    range: the block content is the uniform (A,B,C) pattern, so a byte loop is
//    behaviour-identical and the buffer content (what the test locks) is exact.
//
// ── UNBOUND in the host (not wired yet) ──────────────────────────────────────
//  native_ports.h:7010 keeps the no-op clearFrameBufferRGB24() stub; the
//  integration replaces it with a forwarder to impl_clearFrameBufferRGB24 and
//  binds the two seams to the real native_ports.h XmallocAlign / Xfree. Until
//  then this header is exercised only by the byte-exact test.

#pragma once

#include <cstddef>
#include <cstdint>

namespace dgf {

namespace clearframebuffer_detail {

// ── Function seams (original addresses, exact call shapes) ──────────────────
// 0x1ad2d9 XmallocAlign(unsigned n, char* tag, int align)
using XmallocAlignFn = void* (*)(unsigned int, char*, int);
inline XmallocAlignFn s_xmallocAlign = nullptr;
inline void bindXmallocAlign(XmallocAlignFn f) { s_xmallocAlign = f; }

// 0x1ad35c Xfree(void* p)
using XfreeFn = void (*)(void*);
inline XfreeFn s_xfree = nullptr;
inline void bindXfree(XfreeFn f) { s_xfree = f; }

}  // namespace clearframebuffer_detail

// ── clearFrameBufferRGB24 (0x1c2121) — the byte-exact port ──────────────────
// Three int params (R,G,B); returns void. The operations in the ORIGINAL's
// address order: XmallocAlign(0xa000,0,0x10) -> fill [0,0x7800) with the
// (A,B,C) pattern -> Xfree(buffer).
inline void impl_clearFrameBufferRGB24(int p1, int p2, int p3) {
    namespace cfb = clearframebuffer_detail;

    // 0x1c2136 uxtb r4,r0 / 0x1c213a uxtb r1,r6 / 0x1c2138 uxtb r2,r5:
    // mask the three params to bytes: A = R (param_1), B = G (param_2),
    // C = B (param_3).
    const uint8_t A = static_cast<uint8_t>(p1);
    const uint8_t B = static_cast<uint8_t>(p2);
    const uint8_t C = static_cast<uint8_t>(p3);

    // 0x1c212a movs r2,#0x10 / 0x1c212c movs r1,#0 / 0x1c212e mov.w r0,#0xa000
    // 0x1c2132 bl XmallocAlign — XmallocAlign(0xa000, (char*)0, 0x10).
    void* buf = cfb::s_xmallocAlign ? cfb::s_xmallocAlign(0xa000u, (char*)0, 0x10)
                                    : nullptr;

    // 0x1c2140 mov r3,r0 / 0x1c2146 add.w r5,r0,#0x7800 / loop 0x1c2216..0x1c222c:
    // 640 iterations (0x7800 / 0x30), each a 48-byte (16 RGB24-pixel) block of
    // the repeating (A,B,C) pattern, over [0, 0x7800) = 10240 pixels. The NEON
    // block tiles as 6 consecutive qwords; a byte fill over the same range is
    // behaviour-identical (the pattern is uniform, period 3 | 48).
    if (buf) {
        auto* dst = static_cast<uint8_t*>(buf);
        for (auto* end = dst + 0x7800; dst != end; dst += 48) {
            for (int i = 0; i < 48; ++i)
                dst[i] = (i % 3 == 0) ? A : (i % 3 == 1) ? B : C;
        }
    }

    // 0x1c2234 b.w Xfree — TAIL CALL Xfree(buffer); the function returns void.
    if (cfb::s_xfree && buf) cfb::s_xfree(buf);
}

}  // namespace dgf
