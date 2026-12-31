// area_object_visibility_test.cpp — headless answer to "are the decoded G3
// area objects (the authored OkiTable placements) actually inside the driving
// camera's view frustum during normal play?"
//
// The 2026-08-12e session proved the authored placements decode and are
// submitted to the scene pass, but could not show any of them on screen; a
// live A/B capture failed three times on the intermittent startup segfault.
// This test replaces that capture with a data-only check.
//
// The camera is the RENDERER'S camera, not a lookalike: the pose and the
// projection come from src/render/scene_camera.h, which gl_renderer.h itself
// consumes (the helpers used to live inside gl_renderer.h, which is entirely
// inside `#ifdef DGF_HAS_SDL2` and unreachable from a test). The train
// position is produced the way the game produces it —
// routePositionAtChainMeters() -> AreaRouteBinding::samplePosition() — and
// the look-at target is the scene pass's samples[1], i.e. +kTrackSegmentLen
// (5 m) down the route. Live-checked against a running attract session
// (route 24/25/27, xyz within a metre of the values printed here).
//
// Rules compared at every pose:
//   FIXED  — the active pack is dgf::selectAreaPackWindow's pick (among the
//            containing windows, the one whose CENTRE is nearest — the
//            2026-08-13d correction of "the newest window that has begun"),
//            and the
//            object set is rebuilt on every swap, ordered nearest-first
//            around the TRAIN's live position (main.cpp, 2026-08-12f).
//   OLD-A  — the run-init object set only (lexicographic pack, never
//            rebuilt on swap), ordered around that pack's rail centroid.
//   OLD-B  — the FIRST containing window (the pre-fix swap rule).
// The active pack's own rail points are counted as the control.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>
#include <algorithm>
#include <filesystem>

#include "assets/map_data.h"
#include "assets/route_loader.h"
#include "assets/texture_mesh.h"
#include "assets/allz.h"
#include "render/scene_camera.h"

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
    std::string path;
    std::string name;
    int32_t start = 0;
    int32_t end = 0;
    AreaPackData data;
    std::vector<OkiPlacement> places;
};

static bool loadPack(const std::string& path, Pack* out) {
    std::vector<uint8_t> raw = readFile(path);
    if (raw.empty()) return false;
    if (allzHeaderCheck(raw.data(), raw.size()) <= 0) return false;
    auto dec = allzDecompress(raw.data(), raw.size());
    auto cont = parseDat(dec.data(), dec.size());
    out->data = parseAreaPack(cont);
    if (out->data.railTable.count == 0) return false;
    out->path = path;
    out->name = std::filesystem::path(path).filename().string();
    out->start = out->data.railStart;
    out->end = out->start + static_cast<int32_t>(out->data.railTable.count);
    // The pack's own PDB model catalog bounds placement resolution, decoded
    // from the RAW file bytes exactly as main.cpp calls it.
    size_t catalogSize = 0;
    try {
        catalogSize = decodePdbModelCatalog(raw.data(), raw.size(), 0, 128).size();
    } catch (std::exception&) {
        catalogSize = 0;
    }
    out->places = resolveOkiPlacements(out->data, static_cast<int>(catalogSize));
    return true;
}

// The submitted subset: nearest-first around `anchor`, truncated at the draw
// budget, then counted against the clip volume. This models main.cpp's
// ordering and its 512 cap, but NOT its two skips (a placement whose remapped
// model id is outside the pack's PDB catalog, or whose cooked mesh is
// degenerate, is skipped without consuming budget) — so the real submitted set
// reaches slightly deeper into this same sorted list. The live log bounds the
// skips as rare (987 authored -> 512 placed) and every count below is >=115,
// so the distinction does not affect any verdict here.
static int submittedInFrustum(const std::vector<OkiPlacement>& src,
                              const float anchor[3], const Mat4& mvp) {
    std::vector<const OkiPlacement*> ord;
    ord.reserve(src.size());
    for (const auto& q : src) ord.push_back(&q);
    std::stable_sort(ord.begin(), ord.end(),
                     [&](const OkiPlacement* a, const OkiPlacement* b) {
                         const float ax = a->x - anchor[0];
                         const float az = a->z - anchor[2];
                         const float bx = b->x - anchor[0];
                         const float bz = b->z - anchor[2];
                         return ax * ax + az * az < bx * bx + bz * bz;
                     });
    if (ord.size() > 512) ord.resize(512);
    int n = 0;
    for (const auto* q : ord) {
        if (pointInFrustum(mvp, q->x, q->y, q->z)) ++n;
    }
    return n;
}

