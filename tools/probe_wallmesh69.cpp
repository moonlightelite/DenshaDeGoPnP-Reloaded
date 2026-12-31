// probe_wallmesh69.cpp — decode the YamanoteB wall model 69's .ams and print
// the ALMS bounds + the cooked vertex extent, to pin the wedge scale bug.
#include "../src/assets/alar.h"
#include "../src/assets/ams_oki.h"
#include "../src/assets/texture_mesh.h"
#include <cstdio>
#include <cstring>
#include <cmath>
#include <vector>
#include <string>

int main(int argc, char** argv) {
    // The YamanoteB model AAR + area/model token, mirroring the wall block in
    // main.cpp (the line/area from the areapac path; the wall models come
    // from the SAME per-line oki model archive).
    const char* aarPath = argc > 1 ? argv[1]
        : "$HOME/code/dgtyp3zzzz.tar/Data/YamanoteBModel.aar";
    int area = argc > 2 ? std::atoi(argv[2]) : 0;
    int model = argc > 3 ? std::atoi(argv[3]) : 69;
    std::FILE* f = std::fopen(aarPath, "rb");
    if (!f) { std::printf("no aar\n"); return 1; }
    std::fseek(f, 0, SEEK_END);
    long fsz = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    std::vector<uint8_t> raw(static_cast<size_t>(fsz));
    if (std::fread(raw.data(), 1, raw.size(), f) != raw.size()) { std::fclose(f); return 1; }
    std::fclose(f);
    if (raw.size() >= 4 && !std::memcmp(raw.data(), "ALLZ", 4))
        raw = dgf::allzDecompress(raw.data(), raw.size());
    std::vector<dgf::ArchiveEntry> ents;
    try {
        ents = dgf::loadAlar(raw.data(), raw.size());
    } catch (const std::exception& e) {
        std::printf("alar fail: %s\n", e.what()); return 1;
    }
    std::printf("%s: %zu entries\n", aarPath, ents.size());
    const dgf::ArchiveEntry* ae = dgf::amsOkiEntry(ents, dgf::OkiLine::YamanoteB,
                                                   area, model);
    if (!ae) { std::printf("no entry for area=%d model=%d\n", area, model); return 1; }
    std::printf("entry: %s\n", ae->name.c_str());
    std::vector<uint8_t> blk;
    try {
        blk = dgf::extractAlarEntry(raw.data(), raw.size(), *ae);
    } catch (const std::exception& e) {
        std::printf("extract fail: %s\n", e.what()); return 1;
    }
    if (blk.size() < 40 || std::memcmp(blk.data(), "ALMS", 4)) {
        std::printf("not ALMS (%zu bytes)\n", blk.size()); return 1;
    }
    dgf::AlmsHeader ah = dgf::parseAlmsHeader(blk.data(), blk.size());
    std::printf("boundsF: %.4f %.4f %.4f %.4f (scale=%.6f)\n",
                ah.boundsF[0], ah.boundsF[1], ah.boundsF[2], ah.boundsF[3],
                ah.boundsF[3] / 32768.0f);
    dgf::AmsOkiMesh am = dgf::decodeAmsOkiBlock(blk.data(), blk.size());
    std::printf("tris=%zu verts=%d\n", am.tris.size() / 9, am.vertexCount);
    float mn[3] = {1e9f, 1e9f, 1e9f}, mx[3] = {-1e9f, -1e9f, -1e9f};
    for (size_t k = 0; k + 2 < am.tris.size(); k += 3)
        for (int c = 0; c < 3; ++c) {
            mn[c] = std::min(mn[c], am.tris[k + c]);
            mx[c] = std::max(mx[c], am.tris[k + c]);
        }
    std::printf("cooked extent: x[%.2f..%.2f] y[%.2f..%.2f] z[%.2f..%.2f]\n",
                mn[0], mx[0], mn[1], mx[1], mn[2], mx[2]);
    return 0;
}
