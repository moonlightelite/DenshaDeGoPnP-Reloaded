// src/graphics/car_light_funcs.h — the byte-exact port of the six train
// car-light renderer state machines behind the ProcCarLight (0x1cc958)
// dispatcher:
//
//   CarLight_Func table @ 0x429978 (.data):
//     [0] 0x1cc309 InFunc_CarLight          — "lights-in" ramp, 1 sprite
//     [1] 0x1cc5d1 BrightFunc_CarLight      — 3-sprite ramp + DenOnLight
//     [2] 0x1cc4c9 OutFunc_CarLight         — 3-sprite fade-out + mode reset
//   BrightCarLight_Func table @ 0x429988 (.data):
//     [0] 0x1cc3d9 InBrightFunc_CarLight    — bright 3-sprite ramp
//     [1] 0x1cc72d EraseFunc_BrightCarLight — bright 3-sprite erase + DenOffLight
//     [2] 0x1cc369 OutFunc_BrightCarLight   — 1-sprite fade-out + mode2 reset
//   (each table has a 4th NULL slot — the port's dispatcher guards 0..2)
//
// Every handler is a per-frame sprite renderer: it advances its DispCnt
// word in the shared 0x6d4610 state block, computes position(s) and
// colour word(s), sets the two _regsprite records, and pushes 1-3 sprites
// through getTxmDatHead (0x213ffc) + entryFastSprite1 (0x1ac0c4).
//
// Source of truth: Ghidra program `dgf` — the six decompilations plus the
// instruction-level disassembly (the movw/movt literal pairs for every
// global, the store order of every record field, the ite/itt/itete
// condition arms, and the 0x66666667 magic-division-by-5 sequence).
//
// ── Original globals (all confirmed from the disassembly literals) ───────
//   0x6d4610 state block (6 x int32, one DispCnt per handler):
//     +0x00 = 0x6d4610  InFunc_CarLight          (ldr/str [r?,#0x0] @0x1cc318/0x1cc332)
//     +0x04 = 0x6d4614  OutFunc_BrightCarLight   (@0x1cc382/0x1cc3a0)
//     +0x08 = 0x6d4618  InBrightFunc_CarLight    (@0x1cc3f4/0x1cc422)
//     +0x0C = 0x6d461C  OutFunc_CarLight         (@0x1cc4e0/0x1cc512)
//     +0x10 = 0x6d4620  BrightFunc_CarLight      (@0x1cc5e4/0x1cc60a)
//     +0x14 = 0x6d4624  EraseFunc_BrightCarLight (@0x1cc740/0x1cc766)
//   0x5bc5f8 recLight — the 44-byte _regsprite static (Ghidra:
//     `DispLight(int)::rsp`); ALL six handlers draw the 0x118 sprite
//     through it and write only its words 2/3:
//       0x5bc600 = word 2 = the y position value
//       0x5bc604 = word 3 = 0x5a (always)
//   0x5bc628 recBright — the 44-byte _regsprite static (Ghidra:
//     `DispBright(int,int)::rsp`); the SAME static DispBright (0x17ca45)
//     uses — the original shares one record between the brightness HUD
//     and these handlers, so this port reuses dispbright_detail::p_rsp
//     (graphics/dispbright.h, the existing 0x5bc628 seam) rather than a
//     second buffer. The handlers address it as recLight+0x30
//     (`add.w r2,r8,#0x30`):
//       word 0 = 0x5bc628   word 1 = 0x5bc62C
//       word 2 = 0x5bc630   word 3 = 0x5bc634
//       word 4 = 0x5bc638   word 5 = 0x5bc63C   (the colour pair: strd/vstr.64)
//   0x5bc65C CarLightMode  (str [r?,#0x64] off the 0x5bc5f8 base)
//   0x5bc658 CarLightMode2 (str [r?,#0x60] off the 0x5bc5f8 base)
//   0x6d4b94 gamespman — the sprite-manager handle (GameState::gameSpMan)
//
// ── Decode facts (locked) ─────────────────────────────────────────────────
//   * Division: `smull {lr:r4}, #0x66666667; asrs sign; rsb ... asr #1` is
//     the magic multiply-shift-fixup for SIGNED division by 5 (the
//     decompiler resolves it to `__aeabi_idiv(x, 5)`); C++ `x / 5` is
//     byte-identical (truncation toward zero). Reachable inputs are
//     c<<7 / c<<5 with c in 0..5 → a1 in {0,25,51,76,102,128}, a2 in
//     {0,6,12,19,25,32}.
//   * Brightness clamp: `cmp r?,#5; it ge; mov.ge r?,#5` is an UNSIGNED
//     clamp (GE = CF=0): c = ((u32)cnt <= 5u) ? cnt : 5. In the reachable
//     flow cnt >= 1 here, so signed/unsigned coincide — the port keeps the
//     unsigned form (matching the dispbright port's convention).
//   * The colour NEON chain (vdup.32 → vshr.s64 #0x20 → vshl.I64 #0x18 →
//     vmov/vorr) sign-extends a into 64 bits and shifts left 24 with wrap:
//     d17 = (uint64_t)(int64_t)a << 24; word4 = (u32)d17 | mask;
//     word5 = (u32)(d17 >> 32) | 0. Reused from dispbright_detail::
//     neonBrightWords (identical instruction sequence).
//   * Position ramps are ×10 chains: `add.w r,r,r,lsl #2` (×5) then
//     `lsl.w r,r,#1` (×10) then `sub #0x8f` / `sub #0x91`.
//   * EraseFunc's end-of-erase test is `adds r3,#0x14; itt lt; ...` —
//     signed (cnt + 0x14) < 0, i.e. cnt < -0x14 (-20): CarLightMode2 = 2.
//   * BrightFunc's end-of-ramp test is `cmp #0x78; itt gt`: cnt > 0x78:
//     CarLightMode = 2.
//   * The two mode words are written through the record base
//     (0x5bc5f8 + 0x60/0x64), NOT the state block — they ARE
//     GameState::carLightMode/carLightMode2 (0x5bc65c/0x5bc658).
//
// ── Porting conventions (matching dispbright.h / conductor_ui.h) ──────────
//   * Byte-exact = the behaviour: control flow + the exact operation
//     sequence, arguments and store order.
//   * getTxmDatHead (0x213ffc) and entryFastSprite1 (0x1ac0c4) are the
//     already-ported functions in gamelogic/native_ports.h (defined later
//     in that header: ~line 2374 / ~line 11011) — forward-declared here
//     and CALLED, not reimplemented (the established top-block pattern;
//     cf. the fwd decls at native_ports.h:2288-2290). Both self-guard on
//     the session (null gameSpMan → null head; no entry1 pool → no-op),
//     so the handlers are safe in the headless test.
//   * DenOnLight (0x1b5eac) / DenOffLight (0x1b5ebc) — the clean-room
//     dgf::denconLight(bool) (platform/controller_feedback.h, the
//     documented no-ops at 0x1b5ead/0x1b5ebd).
//   * The 0x6d4610 state block is a file-static mirror (carLightState());
//     recLight (0x5bc5f8) is a bindable slot pointer (null-guarded: the
//     record writes are skipped unbound and the draw passes a null record
//     — safe because entryFastSprite1 exits before touching reg when the
//     session has no entry1 pool); recBright reuses the existing shared
//     0x5bc628 seam (dispbright_detail::p_rsp).
//   * The carLightTrace() observation seam (CarLightTraceLog + accessor)
//     is OWNED by this header (moved here from the native_ports.h stub
//     block — same namespace dgf, same fields seq/lastArg/n, same
//     semantics: each handler entry appends its original address, records
//     the argument and bumps n; seq capped at 8).
//
// ── Cutover (applied to gamelogic/native_ports.h as ONE change) ───────────
//   1. Top include block (after the dispbright.h line, ~line 131):
//        #include "../graphics/car_light_funcs.h"
//   2. Delete the CarLightTraceLog struct + carLightTrace() (~lines
//      3713-3720) — provided here now (same type, same namespace).
//   3. Replace the six carLightHandler0-2 / brightCarLightHandler0-2 stub
//      bodies with forwarders to gfx::carLightFunc0-2 /
//      gfx::brightCarLightFunc0-2 (the tables + ProcCarLight are unchanged).
//   4. tests/carlight_test.cpp test 7 seeds the out counter mid-animation
//      (carLightState().out = 10): with the real handlers a frame at the
//      fade-out FLOOR (out = 0) writes CarLightMode = -1 — the original's
//      endpoint transition, which the stub-era "modes untouched" premise
//      cannot observe. A follow-up scenario locks the endpoint writes.
#pragma once

