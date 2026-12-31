// pack_select_test.cpp - the in-run area-pack selection (assets/pack_select.h) on the Osaka 31 leg-2 case.
//
// Evidence: Osaka 31 (diagram row 31, autostart 2:1), leg 2 start = the cab stands at 桜ノ宮 on route 519 dist 207.68 (the
// original's registers: runRoute 519, runRouteDist 207.676, mainRailTag 7553). Route 519 = rails 7387..7554 of osakab_d;
// the partition (map.dat entry 5, _MapHead) is area 12 at its start rail and area 13 past the midpoint _MapHead[12].+8 = 7464,
// where MainGameMapCheck 0x1edd48 flips _MapArea while the train moves forward. The previous host rule anchored the pack on the
// route's start rail (area 12) until the cursor entered route 521 at rail 7555, so the cab stood at its station with areapac12
// resident while the original has areapac13 (the buildings ahead of the cab are authored in areapac13 only).
// This test locks:
//   * mapCheckArea: forward flips at tag > mid[area], backward at tag < mid[area - 1] (hysteresis), a parked train never flips,
//   * the real osakab_d partition: driving leg 1 from rail 6273 (area 10) to the stop at 7553 passes the flips 11 / 12 / 13 and
//     ends in area 13, whose window (areapac13) covers all of route 519,
//   * the old rule's answer (the route start's pack, areapac12) differs, which is the bug.
// The data part is skipped (not failed) when the Data tree has no osakab_d.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "assets/allz.h"
#include "assets/dat_loader.h"
#include "assets/map_data.h"
#include "assets/pack_select.h"
#include "graphics/pos_to_map_area.h"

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
    const char* cands[] = {"Data", "../dgtyp3zzzz.tar/Data", "$HOME/code/dgtyp3zzzz.tar/Data"};
    for (const char* c : cands) {
        std::ifstream probe(std::string(c) + "/cddata/mapdata/osakab_d/map.dat", std::ios::binary);
        if (probe) return c;
    }
    return "";
}

