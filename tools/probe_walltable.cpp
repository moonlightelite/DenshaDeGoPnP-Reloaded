// probe_walltable.cpp — dump the YamanoteB areapac WallModelTable entries and
// resolve the census wallType=668 through the trRilRendWall2 index law, so the
// 367e (0xFFFF = no wall) vs 367d (model 69) conflict is settled on data.
#include "../src/assets/map_data.h"
#include "../src/assets/dat_loader.h"
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <vector>

int main(int argc, char** argv) {
    const char* path = argc > 1 ? argv[1]
        : "$HOME/code/dgtyp3zzzz.tar/Data/cddata/mapdata/yamanoteb_d/areapac23.dat";
    std::FILE* f = std::fopen(path, "rb");
    if (!f) { std::printf("no areapac\n"); return 1; }
    std::fseek(f, 0, SEEK_END);
    long fsz = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    std::vector<uint8_t> raw(static_cast<size_t>(fsz));
    if (std::fread(raw.data(), 1, raw.size(), f) != raw.size()) { std::fclose(f); return 1; }
    std::fclose(f);

    std::vector<uint8_t> dec;
    try {
        dec = dgf::allzDecompress(raw.data(), raw.size());
    } catch (const std::exception& e) {
        std::printf("allz fail: %s\n", e.what()); return 1;
    }
    std::printf("areapac decompressed: %zu bytes\n", dec.size());
    try {
        dgf::DatContainer cont = dgf::parseDat(dec.data(), dec.size());
        std::printf("outer entries: %u\n", cont.entryCount);
        // entry [3] = the WallModelTable resource
        auto wraw = cont.getRawData(3);
        std::printf("entry[3]: %zu bytes magic=%02x%02x%02x%02x\n",
                    wraw.size(),
                    wraw.size() > 3 ? wraw[0] : 0, wraw.size() > 3 ? wraw[1] : 0,
                    wraw.size() > 3 ? wraw[2] : 0, wraw.size() > 3 ? wraw[3] : 0);
        if (wraw.size() >= 2 && !(wraw[0] == 'A' && wraw[1] == 'L')) {
            dgf::WallModelTable wt = dgf::parseWallModelTable(wraw.data(), wraw.size());
            std::printf("WallModelTable: entryCount=%u\n", wt.entryCount);
            // the census wallType=668 -> the idx law: ((668-2)>>1)+2 = 335
            const int idx = ((668 - 2) >> 1) + 2;
            std::printf("wallType=668 -> idx=%d", idx);
            if (idx >= 0 && static_cast<size_t>(idx) < wt.entries.size())
                std::printf(" -> modelId=%d %s\n", wt.entries[idx],
                            wt.entries[idx] < 0 ? "(NEGATIVE = no wall)"
                                                : "(resolves)");
            else
                std::printf(" -> OOB (no wall)\n");
            // the non-negative census
            int nonNeg = 0, neg = 0;
            for (int v : wt.entries) (v < 0) ? ++neg : ++nonNeg;
            std::printf("entries: %d non-negative, %d negative\n", nonNeg, neg);
            for (size_t i = 0; i < wt.entries.size() && i < 24; ++i)
                std::printf("  [%zu]=%d\n", i, wt.entries[i]);
            if (wt.entries.size() > 24) {
                std::printf("  ... [%zu]=%d [%zu]=%d\n",
                            wt.entries.size() - 2,
                            wt.entries[wt.entries.size() - 2],
                            wt.entries.size() - 1,
                            wt.entries[wt.entries.size() - 1]);
            }
        } else {
            std::printf("entry[3] not a raw table (ALLZ?)\n");
        }
    } catch (const std::exception& e) {
        std::printf("parse fail: %s\n", e.what()); return 1;
    }
    return 0;
}
