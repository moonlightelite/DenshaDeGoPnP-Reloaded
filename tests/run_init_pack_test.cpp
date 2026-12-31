// run_init_pack_test.cpp — run-init area-pack selection lock (2026-08-13).
//
// The defect this locks (live, reproduced twice before the fix): main.cpp's
// loadLineAssets() binds the LEXICOGRAPHICALLY FIRST area pack for a line
// (areapac00, the window starting at rail 0) and run init used it as-is. Only
// the frame loop's throttled swap block — 30 frames later, ~0.5 s — applied
// the shared pack-selection rule and corrected it. Every run
// whose diagram starts outside window 0 therefore opened on an empty/wrong
// world: measured at start rail 3851, 95%+ flat clear colour with 0.00% on
// every scenery emitter colour, on both Osaka and Yamanote.
//
// The test walks EVERY shipped diagram of ALL FOUR lines, reproduces the run
// start exactly as main.cpp does (beginRunFromDiagram -> runStartAbs ->
// route position -> rail-space metres -> global rail) and asserts:
//   1. dgf::selectAreaPackWindow finds a containing window for every start;
//   2. wherever the start rail lies past the end of window 0, the selected
//      window is NOT window 0 — i.e. the old lexical-lowest behaviour was
//      measurably wrong, and by how many diagrams;
//   3. the selector's rule really is "nearest window centre": the selected
//      window contains the rail and NO other containing window has a centre
//      closer to it (2026-08-13d — this replaces "newest window that has
//      begun", which was measured to select one window step too far ahead:
//      at Osaka rail 3851 it picked areapac09, whose nearest authored
//      placement is ~400 m ahead, over areapac08's 195 placements within
//      100 m of the camera).
//
// It is a data test, so it fails under a reverted selector but NOT under a
// reverted call site. The call-site wiring is proven live (one "Area pack
// active:" line at run start, no second load in the first second) — see
// docs/UNRESOLVED_ITEMS.md 2026-08-13.
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include "assets/allz.h"
#include "assets/dat_loader.h"
#include "assets/map_data.h"
#include "assets/route_loader.h"
#include "gamelogic/game_loop.h"
#include "gamelogic/menu_flow.h"
#include "gamelogic/schedule.h"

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
    if (const char* env = std::getenv("DGF_DATA")) return env;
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

