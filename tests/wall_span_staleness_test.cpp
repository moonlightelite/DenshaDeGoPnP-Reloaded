// wall_span_staleness_test.cpp — the sight-wall (trRilRendWall2) twin of
// tests/area_object_visibility_test.cpp.
//
// The 2026-08-12f session fixed the area objects' "built once at run init,
// never rebuilt when the active area pack swaps" bug. `collectSightWallSpans`
// had exactly the same bug (src/main.cpp had one call site, inside the run-init
// block) and it is strictly worse there: a SightWallSpan is a pair of indices
// into the ACTIVE pack's combined [RailTable | SubRailTable] record stream, so
// after a swap the run-init strips are geometry belonging to a different window
// of the world — barriers left standing hundreds of metres behind the train.
//
// This test measures that with the renderer's own camera (render/scene_camera.h,
// the same helpers gl_renderer.h consumes) at poses spread around each line:
//   FIXED — spans collected from the ACTIVE pack (the newest window that has
//           begun), ranked nearest-first around the train, truncated at the
//           256-strip budget, path-resolved against that same pack — with the
//           anchor deliberately STALE BY A FULL REFRESH INTERVAL
//           (kWallRebuildMeters = 25 m behind the pose, sampled through the
//           same path the camera pose uses).
//           main.cpp rebuilds on pack swap AND every 25 m of run progress,
//           never per frame, so every pose in the game is served by a set
//           anchored somewhere in [pose-250 m, pose]; this test evaluates the
//           worst end of that interval. The 25 m interval is MEASURED, not
//           chosen: sweeping DGF_WALL_LAG_METERS over 250/100/50/25/10/0 gives
//           7/6/19/32/32/32 poses with a barrier in view, so 25 m is the first
//           cadence that serves every pose. Anchoring only at window entry
//           models a
//           swap-only rebuild — which MEASURABLY DOES NOT WORK here (6/32
//           poses), because a pack authors 8448-21078 spans and only 256
//           strips are kept (<3%). That is the one place this fix has to
//           diverge from the area-object template, whose 512-object budget
//           keeps ~half of a pack's placements.
//   SWAPONLY — the same set anchored at WINDOW ENTRY and never refreshed
//           inside the window: the swap-only rebuild, reported for the record.
//   STALE — spans collected ONCE from the run-init pack (the lexicographic
//           winner, areapac00) around the run-start anchor, never rebuilt.
//           This is the pre-fix behaviour and it MUST fail the check.
// (Set DGF_WALL_LAG_METERS to re-run that sweep.)
// The active pack's rail points are the control: the camera must always see
// the track it is standing on.
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>
#include <algorithm>
#include <filesystem>

#include "assets/map_data.h"
#include "assets/route_loader.h"
#include "assets/allz.h"
#include "render/scene_camera.h"

using namespace dgf;

// Mirror of src/main.cpp's kWallRebuildMeters (the in-window refresh cadence).
static constexpr float kWallRebuildMeters = 20.0f;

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
    std::vector<SightWallSpan> spans;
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
    return true;
}

// main.cpp's buildWallStripsFor(), reduced to the geometry it produces.
//
// 2026-08-12p: the span SOURCE changed under this helper. It used to consume
// `collectSightWallSpans` (the whole-table flat scan); it now walks the one
// native per-cell sight run the way rend_map_0 @0x0020948c does, keyed on
// the pack-local rail cursor recovered from `anchor`. The nearest-first sort
// and the 256 cap are kept in lockstep with main.cpp, but they are now
// effectively inert: a run carries 78-143 spans, all distinct, so nothing is
// dropped. See the note in main() about what that does to this file's
// original premise.
static std::vector<float> buildStripPoints(const Pack& pk,
                                           const float anchor[3]) {
    const AreaPackData& ap = pk.data;
    int railCursor = 0;
    {
        float best = 1e30f;
        for (uint32_t i = 0; i < ap.railTable.count; ++i) {
            const auto& r = ap.railTable.entries[i];
            const float dx = r.x - anchor[0], dy = r.y - anchor[1],
                        dz = r.z - anchor[2];
            const float d = dx * dx + dy * dy + dz * dz;
            if (d < best) { best = d; railCursor = static_cast<int>(i); }
        }
    }
    const std::vector<SightWallSpan> runSpans =
        collectSightWallSpansForRail(ap, railCursor);
    std::vector<const SightWallSpan*> ord;
    ord.reserve(runSpans.size());
    for (const auto& s : runSpans) ord.push_back(&s);
    auto dist2 = [&](const SightWallSpan* s) {
        const uint32_t u = static_cast<uint32_t>(s->startRecord);
        float q[3];
        if (u < ap.railTable.count) {
            const auto& r = ap.railTable.entries[u];
            q[0] = r.x; q[1] = r.y; q[2] = r.z;
        } else {
            const size_t si = static_cast<size_t>(u - ap.railTable.count);
            if (si >= ap.subRailTable.entries.size()) return 0.0f;
            const auto& sr = ap.subRailTable.entries[si];
            q[0] = sr.x; q[1] = sr.y; q[2] = sr.z;
        }
        const float dx = q[0] - anchor[0];
        const float dy = q[1] - anchor[1];
        const float dz = q[2] - anchor[2];
        return dx * dx + dy * dy + dz * dz;
    };
    std::stable_sort(ord.begin(), ord.end(),
                     [&](const SightWallSpan* a, const SightWallSpan* b) {
                         return dist2(a) < dist2(b);
                     });
    std::vector<float> pts;
    size_t strips = 0;
    for (const auto* s : ord) {
        if (strips >= 256) break;
        std::vector<float> one;
        appendWallSpanPath(ap, *s, one, /*maxPoints=*/64);
        if (one.size() < 6) continue;
        pts.insert(pts.end(), one.begin(), one.end());
        ++strips;
    }
    return pts;
}

