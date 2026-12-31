// probe_scene_tex.cpp — dump the scene-texture ID mapping for Yamanote A:
//  1. ALAR entry IDs of YamanoteATexture{D,N}0-4.aar (the global ALTexture IDs)
//  2. the oki .ams texture-ID tables (textureIds) for a sample of (area,model)
//     via the yamanote oki token tables + YamanoteAModel.aar
#include "assets/alar.h"
#include "assets/ams_oki.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

static std::vector<uint8_t> slurp(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)),
                                std::istreambuf_iterator<char>());
}
int main(int argc, char** argv) {
    const std::string data = argc > 1 ? argv[1] : "Data";

    printf("=== stage texture archive ALAR entry IDs ===\n");
    for (char v : std::string("DNDNDNDNDN")) { /* D0..D4, N0..N4 */ }
    const char* vars[] = {"D0","D1","D2","D3","D4","N0","N1","N2","N3","N4"};
    for (const char* v : vars) {
        std::string p = data + "/YamanoteATexture" + v + ".aar";
        auto raw = slurp(p);
        if (raw.empty()) { printf("  %s: MISSING\n", p.c_str()); continue; }
        try {
            auto ents = dgf::loadAlar(raw.data(), raw.size());
            for (auto& e : ents) {
                printf("  YamanoteATexture%s.aar  entry id=0x%08x  size=%u  compressed=%d\n",
                       v, e.id, e.uncompressedSize, (int)e.isCompressed);
            }
        } catch (std::exception& ex) {
            printf("  %s: %s\n", p.c_str(), ex.what());
        }
    }

    printf("\n=== oki .ams textureIds (YamanoteA, YamanoteAModel.aar) ===\n");
    auto model = slurp(data + "/YamanoteAModel.aar");
    if (model.empty()) { printf("  YamanoteAModel.aar MISSING\n"); return 1; }
    std::vector<dgf::ArchiveEntry> entries;
    try {
        entries = dgf::loadAlar(model.data(), model.size());
    } catch (std::exception& ex) {
        printf("  model ALAR: %s\n", ex.what());
        return 1;
    }
    printf("  YamanoteAModel.aar: %zu entries\n", entries.size());

    // Sample (area, model) pairs: area 0..5, a few model ids per area
    for (int area = 0; area < 8; ++area) {
        for (int mid : {0, 1, 2, 3, 5, 8}) {
            const dgf::ArchiveEntry* e = dgf::amsOkiEntry(
                entries, dgf::OkiLine::YamanoteA, area, mid);
            if (!e) {
                printf("  area=%d model=%d: no token\n", area, mid);
                continue;
            }
            std::vector<uint8_t> block =
                dgf::extractAlarEntry(model.data(), model.size(), *e);
            dgf::AmsOkiMesh m = dgf::decodeAmsOkiBlock(block.data(), block.size());
            std::string tids;
            for (uint32_t t : m.textureIds) {
                tids += std::to_string(t) + " ";
                tids += "(0x" + std::to_string(t) + ") ";
            }
            printf("  area=%d model=%d: size=%zu tris=%d textureIds=[%s]\n",
                   area, mid, block.size(), m.triangles, tids.c_str());
        }
    }
    return 0;
}
