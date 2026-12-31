// src/graphics/init_all_train_model.h — the byte-exact port of
// initAllTrainModel (0x1b38a1), the train-model one-time setup. It has two
// phases: (1) default the missing train-model lengths — for every record of
// the 514-record trainmdl table (getTrainMdl(0), 0xb4 stride), the float
// length field at +0x20 is set to 10.0f when it is exactly 0.0f; (2) the
// 3-slot window-group walk — for each of the 3 _trainsys slots (base
// 0x6d0ce8, 0x2ac stride) claim a fresh window group via
// WgpEntry(-1, 1, 8), store the slot pointer into the train slot at +0x1b8
// (the wgpGroup token), then WinSetClearType(WgpGetWin0(group), 0); finally
// tail-call initBriTrain(-1).
//
// Source of truth: Ghidra program `dgf` — initAllTrainModel @ 0x1b38a1
// (Thumb; the disassembly lists the entry at 0x1b38a0, 39 instructions, body
// to 0x1b3912 inclusive of the tail `b.w`). Raw disassembly (GROUND TRUTH)
// verified instruction-by-instruction:
//
//   001b38a0: push {r3,r4,r5,lr}
//   001b38a2: bl 0x001b5c10        │ getTrainMdlMax() -> r0
//   001b38a6: mov r4, r0           │ r4 = max (record count)
//   001b38a8: movs r0, #0x0
//   001b38aa: bl 0x001b5bc0        │ getTrainMdl(0) -> r0 (table base)
//   001b38ae: cmp r4, #0x0
//   001b38b0: ble 0x001b38d8       │ max <= 0 -> skip the length loop
//   001b38b2: movs r1, #0x0        ┐
//   001b38ba: movt r1, #0x4120     ┘ r1 = 0x41200000 = 10.0f bits (LOAD ONCE)
//   001b38b4: add.w r3, r0, #0x20  │ r3 = base + 0x20 (first length field)
//   001b38b8: movs r2, #0x0        │ r2 = i = 0
//   001b38be: vldr.32 s15, [r3]    │ f = *(float*)(base + 0x20 + i*0xb4)
//   001b38c2: adds r2, #0x1        │ i++  (BEFORE the compare/store — the
//   001b38c4: adds r3, #0xb4       │ slot advance happens FIRST, the store
//                                  │   below uses [r3, #-0xb4])
//   001b38c6: vcmpe.f32 s15, #0    │ f == 0.0f (IEEE: -0.0f == 0.0f is TRUE;
//   001b38ca: vmrs apsr, fpscr     │   NaN == 0.0f is FALSE)
//   001b38ce: it eq
//   001b38d0: str.w.eq r1, [r3,#-0xb4]  │ if f == 0.0f: *(r3 - 0xb4) = 10.0f
//   001b38d4: cmp r2, r4
//   001b38d6: bne 0x001b38be       │ (loop while i != max)
//   ── window-group walk (3 slots) ───────────────────────────────────────────
//   001b38d8: movw r4, #0xce8      ┐
//   001b38dc: movt r4, #0x6d       ┘ r4 = 0x6d0ce8 (&_trainsys)
//   001b38e0: addw r5, r4, #0x804  │ r5 = 0x6d14ec (end sentinel = base+0x804;
//                                  │   the loop runs EXACTLY 3 times, stride
//                                  │   0x2ac — 0x804 / 0x2ac == 3)
//   001b38e4: movs r1, #0x1        │ arg1 = 1  (kind)
//   001b38e6: movs r2, #0x8        │ arg2 = 8  (count)
//   001b38e8: mov.w r0, #0xffffffff │ arg0 = -1 (index)
//   001b38ec: add.w r4, r4, #0x2ac │ r4 += 0x2ac (advance BEFORE the call; the
//                                  │   store below uses [r4, #-0xf4], so the
//                                  │   per-slot write lands at +0x1b8)
//   001b38f0: bl 0x002244b0        │ WgpEntry(-1, 1, 8) -> r0 (the WgpSlot*)
//   001b38f4: mov r3, r0           │ r3 = slot
//   001b38f6: ldr r0, [r0,#0x0]    │ r0 = slot->group (H_WINGROUP*)
//   001b38f8: str.w r3, [r4,#-0xf4] │ trainsys[k*0x2ac + 0x1b8] = slot
//   001b38fc: bl 0x00196e1c        │ WgpGetWin0(slot->group) -> r0
//   001b3900: movs r1, #0x0        │ arg1 = 0 (clear type)
//   001b3902: bl 0x00195d20        │ WinSetClearType(win, 0)
//   001b3906: cmp r4, r5
//   001b3908: bne 0x001b38e4
//   ── tail ───────────────────────────────────────────────────────────────────
//   001b390a: mov.w r0, #0xffffffff │ r0 = -1
//   001b390e: pop.w {r3,r4,r5,lr}
//   001b3912: b.w 0x001b1f70       │ TAIL CALL initBriTrain(-1)
//
// Decompiler output (control flow identical to the disassembly above):
//
//   void initAllTrainModel(void)
//   {
//     int max = getTrainMdlMax();        // 0x1b5c11 (the stub value: 0x202)
//     float *len = (float*)(getTrainMdl(0) + 0x20);  // 0x1b5bc1
//     if (max > 0)
//       for (int i = 0; i != max; ++i) {
//         if (*len == 0.0f) *len = 10.0f;   // 0x41200000 literal, loaded once
//         len += 0x2d;                       // 0xb4 bytes per record
//       }
//     for (uint32_t *slot = &_trainsys; slot + 0x2ac/4 != &_trainsys + 0x804/4;
//          slot += 0x2ac/4) {
//       WgpSlot *w = WgpEntry(-1, 1, 8);    // 0x2244b1
//       *slot = w;                          // +0x1b8 word (wgpGroup)
//       WinSetClearType(WgpGetWin0(w->group), 0);  // 0x196e1d / 0x195d21
//     }
//     initBriTrain(-1);                     // 0x1b1f71, TAIL call
//   }
//
// ── Callee side-effects (verified against their stubs / disassembly) ────────
//   getTrainMdlMax @ 0x1b5c11: int — the trainmdl record count (514 = 0x202
//     in the native_ports.h stub). Read-only.
//   getTrainMdl @ 0x1b5bc1:    void* — trainmdl slot (0xb4-stride records,
//     base 0x5715f4). The +0x20 float (the length, metres-scale) is the only
//     field touched here.
//   WgpEntry @ 0x2244b1:       WgpSlot* — claims a window-group slot (the
//     12-byte slot at 0x6f5b80, stride 0xc; +0x00 = H_WINGROUP*, +0x08 =
//     kind). Called with (-1, 1, 8) — "any slot, kind 1 (main), count 8".
//     The result POINTER (the slot, not the group) is what gets stored into
//     the _trainsys slot at +0x1b8.
//   WgpGetWin0 @ 0x196e1d:     H_WIN* — 3 instructions: `ldr r3,[r0,#8]`
//     (grp->winArray) then `ldr r0,[r3,#0]` (winArray[0]) — the double
//     indirection is INSIDE the callee, so the port's seam receives the
//     group pointer and returns the first window token.
//   WinSetClearType @ 0x195d21: void(H_WIN*, int) — the clear-type setter
//     (0 = none), called with (win, 0).
//   initBriTrain @ 0x1b1f71:   void(int) — the brush-train init, called
//     ONCE with -1, as the function's TAIL call (after the pop).
//
// ── Process-global layout (32-bit ARM, verified) ────────────────────────────
//   0x6d0ce8  _trainsys — 3 × 0x2ac-byte slots (the 0x6d14ec loop end is the
//     decompiler's `__getwindowgrp(_trainsys*,int)::filecnt`; the native
//     mirror is GameState::trainsys, getTrainSys stride 0x2ac). Field
//     +0x1b8 (the wgpGroup u32 token, mapped in src/graphics/window_train.h
//     TrainsysSlot::wgpGroup) = the WgpEntry slot pointer.
//   0x6d14ec  loop end sentinel (not a data field — base + 3*0x2ac).
//
// ── Porting conventions (matching auto_run_init.h / map_init.h) ─────────────
//  * The original is a 32-bit ARM binary; the 32-bit addresses above are the
//    audit trail. What is preserved byte-exactly is the BEHAVIOUR (control
//    flow + the exact sequence of operations and their arguments).
//  * The 6 callees are STATIC/functions: SEAMS — bindable function pointers.
//    The host binds them to the real native_ports.h targets (all 6 have
//    stubs there: getTrainMdlMax / getTrainMdl / WgpEntry / WgpGetWin0 /
//    WinSetClearType / initBriTrain); the byte-exact test binds recording
//    fixtures. An unbound seam is skipped (the original always calls).
//  * The _trainsys base (0x6d0ce8) is a SEAM: a bindable slot pointer the
//    host binds to &session->trainsys and the test binds to a fixture.
//  * Hardening (not in the original, noted per site): a null trainsys base /
//    an unbound WgpEntry yields a skipped window walk instead of a fault
//    (the original would fault on the null slot deref); the initBriTrain
//    tail call still runs. The 0.0f compare is IEEE-exact (vcmpe.f32 vs #0:
//    -0.0f matches, NaN does not) — plain C++ `== 0.0f` has the same
//    semantics. 10.0f is kept as the raw bit pattern 0x41200000 so the store
//    is bit-exact.
//
// ── UNBOUND in the host (not live setup) ────────────────────────────────────
//  The stub dgf::initAllTrainModel() in native_ports.h:5552 is replaced by a
//  forwarder to impl_initAllTrainModel at integration; the seams are bound
//  there (the real getTrainMdlMax/getTrainMdl/WgpEntry/WgpGetWin0/
//  WinSetClearType/initBriTrain in native_ports.h + &session->trainsys).
//  Until then the byte-exact test (tests/init_all_train_model_test.cpp) is
//  the only consumer; it supplies recording fixtures for every seam.

