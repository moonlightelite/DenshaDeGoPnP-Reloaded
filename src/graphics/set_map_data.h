// src/graphics/set_map_data.h - the byte-exact port of setMapData (0x1ed7e9),
// the map-data setter: the game runs this when it (re)enters the main game to
// (re)build the whole map record table and boot the map/render subsystem.
//
// setMapData is a straight-line 35-step sequence (no loops in the C sense; one
// do-while record walk): two getStationStatus() calls (the first is HELD in a
// register for the tail — its word0 becomes LineName and word6 becomes the
// trStInitMainStation argument; the second's word0 becomes the GetStartRoute
// argument), the route-bin base publish (RouteTable = RouteTableAll =
// rb + 4), the DatMapping/SetBaseStartRoute/GetStartRoute triple, the
// StartRoute/RunRoutePos trio, the GetStagePointBank -> CurrentPoint store,
// then the _MapHead record-table walk (the 0x10-byte stride fill: each record
// i gets midpoint = P[i+1].lowerBound + the C-truncating ((P[i].upperBound -
// P[i+1].lowerBound) / 2), the loop stops when the NEXT record's lowerBound
// goes negative, and the last valid record's midpoint gets the sentinel
// 0x1869f — the 32-bit address of the BSS object DAT_0001869f, 100000
// decimal, the game's 100km rail-position clamp), then the three DAT-head
// count reads (RailModel/WallModel/Texture Max + PdbMapping), the LineName
// store, the 9-call map-subsystem boot epilogue, and the ClearSaveViewMode
// tail call.
//
// Source of truth: Ghidra program `dgf`, setMapData @ 0x1ed7e8 (Thumb +1;
// body 0x1ed7e8..0x1ed928, 107 instructions). Raw disassembly (GROUND TRUTH),
// verified instruction-by-instruction, with the callee names resolved against
// the binary's symbol table: local/research/dumps/disasm_setMapData.txt.
// Every call site and store in impl_SetMapData below carries its original
// instruction address.
//
// ── The _MapHead record table (verified; matches assets/map_data.h) ────────
// The _MapHead global (0x6e6cec) holds a POINTER P to the record table. The
// records are 0x10 bytes, record i at P + i*0x10 (P[0] at P+0x00):
//   +0x00  lowerBound  i32 — the rail-position lower boundary; a record with
//                            lowerBound < 0 is the table terminator
//   +0x04  upperBound  i32 — the rail-position upper boundary
//   +0x08  midpoint    i32 — setMapData writes: P[i+1].lowerBound +
//                            (P[i].upperBound - P[i+1].lowerBound)/2, the C
//                            signed (round-toward-zero) division;
//                            the last valid record gets the 0x1869f sentinel
//                            instead (its area extends to the 100km clamp)
//   +0x0C  (unused)    i32 — no consumer in setMapData (zero in the shipped
//                            map.dat files)
// The walk: the initial check is on P[1].lowerBound (0x1ed85a/5e); record i
// is processed iff P[i+1].lowerBound >= 0; after processing record i the loop
// loads P[i+2].lowerBound and continues while it stays >= 0 (0x1ed882/84/86).
// So with count records processed the sentinel lands in P[count].midpoint —
// the last valid record's midpoint slot (0x1ed8b8, via lr = P + count*0x10).
//
// ── The divide-by-2 (exact ARM idiom, verified) ────────────────────────────
// The midpoint diff goes through the ARM "truncating divide by 2" idiom:
//   0x1ed876 subs r5, r5, r3           diff = upper - nextLower
//   0x1ed878 add.w r5, r5, r5 lsr #31  diff += (diff < 0) ? 1 : 0   [LSR = 0/1]
//   0x1ed87c add.w r3, r3, r5 asr #1   mid = nextLower + (diff' >> 1) [ASR]
// The LOGICAL lsr #31 yields 0 or 1 (NOT a sign extension); adding it and
// then arithmetic-shifting by 1 is exactly round-toward-zero division by 2
// — i.e. C++'s signed `diff / 2` (verified equal for all int32 diff; a floor
// division would differ for a negative odd diff). impl_SetMapData uses the
// plain signed division, which is byte-identical.
//
// ── Process-global layout (32-bit ARM, verified) ────────────────────────────
//   0x6e6cec  _MapHead           ptr  — -> the MapRecord table (read; the
//                                         table itself is written in place)
//   0x6f04e4  RouteTable         ptr  — set to getRouteBinAddr() + 4
//   0x6d8af0  RouteTableAll      ptr  — set to getRouteBinAddr() + 4
//   0x6f0428  StartRoute         i32  — set to GetStartRoute(st2->word0)
//   0x6f0434  RunRoutePos[0]     i32  — set to StartRoute (same value)
//   0x6f0438  RunRoutePos[1]     i32  — set to 0
//   0x6ec208  CurrentPoint       i32  — set to GetStagePointBank()
//   0x6f0550  TextureMax         i32  — 0, then _TextureDatHead->count if set
//   0x6f055c  WallModelMax       i32  — 0, then _WallModelDatHead->count
//   0x6f0560  RailModelMax       i32  — 0, then _RailModelDatHead->count
//   0x6f0570  _TextureDatHead    ptr  — read (DAT_HEAD; ->count into Max)
//   0x6f0590  _WallModelDatHead  ptr  — read (DAT_HEAD; ->count into Max)
//   0x6f0598  _RailModelDatHead  ptr  — read (DAT_HEAD; ->count into Max,
//                                         passed to PdbMapping)
//   0x6f044c  LineName           i32  — set to st1->word0 (the FIRST
//                                         getStationStatus result)
// The RouteTable/RouteTableAll and the three DAT heads are 32-bit pointers in
// the original; in the 64-bit host they are host pointers (void*). The
// DAT_HEAD is the 8-byte "dAT\0" + count container header (assets/dat_loader.h
// models the same shape as DatHeader; only +0x04, the count word, is read
// here — the PdbMapping seam takes the head pointer as-is).
//
// ── Porting conventions (matching map_free_2.h / map_init.h / pos_to_map_
//    area.h) ─────────────────────────────────────────────────────────────────
//  * The original is a 32-bit ARM binary; the 32-bit addresses above are the
//    audit trail. What is preserved byte-exactly is the BEHAVIOUR (control
//    flow + the exact sequence of operations and their arguments, including
//    the C-truncating-division idiom and the sentinel store).
//  * The 18 distinct sub-calls (19 call sites — getStationStatus is called
//    twice) are SEAMS — bindable function pointers. An unbound seam is
//    skipped (null-guarded); the original always calls, the bindings are the
//    port's wiring.
//  * The 13 process-globals are SEAMS: file-static inline slot pointers the
//    host binds to the real mirrors and the test binds to fixtures. The
//    MapRecord / StationStatus / DatHead records are re-implemented 64-bit
//    with static_asserts on the original offsets; the port accesses their
//    members, never raw 32-bit offsets.
//
// ── UNBOUND in the host (not wired yet) ─────────────────────────────────────
// The stub dgf::SetMapData() in native_ports.h is replaced by a forwarder to
// impl_SetMapData() at integration; the seams are bound there (the real
// native_ports.h callees and the session mirrors for the globals). Until then
// the byte-exact test (tests/set_map_data_test.cpp) is the only consumer; it
// supplies recording fixtures for every seam.

