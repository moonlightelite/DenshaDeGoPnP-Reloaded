// src/graphics/free_car_event_tbl.h — the byte-exact port of freeCarEventTbl
// (0x1e5959), the car-event-table teardown. It is the mirror image of
// setCarEventTbl (0x1e57d1): the four event arrays setCarEventTbl Xcalloc'd
// (carStart / carWink / carStop / carStopSig) are XfreeN'd back, and the whole
// 8-word table block (four event counts + four array pointers) is then zeroed.
//
// Source of truth: Ghidra program `dgf` — freeCarEventTbl @ 0x1e5959 (Thumb
// label; the disassembly lists the entry at 0x1e5958, 23 instructions, body
// to 0x1e599c). Raw disassembly (GROUND TRUTH) verified
// instruction-by-instruction:
//
//   001e5958: push {r4,lr}
//   001e595a: movw r4, #0x7378  ┐
//   001e595e: movt r4, #0x6d    │ r4 = 0x6d7378 (the table-block base)
//   001e5962: add.w r0, r4, #0x10  r0 = 0x6d7388 (carStartArr)
//   001e5966: bl 0x001ad340      XfreeN(&carStartArr)
//   001e596a: add.w r0, r4, #0x14  r0 = 0x6d738c (carWinkArr)
//   001e596e: bl 0x001ad340      XfreeN(&carWinkArr)
//   001e5972: add.w r0, r4, #0x18  r0 = 0x6d7390 (carStopArr)
//   001e5976: bl 0x001ad340      XfreeN(&carStopArr)
//   001e597a: add.w r0, r4, #0x1c  r0 = 0x6d7394 (carStopSigArr)
//   001e597e: bl 0x001ad340      XfreeN(&carStopSigArr)
//   001e5982: movs r3, #0x0         r3 = 0 (the zero stored by every str)
//   001e5984: mov r2, r4            r2 = 0x6d7378
//   001e5986: str.w r3, [r2],#0x4   carStartCnt = 0    (0x6d7378; r2 -> 0x6d737c)
//   001e598a: adds r2, #0x4          (r2 -> 0x6d7380)
//   001e598c: str r3, [r4,#0x4]     carWinkCnt = 0     (0x6d737c)
//   001e598e: str.w r3, [r2],#0x4   carStopCnt = 0     (0x6d7380; r2 -> 0x6d7384)
//   001e5992: str r3, [r2,#0x0]     carStopSigCnt = 0  (0x6d7384)
//   001e5994: str r3, [r4,#0x10]    carStartArr = 0    (0x6d7388)
//   001e5996: str r3, [r4,#0x14]    carWinkArr = 0     (0x6d738c)
//   001e5998: str r3, [r4,#0x18]    carStopArr = 0     (0x6d7390)
//   001e599a: str r3, [r4,#0x1c]    carStopSigArr = 0  (0x6d7394)
//   001e599c: pop {r4,pc}
//
// Decompiler output (12 statements: 4 XfreeN calls + 8 stores; order identical
// to the disassembly above). NOTE: the block is zeroed with 8 individual
// stores, NOT 9 — the disassembly (ground truth) has exactly 8 `str`
// instructions and the decompiler lists exactly 8 stores.
//
//   void freeCarEventTbl(void)
//   {
//     XfreeN((void **)&carStartArr);      // 0x6d7388
//     XfreeN((void **)&carWinkArr);       // 0x6d738c
//     XfreeN((void **)&carStopArr);       // 0x6d7390
//     XfreeN((void **)&carStopSigArr);    // 0x6d7394
//     carStartCnt   = 0;                  // 0x6d7378 (Ghidra symbol: carEventTbl)
//     carWinkCnt    = 0;                  // 0x6d737c
//     carStopCnt    = 0;                  // 0x6d7380
//     carStopSigCnt = 0;                  // 0x6d7384
//     carStartArr   = 0;                  // 0x6d7388
//     carWinkArr    = 0;                  // 0x6d738c
//     carStopArr    = 0;                  // 0x6d7390
//     carStopSigArr = 0;                  // 0x6d7394
//   }
//
// ── Process-global layout (32-bit ARM, verified) ────────────────────────────
// The 0x6d7378..0x6d7397 block is the car-event table (built by
// setCarEventTbl 0x1e57d1, consumed by entryCar 0x1e49ec). Four 32-bit event
// counts, then four 32-bit array pointers:
//
//   0x6d7378  carStartCnt   int   — carStart event count (Ghidra symbol
//                                    carEventTbl); nulled, never freed
//   0x6d737c  carWinkCnt    int   — carWink  event count;  nulled, never freed
//   0x6d7380  carStopCnt    int   — carStop  event count;  nulled, never freed
//   0x6d7384  carStopSigCnt int   — carStopSig event count;nulled, never freed
//   0x6d7388  carStartArr   ptr   — carStart array (Xcalloc'd); freed by
//   0x6d738c  carWinkArr    ptr   — carWink  array (Xcalloc'd); freed by
//   0x6d7390  carStopArr    ptr   — carStop  array (Xcalloc'd); freed by
//   0x6d7394  carStopSigArr ptr   — carStopSig array (Xcalloc'd); freed by
//
// Host mirrors: process-statics with no session field (the 0x6d7378 carEventTbl
// block is a module-global, tracked in native_globals.h); the host binds the
// seams to its own mirrors at integration.
//
// ── Callee side-effects (verified against their disassembly) ────────────────
//   XfreeN @ 0x1ad340:  void XfreeN(void** p) { void* q = *p;
//                        if (q) { free(q); *p = 0; } }   // nulls the slot only
//                        when the entry was non-null (cbz skips the store);
//                        the end state is 0 either way
// The four array-pointer stores (0x6d7388..0x6d7394 = 0) are therefore
// redundant with XfreeN's own nulling, but they ARE part of the original's
// operation sequence and are preserved byte-exact below. freeCarEventTbl's OWN
// observable work is exactly: the 4 XfreeN calls with the arguments above (in
// this order) plus the 8 stores (in this order). The free + null of each array
// is a side-effect of the XfreeN callee — carried by the seam below (host: the
// real native_ports.h XfreeN; test: a fixture that records the call and leaves
// the slot untouched, so the 8 stores are the only thing that nulls anything).
//
// ── Porting conventions (matching map_free.h / map_cancel.h) ─────────────────
//  * The original is a 32-bit ARM binary; the 32-bit addresses above are the
//    audit trail. What is preserved byte-exactly is the BEHAVIOUR (control
//    flow + the exact sequence of operations and their arguments).
//  * XfreeN is a STATIC/function: a SEAM — a bindable function pointer
//    (the map_free.h pattern). The host binds it to the real native_ports.h
//    XfreeN; the byte-exact test binds a recording fixture. An unbound seam is
//    skipped (the original always calls; the bindings are the port's wiring).
//  * The 8 process-globals are SEAMS: file-static inline slot pointers the
//    host binds to the real mirrors and the test binds to fixtures.
//
// ── UNBOUND in the host (not live teardown) ─────────────────────────────────
//  The stub dgf::freeCarEventTbl() in native_ports.h:3970 is replaced by a
//  forwarder to impl_freeCarEventTbl at integration; the seams are bound there
//  (the real native_ports.h XfreeN, and the session/module mirrors for the 8
//  globals). Until then the byte-exact test (tests/free_car_event_tbl_test.cpp)
//  is the only consumer; it supplies a recording fixture for XfreeN and fixture
//  slots for every global.
#pragma once

