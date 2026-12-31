#include "../src/assets/alar.h"
#include "../src/assets/texture_mesh.h"
#include "../src/assets/ams_oki.h"
#include <cstdio>
#include <cstring>
#include <vector>
int main() {
    const char* aarPath = "$HOME/code/dgtyp3zzzz.tar/Data/YamanoteBModel.aar";
    std::FILE* f = std::fopen(aarPath, "rb");
    std::fseek(f, 0, SEEK_END); long fsz = std::ftell(f); std::fseek(f, 0, SEEK_SET);
    std::vector<uint8_t> raw(static_cast<size_t>(fsz));
    if (std::fread(raw.data(), 1, raw.size(), f) != raw.size()) return 1;
    std::fclose(f);
    if (raw.size() >= 4 && !std::memcmp(raw.data(), "ALLZ", 4))
        raw = dgf::allzDecompress(raw.data(), raw.size());
    auto ents = dgf::loadAlar(raw.data(), raw.size());
    // the oki model directory = the ALMS entries in the archive order
    std::vector<const dgf::ArchiveEntry*> alms;
    for (auto& e : ents) {
        if (e.name.size() < 4 ||
            e.name.compare(e.name.size() - 4, 4, ".ams") != 0) continue;
        alms.push_back(&e);
    }
    std::printf("ALMS entries: %zu\n", alms.size());
    for (int idx = 67; idx <= 71 && idx < (int)alms.size(); ++idx)
        std::printf("dir[%d] = %s\n", idx, alms[idx]->name.c_str());
    // decode dir[69]
    if (69 < (int)alms.size()) {
        auto blk = dgf::extractAlarEntry(raw.data(), raw.size(), *alms[69]);
        if (blk.size() >= 40 && !std::memcmp(blk.data(), "ALMS", 4)) {
            dgf::AlmsHeader ah = dgf::parseAlmsHeader(blk.data(), blk.size());
            std::printf("dir[69] boundsF: %.4f %.4f %.4f %.4f\n",
                        ah.boundsF[0], ah.boundsF[1], ah.boundsF[2], ah.boundsF[3]);
            dgf::AmsOkiMesh am = dgf::decodeAmsOkiBlock(blk.data(), blk.size());
            float mn[3] = {1e9f,1e9f,1e9f}, mx[3] = {-1e9f,-1e9f,-1e9f};
            for (size_t k = 0; k + 2 < am.tris.size(); k += 3)
                for (int c = 0; c < 3; ++c) {
                    mn[c] = std::min(mn[c], am.tris[k+c]);
                    mx[c] = std::max(mx[c], am.tris[k+c]);
                }
            std::printf("dir[69] tris=%zu extent x[%.2f..%.2f] y[%.2f..%.2f] z[%.2f..%.2f]\n",
                        am.tris.size()/9, mn[0],mx[0], mn[1],mx[1], mn[2],mx[2]);
        } else std::printf("dir[69] not ALMS\n");
    }
    return 0;
}
