// tests/map_set_test.cpp — Locks the MapSet (0x1ed92d) port
// (src/graphics/map_set.h) against the disassembly.
//
// MapSet is a pure call sequence: it sets no local state, only commits the
// process global _MapArea (0x6f0430). This test binds recording fixtures to
// all 14 sub-call seams + the 3 global mirrors and locks:
//   * the exact call ORDER (both getCurProc branches: == 2 -> startDemo(1),
//     else -> CdSyncRead),
//   * the exact ARGUMENTS threaded through the data flow:
//       station ID  = getStationStatus()+0x18        (fixture 42)
//       name        = trStStationIDToName(_LineName, stId)  (7, 42 -> 5)
//       event       = trStGetMainStationEvent(5)
//       pos         = (float)(event->+0x04 -> +0x20 -> +0x10) * 1.25f
//                     (1000 * 1.25f = 1250.0f)
//       area        = PosToMapArea(1250.0f)          (fixture 9)
//       _MapArea    = 9 (the global is written)
//       GameLoadDataMap(9, MapBank=1)
//       GameMappingDataMap(MapBank=1)  (the 0x6f042c RE-READ)
//   * the tail: BgSetData, GameViewInit, TransAllTexFast, RendMapON.
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "graphics/map_set.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// ── Recording fixture ───────────────────────────────────────────────────────
struct Call {
  std::string name;
  int a0 = 0;
  int a1 = 0;
  float fa = 0.0f;
};
static std::vector<Call> log_;
static int curProcVal = 0;

// The three process-global mirrors (fixtures the port's pointer seams point
// at): 0x6f042c MapBank, 0x6f0430 _MapArea, 0x6f044c _LineName.
static int32_t fixMapBank = 1;
static int32_t fixMapArea = 0x12345678;
static int32_t fixLineName = 7;

// The data-flow fixtures (the objects the original pointer-chases).
static MapRailTrig fixTrig;
static MapEventTag fixTag;
static MapEventRecord fixEv;
static MapStationStatus fixSt;

static void bindFixtures() {
  fixTrig = {};
  fixTrig.mapPos10 = 1000;            // RAIL_TRIG+0x10 (signed)
  fixTag = {};
  fixTag.sourceTrig = &fixTrig;       // EVENT_TAG+0x20
  fixEv = {};
  fixEv.eventGame = &fixTag;          // event record +0x04
  fixSt = {};
  fixSt.stationId = 42;               // station_status+0x18
  fixMapArea = 0x12345678;            // sentinel: the port must overwrite it

  mapset_detail::g_mapBank = &fixMapBank;
  mapset_detail::g_mapArea = &fixMapArea;
  mapset_detail::g_lineName = &fixLineName;

  mapset_detail::bindSetMapData([] { log_.push_back({"setMapData"}); });
  mapset_detail::bindGetStationStatus([] {
    log_.push_back({"getStationStatus"});
    return &fixSt;
  });
  mapset_detail::bindTrStStationIDToName([](int lineName, int stId) {
    log_.push_back({"trStStationIDToName", lineName, stId});
    return 5;
  });
  mapset_detail::bindTrStGetMainStationEvent([](int name) -> const MapEventRecord* {
    log_.push_back({"trStGetMainStationEvent", name});
    return name == 5 ? &fixEv : nullptr;
  });
  mapset_detail::bindPosToMapArea([](float pos) {
    log_.push_back({"PosToMapArea", 0, 0, pos});
    return 9;
  });
  mapset_detail::bindGameLoadDataMap([](int area, int mapBank) {
    log_.push_back({"GameLoadDataMap", area, mapBank});
  });
  mapset_detail::bindGetCurProc([] {
    log_.push_back({"getCurProc"});
    return curProcVal;
  });
  mapset_detail::bindStartDemo([](int v) { log_.push_back({"startDemo", v}); });
  mapset_detail::bindCdSyncRead([] { log_.push_back({"CdSyncRead"}); });
  mapset_detail::bindGameMappingDataMap([](int mapBank) {
    log_.push_back({"GameMappingDataMap", 0, mapBank});
  });
  mapset_detail::bindBgSetData([] { log_.push_back({"BgSetData"}); });
  mapset_detail::bindGameViewInit([] { log_.push_back({"GameViewInit"}); });
  mapset_detail::bindTransAllTexFast([] { log_.push_back({"TransAllTexFast"}); });
  mapset_detail::bindRendMapON([] { log_.push_back({"RendMapON"}); });
}

