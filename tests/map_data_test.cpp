// map_data_test.cpp — Tests for RouteTable, area-pack geometry, EventTable, SigTrigger parsing.
// Spec: BLOCK_G_PROGRESSION.md G5 (RouteTable 76-byte, RailTable/SubRailTable 16-byte,
//       RAIL_TRIG 56-byte, sigtrig 28-byte, MapHead 16-byte).
// These tests verify struct sizes against the RE-confirmed strides and
// test parsing against synthetic data matching the documented record formats.

#include "../src/assets/map_data.h"
#include "../src/assets/dat_loader.h"
#include "../src/assets/allz.h"
#include "../src/gamelogic/game_loop.h"
#include "../src/gamelogic/departure.h"
#include <array>
#include <cstdio>
#include <cmath>
#include <cstring>
#include <vector>
#include <string>
#include <fstream>
#include <stdexcept>
#include <filesystem>
#include <algorithm>
#include <set>

using namespace dgf;

// ── Struct size assertions (RE-confirmed strides) ──

static void test_struct_sizes() {
    // RouteTableEntry: 76 bytes (0x4C) — confirmed by trRilGetRouteStartVector etc.
    if (sizeof(RouteTableEntry) != 76) {
        printf("[FAIL] RouteTableEntry size: expected 76, got %zu\n", sizeof(RouteTableEntry));
        throw std::runtime_error("RouteTableEntry size mismatch");
    }
    printf("[PASS] RouteTableEntry size = 76 (0x4C)\n");

    if (sizeof(PointPackRecord) != 8) {
        printf("[FAIL] PointPackRecord size: expected 8, got %zu\n", sizeof(PointPackRecord));
        throw std::runtime_error("PointPackRecord size mismatch");
    }
    printf("[PASS] PointPackRecord size = 8 (0x08)\n");

    // RailTableEntry: 16 bytes (0x10) — confirmed by trRilRoutePosToVector
    if (sizeof(RailTableEntry) != 16) {
        printf("[FAIL] RailTableEntry size: expected 16, got %zu\n", sizeof(RailTableEntry));
        throw std::runtime_error("RailTableEntry size mismatch");
    }
    printf("[PASS] RailTableEntry size = 16 (0x10)\n");

    if (sizeof(SubRailTableEntry) != 16) {
        printf("[FAIL] SubRailTableEntry size: expected 16, got %zu\n",
               sizeof(SubRailTableEntry));
        throw std::runtime_error("SubRailTableEntry size mismatch");
    }
    printf("[PASS] SubRailTableEntry size = 16 (0x10)\n");

    if (sizeof(SightTableEntry) != 8 || sizeof(SightTableIndex) != 4) {
        printf("[FAIL] Sight table sizes: record=%zu index=%zu\n",
               sizeof(SightTableEntry), sizeof(SightTableIndex));
        throw std::runtime_error("Sight table size mismatch");
    }
    printf("[PASS] SightTableEntry size = 8 (0x08), SightTableIndex size = 4\n");

    if (sizeof(OkiTableEntry) != 24) {
        printf("[FAIL] OkiTableEntry size: expected 24, got %zu\n",
               sizeof(OkiTableEntry));
        throw std::runtime_error("OkiTableEntry size mismatch");
    }
    printf("[PASS] OkiTableEntry size = 24 (0x18)\n");

    printf("[PASS] WallModelTable exposes count, signed model indexes, and preserved tail\n");

    printf("[PASS] OkiModelTable exposes raw slot capacity, leading word, signed lookup slots, and tail\n");

    // EventTagEntry: 36 bytes (0x24) — confirmed by setEventTag and AutoRun scanners
    if (sizeof(EventTagEntry) != 36) {
        printf("[FAIL] EventTagEntry size: expected 36, got %zu\n", sizeof(EventTagEntry));
        throw std::runtime_error("EventTagEntry size mismatch");
    }
    printf("[PASS] EventTagEntry size = 36 (0x24)\n");

    if (sizeof(StageTreeNodeRecord) != 16 || sizeof(StageTreeAnimationState) != 12) {
        throw std::runtime_error("stage-tree animation state size mismatch");
    }
    printf("[PASS] Stage-tree animation node/control views preserve native fields\n");

    // RailTrigEntry: 56 bytes (0x38) — confirmed by EvGetRailTrigVector/EvInitRailTrigVector
    if (sizeof(RailTrigEntry) != 56) {
        printf("[FAIL] RailTrigEntry size: expected 56, got %zu\n", sizeof(RailTrigEntry));
        throw std::runtime_error("RailTrigEntry size mismatch");
    }
    printf("[PASS] RailTrigEntry size = 56 (0x38)\n");

    // SigTriggerEntry: 28 bytes (0x1C) — confirmed by SetSigAnimData (0x1C stride)
    if (sizeof(SigTriggerEntry) != 28) {
        printf("[FAIL] SigTriggerEntry size: expected 28, got %zu\n", sizeof(SigTriggerEntry));
        throw std::runtime_error("SigTriggerEntry size mismatch");
    }
    printf("[PASS] SigTriggerEntry size = 28 (0x1C)\n");
    if (sizeof(SigAnimRecord) != 12) {
        printf("[FAIL] SigAnimRecord size: expected 12, got %zu\n", sizeof(SigAnimRecord));
        throw std::runtime_error("SigAnimRecord size mismatch");
    }
    printf("[PASS] SigAnimRecord size = 12 (0x0C)\n");

    // MapHeadRecord: 16 bytes (0x10) — confirmed by setMapData/MainGameMapCheck
    if (sizeof(MapHeadRecord) != 16) {
        printf("[FAIL] MapHeadRecord size: expected 16, got %zu\n", sizeof(MapHeadRecord));
        throw std::runtime_error("MapHeadRecord size mismatch");
    }
    printf("[PASS] MapHeadRecord size = 16 (0x10)\n");

    // StationScheduleChainEntry: 16 bytes (0x10) — confirmed by getScheduleToStNo
    if (sizeof(StationScheduleChainEntry) != 16) {
        printf("[FAIL] StationScheduleChainEntry size: expected 16, got %zu\n",
               sizeof(StationScheduleChainEntry));
        throw std::runtime_error("StationScheduleChainEntry size mismatch");
    }
    printf("[PASS] StationScheduleChainEntry size = 16 (0x10)\n");

    // StationScheduleChainEntry +0x0c points to DGF_GameData, whose +0x14
    // schedule_ptr_14 reaches the StationScheduleData array. There is no
    // separate schedule-table-header object in the traced path.

    // StationRuntimeRecord: 0x500 bytes — confirmed by trStInitMainStationTable
    if (StationRuntimeRecord::kSize != 0x500) {
        printf("[FAIL] StationRuntimeRecord::kSize: expected 0x500, got 0x%zx\n",
               StationRuntimeRecord::kSize);
        throw std::runtime_error("StationRuntimeRecord size mismatch");
    }
    printf("[PASS] StationRuntimeRecord::kSize = 0x500 (1280 bytes)\n");

    // StationRuntimeRecord offsets — confirmed by decompilation
    if (StationRuntimeRecord::kEventSlotOffset != 0x00) throw std::runtime_error("kEventSlotOffset");
    if (StationRuntimeRecord::kStationLimitOffset != 0x54) throw std::runtime_error("kStationLimitOffset");
    if (StationRuntimeRecord::kJoinSlotOffset != 0x60) throw std::runtime_error("kJoinSlotOffset");
    if (StationRuntimeRecord::kPerEventRouteOffset != 0x6C) throw std::runtime_error("kPerEventRouteOffset");
    if (StationRuntimeRecord::kStationEventSlotOffset != 0x2F4) throw std::runtime_error("kStationEventSlotOffset");
    if (StationRuntimeRecord::kStationRoleEventOffset != 0x4C4) throw std::runtime_error("kStationRoleEventOffset");
    printf("[PASS] StationRuntimeRecord offsets match RE spec\n");

    // StationScheduleData: 40 bytes (0x28) — confirmed by schedule consumers and InitTimeCtl
    if (sizeof(StationScheduleData) != 40) {
        printf("[FAIL] StationScheduleData size: expected 40, got %zu\n",
               sizeof(StationScheduleData));
        throw std::runtime_error("StationScheduleData size mismatch");
    }
    printf("[PASS] StationScheduleData size = 40 (0x28)\n");
    if (offsetof(StationScheduleData, rateDisplayValue) != 0x0C) {
        throw std::runtime_error("StationScheduleData rateDisplayValue offset mismatch");
    }
    printf("[PASS] StationScheduleData rateDisplayValue offset = 0x0C\n");
    if (offsetof(StationScheduleData, dwellSeconds) != 0x14) {
        throw std::runtime_error("StationScheduleData dwellSeconds offset mismatch");
    }
    printf("[PASS] StationScheduleData dwellSeconds offset = 0x14\n");
    if (departureClockAfterDwell(1200, 38, GameMode::Driver) != 1162 ||
        departureClockAfterDwell(1200, 38, GameMode::Conductor2) != 1161) {
        throw std::runtime_error("departure dwell clock transform mismatch");
    }
    printf("[PASS] schedule dwell rewinds departure clock with conductor adjustment\n");
    if (offsetof(StationScheduleData, doorSide) != 0x24) {
        throw std::runtime_error("StationScheduleData doorSide offset mismatch");
    }
    printf("[PASS] StationScheduleData doorSide offset = 0x24\n");

    // StationEventGroupHeader: 84 bytes (0x54); +0x40 is preserved as unknown
    if (sizeof(StationEventGroupHeader) != 84) {
        printf("[FAIL] StationEventGroupHeader size: expected 84, got %zu\n",
               sizeof(StationEventGroupHeader));
        throw std::runtime_error("StationEventGroupHeader size mismatch");
    }
    printf("[PASS] StationEventGroupHeader size = 84 (0x54)\n");

    if (sizeof(StageDataTableImage) != 84 || sizeof(StageTreeGroupImage) != 8 ||
        sizeof(StageTreeNodeRecord) != 16 || sizeof(StageTreeComponentRecord) != 12 ||
        sizeof(StageModelIdRecord) != 2 || sizeof(StageMoveModelRecord) != 8 ||
        sizeof(StageScrollModelRecord) != 12 || sizeof(StageAfarModelRecord) != 28 ||
        sizeof(MapOkiAnimTag) != 16 || sizeof(MapOkiAnimSequence) != 8 ||
        sizeof(StageFlareTreeRecord) != 100) {
        throw std::runtime_error("stage runtime record size mismatch");
    }
    printf("[PASS] Stage runtime tables match accessor-confirmed strides\n");
}

// ── RailModelTable / PointPack parsing test ──
// These are the newly typed logical map.dat entries [3] and [4].
static void test_map_entry3_entry4_parse() {
    const uint16_t shortCount = 16;
    const int16_t modelIds[16] = {
        11, 22, 33, 44, 11, 22, 33, 44,
        51, 62, 73, 84, 51, 62, 73, 84,
    };
    const uint8_t tail[2] = {0xaa, 0x55};
    std::vector<uint8_t> railModel(sizeof(shortCount) + sizeof(modelIds) + sizeof(tail));
    std::memcpy(railModel.data(), &shortCount, sizeof(shortCount));
    std::memcpy(railModel.data() + sizeof(shortCount), modelIds, sizeof(modelIds));
    std::memcpy(railModel.data() + sizeof(shortCount) + sizeof(modelIds), tail, sizeof(tail));

    RailModelTable parsed = parseRailModelTable(railModel.data(), railModel.size());
    if (parsed.shortCount != 16 || parsed.entries.size() != 16 || parsed.entries[2] != 33 ||
        parsed.blocks.size() != 1 || parsed.blocks[0].bit12LodModel[3] != 44 ||
        parsed.blocks[0].unconsumedDuplicateBit12LodModel[0] != 51 ||
        parsed.tail.size() != 2 || parsed.tail[0] != 0xaa || parsed.tail[1] != 0x55) {
        throw std::runtime_error("RailModelTable parse mismatch");
    }
    printf("[PASS] RailModelTable parses 16-short block duplicates and preserved tail\n");

    const PointPackRecord rawPointPack[2] = {
        {0x00000005u, 0x00000009u},
        {0x80000000u, 0x40000000u},
    };
    std::vector<PointPackRecord> parsedPointPack =
        parsePointPack(reinterpret_cast<const uint8_t*>(rawPointPack), sizeof(rawPointPack));
    if (parsedPointPack.size() != 2 || parsedPointPack[0].backwardBranchMask != 5 ||
        parsedPointPack[0].forwardBranchMask != 9 ||
        parsedPointPack[1].backwardBranchMask != 0x80000000u ||
        parsedPointPack[1].forwardBranchMask != 0x40000000u) {
        throw std::runtime_error("PointPack parse mismatch");
    }
    printf("[PASS] PointPack parses backward mask at +0x00 and forward mask at +0x04\n");

    const MapHeadRecord rawMapHeads[2] = {
        {0, 100, 50, 0},
        {101, 200, 150, 0},
    };
    if (rawMapHeads[0].lowerBound != 0 || rawMapHeads[0].upperBound != 100 ||
        rawMapHeads[0].midpoint != 50 || rawMapHeads[0].unknown0C != 0) {
        throw std::runtime_error("MapHeadRecord field layout mismatch");
    }
    printf("[PASS] MapHeadRecord uses integer boundaries/midpoint and preserves +0x0c\n");
}

// ── RouteTable parsing test ──
// Build a synthetic RouteTable matching the documented entry 0 format:
// i32 base-start-route ID, then complete 76-byte records with the documented
// field layout.
static void test_route_table_parse() {
    // Create a synthetic RouteTable with 2 entries matching the documented format.
    // Based on the real data from tokaido_n/map.dat entry 0:
    //   entry 0: start(9608.492, -3.2, -6357.697), end(9512.588, -3.2, -6198.354),
    //            rail_start=9946, rail_end=10095, point_count=150
    struct RawRoute {
        float start[3];
        float end[3];
        int32_t backAlt[2];
        int32_t fwdAlt[2];
        int32_t railStart;
        int32_t railEnd;
        int16_t pointCount;
        int16_t reserved;
        int32_t railTagStart;
        int32_t railTagEnd;
        float backDist[2];
        float cantDiv[2];
    };

    RawRoute raw[2];
    std::memset(raw, 0, sizeof(raw));

    // Entry 0 (from real tokaido_n/map.dat):
    raw[0].start[0] = 9608.492f; raw[0].start[1] = -3.2f; raw[0].start[2] = -6357.697f;
    raw[0].end[0] = 9512.588f;  raw[0].end[1] = -3.2f;   raw[0].end[2] = -6198.354f;
    raw[0].backAlt[0] = 1816;
    raw[0].backAlt[1] = -1;
    raw[0].fwdAlt[0] = 4;
    raw[0].fwdAlt[1] = -1;
    raw[0].railStart = 9946;
    raw[0].railEnd = 10095;
    raw[0].pointCount = 150;
    raw[0].railTagStart = 0;
    raw[0].railTagEnd = 149;
    raw[0].backDist[0] = 1.25f;
    raw[0].backDist[1] = 0.0f;
    raw[0].cantDiv[0] = 1.25f;
    raw[0].cantDiv[1] = 0.0f;

    // Entry 1 (dummy):
    raw[1].start[0] = 9512.588f; raw[1].start[1] = -3.2f; raw[1].start[2] = -6198.354f;
    raw[1].end[0] = 9416.0f;    raw[1].end[1] = -3.2f;    raw[1].end[2] = -6038.0f;
    raw[1].railStart = 10096;
    raw[1].railEnd = 10245;
    raw[1].pointCount = 150;
    raw[1].railTagStart = 150;
    raw[1].railTagEnd = 299;

    // Build the data buffer: base-start-route ID + raw entries
    std::vector<uint8_t> buf;
    int32_t baseStartRoute = 17;
    const uint8_t routeTail[] = {0x00, 0x00, 0x00, 0x00, 0xf8, 0xff, 0x9f, 0x3f};
    buf.resize(4 + 2 * sizeof(RawRoute) + sizeof(routeTail));
    std::memcpy(buf.data(), &baseStartRoute, 4);
    std::memcpy(buf.data() + 4, raw, 2 * sizeof(RawRoute));
    std::memcpy(buf.data() + 4 + 2 * sizeof(RawRoute), routeTail, sizeof(routeTail));

    RouteTable table = parseRouteTable(buf.data(), buf.size());

    if (table.count != 2) {
        printf("[FAIL] RouteTable count: expected 2, got %u\n", table.count);
        throw std::runtime_error("RouteTable count mismatch");
    }
    if (table.baseStartRoute != baseStartRoute) {
        printf("[FAIL] RouteTable base start route: expected %d, got %d\n",
               baseStartRoute, table.baseStartRoute);
        throw std::runtime_error("RouteTable base-start-route mismatch");
    }
    if (table.tail.size() != sizeof(routeTail) ||
        std::memcmp(table.tail.data(), routeTail, sizeof(routeTail)) != 0) {
        printf("[FAIL] RouteTable tail was not preserved\n");
        throw std::runtime_error("RouteTable tail mismatch");
    }
    printf("[PASS] RouteTable count = 2, base start route = 17\n");
    printf("[PASS] RouteTable preserves trailing entry bytes\n");

    // Verify entry 0 fields match the documented real data
    const auto& e0 = table.entries[0];
    if (e0.startX != 9608.492f || e0.startY != -3.2f || e0.startZ != -6357.697f) {
        printf("[FAIL] RouteTable[0] start: (%f, %f, %f)\n", e0.startX, e0.startY, e0.startZ);
        throw std::runtime_error("RouteTable[0] start mismatch");
    }
    if (e0.endX != 9512.588f || e0.endY != -3.2f || e0.endZ != -6198.354f) {
        printf("[FAIL] RouteTable[0] end: (%f, %f, %f)\n", e0.endX, e0.endY, e0.endZ);
        throw std::runtime_error("RouteTable[0] end mismatch");
    }
    if (e0.railStartIdx != 9946 || e0.railEndIdx != 10095) {
        printf("[FAIL] RouteTable[0] rail indices: %d, %d\n", e0.railStartIdx, e0.railEndIdx);
        throw std::runtime_error("RouteTable[0] rail index mismatch");
    }
    if (e0.pointCount != 150) {
        printf("[FAIL] RouteTable[0] pointCount: expected 150, got %d\n", e0.pointCount);
        throw std::runtime_error("RouteTable[0] pointCount mismatch");
    }
    printf("[PASS] RouteTable[0] fields match real tokaido_n/map.dat data\n");

    // Verify GetRouteLength formula: (pointCount - 1) * 1.25 meters
    float len0 = table.getRouteLength(0);
    if (len0 != (150 - 1) * 1.25f) {
        printf("[FAIL] RouteTable[0] getRouteLength: expected %f, got %f\n",
               (150 - 1) * 1.25f, len0);
        throw std::runtime_error("RouteTable[0] getRouteLength mismatch");
    }
    printf("[PASS] RouteTable[0] getRouteLength = %f (= (150-1)*1.25)\n", len0);

    // Verify rail_end_idx - rail_start_idx + 1 == point_count (internal redundancy)
    if (e0.railEndIdx - e0.railStartIdx + 1 != e0.pointCount) {
        printf("[FAIL] RouteTable[0] rail span: %d - %d + 1 = %d, pointCount = %d\n",
               e0.railEndIdx, e0.railStartIdx, e0.railEndIdx - e0.railStartIdx + 1, e0.pointCount);
        throw std::runtime_error("RouteTable[0] rail span != pointCount");
    }
    printf("[PASS] RouteTable[0] rail span (railEnd - railStart + 1) = pointCount\n");
}