#include <cstdint>

namespace dgf {

namespace free_car_event_tbl_detail {

// ── Function seam (original address, exact call shape) ──────────────────────
using XfreeNFn = void (*)(void**);                  // 0x1ad341 XfreeN(void**)
inline XfreeNFn s_xfreeN = nullptr;
inline void bindXfreeN(XfreeNFn f) { s_xfreeN = f; }

// ── Global-data seams (bindable slot pointers; 32-bit addresses in comments) ─
// The four 32-bit event counts (nulled only).
inline uint32_t* p_carStartCnt   = nullptr;         // 0x6d7378 (carEventTbl)
inline uint32_t* p_carWinkCnt    = nullptr;         // 0x6d737c
inline uint32_t* p_carStopCnt    = nullptr;         // 0x6d7380
inline uint32_t* p_carStopSigCnt = nullptr;         // 0x6d7384
// The four array pointers (freed by XfreeN, then nulled).
inline void**    p_carStartArr   = nullptr;         // 0x6d7388
inline void**    p_carWinkArr    = nullptr;         // 0x6d738c
inline void**    p_carStopArr    = nullptr;         // 0x6d7390
inline void**    p_carStopSigArr = nullptr;         // 0x6d7394

}  // namespace free_car_event_tbl_detail

// ── freeCarEventTbl (0x1e5959) — the byte-exact port ────────────────────────
// The 12 operations in the ORIGINAL's address order. No parameter: the
// original reads only process-globals (never the session), so the impl takes
// none (the native_ports.h forwarder calls impl_freeCarEventTbl() as-is).
inline void impl_freeCarEventTbl() {
    namespace fce = free_car_event_tbl_detail;

    // 001e5962/001e5966: add.w r0,r4,#0x10; bl XfreeN — XfreeN(&carStartArr)
    if (fce::s_xfreeN) fce::s_xfreeN(fce::p_carStartArr);

    // 001e596a/001e596e: add.w r0,r4,#0x14; bl XfreeN — XfreeN(&carWinkArr)
    if (fce::s_xfreeN) fce::s_xfreeN(fce::p_carWinkArr);

    // 001e5972/001e5976: add.w r0,r4,#0x18; bl XfreeN — XfreeN(&carStopArr)
    if (fce::s_xfreeN) fce::s_xfreeN(fce::p_carStopArr);

    // 001e597a/001e597e: add.w r0,r4,#0x1c; bl XfreeN — XfreeN(&carStopSigArr)
    if (fce::s_xfreeN) fce::s_xfreeN(fce::p_carStopSigArr);

    // 001e5986: str.w r3,[r2],#4 (r2=0x6d7378) — carStartCnt = 0
    if (fce::p_carStartCnt) *fce::p_carStartCnt = 0;

    // 001e598c: str r3,[r4,#4] (r4+4=0x6d737c) — carWinkCnt = 0
    if (fce::p_carWinkCnt) *fce::p_carWinkCnt = 0;

    // 001e598e: str.w r3,[r2],#4 (r2=0x6d7380) — carStopCnt = 0
    if (fce::p_carStopCnt) *fce::p_carStopCnt = 0;

    // 001e5992: str r3,[r2,#0] (r2=0x6d7384) — carStopSigCnt = 0
    if (fce::p_carStopSigCnt) *fce::p_carStopSigCnt = 0;

    // 001e5994: str r3,[r4,#0x10] (r4+0x10=0x6d7388) — carStartArr = 0
    if (fce::p_carStartArr) *fce::p_carStartArr = nullptr;

    // 001e5996: str r3,[r4,#0x14] (r4+0x14=0x6d738c) — carWinkArr = 0
    if (fce::p_carWinkArr) *fce::p_carWinkArr = nullptr;

    // 001e5998: str r3,[r4,#0x18] (r4+0x18=0x6d7390) — carStopArr = 0
    if (fce::p_carStopArr) *fce::p_carStopArr = nullptr;

    // 001e599a: str r3,[r4,#0x1c] (r4+0x1c=0x6d7394) — carStopSigArr = 0
    if (fce::p_carStopSigArr) *fce::p_carStopSigArr = nullptr;
}

}  // namespace dgf
