// src/graphics/init_tit_circle.h — the byte-exact port of initTitCircle
// (0x1fe271), the one-time title-circle setup: it first cancels the
// three existing title-circle sprite/shade entries (cancelSprShade +
// cancelSprite, passing the SLOTS' addresses), then rebuilds all three:
// titcircle = 0x1e (30), DAT_006e1634 = 0, and per entry k = 0..2 it stamps
// the 8-word payload (0x50 / 0x73 / 0x6e / 0 / (k*0x1000)/3 / 0x20) and
// binds a fresh sprite (entrySprite on the getTxmDatHead(DAT_006dca7c, 0x46)
// texture) + shade (entrySprShade(sp, 8)), finishing with
// shadeAlpha(shade, 0, 0).
//
// Source of truth: Ghidra program `dgf` — initTitCircle @ 0x1fe271 (Thumb;
// the disassembly lists the entry at 0x1fe270, 58 instructions, body to
// 0x1fe31c). Raw disassembly (GROUND TRUTH) verified
// instruction-by-instruction:
//
//   001fe270: push {r3,r4,r5,r6,r7,r8,r9,r10,r11,lr}
//   001fe274: movw r6, #0x1600   ┐
//   001fe278: movt r6, #0x6e     │ r6 = 0x6e1600 (titcircle base)
//   001fe27c: add.w r4, r6, #0x54│ r4 = 0x6e1654 (first sprshade slot)
//   001fe280: add.w r5, r6, #0xb4│ r5 = 0x6e16b4 (loop end)
//   ── cancel loop (3 iters: r4 = +0x54, +0x74, +0x94) ────────────────────
//   001fe284: ldr.w r3, [r4,#-0x4]│ r3 = *(r4-4)  (the spmanage slot)
//   001fe288: mov r0, r4         │ r0 = r4 (the SPRSHADE slot address)
//   001fe28a: cbz r3, 0x1fe296   │ spmanage == 0? skip cancel
//   001fe28c: bl 0x0020df08      │ cancelSprShade(r0)      [seam]
//   001fe290: subs r0, r4, #0x4  │ r0 = r4-4 (the SPMANAGE slot address)
//   001fe292: bl 0x001b15cc      │ cancelSprite(r0)        [seam]
//   001fe296: adds r4, #0x20     │ r4 += 32
//   001fe298: cmp r4, r5         │ r4 == 0x6e16b4?
//   001fe29a: bne 0x1fe284
//   ── build ───────────────────────────────────────────────────────────────
//   001fe29c: movs r2, #0x0      │ r2 = 0
//   001fe29e: movw r4, #0x1600   ┐
//   001fe2ae: movt r4, #0x6e     │ r4 = 0x6e1600 (entry base, reused)
//   001fe2a2: movw r7, #0xca60   ┐
//   001fe2b2: movt r7, #0x6d     │ r7 = 0x6dca60
//   001fe2a6: movw r8, #0x5556   ┐
//   001fe2b6: movt r8, #0x5555   │ r8 = 0x55555556 (the /3 magic)
//   001fe2aa: mov r5, r2         │ r5 = 0 (loop var i)
//   001fe2ac: mov r11, r2        │ r11 = 0
//   001fe2ba: mov.w r10, #0x50   │ r10 = 0x50
//   001fe2be: mov.w r9, #0x73    │ r9  = 0x73
//   001fe2c2: movs r1, #0x1e     │ r1  = 0x1e (30)
//   001fe2c4: str r2, [r6,#0x34] │ DAT_006e1634 = 0
//   001fe2c6: str r1, [r6,#0x0]  │ titcircle = 0x1e         (0x6e1600)
//   ── build loop (i = 0, 0x1000, 0x2000) ─────────────────────────────────
//   001fe2c8: smull r3, r2, r8, r5│ (r2, r3) = 0x55555556 * i
//   001fe2cc: movs r6, #0x20     │ r6 = 0x20
//   001fe2ce: movs r3, #0x6e     │ r3 = 0x6e
//   001fe2d0: movs r1, #0x46     │ r1 = 0x46
//   001fe2d2: str r3, [r4,#0x40] │ entry+0x40 = 0x6e
//   001fe2d4: str.w r10, [r4,#0x38]│ entry+0x38 = 0x50
//   001fe2d8: str.w r9, [r4,#0x3c]│ entry+0x3c = 0x73
//   001fe2dc: sub.w r2, r2, r5, asr #0x1f │ div3 = hi - (i asr 31)
//   001fe2e0: str.w r11, [r4,#0x44]│ entry+0x44 = 0
//   001fe2e4: str r6, [r4,#0x4c] │ entry+0x4c = 0x20
//   001fe2e6: add.w r5, r5, #0x1000│ i += 0x1000
//   001fe2ea: str r2, [r4,#0x48] │ entry+0x48 = div3 (computed from the
//                                  │ OLD i — 0, 1365, 2730)
//   001fe2ec: ldr r0, [r7,#0x1c] │ r0 = *(0x6dca7c)  (RE-READ each iter)
//   001fe2ee: bl 0x00213ffc      │ getTxmDatHead(r0, 0x46) -> r0 [seam]
//   001fe2f2: movw r2, #0xdca0   ┐
//   001fe2f8: movt r2, #0x60     │ r2 = 0x60dca0 (& the local _regsprite)
//   001fe2f6: mov r1, r0         │ r1 = the TXM_HEAD
//   001fe2fc: movs r0, #0x0      │ r0 = 0 (H_WIN)
//   001fe2fe: bl 0x001b1724      │ entrySprite(0, head, &sp) -> r0 [seam]
//   001fe302: movs r1, #0x8      │ r1 = 8
//   001fe304: str r0, [r4,#0x50] │ entry+0x50 = the _spmanage*
//   001fe306: bl 0x0020dd14      │ entrySprShade(r0, 8) -> r0 [seam]
//   001fe30a: movs r1, #0x0      │ r1 = 0
//   001fe30c: str r0, [r4,#0x54] │ entry+0x54 = the _sprshade*
//   001fe30e: mov r2, r1         │ r2 = 0
//   001fe310: add r4, r6         │ r4 += 0x20 (next entry)
//   001fe312: bl 0x0020e364      │ shadeAlpha(r0, 0, 0) [seam]
//   001fe316: cmp.w r5, #0x3000  │ i == 0x3000?
//   001fe31a: bne 0x1fe2c8
//   001fe31c: pop.w {… , pc}     (RETURN)
//
// The /3 division is the magic-multiply idiom: x/3 = (x * 0x55555556) signed
// high word - (x asr 31). i is always non-negative here (0/0x1000/0x2000),
// so the correction term is 0 and the values are 0, 1365, 2730 (verified:
// 4096*0x55555556 = 0x55555556000 -> hi 0x555 = 1365; 8192 -> hi 0x10f2 =
// 2730).
//
// DECODER NOTE: the Ghidra decompiler renders the entrySprite argument as a
// LOCAL `initTitCircle()::sp` — confirmed against the disassembly: r2 is the
// fixed stack address 0x60dca0 (the NDS stack at the point of the call),
// i.e. a stack local of the `_regsprite` type, never initialized by this
// function (entrySprite fills it in place).
//
// ── Process-global layout (32-bit ARM, verified against symbol table) ──────
//   Title-circle block @ 0x6e1600 (offsets from base; the array extends to
//   the 0x6e16b4 end marker):
//   0x6e1600 +0x00  titcircle     s32  — store 0x1e (30)
//   0x6e1634 +0x34  DAT_006e1634  s32  — store 0
//   entry k = 0x6e1600 + k*0x20; its 8-word payload lives at base+0x38+k*0x20
//   (k = 0, 1, 2):
//     +0x38  0x50        — stamped each build
//     +0x3c  0x73        — stamped each build
//     +0x40  0x6e        — stamped each build
//     +0x44  0           — stamped each build
//     +0x48  (k*0x1000)/3 — 0 / 1365 / 2730
//     +0x4c  0x20        — stamped each build
//     +0x50  _spmanage*  — entrySprite's result (the cancel loop tests this
//                           word for non-zero and passes its ADDRESS to
//                           cancelSprite)
//     +0x54  _sprshade*  — entrySprShade's result (the cancel loop passes
//                           its ADDRESS to cancelSprShade)
//   Other globals:
//   0x6dca7c  DAT_006dca7c s32 — READ (the value is getTxmDatHead's first
//                                argument) RE-READ every build iteration
//
// ── Callee seams (exact call shapes) ───────────────────────────────────────
//   cancelSprShade @ 0x20df08: void(_sprshade**) — receives the ADDRESS of
//     the entry's stored _sprshade* slot (the decompiler types it
//     _sprshade**; the port's seam is a void* slot address).
//   cancelSprite @ 0x1b15cc:   void(_spmanage**) — receives the ADDRESS of
//     the entry's stored _spmanage* slot.
//   getTxmDatHead @ 0x213ffc:  TXM_HEAD*(void* dat, int id) — id = 0x46.
//   entrySprite @ 0x1b1724:    _spmanage*(H_WIN* win, TXM_HEAD*, _regsprite*)
//     — win = 0, the sprite-registry struct is the caller's stack local
//     (passed by address).
//   entrySprShade @ 0x20dd14:  _sprshade*(_spmanage* sp, int) — 2nd arg = 8.
//   shadeAlpha @ 0x20e364:     void(_sprshade* shade, int, int) — (0, 0)
//     here.
// initTitCircle's OWN observable work is therefore exactly: the 3 cancel
// checks (+ up to 3+3 cancel calls), the 2 one-time stores, the 3*6 = 18
// per-entry stores, and the 3*4 = 12 build calls (in this order).
//
// ── Porting conventions (matching auto_run_init.h / title_cursor_anim.h) ──
//  * The original is a 32-bit ARM binary; the 32-bit addresses above are the
//    audit trail. What is preserved byte-exactly is the BEHAVIOUR (control
//    flow + the exact sequence of operations and their arguments).
//  * The 6 callees are SEAMS — bindable function pointers. The host binds
//    them to the real native_ports.h targets at integration; the byte-exact
//    test binds recording fixtures. An unbound seam is skipped (the original
//    always calls; the bindings are the port's wiring).
//  * The 0x6e1600 block and DAT_006dca7c are SEAMS: file-static inline slot
//    pointers the host binds to the real mirrors and the test binds to
//    fixtures.
//  * Hardening (not in the original, noted per site): a null state slot or
//    a null DAT_006dca7c slot returns / passes 0 instead of faulting; the
//    original always dereferences.
//
// ── UNBOUND in the host (not live setup) ───────────────────────────────────
// The stub dgf::initTitCircle() in native_ports.h:6305 is replaced by a
// forwarder to impl_initTitCircle at integration; the seams are bound there.
// Until then the byte-exact test (tests/init_tit_circle_test.cpp) is the
// only consumer.
#pragma once