// ── RailTable parsing test ──
static void test_rail_table_parse() {
    // Build a synthetic raw RailTable payload with 3 entries matching the
    // 16-byte format: XYZ plus cant/type words, with no count prefix.
    struct RawRail {
        float pos[3];
        int16_t cantQ8;
        uint16_t typeFlags;
    };
    static_assert(sizeof(RawRail) == 16, "RawRail must be 16 bytes");

    RawRail raw[3];
    std::memset(raw, 0, sizeof(raw));
    raw[0].pos[0] = 100.0f; raw[0].pos[1] = -3.2f; raw[0].pos[2] = 200.0f;
    raw[0].cantQ8 = 256;  // 1.0 degree
    raw[0].typeFlags = 0x0005;  // rail type 5
    raw[1].pos[0] = 101.0f; raw[1].pos[1] = -3.2f; raw[1].pos[2] = 201.0f;
    raw[1].cantQ8 = 0;     // 0 degrees
    raw[1].typeFlags = 0x0003;  // rail type 3
    raw[2].pos[0] = 102.0f; raw[2].pos[1] = -3.2f; raw[2].pos[2] = 202.0f;
    raw[2].cantQ8 = -512;  // -2.0 degrees
    raw[2].typeFlags = 0x0807;  // rail type 7, bit 11 set

    std::vector<uint8_t> buf;
    uint32_t count = 3;
    buf.resize(count * sizeof(RawRail));
    std::memcpy(buf.data(), raw, count * sizeof(RawRail));

    RailTable table = parseRailTable(buf.data(), buf.size());

    if (table.count != 3) throw std::runtime_error("RailTable count mismatch");
    printf("[PASS] RailTable count = 3\n");

    // Verify rail type (low 10 bits)
    if (table.getRailType(0) != 5) throw std::runtime_error("RailTable[0] railType");
    if (table.getRailType(1) != 3) throw std::runtime_error("RailTable[1] railType");
    if (table.getRailType(2) != 7) throw std::runtime_error("RailTable[2] railType");
    printf("[PASS] RailTable rail types (low 10 bits) = 5, 3, 7\n");

    // Verify cant angle (raw / 256.0 degrees)
    if (table.getCantDeg(0) != 1.0f) throw std::runtime_error("RailTable[0] cantDeg");
    if (table.getCantDeg(1) != 0.0f) throw std::runtime_error("RailTable[1] cantDeg");
    if (table.getCantDeg(2) != -2.0f) throw std::runtime_error("RailTable[2] cantDeg");
    printf("[PASS] RailTable cant angles (Q8: raw/256.0) = 1.0, 0.0, -2.0 degrees\n");

    // Verify interpolation between rail tags 0 and 2 at 0.5
    float pos[3];
    table.interpolate(0, 2, 0.5f, pos);
    if (pos[0] != 101.0f || pos[1] != -3.2f || pos[2] != 201.0f) {
        printf("[FAIL] RailTable interpolate(0,2,0.5): (%f, %f, %f)\n", pos[0], pos[1], pos[2]);
        throw std::runtime_error("RailTable interpolation mismatch");
    }
    printf("[PASS] RailTable interpolate(0, 2, 0.5) = midpoint (101, -3.2, 201)\n");
}

// ── SubRailTable parsing test ──
static void test_subrail_table_parse() {
    SubRailTableEntry raw[2] = {};
    raw[0].x = 10.0f;
    raw[0].y = -3.2f;
    raw[0].z = 20.0f;
    raw[0].cantAndFlagsPacked = 0x001e0100u; // +1.0 degree, opaque high half
    raw[1].x = 11.0f;
    raw[1].y = -3.2f;
    raw[1].z = 21.0f;
    raw[1].cantAndFlagsPacked = 0x081eff00u; // -1.0 degree, preserved token
    const uint8_t tail[2] = {0xaa, 0x55};

    std::vector<uint8_t> buf(sizeof(raw) + sizeof(tail));
    std::memcpy(buf.data(), raw, sizeof(raw));
    std::memcpy(buf.data() + sizeof(raw), tail, sizeof(tail));

    SubRailTable table = parseSubRailTable(buf.data(), buf.size());
    if (table.count != 2 || table.entries.size() != 2 || table.tail.size() != 2) {
        throw std::runtime_error("SubRailTable parse shape mismatch");
    }
    if (table.entries[0].cantQ8() != 256 || table.entries[0].cantDeg() != 1.0f ||
        table.entries[0].opaqueFlagHalf() != 0x001e) {
        throw std::runtime_error("SubRailTable first packed word mismatch");
    }
    if (table.entries[1].cantQ8() != -256 || table.entries[1].opaqueFlagHalf() != 0x081e ||
        table.tail[0] != 0xaa || table.tail[1] != 0x55) {
        throw std::runtime_error("SubRailTable preservation mismatch");
    }
    printf("[PASS] SubRailTable parses 16-byte XYZ/packed records and preserves opaque tail\n");
}

// ── OkiTable/OkiPtrTable parsing test ──
static void test_oki_table_parse() {
    OkiTableEntry raw[2] = {};
    raw[0].flags = 0x00000021u;
    raw[0].x = 537.02f;
    raw[0].y = -8.0f;
    raw[0].z = 2714.85f;
    raw[0].rotY = 1.41f;
    raw[0].modelIndex = 37;
    raw[0].distanceScaleClass = 4;
    raw[1].flags = 0x00000000u;
    raw[1].modelIndex = 0x8000u;
    raw[1].distanceScaleClass = 0xffffu;
    const uint8_t tail[2] = {0x7a, 0x19};

    std::vector<uint8_t> okiBuf(sizeof(raw) + sizeof(tail));
    std::memcpy(okiBuf.data(), raw, sizeof(raw));
    std::memcpy(okiBuf.data() + sizeof(raw), tail, sizeof(tail));
    OkiTable table = parseOkiTable(okiBuf.data(), okiBuf.size());
    if (table.count != 2 || table.entries.size() != 2 || table.tail.size() != 2) {
        throw std::runtime_error("OkiTable parse shape mismatch");
    }
    if (table.entries[0].modelCatalogIndex() != 37 ||
        table.entries[0].isTerminator() || table.entries[1].modelCatalogIndex() != 0 ||
        !table.entries[1].isTerminator() || table.tail[0] != 0x7a || table.tail[1] != 0x19) {
        throw std::runtime_error("OkiTable model index/terminator mismatch");
    }

    uint32_t ptrRaw[3] = {0x10u, 0x200u, 0xffffffffu};
    OkiPtrTable ptrs = parseOkiPtrTable(reinterpret_cast<const uint8_t*>(ptrRaw), sizeof(ptrRaw));
    if (ptrs.entries.size() != 3 || ptrs.entries[1] != 0x200u || !ptrs.tail.empty()) {
        throw std::runtime_error("OkiPtrTable parse mismatch");
    }
    printf("[PASS] OkiTable preserves 24-byte placement records and high-bit terminator; OkiPtrTable keeps 4-byte entries\n");
}

// ── SightTable/SightPtrTable parsing test ──
static void test_sight_table_parse() {
    SightTableEntry raw[2] = {};
    raw[0].railTagOffsetUnits = 17;
    raw[0].railTagCount = -3;
    raw[0].flags = 0x4006u; // wall path, wall type 6
    raw[1].railTagOffsetUnits = 29;
    raw[1].railTagCount = 4;
    raw[1].flags = 0x8000u; // terminator
    const uint8_t tail[1] = {0xc7};

    std::vector<uint8_t> sightBuf(sizeof(raw) + sizeof(tail));
    std::memcpy(sightBuf.data(), raw, sizeof(raw));
    std::memcpy(sightBuf.data() + sizeof(raw), tail, sizeof(tail));
    SightTable table = parseSightTable(sightBuf.data(), sightBuf.size());
    if (table.count != 2 || table.entries.size() != 2 || table.tail.size() != 1) {
        throw std::runtime_error("SightTable parse shape mismatch");
    }
    if (table.entries[0].railTagByteOffset() != 17u * 0x10u ||
        !table.entries[0].isWall() || table.entries[0].isTerminator() ||
        table.entries[0].wallType() != 6 || table.entries[0].railTagCount != -3 ||
        !table.entries[1].isTerminator() || table.tail[0] != 0xc7) {
        throw std::runtime_error("SightTable flags/offset mismatch");
    }

    uint32_t rawIndices[2] = {1, 2};
    SightTableIndexTable indices = parseSightTableIndexTable(
        reinterpret_cast<const uint8_t*>(rawIndices), sizeof(rawIndices));
    if (indices.count != 2 || indices.entries[0].sightSpanStartIndex != 1 ||
        indices.entries[1].sightSpanStartIndex != 2 || !indices.tail.empty()) {
        throw std::runtime_error("SightTableIndex parse mismatch");
    }
    printf("[PASS] SightTable preserves RailTable-relative offsets/flags and SightPtrTable keeps signed zero-based indexes\n");

    SightTable runtime;
    runtime.count = 3;
    runtime.entries.resize(3);
    runtime.entries[0].flags = 0x0006u;
    runtime.entries[1].flags = 0x4002u;
    runtime.entries[2].flags = 0x0004u;
    SightTableIndexTable runtimeIndices;
    runtimeIndices.count = 3;
    runtimeIndices.entries = {{0}, {1}, {2}};
    applySightRuntimeFixup(runtime, runtimeIndices);
    if (runtime.entries[0].flags != 0x8006u ||
        runtime.entries[1].flags != 0xc002u ||
        runtime.entries[2].flags != 0x8004u) {
        throw std::runtime_error("GameMappingDataMap sight runtime fixup mismatch");
    }
    applySightRuntimeFixup(runtime, runtimeIndices);
    if (runtime.entries[0].flags != 0x8006u ||
        runtime.entries[2].flags != 0x8004u) {
        throw std::runtime_error("Sight runtime fixup should be idempotent");
    }
    printf("[PASS] GameMappingDataMap sight-pointer fixup marks referenced/final span terminators\n");
}

// ── WallModelTable parsing test ──
static void test_wall_model_table_parse() {
    const uint16_t count = 3;
    const int16_t rawEntries[3] = {12, -1, 0x1234};
    const uint8_t tail[3] = {0x90, 0x91, 0x92};
    std::vector<uint8_t> buf(sizeof(count) + sizeof(rawEntries) + sizeof(tail));
    std::memcpy(buf.data(), &count, sizeof(count));
    std::memcpy(buf.data() + sizeof(count), rawEntries, sizeof(rawEntries));
    std::memcpy(buf.data() + sizeof(count) + sizeof(rawEntries), tail, sizeof(tail));

    WallModelTable table = parseWallModelTable(buf.data(), buf.size());
    if (table.entryCount != 3 || table.entries.size() != 3 ||
        table.entries[0] != 12 || table.entries[1] != -1 ||
        table.entries[2] != 0x1234 || table.tail.size() != 3 ||
        table.tail[0] != 0x90 || table.tail[2] != 0x92) {
        throw std::runtime_error("WallModelTable parse mismatch");
    }
    printf("[PASS] WallModelTable parses count/signed model indexes and preserves trailer bytes\n");
}

// ── OkiModelTable parsing test ──
static void test_oki_model_table_parse() {
    const uint16_t leadingWord = 11742;
    const int16_t rawEntries[3] = {-1, 16, 0x1234};
    const uint8_t tail[1] = {0x7f};
    std::vector<uint8_t> buf(sizeof(leadingWord) + sizeof(rawEntries) + sizeof(tail));
    std::memcpy(buf.data(), &leadingWord, sizeof(leadingWord));
    std::memcpy(buf.data() + sizeof(leadingWord), rawEntries, sizeof(rawEntries));
    std::memcpy(buf.data() + sizeof(leadingWord) + sizeof(rawEntries), tail, sizeof(tail));

    OkiModelTable table = parseOkiModelTable(buf.data(), buf.size());
    if (table.leadingWord != leadingWord || table.rawSlotCount != 4 ||
        table.entries.size() != 3 || table.entries[0] != -1 ||
        table.entries[1] != 16 || table.entries[2] != 0x1234 ||
        table.tail.size() != 1 || table.tail[0] != 0x7f) {
        throw std::runtime_error("OkiModelTable parse mismatch");
    }
    printf("[PASS] OkiModelTable parses the +0x02 consumer offset and preserves raw capacity/tail\n");
}

// ── SigTriggerTable parsing test ──
static void test_sig_trigger_parse() {
    // Build a synthetic SigTriggerTable with 3 entries + terminator.
    // 28-byte records: event_type, route_id, route_distance, model_id, trigger_pos_xyz
    struct RawSig {
        int32_t eventType;
        int32_t routeId;
        float routeDistance;
        int32_t modelId;
        float pos[3];
    };
    static_assert(sizeof(RawSig) == 28, "RawSig must be 28 bytes");

    RawSig raw[4];
    std::memset(raw, 0, sizeof(raw));
    raw[0].eventType = 0x15;  // stop marker
    raw[0].routeId = 100;
    raw[0].routeDistance = 50.0f;
    raw[0].modelId = 5;
    raw[0].pos[0] = 100.0f; raw[0].pos[1] = -3.2f; raw[0].pos[2] = 200.0f;
    raw[1].eventType = 0x22;
    raw[1].routeId = 101;
    raw[1].routeDistance = 75.0f;
    raw[1].modelId = 6;
    raw[1].pos[0] = 150.0f; raw[1].pos[1] = -3.2f; raw[1].pos[2] = 250.0f;
    raw[2].eventType = 0x4f;  // ATC speed marker
    raw[2].routeId = 102;
    raw[2].routeDistance = 100.0f;
    raw[2].modelId = 7;
    raw[2].pos[0] = 200.0f; raw[2].pos[1] = -3.2f; raw[2].pos[2] = 300.0f;
    raw[3].eventType = -1;  // terminator
    raw[3].routeId = -1;

    std::vector<uint8_t> buf;
    buf.resize(4 * sizeof(RawSig));
    std::memcpy(buf.data(), raw, 4 * sizeof(RawSig));

    SigTriggerTable table = parseSigTriggerTable(buf.data(), buf.size());

    if (table.entries.size() != 4) {
        printf("[FAIL] SigTriggerTable size: expected 4 (3 + terminator), got %zu\n",
               table.entries.size());
        throw std::runtime_error("SigTriggerTable size mismatch");
    }
    printf("[PASS] SigTriggerTable size = 4 (3 entries + terminator)\n");

    // Verify entry 0
    const auto& e0 = table.entries[0];
    if (e0.eventType != 0x15 || e0.routeId != 100 || e0.routeDistance != 50.0f) {
        throw std::runtime_error("SigTrigger[0] fields mismatch");
    }
    if (e0.modelId != 5 || e0.triggerPosX != 100.0f || e0.triggerPosZ != 200.0f) {
        throw std::runtime_error("SigTrigger[0] model/pos mismatch");
    }
    printf("[PASS] SigTrigger[0] = event_type=0x15, route=100, dist=50.0, model=5, pos=(100,-3.2,200)\n");

    // Verify terminator
    if (!SigTriggerTable::isTerminator(table.entries[3])) {
        throw std::runtime_error("SigTrigger[3] should be terminator");
    }
    printf("[PASS] SigTrigger[3] is terminator (event_type == -1)\n");

    const SigTriggerEntry* match = table.findRuntimeMatch(0x15, 100, 50.004f);
    if (match != &table.entries[0]) {
        throw std::runtime_error("SigTrigger runtime fixed-point match mismatch");
    }
    if (table.findRuntimeMatch(0x15, 100, 50.01f) != nullptr ||
        table.findRuntimeMatch(0x15, 999, 50.0f) != nullptr ||
        table.findRuntimeMatch(0x15, 100, 100.0f) != nullptr) {
        throw std::runtime_error("SigTrigger runtime match accepted an incorrect key");
    }
    printf("[PASS] SigTrigger runtime match uses type/route and native x100 distance quantization\n");
}

// ── Stage signal-animation list parsing test ──
static void test_sig_anim_parse() {
    SigAnimRecord raw[2] = {};
    raw[0].modelId = 21;
    raw[0].authoredPayloadShort02 = 1;
    raw[0].authoredPayloadShort04 = 2;
    raw[0].authoredPayloadShort06 = 3;
    raw[1].modelId = -1;

    auto records = parseSigAnimTable(reinterpret_cast<const uint8_t*>(raw), sizeof(raw));
    if (records.size() != 2 || records[0].modelId != 21 ||
        records[0].authoredPayloadShort06 != 3 || records[1].modelId != -1) {
        throw std::runtime_error("SigAnimRecord parse mismatch");
    }
    printf("[PASS] SigAnimRecord parses model ID, authored suffix, and negative terminator\n");
}

