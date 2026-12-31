// Probe the TDB 8-corner AABB order for rail-bed slab models.
#include "../src/assets/dat_loader.h"
#include "../src/assets/map_data.h"
#include <cstdio>
#include <fstream>
#include <vector>
#include <string>
#include <cstring>

using namespace dgf;

static std::vector<uint8_t> readFile(const char* p) {
    std::ifstream f(p, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)),
                                std::istreambuf_iterator<char>());
}

int main(int argc, char** argv) {
    auto raw = readFile(argv[1]);
    std::vector<std::vector<uint8_t>> keep;
    uint32_t magic = 0; std::memcpy(&magic, raw.data(), 4);
    if (magic == kAllzMagic) keep.push_back(allzDecompress(raw.data(), raw.size()));
    else keep.push_back(raw);
    DatContainer c = parseDat(keep[0].data(), keep[0].size());
    keep.push_back(c.getEntryData(2));
    DatContainer mw = parseDat(keep.back().data(), keep.back().size());
    printf("ModelWork: %u sub-entries\n", mw.entryCount);
    for (uint32_t i = 0; i < mw.entryCount && i < 6; i++) {
        auto e = mw.getEntryData(i);
        if (e.size() < 0xb0) continue;
        uint32_t bboxOff = 0; std::memcpy(&bboxOff, e.data() + 8, 4);
        printf("MODEL %u (bboxOff=0x%x, entrySize=%zu):\n", i, bboxOff, e.size());
        for (int v = 0; v < 8; v++) {
            float f[4]; std::memcpy(f, e.data() + bboxOff + v * 16, 16);
            printf("  c%d: (%+.4f, %+.4f, %+.4f) w=%+.4f\n", v, f[0], f[1], f[2], f[3]);
        }
    }
    return 0;
}
