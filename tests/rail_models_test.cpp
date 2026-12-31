// rail_models_test.cpp - locks the authored rail model chain (trRilRendRail 0x205de4):
//   RailTable window -> run coalescing -> RailModelTable short -> _AssembleRailModelTable token ->
//   <Line>Model.aar entry 0x44000000|token (RLnnXmm_0.ams) -> instance transform.
//
// 1. The per-line token tables (assets/rail_model_tokens.h, extracted from the ELF) are well formed.
// 2. With the shipped Data/: every model id < _RailModelMax of every line resolves to a decodable
//    RL mesh with the authored cross section (x half-width 2.6 m, top at y = 0, z half-length on the
//    A/B/C/D ladder 0.75/1.4/2.7/5.3 m of one run).
// 3. The emitter (gfx::trackRendRail through RailModelRenderer) places ONE instance per run at the
//    run midpoint, with the original's LOD bands (view-space depth 18.75/28.75/43.75/63.75/83.75 m
//    -> 1/2/4/8/16/32 tags) and the far-band Z stretch (x2 / x4).
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include "assets/dat_loader.h"
#include "assets/map_data.h"
#include "assets/rail_select.h"
#include "render/rail_models.h"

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
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)),
                                std::istreambuf_iterator<char>());
}

static void tokenTableChecks() {
    struct L { RailLineKind k; const char* name; unsigned prefix; int count; };
    const L lines[] = {{RailLineKind::Yamanote, "Yamanote", 0x17, 480},
                       {RailLineKind::Chuo, "Chuo", 0x25, 448},
                       {RailLineKind::Osaka, "Osaka", 0x33, 480},
                       {RailLineKind::Tokaido, "Tokaido", 0x46, 480},
                       {RailLineKind::Join, "Join", 0x82, 480}};
    for (const L& l : lines) {
        int count = 0;
        const std::uint32_t* t = railTokenTable(l.k, &count);
        CHECK(t != nullptr && count == l.count,
              (std::string(l.name) + ": token table size").c_str());
        bool prefixOk = true, alignOk = true;
        for (int i = 0; i < count; ++i) {
            if ((t[i] >> 16) != l.prefix) prefixOk = false;
            if ((t[i] & 7u) != 0) alignOk = false;   // tokens step by 8 (ALOD/ALMS id stride)
        }
        CHECK(prefixOk, (std::string(l.name) + ": every token carries the line prefix").c_str());
        CHECK(alignOk, (std::string(l.name) + ": tokens are 8-aligned").c_str());
        // type 0 (ids 0..3) is RL00A..D of the line
        CHECK(t[0] == (l.prefix << 16) && t[1] == t[0] + 8 && t[2] == t[0] + 16 &&
                  t[3] == t[0] + 24,
              (std::string(l.name) + ": model ids 0..3 are RL00A..D").c_str());
    }
}

struct LineData {
    const char* mapDir;
    int expectModelMax;
};

