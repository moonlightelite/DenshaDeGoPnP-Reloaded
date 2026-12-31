// probe_ams_uv.cpp — decode a few YamanoteA oki .ams meshes and report the
// RAW per-vertex UV value range (before any /4096), per model.
#include "assets/alar.h"
#include "assets/ams_oki.h"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>

int main() {
    std::ifstream f("Data/YamanoteAModel.aar", std::ios::binary);
    std::vector<uint8_t> model((std::istreambuf_iterator<char>(f)),
                               std::istreambuf_iterator<char>());
    auto entries = dgf::loadAlar(model.data(), model.size());
    int shown = 0;
    for (int area = 0; area < 6 && shown < 12; ++area) {
        for (int mid : {0, 5, 8, 326}) {
            const dgf::ArchiveEntry* e = dgf::amsOkiEntry(
                entries, dgf::OkiLine::YamanoteA, area, mid);
            if (!e) continue;
            auto block = dgf::extractAlarEntry(model.data(), model.size(), *e);
            dgf::AmsOkiMesh m = dgf::decodeAmsOkiBlock(block.data(), block.size());
            if (m.uv.empty()) continue;
            float umin = 1e9f, umax = -1e9f, vmin = 1e9f, vmax = -1e9f;
            for (size_t k = 0; k + 1 < m.uv.size(); k += 2) {
                umin = std::min(umin, m.uv[k]); umax = std::max(umax, m.uv[k]);
                vmin = std::min(vmin, m.uv[k + 1]); vmax = std::max(vmax, m.uv[k + 1]);
            }
            printf("area=%d model=%d tris=%d uv_u[%.2f,%.2f] uv_v[%.2f,%.2f] texids[0]=%s\n",
                   area, mid, m.triangles, umin, umax, vmin, vmax,
                   m.textureIds.empty() ? "-" : std::to_string(m.textureIds[0]).c_str());
            ++shown;
        }
    }
    return 0;
}
