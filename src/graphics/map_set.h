// src/graphics/map_set.h — the byte-exact port of MapSet (0x1ed92d), the
// map-commit sequence the game runs when it (re)loads the active map bank.
//
// MapSet is a pure call sequence over process globals — 37 Thumb instructions
// (0x1ed92c..0x1ed9a7), no local state, no loops. Source of truth: Ghidra
// program `dgf`, MapSet @ 0x1ed92d. Raw disassembly (GROUND TRUTH), with the
// per-instruction references kept in the impl below:
//
//   001ed92c: push {r4,lr}
//   001ed92e: movw r4, #0x42c        ; r4 = 0x6f042c (MapBank)
//   001ed932: bl 0x001ed7e8          ; setMapData()
//   001ed936: movt r4, #0x6f
//   001ed93a: bl 0x0020ec08          ; r0 = getStationStatus()
//   001ed93e: movw r3, #0x44c        ; r3 = 0x6f044c (_LineName)
//   001ed942: ldr r1, [r0,#0x18]     ; r1 = station_status+0x18 (station ID)
//   001ed944: movt r3, #0x6f
//   001ed948: ldr r0, [r3,#0x0]      ; r0 = *(0x6f044c) = _LineName
//   001ed94a: bl 0x0020ecec          ; r0 = trStStationIDToName(_LineName, stId)
//   001ed94e: bl 0x002103d0          ; r0 = trStGetMainStationEvent(name)
//   001ed952: ldr r3, [r0,#0x4]      ; r3 = event_record+0x04 (game EVENT_TAG*)
//   001ed954: vmov.f32 s15, 0x3fa00000 ; s15 = 1.25f
//   001ed958: ldr r3, [r3,#0x20]     ; r3 = event_tag+0x20 (source RAIL_TRIG*)
//   001ed95a: vldr.32 s0, [r3,#0x10] ; s0 = rail_trig+0x10 (SIGNED word)
//   001ed95e: vcvt.f32.s32 s0, s0
//   001ed962: vmul.f32 s0, s0, s15   ; pos = (float)word * 1.25f
//   001ed966: bl 0x00209600          ; r0 = PosToMapArea(pos)  (returns the
//   001ed96a: movw r3, #0x430            area index in r0; Ghidra typed it
//   001ed96e: ldr r1, [r4,#0x0]            void, the walk's r0 is the result)
//   001ed970: movt r3, #0x6f         ; r3 = 0x6f0430 (_MapArea)
//   001ed974: str r0, [r3,#0x0]      ; _MapArea = area
//   001ed976: bl 0x001ee6bc          ; GameLoadDataMap(area, MapBank)
//   001ed97a: bl 0x00213a38          ; r0 = getCurProc()
//   001ed97e: cmp r0, #0x2
//   001ed980: beq 0x001ed9a0
//   001ed982: bl 0x001ad198          ;   CdSyncRead()          (curProc != 2)
//   001ed986: ldr r0, [r4,#0x0]      ; r0 = MapBank (READ AGAIN — the original
//   001ed988: bl 0x001eeabc              reloads 0x6f042c, not a reuse)
//   001ed98c: bl 0x001a5200          ; BgSetData()
//   001ed990: bl 0x001dc2ac          ; GameViewInit()
//   001ed994: bl 0x00209bc0          ; TransAllTexFast()
//   001ed998: pop.w {r4,lr}
//   001ed99c: b.w 0x00209734         ; RendMapON() (tail branch)
//   001ed9a0: movs r0, #0x1
//   001ed9a2: bl 0x001e434c          ; startDemo(1)           (curProc == 2)
//   001ed9a6: b 0x001ed986           ; -> GameMappingDataMap
//
// The data flow between the calls (the only non-call code in the body):
//   station ID  = getStationStatus()+0x18
//   name        = trStStationIDToName(_LineName, stationID)
//   event       = trStGetMainStationEvent(name)      (0x14-byte record)
//   posWord     = *(event+0x04 -> +0x20 -> +0x10)    (signed int32)
//   pos         = (float)posWord * 1.25f
//   area        = PosToMapArea(pos)
//   _MapArea    = area
//   GameLoadDataMap(area, MapBank)
//   getCurProc() == 2 ? startDemo(1) : CdSyncRead()
//   GameMappingDataMap(MapBank) ; BgSetData() ; GameViewInit() ;
//   TransAllTexFast() ; RendMapON()
//
// Address legend (Thumb +1 stripped, matching native_ports.h):
//   setMapData             0x1ed7e9
//   getStationStatus       0x20ec09
//   trStStationIDToName    0x20eced
//   trStGetMainStationEvent 0x2103d1
//   PosToMapArea           0x209601
//   GameLoadDataMap        0x1ee6bd
//   getCurProc             0x213a39
//   CdSyncRead             0x1ad199
//   GameMappingDataMap     0x1eeabd
//   BgSetData              0x1a5201
//   GameViewInit           0x1dc2ad
//   TransAllTexFast        0x209bc1
//   RendMapON              0x209735
//   startDemo              0x1e434d
// Process globals:
//   0x6f042c MapBank   int32, the active map-bank selector (0/1; ChangeMapBank
//     0x1eefdd toggles it with ^= 1 and calls GameMappingDataMap).
//   0x6f0430 _MapArea  int32, the committed map-area index (written here).
//   0x6f044c _LineName int32, the bound line-name token (read here).
//
// ── Porting conventions (matching object_exec.h / entry_menu_sprites.h) ────
//  * The original is a 32-bit ARM binary. The layout structs below are
//    re-implemented 64-bit; the 32-bit field offsets are kept in comments and
//    kept offset-exact via pads + static_asserts so the mapping is auditable.
//    What is preserved byte-exactly is the BEHAVIOUR (control flow + the exact
//    sequence of operations and their arguments).
//  * STATIC sub-calls are SEAMS: bindable function pointers in mapset_detail
//    (the entry_menu_sprites pattern). Unbound seams are skipped (the original
//    always calls; the bindings are the port's wiring). The host binds these
//    to the real native_ports.h targets (setMapData 0x1ed7e9, RendMapON
//    0x209735, startDemo 0x1e434d, GameLoadDataMap 0x1ee6bd, ...); the
//    byte-exact test (tests/map_set_test.cpp) binds recording fixtures.
//  * The three process globals are POINTER seams (int32_t*): the host points
//    them at its real mirrors (GameState::mapBank for 0x6f042c, ...), the test
//    points them at fixtures. Reads/writes are null-guarded for the unbound
//    state; once bound the sequence is exact.
//  * MapSet reads no session field directly (its session access goes through
//    the sub-calls), so impl_MapSet takes no GameState*.
//  * The original reloads the MapBank word at 0x6f042c TWICE (before
//    GameLoadDataMap and again before GameMappingDataMap); the port mirrors
//    both reads rather than reusing one value.
//
// ── UNBOUND in the host (not wired yet) ─────────────────────────────────────
// native_ports.h keeps the no-op MapSet() stub (0x1ed92d); the integration
// replaces it with a forwarder to impl_MapSet() and binds the seams. Until
// then this header is exercised only by the byte-exact test.

