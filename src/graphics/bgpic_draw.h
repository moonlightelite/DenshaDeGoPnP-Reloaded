// src/graphics/bgpic_draw.h — the byte-exact port of __draw_1 (0x1aa199) and
// __draw_0 (0x1aa289): the BgPic (menu backdrops) per-frame color-fade driver.
//
// Source of truth: Ghidra program `dgf` — __draw_1 @ 0x1aa198 (ARM, 72
// instructions, body to 0x1aa27d) and __draw_0 @ 0x1aa288 (ARM, 72
// instructions, body to 0x1aa36c). The two bodies are IDENTICAL instruction
// by instruction (verified side-by-side; they differ only by address), so
// they share one impl.
//
// ── The global color state (0x6ce1c0..0x6ce1df) ────────────────────────────
// Two 16-byte blocks (Ghidra symbols `tgt_col` @ 0x6ce1c0 and `col` @
// 0x6ce1d0). The decompiler's names are misleading about direction — the
// disassembly fixes it:
//
//   0x6ce1c0  tgt_col : DESTINATION color. Words 0/1/2 = R,G,B. Written by
//                       com_setBgPicRGB (0x1aa719: `tgt_col._0_4_ = r;
//                       tgt_col._4_4_ = g; DAT_006ce1c8 = b;`). Word 3
//                       (0x6ce1cc) is never touched by this function.
//                       The port already mirrors words 0..2 as
//                       bgstate::g_tgtCol (render/bg_renderer.h:477); the
//                       host binds that mirror through p_tgtCol.
//   0x6ce1d0  col     : the ANIMATED fade value. Words 0/1/2 = R,G,B; __draw
//                       advances them toward the destination block every
//                       call (str r2,[r3,#0x18] + vstr.64 d16,[r3,#0x10]).
//                       Word 3 (0x6ce1dc) is not touched by __draw (the
//                       sibling ports __in_*/__out_* do write the block).
//
// Each call:  fade[i] += trunc((dst[i] - fade[i]) / 5)   for i in R,G,B —
// a 1/5-approach lerp with a SNAP-TO-DST when the step rounds to 0, so the
// fade lands exactly on the destination (no infinite drift).
//
// ── The step (per component; NEON for R,G, scalar for B) ───────────────────
//   delta   = dst - fade                        vsub.i32 d20,d18,d19 / subs
//   product = (int64)delta * 0x66666667         vmull.s32 q8,d20,d16 / smull
//   step    = (int32)(product >> 33) - (delta>>31)
//           // NEON: vtrn.32 (hi32s -> d17) + vshr.s32 #1 (== P>>33, sign-
//           //        extended) + vsub with the d20>>31 sign vector.
//           // B:     asrs r5,r5,#0x1f (sign) + rsb r5,r5,r6,asr#1 where r6
//           //        is the product hi32 (== P>>33 sign-extended).
//   fade    = (step != 0) ? fade + step : dst   vadd + vceq + vbsl (the
//           //        vbsl selects the DST lane when step == 0); B: add +
//           //        cmp + it ne / mov.ne (r2 keeps the dst B when step==0)
// 0x66666667 is the literal-pool constant (vldr.64 d16,[pc,#0xd0] — the
// 8 bytes at each function's tail: 0x66666667_66666667; B reuses the scalar
// movw/movt 0x66666667). The formula equals trunc(delta/5) for every int32
// delta (the test locks a table).
//
// ── The color pack + the bgpic stores ──────────────────────────────────────
//   color = (B << 16) | (G << 8) | R           lsl.w r12,r2,#0x10; orr.w
//                                               r2,r12,r2,lsl#8; orrs r2,r3 —
//         UNMASKED 32-bit wrap (the original does not &0xff each component;
//         identical to the masked 24-bit pack for values in 0..255).
// For each of the 4 slots (bgpic + 0x30, +0x38, +0x40, +0x48):
//   slot = (slot & 0xff000000) | color         and #0xff000000 + orr (the top
//                                               byte is the per-slot alpha)
//   slot+4 = slot+4                            the +4 word of each strd pair
//                                               is loaded and stored back
//                                               unchanged (orr with 0 — no
//                                               observable effect; the
//                                               port documents it, not re-
//                                               writes it)
// Store order (strds): 0x30, 0x38, 0x40, 0x48. The original loads all four
// pairs first (ldrds); the words are disjoint, so per-word read-modify-write
// is observationally identical.
//
// ── The first-time init (md +0xc == 0) ─────────────────────────────────────
//   bl _checkbgpic_used (0x1a9625 — body `movs r0,#0xc; bx lr`, the
//   CONSTANT 0xc; the ported checkBgPicUsed() in native_ports.h is the
//   byte-exact callee)
//   lr = *(md + 0x30)
//   if (used == 1) *(uint*)(bgpic + 0xc) &= ~0x8000   ittt eq / bic.eq
//   *(md + 0xc) = 1
//   b <main body>   — the fade + stores RUN on the first call too.
//
// ── Decode facts ───────────────────────────────────────────────────────────
//  * __draw_0 vs __draw_1: 72 instructions each, identical opcode sequence
//    (verified line-by-line against both disassemblies); only the literal-
//    pool / branch addresses differ. One shared impl.
//  * The destination block is read as words 0..2 only (vld1.64 loads 8
//    bytes, ldr r2,[r3,#0x8] the B word); the fade block words 0..2 are
//    read and written, word 3 never.
//  * No null checks in the original (a null md/bgpic faults); the port
//    guards both, matching the sibling __in_*/__out_* port convention
//    (crash-input divergence only).
//
// ── Process-globals (seams) ────────────────────────────────────────────────
//  * _checkbgpic_used: bindable function pointer (s_checkBgPicUsed). The
//    host binds it to the byte-exact checkBgPicUsed() (native_ports.h);
//    the test binds recording fixtures. Unbound -> the original's verified
//    constant (0xc) is replayed, which is the live behavior.
//  * tgt_col (0x6ce1c0): bindable slot pointer (p_tgtCol) bound by the
//    host to the bgstate::g_tgtCol mirror; unbound -> zero (the original's
//    BSS startup value).
//  * col (0x6ce1d0): the port OWNS this state — the file-static inline
//    g_bgpicFadeCol (zero-init, like the original BSS). The future
//    byte-exact __in_*/__out_* ports include this header and share it.
//
// ── WIRING ─────────────────────────────────────────────────────────────
//  dgf::__draw_1(void*) / dgf::__draw_0(void*) in native_ports.h:6743-6744
//  are forwarders to impl___draw. The seams are bound at integration
//  (checkBgPicUsed from native_ports.h, bgstate::g_tgtCol from
//  render/bg_renderer.h). Until then the byte-exact test
//  (tests/bgpic_draw_test.cpp) is the only consumer; it supplies recording
//  fixtures for every seam.
#pragma once

