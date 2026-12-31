// src/graphics/init_start_demo_fade.h — the byte-exact port of
// initStartDemoFade (0x1e43d5), the one-time start-of-demo fade setup: it
// stamps the 13-word global `polyv` box-vertex block @ 0x5c8c90 (the
// _regpoly describing the fade box: the 0x80010101 flag word, the 0x1a /
// -75 / 0x2a2 / 0x1df corner/size words, both halves), zero/0x80/0x1a into
// the fade state (fadeMode / fadeCol / fadeDist), and finally calls
// entryFastBox(0, &polyv) — storing the returned box object into fadePm.
//
// Source of truth: Ghidra program `dgf` — initStartDemoFade @ 0x1e43d5
// (Thumb; the disassembly lists the entry at 0x1e43d4, 29 instructions,
// body to 0x1e442c). Raw disassembly (GROUND TRUTH) verified
// instruction-by-instruction:
//
//   001e43d4: movw r3, #0x8c90   ┐
//   001e43dc: movt r3, #0x5c     │ r3 = 0x5c8c90 (polyv base)
//   001e43e0: movs r2, #0x0      │ r2 = 0
//   001e43e2: movw r12, #0x101   ┐
//   001e43ee: movt r12, #0x8001  │ r12 = 0x80010101
//   001e43e6: movw r4, #0x67f4   ┐
//   001e43f2: movt r4, #0x6d     │ r4 = 0x6d67f4 (fade state base)
//   001e43ea: mov.w lr, #0x1a    │ lr = 0x1a (26)
//   001e43f6: mvn r7, #0x4a      │ r7 = ~0x4a = 0xffffffb5 (-75)
//   001e43fa: movw r6, #0x2a2    │ r6 = 0x2a2 (674)
//   001e43fe: movw r5, #0x1df    │ r5 = 0x1df (479)
//   001e4402: mov r1, r3         │ r1 = 0x5c8c90 (&polyv, the call arg)
//   001e4404: mov.w r8, #0x80    │ r8 = 0x80 (128)
//   001e4408: mov r0, r2         │ r0 = 0 (the call arg: H_WIN)
//   001e440a: str.w r12, [r3,#0x10]│ polyv+0x10 = 0x80010101  (0x5c8ca0)
//   001e440e: str.w lr, [r3,#0x4]  │ polyv+0x4  = 0x1a        (0x5c8c94)
//   001e4412: stm r4, {r2,r8,lr}   │ stm writes ASCENDING: fadeMode=0
//                                   │ (0x6d67f4), fadeCol=0x80 (0x6d67f8),
//                                   │ fadeDist=0x1a (0x6d67fc)
//   001e4416: str r2, [r3,#0xc]    │ polyv+0xc  = 0            (0x5c8c9c)
//   001e4418: str r2, [r3,#0x18]   │ polyv+0x18 = 0            (0x5c8ca8)
//   001e441a: str r7, [r3,#0x8]    │ polyv+0x8  = 0xffffffb5   (0x5c8c98)
//   001e441c: str r7, [r3,#0x20]   │ polyv+0x20 = 0xffffffb5   (0x5c8cb0)
//   001e441e: str r6, [r3,#0x14]   │ polyv+0x14 = 0x2a2        (0x5c8ca4)
//   001e4420: str r6, [r3,#0x2c]   │ polyv+0x2c = 0x2a2        (0x5c8cbc)
//   001e4422: str r5, [r3,#0x24]   │ polyv+0x24 = 0x1df        (0x5c8cb4)
//   001e4424: str r5, [r3,#0x30]   │ polyv+0x30 = 0x1df        (0x5c8cc0)
//   001e4426: bl 0x001ae870        │ entryFastBox(0, &polyv) -> r0 [seam]
//   001e442a: str r0, [r4,#0xc]    │ fadePm = r0               (0x6d6800)
//   001e442c: pop.w {r4,r5,r6,r7,r8,pc} (RETURN)
//
// Decompiler output (control flow identical to the disassembly above):
//
//   void initStartDemoFade(void)
//   {
//     polyv+0x10 = 0x80010101;
//     polyv+0x4  = 0x1a;
//     fadeMode = 0;  fadeCol = 0x80;  fadeDist = 0x1a;   (the stm)
//     polyv+0xc  = 0;
//     polyv+0x18 = 0;
//     polyv+0x8  = 0xffffffb5;
//     polyv+0x20 = 0xffffffb5;
//     polyv+0x14 = 0x2a2;
//     polyv+0x2c = 0x2a2;
//     polyv+0x24 = 0x1df;
//     polyv+0x30 = 0x1df;
//     fadePm = entryFastBox((H_WIN*)0x0, (_regpoly*)&polyv);
//   }
//
// SYM-CHECK NOTE: the decompiler's `&polyv` argument is the GLOBAL symbol
// `polyv` @ 0x5c8c90 (verified in the symbol table) — the disassembly
// confirms r1 = r3 = 0x5c8c90 at the call site. The 13 stores initialize
// that same global, which is then passed to entryFastBox by address.
//
// ── Process-global layout (32-bit ARM, verified against symbol table) ──────
//   polyv (the _regpoly box) @ 0x5c8c90 — 13 words written here:
//   0x5c8c90 +0x00  (not written by this function)
//   0x5c8c94 +0x04  0x1a
//   0x5c8c98 +0x08  0xffffffb5  (-75)
//   0x5c8c9c +0x0c  0
//   0x5c8ca0 +0x10  0x80010101
//   0x5c8ca4 +0x14  0x2a2  (674)
//   0x5c8ca8 +0x18  0
//   0x5c8cb0 +0x20  0xffffffb5  (-75)
//   0x5c8cb4 +0x24  0x1df  (479)
//   0x5c8cb8 +0x28  (not written by this function)
//   0x5c8cbc +0x2c  0x2a2  (674)
//   0x5c8cc0 +0x30  0x1df  (479)
//   Fade state block @ 0x6d67f4:
//   0x6d67f4 fadeMode  s32 — store 0
//   0x6d67f8 fadeCol   s32 — store 0x80
//   0x6d67fc fadeDist  s32 — store 0x1a
//   0x6d6800 fadePm    ptr — store entryFastBox(0, &polyv)
//
// ── Callee seams (exact call shapes) ───────────────────────────────────────
//   entryFastBox @ 0x1ae870: void*(H_WIN* win, _regpoly* poly) — win = 0,
//     poly = &polyv; returns the fast-box object stored into fadePm.
// initStartDemoFade's OWN observable work is therefore exactly: the 13
// polyv stores, the 3 fade-state stores, the 1 entryFastBox call, and the
// fadePm store (in the disassembly order above).
//
// ── Porting conventions (matching auto_run_init.h / title_cursor_anim.h) ──
//  * The original is a 32-bit ARM binary; the 32-bit addresses above are the
//    audit trail. What is preserved byte-exactly is the BEHAVIOUR (control
//    flow + the exact sequence of operations and their arguments).
//  * entryFastBox is a SEAM — a bindable function pointer. The host binds
//    it to the real native_ports.h target at integration; the byte-exact
//    test binds a recording fixture. An unbound seam stores nullptr into
//    fadePm (the original always calls; the binding is the port's wiring).
//  * polyv and the fade block are SEAMS: file-static inline slot pointers
//    the host binds to the real mirrors and the test binds to fixtures.
//  * Hardening (not in the original, noted per site): a null state slot
//    returns instead of faulting; the original always dereferences.
//
// ── UNBOUND in the host (not live setup) ───────────────────────────────────
// The stub dgf::initStartDemoFade() in native_ports.h:5066 is replaced by a
// forwarder to impl_initStartDemoFade at integration; the seams are bound
// there. Until then the byte-exact test (tests/init_start_demo_fade_test.cpp)
// is the only consumer.
#pragma once

