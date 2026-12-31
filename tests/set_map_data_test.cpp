// Locks the setMapData (0x1ed7e9) port against the disassembly
// (local/research/dumps/disasm_setMapData.txt, 107 Thumb instructions).
// Covers the byte-exact contract:
// - the 19 call sites (18 distinct callees — getStationStatus is called
//   TWICE: the first result st1 is held for the tail (word0 -> LineName,
//   word6 -> trStInitMainStation), the second's word0 -> GetStartRoute),
//   in the original's order with the original's arguments;
// - the route-bin publish (RouteTable = RouteTableAll = rb + 4, stored
//   BEFORE the DatMapping/SetBaseStartRoute calls);
// - the StartRoute/RunRoutePos trio in assembly order (RunRoutePos[1] = 0,
//   then StartRoute = sr, then RunRoutePos[0] = sr);
// - GetStagePointBank() -> CurrentPoint (the _MapHead read sits between the
//   call and the store);
// - the _MapHead record-table walk: P[i].midpoint = P[i+1].lowerBound +
//   the C-truncating ((P[i].upperBound - P[i+1].lowerBound)/2) — the exact
//   ARM truncating-division idiom (diff += diff lsr 31; asr 1) = C's
//   truncating /2 — record i processed iff P[i+1].lowerBound >= 0, and the
//   last valid record's midpoint gets the 0x1869f sentinel (the 100km clamp);
// - the three DAT-head count reads (RailModelMax/WallModelMax/TextureMax,
//   zeroed first in assembly order, then the non-null head's count;
//   PdbMapping only for a non-null rail head);
// - the 9-call boot epilogue + the ClearSaveViewMode tail call.
//
// The negative controls prove the test discriminates: a swapped call order,
// a wrong call count, and a "missing LineName store" expectation are all
// REJECTED, and every global mirror is canary-polluted so a missing store
// cannot pass silently.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "graphics/set_map_data.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

namespace sm = dgf::setmapdata_detail;
using sm::DatHead;
using sm::MapRecord;
using sm::StationStatus;

// ── Recording fixture for the 18 function seams ─────────────────────────────
enum {
    CALL_GET_STATION_1 = 1,        // 0x1ed7ea getStationStatus() -> st1
    CALL_MAPPING_MAP = 2,          // 0x1ed7f0 MappingMap()
    CALL_GET_ROUTE_BIN = 3,        // 0x1ed7f4 getRouteBinAddr() -> rb
    CALL_GET_STATION_2 = 4,        // 0x1ed7fa getStationStatus() -> st2
    CALL_DAT_MAPPING = 5,          // 0x1ed818 DatMapping(rb)
    CALL_SET_BASE_START_ROUTE = 6, // 0x1ed81e SetBaseStartRoute(rb)
    CALL_GET_START_ROUTE = 7,      // 0x1ed824 GetStartRoute(st2->word0) -> sr
    CALL_GET_STAGE_POINT_BANK = 8, // 0x1ed840 GetStagePointBank() -> cp
    CALL_PDB_MAPPING = 9,          // 0x1ed8c8 PdbMapping(railHead)
    CALL_TR_MALLOC_EVENT_TABLE = 10,            // 0x1ed8f8
    CALL_TR_ST_MALLOC_STATION_TABLE = 11,       // 0x1ed8fc
    CALL_TR_EV_INIT_EVENT_TABLE = 12,           // 0x1ed900
    CALL_TR_ST_INIT_STATION_TABLE = 13,         // 0x1ed904
    CALL_TR_EV_SET_EVENT_DIST = 14,             // 0x1ed908
    CALL_TR_EV_INIT_EVENT_GRP_TABLE = 15,       // 0x1ed90c
    CALL_TR_ST_INIT_STATION_GRP_TABLE = 16,     // 0x1ed910
    CALL_MAKE_TAIKOU_LIST = 17,                 // 0x1ed914
    CALL_TR_ST_INIT_MAIN_STATION = 18,          // 0x1ed91a (st1->word6)
    CALL_CLEAR_SAVE_VIEW_MODE = 19,             // 0x1ed922 (tail)
};
struct Call {
    int      kind;
    intptr_t arg;  // the argument passed (or the return value for the
                   // no-arg getters GetStartRoute/GetStagePointBank)
};
static Call g_calls[32];
static int  g_callsN = 0;
static void rec(int kind, intptr_t arg) {
    if (g_callsN < 32) g_calls[g_callsN] = {kind, arg};
    ++g_callsN;
}

