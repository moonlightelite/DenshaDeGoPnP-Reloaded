// ams_prim_scan.cpp - census of the primitive marker (block byte +0x01, descriptor word 0 of ALAmsMeshBlockV9Imp::CreateWork
// 0x332fc1) over every ALMS block of the given .aar archives, and of the index-stream shape of the car-layout blocks:
//   ams_prim_scan <Archive.aar>...      prints one summary line per primitive marker value
// The original maps the marker to the GL primitive in ALVertexListImpShaderIndexGLES::Draw 0x38df00 (the draw packet 0x35/0x36
// switch on the vertex list's primitive field: 0 -> GL_TRIANGLES (4), 1 -> GL_TRIANGLE_STRIP (5), 3 -> GL_LINES (1),
// 4 -> GL_LINE_STRIP (3), 5 -> GL_POINTS (0)).
#include "assets/texture_mesh.h"
#include "assets/train_model.h"
#include "assets/asset_pipeline.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>
#include <vector>

int main(int argc, char** argv) {
    std::map<int, long> blocksByPrim, decodedByPrim, listIdxByPrim, quadIdxByPrim, degenByPrim, trisByPrim;
    for (int a = 1; a < argc; ++a) {
        std::ifstream f(argv[a], std::ios::binary);
        if (!f) continue;
        std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        try {
            if (dgf::allzHeaderCheck(raw.data(), raw.size()) > 0) raw = dgf::allzDecompress(raw.data(), raw.size());
            auto entries = dgf::loadAlar(raw.data(), raw.size());
            for (const auto& e : entries) {
                if (e.name.size() < 4 || e.name.compare(e.name.size() - 4, 4, ".ams") != 0) continue;
                auto payload = dgf::extractAlarEntry(raw.data(), raw.size(), e);
                if (payload.size() < 4 || std::memcmp(payload.data(), "ALMS", 4) != 0) continue;
                dgf::AmsResource res;
                try { res = dgf::parseAmsResource(payload.data(), payload.size()); } catch (...) { continue; }
                for (const auto& b : res.blocks) {
                    if (b.raw.size() < 0x50) continue;
                    const int prim = b.raw[1];
                    ++blocksByPrim[prim];
                    const dgf::AmsCarMesh m = dgf::decodeAmsV10CarMesh(b.raw.data(), b.raw.size());
                    if (m.vertexCount <= 0) continue;
                    ++decodedByPrim[prim];
                    long deg = 0;
                    for (int t = 0; t + 2 < m.indexCount; t += 3) {
                        const int i0 = m.strip[t], i1 = m.strip[t + 1], i2 = m.strip[t + 2];
                        if (i0 == i1 || i1 == i2 || i0 == i2) ++deg;
                    }
                    degenByPrim[prim] += deg;
                    trisByPrim[prim] += m.indexCount / 3;
                    bool quad = m.indexCount >= 6;
                    for (int q = 0; q + 5 < m.indexCount && quad; q += 6)
                        if (m.strip[q + 3] != m.strip[q] || m.strip[q + 4] != m.strip[q + 2]) quad = false;
                    if (quad) ++quadIdxByPrim[prim];
                    if (m.indexCount % 3 == 0) ++listIdxByPrim[prim];
                }
            }
        } catch (...) { continue; }
    }
    for (const auto& kv : blocksByPrim)
        std::printf("primitive %d: blocks=%ld decoded(car layout)=%ld idxCount%%3==0:%ld pure-quad-pairs:%ld tris=%ld degenerate-triples=%ld\n",
                    kv.first, kv.second, decodedByPrim[kv.first], listIdxByPrim[kv.first], quadIdxByPrim[kv.first],
                    trisByPrim[kv.first], degenByPrim[kv.first]);
    return 0;
}
