// tail_ab.cpp - does the sub-rail tail bit (0x4000 against the old 0x8000) change the instance set at a cursor of a real pack?
// usage: tail_ab DATADIR MAPDIR PACK STEP   (walks the cursors 0, STEP, 2 STEP ... of the main RailTable; the camera = the cab at the cursor looking along the track)
// Runs the port's emitters twice per cursor (DGF_SUBRAIL_TAIL15 is read once per process: the program is run twice, see the shell loop) and prints the sub-instance count and a hash.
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
    RailModelRenderer rr;
    rr.bank.load(railLineKindForMapDir(md), aar.data(), aar.size(), static_cast<int>(mw.entryCount));
    std::vector<uint8_t> praw = readFile(dir + "/cddata/mapdata/" + md + "/" + pack);
    std::memcpy(&magic, praw.data(), 4);
    std::vector<uint8_t> pdec = magic == kAllzMagic ? allzDecompress(praw.data(), praw.size()) : praw;
    DatContainer pc = parseDat(pdec.data(), pdec.size());
    AreaPackData ap = parseAreaPack(pc);
    const auto& railRecs = ap.railTable.entries;
    const int railMax = static_cast<int>(railRecs.size());
    const auto& subRecs = ap.subRailTable.entries;
    std::vector<RailTableEntry> subWindow;
    for (int cur = 0; cur + 12 < railMax; cur += step) {
        const float bv[3] = {railRecs[cur].x, railRecs[cur].y, railRecs[cur].z};
        float f[3] = {railRecs[cur + 8].x - bv[0], 0.0f, railRecs[cur + 8].z - bv[2]};
        const float fl = std::sqrt(f[0] * f[0] + f[2] * f[2]);
        if (fl < 1e-3f) continue;
        f[0] /= fl; f[2] /= fl;
        RailView view;
        for (int k = 0; k < 3; ++k) view.base[k] = bv[k];
        view.eye[0] = bv[0] + 1.25f * f[0]; view.eye[1] = bv[1] + 2.64f; view.eye[2] = bv[2] + 1.25f * f[2];
        for (int k = 0; k < 3; ++k) view.center[k] = view.eye[k] + 100.0f * f[k];
        view.viewType = 0;
        rr.beginFrame();
        const RailSelection sel = selectRailRender(ap, bv, 1.0f, 0, false);
        if (sel.cursor < 0) continue;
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
        uint64_t h = 1469598103934665603ull;
        for (const RailInstance& in : rr.instances) {
            uint32_t q[4];
            std::memcpy(&q[0], &in.pos[0], 4); std::memcpy(&q[1], &in.pos[2], 4); q[2] = in.token; std::memcpy(&q[3], &in.scale[2], 4);
            for (uint32_t v : q) { h ^= v; h *= 1099511628211ull; }
        }
        std::printf("%d %zu %016llx\n", cur, rr.instances.size(), (unsigned long long)h);
    }
    return 0;
}
