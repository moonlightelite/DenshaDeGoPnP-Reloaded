// rail_sim2.cpp - re-run the port's rail emitters (main window + the sub-rail spans of one sight-run slot) with a GIVEN view matrix and cursor, and dump the baked instances (RAI1 chunks,
// tools/lane/rail_bits.py).  The what-if lab of the along-route rail LOD audit: which cursor / sight slot / view matrix reproduces the original's instance set.
// usage: rail_sim2 DATADIR MAPDIR PACK BVX BVY BVZ CURSOR SLOT MATFILE OUT [VIEWTYPE=0]
//   CURSOR  the main-window cursor (RailTable slot, pack local); SLOT  the SightPtrTable slot (-1 = the port's (cursor >> 4) - 3)
//   MATFILE twelve floats (whitespace separated): the view matrix rows x, y, z (3 x 4, BaseVector space: view = M * (rail - BaseVector, 1))
// g++ -std=c++17 -I src tools/lane/rail_sim2.cpp
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include "../../src/assets/rail_select.h"
#include "../../src/render/rail_models.h"

using namespace dgf;

static std::vector<uint8_t> readFile(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

int main(int argc, char** argv) {
    if (argc < 11) return 2;
    const std::string dir = argv[1], md = argv[2], pack = argv[3];
    float bv[3];
    for (int k = 0; k < 3; ++k) bv[k] = static_cast<float>(atof(argv[4 + k]));
    const int cursor = atoi(argv[7]);
    const int slotArg = atoi(argv[8]);
    const int viewType = argc > 11 ? atoi(argv[11]) : 0;
    std::vector<float> mat;
    {
        std::ifstream mf(argv[9]);
        float v;
        while (mf >> v) mat.push_back(v);
    }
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
    RailModelRenderer rr;
    rr.bank.load(railLineKindForMapDir(md), aar.data(), aar.size(), static_cast<int>(mw.entryCount));
    std::vector<uint8_t> praw = readFile(dir + "/cddata/mapdata/" + md + "/" + pack);
    std::memcpy(&magic, praw.data(), 4);
    std::vector<uint8_t> pdec = magic == kAllzMagic ? allzDecompress(praw.data(), praw.size()) : praw;
    DatContainer pc = parseDat(pdec.data(), pdec.size());
    AreaPackData ap = parseAreaPack(pc);
    const auto& railRecs = ap.railTable.entries;
    const int railMax = static_cast<int>(railRecs.size());
    RailView view;
    for (int k = 0; k < 3; ++k) view.base[k] = bv[k];
    view.viewType = viewType;
    view.hasView = true;
    gfx::ALMatrix44 V = unitMatrix44();
    if (mat.size() >= 12) {
        for (int r = 0; r < 3; ++r)
            for (int cc = 0; cc < 4; ++cc) V.m[r][cc] = mat[r * 4 + cc];
    } else if (mat.size() >= 9) {
        // the camera block: eye, look (BaseVector space), rx, ry, rz -> WinSetViewXYZ's basis -> sceVu0CameraMatrix (the window view matrix, camera + 0x30)
        const ALVector eye{mat[0], mat[1], mat[2]}, look{mat[3], mat[4], mat[5]};
        ALVector up, fwd;
        gfx::winViewBasis(eye, look, mat[6], mat[7], mat[8], up, fwd);
        gfx::sceVu0CameraMatrix(V, eye, fwd, up);
    }
    view.view = V;
    gfx::gSubRailTrace = std::getenv("RSIM_TRACE") != nullptr;
    rr.beginFrame();
    const RailWindow win = mainRailWindow(cursor, railMax, true, viewType);
    rr.emitMain(view, rmt, railRecs.data() + win.start, win.count, railMax - win.start);
    const int useCursor = slotArg >= 0 ? ((slotArg + 3) << 4) : cursor;
    const std::vector<SightWallSpan> spans = collectSubRailSpansForRail(ap, useCursor, true);
    const auto& subRecs = ap.subRailTable.entries;
    std::vector<RailTableEntry> subWindow;
    for (const SightWallSpan& sp : spans) {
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
    std::FILE* out = std::fopen(argv[10], "wb");
    rr.dumpInstances(out, bv);
    std::fclose(out);
    std::fprintf(stderr, "cursor %d window [%d, +%d) slot %d spans %zu instances %zu\n", cursor, win.start, win.count, slotArg >= 0 ? slotArg : sightSlotForCursor(cursor, true), spans.size(), rr.instances.size());
    return 0;
}