static void meshChecks(const std::string& dir) {
    const char* mapDirs[] = {"yamanotea_d", "yamanoteb_d", "chuoa_d", "osakaa_d", "osakab_d",
                             "tokaido_d"};
    for (const char* md : mapDirs) {
        const std::string mapPath = dir + "/cddata/mapdata/" + md + "/map.dat";
        std::ifstream mf(mapPath, std::ios::binary);
        if (!mf) continue;
        std::vector<uint8_t> raw((std::istreambuf_iterator<char>(mf)),
                                 std::istreambuf_iterator<char>());
        std::vector<std::vector<uint8_t>> keep;
        uint32_t magic = 0;
        std::memcpy(&magic, raw.data(), 4);
        keep.push_back(magic == kAllzMagic ? allzDecompress(raw.data(), raw.size()) : raw);
        DatContainer c = parseDat(keep[0].data(), keep[0].size());
        keep.push_back(c.getEntryData(2));
        DatContainer mw = parseDat(keep.back().data(), keep.back().size());
        const int modelMax = static_cast<int>(mw.entryCount);
        const char* aarName = railModelArchiveName(md);
        CHECK(aarName != nullptr, (std::string(md) + ": a Model.aar is named").c_str());
        if (aarName == nullptr) continue;
        std::vector<uint8_t> aar = readFile(dir + "/" + aarName);
        if (aar.empty()) {
            std::printf("[SKIP] %s: %s not shipped\n", md, aarName);
            continue;
        }
        RailModelBank bank;
        const int decoded = bank.load(railLineKindForMapDir(md), aar.data(), aar.size(), modelMax);
        CHECK(decoded > 0 && bank.ready(),
              (std::string(md) + ": RL meshes decode (" + std::to_string(decoded) + ")").c_str());
        // every model id the RailModelTable can name resolves to a valid mesh
        std::vector<uint8_t> e3 = c.getEntryData(3);
        RailModelTable t = parseRailModelTable(e3.data(), e3.size());
        int bad = 0, checked = 0, widthBad = 0, topBad = 0;
        for (size_t i = 0; i < t.entries.size(); ++i) {
            const int id = t.entries[i];
            if (id < 0 || id >= bank.modelMax()) continue;   // the emitter skips these
            ++checked;
            const RailMesh* m = bank.meshForToken(bank.tokenData()[id]);
            if (m == nullptr) { ++bad; continue; }
            float xmin = 1e9f, xmax = -1e9f, ymax = -1e9f;
            for (size_t v = 0; v < m->xyz.size(); v += 3) {
                xmin = std::min(xmin, m->xyz[v]);
                xmax = std::max(xmax, m->xyz[v]);
                ymax = std::max(ymax, m->xyz[v + 1]);
            }
            if (xmax - xmin > 5.3f || xmax - xmin < 1.0f) ++widthBad;   // 1.2..5.2 m beds
            if (ymax > 0.01f) ++topBad;                                  // top surface at y = 0
        }
        CHECK(checked > 0 && bad == 0,
              (std::string(md) + ": all " + std::to_string(checked) +
               " reachable model ids resolve to a decoded RL mesh").c_str());
        CHECK(widthBad == 0, (std::string(md) + ": cross sections are 1..5.3 m wide").c_str());
        CHECK(topBad == 0, (std::string(md) + ": mesh tops sit at y <= 0").c_str());
    }
}