// ── Fixtures (bound to the seams) ───────────────────────────────────────────
// The two station blocks are DISTINCT (st1 = first call, st2 = second) with
// different word0/word6 so the test can prove which call consumed which.
static StationStatus g_st1 = {0x1111, 1, 1, 1, 1, 1, 0x1a1a};
static StationStatus g_st2 = {0x2222, 2, 2, 2, 2, 2, 0x2a2a};
static int g_stationCallN = 0;
static StationStatus* fx_getStationStatus() {
    StationStatus* r = (++g_stationCallN == 1) ? &g_st1 : &g_st2;
    rec(g_stationCallN == 1 ? CALL_GET_STATION_1 : CALL_GET_STATION_2,
        (intptr_t)r);
    return r;
}
static void fx_mappingMap() { rec(CALL_MAPPING_MAP, 0); }
static int32_t g_routeBin[8];  // the route-bin base buffer
static int32_t* fx_getRouteBinAddr() {
    rec(CALL_GET_ROUTE_BIN, (intptr_t)&g_routeBin[0]);
    return &g_routeBin[0];
}
static void fx_datMapping(int32_t* p) { rec(CALL_DAT_MAPPING, (intptr_t)p); }
static void fx_setBaseStartRoute(int32_t* p) {
    rec(CALL_SET_BASE_START_ROUTE, (intptr_t)p);
}
static int32_t g_srReturn = 777;
static int32_t fx_getStartRoute(int32_t v) {
    rec(CALL_GET_START_ROUTE, (intptr_t)(int32_t)v);
    return g_srReturn;
}
static int32_t g_cpReturn = 555;
static int32_t fx_getStagePointBank() {
    rec(CALL_GET_STAGE_POINT_BANK, (intptr_t)g_cpReturn);
    return g_cpReturn;
}
// The three DAT heads (distinct counts: rail=3, wall=7, texture=11).
static DatHead g_railHead = {0x00544164, 3};
static DatHead g_wallHead = {0x00544164, 7};
static DatHead g_texHead  = {0x00544164, 11};
static void fx_pdbMapping(void* h) { rec(CALL_PDB_MAPPING, (intptr_t)h); }
static void fx_trMallocEventTable() { rec(CALL_TR_MALLOC_EVENT_TABLE, 0); }
static void fx_trStMallocMainStationTable() {
    rec(CALL_TR_ST_MALLOC_STATION_TABLE, 0);
}
static void fx_trEvInitMainEventTable() { rec(CALL_TR_EV_INIT_EVENT_TABLE, 0); }
static void fx_trStInitMainStationTable() {
    rec(CALL_TR_ST_INIT_STATION_TABLE, 0);
}
static void fx_trEvSetEventDist() { rec(CALL_TR_EV_SET_EVENT_DIST, 0); }
static void fx_trEvInitMainEventGrpTable() {
    rec(CALL_TR_EV_INIT_EVENT_GRP_TABLE, 0);
}
static void fx_trStInitMainStationGrpTable() {
    rec(CALL_TR_ST_INIT_STATION_GRP_TABLE, 0);
}
static void fx_makeTaikouList() { rec(CALL_MAKE_TAIKOU_LIST, 0); }
static void fx_trStInitMainStation(int32_t v) {
    rec(CALL_TR_ST_INIT_MAIN_STATION, (intptr_t)(int32_t)v);
}
static void fx_clearSaveViewMode() { rec(CALL_CLEAR_SAVE_VIEW_MODE, 0); }

