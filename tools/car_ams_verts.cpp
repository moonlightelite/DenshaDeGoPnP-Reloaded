// car_ams_verts.cpp - list the raw 13-byte vertex records (int16 x,y,z, u8 n[3], int16 u,v) of every part of one car slot
// of a train <Archive>.aar, to compare with the original's GL vertex arrays (GLDT trace geo files).
//   car_ams_verts <Archive.aar> <slot> > out.txt      lines: "part <name> n=<count>" then "x y z u v" per vertex
#include "assets/texture_mesh.h"
#include "assets/train_model.h"
#include "assets/asset_pipeline.h"
#include <cstdio>
#include <cstdlib>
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
        for (const auto& b : res.blocks) {
            uint32_t w0 = 0, w1 = 0;
            std::memcpy(&w0, b.raw.data() + 0x30, 4);
            std::memcpy(&w1, b.raw.data() + 0x34, 4);
            const dgf::AmsCarMesh m = dgf::decodeAmsV10CarMesh(b.raw.data(), b.raw.size());
            std::printf("part %s n=%d idx=%d ver=%d nmat=%zu\n", e.name.c_str(), m.vertexCount, m.indexCount,
                        (int)res.header.version, res.materials.size());
            for (const auto& mt : res.materials) {
                std::printf("mat raw:");
                for (uint8_t c : mt.raw) std::printf(" %02x", c);
                std::printf("\n");
            }
            const uint32_t voff = w0 & 0xfffffu;
            for (int i = 0; i < m.vertexCount; ++i) {
                int16_t v[3], uv[2];
                std::memcpy(v, b.raw.data() + voff + 13 * i, 6);
                std::memcpy(uv, b.raw.data() + voff + 13 * i + 9, 4);
                std::printf("%d %d %d %d %d %u %u %u\n", v[0], v[1], v[2], uv[0], uv[1], (unsigned)b.raw[voff + 13 * i + 6],
                            (unsigned)b.raw[voff + 13 * i + 7], (unsigned)b.raw[voff + 13 * i + 8]);
            }
            std::printf("idx");
            for (uint16_t k : m.strip) std::printf(" %u", k);
            std::printf("\n");
        }
    }
    return 0;
}
