// map_data.h — Map data structures from .dat files (clean-room reimplementation).
// Spec: BLOCK_G_PROGRESSION.md G5 (RouteTable, RailTable, EventTable, RAIL_TRIG,
//       _MapTrigMdlRinkData, MapHead, StationRuntimeRecord, StationScheduleChain).
//       BLOCK_J_RENDERING.md J4 (GameMappingDataMap, _MapWork bank layout).
// This is NEW code written against the RE spec, not decompiled C.
//
// The .dat file format is a recursive tagged directory (see dat_loader.h).
// map.dat decompresses (ALLZ) to a "DAT\0" container with 8 logical entries:
//   [0] RouteBinAddr / RouteTable payload (76-byte/0x4C records)
//   [1] TextureWork nested DAT directory
//   [2] ModelWork nested DAT/PDB directory
//   [3] RailModelTable (u16 signed-short count + signed-short payload)
//   [4] PointPack (8-byte forward/backward branch-mask records)
//   [5] MapHead (16-byte area-boundary records)
//   [6] EventTable (56-byte RAIL_TRIG records, routeID=-1 terminator)
//   [7] _MapTrigMdlRinkData / sigtrig (28-byte/0x1C records, event_type=-1 terminator)
// The Ghidra decompiler indexes these directory pairs through puVar1 word
// indices 0,2,4,...,0xe; those are not logical entry numbers.
//
// RailTable is NOT in map.dat — it lives in areapacNN.dat (per-diagram/route-segment file),
// loaded into _MapWork[bank] via CdPostReadFile. The areapacNN.dat outer container has
// a 4-pair structure matching BLOCK_J's _MapWork[bank] live-memory trace. Outer entry 1
// is the Oki model geometry resource, entry 2 is the 16-bit OkiModelTable lookup, and
// entry 3 is the WallModelTable count/index resource; AreaPackData exposes these
// consumer-bounded fields without pretending to decode model geometry.

#pragma once
#include "../graphics/vmla.h"
#include "dat_loader.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
#include <string>
#include <stdexcept>
#include <utility>
#include <cmath>

namespace dgf {

// ── RouteTable record (76 bytes / 0x4C) ──
// Confirmed by decompiling trRilGetRouteStartVector, trRilGetRouteEndVector,
// trRilGetRouteRailType, trRilGetRouteCantAngle, GetRouteLength, RailPosToRoute,
// trRilGetRouteTop, trRilGetRouteMax, GetRailTagStart, GetRailTagEnd,
// RilBackwordRoute, RilForwordRoute, trRilGetRouteCantAngle0.
// Entry 0 of map.dat, preceded by a base-start-route ID. The game copies this
// word into both _StartRouteDown and _StartRouteUp in SetBaseStartRoute, then
// maps the RouteTable at entry + 4; it is not the record count.
struct RouteTableEntry {
    float startX;       // +0x00 (trRilGetRouteStartVector)
    float startY;       // +0x04
    float startZ;       // +0x08
    float endX;         // +0x0C (trRilGetRouteEndVector)
    float endY;         // +0x10
    float endZ;         // +0x14
    int32_t backwardLinkAlt0;  // +0x18 (RilBackwordRoute, selected by backward PointPack mask)
    int32_t backwardLinkAlt1;  // +0x1C (RilBackwordRoute, selected by inverse backward PointPack mask)
    int32_t forwardLinkAlt0;   // +0x20 (RilForwordRoute/RailPosToRoute, -1-terminated forward link)
    int32_t forwardLinkAlt1;   // +0x24 (RilForwordRoute/RailPosToRoute, -1-terminated forward link)
    int32_t railStartIdx;      // +0x28 (trRilGetRouteTop, global rail-coordinate start)
    int32_t railEndIdx;        // +0x2C (trRilGetRouteMax, rail_end_idx - rail_start_idx + 1 = point count)
    int16_t pointCount;        // +0x30 (GetRouteLength: (pointCount-1) * 1.25 meters)
    int16_t reserved;          // +0x32 (padding to align)
    int32_t railTagStartIdx;   // +0x34 (GetRailTagStart, active-area-local RailTable index)
    int32_t railTagEndIdx;     // +0x38 (GetRailTagEnd, clamped to loaded window)
    float backwardEdgeDistAlt0; // +0x3C (RilBackwordRoute, backward-link branch-0 transition distance)
    float backwardEdgeDistAlt1; // +0x40 (RilBackwordRoute, backward-link branch-1 transition distance)
    float cantDivA;            // +0x44 (RilForwordRoute/trRilGetRouteCantAngle, forward branch-0)
    float cantDivB;            // +0x48 (RilForwordRoute/trRilGetRouteCantAngle, forward branch-1)
};
static_assert(sizeof(RouteTableEntry) == 76, "RouteTableEntry must be 76 bytes (0x4C)");

// ── PointPack record (8 bytes / 0x08) ──
// One record per RouteTable entry. MappingMap stores the table at logical
// map.dat entry [4]. The active CurrentPoint bit selects one of each route's
// two forward or backward alternatives.
struct PointPackRecord {
    uint32_t backwardBranchMask;  // +0x00 (RouteTable +0x18/+0x1c)
    uint32_t forwardBranchMask;   // +0x04 (RouteTable +0x20/+0x24)
};
static_assert(sizeof(PointPackRecord) == 8, "PointPackRecord must be 8 bytes");

// ── RailModelTable header/payload ──
// Logical map.dat entry [3]. GameMappingDataMap copies the leading count to
// _RailModelTableMax and passes the signed-short payload at +0x02 to
// trRilSetModelTable. The consumer-backed portion is 16 shorts per rail type;
// the renderer reads the normal group at +0x00 and the bit-12 variant group at
// +0x08. This build's corpus duplicates both consumed groups in the two
// otherwise-unread groups at +0x10 and +0x18. The remaining 14-byte tail is retained
// verbatim: a 13-file corpus audit finds four line-family payloads, with
// day/night pairs byte-identical, but no consumer-backed field meanings.
// Static tracing bounds the known consumer: trRilRendRail checks each computed
// short index against _RailModelTableMax and never traverses bytes after the
// count-sized payload. Keep the tail available for a future authored-data
// consumer instead of folding it into the model-ID blocks.
struct RailModelTypeBlock {
    int16_t lodModel[4];                 // +0x00..+0x06
    int16_t bit12LodModel[4];            // +0x08..+0x0e (selected when RAIL_TAG bit 12 is set)
    int16_t unconsumedDuplicateLodModel[4];      // +0x10..+0x16 (exact corpus duplicate of +0x00)
    int16_t unconsumedDuplicateBit12LodModel[4]; // +0x18..+0x1e (exact corpus duplicate of +0x08)
};
static_assert(sizeof(RailModelTypeBlock) == 32, "RailModelTypeBlock must be 32 bytes");

struct RailModelTable {
    uint16_t shortCount = 0;
    std::vector<int16_t> entries;
    std::vector<RailModelTypeBlock> blocks;
    // Exactly 14 bytes in the 13-file corpus; represented by the opaque
    // DGF_RailModelTail14 schema until a consumer assigns internal fields.
    std::vector<uint8_t> tail;
};

inline RailModelTable parseRailModelTable(const uint8_t* data, size_t dataSize) {
    if (dataSize < sizeof(uint16_t)) {
        throw std::runtime_error("RailModelTable: too small for short count");
    }
    RailModelTable table;
    std::memcpy(&table.shortCount, data, sizeof(table.shortCount));
    size_t payloadBytes = static_cast<size_t>(table.shortCount) * sizeof(int16_t);
    if (dataSize < sizeof(uint16_t) + payloadBytes) {
        throw std::runtime_error("RailModelTable: data too small for short count");
    }
    table.entries.resize(table.shortCount);
    std::memcpy(table.entries.data(), data + sizeof(uint16_t), payloadBytes);
    const size_t blockCount = table.entries.size() / 16;
    table.blocks.resize(blockCount);
    if (blockCount != 0) {
        std::memcpy(table.blocks.data(), table.entries.data(),
                    blockCount * sizeof(RailModelTypeBlock));
    }
    const size_t tailOffset = sizeof(uint16_t) + payloadBytes;
    table.tail.assign(data + tailOffset, data + dataSize);
    return table;
}

inline std::vector<PointPackRecord> parsePointPack(const uint8_t* data, size_t dataSize) {
    if (dataSize % sizeof(PointPackRecord) != 0) {
        throw std::runtime_error("PointPack: size is not a multiple of 8 bytes");
    }
    std::vector<PointPackRecord> records(dataSize / sizeof(PointPackRecord));
    if (!records.empty()) {
        std::memcpy(records.data(), data, dataSize);
    }
    return records;
}

// ── RailTable record (16 bytes / 0x10) ──
// Lives in areapacNN.dat, not map.dat. Indexed by railTagStartIdx/railTagEndIdx
// from RouteTable entries. Confirmed by trRilRoutePosToVector/RiGetRoutePosAnsMainID
// (interpolate 3D position along route by walking RailTable between tag indices),
// trRilGetRouteRailType (reads +0x0e low 10 bits for rail type),
// trRilGetRouteCantAngle (reads +0x0c as signed Q8 degrees: raw/256.0).
struct RailTableEntry {
    float x;       // +0x00 (trRilRoutePosToVector reads +0x00/+0x04/+0x08)
    float y;       // +0x04
    float z;       // +0x08
    int16_t cantDegQ8;  // +0x0C (signed Q8: raw/256.0 = degrees, trRilGetRouteCantAngle)
    uint16_t railTypeAndFlags;  // +0x0E (low 10 bits = rail type; bit 12 = rail-model table alternate subblock; bit 14 = trRilRendRailSub flag; bit 15 = walk terminator; bits 10,11,13 are preserved but unconsumed)
    // bits 10, 13 are zero in all corpus records
};
static_assert(sizeof(RailTableEntry) == 16, "RailTableEntry must be 16 bytes (0x10)");

// ── SubRailTable record (16 bytes / 0x10) ──
// Lives beside RailTable in the nested areapacNN.dat type-9 directory. The
// loader computes SubRailTableMax as payload_size >> 4; there is no count
// prefix. No runtime consumer reads this table in the analyzed ELF, so the
// fourth word is preserved as an opaque packed token. Its low signed half is
// observed to share RailTable's Q8 cant encoding; the high half has no
// consumer-backed bit assignments and must not be interpreted as a guessed
// link or render flag. Ghidra presents the same raw word as two 16-bit fields
// for navigation, while this clean-room type keeps the combined word so the
// authored byte representation remains lossless.
struct SubRailTableEntry {
    float x;                         // +0x00
    float y;                         // +0x04
    float z;                         // +0x08
    uint32_t cantAndFlagsPacked;     // +0x0C (low signed Q8 cant; high opaque)

    int16_t cantQ8() const {
        return static_cast<int16_t>(cantAndFlagsPacked & 0xffffu);
    }
    float cantDeg() const { return cantQ8() / 256.0f; }
    uint16_t opaqueFlagHalf() const {
        return static_cast<uint16_t>(cantAndFlagsPacked >> 16);
    }
};
static_assert(sizeof(SubRailTableEntry) == 16,
              "SubRailTableEntry must be 16 bytes (0x10)");

// ── SightTable record (8 bytes / 0x08) ──
// Pairs 3 and 5 of the nested areapacNN.dat type-9 directory. Before the
// runtime pointer fixup, railTagOffsetUnits is a 16-byte RailTable-relative
// index; GameMappingDataMap adds RailTable's base after multiplying it by
// 0x10. Keeping the raw unit index makes this image portable on 64-bit hosts.
struct SightTableEntry {
    uint32_t railTagOffsetUnits; // +0x00, raw RailTable-relative record index
    int16_t railTagCount;         // +0x04, signed RailTable-record count passed to trRilRendRailSub
    uint16_t flags;               // +0x06, bit 14 wall path, bit 15 terminator

    size_t railTagByteOffset() const {
        return static_cast<size_t>(railTagOffsetUnits) * 0x10u;
    }
    bool isWall() const { return (flags & 0x4000u) != 0; }
    bool isTerminator() const { return (flags & 0x8000u) != 0; }
    uint16_t wallType() const { return static_cast<uint16_t>(flags & 0x3fffu); }
};
static_assert(sizeof(SightTableEntry) == 8,
              "SightTableEntry must be 8 bytes (0x08)");

// ── SightPtrTable entry (4 bytes / 0x04) ──
// Pairs 4 and 6. Runtime render passes use this signed value directly as a
// zero-based index into the paired SightTable; negative values terminate or
// suppress a span. GameMappingDataMap subtracts one only when marking the
// previous sight record's runtime terminator flag.
struct SightTableIndex {
    int32_t sightSpanStartIndex;
};
static_assert(sizeof(SightTableIndex) == 4,
              "SightTableIndex must be 4 bytes");

// ── OkiTable record (24 bytes / 0x18) ──
// Pair 7 of the nested areapacNN.dat type-9 directory. trRilRendOki walks
// this array at a fixed 0x18-byte stride. The loader precomputes the flag
// word from the model catalog; the high bit of modelIndex is the renderer's
// empty/terminator marker. The low 13 bits of distanceScaleClass select the
// renderer's 700.0f versus 1000.0f distance scale at the 1001 boundary; the
// class values themselves remain authored rather than an enum.
struct OkiTableEntry {
    uint32_t flags;          // +0x00, precomputed human/reflection/scroll/etc. bits
    float x;                  // +0x04
    float y;                  // +0x08
    float z;                  // +0x0c
    float rotY;               // +0x10
    uint16_t modelIndex;      // +0x14, high bit marks an empty/terminating slot
    uint16_t distanceScaleClass; // +0x16, low-13-bit Oki distance-scale class

    bool isTerminator() const { return (modelIndex & 0x8000u) != 0; }
    uint16_t modelCatalogIndex() const {
        return static_cast<uint16_t>(modelIndex & 0x7fffu);
    }
};
static_assert(sizeof(OkiTableEntry) == 24,
              "OkiTableEntry must be 24 bytes (0x18)");

// Pair 8 of the same nested directory. The runtime treats these as
// pointer/index-sized words associated with OkiTable; their authored meaning
// is not promoted beyond the consumer-backed 4-byte stride.
struct OkiPtrTable {
    std::vector<uint32_t> entries;
    std::vector<uint8_t> tail;
};

// ── WallModelTable (2-byte count + signed 16-bit entries) ──
// Outer area-pack entry 3. trRilRendWall2 computes an index from the
// SightTable wall type, bounds-checks it against entryCount, and rejects
// negative model indexes before looking up the Oki-model directory.
struct WallModelTable {
    uint16_t entryCount = 0;
    std::vector<int16_t> entries;
    std::vector<uint8_t> tail;
};


// ── OkiModelTable (leading word + signed 16-bit lookup slots) ──
// Outer area-pack entry 2. GameMappingDataMap computes the renderer bound from
// the complete resource byte size (size / 2), then trRilSetModelTable receives
// the resource pointer advanced by exactly 2 bytes. The leading word is kept
// separately because it is not the consumer bound: route samples have leading
// values 11742 and 12932 while their raw capacities are 11744 and 12936.
struct OkiModelTable {
    uint16_t leadingWord = 0;
    uint32_t rawSlotCount = 0;
    std::vector<int16_t> entries;
    std::vector<uint8_t> tail;
};

// ── SecTxm section→texture-variant table (the original's per-section
//    assignment) ──
// The original does NOT bake one banded atlas: each placed object samples the
// texture assigned to its SECTION. The per-line SecTxm table (dumped from the
// ARM binary, Ghidra program 'dgf') is a -1-terminated list of section IDs per
// variant code; a section's variant is which list contains it.
//
// Yamanote codes (SecTxmYamanote{AD,AN,BD,BN}_TBL @0x52ea?? — arithmetic
// sequences; entry counts match the dumped byte sizes 116/116/168/168):
//   AD (A-set, day):  sections 457+3k, k in [0,27]  (28)  + -1 sentinel
//   AN (A-set, night): sections 458+3k, k in [0,27] (28)  + -1 sentinel
//   BD (B-set, day):  sections 542+3k, k in [0,41]  (42)
//   BN (B-set, night): sections 543+3k, k in [0,41] (42)
//
// NOTE (2026-09-22): the per-object SOURCE of the section ID is NOT yet
// recovered. OkiModelTable is record-modelIndex -> PDB-catalog-index
// (map_data_test.cpp:1919-1923 hand-verify: slot 8609->18, 12485->140, 0->-1),
// so it is NOT the section-ID index this table is keyed by. The 457-666 section
// IDs are a separate map-area sub-index (GetSecTxmTbl is indexed by the map
// area in GameLoadDataMap). This mapping is the recovered SecTxm data; driving
// the composite off it per object is pending the section-ID derivation.
enum class SecTxmVariant { None = -1, AD = 0, AN, BD, BN };

inline SecTxmVariant secTxmVariantForSection(int sectionId) {
    if (sectionId >= 457 && sectionId <= 538 && (sectionId - 457) % 3 == 0)
        return SecTxmVariant::AD;
    if (sectionId >= 458 && sectionId <= 539 && (sectionId - 458) % 3 == 0)
        return SecTxmVariant::AN;
    if (sectionId >= 542 && sectionId <= 665 && (sectionId - 542) % 3 == 0)
        return SecTxmVariant::BD;
    if (sectionId >= 543 && sectionId <= 666 && (sectionId - 543) % 3 == 0)
        return SecTxmVariant::BN;
    return SecTxmVariant::None;
}



// ── EVENT_TAG record (36 bytes / 0x24) ──
// Confirmed by setEventTag and AutoRun's samp_event/samp_event2 scanners
// (stride 0x24). setEventTag normalizes selected RAIL_TRIG fields and keeps
// the source RAIL_TRIG pointer for downstream event/Taikou lookup.
// +0x04: active/section gate (checkEventListUse tests -1; callback checks
//        against _NowSection)
// +0x08: short event-type code (0x15=stop marker, 0x22/0x23=special markers,
//        0x4f-0x55=ATC/curve speed markers via _T_atc_kmspeed,
//        0x18-0x1a=slope, 0x1b-0x1d=electrified-section)
// +0x0c: auxiliary trigger ID used by event/Taikou lookup
// +0x10/+0x14: event callback-table class/index
// +0x18: float route position (compared against _RunPos)
// +0x20: source RAIL_TRIG pointer
// setEventTag clears +0x00/+0x04, initializes +0x10/+0x14 to -1, and writes
// the selected fields above. checkEventListUse/checkEventFunc_sub use +0x04;
// the bounded event consumers do not read +0x0A or +0x1C.
struct EventTagEntry {
    int32_t unknown00;              // +0x00
    int32_t sectionIndexOrUse;      // +0x04
    int16_t type;                   // +0x08 (event-type code)
    int16_t lineDirection;          // +0x0A (copy of RailTrigEntry +0x06 line_direction; read only by the DGF_TAIKOU_SIDE_SRC gate)
    int32_t auxTriggerId;           // +0x0C
    int32_t eventDispatchClass;     // +0x10
    int32_t eventDispatchId;        // +0x14
    float   pos;                    // +0x18 (route position, compared against _RunPos)
    int32_t unknown1C;              // +0x1C
    int32_t sourcePtr;              // +0x20 (32-bit pointer token to RailTrigEntry)
};
static_assert(offsetof(EventTagEntry, sectionIndexOrUse) == 0x04,
              "EventTagEntry +0x04 offset drift");
static_assert(offsetof(EventTagEntry, lineDirection) == 0x0a,
              "EventTagEntry +0x0A offset drift");
static_assert(offsetof(EventTagEntry, unknown1C) == 0x1c,
              "EventTagEntry +0x1C offset drift");
static_assert(sizeof(EventTagEntry) == 36, "EventTagEntry must be 36 bytes (0x24)");

// searchEvent (0x1bb3ac) classifies normalized EVENT_TAG types by testing the
// type against one of four sentinel-terminated selector tables. The tables
// are selected by trEvInitMainEventGrpTable's group index: 0=Game,
// 1=Sound, 2=Effect, and 3=Taikou. Membership is intentionally group-scoped:
// 0x15 overlaps all non-Game groups, and 0xb4..0xb5 overlap Sound and Effect.
// These are runtime dispatch buckets, not authored names for individual codes.
enum class EventListGroup : uint8_t {
    Game = 0,
    Sound = 1,
    Effect = 2,
    Taikou = 3,
};

inline bool selectorInEventListGroup(int selector, EventListGroup group) {
    switch (group) {
        case EventListGroup::Game:
            return selector >= 0x02 && selector <= 0x55;
        case EventListGroup::Sound:
            return selector == 0x15 ||
                   (selector >= 0x82 && selector <= 0x97) ||
                   (selector >= 0xb4 && selector <= 0xb5);
        case EventListGroup::Effect:
            return selector == 0x15 || (selector >= 0xb4 && selector <= 0xc4);
        case EventListGroup::Taikou:
            return selector == 0x15 || (selector >= 0xd2 && selector <= 0x135);
    }
    return false;
}

// ── Runtime signal-state table (getTriggerSignal 0x1bcc2d) ──
// The original keeps a 0x40-entry runtime table (DAT_001bcc64, 0x1c-byte
// stride): each slot's +0x14 word is a live-slot counter (0 = scan ends) and
// +0x18 holds the owning EventTagEntry, whose +0x20 source RAIL_TRIG pointer
// is identity-tested against the queried trigger. The port resolves the
// +0x20 read at slot-fill time and stores the token in-field (pointer tokens
// are opaque here, the map_data convention), so the scan is token-exact.
struct RailSignalSlot {
    int32_t pad[5];             // +0x00..+0x10 (unused runtime words)
    int32_t liveCounter;        // +0x14 (0 terminates the scan, not-found)
    int32_t eventTagPtr;        // +0x18 (pointer token to EventTagEntry)
    int32_t sourceRailTrig;     // +0x20 of the referenced EVENT_TAG, mirrored
};
static_assert(sizeof(RailSignalSlot) == 0x20, "RailSignalSlot is 5+3 words");

// 0x1bcc2d getTriggerSignal(RAIL_TRIG*) — scan the runtime signal-state table
// for the slot whose EVENT_TAG's +0x20 source RAIL_TRIG token matches; returns
// the slot or nullptr (the first dead slot ends the scan, original semantics).
inline const RailSignalSlot* getTriggerSignal(const RailSignalSlot* slots,
                                              int count, int32_t railTrigToken) {
    if (slots == nullptr || railTrigToken == 0) return nullptr;
    for (int i = 0; i < count; ++i) {
        const RailSignalSlot& s = slots[i];
        if (s.liveCounter == 0) return nullptr;
        if (s.sourceRailTrig == railTrigToken) return &slots[i];
    }
    return nullptr;
}

// ── RAIL_TRIG record (56 bytes / 0x38) ──
// Confirmed by EvGetRailTrigVector/EvInitRailTrigVector (stride 0x38).
// Terminated by routeID == -1. Each entry embeds a route position at +0x08/+0x0C.
// +0x00: event_gate (int32: zero is required for normalized EVENT_TAG inclusion;
//       zero also permits Taikou remap, while nonzero bypasses remap and is
//       filtered out of the normalized event list by trEvInitMainEventTable
//       (gate reads at native 0x1c1b4e and 0x1c1c18; no current-ELF authored
//       producer/name was found).
//       This is not a universal raw-record filter: setTrainEventTbl_sub's
//       selector/route builder does not read this word.)
// +0x04: selector (int16, event selector code)
// +0x06: line_direction (int16)
// +0x08: routeID (int32, -1 = terminator)
// +0x0C: dist (float, route distance)
// +0x10: map_position_candidate_10 (uint32 storage, values 0..45,656; only
//       bits 0..15 occur). In 25,707/25,709 populated records it falls inside
//       a decoded MapHead [lower,upper] interval; no ELF consumer reads it,
//       so preserve this as a confidence-limited authored-domain candidate.
// +0x14: unknown_word_14 (int32, zero in all corpus records)
// +0x18/+0x20/+0x28: car spawn/world-position doubles, consumed by entryCar
// for selector 0xc4 records. The supplied 13-map corpus contains no such
// selector, so this code-side authored path is dormant in the current data.
// +0x30: aux_trigger_id (int32, passed to Taikou-trigger lookup)
// +0x34: unknown_word_34 (int32, zero in all corpus records)
struct RailTrigEntry {
    int32_t  eventGate;              // +0x00 (main EventList: 0=include/remap; nonzero=suppress/bypass)
    int16_t  selector;               // +0x04 (event selector/code)
    int16_t  lineDirection;          // +0x06 (line/direction selector)
    int32_t  routeID;                // +0x08 (-1 = terminator)
    float    dist;                   // +0x0C (route distance)
    uint32_t mapPositionCandidate10; // +0x10 (candidate MapHead-domain position; unconsumed)
    int32_t  unknownWord14;          // +0x14 (zero in all corpus)
    double   carPosX;                // +0x18 (entryCar selector-0xc4 spawn/world X; dormant in supplied maps)
    double   carPosY;                // +0x20 (entryCar selector-0xc4 spawn/world Y; dormant in supplied maps)
    double   carPosZ;                // +0x28 (entryCar selector-0xc4 spawn/world Z; dormant in supplied maps)
    int32_t  auxTriggerId;           // +0x30 (passed to checkTaikouTrig)
    int32_t  unknownWord34;          // +0x34 (zero in all corpus)

