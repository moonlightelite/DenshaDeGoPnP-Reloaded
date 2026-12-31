// src/graphics/init_title.h — the byte-exact port of initTitle (0x1f1661),
// the one-time title-screen setup: it stamps the 0x6dcba8 title-state block
// (titleman = 1, four zero words), calls com_initBgPic(), then branches on
// menu_getBootNumber(): boot 0 picks the opening movie (moviecnt =
// getRand(2), selector = 3), any other boot gets selector = 7. It finally
// loads the "TitleMenu.atx" texture via ALTextureImp::CreateTry and parks the
// result's T0 wrapper (result+0x40) into TitleMenuTex — if the wrapper is
// still null it first triggers the result's lazy load (vtable slot 0) and
// re-reads the wrapper.
//
// Source of truth: Ghidra program `dgf` — initTitle @ 0x1f1661 (Thumb; the
// disassembly lists the entry at 0x1f1660, 35 instructions, body to
// 0x1f16b4). Raw disassembly (GROUND TRUTH) verified instruction-by-instruction:
//
//   001f1660: push {r3,r4,r5,lr}
//   001f1662: movw r4, #0xcba8   ┐
//   001f1666: movt r4, #0x6d     │ r4 = 0x6dcba8 (title state base)
//   001f166a: movs r3, #0x0      │ r3 = 0
//   001f166c: movs r2, #0x1      │ r2 = 1
//   001f166e: str r2, [r4,#0x0]  │ titleman = 1            (0x6dcba8)
//   001f1670: str r3, [r4,#0x8]  │ DAT_006dcbb0 = 0
//   001f1672: str r3, [r4,#0xc]  │ DAT_006dcbb4 = 0
//   001f1674: str r3, [r4,#0x10] │ DAT_006dcbb8 = 0
//   001f1676: str r3, [r4,#0x14] │ DAT_006dcbbc = 0
//   001f1678: bl 0x001aa5f4      │ com_initBgPic()
//   001f167c: bl 0x001ef5e4      │ menu_getBootNumber() -> r0
//   001f1680: cbz r0, 0x1f169c   │ boot == 0? -> getRand path
//   ── boot != 0 ─────────────────────────────────────────────────────────
//   001f1682: movs r3, #0x7      │
//   001f1684: str r3, [r4,#0x4]  │ DAT_006dcbac = 7        (0x6dcbac)
//   ── CreateTry (both paths) ────────────────────────────────────────────
//   001f1686: movw r0, #0xc608   ┐
//   001f168a: movt r0, #0x42     │ r0 = 0x42c608 ("TitleMenu.atx")
//   001f168e: bl 0x00299f38      │ ALTextureImp::CreateTry(r0) -> r0 (result)
//   001f1692: ldr r3, [r0,#0x40] │ r3 = result->texture (T0)
//   001f1694: mov r5, r0         │ r5 = result
//   001f1696: cbz r3, 0x1f16aa   │ T0 == 0? -> lazy load
//   001f1698: str r3, [r4,#0x50] │ TitleMenuTex = T0       (0x6dcbf8)
//   001f169a: pop {r3,r4,r5,pc}  (RETURN)
//   ── boot == 0 ─────────────────────────────────────────────────────────
//   001f169c: movs r0, #0x2      │
//   001f169e: bl 0x001b1c94      │ getRand(2) -> r0
//   001f16a2: movs r3, #0x3      │
//   001f16a4: str r0, [r4,#0x4c] │ moviecnt = getRand(2)   (0x6dcbf4)
//   001f16a6: str r3, [r4,#0x4]  │ DAT_006dcbac = 3
//   001f16a8: b 0x1f1686         │ -> CreateTry
//   ── lazy load (T0 was 0) ──────────────────────────────────────────────
//   001f16aa: ldr r3, [r0,#0x0]  │ r3 = result->vtable
//   001f16ac: ldr r3, [r3,#0x0]  │
//   001f16ae: blx r3             │ result->vtable[0](result)  (lazy load)
//   001f16b0: ldr r3, [r5,#0x40] │ RE-READ result->texture
//   001f16b2: str r3, [r4,#0x50] │ TitleMenuTex = T0 (re-read)
//   001f16b4: pop {r3,r4,r5,pc}  (RETURN)
//
// Decompiler output (control flow identical to the disassembly above):
//
//   void initTitle(void)
//   {
//     titleman = 1;
//     DAT_006dcbb0 = 0;  DAT_006dcbb4 = 0;  DAT_006dcbb8 = 0;
//     DAT_006dcbbc = 0;
//     com_initBgPic();
//     int boot = menu_getBootNumber();
//     if (boot == 0) {
//       moviecnt = getRand(2);
//       DAT_006dcbac = 3;
//     } else {
//       DAT_006dcbac = 7;
//     }
//     TexResult *tex = ALTextureImp::CreateTry("TitleMenu.atx");
//     if (tex[0x40] != 0) {
//       TitleMenuTex = tex[0x40];
//       return;
//     }
//     (**(code **)*tex)();        // lazy load (vtable slot 0)
//     TitleMenuTex = tex[0x40];   // re-read after the load
//   }
//
// SYM-CHECK NOTE: every decompiler label was cross-checked against the
// symbol table and the base+offset arithmetic (base 0x6dcba8): titleman
// @ 0x6dcba8 (+0x00), DAT_006dcbac @ 0x6dcbac (+0x04), DAT_006dcbb0/b4/b8
// @ +0x08/0x0c/0x10, DAT_006dcbbc @ 0x6dcbbc (+0x14), moviecnt @ 0x6dcbf4
// (+0x4c), TitleMenuTex @ 0x6dcbf8 (+0x50) — all consistent.
//
// ── Process-global layout (32-bit ARM, verified against symbol table) ──────
//   Title state block @ 0x6dcba8 (offsets from base):
//   0x6dcba8 +0x00  titleman      s32  — store 1
//   0x6dcbac +0x04  DAT_006dcbac  s32  — store 7 (boot != 0) or 3 (boot == 0)
//   0x6dcbb0 +0x08  DAT_006dcbb0  s32  — store 0
//   0x6dcbb4 +0x0c  DAT_006dcbb4  s32  — store 0
//   0x6dcbb8 +0x10  DAT_006dcbb8  s32  — store 0
//   0x6dcbbc +0x14  DAT_006dcbbc  s32  — store 0
//   0x6dcbf4 +0x4c  moviecnt      s32  — store getRand(2) (boot == 0 only)
//   0x6dcbf8 +0x50  TitleMenuTex  ptr  — store result->+0x40 (T0 wrapper)
//
//   "TitleMenu.atx" — the string constant at 0x42c608 (.rodata).
//
// ── Texture result object (the two-level TexResult of al_texture.h) ────────
//   +0x00  vtable   — slot 0 = the lazy load (called only when T0 is null)
//   +0x40  texture  — the T0 wrapper (32-bit pointer in the original);
//                     this is what TitleMenuTex receives
//
// ── Callee seams (exact call shapes) ───────────────────────────────────────
//   com_initBgPic @ 0x1aa5f4:        void()  — background picture init.
//   menu_getBootNumber @ 0x1ef5e4:   int()   — the boot selection number.
//   getRand @ 0x1b1c94:              int(int n) — n = 2 here; returns the
//     random movie index.
//   ALTextureImp::CreateTry @ 0x299f38: TexResult*(const char* name) — the
//     string-taking overload (al_texture.h documents the texID overload at
//     0x29a130). Returns the result object; its +0x40 is the T0 wrapper.
//   result->vtable[0](result):       void(TexResult*) — lazy load; the port
//     exposes it as one seam (s_texResultVcall0).
// initTitle's OWN observable work is therefore exactly: the 5 unconditional
// zero/one stores, the 4 conditional stores, and the 5 calls above (in this
// order), plus the TitleMenuTex store.
//
// ── Porting conventions (matching auto_run_init.h / title_cursor_anim.h) ──
//  * The original is a 32-bit ARM binary; the 32-bit addresses above are the
//    audit trail. What is preserved byte-exactly is the BEHAVIOUR (control
//    flow + the exact sequence of operations and their arguments).
//  * The 5 callees are SEAMS — bindable function pointers. The host binds
//    them to the real native_ports.h targets at integration; the byte-exact
//    test binds recording fixtures. An unbound seam is skipped (the original
//    always calls; the bindings are the port's wiring).
//  * The 0x6dcba8 block is one SEAM: a file-static inline slot pointer the
//    host binds to the real mirror and the test binds to a fixture.
//  * Hardening (not in the original, noted per site): a null state slot or a
//    null CreateTry result returns instead of faulting; the original always
//    dereferences.
//
// ── UNBOUND in the host (not live setup) ───────────────────────────────────
// The stub dgf::initTitle() in native_ports.h:4930 is replaced by a forwarder
// to impl_initTitle at integration; the seams are bound there. Until then
// the byte-exact test (tests/init_title_test.cpp) is the only consumer.
#pragma once