#pragma once

#include <cstdint>

namespace dgf {

namespace initalltrainmodel_detail {

// ── Function seams (original addresses, exact call shapes) ──────────────────
using GetTrainMdlMaxFn = int (*)();                     // 0x1b5c11
inline GetTrainMdlMaxFn s_getTrainMdlMax = nullptr;
inline void bindGetTrainMdlMax(GetTrainMdlMaxFn f) { s_getTrainMdlMax = f; }

using GetTrainMdlFn = void* (*)(int i);                 // 0x1b5bc1
inline GetTrainMdlFn s_getTrainMdl = nullptr;
inline void bindGetTrainMdl(GetTrainMdlFn f) { s_getTrainMdl = f; }

// 0x2244b1 — returns the 12-byte WgpSlot (the global slot table at 0x6f5b80,
// stride 0xc): +0x00 the H_WINGROUP*, +0x08 the kind arg. The result pointer
// is what gets stored into the _trainsys slot at +0x1b8.
using WgpEntryFn = void* (*)(int index, int kind, int count);
inline WgpEntryFn s_wgpEntry = nullptr;
inline void bindWgpEntry(WgpEntryFn f) { s_wgpEntry = f; }

// 0x196e1d — WgpGetWin0(group): group->winArray[0] (the double indirection is
// inside the callee: `ldr r3,[r0,#8]; ldr r0,[r3,#0]`).
using WgpGetWin0Fn = void* (*)(const void* group);
inline WgpGetWin0Fn s_wgpGetWin0 = nullptr;
inline void bindWgpGetWin0(WgpGetWin0Fn f) { s_wgpGetWin0 = f; }

using WinSetClearTypeFn = void (*)(void* win, int type);  // 0x195d21
inline WinSetClearTypeFn s_winSetClearType = nullptr;
inline void bindWinSetClearType(WinSetClearTypeFn f) {
    s_winSetClearType = f;
}

using InitBriTrainFn = void (*)(int index);             // 0x1b1f71
inline InitBriTrainFn s_initBriTrain = nullptr;
inline void bindInitBriTrain(InitBriTrainFn f) { s_initBriTrain = f; }

// ── Global-data seam (the _trainsys array base, 0x6d0ce8) ───────────────────
// The host binds this to &session->trainsys (the live 3 × 0x2ac array); the
// test binds it to a fixture holder. A null bound or a null bound value
// skips the walk (hardening; the original always dereferences the literal
// address).
inline void** p_trainsys = nullptr;                     // 0x6d0ce8
inline void bindTrainsys(void** base) { p_trainsys = base; }

// The 10.0f store literal (0x41200000, the movw/movt pair at 0x1b38b2/38ba)
// kept as a raw bit pattern so the store is bit-exact. 10.0f is exactly
// representable in binary32, so the float value 10.0f has these bits anyway.
constexpr uint32_t kDefaultLengthBits = 0x41200000u;    // 10.0f

}  // namespace initalltrainmodel_detail

// ── initAllTrainModel (0x1b38a1) — the byte-exact port ──────────────────────
// The operations in the ORIGINAL's address order. No parameter: the original
// reads only process-globals (never the session), so the impl takes none
// (the native_ports.h forwarder calls impl_initAllTrainModel() as-is).
inline void impl_initAllTrainModel() {
    namespace atm = initalltrainmodel_detail;

    // 001b38a2: bl getTrainMdlMax
    const int max = atm::s_getTrainMdlMax ? atm::s_getTrainMdlMax() : 0;

    // 001b38aa: bl getTrainMdl(0) — the call itself is UNCONDITIONAL (the
    // count check comes after both calls)
    void* base = atm::s_getTrainMdl ? atm::s_getTrainMdl(0) : nullptr;

    // 001b38ae/001b38b0: cmp r4,#0; ble — the length loop only for max > 0.
    // Hardening: the original would fault on a null base; the port skips.
    if (base != nullptr && max > 0) {
        // 0x1b38b4: r3 = base + 0x20; each record's length is +0xb4 (45
        // words) apart. r3 advances by 0xb4 and the store targets r3-0xb4.
        uint32_t* p =
            reinterpret_cast<uint32_t*>(
                static_cast<char*>(base) + 0x20);       // 0x1b38b4: r3
        for (int i = 0; i != max; ++i) {
            // 0x1b38be: vldr.32 s15, [r3] — read the length float
            const float f = *reinterpret_cast<const float*>(p);
            // 0x1b38c6..0x1b38d0: vcmpe.f32 s15,#0; vmrs; it eq; str.w.eq —
            // store 10.0f when f == 0.0f (IEEE: -0.0f matches, NaN does not)
            if (f == 0.0f)
                *reinterpret_cast<float*>(p) = 10.0f;   // 0x1b38d0
            p += 0xb4 / 4;                               // 0x1b38c4: r3 += 0xb4
        }
    }

    // 001b38d8..001b3908: the 3-slot window-group walk (0x6d0ce8 + k*0x2ac,
    // k = 0..2; end sentinel 0x6d14ec). Hardening: the original uses the
    // literal address unconditionally (a null base / unbound WgpEntry would
    // fault); the port skips the walk instead. The initBriTrain tail call
    // below still runs either way.
    if (atm::p_trainsys != nullptr && *atm::p_trainsys != nullptr &&
        atm::s_wgpEntry != nullptr) {
        char* ts = static_cast<char*>(*atm::p_trainsys);
        for (int k = 0; k < 3; ++k) {
            // 0x1b38e4..0x1b38f0: movs r1,#1; movs r2,#8; mov.w r0,#-1;
            // add.w r4,r4,#0x2ac; bl WgpEntry — the args are the immediates,
            // set before the call; the slot advance precedes it in the
            // original (irrelevant to the port's observable state)
            void* slot = atm::s_wgpEntry(-1, 1, 8);
            if (slot == nullptr) break;  // hardening (original would fault)
            // 0x1b38f6: ldr r0, [r0, #0] — the group pointer (slot +0x00; the
            // host's WgpSlot holds a full pointer at +0, map_init.h)
            const void* grp = *reinterpret_cast<const void**>(slot);
            // 0x1b38f8: str r3, [r4, #-0xf4] — the SLOT (as the original's
            // 32-bit word; the host TrainsysSlot::wgpGroup is a u32 token)
            // stored at +0x1b8 of this train slot
            *reinterpret_cast<uint32_t*>(ts + k * 0x2ac + 0x1b8) =
                static_cast<uint32_t>(reinterpret_cast<uintptr_t>(slot));
            // 0x1b38fc: bl WgpGetWin0(slot->group)
            void* win = atm::s_wgpGetWin0 ? atm::s_wgpGetWin0(grp) : nullptr;
            // 0x1b3900/0x1b3902: movs r1,#0; bl WinSetClearType(win, 0)
            if (atm::s_winSetClearType) atm::s_winSetClearType(win, 0);
        }
    }

    // 0x1b390a..0x1b3912: mov.w r0,#-1; pop; b.w initBriTrain — the TAIL
    // call, exactly once, after the walk (the original returns via it).
    if (atm::s_initBriTrain) atm::s_initBriTrain(-1);
}

}  // namespace dgf