    // setTrainEventTbl_sub accepts this selector subset while building the
    // normalized train-event list through PointPack route links. The
    // individual authored meanings of 0xb4..0xb7 remain unresolved.
    bool isTrainEventSelector() const {
        return selector == 0x15 || (selector >= 0xb4 && selector <= 0xb7);
    }
};
static_assert(sizeof(RailTrigEntry) == 56, "RailTrigEntry must be 56 bytes (0x38)");

// ── TaikouTriggerRecord (56 bytes / 0x38) ──
// Static table at DAT_004253fc, 0x14-byte slot stride for getTaikouDataTbl.
// +0x00: signed station/schedule lookup key; -1 terminates the chain.
// checkTaikouData/checkTaikouEvent compare it with the signed key at
// gameData+0x14 + station_index*0x28.
// +0x02: authored halfword with no load in checkTaikouData,
//        checkTaikouEvent, or checkTaikouTrig; preserve verbatim.
// +0x04: selector (int16, restricted to 0xd2..0x130 by checkTaikouTrig)
// +0x08: aux_trigger_id (int32)
// +0x0c: train_form_id (int32, consumed by getTrainLen_direct)
// +0x10/+0x14: authored int32 words with static nonterminal domain 0..12;
//              no current audited Taikou consumer reads either word. The
//              words are equal in 1,980/1,999 nonterminal records; preserve
//              them separately rather than collapsing them into padding.
// +0x18: point_pack_index (int32, consumed by setTrainEventTbl for PointPack branch-mask)
// +0x24: join_mode_word (int32, value 5 required by checkJoinTaikouTrig; also 1 and 4)
// +0x34: scale (float, used by trEvInitMainEventTable for RilMoveRoute)
struct TaikouTriggerRecord {
    int16_t stationLookupKey; // +0x00 (signed schedule/event key; -1 terminator)
    int16_t unknown02;     // +0x02 (no bounded consumer read)
    int16_t selector;      // +0x04
    int16_t gap6[1];       // +0x06
    int32_t auxTriggerId;  // +0x08
    int32_t trainFormId;   // +0x0C
    int32_t authoredWord10; // +0x10 (domain 0..12; no current audited consumer)
    int32_t authoredWord14; // +0x14 (domain 0..12; equals +0x10 in 1,980/1,999 nonterminal records; no current audited consumer)
    int32_t pointPackIndex; // +0x18
    uint8_t gap1c[8];      // +0x1C..+0x23
    int32_t joinModeWord;  // +0x24 (value 5 = join-eligible)
    uint8_t gap28[12];     // +0x28..+0x33
    float   scale;         // +0x34
};
static_assert(sizeof(TaikouTriggerRecord) == 56, "TaikouTriggerRecord must be 56 bytes (0x38)");
static_assert(offsetof(TaikouTriggerRecord, authoredWord10) == 0x10,
              "TaikouTriggerRecord authoredWord10 offset mismatch");
static_assert(offsetof(TaikouTriggerRecord, authoredWord14) == 0x14,
              "TaikouTriggerRecord authoredWord14 offset mismatch");
static_assert(offsetof(TaikouTriggerRecord, pointPackIndex) == 0x18,
              "TaikouTriggerRecord pointPackIndex offset mismatch");

// ── _MapTrigMdlRinkData / sigtrig record (28 bytes / 0x1C) ──
// Entry 7 of map.dat. Aliased by InitSigAnimData (0x213b68) as sigtrig.
// Scanned by SetSigAnimData (0x213b88) at 0x1C-byte stride.
// Terminated by event_type == -1.
// event_type matched against EVENT_TAG.type, route_id and route_distance
// against the source RAIL_TRIG at EVENT_TAG+0x20.
struct SigTriggerEntry {
    int32_t  eventType;       // +0x00 (-1 = terminator)
    int32_t  routeId;         // +0x04
    float    routeDistance;   // +0x08
    int32_t  modelId;         // +0x0C
    float    triggerPosX;     // +0x10
    float    triggerPosY;     // +0x14
    float    triggerPosZ;     // +0x18
};
static_assert(sizeof(SigTriggerEntry) == 28, "SigTriggerEntry must be 28 bytes (0x1C)");

// ── Stage signal-animation record (12 bytes / 0x0C) ──
// Static line-specific tables in the ELF (not a map.dat entry). The runtime
// walks records by 0x0C and consumes modelId; the five trailing shorts are
// authored payload retained verbatim because no bounded consumer reads them.
struct SigAnimRecord {
    int16_t modelId;                 // +0x00 (-1 = table terminator)
    int16_t authoredPayloadShort02;  // +0x02 (unconsumed; corpus templates use 0..41)
    int16_t authoredPayloadShort04;  // +0x04 (unconsumed)
    int16_t authoredPayloadShort06;  // +0x06 (unconsumed)
    int16_t authoredPayloadShort08;  // +0x08 (unconsumed)
    int16_t authoredPayloadShort0A;  // +0x0A (unconsumed)
};
static_assert(sizeof(SigAnimRecord) == 12, "SigAnimRecord must be 12 bytes (0x0C)");

inline std::vector<SigAnimRecord> parseSigAnimTable(const uint8_t* data, size_t dataSize) {
    std::vector<SigAnimRecord> records;
    for (size_t offset = 0; offset + sizeof(SigAnimRecord) <= dataSize;
         offset += sizeof(SigAnimRecord)) {
        SigAnimRecord record;
        std::memcpy(&record, data + offset, sizeof(record));
        records.push_back(record);
        if (record.modelId < 0) break;
    }
    return records;
}

// ── Runtime-loaded stage-data tables ──
// These records are selected from the active stage/time-mode bank rather than
// read directly from a map.dat entry. Pointer fields are represented as the
// original 32-bit image tokens so this clean-room loader remains portable on
// 64-bit hosts; the game ELF is a 32-bit ARM image.
struct StageDataTableImage {
    int16_t mapDatFileId;          // +0x00
    int16_t animDatFileId;         // +0x02 (-1 means absent)
    uint32_t areaPacTable;         // +0x04
    uint32_t secondaryTextureTable;// +0x08
    uint32_t trainSignalTable;     // +0x0c
    uint32_t flareTree;            // +0x10
    uint32_t flareModelList;       // +0x14
    uint32_t deleteModelList;      // +0x18
    uint32_t wireModelList;        // +0x1c
    uint32_t mapAnimList;          // +0x20
    uint32_t afarModelList;        // +0x24
    uint32_t moveModelList;        // +0x28
    uint32_t treeGroup;            // +0x2c
    uint32_t stageAnimFunc;        // +0x30 (optional callback)
    uint32_t sigAnimTable;         // +0x34
    int16_t stageTransTexNum;      // +0x38
    uint16_t authoredWord3aZero;    // +0x3a (zero in all 14 static stage records; no bounded current-ELF load)
    uint32_t humanModelList;       // +0x3c
    uint32_t reflectionModelList;  // +0x40
    uint32_t scrollModelList;      // +0x44
    // +0x48 (authored, no audited consumer). Every static stage record points
    // this token at a symbol-bounded family root: JOIN_IDList (0x08 bytes),
    // CHUOA_D_IDList (0x130), TOKAIDO_D_IDList (0x16c), YAMANOTEA_D_IDList
    // (0x70), YAMANOTEB_D_IDList (0xa4), OSAKAA_D_IDList (0x5c), or
    // OSAKAB_D_IDList (0x4c). The nested list element semantics remain
    // opaque; preserve the complete 32-bit pointer token. The authored
    // IDListNN words carry a line-family high-12-bit tag matching the upper
    // nibble of the paired +0x50 family ID; this is validation metadata, not
    // a runtime ID contract.
    uint32_t stageIdList48;
    uint32_t archiveNameList;      // +0x4c (null-terminated char* list)
    // +0x50 (authored, no audited consumer). Static records target one of the
    // symbol-bounded *_RailIDList roots: JOIN (0x780 bytes, family 0x82),
    // CHUO (0x700, 0x25), OSAKA (0x780, 0x33), TOKAIDO (0x780, 0x46), or
    // YAMANOTE (0x780, 0x17). Each is a lossless array of
    // DGF_StageOffsetFamilyPair records. The offsets are 8-byte aligned and
    // each distinct offset occurs four times; preserve the pointer and pair
    // data without assigning a gameplay role. The family ID upper nibble
    // matches the high-12-bit tag observed in the paired +0x48 payload.
    uint32_t stageRailIdList50;
};
static_assert(offsetof(StageDataTableImage, authoredWord3aZero) == 0x3a,
              "StageDataTableImage +0x3a offset drift");
static_assert(sizeof(StageDataTableImage) == 84,
              "StageDataTableImage must be 84 bytes (0x54)");

struct StageTreeGroupImage {
    uint32_t animatedNodeList;     // +0x00
    uint32_t componentIdList;      // +0x04
};
static_assert(sizeof(StageTreeGroupImage) == 8,
              "StageTreeGroupImage must be 8 bytes");

struct StageTreeNodeRecord {
    int32_t nodeType;              // +0x00; negative terminates
    uint32_t motionControl;        // +0x04
    uint32_t currentValues;        // +0x08
    uint32_t deltaValues;          // +0x0c
};
static_assert(sizeof(StageTreeNodeRecord) == 16,
              "StageTreeNodeRecord must be 16 bytes (0x10)");

// Runtime keyframe entry consumed by MotAnimAll. A non-null valueArray points
// at component_count floats; a null valueArray is the native end-of-track
// entry, whose intervalOrLoopOffset is added to the keyframe index once to
// locate the loop target. This is a clean-room view of the pointed runtime
// data, not a raw map.dat record.
struct StageTreeKeyframeRecord {
    const float* valueArray;       // +0x00 host pointer
    int32_t intervalOrLoopOffset;  // +0x04 (64-bit: +0x08)
};
// Host-pointer view: size follows pointer width (16 on x86-64/arm64, 8 on
// 32-bit hosts like the armhf RPi userland). The pointer member plus the
// following int32, padded to pointer alignment — never a raw ARM image.
static_assert(sizeof(StageTreeKeyframeRecord) ==
                  ((sizeof(void*) + sizeof(int32_t) + alignof(void*) - 1) /
                   alignof(void*) * alignof(void*)),
              "StageTreeKeyframeRecord is a host pointer view, not an ARM image");

struct StageTreeAnimationState {
    int32_t componentCount;
    int32_t keyframeIndex;
    int32_t subframeTick;
};

struct StageTreeComponentRecord {
    int32_t componentId;           // +0x00; negative terminates
    int32_t authoredPayload04;     // +0x04 (unconsumed)
    int32_t authoredPayload08;     // +0x08 (unconsumed)
};
static_assert(sizeof(StageTreeComponentRecord) == 12,
              "StageTreeComponentRecord must be 12 bytes (0x0c)");

struct StageModelIdRecord {
    int16_t modelId;               // negative terminates
};
static_assert(sizeof(StageModelIdRecord) == 2,
              "StageModelIdRecord must be 2 bytes");

struct StageMoveModelRecord {
    int16_t modelId;               // +0x00; exactly -1 terminates
    int16_t movingFlag;            // +0x02; nonzero enables predicate
    int16_t authoredPayload04;     // +0x04 (unconsumed)
    int16_t authoredPayload06;     // +0x06 (unconsumed)
};
static_assert(sizeof(StageMoveModelRecord) == 8,
              "StageMoveModelRecord must be 8 bytes");

struct StageScrollModelRecord {
    int32_t modelId;               // +0x00; the exact -1 sentinel terminates
    uint32_t speedBits;            // +0x04; interpreted as float by RendMap
    uint32_t phaseBits;            // +0x08; live wrapped phase, float bits
};
static_assert(sizeof(StageScrollModelRecord) == 12,
              "StageScrollModelRecord must be 12 bytes");

// Runtime section-texture transition state created by SetMapTexTrans. This is
// not a raw map.dat record: the native array has ten 0x0c-byte slots containing
// the transfer-manager token, integer texture offset, and fractional phase.
struct StageTextureTransitionRecord {
    uint32_t transferManager;  // +0x00, entryTxmTrans result/token
    int32_t textureOffset;     // +0x04, integer texture column/offset
    float phase;               // +0x08, fractional progress
};
static_assert(sizeof(StageTextureTransitionRecord) == 12,
              "StageTextureTransitionRecord must be 12 bytes");

struct StageAfarModelRecord {
    int32_t modelId;               // +0x00; negative terminates
    float posX;                    // +0x04
    float posY;                    // +0x08
    float posZ;                    // +0x0c
    int32_t authoredPayload10;     // +0x10 (not consumed by MapAnim_AfaeModel)
    float scale;                   // +0x14
    float rotY;                    // +0x18
};
static_assert(sizeof(StageAfarModelRecord) == 28,
              "StageAfarModelRecord must be 28 bytes (0x1c)");

struct MapOkiAnimTag {
    int32_t modelId;               // +0x00; negative terminates
    uint32_t sequenceTable;        // +0x04; 8-byte sequence records
    int32_t sequenceIndex;         // +0x08
    int32_t frameIndex;            // +0x0c
};
static_assert(sizeof(MapOkiAnimTag) == 16,
              "MapOkiAnimTag must be 16 bytes (0x10)");

struct MapOkiAnimSequence {
    int32_t authoredPayload00;     // +0x00 (not read by MapAnimMod)
    int32_t frameLimitOrDuration;  // +0x04
};
static_assert(sizeof(MapOkiAnimSequence) == 8,
              "MapOkiAnimSequence must be 8 bytes");

struct StageFlareTreeRecord {
    int16_t childId;               // +0x00; negative terminates
    uint8_t authoredPayload02[98]; // remaining 0x62 bytes are unassigned
};
static_assert(sizeof(StageFlareTreeRecord) == 100,
              "StageFlareTreeRecord must be 100 bytes (0x64)");

inline std::vector<StageTreeComponentRecord> parseStageTreeComponentList(
    const uint8_t* data, size_t dataSize) {
    std::vector<StageTreeComponentRecord> records;
    for (size_t offset = 0; offset + sizeof(StageTreeComponentRecord) <= dataSize;
         offset += sizeof(StageTreeComponentRecord)) {
        StageTreeComponentRecord record;
        std::memcpy(&record, data + offset, sizeof(record));
        records.push_back(record);
        if (record.componentId < 0) break;
    }
    return records;
}

inline std::vector<StageFlareTreeRecord> parseStageFlareTreeList(
    const uint8_t* data, size_t dataSize) {
    std::vector<StageFlareTreeRecord> records;
    for (size_t offset = 0; offset + sizeof(StageFlareTreeRecord) <= dataSize;
         offset += sizeof(StageFlareTreeRecord)) {
        StageFlareTreeRecord record;
        std::memcpy(&record, data + offset, sizeof(record));
        records.push_back(record);
        if (record.childId < 0) break;
    }
    return records;
}

// MapCheckTreeComExist returns the first component record whose leading ID
// matches, stopping on any negative ID. The +0x04/+0x08 payload is not read.
inline const StageTreeComponentRecord* findStageTreeComponent(
    const std::vector<StageTreeComponentRecord>& records, int32_t componentId) {
    for (const auto& record : records) {
        if (record.componentId < 0) return nullptr;
        if (record.componentId == componentId) return &record;
    }
    return nullptr;
}

// MapCheckChildExist returns the first 0x64-byte flare-tree record whose
// leading signed child ID matches, stopping on any negative ID. The remaining
// 98 bytes are preserved but not interpreted.
inline const StageFlareTreeRecord* findStageFlareChild(
    const std::vector<StageFlareTreeRecord>& records, int32_t childId) {
    for (const auto& record : records) {
        if (record.childId < 0) return nullptr;
        if (record.childId == childId) return &record;
    }
    return nullptr;
}

// MotAnimAll advances one node selected by StageTreeNodeRecord::nodeType == 1.
// At subframe tick zero it advances the keyframe index, resolves one native
// null-entry loop offset, computes (next-current)/duration, and immediately
// applies that delta. Other ticks reuse the cached delta. The tick increments
// after the update and returns to zero when it reaches the selected interval's
// duration. The native has NEON and overlap-safe scalar paths; this bounded
// clean-room oracle uses the scalar arithmetic for both.
inline void advanceStageTreeAnimation(
    StageTreeAnimationState& state,
    const std::vector<StageTreeKeyframeRecord>& keyframes,
    std::vector<float>& currentValues,
    std::vector<float>& deltaValues) {
    if (state.componentCount < 0 || state.keyframeIndex < 0 ||
        state.subframeTick < 0 ||
        static_cast<size_t>(state.componentCount) > currentValues.size() ||
        static_cast<size_t>(state.componentCount) > deltaValues.size()) {
        throw std::runtime_error("MotAnimAll: invalid bounded node state");
    }

    const size_t index = static_cast<size_t>(state.keyframeIndex);
    if (index >= keyframes.size()) {
        throw std::runtime_error("MotAnimAll: keyframe index out of range");
    }

    int32_t duration = 0;
    if (state.subframeTick == 0) {
        if (index == static_cast<size_t>(INT32_MAX)) {
            throw std::runtime_error("MotAnimAll: keyframe index overflow");
        }
        size_t nextIndex = index + 1;
        if (nextIndex >= keyframes.size()) {
            throw std::runtime_error("MotAnimAll: missing next keyframe");
        }
        if (keyframes[nextIndex].valueArray == nullptr) {
            const int64_t loopIndex = static_cast<int64_t>(nextIndex) +
                                      keyframes[nextIndex].intervalOrLoopOffset;
            if (loopIndex < 0 ||
                static_cast<uint64_t>(loopIndex) >= keyframes.size()) {
                throw std::runtime_error("MotAnimAll: invalid loop-back keyframe");
            }
            nextIndex = static_cast<size_t>(loopIndex);
            if (keyframes[nextIndex].valueArray == nullptr) {
                throw std::runtime_error("MotAnimAll: loop target is null");
            }
        }
        state.keyframeIndex = static_cast<int32_t>(nextIndex);
        duration = keyframes[nextIndex].intervalOrLoopOffset;
        if (duration <= 0) {
            throw std::runtime_error("MotAnimAll: non-positive keyframe duration");
        }
        const float scale = 1.0f / static_cast<float>(duration);
        for (int32_t component = 0; component < state.componentCount; ++component) {
            deltaValues[static_cast<size_t>(component)] =
                (keyframes[nextIndex].valueArray[component] -
                 currentValues[static_cast<size_t>(component)]) * scale;
        }
    } else {
        const auto& currentKeyframe = keyframes[index];
        if (currentKeyframe.valueArray == nullptr ||
            currentKeyframe.intervalOrLoopOffset <= 0) {
            throw std::runtime_error("MotAnimAll: invalid active keyframe");
        }
        duration = currentKeyframe.intervalOrLoopOffset;
    }

    for (int32_t component = 0; component < state.componentCount; ++component) {
        const size_t offset = static_cast<size_t>(component);
        currentValues[offset] += deltaValues[offset];
    }

    ++state.subframeTick;
    if (duration <= state.subframeTick) {
        state.subframeTick = 0;
    }
}

inline std::vector<StageModelIdRecord> parseStageModelIdList(
    const uint8_t* data, size_t dataSize) {
    std::vector<StageModelIdRecord> records;
    for (size_t offset = 0; offset + sizeof(StageModelIdRecord) <= dataSize;
         offset += sizeof(StageModelIdRecord)) {
        StageModelIdRecord record;
        std::memcpy(&record, data + offset, sizeof(record));
        records.push_back(record);
        if (record.modelId < 0) break;
    }
    return records;
}

// The native flare/delete/wire/human/reflection predicates all walk the same
// negative-terminated int16 model-ID list and return membership only.
inline bool isStageModelIdListed(const std::vector<StageModelIdRecord>& records,
                                 int32_t modelId) {
    for (const auto& record : records) {
        if (record.modelId < 0) return false;
        if (record.modelId == modelId) return true;
    }
    return false;
}

inline std::vector<StageMoveModelRecord> parseStageMoveModelList(
    const uint8_t* data, size_t dataSize) {
    std::vector<StageMoveModelRecord> records;
    for (size_t offset = 0; offset + sizeof(StageMoveModelRecord) <= dataSize;
         offset += sizeof(StageMoveModelRecord)) {
        StageMoveModelRecord record;
        std::memcpy(&record, data + offset, sizeof(record));
        records.push_back(record);
        // RilOkiCheckMoveModel uses `while (model_id != -1)`, unlike the
        // flat model-ID lists whose native walkers stop on any negative ID.
        if (record.modelId == -1) break;
    }
    return records;
}

inline std::vector<StageScrollModelRecord> parseStageScrollModelList(
    const uint8_t* data, size_t dataSize) {
    std::vector<StageScrollModelRecord> records;
    for (size_t offset = 0; offset + sizeof(StageScrollModelRecord) <= dataSize;
         offset += sizeof(StageScrollModelRecord)) {
        StageScrollModelRecord record;
        std::memcpy(&record, data + offset, sizeof(record));
        records.push_back(record);
        if (record.modelId < 0) break;
    }
    return records;
}

// RilOkiCheckScrollModel reads only +0x00 for membership; speed/phase remain
// separate RendMap state in the same 12-byte record.
inline bool isStageScrollModelListed(
    const std::vector<StageScrollModelRecord>& records, int32_t modelId) {
    for (const auto& record : records) {
        if (record.modelId < 0) return false;
        if (record.modelId == modelId) return true;
    }
    return false;
}

// Native RilOkiCheckMoveModel behavior: scan 8-byte records until the exact
// -1 sentinel, return the first matching model's nonzero moving flag, and
// return false for a missing model or null/empty input.
inline bool isStageMoveModelEnabled(const std::vector<StageMoveModelRecord>& records,
                                    int32_t modelId) {
    for (const auto& record : records) {
        if (record.modelId == -1) return false;
        if (record.modelId == modelId) return record.movingFlag != 0;
    }
    return false;
}

inline float stageModelBitsToFloat(uint32_t bits) {
    float value;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

inline uint32_t stageModelFloatToBits(float value) {
    uint32_t bits;
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

// Native RendMap behavior for each scroll record: phase is stored as float
// bits at +0x08, speed is float bits at +0x04, and the sum receives one strict
// >1.0 subtraction or one <0.0 addition before being written back.
inline void advanceStageScrollModels(std::vector<StageScrollModelRecord>& records) {
    for (auto& record : records) {
        if (record.modelId == -1) return;
        float phase = stageModelBitsToFloat(record.phaseBits) +
                      stageModelBitsToFloat(record.speedBits);
        if (phase > 1.0f) phase -= 1.0f;
        if (phase < 0.0f) phase += 1.0f;
        record.phaseBits = stageModelFloatToBits(phase);
    }
}

inline std::vector<StageAfarModelRecord> parseStageAfarModelList(
    const uint8_t* data, size_t dataSize) {
    std::vector<StageAfarModelRecord> records;
    for (size_t offset = 0; offset + sizeof(StageAfarModelRecord) <= dataSize;
         offset += sizeof(StageAfarModelRecord)) {
        StageAfarModelRecord record;
        std::memcpy(&record, data + offset, sizeof(record));
        records.push_back(record);
        if (record.modelId < 0) break;
    }
    return records;
}

inline std::vector<MapOkiAnimTag> parseMapOkiAnimList(
    const uint8_t* data, size_t dataSize) {
    std::vector<MapOkiAnimTag> records;
    for (size_t offset = 0; offset + sizeof(MapOkiAnimTag) <= dataSize;
         offset += sizeof(MapOkiAnimTag)) {
        MapOkiAnimTag record;
        std::memcpy(&record, data + offset, sizeof(record));
        records.push_back(record);
        if (record.modelId < 0) break;
    }
    return records;
}

// Native MapAnimMod behavior: increment the current frame, and when the
// current sequence's +0x04 limit is exceeded, reset the frame and advance to
// the next sequence. A negative +0x04 in that following sequence is the wrap
// sentinel and returns the sequence index to zero. The native function does
// not read sequence +0x00. A nonzero sequenceTable token represents the native
// non-null pointer precondition; the vector is the bounded clean-room view of
// the pointed sequence records and must include the following sentinel entry.
inline void advanceMapOkiAnimation(
    MapOkiAnimTag& tag, const std::vector<MapOkiAnimSequence>& sequences) {
    if (tag.sequenceTable == 0 || tag.frameIndex < 0 || tag.sequenceIndex < 0 ||
        static_cast<size_t>(tag.sequenceIndex) >= sequences.size()) {
        return;
    }

    const int32_t nextFrame = tag.frameIndex + 1;
    tag.frameIndex = nextFrame;
    const auto& current = sequences[static_cast<size_t>(tag.sequenceIndex)];
    if (current.frameLimitOrDuration < nextFrame) {
        const size_t nextIndex = static_cast<size_t>(tag.sequenceIndex) + 1;
        tag.frameIndex = 0;
        if (nextIndex >= sequences.size()) {
            return;
        }
        tag.sequenceIndex = static_cast<int32_t>(nextIndex);
        if (sequences[nextIndex].frameLimitOrDuration < 0) {
            tag.sequenceIndex = 0;
        }
    }
}

// Native MapTexTrans update for one initialized transition slot. The native
// factor is exactly 0.01. A phase below 1.0 only updates the fractional phase;
// once it reaches 1.0, the integer phase advances the texture offset in the
// run direction and the fractional remainder is retained. The upper clamp is
// deliberately strict (offset > textureWidth becomes 1); offset == width is
// preserved, matching the ARM comparison. Negative offsets become width - 1.
// The return value reports whether a texture transfer/update was triggered.
inline bool advanceStageTextureTransition(StageTextureTransitionRecord& record,
                                          int textureWidth, int runDirection,
                                          float speed) {
    const float delta = speed * 0.01f;
    if (delta == 0.0f) return false;

    const float updatedPhase = record.phase + delta;
    if (updatedPhase < 1.0f) {
        record.phase = updatedPhase;
        return false;
    }

    const int wholePhase = static_cast<int>(updatedPhase);
    record.phase = updatedPhase - static_cast<float>(wholePhase);
    int updatedOffset = runDirection * wholePhase + record.textureOffset;
    if (textureWidth < updatedOffset) {
        updatedOffset = 1;
    } else if (updatedOffset < 0) {
        updatedOffset = textureWidth - 1;
    }
    record.textureOffset = updatedOffset;
    return true;
}

// ── MapHeadRecord (16 bytes / 0x10) ──
// DGF_MapHeadRecord: area-boundary records. _MapHead global at 0x6e6cec.
// +0x00: lower integer rail-position boundary (consumed by setMapData,
//        MainGameMapCheck, PosToMapArea, RoutePosToMapArea)
// +0x04: upper integer rail-position boundary
// +0x08: integer midpoint threshold (written by setMapData from next record's lower boundary)
//        The apparent current-record +0x10 load in setMapData is the next
//        record's +0x00 at the fixed 0x10-byte stride.
// +0x0C: unknown integer word (retained in Ghidra; no bounded consumer reads it;
//        zero in all 571 records across the 13 supplied map.dat files)
struct MapHeadRecord {
    int32_t lowerBound; // +0x00
    int32_t upperBound; // +0x04
    int32_t midpoint;   // +0x08 (derived: setMapData reads next record's lower, writes midpoint)
    int32_t unknown0C;  // +0x0C (retained, no consumer)
};
static_assert(sizeof(MapHeadRecord) == 16, "MapHeadRecord must be 16 bytes (0x10)");

// ── Normalized StationRuntimeRecord (0x500 bytes) ──
// Produced by trStInitMainStationTable (0x20ed5c) from _EventList, _StationEventTbl_Kaze,
// and stChainData schedule records. NOT a raw map.dat schema — runtime-normalized.
// +0x00..+0x50: 21 event route-position slots (21 * 4 bytes = 84 bytes, 0x54)
// +0x54: station limit, +0x58: pass, +0x5C: stop position
// +0x60..+0xB3: 21 join-position slots (21 * 4 bytes = 84 bytes, 0x54)
// +0x6C + index*0x18: normal per-event route records (0x18 bytes each)
//   first two words copied from source RAIL_TRIG routeID and distance
// +0x264/+0x268, +0x27C/+0x280, +0x294/+0x298: three role-summary route-ID/distance pairs
// +0x2AC, +0x2C4, +0x2DC: three special/role route records
// +0x2F4: 21 station-event slots (0x14-byte stride)
// +0x4C4: three station-role event records, each a 20-byte group of five
//   EVENT_TAG* cursors: generic, game, sound, effect, and Taikou.
struct StationRuntimeRecord {
    static constexpr size_t kSize = 0x500;
    static constexpr int kEventSlotCount = 21;
    static constexpr int kJoinSlotCount = 21;
    static constexpr int kStationRoleEventCount = 3;
    static constexpr size_t kEventSlotOffset = 0x00;   // 21 * 4 bytes
    static constexpr size_t kStationLimitOffset = 0x54;
    static constexpr size_t kPassOffset = 0x58;
    static constexpr size_t kStopPositionOffset = 0x5C;
    static constexpr size_t kJoinSlotOffset = 0x60;     // 21 * 4 bytes
    static constexpr size_t kPerEventRouteOffset = 0x6C; // index * 0x18
    static constexpr size_t kRoleRoute0Offset = 0x264;
    static constexpr size_t kRoleRoute1Offset = 0x27C;
    static constexpr size_t kRoleRoute2Offset = 0x294;
    static constexpr size_t kSpecialRoute0Offset = 0x2AC;
    static constexpr size_t kSpecialRoute1Offset = 0x2C4;
    static constexpr size_t kSpecialRoute2Offset = 0x2DC;
    static constexpr size_t kStationEventSlotOffset = 0x2F4;  // 0x14-byte stride
    static constexpr size_t kStationRoleEventOffset = 0x4C4;
};

// ── StationEventPointerRecord (0x14 bytes) ──
// Three instances are stored at StationRuntimeRecord +0x4C4. The native
// station-event setter loads these five pointers into the five event-list
// cursors before applying _RunDir.
struct StationEventPointerRecord {
    uint32_t eventPointBack00; // +0x00 generic EVENT_TAG* cursor
    uint32_t eventGame04;      // +0x04 game EVENT_TAG* cursor
    uint32_t eventSound08;     // +0x08 sound EVENT_TAG* cursor
    uint32_t eventEffect0C;    // +0x0C effect EVENT_TAG* cursor
    uint32_t eventTaikou10;    // +0x10 Taikou EVENT_TAG* cursor
};
static_assert(sizeof(StationEventPointerRecord) == 20,
              "StationEventPointerRecord must be 20 bytes (0x14)");
static_assert(offsetof(StationEventPointerRecord, eventTaikou10) == 0x10,
              "StationEventPointerRecord +0x10 offset drift");

// ── StationScheduleChainEntry (0x10 bytes) ──
// Indexed by getScheduleToStNo (chain selectors < 3). Entry +0x00 is a block index
// multiplied by 0x28; entry +0x0C points directly to DGF_GameData. initGameData
// writes that game-data pointer while building the chain. The schedule accessor
// then follows DGF_GameData::schedule_ptr_14 to the StationScheduleData array;
// there is no separate schedule-table-header object in this path.
struct StationScheduleChainEntry {
    int32_t  blockIndex;     // +0x00 (multiplied by 0x28 to index into schedule data)
    int32_t  authoredRuntimeWord04; // +0x04 (preserved payload; no current-ELF load or semantic assignment)
    int32_t  authoredRuntimeWord08; // +0x08 (preserved payload; no current-ELF load or semantic assignment)
    uint32_t gameDataPtr;    // +0x0C (pointer to DGF_GameData; its +0x14 is schedule_ptr_14)
};
static_assert(offsetof(StationScheduleChainEntry, authoredRuntimeWord04) == 0x04,
              "StationScheduleChainEntry +0x04 offset drift");
static_assert(offsetof(StationScheduleChainEntry, authoredRuntimeWord08) == 0x08,
              "StationScheduleChainEntry +0x08 offset drift");
static_assert(sizeof(StationScheduleChainEntry) == 16, "StationScheduleChainEntry must be 16 bytes");

// ── StationScheduleData (0x28 bytes) ──
// DGF_StationScheduleData: schedule records at DGF_GameData+0x14. The traced
// consumers use the key/mode, time components, the rate-display word, and two
// adjustment words. mapstart_DoorClose and the inlined conductor setup in
// startMapFunc subtract +0x14 from the game clock as station dwell seconds.
// The conductor door checks also read +0x24 as a 0/1 door-side selector. The
// remaining authored words +0x18..+0x20 are retained verbatim rather than
// dropped; +0x18 and +0x20 are zero in the static corpus, while +0x1c varies.
struct StationScheduleData {
    int16_t stationLookupKey;              // +0x00 (-1 = schedule-list terminator)
    int16_t scheduleMode;                  // +0x02 (signed pass/stop flag: InitStationInt/getStopStationNo count/select only 1; corpus has 0 in 395 and 1 in 622 of 1,017 non-terminators)
    uint8_t arrivalHour;                   // +0x04 (unsigned hour component)
    uint8_t arrivalMinute;                 // +0x05 (unsigned minute component)
    uint8_t departureSecond;               // +0x06 (unsigned seconds component)
    uint8_t unknown07;                     // +0x07 (zero in all 1,080 static records; not read)
    int32_t timeAdjustSeconds;             // +0x08 (signed game-clock seconds adjustment)
    int32_t rateDisplayValue;              // +0x0C authored fallback: DispStationName uses it for StStartMode==1 or runtime param_3>=81, then groups selected values as <51, 51..80, >=81; authored units remain open
    int32_t timeAdjustThresholdSeconds;    // +0x10 (signed game-clock seconds threshold)
    int32_t dwellSeconds;                   // +0x14 (station dwell in game-clock seconds; mapstart_DoorClose/startMapFunc subtract it after saving departure time; corpus domain 0, 6..32, 38, 1200)
    int32_t authoredTailWord18;             // +0x18 (raw authored payload; zero in all 1,080 static records)
    int32_t authoredTailWord1c;             // +0x1C (raw authored payload; includes 0x100 and low index-like values)
    int32_t authoredTailWord20;             // +0x20 (raw authored payload; zero in all 1,080 static records)
    int32_t doorSide;                       // +0x24 (conductor door-side selector: 0 or 1)
};
static_assert(sizeof(StationScheduleData) == 40,
              "StationScheduleData must be 40 bytes (0x28)");
static_assert(offsetof(StationScheduleData, arrivalHour) == 0x04,
              "StationScheduleData arrivalHour offset mismatch");
static_assert(offsetof(StationScheduleData, timeAdjustSeconds) == 0x08,
              "StationScheduleData timeAdjustSeconds offset mismatch");
static_assert(offsetof(StationScheduleData, rateDisplayValue) == 0x0C,
              "StationScheduleData rateDisplayValue offset mismatch");
static_assert(offsetof(StationScheduleData, timeAdjustThresholdSeconds) == 0x10,
              "StationScheduleData timeAdjustThresholdSeconds offset mismatch");
static_assert(offsetof(StationScheduleData, dwellSeconds) == 0x14,
              "StationScheduleData dwellSeconds offset mismatch");
static_assert(offsetof(StationScheduleData, doorSide) == 0x24,
              "StationScheduleData doorSide offset mismatch");

// ── StationEventGroupHeader (0x54 bytes) ──
// Static stage metadata returned by GetStageStationEventGrp. It is consumed by
// station initialization, not loaded as a raw map.dat station record.
struct StationEventGroupHeader {
    int32_t stationEventIds[16];    // +0x00..+0x3C
    int32_t unconsumedStagePayload40; // +0x40 (sole static stage word; fixed leaf producer and traced consumers leave it unread)
    int32_t roleSelector44;         // +0x44
    int32_t roleSelector48;         // +0x48
    int32_t roleSelector4C;         // +0x4C
    int32_t terminalSelector50;     // +0x50
};
static_assert(offsetof(StationEventGroupHeader, unconsumedStagePayload40) == 0x40,
              "StationEventGroupHeader +0x40 offset drift");
static_assert(sizeof(StationEventGroupHeader) == 84,
              "StationEventGroupHeader must be 84 bytes (0x54)");

// ── RouteTable parser ──
// Parses a RouteTable from raw bytes (entry 0 of map.dat).
// Format: i32 base-start-route ID, followed by complete 76-byte RouteTableEntry
// records; any non-record trailing bytes are preserved in RouteTable::tail.
struct RouteTable {
    int32_t baseStartRoute = -1;  // entry-0 prefix consumed by SetBaseStartRoute
    uint32_t count = 0;           // complete 0x4C records after the prefix
    std::vector<RouteTableEntry> entries;
    std::vector<uint8_t> tail;    // trailing entry bytes after complete records;
                                  // corpus has 0/4/8/12-byte tails, including
                                  // nonzero Tokaido/Yamanote variants

    float getRouteLength(int index) const {
        if (index < 0 || index >= (int)count) return 0.0f;
        return (entries[index].pointCount - 1) * 1.25f;  // GetRouteLength formula
    }
};

inline RouteTable parseRouteTable(const uint8_t* data, size_t dataSize) {
    RouteTable table;
    if (dataSize < 4) throw std::runtime_error("RouteTable: too small for base-start-route prefix");
    std::memcpy(&table.baseStartRoute, data, 4);
    const size_t payloadSize = dataSize - 4;
    table.count = static_cast<uint32_t>(payloadSize / sizeof(RouteTableEntry));
    const size_t completeSize = static_cast<size_t>(table.count) * sizeof(RouteTableEntry);
    table.entries.resize(table.count);
    std::memcpy(table.entries.data(), data + 4, table.count * sizeof(RouteTableEntry));
    table.tail.assign(data + 4 + completeSize, data + dataSize);
    return table;
}

// ── RailTable parser ──
// Parses the raw nested type-9 RailTable payload in areapacNN.dat. Unlike the
// line-level map.dat RouteTable, this payload has no count prefix;
// GameMappingDataMap derives RailTableMax from payload_size >> 4.
struct RailTable {
    uint32_t count = 0;
    std::vector<RailTableEntry> entries;
    std::vector<uint8_t> tail;

    // Interpolate 3D position along route between two RailTable indices
    // (trRilRoutePosToVector: walks RailTable between railTagStartIdx and railTagEndIdx)
    void interpolate(int railTagStart, int railTagEnd, float frac, float outPos[3]) const {
        if (railTagStart < 0 || railTagStart >= (int)count ||
            railTagEnd < 0 || railTagEnd >= (int)count) {
            outPos[0] = outPos[1] = outPos[2] = 0.0f;
            return;
        }
        const auto& a = entries[railTagStart];
        const auto& b = entries[railTagEnd];
        outPos[0] = a.x + (b.x - a.x) * frac;
        outPos[1] = a.y + (b.y - a.y) * frac;
        outPos[2] = a.z + (b.z - a.z) * frac;
    }

    // Get rail type (low 10 bits of +0x0E)
    uint16_t getRailType(int index) const {
        if (index < 0 || index >= (int)count) return 0;
        return entries[index].railTypeAndFlags & 0x3FF;
    }

    // Get cant angle in degrees (raw / 256.0)
    float getCantDeg(int index) const {
        if (index < 0 || index >= (int)count) return 0.0f;
        return entries[index].cantDegQ8 / 256.0f;
    }
};

inline RailTable parseRailTable(const uint8_t* data, size_t dataSize) {
    RailTable table;
    table.count = static_cast<uint32_t>(dataSize / sizeof(RailTableEntry));
    const size_t completeSize = static_cast<size_t>(table.count) * sizeof(RailTableEntry);
    table.entries.resize(table.count);
    if (completeSize != 0) {
        std::memcpy(table.entries.data(), data, completeSize);
    }
    table.tail.assign(data + completeSize, data + dataSize);
    return table;
}

// Parses the raw SubRailTable payload from an areapacNN.dat type-9 pair.
// Unlike RailTable, the payload has no count prefix; capacity is derived from
// its byte size. Any non-record suffix is retained verbatim because the
// loader's stride calculation does not assign it a field meaning.
struct SubRailTable {
    uint32_t count = 0;
    std::vector<SubRailTableEntry> entries;
    std::vector<uint8_t> tail;
};

inline SubRailTable parseSubRailTable(const uint8_t* data, size_t dataSize) {
    SubRailTable table;
    table.count = static_cast<uint32_t>(dataSize / sizeof(SubRailTableEntry));
    const size_t completeSize = static_cast<size_t>(table.count) * sizeof(SubRailTableEntry);
    table.entries.resize(table.count);
    if (completeSize != 0) {
        std::memcpy(table.entries.data(), data, completeSize);
    }
    table.tail.assign(data + completeSize, data + dataSize);
    return table;
}

struct SightTable {
    uint32_t count = 0;
    std::vector<SightTableEntry> entries;
    std::vector<uint8_t> tail;
};

inline SightTable parseSightTable(const uint8_t* data, size_t dataSize) {
    SightTable table;
    table.count = static_cast<uint32_t>(dataSize / sizeof(SightTableEntry));
    const size_t completeSize = static_cast<size_t>(table.count) * sizeof(SightTableEntry);
    table.entries.resize(table.count);
    if (completeSize != 0) {
        std::memcpy(table.entries.data(), data, completeSize);
    }
    table.tail.assign(data + completeSize, data + dataSize);
    return table;
}

struct SightTableIndexTable {
    uint32_t count = 0;
    std::vector<SightTableIndex> entries;
    std::vector<uint8_t> tail;
};

// GameMappingDataMap performs this in-place runtime fixup before rendering:
// pointer entries 1..N-1 identify sight records that terminate a rendered
// span, and the final sight record is always a terminator.  The raw parser
// leaves authored flags untouched; callers that cross the map-to-render
// boundary invoke this explicit, idempotent operation.
inline uint16_t sightRuntimeTerminatorFlags(uint16_t authoredFlags) {
    return static_cast<uint16_t>((authoredFlags & 0x7fffu) | 0x8000u);
}

inline void applySightRuntimeFixup(
    SightTable& sightTable, const SightTableIndexTable& sightPtrTable) {
    if (sightTable.entries.empty()) return;
    for (size_t i = 1; i < sightPtrTable.entries.size(); ++i) {
        const int32_t signedIndex = sightPtrTable.entries[i].sightSpanStartIndex;
        if (signedIndex <= 0 ||
            static_cast<size_t>(signedIndex) > sightTable.entries.size()) continue;
        const size_t previousIndex = static_cast<size_t>(signedIndex - 1);
        sightTable.entries[previousIndex].flags =
            sightRuntimeTerminatorFlags(
                sightTable.entries[previousIndex].flags);
    }
    sightTable.entries.back().flags =
        sightRuntimeTerminatorFlags(sightTable.entries.back().flags);
}

inline SightTableIndexTable parseSightTableIndexTable(const uint8_t* data, size_t dataSize) {
    SightTableIndexTable table;
    table.count = static_cast<uint32_t>(dataSize / sizeof(SightTableIndex));
    const size_t completeSize = static_cast<size_t>(table.count) * sizeof(SightTableIndex);
    table.entries.resize(table.count);
    if (completeSize != 0) {
        std::memcpy(table.entries.data(), data, completeSize);
    }
    table.tail.assign(data + completeSize, data + dataSize);
    return table;
}

struct OkiTable {
    uint32_t count = 0;
    std::vector<OkiTableEntry> entries;
    std::vector<uint8_t> tail;
};

inline OkiTable parseOkiTable(const uint8_t* data, size_t dataSize) {
    OkiTable table;
    table.count = static_cast<uint32_t>(dataSize / sizeof(OkiTableEntry));
    const size_t completeSize = static_cast<size_t>(table.count) * sizeof(OkiTableEntry);
    table.entries.resize(table.count);
    if (completeSize != 0) {
        std::memcpy(table.entries.data(), data, completeSize);
    }
    table.tail.assign(data + completeSize, data + dataSize);
    return table;
}

inline OkiPtrTable parseOkiPtrTable(const uint8_t* data, size_t dataSize) {
    OkiPtrTable table;
    const size_t count = dataSize / sizeof(uint32_t);
    const size_t completeSize = count * sizeof(uint32_t);
    table.entries.resize(count);
    if (completeSize != 0) {
        std::memcpy(table.entries.data(), data, completeSize);
    }
    table.tail.assign(data + completeSize, data + dataSize);
    return table;
}

inline WallModelTable parseWallModelTable(const uint8_t* data, size_t dataSize) {
    if (dataSize < sizeof(uint16_t)) {
        throw std::runtime_error("WallModelTable: too small for entry count");
    }
    WallModelTable table;
    std::memcpy(&table.entryCount, data, sizeof(table.entryCount));
    const size_t payloadBytes = static_cast<size_t>(table.entryCount) * sizeof(int16_t);
    if (payloadBytes > dataSize - sizeof(uint16_t)) {
        throw std::runtime_error("WallModelTable: data too small for entry count");
    }
    table.entries.resize(table.entryCount);
    if (payloadBytes != 0) {
        std::memcpy(table.entries.data(), data + sizeof(uint16_t), payloadBytes);
    }
    const size_t tailOffset = sizeof(uint16_t) + payloadBytes;
    table.tail.assign(data + tailOffset, data + dataSize);
    return table;
}

inline OkiModelTable parseOkiModelTable(const uint8_t* data, size_t dataSize) {
    if (dataSize < sizeof(uint16_t)) {
        throw std::runtime_error("OkiModelTable: too small for leading word");
    }
    OkiModelTable table;
    std::memcpy(&table.leadingWord, data, sizeof(table.leadingWord));
    table.rawSlotCount = static_cast<uint32_t>(dataSize / sizeof(int16_t));

    const size_t payloadBytes = dataSize - sizeof(uint16_t);
    const size_t completePayloadBytes = payloadBytes - (payloadBytes % sizeof(int16_t));
    const size_t entryCount = completePayloadBytes / sizeof(int16_t);
    table.entries.resize(entryCount);
    if (completePayloadBytes != 0) {
        std::memcpy(table.entries.data(), data + sizeof(uint16_t), completePayloadBytes);
    }
    table.tail.assign(data + sizeof(uint16_t) + completePayloadBytes, data + dataSize);
    return table;
}

// ── SigTriggerTable parser (_MapTrigMdlRinkData / sigtrig) ──
// Entry 7 of map.dat. Terminated by event_type == -1.
// Scanned by SetSigAnimData at 0x1C-byte stride.
struct SigTriggerTable {
    std::vector<SigTriggerEntry> entries;

    // Returns true if the given entry is a terminator (event_type == -1)
    static bool isTerminator(const SigTriggerEntry& e) { return e.eventType < 0; }

    // SetSigAnimData (0x213b88) matches the runtime EVENT_TAG against the
    // source RAIL_TRIG using the native 100.0f fixed-point comparison.  The
    // negative event_type record terminates the scan; entries after it are
    // not part of the runtime table even if raw capacity remains.
    const SigTriggerEntry* findRuntimeMatch(int32_t eventType, int32_t routeId,
                                            float routeDistance) const {
        const int targetDistance = static_cast<int>(routeDistance * 100.0f);
        for (const auto& entry : entries) {
            if (isTerminator(entry)) break;
            if (entry.eventType == eventType && entry.routeId == routeId &&
                static_cast<int>(entry.routeDistance * 100.0f) == targetDistance) {
                return &entry;
            }
        }
        return nullptr;
    }
};

inline SigTriggerTable parseSigTriggerTable(const uint8_t* data, size_t dataSize) {
    SigTriggerTable table;
    size_t offset = 0;
    while (offset + sizeof(SigTriggerEntry) <= dataSize) {
        SigTriggerEntry e;
        std::memcpy(&e, data + offset, sizeof(SigTriggerEntry));
        table.entries.push_back(e);
        if (SigTriggerTable::isTerminator(e)) break;
        offset += sizeof(SigTriggerEntry);
    }
    return table;
}

// ── EventTable parser (RAIL_TRIG array) ──
// The EventTable is an array of RAIL_TRIG entries (56 bytes each, 0x38 stride).
// Terminated by routeID == -1. Loaded from areapacNN.dat slot [6].
// Each entry embeds a route position at +0x08/+0x0C (routeID, dist).
struct EventTable {
    std::vector<RailTrigEntry> entries;

    // Find the RAIL_TRIG entry whose routeID matches, closest to a given route position.
    // (EvGetRailTrigVector: (param_1 - _EventTable) / 0x38 = array index)
    const RailTrigEntry* findbyRoute(int routeId, float dist) const {
        for (const auto& e : entries) {
            if (e.routeID == routeId && e.dist == dist) return &e;
            if (e.routeID < 0) break;  // terminator
        }
        return nullptr;
    }

    // Main normalized-event path only: a raw nonzero gate bypasses Taikou remap
    // in trEvInitMainEventTable. This does not describe setTrainEventTbl_sub,
    // which builds train-event tags without reading eventGate.
    bool hasTaikouBypass(const RailTrigEntry& e) const {
        return e.eventGate != 0;  // nonzero = bypass Taikou remap
    }

    // Main normalized-event path only: the raw gate is also an inclusion filter
    // for normalized EVENT_TAGs.
    bool isNormalizedEventEligible(const RailTrigEntry& e) const {
        return e.eventGate == 0;
    }
};

inline EventTable parseEventTable(const uint8_t* data, size_t dataSize) {
    EventTable table;
    size_t offset = 0;
    while (offset + sizeof(RailTrigEntry) <= dataSize) {
        RailTrigEntry e;
        std::memcpy(&e, data + offset, sizeof(RailTrigEntry));
        table.entries.push_back(e);
        if (e.routeID < 0) break;  // routeID == -1 = terminator
        offset += sizeof(RailTrigEntry);
    }
    return table;
}

// ── MapData: top-level map.dat parser ──
// Parses the 8-entry map.dat container and extracts known sub-tables.
struct MapData {
    RouteTable routeTable;       // entry 0: base-start ID + route centerline records
    RailModelTable railModelTable; // entry 3: short-count rail-model index table
    std::vector<PointPackRecord> pointPack; // entry 4: per-route branch masks
    std::vector<MapHeadRecord> mapHeads;    // entry 5: area boundaries
    EventTable eventTable;       // entry 6: RAIL_TRIG array
    SigTriggerTable sigTriggers; // entry 7: signal trigger model data (28-byte records)
    // Entries 1-2 are nested containers; raw copies retain bytes not yet assigned
    // a consumer-backed field layout.
    std::vector<DatContainer> nestedContainers;  // entries 1, 2 (nested DAT containers)
    std::vector<uint8_t> entry3Raw;
    std::vector<uint8_t> entry4Raw;
    std::vector<uint8_t> entry5Raw;
    std::vector<uint8_t> entry6Raw;

    bool hasRouteTable = false;
    bool hasSigTriggers = false;

    // Per-route cumulative chain meters (the routeChainMeter finalize walk):
    // the walk from chainOriginRoute() accumulating each route's length in
    // the fwd0-first (fwd1-fallback) order the station chain uses. This is
    // the bridge between the route space and the rail space: the native's
    // RouteposToRailpos (0x207bfc) converts a route position to its rail
    // index by walking from the ACTIVE PACK'S FIRST ROUTE and accumulating
    // route lengths — the RouteTable's railStartIdx is NOT the rail index
    // (on the Yamanote B map the two spaces disagree wildly: route 1651's
    // railStartIdx reads 25016 while its walk position is ~12481 m ≈ rail
    // 9985, inside areapac23's window 9566..11231). The raw-rail sampler
    // fallback indexes RailTable with the WALK-converted index.
    //
    // mutable: the live route walk (AreaRouteBinding::moveForward/
    // moveBackward, called through the const binding) extends the index
    // lazily — the cp-guided rebuild walk in startDiagramRun assigns only
    // the routes its FIXED point-bank walk visits; the event system
    // advances the point bank mid-run and the live walker then hops onto
    // routes the rebuild never saw (measured 2026-11-02, Yamanote d06: the
    // walker crossed r1134 d0.00 -> r1133 d103.46 with routeChainMeter[1133]
    // = -1 — the sampler's raw-rail fallback rejected every frame and the
    // whole 3D world blanked from that metre onward).
    mutable std::vector<float> routeChainMeter;

    // The forward-chain ORIGIN: the route containing the FIRST station zone's
    // lower rail with a valid forward link. The Yamanote A map's origin is
    // route 2 (contains head[0].lower = 0); the B map's main chain starts at
    // route 34 (contains head[0].lower = 64) — the low route ids 0..3 there
    // are siding stubs whose forward walks die after a few km (measured with
    // tools/map_probe.cpp: chain(2) ends at route 33 after 3836 m while
    // chain(34) covers the full 18352-rail axis). Resolving the origin from
    // head[0] picks the main chain on both variants. buildStationChainPositions
    // and routePositionAtChainMeters MUST walk the SAME chain or the chain
    // meters they exchange (the station positions vs the run's route
    // positions) disagree — the 2026-10-01 divergence sent the B run's pack
    // selection to a window that does not contain the run's route.
    static int chainOriginRoute(const MapData& lineMap) {
        if (!lineMap.mapHeads.empty() && lineMap.mapHeads[0].lowerBound >= 0) {
            const int axisHead = lineMap.mapHeads[0].lowerBound;
            for (uint32_t r = 0; r < lineMap.routeTable.count; ++r) {
                const RouteTableEntry& e = lineMap.routeTable.entries[r];
                if (axisHead >= e.railStartIdx && axisHead <= e.railEndIdx &&
                    (e.forwardLinkAlt0 >= 0 || e.forwardLinkAlt1 >= 0)) {
                    return static_cast<int>(r);
                }
            }
        }
        return 2;
    }

    // Finalize: compute routeChainMeter (once per map load).
    void buildChainMeterIndex() {
        routeChainMeter.assign(routeTable.count, -1.0f);
        if (routeTable.count == 0 || routeTable.entries.empty()) return;
        std::vector<bool> seen(routeTable.count, false);
        float acc = 0.0f;
        int cur = chainOriginRoute(*this);
        while (cur >= 0 && static_cast<size_t>(cur) < routeTable.count &&
               !seen[cur]) {
            seen[cur] = true;
            routeChainMeter[static_cast<size_t>(cur)] = acc;
            const RouteTableEntry& e =
                routeTable.entries[static_cast<size_t>(cur)];
            acc += static_cast<float>(e.pointCount - 1) * 1.25f;
            // Transition edge to the successor (ROUTE_TAG +0x44/+0x48 — the
            // field RilForwordRoute consumes at every hop). Without it the
            // chain index runs short of both the live cursor and the
            // authored railStartIdx*1.25 rail-space by the sum of all edges
            // (~238 m on the Yamanote B loop): station chains, stop
            // distances and pack-window keys all skew by that amount.
            const int nxt = (e.forwardLinkAlt0 >= 0) ? e.forwardLinkAlt0
                                                     : e.forwardLinkAlt1;
            if (nxt >= 0) {
                const float edge =
                    (e.forwardLinkAlt0 >= 0) ? e.cantDivA : e.cantDivB;
                if (edge > 0.0f && std::isfinite(edge)) acc += edge;
            }
            cur = nxt;
        }
        // (2026-10-02) The branch fixpoint pass: the fwd1 branches (the
        // passing loops / adjacent tracks — 2893 of 3153 routes on the
        // Yamanote B map) inherit their meter from the nearest ASSIGNED
        // feeder route (the route whose forward link reaches them), iterated
        // to fixpoint. The main chain's meters stay exact; the branch routes
        // get the run meters their physical positions imply — the taikou
        // crossing events on the adjacent tracks resolve to real run meters
        // (the 201 crossings read -1 before this pass).
        inheritBranchMeters();
    }

    // (2026-10-15) The branch fixpoint pass, factored out of
    // buildChainMeterIndex so the per-run path rebuild (the cp-guided main
    // walk in startDiagramRun) can reuse it: the off-path branch routes
    // (the passing loops / adjacent tracks) inherit their meter from the
    // nearest ASSIGNED feeder route, iterated to fixpoint. The main chain's
    // meters stay exact; the branch routes get the run meters their
    // physical positions imply.
    void inheritBranchMeters() {
        const size_t n = routeTable.count;
        std::vector<float> len(n, 0.0f);
        for (size_t r = 0; r < n; ++r)
            len[r] = static_cast<float>(routeTable.entries[r].pointCount - 1) *
                     1.25f;
        // The feeders of every route, in ascending feeder index: the routes whose forward link reaches it (a route linking to
        // the same target through both links is ONE feeder). The sweep below visits the same (r, p) pairs in the same order as
        // the all-pairs scan it replaces (p ascending, the first assigned feeder wins, assignments are visible to later routes
        // of the same sweep), so the result is bit-identical; the all-pairs scan was O(routes^2) per sweep (3153 routes on the
        // Yamanote B map: ~0.5 s per call on the Windows lane, called twice per run start).
        std::vector<uint32_t> feederStart(n + 1, 0);
        std::vector<uint32_t> feeders;
        {
            std::vector<uint32_t> cnt(n + 1, 0);
            auto linkTarget = [&](int link) -> long { return (link >= 0 && static_cast<size_t>(link) < n) ? link : -1; };
            for (size_t p = 0; p < n; ++p) {
                const auto& pe = routeTable.entries[p];
                const long a0 = linkTarget(pe.forwardLinkAlt0);
                const long a1 = linkTarget(pe.forwardLinkAlt1);
                if (a0 >= 0) ++cnt[static_cast<size_t>(a0)];
                if (a1 >= 0 && a1 != a0) ++cnt[static_cast<size_t>(a1)];
            }
            for (size_t r = 0; r < n; ++r) feederStart[r + 1] = feederStart[r] + cnt[r];
            feeders.resize(feederStart[n]);
            std::vector<uint32_t> fill(feederStart.begin(), feederStart.end() - 1);
            for (size_t p = 0; p < n; ++p) {
                const auto& pe = routeTable.entries[p];
                const long a0 = linkTarget(pe.forwardLinkAlt0);
                const long a1 = linkTarget(pe.forwardLinkAlt1);
                if (a0 >= 0) feeders[fill[static_cast<size_t>(a0)]++] = static_cast<uint32_t>(p);
                if (a1 >= 0 && a1 != a0) feeders[fill[static_cast<size_t>(a1)]++] = static_cast<uint32_t>(p);
            }
        }
        for (int iter = 0; iter < 64; ++iter) {
            bool changed = false;
            for (size_t r = 0; r < n; ++r) {
                if (routeChainMeter[r] >= 0.0f) continue;
                // the feeders: the routes linking forward to r
                for (uint32_t fi = feederStart[r]; fi < feederStart[r + 1]; ++fi) {
                    const size_t p = feeders[fi];
                    if (routeChainMeter[p] < 0.0f) continue;
                    const auto& pe = routeTable.entries[p];
                    // Include the branch's transition edge: the walker
                    // consumes it between p's end and r's start, so the
                    // branch's chain start sits edge metres later.
                    const float bEdge =
                        (pe.forwardLinkAlt0 >= 0 &&
                         static_cast<size_t>(pe.forwardLinkAlt0) == r)
                            ? pe.cantDivA
                            : pe.cantDivB;
                    routeChainMeter[r] = routeChainMeter[p] + len[p] +
                                         ((bEdge > 0.0f &&
                                           std::isfinite(bEdge))
                                              ? bEdge
                                              : 0.0f);
                    changed = true;
                    break;
                }
            }
            if (!changed) break;
        }
    }
};

inline MapData parseMapData(const DatContainer& container) {
    MapData md;
    if (container.entryCount < 1) return md;

    // Entry 0: base-start-route prefix + RouteTable records (76 bytes each).
    auto entry0 = container.getEntryData(0);
    if (!entry0.empty()) {
        try {
            md.routeTable = parseRouteTable(entry0.data(), entry0.size());
            md.hasRouteTable = true;
        } catch (...) {
            // Not a RouteTable or corrupt — skip
        }
    }

    // Entries 1, 2: nested DAT containers
    for (uint32_t i : {1u, 2u}) {
        if (i < container.entryCount && container.isNestedDat(i)) {
            try {
                md.nestedContainers.push_back(getNestedContainer(container, i));
            } catch (...) {
                // skip corrupt nested containers
            }
        }
    }

    // Entry 7: SigTriggerTable (_MapTrigMdlRinkData / sigtrig, 28-byte records)
    if (container.entryCount > 7) {
        auto entry7 = container.getEntryData(7);
        if (!entry7.empty()) {
            md.sigTriggers = parseSigTriggerTable(entry7.data(), entry7.size());
            md.hasSigTriggers = true;
        }
    }

    // Entries 3-6: consumer-backed map tables. Preserve raw bytes alongside
    // typed views because RailModelTable has an unread tail and MapHead/
    // EventTable still contain explicit unknown fields.
    if (container.entryCount > 3) {
        md.entry3Raw = container.getEntryData(3);
        if (!md.entry3Raw.empty()) {
            try {
                md.railModelTable = parseRailModelTable(md.entry3Raw.data(), md.entry3Raw.size());
            } catch (...) {
                // Keep raw bytes if this entry is a variant or malformed.
            }
        }
    }
    if (container.entryCount > 4) {
        md.entry4Raw = container.getEntryData(4);
        if (!md.entry4Raw.empty()) {
            try {
                md.pointPack = parsePointPack(md.entry4Raw.data(), md.entry4Raw.size());
            } catch (...) {
                // Keep raw bytes if this entry is a variant or malformed.
            }
        }
    }
    if (container.entryCount > 5) {
        md.entry5Raw = container.getEntryData(5);
        if (md.entry5Raw.size() >= sizeof(MapHeadRecord) &&
            md.entry5Raw.size() % sizeof(MapHeadRecord) == 0) {
            md.mapHeads.resize(md.entry5Raw.size() / sizeof(MapHeadRecord));
            std::memcpy(md.mapHeads.data(), md.entry5Raw.data(), md.entry5Raw.size());
        }
    }
    if (container.entryCount > 6) {
        md.entry6Raw = container.getEntryData(6);
        if (md.entry6Raw.size() >= sizeof(RailTrigEntry)) {
            try {
                md.eventTable = parseEventTable(md.entry6Raw.data(), md.entry6Raw.size());
            } catch (...) {
                // Keep raw bytes if this entry is a variant or malformed.
            }
        }
    }

    return md;
}

// ── AreaPackData: areapacNN.dat parser ──
// The real area-pack outer DAT has four entries. Entry 0 begins with the
// four-byte RailStart value and then a nested type-9 DAT with nine entries:
//   nested [0] raw RouteTableEntry array (76-byte records)
//   nested [1] raw RailTableEntry array (16-byte records)
//   nested [2] raw SubRailTableEntry array (16-byte records)
// The remaining nested pairs are Sight/Oki scenery resources documented in
// BLOCK_J; this parser retains the three geometry tables needed by the
// clean-room route layer. The legacy MapHead/EventTable fields remain a
// compatibility fallback for callers that provide an older flattened shape.
struct AreaRouteTable {
    uint32_t count = 0;
    std::vector<RouteTableEntry> entries;
    std::vector<uint8_t> tail;
};

inline AreaRouteTable parseAreaRouteTable(const uint8_t* data, size_t dataSize) {
    AreaRouteTable table;
    table.count = static_cast<uint32_t>(dataSize / sizeof(RouteTableEntry));
    const size_t completeSize = static_cast<size_t>(table.count) * sizeof(RouteTableEntry);
    table.entries.resize(table.count);
    if (completeSize != 0) {
        std::memcpy(table.entries.data(), data, completeSize);
    }
    table.tail.assign(data + completeSize, data + dataSize);
    return table;
}

struct AreaPackData {
    int32_t railStart = -1;
    AreaRouteTable routeTable;
    RailTable railTable;
    SubRailTable subRailTable;
    SightTable sightTable;
    SightTableIndexTable sightPtrTable;
    SightTable sightTable2;
    SightTableIndexTable sightPtrTable2;
    OkiTable okiTable;
    OkiPtrTable okiPtrTable;
    OkiModelTable okiModelTable;
    WallModelTable wallModelTable;
    bool hasSceneryTables = false;

    // Compatibility fallback for a pre-normalized/legacy area container.
    std::vector<MapHeadRecord> mapHeads;
    EventTable eventTable;
};

// ── Sight wall model resolution (trRilRendWall2 hop) ──
// The original's trRilRendSight (0x206fbc caller) passes the SIGHT_TAG flags'
// LOW 12 BITS as the wall type; trRilRendWall2 (0x206b0c) resolves
//   idx = ((wallType - 2) >> 1) + 2
//   modelId = WallModelTable[idx]        (bounds: idx < entryCount)
// and renders the PDB catalog model modelId DIRECTLY through
// _OkiModelDatTag[modelId*8] / _AssembleOkiModelTable[modelId] — there is NO
// OkiModelTable remap hop (that remap is what trRilRendOki uses for placed
// objects). Negative model ids are rejected (the original's `-1 < iVar5`).
//
// CORPUS VERIFIED 2026-09-23 (all 4 lines, 218 packs, 3,071,616 wall
// spans): every span resolves to a real catalog model; ZERO dead. The
// 2026-08-12p "hop is genuinely dead / 0xFFFF" verdict tested the
// OkiModelTable remap table, not this chain — it is refuted. Resolved
// shapes: the 10.2 m x 0.5 m x 0.08 m curb box (every line; yamanote
// 0x029c, osaka 0x01d2, tokaido 0x000f, chuo 0x032d), the 3.0 m x 1.0 m x
// 10.2 m panel (chuo 0x014e, areapac03-06), and zero-width degenerate
// quads (chuo 0x0334/0x0335 — invisible, exactly as authored).
// Returns -1 when the hop is out of bounds / negative (the original skips
// the draw) or, when modelCatalogSize >= 0, when the id exceeds the
// loaded PDB catalog (the clean-room stand for the original's
// DAT_HEAD-null gate).
inline int resolveWallModel(const AreaPackData& ap, uint16_t wallType,
                            int modelCatalogSize = -1) {
    // The caller (trRilRendSight) passes flags' low 12 bits (<<0x12 >> 0x12);
    // SightWallSpan keeps 14 — mask to the original's input width.
    const uint16_t wt = wallType & 0xfffu;
    const int idx = ((static_cast<int>(wt) - 2) >> 1) + 2;
    if (idx < 0 || static_cast<size_t>(idx) >= ap.wallModelTable.entries.size())
        return -1;
    const int model = ap.wallModelTable.entries[idx];
    if (model < 0) return -1;
    if (modelCatalogSize >= 0 && model >= modelCatalogSize) return -1;
    return model;
}

// The wall model's box: the catalog record's slot0 vertex cloud — 8 rows of
// {f32 x, f32 y, f32 z, f32 w(=1.0)}, the box's 8 corners (4 at the +y layer,
// 4 at the -y layer; verified on yamanote/chuo/osaka/tokaido wall models).
// Returns false when the record is not the 8-vertex shape (the caller keeps
// the flat-strip fallback). `out` receives 8 x xyz in record order.
inline bool decodeWallModelBox(const DatContainer& catalog, int modelId,
                               std::array<float, 24>* out) {
    if (!out || modelId < 0 ||
        static_cast<size_t>(modelId) >= catalog.entryCount)
        return false;
    const DatEntry& e = catalog.entries[static_cast<size_t>(modelId)];
    if (e.size < 0x30) return false;
    const uint8_t* rec = catalog.data + e.offset;
    uint32_t off = 0, sz = 0;
    std::memcpy(&off, rec + 0x08, 4);
    std::memcpy(&sz, rec + 0x0C, 4);
    if (sz != 128 || off + 128 > e.size) return false;
    bool sane = true;
    for (int v = 0; v < 8 && sane; ++v) {
        for (int c = 0; c < 3; ++c) {
            float f = 0.0f;
            std::memcpy(&f, rec + off + (size_t)v * 16 + (size_t)c * 4, 4);
            if (f != f || std::fabs(f) > 400.0f) { sane = false; break; }
            (*out)[v * 3 + c] = f;
        }
    }
    return sane;
}

// ── Sight-table wall spans (trRilRendWall2) ──
// The sight record's railTagOffsetUnits indexes the combined area-pack
// 16-byte record stream [RailTable (0..railCount), SubRailTable
// (railCount..railCount+subRailCount)] — in every shipped pack 100% of
// wall spans start in the subrail zone, and every span's end lies
// inside the combined stream (corpus-locked). The span's polyline xyz
// is therefore real authored geometry: the referenced records' x/y/z.
// The wallType → WallModelTable model hop RESOLVES on the shipped corpus
// (resolveWallModel, 2026-09-23 audit: all 4 lines, 218 packs, 100% of
// spans), so the renderer draws the resolved PDB box along the span.
struct SightWallSpan {
    int32_t startRecord;   // combined stream record index (inclusive)
    int32_t endRecord;     // exclusive
    uint16_t wallType;     // low-14-bit authored type (bit 14 = wall flag)
    float height;          // kSightWallStandInHeight (no authored height)
};

// The original's per-type mesh comes from the RESOLVED model, not a
// constant: trRilRendWall2 @0x00206b0c draws the PDB model at
// WallModelTable[((wallType-2)>>1)+2] through _OkiModelDatTag (direct
// catalog id — see resolveWallModel above). The 2026-08-12p "genuinely
// dead / 0xFFFF" verdict and its 08-12r scope correction both tested the
// OkiModelTable REMAP table (trRilRendOki's hop), not this chain; the
// 2026-09-23 corpus audit (all 4 lines, 218 packs, 3,071,616 spans)
// refutes them: every span resolves, zero dead. The resolved curb box
// spans y [-0.48, +0.02] local (0.5 m, hanging BELOW the span record —
// the model's own extent IS the authored height); the chuo 0x014e panel
// spans y [-1.51, -0.50] x [0, 3.01]; chuo 0x0334/0x0335 are zero-width
// (invisible, exactly as authored).
//
// kSightWallStandInHeight: the FLAT-STRIP fallback height, used only when
// the chain misses (corpus: never). Sized to the resolved curb (0.5 m,
// hanging below the span point — buildWallStripQuads extrudes downward),
// not the retired 2026-08-12p 2.0 m upward stand-in, which sat 2 m too
// high against the original's deck-edge curb. The old per-type formula
// (sightWallHeightForType) remains retired: it read MODEL-INDEX bits as a
// height field and saturated the cap on the only shipped Yamanote type.
//
// ── Vertical placement (2026-08-12r, VERIFIED CORRECT, do not "fix") ──
// The wall span's y comes from the referenced Rail/SubRail record and is
// typically rail_y + 5.50 m. That is AUTHORED, not a defect:
//   * trRilRendWall2 @0x00206b0c places the model at the record's raw x/y/z
//     (lines 55-57 / 73-75); its only offset is the rotated (0,0,5.0) ALONG
//     the path. There is no y term in the original's placement at all.
//   * yamanotea_d/areapac16 (the 4500 m pose's pack) has a dead-flat rail
//     table (y == -4.0000 on all 1790 records) yet all 20217 wall-span points
//     across all 112 sight slots sit at exactly -4.00 + 5.50. Flat track,
//     full offset => not terrain-following elevation.
//   * Only 1149 of that pack's 7742 SubRail records carry the offset (5947
//     are at exactly grade), so it is not a whole-table datum/decode shift
//     either — the wall spans select the offset subset by authoring intent.
//   * The +5.50 mode holds line-independently: 82.9% (yamanote), 78.7%
//     (chuo), 75.3% (osaka), 90.8% (tokaido) of sight slots, with a real
//     spread from ~0 to ~+10 m on the rest.
// The camera side is ruled out too: the original's cab eye offset is the
// authored `_DefaultEyePos` @0x006d5620 (y 2.20/2.38/2.48/2.64/2.80/3.10/
// 3.32/3.50, z 1.30) / `_CockpitEyePos` @0x006d56a0 (0, 2.25, 2.0), written
// by _GLOBAL__sub_I_ViewType @0x00185208 and applied in GameViewProc
// @0x001dc358 — i.e. ~2-3.5 m above the track, so the original also renders
// these walls above the driver's eye. Locked by
// tests/map_data_test.cpp: test_sight_wall_elevation_datum().
// (2026-08-12t: those tables are now actually WIRED — the clean-room cab eye
// is rail + 2.25 m, no longer the 3.0 stand-in this note was written against,
// which makes the walls sit 3.25 m rather than 2.5 m above the eye. The
// conclusion is unchanged and gets slightly stronger. Also corrected there:
// the tables' z is a BACKWARD offset, not the "forward offset" earlier notes
// claimed — see src/render/scene_camera.h.)
inline constexpr float kSightWallStandInHeight = 0.5f;

inline std::vector<SightWallSpan> collectSightWallSpans(
    const AreaPackData& ap) {
    std::vector<SightWallSpan> out;
    const uint32_t combined = ap.railTable.count + ap.subRailTable.count;
    auto scan = [&](const SightTable& t) {
        for (const SightTableEntry& e : t.entries) {
            if (!e.isWall() || e.railTagCount <= 0) continue;
            const int32_t start = static_cast<int32_t>(e.railTagOffsetUnits);
            const int32_t end = start + static_cast<int32_t>(e.railTagCount);
            if (start < 0 || end <= start ||
                static_cast<uint32_t>(end) > combined) {
                continue;
            }
            SightWallSpan s;
            s.startRecord = start;
            s.endRecord = end;
            s.wallType = e.wallType();
            s.height = kSightWallStandInHeight;
            out.push_back(s);
        }
    };
    scan(ap.sightTable);
    scan(ap.sightTable2);
    return out;
}

// ── The native sight-run walk (rend_map_0 @0x0020948c / trRilRendSight
//    @0x00206f3c) ──
//
// `collectSightWallSpans` above flattens BOTH sight tables end to end. That
// is not what the original does, and the difference is the whole of the
// 2026-08-12p defect. SightTable is not a flat list of the pack's walls: it
// is a directory of ~100 PER-CELL VISIBILITY RUNS, one run per 16 RailTable
// records (100 slots x 16 = 1600 vs a pack's 1606-1774 rails, so the slot
// index is PACK-LOCAL, and the `< SightPtrTableMax` guard really does fire
// near a pack's tail). `rend_map_0` picks exactly ONE run — slot
// `(railCursor >> 4) - 3`, clamped at 0 — and `trRilRendSight` walks it from
// `SightTable[SightPtrTable[slot]]` until a record carries the bit-15
// terminator. GameMappingDataMap stamps that terminator on the record BEFORE
// each run start (`iVar14 = *piVar6 + 0x1fffffff`, i.e. ptr-1), so the runs
// partition the table; `applySightRuntimeFixup` is the port of that stamp
// and must be applied before walking.
//
// Runs overlap in CONTENT — a wall visible from several cells is listed once
// per cell — so the flat scan sees each wall ~13 times. Measured on the
// shipped corpus (tools/wall_quad_probe.cpp): 19,830 flat spans in Yamanote
// areapac09 collapse to 1,967 distinct ones (90.1% duplicates), and after
// the nearest-first sort the 256-strip render budget resolved to just 19
// DISTINCT walls. Walking one run instead yields 78-143 spans (mean 101)
// with ZERO duplicates — under the budget, so the cap no longer binds.
//
// RendMap @0x00209784 selects rend_map_0 XOR rend_map_1 by `_RunDir`; it
// never draws both tables in one frame. `reversePass` selects the pair the
// forward-running (`_RunDir >= 1`) rend_map_0 path uses.
inline std::vector<SightWallSpan> collectSightWallSpansForRail(
    const AreaPackData& ap, int railCursor, bool reversePass = true) {
    std::vector<SightWallSpan> out;
    const SightTable& sight =
        reversePass ? ap.sightTable : ap.sightTable2;
    const SightTableIndexTable& ptrs =
        reversePass ? ap.sightPtrTable : ap.sightPtrTable2;
    if (sight.entries.empty() || ptrs.entries.empty()) return out;

    int64_t slot = reversePass
        ? (static_cast<int64_t>(railCursor < 0 ? 0 : railCursor) >> 4) - 3
        : ((static_cast<int64_t>(railCursor) +
            (railCursor < 0 ? 15 : 0)) >> 4) + 2;
    if (slot < 0) slot = 0;
    if (slot >= static_cast<int64_t>(ptrs.entries.size())) return out;
    const int32_t start =
        ptrs.entries[static_cast<size_t>(slot)].sightSpanStartIndex;
    if (start < 0 || static_cast<size_t>(start) >= sight.entries.size()) {
        return out;
    }

    const uint32_t combined = ap.railTable.count + ap.subRailTable.count;
    for (size_t i = static_cast<size_t>(start); i < sight.entries.size(); ++i) {
        const SightTableEntry& e = sight.entries[i];
        if (e.isWall() && e.railTagCount > 0) {
            const int32_t s = static_cast<int32_t>(e.railTagOffsetUnits);
            const int32_t end = s + static_cast<int32_t>(e.railTagCount);
            if (s >= 0 && end > s && static_cast<uint32_t>(end) <= combined) {
                SightWallSpan w;
                w.startRecord = s;
                w.endRecord = end;
                w.wallType = e.wallType();
                w.height = kSightWallStandInHeight;
                out.push_back(w);
            }
        }
        if ((e.flags & 0x8000u) != 0) break;   // run terminator
    }
    return out;
}

// The SUB-RAIL half of the same sight run (trRilRendSight @0x00206f3c's
// bit14-clear branch): the bit14-clear SIGHT_TAG entries carry
// {railTag-relative index, railTagCount} and are drawn by
// trRilRendRailSub as the SAME rail-model cells along `railTagCount`
// records, white-tinted (WinSetDBBaseColorF(128,128,128,128)), with the
// same LOD bands/steps as the main rail pass. The wall collector above
// keeps the bit14-set branch; this one keeps the clear branch so both
// halves of the original's sight walk render.
inline std::vector<SightWallSpan> collectSubRailSpansForRail(
    const AreaPackData& ap, int railCursor, bool reversePass = true) {
    std::vector<SightWallSpan> out;
    const SightTable& sight =
        reversePass ? ap.sightTable : ap.sightTable2;
    const SightTableIndexTable& ptrs =
        reversePass ? ap.sightPtrTable : ap.sightPtrTable2;
    if (sight.entries.empty() || ptrs.entries.empty()) return out;
    int64_t slot =
        reversePass
            ? (static_cast<int64_t>(railCursor < 0 ? 0 : railCursor) >> 4) - 3
            : ((static_cast<int64_t>(railCursor) +
                (railCursor < 0 ? 15 : 0)) >> 4) + 2;
    if (slot < 0) slot = 0;
    if (slot >= static_cast<int64_t>(ptrs.entries.size())) return out;
    const int32_t start =
        ptrs.entries[static_cast<size_t>(slot)].sightSpanStartIndex;
    if (start < 0 || static_cast<size_t>(start) >= sight.entries.size()) {
        return out;
    }
    for (size_t i = static_cast<size_t>(start); i < sight.entries.size(); ++i) {
        const SightTableEntry& e = sight.entries[i];
        if (!e.isWall() && e.railTagCount > 0) {
            SightWallSpan w;
            w.startRecord = static_cast<int32_t>(e.railTagOffsetUnits);
            w.endRecord =
                w.startRecord + static_cast<int32_t>(e.railTagCount);
            w.wallType = 0;
            w.height = 0.0f;
            out.push_back(w);
        }
        if ((e.flags & 0x8000u) != 0) break;   // run terminator
    }
    return out;
}

// Resolve a span's authored path into world-space xyz (3 floats per
// point, downsampled to at most maxPoints), one point per referenced
// 16-byte record (1.25 m pitch).
inline void appendWallSpanPath(const AreaPackData& ap,
                               const SightWallSpan& span,
                               std::vector<float>& xyz, size_t maxPoints) {
    const uint32_t railCount = ap.railTable.count;
    const auto& rail = ap.railTable.entries;
    const auto& sub = ap.subRailTable.entries;
    const int32_t n = span.endRecord - span.startRecord;
    if (n <= 0 || maxPoints == 0) return;
    const size_t stride =
        (static_cast<size_t>(n) + maxPoints - 1) / maxPoints;
    for (int32_t i = 0; i < n; i += static_cast<int32_t>(stride)) {
        const uint32_t u =
            static_cast<uint32_t>(span.startRecord) +
            static_cast<uint32_t>(i);
        if (u < railCount) {
            xyz.push_back(rail[u].x);
            xyz.push_back(rail[u].y);
            xyz.push_back(rail[u].z);
        } else {
            const size_t s = static_cast<size_t>(u - railCount);
            if (s < sub.size()) {
                // The sight-window subrail records carry an authored +5.5 m
                // y lift over the rail level (see the matching note in the
                // renderer's sub-rail resolve); the original's wall meshes
                // sit at the track level, so the lift is dropped here too —
                // the unlifted y floated the wall strips into the sky (the
                // brown wedges crossing the view).
                xyz.push_back(sub[s].x);
                xyz.push_back(sub[s].y - 5.5f);
                xyz.push_back(sub[s].z);
            }
        }
    }
}

inline AreaPackData parseAreaPack(const DatContainer& container) {
    AreaPackData ap;
    if (container.entryCount > 0) {
        auto entry0 = container.getEntryData(0);
        if (entry0.size() >= 12) {
            std::memcpy(&ap.railStart, entry0.data(), sizeof(ap.railStart));
            uint32_t nestedMagic = 0;
            std::memcpy(&nestedMagic, entry0.data() + 4, sizeof(nestedMagic));
            if (nestedMagic == kDatMagic) {
                DatContainer scenery = parseDat(entry0.data() + 4, entry0.size() - 4);
                if (scenery.entryCount >= 3) {
                    auto routeData = scenery.getEntryData(0);
                    auto railData = scenery.getEntryData(1);
                    auto subRailData = scenery.getEntryData(2);
                    ap.routeTable = parseAreaRouteTable(routeData.data(), routeData.size());
                    ap.railTable = parseRailTable(railData.data(), railData.size());
                    ap.subRailTable = parseSubRailTable(subRailData.data(), subRailData.size());
                    if (scenery.entryCount > 3) {
                        auto sightData = scenery.getEntryData(3);
                        ap.sightTable = parseSightTable(sightData.data(), sightData.size());
                    }
                    if (scenery.entryCount > 4) {
                        auto sightPtrData = scenery.getEntryData(4);
                        ap.sightPtrTable = parseSightTableIndexTable(
                            sightPtrData.data(), sightPtrData.size());
                    }
                    if (scenery.entryCount > 5) {
                        auto sightData2 = scenery.getEntryData(5);
                        ap.sightTable2 = parseSightTable(sightData2.data(), sightData2.size());
                    }
                    if (scenery.entryCount > 6) {
                        auto sightPtrData2 = scenery.getEntryData(6);
                        ap.sightPtrTable2 = parseSightTableIndexTable(
                            sightPtrData2.data(), sightPtrData2.size());
                    }
                    if (scenery.entryCount > 7) {
                        auto okiData = scenery.getEntryData(7);
                        ap.okiTable = parseOkiTable(okiData.data(), okiData.size());
                    }
                    if (scenery.entryCount > 8) {
                        auto okiPtrData = scenery.getEntryData(8);
                        ap.okiPtrTable = parseOkiPtrTable(okiPtrData.data(), okiPtrData.size());
                    }
                    // GameMappingDataMap @0x001eeabc stamps the bit-15 run
                    // terminator onto the record BEFORE each SightPtrTable
                    // entry point as part of mapping the pack, so a mapped
                    // pack always carries it. `collectSightWallSpansForRail`
                    // walks to that terminator and would otherwise run to
                    // the end of the table; applying the fixup here keeps
                    // "parsed pack" == "mapped pack" for every consumer.
                    applySightRuntimeFixup(ap.sightTable, ap.sightPtrTable);
                    applySightRuntimeFixup(ap.sightTable2, ap.sightPtrTable2);
                    ap.hasSceneryTables = true;
                }
            }
        }
    }

    // The outer area-pack directory uses entry 2 for the Oki model remap
    // table: one leading word followed by signed-short consumer slots.
    if (container.entryCount > 2) {
        auto okiModelData = container.getEntryData(2);
        if (!okiModelData.empty()) {
            ap.okiModelTable = parseOkiModelTable(okiModelData.data(), okiModelData.size());
        }
    }

    // The outer area-pack directory uses entry 3 for the wall-model index
    // table: count header, signed-short model IDs, then an authored tail.
    if (container.entryCount > 3) {
        auto wallData = container.getEntryData(3);
        if (!wallData.empty()) {
            ap.wallModelTable = parseWallModelTable(wallData.data(), wallData.size());
        }
    }

    // Compatibility fallback for callers that pass a flattened/legacy shape.
    for (uint32_t i = 0; i < container.entryCount; ++i) {
        auto data = container.getEntryData(i);
        if (data.empty()) continue;
        if (i == 5 && data.size() >= 16) {
            size_t count = data.size() / sizeof(MapHeadRecord);
            if (count > 0 && count < 10000) {
                ap.mapHeads.resize(count);
                std::memcpy(ap.mapHeads.data(), data.data(), count * sizeof(MapHeadRecord));
            }
        }
        if (i == 6 && data.size() >= sizeof(RailTrigEntry)) {
            ap.eventTable = parseEventTable(data.data(), data.size());
        }
    }
    return ap;
}

// ── Oki placement resolution (2026-08-12d) ──
// `trRilRendOki` (0x206ff5) resolves a placed-object record in two hops, and
// the second hop was missing from every earlier reading of this table:
//
//     uVar10 = okiEntry.modelIndex & 0x7fff;          // NOT a catalog index
//     if (uVar10 == 0x7fff) skip;                     // authored empty slot
//     if (uVar10 >= _OkiModelTableMax) skip;
//     iVar11 = (short)OkiModelTable[uVar10];          // <- the real model id
//     if (iVar11 < 0 || iVar11 >= _OkiModelMax) skip;
//     ... _OkiModelDatTag[iVar11 * 8]                 // PDB catalog record
//
// `OkiModelTable` is the outer area-pack entry-2 remap (11k-15k signed
// shorts), so raw modelIndex values in the 9k-22k band are exactly what the
// consumer expects — they are remap slots, not catalog slots. Routed through
// the remap on the shipped corpus the resolved ids land in [0, catalogSize):
// yamanotea_d/areapac00 max 149 of 150, tokaido_n/areapac16 max 323 of 324,
// chuoa_d/areapac03 max 685 of 686 — zero out-of-range, zero negative.
// ── Area-pack window selection (shared by run init and the in-run swap) ──
//
// Each areapacNN.dat is a SLIDING WINDOW over the line's global rail axis
// ([railStart, railStart + railTable.count)). The windows OVERLAP by roughly
// half a window (Yamanote: starts step ~430 rails, spans ~1700), so "the
// first window that contains the rail" leaves the train sitting in the tail
// of a pack whose authored content has long since ended — measured headlessly
// in tests/area_object_visibility_test.cpp: at rail 1469 the first containing
// window (areapac01, 0..1672) has ZERO placements in frustum while
// areapac03/04 have 561/553.
//
// 2026-08-12f answered that with "the NEWEST window that has begun". That is
// ALSO wrong, by one window step in the other direction — falsified
// 2026-08-13d by counting placements near the CAMERA (the frustum metric the
// earlier pass used is too coarse: a content band 250 m ahead still fills a
// forward-looking frustum). A pack's authored placements do not fill its
// window; they occupy a band starting ~470 rails after railStart and ending
// ~500 rails before its end — i.e. the MIDDLE of the window, with the content
// centroid within ~170 rails of the window centre on every line sampled:
//
//   osakaa_d areapac06 window 2188..4230  content rails 2680..3732 (mean 3181)
//            areapac07 window 2726..4679  content rails 3134..4302 (mean 3729)
//            areapac08 window 3192..5097  content rails 3696..4688 (mean 4208)
//            areapac09 window 3699..5618  content rails 4167..5111 (mean 4684)
//
// So at rail 3851 "newest begun" picks areapac09, whose nearest placement is
// ~400 m AHEAD: 0 placements within 400 m of the camera, against 195 within
// 100 m for areapac08. Live A/B confirmed it (the Osaka run-init frame shows
// a distant cluster over an empty near field; the Tokaido frame went from a
// dense station scene to near-empty).
//
// The rule is therefore: among the windows that CONTAIN the rail, the one
// whose centre is nearest — an O(n) proxy for "the window whose authored
// content band covers the rail", needing no placement decode. The
// `rail >= start && rail < end` candidate filter stays (it is what keeps the
// selection inside a window that can be sampled at all). Ties go to the
// later window, so the pick is deterministic for a stably ordered catalog.
//
// `windows` must be sorted ascending by `.first` (window start). Returns the
// index of the selected window, or -1 when no window contains the rail (a
// real possibility the callers must report rather than paper over).
inline int selectAreaPackWindow(
    const std::vector<std::pair<int32_t, int32_t>>& windows, int32_t rail) {
    int hit = -1;
    int64_t bestDist = 0;
    for (size_t i = 0; i < windows.size(); ++i) {
        if (rail < windows[i].first || rail >= windows[i].second) continue;
        const int64_t centre =
            (static_cast<int64_t>(windows[i].first) + windows[i].second) / 2;
        int64_t d = static_cast<int64_t>(rail) - centre;
        if (d < 0) d = -d;
        if (hit < 0 || d <= bestDist) {
            hit = static_cast<int>(i);
            bestDist = d;
        }
    }
    return hit;
}

struct OkiPlacement {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float rotY = 0.0f;      // radians, sceVu0RotMatrixY about +Y
    int modelId = -1;       // resolved PDB model-catalog index
    uint32_t flags = 0;
    uint16_t distanceScaleClass = 0;
    // The original oki identity (for the .ams-shipped-UV port, ams_oki.h):
    // area = the areapac pack NN (pack NN == area NN, GameLoadDataMap);
    // rawModelIndex = the OkiTable modelIndex low 13 bits (the token-table
    // index, NOT the OkiModelTable-remapped PDB catalog modelId).
    int area = -1;
    int rawModelIndex = -1;
    // The OkiPtrTable slot whose span this record came from (-1 = not slot-tagged). The per-frame
    // window (okiWindowCentres) selects spans by slot, like rend_map_0/1 do.
    int slot = -1;
    // The index of the record in the pack's OkiTable (resolveOkiPlacementsAllSlots; -1 = not set): trRilRendOki 0x206ff4 walks the records of a slot in table order, which is the submission order inside a slot.
    int rec = -1;
    // Signal heads (route audit 2026-10-27; gamelogic/sig_bridge.h): a record flagged 0x200 whose XYZ equals a sigtrig record's (GetSigAnimNo 0x213c20)
    // is drawn as its model (sigAnimK -1) or as the lit-lamp variant animNo = sigAnimK >= 1 of the head (trRilRendOki EMIT_B: model entry + animNo * 8).
    bool sigHead = false;
    int sigAnimK = -1;
    // Map-animation models (graphics/map_anim_stage.h; the blinking crossing lamps): a record flagged 0x800 (GetStageMapAnimList) is drawn as its model entry + GetAnimOkiID(raw slot) * 8
    // (trRilRendOki EMIT_B); the placement and its variant copy (sigAnimK 1) carry the raw slot, -1 = not a map-animation model.
    int mapAnimSlot = -1;
    // Multi-mesh oki models (ams_oki.h amsOkiExtraMeshIds): a copy of the placement that draws one OTHER mesh node of the model's ALOD object definition (the ALMS archive entry id
    // 0x44000000 | MeshID, e.g. pcomg_s010_1.ams); 0 = the model's own token mesh.
    uint32_t extraMeshId = 0;
};

// Walks the whole OkiTable and keeps every record the original would resolve
// to a drawable model. The high bit of modelIndex is trRilRendOki's per-SPAN
// terminator (`if ((int)(modelIndex << 0x10) < 0) return;`), not a table-wide
// end marker: rend_map_0 enters the array at a rail-derived offset, so the
// records after a terminator belong to later spans and are real. The masked
// value is still the remap slot on a terminating record, so terminators are
// resolved like any other entry.
inline std::vector<OkiPlacement> resolveOkiPlacements(const AreaPackData& ap,
                                                      int modelCatalogSize = 0,
                                                      int area = -1) {
    std::vector<OkiPlacement> out;
    const auto& remap = ap.okiModelTable.entries;
    for (const auto& e : ap.okiTable.entries) {
        const uint32_t slot = e.modelIndex & 0x7fffu;
        if (slot == 0x7fffu) continue;              // authored empty slot
        if (slot >= remap.size()) continue;         // _OkiModelTableMax bound
        const int modelId = static_cast<int>(remap[slot]);
        if (modelId < 0) continue;                  // negative = no model
        if (modelCatalogSize > 0 && modelId >= modelCatalogSize) continue;
        OkiPlacement p;
        p.x = e.x;
        p.y = e.y;
        p.z = e.z;
        p.rotY = e.rotY;
        p.modelId = modelId;
        p.flags = e.flags;
        p.distanceScaleClass = e.distanceScaleClass;
        p.area = area;
        p.rawModelIndex = static_cast<int>(slot);
        out.push_back(p);
    }
    return out;
}
// resolveOkiPlacementsWindowed — the original does NOT place every oki span.
// trRilRendOki (0x206ff4) renders ONE span (from an OkiPtrTable slot start to
// its first bit-15 terminator), and rend_map_0/rend_map_1 walk a WINDOW of
// slots around the train's rail cursor. This reproduces the FORWARD
// (rend_map_1) window and returns placements ONLY from the spans the original
// would render at `railCursor`. `resolveOkiPlacements` (all spans) over-places
// — the root cause of the 25km extra-buildings deviancy (Chuo pack 40: 15 tall
// models in spans 87-107, outside the window, drawn by the impl but absent in
// the original's oracle). See SXS_CHUO_STATUS.md "25 km root cause".
//
//   okiCount = (int)(okiDispLimit * 0.1)     [truncation, matches rend_map's
//                                                (int)(_OkiDispLimit*0.1)]
//   stride   = (viewType <= 2) ? 8 : 16
//   xc       = stride + railCursor; if (xc < 0) xc += 7   [negative correction]
//   slot0    = ((xc >> 3) - (okiCount - 1)) + 3
//   slots    = slot0 .. slot0 + (okiCount - 2)   (ascending, okiCount-1 slots)
//
// 2026-10-01: rend_map_0 (0x20948c, the reverse/second pass, called every
// frame alongside rend_map_1) adds a SECOND window that the impl never
// reproduced: xc0 = railCursor - (viewType>=3 ? 16 : 0); slotStart =
// (xc0>>3) + okiCount - 6, walked BACKWARD okiCount-1 slots -> slots
// [(xc0>>3)-4, (xc0>>3)+okiCount-6]. rend_map_1's window is mostly BEHIND
// the train ([xc/8-33, xc/8+1] slots); rend_map_0's is mostly AHEAD
// ([xc0/8-4, xc0/8+31]). With only rend_map_1 reproduced, oki scenery
// between ~+20m and ~+390m ahead of the train never renders -- the
// "empty segments" defect. The original walks both windows every frame
// (overlap slots are drawn twice via DALModelAdd), so both are walked here
// without dedup.
inline std::vector<OkiPlacement> resolveOkiPlacementsWindowed(
    const AreaPackData& ap, int modelCatalogSize, int railCursor,
    int viewType, float okiDispLimit, int area = -1) {
    std::vector<OkiPlacement> out;
    const auto& remap = ap.okiModelTable.entries;
    const auto& ptr = ap.okiPtrTable.entries;
    const auto& rec = ap.okiTable.entries;
    const int okiCount = static_cast<int>(okiDispLimit * 0.1f);
    if (okiCount < 2) return out;             // rend_map gates on okiCount-1 > 0
    const int stride = (viewType <= 2) ? 8 : 16;
    int xc = stride + railCursor;
    if (xc < 0) xc += 7;            // rend_map_1's negative-division correction
    const int slot0 = ((xc >> 3) - (okiCount - 1)) + 3;
    int xc0 = railCursor - (viewType >= 3 ? 16 : 0);
    if (xc0 < 0) xc0 += 7;          // rend_map_0's negative-division correction
    const int slotStart0 = (xc0 >> 3) + okiCount - 6;
    auto walkSlot = [&](int slot) {
        if (slot < 0 || slot >= static_cast<int>(ptr.size())) return;
        const int start = static_cast<int>(ptr[static_cast<size_t>(slot)]);
        if (start < 0 || start >= static_cast<int>(rec.size())) return;
        for (int r = start; r < static_cast<int>(rec.size()); r++) {
            const OkiTableEntry& e = rec[static_cast<size_t>(r)];
            const uint16_t s2 = e.modelCatalogIndex();
            if (s2 != 0x7fffu && s2 < remap.size()) {
                const int modelId = static_cast<int>(remap[s2]);
                if (modelId >= 0 &&
                    (modelCatalogSize <= 0 || modelId < modelCatalogSize)) {
                    OkiPlacement p;
                    p.x = e.x; p.y = e.y; p.z = e.z; p.rotY = e.rotY;
                    p.modelId = modelId; p.flags = e.flags;
                    p.distanceScaleClass = e.distanceScaleClass;
                    p.area = area;
                    p.rawModelIndex = static_cast<int>(s2);
                    p.slot = slot;
                    p.rec = r;
                    out.push_back(p);
                }
            }
            if (e.isTerminator()) break;      // span ends at the terminator
        }
    };
    for (int i = 0; i < okiCount - 1; i++) walkSlot(slot0 + i);          // rend_map_1
    for (int i = 0; i < okiCount - 1; i++) walkSlot(slotStart0 - i);     // rend_map_0
    return out;
}

// The slot-window centres of one frame (DGF_OKI_REWINDOW): the same arithmetic as
// resolveOkiPlacementsWindowed, factored so the renderer can select spans of a pack-wide placement
// list by slot every frame (the original re-walks the window from _MainRailTagID - RailStart every
// frame; the clean room used to build it once per pack swap).
//   rend_map_1 0x209338 (Ghidra + Binary Ninja): xc = (viewType < 3 ? 8 : 16) + cursor, +7 when
//     negative; first slot = (xc >> 3) - (okiCount - 1) + 3, okiCount - 1 ascending slots.
//   rend_map_0 0x20948c: xc0 = cursor - (viewType > 2 ? 16 : 0), +7 when negative; first slot =
//     (xc0 >> 3) + okiCount - 6, okiCount - 1 descending slots.
struct OkiWindowSlots {
    int lo1 = 0, hi1 = -1;   // rend_map_1 slots [lo1, hi1]
    int lo0 = 0, hi0 = -1;   // rend_map_0 slots [lo0, hi0]
};
inline OkiWindowSlots okiWindowSlots(int railCursor, int viewType, float okiDispLimit) {
    OkiWindowSlots w;
    const int okiCount = static_cast<int>(okiDispLimit * 0.1f);
    if (okiCount < 2) return w;
    const int stride = (viewType <= 2) ? 8 : 16;
    int xc = stride + railCursor;
    if (xc < 0) xc += 7;
    w.lo1 = ((xc >> 3) - (okiCount - 1)) + 3;
    w.hi1 = w.lo1 + okiCount - 2;
    int xc0 = railCursor - (viewType >= 3 ? 16 : 0);
    if (xc0 < 0) xc0 += 7;
    w.hi0 = (xc0 >> 3) + okiCount - 6;
    w.lo0 = w.hi0 - (okiCount - 2);
    return w;
}

// Every OkiPtrTable slot's span (slot-tagged), in slot order: the pack-wide list the per-frame
// window selects from. Same per-record resolution as the windowed walk.
inline std::vector<OkiPlacement> resolveOkiPlacementsAllSlots(
    const AreaPackData& ap, int modelCatalogSize, int area = -1) {
    std::vector<OkiPlacement> out;
    const auto& remap = ap.okiModelTable.entries;
    const auto& ptr = ap.okiPtrTable.entries;
    const auto& rec = ap.okiTable.entries;
    for (int slot = 0; slot < static_cast<int>(ptr.size()); ++slot) {
        const int start = static_cast<int>(ptr[static_cast<size_t>(slot)]);
        if (start < 0 || start >= static_cast<int>(rec.size())) continue;
        for (int r = start; r < static_cast<int>(rec.size()); r++) {
            const OkiTableEntry& e = rec[static_cast<size_t>(r)];
            const uint16_t s2 = e.modelCatalogIndex();
            if (s2 != 0x7fffu && s2 < remap.size()) {
                const int modelId = static_cast<int>(remap[s2]);
                if (modelId >= 0 &&
                    (modelCatalogSize <= 0 || modelId < modelCatalogSize)) {
                    OkiPlacement p;
                    p.x = e.x; p.y = e.y; p.z = e.z; p.rotY = e.rotY;
                    p.modelId = modelId; p.flags = e.flags;
                    p.distanceScaleClass = e.distanceScaleClass;
                    p.area = area;
                    p.rawModelIndex = static_cast<int>(s2);
                    p.slot = slot;
                    p.rec = r;
                    out.push_back(p);
                }
            }
            if (e.isTerminator()) break;
        }
    }
    return out;
}


// ── Active area-bank route binding ──
// The native map lifecycle keeps the line-level map.dat RouteTable as
// RouteTableAll, then GameMappingDataMap replaces only the active RouteTable
// and RailTable with the selected area's pair-0/pair-1 payloads. RailStart is
// not applied by the loader: loadMapArea_Route adds it when converting an
// active RailTable-local sample index back to the global rail coordinate.
// This view makes the two coordinate spaces explicit without copying or
// rebasing either authored table. It also contains the bounded route-position
// helpers recovered from RilMoveRoute/RilForwordRoute/RilBackwordRoute and
// trRilPosToVector2; callers still own the higher-level station/event policy.
struct RoutePosition {
    int32_t routeId = -1;
    float dist = 0.0f;
};

// The station controller keeps three independently authored route targets.
// Search directions are mutable: trStUpdateDist flips one when the first
// route ordering cannot be traversed.  The clean-room type deliberately
// carries only the fields consumed by that update routine.
struct StationRouteTargets {
    RoutePosition next{};
    RoutePosition stop{};
    RoutePosition stopLimit{};
    int searchDirNext = 0;
    int searchDirStop = 0;
    int searchDirStopLimit = 0;
};

struct StationDistanceState {
    float distNext = 0.0f;
    float distNextNN = 0.0f;
    float distStop = 0.0f;
    float distStopNN = 0.0f;
    float distStopLimit = 0.0f;
    int32_t distNextCm = 0;
    int32_t distNextM = 0;
};

struct SightRenderSelection {
    int32_t pointerSlot = -1;
    int32_t sightIndex = -1;
};

// ── trRil rail sampler core (byte-exact ports, 2026-08-26) ─────────────────
// The original's camera/rail geometry samples the active RailTable through
// two functions, both ported byte-exact. The build is -ffp-contract=off, so
// every original VMLA/VMLS is an explicit dgf::vmlaf (chained: the product is rounded before the add, src/graphics/vmla.h; it was a single-rounded
// fused op) and every plain VADD/VSUB/VMUL stays a separate rounded op.
//
// 0x199ad8 kftoi(float) — round-half-away. Canonical definition (its only
// user, the sampler below, lives in this assets layer; the gamelogic layer
// reaches it through game_loop.h). Raw: vcmpe s0,#0; vsubmi s0,-0.5;
// vaddpl s0,+0.5; vcvt.s32 — the sign test is on the ORIGINAL f (MI/PL), not
// the truncated value, so (int)(-0.6f)=0 would take the wrong branch.
inline int kftoi(float f) {
    if (f < 0.0f) f -= 0.5f;
    else f += 0.5f;
    return static_cast<int>(f);
}

// 0x207d80 trRilPosToVector2(RAIL_TAG* base, float dist, int limit, ALVector*
// out) — sample `dist` meters along the rail segment base[0..limit] (limit+1
// points). Byte-exact decode:
//   dist <= 1.25            -> FAST:  p=base[0], dirIn=base[1], fb=dist
//   idx = kftoi(dist*0.8)   (0x207dec vmul + 0x207df0 bl 0x199ad8)
//   idx <  limit            -> NORMAL: p=base[idx], dirIn=base[idx+1],
//                               fb = vmls -> dgf::vmlaf(-idx_f,1.25,dist)
//   idx >= limit            -> EXTRAP: p=base[limit], dirIn=2p-base[limit-1],
//                               fb = vmls -> dgf::vmlaf(-limit_f,1.25,dist)
//   TAIL (0x207db4): frac = fb*0.8 (vmul);
//                    out[c] = dgf::vmlaf(dirIn[c]-p[c], frac, p[c])  (vsub+vmla)
inline void trRilPosToVector2(const RailTableEntry* base, int32_t limit,
                              float dist, float out[3]) {
    const RailTableEntry* p;
    float dirInX, dirInY, dirInZ;   // s10/s11/s12 entering the tail
    float fracBase;                 // s16 entering the tail
    if (dist <= 1.25f) {
        p = &base[0];
        const RailTableEntry& n = base[1];
        dirInX = n.x; dirInY = n.y; dirInZ = n.z;
        fracBase = dist;
    } else {
        const int32_t idx = kftoi(dist * 0.8f);
        if (idx < limit) {
            p = &base[idx];
            const RailTableEntry& n = base[idx + 1];
            dirInX = n.x; dirInY = n.y; dirInZ = n.z;
            fracBase = dgf::vmlaf(-static_cast<float>(idx), 1.25f, dist);
        } else {
            p = &base[limit];
            const RailTableEntry& pp = base[limit - 1];
            dirInX = (p->x + p->x) - pp.x;   // vadd s6=2p.x; vsub s10=s6-pp.x
            dirInY = (p->y + p->y) - pp.y;
            dirInZ = (p->z + p->z) - pp.z;
            fracBase = dgf::vmlaf(-static_cast<float>(limit), 1.25f, dist);
        }
    }
    const float frac = fracBase * 0.8f;              // vmul s0 = s16*0.8
    out[0] = dgf::vmlaf(dirInX - p->x, frac, p->x);   // vsub + vmla
    out[1] = dgf::vmlaf(dirInY - p->y, frac, p->y);
    out[2] = dgf::vmlaf(dirInZ - p->z, frac, p->z);
}

struct AreaRouteBinding {
    const MapData* lineMap = nullptr;       // retained RouteTableAll/PointPack source
    const AreaPackData* activeArea = nullptr; // current RouteTable/RailTable bank

    bool isValid() const {
        return lineMap != nullptr && lineMap->hasRouteTable && activeArea != nullptr &&
               activeArea->hasSceneryTables &&
               activeArea->routeTable.count == activeArea->routeTable.entries.size() &&
               activeArea->railTable.count == activeArea->railTable.entries.size() &&
               activeArea->railStart >= 0;
    }

    const RouteTableEntry* activeRoute(int routeId) const {
        if (!isValid() || routeId < 0 ||
            routeId >= static_cast<int>(activeArea->routeTable.count)) {
            return nullptr;
        }
        return &activeArea->routeTable.entries[static_cast<size_t>(routeId)];
    }

    // Native loadMapArea_Route direction: local + RailStart = global.
    int32_t globalRailIndex(int32_t localIndex) const {
        if (!isValid()) return -1;
        return activeArea->railStart + localIndex;
    }

    // Inverse coordinate conversion. This deliberately does not clamp: the
    // native route record preserves cross-window/global endpoints, while the
    // active RailTable accessors perform their own bounded/clamped handling.
    int32_t localRailIndex(int32_t globalIndex) const {
        if (!isValid()) return -1;
        return globalIndex - activeArea->railStart;
    }

    bool activeRouteSpan(int routeId, int32_t* localStart, int32_t* localEnd,
                         int32_t* globalStart, int32_t* globalEnd) const {
        const RouteTableEntry* route = activeRoute(routeId);
        if (route == nullptr || route->railTagStartIdx < 0 ||
            route->railTagEndIdx < 0 || route->railStartIdx < 0 ||
            route->railEndIdx < 0) {
            return false;
        }
        if (localStart != nullptr) *localStart = route->railTagStartIdx;
        if (localEnd != nullptr) *localEnd = route->railTagEndIdx;
        if (globalStart != nullptr) *globalStart = route->railStartIdx;
        if (globalEnd != nullptr) *globalEnd = route->railEndIdx;
        return true;
    }

private:
    bool selectBranch(int routeId, int currentPoint, bool forward,
                      int32_t* nextRoute, float* edgeDistance) const {
        const RouteTableEntry* route = activeRoute(routeId);
        if (route == nullptr || nextRoute == nullptr || edgeDistance == nullptr) {
            return false;
        }
        int branch = 0;
        if (currentPoint != 0) {
            if (routeId < 0 ||
                routeId >= static_cast<int>(lineMap->pointPack.size())) {
                return false;
            }
            const uint32_t mask = forward
                ? lineMap->pointPack[static_cast<size_t>(routeId)].forwardBranchMask
                : lineMap->pointPack[static_cast<size_t>(routeId)].backwardBranchMask;
            const unsigned shift = static_cast<unsigned>(currentPoint - 1) & 31u;
            branch = ((mask >> shift) & 1u) != 0u ? 0 : 1;
            if (std::getenv("DGF_MASK_DBG")) {
                static int printed = 0;
                if (printed < 48) {
                    const auto* rte = activeRoute(routeId);
                    std::fprintf(stderr, "[mask] r%d %s cp=%d mask=0x%08x "
                                 "bit=%d branch=%d alt0=%d alt1=%d\n",
                                 routeId, forward ? "fwd" : "bwd", currentPoint,
                                 mask, (mask >> shift) & 1u, branch,
                                 rte ? rte->forwardLinkAlt0 : -99,
                                 rte ? rte->forwardLinkAlt1 : -99);
                    ++printed;
                }
            }
        }
        if (forward) {
            *nextRoute = branch == 0 ? route->forwardLinkAlt0 : route->forwardLinkAlt1;
            *edgeDistance = branch == 0 ? route->cantDivA : route->cantDivB;
        } else {
            *nextRoute = branch == 0 ? route->backwardLinkAlt0 : route->backwardLinkAlt1;
            *edgeDistance = branch == 0 ? route->backwardEdgeDistAlt0
                                        : route->backwardEdgeDistAlt1;
        }
        return true;
    }

    static float routeLength(const RouteTableEntry& route) {
        return static_cast<float>(route.pointCount - 1) * 1.25f;
    }

public:
    // Native rend_map_0/rend_map_1 sight handoff. The reverse pass selects
    // SightPtrTable; the forward pass selects SightPtrTable2. Both derive a
    // bounded pointer-table slot from the current RailTable cursor, reject a
    // signed-negative pointer token, and only then enter trRilRendSight.
    // `viewType > 2` applies the native reverse-pass -10 cursor adjustment.
    bool selectSightRenderStart(int railCursor, int viewType, bool reversePass,
                                SightRenderSelection& selection) const {
        selection = SightRenderSelection{};
        if (!isValid()) return false;

        int64_t adjusted = railCursor;
        if (reversePass && viewType > 2) adjusted -= 10;
        int64_t pointerSlot = 0;
        if (reversePass) {
            if (adjusted < 0) adjusted = 0;
            pointerSlot = (adjusted >> 4) - 3;
            if (pointerSlot < 0) pointerSlot = 0;
        } else {
            if (adjusted < 0) adjusted += 15;
            pointerSlot = (adjusted >> 4) + 2;
            if (pointerSlot < 0) pointerSlot = 0;
        }

        const SightTableIndexTable& pointers = reversePass
            ? activeArea->sightPtrTable : activeArea->sightPtrTable2;
        const SightTable& sight = reversePass
            ? activeArea->sightTable : activeArea->sightTable2;
        if (pointerSlot >= static_cast<int64_t>(pointers.entries.size())) return false;
        const int32_t sightIndex = static_cast<int32_t>(
            pointers.entries[static_cast<size_t>(pointerSlot)].sightSpanStartIndex);
        if (sightIndex < 0 || sightIndex >= static_cast<int32_t>(sight.entries.size())) {
            return false;
        }
        selection.pointerSlot = static_cast<int32_t>(pointerSlot);
        selection.sightIndex = sightIndex;
        return true;
    }

    // Native RilGetRoutePosDistForword: return the forward distance from
    // `from` to `to`, or -1 when the selected route-link chain cannot reach
    // the target.  The native routine uses CurrentPoint=0 to select branch 0
    // and otherwise consumes the PointPack forward mask on every hop.
    float distanceForward(const RoutePosition& from, const RoutePosition& to,
                          int currentPoint = 0) const {
        if (!isValid() || activeRoute(from.routeId) == nullptr ||
            activeRoute(to.routeId) == nullptr) {
            return -1.0f;
        }
        if (from.routeId == to.routeId) return to.dist - from.dist;

        float routeDistance = 0.0f;
        int routeId = from.routeId;
        const size_t maxHops = activeArea->routeTable.entries.size() + 1;
        for (size_t hop = 0; hop < maxHops; ++hop) {
            const RouteTableEntry* route = activeRoute(routeId);
            if (route == nullptr) return -1.0f;
            int32_t nextRoute = -1;
            float edgeDistance = 0.0f;
            if (!selectBranch(routeId, currentPoint, true, &nextRoute, &edgeDistance) ||
                nextRoute < 0) {
                return -1.0f;
            }
            routeDistance += routeLength(*route) + edgeDistance;
            if (nextRoute == to.routeId) {
                return to.dist - from.dist + routeDistance;
            }
            routeId = nextRoute;
        }
        return -1.0f;
    }

    // Native trStUpdateDist. The three target groups intentionally remain
    // separate because the game uses different station policies for next,
    // stop, and stop-limit distances.  The 100x integer projection matches
    // DAT_0021077c at 0x0021077c and the native signed division path.
    bool updateStationDistances(const RoutePosition& current,
                                StationRouteTargets& targets,
                                int runDir,
                                StationDistanceState& state,
                                int currentPoint = 0) const {
        if (!isValid() || activeRoute(current.routeId) == nullptr) return false;

        auto updateNext = [&]() -> bool {
            if (targets.next.routeId < 0) return true;
            RoutePosition first = current;
            RoutePosition second = targets.next;
            if (targets.searchDirNext <= 0) {
                first = targets.next;
                second = current;
            }
            float distance = distanceForward(first, second, currentPoint);
            if (distance < 0.0f) {
                first = targets.next;
                second = current;
                if (targets.searchDirNext == 0 || -targets.searchDirNext < 0) {
                    first = current;
                    second = targets.next;
                }
                targets.searchDirNext = -targets.searchDirNext;
                distance = distanceForward(second, first, currentPoint);
            }
            if (distance < 0.0f) return false;
            state.distNext = static_cast<float>(runDir * targets.searchDirNext) * distance;
            state.distNextNN = state.distNext;
            return true;
        };

        auto updateStop = [&]() -> bool {
            if (targets.stop.routeId < 0) return true;
            RoutePosition first = current;
            RoutePosition second = targets.stop;
            if (targets.searchDirStop < 1) {
                first = targets.stop;
                second = current;
            }
            float distance = distanceForward(first, second, currentPoint);
            if (distance < 0.0f) {
                first = targets.stop;
                second = current;
                if (targets.searchDirStop == 0 || -targets.searchDirStop < 0) {
                    first = current;
                    second = targets.stop;
                }
                targets.searchDirStop = -targets.searchDirStop;
                distance = distanceForward(second, first, currentPoint);
            }
            if (distance < 0.0f) return false;
            state.distStop = static_cast<float>(runDir * targets.searchDirStop) * distance;
            state.distStopNN = state.distStop;
            return true;
        };

        auto updateStopLimit = [&]() -> bool {
            if (targets.stopLimit.routeId < 0) return true;
            RoutePosition first = current;
            RoutePosition second = targets.stopLimit;
            if (targets.searchDirStopLimit < 1) {
                first = targets.stopLimit;
                second = current;
            }
            float distance = distanceForward(first, second, currentPoint);
            if (distance < 0.0f) {
                second = targets.stopLimit;
                first = current;
                if (targets.searchDirStopLimit == 0 ||
                    -targets.searchDirStopLimit < 0) {
                    second = current;
                    first = targets.stopLimit;
                }
                targets.searchDirStopLimit = -targets.searchDirStopLimit;
                distance = distanceForward(first, second, currentPoint);
            }
            if (distance < 0.0f) return false;
            state.distStopLimit =
                static_cast<float>(runDir * targets.searchDirStopLimit) * distance;
            return true;
        };

        if (!updateNext() || !updateStop() || !updateStopLimit()) return false;
        state.distNextCm = static_cast<int32_t>(state.distNext * 100.0f);
        state.distNextM = state.distNextCm / 100;
        return true;
    }

    // Native RilForwordRoute: advance a positive route position, following
    // the selected forward link when the position exceeds the current route.
    // A false result means the native path would return -1 (invalid link,
    // missing branch metadata, or a bounded-cycle guard hit).
    bool moveForward(RoutePosition& position, int currentPoint = 0) const {
        if (!isValid() || activeRoute(position.routeId) == nullptr) return false;
        float distance = position.dist;
        int routeId = position.routeId;
        const size_t maxHops = activeArea->routeTable.entries.size() + 1;
        for (size_t hop = 0; hop < maxHops; ++hop) {
            const RouteTableEntry* route = activeRoute(routeId);
            if (route == nullptr) return false;
            const float length = routeLength(*route);
            if (!(length < distance)) {
                position.routeId = routeId;
                position.dist = distance;
                return true;
            }
            const float excess = distance - length;
            int32_t nextRoute = -1;
            float edgeDistance = 0.0f;
            // 2026-10-15: the native law (RilForwordRoute 0x207ecd decompile):
            // the hop reads the PointPack +4 mask bit (CurrentPoint-1 & 0xff)
            // — bit set -> +0x20 Alt0, clear -> +0x24 Alt1. _CurrentPoint is
            // NOT the within-route point index; ___run (0x1b5548) sets
            // _CurrentPoint = trainType (+0x70) around every RilMoveRoute —
            // a per-train CONSTANT. The caller supplies it.
            if (!selectBranch(routeId, currentPoint, true, &nextRoute, &edgeDistance) ||
                nextRoute < 0) {
                return false;
            }
            if (excess <= edgeDistance) {
                position.routeId = routeId;
                position.dist = excess + length;
                return true;
            }
            distance = excess - edgeDistance;
            // Lazy chain-index extension: the rebuild walk assigns only the
            // routes its fixed point-bank visit covers; when the live walk
            // (this hop) lands on an unassigned route, derive its meter from
            // the hop source so the sampler's raw-rail fallback stays
            // resolvable (the forward law: next starts len+edge metres past
            // the source's start).
            if (static_cast<size_t>(nextRoute) < lineMap->routeChainMeter.size() &&
                lineMap->routeChainMeter[static_cast<size_t>(nextRoute)] < 0.0f &&
                routeId >= 0 &&
                static_cast<size_t>(routeId) < lineMap->routeChainMeter.size() &&
                lineMap->routeChainMeter[static_cast<size_t>(routeId)] >= 0.0f) {
                lineMap->routeChainMeter[static_cast<size_t>(nextRoute)] =
                    lineMap->routeChainMeter[static_cast<size_t>(routeId)] +
                    length + (edgeDistance > 0.0f ? edgeDistance : 0.0f);
            }
            routeId = nextRoute;
        }
        return false;
    }

    // Native RilBackwordRoute: consume a negative distance through backward
    // links. The edge-distance fields are applied before the previous route's
    // length, matching the native overlap/transition representation.
    bool moveBackward(RoutePosition& position, int currentPoint = 0) const {
        if (!isValid() || activeRoute(position.routeId) == nullptr) return false;
        float distance = position.dist;
        int routeId = position.routeId;
        const size_t maxHops = activeArea->routeTable.entries.size() + 1;
        for (size_t hop = 0; hop < maxHops; ++hop) {
            const RouteTableEntry* route = activeRoute(routeId);
            if (route == nullptr) return false;
            const float absoluteDistance = distance < 0.0f ? -distance : distance;
            int32_t previousRoute = -1;
            float edgeDistance = 0.0f;
            if (!selectBranch(routeId, currentPoint, false, &previousRoute, &edgeDistance) ||
                previousRoute < 0) {
                return false;
            }
            const RouteTableEntry* previous = activeRoute(previousRoute);
            if (previous == nullptr) return false;
            const float previousLength = routeLength(*previous);
            if (absoluteDistance <= edgeDistance) {
                position.routeId = previousRoute;
                position.dist = edgeDistance + previousLength - absoluteDistance;
                // Lazy chain-index extension (backward law, edge-zone
                // landing): same derivation as the loop case below.
                if (static_cast<size_t>(previousRoute) < lineMap->routeChainMeter.size() &&
                    lineMap->routeChainMeter[static_cast<size_t>(previousRoute)] < 0.0f &&
                    routeId >= 0 &&
                    static_cast<size_t>(routeId) < lineMap->routeChainMeter.size() &&
                    lineMap->routeChainMeter[static_cast<size_t>(routeId)] >= 0.0f) {
                    lineMap->routeChainMeter[static_cast<size_t>(previousRoute)] =
                        lineMap->routeChainMeter[static_cast<size_t>(routeId)] -
                        previousLength -
                        (edgeDistance > 0.0f ? edgeDistance : 0.0f);
                }
                return true;
            }
            const float shifted = edgeDistance - absoluteDistance;
            if (-shifted <= previousLength) {
                position.routeId = previousRoute;
                position.dist = previousLength + shifted;
                // Lazy chain-index extension (backward law): the previous
                // route's start sits edge+length metres before the current
                // route's start — the reverse-travel hops land on routes the
                // cp-guided rebuild walk never assigned, and the sampler's
                // raw-rail fallback needs their meters.
                if (static_cast<size_t>(previousRoute) < lineMap->routeChainMeter.size() &&
                    lineMap->routeChainMeter[static_cast<size_t>(previousRoute)] < 0.0f &&
                    routeId >= 0 &&
                    static_cast<size_t>(routeId) < lineMap->routeChainMeter.size() &&
                    lineMap->routeChainMeter[static_cast<size_t>(routeId)] >= 0.0f) {
                    lineMap->routeChainMeter[static_cast<size_t>(previousRoute)] =
                        lineMap->routeChainMeter[static_cast<size_t>(routeId)] -
                        previousLength -
                        (edgeDistance > 0.0f ? edgeDistance : 0.0f);
                }
                return true;
            }
            distance = shifted + previousLength;
            if (static_cast<size_t>(previousRoute) < lineMap->routeChainMeter.size() &&
                lineMap->routeChainMeter[static_cast<size_t>(previousRoute)] < 0.0f &&
                routeId >= 0 &&
                static_cast<size_t>(routeId) < lineMap->routeChainMeter.size() &&
                lineMap->routeChainMeter[static_cast<size_t>(routeId)] >= 0.0f) {
                lineMap->routeChainMeter[static_cast<size_t>(previousRoute)] =
                    lineMap->routeChainMeter[static_cast<size_t>(routeId)] -
                    previousLength -
                    (edgeDistance > 0.0f ? edgeDistance : 0.0f);
            }
            routeId = previousRoute;
        }
        return false;
    }

    // Native RilMoveRoute: update the distance first, then dispatch by sign.
    bool move(RoutePosition& position, float delta, int currentPoint = 0) const {
        if (!isValid() || activeRoute(position.routeId) == nullptr) return false;
        position.dist += delta;
        if (position.dist == 0.0f) return true;
        return position.dist >= 0.0f
            ? moveForward(position, currentPoint)
            : moveBackward(position, currentPoint);
    }

    // The 1-based point index the route cursor sits at (the native
    // _CurrentPoint semantics: the mask bit (currentPoint-1) selects the
    // branch at the crossing — selectBranch). The point bank is authored
    // per point; a cursor that never advances the index takes Alt0 at every
    // junction, and on the Yamanote B map the Alt0-first walk terminates in
    // the siding stubs (route 33 is a fwd-dead-end, map_probe.cpp) — the
    // train stopped dead mid-loop and the scene froze. The index derives
    // from the within-route distance: point = dist/1.25 (0-based) + 1.
    int pointIndexAt(const RoutePosition& position) const {
        const RouteTableEntry* route = activeRoute(position.routeId);
        if (route == nullptr || route->pointCount <= 0) return 0;
        const int point = static_cast<int>(position.dist / 1.25f) + 1;
        return std::clamp(point, 1, static_cast<int>(route->pointCount));
    }

    // One 16-byte record of the active area's rail tag space: RailTable entries
    // [0, n), then SubRailTable entries [n, n+m) with n = the RailTable count.
    // The native trRilRoutePosToVector reads RailTable + tag*16 with no count
    // bound, and the nested DAT stores SubRailTable directly after RailTable,
    // so a tag at or above n addresses SubRailTable[tag - n]. False past the end.
    bool railTagRecord(int32_t tag, RailTableEntry* out) const {
        if (activeArea == nullptr || tag < 0 || out == nullptr) return false;
        const auto& rt = activeArea->railTable.entries;
        const int32_t n = static_cast<int32_t>(rt.size());
        if (tag < n) {
            *out = rt[static_cast<size_t>(tag)];
            return true;
        }
        const auto& sr = activeArea->subRailTable.entries;
        const int32_t si = tag - n;
        if (si >= static_cast<int32_t>(sr.size())) return false;
        static_assert(sizeof(RailTableEntry) == sizeof(SubRailTableEntry),
                      "rail tag space needs 16-byte records in both tables");
        std::memcpy(out, &sr[static_cast<size_t>(si)], sizeof(RailTableEntry));
        return true;
    }

    // Native trRilPosToVector2 for a single active RouteTable record. This is
    // intentionally local/forward-only; crossing to another route belongs to
    // move() and is not silently inferred from a negative distance here.
    bool samplePosition(int routeId, float distance, float out[3]) const {
        const RouteTableEntry* route = activeRoute(routeId);
        if (route == nullptr || out == nullptr || distance < 0.0f ||
            route->railStartIdx < 0 || route->railEndIdx < route->railStartIdx) {
            return false;
        }
        // Tagged routes walk their LOCAL tag span; the TALGLESS routes (the
        // yamanote loop's carry-between fragments, e.g. the live r24) fall
        // back to the raw rail-index space: global rail - area.railStart =
        // the window's local rail (the area-pack convention: local + RailStart
        // = global, AreaRouteBinding::localRailIndex). The route's cells lie
        // in whatever area window covers its global span — with the area-pack
        // swap active this resolves for any loop position.
        int32_t start, span;
        if (route->railTagStartIdx >= 0 &&
            route->railTagEndIdx > route->railTagStartIdx) {
            start = route->railTagStartIdx;
            span = route->railTagEndIdx - start;
        } else {
            // The raw-rail fallback (the carry-between fragments whose tag
            // span is empty — route 1651's tags read [0,0]). The rail index
            // is the WALK-converted position (routeChainMeter + distance,
            // the native RouteposToRailpos 0x207bfc semantics: walk from
            // the pack's first route accumulating route lengths), NOT the
            // RouteTable's railStartIdx — on the Yamanote B map the two
            // spaces disagree (route 1651: railStartIdx 25016 vs the walk
            // position ~12481 m ≈ rail 9985 inside areapac23's window
            // 9566..11231). The route's own extent spans pointCount-1 rails
            // from that index.
            const float chainM =
                (routeId >= 0 && lineMap != nullptr &&
                 static_cast<size_t>(routeId) <
                     lineMap->routeChainMeter.size())
                    ? lineMap->routeChainMeter[static_cast<size_t>(routeId)]
                    : -1.0f;
            if (chainM < 0.0f || activeArea == nullptr) {
                return false;
            }
            start = static_cast<int32_t>((chainM + distance) / 1.25f) -
                    activeArea->railStart;
            span = route->pointCount - 1;
        }
        if (span <= 0 || start < 0) {
            return false;
        }
        // Byte-exact sampling (trRilPosToVector2 @0x207d80) with the limit
        // resolved exactly as the original's caller trRilRoutePosToVector
        // @0x208128 does (0x20818a-0x20818e): the segment's sampleable extent
        // is the smaller of the route's own point extent (pointCount-1
        // intervals, RouteTableEntry +0x30) and the tag span —
        // limit = min(pointCount-1, span). The clean room anchors base at the
        // route's local start, so the sampler walks entries[start..start+limit].
        int32_t limit = span;
        const int32_t pointExtent = route->pointCount - 1;
        if (pointExtent < limit) limit = pointExtent;
        if (limit < 1) limit = 1;   // defensive: the sampler needs >=2 points
        // The sampler's highest read is entries[start+limit] (base[limit]: the
        // extrapolate anchor, and the normal branch's base[idx+1] at
        // idx=limit-1). The tag space is RailTable then SubRailTable, so the
        // window is rejected only when that index runs past the end of the
        // combined space (railTagRecord returns false). Keying the guard on
        // limit (the min), not span, keeps the yamanote tail routes legal:
        // their tag span reaches the table end but their point extent is
        // shorter (limit = pointCount-1 < span). (The old guard tested
        // start+span > count, which let start+limit == count through.)
        // Native guard (trRilRoutePosToVector 0x208128, sampled branch
        // `if (r3_2 && RailTableMax != r3_2)`): when the tag span is shorter
        // than the point extent, a tag at RailTableMax takes the native walk
        // fallback, which is not ported, so it yields no tag sample. A tag of 0
        // keeps the existing RailTable sampling (clamped window-edge routes).
        const int32_t railCount = static_cast<int32_t>(activeArea->railTable.entries.size());
        if (pointExtent > span && start == railCount) {
            return false;
        }
        // A window inside RailTable reads it directly. A window that reaches
        // past railCount reads RailTable then SubRailTable (railTagRecord),
        // as the native base + tag*16 read does.
        if (start + limit < railCount) {
            const RailTableEntry* base =
                &activeArea->railTable.entries[static_cast<size_t>(start)];
            trRilPosToVector2(base, limit, distance, out);
            return true;
        }
        std::array<RailTableEntry, 512> window;   // limit <= pointCount-1 <= 407
        if (limit + 1 > static_cast<int32_t>(window.size())) return false;
        for (int32_t k = 0; k <= limit; ++k) {
            if (!railTagRecord(start + k, &window[static_cast<size_t>(k)])) {
                return false;
            }
        }
        trRilPosToVector2(window.data(), limit, distance, out);
        return true;
    }

    // ── trRilPosToVector @0x205cf8 (2026-08-26) ───────────────────────────
    // Global-coordinate sampler over the active RailTable. The original's
    // globals RailStart @0x6f049c / RailTable @0x6f04e0 map to the active
    // area's railStart/railTable. Byte-exact decode:
    //   iGlobal  = (int)(dist*0.8)                  (vmul + truncating vcvt, NOT kftoi)
    //   iLocal   = iGlobal >= railStart ? iGlobal-railStart : iGlobal   (subge)
    //   residual = vmls -> dgf::vmlaf(-iGlobal_f, 1.25, dist)  (uses ORIGINAL iGlobal)
    //   p = table[iLocal]; pnext = table[iLocal+1]
    //   out[c]   = dgf::vmlaf((pnext[c]-p[c])*0.8, residual, p[c])  (vmul then vmla)
    // The tail association differs from trRilPosToVector2: here 0.8 multiplies
    // the direction (pre-vmul) and the vmla folds in `residual`; there 0.8
    // multiplies the residual. Both are one vmul + one vmla with swapped
    // operands, so the two are NOT interchangeable.
    bool sampleGlobalPosition(float distance, float out[3]) const {
        if (out == nullptr || activeArea == nullptr || distance < 0.0f) {
            return false;
        }
        const int32_t railStart = activeArea->railStart;
        if (railStart < 0) return false;
        const RailTable& rt = activeArea->railTable;
        const int32_t iGlobal = static_cast<int32_t>(distance * 0.8f);  // trunc
        const int32_t iLocal  = (iGlobal >= railStart)
            ? iGlobal - railStart : iGlobal;
        // The sampler reads entries[iLocal] and entries[iLocal+1]; reject iff
        // the latter (iLocal+1) runs past the last valid entry (count-1),
        // i.e. iLocal+1 >= count. (The old check, iLocal+1 > count, let
        // iLocal+1 == count through — an out-of-bounds read.)
        if (iLocal < 0 || iLocal + 1 >= static_cast<int32_t>(rt.count)) {
            return false;
        }
        const RailTableEntry& p  = rt.entries[static_cast<size_t>(iLocal)];
        const RailTableEntry& pn = rt.entries[static_cast<size_t>(iLocal + 1)];
        const float residual =
            dgf::vmlaf(-static_cast<float>(iGlobal), 1.25f, distance);
        const float dx = (pn.x - p.x) * 0.8f;   // vsub + vmul
        const float dy = (pn.y - p.y) * 0.8f;
        const float dz = (pn.z - p.z) * 0.8f;
        out[0] = dgf::vmlaf(dx, residual, p.x);  // vmla
        out[1] = dgf::vmlaf(dy, residual, p.y);
        out[2] = dgf::vmlaf(dz, residual, p.z);
        return true;
    }

    // ── trRilGetRouteCantAngle @0x00208e40 (2026-08-12u) ──────────────────
    //
    // Returns the track cant (superelevation) at a route position, in
    // DEGREES.  The view-cant callers (`GameViewProc` @0x001dc358 lines
    // 380/393, `SetViewCant2` @0x001dd00c, `CompViewCant2` @0x001dd038)
    // multiply the result by pi/180 -- DAT_001dc720 / DAT_001dd034 /
    // DAT_001dd080 all read 0x3c8efa36 = 0.01745329424738884 -- while the
    // physics callers (`CurveGradeRegist` @0x001ba58c, `__disptrain`
    // @0x001b4ee8) consume the degree value directly, so the authored unit
    // is degrees, not an engine angle unit.
    //
    // Decompilation, line by line:
    //   * lines 24-36: when dist != 0 the ROUTE_POS is first NORMALISED
    //     through RilForwordRoute (dist >= 0) / RilBackwordRoute (dist < 0),
    //     and every read after that uses the NORMALISED routeID/dist.  Our
    //     move(pos, 0.0f) is exactly that dispatch (it early-outs on
    //     dist == 0 and picks the walker by sign).  A negative return there
    //     is the native `-1` and falls through to the DAT_00208fcc = 0.0
    //     fallback at line 81.
    //   * line 39: `railTagStartIdx < 0` -> 0.0.  The original does NOT fall
    //     back to the railStartIdx/area-window space the way samplePosition
    //     does; a TAGLESS route genuinely has no cant.
    //   * line 42-46: routeLen = (pointCount - 1) * 1.25 and i = (int)(dist *
    //     DAT_00208fc4).  DAT_00208fc4 reads 0x3f4ccccd = 0.8 = 1/1.25, so
    //     the RailTable is sampled every 1.25 m -- the same pitch
    //     samplePosition/GetRouteLength already use.
    //   * lines 47-48: the fpscr bit test decodes to `dist <= routeLen` ->
    //     the in-route lerp; otherwise the cross-route branch.
    //   * lines 49-57 (in-route): cant[i] at RAIL_TAG+0x0c and cant[i+1] at
    //     RAIL_TAG+0x1c (the NEXT record's +0x0c, stride 0x10), each scaled
    //     by DAT_00208fc8 = 0x3b800000 = 1/256 -- i.e. RailTableEntry::
    //     cantDegQ8 is signed Q8 degrees -- lerped with
    //     t = (dist - i*1.25) * 0.8.
    //   * lines 59-77 (cross-route): the forward PointPack branch picks
    //     RouteTable +0x20/+0x24 (forwardLinkAlt0/1) and the divisor
    //     +0x44/+0x48 (cantDivA/cantDivB -- their only consumer, which is
    //     where those field names came from), then lerps from the CURRENT
    //     sample cant[i] to the NEXT ROUTE's FIRST sample with
    //     t = (dist - routeLen) / cantDiv.
    //
    // DIVERGENCE (necessary, documented in ENGINE_DIVERGENCE.md): the
    // original bounds-checks nothing -- it reads base + i*0x10 + 0x1c with no
    // test against railTagEndIdx or RailTableMax, and in the cross-route
    // branch `i` is by construction already past the route's own span.  On
    // the real hardware that lands in the neighbouring record of a
    // contiguous table; here the table is a std::vector and the read would be
    // UB, so out-of-range resolves to 0.0.
    float sampleCantDegrees(RoutePosition position, int currentPoint = 0) const {
        if (!isValid()) return 0.0f;
        if (!move(position, 0.0f, currentPoint)) return 0.0f;
        const RouteTableEntry* route = activeRoute(position.routeId);
        if (route == nullptr || route->railTagStartIdx < 0) return 0.0f;

        // Tag space: RailTable then SubRailTable (railTagRecord).
        const int32_t count = static_cast<int32_t>(
            activeArea->railTable.entries.size() +
            activeArea->subRailTable.entries.size());
        const int32_t base = route->railTagStartIdx;
        if (base < 0 || base >= count) return 0.0f;

        const float routeLen = routeLength(*route);
        const int32_t i = static_cast<int32_t>(position.dist * 0.8f);
        if (i < 0) return 0.0f;

        if (position.dist <= routeLen) {
            const int32_t a = base + i;
            const int32_t b = a + 1;
            if (a < 0 || b >= count) return 0.0f;   // clean-room bound
            RailTableEntry ra{}, rb{};
            if (!railTagRecord(a, &ra) || !railTagRecord(b, &rb)) return 0.0f;
            const float ca = ra.cantDegQ8 / 256.0f;
            const float cb = rb.cantDegQ8 / 256.0f;
            return ca + (cb - ca) * 0.8f *
                            (position.dist - static_cast<float>(i) * 1.25f);
        }

        int32_t nextRoute = -1;
        float cantDiv = 0.0f;
        if (!selectBranch(position.routeId, currentPoint, true, &nextRoute,
                          &cantDiv) ||
            nextRoute < 0 || cantDiv == 0.0f) {
            return 0.0f;
        }
        const RouteTableEntry* next = activeRoute(nextRoute);
        if (next == nullptr || next->railTagStartIdx < 0 ||
            next->railTagStartIdx >= count) {
            return 0.0f;
        }
        const int32_t a = base + i;
        if (a < 0 || a >= count) return 0.0f;       // clean-room bound
        RailTableEntry ra{}, rn{};
        if (!railTagRecord(a, &ra) ||
            !railTagRecord(next->railTagStartIdx, &rn)) {
            return 0.0f;
        }
        const float ca = ra.cantDegQ8 / 256.0f;
        const float cb = rn.cantDegQ8 / 256.0f;
        return ca + ((position.dist - routeLen) / cantDiv) * (cb - ca);
    }
};

// ── Signed loop distance (trStUpdateDist equivalent, moveMap 0x1ee5b8) ──
// Distance from `from` to `to` along the Yamanote loop, signed by travel
// direction: positive while the target is ahead, <= 0 once the stop line is
// crossed. `dir` is +1 forward, -1 reverse. Both positions are absolute
// loop meters. Lives here (asset layer) because both the game loop (via
// game_loop.h) and the route loader (via route_loader.h) consume it —
// mirroring the binary, where RilGetRoutePosDistForword sits in the route
// layer and trStUpdateDist (in runMap) calls it.
inline float signedLoopDistance(float from, float to, float loopLength, int dir) {
    if (dir >= 0) {
        float d = to - from;
        if (d < -loopLength * 0.5f) d += loopLength;   // wrap: target ahead
        return d;
    }
    float d = from - to;
    if (d < -loopLength * 0.5f) d += loopLength;       // wrap: target behind
    return d;
}

// ── Universal rail-space position resolver ──
// pos = route.railStartIdx * 1.25 + dist resolves ANY (routeID, dist) on
// ANY line, because the rail index IS the line's kilometer-post space:
// every route satisfies (railEndIdx - railStartIdx)*1.25 ==
// (pointCount - 1)*1.25 (verified 100% over all 1220+3179+742+2914
// routes of the four shipped lines), so routes tile the rail axis
// contiguously at 1.25 m per rail. Unlike the route-2 chain walk (which
// only reaches the fraction of each map the forward chain covers — 38%
// YAM, 17% TOK, 6% OSA, 1% CHU of the event rows), this resolves every
// event. Position origin = rail 0; callers subtract a run-space
// reference exactly like chain meters. Lives here (asset layer) because
// both the event pipeline (event_system.h) and the route loader consume
// it — the position rule has to be the single one the run layer uses.
inline float railPositionAt(const MapData& lineMap, int routeId, float dist) {
    if (routeId < 0 || routeId >= static_cast<int>(lineMap.routeTable.count)) {
        return -1.0f;
    }
    const RouteTableEntry& e = lineMap.routeTable.entries[routeId];
    if (e.railStartIdx < 0) return -1.0f;
    const float len = (e.pointCount - 1) * 1.25f;
    // 2026-10-01: the position = the CHAIN-meter walk index (the
    // routeChainMeter finalize walk), not railStartIdx * 1.25 — on the
    // Yamanote B map the RouteTable's rail indices live in a different
    // space than the chain walk (route 1651: railStartIdx 25016 vs the
    // chain position ~12481 m), and every downstream consumer (the pack
    // windows, the swap keying) indexes the chain space.
    if (routeId < static_cast<int>(lineMap.routeChainMeter.size()) &&
        lineMap.routeChainMeter[static_cast<size_t>(routeId)] >= 0.0f) {
        const float chainM = lineMap.routeChainMeter[static_cast<size_t>(routeId)];
        return chainM + (dist < len ? dist : len);
    }
    return e.railStartIdx * 1.25f + (dist < len ? dist : len);
}

}  // namespace dgf