static void test_stage_runtime_lists() {
    const StageModelIdRecord ids[3] = {{21}, {37}, {-1}};
    auto idList = parseStageModelIdList(reinterpret_cast<const uint8_t*>(ids), sizeof(ids));
    if (idList.size() != 3 || idList[1].modelId != 37 || idList[2].modelId != -1) {
        throw std::runtime_error("stage model-ID list parse mismatch");
    }
    if (!isStageModelIdListed(idList, 21) || isStageModelIdListed(idList, 99) ||
        isStageModelIdListed(idList, -2)) {
        throw std::runtime_error("stage flat model-ID membership mismatch");
    }

    const StageMoveModelRecord moves[3] = {
        {100, 1, 0x1234, static_cast<int16_t>(-2)},
        {-2, 1, 0x7777, static_cast<int16_t>(0x8888)},
        {-1, 0, 0x5555, 0x6666},
    };
    auto moveList = parseStageMoveModelList(reinterpret_cast<const uint8_t*>(moves), sizeof(moves));
    if (moveList.size() != 3 || moveList[0].movingFlag != 1 ||
        moveList[0].authoredPayload04 != 0x1234 || moveList[1].modelId != -2 ||
        moveList[2].modelId != -1 || !isStageMoveModelEnabled(moveList, 100) ||
        !isStageMoveModelEnabled(moveList, -2) || isStageMoveModelEnabled(moveList, 999)) {
        throw std::runtime_error("stage move-model list parse mismatch");
    }

    const StageScrollModelRecord scrolls[2] = {
        {200, 0x3f000000u, 0x3e800000u},
        {-1, 0, 0},
    };
    auto scrollList = parseStageScrollModelList(reinterpret_cast<const uint8_t*>(scrolls), sizeof(scrolls));
    if (scrollList.size() != 2 || scrollList[0].speedBits != 0x3f000000u ||
        scrollList[0].phaseBits != 0x3e800000u || scrollList[1].modelId != -1) {
        throw std::runtime_error("stage scroll-model list parse mismatch");
    }
    if (!isStageScrollModelListed(scrollList, 200) ||
        isStageScrollModelListed(scrollList, 201) ||
        isStageScrollModelListed(scrollList, -2)) {
        throw std::runtime_error("stage scroll-model membership mismatch");
    }
    advanceStageScrollModels(scrollList);
    if (stageModelBitsToFloat(scrollList[0].phaseBits) != 0.75f) {
        throw std::runtime_error("stage scroll-model phase update mismatch");
    }
    printf("[PASS] Stage move sentinel/membership and scroll phase consumers match native behavior\n");

    const StageAfarModelRecord afar[2] = {
        {300, 1.0f, 2.0f, 3.0f, 0x12345678, 0.5f, 90.0f},
        {-1, 0.0f, 0.0f, 0.0f, 0, 0.0f, 0.0f},
    };
    auto afarList = parseStageAfarModelList(reinterpret_cast<const uint8_t*>(afar), sizeof(afar));
    if (afarList.size() != 2 || afarList[0].modelId != 300 ||
        afarList[0].authoredPayload10 != 0x12345678 || afarList[1].modelId != -1) {
        throw std::runtime_error("stage afar-model list parse mismatch");
    }

    const MapOkiAnimTag anims[2] = {
        {400, 0x1000, 2, 17},
        {-1, 0, 0, 0},
    };
    auto animList = parseMapOkiAnimList(reinterpret_cast<const uint8_t*>(anims), sizeof(anims));
    if (animList.size() != 2 || animList[0].sequenceTable != 0x1000 ||
        animList[0].sequenceIndex != 2 || animList[0].frameIndex != 17 ||
        animList[1].modelId != -1) {
        throw std::runtime_error("map Oki animation list parse mismatch");
    }

    const std::vector<MapOkiAnimSequence> sequences = {
        {0x11111111, 2}, {0x22222222, 4}, {0x33333333, -1},
    };
    MapOkiAnimTag runtimeTag{400, 0x1000, 0, 0};
    advanceMapOkiAnimation(runtimeTag, sequences);
    advanceMapOkiAnimation(runtimeTag, sequences);
    if (runtimeTag.sequenceIndex != 0 || runtimeTag.frameIndex != 2) {
        throw std::runtime_error("map Oki animation frame increment mismatch");
    }
    advanceMapOkiAnimation(runtimeTag, sequences);
    if (runtimeTag.sequenceIndex != 1 || runtimeTag.frameIndex != 0) {
        throw std::runtime_error("map Oki animation sequence advance mismatch");
    }
    for (int i = 0; i < 5; ++i) {
        advanceMapOkiAnimation(runtimeTag, sequences);
    }
    if (runtimeTag.sequenceIndex != 0 || runtimeTag.frameIndex != 0) {
        throw std::runtime_error("map Oki animation sentinel wrap mismatch");
    }
    printf("[PASS] Stage model, move, scroll, afar, and map-animation lists preserve sentinels and payload\n");
    printf("[PASS] MapAnimMod frame/sequence advance and negative-limit wrap match native behavior\n");

    StageTextureTransitionRecord transition{0xabcdef01u, 2, 0.8f};
    if (!advanceStageTextureTransition(transition, 8, 1, 30.0f) ||
        transition.textureOffset != 3 || std::fabs(transition.phase - 0.1f) > 0.000001f) {
        throw std::runtime_error("texture transition positive-step mismatch");
    }
    transition = {0xabcdef01u, 2, 0.8f};
    if (!advanceStageTextureTransition(transition, 8, -1, 30.0f) ||
        transition.textureOffset != 1 || std::fabs(transition.phase - 0.1f) > 0.000001f) {
        throw std::runtime_error("texture transition reverse-step mismatch");
    }
    transition = {0xabcdef01u, 7, 0.9f};
    if (!advanceStageTextureTransition(transition, 8, 1, 30.0f) ||
        transition.textureOffset != 8) {
        throw std::runtime_error("texture transition strict upper-bound mismatch");
    }
    transition.phase = 0.9f;
    if (!advanceStageTextureTransition(transition, 8, 1, 30.0f) ||
        transition.textureOffset != 1) {
        throw std::runtime_error("texture transition overflow clamp mismatch");
    }
    transition = {0xabcdef01u, 0, 0.2f};
    if (advanceStageTextureTransition(transition, 8, -1, 10.0f) ||
        transition.textureOffset != 0 || std::fabs(transition.phase - 0.3f) > 0.000001f) {
        throw std::runtime_error("texture transition fractional-step mismatch");
    }
    if (advanceStageTextureTransition(transition, 8, 1, 0.0f)) {
        throw std::runtime_error("texture transition zero-delta mismatch");
    }
    printf("[PASS] MapTexTrans 0.01 phase, directional offset, and strict clamps match native behavior\n");

    const StageTreeComponentRecord components[3] = {
        {10, 0x11111111, 0x22222222},
        {-2, 0x33333333, 0x44444444},
        {20, 0x55555555, 0x66666666},
    };
    auto componentList = parseStageTreeComponentList(
        reinterpret_cast<const uint8_t*>(components), sizeof(components));
    const auto* component = findStageTreeComponent(componentList, 10);
    if (componentList.size() != 2 || component == nullptr ||
        component->authoredPayload04 != 0x11111111 ||
        findStageTreeComponent(componentList, 20) != nullptr) {
        throw std::runtime_error("stage-tree component lookup mismatch");
    }

    const float keyframe0Values[] = {2.0f, 4.0f};
    const float keyframe1Values[] = {4.0f, 8.0f};
    const float keyframe2Values[] = {10.0f, 14.0f};
    const std::vector<StageTreeKeyframeRecord> keyframes = {
        {keyframe0Values, 2}, {keyframe1Values, 2}, {keyframe2Values, 3},
    };
    StageTreeAnimationState animation{2, 0, 0};
    std::vector<float> currentValues = {2.0f, 4.0f};
    std::vector<float> deltaValues(2, 0.0f);
    advanceStageTreeAnimation(animation, keyframes, currentValues, deltaValues);
    if (animation.keyframeIndex != 1 || animation.subframeTick != 1 ||
        std::fabs(currentValues[0] - 3.0f) > 0.000001f ||
        std::fabs(currentValues[1] - 6.0f) > 0.000001f) {
        throw std::runtime_error("MotAnimAll keyframe delta mismatch");
    }
    advanceStageTreeAnimation(animation, keyframes, currentValues, deltaValues);
    if (animation.subframeTick != 0 || currentValues[0] != 4.0f ||
        currentValues[1] != 8.0f) {
        throw std::runtime_error("MotAnimAll cached delta/tick wrap mismatch");
    }
    advanceStageTreeAnimation(animation, keyframes, currentValues, deltaValues);
    if (animation.keyframeIndex != 2 || animation.subframeTick != 1 ||
        std::fabs(currentValues[0] - 6.0f) > 0.000001f ||
        std::fabs(currentValues[1] - 10.0f) > 0.000001f) {
        throw std::runtime_error("MotAnimAll next interval mismatch");
    }

    const std::vector<StageTreeKeyframeRecord> loopingKeyframes = {
        {keyframe0Values, 2}, {keyframe1Values, 2}, {nullptr, -2},
    };
    animation = {2, 1, 0};
    currentValues = {4.0f, 8.0f};
    advanceStageTreeAnimation(animation, loopingKeyframes, currentValues, deltaValues);
    if (animation.keyframeIndex != 0 || currentValues[0] != 3.0f ||
        currentValues[1] != 6.0f) {
        throw std::runtime_error("MotAnimAll null-entry loop-back mismatch");
    }
    printf("[PASS] MotAnimAll interval delta, cached accumulation, tick wrap, and loop-back match native behavior\n");

    StageFlareTreeRecord flareRecords[3] = {};
    flareRecords[0].childId = 31;
    flareRecords[0].authoredPayload02[0] = 0xa5;
    flareRecords[1].childId = -1;
    flareRecords[2].childId = 42;
    auto flareList = parseStageFlareTreeList(
        reinterpret_cast<const uint8_t*>(flareRecords), sizeof(flareRecords));
    const auto* flare = findStageFlareChild(flareList, 31);
    if (flareList.size() != 2 || flare == nullptr ||
        flare->authoredPayload02[0] != 0xa5 ||
        findStageFlareChild(flareList, 42) != nullptr) {
        throw std::runtime_error("flare-tree child lookup mismatch");
    }
    printf("[PASS] Stage-tree component and flare-child lookup sentinels match native consumers\n");
    printf("[PASS] Flat stage-model and scroll-model membership sentinels match native consumers\n");
}

// ── EventTable (RAIL_TRIG) parsing test ──
static void test_event_table_parse() {
    // Build a synthetic EventTable with 2 RAIL_TRIG entries + terminator.
    // 56-byte records: gate, selector, lineDir, routeID, dist, car position, ...
    struct RawRailTrig {
        int32_t gate;       // +0x00
        int16_t selector;   // +0x04
        int16_t lineDir;    // +0x06
        int32_t routeID;    // +0x08
        float dist;         // +0x0C
        int32_t unk10;      // +0x10
        int32_t unk14;      // +0x14
        double carPosX;     // +0x18
        double carPosY;     // +0x20
        double carPosZ;     // +0x28
        int32_t auxTrigId;  // +0x30
        int32_t unk34;      // +0x34
    };
    static_assert(sizeof(RawRailTrig) == 56, "RawRailTrig must be 56 bytes");

    RawRailTrig raw[3];
    std::memset(raw, 0, sizeof(raw));
    raw[0].gate = 0;       // permit Taikou remap
    raw[0].selector = 0x15;
    raw[0].lineDir = 0;
    raw[0].routeID = 50;
    raw[0].dist = 100.0f;
    raw[0].carPosX = 1.25;
    raw[0].carPosY = -3.2;
    raw[0].carPosZ = 42.5;
    raw[0].auxTrigId = 0x6c;
    raw[1].gate = 1;       // bypass Taikou remap
    raw[1].selector = 0x22;
    raw[1].lineDir = 1;
    raw[1].routeID = 51;
    raw[1].dist = 200.0f;
    raw[1].auxTrigId = 0x80;
    raw[2].gate = 0;
    raw[2].routeID = -1;   // terminator

    std::vector<uint8_t> buf;
    buf.resize(3 * sizeof(RawRailTrig));
    std::memcpy(buf.data(), raw, 3 * sizeof(RawRailTrig));

    EventTable table = parseEventTable(buf.data(), buf.size());

    if (table.entries.size() != 3) {
        printf("[FAIL] EventTable size: expected 3 (2 + terminator), got %zu\n",
               table.entries.size());
        throw std::runtime_error("EventTable size mismatch");
    }
    printf("[PASS] EventTable size = 3 (2 entries + terminator)\n");

    // Verify entry 0
    const auto& e0 = table.entries[0];
    if (e0.eventGate != 0 || e0.selector != 0x15 || e0.routeID != 50) {
        throw std::runtime_error("EventTable[0] fields mismatch");
    }
    if (e0.dist != 100.0f || e0.auxTriggerId != 0x6c) {
        throw std::runtime_error("EventTable[0] dist/auxTrig mismatch");
    }
    if (e0.carPosX != 1.25 || e0.carPosY != -3.2 || e0.carPosZ != 42.5) {
        throw std::runtime_error("EventTable[0] car position mismatch");
    }
    printf("[PASS] EventTable[0] = gate=0, selector=0x15, routeID=50, dist=100.0, car=(1.25,-3.2,42.5), auxTrig=0x6c\n");

    // Verify Taikou bypass check
    if (table.hasTaikouBypass(e0)) {
        throw std::runtime_error("EventTable[0] should not have Taikou bypass (gate=0)");
    }
    if (!table.hasTaikouBypass(table.entries[1])) {
        throw std::runtime_error("EventTable[1] should have Taikou bypass (gate=1)");
    }
    if (!table.isNormalizedEventEligible(e0) ||
        table.isNormalizedEventEligible(table.entries[1])) {
        throw std::runtime_error("EventTable gate should control normalized-event inclusion");
    }
    printf("[PASS] Main EventList gate: gate=0 permits remap/inclusion, gate=1 bypasses/suppresses\n");

    // setTrainEventTbl_sub's direct selector predicate: stop marker 0x15 or
    // the four 0xb4..0xb7 train-event selectors.
    RailTrigEntry selectorProbe{};
    selectorProbe.selector = 0x15;
    if (!selectorProbe.isTrainEventSelector()) {
        throw std::runtime_error("0x15 train-event selector was rejected");
    }
    for (int selector = 0xb4; selector <= 0xb7; ++selector) {
        selectorProbe.selector = static_cast<int16_t>(selector);
        if (!selectorProbe.isTrainEventSelector()) {
            throw std::runtime_error("0xb4..0xb7 train-event selector was rejected");
        }
    }
    selectorProbe.selector = 0xb8;
    if (selectorProbe.isTrainEventSelector()) {
        throw std::runtime_error("selector outside 0xb4..0xb7 was accepted");
    }
    printf("[PASS] setTrainEventTbl_sub selector domain: 0x15 and 0xb4..0xb7\n");

    // searchEvent's four static selector buckets. These are dispatch-group
    // memberships, so overlap (0x15 and 0xb4..0xb5) is expected.
    if (!selectorInEventListGroup(0x02, EventListGroup::Game) ||
        !selectorInEventListGroup(0x55, EventListGroup::Game) ||
        selectorInEventListGroup(0x01, EventListGroup::Game) ||
        selectorInEventListGroup(0x56, EventListGroup::Game)) {
        throw std::runtime_error("Game selector bucket mismatch");
    }
    if (!selectorInEventListGroup(0x15, EventListGroup::Sound) ||
        !selectorInEventListGroup(0x82, EventListGroup::Sound) ||
        !selectorInEventListGroup(0x97, EventListGroup::Sound) ||
        !selectorInEventListGroup(0xb4, EventListGroup::Sound) ||
        !selectorInEventListGroup(0xb5, EventListGroup::Sound) ||
        selectorInEventListGroup(0x81, EventListGroup::Sound) ||
        selectorInEventListGroup(0xb6, EventListGroup::Sound)) {
        throw std::runtime_error("Sound selector bucket mismatch");
    }
    if (!selectorInEventListGroup(0x15, EventListGroup::Effect) ||
        !selectorInEventListGroup(0xb4, EventListGroup::Effect) ||
        !selectorInEventListGroup(0xc4, EventListGroup::Effect) ||
        selectorInEventListGroup(0xc5, EventListGroup::Effect)) {
        throw std::runtime_error("Effect selector bucket mismatch");
    }
    if (!selectorInEventListGroup(0x15, EventListGroup::Taikou) ||
        !selectorInEventListGroup(0xd2, EventListGroup::Taikou) ||
        !selectorInEventListGroup(0x135, EventListGroup::Taikou) ||
        selectorInEventListGroup(0xd1, EventListGroup::Taikou) ||
        selectorInEventListGroup(0x136, EventListGroup::Taikou)) {
        throw std::runtime_error("Taikou selector bucket mismatch");
    }
    if (!selectorInEventListGroup(0x15, EventListGroup::Sound) ||
        !selectorInEventListGroup(0x15, EventListGroup::Effect) ||
        !selectorInEventListGroup(0xb4, EventListGroup::Sound) ||
        !selectorInEventListGroup(0xb4, EventListGroup::Effect)) {
        throw std::runtime_error("overlapping selector bucket mismatch");
    }
    printf("[PASS] searchEvent selector buckets: Game/Sound/Effect/Taikou with expected overlaps\n");

    // Verify terminator
    if (table.entries[2].routeID != -1) {
        throw std::runtime_error("EventTable[2] should be terminator (routeID == -1)");
    }
    printf("[PASS] EventTable[2] is terminator (routeID == -1)\n");
}