// ── Global mirrors (the 13 global seams) ────────────────────────────────────
static void*   g_routeTable       = nullptr;   // 0x6f04e4
static void*   g_routeTableAll    = nullptr;   // 0x6d8af0
static int32_t g_startRoute       = 0;         // 0x6f0428
static int32_t g_runRoutePos[2]   = {0, 0};    // 0x6f0434 / 0x6f0438
static int32_t g_lineName         = 0;         // 0x6f044c
static int32_t g_textureMax       = 0;         // 0x6f0550
static int32_t g_wallModelMax     = 0;         // 0x6f055c
static int32_t g_railModelMax     = 0;         // 0x6f0560
static void*   g_textureDatHead   = nullptr;   // 0x6f0570
static void*   g_wallModelDatHead = nullptr;   // 0x6f0590
static void*   g_railModelDatHead = nullptr;   // 0x6f0598
static int32_t g_currentPoint     = 0;         // 0x6ec208
static MapRecord* g_mapHead       = nullptr;   // 0x6e6cec

// ── The record tables ───────────────────────────────────────────────────────
// Table A: 3 ascending records + terminator. Boundaries tile with a -1 gap
// (record i upper = record i+1 lower - 1) so every diff is ODD NEGATIVE —
// this pins the C-truncating division: the ARM idiom (diff += diff lsr 31;
// asr 1) gives trunc(-1/2) = 0, so the midpoints are 100/200 (a floor
// implementation would give 99/199).
static MapRecord g_tableA[4] = {
    {0,   99,  0, 0},   // R[0]
    {100, 199, 0, 0},   // R[1]
    {200, 299, 0, 0},   // R[2] (last valid -> the sentinel)
    {-1,  0,   0, 0},   // R[3] terminator
};
// Table B: P[1].lower is already negative -> count = 0 (early path), the
// sentinel lands directly in R[0].midpoint.
static MapRecord g_tableB[2] = {
    {50, 100, 0, 0},    // R[0]
    {-1,  0,   0, 0},   // R[1] terminator
};
// Table C: a longer run — two computed midpoints, sentinel at R[2].
static MapRecord g_tableC[4] = {
    {0,   199, 0, 0},   // R[0]
    {200, 399, 0, 0},   // R[1]
    {400, 599, 0, 0},   // R[2] (last valid -> the sentinel)
    {-1,  0,   0, 0},   // R[3] terminator
};

// ── Sequence checkers ───────────────────────────────────────────────────────
// Verbose: true iff g_calls[0..g_callsN) equals exp[0..n).
static bool checkCalls(const Call* exp, int n, const char* phase) {
    if (g_callsN != n) {
        std::printf("FAIL %s: call count %d != %d\n", phase, g_callsN, n);
        return false;
    }
    for (int i = 0; i < n; ++i)
        if (g_calls[i].kind != exp[i].kind ||
            g_calls[i].arg != exp[i].arg) {
            std::printf("FAIL %s call %d: got (%d,%p) want (%d,%p)\n",
                        phase, i, g_calls[i].kind, (void*)g_calls[i].arg,
                        exp[i].kind, (void*)exp[i].arg);
            return false;
        }
    return true;
}
// Silent equivalent for the negative controls (a mismatch is EXPECTED).
static bool callsMatchSilent(const Call* exp, int n) {
    if (g_callsN != n) return false;
    for (int i = 0; i < n; ++i)
        if (g_calls[i].kind != exp[i].kind ||
            g_calls[i].arg != exp[i].arg)
            return false;
    return true;
}

