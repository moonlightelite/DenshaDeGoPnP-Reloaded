// tid_probe DATA_DIR NAME_SUBSTRING : print the ALMS texture-id table and per-triangle tid histogram of matching models
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>
#include "assets/allz.h"
#include "assets/alar.h"
#include "assets/ams_oki.h"
using namespace dgf;
int main(int argc, char** argv) {
    const std::string data = argv[1];
    const std::string sub = argv[2];
    std::ifstream f(data + "/YamanoteBModel.aar", std::ios::binary);
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    auto entries = loadAlar(raw.data(), raw.size());
    for (const auto& e : entries) {
        if (e.name.find(sub) == std::string::npos || e.name.find(".aod") != std::string::npos) continue;
        auto blk = extractAlarEntry(raw.data(), raw.size(), e);
        AmsOkiMesh me = decodeAmsOkiBlock(blk.data(), blk.size());
        std::printf("%s id=%08x tris=%d textureIds:", e.name.c_str(), e.id, me.triangles);
        for (uint32_t t : me.textureIds) std::printf(" %06x", t & 0xffffff);
        std::map<uint32_t, int> h;
        for (uint32_t t : me.triTid) h[t & 0xffffff]++;
        std::printf(" | per-tri tids:");
        for (auto& kv : h) std::printf(" %06x x%d", kv.first, kv.second);
        std::printf("\n");
    }
    return 0;
}
