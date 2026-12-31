// src/graphics/map_free.h — the byte-exact port of MapFree (0x1ed761), the
// map-teardown driver: it releases every map-owned subsystem (taikou list,
// event table, main-station table, view-change data, map data, game data,
// background layers), closes the far window, cancels the two map wingroups,
// and disables dencon sending. It is the mirror image of MapRead
// (0x1ed715): everything MapRead/InitMap claimed, MapFree gives back.
//
// Source of truth: Ghidra program `dgf` — MapFree @ 0x1ed761 (Thumb; the
// disassembly lists the entry at 0x1ed760, 30 instructions, body to 0x1ed7c4).
// Raw disassembly (GROUND TRUTH) verified instruction-by-instruction:
//
//   001ed760: push {r4,r5,r6,lr}
//   001ed762: movw r4, #0x8af0  ┐
//   001ed766: movw r5, #0x4f8   │ r4 = 0x6d8af0 (RouteTableAll base)
//   001ed76a: movt r4, #0x6d    │ r5 = 0x6f04f8 (_MapWork base)
//   001ed76e: movt r5, #0x6f  ┘
//   001ed772: mov r6, r4
//   001ed774: bl 0x001bf0f4     freeTaikouList()
//   001ed778: bl 0x001c1f28     trEvDeleteEventTable()
//   001ed77c: bl 0x0020ed50     trStDeleteMainStationTable()
//   001ed780: bl 0x001ee514     freeChangeData()
//   001ed784: movs r0, #0
//   001ed786: bl 0x001edc7c     Map_Free(0)
//   001ed78a: movs r3, #0
//   001ed78c: mov r0, r5
//   001ed78e: str.w r3, [r6],#4 RouteTableAll = 0   (r6 post-incr -> 0x6d8af4)
//   001ed792: bl 0x001ad340     XfreeN(&_MapWork)
//   001ed796: adds r0, r5, #4
//   001ed798: bl 0x001ad340     XfreeN(&_MapWork + 4)
//   001ed79c: bl 0x001a0b38     freeGameData()
//   001ed7a0: bl 0x001a5138     BgDeleteWork()
//   001ed7a4: movw r3, #0x5a0   ┐
//   001ed7a8: movt r3, #0x6f    │ r3 = 0x6f05a0
//   001ed7ac: ldr r0, [r3]      │
//   001ed7ae: bl 0x00195b80     WinClose(HwinFar)   (by VALUE, unconditional)
//   001ed7b2: mov r0, r6
//   001ed7b4: bl 0x00224580     WgpCancel(&WgpAddr)         (r6 = 0x6d8af4)
//   001ed7b8: add.w r0, r4, #8
//   001ed7bc: bl 0x00224580     WgpCancel(&WgpHmAddr)       (r4+8 = 0x6d8af8)
//   001ed7c0: pop.w {r4,r5,r6,lr}
//   001ed7c4: b.w 0x001b5f54    DenDisableSend()   (TAIL CALL)
//
// Decompiler output (14 statements: 13 calls + 1 store; order identical to the
// disassembly above):
//
//   void MapFree(void)
//   {
//     freeTaikouList();
//     trEvDeleteEventTable();
//     trStDeleteMainStationTable();
//     freeChangeData();
//     Map_Free(0);
//     RouteTableAll = 0;
//     XfreeN((void **)&_MapWork);
//     XfreeN((void **)((int)&_MapWork + 4));
//     freeGameData();
//     BgDeleteWork();
//     WinClose(HwinFar);
//     WgpCancel((_wgpmanage **)&WgpAddr);
//     WgpCancel((_wgpmanage **)&WgpHmAddr);
//     DenDisableSend();
//   }
//
// ── Process-global layout (32-bit ARM, verified) ────────────────────────────
//   0x6d8af0  RouteTableAll  u32   — direct store 0 (the ONLY store in the body)
//   0x6d8af4  WgpAddr        ptr   — WgpCancel(&WgpAddr)  (the word AFTER
//                                    RouteTableAll: the store above
//                                    post-increments r6 to reach it)
//   0x6d8af8  WgpHmAddr      ptr   — WgpCancel(&WgpHmAddr) (r4 + 8)
//   0x6f04f8  _MapWork[0]    ptr   — XfreeN(&_MapWork)
//   0x6f04fc  _MapWork[1]    ptr   — XfreeN(&_MapWork + 4)
//   0x6f05a0  HwinFar        ptr   — read into r0, passed BY VALUE to WinClose;
//                                    MapFree never writes it
//
// Host mirrors (GameState, src/gamelogic/game_loop.h): routeTableAll (the
// 0x6d8af0 mirror used by getRouteTableAll 0x1ed20d) and mapWork[2]
// (the 0x6f04f8/0x6f04fc pair written by InitMapWorkD 0x1e18b9). WgpAddr /
// WgpHmAddr / HwinFar are process-statics with no session field; the host
// binds the seams to its own mirrors at integration.
//
// ── Callee side-effects (verified against their disassembly) ────────────────
//   XfreeN @ 0x1ad340:  void XfreeN(void** p) { void* q = *p;
//                         if (q) { free(q); *p = 0; } }   // null only when
//                         // non-null entry (cbz skips the store); the end
//                         // state is 0 either way
//   WgpCancel @ 0x224580: void WgpCancel(void** slot) { void* m = *slot;
//                         if (m) { WgpCancelHelper(**slot);  // 0x196c40, the
//                                  // manager's first word (vtable)
//                                  *m = 0;   // null the manager's first word
//                                  *slot = 0; } }
// MapFree's OWN observable work is therefore exactly: the 13 calls with the
// arguments above (in this order) plus the single store RouteTableAll = 0.
// The nulling of _MapWork[0/1] / WgpAddr / WgpHmAddr is a side-effect of the
// XfreeN / WgpCancel callees — carried by the seams below (host: the real
// native_ports.h XfreeN/WgpCancel; test: fixtures that replay these exact
// semantics). The port body performs no other stores, keeping the original's
// operation sequence byte-exact.
//
// ── Porting conventions (matching object_exec.h / entry_menu_sprites.h) ─────
//  * The original is a 32-bit ARM binary; the 32-bit addresses above are the
//    audit trail. What is preserved byte-exactly is the BEHAVIOUR (control
//    flow + the exact sequence of operations and their arguments).
//  * The 11 callees are STATIC/functions: SEAMS — bindable function pointers
//    (the entry_menu_sprites.h pattern). The host binds them to the real
//    native_ports.h / bg_renderer.h targets; the byte-exact test binds
//    recording fixtures. An unbound seam is skipped (the original always
//    calls; the bindings are the port's wiring).
//  * The 6 process-globals are SEAMS: file-static inline slot pointers the
//    host binds to the real mirrors and the test binds to fixtures.
//
// ── UNBOUND in the host (not live teardown) ─────────────────────────────────
//  The stub dgf::MapFree() in native_ports.h:5308 is replaced by a forwarder
//  to impl_MapFree at integration; the seams are bound there (the real
//  freeTaikouList/trEvDeleteEventTable/trStDeleteMainStationTable/
//  freeGameData/XfreeN/WgpCancel in native_ports.h, BgDeleteWork in
//  src/render/bg_renderer.h, and the session mirrors for the globals).
//  Until then the byte-exact test (tests/map_free_test.cpp) is the only
//  consumer; it supplies recording fixtures for every seam.