struct Totals {
    int poses = 0;
    int fixedVisible = 0;
    int oldRunInitVisible = 0;
    int oldFirstWindowVisible = 0;
    int railVisible = 0;
    int unsampled = 0;
};

// `chainPose` selects how the train pose is produced:
//   true  — the game's own path: routePositionAtChainMeters() through the
//           active bank's AreaRouteBinding::samplePosition(). Live-verified
//           on the Yamanote attract run (routes 24/25/27).
//   false — straight off the active pack's RailTable cell for the sampled
//           rail, +4 cells (5 m) ahead for the look-at. Used on the lines
//           whose chain-meter space does not map linearly onto rail index
//           (Chuo/Tokaido are point-to-point, Osaka is a bidirectional
//           ring), where the chain path returns routes that do not sample in
//           the sampled window at all. The camera math is identical; only
//           the anchor's provenance differs.
static void sweepLine(const std::string& dataDir, const char* lineDir,
                      bool chainPose, Totals* tot) {
    const std::string routeDir = dataDir + "/cddata/mapdata/" + lineDir;
    std::vector<uint8_t> mraw = readFile(routeDir + "/map.dat");
    if (mraw.empty() || allzHeaderCheck(mraw.data(), mraw.size()) <= 0) {
        std::printf("  %s: no map.dat — skipped\n", lineDir);
        return;
    }
    auto mdec = allzDecompress(mraw.data(), mraw.size());
    auto mcont = parseDat(mdec.data(), mdec.size());
    MapData lineMap = parseMapData(mcont);

    std::vector<std::string> packPaths;
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(routeDir, ec)) {
        if (!e.is_regular_file()) continue;
        const std::string name = e.path().filename().string();
        if (name.rfind("areapac", 0) == 0 && e.path().extension() == ".dat") {
            packPaths.push_back(e.path().string());
        }
    }
    std::sort(packPaths.begin(), packPaths.end());
    std::vector<Pack> packs;
    for (const auto& p : packPaths) {
        Pack pk;
        if (loadPack(p, &pk)) packs.push_back(std::move(pk));
    }
    if (packs.empty()) {
        std::printf("  %s: no area packs — skipped\n", lineDir);
        return;
    }
    std::sort(packs.begin(), packs.end(),
              [](const Pack& a, const Pack& b) { return a.start < b.start; });
    const int32_t loopRails = packs.back().end;

    size_t over512 = 0, minP = SIZE_MAX, maxP = 0;
    for (const auto& p : packs) {
        if (p.places.size() > 512) ++over512;
        minP = std::min(minP, p.places.size());
        maxP = std::max(maxP, p.places.size());
    }
    // The run-init pack: main.cpp picks the lexicographic minimum, before the
    // itinerary's start position is known.
    const Pack& runInit = *std::min_element(
        packs.begin(), packs.end(),
        [](const Pack& a, const Pack& b) { return a.name < b.name; });
    float centroid[3] = {0.0f, 0.0f, 0.0f};
    {
        double sx = 0.0, sz = 0.0;
        for (const auto& r : runInit.data.railTable.entries) { sx += r.x; sz += r.z; }
        const double n = static_cast<double>(runInit.data.railTable.entries.size());
        centroid[0] = static_cast<float>(sx / n);
        centroid[2] = static_cast<float>(sz / n);
    }
    std::printf("\n  %s: %zu packs, rails 0..%d, placements %zu..%zu, "
                "%zu packs over the 512 budget; run-init pack %s (rails %d..%d)\n",
                lineDir, packs.size(), loopRails, minP, maxP, over512,
                runInit.name.c_str(), runInit.start, runInit.end);

    const float aspect = 1280.0f / 720.0f;
    const float loopMeters = static_cast<float>(loopRails) * 1.25f;
    for (int k = 1; k <= 8; ++k) {
        const float meters = loopMeters * (static_cast<float>(k) / 9.0f);
        const int32_t rail = static_cast<int32_t>(meters / 1.25f) % loopRails;

        const Pack* first = nullptr;
        for (const auto& p : packs) {
            if (rail < p.start || rail >= p.end) continue;
            first = &p;
            break;
        }
        // The fixed rule is the shared selector (dgf::selectAreaPackWindow):
        // among the containing windows, the one whose centre is nearest —
        // 2026-08-13d, superseding "the newest window that has begun".
        const Pack* active = nullptr;
        {
            std::vector<std::pair<int32_t, int32_t>> spans;
            spans.reserve(packs.size());
            for (const auto& p : packs) spans.emplace_back(p.start, p.end);
            const int si = selectAreaPackWindow(spans, rail);
            if (si >= 0) active = &packs[static_cast<size_t>(si)];
        }
        if (active == nullptr) { ++tot->unsampled; continue; }

        // The game's own pose: route position from the line chain, sampled
        // through the ACTIVE area bank, look-at = +5 m (samples[1]).
        AreaRouteBinding binding;
        binding.lineMap = &lineMap;
        binding.activeArea = &active->data;
        RoutePosition rp = routePositionAtChainMeters(lineMap, meters);
        float pos[3], ah[3];
        bool posed = false;
        if (chainPose) {
            posed = binding.samplePosition(rp.routeId, rp.dist, pos) &&
                    binding.samplePosition(rp.routeId, rp.dist + 5.0f, ah);
        }
        if (!posed) {
            const size_t idx = static_cast<size_t>(rail - active->start);
            if (idx + 5 >= active->data.railTable.entries.size()) {
                ++tot->unsampled;
                continue;
            }
            const auto& h = active->data.railTable.entries[idx];
            const auto& a = active->data.railTable.entries[idx + 4];
            pos[0] = h.x; pos[1] = h.y; pos[2] = h.z;
            ah[0] = a.x; ah[1] = a.y; ah[2] = a.z;
            rp.routeId = -1;
        }
        // The renderer's cab (2026-10-17): the DefaultEye table (native
        // ViewType 0), type 2 = the Yamanote E231 record's +0x1c, with the
        // original's 40 deg FOV and 600 m far plane -- the same pose
        // gl_renderer.h draws, not the retired Cockpit/type-0 one.
        const SceneCameraPose cam =
            sceneCameraPose(SceneViewKind::DefaultEye, /*cockpitType=*/2, pos, ah);
        const Mat4 mvp = sceneViewProj(cam, aspect);

        const int inFixed = submittedInFrustum(active->places, cam.eye, mvp);
        const int inRunInit = submittedInFrustum(runInit.places, centroid, mvp);
        const int inFirst = submittedInFrustum(first->places, centroid, mvp);
        int inRail = 0;
        for (const auto& r : active->data.railTable.entries) {
            if (pointInFrustum(mvp, r.x, r.y, r.z)) ++inRail;
        }
        ++tot->poses;
        if (inFixed > 0) ++tot->fixedVisible;
        if (inRunInit > 0) ++tot->oldRunInitVisible;
        if (inFirst > 0) ++tot->oldFirstWindowVisible;
        if (inRail > 0) ++tot->railVisible;
        std::printf("    m=%8.0f rail %6d route %4d | rail pts %4d | FIXED %-14s"
                    " %4d/%-5zu | OLD-B first %-14s %4d | OLD-A run-init %4d\n",
                    meters, rail, rp.routeId, inRail, active->name.c_str(),
                    inFixed, active->places.size(), first->name.c_str(),
                    inFirst, inRunInit);
    }
}