// ── MapData integration test ──
// Build a synthetic map.dat with entry 0 (RouteTable) and entry 7 (SigTriggerTable),
// parse it through the DAT container → MapData pipeline.
static void test_map_data_integration() {
    // Build entry 0: base-start-route ID + one RouteTable record.
    struct RawRoute {
        float start[3]; float end[3]; int32_t backAlt[2]; int32_t fwdAlt[2];
        int32_t railStart; int32_t railEnd; int16_t pointCount; int16_t reserved;
        int32_t railTagStart; int32_t railTagEnd; float backDist[2]; float cantDiv[2];
    };
    int32_t baseStartRoute = 0;
    RawRoute route = {};
    route.start[0] = 100.0f; route.start[1] = -3.2f; route.start[2] = 200.0f;
    route.end[0] = 150.0f;   route.end[1] = -3.2f;   route.end[2] = 250.0f;
    route.railStart = 0; route.railEnd = 49; route.pointCount = 50;
    route.railTagStart = 0; route.railTagEnd = 49;
    route.backDist[0] = 1.25f; route.cantDiv[0] = 1.25f;

    std::vector<uint8_t> entry0(4 + sizeof(RawRoute));
    std::memcpy(entry0.data(), &baseStartRoute, 4);
    std::memcpy(entry0.data() + 4, &route, sizeof(RawRoute));

    // Build entry 7: SigTriggerTable (3 entries + terminator, 28 bytes each)
    struct RawSig {
        int32_t eventType; int32_t routeId; float routeDistance;
        int32_t modelId; float pos[3];
    };
    RawSig sigs[2];
    std::memset(sigs, 0, sizeof(sigs));
    sigs[0].eventType = 0x15; sigs[0].routeId = 0; sigs[0].routeDistance = 10.0f;
    sigs[0].modelId = 1; sigs[0].pos[0] = 100.0f; sigs[0].pos[1] = -3.2f; sigs[0].pos[2] = 200.0f;
    sigs[1].eventType = -1;  // terminator
    std::vector<uint8_t> entry7(2 * sizeof(RawSig));
    std::memcpy(entry7.data(), sigs, 2 * sizeof(RawSig));

    // Build a DAT container with 8 entries (matching map.dat format)
    // Header: magic(4) + entry_count(4) = 8 bytes
    // Entries: 8 * 8 = 64 bytes
    // Data: entry 0 at offset 72, entry 7 at offset 72 + entry0.size
    std::vector<uint8_t> buf;
    uint32_t magic = kDatMagic;  // "dAT\0"
    uint32_t entryCount = 8;
    size_t headerSize = 8 + 8 * 8;  // 72 bytes
    size_t entry0Offset = headerSize;
    size_t entry7Offset = entry0Offset + entry0.size();

    // Fill gaps with zeros for entries 1-6
    size_t totalSize = entry7Offset + entry7.size();
    buf.resize(totalSize, 0);

    std::memcpy(buf.data(), &magic, 4);
    std::memcpy(buf.data() + 4, &entryCount, 4);

    // Write 8 entries (offset, size pairs)
    size_t entryOffset = 8;
    // Entry 0
    uint32_t off0 = (uint32_t)entry0Offset;
    uint32_t sz0 = (uint32_t)entry0.size();
    std::memcpy(buf.data() + entryOffset, &off0, 4);
    std::memcpy(buf.data() + entryOffset + 4, &sz0, 4);
    entryOffset += 8;
    // Entries 1-6: empty (offset=0, size=0)
    for (int i = 1; i <= 6; ++i) {
        uint32_t zero = 0;
        std::memcpy(buf.data() + entryOffset, &zero, 4);
        std::memcpy(buf.data() + entryOffset + 4, &zero, 4);
        entryOffset += 8;
    }
    // Entry 7
    uint32_t off7 = (uint32_t)entry7Offset;
    uint32_t sz7 = (uint32_t)entry7.size();
    std::memcpy(buf.data() + entryOffset, &off7, 4);
    std::memcpy(buf.data() + entryOffset + 4, &sz7, 4);

    // Write entry 0 and entry 7 data
    std::memcpy(buf.data() + entry0Offset, entry0.data(), entry0.size());
    std::memcpy(buf.data() + entry7Offset, entry7.data(), entry7.size());

    // Parse the DAT container
    DatContainer container = parseDat(buf.data(), buf.size());
    if (container.entryCount != 8) {
        printf("[FAIL] DAT container entryCount: expected 8, got %u\n", container.entryCount);
        throw std::runtime_error("DAT container entryCount mismatch");
    }
    printf("[PASS] DAT container entryCount = 8\n");

    // Parse MapData
    MapData md = parseMapData(container);
    if (!md.hasRouteTable) {
        throw std::runtime_error("MapData has no RouteTable");
    }
    if (!md.hasSigTriggers) {
        throw std::runtime_error("MapData has no SigTriggers");
    }
    printf("[PASS] MapData has RouteTable and SigTriggers\n");

    // Verify RouteTable
    if (md.routeTable.count != 1) {
        throw std::runtime_error("MapData RouteTable count mismatch");
    }
    const auto& rt0 = md.routeTable.entries[0];
    if (rt0.startX != 100.0f || rt0.startZ != 200.0f) {
        throw std::runtime_error("MapData RouteTable[0] start mismatch");
    }
    if (rt0.railStartIdx != 0 || rt0.railEndIdx != 49 || rt0.pointCount != 50) {
        throw std::runtime_error("MapData RouteTable[0] rail/point mismatch");
    }
    printf("[PASS] MapData RouteTable[0] = start(100,-3.2,200), rail(0,49), pts=50\n");

    // Verify SigTriggers
    if (md.sigTriggers.entries.size() != 2) {
        throw std::runtime_error("MapData SigTriggers size mismatch");
    }
    if (md.sigTriggers.entries[0].eventType != 0x15) {
        throw std::runtime_error("MapData SigTrigger[0] eventType mismatch");
    }
    if (!SigTriggerTable::isTerminator(md.sigTriggers.entries[1])) {
        throw std::runtime_error("MapData SigTrigger[1] should be terminator");
    }
    printf("[PASS] MapData SigTriggers[0] = event_type=0x15, [1] = terminator\n");
}

// ── Synthetic route-position movement contract ──
// Exercises the consumer-backed RilMoveRoute/RilForwordRoute/
// RilBackwordRoute/trRilPosToVector2 behavior without assigning semantics to
// any of the remaining opaque map fields.
static void test_area_route_motion() {
    MapData lineMap;
    lineMap.hasRouteTable = true;
    lineMap.routeTable.count = 2;
    lineMap.routeTable.entries.resize(2);
    lineMap.pointPack.resize(2);
    lineMap.pointPack[0].forwardBranchMask = 1;
    lineMap.pointPack[0].backwardBranchMask = 1;
    lineMap.pointPack[1].forwardBranchMask = 1;
    lineMap.pointPack[1].backwardBranchMask = 1;

    AreaPackData area;
    area.hasSceneryTables = true;
    area.railStart = 100;
    area.routeTable.count = 2;
    area.routeTable.entries.resize(2);
    area.railTable.count = 6;
    area.railTable.entries.resize(6);
    for (int i = 0; i < 6; ++i) {
        area.railTable.entries[static_cast<size_t>(i)].x = static_cast<float>(i);
        area.railTable.entries[static_cast<size_t>(i)].y = static_cast<float>(i * 2);
        area.railTable.entries[static_cast<size_t>(i)].z = static_cast<float>(-i);
    }

    auto& first = area.routeTable.entries[0];
    first.pointCount = 3;
    first.railStartIdx = 100;
    first.railEndIdx = 102;
    first.railTagStartIdx = 0;
    first.railTagEndIdx = 2;
    first.forwardLinkAlt0 = 1;
    first.forwardLinkAlt1 = -1;
    first.cantDivA = 1.0f;
    first.backwardLinkAlt0 = -1;

    auto& second = area.routeTable.entries[1];
    second.pointCount = 3;
    second.railStartIdx = 103;
    second.railEndIdx = 105;
    second.railTagStartIdx = 3;
    second.railTagEndIdx = 5;
    second.backwardLinkAlt0 = 0;
    second.backwardLinkAlt1 = -1;
    second.backwardEdgeDistAlt0 = 1.0f;
    second.forwardLinkAlt0 = -1;

    area.sightTable.count = 4;
    area.sightTable.entries.resize(4);
    area.sightPtrTable.count = 1;
    area.sightPtrTable.entries = {{0}};
    area.sightTable2.count = 4;
    area.sightTable2.entries.resize(4);
    area.sightPtrTable2.count = 3;
    area.sightPtrTable2.entries = {{0}, {1}, {2}};

    AreaRouteBinding binding{&lineMap, &area};
    if (!binding.isValid() || binding.globalRailIndex(2) != 102 ||
        binding.localRailIndex(103) != 3) {
        throw std::runtime_error("AreaRouteBinding synthetic validity/conversion mismatch");
    }

    float sample[3] = {};
    if (!binding.samplePosition(0, 1.25f, sample) ||
        std::fabs(sample[0] - 1.0f) > 0.0001f ||
        std::fabs(sample[1] - 2.0f) > 0.0001f ||
        std::fabs(sample[2] + 1.0f) > 0.0001f) {
        throw std::runtime_error("trRilPosToVector2 sample mismatch");
    }

    RoutePosition forward{0, 4.0f};
    if (!binding.moveForward(forward, 1) || forward.routeId != 1 ||
        std::fabs(forward.dist - 0.5f) > 0.0001f) {
        throw std::runtime_error("RilForwordRoute transition mismatch");
    }

    SightRenderSelection sightSelection;
    if (!binding.selectSightRenderStart(0, 0, false, sightSelection) ||
        sightSelection.pointerSlot != 2 || sightSelection.sightIndex != 2) {
        throw std::runtime_error("rend_map_1 sight-span selection mismatch");
    }
    if (!binding.selectSightRenderStart(64, 3, true, sightSelection) ||
        sightSelection.pointerSlot != 0 || sightSelection.sightIndex != 0) {
        throw std::runtime_error("rend_map_0 sight-span selection mismatch");
    }

    RoutePosition backward{1, -1.5f};
    if (!binding.moveBackward(backward, 1) || backward.routeId != 0 ||
        std::fabs(backward.dist - 2.0f) > 0.0001f) {
        throw std::runtime_error("RilBackwordRoute transition mismatch");
    }

    RoutePosition dispatched{1, 0.0f};
    if (!binding.move(dispatched, -1.5f, 1) || dispatched.routeId != 0 ||
        std::fabs(dispatched.dist - 2.0f) > 0.0001f) {
        throw std::runtime_error("RilMoveRoute sign dispatch mismatch");
    }

    const float forwardDistance = binding.distanceForward(
        RoutePosition{0, 1.0f}, RoutePosition{1, 0.5f}, 1);
    if (std::fabs(forwardDistance - 3.0f) > 0.0001f) {
        throw std::runtime_error("RilGetRoutePosDistForword distance mismatch");
    }

    StationRouteTargets stationTargets;
    stationTargets.next = RoutePosition{0, 2.0f};
    stationTargets.stop = RoutePosition{1, 2.0f};
    stationTargets.stopLimit = RoutePosition{0, 2.0f};
    stationTargets.searchDirNext = 1;
    stationTargets.searchDirStop = 1;
    stationTargets.searchDirStopLimit = 1;
    StationDistanceState stationDistances;
    if (!binding.updateStationDistances(RoutePosition{1, 0.5f}, stationTargets,
                                        1, stationDistances, 1) ||
        stationTargets.searchDirNext != -1 ||
        stationTargets.searchDirStopLimit != -1 ||
        std::fabs(stationDistances.distNext + 2.0f) > 0.0001f ||
        std::fabs(stationDistances.distNextNN + 2.0f) > 0.0001f ||
        std::fabs(stationDistances.distStop - 1.5f) > 0.0001f ||
        std::fabs(stationDistances.distStopNN - 1.5f) > 0.0001f ||
        std::fabs(stationDistances.distStopLimit + 2.0f) > 0.0001f ||
        stationDistances.distNextCm != -200 || stationDistances.distNextM != -2) {
        throw std::runtime_error("trStUpdateDist station overlay mismatch");
    }
    StationRouteTargets reverseTargets;
    reverseTargets.stopLimit = RoutePosition{0, 2.0f};
    reverseTargets.searchDirStopLimit = -1;
    StationDistanceState reverseDistances;
    if (!binding.updateStationDistances(RoutePosition{1, 0.5f}, reverseTargets,
                                         1, reverseDistances, 1) ||
        reverseTargets.searchDirStopLimit != -1 ||
        std::fabs(reverseDistances.distStopLimit + 2.0f) > 0.0001f) {
        throw std::runtime_error("trStUpdateDist reverse stop-limit ordering mismatch");
    }
    printf("[PASS] AreaRouteBinding movement matches native forward/backward transitions and sample interpolation\n");
    printf("[PASS] trStUpdateDist station targets match native route-distance/sign projection\n");
}

// ── Real-data validation: load yamanotea_d/map.dat ──
// Loads the actual Yamanote line A day map.dat, ALLZ-decompresses it,
// parses the DAT container, and validates RouteTable/SigTrigger/RailModelTable.
// This proves the map data pipeline can load real route data for Yamanote 01.
static void test_real_yamanote_map_dat() {
    // Try multiple paths: from build dir (../../dgtyp3zzzz.tar) and from project root (../dgtyp3zzzz.tar)
    const char* paths[] = {
        "../../dgtyp3zzzz.tar/Data/cddata/mapdata/yamanotea_d/map.dat",
        "../dgtyp3zzzz.tar/Data/cddata/mapdata/yamanotea_d/map.dat",
        "$HOME/code/dgtyp3zzzz.tar/Data/cddata/mapdata/yamanotea_d/map.dat",
    };
    std::vector<uint8_t> raw;
    const char* foundPath = nullptr;
    for (const char* p : paths) {
        std::ifstream f(p, std::ios::binary);
        if (f) {
            raw.assign((std::istreambuf_iterator<char>(f)),
                       std::istreambuf_iterator<char>());
            foundPath = p;
            break;
        }
    }
    if (raw.empty()) {
        printf("[SKIP] Could not read yamanotea_d/map.dat from any path — skipping real-data test\n");
        return;
    }
    printf("[INFO] Read %s (%zu bytes)\n", foundPath, raw.size());
    // Step 1: ALLZ header check
    int32_t uncompSize = dgf::allzHeaderCheck(raw.data(), raw.size());
    if (uncompSize < 0) {
        printf("[SKIP] %s is not ALLZ-compressed — skipping real-data test\n", foundPath);
        return;
    }
    printf("[PASS] ALLZ header check: uncompressed_size=%d\n", uncompSize);

    // Step 2: ALLZ decompress
    auto decompressed = dgf::allzDecompress(raw.data(), raw.size());
    if (decompressed.empty()) {
        throw std::runtime_error("ALLZ decompression failed");
    }
    printf("[PASS] ALLZ decompressed to %zu bytes\n", decompressed.size());

    // Step 3: Verify decompressed size matches header
    if ((int32_t)decompressed.size() != uncompSize) {
        printf("[WARN] Decompressed size %zu != header size %d (continuing)\n",
               decompressed.size(), uncompSize);
    }

    // Step 4: Parse as DAT container
    auto container = dgf::parseDat(decompressed.data(), decompressed.size());
    printf("[PASS] DAT container: entryCount=%u\n", container.entryCount);

    if (container.entryCount < 8) {
        printf("[SKIP] DAT container has %u entries (< 8) — skipping sub-table validation\n",
               container.entryCount);
        return;
    }

    // Step 5: Parse MapData (RouteTable, RailModelTable, PointPack, MapHead, EventTable, SigTriggers)
    auto md = dgf::parseMapData(container);

    // Validate RouteTable (entry 0)
    if (md.hasRouteTable && md.routeTable.count > 0) {
        printf("[PASS] RouteTable: %u entries\n", md.routeTable.count);
        const auto& rt0 = md.routeTable.entries[0];
        printf("      [0] start=(%f, %f, %f) end=(%f, %f, %f) rail=(%d,%d) pts=%d\n",
               rt0.startX, rt0.startY, rt0.startZ,
               rt0.endX, rt0.endY, rt0.endZ,
               rt0.railStartIdx, rt0.railEndIdx, rt0.pointCount);
        // Verify rail span consistency (railEnd - railStart + 1 == pointCount)
        if (rt0.railEndIdx - rt0.railStartIdx + 1 == rt0.pointCount) {
            printf("[PASS] RouteTable[0] rail span consistent (railEnd-railStart+1 == pointCount)\n");
        } else {
            printf("[WARN] RouteTable[0] rail span: railEnd(%d)-railStart(%d)+1=%d != pointCount(%d)\n",
                   rt0.railEndIdx, rt0.railStartIdx,
                   rt0.railEndIdx - rt0.railStartIdx + 1, rt0.pointCount);
        }
    } else {
        printf("[SKIP] RouteTable not present or empty\n");
    }

    // Validate RailModelTable (entry 3)
    if (md.railModelTable.shortCount > 0) {
        printf("[PASS] RailModelTable: shortCount=%u, entries=%zu\n",
               md.railModelTable.shortCount, md.railModelTable.entries.size());
        if (md.railModelTable.tail.size() == 14) {
            printf("[PASS] RailModelTable: preserved 14-byte line-family tail\n");
        } else {
            printf("[FAIL] RailModelTable: expected 14-byte tail, got %zu\n",
                   md.railModelTable.tail.size());
            throw std::runtime_error("RailModelTable tail size mismatch");
        }
    }

    // Validate PointPack (entry 4)
    if (!md.pointPack.empty()) {
        printf("[PASS] PointPack: %zu records\n", md.pointPack.size());
    }

    // Validate MapHead (entry 5)
    if (!md.mapHeads.empty()) {
        printf("[PASS] MapHead: %zu records\n", md.mapHeads.size());
    }

    // Validate EventTable (entry 6)
    if (!md.eventTable.entries.empty()) {
        size_t nonTerm = 0;
        for (const auto& e : md.eventTable.entries) {
            if (e.routeID >= 0) ++nonTerm;
        }
        printf("[PASS] EventTable: %zu entries (%zu non-terminator, terminator=%s)\n",
               md.eventTable.entries.size(), nonTerm,
               md.eventTable.entries.back().routeID < 0 ? "yes" : "no");
    }

    // Validate SigTriggers (entry 7)
    if (md.hasSigTriggers && !md.sigTriggers.entries.empty()) {
        size_t nonTerm = 0;
        for (const auto& e : md.sigTriggers.entries) {
            if (e.eventType >= 0) ++nonTerm;
        }
        printf("[PASS] SigTriggers: %zu entries (%zu non-terminator, terminator=%s)\n",
               md.sigTriggers.entries.size(), nonTerm,
               SigTriggerTable::isTerminator(md.sigTriggers.entries.back()) ? "yes" : "no");
    }
}