static void checkOrder(const std::vector<Call>& log,
                       const std::vector<std::string>& want,
                       const char* tag) {
  char msg[96];
  std::snprintf(msg, sizeof(msg), "%s: call count (%zu vs %zu)", tag,
                log.size(), want.size());
  CHECK(log.size() == want.size(), msg);
  for (size_t i = 0; i < log.size() && i < want.size(); ++i) {
    std::snprintf(msg, sizeof(msg), "%s: call %zu is %s (want %s)", tag, i,
                  log[i].name.c_str(), want[i].c_str());
    CHECK(log[i].name == want[i], msg);
  }
}

int main() {
  bindFixtures();

  // ── 1. getCurProc != 2: the CdSyncRead branch ─────────────────────────────
  {
    log_.clear();
    curProcVal = 0;
    impl_MapSet();
    const std::vector<std::string> want = {
        "setMapData",            "getStationStatus",    "trStStationIDToName",
        "trStGetMainStationEvent", "PosToMapArea",      "GameLoadDataMap",
        "getCurProc",            "CdSyncRead",          "GameMappingDataMap",
        "BgSetData",             "GameViewInit",        "TransAllTexFast",
        "RendMapON",
    };
    checkOrder(log_, want, "s1");
    CHECK(log_.size() == 13, "s1: 13 calls");
    // Argument threading:
    //   trStStationIDToName(_LineName=7, stationStatus+0x18=42)
    CHECK(log_[2].a0 == 7, "s1: trSt arg0 = _LineName (7)");
    CHECK(log_[2].a1 == 42, "s1: trSt arg1 = station_status+0x18 (42)");
    //   trStGetMainStationEvent(name=5)
    CHECK(log_[3].a0 == 5, "s1: event name arg (5)");
    //   PosToMapArea((float)1000 * 1.25f = 1250.0f)
    CHECK(log_[4].fa == 1250.0f, "s1: pos = railTrig+0x10 * 1.25f");
    //   GameLoadDataMap(area=9, MapBank=1)
    CHECK(log_[5].a0 == 9, "s1: load area arg (9)");
    CHECK(log_[5].a1 == 1, "s1: load MapBank arg (1)");
    //   _MapArea committed (0x6f0430)
    CHECK(fixMapArea == 9, "s1: _MapArea written (9)");
    //   GameMappingDataMap(MapBank=1) — the 0x6f042c re-read
    CHECK(log_[8].a1 == 1, "s1: mapping MapBank arg (1)");
  }

  // ── 2. getCurProc == 2: the startDemo(1) branch (no CdSyncRead) ───────────
  {
    log_.clear();
    curProcVal = 2;
    impl_MapSet();
    const std::vector<std::string> want = {
        "setMapData",            "getStationStatus",    "trStStationIDToName",
        "trStGetMainStationEvent", "PosToMapArea",      "GameLoadDataMap",
        "getCurProc",            "startDemo",           "GameMappingDataMap",
        "BgSetData",             "GameViewInit",        "TransAllTexFast",
        "RendMapON",
    };
    checkOrder(log_, want, "s2");
    CHECK(log_.size() == 13, "s2: 13 calls");
    CHECK(log_[7].a0 == 1, "s2: startDemo(1)");
    CHECK(fixMapArea == 9, "s2: _MapArea written (9)");
  }

  // ── 3. data-flow degeneration: a missing EVENT_TAG cursor chain ──────────
  // The original dereferences ev->+0x04 -> +0x20 -> +0x10 unconditionally;
  // the port null-guards the chain (crash safety) and feeds 0 to
  // PosToMapArea. With eventGame null: pos = (float)0 * 1.25f = 0.0f.
  {
    log_.clear();
    curProcVal = 0;
    fixEv.eventGame = nullptr;
    impl_MapSet();
    fixEv.eventGame = &fixTag;
    CHECK(log_.size() == 13, "s3: 13 calls");
    CHECK(log_[4].fa == 0.0f, "s3: null chain -> pos 0.0f");
  }

  std::printf(failures ? "map_set_test: %d FAIL\n" : "map_set_test: all PASS\n",
              failures);
  return failures ? 1 : 0;
}
