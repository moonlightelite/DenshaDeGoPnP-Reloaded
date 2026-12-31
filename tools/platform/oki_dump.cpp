// oki_dump.cpp - dump world-space triangles of the oki records around a cab position (data only, no GL).
// Build: g++ -std=c++17 -O1 -Wno-narrowing -I src -o oki_dump tools/platform/oki_dump.cpp
// Osaki standstill frame (the cab of orig_p0.png): oki_dump <Data dir> 2336 20.79 osaki.txt -300 400 150
// Workflow (tools/platform): overlay.py projects the dump onto a screenshot with the original cab camera; trace_frame.py +
// match_draws.py / mega_match.py replay a traced original frame and match its plane-batched draws to these records.
// usage: oki_dump DATA_DIR ROUTE DIST OUT.txt [ALONG_MIN ALONG_MAX LAT_ABS_MAX]
// OUT format: header "CAB x y z dx dz" then per record "R id name wx wy wz rot ntri" and per triangle one line
// "x0 y0 z0 x1 y1 z1 x2 y2 z2 u0 v0 u1 v1 u2 v2 tid mat".
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#include <algorithm>
#include "assets/allz.h"
#include "assets/alar.h"
#include "assets/dat_loader.h"
#include "assets/map_data.h"
#include "assets/ams_oki.h"
#include "graphics/pos_to_map_area.h"
using namespace dgf;

static std::vector<uint8_t> readFile(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

int main(int argc, char** argv) {
    if (argc < 5) { std::fprintf(stderr, "usage\n"); return 1; }
    const std::string data = argv[1];
    const int route = std::atoi(argv[2]);
    const float dist = static_cast<float>(std::atof(argv[3]));
    const std::string outp = argv[4];
    const float aMin = argc > 5 ? static_cast<float>(std::atof(argv[5])) : -30.0f;
    const float aMax = argc > 6 ? static_cast<float>(std::atof(argv[6])) : 150.0f;
    const float latMax = argc > 7 ? static_cast<float>(std::atof(argv[7])) : 90.0f;
    const std::string dir = data + "/cddata/mapdata/yamanoteb_d";
    auto raw = readFile(dir + "/map.dat");
    auto dec = allzDecompress(raw.data(), raw.size());
    MapData m = parseMapData(parseDat(dec.data(), dec.size()));
    {
        auto& mh = m.mapHeads;
        if (mh.size() >= 2 && mh[1].lowerBound >= 0) {
            size_t i = 0; int nextLower = mh[1].lowerBound;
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
        static const postomaparea_detail::MapRecord* tbl = nullptr;
        tbl = reinterpret_cast<const postomaparea_detail::MapRecord*>(mh.data());
        postomaparea_detail::bindMapHead(&tbl);
    }
    const RouteTableEntry& re = m.routeTable.entries[route];
    const int idx16 = static_cast<int>(dist / 1.25f);
    const float frac = dist / 1.25f - idx16;
    const int rail = re.railStartIdx + idx16;
    const int area = impl_PosToMapArea(static_cast<float>(rail) * 1.25f);
    char pn[64]; std::snprintf(pn, sizeof pn, "/areapac%02d.dat", area);
    auto praw = readFile(dir + pn);
    auto pdec = allzDecompress(praw.data(), praw.size());
    AreaPackData ap = parseAreaPack(parseDat(pdec.data(), pdec.size()));
    const int local = rail - ap.railStart;
    const auto& a = ap.railTable.entries[local];
    const auto& b = ap.railTable.entries[local + 1];
    float cx = a.x + (b.x - a.x) * frac, cy = a.y + (b.y - a.y) * frac, cz = a.z + (b.z - a.z) * frac;
    const auto& r8 = ap.railTable.entries[local + 8];
    float dx = r8.x - cx, dz = r8.z - cz; const float dl = std::sqrt(dx * dx + dz * dz); dx /= dl; dz /= dl;
    auto aarRaw = readFile(data + "/YamanoteBModel.aar");
    auto entries = loadAlar(aarRaw.data(), aarRaw.size());
    FILE* fo = std::fopen(outp.c_str(), "w");
    std::fprintf(fo, "CAB %.4f %.4f %.4f %.5f %.5f area=%d rail=%d\n", cx, cy, cz, dx, dz, area, rail);
    // also dump the rail polyline ahead/behind (every point from -30 .. +200 rails)
    std::fprintf(fo, "RAILS");
    for (int k = std::max(0, local - 40); k < std::min<int>(ap.railTable.count, local + 200); ++k)
        std::fprintf(fo, " %.3f,%.3f,%.3f", ap.railTable.entries[k].x, ap.railTable.entries[k].y, ap.railTable.entries[k].z);
    std::fprintf(fo, "\n");
    const auto& rec = ap.okiTable.entries;
    const auto& remap = ap.okiModelTable.entries;
    int nrec = 0;
    for (size_t i = 0; i < rec.size(); ++i) {
        const auto& e = rec[i];
        const float ox = e.x - cx, oz = e.z - cz;
        const float along = ox * dx + oz * dz;
        const float lat = ox * (-dz) + oz * dx;
        if (along < aMin || along > aMax || std::fabs(lat) > latMax) continue;
        const uint16_t s2 = e.modelCatalogIndex();
        int modelId = -9;
        if (s2 != 0x7fffu && s2 < remap.size()) modelId = remap[s2];
        if (modelId < 0) continue;
        const ArchiveEntry* ae = amsOkiEntry(entries, OkiLine::YamanoteB, area, modelId);
        if (!ae) continue;
        auto blk = extractAlarEntry(aarRaw.data(), aarRaw.size(), *ae);
        AmsOkiMesh me = decodeAmsOkiBlock(blk.data(), blk.size());
        const float cs = std::cos(e.rotY), sn = std::sin(e.rotY);
        std::fprintf(fo, "R %zu %s %.3f %.3f %.3f %.4f %d mid=%d al=%.2f lat=%.2f mi=%u\n", i, ae->name.c_str(), e.x, e.y, e.z, e.rotY,
                     me.triangles, modelId, along, lat, (unsigned)s2);
        const size_t nt = me.tris.size() / 9;
        for (size_t t = 0; t < nt; ++t) {
            float w[9];
            for (int k = 0; k < 3; ++k) {
                const float lx = me.tris[t * 9 + k * 3 + 0], ly = me.tris[t * 9 + k * 3 + 1], lz = me.tris[t * 9 + k * 3 + 2];
                w[k * 3 + 0] = e.x + lx * cs + lz * sn;
                w[k * 3 + 1] = e.y + ly;
                w[k * 3 + 2] = e.z - lx * sn + lz * cs;
            }
            const uint32_t tid = t < me.triTid.size() ? me.triTid[t] : 0;
            const int mat = t < me.triMat.size() ? me.triMat[t] : 0;
            float uv[6] = {0, 0, 0, 0, 0, 0};
            if (me.uv.size() >= (t + 1) * 6) for (int k = 0; k < 6; ++k) uv[k] = me.uv[t * 6 + k];
            std::fprintf(fo, "T %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.4f %.4f %.4f %.4f %.4f %.4f %06x %d\n",
                         w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7], w[8], uv[0], uv[1], uv[2], uv[3], uv[4], uv[5], tid & 0xffffff, mat);
        }
        ++nrec;
    }
    std::fclose(fo);
    std::printf("wrote %d records\n", nrec);
    return 0;
}
