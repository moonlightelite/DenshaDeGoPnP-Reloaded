// oki_mesh.cpp - decode ONE mesh of a model archive by entry name and place it like an oki record (along-route census 2026-11-11)
//
// Build: g++ -std=c++17 -O1 -Wno-narrowing -I src -o oki_mesh tools/lane/oki_mesh.cpp
// usage: oki_mesh ARCHIVE.aar ENTRY_NAME X Y Z ROT_Y      -> triangle count, local and world bounding box, atlas planes (tids) of the mesh
// (the placement law of tools/platform/oki_dump.cpp: world = pos + (lx cos + lz sin, ly, -lx sin + lz cos))
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>
#include "assets/alar.h"
#include "assets/ams_oki.h"
using namespace dgf;

static std::vector<uint8_t> readFile(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

int main(int argc, char** argv) {
    if (argc < 7) { std::fprintf(stderr, "usage: oki_mesh ARCHIVE.aar ENTRY_NAME X Y Z ROT_Y\n"); return 1; }
    auto raw = readFile(argv[1]);
    auto entries = loadAlar(raw.data(), raw.size());
    const float px = static_cast<float>(std::atof(argv[3])), py = static_cast<float>(std::atof(argv[4])), pz = static_cast<float>(std::atof(argv[5])), rot = static_cast<float>(std::atof(argv[6]));
    const ArchiveEntry* ae = nullptr;
    for (const auto& e : entries) if (e.name == argv[2]) { ae = &e; break; }
    if (!ae) { std::printf("entry %s not found\n", argv[2]); return 2; }
    auto blk = extractAlarEntry(raw.data(), raw.size(), *ae);
    if (ae->name.size() > 4 && ae->name.compare(ae->name.size() - 4, 4, ".aod") == 0) {   // an ALOD object definition: print it
        std::printf("%s: id %u, %zu bytes\n", ae->name.c_str(), ae->id, blk.size());
        for (size_t i = 0; i < blk.size(); ++i) std::printf("%02x%s", blk[i], (i % 16 == 15) ? "\n" : " ");
        std::printf("\n");
        return 0;
    }
    AmsOkiMesh me = decodeAmsOkiBlock(blk.data(), blk.size());
    const float cs = std::cos(rot), sn = std::sin(rot);
    float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f}, llo[3] = {1e9f, 1e9f, 1e9f}, lhi[3] = {-1e9f, -1e9f, -1e9f};
    const size_t nt = me.tris.size() / 9;
    std::map<std::string, int> mats;
    for (size_t t = 0; t < nt; ++t)
        for (int k = 0; k < 3; ++k) {
            const float lx = me.tris[t * 9 + k * 3], ly = me.tris[t * 9 + k * 3 + 1], lz = me.tris[t * 9 + k * 3 + 2];
            const float w[3] = {px + lx * cs + lz * sn, py + ly, pz - lx * sn + lz * cs};
            const float l[3] = {lx, ly, lz};
            for (int a = 0; a < 3; ++a) { lo[a] = std::min(lo[a], w[a]); hi[a] = std::max(hi[a], w[a]); llo[a] = std::min(llo[a], l[a]); lhi[a] = std::max(lhi[a], l[a]); }
        }
    std::printf("%s: %zu triangles (header %d)\n local bbox x %.2f..%.2f y %.2f..%.2f z %.2f..%.2f\n world bbox x %.2f..%.2f y %.2f..%.2f z %.2f..%.2f (size %.1f x %.1f x %.1f)\n",
                argv[2], nt, me.triangles, llo[0], lhi[0], llo[1], lhi[1], llo[2], lhi[2], lo[0], hi[0], lo[1], hi[1], lo[2], hi[2], hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2]);
    return 0;
}