int main() {
    const std::string dir = findDataDir();
    if (dir.empty()) {
        std::printf("SKIP: shipped Data/ not reachable\n");
        return 0;
    }
    Totals tot;
    sweepLine(dir, "yamanotea_d", /*chainPose=*/true, &tot);
    for (const char* line : {"chuoa_d", "osakaa_d", "tokaido_d"}) {
        sweepLine(dir, line, /*chainPose=*/false, &tot);
    }

    std::printf("\n  poses evaluated %d (unsampled %d): FIXED visible %d, "
                "OLD-B first-window %d, OLD-A run-init-only %d, control rail %d\n",
                tot.poses, tot.unsampled, tot.fixedVisible,
                tot.oldFirstWindowVisible, tot.oldRunInitVisible, tot.railVisible);

    CHECK(tot.poses >= 20, "poses were evaluated across all four lines");
    // Control: the camera must at least see the track it is standing on.
    CHECK(tot.railVisible == tot.poses,
          "control: the camera sees its own track at every pose");
    // The lock: with the active window chosen progressively and the object set
    // rebuilt per swap, authored area objects are in frustum throughout a run.
    CHECK(tot.fixedVisible == tot.poses,
          "authored area objects are in the camera frustum at EVERY pose, all lines");
    // Discrimination: the pre-fix behaviours must FAIL the same check,
    // otherwise this test proves nothing about the fix.
    CHECK(tot.oldRunInitVisible < tot.poses / 2,
          "the pre-fix run-init-only object set fails this check on most poses");
    CHECK(tot.oldFirstWindowVisible < tot.poses,
          "the pre-fix first-containing-window rule fails this check");

    std::printf(g_failures == 0 ? "ALL PASS\n" : "%d FAILURE(S)\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