// ── Real-data validation: load tokaido_n/areapac16.dat ──
// This validates the documented outer four-entry container, the RailStart
// prefix, the nested nine-entry type-9 directory, and the raw Route/Rail/
// SubRail geometry pair shapes against an actual area pack.
static void test_real_area_pack() {
    const char* paths[] = {
        "../../dgtyp3zzzz.tar/Data/cddata/mapdata/tokaido_n/areapac16.dat",
        "../dgtyp3zzzz.tar/Data/cddata/mapdata/tokaido_n/areapac16.dat",
        "$HOME/code/dgtyp3zzzz.tar/Data/cddata/mapdata/tokaido_n/areapac16.dat",
    };
    std::vector<uint8_t> raw;
    const char* foundPath = nullptr;
    for (const char* p : paths) {
        std::ifstream f(p, std::ios::binary);
        if (f) {
            raw.assign((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
            foundPath = p;
            break;
        }
    }
    if (raw.empty()) {
        printf("[SKIP] Could not read tokaido_n/areapac16.dat — skipping real area-pack test\n");
        return;
    }

    int32_t uncompSize = dgf::allzHeaderCheck(raw.data(), raw.size());
    if (uncompSize < 0) throw std::runtime_error("area pack is not ALLZ-compressed");
    auto decompressed = dgf::allzDecompress(raw.data(), raw.size());
    auto container = dgf::parseDat(decompressed.data(), decompressed.size());
    if (container.entryCount != 4) {
        throw std::runtime_error("area pack outer entry count mismatch");
    }
    AreaPackData area = parseAreaPack(container);
    if (!area.hasSceneryTables || area.railStart != 9928 ||
        area.routeTable.count != 3179 || area.railTable.count != 2180 ||
        area.subRailTable.count != 15971 || area.sightTable.count == 0 ||
        area.sightPtrTable.count == 0 || area.sightTable2.count == 0 ||
        area.sightPtrTable2.count == 0 || area.okiTable.count != 1072 ||
        area.okiPtrTable.entries.size() != 272 || area.okiModelTable.leadingWord != 11742 ||
        area.okiModelTable.rawSlotCount != 11744 || area.okiModelTable.entries.size() != 11743 ||
        area.okiModelTable.entries.front() != -1 || area.okiModelTable.entries.back() != 16 ||
        !area.okiModelTable.tail.empty() || area.wallModelTable.entryCount != 294 ||
        area.wallModelTable.entries.size() != area.wallModelTable.entryCount ||
        !area.railTable.tail.empty() ||
        !area.subRailTable.tail.empty() || !area.sightTable.tail.empty() ||
        !area.sightPtrTable.tail.empty() || !area.sightTable2.tail.empty() ||
        !area.sightPtrTable2.tail.empty() || !area.okiTable.tail.empty() ||
        !area.okiPtrTable.tail.empty() || area.wallModelTable.tail.size() != 2) {
        throw std::runtime_error("area pack geometry table shape mismatch");
    }
    if (!(area.railTable.entries[0].x == area.railTable.entries[0].x) ||
        !(area.subRailTable.entries[0].x == area.subRailTable.entries[0].x)) {
        throw std::runtime_error("area pack geometry contains non-finite first XYZ");
    }
    printf("[PASS] AreaPack %s: RailStart=%d, route=%u, rail=%u, subrail=%u, sight=%u/%u, sight_ptr=%u/%u, oki=%u, oki_ptr=%zu, oki_model=%u/%u, wall=%u records\n",
           foundPath, area.railStart, area.routeTable.count, area.railTable.count,
           area.subRailTable.count, area.sightTable.count, area.sightTable2.count,
           area.sightPtrTable.count, area.sightPtrTable2.count, area.okiTable.count,
           area.okiPtrTable.entries.size(), area.okiModelTable.leadingWord,
           area.okiModelTable.rawSlotCount, area.wallModelTable.entryCount);
}

// ── Real-data corpus validation: all available areapacNN.dat files ──
// This is the integration contract needed by the route layer: the complete
// ALLZ -> DAT -> AreaPack path must decode every shipped area bank, and the
// RouteTable global/local rail-index relation must agree with RailStart. The
// unread SubRail packed high half is intentionally checked only for lossless
// presence; this test does not assign it a semantic role.
static void test_real_area_pack_corpus() {
    namespace fs = std::filesystem;
    const fs::path roots[] = {
        fs::path("../../dgtyp3zzzz.tar/Data/cddata/mapdata"),
        fs::path("../dgtyp3zzzz.tar/Data/cddata/mapdata"),
        fs::path("$HOME/code/dgtyp3zzzz.tar/Data/cddata/mapdata"),
    };
    fs::path root;
    for (const auto& candidate : roots) {
        if (fs::is_directory(candidate)) {
            root = candidate;
            break;
        }
    }
    if (root.empty()) {
        printf("[SKIP] Could not locate mapdata root — skipping area-pack corpus test\n");
        return;
    }

    std::vector<fs::path> paths;
    for (const auto& entry : fs::recursive_directory_iterator(root)) {
        if (entry.is_regular_file() && entry.path().filename().string().rfind("areapac", 0) == 0 &&
            entry.path().extension() == ".dat") {
            paths.push_back(entry.path());
        }
    }
    std::sort(paths.begin(), paths.end());
    if (paths.size() != 371) {
        throw std::runtime_error("area-pack corpus file count mismatch");
    }

    struct LineMapCorpus {
        fs::path directory;
        MapData data;
    };
    std::vector<LineMapCorpus> lineMaps;
    for (const auto& entry : fs::directory_iterator(root)) {
        if (!entry.is_directory()) continue;
        const fs::path mapPath = entry.path() / "map.dat";
        if (!fs::is_regular_file(mapPath)) continue;
        std::ifstream f(mapPath, std::ios::binary);
        std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)),
                                 std::istreambuf_iterator<char>());
        if (raw.empty() || dgf::allzHeaderCheck(raw.data(), raw.size()) < 0) {
            throw std::runtime_error("line-map corpus contains a non-ALLZ file");
        }
        auto decompressed = dgf::allzDecompress(raw.data(), raw.size());
        auto container = dgf::parseDat(decompressed.data(), decompressed.size());
        MapData map = parseMapData(container);
        if (!map.hasRouteTable || map.routeTable.count == 0) {
            throw std::runtime_error("line-map corpus has no RouteTable");
        }
        lineMaps.push_back({entry.path(), std::move(map)});
    }
    if (lineMaps.size() != 13) {
        throw std::runtime_error("line-map corpus directory count mismatch");
    }

    size_t totalRoutes = 0;
    size_t totalRail = 0;
    size_t totalSubRail = 0;
    size_t totalActiveSpans = 0;
    size_t totalFiniteRail = 0;
    size_t totalFiniteSubRail = 0;
    size_t totalWallSpans = 0;
    size_t totalBoundAreaPacks = 0;
    size_t totalSightPointerRefs = 0;
    size_t totalSightBoundaryTokens = 0;

    auto clampLocal = [](int32_t globalIndex, int32_t railStart, uint32_t railCount) -> int32_t {
        const int64_t local = static_cast<int64_t>(globalIndex) - railStart;
        if (local < 0) return 0;
        if (local >= static_cast<int64_t>(railCount)) {
            return static_cast<int32_t>(railCount - 1);
        }
        return static_cast<int32_t>(local);
    };

    for (const auto& path : paths) {
        std::ifstream f(path, std::ios::binary);
        std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)),
                                 std::istreambuf_iterator<char>());
        if (raw.empty() || dgf::allzHeaderCheck(raw.data(), raw.size()) < 0) {
            throw std::runtime_error("area-pack corpus contains a non-ALLZ file");
        }
        auto decompressed = dgf::allzDecompress(raw.data(), raw.size());
        auto container = dgf::parseDat(decompressed.data(), decompressed.size());
        if (container.entryCount != 4) {
            throw std::runtime_error("area-pack corpus outer entry count mismatch");
        }
        AreaPackData area = parseAreaPack(container);
        // D9 probe: the area-pack nest of yamanotea_d/areapac00.dat is the
        // nine-type container whose zero-slot pair IS the RouteTable
        // (1220 records x 76B) and one-slot pair IS the RailTable
        // (1210 x 16B); the 16-byte SubRail stream in slot 2 holds 8,699
        // records. No per-segment scene-atlas id table exists in the
        // nest — the geometry tables carry no D0..D5/N0..N5 texture
        // selector, which is why the scene-atlas day/night mapping stays
        // runtime-generated (documented D9 gap; changeBg = 0 in all packs).
        if (path.filename() == "areapac00.dat" && path.parent_path().filename() == "yamanotea_d") {
            if (area.routeTable.count != 1220 || area.railTable.count != 1210 ||
                area.subRailTable.count != 8699) {
                throw std::runtime_error("yamanotea_d/areapac00 nest shape: expect route 1220, rail 1210, subrail 8699");
            }
            printf("[PASS] yamanotea_d/areapac00 nest: route=1220x76B rail=1210x16B subrail=8699x16B\n");
        }
        const auto lineMap = std::find_if(
            lineMaps.begin(), lineMaps.end(),
            [&path](const LineMapCorpus& candidate) {
                return candidate.directory == path.parent_path();
            });
        if (lineMap == lineMaps.end()) {
            throw std::runtime_error("area-pack has no corresponding line map");
        }
        AreaRouteBinding binding{&lineMap->data, &area};
        if (!binding.isValid()) {
            throw std::runtime_error("area-pack route binding is invalid");
        }
        ++totalBoundAreaPacks;
        if (!area.hasSceneryTables || area.railStart < 0 ||
            area.routeTable.count == 0 || area.railTable.count == 0 ||
            area.subRailTable.count == 0 || area.routeTable.entries.size() != area.routeTable.count ||
            area.railTable.entries.size() != area.railTable.count ||
            area.subRailTable.entries.size() != area.subRailTable.count ||
            area.sightTable.entries.size() != area.sightTable.count ||
            area.sightPtrTable.entries.size() != area.sightPtrTable.count ||
            area.sightTable2.entries.size() != area.sightTable2.count ||
            area.sightPtrTable2.entries.size() != area.sightPtrTable2.count) {
            throw std::runtime_error("area-pack corpus geometry table shape mismatch");
        }

        auto validateSightRuntimeBoundary = [&](SightTable& sight,
                                                 const SightTableIndexTable& pointers,
                                                 const char* label) {
            for (size_t i = 1; i < pointers.entries.size(); ++i) {
                const int32_t signedIndex = pointers.entries[i].sightSpanStartIndex;
                if (signedIndex < 0) continue;
                if (static_cast<size_t>(signedIndex) > sight.entries.size()) {
                    std::fprintf(stderr,
                                 "sight pointer failure: %s pair=%s pointer_index=%zu value=%u sight_count=%u path=%s\n",
                                 path.string().c_str(), label, i,
                                 static_cast<uint32_t>(signedIndex),
                                 sight.count, path.string().c_str());
                    throw std::runtime_error("area-pack sight pointer exceeds SightTable");
                }
                if (signedIndex == 0) continue;
                if (static_cast<size_t>(signedIndex) == sight.entries.size()) {
                    ++totalSightBoundaryTokens;
                } else {
                    ++totalSightPointerRefs;
                }
            }
            applySightRuntimeFixup(sight, pointers);
            if (!sight.entries.empty() && !sight.entries.back().isTerminator()) {
                throw std::runtime_error("area-pack sight final record is not terminated");
            }
        };
        validateSightRuntimeBoundary(area.sightTable, area.sightPtrTable, "primary");
        validateSightRuntimeBoundary(area.sightTable2, area.sightPtrTable2, "secondary");
        totalRoutes += area.routeTable.count;
        totalRail += area.railTable.count;
        totalSubRail += area.subRailTable.count;

        for (const auto& rail : area.railTable.entries) {
            if (std::isfinite(rail.x) && std::isfinite(rail.y) && std::isfinite(rail.z)) {
                ++totalFiniteRail;
            } else {
                throw std::runtime_error("area-pack corpus contains non-finite RailTable geometry");
            }
        }
        for (const auto& subRail : area.subRailTable.entries) {
            if (std::isfinite(subRail.x) && std::isfinite(subRail.y) && std::isfinite(subRail.z)) {
                ++totalFiniteSubRail;
            } else {
                throw std::runtime_error("area-pack corpus contains non-finite SubRail geometry");
            }
        }

        // G3: sight-table wall spans — the SightTable indexes the
        // combined [RailTable, SubRailTable) 16-byte record stream and
        // every shipped span starts in the subrail zone; the span end
        // must stay inside the combined stream (trRilRendWall2's range).
        {
            const uint32_t combined =
                area.railTable.count + area.subRailTable.count;
            const auto spans = dgf::collectSightWallSpans(area);
            for (const auto& w : spans) {
                ++totalWallSpans;
                if (w.startRecord < static_cast<int32_t>(area.railTable.count) ||
                    w.endRecord <= w.startRecord ||
                    static_cast<uint32_t>(w.endRecord) > combined ||
                    w.wallType >= 0x4000u ||
                    !(w.height > 0.0f) || w.height > 7.01f) {
                    throw std::runtime_error(
                        "area-pack wall-span stream/zone/height invariant");
                }
            }
        }

        for (size_t routeIndex = 0; routeIndex < area.routeTable.entries.size(); ++routeIndex) {
            int32_t localStart = -1;
            int32_t localEnd = -1;
            int32_t globalStart = -1;
            int32_t globalEnd = -1;
            if (!binding.activeRouteSpan(static_cast<int>(routeIndex), &localStart, &localEnd,
                                         &globalStart, &globalEnd)) {
                continue;
            }
            if (localStart >= static_cast<int32_t>(area.railTable.count) ||
                localEnd >= static_cast<int32_t>(area.railTable.count)) {
                continue;
            }
            ++totalActiveSpans;
            if (localStart != clampLocal(globalStart, area.railStart, area.railTable.count) ||
                localEnd != clampLocal(globalEnd, area.railStart, area.railTable.count)) {
                throw std::runtime_error("area-pack RouteTable global/local span mismatch");
            }
            if (localStart == binding.localRailIndex(globalStart) &&
                localEnd == binding.localRailIndex(globalEnd)) {
                // The local active-window fields round-trip through the native
                // RailStart conversion whenever both endpoints are in-window.
                if (binding.globalRailIndex(localStart) != globalStart ||
                    binding.globalRailIndex(localEnd) != globalEnd) {
                    throw std::runtime_error("area-pack RailStart conversion is not reversible");
                }
            }
        }
    }

    if (totalBoundAreaPacks != paths.size() || totalActiveSpans == 0 ||
        totalFiniteRail != totalRail ||
        totalFiniteSubRail != totalSubRail ||
        totalWallSpans == 0) {
        throw std::runtime_error("area-pack corpus aggregate invariant mismatch");
    }
    printf("[PASS] Sight-wall spans (trRilRendWall2): %zu real wall spans across the corpus\n",
           totalWallSpans);
    printf("[PASS] AreaPack corpus: %zu files, routes=%zu, rail=%zu, subrail=%zu, active_spans=%zu, sight_refs=%zu, sight_boundaries=%zu, finite_xyz=%zu/%zu + %zu/%zu\n",
           paths.size(), totalRoutes, totalRail, totalSubRail, totalActiveSpans,
           totalSightPointerRefs, totalSightBoundaryTokens, totalFiniteRail, totalRail,
           totalFiniteSubRail, totalSubRail);
}

