// ams_hdr_dump.cpp - hex + float dump of the ALMS payload header and of every mesh block header (first 0x80 bytes) of the parts of one car slot
// of a train <Archive>.aar, to find where the per-part position scale (world = raw x scale) of the original's GL draws lives.
//   ams_hdr_dump <Archive.aar> <slot> [part-substring]
#include "assets/texture_mesh.h"
#include "assets/train_model.h"
#include "assets/asset_pipeline.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <vector>

static void dump(const uint8_t* p, size_t n, const char* label) {
    std::printf("%s (size %zu)\n", label, n);
    for (size_t o = 0; o < n && o < 0x90; o += 16) {
        std::printf("  %04zx:", o);
        for (size_t k = 0; k < 16 && o + k < n; ++k) std::printf(" %02x", p[o + k]);
        std::printf("   f:");
        for (size_t k = 0; k + 4 <= 16 && o + k + 4 <= n; k += 4) {
            float f;
            std::memcpy(&f, p + o + k, 4);
            std::printf(" %g", f);
        }
        std::printf("\n");
    }
}

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    const int want = std::atoi(argv[2]);
    const char* sub = argc > 3 ? argv[3] : nullptr;
    std::ifstream f(argv[1], std::ios::binary);
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (dgf::allzHeaderCheck(raw.data(), raw.size()) > 0) raw = dgf::allzDecompress(raw.data(), raw.size());
    auto entries = dgf::loadAlar(raw.data(), raw.size());
    for (const auto& e : entries) {
        int slot = -1;
        std::string part;
        if (!dgf::parseTrainCarAmsName(e.name, slot, part) || slot != want) continue;
        if (sub && e.name.find(sub) == std::string::npos) continue;
        auto payload = dgf::extractAlarEntry(raw.data(), raw.size(), e);
        if (payload.size() < 4 || std::memcmp(payload.data(), "ALMS", 4) != 0) continue;
        dump(payload.data(), payload.size(), e.name.c_str());
        dgf::AmsResource res;
        try { res = dgf::parseAmsResource(payload.data(), payload.size()); } catch (...) { continue; }
        for (const auto& b : res.blocks) dump(b.raw.data(), b.raw.size(), "  block");
    }
    return 0;
}