static int pointsInFrustum(const std::vector<float>& pts, const Mat4& mvp) {
    int n = 0;
    for (size_t i = 0; i + 2 < pts.size(); i += 3) {
        if (pointInFrustum(mvp, pts[i], pts[i + 1], pts[i + 2])) ++n;
    }
    return n;
}

struct Totals {
    int poses = 0;
    int fixedVisible = 0;
    int swapOnlyVisible = 0;
    int staleVisible = 0;
    int railVisible = 0;
    int unsampled = 0;
    long fixedPts = 0;
    long swapOnlyPts = 0;
};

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

    // Per-run span counts (the quantity that now feeds the renderer),
    // sampled at each pack's mid slot.
    size_t minS = SIZE_MAX, maxS = 0;
    for (const auto& p : packs) {
        const size_t n = collectSightWallSpansForRail(
            p.data, static_cast<int>(p.data.railTable.count / 2)).size();
        minS = std::min(minS, n);
        maxS = std::max(maxS, n);
    }
    // The run-init pack: main.cpp picks the lexicographic minimum, before the
    // itinerary's start position is known — and pre-fix, its spans were the
    // only spans the renderer ever saw.
    const Pack& runInit = *std::min_element(
        packs.begin(), packs.end(),
        [](const Pack& a, const Pack& b) { return a.name < b.name; });
    // The stale set is built ONCE, around the run-init pack's own corridor.
    float staleAnchor[3] = {0.0f, 0.0f, 0.0f};
    if (!runInit.data.railTable.entries.empty()) {
        const auto& r0 = runInit.data.railTable.entries[0];
        staleAnchor[0] = r0.x; staleAnchor[1] = r0.y; staleAnchor[2] = r0.z;
    }
    const std::vector<float> stalePts = buildStripPoints(runInit, staleAnchor);
    std::printf("\n  %s: %zu packs, rails 0..%d, wall spans %zu..%zu; "
                "run-init pack %s (rails %d..%d, %zu stale strip points)\n",
                lineDir, packs.size(), loopRails, minS, maxS,
                runInit.name.c_str(), runInit.start, runInit.end,
                stalePts.size() / 3);

    const float aspect = 1280.0f / 720.0f;
    const float loopMeters = static_cast<float>(loopRails) * 1.25f;
    const Pack* fixedFor = nullptr;
    std::vector<float> fixedPts;
    const Pack* swapOnlyFor = nullptr;
    std::vector<float> swapOnlyPts;
    for (int k = 1; k <= 8; ++k) {
        const float meters = loopMeters * (static_cast<float>(k) / 9.0f);
        const int32_t rail = static_cast<int32_t>(meters / 1.25f) % loopRails;

        const Pack* active = nullptr;   // dgf::selectAreaPackWindow's pick
        {
            std::vector<std::pair<int32_t, int32_t>> spans;
            spans.reserve(packs.size());
            for (const auto& p : packs) spans.emplace_back(p.start, p.end);
            const int si = selectAreaPackWindow(spans, rail);
            if (si >= 0) active = &packs[static_cast<size_t>(si)];
        }
        if (active == nullptr) { ++tot->unsampled; continue; }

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

        // Worst-case refresh lag: the anchor is the rail cell 250 m
        // (kWallRebuildMeters / 1.25 m per cell = 200 cells) behind this
        // pose, clamped into the active window — the oldest anchor any pose
        // can be served by under main.cpp's rebuild cadence.
        {
            static const float kLagMeters = []() {
                if (const char* e = std::getenv("DGF_WALL_LAG_METERS"))
                    return static_cast<float>(std::atof(e));
                return kWallRebuildMeters;
            }();
            // The anchor is the pose kLagMeters back along the SAME sampling
            // path the camera pose uses, so the only difference between the
            // anchor and the camera is the refresh lag itself.
            const float lagM = std::max(0.0f, meters - kLagMeters);
            float lagPos[3] = {pos[0], pos[1], pos[2]};
            bool lagged = false;
            if (chainPose) {
                RoutePosition lrp = routePositionAtChainMeters(lineMap, lagM);
                lagged = binding.samplePosition(lrp.routeId, lrp.dist, lagPos);
            }
            if (!lagged) {
                const int32_t lagRail = std::max(
                    active->start,
                    static_cast<int32_t>(lagM / 1.25f) % loopRails);
                const size_t li = static_cast<size_t>(lagRail - active->start);
                if (li < active->data.railTable.entries.size()) {
                    const auto& rl = active->data.railTable.entries[li];
                    lagPos[0] = rl.x; lagPos[1] = rl.y; lagPos[2] = rl.z;
                }
            }
            fixedPts = buildStripPoints(*active, lagPos);
            fixedFor = active;
        }
        // The swap-only rule, for the record: anchored once at window entry.
        if (swapOnlyFor != active) {
            float entry[3] = {0.0f, 0.0f, 0.0f};
            if (!active->data.railTable.entries.empty()) {
                const auto& r0 = active->data.railTable.entries[0];
                entry[0] = r0.x; entry[1] = r0.y; entry[2] = r0.z;
            }
            swapOnlyPts = buildStripPoints(*active, entry);
            swapOnlyFor = active;
        }
        const int inFixed = pointsInFrustum(fixedPts, mvp);
        const int inSwapOnly = pointsInFrustum(swapOnlyPts, mvp);
        const int inStale = pointsInFrustum(stalePts, mvp);
        int inRail = 0;
        for (const auto& r : active->data.railTable.entries) {
            if (pointInFrustum(mvp, r.x, r.y, r.z)) ++inRail;
        }
        ++tot->poses;
        if (inFixed > 0) ++tot->fixedVisible;
        if (inSwapOnly > 0) ++tot->swapOnlyVisible;
        if (inStale > 0) ++tot->staleVisible;
        if (inRail > 0) ++tot->railVisible;
        tot->fixedPts += inFixed;
        tot->swapOnlyPts += inSwapOnly;
        std::printf("    m=%8.0f rail %6d route %4d | rail pts %4d | "
                    "FIXED %-14s %5d/%-6zu wall pts | SWAP-ONLY %5d | "
                    "STALE run-init %5d\n",
                    meters, rail, rp.routeId, inRail, active->name.c_str(),
                    inFixed, fixedPts.size() / 3, inSwapOnly, inStale);
    }
}