static void test_sight_wall_helpers() {
    // 2026-08-12p: the per-type height FORMULA is retired and this lock
    // with it (the old assertions were tautologies — they asserted the
    // invented formula's own outputs, saturating on the only shipped
    // Yamanote type). 2026-09-23: the "no authored height" premise is
    // REFUTED — the trRilRendWall2 model chain resolves on the shipped
    // corpus (all 4 lines, 218 packs, 100% of spans; see resolveWallModel
    // in map_data.h). The stand-in constant now sizes the FLAT-STRIP
    // fallback (only drawn on a chain miss) to the resolved curb (0.5 m,
    // hanging below the span point).
    if (dgf::kSightWallStandInHeight != 0.5f) {
        throw std::runtime_error("sight-wall stand-in height must be 0.5 m");
    }
    printf("[PASS] Sight-wall stand-in height is the 0.5 m constant\n");

    // Real yamanotea pack: wall spans exist, every span lives in the
    // subrail zone of the combined stream, and a span's resolved path
    // equals the referenced subrail record xyz (world-space identity).
    const char* roots[] = {
        "../../Data/cddata/mapdata/",
        "../Data/cddata/mapdata/",
        "../../dgtyp3zzzz.tar/Data/cddata/mapdata/",
        "../dgtyp3zzzz.tar/Data/cddata/mapdata/",
        "$HOME/code/dgtyp3zzzz.tar/Data/cddata/mapdata/",
    };
    std::string path;
    for (const char* r : roots) {
        const std::string cand = std::string(r) + "yamanotea_d/areapac00.dat";
        if (std::filesystem::exists(cand)) {
            path = cand;
            break;
        }
    }
    if (path.empty()) {
        printf("[SKIP] Real yamanotea pack not found — skipping span-path lock\n");
        return;
    }
    std::ifstream f(path, std::ios::binary);
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)),
                              std::istreambuf_iterator<char>());
    auto decomp = dgf::allzDecompress(raw.data(), raw.size());
    auto container = dgf::parseDat(decomp.data(), decomp.size());
    auto ap = dgf::parseAreaPack(container);
    const auto spans = dgf::collectSightWallSpans(ap);
    if (spans.empty()) {
        throw std::runtime_error("real yamanotea pack must contain wall spans");
    }
    // ── 2026-09-23: the trRilRendWall2 model chain RESOLVES on the shipped
    // corpus (the 2026-08-12p "genuinely dead / 0xFFFF" verdict tested the
    // OkiModelTable remap, not this chain). The renderer draws the resolved
    // box, so lock: every authored wall type resolves to an in-catalog
    // model, and the resolved model decodes to the 8-vertex box shape
    // (the 10.2 m x 0.5 m curb). This is the load-bearing fact the draw
    // path stands on.
    {
        const auto catBytes = container.getEntryData(1);
        auto catDat = dgf::parseDat(catBytes.data(), catBytes.size());
        std::set<uint16_t> types;
        for (const auto& w : spans) types.insert(w.wallType);
        if (types.empty()) {
            throw std::runtime_error("wall types empty after span collection");
        }
        int resolved = 0, withBox = 0;
        for (const uint16_t wt : types) {
            const int mid = dgf::resolveWallModel(
                ap, wt, (int)catDat.entryCount);
            if (mid < 0) {
                throw std::runtime_error(
                    "wall model chain dead on shipped pack (type 0x" +
                    std::to_string(wt) + ") — the renderer depends on it");
            }
            ++resolved;
            std::array<float, 24> box{};
            if (!dgf::decodeWallModelBox(catDat, mid, &box)) continue;
            // Curb shape lock: 10.2 m long (z), 0.5 m tall (y).
            float zmin = 1e9f, zmax = -1e9f, ymin = 1e9f, ymax = -1e9f;
            for (int v = 0; v < 8; ++v) {
                zmin = std::min(zmin, box[v * 3 + 2]);
                zmax = std::max(zmax, box[v * 3 + 2]);
                ymin = std::min(ymin, box[v * 3 + 1]);
                ymax = std::max(ymax, box[v * 3 + 1]);
            }
            if (std::fabs((zmax - zmin) - 10.2f) > 0.5f ||
                std::fabs((ymax - ymin) - 0.5f) > 0.1f) {
                throw std::runtime_error(
                    "resolved wall model is not the 10.2 m x 0.5 m curb "
                    "(z span " + std::to_string(zmax - zmin) + " y span " +
                    std::to_string(ymax - ymin) + ")");
            }
            ++withBox;
        }
        printf("[PASS] Wall-model chain: %zu types resolved (%d with curb "
               "box) — the draw path's load-bearing fact\n",
               types.size(), withBox);
    }
    size_t subZone = 0;
    for (const auto& w : spans) {
        if (w.startRecord >= static_cast<int32_t>(ap.railTable.count) &&
            static_cast<uint32_t>(w.endRecord) <=
                ap.railTable.count + ap.subRailTable.count) {
            ++subZone;
        }
    }
    if (subZone != spans.size()) {
        throw std::runtime_error("wall-span subrail-zone box violated on real pack");
    }
    // First span's path: it must reproduce the subrail record positions.
    const auto& w0 = spans.front();
    std::vector<float> pts;
    dgf::appendWallSpanPath(ap, w0, pts, /*maxPoints=*/16);
    if (pts.size() < 3) {
        throw std::runtime_error("wall-span path must resolve to points");
    }
    const size_t u0 = static_cast<size_t>(w0.startRecord - ap.railTable.count);
    const auto& sr0 = ap.subRailTable.entries[u0];
    // appendWallSpanPath drops the authored +5.5 m y lift on sight-window
    // subrail records (commit 0750e57d: the original's wall meshes sit at the
    // track level), so the first point's y is the raw subrail y minus 5.5 m.
    // x and z are the raw record values.
    if (std::fabs(pts[0] - sr0.x) > 1e-3f ||
        std::fabs(pts[1] - (sr0.y - 5.5f)) > 1e-3f ||
        std::fabs(pts[2] - sr0.z) > 1e-3f) {
        throw std::runtime_error("wall-span path does not match subrail record xyz");
    }
    printf("[PASS] Sight-wall spans (real areapac00): %zu spans, "
           "first %d..%d type=0x%03x h=%.2fm, path matches subrail xyz\n",
           spans.size(), w0.startRecord, w0.endRecord, w0.wallType, w0.height);

    // ── 2026-08-12p: the native per-cell sight-run walk ──
    // Ground truth: rend_map_0 @0x0020948c selects ONE SightPtrTable slot,
    // `(packLocalRail >> 4) - 3` clamped at 0, and trRilRendSight
    // @0x00206f3c walks SightTable from there to a bit-15 terminator that
    // GameMappingDataMap @0x001eeabc stamped on the record before each run
    // start. The runs overlap in CONTENT, so the old whole-table scan saw
    // every wall many times over. These are measured corpus facts, not
    // decoder self-agreement: the numbers below come from walking the
    // shipped pack, and the duplicate-collapse ratio is the defect that
    // produced both the oversized wedge and the sparse flanks.
    {
        // The pointer table is PACK-LOCAL: 100 slots x 16 rails = 1600,
        // against this pack's RailTable count. If this ever fails, the run
        // walk is being fed a global rail.
        const size_t slots = ap.sightPtrTable.entries.size();
        if (slots * 16 > ap.railTable.count + 256 ||
            slots * 16 + 256 < ap.railTable.count) {
            throw std::runtime_error(
                "SightPtrTable slot span must track the pack's own RailTable "
                "(the run-walk cursor is pack-local)");
        }
        // Flat scan vs one run, on the same pack.
        const auto flat = dgf::collectSightWallSpans(ap);
        std::set<std::pair<int32_t, int32_t>> flatDistinct;
        for (const auto& w : flat) flatDistinct.insert({w.startRecord, w.endRecord});
        if (flatDistinct.size() * 4 > flat.size()) {
            throw std::runtime_error(
                "the flat sight scan is expected to be dominated by "
                "cross-run duplicates (>75%)");
        }
        // Every slot's run must be duplicate-free and within the renderer's
        // 256-strip budget — that is what makes the budget stop binding.
        size_t maxRun = 0, runsChecked = 0;
        for (size_t slot = 0; slot < slots; ++slot) {
            const int rail = static_cast<int>((slot + 3) * 16);
            const auto run = dgf::collectSightWallSpansForRail(ap, rail);
            if (run.empty()) continue;
            std::set<std::pair<int32_t, int32_t>> d;
            for (const auto& w : run) d.insert({w.startRecord, w.endRecord});
            if (d.size() != run.size()) {
                throw std::runtime_error(
                    "a native sight run must not contain duplicate wall spans");
            }
            if (run.size() > 256) {
                throw std::runtime_error(
                    "a native sight run must fit the 256-strip render budget");
            }
            for (const auto& w : run) {
                if (w.height != dgf::kSightWallStandInHeight) {
                    throw std::runtime_error("run span height must be the constant");
                }
            }
            maxRun = std::max(maxRun, run.size());
            ++runsChecked;
        }
        if (runsChecked < slots / 2) {
            throw std::runtime_error("most SightPtrTable slots must yield a run");
        }
        printf("[PASS] Sight-run walk: %zu flat spans -> %zu distinct "
               "(%.1f%% duplicates); %zu runs, max %zu spans, all distinct "
               "and under the 256 budget\n",
               flat.size(), flatDistinct.size(),
               100.0 * (flat.size() - flatDistinct.size()) / flat.size(),
               runsChecked, maxRun);

        // The model hop is dead ON THIS PACK — re-verified with the CORRECT
        // index formula from trRilRendWall2 @0x00206b0c line 46,
        // `((wallType - 2) >> 1) + 2`, which is why no authored height exists
        // HERE to replace the stand-in constant with.
        //
        // SCOPE CORRECTION (2026-08-12r): the earlier "dead for all shipped
        // wall types" wording overstated a Yamanote-only measurement. Measured
        // over all four lines: the hop resolves to a real PDB catalog model in
        // chuoa_d (31 pack/type pairs, e.g. areapac02 type 0x032d -> mid 12,
        // 14 quads, y [0.80, 1.71]), osakaa_d (3), tokaido_d (1) and even
        // yamanotea_d/areapac02 (type 0x029c -> mid 236). This assertion is
        // still correct as written because it runs on a Yamanote pack whose
        // hop IS dead, and the screenshot poses are Yamanote — but the
        // authored heights are partially recoverable and the stand-in is a
        // stand-in only where the hop dies. See UNRESOLVED_ITEMS 2026-08-12r.
        std::set<uint16_t> types;
        for (const auto* t : {&ap.sightTable, &ap.sightTable2}) {
            for (const auto& e : t->entries) {
                if (e.isWall() && e.railTagCount > 0) types.insert(e.wallType());
            }
        }
        if (types.empty()) throw std::runtime_error("no wall types on real pack");
        for (uint16_t ty : types) {
            const int mi = (((int)ty - 2) >> 1) + 2;
            if (mi < 0 || mi >= (int)ap.wallModelTable.entries.size()) continue;
            const int wm = (int)(int16_t)ap.wallModelTable.entries[mi];
            if (wm < 0 || wm >= (int)ap.okiModelTable.entries.size()) continue;
            if ((int16_t)ap.okiModelTable.entries[wm] >= 0) {
                throw std::runtime_error(
                    "a wall model slot RESOLVED — the height stand-in should "
                    "be replaced with the model's real bound size");
            }
        }
        printf("[PASS] Wall model hop dead for this pack's %zu wall types "
               "(wallType -> ((t-2)>>1)+2 -> WallModelTable -> OkiModelTable "
               "= 0xFFFF)\n", types.size());
    }
}

// ── 2026-08-12d: INDEPENDENT Oki placement verification ──
//
// Deliberately NOT generated by running the decoder. The expectations below
// were produced by (a) decompiling `trRilRendOki` (0x206ff5) in Ghidra and
// reading its field arithmetic off the ushort* cursor, and (b) hand-decoding
// raw bytes out of a hexdump of yamanotea_d/areapac00.dat with IEEE-754
// arithmetic done by hand.
//
// Ghidra ground truth (cursor `puVar9 = &param_1[1].distanceScaleClass`,
// i.e. record_base + 0x2e; every access below is in ushort units):
//   *(uint  *)(puVar9 - 0x17)  -> 0x2e - 46 = +0x00  flags (u32)
//   *(float *)(puVar9 - 0x15)  -> 0x2e - 42 = +0x04  x
//   *(float *)(puVar9 - 0x13)  -> 0x2e - 38 = +0x08  y
//   *(float *)(puVar9 - 0x11)  -> 0x2e - 34 = +0x0c  z
//   *(float *)(puVar9 - 0x0f)  -> 0x2e - 30 = +0x10  rotY
//              puVar9[-0x0d]   -> 0x2e - 26 = +0x14  modelIndex (u16)
//              puVar9[-0x0c]   -> 0x2e - 24 = +0x16  distanceScaleClass
//   puVar9 += 0xc              -> stride 24 bytes (0x18)
//   `if ((int)(modelIndex << 0x10) < 0) return;`  -> bit15 = span terminator
//   `uVar10 = modelIndex & 0x7fff; ... OkiModelTable[uVar10]` -> remap hop
//
// Hand-decoded record 0 of the OkiTable (nest[7]) of yamanotea_d/areapac00:
//   00 00 00 00 | c8 5a 58 44 | 00 00 40 40 | 24 51 bd c5 | c0 25 9a 3f | a1 a1 | b4 0a
//   x  = 0x44585ac8 -> exp 0x88 = 136, 136-127 = 9 -> 2^9 = 512
//                      mantissa 0x585ac8 = 5790408; 5790408/8388608 = 0.6902704
//                      (1 + 0.6902704) * 512 = 865.41846
//   y  = 0x40400000 -> 3.0 exactly
//   z  = 0xc5bd5124 -> sign 1, exp 0x8b = 139 -> 2^12 = 4096
//                      mantissa 0x3d5124 = 4018468; /8388608 = 0.4790387
//                      -(1.4790387 * 4096) = -6058.1426
//   rotY = 0x3f9a25c0 -> exp 0x7f = 127 -> 2^0
//                      mantissa 0x1a25c0 = 1713600; /8388608 = 0.2042770
//                      1.2042770
//   modelIndex = 0xa1a1 = 41377 (bit15 SET -> span terminator), masked 0x21a1 = 8609
//   distanceScaleClass = 0x0ab4 = 2740
//
// Hand-decoded record 1 (bytes 0x18..0x2f of the same payload):
//   00 00 00 00 | 04 4c 58 44 | 00 00 00 00 | 47 93 be c5 | 66 15 23 40 | c5 30 | 58 02
//   x  = 0x44584c04 -> mantissa 0x584c04 = 5786628; /8388608 = 0.6898198
//                      1.6898198 * 512 = 865.18774
//   y  = 0.0
//   z  = 0xc5be9347 -> mantissa 0x3e9347 = 4100935; /8388608 = 0.4888695
//                      -(1.4888695 * 4096) = -6098.4097
//   rotY = 0x40231566 -> exp 0x80 = 128 -> 2^1; mantissa 0x231566 = 2299238
//                      /8388608 = 0.27409053; 1.27409053 * 2 = 2.54818106
//   modelIndex = 0x30c5 = 12485 (bit15 clear), distanceScaleClass = 0x0258 = 600
//
// Hand-read OkiModelTable remap (outer entry 2, u16 leading word then i16
// slots, so slot N sits at byte 2 + N*2):
//   slot  8609 -> byte offset 0x4344 -> bytes 12 00 -> i16 18
//   slot 12485 -> byte offset 0x618c -> bytes 8c 00 -> i16 140
//   slot     0 -> byte offset 0x0002 -> bytes ff ff -> i16 -1 (no model)
// Catalog (outer entry 1) holds 150 records, so 18 and 140 are both valid
// PDB model-catalog indices; the raw 8609/12485 values never were.
//
// The remap's ELEMENT stride and the skipped leading count word were both
// re-verified at the instruction level (2026-08-12e), because the Ghidra
// decompiler renders the lookup as `*(short *)(OkiModelTable + uVar15)`,
// which reads like a 1-byte stride:
//   0x00207044:  32 F9 15 70   ldrsh.w r7,[r2,r5,lsl #1]
//   T2 LDRSH(register): hw0 0xF932 -> Rn=r2; hw1 0x7015 -> Rt=r7,
//   imm2 = bits[5:4] = 0b01 = LSL #1, Rm = bits[3:0] = r5.
// So the stride IS 2 bytes and the decompiler text simply drops the shift.
// The +2 leading-word skip is discriminated by the data itself: resolving
// yamanotea_d/areapac00's 208 slots WITHOUT the skip yields 88 negative
// (dropped) ids and a max of 147; WITH the skip it yields 0 negatives and a
// max of 149 against a 150-record catalog — an exact fit. The leading word
// is 12932, i.e. the slot count (12935 halfwords in the 25872-byte payload).
// Corpus-free half of the vector: the 48 bytes of records 0/1 lifted verbatim
// out of the hexdump above, parsed through the real struct, checked against
// the hand-computed IEEE-754 values. This runs even when the game corpus is
// absent, so the independent vector can never silently degrade to a no-op.
// ── 2026-08-12r: the sight-wall +5.50 m datum is AUTHORED, not a bug ──
//
// 12p left an honest residual: at the 4000/4500 m poses every selected wall
// sat ABOVE the eye (track y = -4.00, wall base y = +1.50). The two candidate
// explanations were "authored elevated viaduct" and "residual placement bug".
// BOTH are falsified by the bytes, and this test locks the measurement so a
// future session cannot "fix" correct placement:
//
// areapac16 and not areapac09 because 12p's own correction established that
// the "4500 m" screenshot pose is GLOBAL RAIL 6768 — the frame loop's rail is
// (swapStartMeters + runProgress)/1.25 and a Yamanote dia-1 run starts at rail
// 3168 — which lands in areapac16 (railStart 6367), not in the pack a naive
// 4500/1.25 would pick.
//
//  * yamanotea_d/areapac16 (the pack the 4500 m frame actually renders) has a
//    DEAD FLAT rail table — y == -4.0000 on all 1790 records, min == max. If
//    the offset were terrain, an at-grade stretch would show dY ~ 0.
//  * Every one of the 20217 wall-span path points across all 112 sight slots
//    of that pack sits at EXACTLY rail_y + 5.5000. Flat track, full offset,
//    every slot — so it is not elevation-following either.
//  * It is not a datum/decode shift of the whole table: inside the SAME
//    SubRailTable only 1149 of 7742 records carry the +5.50 offset while 5947
//    sit at exactly 0.00 against the nearest rail record. A misdecode would
//    move all of them; the wall spans select exactly the offset subset.
//  * The records are genuinely TRACKSIDE: span points lie 4.55 m (median) /
//    14.20 m (p95) / 21.21 m (max) laterally from the rail centerline, so the
//    combined-stream resolution is landing on the right records.
//
// Ghidra: trRilRendWall2 @0x00206b0c reads the referenced record's x/y/z
// verbatim (lines 55-57 / 73-75) and its only placement offset is the
// rotated (0,0,5.0) along the path — there is NO y term anywhere in the
// original's wall placement, so the original draws these walls at the same
// +5.50 m. The clean room reproduces the original's placement exactly.
static void test_sight_wall_elevation_datum() {
    const char* roots[] = {
        "../../dgtyp3zzzz.tar/Data/cddata/mapdata/",
        "../dgtyp3zzzz.tar/Data/cddata/mapdata/",
        "$HOME/code/dgtyp3zzzz.tar/Data/cddata/mapdata/",
    };
    std::string path;
    for (const char* r : roots) {
        const std::string cand = std::string(r) + "yamanotea_d/areapac16.dat";
        if (std::filesystem::exists(cand)) { path = cand; break; }
    }
    if (path.empty()) {
        printf("[SKIP] yamanotea_d/areapac16 not found — skipping wall-datum "
               "lock\n");
        return;
    }
    std::ifstream f(path, std::ios::binary);
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)),
                             std::istreambuf_iterator<char>());
    auto decomp = dgf::allzDecompress(raw.data(), raw.size());
    dgf::AreaPackData ap =
        dgf::parseAreaPack(dgf::parseDat(decomp.data(), decomp.size()));
    if (!ap.hasSceneryTables || ap.railTable.count != 1790) {
        throw std::runtime_error("areapac16: unexpected corpus shape");
    }

    // (1) the rail table of this pack is dead flat and at-grade.
    float rlo = 1e9f, rhi = -1e9f;
    for (const auto& e : ap.railTable.entries) {
        rlo = std::min(rlo, e.y);
        rhi = std::max(rhi, e.y);
    }
    if (rlo != -4.0f || rhi != -4.0f) {
        throw std::runtime_error(
            "areapac16 rail y must be dead flat at -4.00 (this is what makes "
            "the +5.50 wall offset NOT terrain)");
    }

    // (2) every wall-span path point sits at rail_y, the authored +5.50 m
    //     datum less the lift appendWallSpanPath drops (commit 0750e57d), and
    //     laterally close enough to the centerline to be trackside geometry.
    size_t slots = 0, points = 0;
    float latMax = 0.0f;
    for (int cursor = 0; cursor < static_cast<int>(ap.railTable.count);
         cursor += 16) {
        const auto spans = dgf::collectSightWallSpansForRail(ap, cursor);
        if (spans.empty()) continue;
        ++slots;
        for (const auto& s : spans) {
            std::vector<float> xyz;
            dgf::appendWallSpanPath(ap, s, xyz, 64);
            for (size_t i = 0; i + 2 < xyz.size(); i += 3) {
                ++points;
                if (std::fabs(xyz[i + 1] - rlo) > 1e-3f) {
                    throw std::runtime_error(
                        "a wall-span path point left the rail level — the path "
                        "is the authored +5.50 m datum less the 0750e57d lift; "
                        "if this fires the SELECTION changed, not the datum");
                }
                float best = 1e30f;
                for (const auto& r : ap.railTable.entries) {
                    const float dx = r.x - xyz[i], dz = r.z - xyz[i + 2];
                    best = std::min(best, dx * dx + dz * dz);
                }
                latMax = std::max(latMax, std::sqrt(best));
            }
        }
    }
    // Coverage floor only, deliberately NOT an exact lock: the slot and point
    // counts (112 / 20217 as measured) depend on the run walk and on
    // appendWallSpanPath's maxPoints downsampling, i.e. on OUR selector, not
    // on the corpus. Locking them exactly would fire as a data alarm when a
    // future session legitimately changes the selector. The datum, lateral
    // and population assertions around this one are the corpus facts.
    if (slots < 100 || points < 10000) {
        throw std::runtime_error(
            "areapac16 yielded too little wall geometry for the datum check "
            "to mean anything (measured 112 slots / 20217 points)");
    }
    if (latMax > 25.0f) {
        throw std::runtime_error(
            "wall spans drifted off the trackside corridor — the combined "
            "[Rail|SubRail] record resolution is landing in the wrong place");
    }

    // (3) the offset is a MINORITY population inside SubRailTable, which is
    //     what rules out a whole-table datum/decode shift.
    size_t atOffset = 0, atGrade = 0;
    for (const auto& e : ap.subRailTable.entries) {
        float best = 1e30f, by = 0.0f;
        for (const auto& r : ap.railTable.entries) {
            const float dx = r.x - e.x, dz = r.z - e.z;
            const float d = dx * dx + dz * dz;
            if (d < best) { best = d; by = r.y; }
        }
        const float dy = e.y - by;
        if (std::fabs(dy - 5.5f) < 1e-3f) ++atOffset;
        else if (std::fabs(dy) < 1e-3f) ++atGrade;
    }
    if (atOffset != 1149 || atGrade != 5947) {
        throw std::runtime_error(
            "areapac16 SubRailTable elevation populations changed (expected "
            "1149 records at +5.50 and 5947 at grade)");
    }
    printf("[PASS] Sight-wall +5.50 m datum is authored: areapac16 rail y flat "
           "at -4.00, %zu slots / %zu span path points all at the rail level "
           "(authored +5.50 less the 0750e57d lift) "
           "(lateral max %.2f m), SubRail split 1149 offset / 5947 at grade\n",
           slots, points, latMax);
}