#pragma once

#include <cstdint>

namespace dgf {

namespace mapfree_detail {

// ── Function seams (original addresses, exact call shapes) ──────────────────
using VoidFn = void (*)();
inline VoidFn s_freeTaikouList = nullptr;           // 0x1bf0f5
inline void bindFreeTaikouList(VoidFn f) { s_freeTaikouList = f; }

inline VoidFn s_trEvDeleteEventTable = nullptr;     // 0x1c1f29
inline void bindTrEvDeleteEventTable(VoidFn f) { s_trEvDeleteEventTable = f; }

inline VoidFn s_trStDeleteMainStationTable = nullptr;  // 0x20ed51
inline void bindTrStDeleteMainStationTable(VoidFn f) { s_trStDeleteMainStationTable = f; }

inline VoidFn s_freeChangeData = nullptr;           // 0x1ee515
inline void bindFreeChangeData(VoidFn f) { s_freeChangeData = f; }

using MapFreeFn = void (*)(int);                    // 0x1edc7d Map_Free(int)
inline MapFreeFn s_mapFree = nullptr;
inline void bindMapFree(MapFreeFn f) { s_mapFree = f; }

inline VoidFn s_freeGameData = nullptr;             // 0x1a0b39
inline void bindFreeGameData(VoidFn f) { s_freeGameData = f; }

inline VoidFn s_bgDeleteWork = nullptr;             // 0x1a5139
inline void bindBgDeleteWork(VoidFn f) { s_bgDeleteWork = f; }

using XfreeNFn = void (*)(void**);                  // 0x1ad341
inline XfreeNFn s_xfreeN = nullptr;
inline void bindXfreeN(XfreeNFn f) { s_xfreeN = f; }

using WinCloseFn = void (*)(void*);                 // 0x195b81
inline WinCloseFn s_winClose = nullptr;
inline void bindWinClose(WinCloseFn f) { s_winClose = f; }

using WgpCancelFn = void (*)(void**);               // 0x224581
inline WgpCancelFn s_wgpCancel = nullptr;
inline void bindWgpCancel(WgpCancelFn f) { s_wgpCancel = f; }

inline VoidFn s_denDisableSend = nullptr;           // 0x1b5f54 (tail call)
inline void bindDenDisableSend(VoidFn f) { s_denDisableSend = f; }

// ── Global-data seams (bindable slot pointers; 32-bit addresses in comments) ─
inline uint32_t* p_routeTableAll = nullptr;         // 0x6d8af0
inline void**    p_mapWork0      = nullptr;         // 0x6f04f8
inline void**    p_mapWork1      = nullptr;         // 0x6f04fc
inline void**    p_wgpAddr       = nullptr;         // 0x6d8af4
inline void**    p_wgpHmAddr     = nullptr;         // 0x6d8af8
inline void**    p_hwinFar       = nullptr;         // 0x6f05a0

}  // namespace mapfree_detail

// ── MapFree (0x1ed761) — the byte-exact port ────────────────────────────────
// The 14 operations in the ORIGINAL's address order. No parameter: the
// original reads only process-globals (never the session), so the impl takes
// none (the native_ports.h forwarder calls impl_MapFree() as-is).
inline void impl_MapFree() {
    namespace mf = mapfree_detail;

    // 001ed774: bl freeTaikouList
    if (mf::s_freeTaikouList) mf::s_freeTaikouList();

    // 001ed778: bl trEvDeleteEventTable
    if (mf::s_trEvDeleteEventTable) mf::s_trEvDeleteEventTable();

    // 001ed77c: bl trStDeleteMainStationTable
    if (mf::s_trStDeleteMainStationTable) mf::s_trStDeleteMainStationTable();

    // 001ed780: bl freeChangeData
    if (mf::s_freeChangeData) mf::s_freeChangeData();

    // 001ed784/001ed786: movs r0,#0; bl Map_Free   — Map_Free(0)
    if (mf::s_mapFree) mf::s_mapFree(0);

    // 001ed78a/001ed78e: movs r3,#0; str.w r3,[r6],#4 — RouteTableAll = 0.
    // The ONLY store in the body (r6 post-increments 0x6d8af0 -> 0x6d8af4,
    // landing on WgpAddr for the WgpCancel call below).
    if (mf::p_routeTableAll) *mf::p_routeTableAll = 0;

    // 001ed78c/001ed792: mov r0,r5; bl XfreeN — XfreeN(&_MapWork)
    if (mf::s_xfreeN) mf::s_xfreeN(mf::p_mapWork0);

    // 001ed796/001ed798: adds r0,r5,#4; bl XfreeN — XfreeN(&_MapWork + 4)
    if (mf::s_xfreeN) mf::s_xfreeN(mf::p_mapWork1);

    // 001ed79c: bl freeGameData
    if (mf::s_freeGameData) mf::s_freeGameData();

    // 001ed7a0: bl BgDeleteWork
    if (mf::s_bgDeleteWork) mf::s_bgDeleteWork();

    // 001ed7a4..001ed7ae: movw/movt r3,0x6f05a0; ldr r0,[r3]; bl WinClose
    // — WinClose(HwinFar): the VALUE at 0x6f05a0, unconditional (no null
    // check in MapFree), and HwinFar is never written.
    if (mf::s_winClose)
        mf::s_winClose(mf::p_hwinFar ? *mf::p_hwinFar : nullptr);

    // 001ed7b2/001ed7b4: mov r0,r6; bl WgpCancel — WgpCancel(&WgpAddr)
    if (mf::s_wgpCancel) mf::s_wgpCancel(mf::p_wgpAddr);

    // 001ed7b8/001ed7bc: add.w r0,r4,#8; bl WgpCancel — WgpCancel(&WgpHmAddr)
    if (mf::s_wgpCancel) mf::s_wgpCancel(mf::p_wgpHmAddr);

    // 001ed7c4: b.w DenDisableSend — the tail call (last operation).
    if (mf::s_denDisableSend) mf::s_denDisableSend();
}

}  // namespace dgf
