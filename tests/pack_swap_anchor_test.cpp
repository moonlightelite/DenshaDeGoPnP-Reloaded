// pack_swap_anchor_test.cpp — V26 regression lock: the area-pack swap must
// re-anchor the route cursor from RAIL-SPACE METRES, not by carrying the live
// routeId with a sub-rail remainder distance.
//
// The defect (live on the RPi, 2026-08-12n): main.cpp's swap block rebound the
// cursor as
//     { state.route.position.routeId,
//       (swapStart + runProgress) - rail * 1.25f }
// whose distance term is the sub-rail REMAINDER — always < 1.25 m. Every swap
// therefore threw away the train's whole within-route progress and snapped the
// cursor back to the start of its current route. Measured live at the first
// swap: `carriedDist=98.75 -> newDist=0.00`, and the live-vs-dead-reckoned gap
// then grew monotonically (0 m -> 98.8 m at 327 m run -> 217.5 m at 749 m ->
// 240 m at 1557 m). Once the lag exceeds the pack window's overlap, the
// cursor's route has no rails inside the loaded window, samplePosition()
// returns false, GameState::route.hasPositionXYZ goes false, and
// GLRenderer::writeScenePackets() early-outs — killing the scenery, the area
// objects, the weather AND the procedural track ribbon in one go. That is the
// blank 4500 m frame (docs/screenshots/2026-08-12m_yamanote1_4500m.png).
//
// Two data facts this test also locks, because the fix rests on them:
//   1. every Yamanote area pack's RouteTable MIRRORS the line map's
//      index-for-index (same count, same railStartIdx), so route ids are
//      global, not per-pack; and
//   2. rail-space metres therefore resolve to a route (railRoutePositionAt)
//      that the containing window can sample.
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#include <algorithm>

#include "assets/allz.h"
#include "assets/dat_loader.h"
#include "assets/map_data.h"
#include "assets/route_loader.h"

using namespace dgf;

static int g_failures = 0;
#define CHECK(cond, msg)                                                 \
    do {                                                                 \
        if (!(cond)) {                                                   \
            ++g_failures;                                                \
            std::printf("[FAIL] %s (%s:%d)\n", msg, __FILE__, __LINE__); \
        } else {                                                         \
            std::printf("[PASS] %s\n", msg);                             \
        }                                                                \
    } while (0)

static std::string findDataDir() {
    if (const char* env = std::getenv("DGF_DATA_DIR")) return env;
    const char* cands[] = {"Data", "../dgtyp3zzzz.tar/Data",
                           "$HOME/code/dgtyp3zzzz.tar/Data"};
    for (const char* c : cands) {
        std::ifstream probe(std::string(c) + "/cddata/mapdata/yamanotea_d/map.dat",
                            std::ios::binary);
        if (probe) return c;
    }
    return "";
}

static std::vector<uint8_t> readFile(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return {};
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)),
                                std::istreambuf_iterator<char>());
}

struct Pack {
    std::string name;
    int32_t start = 0;
    int32_t end = 0;
    AreaPackData data;
};