#include <cstdint>
#include <cstddef>
#include "ptr_width.h"

namespace dgf {

namespace init_start_demo_fade_detail {

// ── The global polyv box @ 0x5c8c90 (host 64-bit view) ─────────────────────
struct Polyv {
    int32_t w_0x00;   // orig +0x00 — NOT written by initStartDemoFade
    int32_t w_0x04;   // orig +0x04 — 0x1a
    int32_t w_0x08;   // orig +0x08 — 0xffffffb5
    int32_t w_0x0c;   // orig +0x0c — 0
    int32_t w_0x10;   // orig +0x10 — 0x80010101
    int32_t w_0x14;   // orig +0x14 — 0x2a2
    int32_t w_0x18;   // orig +0x18 — 0
    int32_t w_0x1c;   // orig +0x1c — PADDING, NOT written (initStartDemoFade skips it)
    int32_t w_0x20;   // orig +0x20 — 0xffffffb5
    int32_t w_0x24;   // orig +0x24 — 0x1df
    int32_t w_0x28;   // orig +0x28 — NOT written by initStartDemoFade
    int32_t w_0x2c;   // orig +0x2c — 0x2a2
    int32_t w_0x30;   // orig +0x30 — 0x1df
    // ── Seam payload beyond the 13 words initStartDemoFade writes ──────────
    // entryFastBox (0x1ae870) reads src[13] (+0x34) unconditionally and may
    // read through src[18] (+0x48). The full _regpoly box is 0x4c bytes
    // (19 words); initStartDemoFade leaves these untouched but they must be
    // present so the seam never reads past the struct.
    int32_t w_0x34;   // orig +0x34 — read by entryFastBox (src[13])
    int32_t w_0x38;   // orig +0x38
    int32_t w_0x3c;   // orig +0x3c
    int32_t w_0x40;   // orig +0x40
    int32_t w_0x44;   // orig +0x44
    int32_t w_0x48;   // orig +0x48 — entryFastBox may read through src[18]
};

// Lock the physical layout to the original's offsets — the box is 19 words
// (0x00..0x48) and the entryFastBox seam reads it by raw offset, so any missing
// word silently shifts every later member (this was the +0x1c bug; the
// +0x34..+0x48 seam payload is what keeps the seam in-bounds).
static_assert(offsetof(Polyv, w_0x00) == 0x00, "w_0x00 @0x00");
static_assert(offsetof(Polyv, w_0x04) == 0x04, "w_0x04 @0x04");
static_assert(offsetof(Polyv, w_0x08) == 0x08, "w_0x08 @0x08");
static_assert(offsetof(Polyv, w_0x0c) == 0x0c, "w_0x0c @0x0c");
static_assert(offsetof(Polyv, w_0x10) == 0x10, "w_0x10 @0x10");
static_assert(offsetof(Polyv, w_0x14) == 0x14, "w_0x14 @0x14");
static_assert(offsetof(Polyv, w_0x18) == 0x18, "w_0x18 @0x18");
static_assert(offsetof(Polyv, w_0x1c) == 0x1c, "w_0x1c @0x1c (padding)");
static_assert(offsetof(Polyv, w_0x20) == 0x20, "w_0x20 @0x20");
static_assert(offsetof(Polyv, w_0x24) == 0x24, "w_0x24 @0x24");
static_assert(offsetof(Polyv, w_0x28) == 0x28, "w_0x28 @0x28");
static_assert(offsetof(Polyv, w_0x2c) == 0x2c, "w_0x2c @0x2c");
static_assert(offsetof(Polyv, w_0x30) == 0x30, "w_0x30 @0x30");
static_assert(offsetof(Polyv, w_0x34) == 0x34, "w_0x34 @0x34 (seam payload)");
static_assert(offsetof(Polyv, w_0x38) == 0x38, "w_0x38 @0x38");
static_assert(offsetof(Polyv, w_0x3c) == 0x3c, "w_0x3c @0x3c");
static_assert(offsetof(Polyv, w_0x40) == 0x40, "w_0x40 @0x40");
static_assert(offsetof(Polyv, w_0x44) == 0x44, "w_0x44 @0x44");
static_assert(offsetof(Polyv, w_0x48) == 0x48, "w_0x48 @0x48");
static_assert(sizeof(Polyv) == 0x4c, "Polyv is 19 words (0x00..0x48) = 0x4c bytes");

// ── The fade state block @ 0x6d67f4 (host 64-bit view) ─────────────────────
struct FadeState {
    int32_t fadeMode;   // orig +0x00 (0x6d67f4)
    int32_t fadeCol;    // orig +0x04 (0x6d67f8)
    int32_t fadeDist;   // orig +0x08 (0x6d67fc)
    void*   fadePm;     // orig +0x0c (0x6d6800) — a 32-bit ptr in the original. On
                        // a 64-bit host the pointer's 8-byte alignment pads this to
                        // offset 0x10 (sizeof 0x18). Host-internal: the seam RETURNS
                        // the box pointer and the port stores it here, so nothing
                        // reads fadePm by raw offset — the host layout may differ
                        // from the original's 0x0c.
};
// Host layout (64-bit pointer alignment): fadePm sits at 0x10, NOT the original's
// 0x0c. These assert the HOST layout (so an accidental member reorder is caught).
// The original's 0x0c mirror is documented on the member, not asserted — it cannot
// hold on a 64-bit host without a packed or truncated-pointer representation, and
// the host never needs it (all consumers read fadePm by named member).
static_assert(offsetof(FadeState, fadeMode) == 0x00, "fadeMode @0x00");
static_assert(offsetof(FadeState, fadeCol)  == 0x04, "fadeCol  @0x04");
static_assert(offsetof(FadeState, fadeDist) == 0x08, "fadeDist @0x08");
static_assert(offsetof(FadeState, fadePm)   == 8 + kPtr, "fadePm @ 8+kPtr (orig 0x0c; 4B hole on 64-bit)");
static_assert(sizeof(FadeState) == 8 + 2 * kPtr, "FadeState = 8 + 2*kPtr (orig 0x10; 4B hole on 64-bit)");

// Global-data seams:
inline Polyv* p_polyv = nullptr;            // 0x5c8c90
inline FadeState* p_fadeState = nullptr;    // 0x6d67f4

// ── Function seams (original addresses, exact call shapes) ─────────────────
using EntryFastBoxFn = void* (*)(void* hwin, void* polyv);  // 0x1ae870
inline EntryFastBoxFn s_entryFastBox = nullptr;
inline void bindEntryFastBox(EntryFastBoxFn f) { s_entryFastBox = f; }

}  // namespace init_start_demo_fade_detail

// ── initStartDemoFade (0x1e43d5) — the byte-exact port ─────────────────────
// No parameter: the original reads/writes only process-globals, so the impl
// takes none (the native_ports.h forwarder calls impl_initStartDemoFade()
// as-is).
inline void impl_initStartDemoFade() {
    namespace fd = init_start_demo_fade_detail;

    // Hardening: the original always dereferences both bases.
    fd::Polyv* polyv = fd::p_polyv;
    fd::FadeState* fade = fd::p_fadeState;
    if (polyv == nullptr || fade == nullptr) return;

    // 001e440a: str r12,[r3,#0x10] — polyv+0x10 = 0x80010101
    polyv->w_0x10 = 0x80010101;
    // 001e440e: str lr,[r3,#4]  — polyv+0x4 = 0x1a
    polyv->w_0x04 = 0x1a;
    // 001e4412: stm r4,{r2,r8,lr} — ascending: fadeMode=0, fadeCol=0x80,
    // fadeDist=0x1a
    fade->fadeMode = 0;
    fade->fadeCol = 0x80;
    fade->fadeDist = 0x1a;
    // 001e4416: str r2,[r3,#0xc]  — polyv+0xc = 0
    polyv->w_0x0c = 0;
    // 001e4418: str r2,[r3,#0x18] — polyv+0x18 = 0
    polyv->w_0x18 = 0;
    // 001e441a: str r7,[r3,#8]  — polyv+0x8 = 0xffffffb5
    polyv->w_0x08 = 0xffffffb5;
    // 001e441c: str r7,[r3,#0x20] — polyv+0x20 = 0xffffffb5
    polyv->w_0x20 = 0xffffffb5;
    // 001e441e: str r6,[r3,#0x14] — polyv+0x14 = 0x2a2
    polyv->w_0x14 = 0x2a2;
    // 001e4420: str r6,[r3,#0x2c] — polyv+0x2c = 0x2a2
    polyv->w_0x2c = 0x2a2;
    // 001e4422: str r5,[r3,#0x24] — polyv+0x24 = 0x1df
    polyv->w_0x24 = 0x1df;
    // 001e4424: str r5,[r3,#0x30] — polyv+0x30 = 0x1df
    polyv->w_0x30 = 0x1df;

    // 001e4426: bl entryFastBox(0, &polyv)
    // 001e442a: str r0,[r4,#0xc] — fadePm = the result
    fade->fadePm =
        fd::s_entryFastBox ? fd::s_entryFastBox(nullptr, polyv) : nullptr;
}

}  // namespace dgf
