// ams_probe.cpp — decode the .ams oki blocks of a line Model.aar and print
// per-entry vertex bounds + UV range (the noise-defect diagnostic: wild
// bounds = a broken decode; sane bounds with wild UVs = a texture issue).
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include <fstream>

#include "../src/assets/alar.h"
#include "../src/assets/allz.h"
#include "../src/assets/ams_oki.h"

using namespace dgf;

int main(int argc, char** argv) {
    if (argc < 2) { std::fprintf(stderr, "usage: ams_probe <Model.aar> [max]\n"); return 1; }
    std::ifstream f(argv[1], std::ios::binary);
    if (!f) { std::fprintf(stderr, "open failed\n"); return 1; }
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)),
                             std::istreambuf_iterator<char>());
    std::vector<ArchiveEntry> entries = loadAlar(raw.data(), raw.size());
    std::printf("entries=%zu\n", entries.size());
    int maxN = (argc >= 3) ? std::atoi(argv[2]) : 12;
    int done = 0;
    for (size_t i = 0; i < entries.size() && done < maxN; ++i) {
        const auto& e = entries[i];
        if (e.uncompressedSize < 40) continue;
        std::vector<uint8_t> blk;
        if (e.isCompressed) {
            int32_t usz = allzHeaderCheck(raw.data() + e.offset,
                                          e.compressedSize);
            if (usz <= 0) continue;
            blk = allzDecompress(raw.data() + e.offset, e.compressedSize);
        } else {
            blk.assign(raw.data() + e.offset,
                       raw.data() + e.offset + e.compressedSize);
        }
        if (blk.size() < 40) continue;
        const uint8_t* d = blk.data();
        if (std::memcmp(d, "ALMS", 4) != 0) continue;
        AmsOkiMesh m = decodeAmsOkiBlock(d, blk.size());
        float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
        float uLo = 1e9f, uHi = -1e9f, vLo = 1e9f, vHi = -1e9f;
        for (size_t k = 0; k + 2 < m.tris.size(); k += 3)
            for (int c = 0; c < 3; ++c) {
                lo[c] = std::min(lo[c], m.tris[k + c]);
                hi[c] = std::max(hi[c], m.tris[k + c]);
            }
        for (size_t k = 0; k + 1 < m.uv.size(); k += 2) {
            uLo = std::min(uLo, m.uv[k]); uHi = std::max(uHi, m.uv[k]);
            vLo = std::min(vLo, m.uv[k + 1]); vHi = std::max(vHi, m.uv[k + 1]);
        }
        std::printf("entry[%zu] size=%u tris=%d verts=%d texIds=%zu"
                    " bounds=(%.1f..%.1f, %.1f..%.1f, %.1f..%.1f)"
                    " uv=(%.3f..%.3f, %.3f..%.3f)\n",
                    i, e.uncompressedSize, m.triangles, m.vertexCount, m.textureIds.size(),
                    lo[0], hi[0], lo[1], hi[1], lo[2], hi[2],
                    uLo, uHi, vLo, vHi);
        ++done;
    }
    // Token-mode: argv[2]=="tok", argv[3]=area — decode every model of the
    // B token table's area and print the bounds (the oki placement path).
    if (argc >= 4 && std::string(argv[2]) == "tok") {
        int area = std::atoi(argv[3]);
        int done2 = 0;
        for (int model = 0; done2 < 8; ++model) {
            const ArchiveEntry* e = amsOkiEntry(entries, OkiLine::YamanoteB,
                                                area, model);
            if (!e) continue;
            std::vector<uint8_t> blk;
            if (e->isCompressed) {
                int32_t usz = allzHeaderCheck(raw.data() + e->offset,
                                              e->compressedSize);
                if (usz <= 0) continue;
                blk = allzDecompress(raw.data() + e->offset, e->compressedSize);
            } else {
                blk.assign(raw.data() + e->offset,
                           raw.data() + e->offset + e->compressedSize);
            }
            if (blk.size() < 40 || std::memcmp(blk.data(), "ALMS", 4) != 0) {
                std::printf("tok area=%d model=%d id=0x%x NOT ALMS (%zu bytes)\n",
                            area, model, e->id, blk.size());
                ++done2;
                continue;
            }
            AmsOkiMesh m = decodeAmsOkiBlock(blk.data(), blk.size());
            float lo = 1e9f, hi = -1e9f;
            for (size_t k = 0; k + 2 < m.tris.size(); ++k) {
                lo = std::min(lo, m.tris[k]);
                hi = std::max(hi, m.tris[k]);
            }
            std::printf("tok area=%d model=%d id=0x%x tris=%d verts=%d"
                        " boundspan=%.1f\n",
                        area, model, e->id, m.triangles, m.vertexCount,
                        (m.tris.empty()) ? -1.f : hi - lo);
            ++done2;
        }
        return 0;
    }
    return 0;
}