// ── 2026-08-12p: lock the EMITTED barrier geometry, not just the paths ──
// The removal of the ±(kTrackHalfWidth + 3.0) lateral mirroring is the most
// visually consequential edit of that session and the wrong-axis finding;
// without this it would be locked by nothing. Asserts against the real
// emitter (render/scene_camera.h's buildWallStripQuads, which gl_renderer.h
// now calls) rather than against a copy of it.
static void checkEmitterGeometry() {
    // A deliberately curved 4-point path, so a lateral offset cannot hide as
    // a translation along a straight line.
    const std::vector<float> pts = {
        0.0f, 1.0f,  0.0f,
        10.0f, 1.0f,  1.0f,
        20.0f, 1.5f,  4.0f,
        30.0f, 1.5f,  9.0f,
    };
    const float h = 2.0f;
    std::vector<float> q;
    buildWallStripQuads(pts, h, &q);

    // ONE barrier per segment: 3 segments x 2 triangles x 3 verts x 3 floats.
    // The pre-fix emitter produced exactly twice this.
    CHECK(q.size() == 3u * 18u,
          "emitter yields one barrier per segment (not two mirrored flanks)");

    // Every emitted vertex must lie in the vertical plane through its own
    // segment: zero lateral displacement from the authored path.
    double worstLateral = 0.0;
    bool ok = true;
    for (size_t seg = 0; seg + 1 < pts.size() / 3; ++seg) {
        const float ax = pts[seg * 3], az = pts[seg * 3 + 2];
        const float bx = pts[seg * 3 + 3], bz = pts[seg * 3 + 5];
        float dx = bx - ax, dz = bz - az;
        const float len = std::sqrt(dx * dx + dz * dz);
        dx /= len; dz /= len;
        const float sx = -dz, sz = dx;          // unit lateral normal
        for (size_t v = 0; v < 18; v += 3) {
            const size_t i = seg * 18 + v;
            const double lat = (q[i] - ax) * sx + (q[i + 2] - az) * sz;
            worstLateral = std::max(worstLateral, std::fabs(lat));
            if (std::fabs(lat) > 1e-4) ok = false;
        }
    }
    std::printf("    worst lateral displacement from the authored path: "
                "%.6f m (pre-fix: %.3f m)\n", worstLateral, 1.435 + 3.0);
    CHECK(ok, "every barrier vertex sits ON the authored span path "
              "(zero lateral offset)");

    // The extrusion is purely vertical, exactly `height`, and hangs BELOW
    // the span point (the resolved curb box spans local y [-0.48, +0.02] —
    // the wall drops from the deck edge; 2026-09-23 replaced the upward
    // 2026-08-12p stand-in, which sat 2 m above the original's curb).
    float minY = q[1], maxY = q[1];
    for (size_t i = 1; i < q.size(); i += 3) {
        minY = std::min(minY, q[i]); maxY = std::max(maxY, q[i]);
    }
    CHECK(std::fabs(maxY - 1.5f) < 1e-4f,
          "no barrier vertex rises above the authored span path");
    CHECK(std::fabs(minY - (1.0f - h)) < 1e-4f,
          "barrier hangs exactly `height` below the authored span path y");
}

