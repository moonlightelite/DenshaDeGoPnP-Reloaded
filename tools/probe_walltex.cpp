#include "../src/assets/alar.h"
#include "../src/assets/ams_oki.h"
#include "../src/assets/texture_mesh.h"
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
    std::vector<const dgf::ArchiveEntry*> alms;
    for (auto& e : ents) {
        if (e.name.size() < 4 ||
            e.name.compare(e.name.size() - 4, 4, ".ams") != 0) continue;
        alms.push_back(&e);
    }
    auto blk = dgf::extractAlarEntry(raw.data(), raw.size(), *alms[69]);
    dgf::AmsOkiMesh am = dgf::decodeAmsOkiBlock(blk.data(), blk.size());
    std::printf("dir[69] %s textureIds: %zu\n", alms[69]->name.c_str(),
                am.textureIds.size());
    for (size_t i = 0; i < am.textureIds.size() && i < 8; ++i)
        std::printf("  tex[%zu] = 0x%06x\n", i, am.textureIds[i] & 0xffffffu);
    // the triTid distribution
    std::printf("triTid: %zu\n", am.triTid.size());
    for (size_t i = 0; i < am.triTid.size() && i < 8; ++i)
        std::printf("  tri[%zu] tid = 0x%06x mat=%u\n", i,
                    am.triTid[i] & 0xffffffu,
                    i < am.triMat.size() ? am.triMat[i] : 0);
    return 0;
}