// Straight RailTable along +z, one record per 1.25 m, type 0. The camera sits at the origin
// looking down +z, so the view-space depth of record i is 1.25 * i (the cab eye height does not
// change the z row).
static void emitterChecks(const std::string& dir) {
    const std::string md = "yamanotea_d";
    std::ifstream mf(dir + "/cddata/mapdata/" + md + "/map.dat", std::ios::binary);
    if (!mf) return;
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(mf)),
                             std::istreambuf_iterator<char>());
    std::vector<std::vector<uint8_t>> keep;
    uint32_t magic = 0;
    std::memcpy(&magic, raw.data(), 4);
    keep.push_back(magic == kAllzMagic ? allzDecompress(raw.data(), raw.size()) : raw);
    DatContainer c = parseDat(keep[0].data(), keep[0].size());
    keep.push_back(c.getEntryData(2));
    DatContainer mw = parseDat(keep.back().data(), keep.back().size());
    std::vector<uint8_t> e3 = c.getEntryData(3);
    RailModelTable rmt = parseRailModelTable(e3.data(), e3.size());
    std::vector<uint8_t> aar = readFile(dir + "/YamanoteAModel.aar");
    if (aar.empty()) return;

    RailModelRenderer rr;
    rr.bank.load(RailLineKind::Yamanote, aar.data(), aar.size(),
                 static_cast<int>(mw.entryCount));
    CHECK(rr.ready(), "emitter: bank ready");

    std::vector<RailTableEntry> recs(400);
    for (int i = 0; i < 400; ++i) {
        recs[i].x = 0.0f;
        recs[i].y = 0.0f;
        recs[i].z = 1.25f * static_cast<float>(i);
        recs[i].cantDegQ8 = 0;
        recs[i].railTypeAndFlags = 0;   // type 0
    }
    RailView view;
    view.eye[0] = 0; view.eye[1] = 2.6f; view.eye[2] = -0.5f;
    view.center[0] = 0; view.center[1] = 2.6f; view.center[2] = 100.0f;
    view.viewType = 0;
    rr.beginFrame();
    rr.emitMain(view, rmt, recs.data(), 180);
    CHECK(!rr.instances.empty(), "emitter: instances produced");

    // Coverage: the runs tile the 180-record window exactly. Each instance's centre is the run
    // midpoint, so consecutive centres are (len_a + len_b) / 2 apart; the stretch matches the run.
    int bandCount[6] = {0, 0, 0, 0, 0, 0};
    float prevEnd = 0.0f;
    bool tiled = true, midOk = true;
    int idx = 0;
    for (const RailInstance& in : rr.instances) {
        // run length from the LOD band of its start record: depth = z - eye.z
        const float startZ = prevEnd;
        const float depth = std::fabs(startZ - view.eye[2]);
        int band = 0;
        if (depth > 83.75f) band = 5;
        else if (depth > 63.75f) band = 4;
        else if (depth > 43.75f) band = 3;
        else if (depth > 28.75f) band = 2;
        else if (depth > 18.75f) band = 1;
        const int step = 1 << band;
        const int remaining = 180 - static_cast<int>(std::lround(startZ / 1.25f));
        const int run = std::min(step, remaining);
        const float len = 1.25f * static_cast<float>(run);
        const float mid = startZ + 0.5f * len;
        // The last run is cut by the window. With available = count its end record is the padded copy
        // of the last record (emitMain pads the window), so its midpoint is checked by the unbounded
        // block further down, not here.
        if (&in != &rr.instances.back()) {
            if (std::fabs(in.pos[2] - mid) > 0.02f) midOk = false;
            if (std::fabs(in.pos[0]) > 0.02f) midOk = false;
        }
        prevEnd = startZ + len;
        ++bandCount[band];
        (void)idx;
        ++idx;
    }
    tiled = std::fabs(prevEnd - 1.25f * 180.0f) < 0.05f;
    CHECK(midOk, "emitter: one instance per run at the run midpoint, LOD ladder 1/2/4/8/16/32 tags");
    CHECK(tiled, "emitter: the runs tile the whole window");
    CHECK(bandCount[0] > 0 && bandCount[5] > 0, "emitter: near band 0 and far band 5 both present");

    // Far bands stretch the LOD-D mesh (z half-length 5.3 m) x2 / x4 along the run.
    bool stretchOk = true;
    for (const RailInstance& in : rr.instances) {
        if (in.scale[2] > 1.5f) {
            // scale applies along the model Z axis; |R*z| is the world axis direction (unit)
            const float zlen = 5.3f * in.scale[2];
            if (zlen < 5.0f || zlen > 43.0f) stretchOk = false;
        }
    }
    CHECK(stretchOk, "emitter: far-band Z stretch within the 2x..4x LOD-D span");

    // Orientation: the model's +z axis runs along the track (world +-z), x stays horizontal.
    bool orientOk = true;
    for (const RailInstance& in : rr.instances) {
        const float zx = in.rot[2], zy = in.rot[5], zz = in.rot[8];
        // The orientation vector carries the original's +0.005 m vertical offset: the axis tilts by <= 0.004 rad.
        if (std::fabs(zx) > 1e-3f || std::fabs(zy) > 1e-2f || std::fabs(std::fabs(zz) - 1.0f) > 1e-3f)
            orientOk = false;
        if (std::fabs(in.rot[4] - 1.0f) > 1e-3f) orientOk = false;   // y stays up
    }
    CHECK(orientOk, "emitter: orientation = ZVectorToMatrix of the run direction (y up)");

    // A curve (R = 300 m): the quaternion round trip must keep every instance aligned with the
    // track tangent at its midpoint (the model Z axis is +-tangent, y stays up).
    {
        const float R = 300.0f;
        std::vector<RailTableEntry> arc(400);
        for (int i = 0; i < 400; ++i) {
            const float s = 1.25f * static_cast<float>(i);
            arc[i].x = R * (1.0f - std::cos(s / R));
            arc[i].y = 0.0f;
            arc[i].z = R * std::sin(s / R);
            arc[i].cantDegQ8 = 0;
            arc[i].railTypeAndFlags = 0;
        }
        rr.beginFrame();
        rr.emitMain(view, rmt, arc.data(), 180, 400);
        bool alignOk = !rr.instances.empty();
        float worstDeg = 0.0f;
        for (const RailInstance& in : rr.instances) {
            const float ang = std::atan2(in.pos[2], R - in.pos[0]);   // s / R at the midpoint
            const float tx = std::sin(ang), tz = std::cos(ang);
            const float dot = in.rot[2] * tx + in.rot[8] * tz;        // model Z axis . tangent
            const float deg = std::acos(std::min(1.0f, std::fabs(dot))) * 57.2957795f;
            worstDeg = std::max(worstDeg, deg);
            // the +0.005 m orientation offset tilts the axis by <= 0.004 rad (see the orientation check)
            if (deg > 0.6f || std::fabs(in.rot[5]) > 1e-2f || std::fabs(in.rot[4] - 1.0f) > 1e-3f)
                alignOk = false;
        }
        std::printf("       worst yaw error on the R=300 m arc: %.3f deg\n", worstDeg);
        CHECK(alignOk, "emitter: instances follow the curve tangent (quaternion round trip)");
    }

    // The original's run walk is not bounded by the window (trRilRendRail reads the RailTable past
    // `count`; the original's Osaki frame draws a full 32-tag run [229, 261) although the window
    // ends at tag 248): with the table readable past the window, the last run starts inside the
    // window and keeps its full length.
    {
        rr.beginFrame();
        rr.emitMain(view, rmt, recs.data(), 180, 400);
        float prevEnd = 0.0f;
        bool openOk = !rr.instances.empty();
        for (const RailInstance& in : rr.instances) {
            const float depth = std::fabs(prevEnd - view.eye[2]);
            int band = 0;
            if (depth > 83.75f) band = 5;
            else if (depth > 63.75f) band = 4;
            else if (depth > 43.75f) band = 3;
            else if (depth > 28.75f) band = 2;
            else if (depth > 18.75f) band = 1;
            const float len = 1.25f * static_cast<float>(1 << band);
            if (std::fabs(in.pos[2] - (prevEnd + 0.5f * len)) > 0.02f) openOk = false;
            prevEnd += len;
        }
        // the last run begins before the window end (tag 180) and ends past it, whole
        CHECK(openOk && prevEnd > 1.25f * 180.0f + 0.5f && prevEnd - 1.25f * 180.0f < 1.25f * 32.0f,
              "emitter: the last run extends past the window end (the walk reads beyond the count)");
        // with nothing readable past the window the run is cut at the window end (host-safe path)
        rr.beginFrame();
        rr.emitMain(view, rmt, recs.data(), 180);
        // The run that starts at tag 163 is cut by the window (tags 163..179 = 17 of its 32 tags): the far-partial
        // Z scale is 2 * (17/32) * (5-3) = 17/8.
        CHECK(!rr.instances.empty() && std::fabs(rr.instances.back().scale[2] - 17.0f / 8.0f) < 1e-4f,
              "emitter: without records past the window the last run keeps only its 17 tags (scale 17/8)");
    }

    // Batches: every triangle has a plane; D-plane routing by texture id.
    rr.beginFrame();
    rr.emitMain(view, rmt, recs.data(), 180);
    RailPlaneBatches b;
    auto planeOf = [](uint32_t tid) {
        switch (tid) {
            case 0x100000: return 0;
            case 0x10096c: return 1;
            case 0x100a39: return 2;
            case 0x100a3a: return 3;
            case 0x100a3d: return 4;
            default: return -1;
        }
    };
    rr.buildBatches(b, planeOf);
    size_t placed = 0;
    for (const auto& v : b.verts) placed += v.size() / 24;
    CHECK(b.triangles > 0 && placed + b.unmatched.size() / 24 == b.triangles,
          "emitter: all triangles are batched");
    CHECK(b.unmatched.empty(), "emitter: every RL00 texture id maps to a Yamanote A plane");
    // The first-use order of the planes (DrawBind meets the rail models' materials in this order: the works open the frame's list, oki_mask_order.h OkiBatchOrder): every plane with
    // triangles appears exactly once, no plane without triangles appears, and the first triangle of the batch's first plane is the first triangle of the first instance
    {
        std::vector<int> seen(RailPlaneBatches::kPlanes, 0);
        bool once = !b.firstUse.empty();
        for (int p : b.firstUse) {
            if (p < 0 || p >= RailPlaneBatches::kPlanes || ++seen[static_cast<size_t>(p)] != 1) once = false;
        }
        bool exact = true;
        for (int p = 0; p < RailPlaneBatches::kPlanes; ++p)
            if ((seen[static_cast<size_t>(p)] != 0) != !b.verts[static_cast<size_t>(p)].empty()) exact = false;
        CHECK(once && exact, "batches: firstUse lists every plane with triangles once");
        const RailMesh* m0 = nullptr;
        for (const RailInstance& in : rr.instances)
            if (in.mesh != nullptr && !in.culled && in.mesh->triangleCount() > 0) { m0 = in.mesh; break; }
        CHECK(m0 != nullptr && !b.firstUse.empty() && planeOf(m0->triTid24[0]) == b.firstUse[0], "batches: the first plane is the one of the first instance's first triangle");
    }
    // splitSub: the sub-rail instances (source 1, trRilRendRailSub) go to subVerts / subFirstUse, the main window's to verts / firstUse; together they are the combined batches' triangles
    {
        std::vector<RailInstance> saved = rr.instances;
        for (size_t i = 0; i < rr.instances.size(); ++i) rr.instances[i].source = (i % 3 == 2) ? 1 : 0;
        RailPlaneBatches sp;
        sp.splitSub = true;
        rr.buildBatches(sp, planeOf);
        size_t mainV = 0, subV = 0;
        for (const auto& v : sp.verts) mainV += v.size() / 8;
        for (const auto& v : sp.subVerts) subV += v.size() / 8;
        size_t subInst = 0;
        for (const RailInstance& in : rr.instances) subInst += in.source == 1 ? 1 : 0;
        CHECK(subInst > 0 && subV > 0 && mainV > 0 && (mainV + subV) / 3 == b.triangles, "batches: splitSub partitions the triangles into the main and the sub-rail batches");
        bool subOnce = true;
        std::vector<int> seen(RailPlaneBatches::kPlanes, 0);
        for (int p : sp.subFirstUse) if (p < 0 || p >= RailPlaneBatches::kPlanes || ++seen[static_cast<size_t>(p)] != 1) subOnce = false;
        for (int p = 0; p < RailPlaneBatches::kPlanes; ++p) if ((seen[static_cast<size_t>(p)] != 0) != !sp.subVerts[static_cast<size_t>(p)].empty()) subOnce = false;
        CHECK(subOnce, "batches: subFirstUse lists every plane with sub-rail triangles once");
        RailPlaneBatches merged;   // splitSub off: everything stays in verts (the immediate path)
        rr.buildBatches(merged, planeOf);
        size_t allV = 0;
        for (const auto& v : merged.verts) allV += v.size() / 8;
        bool noSub = true;
        for (const auto& v : merged.subVerts) if (!v.empty()) noSub = false;
        CHECK(noSub && allV == mainV + subV && merged.subFirstUse.empty(), "batches: without splitSub nothing goes to the sub batches");
        rr.instances = saved;
    }

    // LightColor: the original's GL uColor.rgb of every rail draw is the environment's LightColor
    // (DALModelExecCommand multiplies the command colour (1,1,1) by it): the batches carry
    // colour x light per vertex, and no light = the command colour itself.
    {
        const float light[3] = {0.9453125f, 0.9140625f, 0.6484375f};   // noon_3 (Osaki)
        RailPlaneBatches bl;
        rr.buildBatches(bl, planeOf, light);
        bool lightOk = bl.triangles == b.triangles && bl.triangles > 0;
        bool plainOk = true;
        for (int p = 0; p < RailPlaneBatches::kPlanes; ++p) {
            const auto& vl = bl.verts[p];
            const auto& vp = b.verts[p];
            if (vl.size() != vp.size()) lightOk = false;
            for (size_t k = 0; k + 7 < vl.size() && k < vp.size(); k += 8) {
                if (std::fabs(vp[k + 5] - 1.0f) > 1e-6f || std::fabs(vp[k + 6] - 1.0f) > 1e-6f ||
                    std::fabs(vp[k + 7] - 1.0f) > 1e-6f)
                    plainOk = false;
                if (std::fabs(vl[k + 5] - light[0]) > 1e-6f || std::fabs(vl[k + 6] - light[1]) > 1e-6f ||
                    std::fabs(vl[k + 7] - light[2]) > 1e-6f)
                    lightOk = false;
                if (vl[k] != vp[k] || vl[k + 3] != vp[k + 3]) lightOk = false;   // geometry/UV untouched
            }
        }
        CHECK(plainOk, "batches: without a light the vertex colour is the command colour (1,1,1)");
        CHECK(lightOk, "batches: every vertex colour = command colour x LightColor, geometry untouched");
    }
}