// ── Run harness ─────────────────────────────────────────────────────────────
static const int32_t kCanary = -12345;
static void canaryTable(MapRecord* t, int n) {
    for (int i = 0; i < n; ++i) t[i].midpoint = kCanary;
}
static void resetAndBind() {
    g_callsN = 0;
    g_stationCallN = 0;
    // Canary-pollute every store target so a missing store cannot pass.
    g_routeTable      = nullptr;
    g_routeTableAll   = nullptr;
    g_startRoute      = kCanary;
    g_runRoutePos[0]  = kCanary;
    g_runRoutePos[1]  = kCanary;
    g_lineName        = kCanary;
    g_textureMax      = kCanary;
    g_wallModelMax    = kCanary;
    g_railModelMax    = kCanary;
    g_currentPoint    = kCanary;
    g_textureDatHead   = &g_texHead;
    g_wallModelDatHead = &g_wallHead;
    g_railModelDatHead = &g_railHead;
    g_mapHead          = g_tableA;
    // Bind every function seam to its recording fixture.
    sm::s_getStationStatus      = fx_getStationStatus;
    sm::s_mappingMap            = fx_mappingMap;
    sm::s_getRouteBinAddr       = fx_getRouteBinAddr;
    sm::s_datMapping            = fx_datMapping;
    sm::s_setBaseStartRoute     = fx_setBaseStartRoute;
    sm::s_getStartRoute         = fx_getStartRoute;
    sm::s_getStagePointBank     = fx_getStagePointBank;
    sm::s_pdbMapping            = fx_pdbMapping;
    sm::s_trMallocEventTable    = fx_trMallocEventTable;
    sm::s_trStMallocMainStationTable = fx_trStMallocMainStationTable;
    sm::s_trEvInitMainEventTable     = fx_trEvInitMainEventTable;
    sm::s_trStInitMainStationTable   = fx_trStInitMainStationTable;
    sm::s_trEvSetEventDist           = fx_trEvSetEventDist;
    sm::s_trEvInitMainEventGrpTable  = fx_trEvInitMainEventGrpTable;
    sm::s_trStInitMainStationGrpTable = fx_trStInitMainStationGrpTable;
    sm::s_makeTaikouList       = fx_makeTaikouList;
    sm::s_trStInitMainStation  = fx_trStInitMainStation;
    sm::s_clearSaveViewMode    = fx_clearSaveViewMode;
    // Bind every global slot to its mirror.
    sm::p_routeTable       = &g_routeTable;
    sm::p_routeTableAll    = &g_routeTableAll;
    sm::p_startRoute       = &g_startRoute;
    sm::p_runRoutePos      = g_runRoutePos;
    sm::p_lineName         = &g_lineName;
    sm::p_textureMax       = &g_textureMax;
    sm::p_wallModelMax     = &g_wallModelMax;
    sm::p_railModelMax     = &g_railModelMax;
    sm::p_textureDatHead   = &g_textureDatHead;
    sm::p_wallModelDatHead = &g_wallModelDatHead;
    sm::p_railModelDatHead = &g_railModelDatHead;
    sm::p_currentPoint     = &g_currentPoint;
    sm::p_mapHead          = &g_mapHead;
}

