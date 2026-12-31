// rail_sim.cpp - re-run the port's rail emitters (main window + sub-rail spans) with a chosen LOD viewpoint and dump the baked instances (RAI1 chunks, tools/lane/rail_bits.py).
// usage: rail_sim DATADIR MAPDIR PACK BVX BVY BVZ EYEX EYEY EYEZ FWDX FWDY FWDZ SHIFT CURSOR SPANSFILE OUT [UPSHIFT]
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

int main(int argc, char** argv) {
    if (argc < 17) return 2;
    const std::string dir = argv[1], md = argv[2], pack = argv[3];
    float bv[3], eye[3], fwd[3];
    for (int k = 0; k < 3; ++k) { bv[k] = static_cast<float>(atof(argv[4 + k])); eye[k] = static_cast<float>(atof(argv[7 + k])); fwd[k] = static_cast<float>(atof(argv[10 + k])); }
    const float shift = static_cast<float>(atof(argv[13]));
    const int cursor = atoi(argv[14]);
    const float upshift = argc > 17 ? static_cast<float>(atof(argv[17])) : 0.0f;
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
    for (int k = 0; k < 3; ++k) { view.eye[k] = eye[k] - shift * fwd[k]; view.center[k] = view.eye[k] + 100.0f * fwd[k]; view.base[k] = bv[k]; }
    view.eye[1] += upshift;
    view.viewType = 0;
    rr.beginFrame();
    const RailWindow win = mainRailWindow(cursor, railMax, true, 0);
    rr.emitMain(view, rmt, railRecs.data() + win.start, win.count, railMax - win.start);
    std::ifstream sf(argv[15]);
    std::string line;
    const auto& subRecs = ap.subRailTable.entries;
    std::vector<RailTableEntry> subWindow;
    while (std::getline(sf, line)) {
        int st = 0, ct = 0;
        if (std::sscanf(line.c_str(), "[railsel]   span start=%d count=%d", &st, &ct) != 2) continue;
        const int first = st - railMax;
        const int cnt = ct;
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
    std::FILE* out = std::fopen(argv[16], "wb");
    rr.dumpInstances(out, bv);
    std::fclose(out);
    std::fprintf(stderr, "%zu instances\n", rr.instances.size());
    return 0;
}