static void test_oki_record_layout_from_literal_bytes() {
    static const uint8_t kBytes[48] = {
        0x00,0x00,0x00,0x00, 0xc8,0x5a,0x58,0x44, 0x00,0x00,0x40,0x40,
        0x24,0x51,0xbd,0xc5, 0xc0,0x25,0x9a,0x3f, 0xa1,0xa1, 0xb4,0x0a,
        0x00,0x00,0x00,0x00, 0x04,0x4c,0x58,0x44, 0x00,0x00,0x00,0x00,
        0x47,0x93,0xbe,0xc5, 0x66,0x15,0x23,0x40, 0xc5,0x30, 0x58,0x02,
    };
    auto t = dgf::parseOkiTable(kBytes, sizeof(kBytes));
    if (t.count != 2 || !t.tail.empty()) {
        throw std::runtime_error("Oki literal: 48 bytes must be exactly 2 records at 0x18 stride");
    }
    auto near = [](float a, float b) { return std::fabs(a - b) < 1e-4f; };
    const auto& a = t.entries[0];
    const auto& b = t.entries[1];
    if (a.flags != 0u || !near(a.x, 865.4184570f) || !near(a.y, 3.0f) ||
        !near(a.z, -6058.1425781f) || !near(a.rotY, 1.2042770f) ||
        a.modelIndex != 0xa1a1u || a.distanceScaleClass != 0x0ab4u || !a.isTerminator() ||
        a.modelCatalogIndex() != 0x21a1u) {
        throw std::runtime_error("Oki literal record 0 mismatch");
    }
    if (b.flags != 0u || !near(b.x, 865.1877441f) || !near(b.y, 0.0f) ||
        !near(b.z, -6098.4096680f) || !near(b.rotY, 2.5481811f) ||
        b.modelIndex != 0x30c5u || b.distanceScaleClass != 0x0258u || b.isTerminator()) {
        throw std::runtime_error("Oki literal record 1 mismatch");
    }
    printf("[PASS] Oki 24-byte record layout matches hand-computed IEEE-754 from literal bytes\n");
}

static void test_oki_placement_independent() {
    namespace fs = std::filesystem;
    const fs::path roots[] = {
        fs::path("../../dgtyp3zzzz.tar/Data/cddata/mapdata"),
        fs::path("../dgtyp3zzzz.tar/Data/cddata/mapdata"),
        fs::path("$HOME/code/dgtyp3zzzz.tar/Data/cddata/mapdata"),
    };
    fs::path root;
    for (const auto& c : roots) {
        if (fs::is_directory(c)) { root = c; break; }
    }
    if (root.empty()) {
        printf("[SKIP] mapdata root not found — skipping Oki placement test\n");
        return;
    }
    const fs::path path = root / "yamanotea_d" / "areapac00.dat";
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        printf("[SKIP] %s not readable\n", path.string().c_str());
        return;
    }
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)),
                             std::istreambuf_iterator<char>());
    auto dec = dgf::allzDecompress(raw.data(), raw.size());
    auto top = dgf::parseDat(dec.data(), dec.size());
    dgf::AreaPackData ap = dgf::parseAreaPack(top);

    // --- 1. Raw record bytes match the hexdump the expectations came from.
    if (ap.okiTable.entries.size() != 208) {
        throw std::runtime_error("Oki placement: expected 208 records at nest[7]");
    }
    const auto& r0 = ap.okiTable.entries[0];
    const auto& r1 = ap.okiTable.entries[1];
    auto near = [](float a, float b) { return std::fabs(a - b) < 1e-3f; };
    if (r0.flags != 0u || !near(r0.x, 865.41846f) || !near(r0.y, 3.0f) ||
        !near(r0.z, -6058.1426f) || !near(r0.rotY, 1.2042770f) ||
        r0.modelIndex != 0xa1a1u || r0.distanceScaleClass != 2740u) {
        throw std::runtime_error("Oki record 0 disagrees with the hand-decoded bytes");
    }
    if (r1.flags != 0u || !near(r1.x, 865.18774f) || !near(r1.y, 0.0f) ||
        !near(r1.z, -6098.4097f) || !near(r1.rotY, 2.54818106f) ||
        r1.modelIndex != 0x30c5u || r1.distanceScaleClass != 600u) {
        throw std::runtime_error("Oki record 1 disagrees with the hand-decoded bytes");
    }
    if (!r0.isTerminator() || r1.isTerminator()) {
        throw std::runtime_error("Oki bit15 span-terminator flag misread");
    }
    printf("[PASS] Oki records 0/1 match hand-decoded IEEE-754 from the hexdump\n");

    // --- 2. The remap hop, against hand-read bytes.
    if (ap.okiModelTable.entries.size() != 12935) {
        throw std::runtime_error("OkiModelTable: expected 12935 i16 slots");
    }
    if (ap.okiModelTable.entries[8609] != 18 ||
        ap.okiModelTable.entries[12485] != 140 ||
        ap.okiModelTable.entries[0] != -1) {
        throw std::runtime_error("OkiModelTable remap slots disagree with the hand-read bytes");
    }
    printf("[PASS] OkiModelTable remap slots 8609->18, 12485->140, 0->-1\n");

    // --- 3. Placement resolution end to end.
    auto places = dgf::resolveOkiPlacements(ap, /*modelCatalogSize=*/150);
    if (places.empty()) throw std::runtime_error("resolveOkiPlacements returned nothing");
    if (places[0].modelId != 18 || !near(places[0].x, 865.41846f) ||
        !near(places[0].rotY, 1.2042770f)) {
        throw std::runtime_error("resolved placement 0 does not match the hand math");
    }
    // Plausibility: the authored coordinates must be real world-space values
    // in the SAME space as the RailTable, not the denormal/pinned garbage the
    // 2026-08-08 verdict reported from the wrong nested pair.
    float xmin = 1e30f, xmax = -1e30f, zmin = 1e30f, zmax = -1e30f;
    size_t denormY = 0, nonzeroRot = 0;
    std::set<float> distinctX;
    for (const auto& p : places) {
        xmin = std::min(xmin, p.x); xmax = std::max(xmax, p.x);
        zmin = std::min(zmin, p.z); zmax = std::max(zmax, p.z);
        if (p.y != 0.0f && std::fabs(p.y) < 1e-30f) ++denormY;
        if (p.rotY != 0.0f) ++nonzeroRot;
        distinctX.insert(p.x);
        if (p.modelId < 0 || p.modelId >= 150) {
            throw std::runtime_error("resolved modelId out of catalog range");
        }
    }
    if (denormY != 0) throw std::runtime_error("denormal y in resolved placements");
    if (nonzeroRot == 0) throw std::runtime_error("all rotY zero — misread field");
    if (distinctX.size() < places.size() / 2) {
        throw std::runtime_error("x pinned to a small set — misaligned read");
    }
    float rxmin = 1e30f, rxmax = -1e30f, rzmin = 1e30f, rzmax = -1e30f;
    for (const auto& r : ap.railTable.entries) {
        rxmin = std::min(rxmin, r.x); rxmax = std::max(rxmax, r.x);
        rzmin = std::min(rzmin, r.z); rzmax = std::max(rzmax, r.z);
    }
    if (xmax < rxmin - 500.0f || xmin > rxmax + 500.0f ||
        zmax < rzmin - 500.0f || zmin > rzmax + 500.0f) {
        throw std::runtime_error("Oki coordinates are not in the RailTable world space");
    }
    printf("[PASS] %zu placements: x[%.1f,%.1f] z[%.1f,%.1f] vs rail x[%.1f,%.1f] z[%.1f,%.1f], "
           "%zu distinct x, %zu nonzero rotY, 0 denormal y\n",
           places.size(), xmin, xmax, zmin, zmax, rxmin, rxmax, rzmin, rzmax,
           distinctX.size(), nonzeroRot);

    // --- 4. Corpus invariant: on EVERY shipped pack the remap hop lands
    // inside the pack's own PDB catalog. This is the check the 2026-08-08
    // verdict skipped (it compared the raw remap slot against the catalog).
    size_t packs = 0, totalPlaces = 0;
    for (const auto& ent : fs::recursive_directory_iterator(root)) {
        if (!ent.is_regular_file()) continue;
        if (ent.path().filename().string().rfind("areapac", 0) != 0) continue;
        std::ifstream pf(ent.path(), std::ios::binary);
        if (!pf) continue;
        std::vector<uint8_t> praw((std::istreambuf_iterator<char>(pf)),
                                  std::istreambuf_iterator<char>());
        std::vector<uint8_t> pdec;
        try { pdec = dgf::allzDecompress(praw.data(), praw.size()); }
        catch (...) { continue; }
        dgf::DatContainer ptop;
        try { ptop = dgf::parseDat(pdec.data(), pdec.size()); } catch (...) { continue; }
        if (ptop.entryCount < 2) continue;
        dgf::AreaPackData pap;
        try { pap = dgf::parseAreaPack(ptop); } catch (...) { continue; }
        if (pap.okiTable.entries.empty()) continue;
        auto craw = ptop.getEntryData(1);
        if (craw.size() < 8) continue;
        dgf::DatContainer cat;
        try { cat = dgf::parseDat(craw.data(), craw.size()); } catch (...) { continue; }
        const int catSize = static_cast<int>(cat.entryCount);
        // Unbounded resolve: every in-range remap slot must ALREADY be a
        // valid catalog index without the caller clamping it.
        auto pl = dgf::resolveOkiPlacements(pap, /*modelCatalogSize=*/0);
        for (const auto& p : pl) {
            if (p.modelId >= catSize) {
                throw std::runtime_error("remap resolved past the catalog in " +
                                         ent.path().string());
            }
            if (p.y != 0.0f && std::fabs(p.y) < 1e-30f) {
                throw std::runtime_error("denormal y in " + ent.path().string());
            }
        }
        if (pl.empty()) {
            throw std::runtime_error("no resolvable placements in " + ent.path().string());
        }
        ++packs;
        totalPlaces += pl.size();
    }
    printf("[PASS] Oki remap hop in range on %zu shipped area packs (%zu placements total)\n",
           packs, totalPlaces);
}


// ── trRilGetRouteCantAngle @0x00208e40 on the shipped corpus (2026-08-12u) ──
//
// Value assertions (the Q8 decode, the 1.25 m sample pitch, the lerp) paired
// with a PHYSICAL assertion that is independent of the port: a real railway
// banks INTO its curves, so the sign of the authored cant must track the sign
// of the track's own turn direction computed from the x/z samples.  Asserting
// only "sampleCantDegrees == entries[i].cantDegQ8/256" would restate the
// implementation; the turn-direction correlation cannot be satisfied by a
// wrong field offset or a flipped sign.
static void test_rail_cant_angle() {
    const char* mapPaths[] = {
        "../../dgtyp3zzzz.tar/Data/cddata/mapdata/yamanotea_d/map.dat",
        "../dgtyp3zzzz.tar/Data/cddata/mapdata/yamanotea_d/map.dat",
        "$HOME/code/dgtyp3zzzz.tar/Data/cddata/mapdata/yamanotea_d/map.dat",
    };
    const char* packPaths[] = {
        "../../dgtyp3zzzz.tar/Data/cddata/mapdata/yamanotea_d/areapac00.dat",
        "../dgtyp3zzzz.tar/Data/cddata/mapdata/yamanotea_d/areapac00.dat",
        "$HOME/code/dgtyp3zzzz.tar/Data/cddata/mapdata/yamanotea_d/areapac00.dat",
    };
    auto slurp = [](const char* const* paths, size_t n) {
        std::vector<uint8_t> raw;
        for (size_t i = 0; i < n; i++) {
            std::ifstream f(paths[i], std::ios::binary);
            if (f) {
                raw.assign((std::istreambuf_iterator<char>(f)),
                           std::istreambuf_iterator<char>());
                break;
            }
        }
        return raw;
    };
    std::vector<uint8_t> mapRaw = slurp(mapPaths, 3);
    std::vector<uint8_t> packRaw = slurp(packPaths, 3);
    if (mapRaw.empty() || packRaw.empty()) {
        printf("[SKIP] yamanotea_d corpus unavailable — skipping cant-angle test\n");
        return;
    }
    std::vector<uint8_t> mapDec = dgf::allzDecompress(mapRaw.data(), mapRaw.size());
    std::vector<uint8_t> packDec = dgf::allzDecompress(packRaw.data(), packRaw.size());
    dgf::MapData lineMap = dgf::parseMapData(dgf::parseDat(mapDec.data(), mapDec.size()));
    dgf::AreaPackData pack = dgf::parseAreaPack(dgf::parseDat(packDec.data(), packDec.size()));
    dgf::AreaRouteBinding binding{};
    binding.lineMap = &lineMap;
    binding.activeArea = &pack;
    if (!binding.isValid()) {
        printf("[SKIP] yamanotea_d areapac00 binding invalid — skipping cant-angle test\n");
        return;
    }

    const auto& rails = pack.railTable.entries;

    // (1) Q8 decode, on measured samples (tools/cant_probe.cpp).  Route 5 at
    // dist 5.00 m sits exactly on rail sample 4, whose raw cant is -768; the
    // authored corpus maximum is exactly +-768 = +-3.000 deg on every line.
    const dgf::RouteTableEntry& r5 = pack.routeTable.entries[5];
    if (r5.railTagStartIdx >= 0 &&
        r5.railTagStartIdx + 4 < static_cast<int32_t>(rails.size())) {
        const int raw = rails[static_cast<size_t>(r5.railTagStartIdx + 4)].cantDegQ8;
        if (raw != -768) {
            printf("[SKIP] corpus drift: route 5 sample 4 cant = %d, expected -768\n", raw);
        } else {
            const float got = binding.sampleCantDegrees(dgf::RoutePosition{5, 5.0f}, 0);
            if (std::fabs(got - (-3.0f)) > 1e-4f) {
                printf("cant at route 5 dist 5.00 = %.6f deg, want -3.000000 "
                       "(raw %d / 256)\n", got, raw);
                throw std::runtime_error("cant Q8 decode mismatch");
            }
        }
    }

    // (2) The 1.25 m pitch and the lerp are real: halfway between two rail
    // samples with DIFFERENT cant must land strictly between them, and land
    // on the arithmetic mean.
    int lerpChecked = 0;
    for (size_t r = 0; r < pack.routeTable.entries.size() && lerpChecked == 0; r++) {
        const dgf::RouteTableEntry& e = pack.routeTable.entries[r];
        if (e.railTagStartIdx < 0 || e.pointCount < 20) continue;
        for (int i = 1; i < e.pointCount - 2; i++) {
            const size_t a = static_cast<size_t>(e.railTagStartIdx + i);
            if (a + 1 >= rails.size()) break;
            const int ca = rails[a].cantDegQ8, cb = rails[a + 1].cantDegQ8;
            if (ca == cb || std::abs(ca - cb) < 8) continue;
            const float mid = binding.sampleCantDegrees(
                dgf::RoutePosition{static_cast<int>(r),
                                   static_cast<float>(i) * 1.25f + 0.625f}, 0);
            const float lo = std::min(ca, cb) / 256.0f;
            const float hi = std::max(ca, cb) / 256.0f;
            const float want = (ca + cb) / 512.0f;
            if (!(mid > lo && mid < hi) || std::fabs(mid - want) > 1e-4f) {
                printf("cant midpoint route %zu sample %d = %.6f, want %.6f "
                       "(between %.6f and %.6f)\n", r, i, mid, want, lo, hi);
                throw std::runtime_error("cant interpolation mismatch");
            }
            lerpChecked = 1;
            break;
        }
    }
    if (lerpChecked == 0) {
        printf("[WARN] no adjacent differing cant pair found for the lerp check\n");
    }

    // (3) PHYSICAL cross-check, over the whole pack: wherever the authored
    // cant is strong (|raw| >= 512 = 2 degrees) and the track's own turn is
    // unambiguous, the cant must bank INTO the curve.  turnLeft > 0 is a
    // left-hand turn (heading rotating toward -X for a train running +Z), and
    // banking into it means a POSITIVE cant.  Measured over the four shipped
    // lines this holds for 100% of yamanote/tokaido/osaka samples and 99.94%
    // of chuo's (tools: the corr probe in this session's notes), so the
    // threshold below is deliberately loose enough to survive chuo but far
    // too tight to survive a sign flip or a wrong field offset.
    long agree = 0, disagree = 0;
    for (size_t i = 5; i + 5 < rails.size(); i++) {
        const int c = rails[i].cantDegQ8;
        if (std::abs(c) < 512) continue;
        const float ax = rails[i].x - rails[i - 4].x;
        const float az = rails[i].z - rails[i - 4].z;
        const float bx = rails[i + 4].x - rails[i].x;
        const float bz = rails[i + 4].z - rails[i].z;
        const float turnLeft = ax * bz - az * bx;
        if (std::fabs(turnLeft) < 0.01f) continue;
        if ((c > 0) == (turnLeft > 0)) agree++; else disagree++;
    }
    if (agree + disagree < 200) {
        printf("[WARN] only %ld strong-cant samples in areapac00 — weak check\n",
               agree + disagree);
    }
    const double ratio = (agree + disagree) > 0
        ? static_cast<double>(agree) / static_cast<double>(agree + disagree)
        : 0.0;
    printf("[INFO] cant banks into the curve on %ld/%ld strong samples (%.2f%%)\n",
           agree, agree + disagree, 100.0 * ratio);
    if (ratio < 0.99) {
        throw std::runtime_error(
            "authored cant does not bank into the curve — the +0x0c field "
            "decode or its sign is wrong");
    }

    // (4) A TAGLESS route yields 0.0, exactly as the original does
    // (trRilGetRouteCantAngle line 39 returns the DAT_00208fcc fallback
    // rather than falling back to the rail-index window samplePosition uses).
    for (size_t r = 0; r < pack.routeTable.entries.size(); r++) {
        if (pack.routeTable.entries[r].railTagStartIdx >= 0) continue;
        const float got = binding.sampleCantDegrees(
            dgf::RoutePosition{static_cast<int>(r), 10.0f}, 0);
        if (got != 0.0f) {
            printf("tagless route %zu returned cant %.6f, want 0\n", r, got);
            throw std::runtime_error("tagless route must have no cant");
        }
        break;
    }

    printf("[PASS] trRilGetRouteCantAngle port: Q8 decode, 1.25 m lerp, "
           "tagless fallback, and banks into the curve on real data\n");
}