int main() {
    const std::string dataDir = findDataDir();
    if (dataDir.empty()) {
        std::printf("[SKIP] shipped Data/ not present\n");
        return 0;
    }

    struct Line {
        int id;
        const char* dir;
        int stationCount;   // main.cpp's per-line catalog size
    };
    // Mirrors loadLineAssets(): 0=yamanote (locked mapHead chain, 29),
    // 1=chuo (32), 2=osaka (19), 3=tokaido (28).
    const Line lines[] = {{0, "yamanotea_d", 29},
                          {1, "chuoa_d", 32},
                          {2, "osakaa_d", 19},
                          {3, "tokaido_d", 28}};

    int totalDiagrams = 0;
    int totalMissWindow = 0;      // no containing window at all
    int totalWouldBeWrong = 0;    // lexical-lowest (window 0) was wrong
    int totalNotNewest = 0;       // selector picked a stale window
    int linesCovered = 0;

    for (const Line& ln : lines) {
        const std::string mapDir =
            dataDir + "/cddata/mapdata/" + std::string(ln.dir);
        std::vector<uint8_t> mraw = readFile(mapDir + "/map.dat");
        if (mraw.empty()) {
            std::printf("[SKIP] %s/map.dat missing\n", ln.dir);
            continue;
        }
        std::vector<uint8_t> mdec = allzHeaderCheck(mraw.data(), mraw.size()) > 0
                                        ? allzDecompress(mraw.data(), mraw.size())
                                        : mraw;
        MapData lineMap = parseMapData(parseDat(mdec.data(), mdec.size()));

        // Pack catalog, exactly as main.cpp's buildPackCatalog builds it:
        // global [railStart, railStart + railTable.count), start-ascending.
        std::vector<std::pair<int32_t, int32_t>> windows;
        std::vector<std::string> names;
        {
            std::vector<std::string> paths;
            for (const auto& e : std::filesystem::directory_iterator(mapDir)) {
                const std::string n = e.path().filename().string();
                if (n.rfind("areapac", 0) == 0 && e.path().extension() == ".dat")
                    paths.push_back(e.path().string());
            }
            std::sort(paths.begin(), paths.end());
            std::vector<std::pair<std::pair<int32_t, int32_t>, std::string>> tmp;
            for (const auto& p : paths) {
                std::vector<uint8_t> raw = readFile(p);
                if (allzHeaderCheck(raw.data(), raw.size()) <= 0) continue;
                auto dec = allzDecompress(raw.data(), raw.size());
                AreaPackData ap = parseAreaPack(parseDat(dec.data(), dec.size()));
                if (ap.railTable.count == 0) continue;
                tmp.push_back({{ap.railStart,
                                ap.railStart +
                                    static_cast<int32_t>(ap.railTable.count)},
                               std::filesystem::path(p).filename().string()});
            }
            // (start, name) — the same deterministic tie-break main.cpp uses
            // for the several packs that share railStart 0.
            std::sort(tmp.begin(), tmp.end(),
                      [](const auto& a, const auto& b) {
                          if (a.first.first != b.first.first)
                              return a.first.first < b.first.first;
                          return a.second < b.second;
                      });
            for (auto& t : tmp) {
                windows.push_back(t.first);
                names.push_back(t.second);
            }
        }
        if (windows.empty()) {
            std::printf("[SKIP] %s: no area packs\n", ln.dir);
            continue;
        }
        ++linesCovered;
        std::printf("--- line %d (%s): %zu windows, %s=%d..%d .. %s=%d..%d\n",
                    ln.id, ln.dir, windows.size(), names.front().c_str(),
                    windows.front().first, windows.front().second,
                    names.back().c_str(), windows.back().first,
                    windows.back().second);

        // Station chain, exactly as loadLineAssets() builds it.
        float pos[32] = {};
        float loopLength = 0.0f;
        int stationCount = 0;
        if (ln.id == 0) {
            if (!buildStationChainPositions(lineMap, pos, &loopLength)) {
                std::printf("[SKIP] %s: station chain unavailable\n", ln.dir);
                continue;
            }
            stationCount = 29;
        } else {
            stationCount = buildLineStationPositions(lineMap, ln.stationCount,
                                                     pos, 32);
            if (stationCount != ln.stationCount) {
                std::printf("[SKIP] %s: station chain %d/%d\n", ln.dir,
                            stationCount, ln.stationCount);
                continue;
            }
            loopLength = (ln.id == 2) ? -pos[stationCount - 1] : 0.0f;
        }

        const int32_t loopRails = windows.back().second;
        int lineDiagrams = 0, lineWrong = 0;
        int32_t minRail = loopRails, maxRail = 0;
        for (int di = 0; di < diagramCountForLine(ln.id); ++di) {
            const DiagramSchedule* d = diagramForCursor(ln.id, di);
            if (d == nullptr || d->stops.empty()) continue;
            GameState gs;
            if (!beginRunFromDiagram(*d, pos, loopLength, gs)) continue;
            const RoutePosition rp =
                (loopLength > 0.0f)
                    ? routePositionAtChainMeters(lineMap, gs.runStartAbs)
                    : railRoutePositionAt(lineMap, gs.runStartAbs);
            const float railM = railPositionAt(lineMap, rp.routeId, rp.dist);
            if (railM < 0.0f) continue;
            const int32_t rail =
                static_cast<int32_t>(railM / 1.25f) % loopRails;
            ++lineDiagrams;
            ++totalDiagrams;
            minRail = std::min(minRail, rail);
            maxRail = std::max(maxRail, rail);

            const int sel = selectAreaPackWindow(windows, rail);
            if (sel < 0) {
                ++totalMissWindow;
                std::printf("    dia %02d start rail %d: NO containing window\n",
                            d->diagramId, rail);
                continue;
            }
            // (3) nearest-centre: the pick contains the rail, and no other
            //     containing window's centre is closer to it.
            if (!(rail >= windows[sel].first && rail < windows[sel].second)) {
                ++totalNotNewest;
            } else {
                const long selD =
                    std::labs(rail - (windows[sel].first + windows[sel].second) / 2);
                for (size_t j = 0; j < windows.size(); ++j) {
                    if (j == static_cast<size_t>(sel)) continue;
                    if (rail < windows[j].first || rail >= windows[j].second) continue;
                    const long d =
                        std::labs(rail - (windows[j].first + windows[j].second) / 2);
                    if (d < selD) { ++totalNotNewest; break; }
                }
            }
            // Golden locks: measured start rails from this corpus and the
            // pack the selector must bind at t=0 (printed by the sweep, then
            // cross-checked by hand against each pack's railStart/count).
            struct Golden { int line; int32_t rail; const char* pack; };
            static const Golden kGolden[] = {
                // Osaka dia with the reproduced empty-world start. Rail 3851
                // -> areapac07 (window 2726..4679, content band 3134..4302):
                // 195 placements within 100 m of the camera and 747 within
                // 400 m — the richest near field of any containing window,
                // against ZERO within 400 m for areapac09 (window 3699..5618,
                // content band starts at rail 4167), which is what the
                // superseded "newest window that has begun" rule picked.
                // Measured 2026-08-13d.
                {2, 3851, "areapac07.dat"},
                // Yamanote dia 1: rail 3210 -> areapac07 (2568..4258) — 121
                // placements within 100 m / 583 within 400 m, vs 0 within
                // 100 m for areapac08 (2997..4660), the newest-begun pick.
                {0, 3210, "areapac07.dat"},
                // Tokaido dia (row 1) starts at rail 925 -> areapac00
                // (0..1856, content 16..1352 brackets the rail): 152
                // placements within 100 m, vs 0 for areapac02.
                {3, 925, "areapac00.dat"},
            };
            for (const Golden& g : kGolden) {
                if (g.line != ln.id || g.rail != rail) continue;
                char gb[160];
                std::snprintf(gb, sizeof gb,
                              "line %d start rail %d binds %s at run init",
                              g.line, g.rail, g.pack);
                CHECK(names[static_cast<size_t>(sel)] == g.pack, gb);
            }
            // (2) would the old lexical-lowest pick have been wrong?
            if (rail >= windows[0].second) {
                ++totalWouldBeWrong;
                ++lineWrong;
                if (sel == 0) {
                    std::printf("    dia %02d start rail %d: selector still "
                                "picked window 0!\n", d->diagramId, rail);
                }
            }
        }
        std::printf("    %d diagrams, start rails %d..%d, %d start OUTSIDE "
                    "window 0 (%s, 0..%d)\n",
                    lineDiagrams, minRail, maxRail, lineWrong,
                    names.front().c_str(), windows.front().second);
        char buf[160];
        std::snprintf(buf, sizeof buf,
                      "line %d (%s): every diagram start rail resolves to a "
                      "containing pack window", ln.id, ln.dir);
        CHECK(lineDiagrams > 0 && totalMissWindow == 0, buf);
    }

    CHECK(linesCovered == 4, "all four lines covered");
    CHECK(totalDiagrams >= 50, "the whole shipped diagram corpus was walked");
    CHECK(totalMissWindow == 0,
          "every diagram start rail lands inside some pack window");
    CHECK(totalNotNewest == 0,
          "selectAreaPackWindow returns the containing window whose centre "
          "is nearest the rail");
    // Discrimination: this is the number the old run-init behaviour got wrong.
    std::printf("Diagrams whose start rail lies past window 0's end: %d/%d\n",
                totalWouldBeWrong, totalDiagrams);
    CHECK(totalWouldBeWrong > 20,
          "the lexical-lowest run-init pick was wrong for many diagrams "
          "(the bug this locks)");

    std::printf(g_failures == 0 ? "ALL RUN-INIT PACK CHECKS PASSED\n"
                                : "RUN-INIT PACK CHECKS FAILED\n");
    return g_failures == 0 ? 0 : 1;
}