#pragma once

#include <cstdint>
#include <cstddef>
#include "ptr_width.h"

namespace dgf {

// ── Layout structs (32-bit offsets in comments; pads keep them exact) ──────
// The station-status block (getStationStatus @0x20ec09 returns the fixed
// global 0x6ec13c pointing at it; fields: +0x00 station index, +0x10
// max_end_station, +0x14 next_station_index, +0x18 station ID, +0x28 flag).
struct MapStationStatus {
    uint32_t words[6];   // @0x00..@0x14 (index / max_end / next_index / ...)
    int32_t  stationId;  // @0x18 — current station ID (trStStationIDToName arg)
};
static_assert(offsetof(MapStationStatus, stationId) == 0x18,
              "MapStationStatus +0x18 offset drift");

// The 20-byte (0x14) station event-pointer record (map_data.h
// StationEventPointerRecord): five EVENT_TAG* cursors — generic, game, sound,
// effect, Taikou. MapSet reads only the game cursor (+0x04).
struct MapEventRecord {
    const void* eventBack;   // @0x00 (32-bit ptr) generic EVENT_TAG cursor
    const void* eventGame;   // @0x04 (32-bit ptr) game EVENT_TAG cursor  <- read
    const void* eventSound;  // @0x08 (32-bit ptr) sound EVENT_TAG cursor
    const void* eventEffect; // @0x0C (32-bit ptr) effect EVENT_TAG cursor
    const void* eventTaikou; // @0x10 (32-bit ptr) Taikou EVENT_TAG cursor
};

// The EVENT_TAG record (36 bytes / 0x24; map_data.h EventTagEntry). MapSet
// reads only +0x20, the source RAIL_TRIG pointer.
struct MapEventTag {
    uint32_t    words[7];   // @0x00..@0x1C (type/dispatch fields)
    const void* sourceTrig; // @0x20 (32-bit ptr) source RAIL_TRIG (alignment
};                         //    pads the 64-bit struct to 0x20)
static_assert(offsetof(MapEventTag, sourceTrig) == 7 * 4 + (kPtr > 4 ? 4 : 0),
              "MapEventTag.sourceTrig @ 0x20 on 64-bit (28B words + 4B align hole) / @ 0x1c on 32-bit");

// The RAIL_TRIG record (56 bytes / 0x38; map_data.h RailTrigEntry). MapSet
// reads only +0x10, as a SIGNED int32 (vldr.32), the map-position word.
struct MapRailTrig {
    uint32_t words[4];   // @0x00..@0x0C (gate / selector / routeID / dist)
    int32_t  mapPos10;   // @0x10 — signed position word (PosToMapArea input)
};
static_assert(offsetof(MapRailTrig, mapPos10) == 0x10,
              "MapRailTrig +0x10 offset drift");

// ── Seams (the entry_menu_sprites bindable-pointer pattern) ────────────────
namespace mapset_detail {

// Process-global mirrors: the host points these at its real mirrors, the test
// at fixtures. nullptr = unbound (reads fall back to 0, writes are dropped —
// the unbound state has no observable contract; once bound the sequence is
// byte-exact).
inline int32_t* g_mapBank  = nullptr;  // 0x6f042c MapBank   (read, twice)
inline int32_t* g_mapArea  = nullptr;  // 0x6f0430 _MapArea  (written)
inline int32_t* g_lineName = nullptr;  // 0x6f044c _LineName (read)

// Sub-call seams (original signatures; the 32-bit pointer words are 64-bit
// pointers in the clean-room build, the layout structs above are the targets).
using SetMapDataFn           = void (*)();                       // 0x1ed7e9
using GetStationStatusFn     = MapStationStatus* (*)();          // 0x20ec09
using StIDToNameFn           = int (*)(int lineName, int stationId);  // 0x20eced
using StGetMainStationEventFn = const MapEventRecord* (*)(int name);  // 0x2103d1
using PosToMapAreaFn         = int (*)(float pos);               // 0x209601
using GameLoadDataMapFn      = void (*)(int area, int mapBank);  // 0x1ee6bd
using GetCurProcFn           = int (*)();                        // 0x213a39
using StartDemoFn            = void (*)(int v);                  // 0x1e434d
using CdSyncReadFn           = void (*)();                       // 0x1ad199
using GameMappingDataMapFn   = void (*)(int mapBank);            // 0x1eeabd
using BgSetDataFn            = void (*)();                       // 0x1a5201
using GameViewInitFn         = void (*)();                       // 0x1dc2ad
using TransAllTexFastFn      = void (*)();                       // 0x209bc1
using RendMapONFn            = void (*)();                       // 0x209735

inline SetMapDataFn           s_setMapData = nullptr;
inline GetStationStatusFn     s_getStationStatus = nullptr;
inline StIDToNameFn           s_stStationIDToName = nullptr;
inline StGetMainStationEventFn s_stGetMainStationEvent = nullptr;
inline PosToMapAreaFn         s_posToMapArea = nullptr;
inline GameLoadDataMapFn      s_gameLoadDataMap = nullptr;
inline GetCurProcFn           s_getCurProc = nullptr;
inline StartDemoFn            s_startDemo = nullptr;
inline CdSyncReadFn           s_cdSyncRead = nullptr;
inline GameMappingDataMapFn   s_gameMappingDataMap = nullptr;
inline BgSetDataFn            s_bgSetData = nullptr;
inline GameViewInitFn         s_gameViewInit = nullptr;
inline TransAllTexFastFn      s_transAllTexFast = nullptr;
inline RendMapONFn            s_rendMapON = nullptr;

inline void bindSetMapData(SetMapDataFn f) { s_setMapData = f; }
inline void bindGetStationStatus(GetStationStatusFn f) { s_getStationStatus = f; }
inline void bindTrStStationIDToName(StIDToNameFn f) { s_stStationIDToName = f; }
inline void bindTrStGetMainStationEvent(StGetMainStationEventFn f) {
    s_stGetMainStationEvent = f;
}
inline void bindPosToMapArea(PosToMapAreaFn f) { s_posToMapArea = f; }
inline void bindGameLoadDataMap(GameLoadDataMapFn f) { s_gameLoadDataMap = f; }
inline void bindGetCurProc(GetCurProcFn f) { s_getCurProc = f; }
inline void bindStartDemo(StartDemoFn f) { s_startDemo = f; }
inline void bindCdSyncRead(CdSyncReadFn f) { s_cdSyncRead = f; }
inline void bindGameMappingDataMap(GameMappingDataMapFn f) {
    s_gameMappingDataMap = f;
}
inline void bindBgSetData(BgSetDataFn f) { s_bgSetData = f; }
inline void bindGameViewInit(GameViewInitFn f) { s_gameViewInit = f; }
inline void bindTransAllTexFast(TransAllTexFastFn f) { s_transAllTexFast = f; }
inline void bindRendMapON(RendMapONFn f) { s_rendMapON = f; }

}  // namespace mapset_detail

// ── MapSet (0x1ed92d) — the byte-exact port ─────────────────────────────────
// Section markers are the ORIGINAL instruction addresses (Thumb +1 stripped).
inline void impl_MapSet() {
    // 0x1ed932 bl setMapData
    if (mapset_detail::s_setMapData) mapset_detail::s_setMapData();

    // 0x1ed93a bl getStationStatus -> r0
    MapStationStatus* st = nullptr;
    if (mapset_detail::s_getStationStatus) st = mapset_detail::s_getStationStatus();

    // 0x1ed942 ldr r1,[r0,#0x18] ; 0x1ed948 ldr r0,[0x6f044c]
    const int32_t stationId = st ? st->stationId : 0;
    const int32_t lineName =
        mapset_detail::g_lineName ? *mapset_detail::g_lineName : 0;

    // 0x1ed94a bl trStStationIDToName(_LineName, stId) -> r0 = name
    int name = 0;
    if (mapset_detail::s_stStationIDToName)
        name = mapset_detail::s_stStationIDToName(lineName, stationId);

    // 0x1ed94e bl trStGetMainStationEvent(name) -> r0 = event record
    const MapEventRecord* ev = nullptr;
    if (mapset_detail::s_stGetMainStationEvent)
        ev = mapset_detail::s_stGetMainStationEvent(name);

    // 0x1ed952 ldr r3,[r0,#0x4] (game cursor) ; 0x1ed958 ldr r3,[r3,#0x20]
    // (source RAIL_TRIG) ; 0x1ed95a vldr.32 s0,[r3,#0x10] (SIGNED word)
    int32_t posWord = 0;
    if (ev != nullptr) {
        const auto* tag = static_cast<const MapEventTag*>(ev->eventGame);
        if (tag != nullptr) {
            const auto* trig = static_cast<const MapRailTrig*>(tag->sourceTrig);
            if (trig != nullptr) posWord = trig->mapPos10;
        }
    }
    // 0x1ed954 s15 = 0x3fa00000 (1.25f) ; 0x1ed95e vcvt.f32.s32 ;
    // 0x1ed962 vmul.f32 s0,s0,s15
    const float pos = static_cast<float>(posWord) * 1.25f;

    // 0x1ed966 bl PosToMapArea(pos) -> r0 = area
    int area = 0;
    if (mapset_detail::s_posToMapArea) area = mapset_detail::s_posToMapArea(pos);

    // 0x1ed974 str r0,[0x6f0430] — _MapArea = area (BEFORE the load)
    if (mapset_detail::g_mapArea) *mapset_detail::g_mapArea = area;

    // 0x1ed96e ldr r1,[0x6f042c] ; 0x1ed976 bl GameLoadDataMap(area, MapBank)
    const int32_t mapBank =
        mapset_detail::g_mapBank ? *mapset_detail::g_mapBank : 0;
    if (mapset_detail::s_gameLoadDataMap)
        mapset_detail::s_gameLoadDataMap(area, mapBank);

    // 0x1ed97a bl getCurProc -> r0 ; 0x1ed97e cmp r0,#2 ; 0x1ed980 beq
    int cur = 0;
    if (mapset_detail::s_getCurProc) cur = mapset_detail::s_getCurProc();
    if (cur == 2) {
        // 0x1ed9a0 movs r0,#1 ; 0x1ed9a2 bl startDemo(1)
        if (mapset_detail::s_startDemo) mapset_detail::s_startDemo(1);
    } else {
        // 0x1ed982 bl CdSyncRead
        if (mapset_detail::s_cdSyncRead) mapset_detail::s_cdSyncRead();
    }

    // 0x1ed986 ldr r0,[0x6f042c] (MapBank READ AGAIN) ;
    // 0x1ed988 bl GameMappingDataMap(MapBank)
    const int32_t mapBank2 =
        mapset_detail::g_mapBank ? *mapset_detail::g_mapBank : 0;
    if (mapset_detail::s_gameMappingDataMap)
        mapset_detail::s_gameMappingDataMap(mapBank2);

    // 0x1ed98c bl BgSetData
    if (mapset_detail::s_bgSetData) mapset_detail::s_bgSetData();
    // 0x1ed990 bl GameViewInit
    if (mapset_detail::s_gameViewInit) mapset_detail::s_gameViewInit();
    // 0x1ed994 bl TransAllTexFast
    if (mapset_detail::s_transAllTexFast) mapset_detail::s_transAllTexFast();
    // 0x1ed99c b.w 0x209734 (RendMapON tail branch)
    if (mapset_detail::s_rendMapON) mapset_detail::s_rendMapON();
}

}  // namespace dgf