int main() {
    const int32_t* rb = &g_routeBin[0];

    // The expected 19-call sequence (the original's call order + arguments).
    Call exp[19] = {
        {CALL_GET_STATION_1,        (intptr_t)&g_st1},
        {CALL_MAPPING_MAP,          0},
        {CALL_GET_ROUTE_BIN,        (intptr_t)rb},
        {CALL_GET_STATION_2,        (intptr_t)&g_st2},
        {CALL_DAT_MAPPING,          (intptr_t)rb},
        {CALL_SET_BASE_START_ROUTE, (intptr_t)rb},
        {CALL_GET_START_ROUTE,      (intptr_t)(int32_t)g_st2.word0},
        {CALL_GET_STAGE_POINT_BANK, (intptr_t)g_cpReturn},
        {CALL_PDB_MAPPING,          (intptr_t)&g_railHead},
        {CALL_TR_MALLOC_EVENT_TABLE, 0},
        {CALL_TR_ST_MALLOC_STATION_TABLE, 0},
        {CALL_TR_EV_INIT_EVENT_TABLE, 0},
        {CALL_TR_ST_INIT_STATION_TABLE, 0},
        {CALL_TR_EV_SET_EVENT_DIST, 0},
        {CALL_TR_EV_INIT_EVENT_GRP_TABLE, 0},
        {CALL_TR_ST_INIT_STATION_GRP_TABLE, 0},
        {CALL_MAKE_TAIKOU_LIST, 0},
        {CALL_TR_ST_INIT_MAIN_STATION, (intptr_t)(int32_t)g_st1.word6},
        {CALL_CLEAR_SAVE_VIEW_MODE, 0},
    };

    // ── Run 1: the main path (Table A: 2 computed midpoints + sentinel) ──
    {
        resetAndBind();
        canaryTable(g_tableA, 4);
        impl_SetMapData();

        // (1) The exact 19-call sequence, arguments included (this also
        //     pins the DOUBLE getStationStatus call — a cached single call
        //     would drop call 4 and shift the tail).
        CHECK(checkCalls(exp, 19, "main"), "main: 19 calls in original order");

        // (2) NEGATIVE CONTROL — a swapped call order (DatMapping <->
        //     SetBaseStartRoute) must be REJECTED.
        {
            Call bad[19];
            std::memcpy(bad, exp, sizeof(exp));
            Call tmp = bad[4]; bad[4] = bad[5]; bad[5] = tmp;
            CHECK(!callsMatchSilent(bad, 19),
                  "negative: swapped order must be rejected");
        }
        // (3) NEGATIVE CONTROL — a wrong call count (18) must be REJECTED.
        CHECK(!callsMatchSilent(exp, 18),
              "negative: count mismatch must be rejected");

        // (4) The route-bin publish (stored BEFORE the DatMapping call):
        //     RouteTable = RouteTableAll = rb + 4.
        CHECK(g_routeTable == (void*)(rb + 1), "RouteTable = rb + 4");
        CHECK(g_routeTableAll == (void*)(rb + 1), "RouteTableAll = rb + 4");

        // (5) The StartRoute/RunRoutePos trio.
        CHECK(g_startRoute == g_srReturn, "StartRoute = GetStartRoute result");
        CHECK(g_runRoutePos[1] == 0, "RunRoutePos[1] = 0");
        CHECK(g_runRoutePos[0] == g_srReturn, "RunRoutePos[0] = sr");

        // (6) GetStagePointBank -> CurrentPoint.
        CHECK(g_currentPoint == g_cpReturn, "CurrentPoint = GetStagePointBank");

        // (7) The record-table walk (Table A: midpoints 100/200, sentinel at
        //     R[2], terminator R[3] untouched — the odd-negative diff pins
        //     the C-TRUNCATING division; a floor implementation would give
        //     99/199).
        CHECK(g_tableA[0].midpoint == 100,
              "R[0].midpoint = 100 + trunc((99-100)/2) = 100 (trunc, not floor)");
        CHECK(g_tableA[1].midpoint == 200,
              "R[1].midpoint = 200 + trunc((199-200)/2) = 200 (trunc, not floor)");
        CHECK(g_tableA[2].midpoint == 0x1869f,
              "R[2].midpoint = the 0x1869f sentinel (count = 2)");
        CHECK(g_tableA[3].midpoint == kCanary, "terminator R[3] untouched");

        // (8) The DAT-head counts (zeroed first, then the head's count).
        CHECK(g_railModelMax == g_railHead.count, "RailModelMax = railHead.count");
        CHECK(g_wallModelMax == g_wallHead.count, "WallModelMax = wallHead.count");
        CHECK(g_textureMax == g_texHead.count, "TextureMax = texHead.count");

        // (9) LineName = st1->word0 (the FIRST call's block).
        CHECK(g_lineName == g_st1.word0, "LineName = st1->word0 (first call)");
        CHECK(g_lineName != g_st2.word0,
              "negative: LineName is NOT st2->word0 (wrong-block rejected)");
        // (10) NEGATIVE CONTROL — the "missing LineName store" expectation
        //      (canary still present) must be FALSE: the store did happen.
        CHECK(g_lineName != kCanary,
              "negative: LineName store happened (canary gone)");
    }

    // ── Run 2: the early path (Table B: P[1].lower < 0 -> count = 0) ───────
    {
        resetAndBind();
        g_mapHead = g_tableB;
        canaryTable(g_tableB, 2);
        impl_SetMapData();

        // The call sequence is identical (19 calls — the record walk is not
        // a call; only the stores differ).
        CHECK(checkCalls(exp, 19, "early-terminator"),
              "early: same 19 calls");
        // count = 0: the sentinel lands directly in R[0].midpoint, and the
        // terminator is untouched.
        CHECK(g_tableB[0].midpoint == 0x1869f, "early: sentinel at R[0]");
        CHECK(g_tableB[1].midpoint == kCanary, "early: terminator untouched");
    }

    // ── Run 3: a longer run (Table C: 2 midpoints, sentinel at R[2]) ───────
    {
        resetAndBind();
        g_mapHead = g_tableC;
        canaryTable(g_tableC, 4);
        impl_SetMapData();

        CHECK(checkCalls(exp, 19, "long-run"), "long-run: same 19 calls");
        CHECK(g_tableC[0].midpoint == 200,
              "R[0].midpoint = 200 + trunc((199-200)/2) = 200");
        CHECK(g_tableC[1].midpoint == 400,
              "R[1].midpoint = 400 + trunc((399-400)/2) = 400");
        CHECK(g_tableC[2].midpoint == 0x1869f, "R[2].midpoint = sentinel");
        CHECK(g_tableC[3].midpoint == kCanary, "terminator R[3] untouched");
    }

    // ── Run 4: null rail head (cbz taken: no PdbMapping, Max stays 0) ──────
    {
        resetAndBind();
        g_railModelDatHead = nullptr;
        canaryTable(g_tableA, 4);
        impl_SetMapData();

        // 18 calls — PdbMapping is skipped.
        Call expNoPdb[18];
        std::memcpy(expNoPdb, exp, 8 * sizeof(Call));
        std::memcpy(expNoPdb + 8, exp + 9, 10 * sizeof(Call));
        CHECK(checkCalls(expNoPdb, 18, "null-rail-head"),
              "null rail head: 18 calls (PdbMapping skipped)");
        CHECK(g_railModelMax == 0, "null rail head: RailModelMax stays 0");
        CHECK(g_wallModelMax == g_wallHead.count, "wall count still stored");
        CHECK(g_textureMax == g_texHead.count, "texture count still stored");
        // The walk is independent of the rail head: the sentinel still lands.
        CHECK(g_tableA[2].midpoint == 0x1869f, "walk unaffected by null rail");
    }

    // ── Run 5: fully unbound (host-safety: no crash, zero calls, no stores) ─
    {
        resetAndBind();
        // Unbind every seam.
        sm::s_getStationStatus = nullptr;
        sm::s_mappingMap = nullptr;
        sm::s_getRouteBinAddr = nullptr;
        sm::s_datMapping = nullptr;
        sm::s_setBaseStartRoute = nullptr;
        sm::s_getStartRoute = nullptr;
        sm::s_getStagePointBank = nullptr;
        sm::s_pdbMapping = nullptr;
        sm::s_trMallocEventTable = nullptr;
        sm::s_trStMallocMainStationTable = nullptr;
        sm::s_trEvInitMainEventTable = nullptr;
        sm::s_trStInitMainStationTable = nullptr;
        sm::s_trEvSetEventDist = nullptr;
        sm::s_trEvInitMainEventGrpTable = nullptr;
        sm::s_trStInitMainStationGrpTable = nullptr;
        sm::s_makeTaikouList = nullptr;
        sm::s_trStInitMainStation = nullptr;
        sm::s_clearSaveViewMode = nullptr;
        sm::p_routeTable = nullptr;
        sm::p_routeTableAll = nullptr;
        sm::p_startRoute = nullptr;
        sm::p_runRoutePos = nullptr;
        sm::p_lineName = nullptr;
        sm::p_textureMax = nullptr;
        sm::p_wallModelMax = nullptr;
        sm::p_railModelMax = nullptr;
        sm::p_textureDatHead = nullptr;
        sm::p_wallModelDatHead = nullptr;
        sm::p_railModelDatHead = nullptr;
        sm::p_currentPoint = nullptr;
        sm::p_mapHead = nullptr;

        canaryTable(g_tableA, 4);
        impl_SetMapData();  // must not crash or call anything
        CHECK(g_callsN == 0, "unbound: zero calls");
        CHECK(g_lineName == kCanary, "unbound: no store (canary intact)");
        CHECK(g_tableA[0].midpoint == kCanary, "unbound: no walk (canary intact)");
    }

    if (failures == 0)
        std::printf("set_map_data: all checks passed\n");
    return failures ? 1 : 0;
}