#include <cstdint>

namespace dgf {

namespace init_title_detail {

// ── The texture result (host 64-bit view; 32-bit offsets in comments) ─────
struct TexResult {
    const void* vtable;   // orig +0x00 (slot 0 = lazy load)
    uint8_t pad[0x38];    // orig +0x08 .. +0x3f
    void* texture;        // orig +0x40 (the T0 wrapper; 32-bit ptr in the
                          // original — host-width mirror, the sibling
                          // ports' void* row convention)
};

// ── The title state block @ 0x6dcba8 (host 64-bit view) ───────────────────
struct TitleInitState {
    int32_t titleman;     // orig +0x00 (0x6dcba8)
    int32_t bootSel;      // orig +0x04 (0x6dcbac)  7 / 3
    int32_t w_0x08;       // orig +0x08 (0x6dcbb0)  0
    int32_t w_0x0c;       // orig +0x0c (0x6dcbb4)  0
    int32_t w_0x10;       // orig +0x10 (0x6dcbb8)  0
    int32_t w_0x14;       // orig +0x14 (0x6dcbbc)  0
    uint8_t pad1[0x34];   // orig +0x18 .. +0x4b
    int32_t moviecnt;     // orig +0x4c (0x6dcbf4)
    void* titleMenuTex;   // orig +0x50 (0x6dcbf8)
};

// Global-data seam:
inline TitleInitState* p_titleState = nullptr;   // 0x6dcba8

// ── Function seams (original addresses, exact call shapes) ─────────────────
using ComInitBgPicFn = void (*)();               // 0x1aa5f4
inline ComInitBgPicFn s_comInitBgPic = nullptr;
inline void bindComInitBgPic(ComInitBgPicFn f) { s_comInitBgPic = f; }

using MenuGetBootNumberFn = int (*)();           // 0x1ef5e4
inline MenuGetBootNumberFn s_menuGetBootNumber = nullptr;
inline void bindMenuGetBootNumber(MenuGetBootNumberFn f) {
    s_menuGetBootNumber = f;
}

using GetRandFn = int (*)(int);                  // 0x1b1c94
inline GetRandFn s_getRand = nullptr;
inline void bindGetRand(GetRandFn f) { s_getRand = f; }

using ALTextureImpCreateTryFn = TexResult* (*)(const char*);  // 0x299f38
inline ALTextureImpCreateTryFn s_ALTextureImpCreateTry = nullptr;
inline void bindALTextureImpCreateTry(ALTextureImpCreateTryFn f) {
    s_ALTextureImpCreateTry = f;
}

using TexResultVcall0Fn = void (*)(TexResult*);  // result vtable slot 0
inline TexResultVcall0Fn s_texResultVcall0 = nullptr;
inline void bindTexResultVcall0(TexResultVcall0Fn f) {
    s_texResultVcall0 = f;
}

}  // namespace init_title_detail

// ── initTitle (0x1f1661) — the byte-exact port ─────────────────────────────
// No parameter: the original reads/writes only process-globals (the one
// string constant aside), so the impl takes none (the native_ports.h
// forwarder calls impl_initTitle() as-is).
inline void impl_initTitle() {
    namespace it = init_title_detail;

    // Hardening: the original always dereferences the 0x6dcba8 base.
    it::TitleInitState* st = it::p_titleState;
    if (st == nullptr) return;

    // 001f166e: str r2,[r4,#0]  — titleman = 1
    st->titleman = 1;
    // 001f1670: str r3,[r4,#8]  — DAT_006dcbb0 = 0
    st->w_0x08 = 0;
    // 001f1672: str r3,[r4,#0xc] — DAT_006dcbb4 = 0
    st->w_0x0c = 0;
    // 001f1674: str r3,[r4,#0x10] — DAT_006dcbb8 = 0
    st->w_0x10 = 0;
    // 001f1676: str r3,[r4,#0x14] — DAT_006dcbbc = 0
    st->w_0x14 = 0;

    // 001f1678: bl com_initBgPic
    if (it::s_comInitBgPic) it::s_comInitBgPic();

    // 001f167c: bl menu_getBootNumber
    const int boot =
        it::s_menuGetBootNumber ? it::s_menuGetBootNumber() : 0;

    if (boot == 0) {
        // 001f169c..001f169e: movs r0,#2; bl getRand
        const int rnd = it::s_getRand ? it::s_getRand(2) : 0;
        // 001f16a4: str r0,[r4,#0x4c] — moviecnt = getRand(2)
        st->moviecnt = rnd;
        // 001f16a6: str r3,[r4,#4]  — DAT_006dcbac = 3
        st->bootSel = 3;
    } else {
        // 001f1684: str r3,[r4,#4]  — DAT_006dcbac = 7
        st->bootSel = 7;
    }

    // 001f1686..001f168e: bl ALTextureImp::CreateTry("TitleMenu.atx")
    // (the original passes the .rodata string address 0x42c608)
    it::TexResult* tex = it::s_ALTextureImpCreateTry
        ? it::s_ALTextureImpCreateTry("TitleMenu.atx")
        : nullptr;
    if (tex == nullptr) return;  // hardening (the original always dereferences)

    // 001f1692..001f169a: if T0 != 0: TitleMenuTex = T0; return
    void* t0 = tex->texture;
    if (t0 != nullptr) {
        st->titleMenuTex = t0;
        return;
    }

    // 001f16aa..001f16ae: result->vtable[0](result) — the lazy load
    if (it::s_texResultVcall0) it::s_texResultVcall0(tex);
    // 001f16b0..001f16b2: RE-READ T0 after the load; TitleMenuTex = T0
    st->titleMenuTex = tex->texture;
}

}  // namespace dgf