#include <cstdint>

namespace dgf {

namespace bgpicdraw_detail {

// _checkbgpic_used (0x1a9625) — the original body is `movs r0, #0xc; bx lr`
// (the constant 0xc). native_ports.h checkBgPicUsed() is the byte-exact port
// of that callee; the host binds it here. Unbound -> replay the constant.
using CheckBgPicUsedFn = int (*)();
inline CheckBgPicUsedFn s_checkBgPicUsed = nullptr;
inline void bindCheckBgPicUsed(CheckBgPicUsedFn f) { s_checkBgPicUsed = f; }

// 0x6ce1c0 tgt_col (16 bytes) — the destination RGB block. The port mirrors
// words 0..2 as bgstate::g_tgtCol (render/bg_renderer.h); the host binds
// that mirror here. Unbound -> zero (original BSS startup).
inline int32_t* p_tgtCol = nullptr;
inline void bindTgtCol(int32_t* p) { p_tgtCol = p; }

// 0x6ce1d0 col (16 bytes) — the animated fade value (R,G,B). Words 0..2 are
// what __draw reads/writes; word 3 keeps the block's 16-byte allocation for
// the sibling __in_*/__out_* ports. Zero-init == the original BSS.
inline int32_t g_bgpicFadeCol[4] = {};

// The per-component step: (int32)((int64)delta * 0x66666667 >> 33) -
// (delta >> 31) — the NEON lane chain and the B scalar chain are the same
// formula. Equals trunc(delta / 5) for every int32 delta.
inline int32_t fadeStep(int32_t delta) {
    const int64_t product = static_cast<int64_t>(delta) * 0x66666667LL;
    return static_cast<int32_t>(product >> 33) - (delta >> 31);
}

}  // namespace bgpicdraw_detail

// ── __draw_1 (0x1aa199) / __draw_0 (0x1aa289) — the byte-exact port ────────
// param_1 is the _mdstat: +0xc = first-time init flag (int32), +0x30 = the
// bgpic record pointer (int32). Signature matches the native_ports.h stubs
// (void*) so both forwarders call impl___draw as-is. The operations below
// are in the ORIGINAL's address order.
inline void impl___draw(void* param_1) {
    namespace d = bgpicdraw_detail;

    int32_t* md = static_cast<int32_t*>(param_1);
    if (!md) return;  // guard (the original faults; sibling-port convention)

    // 001aa1a4/001aa264: lr = *(md + 0x30) — the bgpic record.
    const uint32_t bgpicTok =
        reinterpret_cast<const uint32_t*>(md + 0x30 / 4)[0];
    uint32_t* bgpic =
        reinterpret_cast<uint32_t*>(static_cast<uintptr_t>(bgpicTok));

    // 001aa19e/a0: if (md[+0xc] == 0) — the first-time init.
    if (md[0xc / 4] == 0) {
        // 001aa260: bl _checkbgpic_used (constant 0xc in the original).
        const int used = d::s_checkBgPicUsed ? d::s_checkBgPicUsed() : 0xc;
        // 001aa268/6c/70/74: ittt eq — if (used == 1) bgpic[+0xc] &= ~0x8000
        if (used == 1 && bgpic) {
            bgpic[0xc / 4] &= 0xffff7fffu;
        }
        // 001aa278/7a: str r3, [r4, #0xc] — md[+0xc] = 1.
        md[0xc / 4] = 1;
        // 001aa27c: b <main body> — the fade + stores run this call too.
    }
    if (!bgpic) return;  // guard (the original faults; sibling-port convention)

    // 001aa1a8: r3 = 0x6ce1c0 (the two 16-byte color blocks).
    // 001aa1b0: d16 = 0x66666667_66666667 (literal pool).
    // 001aa1b8: d19 = fade[0..1]; 001aa1c0: d18 = dst[0..1];
    // 001aa1c4: r4 = fade[2]; 001aa1c6: r2 = dst[2].
    const int32_t dst[3] = {
        d::p_tgtCol ? d::p_tgtCol[0] : 0,
        d::p_tgtCol ? d::p_tgtCol[1] : 0,
        d::p_tgtCol ? d::p_tgtCol[2] : 0,
    };
    int32_t fade[3] = {
        d::g_bgpicFadeCol[0], d::g_bgpicFadeCol[1], d::g_bgpicFadeCol[2]
    };

    // The per-component advance (vsub -> vmull -> vtrn -> vshr -> vsub for
    // R,G; subs -> smull -> asrs -> rsb for B — one formula, see the header):
    // fade[i] = (step != 0) ? fade[i] + step : dst[i].
    for (int i = 0; i < 3; ++i) {
        const int32_t step = d::fadeStep(dst[i] - fade[i]);
        fade[i] = (step != 0) ? (fade[i] + step) : dst[i];
    }
    // 001aa21e: str r2, [r3, #0x18] (fade B); 001aa228: vstr.64 d16, [r3,
    // #0x10] (fade R,G). Word 3 (0x6ce1dc) is untouched.
    d::g_bgpicFadeCol[0] = fade[0];
    d::g_bgpicFadeCol[1] = fade[1];
    d::g_bgpicFadeCol[2] = fade[2];

    // 001aa214/22c/22e/230/234: color = (B << 16) | (G << 8) | R — the
    // UNMASKED lsl/orr chain (32-bit wrap).
    const uint32_t color =
        (static_cast<uint32_t>(fade[2]) << 0x10) |
        (static_cast<uint32_t>(fade[1]) << 8) |
        static_cast<uint32_t>(fade[0]);

    // 001aa24c..258: strds at +0x30, +0x38, +0x40, +0x48 — keep the top byte
    // (alpha), pack the 24-bit color; each pair's +4 word passes through
    // unchanged (orr with 0 — no observable effect, documented not written).
    for (int i = 0; i < 4; ++i) {
        uint32_t* w = bgpic + 0x30 / 4 + i * 2;
        *w = (*w & 0xff000000u) | color;
    }
}

// Per-frame advance of the backdrop fade. The original calls __draw_1 from the
// bgpic node's draw callback once per frame (xrefs: only com_initBgPic stores
// its address); the fade part above moves the colour block toward the target
// by a fifth of the difference each frame. Without this the photograph tint
// never leaves zero.
inline void bgpicFadeTick() {
    namespace d = bgpicdraw_detail;
    const int32_t dst[3] = {
        d::p_tgtCol ? d::p_tgtCol[0] : 0,
        d::p_tgtCol ? d::p_tgtCol[1] : 0,
        d::p_tgtCol ? d::p_tgtCol[2] : 0,
    };
    for (int i = 0; i < 3; ++i) {
        const int32_t step = d::fadeStep(dst[i] - d::g_bgpicFadeCol[i]);
        d::g_bgpicFadeCol[i] = (step != 0) ? (d::g_bgpicFadeCol[i] + step) : dst[i];
    }
}

// The photograph draw colour: the fade value as the original's uniform, 2*col/255
// (target 0x4c,0x50,0x38 gives the TopMenu's measured 0.596, 0.627, 0.439).
inline void bgpicFadeTint(float rgb[3]) {
    for (int i = 0; i < 3; ++i)
        rgb[i] = 2.0f * static_cast<float>(bgpicdraw_detail::g_bgpicFadeCol[i]) / 255.0f;
}

}  // namespace dgf