int main() {
    const std::string dataDir = findDataDir();
    if (dataDir.empty()) {
        std::printf("[SKIP] shipped Data/ not present\n");
        return 0;
    }
    const std::string mapDir = dataDir + "/cddata/mapdata/yamanotea_d";

    std::vector<uint8_t> mraw = readFile(mapDir + "/map.dat");
    std::vector<uint8_t> mdec =
        allzHeaderCheck(mraw.data(), mraw.size()) > 0
            ? allzDecompress(mraw.data(), mraw.size())
            : mraw;
    MapData lineMap = parseMapData(parseDat(mdec.data(), mdec.size()));
    CHECK(lineMap.hasRouteTable && lineMap.routeTable.count > 0,
          "yamanote line map route table loads");
    if (!lineMap.hasRouteTable) return 1;

    std::vector<Pack> packs;
    std::vector<std::string> paths;
    for (const auto& e : std::filesystem::directory_iterator(mapDir)) {
        const std::string n = e.path().filename().string();
        if (n.rfind("areapac", 0) == 0 && e.path().extension() == ".dat")
            paths.push_back(e.path().string());
    }
    std::sort(paths.begin(), paths.end());
    for (const auto& p : paths) {
        std::vector<uint8_t> raw = readFile(p);
        if (allzHeaderCheck(raw.data(), raw.size()) <= 0) continue;
        auto dec = allzDecompress(raw.data(), raw.size());
        Pack pk;
        pk.data = parseAreaPack(parseDat(dec.data(), dec.size()));
        if (pk.data.railTable.count == 0) continue;
        pk.name = std::filesystem::path(p).filename().string();
        pk.start = pk.data.railStart;
        pk.end = pk.start + static_cast<int32_t>(pk.data.railTable.count);
        packs.push_back(std::move(pk));
    }
    std::sort(packs.begin(), packs.end(),
              [](const Pack& a, const Pack& b) { return a.start < b.start; });
    CHECK(packs.size() > 10, "yamanote area-pack catalog loads");
    if (packs.empty()) return 1;

    // 1. Route tables mirror the line map index-for-index (the fix's premise:
    //    a route id resolved on the line map is meaningful in every pack).
    size_t mirrorBad = 0;
    for (const auto& pk : packs) {
        if (pk.data.routeTable.entries.size() != lineMap.routeTable.count) {
            ++mirrorBad;
            continue;
        }
        for (size_t i = 0; i < lineMap.routeTable.count; ++i) {
            if (pk.data.routeTable.entries[i].railStartIdx !=
                lineMap.routeTable.entries[i].railStartIdx) {
                ++mirrorBad;
                break;
            }
        }
    }
    CHECK(mirrorBad == 0,
          "every area pack's RouteTable mirrors the line map's (count + railStartIdx)");

    // 2. Drive rail-space metres across a long run and compare the two anchor
    //    rules at each swap, sampling with the same AreaRouteBinding the game
    //    uses. Start where the live run starts (route 24, rail 3210) and run
    //    15 km (a full Yamanote loop). The run used to be 6 km — enough while
    //    the selector was "newest window that has begun". Under the
    //    2026-08-13d nearest-centre rule the active window is centred on the
    //    train instead of trailing it, so the legacy anchor's snapped-back
    //    cursor still lands inside the loaded window for longer: its first
    //    sampling failure moves from ~4.5 km to 7540 m. The defect is
    //    unchanged (the drift is monotonic and the distance term is still the
    //    sub-rail remainder, locked below) — only the distance at which the
    //    window stops covering it up.
    const int32_t loopRails = packs.back().end;
    const float startMeters = 3210 * 1.25f;
    const float stepMeters = 5.0f;
    const float runMeters = 15000.0f;

    // The one shared rule (dgf::selectAreaPackWindow): among the containing
    // windows, the one whose centre is nearest (2026-08-13d).
    auto windowFor = [&](int32_t rail) -> const Pack* {
        std::vector<std::pair<int32_t, int32_t>> spans;
        spans.reserve(packs.size());
        for (const auto& pk : packs) spans.emplace_back(pk.start, pk.end);
        const int si = selectAreaPackWindow(spans, rail);
        return si < 0 ? nullptr : &packs[static_cast<size_t>(si)];
    };

    struct Result { int samples = 0; int ok = 0; float firstFailM = -1.0f;
                    int reanchors = 0; };
    Result fixed, legacy;
    RoutePosition legacyPos = railRoutePositionAt(lineMap, startMeters);
    RoutePosition fixedPos = legacyPos;
    CHECK(legacyPos.routeId >= 0, "run-start rail resolves to a route");
    const Pack* active = nullptr;

    // Both rules are modelled the way the game runs them: the cursor advances
    // every frame through AreaRouteBinding::move() (the physics seam), and is
    // RE-ANCHORED only when the area-pack window changes. Only the anchor rule
    // differs.
    for (float m = 0.0f; m <= runMeters; m += stepMeters) {
        const float global = startMeters + m;
        const int32_t rail =
            static_cast<int32_t>(global / 1.25f) % loopRails;
        const Pack* hit = windowFor(rail);
        if (hit == nullptr) continue;
        AreaRouteBinding b;
        b.lineMap = &lineMap;
        if (hit != active) {
            active = hit;
            b.activeArea = &active->data;
            // LEGACY rule: carry routeId, dist = the sub-rail remainder.
            legacyPos.dist = global - static_cast<float>(rail) * 1.25f;
            // FIXED rule: resolve the route that contains this global rail;
            // a rail no route covers (the shipped map has a few) keeps the
            // live cursor rather than inventing one — main.cpp does the same.
            const float swapMeters =
                static_cast<float>(rail) * 1.25f + std::fmod(global, 1.25f);
            const RoutePosition anchor = railRoutePositionAt(lineMap, swapMeters);
            if (anchor.routeId >= 0) {
                fixedPos = anchor;
                ++fixed.reanchors;
            }
        }
        b.activeArea = &active->data;

        float xyz[3];
        ++fixed.samples;
        if (fixedPos.routeId >= 0 &&
            b.samplePosition(fixedPos.routeId, fixedPos.dist, xyz)) {
            ++fixed.ok;
        } else if (fixed.firstFailM < 0.0f) {
            fixed.firstFailM = m;
        }
        ++legacy.samples;
        if (legacyPos.routeId >= 0 &&
            b.samplePosition(legacyPos.routeId, legacyPos.dist, xyz)) {
            ++legacy.ok;
        } else if (legacy.firstFailM < 0.0f) {
            legacy.firstFailM = m;
        }

        // Advance both cursors by the travelled metres (the physics seam).
        RoutePosition t1 = fixedPos;
        if (b.move(t1, stepMeters)) fixedPos = t1;
        RoutePosition t2 = legacyPos;
        if (b.move(t2, stepMeters)) legacyPos = t2;
    }

    std::printf("  fixed  anchor: %d/%d sampled, first failure at %.0f m\n",
                fixed.ok, fixed.samples, fixed.firstFailM);
    std::printf("  legacy anchor: %d/%d sampled, first failure at %.0f m\n",
                legacy.ok, legacy.samples, legacy.firstFailM);

    CHECK(fixed.ok == fixed.samples,
          "rail-metre anchor samples a real position at EVERY pose out to 15 km");
    CHECK(legacy.firstFailM >= 0.0f,
          "the legacy carry-routeId/remainder anchor DOES lose the position "
          "(guards the regression this test exists for)");

    // 3. The remainder term is structurally wrong: it can never exceed one
    //    rail cell, so any route position beyond 1.25 m is discarded.
    const float sampleGlobal = startMeters + 123.4f;
    const int32_t sampleRail =
        static_cast<int32_t>(sampleGlobal / 1.25f) % loopRails;
    const float remainder =
        sampleGlobal - static_cast<float>(sampleRail) * 1.25f;
    CHECK(remainder < 1.25f, "the legacy anchor's distance term is sub-rail");
    RoutePosition truth = railRoutePositionAt(lineMap, sampleGlobal);
    CHECK(truth.routeId >= 0 && truth.dist > 1.25f,
          "the true within-route distance at that pose is far larger");

    std::printf(g_failures == 0 ? "ALL PASS\n" : "%d FAILURES\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
