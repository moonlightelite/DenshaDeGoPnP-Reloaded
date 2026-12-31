// rainmesh_lab.cpp : decode Effect.aar 0x44530000 with the port's generic ALMS decoder and dump raw s16 positions / uv / law for comparison with the original's geometry
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <vector>
#include "assets/alar.h"
#include "assets/allz.h"
#include "assets/ams_oki.h"
using namespace dgf;
int main(int argc, char** argv) {
    std::ifstream f(argv[1], std::ios::binary);
    const std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    std::vector<ArchiveEntry> entries = loadAlar(raw.data(), raw.size());
    for (const ArchiveEntry& e : entries) {
        if (e.id != 0x44530000u) continue;
        std::vector<uint8_t> out;
        if (e.isCompressed) out = allzDecompress(raw.data() + e.offset, e.compressedSize);
        else out.assign(raw.data() + e.offset, raw.data() + e.offset + e.compressedSize);
        AmsOkiMesh m = decodeAmsOkiBlock(out.data(), out.size());
        std::printf("tris %zu verts %d triangles %d rawValid %d raw %zu uv %zu scale %.9g off %g %g %g\n", m.tris.size(), m.vertexCount, m.triangles, (int)m.rawValid, m.rawPos.size(), m.uv.size(),
                    m.posScale, m.posOff[0], m.posOff[1], m.posOff[2]);
        std::printf("textureIds:");
        for (uint32_t t : m.textureIds) std::printf(" %06x", t);
        std::printf("\n");
        std::ofstream o(argv[2], std::ios::binary);
        o.write(reinterpret_cast<const char*>(m.rawPos.data()), m.rawPos.size() * 2);
        std::ofstream u(argv[3], std::ios::binary);
        u.write(reinterpret_cast<const char*>(m.uv.data()), m.uv.size() * 4);
        return 0;
    }
    std::printf("entry not found (%zu entries)\n", entries.size());
    return 1;
}
