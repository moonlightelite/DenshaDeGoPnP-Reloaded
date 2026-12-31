// rail_field_probe — replay the renderer's rail-field walk (gl_renderer.h
// writeScenePackets, the trRilRendRail port) over a live line's actual
// records + model table + cell bank, and dump the instance geometry facts.
#include <cstdio>
#include <cstring>
#include <fstream>
#include <vector>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <map>
#include "assets/allz.h"
#include "assets/map_data.h"


using namespace dgf;

int main(int argc, char** argv) {
    if (argc < 3) { printf("usage: rail_field_probe <mapdir> <amodel.aar>\n"); return 1; }
    std::ifstream mf(std::string(argv[1]) + "/map.dat", std::ios::binary);
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(mf)), {});
    auto dec = allzDecompress(raw.data(), raw.size());
    auto cont = parseDat(dec.data(), dec.size());
    MapData lineMap = parseMapData(cont);
    // the lowest areapacNN.dat as the renderer's boot pack
    auto packPath = std::string(argv[1]);
    std::vector<std::string> packs;
    for (auto& e : std::filesystem::directory_iterator(packPath)) {
        std::string n = e.path().filename().string();
        if (n.rfind("areapac", 0) == 0 && e.path().extension() == ".dat")
            packs.push_back(e.path().string());
    }
    std::sort(packs.begin(), packs.end());
    if (packs.empty()) { printf("no packs\n"); return 1; }
    std::ifstream pf(packs[0], std::ios::binary);
    std::vector<uint8_t> praw((std::istreambuf_iterator<char>(pf)), {});
    auto pdec = allzDecompress(praw.data(), praw.size());
    auto pcont = parseDat(pdec.data(), pdec.size());
    AreaPackData ap = parseAreaPack(pcont);
    printf("pack=%s records=%u\n", packs[0].c_str(), ap.railTable.count);
    const auto& recs = ap.railTable.entries;
    const auto& table = lineMap.railModelTable;
    // cell bank (same as main.cpp)
    // bank: map.dat entry [2] ModelWork TDB slabs (the renderer's source)
    int maxId = -1;
    for (const auto& tb : table.blocks)
        for (int k = 0; k < 4; ++k) {
            maxId = std::max(maxId, (int)tb.lodModel[k]);
            maxId = std::max(maxId, (int)tb.bit12LodModel[k]);
        }
    std::vector<std::vector<float>> bank(std::max(maxId + 1, 0));
    int decCnt = 0;
    DatContainer mw = parseDat(cont.getEntryData(2).data(), cont.getEntryData(2).size());
    for (int id = 0; id < (int)bank.size() && id < (int)mw.entryCount; ++id) {
        auto e = mw.getEntryData((uint32_t)id);
        if (e.size() < 0xb0) continue;
        uint32_t bo = 0; std::memcpy(&bo, e.data() + 8, 4);
        if (bo + 128 > e.size()) continue;
        for (int v = 0; v < 8; ++v) {
            float f[4]; std::memcpy(f, e.data() + bo + v * 16, 16);
            bank[id].push_back(f[0]); bank[id].push_back(f[1]); bank[id].push_back(f[2]);
        }
        ++decCnt;
    }
    printf("bank cells=%d/%zu (TDB slab AABBs)\n", decCnt, bank.size());
    // train at record 0 -> run the same walk, dump per-instance facts
    struct I { int rec; int type; int lod; int step; float zv; int cell; float hx, hz; int npt; };
    std::vector<I> inst;
    const float px[3] = { recs[0].x, recs[0].y, recs[0].z };
    static const float kBandM[6] = { 2.5f, 28.75f, 43.75f, 63.75f, 83.75f, 263.75f };
    static const int kTagStep[6] = { 1, 2, 4, 8, 16, 32 };
    static const int kCellLod[6] = { 0, 0, 1, 2, 3, 3 };
    const int n = (int)recs.size();
    for (int i = 0, guard = 0; guard < 600 && i < n; ++guard) {
        auto& r = recs[i];
        float dx = r.x - px[0], dy = r.y - px[1], dz = r.z - px[2];
        float zv = std::sqrt(dx*dx+dy*dy+dz*dz);
        if (zv > 305.0f) { i += 32; continue; }
        int lod = 0;
        for (int b = 0; b < 6; ++b) if (zv > kBandM[b]) lod = b + 1;
        if (lod > 5) lod = 5;
        int type = r.railTypeAndFlags & 0x3FF;
        int cell = (type < (int)table.blocks.size()) ? table.blocks[type].lodModel[kCellLod[lod]] : -1;
        int npt = (cell >= 0 && cell < (int)bank.size()) ? (int)(bank[cell].size()/3) : 0;
        float hx=1,hz=0;
        if (i+1<n) { hx=recs[i+1].x-r.x; hz=recs[i+1].z-r.z; }
        else if (i>0) { hx=r.x-recs[i-1].x; hz=r.z-recs[i-1].z; }
        float hl=std::sqrt(hx*hx+hz*hz)+1e-6f; hx/=hl; hz/=hl;
        inst.push_back({i,type,lod,kTagStep[lod],zv,cell,hx,hz,npt});
        i += kTagStep[lod];
    }
    printf("instances=%zu total points=%zu\n", inst.size(),
           inst.size() ? [](){ long s=0; return s; }() : 0);
    long pts = 0;
    for (auto& I : inst) pts += I.npt;
    std::printf("instances=%zu total pts=%ld\n", inst.size(), pts);
    std::printf("idx  rec type lod step    zv   cell npt  heading(deg)\n");
    for (size_t k = 0; k < inst.size() && k < 26; ++k) {
        auto& I = inst[k];
        std::printf("%3zu %4d %4d %2d %3d %6.1f %5d %3d  %+6.1f\n",
                    k, I.rec, I.type, I.lod, I.step, I.zv, I.cell, I.npt,
                    std::atan2(I.hz, I.hx)*180.0/3.14159);
    }
    // type histogram over the whole walk window
    std::map<int,int> types;
    for (auto& I : inst) types[I.type]++;
    std::printf("types: "); for (auto& kv : types) std::printf("%d:%d ", kv.first, kv.second);
    std::printf("\n");
    return 0;
}
