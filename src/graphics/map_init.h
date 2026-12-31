// src/graphics/map_init.h — the byte-exact port of MapInit (0x1ed219), the
// one-shot reset of the whole map/render global state the game runs when it
// (re)enters the main game.
//
// MapInit is a long straight-line init: 1 getStationStatus() prologue, a 103-
// store zero-init block over ~60 process globals in three regions, then a 21-
// call epilogue (window-group creation, per-window view-matrix reset, a
// DALScreenAdd command, the main-game boot calls, and the run-direction
// commit). No local state beyond the saved getStationStatus() pointer, no
// loops, two terminal branches (getCurProc() == 2 ? startDemo(-1) :
// CdSyncRead()). Source of truth: Ghidra program `dgf`, MapInit @ 0x1ed218
// (Thumb +1; body 0x1ed218..0x1ed70b, 373 instructions). Raw disassembly
// (GROUND TRUTH): local/research/dumps/disasm_MapInit.txt. Every store
// address and call site in impl_MapInit below carries its original
// instruction address.
//
// The zero-init block (assembly order, the full 103 stores):
//   0x6f0598 RailModelDatHead     0x6f0568 SectionTextureDatHead  0x6f0594 RailModelDatTag
//   0x6c7c8c CoreTime             0x6c7c88 DrawTime               0x6f05a8 SysCount
//   0x6f0418 SystemTime           0x6f0590 WallModelDatHead       0x6f058c WallModelDatTag
//   0x6f0538 OkiModelTable        0x6f0564 SectionTextureDatTag   0x6f0588 CommonModelDatHead
//   0x6f0584 CommonModelDatTag    0x6f0580 OkiModelDatHead        0x6f057c OkiModelDatTag
//   0x6f0578 RefModelDatHead      0x6f0574 RefModelDatTag         0x6f0570 TextureDatHead
//   0x6f056c TextureDatTag        0x6f0560 RailModelMax           0x6f055c WallModelMax
//   0x6f052c EventTable           0x6f0558 OkiModelMax            0x6f0554 CommonModelMax
//   0x6f0550 TextureMax           0x6f054c RailModelTableMax      0x6f0548 OkiModelTableMax
//   0x6f0544 WallModelTableMax    0x6f0540 RailModelTable         0x6f053c WallModelTable
//   0x6f05a0 HwinFar              0x6f05a4 HwgpMain               0x6f04e4 RouteTable
//   0x6f0518 MapAnimModDatHead    0x6f0510 MapAnimModDatTag       0x6f050c MapAnimTexDatTag
//   0x6f0500 ModelWork            0x6f0514 MapAnimTexDatHead      0x6f0508 MapTrigMdlRinkData
//   0x6f0504 TextureWork          0x6f04e0 RailTable              0x6f04dc SubRailTable
//   0x6f04d8 SightTable           0x6f04d4 SightPtrTable          0x6f04c4 OkiPtrTable
//   0x6f04d0 SightTable2          0x6f04cc SightPtrTable2         0x6f04c8 OkiTable
//   0x6f04c0 RouteTableMax        0x6f04b8 SubRailTableMax        0x6f04b4 SightTableMax
//   0x6f04a4 OkiTableMax          0x6f04ac SightTableMax2         0x6f04a8 SightPtrTableMax2
//   0x6f0520 CommonTexDatHead     0x6f051c CommonTexDatTag        0x6f04b0 SightPtrTableMax
//   0x6f04f8 MapWork[0]           0x6f04fc MapWork[4]             0x6f04f0 SectionModelWork[0]
//   0x6f059c HwgpHuman            0x6f04f4 SectionModelWork[4]    0x6f04e8 SectionTexWork
//   0x6f0530 SectionModelTable[0] 0x6f04ec SectionModelWork[8]    0x6f0534 SectionModelTable[4]
//   0x6f0434 RunRoutePos[0]       0x6f04a0 OkiPtrTableMax         0x6f0438 RunRoutePos[1]
//   0x6f043c RunRoutePos[2]       0x6f0440 RunRoutePos[3]         0x6f0444 RunRoutePos[4]
//   0x6f0448 RunRoutePos[5]       0x6f049c RailStart              0x6f0498 OkiRendNumber
//   0x6f0464..0x6f0490 BaseLW[0..11] (12 floats)
//   0x6f0460 NowRouteID           0x6f045c MainRailTagID          0x6f0494 OkiCheckNumber
//   0x6d56f0 ViewRailTagID        0x6f0430 MapArea                0x6f042c MapBank
//   0x6f0428 StartRoute           0x6f0424 IDistM                 0x6f0420 IDistCM
//   0x6f0454 RunDist              0x6f0450 RunMove                0x6d5744 OldViewType = 0xffffffff
//   0x6f041c WallRendFlag = 0 (BYTE store)   0x6d55dc ViewType    0x6f0458 RunDir
//   0x6f044c LineName
//
// The epilogue (assembly order):
//   001ed21e bl getStationStatus()            -> st (saved in sp[0xc])
//   ... 103-store zero-init block ...
//   001ed61a bl WgpEntry(-1, 1, 6)            -> p1 (a 12-byte slot)
//   001ed620 [0x6d8af4] = p1                  (WgpAddr)
//   001ed626 [0x6f05a4] = p1[0]               (HwgpMain, the H_WINGROUP)
//   001ed628 bl WgpGetWin0(HwgpMain)          -> win0
//   001ed630 ldr r0, [win0, #0x14]            (the window's view-matrix block)
//   001ed636 ldr r2, [0x7337a4]               (matrix src ptr; loaded ONCE,
//   001ed63e bl Assign44(mat+0xb0, src)           saved to sp[0x8], reused)
//   001ed644 bl WgpGetWin0(HwgpMain)          (AGAIN — not cached)
//   001ed64e bl Assign44(mat+0x70, src)
//   001ed654 bl WgpGetWin0(HwgpMain)          (AGAIN)
//   001ed65e bl Assign44(mat+0x30, src)
//   001ed668 cmd[5] = 3                       (the command type slot, +0x14)
//   001ed66a..672 cmd[0] = [HwgpMain+0x08][0] + 0x334
//                                            (RAW loads — a 4th WgpGetWin0 is
//                                             NOT called; +0x08 is winArray per
//                                             WgpGetWin0's own disassembly)
//   001ed676 bl DALScreenAdd(cmd)
//   001ed680 bl WgpEntry(-1, 0, 7)            -> p2
//   001ed686 [0x6d8af8] = p2                  (WgpHmAddr)
//   001ed68c [0x6f059c] = p2[0]               (HwgpHuman)
//   001ed68e bl WgpGetWin0(HwgpHuman)         -> winH
//   001ed694 bl WinSetClearType(winH, 0)
//   001ed69a bl WinOpen(5)                    -> hwinFar
//   001ed6a0 [0x6f05a0] = hwinFar
//   001ed6a4 bl WinSetClearType(hwinFar, 0)
//   001ed6a8 bl InitMainGame()
//   001ed6ae bl trRilSetRendWindow([0x6f05a4]) (READ AGAIN)
//   001ed6b4 bl trRilSetRendWindow([0x6f059c]) (READ AGAIN)
//   001ed6b8 bl BgInitWork()
//   001ed6bc bl DenEnableSend()
//   001ed6c2 r0 = st[0]; bl initGameData(st[0])
//   001ed6cc r0 = st[2]; bl setGameData(st[2])
//   001ed6da bl getRendPow(1, 0.65f)          (float arg in s0)
//   001ed6de r4 = [0x6f044c] (LineName READ AGAIN)
//   001ed6e2 bl GetStageDir()                 -> stageDir
//   001ed6ea r0 = GetLineDir(LineName, stageDir)
//   001ed6ee [0x6f0458] = r0                  (RunDir)
//   001ed6f4 bl getCurProc()                  -> cur
//   001ed6f6 cmp cur, #2
//     != 2: 001ed6fc bl CdSyncRead(); return
//     == 2: 001ed704 bl startDemo(-1); return
//
// Address legend (Thumb +1 stripped, matching native_ports.h):
//   getStationStatus  0x20ec09   WgpEntry        0x2244b1
//   WgpGetWin0        0x196e1d   Assign44        0x28974d
//   DALScreenAdd      0x19aed1   WinSetClearType 0x195d21
//   WinOpen           0x195acd   InitMainGame    0x1e1901
//   trRilSetRendWindow 0x205d95  BgInitWork      0x1a50a1
//   DenEnableSend     0x1b5f45   initGameData    0x1a078d
//   setGameData       0x1a0cd1   getRendPow      0x209d2d
//   GetStageDir       0x1a0fa9   GetLineDir      0x20ecdd
//   getCurProc        0x213a39   CdSyncRead      0x1ad199
//   startDemo         0x1e434d
// Process globals (32-bit addresses):
//   0x6c7c88 DrawTime / 0x6c7c8c CoreTime
//   0x6d55dc ViewType / 0x6d56f0 ViewRailTagID / 0x6d5744 OldViewType
//   0x6d8af4 WgpAddr / 0x6d8af8 WgpHmAddr (WgpEntry slot pointers)
//   0x6f0418..0x6f05a8 the map/render block (the MapRenderGlobals layout below)
//   0x7337a4 the matrix library's global src-matrix slot (0 in the image; the
//     matrix lib's _GLOBAL__sub_I_IntfClassName writes it at startup; the word
//     loaded here is passed as Assign44's src argument — the same idiom in
//     WinUpdateView 0x196508/0x196518 and GameViewProc 0x1dc8c0/0x1dc8c2)
//
// ── Porting conventions (matching object_exec.h / map_set.h) ─────────────────
//  * The original is a 32-bit ARM binary. The layout structs below are
//    re-implemented 64-bit; the 32-bit field offsets are kept in comments and
//    kept offset-exact via pads + static_asserts so the mapping is auditable.
//    What is preserved byte-exactly is the BEHAVIOUR (control flow + the exact
//    sequence of operations and their arguments).
//  * STATIC sub-calls are SEAMS: bindable function pointers in mapinit_detail
//    (the map_set pattern). Unbound seams are skipped (the original always
//    calls; the bindings are the port's wiring). The host binds these to the
//    real native_ports.h targets; the byte-exact test
//    (tests/map_init_test.cpp) binds recording fixtures.
//  * The three global REGIONS are pointer seams: the host points them at its
//    real mirrors, the test at fixtures. Reads/writes are null-guarded for
//    the unbound state; once bound the sequence is exact. Re-reads the
//    original performs at its call sites (HwgpMain / HwgpHuman before
//    trRilSetRendWindow, LineName before GetLineDir) are re-reads of the
//    MIRROR, so seam side effects on those globals are picked up exactly.
//  * MapInit reads no session field directly (its only session-adjacent
//    access goes through getStationStatus()), so impl_MapInit takes no
//    GameState*.
//  * The original's WgpGetWin0 is called THREE times in the matrix-reset block
//    (once per Assign44, never cached); the cmd[0] derivation is RAW loads
//    ([grp+0x08][0] + 0x334) — NOT a 4th call. The port mirrors both.
//  * The 6-word DALScreenAdd command: the original writes word[0] (target)
//    and word[5] (= 3, the type slot) only; words 1..4 are stack residue. The
//    port zeroes the buffer deterministically, then writes the same two words.
//
// ── UNBOUND in the host (not wired yet) ─────────────────────────────────────
// native_ports.h keeps the no-op MapInit() stub (0x1ed219); the integration
// replaces it with a forwarder to impl_MapInit() and binds the seams. Until
// then this header is exercised only by the byte-exact test.