#include <cstdint>

namespace dgf {
namespace gfx {

// Forward declarations: gamelogic/native_ports.h includes this header in
// its top block, and its six carLightHandler0-2 / brightCarLightHandler0-2
// forwarders call these functions — the names must be visible when those
// bodies are parsed (in the direct-include order this header is the entry
// point, so the forwarders are parsed before the definitions below).
inline void carLightFunc0(int arg);        // 0x1cc309
inline void carLightFunc1(int arg);        // 0x1cc5d1
inline void carLightFunc2(int arg);        // 0x1cc4c9
inline void brightCarLightFunc0(int arg);  // 0x1cc3d9
inline void brightCarLightFunc1(int arg);  // 0x1cc72d
inline void brightCarLightFunc2(int arg);  // 0x1cc369

}  // namespace gfx
}  // namespace dgf

#include "../gamelogic/game_loop.h"            // GameState, RegSprite,
                                               // nativeGameSession (core_types.h)
#include "../platform/controller_feedback.h"   // denconLight (DenOnLight/DenOffLight)
#include "dispbright.h"                        // dispbright_detail::{p_rsp (0x5bc628), neonBrightWords}

namespace dgf {

// Forward declarations: the already-ported sprite-layer primitives, defined
// later in gamelogic/native_ports.h (the header that includes this one) —
// getTxmDatHead at ~line 2374, entryFastSprite1 at ~line 11011. Called, not
// reimplemented (the established top-block pattern; cf. native_ports.h
// 2288-2290, which fwd-declares the same family).
inline void* getTxmDatHead(const void* pkg, int i);
inline void* entryFastSprite1(void* win, void* tex, const RegSprite* reg);

// Observation seam for the six car-light handlers: each handler entry
// appends its original address to seq and records the argument. (Moved
// here from the native_ports.h stub block — the ported handlers own it.)
struct CarLightTraceLog {
  int seq[8] = {};   // original entry addresses, in dispatch order
  int n = 0;         // number of handler entries observed (seq capped at 8)
  int lastArg = 0;   // r0 of the most recent dispatch
};
inline CarLightTraceLog& carLightTrace() { static CarLightTraceLog t; return t; }

namespace gfx {

// ── The 0x6d4610 state block mirror (file-static) ────────────────────────
struct CarLightState {
    int32_t in        = 0;  // +0x00 = 0x6d4610 InFunc_CarLight
    int32_t outBright = 0;  // +0x04 = 0x6d4614 OutFunc_BrightCarLight
    int32_t inBright  = 0;  // +0x08 = 0x6d4618 InBrightFunc_CarLight
    int32_t out       = 0;  // +0x0C = 0x6d461C OutFunc_CarLight
    int32_t bright    = 0;  // +0x10 = 0x6d4620 BrightFunc_CarLight
    int32_t erase     = 0;  // +0x14 = 0x6d4624 EraseFunc_BrightCarLight
};
inline CarLightState& carLightState() {
    static CarLightState st;  // the 0x6d4610 mirror
    return st;
}

// 0x5bc5f8 recLight — the shared _regsprite static (44 bytes, 0x5bc5f8..0x5bc623).
// Initial words from the original's static data (memory reads of 0x5bc5f8..0x5bc61f
// and 0x5bc618..0x5bc623): +0x00 flags 0x8000 (bit 0 clear: the fast top-left
// pivot), +0x04 prio 0x32, +0x08 x 0xc8 and +0x0c y 0x64 (both overwritten by
// every handler before use: x from the slide, y = 0x5a), +0x10 colour 0x80808080
// (opaque, neutral tint), +0x14 0, +0x18 0, +0x1c 0, +0x20 0x1000, +0x24 0x1000,
// +0x28 0 (the fixed 0x1000 scale words).
inline uint32_t recLightWords[11] = {0x8000u, 0x32u, 0xc8u, 0x64u, 0x80808080u,
                                     0u, 0u, 0u, 0x1000u, 0x1000u, 0u};
inline uint32_t* p_rspLight = recLightWords;

// ── 0x1cc309 CarLight_Func[0] — InFunc_CarLight ──────────────────────────
// Lights-in ramp: while cnt < 10 it increments and the 0x118 sprite rises
// (y = cnt*10 - 0x8f: cnt 1..10 → -0x7f..-0x2b); at the ceiling it holds
// cnt = 10, y = -0x2b. arg == -1 is the init/reset call (cnt = 0, no draw).
//
//   0x1cc308 adds r0,#1 / beq          arg+1 == 0 → reset
//   0x1cc326 cmp r0,#9 / itet le       le: cnt++; y = cnt*10-0x8f
//                                     gt: cnt = 10; y = -0x2b (mvn #0x2a)
//   0x1cc332 str cnt; 0x1cc340 bl 0x213ffc (0x118)
//   0x5bc604 = 0x5a; 0x5bc600 = y      (decompile store order)
//   bl 0x1ac0c4 (0, head, &recLight)
inline void carLightFunc0(int arg) {
    auto& tr = carLightTrace();  // the observation seam (test-locked)
    if (tr.n < 8) tr.seq[tr.n] = 0x1cc309;
    tr.lastArg = arg; ++tr.n;
    int32_t& cnt = carLightState().in;  // 0x6d4610
    if (arg == -1) { cnt = 0; return; }
    int32_t y;
    if (cnt < 10) {  // 0x1cc328..3e (cmp #9, itet le)
        ++cnt;
        y = cnt * 10 - 0x8f;
    } else {
        cnt = 10;
        y = -0x2b;
    }
    auto* s = nativeGameSession();
    void* head = getTxmDatHead(s ? s->gameSpMan : nullptr, 0x118);  // 0x1cc340
    if (p_rspLight) {
        p_rspLight[3] = 0x5au;                      // 0x5bc604
        p_rspLight[2] = static_cast<uint32_t>(y);   // 0x5bc600
    }
    // The in-cab box sprite is drawn in the cab AND the exterior view (the original's exterior frame, ViewType 3, lane run ext2,
    // shows the same native silver box with the lit lamp ring as the cab frame: carLightFunc0 has no ViewType test) and not
    // during the coupling walk (mainMapMode JoinMap: main.cpp:2503-2545, game_loop.h:2330-2352). The ramp state above
    // advances in every view. No session (test harness) keeps the draw. The walk keeps master's quad box (gl_renderer.h block 12).
    if (!s || s->mainMapMode != MainMapMode::JoinMap) {
        entryFastSprite1(nullptr, head,
            p_rspLight ? reinterpret_cast<const RegSprite*>(p_rspLight) : nullptr);
    }
}

// ── 0x1cc5d1 CarLight_Func[1] — BrightFunc_CarLight ──────────────────────
// The departure/door-closed full-brightness lamp: on its FIRST frame
// (cnt == 0) it calls DenOnLight (0x1b5eac), then every frame draws the
// 0x118 headlight pinned at y = -0x2b plus a 2-sprite brightness ramp
// (0x119 / 0x117) whose colour words fade in over the first 5 frames
// (a1 = (min(cnt,5) << 7) / 5, a2 = (min(cnt,5) << 5) / 5). After 0x78
// frames (cnt > 0x78) it switches CarLightMode to 2. arg == -1 resets
// (cnt = 0, no draw).
//
//   0x1cc5e4 ldr cnt; 0x1cc5e8 cmp #0 / beq → 0x1cc714 bl 0x1b5eac (DenOnLight)
//   0x1cc5fe cnt++; 0x1cc612 bl 0x213ffc (0x118)
//   0x5bc600 = -0x2b (mvn #0x2a @0x1cc620); 0x5bc604 = 0x5a (@0x1cc62c)
//   bl 0x1ac0c4
//   c = clamp(cnt, 5) unsigned (0x1cc640..44); a1 = (c << 7) / 5
//   (0x1cc646..6e, the 0x66666667 magic); NEON colour → recBright words 4/5
//   (vstr.64 d17,[r8,#0x40] @0x1cc674)
//   0x1cc678 bl 0x213ffc (0x119): recBright w3=0x5a, w2=-0x2b, w0=0x8000,
//   w1=0x31 → bl 0x1ac0c4
//   a2 = (c << 5) / 5 (0x1cc69c..b4); NEON colour → words 4/5 (strd @0x1cc6cc)
//   0x1cc6d2 bl 0x213ffc (0x117): recBright w0=0x40008000, w2=-0x2d,
//   w3=99, w1=0x30 → bl 0x1ac0c4
//   0x1cc704 cmp cnt,#0x78 / itt gt → CarLightMode (0x5bc65c) = 2
inline void carLightFunc1(int arg) {
    auto& tr = carLightTrace();
    if (tr.n < 8) tr.seq[tr.n] = 0x1cc5d1;
    tr.lastArg = arg; ++tr.n;
    int32_t& cnt = carLightState().bright;  // 0x6d4620
    if (arg == -1) { cnt = 0; return; }
    if (cnt == 0) denconLight(true);  // 0x1cc714 bl 0x1b5eac DenOnLight
    ++cnt;  // 0x1cc5fe
    auto* s = nativeGameSession();
    void* gamespman = s ? s->gameSpMan : nullptr;
    // sprite 1: 0x118 headlight, pinned y = -0x2b
    void* head = getTxmDatHead(gamespman, 0x118);  // 0x1cc612
    if (p_rspLight) {
        p_rspLight[2] = 0xffffffd5u;  // 0x5bc600 (-0x2b)
        p_rspLight[3] = 0x5au;        // 0x5bc604
    }
    entryFastSprite1(nullptr, head,
        p_rspLight ? reinterpret_cast<const RegSprite*>(p_rspLight) : nullptr);
    // the brightness ramp (c = min(cnt, 5), the unsigned clamp)
    const int32_t c = (static_cast<uint32_t>(cnt) <= 5u) ? cnt : 5;
    const int32_t a1 = (c << 7) / 5;  // 0x1cc646..6e
    uint32_t lo = 0, hi = 0;
    dispbright_detail::neonBrightWords(a1, lo, hi);
    uint32_t* pb = dispbright_detail::p_rsp;  // recBright, 0x5bc628 (shared)
    if (pb) {
        pb[4] = lo | 0x808080u;  // 0x5bc638
        pb[5] = hi | 0u;         // 0x5bc63C
    }
    // sprite 2: 0x119
    head = getTxmDatHead(gamespman, 0x119);  // 0x1cc678
    if (pb) {
        pb[3] = 0x5au;            // 0x5bc634
        pb[2] = 0xffffffd5u;      // 0x5bc630 (-0x2b)
        pb[0] = 0x8000u;          // 0x5bc628
        pb[1] = 0x31u;            // 0x5bc62C
    }
    entryFastSprite1(nullptr, head,
        pb ? reinterpret_cast<const RegSprite*>(pb) : nullptr);
    const int32_t a2 = (c << 5) / 5;  // 0x1cc69c..b4
    dispbright_detail::neonBrightWords(a2, lo, hi);
    if (pb) {
        pb[4] = lo | 0x104040u;  // 0x5bc638
        pb[5] = hi | 0u;         // 0x5bc63C
    }
    // sprite 3: 0x117
    head = getTxmDatHead(gamespman, 0x117);  // 0x1cc6d2
    if (pb) {
        pb[0] = 0x40008000u;    // 0x5bc628
        pb[2] = 0xffffffd3u;    // 0x5bc630 (-0x2d)
        pb[3] = 0x63u;          // 0x5bc634 (99)
        pb[1] = 0x30u;          // 0x5bc62C
    }
    entryFastSprite1(nullptr, head,
        pb ? reinterpret_cast<const RegSprite*>(pb) : nullptr);
    if (cnt > 0x78 && s) s->carLightMode = 2;  // 0x1cc704..0a, 0x5bc65c
}

// ── 0x1cc4c9 CarLight_Func[2] — OutFunc_CarLight ─────────────────────────
// The normal-mode fade-out: the counter (starting at 10 on the -1 reset)
// decrements each frame and the three sprites descend together — 0x118 at
// y1 = cnt*10 - 0x8f, 0x119 at y1, 0x117 at y2 = cnt*10 - 0x91 (all holding
// the -0x8f/-0x91 offsets at the floor). The 0x119/0x117 colour pairs are
// CONSTANT (0x80808080/0 and 0x20104040/0 — the second pair loaded from
// the literal pool at 0x1cc5c8). When the counter reaches 0 (new <= 0,
// `itt le` @0x1cc5a6) it sets CarLightMode = -1.
//
//   0x1cc4e0 ldr old; 0x1cc4f6 cmp #0 / itete gt
//     gt: new = old-1; y1 = new*10-0x8f; y2 = new*10-0x91
//     le: new = 0;     y1 = -0x8f;      y2 = -0x91
//   0x1cc512 str new; 0x1cc528 bl 0x213ffc (0x118)
//   0x5bc600 = y1 (@0x1cc532); 0x5bc604 = 0x5a (@0x1cc536); bl 0x1ac0c4
//   strd {0x80808080, 0} → words 4/5 (@0x1cc53e)
//   0x1cc54e bl 0x213ffc (0x119): w0=0x8000, w1=0x31, w3=0x5a, w2=y1
//   bl 0x1ac0c4; strd {0x20104040, 0} (literal pool 0x1cc5c8, @0x1cc57a)
//   0x1cc580 bl 0x213ffc (0x117): w0=0x40008000, w3=99, w1=0x30, w2=y2
//   bl 0x1ac0c4; 0x1cc5a4 cmp new,#0 / itt le → CarLightMode = -1
inline void carLightFunc2(int arg) {
    auto& tr = carLightTrace();
    if (tr.n < 8) tr.seq[tr.n] = 0x1cc4c9;
    tr.lastArg = arg; ++tr.n;
    int32_t& cnt = carLightState().out;  // 0x6d461C
    if (arg == -1) { cnt = 10; return; }  // 0x1cc5b2..bc
    int32_t y1, y2;
    if (cnt < 1) {  // 0x1cc4f6..24 (cmp #0, itete gt)
        cnt = 0;
        y1 = -0x8f;
        y2 = -0x91;
    } else {
        --cnt;
        y1 = cnt * 10 - 0x8f;
        y2 = cnt * 10 - 0x91;
    }
    auto* s = nativeGameSession();
    void* gamespman = s ? s->gameSpMan : nullptr;
    void* head = getTxmDatHead(gamespman, 0x118);  // 0x1cc528
    if (p_rspLight) {
        p_rspLight[2] = static_cast<uint32_t>(y1);  // 0x5bc600
        p_rspLight[3] = 0x5au;                      // 0x5bc604
    }
    entryFastSprite1(nullptr, head,
        p_rspLight ? reinterpret_cast<const RegSprite*>(p_rspLight) : nullptr);
    uint32_t* pb = dispbright_detail::p_rsp;
    if (pb) {
        pb[4] = 0x80808080u;  // 0x5bc638
        pb[5] = 0u;           // 0x5bc63C
    }
    head = getTxmDatHead(gamespman, 0x119);  // 0x1cc54e
    if (pb) {
        pb[0] = 0x8000u;                    // 0x5bc628
        pb[1] = 0x31u;                      // 0x5bc62C
        pb[2] = static_cast<uint32_t>(y1);  // 0x5bc630
        pb[3] = 0x5au;                      // 0x5bc634
    }
    entryFastSprite1(nullptr, head,
        pb ? reinterpret_cast<const RegSprite*>(pb) : nullptr);
    if (pb) {
        pb[4] = 0x20104040u;  // 0x5bc638 (literal pool 0x1cc5c8)
        pb[5] = 0u;           // 0x5bc63C
    }
    head = getTxmDatHead(gamespman, 0x117);  // 0x1cc580
    if (pb) {
        pb[0] = 0x40008000u;            // 0x5bc628
        pb[2] = static_cast<uint32_t>(y2);  // 0x5bc630
        pb[3] = 0x63u;                  // 0x5bc634 (99)
        pb[1] = 0x30u;                  // 0x5bc62C
    }
    entryFastSprite1(nullptr, head,
        pb ? reinterpret_cast<const RegSprite*>(pb) : nullptr);
    if (cnt < 1 && s) s->carLightMode = -1;  // 0x1cc5a4..ac, 0x5bc65c
}

// ── 0x1cc3d9 BrightCarLight_Func[0] — InBrightFunc_CarLight ──────────────
// The bright-mode 3-sprite fade-in: while cnt < 10 the sprites rise
// (y1 = cnt*10 - 0x8f for 0x118/0x119, y2 = cnt*10 - 0x91 for 0x117); at
// the ceiling it holds cnt = 10 with y1 = -0x2b / y2 = -0x2d. The 0x119 /
// 0x117 colour pairs are the constants 0x80808080/0 and 0x20104040/0
// (the second from the literal pool at 0x1cc4c0). No mode transition.
// arg == -1 resets (cnt = 0, no draw).
//
//   0x1cc3f4 ldr old; 0x1cc408 cmp #9 / itete le
//     le: new = old+1; y1 = new*10-0x8f; y2 = new*10-0x91
//     gt: new = 10;    y1 = -0x2b;      y2 = -0x2d
//   0x1cc422 str new; 0x1cc432 bl 0x213ffc (0x118)
//   0x5bc600 = y1; 0x5bc604 = 0x5a; bl 0x1ac0c4
//   strd {0x80808080, 0} (w4/w5); 0x1cc456 bl (0x119):
//   w0=0x8000, w1=0x31, w3=0x5a, w2=y1; bl 0x1ac0c4
//   strd {0x20104040, 0} (literal pool 0x1cc4c0); 0x1cc486 bl (0x117):
//   w2=y2, w0=0x40008000, w3=99, w1=0x30; b.w 0x1ac0c4 (TAIL)
inline void brightCarLightFunc0(int arg) {
    auto& tr = carLightTrace();
    if (tr.n < 8) tr.seq[tr.n] = 0x1cc3d9;
    tr.lastArg = arg; ++tr.n;
    int32_t& cnt = carLightState().inBright;  // 0x6d4618
    if (arg == -1) { cnt = 0; return; }  // 0x1cc4ac..b6
    int32_t y1, y2;
    if (cnt < 10) {  // 0x1cc408..2e (cmp #9, itete le)
        ++cnt;
        y1 = cnt * 10 - 0x8f;
        y2 = cnt * 10 - 0x91;
    } else {
        cnt = 10;
        y1 = -0x2b;
        y2 = -0x2d;
    }
    auto* s = nativeGameSession();
    void* gamespman = s ? s->gameSpMan : nullptr;
    void* head = getTxmDatHead(gamespman, 0x118);  // 0x1cc432
    if (p_rspLight) {
        p_rspLight[2] = static_cast<uint32_t>(y1);  // 0x5bc600
        p_rspLight[3] = 0x5au;                      // 0x5bc604
    }
    entryFastSprite1(nullptr, head,
        p_rspLight ? reinterpret_cast<const RegSprite*>(p_rspLight) : nullptr);
    uint32_t* pb = dispbright_detail::p_rsp;
    if (pb) {
        pb[4] = 0x80808080u;  // 0x5bc638
        pb[5] = 0u;           // 0x5bc63C
    }
    head = getTxmDatHead(gamespman, 0x119);  // 0x1cc456
    if (pb) {
        pb[0] = 0x8000u;                    // 0x5bc628
        pb[1] = 0x31u;                      // 0x5bc62C
        pb[2] = static_cast<uint32_t>(y1);  // 0x5bc630
        pb[3] = 0x5au;                      // 0x5bc634
    }
    entryFastSprite1(nullptr, head,
        pb ? reinterpret_cast<const RegSprite*>(pb) : nullptr);
    if (pb) {
        pb[4] = 0x20104040u;  // 0x5bc638 (literal pool 0x1cc4c0)
        pb[5] = 0u;           // 0x5bc63C
    }
    head = getTxmDatHead(gamespman, 0x117);  // 0x1cc486
    if (pb) {
        pb[2] = static_cast<uint32_t>(y2);  // 0x5bc630
        pb[0] = 0x40008000u;               // 0x5bc628
        pb[3] = 0x63u;                     // 0x5bc634 (99)
        pb[1] = 0x30u;                     // 0x5bc62C
    }
    entryFastSprite1(nullptr, head,
        pb ? reinterpret_cast<const RegSprite*>(pb) : nullptr);
}

// ── 0x1cc72d BrightCarLight_Func[1] — EraseFunc_BrightCarLight ───────────
// The bright-mode erase (the lamp-off fade): the counter starts at 6 (the
// -1 reset value). On the frame cnt == 6 it calls DenOffLight (0x1b5ebc).
// Every frame the 0x118 headlight draws pinned at y = -0x2b; while cnt > 0
// (after the decrement, signed) the 0x119/0x117 ramp sprites draw with the
// brightness colours at c = min(cnt, 5) (a1 = (c<<7)/5, a2 = (c<<5)/5).
// When cnt < -0x14 (-20) it switches CarLightMode2 to 2.
//
//   0x1cc740 ldr old; 0x1cc742 cmp #6 / beq → 0x1cc884 bl 0x1b5ebc (DenOffLight)
//   0x1cc754 cnt--; 0x1cc76a bl 0x213ffc (0x118)
//   0x5bc600 = -0x2b (@0x1cc774); 0x5bc604 = 0x5a (@0x1cc778); bl 0x1ac0c4
//   0x1cc78a cmp new,#0 / ble skip
//     c = min(new,5) unsigned; a1 = (c<<7)/5; NEON → words 4/5 (0x1cc7d6)
//     0x1cc7da bl (0x119): w2=-0x2b, w3=0x5a, w0=0x8000, w1=0x31; bl 0x1ac0c4
//     a2 = (c<<5)/5; NEON → words 4/5 (0x1cc82e)
//     0x1cc834 bl (0x117): w0=0x40008000, w2=-0x2d, w3=99, w1=0x30; bl 0x1ac0c4
//   0x1cc866 ldr new; adds #0x14 / itt lt → CarLightMode2 (0x5bc658) = 2
inline void brightCarLightFunc1(int arg) {
    auto& tr = carLightTrace();
    if (tr.n < 8) tr.seq[tr.n] = 0x1cc72d;
    tr.lastArg = arg; ++tr.n;
    int32_t& cnt = carLightState().erase;  // 0x6d4624
    if (arg == -1) { cnt = 6; return; }  // 0x1cc876..80
    if (cnt == 6) denconLight(false);  // 0x1cc884 bl 0x1b5ebc DenOffLight
    --cnt;  // 0x1cc754
    auto* s = nativeGameSession();
    void* gamespman = s ? s->gameSpMan : nullptr;
    void* head = getTxmDatHead(gamespman, 0x118);  // 0x1cc76a
    if (p_rspLight) {
        p_rspLight[2] = 0xffffffd5u;  // 0x5bc600 (-0x2b)
        p_rspLight[3] = 0x5au;        // 0x5bc604
    }
    entryFastSprite1(nullptr, head,
        p_rspLight ? reinterpret_cast<const RegSprite*>(p_rspLight) : nullptr);
    uint32_t* pb = dispbright_detail::p_rsp;
    if (cnt > 0) {  // 0x1cc78a (signed, after the decrement)
        const int32_t c = (static_cast<uint32_t>(cnt) <= 5u) ? cnt : 5;
        const int32_t a1 = (c << 7) / 5;  // 0x1cc79c..c4
        uint32_t lo = 0, hi = 0;
        dispbright_detail::neonBrightWords(a1, lo, hi);
        if (pb) {
            pb[4] = lo | 0x808080u;  // 0x5bc638
            pb[5] = hi | 0u;         // 0x5bc63C
        }
        head = getTxmDatHead(gamespman, 0x119);  // 0x1cc7da
        if (pb) {
            pb[2] = 0xffffffd5u;    // 0x5bc630 (-0x2b)
            pb[3] = 0x5au;          // 0x5bc634
            pb[0] = 0x8000u;        // 0x5bc628
            pb[1] = 0x31u;          // 0x5bc62C
        }
        entryFastSprite1(nullptr, head,
            pb ? reinterpret_cast<const RegSprite*>(pb) : nullptr);
        const int32_t a2 = (c << 5) / 5;  // 0x1cc80e..16
        dispbright_detail::neonBrightWords(a2, lo, hi);
        if (pb) {
            pb[4] = lo | 0x104040u;  // 0x5bc638
            pb[5] = hi | 0u;         // 0x5bc63C
        }
        head = getTxmDatHead(gamespman, 0x117);  // 0x1cc834
        if (pb) {
            pb[0] = 0x40008000u;    // 0x5bc628
            pb[2] = 0xffffffd3u;    // 0x5bc630 (-0x2d)
            pb[3] = 0x63u;          // 0x5bc634 (99)
            pb[1] = 0x30u;          // 0x5bc62C
        }
        entryFastSprite1(nullptr, head,
            pb ? reinterpret_cast<const RegSprite*>(pb) : nullptr);
    }
    if (cnt < -0x14 && s) s->carLightMode2 = 2;  // 0x1cc866..6c, 0x5bc658
}

// ── 0x1cc369 BrightCarLight_Func[2] — OutFunc_BrightCarLight ─────────────
// The bright-mode 1-sprite fade-out: the counter (10 on the -1 reset)
// decrements each frame and the 0x118 headlight descends (y = cnt*10 - 0x8f,
// holding -0x8f at the floor). When the counter reaches 0 (new <= 0,
// `itt le` @0x1cc3c0) it sets CarLightMode2 = -1.
//
//   0x1cc382 ldr old; 0x1cc38e cmp #0 / itete gt
//     gt: new = old-1; y = new*10-0x8f
//     le: new = 0;     y = -0x8f
//   0x1cc3a0 str new; 0x1cc3a8 bl 0x213ffc (0x118)
//   0x5bc604 = 0x5a (@0x1cc3b4); 0x5bc600 = y (@0x1cc3b6); bl 0x1ac0c4
//   0x1cc3be ldr new; cmp #0 / itt le → CarLightMode2 (0x5bc658) = -1
inline void brightCarLightFunc2(int arg) {
    auto& tr = carLightTrace();
    if (tr.n < 8) tr.seq[tr.n] = 0x1cc369;
    tr.lastArg = arg; ++tr.n;
    int32_t& cnt = carLightState().outBright;  // 0x6d4614
    if (arg == -1) { cnt = 10; return; }  // 0x1cc3ca..d4
    int32_t y;
    if (cnt < 1) {  // 0x1cc390..a6 (cmp #0, itete gt)
        cnt = 0;
        y = -0x8f;
    } else {
        --cnt;
        y = cnt * 10 - 0x8f;
    }
    auto* s = nativeGameSession();
    void* head = getTxmDatHead(s ? s->gameSpMan : nullptr, 0x118);  // 0x1cc3a8
    if (p_rspLight) {
        p_rspLight[3] = 0x5au;                      // 0x5bc604 (first)
        p_rspLight[2] = static_cast<uint32_t>(y);   // 0x5bc600
    }
    entryFastSprite1(nullptr, head,
        p_rspLight ? reinterpret_cast<const RegSprite*>(p_rspLight) : nullptr);
    if (cnt < 1 && s) s->carLightMode2 = -1;  // 0x1cc3be..c6, 0x5bc658
}

}  // namespace gfx
}  // namespace dgf