static std::vector<uint8_t> readFile(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return {};
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

static bool loadWindow(const std::string& path, PackSelWindow* w) {
    std::vector<uint8_t> raw = readFile(path);
    if (raw.empty() || allzHeaderCheck(raw.data(), raw.size()) <= 0) return false;
    auto dec = allzDecompress(raw.data(), raw.size());
    AreaPackData ap = parseAreaPack(parseDat(dec.data(), dec.size()));
    if (ap.railTable.count == 0) return false;
    w->start = ap.railStart;
    w->end = ap.railStart + static_cast<int32_t>(ap.railTable.count);
    return true;
}

int main() {
    // ── the pure rules ──
    {
        const PackSelWindow w13{6617, 8660};   // osakab_d areapac13 (rails 6617..8660)
        CHECK(packWindowCoversRoute(w13, 7387, 7554), "areapac13 window covers route 519 (rails 7387..7554)");
        CHECK(!packWindowCoversRoute(w13, 6400, 6700), "a route that starts below the window is not covered");
        CHECK(!packWindowCoversRoute(w13, 8600, 8700), "a route that ends past the window is not covered");
        CHECK(areaOfPackFileName("areapac13.dat") == 13 && areaOfPackFileName("areapac00.dat") == 0, "areapacNN.dat -> NN");
        CHECK(areaOfPackFileName("map.dat") == -1 && areaOfPackFileName(nullptr) == -1, "anything else -> -1");

        // mid[k] = _MapHead[k].+8: three areas, the last one the 0x1869f sentinel
        const int32_t mid[3] = {1000, 2000, 0x1869f};
        CHECK(mapCheckArea(0, 1000, +1, mid, 3) == 0, "forward: tag == mid does not flip (the test is mid < tag)");
        CHECK(mapCheckArea(0, 1001, +1, mid, 3) == 1, "forward: tag > mid[area] flips to area + 1");
        CHECK(mapCheckArea(0, 5000, +1, mid, 3) == 2, "forward: a jump walks to the area of the tag");
        CHECK(mapCheckArea(1, 1500, +1, mid, 3) == 1, "forward: inside the area nothing flips");
        CHECK(mapCheckArea(1, 5000, 0, mid, 3) == 1, "parked (_RunMove == 0): nothing flips");
        CHECK(mapCheckArea(1, 999, -1, mid, 3) == 0, "backward: tag < mid[area - 1] flips to area - 1");
        CHECK(mapCheckArea(1, 1000, -1, mid, 3) == 1, "backward: tag == mid[area - 1] does not flip");
        CHECK(mapCheckArea(1, 1500, -1, mid, 3) == 1,
              "hysteresis: a reverse run keeps the area although the partition of the tag may name the next one");
        CHECK(mapCheckArea(0, -50, -1, mid, 3) == 0, "backward at area 0 stays");
    }

    // ── the real Osaka B data ──
    const std::string data = findDataDir();
    if (data.empty()) {
        std::printf("[SKIP] no Data/cddata/mapdata/osakab_d (set DGF_DATA_DIR)\n");
        return g_failures == 0 ? 0 : 1;
    }
    const std::string dir = data + "/cddata/mapdata/osakab_d";
    std::vector<uint8_t> raw = readFile(dir + "/map.dat");
    CHECK(!raw.empty() && allzHeaderCheck(raw.data(), raw.size()) > 0, "osakab_d map.dat reads");
    if (raw.empty()) return 1;
    auto dec = allzDecompress(raw.data(), raw.size());
    MapData map = parseMapData(parseDat(dec.data(), dec.size()));
    // The _MapHead midpoints, as main.cpp fills them (impl_SetMapData: mid_i = nextLower + (upper_i - nextLower) / 2, the last
    // valid record gets the 0x1869f sentinel).
    auto& mh = map.mapHeads;
    CHECK(mh.size() >= 16, "osakab_d carries the area partition (map.dat entry 5)");
    if (mh.size() < 16) return 1;
    {
        size_t i = 0;
        int nextLower = mh[1].lowerBound;
        for (;;) {
            const int diff = mh[i].upperBound - nextLower;
            mh[i].midpoint = nextLower + diff / 2;
            i++;
            if (i + 1 >= mh.size()) break;
            nextLower = mh[i + 1].lowerBound;
            if (nextLower < 0) break;
        }
        if (i < mh.size()) mh[i].midpoint = 0x1869f;
    }
    std::vector<int32_t> mid;
    for (const auto& r : mh) {
        if (r.lowerBound < 0) break;
        mid.push_back(r.midpoint);
    }
    CHECK(mid.size() == 19 && mid[12] == 7464, "19 areas; _MapHead[12].+8 = 7464 (the area 12 -> 13 flip)");
    static const postomaparea_detail::MapRecord* table = nullptr;
    table = reinterpret_cast<const postomaparea_detail::MapRecord*>(mh.data());
    postomaparea_detail::bindMapHead(&table);
    auto partitionArea = [](int rail) { return impl_PosToMapArea(static_cast<float>(rail) * 1.25f); };

    const int kRoute = 519;
    CHECK(map.routeTable.count > static_cast<uint32_t>(kRoute), "route 519 exists");
    const RouteTableEntry& re = map.routeTable.entries[kRoute];
    CHECK(re.railStartIdx == 7387 && re.railEndIdx == 7554, "route 519 = rails 7387..7554");
    // The original's registers at the leg start: runRouteDist 207.676, mainRailTag 7553.
    const int tag = re.railStartIdx + static_cast<int>(207.676f / 1.25f);
    CHECK(tag == 7553, "route 519 dist 207.68 = rail tag 7553 (the original's mainRailTag)");
    CHECK(partitionArea(re.railStartIdx) == 12, "the route's start rail is in area 12 (the old rule's pack)");
    CHECK(partitionArea(tag) == 13, "the cab's rail tag 7553 is in area 13");

    // Leg 1 of Osaka 31 is driven from rail 6273 (area 10, areapac10 at the run init) forward to the stop at 7553.
    int area = 10;
    int flips[8] = {0};
    int nflip = 0, lastFlipTag = 0;
    for (int t = 6273; t <= 7553; ++t) {
        const int a = mapCheckArea(area, t, +1, mid.data(), static_cast<int>(mid.size()));
        if (a != area) {
            if (nflip < 8) flips[nflip++] = a;
            lastFlipTag = t;
            area = a;
        }
    }
    CHECK(nflip == 3 && flips[0] == 11 && flips[1] == 12 && flips[2] == 13, "driving 6273..7553: the areas flip 11, 12, 13");
    CHECK(lastFlipTag == 7465, "the flip to area 13 is at rail 7465 (the first tag past 7464), 88 rails before the stop");
    CHECK(area == 13, "at the stop (rail 7553) the resident area is 13");
    CHECK(mapCheckArea(area, tag, 0, mid.data(), static_cast<int>(mid.size())) == 13, "parked at the stop: still 13");

    PackSelWindow w12, w13;
    CHECK(loadWindow(dir + "/areapac12.dat", &w12) && loadWindow(dir + "/areapac13.dat", &w13), "areapac12 / areapac13 decode");
    std::printf("areapac12 [%d,%d) areapac13 [%d,%d)\n", w12.start, w12.end, w13.start, w13.end);
    // areapacNN spans the areas NN - 1 .. NN + 1 (rails _MapHead[NN-1].lower .. _MapHead[NN+1].upper).
    CHECK(w13.start == mh[12].lowerBound && w13.end == mh[14].upperBound + 1, "areapac13 window = _MapHead[12].lower .. [14].upper");
    CHECK(packWindowCoversRoute(w13, re.railStartIdx, re.railEndIdx), "areapac13 covers all of route 519: the pack of area 13 is used");
    // What the host did before: the pack of the route's start rail = area 12.
    CHECK(partitionArea(re.railStartIdx) != area, "the old rule (the route start's area) named the other pack: the missing skyline");

    std::printf("%s (%d failure%s)\n", g_failures == 0 ? "OK" : "FAILED", g_failures, g_failures == 1 ? "" : "s");
    return g_failures == 0 ? 0 : 1;
}
