// car_up_range.cpp - the cooked up-axis (the law-transformed sy) range of every part of one car
// slot of a train <Archive>.aar, plus the ALMS header bounds words that drive the position law
// (ALAmsMeshBlockV9Imp / SetPosTransParam: sy = boundsF[1] + y * boundsF[3]/8).
//   car_up_range <Archive.dat> <slot> [allz]
#include "assets/texture_mesh.h"
#include "assets/train_model.h"
#include "assets/asset_pipeline.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <vector>

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    const int want = std::atoi(argv[2]);
    std::ifstream f(argv[1], std::ios::binary);
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (dgf::allzHeaderCheck(raw.data(), raw.size()) > 0) raw = dgf::allzDecompress(raw.data(), raw.size());
    auto entries = dgf::loadAlar(raw.data(), raw.size());
    for (const auto& e : entries) {
        int slot = -1; std::string part;
        if (!dgf::parseTrainCarAmsName(e.name, slot, part) || slot != want) continue;
        auto payload = dgf::extractAlarEntry(raw.data(), raw.size(), e);
        if (payload.size() < 4 || std::memcmp(payload.data(), "ALMS", 4) != 0) continue;
        dgf::AmsResource res;
        try { res = dgf::parseAmsResource(payload.data(), payload.size()); } catch (...) { continue; }
        const dgf::TrainPosLaw law = dgf::trainPosLaw(res.header);
        std::printf("part %s law offset=(%.4f,%.4f,%.4f) scale=%.6f\n", e.name.c_str(),
                    law.offset[0], law.offset[1], law.offset[2], law.scale);
        for (const auto& b : res.blocks) {
            const dgf::AmsCarMesh m = dgf::decodeAmsV10CarMesh(b.raw.data(), b.raw.size());
            if (m.vertexCount <= 0) continue;
            float umin = 1e9f, umax = -1e9f, lmin = 1e9f, lmax = -1e9f, amin = 1e9f, amax = -1e9f;
            for (int i = 0; i < m.vertexCount; ++i) {
                const float sy = law.offset[1] + m.xyz[3 * i + 1] * law.scale;
                const float sx = law.offset[0] + m.xyz[3 * i + 0] * law.scale;
                const float sz = law.offset[2] + m.xyz[3 * i + 2] * law.scale;
                umin = std::min(umin, sy); umax = std::max(umax, sy);
                lmin = std::min(lmin, sx); lmax = std::max(lmax, sx);
                amin = std::min(amin, sz); amax = std::max(amax, sz);
            }
            std::printf("  block v=%d up=[%.3f..%.3f] lateral=[%.3f..%.3f] along=[%.3f..%.3f]\n",
                        m.vertexCount, umin, umax, lmin, lmax, amin, amax);
        }
    }
    return 0;
}