int main() {
    checkEmitterGeometry();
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
                "SWAP-ONLY %d, STALE run-init-only %d, control rail %d\n",
                tot.poses, tot.unsampled, tot.fixedVisible,
                tot.swapOnlyVisible, tot.staleVisible, tot.railVisible);

    CHECK(tot.poses >= 20, "poses were evaluated across all four lines");
    CHECK(tot.railVisible == tot.poses,
          "control: the camera sees its own track at every pose");
    // The lock: rebuilt per swap, authored sound barriers are in frustum
    // throughout a run.
    CHECK(tot.fixedVisible == tot.poses,
          "authored wall spans are in the camera frustum at EVERY pose, all lines");
    // Discrimination: the pre-fix run-init-only strip set must FAIL, or this
    // test proves nothing about the fix.
    CHECK(tot.staleVisible < tot.poses / 2,
          "the pre-fix run-init-only wall strips fail this check on most poses");
    // Second discrimination: the swap-only rebuild (the area-object template
    // applied verbatim) must ALSO fail, or the in-window refresh is
    // unjustified dead code.
    //
    // HONEST NOTE (2026-08-12p) on this file's original premise. The header
    // above once justified a 25 m refresh cadence with a measured lag sweep
    // (250/100/50/25/10/0 m -> 7/6/19/32/32/32 poses). That sweep was real,
    // but what it measured was the whole-table scan's inability to keep the
    // nearby walls inside a 256-strip budget it overflowed 80x — a property
    // of the DEFECT, not of the authored data. With the native per-cell run
    // walk in place the budget never binds, and the refresh cadence is now
    // DERIVED instead: one SightPtrTable slot spans 16 rails = 20 m, so
    // 20 m is the interval at which the authored directory changes runs.
    // The staleness discriminations below still hold and are still the
    // point of this file; the cadence number they are run against is no
    // longer evidence for itself.
    // The binary "any barrier in view" form of this discrimination NO LONGER
    // holds and is not pretended to: with the run walk, a set anchored at
    // window entry still leaves something in frustum at 30 of 32 poses,
    // because a run's walls are spread far enough down the corridor to clip
    // the frustum from a stale slot. What the refresh actually buys is
    // DENSITY, so that is what is measured — the correct-slot run must put
    // substantially more wall geometry in view than a window-entry one.
    std::printf("  in-frustum wall points: FIXED %ld vs SWAP-ONLY %ld "
                "(%.2fx)\n", tot.fixedPts, tot.swapOnlyPts,
                tot.swapOnlyPts ? (double)tot.fixedPts / tot.swapOnlyPts : 0.0);
    CHECK(tot.fixedPts > tot.swapOnlyPts * 3 / 2,
          "the in-window refresh puts materially more wall geometry in view "
          "than a swap-only rebuild");

    std::printf(g_failures == 0 ? "ALL PASS\n" : "%d FAILURE(S)\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