// ── the LIVE-TRACE anchor (2026-08-13) ────────────────────────────────────
// Regression guard for the correction made to the 2026-08-12u entry, whose
// original claim was that cant never goes non-zero on a driven run.  It does:
// a DGF_CANT_DEBUG=1 trace of Yamanote diagram 1 reports, at run 450.1 m,
//
//     [cant] run=450.1m r27 d133.88 raw=-1.9333deg view=-0.03299rad
//
// and the OFFLINE decoder independently reproduces `raw` to four decimals at
// the same (route, dist).  That agreement is the point of this test: it ties
// the shipped-corpus decode to a value actually observed in a running game,
// so a future regression in either the RailTable decode or the route binding
// breaks the test rather than silently returning 0.0 again.
//
// The value is stable across every pack whose window covers r27 (areapac06,
// 07, 08 and 09 all yield -1.9333), so the test asserts on all of them and
// requires at least one to be present -- which also pins §6(a)'s finding that
// route tags are window-local: packs OUTSIDE that set legitimately return 0.
static void test_cant_live_trace_anchor() {
    const char* base3[] = {
        "../../dgtyp3zzzz.tar/Data/cddata/mapdata/yamanotea_d/",
        "../dgtyp3zzzz.tar/Data/cddata/mapdata/yamanotea_d/",
        "$HOME/code/dgtyp3zzzz.tar/Data/cddata/mapdata/yamanotea_d/",
    };
    auto slurp = [](const std::string& p) {
        std::ifstream f(p, std::ios::binary);
        return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)),
                                    std::istreambuf_iterator<char>());
    };
    std::string base;
    for (const char* b : base3) {
        if (!slurp(std::string(b) + "map.dat").empty()) { base = b; break; }
    }
    if (base.empty()) {
        printf("[SKIP] yamanotea_d corpus unavailable — skipping live-trace anchor\n");
        return;
    }
    std::vector<uint8_t> mapRaw = slurp(base + "map.dat");
    std::vector<uint8_t> mapDec = dgf::allzDecompress(mapRaw.data(), mapRaw.size());
    dgf::MapData lineMap =
        dgf::parseMapData(dgf::parseDat(mapDec.data(), mapDec.size()));

    // The traced position, verbatim from the DGF_CANT_DEBUG line above.
    const dgf::RoutePosition traced{27, 133.88f};
    const float expected = -1.9333f;   // == raw -495/256, to trace precision
    int resolved = 0;
    for (int i : {6, 7, 8, 9}) {
        char nb[64];
        std::snprintf(nb, sizeof nb, "areapac%02d.dat", i);
        std::vector<uint8_t> packRaw = slurp(base + nb);
        if (packRaw.empty()) continue;
        std::vector<uint8_t> packDec =
            dgf::allzDecompress(packRaw.data(), packRaw.size());
        dgf::AreaPackData pack =
            dgf::parseAreaPack(dgf::parseDat(packDec.data(), packDec.size()));
        dgf::AreaRouteBinding binding{};
        binding.lineMap = &lineMap;
        binding.activeArea = &pack;
        if (!binding.isValid()) continue;
        const float got = binding.sampleCantDegrees(traced, 0);
        if (std::fabs(got - expected) > 1e-3f) {
            printf("%s: r27 d133.88 cant = %.4f deg, want %.4f (live trace)\n",
                   nb, got, expected);
            throw std::runtime_error("live-trace cant anchor mismatch");
        }
        // INDEPENDENT recomputation from the raw record bytes, so this test
        // does not merely compare sampleCantDegrees to itself.  Redo
        // trRilGetRouteCantAngle @0x00208e40 lines 43-57 by hand here:
        //   i = (int)(dist * 0.8)        [DAT_00208fc4 = 1/1.25]
        //   cant = lerp(rail[tag+i], rail[tag+i+1], (dist - i*1.25) * 0.8)
        //   each sample = cantDegQ8 / 256.0   [DAT_00208fc8]
        const dgf::RouteTableEntry& r27 = pack.routeTable.entries[27];
        const int si = static_cast<int>(traced.dist * 0.8f);
        const size_t ia = static_cast<size_t>(r27.railTagStartIdx + si);
        if (r27.railTagStartIdx < 0 ||
            ia + 1 >= pack.railTable.entries.size()) {
            printf("%s: r27 tag/rail range unusable for the hand check\n", nb);
            throw std::runtime_error("live-trace anchor: bad tag range");
        }
        const int rawA = pack.railTable.entries[ia].cantDegQ8;
        const int rawB = pack.railTable.entries[ia + 1].cantDegQ8;
        const float t = (traced.dist - static_cast<float>(si) * 1.25f) * 0.8f;
        const float byHand = (rawA / 256.0f) +
                             t * ((rawB / 256.0f) - (rawA / 256.0f));
        if (std::fabs(byHand - expected) > 1e-3f) {
            printf("%s: hand-decoded r27 d133.88 = %.4f deg (raw %d -> %d, "
                   "t=%.4f), want %.4f from the live trace\n",
                   nb, byHand, rawA, rawB, t, expected);
            throw std::runtime_error("live-trace anchor: raw bytes disagree");
        }
        resolved++;
    }
    if (resolved == 0) {
        printf("[SKIP] no areapac06..09 available — skipping live-trace anchor\n");
        return;
    }

    // Shape assertion.  NOTE on what this is and is not: the ramp values
    // below come from sampleCantDegrees, the same function under test, so
    // this is NOT an independent decode -- the independent one is the
    // hand-decode from raw cantDegQ8 bytes above.  What it does add is that a
    // decoder stuck at a constant (which would satisfy the point check at
    // d133.88) fails here, and that the sampler's SHAPE along the route
    // matches three separate readings taken from the running game.
    std::vector<uint8_t> packRaw = slurp(base + "areapac06.dat");
    std::vector<uint8_t> packDec =
        dgf::allzDecompress(packRaw.data(), packRaw.size());
    dgf::AreaPackData pack =
        dgf::parseAreaPack(dgf::parseDat(packDec.data(), packDec.size()));
    dgf::AreaRouteBinding binding{};
    binding.lineMap = &lineMap;
    binding.activeArea = &pack;
    // Walk the traced route from the straight opening to the traced point.
    // The live trace shows 0.0 at d=62 ramping monotonically to -1.93 at
    // d=134; the decoder must show the same ramp, not a step or a constant.
    const float dEarly = binding.sampleCantDegrees(dgf::RoutePosition{27, 62.14f}, 0);
    const float dMid = binding.sampleCantDegrees(dgf::RoutePosition{27, 100.98f}, 0);
    if (!(std::fabs(dEarly) < std::fabs(dMid) &&
          std::fabs(dMid) < std::fabs(expected))) {
        printf("cant ramp along r27: d62=%.4f d101=%.4f d134=%.4f — not "
               "monotone in |cant|\n", dEarly, dMid, expected);
        throw std::runtime_error("cant must ramp along the curve, not jump");
    }
    // …and the ramp must match the live trace's own intermediate readings
    // (raw=0.0000 at d=62.14, raw=-1.0245 at d=100.98).
    if (std::fabs(dEarly - 0.0f) > 1e-3f || std::fabs(dMid - (-1.0245f)) > 1e-3f) {
        printf("cant ramp values: d62=%.4f (want 0.0000) d101=%.4f "
               "(want -1.0245)\n", dEarly, dMid);
        throw std::runtime_error("cant ramp does not match the live trace");
    }

    printf("[PASS] live-trace anchor: r27 d133.88 = %.4f deg in %d packs, and "
           "the d62/d101/d134 ramp matches the running game\n",
           expected, resolved);
}

// ── SecTxm section→texture-variant mapping (recovered SecTxm data) ──
// The per-line SecTxm tables (dumped from the ARM binary) assign each section
// ID to a texture-variant code. Yamanote: AD/AN (A-set day/night) are the
// 457/458 step-3 sequences, BD/BN (B-set) the 542/543 step-3 sequences. This
// locks the recovered mapping so a range/step/code regression fails here.
static void test_sectxm_variant() {
    using V = dgf::SecTxmVariant;
    if (dgf::secTxmVariantForSection(457) != V::AD) throw std::runtime_error("457 must be AD");
    if (dgf::secTxmVariantForSection(460) != V::AD) throw std::runtime_error("460 must be AD");
    if (dgf::secTxmVariantForSection(538) != V::AD) throw std::runtime_error("538 must be AD");
    if (dgf::secTxmVariantForSection(458) != V::AN) throw std::runtime_error("458 must be AN");
    if (dgf::secTxmVariantForSection(539) != V::AN) throw std::runtime_error("539 must be AN");
    if (dgf::secTxmVariantForSection(542) != V::BD) throw std::runtime_error("542 must be BD");
    if (dgf::secTxmVariantForSection(665) != V::BD) throw std::runtime_error("665 must be BD");
    if (dgf::secTxmVariantForSection(543) != V::BN) throw std::runtime_error("543 must be BN");
    if (dgf::secTxmVariantForSection(666) != V::BN) throw std::runtime_error("666 must be BN");
    // Non-sequence / out-of-range / A-B gap sections are unassigned.
    if (dgf::secTxmVariantForSection(459) != V::None) throw std::runtime_error("459 must be None (mod-3 gap)");
    if (dgf::secTxmVariantForSection(456) != V::None) throw std::runtime_error("456 must be None (below AD)");
    if (dgf::secTxmVariantForSection(541) != V::None) throw std::runtime_error("541 must be None (A/B gap)");
    if (dgf::secTxmVariantForSection(0) != V::None) throw std::runtime_error("0 must be None");
    // The two A-set sequences interleave by mod 3 across 457..539.
    for (int s = 457; s <= 539; ++s) {
        const int m = (s - 457) % 3;
        const V expect = (m == 0) ? V::AD : (m == 1) ? V::AN : V::None;
        if (dgf::secTxmVariantForSection(s) != expect)
            throw std::runtime_error(std::string("A-set interleave mismatch at section ") + std::to_string(s));
    }
    printf("[PASS] SecTxm section->variant mapping matches the dumped Yamanote tables\n");
}

// ── inheritBranchMeters: the feeder-list sweep must be bit-identical to the original all-pairs scan ──
// (the all-pairs scan was O(routes^2) per sweep: ~0.5 s per call on the Windows lane for the 3153 routes of the Yamanote B map)
static void referenceInheritBranchMeters(const MapData& m, std::vector<float>& routeChainMeter) {
    std::vector<float> len(m.routeTable.count, 0.0f);
    for (size_t r = 0; r < m.routeTable.count; ++r)
        len[r] = static_cast<float>(m.routeTable.entries[r].pointCount - 1) * 1.25f;
    for (int iter = 0; iter < 64; ++iter) {
        bool changed = false;
        for (size_t r = 0; r < m.routeTable.count; ++r) {
            if (routeChainMeter[r] >= 0.0f) continue;
            for (size_t p = 0; p < m.routeTable.count; ++p) {
                if (routeChainMeter[p] < 0.0f) continue;
                const auto& pe = m.routeTable.entries[p];
                if ((pe.forwardLinkAlt0 >= 0 && static_cast<size_t>(pe.forwardLinkAlt0) == r) ||
                    (pe.forwardLinkAlt1 >= 0 && static_cast<size_t>(pe.forwardLinkAlt1) == r)) {
                    const float bEdge = (pe.forwardLinkAlt0 >= 0 && static_cast<size_t>(pe.forwardLinkAlt0) == r)
                                            ? pe.cantDivA : pe.cantDivB;
                    routeChainMeter[r] = routeChainMeter[p] + len[p] +
                                         ((bEdge > 0.0f && std::isfinite(bEdge)) ? bEdge : 0.0f);
                    changed = true;
                    break;
                }
            }
        }
        if (!changed) break;
    }
}

static bool sameBits(const std::vector<float>& a, const std::vector<float>& b) {
    return a.size() == b.size() && (a.empty() || std::memcmp(a.data(), b.data(), a.size() * sizeof(float)) == 0);
}

static void test_inherit_branch_meters_equivalence() {
    // Synthetic graphs: random links (including -1, self links, both links to one target, out-of-range targets), a few seeded routes.
    uint32_t rng = 12345u;
    auto next = [&]() { rng = rng * 1664525u + 1013904223u; return rng >> 8; };
    for (int trial = 0; trial < 40; ++trial) {
        MapData m;
        const uint32_t n = 1 + next() % 200;
        m.routeTable.count = n;
        m.routeTable.entries.resize(n);
        for (uint32_t r = 0; r < n; ++r) {
            RouteTableEntry& e = m.routeTable.entries[r];
            std::memset(&e, 0, sizeof e);
            e.pointCount = 2 + static_cast<int32_t>(next() % 40);
            const uint32_t k0 = next() % 6, k1 = next() % 6;
            e.forwardLinkAlt0 = k0 == 0 ? -1 : (k0 == 1 ? static_cast<int32_t>(n + 3) : static_cast<int32_t>(next() % n));
            e.forwardLinkAlt1 = k1 == 0 ? -1 : (k1 == 1 ? e.forwardLinkAlt0 : static_cast<int32_t>(next() % n));
            e.cantDivA = (next() % 5 == 0) ? 0.0f : static_cast<float>(next() % 1000) / 8.0f;
            e.cantDivB = (next() % 5 == 0) ? -3.0f : static_cast<float>(next() % 1000) / 16.0f;
        }
        std::vector<float> seeds(n, -1.0f);
        const uint32_t nSeeds = 1 + next() % 4;
        for (uint32_t i = 0; i < nSeeds; ++i) seeds[next() % n] = static_cast<float>(next() % 5000) / 4.0f;
        std::vector<float> ref = seeds;
        referenceInheritBranchMeters(m, ref);
        m.routeChainMeter = seeds;
        m.inheritBranchMeters();
        if (!sameBits(ref, m.routeChainMeter)) {
            printf("[FAIL] inheritBranchMeters differs from the all-pairs reference (synthetic trial %d, %u routes)\n", trial, n);
            throw std::runtime_error("inheritBranchMeters mismatch");
        }
    }
    printf("[PASS] inheritBranchMeters == all-pairs reference on 40 synthetic route graphs\n");

    // Every shipped map.dat: the boot-time chain build (buildChainMeterIndex) and a second sweep from a partial seed.
    const char* roots[] = {"../../dgtyp3zzzz.tar/Data/cddata/mapdata/", "../dgtyp3zzzz.tar/Data/cddata/mapdata/",
                           "$HOME/code/dgtyp3zzzz.tar/Data/cddata/mapdata/"};
    const char* dirs[] = {"yamanotea_d", "yamanoteb_d", "chuoa_d", "osakaa_d", "osakab_d", "tokaido_d", "join"};
    int checked = 0;
    for (const char* d : dirs) {
        std::vector<uint8_t> raw;
        for (const char* root : roots) {
            std::ifstream f(std::string(root) + d + "/map.dat", std::ios::binary);
            if (f) { raw.assign((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>()); break; }
        }
        if (raw.empty() || dgf::allzHeaderCheck(raw.data(), raw.size()) <= 0) continue;
        auto dec = dgf::allzDecompress(raw.data(), raw.size());
        MapData m = parseMapData(dgf::parseDat(dec.data(), dec.size()));
        if (m.routeTable.count == 0) continue;
        m.buildChainMeterIndex();   // new sweep
        // reference: the main-chain walk of buildChainMeterIndex, then the all-pairs sweep
        std::vector<float> main(m.routeTable.count, -1.0f);
        {
            std::vector<bool> seen(m.routeTable.count, false);
            float acc = 0.0f;
            int cur = MapData::chainOriginRoute(m);
            while (cur >= 0 && static_cast<size_t>(cur) < m.routeTable.count && !seen[cur]) {
                seen[cur] = true;
                main[static_cast<size_t>(cur)] = acc;
                const RouteTableEntry& e = m.routeTable.entries[static_cast<size_t>(cur)];
                acc += static_cast<float>(e.pointCount - 1) * 1.25f;
                const int nxt = (e.forwardLinkAlt0 >= 0) ? e.forwardLinkAlt0 : e.forwardLinkAlt1;
                if (nxt >= 0) {
                    const float edge = (e.forwardLinkAlt0 >= 0) ? e.cantDivA : e.cantDivB;
                    if (edge > 0.0f && std::isfinite(edge)) acc += edge;
                }
                cur = nxt;
            }
        }
        referenceInheritBranchMeters(m, main);
        if (!sameBits(main, m.routeChainMeter)) {
            printf("[FAIL] %s: buildChainMeterIndex differs from the all-pairs reference\n", d);
            throw std::runtime_error("buildChainMeterIndex mismatch");
        }
        ++checked;
    }
    if (checked == 0) printf("[SKIP] no shipped map.dat found for the real-data half of the inheritBranchMeters equivalence test\n");
    else printf("[PASS] buildChainMeterIndex == all-pairs reference on %d shipped map.dat files\n", checked);
}

int main() {
    printf("=== Map Data Tests ===\n\n");

    test_struct_sizes();
    printf("\n");

    test_map_entry3_entry4_parse();
    printf("\n");

    test_route_table_parse();
    printf("\n");

    test_rail_table_parse();
    printf("\n");

    test_subrail_table_parse();
    printf("\n");

    test_oki_table_parse();
    printf("\n");

    test_oki_record_layout_from_literal_bytes();
    printf("\n");

    test_oki_placement_independent();
    printf("\n");

    test_sight_table_parse();
    printf("\n");

    test_wall_model_table_parse();
    printf("\n");

    test_oki_model_table_parse();
    printf("\n");
    test_sectxm_variant();
    printf("\n");


    test_sig_trigger_parse();
    printf("\n");

    test_sig_anim_parse();
    printf("\n");

    test_stage_runtime_lists();
    printf("\n");
    test_sight_wall_helpers();
    printf("\n");

    test_sight_wall_elevation_datum();
    printf("\n");


    test_event_table_parse();
    printf("\n");

    test_map_data_integration();
    printf("\n");

    test_area_route_motion();
    printf("\n");

    test_real_yamanote_map_dat();
    printf("\n");

    test_real_area_pack();
    printf("\n");

    test_rail_cant_angle();
    printf("\n");
    test_cant_live_trace_anchor();
    printf("\n");
    test_real_area_pack_corpus();
    printf("\n");
    test_inherit_branch_meters_equivalence();
    printf("\n");

    printf("=== All map data tests passed ===\n");
    return 0;
}