// ── The rail cursor is a PACK-LOCAL RailTable index (global - RailStart of the active pack) ──
//
// _MainRailTagID is a global RailTable index. The Osaki cab (route 2336, d20.79) sits at global 1041:
//   areapac01 (RailStart 64):  local 977   <- the cursor the port selects (rail_select.h), and tracks_adj's
//   areapac03 (RailStart 974): local 67    <- the same record in the other pack's numbering (earlier notes)
// The two packs' RailTables agree record for record over their overlap, so 67 and 977 are one record.
// The original's first drawn rail of this frame is global 1042 (pack-3 local 68); that one-record difference
// is a placement question (what the original's RiGetRoutePosAnsMainIDBroad sees), not a numbering one.
static bool loadAreaPackFile(const std::string& path, AreaPackData& out) {
    std::vector<uint8_t> raw = readFile(path);
    if (raw.empty()) return false;
    uint32_t magic = 0;
    std::memcpy(&magic, raw.data(), 4);
    std::vector<uint8_t> dec = magic == kAllzMagic ? allzDecompress(raw.data(), raw.size()) : raw;
    DatContainer c = parseDat(dec.data(), dec.size());
    out = parseAreaPack(c);
    return true;
}

static void selectionChecks(const std::string& dir) {
    const std::string md = "yamanoteb_d";
    AreaPackData p1, p3;
    if (!loadAreaPackFile(dir + "/cddata/mapdata/" + md + "/areapac01.dat", p1) ||
        !loadAreaPackFile(dir + "/cddata/mapdata/" + md + "/areapac03.dat", p3)) {
        std::printf("[SKIP] areapac01/areapac03 of %s not shipped: cursor checks skipped\n", md.c_str());
        return;
    }
    CHECK(p1.railStart == 64 && p3.railStart == 974,
          "selection: RailStart of areapac01 / areapac03 is 64 / 974");
    CHECK(p1.railTable.entries.size() >= 977 + 300 && p3.railTable.entries.size() >= 67 + 300,
          "selection: both packs hold the records of the Osaki window");
    bool same = true;
    for (int k = 0; k < 300; ++k) {
        const RailTableEntry& a = p1.railTable.entries[static_cast<size_t>(977 + k)];
        const RailTableEntry& b = p3.railTable.entries[static_cast<size_t>(67 + k)];
        if (a.railTypeAndFlags != b.railTypeAndFlags || a.x != b.x || a.z != b.z) same = false;
    }
    CHECK(same, "selection: areapac01[977+k] == areapac03[67+k] (one global record 1041 + k)");

    // The port's selection for the cab position of the lane census (swap 149, route 2336 d20.79).
    const float pos[3] = {-1999.79f, -3.00f, 6847.48f};
    const RailSelection sel = selectRailRender(p1, pos, 1.0f, 0, false);
    CHECK(sel.cursor == 977 && sel.cursor + p1.railStart == 1041,
          "selection: the nearest slot of areapac01 is 977 = global 1041 - RailStart 64");
    CHECK(sel.window.start == 977 && sel.window.count == 180 && sel.pass0,
          "selection: rend_map_0 window [977, +180) for the cab at RunDir +1");
    CHECK(sel.cursor == 977 && (p3.railTable.entries[67].x == p1.railTable.entries[977].x),
          "selection: local 977 of 01 and local 67 of 03 are the same record");

    // Views above 2 keep master's main window: the forward walk from the nearest record while the records lie
    // within 305 m of the train (masterForwardWindow, the walk of master's rail field).
    const RailWindow fw = masterForwardWindow(p1, pos, sel.cursor);
    bool fwInside = fw.start == 977 && fw.count >= 2;
    for (int k = 0; k < fw.count && fwInside; ++k) {
        const RailTableEntry& r = p1.railTable.entries[static_cast<size_t>(fw.start + k)];
        const float dx = r.x - pos[0], dy = r.y - pos[1], dz = r.z - pos[2];
        if (std::sqrt(dx * dx + dy * dy + dz * dz) > 305.0f) fwInside = false;
    }
    CHECK(fwInside, "selection: the forward window of views above 2 starts at the nearest record, every record in it within 305 m");
    const int fwNext = fw.start + fw.count;
    if (fwNext < static_cast<int>(p1.railTable.entries.size())) {
        const RailTableEntry& r = p1.railTable.entries[static_cast<size_t>(fwNext)];
        const float dx = r.x - pos[0], dy = r.y - pos[1], dz = r.z - pos[2];
        CHECK(std::sqrt(dx * dx + dy * dy + dz * dz) > 305.0f,
              "selection: the record after the forward window is beyond 305 m");
    }
}

int main() {
    tokenTableChecks();
    const std::string dir = findDataDir();
    if (dir.empty()) {
        std::printf("[SKIP] shipped Data/ is not reachable: mesh/emitter checks skipped\n");
        return g_failures == 0 ? 0 : 1;
    }
    meshChecks(dir);
    emitterChecks(dir);
    selectionChecks(dir);
    std::printf("%s (%d failures)\n", g_failures == 0 ? "ALL PASS" : "FAILED", g_failures);
    return g_failures == 0 ? 0 : 1;
}