#include <cstdint>

namespace dgf {

namespace init_tit_circle_detail {

// ── The title-circle block @ 0x6e1600 (host 64-bit view) ──────────────────
struct TitCircleEntry {
    int32_t w_0x38;     // orig entry+0x38 — 0x50
    int32_t w_0x3c;     // orig entry+0x3c — 0x73
    int32_t w_0x40;     // orig entry+0x40 — 0x6e
    int32_t w_0x44;     // orig entry+0x44 — 0
    int32_t w_0x48;     // orig entry+0x48 — (k*0x1000)/3
    int32_t w_0x4c;     // orig entry+0x4c — 0x20
    void* spmanage;     // orig entry+0x50 (32-bit ptr in the original —
                        // host-width mirror)
    void* sprshade;     // orig entry+0x54
};

struct TitCircleState {
    int32_t titcircle;          // orig +0x00 (0x6e1600)
    uint8_t pad1[0x30];         // orig +0x04 .. +0x33
    int32_t dat_6e1634;         // orig +0x34 (0x6e1634)
    TitCircleEntry entries[3];  // +0x38, +0x58, +0x78 (stride 0x20)
    uint8_t tail[0x1c];         // +0x98 .. +0xb3 (to the 0x6e16b4 end marker)
};

// Global-data seams:
inline TitCircleState* p_titCircleState = nullptr;   // 0x6e1600
inline int32_t* p_dat6dca7c = nullptr;               // 0x6dca7c

// ── Function seams (original addresses, exact call shapes) ─────────────────
// Both cancel seams take the ADDRESS of the stored-pointer slot (the
// original passes r4 / r4-4, the slot addresses, not the stored values).
using CancelSprShadeFn = void (*)(void* sprshadeSlot);   // 0x20df08
inline CancelSprShadeFn s_cancelSprShade = nullptr;
inline void bindCancelSprShade(CancelSprShadeFn f) { s_cancelSprShade = f; }

using CancelSpriteFn = void (*)(void* spmanageSlot);     // 0x1b15cc
inline CancelSpriteFn s_cancelSprite = nullptr;
inline void bindCancelSprite(CancelSpriteFn f) { s_cancelSprite = f; }

using GetTxmDatHeadFn = void* (*)(void* dat, int id);    // 0x213ffc
inline GetTxmDatHeadFn s_getTxmDatHead = nullptr;
inline void bindGetTxmDatHead(GetTxmDatHeadFn f) { s_getTxmDatHead = f; }

using EntrySpriteFn = void* (*)(void* hwin, void* txmHead,
                                void* spregs);           // 0x1b1724
inline EntrySpriteFn s_entrySprite = nullptr;
inline void bindEntrySprite(EntrySpriteFn f) { s_entrySprite = f; }

using EntrySprShadeFn = void* (*)(void* spmanage, int arg);  // 0x20dd14
inline EntrySprShadeFn s_entrySprShade = nullptr;
inline void bindEntrySprShade(EntrySprShadeFn f) { s_entrySprShade = f; }

using ShadeAlphaFn = void (*)(void* shade, int a, int b);  // 0x20e364
inline ShadeAlphaFn s_shadeAlpha = nullptr;
inline void bindShadeAlpha(ShadeAlphaFn f) { s_shadeAlpha = f; }

// The magic /3: x/3 = signed_hi(x * 0x55555556) - (x asr 31). For the
// non-negative i values here (0/0x1000/0x2000) this is the unsigned high
// word; the asr correction is kept for the general signed form.
static inline int32_t div3_magic(uint32_t x) {
    const int64_t prod = (int64_t)(int32_t)0x55555556 * (int64_t)x;
    return (int32_t)(prod >> 32) - (int32_t)((int64_t)x >> 63);
}

}  // namespace init_tit_circle_detail

// ── initTitCircle (0x1fe271) — the byte-exact port ─────────────────────────
// No parameter: the original reads/writes only process-globals, so the impl
// takes none (the native_ports.h forwarder calls impl_initTitCircle() as-is).
inline void impl_initTitCircle() {
    namespace tc = init_tit_circle_detail;

    // Hardening: the original always dereferences the 0x6e1600 base.
    tc::TitCircleState* st = tc::p_titCircleState;
    if (st == nullptr) return;

    // ── cancel loop (r4 = base+0x54 .. base+0x94, step 0x20) ──────────────
    for (int k = 0; k < 3; ++k) {
        // 001fe284: ldr r3,[r4,#-4] — the stored _spmanage*
        if (st->entries[k].spmanage != nullptr) {
            // 001fe288..001fe28c: r0 = &sprshade slot; cancelSprShade(r0)
            if (tc::s_cancelSprShade)
                tc::s_cancelSprShade(&st->entries[k].sprshade);
            // 001fe290..001fe292: r0 = &spmanage slot; cancelSprite(r0)
            if (tc::s_cancelSprite)
                tc::s_cancelSprite(&st->entries[k].spmanage);
        }
    }

    // 001fe2c4: str r2,[r6,#0x34] — DAT_006e1634 = 0
    st->dat_6e1634 = 0;
    // 001fe2c6: str r1,[r6,#0]  — titcircle = 0x1e
    st->titcircle = 0x1e;

    // The original's _regsprite stack local (0x60dca0 in the original):
    // never initialized by this function; entrySprite fills it in place.
    uint32_t spregs[8];

    // ── build loop (i = 0, 0x1000, 0x2000) ────────────────────────────────
    for (int k = 0; k < 3; ++k) {
        const uint32_t i = (uint32_t)k * 0x1000;   // the loop var before +=
        // 001fe2c8/001fe2dc: div3 = (i * 0x55555556) hi - (i asr 31)
        const int32_t div3 = tc::div3_magic(i);
        tc::TitCircleEntry& e = st->entries[k];
        // 001fe2d2: str r3,[r4,#0x40]
        e.w_0x40 = 0x6e;
        // 001fe2d4: str r10,[r4,#0x38]
        e.w_0x38 = 0x50;
        // 001fe2d8: str r9,[r4,#0x3c]
        e.w_0x3c = 0x73;
        // 001fe2e0: str r11,[r4,#0x44]
        e.w_0x44 = 0;
        // 001fe2e4: str r6,[r4,#0x4c]
        e.w_0x4c = 0x20;
        // 001fe2ea: str r2,[r4,#0x48] — div3 of the OLD i
        e.w_0x48 = div3;

        // 001fe2ec: ldr r0,[0x6dca7c] — RE-READ every iteration
        void* dat = tc::p_dat6dca7c ? (void*)(intptr_t)*tc::p_dat6dca7c
                                    : nullptr;
        // 001fe2ee: bl getTxmDatHead(dat, 0x46)
        void* head =
            tc::s_getTxmDatHead ? tc::s_getTxmDatHead(dat, 0x46) : nullptr;
        // 001fe2fe: bl entrySprite(0, head, &sp)
        void* sp = tc::s_entrySprite
            ? tc::s_entrySprite(nullptr, head, spregs)
            : nullptr;
        // 001fe304: str r0,[r4,#0x50]
        e.spmanage = sp;
        // 001fe306: bl entrySprShade(sp, 8)
        void* shade =
            tc::s_entrySprShade ? tc::s_entrySprShade(sp, 8) : nullptr;
        // 001fe30c: str r0,[r4,#0x54]
        e.sprshade = shade;
        // 001fe312: bl shadeAlpha(shade, 0, 0)
        if (tc::s_shadeAlpha) tc::s_shadeAlpha(shade, 0, 0);
    }
}

}  // namespace dgf