#pragma once

#include <cstddef>
#include <cstdint>

namespace dgf {

namespace setmapdata_detail {

// ── The map record (32-bit offsets in comments; 64-bit re-impl, all i32 so
//    the layout is identical on the host) ────────────────────────────────────
struct MapRecord {
    int32_t lowerBound;  // +0x00 — the rail-position lower boundary
    int32_t upperBound;  // +0x04 — the rail-position upper boundary
    int32_t midpoint;    // +0x08 — the derived threshold (setMapData's target)
    int32_t unused0C;    // +0x0C — no consumer (zero in the shipped map.dat)
};
static_assert(sizeof(MapRecord) == 0x10, "MapRecord stride must be 0x10");
static_assert(offsetof(MapRecord, lowerBound) == 0x00,
              "MapRecord.lowerBound offset drift");
static_assert(offsetof(MapRecord, upperBound) == 0x04,
              "MapRecord.upperBound offset drift");
static_assert(offsetof(MapRecord, midpoint) == 0x08,
              "MapRecord.midpoint offset drift");
static_assert(offsetof(MapRecord, unused0C) == 0x0c,
              "MapRecord.unused0C offset drift");

// ── The station-status block (getStationStatus result) ──────────────────────
// The original reads word0 of BOTH calls (st1->word0 -> LineName,
// st2->word0 -> the GetStartRoute argument) and word6 of the FIRST call
// (st1->word6 -> the trStInitMainStation argument, ldr r0, [r7, #0x18] at
// 0x1ed918). The port keeps all seven words so the host can bind the real
// block (or a fixture) without offset gymnastics.
struct StationStatus {
    int32_t word0;  // +0x00
    int32_t word1;  // +0x04
    int32_t word2;  // +0x08
    int32_t word3;  // +0x0c
    int32_t word4;  // +0x10
    int32_t word5;  // +0x14
    int32_t word6;  // +0x18 — the trStInitMainStation argument
};
static_assert(sizeof(StationStatus) == 0x1c, "StationStatus size drift");
static_assert(offsetof(StationStatus, word0) == 0x00,
              "StationStatus.word0 offset drift");
static_assert(offsetof(StationStatus, word6) == 0x18,
              "StationStatus.word6 offset drift");

// ── The DAT_HEAD container header (only ->count is read here) ───────────────
// The 8-byte "dAT\0" + entry-count header of a DAT file (assets/dat_loader.h's
// DatHeader has the same shape; setMapData reads the +0x04 count word into the
// *Max globals and hands the head pointer to PdbMapping untouched).
struct DatHead {
    int32_t magic;  // +0x00 — the "dAT\0" word (0x00544164)
    int32_t count;  // +0x04 — the entry count (stored into the *Max globals)
};
static_assert(sizeof(DatHead) == 0x08, "DatHead size drift");
static_assert(offsetof(DatHead, count) == 0x04, "DatHead.count offset drift");

// ── The terminator sentinel ─────────────────────────────────────────────────
// The original stores the 32-bit constant 0x1869f into the last valid record's
// midpoint (0x1ed8b8: str r6, [lr, #8], r6 = 0x0001869f via movw/movt). It is
// the address of the BSS object DAT_0001869f — 100000 decimal, the game's
// 100km maximum rail position (the setBonusScore score clamp uses the same
// 0x1869f constant as its ceiling). The port stores the same 32-bit value.
constexpr int32_t kMapEndSentinel = 0x1869f;

// ── Function seams (original addresses, exact call shapes) ──────────────────
using GetStationStatusFn = StationStatus* (*)();  // 0x20ec08 (calls 1 and 4)
using MappingMapFn = void (*)();                  // 0x1edad4
using GetRouteBinAddrFn = int32_t* (*)();         // 0x1ed9d0
using DatMappingFn = void (*)(int32_t*);          // 0x1b1d5c
using SetBaseStartRouteFn = void (*)(int32_t*);   // 0x1ee610
using GetStartRouteFn = int32_t (*)(int32_t);     // 0x1ee634
using GetStagePointBankFn = int32_t (*)();        // 0x1a0fbc
using PdbMappingFn = void (*)(void*);             // 0x203110 (DAT_HEAD*)
using TrMallocEventTableFn = void (*)();          // 0x1c1824
using TrStMallocMainStationTableFn = void (*)();  // 0x20ed24
using TrEvInitMainEventTableFn = void (*)();      // 0x1c1adc
using TrStInitMainStationTableFn = void (*)();    // 0x20ed5c
using TrEvSetEventDistFn = void (*)();            // 0x210060
using TrEvInitMainEventGrpTableFn = void (*)();   // 0x1c18e4
using TrStInitMainStationGrpTableFn = void (*)(); // 0x20f5a4
using MakeTaikouListFn = void (*)();              // 0x1bedd0
using TrStInitMainStationFn = void (*)(int32_t);  // 0x210780
using ClearSaveViewModeFn = void (*)();           // 0x1cb694 (tail call)

inline GetStationStatusFn s_getStationStatus = nullptr;
inline MappingMapFn s_mappingMap = nullptr;
inline GetRouteBinAddrFn s_getRouteBinAddr = nullptr;
inline DatMappingFn s_datMapping = nullptr;
inline SetBaseStartRouteFn s_setBaseStartRoute = nullptr;
inline GetStartRouteFn s_getStartRoute = nullptr;
inline GetStagePointBankFn s_getStagePointBank = nullptr;
inline PdbMappingFn s_pdbMapping = nullptr;
inline TrMallocEventTableFn s_trMallocEventTable = nullptr;
inline TrStMallocMainStationTableFn s_trStMallocMainStationTable = nullptr;
inline TrEvInitMainEventTableFn s_trEvInitMainEventTable = nullptr;
inline TrStInitMainStationTableFn s_trStInitMainStationTable = nullptr;
inline TrEvSetEventDistFn s_trEvSetEventDist = nullptr;
inline TrEvInitMainEventGrpTableFn s_trEvInitMainEventGrpTable = nullptr;
inline TrStInitMainStationGrpTableFn s_trStInitMainStationGrpTable = nullptr;
inline MakeTaikouListFn s_makeTaikouList = nullptr;
inline TrStInitMainStationFn s_trStInitMainStation = nullptr;
inline ClearSaveViewModeFn s_clearSaveViewMode = nullptr;

// ── Global-data seams (bindable slot pointers; 32-bit addresses in comments) ─
// The route-table publishes and the three DAT heads are 32-bit pointer words
// in the original; the host mirrors hold host pointers (void*).
inline void**    p_routeTable        = nullptr;   // 0x6f04e4
inline void**    p_routeTableAll     = nullptr;   // 0x6d8af0
inline int32_t*  p_startRoute        = nullptr;   // 0x6f0428
inline int32_t*  p_runRoutePos       = nullptr;   // 0x6f0434 (RunRoutePos[0];
                                                  //        [1] at +4 = 0x6f0438)
inline int32_t*  p_lineName          = nullptr;   // 0x6f044c
inline int32_t*  p_textureMax        = nullptr;   // 0x6f0550
inline int32_t*  p_wallModelMax      = nullptr;   // 0x6f055c
inline int32_t*  p_railModelMax      = nullptr;   // 0x6f0560
inline void**    p_textureDatHead    = nullptr;   // 0x6f0570
inline void**    p_wallModelDatHead  = nullptr;   // 0x6f0590
inline void**    p_railModelDatHead  = nullptr;   // 0x6f0598
inline int32_t*  p_currentPoint      = nullptr;   // 0x6ec208
// The _MapHead global (0x6e6cec): a pointer to the MapRecord table. Non-const
// because setMapData writes the midpoints in place (pos_to_map_area.h keeps
// its own read-only seam; the host binds both to the same mirror).
inline MapRecord** p_mapHead         = nullptr;   // 0x6e6cec

}  // namespace setmapdata_detail

// ── impl_SetMapData — the byte-exact port ───────────────────────────────────
// Returns void (the original tail-calls ClearSaveViewMode, a void function).
// The control flow, call sequence, arguments, the record-table fill, the
// truncating divide-by-2 idiom and every store follow the disassembly
// order — each line carries its original instruction address.
inline void impl_SetMapData() {
    namespace sm = setmapdata_detail;

    // 0x1ed7ea: bl getStationStatus() -> r7 (st1: held for the tail — its
    // word0 -> LineName, word6 -> trStInitMainStation).
    sm::StationStatus* st1 = sm::s_getStationStatus ? sm::s_getStationStatus()
                                                    : nullptr;

    // 0x1ed7f0: bl MappingMap()
    if (sm::s_mappingMap) sm::s_mappingMap();

    // 0x1ed7f4: bl getRouteBinAddr() -> r4 (rb)
    int32_t* rb = sm::s_getRouteBinAddr ? sm::s_getRouteBinAddr() : nullptr;

    // 0x1ed7fa: bl getStationStatus() (2nd call) -> r5 (st2: word0 -> the
    // GetStartRoute argument).
    sm::StationStatus* st2 = sm::s_getStationStatus ? sm::s_getStationStatus()
                                                    : nullptr;

    // 0x1ed806: r1 = r4 + 4 (one int32 past the route-bin base); 0x1ed814/16:
    // RouteTable = RouteTableAll = rb + 4.
    const void* table = rb ? static_cast<const void*>(rb + 1) : nullptr;
    if (sm::p_routeTable) sm::p_routeTable[0] = const_cast<void*>(table);  // 0x1ed814
    if (sm::p_routeTableAll) sm::p_routeTableAll[0] = const_cast<void*>(table);  // 0x1ed816

    // 0x1ed818: bl DatMapping(rb)
    if (sm::s_datMapping) sm::s_datMapping(rb);

    // 0x1ed81e: bl SetBaseStartRoute(rb)
    if (sm::s_setBaseStartRoute) sm::s_setBaseStartRoute(rb);

    // 0x1ed822: r0 = st2->word0 ; 0x1ed824: bl GetStartRoute(r0) -> sr
    const int32_t sr =
        (sm::s_getStartRoute && st2) ? sm::s_getStartRoute(st2->word0) : 0;

    // 0x1ed83a: str 0, [0x6f0438] (RunRoutePos[1] = 0)
    if (sm::p_runRoutePos) sm::p_runRoutePos[1] = 0;

    // 0x1ed83c: str sr, [0x6f0428] (StartRoute = sr)
    if (sm::p_startRoute) *sm::p_startRoute = sr;

    // 0x1ed83e: str sr, [0x6f0434] (RunRoutePos[0] = sr)
    if (sm::p_runRoutePos) sm::p_runRoutePos[0] = sr;

    // 0x1ed840: bl GetStagePointBank() -> r0 (cp)
    const int32_t cp = sm::s_getStagePointBank ? sm::s_getStagePointBank() : 0;

    // 0x1ed854: lr = *_MapHead (P) — read between the call and the store,
    // exactly as the original.
    sm::MapRecord* P = sm::p_mapHead ? *sm::p_mapHead : nullptr;

    // 0x1ed858: str cp, [0x6ec208] (CurrentPoint = cp)
    if (sm::p_currentPoint) *sm::p_currentPoint = cp;

    // ── the record-table walk (0x1ed85a..0x1ed886) ─────────────────────────
    // P[i].midpoint = P[i+1].lowerBound + the C-truncating
    // ((P[i].upperBound - P[i+1].lowerBound)/2), for i = 0..count-1, where
    // record i is processed iff P[i+1].lowerBound >= 0. The ARM
    // truncating-division idiom (diff += diff lsr 31; diff' asr 1) is
    // exactly C's signed diff / 2 (see the header note), which the port
    // uses.
    if (P) {
        int32_t count = 0;
        // 0x1ed85a: r3 = P[1].lowerBound ; 0x1ed85e/60-68: cmp/ittt ge — enter
        // the walk only when P[1].lowerBound >= 0 (else count stays 0 and the
        // original jumps to 0x1ed926).
        if (P[1].lowerBound >= 0) {
            int32_t i = 0;
            int32_t nextLower = P[1].lowerBound;  // r3 (record[i+1].lowerBound)
            for (;;) {
                // 0x1ed86a: r4 = P + i*0x10 (&P[i]) ; 0x1ed870: count++
                count += 1;
                // 0x1ed872: r5 = P[i].upperBound ; 0x1ed876: diff = upper -
                // nextLower ; 0x1ed878: diff += (diff lsr 31) — the LOGICAL
                // shift adds 1 iff diff < 0 ; 0x1ed87c: half = (diff' asr 1).
                // The lsr/asr pair is exactly round-toward-zero division by
                // 2 — C++'s signed diff / 2 (a floor division would differ
                // for a negative odd diff). 0x1ed880: store.
                const int32_t diff = P[i].upperBound - nextLower;
                P[i].midpoint = nextLower + diff / 2;
                // 0x1ed882: r3 = P[i+2].lowerBound ; 0x1ed884/86: cmp / bge
                // loop while it stays >= 0.
                i += 1;
                nextLower = P[i + 1].lowerBound;
                if (nextLower < 0) break;
            }
        }
        // 0x1ed888: r2 = count << 4 ; 0x1ed8a6: lr = P + count*0x10 ;
        // 0x1ed8b8: str 0x1869f, [lr, #8] — the last valid record's midpoint
        // gets the 100km sentinel (the early path does the same with count=0:
        // P[0].midpoint = 0x1869f).
        P[count].midpoint = sm::kMapEndSentinel;
    }

    // 0x1ed89a: r0 = _RailModelDatHead — the head is read BEFORE the zero
    // stores and the sentinel, exactly as the original.
    sm::DatHead* railHead =
        sm::p_railModelDatHead ? static_cast<sm::DatHead*>(*sm::p_railModelDatHead)
                               : nullptr;

    // 0x1ed8bc: RailModelMax = 0 ; 0x1ed8be: WallModelMax = 0 ; 0x1ed8c0:
    // TextureMax = 0 (assembly order).
    if (sm::p_railModelMax) *sm::p_railModelMax = 0;
    if (sm::p_wallModelMax) *sm::p_wallModelMax = 0;
    if (sm::p_textureMax) *sm::p_textureMax = 0;

    // 0x1ed8c2: cbz r0 ; 0x1ed8c4: r2 = railHead->count ; 0x1ed8c6:
    // RailModelMax = r2 ; 0x1ed8c8: bl PdbMapping(railHead).
    if (railHead) {
        if (sm::p_railModelMax) *sm::p_railModelMax = railHead->count;
        if (sm::s_pdbMapping) sm::s_pdbMapping(railHead);
    }
    // 0x1ed8cc-8da: _WallModelDatHead ? WallModelMax = ->count : (keep 0).
    sm::DatHead* wallHead =
        sm::p_wallModelDatHead ? static_cast<sm::DatHead*>(*sm::p_wallModelDatHead)
                               : nullptr;
    if (wallHead && sm::p_wallModelMax) *sm::p_wallModelMax = wallHead->count;
    // 0x1ed8dc-8ea: _TextureDatHead ? TextureMax = ->count : (keep 0).
    sm::DatHead* texHead =
        sm::p_textureDatHead ? static_cast<sm::DatHead*>(*sm::p_textureDatHead)
                             : nullptr;
    if (texHead && sm::p_textureMax) *sm::p_textureMax = texHead->count;

    // 0x1ed8ec: r2 = st1->word0 ; 0x1ed8f6: LineName = r2 (the FIRST
    // getStationStatus result, held in r7).
    if (sm::p_lineName) *sm::p_lineName = st1 ? st1->word0 : 0;

    // 0x1ed8f8: bl trMallocEventTable()
    if (sm::s_trMallocEventTable) sm::s_trMallocEventTable();
    // 0x1ed8fc: bl trStMallocMainStationTable()
    if (sm::s_trStMallocMainStationTable) sm::s_trStMallocMainStationTable();
    // 0x1ed900: bl trEvInitMainEventTable()
    if (sm::s_trEvInitMainEventTable) sm::s_trEvInitMainEventTable();
    // 0x1ed904: bl trStInitMainStationTable()
    if (sm::s_trStInitMainStationTable) sm::s_trStInitMainStationTable();
    // 0x1ed908: bl trEvSetEventDist()
    if (sm::s_trEvSetEventDist) sm::s_trEvSetEventDist();
    // 0x1ed90c: bl trEvInitMainEventGrpTable()
    if (sm::s_trEvInitMainEventGrpTable) sm::s_trEvInitMainEventGrpTable();
    // 0x1ed910: bl trStInitMainStationGrpTable()
    if (sm::s_trStInitMainStationGrpTable) sm::s_trStInitMainStationGrpTable();
    // 0x1ed914: bl makeTaikouList()
    if (sm::s_makeTaikouList) sm::s_makeTaikouList();

    // 0x1ed918: r0 = st1->word6 ; 0x1ed91a: bl trStInitMainStation(r0).
    if (sm::s_trStInitMainStation && st1)
        sm::s_trStInitMainStation(st1->word6);

    // 0x1ed922: b.w ClearSaveViewMode() (tail call).
    if (sm::s_clearSaveViewMode) sm::s_clearSaveViewMode();
}

}  // namespace dgf