#pragma once

#include <cstddef>
#include <cstdint>
#include "ptr_width.h"

namespace dgf {

// ── Layout structs (32-bit offsets in comments; pads keep them exact) ──────
// The core-time pair (0x6c7c88 region).
struct MapCoreTimes {
    int32_t drawTime;   // @0x6c7c88
    int32_t coreTime;   // @0x6c7c8c
};

// The view-state trio (0x6d5xxx region).
struct MapViewGlobals {
    int32_t viewType;              // @0x6d55dc
    uint8_t pad1[0x114 - 4];       // .. to @0x6d56f0
    int32_t viewRailTagId;         // @0x6d56f0
    uint8_t pad2[0x168 - 0x118];   // .. to @0x6d5744
    int32_t oldViewType;           // @0x6d5744 (MapInit stores 0xffffffff)
};
static_assert(offsetof(MapViewGlobals, viewType) == 0x000,
              "MapViewGlobals +0x000 offset drift");
static_assert(offsetof(MapViewGlobals, viewRailTagId) == 0x114,
              "MapViewGlobals +0x114 offset drift");
static_assert(offsetof(MapViewGlobals, oldViewType) == 0x168,
              "MapViewGlobals +0x168 offset drift");

// The map/render block (0x6f0418..0x6f05a8, 404 bytes). Members are in
// ADDRESS order; the two pads mark words this function never touches
// (0x6f04bc RailTableMax; 0x6f0524/0x6f0528 the Assemble* tables).
struct MapRenderGlobals {
    int32_t  systemTime;            // @0x6f0418
    uint8_t  wallRendFlag;          // @0x6f041c (byte store)
    uint8_t  pad1[0x3];             // 0x6f041d..0x6f041f
    int32_t  idistCm;               // @0x6f0420
    int32_t  idistM;                // @0x6f0424
    int32_t  startRoute;            // @0x6f0428
    int32_t  mapBank;               // @0x6f042c
    int32_t  mapArea;               // @0x6f0430
    int32_t  runRoutePos[6];        // @0x6f0434..@0x6f0448
    int32_t  lineName;              // @0x6f044c
    int32_t  runMove;               // @0x6f0450
    int32_t  runDist;               // @0x6f0454
    int32_t  runDir;                // @0x6f0458
    int32_t  mainRailTagId;         // @0x6f045c
    int32_t  nowRouteId;            // @0x6f0460
    float    baseLw[12];            // @0x6f0464..@0x6f048c (12 floats)
    int32_t  okiCheckNumber;        // @0x6f0494
    int32_t  okiRendNumber;         // @0x6f0498
    int32_t  railStart;             // @0x6f049c
    int32_t  okiPtrTableMax;        // @0x6f04a0
    int32_t  okiTableMax;           // @0x6f04a4
    int32_t  sightPtrTableMax2;     // @0x6f04a8
    int32_t  sightTableMax2;        // @0x6f04ac
    int32_t  sightPtrTableMax;      // @0x6f04b0
    int32_t  sightTableMax;         // @0x6f04b4
    int32_t  subRailTableMax;       // @0x6f04b8
    uint8_t  pad2[4];               // 0x6f04bc RailTableMax — untouched
    int32_t  routeTableMax;         // @0x6f04c0
    void*    okiPtrTable;           // @0x6f04c4 (32-bit ptr)
    void*    okiTable;              // @0x6f04c8
    void*    sightPtrTable2;        // @0x6f04cc
    void*    sightTable2;           // @0x6f04d0
    void*    sightPtrTable;         // @0x6f04d4
    void*    sightTable;            // @0x6f04d8
    void*    subRailTable;          // @0x6f04dc
    void*    railTable;             // @0x6f04e0
    void*    routeTable;            // @0x6f04e4
    void*    sectionTexWork;        // @0x6f04e8
    void*    sectionModelWork8;     // @0x6f04ec
    void*    sectionModelWork0;     // @0x6f04f0
    void*    sectionModelWork4;     // @0x6f04f4
    void*    mapWork0;              // @0x6f04f8
    void*    mapWork4;              // @0x6f04fc
    int32_t  modelWork;             // @0x6f0500
    int32_t  textureWork;           // @0x6f0504
    int32_t  mapTrigMdlRinkData;    // @0x6f0508
    int32_t  mapAnimTexDatTag;      // @0x6f050c
    int32_t  mapAnimModDatTag;      // @0x6f0510
    int32_t  mapAnimTexDatHead;     // @0x6f0514
    int32_t  mapAnimModDatHead;     // @0x6f0518
    int32_t  commonTexDatTag;       // @0x6f051c
    int32_t  commonTexDatHead;      // @0x6f0520
    uint8_t  pad3[8];               // 0x6f0524/0x6f0528 Assemble* — untouched
    int32_t  eventTable;            // @0x6f052c
    int32_t  sectionModelTable0;    // @0x6f0530
    int32_t  sectionModelTable4;    // @0x6f0534
    int32_t  okiModelTable;         // @0x6f0538
    int32_t  wallModelTable;        // @0x6f053c
    int32_t  railModelTable;        // @0x6f0540
    int32_t  wallModelTableMax;     // @0x6f0544
    int32_t  okiModelTableMax;      // @0x6f0548
    int32_t  railModelTableMax;     // @0x6f054c
    int32_t  textureMax;            // @0x6f0550
    int32_t  commonModelMax;        // @0x6f0554
    int32_t  okiModelMax;           // @0x6f0558
    int32_t  wallModelMax;          // @0x6f055c
    int32_t  railModelMax;          // @0x6f0560
    int32_t  sectionTextureDatTag;  // @0x6f0564
    int32_t  sectionTextureDatHead; // @0x6f0568
    int32_t  textureDatTag;         // @0x6f056c
    int32_t  textureDatHead;        // @0x6f0570
    int32_t  refModelDatTag;        // @0x6f0574
    int32_t  refModelDatHead;       // @0x6f0578
    int32_t  okiModelDatTag;        // @0x6f057c
    int32_t  okiModelDatHead;       // @0x6f0580
    int32_t  commonModelDatTag;     // @0x6f0584
    int32_t  commonModelDatHead;    // @0x6f0588
    int32_t  wallModelDatTag;       // @0x6f058c
    int32_t  wallModelDatHead;      // @0x6f0590
    int32_t  railModelDatTag;       // @0x6f0594
    int32_t  railModelDatHead;      // @0x6f0598
    void*    hwgpHuman;             // @0x6f059c (32-bit H_WINGROUP ptr)
    void*    hwinFar;               // @0x6f05a0 (32-bit H_WIN ptr)
    void*    hwgpMain;              // @0x6f05a4 (32-bit H_WINGROUP ptr)
    int32_t  sysCount;              // @0x6f05a8
};
static_assert(offsetof(MapRenderGlobals, systemTime) == 0x0,
              "MapRenderGlobals +0x0 offset drift");
static_assert(offsetof(MapRenderGlobals, wallRendFlag) == 0x4,
              "MapRenderGlobals +0x4 offset drift");
static_assert(offsetof(MapRenderGlobals, idistCm) == 0x8,
              "MapRenderGlobals +0x8 offset drift");
static_assert(offsetof(MapRenderGlobals, idistM) == 0xc,
              "MapRenderGlobals +0xc offset drift");
static_assert(offsetof(MapRenderGlobals, startRoute) == 0x10,
              "MapRenderGlobals +0x10 offset drift");
static_assert(offsetof(MapRenderGlobals, mapBank) == 0x14,
              "MapRenderGlobals +0x14 offset drift");
static_assert(offsetof(MapRenderGlobals, mapArea) == 0x18,
              "MapRenderGlobals +0x18 offset drift");
static_assert(offsetof(MapRenderGlobals, lineName) == 0x34,
              "MapRenderGlobals +0x34 offset drift");
static_assert(offsetof(MapRenderGlobals, runMove) == 0x38,
              "MapRenderGlobals +0x38 offset drift");
static_assert(offsetof(MapRenderGlobals, runDist) == 0x3c,
              "MapRenderGlobals +0x3c offset drift");
static_assert(offsetof(MapRenderGlobals, runDir) == 0x40,
              "MapRenderGlobals +0x40 offset drift");
static_assert(offsetof(MapRenderGlobals, mainRailTagId) == 0x44,
              "MapRenderGlobals +0x44 offset drift");
static_assert(offsetof(MapRenderGlobals, nowRouteId) == 0x48,
              "MapRenderGlobals +0x48 offset drift");
static_assert(offsetof(MapRenderGlobals, baseLw) == 0x4c,
              "MapRenderGlobals +0x4c offset drift");
static_assert(offsetof(MapRenderGlobals, okiCheckNumber) == 0x7c,
              "MapRenderGlobals +0x7c offset drift");
static_assert(offsetof(MapRenderGlobals, okiRendNumber) == 0x80,
              "MapRenderGlobals +0x80 offset drift");
static_assert(offsetof(MapRenderGlobals, railStart) == 0x84,
              "MapRenderGlobals +0x84 offset drift");
static_assert(offsetof(MapRenderGlobals, okiPtrTableMax) == 0x88,
              "MapRenderGlobals +0x88 offset drift");
static_assert(offsetof(MapRenderGlobals, okiTableMax) == 0x8c,
              "MapRenderGlobals +0x8c offset drift");
static_assert(offsetof(MapRenderGlobals, sightPtrTableMax2) == 0x90,
              "MapRenderGlobals +0x90 offset drift");
static_assert(offsetof(MapRenderGlobals, sightTableMax2) == 0x94,
              "MapRenderGlobals +0x94 offset drift");
static_assert(offsetof(MapRenderGlobals, sightPtrTableMax) == 0x98,
              "MapRenderGlobals +0x98 offset drift");
static_assert(offsetof(MapRenderGlobals, sightTableMax) == 0x9c,
              "MapRenderGlobals +0x9c offset drift");
static_assert(offsetof(MapRenderGlobals, subRailTableMax) == 0xa0,
              "MapRenderGlobals +0xa0 offset drift");
static_assert(offsetof(MapRenderGlobals, routeTableMax) == 0xa8,
              "MapRenderGlobals +0xa8 offset drift");
static_assert(offsetof(MapRenderGlobals, okiPtrTable) == 0xa8 + kPtr,
              "okiPtrTable @ 0xa8+kPtr (routeTableMax(4B) + 4B 64-bit hole)");
static_assert(offsetof(MapRenderGlobals, okiTable) == 0xa8 + 2 * kPtr,
              "okiTable @ 0xa8+2*kPtr");
static_assert(offsetof(MapRenderGlobals, sightPtrTable2) == 0xa8 + 3 * kPtr,
              "sightPtrTable2 @ 0xa8+3*kPtr");
static_assert(offsetof(MapRenderGlobals, sightTable2) == 0xa8 + 4 * kPtr,
              "sightTable2 @ 0xa8+4*kPtr");
static_assert(offsetof(MapRenderGlobals, sightPtrTable) == 0xa8 + 5 * kPtr,
              "sightPtrTable @ 0xa8+5*kPtr");
static_assert(offsetof(MapRenderGlobals, sightTable) == 0xa8 + 6 * kPtr,
              "sightTable @ 0xa8+6*kPtr");
static_assert(offsetof(MapRenderGlobals, subRailTable) == 0xa8 + 7 * kPtr,
              "subRailTable @ 0xa8+7*kPtr");
static_assert(offsetof(MapRenderGlobals, railTable) == 0xa8 + 8 * kPtr,
              "railTable @ 0xa8+8*kPtr");
static_assert(offsetof(MapRenderGlobals, routeTable) == 0xa8 + 9 * kPtr,
              "routeTable @ 0xa8+9*kPtr");
static_assert(offsetof(MapRenderGlobals, sectionTexWork) == 0xa8 + 10 * kPtr,
              "sectionTexWork @ 0xa8+10*kPtr");
static_assert(offsetof(MapRenderGlobals, sectionModelWork8) == 0xa8 + 11 * kPtr,
              "sectionModelWork8 @ 0xa8+11*kPtr");
static_assert(offsetof(MapRenderGlobals, sectionModelWork0) == 0xa8 + 12 * kPtr,
              "sectionModelWork0 @ 0xa8+12*kPtr");
static_assert(offsetof(MapRenderGlobals, sectionModelWork4) == 0xa8 + 13 * kPtr,
              "sectionModelWork4 @ 0xa8+13*kPtr");
static_assert(offsetof(MapRenderGlobals, mapWork0) == 0xa8 + 14 * kPtr,
              "mapWork0 @ 0xa8+14*kPtr");
static_assert(offsetof(MapRenderGlobals, mapWork4) == 0xa8 + 15 * kPtr,
              "mapWork4 @ 0xa8+15*kPtr");
static_assert(offsetof(MapRenderGlobals, modelWork) == 0xa8 + 16 * kPtr,
              "modelWork @ 0xa8+16*kPtr (after the 15-ptr block)");
static_assert(offsetof(MapRenderGlobals, textureWork) == 0xa8 + 16 * kPtr + 4,
              "textureWork @ 0xa8+16*kPtr+4");
static_assert(offsetof(MapRenderGlobals, mapTrigMdlRinkData) == 0xa8 + 16 * kPtr + 8,
              "mapTrigMdlRinkData @ 0xa8+16*kPtr+8");
static_assert(offsetof(MapRenderGlobals, mapAnimTexDatTag) == 0xa8 + 16 * kPtr + 12,
              "mapAnimTexDatTag @ 0xa8+16*kPtr+12");
static_assert(offsetof(MapRenderGlobals, mapAnimModDatTag) == 0xa8 + 16 * kPtr + 16,
              "mapAnimModDatTag @ 0xa8+16*kPtr+16");
static_assert(offsetof(MapRenderGlobals, mapAnimTexDatHead) == 0xa8 + 16 * kPtr + 20,
              "mapAnimTexDatHead @ 0xa8+16*kPtr+20");
static_assert(offsetof(MapRenderGlobals, mapAnimModDatHead) == 0xa8 + 16 * kPtr + 24,
              "mapAnimModDatHead @ 0xa8+16*kPtr+24");
static_assert(offsetof(MapRenderGlobals, commonTexDatTag) == 0xa8 + 16 * kPtr + 28,
              "commonTexDatTag @ 0xa8+16*kPtr+28");
static_assert(offsetof(MapRenderGlobals, commonTexDatHead) == 0xa8 + 16 * kPtr + 32,
              "commonTexDatHead @ 0xa8+16*kPtr+32");
static_assert(offsetof(MapRenderGlobals, eventTable) == 0xa8 + 16 * kPtr + 44,
              "eventTable @ 0xa8+16*kPtr+44 (after pad3[8])");
static_assert(offsetof(MapRenderGlobals, sectionModelTable0) == 0xa8 + 16 * kPtr + 48,
              "sectionModelTable0 @ 0xa8+16*kPtr+48");
static_assert(offsetof(MapRenderGlobals, sectionModelTable4) == 0xa8 + 16 * kPtr + 52,
              "sectionModelTable4 @ 0xa8+16*kPtr+52");
static_assert(offsetof(MapRenderGlobals, okiModelTable) == 0xa8 + 16 * kPtr + 56,
              "okiModelTable @ 0xa8+16*kPtr+56");
static_assert(offsetof(MapRenderGlobals, wallModelTable) == 0xa8 + 16 * kPtr + 60,
              "wallModelTable @ 0xa8+16*kPtr+60");
static_assert(offsetof(MapRenderGlobals, railModelTable) == 0xa8 + 16 * kPtr + 64,
              "railModelTable @ 0xa8+16*kPtr+64");
static_assert(offsetof(MapRenderGlobals, wallModelTableMax) == 0xa8 + 16 * kPtr + 68,
              "wallModelTableMax @ 0xa8+16*kPtr+68");
static_assert(offsetof(MapRenderGlobals, okiModelTableMax) == 0xa8 + 16 * kPtr + 72,
              "okiModelTableMax @ 0xa8+16*kPtr+72");
static_assert(offsetof(MapRenderGlobals, railModelTableMax) == 0xa8 + 16 * kPtr + 76,
              "railModelTableMax @ 0xa8+16*kPtr+76");
static_assert(offsetof(MapRenderGlobals, textureMax) == 0xa8 + 16 * kPtr + 80,
              "textureMax @ 0xa8+16*kPtr+80");
static_assert(offsetof(MapRenderGlobals, commonModelMax) == 0xa8 + 16 * kPtr + 84,
              "commonModelMax @ 0xa8+16*kPtr+84");
static_assert(offsetof(MapRenderGlobals, okiModelMax) == 0xa8 + 16 * kPtr + 88,
              "okiModelMax @ 0xa8+16*kPtr+88");
static_assert(offsetof(MapRenderGlobals, wallModelMax) == 0xa8 + 16 * kPtr + 92,
              "wallModelMax @ 0xa8+16*kPtr+92");
static_assert(offsetof(MapRenderGlobals, railModelMax) == 0xa8 + 16 * kPtr + 96,
              "railModelMax @ 0xa8+16*kPtr+96");
static_assert(offsetof(MapRenderGlobals, sectionTextureDatTag) == 0xa8 + 16 * kPtr + 100,
              "sectionTextureDatTag @ 0xa8+16*kPtr+100");
static_assert(offsetof(MapRenderGlobals, sectionTextureDatHead) == 0xa8 + 16 * kPtr + 104,
              "sectionTextureDatHead @ 0xa8+16*kPtr+104");
static_assert(offsetof(MapRenderGlobals, textureDatTag) == 0xa8 + 16 * kPtr + 108,
              "textureDatTag @ 0xa8+16*kPtr+108");
static_assert(offsetof(MapRenderGlobals, textureDatHead) == 0xa8 + 16 * kPtr + 112,
              "textureDatHead @ 0xa8+16*kPtr+112");
static_assert(offsetof(MapRenderGlobals, refModelDatTag) == 0xa8 + 16 * kPtr + 116,
              "refModelDatTag @ 0xa8+16*kPtr+116");
static_assert(offsetof(MapRenderGlobals, refModelDatHead) == 0xa8 + 16 * kPtr + 120,
              "refModelDatHead @ 0xa8+16*kPtr+120");
static_assert(offsetof(MapRenderGlobals, okiModelDatTag) == 0xa8 + 16 * kPtr + 124,
              "okiModelDatTag @ 0xa8+16*kPtr+124");
static_assert(offsetof(MapRenderGlobals, okiModelDatHead) == 0xa8 + 16 * kPtr + 128,
              "okiModelDatHead @ 0xa8+16*kPtr+128");
static_assert(offsetof(MapRenderGlobals, commonModelDatTag) == 0xa8 + 16 * kPtr + 132,
              "commonModelDatTag @ 0xa8+16*kPtr+132");
static_assert(offsetof(MapRenderGlobals, commonModelDatHead) == 0xa8 + 16 * kPtr + 136,
              "commonModelDatHead @ 0xa8+16*kPtr+136");
static_assert(offsetof(MapRenderGlobals, wallModelDatTag) == 0xa8 + 16 * kPtr + 140,
              "wallModelDatTag @ 0xa8+16*kPtr+140");
static_assert(offsetof(MapRenderGlobals, wallModelDatHead) == 0xa8 + 16 * kPtr + 144,
              "wallModelDatHead @ 0xa8+16*kPtr+144");
static_assert(offsetof(MapRenderGlobals, railModelDatTag) == 0xa8 + 16 * kPtr + 148,
              "railModelDatTag @ 0xa8+16*kPtr+148");
static_assert(offsetof(MapRenderGlobals, railModelDatHead) == 0xa8 + 16 * kPtr + 152,
              "railModelDatHead @ 0xa8+16*kPtr+152");
static_assert(offsetof(MapRenderGlobals, hwgpHuman) == 0xa8 + 17 * kPtr + 152,
              "hwgpHuman @ 0xa8+17*kPtr+152 (railModelDatHead(4B) + 4B 64-bit hole)");
static_assert(offsetof(MapRenderGlobals, hwinFar) == 0xa8 + 18 * kPtr + 152,
              "hwinFar @ 0xa8+18*kPtr+152");
static_assert(offsetof(MapRenderGlobals, hwgpMain) == 0xa8 + 19 * kPtr + 152,
              "hwgpMain @ 0xa8+19*kPtr+152");
static_assert(offsetof(MapRenderGlobals, sysCount) == 0xa8 + 20 * kPtr + 152,
              "sysCount @ 0xa8+20*kPtr+152");
static_assert(sizeof(MapRenderGlobals) == 0xa8 + 20 * kPtr + 156 + (kPtr > 4 ? 4 : 0),
              "MapRenderGlobals size drift (0xa8+20*kPtr+156 + 4B 64-bit tail pad; "
              "32-bit region 0x6f0418..0x6f05a8 is 404 bytes)");

// The station-status block getStationStatus() returns (the fixed 0x6ec13c
// global, per map_set.h). MapInit reads only +0x00 (the initGameData arg)
// and +0x08 (the setGameData arg).
struct MapInitStationStatus {
    int32_t word0;   // @0x00 — initGameData argument
    int32_t word1;   // @0x04
    int32_t word2;   // @0x08 — setGameData argument
};

// H_WINGROUP (the window group WgpEntry's slot points at). WgpOpen leaves
// +0x00 zeroed (the WgpEntry type-init blx writes the group-local head);
// WgpOpen stores the H_WIN* array at +0x08 — the same slot WgpGetWin0
// (0x196e1c: `ldr r3,[r0,#0x8]`) reads.
struct HWinGroup {
    uint8_t  pad0[8];          // +0x00..+0x07
    void**   winArray;         // +0x08 — array of H_WIN* (32-bit ptrs)
};
static_assert(offsetof(HWinGroup, winArray) == 0x08,
              "HWinGroup +0x08 offset drift");

// H_WIN (the sub-window block). MapInit reads +0x14 (the view-matrix block
// pointer) and computes +0x334 inside the block (the DALScreenAdd target).
struct HWin {
    uint8_t pad0[0x18];        // +0x00..+0x17 (32-bit: +0x00..+0x13; the 64-bit
                               // pointer needs 8-byte alignment)
    void*   matBlock;          // 32-bit +0x14 / host +0x18 — the view-matrix block
};
static_assert(offsetof(HWin, matBlock) == 0x18,
              "HWin matBlock offset drift (host 64-bit)");

// The window's view-matrix block: three 64-byte ALMatrix44s at +0x30/+0x70/
// +0xb0 (the Assign44 dest offsets; 16 floats each, tiled exactly).
struct HWinMatBlock {
    uint8_t pad0[0x30];        // +0x00..+0x2f
    float   mat30[16];         // +0x30 ALMatrix44
    float   mat70[16];         // +0x70 ALMatrix44
    float   matB0[16];         // +0xb0 ALMatrix44
};
static_assert(offsetof(HWinMatBlock, mat30) == 0x30,
              "HWinMatBlock +0x30 offset drift");
static_assert(offsetof(HWinMatBlock, mat70) == 0x70,
              "HWinMatBlock +0x70 offset drift");
static_assert(offsetof(HWinMatBlock, matB0) == 0xb0,
              "HWinMatBlock +0xb0 offset drift");

// The 12-byte slot WgpEntry returns (the global slot table at 0x6f5b80,
// stride 0xc): +0x00 the created group, +0x08 the WgpEntry kind arg.
struct WgpSlot {
    HWinGroup* group;          // +0x00 (32-bit and host)
    uint8_t    pad[4];
    uint32_t   kind;           // 32-bit +0x08 / host +0x0c (1 = main, 0 = human)
};
static_assert(offsetof(WgpSlot, kind) == kPtr + 4,
              "WgpSlot kind @ kPtr+4 (host 64-bit 0x0c; orig 32-bit 0x08)");

// ── Seams (the map_set bindable-pointer pattern) ────────────────────────────

namespace mapinit_detail {
// Process-global region mirrors: the host points these at its real mirrors,
// the test at fixtures. nullptr = unbound (reads fall back to 0, writes are
// dropped — the unbound state has no observable contract; once bound the
// sequence is byte-exact).
inline MapRenderGlobals* g_renderGlobals = nullptr;  // 0x6f0418..0x6f05a8
inline MapCoreTimes*     g_coreTimes     = nullptr;  // 0x6c7c88..0x6c7c8c
inline MapViewGlobals*   g_viewGlobals   = nullptr;  // 0x6d55dc..0x6d5744

// Standalone global mirrors (pointer-to-slot; the 32-bit image holds a 32-bit
// word at the address, the host holds the 64-bit equivalent).
inline WgpSlot** g_wgpAddrSlot   = nullptr;  // 0x6d8af4 WgpAddr
inline WgpSlot** g_wgpHmAddrSlot = nullptr;  // 0x6d8af8 WgpHmAddr
inline void**    g_matrixSrcSlot = nullptr;  // 0x7337a4 matrix src slot

// Sub-call seams (original signatures; the 32-bit pointer words are 64-bit
// pointers in the clean-room build, the layout structs above are the targets).
using GetStationStatusFn   = MapInitStationStatus* (*)();            // 0x20ec09
using WgpEntryFn           = WgpSlot* (*)(int index, int kind, int count);  // 0x2244b1
using WgpGetWin0Fn         = void* (*)(const HWinGroup* grp);        // 0x196e1d
using Assign44Fn           = void (*)(void* dest, const void* src);  // 0x28974d
using DalScreenAddFn       = void (*)(const void* cmd);              // 0x19aed1
using WinSetClearTypeFn    = void (*)(void* win, int type);          // 0x195d21
using WinOpenFn            = void* (*)(int id);                      // 0x195acd
using InitMainGameFn       = void (*)();                             // 0x1e1901
using TrRilSetRendWindowFn = void (*)(void* grp);                    // 0x205d95
using BgInitWorkFn         = void (*)();                             // 0x1a50a1
using DenEnableSendFn      = void (*)();                             // 0x1b5f45
using InitGameDataFn       = void (*)(int v);                        // 0x1a078d
using SetGameDataFn        = void (*)(int v);                        // 0x1a0cd1
using GetRendPowFn         = float (*)(int p, float f);               // 0x209d2d
using GetStageDirFn        = int (*)();                              // 0x1a0fa9
using GetLineDirFn         = int (*)(int lineName, int stageDir);    // 0x20ecdd
using GetCurProcFn         = int (*)();                              // 0x213a39
using CdSyncReadFn         = void (*)();                             // 0x1ad199
using StartDemoFn          = void (*)(int v);                        // 0x1e434d

inline GetStationStatusFn   s_getStationStatus   = nullptr;
inline WgpEntryFn           s_wgpEntry           = nullptr;
inline WgpGetWin0Fn         s_wgpGetWin0         = nullptr;
inline Assign44Fn           s_assign44           = nullptr;
inline DalScreenAddFn       s_dalScreenAdd       = nullptr;
inline WinSetClearTypeFn    s_winSetClearType    = nullptr;
inline WinOpenFn            s_winOpen            = nullptr;
inline InitMainGameFn       s_initMainGame       = nullptr;
inline TrRilSetRendWindowFn s_trRilSetRendWindow = nullptr;
inline BgInitWorkFn         s_bgInitWork         = nullptr;
inline DenEnableSendFn      s_denEnableSend      = nullptr;
inline InitGameDataFn       s_initGameData       = nullptr;
inline SetGameDataFn        s_setGameData        = nullptr;
inline GetRendPowFn         s_getRendPow         = nullptr;
inline GetStageDirFn        s_getStageDir        = nullptr;
inline GetLineDirFn         s_getLineDir         = nullptr;
inline GetCurProcFn         s_getCurProc         = nullptr;
inline CdSyncReadFn         s_cdSyncRead         = nullptr;
inline StartDemoFn          s_startDemo          = nullptr;

inline void bindGetStationStatus(GetStationStatusFn f) { s_getStationStatus = f; }
inline void bindWgpEntry(WgpEntryFn f) { s_wgpEntry = f; }
inline void bindWgpGetWin0(WgpGetWin0Fn f) { s_wgpGetWin0 = f; }
inline void bindAssign44(Assign44Fn f) { s_assign44 = f; }
inline void bindDalScreenAdd(DalScreenAddFn f) { s_dalScreenAdd = f; }
inline void bindWinSetClearType(WinSetClearTypeFn f) { s_winSetClearType = f; }
inline void bindWinOpen(WinOpenFn f) { s_winOpen = f; }
inline void bindInitMainGame(InitMainGameFn f) { s_initMainGame = f; }
inline void bindTrRilSetRendWindow(TrRilSetRendWindowFn f) {
    s_trRilSetRendWindow = f;
}
inline void bindBgInitWork(BgInitWorkFn f) { s_bgInitWork = f; }
inline void bindDenEnableSend(DenEnableSendFn f) { s_denEnableSend = f; }
inline void bindInitGameData(InitGameDataFn f) { s_initGameData = f; }
inline void bindSetGameData(SetGameDataFn f) { s_setGameData = f; }
inline void bindGetRendPow(GetRendPowFn f) { s_getRendPow = f; }
inline void bindGetStageDir(GetStageDirFn f) { s_getStageDir = f; }
inline void bindGetLineDir(GetLineDirFn f) { s_getLineDir = f; }
inline void bindGetCurProc(GetCurProcFn f) { s_getCurProc = f; }
inline void bindCdSyncRead(CdSyncReadFn f) { s_cdSyncRead = f; }
inline void bindStartDemo(StartDemoFn f) { s_startDemo = f; }

}  // namespace mapinit_detail

// ── MapInit (0x1ed219) — the byte-exact port ────────────────────────────────
// Section markers are the ORIGINAL instruction addresses (Thumb +1 stripped).
inline void impl_MapInit() {
    using namespace mapinit_detail;

    // 0x1ed21e bl getStationStatus -> r0 (saved; consumed at the tail)
    MapInitStationStatus* st = nullptr;
    if (s_getStationStatus) st = s_getStationStatus();

    // ── zero-init block: 103 stores, exact assembly order ─────────────────
    // 0x1ed230/23c/25e
    if (g_renderGlobals) {
        g_renderGlobals->railModelDatHead = 0;       // 0x1ed230 [0x6f0598]
        g_renderGlobals->sectionTextureDatHead = 0;  // 0x1ed23c [0x6f0568]
        g_renderGlobals->railModelDatTag = 0;        // 0x1ed25e [0x6f0594]
    }
    // 0x1ed282/28a
    if (g_coreTimes) {
        g_coreTimes->coreTime = 0;                   // 0x1ed282 [0x6c7c8c]
        g_coreTimes->drawTime = 0;                   // 0x1ed28a [0x6c7c88]
    }
    // 0x1ed290..0x1ed5aa
    if (g_renderGlobals) {
        g_renderGlobals->sysCount = 0;               // 0x1ed290 [0x6f05a8]
        g_renderGlobals->systemTime = 0;             // 0x1ed296 [0x6f0418]
        g_renderGlobals->wallModelDatHead = 0;       // 0x1ed29c [0x6f0590]
        g_renderGlobals->wallModelDatTag = 0;        // 0x1ed2a4 [0x6f058c]
        g_renderGlobals->okiModelTable = 0;          // 0x1ed2aa [0x6f0538]
        g_renderGlobals->sectionTextureDatTag = 0;   // 0x1ed2c4 [0x6f0564]
        g_renderGlobals->commonModelDatHead = 0;     // 0x1ed2f8 [0x6f0588]
        g_renderGlobals->commonModelDatTag = 0;      // 0x1ed2fe [0x6f0584]
        g_renderGlobals->okiModelDatHead = 0;        // 0x1ed304 [0x6f0580]
        g_renderGlobals->okiModelDatTag = 0;         // 0x1ed30c [0x6f057c]
        g_renderGlobals->refModelDatHead = 0;        // 0x1ed314 [0x6f0578]
        g_renderGlobals->refModelDatTag = 0;         // 0x1ed31c [0x6f0574]
        g_renderGlobals->textureDatHead = 0;         // 0x1ed322 [0x6f0570]
        g_renderGlobals->textureDatTag = 0;          // 0x1ed328 [0x6f056c]
        g_renderGlobals->railModelMax = 0;           // 0x1ed32e [0x6f0560]
        g_renderGlobals->wallModelMax = 0;           // 0x1ed336 [0x6f055c]
        g_renderGlobals->eventTable = 0;             // 0x1ed34a [0x6f052c]
        g_renderGlobals->okiModelMax = 0;            // 0x1ed37a [0x6f0558]
        g_renderGlobals->commonModelMax = 0;         // 0x1ed380 [0x6f0554]
        g_renderGlobals->textureMax = 0;             // 0x1ed386 [0x6f0550]
        g_renderGlobals->railModelTableMax = 0;      // 0x1ed38e [0x6f054c]
        g_renderGlobals->okiModelTableMax = 0;       // 0x1ed396 [0x6f0548]
        g_renderGlobals->wallModelTableMax = 0;      // 0x1ed39e [0x6f0544]
        g_renderGlobals->railModelTable = 0;         // 0x1ed3a4 [0x6f0540]
        g_renderGlobals->wallModelTable = 0;         // 0x1ed3aa [0x6f053c]
        g_renderGlobals->hwinFar = 0;                // 0x1ed3b0 [0x6f05a0]
        g_renderGlobals->hwgpMain = 0;               // 0x1ed3b8 [0x6f05a4]
        g_renderGlobals->routeTable = 0;             // 0x1ed3c4 [0x6f04e4]
        g_renderGlobals->mapAnimModDatHead = 0;      // 0x1ed3da [0x6f0518]
        g_renderGlobals->mapAnimModDatTag = 0;       // 0x1ed3e2 [0x6f0510]
        g_renderGlobals->mapAnimTexDatTag = 0;       // 0x1ed3e8 [0x6f050c]
        g_renderGlobals->modelWork = 0;              // 0x1ed3ee [0x6f0500]
        g_renderGlobals->mapAnimTexDatHead = 0;      // 0x1ed3fa [0x6f0514]
        g_renderGlobals->mapTrigMdlRinkData = 0;     // 0x1ed3fe [0x6f0508]
        g_renderGlobals->textureWork = 0;            // 0x1ed404 [0x6f0504]
        g_renderGlobals->railTable = 0;              // 0x1ed40a [0x6f04e0]
        g_renderGlobals->subRailTable = 0;           // 0x1ed412 [0x6f04dc]
        g_renderGlobals->sightTable = 0;             // 0x1ed42a [0x6f04d8]
        g_renderGlobals->sightPtrTable = 0;          // 0x1ed430 [0x6f04d4]
        g_renderGlobals->okiPtrTable = 0;            // 0x1ed436 [0x6f04c4]
        g_renderGlobals->sightTable2 = 0;            // 0x1ed452 [0x6f04d0]
        g_renderGlobals->sightPtrTable2 = 0;         // 0x1ed454 [0x6f04cc]
        g_renderGlobals->okiTable = 0;               // 0x1ed45a [0x6f04c8]
        g_renderGlobals->routeTableMax = 0;          // 0x1ed462 [0x6f04c0]
        g_renderGlobals->subRailTableMax = 0;        // 0x1ed49a [0x6f04b8]
        g_renderGlobals->sightTableMax = 0;          // 0x1ed4a0 [0x6f04b4]
        g_renderGlobals->okiTableMax = 0;            // 0x1ed4a6 [0x6f04a4]
        g_renderGlobals->sightTableMax2 = 0;         // 0x1ed4c2 [0x6f04ac]
        g_renderGlobals->sightPtrTableMax2 = 0;      // 0x1ed4c4 [0x6f04a8]
        g_renderGlobals->commonTexDatHead = 0;       // 0x1ed4cc [0x6f0520]
        g_renderGlobals->commonTexDatTag = 0;        // 0x1ed4d2 [0x6f051c]
        g_renderGlobals->sightPtrTableMax = 0;       // 0x1ed4da [0x6f04b0]
        g_renderGlobals->mapWork0 = 0;               // 0x1ed4e0 [0x6f04f8]
        g_renderGlobals->mapWork4 = 0;               // 0x1ed4e8 [0x6f04fc]
        g_renderGlobals->sectionModelWork0 = 0;      // 0x1ed4f0 [0x6f04f0]
        g_renderGlobals->hwgpHuman = 0;              // 0x1ed4f8 [0x6f059c]
        g_renderGlobals->sectionModelWork4 = 0;      // 0x1ed4fe [0x6f04f4]
        g_renderGlobals->sectionTexWork = 0;       // 0x1ed506 [0x6f04e8]
        g_renderGlobals->sectionModelTable0 = 0;     // 0x1ed50c [0x6f0530]
        g_renderGlobals->sectionModelWork8 = 0;      // 0x1ed512 [0x6f04ec]
        g_renderGlobals->sectionModelTable4 = 0;     // 0x1ed518 [0x6f0534]
        g_renderGlobals->runRoutePos[0] = 0;         // 0x1ed51e [0x6f0434]
        g_renderGlobals->okiPtrTableMax = 0;         // 0x1ed526 [0x6f04a0]
        g_renderGlobals->runRoutePos[1] = 0;         // 0x1ed52c [0x6f0438]
        g_renderGlobals->runRoutePos[2] = 0;         // 0x1ed534 [0x6f043c]
        g_renderGlobals->runRoutePos[3] = 0;         // 0x1ed53c [0x6f0440]
        g_renderGlobals->runRoutePos[4] = 0;         // 0x1ed544 [0x6f0444]
        g_renderGlobals->runRoutePos[5] = 0;         // 0x1ed54c [0x6f0448]
        g_renderGlobals->railStart = 0;              // 0x1ed554 [0x6f049c]
        g_renderGlobals->okiRendNumber = 0;          // 0x1ed55c [0x6f0498]
        g_renderGlobals->baseLw[0] = 0;              // 0x1ed564 [0x6f0464]
        g_renderGlobals->baseLw[1] = 0;              // 0x1ed56a [0x6f0468]
        g_renderGlobals->baseLw[2] = 0;              // 0x1ed570 [0x6f046c]
        g_renderGlobals->baseLw[3] = 0;              // 0x1ed576 [0x6f0470]
        g_renderGlobals->baseLw[4] = 0;              // 0x1ed57c [0x6f0474]
        g_renderGlobals->baseLw[5] = 0;              // 0x1ed582 [0x6f0478]
        g_renderGlobals->baseLw[6] = 0;              // 0x1ed588 [0x6f047c]
        g_renderGlobals->baseLw[7] = 0;              // 0x1ed58a [0x6f0480]
        g_renderGlobals->baseLw[8] = 0;              // 0x1ed58c [0x6f0484]
        g_renderGlobals->baseLw[9] = 0;              // 0x1ed58e [0x6f0488]
        g_renderGlobals->baseLw[10] = 0;             // 0x1ed590 [0x6f048c]
        g_renderGlobals->baseLw[11] = 0;             // 0x1ed594 [0x6f0490]
        g_renderGlobals->nowRouteId = 0;             // 0x1ed59a [0x6f0460]
        g_renderGlobals->mainRailTagId = 0;          // 0x1ed5a0 [0x6f045c]
        g_renderGlobals->okiCheckNumber = 0;         // 0x1ed5aa [0x6f0494]
    }
    // 0x1ed5ae
    if (g_viewGlobals) {
        g_viewGlobals->viewRailTagId = 0;            // 0x1ed5ae [0x6d56f0]
    }
    // 0x1ed5b4..0x1ed5f0
    if (g_renderGlobals) {
        g_renderGlobals->mapArea = 0;                // 0x1ed5b4 [0x6f0430]
        g_renderGlobals->mapBank = 0;                // 0x1ed5bc [0x6f042c]
        g_renderGlobals->startRoute = 0;             // 0x1ed5c4 [0x6f0428]
        g_renderGlobals->idistM = 0;                 // 0x1ed5cc [0x6f0424]
        g_renderGlobals->idistCm = 0;                // 0x1ed5e0 [0x6f0420]
        g_renderGlobals->runDist = 0;                // 0x1ed5ea [0x6f0454]
        g_renderGlobals->runMove = 0;                // 0x1ed5f0 [0x6f0450]
    }
    // 0x1ed600
    if (g_viewGlobals) {
        g_viewGlobals->oldViewType = 0xffffffff;     // 0x1ed600 [0x6d5744]
    }
    // 0x1ed604 (strb — byte store)
    if (g_renderGlobals) {
        g_renderGlobals->wallRendFlag = 0;           // 0x1ed604 [0x6f041c]
    }
    // 0x1ed608
    if (g_viewGlobals) {
        g_viewGlobals->viewType = 0;                 // 0x1ed608 [0x6d55dc]
    }
    // 0x1ed610/16
    if (g_renderGlobals) {
        g_renderGlobals->runDir = 0;                 // 0x1ed610 [0x6f0458]
        g_renderGlobals->lineName = 0;               // 0x1ed616 [0x6f044c]
    }

    // ── epilogue ───────────────────────────────────────────────────────────
    // 0x1ed61a bl WgpEntry(-1, 1, 6) -> p1 (the 12-byte slot)
    WgpSlot* p1 = nullptr;
    if (s_wgpEntry) p1 = s_wgpEntry(-1, 1, 6);

    // 0x1ed620 str r0, [0x6d8af4] — WgpAddr = p1
    if (g_wgpAddrSlot) *g_wgpAddrSlot = p1;

    // 0x1ed61e ldr r2, [p1, #0x0] ; 0x1ed626 str r2, [0x6f05a4] — HwgpMain
    HWinGroup* mainGrp = p1 != nullptr ? p1->group : nullptr;
    if (g_renderGlobals) g_renderGlobals->hwgpMain = static_cast<void*>(mainGrp);

    // 0x1ed628 bl WgpGetWin0(HwgpMain) -> win0 ; 0x1ed630 ldr r0, [win0, #0x14]
    HWin* win0 = s_wgpGetWin0
        ? static_cast<HWin*>(s_wgpGetWin0(mainGrp)) : nullptr;

    // 0x1ed636 ldr r2, [0x7337a4] — the matrix src ptr, loaded ONCE (saved to
    // sp[0x8] in the original, reused by the next two Assign44 calls)
    const void* src = g_matrixSrcSlot ? *g_matrixSrcSlot : nullptr;

    // 0x1ed63e bl Assign44(mat + 0xb0, src)
    if (s_assign44) {
        HWinMatBlock* mat = win0
            ? static_cast<HWinMatBlock*>(win0->matBlock) : nullptr;
        if (mat) s_assign44(mat->matB0, src);
    }
    // 0x1ed644 bl WgpGetWin0(HwgpMain) AGAIN (not cached) ;
    // 0x1ed64e bl Assign44(mat + 0x70, src)
    if (s_wgpGetWin0) {
        win0 = static_cast<HWin*>(s_wgpGetWin0(mainGrp));
    }
    if (s_assign44) {
        HWinMatBlock* mat = win0
            ? static_cast<HWinMatBlock*>(win0->matBlock) : nullptr;
        if (mat) s_assign44(mat->mat70, src);
    }
    // 0x1ed654 bl WgpGetWin0(HwgpMain) AGAIN ;
    // 0x1ed65e bl Assign44(mat + 0x30, src)
    if (s_wgpGetWin0) {
        win0 = static_cast<HWin*>(s_wgpGetWin0(mainGrp));
    }
    if (s_assign44) {
        HWinMatBlock* mat = win0
            ? static_cast<HWinMatBlock*>(win0->matBlock) : nullptr;
        if (mat) s_assign44(mat->mat30, src);
    }

    // 0x1ed668 str r1, [sp, #0x28] — cmd[5] = 3 (the type slot, +0x14)
    // 0x1ed66a ldr r2, [HwgpMain, #0x8] ; 0x1ed66c ldr r2, [r2, #0x0] ;
    // 0x1ed66e add r2, r2, #0x334 ; 0x1ed672 str r2, [cmd, #0x0] — RAW loads
    // (winArray is grp+0x08 per WgpGetWin0's own disassembly; NO 4th call)
    // 0x1ed676 bl DALScreenAdd(cmd)
    {
        uintptr_t cmd[6] = {0, 0, 0, 0, 0, 0};  // words 1..4: stack residue in
                                                // the original; deterministic
                                                // zero here
        cmd[5] = 3;
        if (mainGrp != nullptr && mainGrp->winArray != nullptr)
            cmd[0] = reinterpret_cast<uintptr_t>(mainGrp->winArray[0]) + 0x334;
        if (s_dalScreenAdd) s_dalScreenAdd(cmd);
    }

    // 0x1ed680 bl WgpEntry(-1, 0, 7) -> p2
    WgpSlot* p2 = nullptr;
    if (s_wgpEntry) p2 = s_wgpEntry(-1, 0, 7);

    // 0x1ed686 str r0, [0x6d8af8] — WgpHmAddr = p2
    if (g_wgpHmAddrSlot) *g_wgpHmAddrSlot = p2;

    // 0x1ed684 ldr r2, [p2, #0x0] ; 0x1ed68c str r2, [0x6f059c] — HwgpHuman
    HWinGroup* humanGrp = p2 != nullptr ? p2->group : nullptr;
    if (g_renderGlobals)
        g_renderGlobals->hwgpHuman = static_cast<void*>(humanGrp);

    // 0x1ed68e bl WgpGetWin0(HwgpHuman) -> winH ; 0x1ed694 bl WinSetClearType
    void* winH = s_wgpGetWin0 ? s_wgpGetWin0(humanGrp) : nullptr;
    if (s_winSetClearType) s_winSetClearType(winH, 0);

    // 0x1ed69a bl WinOpen(5) -> hwinFar ; 0x1ed6a0 str [0x6f05a0] ;
    // 0x1ed6a4 bl WinSetClearType(hwinFar, 0)
    void* hwinFar = s_winOpen ? s_winOpen(5) : nullptr;
    if (g_renderGlobals) g_renderGlobals->hwinFar = hwinFar;
    if (s_winSetClearType) s_winSetClearType(hwinFar, 0);

    // 0x1ed6a8 bl InitMainGame
    if (s_initMainGame) s_initMainGame();

    // 0x1ed6ac ldr r0, [0x6f05a4] (READ AGAIN) ; 0x1ed6ae bl
    // trRilSetRendWindow ; 0x1ed6b2 ldr r0, [0x6f059c] (READ AGAIN) ;
    // 0x1ed6b4 bl trRilSetRendWindow
    if (g_renderGlobals && s_trRilSetRendWindow)
        s_trRilSetRendWindow(g_renderGlobals->hwgpMain);
    if (g_renderGlobals && s_trRilSetRendWindow)
        s_trRilSetRendWindow(g_renderGlobals->hwgpHuman);

    // 0x1ed6b8 bl BgInitWork ; 0x1ed6bc bl DenEnableSend
    if (s_bgInitWork) s_bgInitWork();
    if (s_denEnableSend) s_denEnableSend();

    // 0x1ed6c0 ldr r3, [sp, #0xc] ; 0x1ed6c2 ldr r0, [st, #0x0] ;
    // 0x1ed6c4 bl initGameData(st[0])
    if (s_initGameData) s_initGameData(st ? st->word0 : 0);
    // 0x1ed6c8 ldr r12, [sp, #0xc] ; 0x1ed6cc ldr r0, [st, #0x8] ;
    // 0x1ed6d0 bl setGameData(st[2])
    if (s_setGameData) s_setGameData(st ? st->word2 : 0);

    // 0x1ed6d4 movs r0, #1 ; 0x1ed6d6 vldr s0, =0.65f ; 0x1ed6da bl
    // getRendPow(1, 0.65f)
    if (s_getRendPow) (void)s_getRendPow(1, 0.65f);

    // 0x1ed6de ldr r4, [0x6f044c] (LineName READ AGAIN) ; 0x1ed6e2 bl
    // GetStageDir -> stageDir ; 0x1ed6ea bl GetLineDir(LineName, stageDir) ;
    // 0x1ed6ee str r0, [0x6f0458] (RunDir)
    int stageDir = s_getStageDir ? s_getStageDir() : 0;
    const int lineName = g_renderGlobals ? g_renderGlobals->lineName : 0;
    const int runDir = s_getLineDir ? s_getLineDir(lineName, stageDir) : 0;
    if (g_renderGlobals) g_renderGlobals->runDir = runDir;

    // 0x1ed6f4 bl getCurProc -> cur ; 0x1ed6f6 cmp cur, #2
    const int cur = s_getCurProc ? s_getCurProc() : 0;
    if (cur != 2) {
        // 0x1ed6fc bl CdSyncRead ; return
        if (s_cdSyncRead) s_cdSyncRead();
    } else {
        // 0x1ed702 mov r0, #-1 ; 0x1ed704 bl startDemo(-1) ; return
        if (s_startDemo) s_startDemo(-1);
    }
}

}  // namespace dgf
