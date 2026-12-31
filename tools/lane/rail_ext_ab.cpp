// ext_ab.cpp - exterior views (ViewType 3, the staged outer camera): the baked rails (BaseVector space, DrawBind chain) against the absolute-world placement (DGF_RAIL_BAKE=0).
// usage: ext_ab DATADIR MAPDIR PACK STEP
// Per cursor: a camera 25 m to the side and 8 m above the track looking at the cursor (the main window [cursor - 10, +180), the sight run's sub spans), both placements; every vertex of the two
// per-plane batches is compared (same instance set and order by construction): reports the instance counts and the largest world-space difference.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include "../../src/render/rail_models.h"
#include "../../src/assets/rail_select.h"

using namespace dgf;

static std::vector<uint8_t> readFile(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

static void emitAll(RailModelRenderer& rr, const RailView& view, const RailModelTable& rmt, const AreaPackData& ap, int cursor, const float pos[3]) {
    const auto& railRecs = ap.railTable.entries;
    const int railMax = static_cast<int>(railRecs.size());
    const auto& subRecs = ap.subRailTable.entries;
    rr.beginFrame();
    const RailSelection sel = selectRailRender(ap, pos, 1.0f, 3, false);
    const RailWindow win = mainRailWindow(cursor, railMax, true, 3);
    if (win.count > 0) rr.emitMain(view, rmt, railRecs.data() + win.start, win.count, railMax - win.start);
    std::vector<RailTableEntry> subWindow;
    for (const SightWallSpan& sp : sel.subRails) {
        const int first = sp.startRecord - railMax;
        const int cnt = sp.endRecord - sp.startRecord;
        const int subMax = static_cast<int>(subRecs.size());
        if (first < 0 || cnt <= 0 || first + cnt > subMax) continue;
        subWindow.clear();
        const int lo = std::max(first - 1, 0);
        const int hi = std::min(first + cnt + 40, subMax);
        for (int k = lo; k < hi; ++k) {
            RailTableEntry rec;
            std::memcpy(&rec, &subRecs[static_cast<size_t>(k)], sizeof(rec));
            subWindow.push_back(rec);
        }
        while (static_cast<int>(subWindow.size()) < (first - lo) + cnt + 41) subWindow.push_back(subWindow.back());
        gfx::SubRailRenderState sst{};
        sst.rail = reinterpret_cast<const gfx::RAIL_TAG*>(subWindow.data() + (first - lo));
        sst.railCount = cnt;
        sst.subRailDispLimit = kSubRailDispLimit;
        sst.noClip = 0;
        rr.emitSub(view, rmt, sst);
    }
}

int main(int argc, char** argv) {
    const std::string dir = argv[1], md = argv[2], pack = argv[3];
    const int step = atoi(argv[4]);
    std::vector<std::vector<uint8_t>> keep;
    std::vector<uint8_t> raw = readFile(dir + "/cddata/mapdata/" + md + "/map.dat");
    uint32_t magic = 0;
    std::memcpy(&magic, raw.data(), 4);
    keep.push_back(magic == kAllzMagic ? allzDecompress(raw.data(), raw.size()) : raw);
    DatContainer c = parseDat(keep[0].data(), keep[0].size());
    keep.push_back(c.getEntryData(2));
    DatContainer mw = parseDat(keep.back().data(), keep.back().size());
    std::vector<uint8_t> e3 = c.getEntryData(3);
    RailModelTable rmt = parseRailModelTable(e3.data(), e3.size());
    std::vector<uint8_t> aar = readFile(dir + "/" + railModelArchiveName(md));
    RailModelRenderer rrA, rrB;
    rrA.bank.load(railLineKindForMapDir(md), aar.data(), aar.size(), static_cast<int>(mw.entryCount));
    rrB.bank.load(railLineKindForMapDir(md), aar.data(), aar.size(), static_cast<int>(mw.entryCount));
    std::vector<uint8_t> praw = readFile(dir + "/cddata/mapdata/" + md + "/" + pack);
    std::memcpy(&magic, praw.data(), 4);
    std::vector<uint8_t> pdec = magic == kAllzMagic ? allzDecompress(praw.data(), praw.size()) : praw;
    DatContainer pc = parseDat(pdec.data(), pdec.size());
    AreaPackData ap = parseAreaPack(pc);
    const int railMax = static_cast<int>(ap.railTable.entries.size());
    int cursors = 0, mism = 0;
    double worst = 0.0;
    size_t insts = 0;
    for (int cur = 12; cur + 40 < railMax; cur += step) {
        const float bv[3] = {ap.railTable.entries[cur].x, ap.railTable.entries[cur].y, ap.railTable.entries[cur].z};
        float f[3] = {ap.railTable.entries[cur + 8].x - bv[0], 0.0f, ap.railTable.entries[cur + 8].z - bv[2]};
        const float fl = std::sqrt(f[0] * f[0] + f[2] * f[2]);
        if (fl < 1e-3f) continue;
        f[0] /= fl; f[2] /= fl;
        RailView vA, vB;   // A: the baked placement (base = BaseVector), B: the absolute-world placement (base = 0)
        const float eye[3] = {bv[0] + 25.0f * f[2], bv[1] + 8.0f, bv[2] - 25.0f * f[0]};
        for (int k = 0; k < 3; ++k) { vA.eye[k] = vB.eye[k] = eye[k]; vA.center[k] = vB.center[k] = bv[k]; vA.base[k] = bv[k]; vB.base[k] = 0.0f; }
        vA.viewType = vB.viewType = 3;
        emitAll(rrA, vA, rmt, ap, cur, bv);
        emitAll(rrB, vB, rmt, ap, cur, bv);
        ++cursors;
        insts += rrA.instances.size();
        if (rrA.instances.size() != rrB.instances.size()) { ++mism; if (std::getenv("EXT_DBG")) std::printf("  cur %d: baked %zu instances, absolute %zu\n", cur, rrA.instances.size(), rrB.instances.size()); continue; }
        RailPlaneBatches ba, bb;
        const auto planeOf = [](uint32_t tid) { return static_cast<int>(tid % 6u); };
        // the SAME instance list placed two ways: the DrawBind chain (baked) and the old float formula (pos + base + R * (S * v)) on mesh copies without integers
        rrA.buildBatches(ba, planeOf, nullptr, bv);
        std::vector<RailMesh> copies;
        copies.reserve(rrA.instances.size());
        RailModelRenderer rrL;
        rrL.instances = rrA.instances;
        for (auto& in : rrL.instances) {
            copies.push_back(*in.mesh);
            copies.back().rawValid = false;
            in.mesh = &copies.back();
        }
        rrL.buildBatches(bb, planeOf, nullptr, bv);
        for (int p = 0; p < RailPlaneBatches::kPlanes; ++p) {
            if (ba.verts[p].size() != bb.verts[p].size()) { ++mism; break; }
            for (size_t i = 0; i + 7 < ba.verts[p].size(); i += 8)
                for (int a = 0; a < 3; ++a) {
                    const double dd = std::fabs(ba.verts[p][i + a] - bb.verts[p][i + a]);
                    if (dd > 0.05 && std::getenv("EXT_DBG")) std::printf("  cur %d plane %d vertex %zu axis %d: baked %.5f formula %.5f\n", cur, p, i / 8, a, ba.verts[p][i + a], bb.verts[p][i + a]);
                    worst = std::max(worst, dd);
                }
        }
    }
    std::printf("%s %s: %d exterior cursors, %zu instances, instance-count/vertex-count mismatches %d, largest world-space difference baked vs absolute %.4f m\n", md.c_str(), pack.c_str(), cursors, insts, mism, worst);
    return 0;
}
