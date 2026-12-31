// bed_probe.cpp — decode the rail-bed ballast tile the impl binds for a
// line's map.dat (slot-4 material -> _TextureWork tile) and write PPMs of
// every TextureWork tile for inspection.
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include <fstream>

#include "../src/assets/allz.h"
#include "../src/assets/dat_loader.h"
#include "../src/assets/map_data.h"
#include "../src/assets/texture_mesh.h"

using namespace dgf;

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: bed_probe <map.dat> <outdir>\n");
        return 1;
    }
    std::ifstream f(argv[1], std::ios::binary);
    if (!f) { std::fprintf(stderr, "open failed\n"); return 1; }
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)),
                             std::istreambuf_iterator<char>());
    int32_t us = allzHeaderCheck(raw.data(), (int)raw.size());
    if (us <= 0) { std::fprintf(stderr, "not allz\n"); return 1; }
    auto dec = allzDecompress(raw.data(), (int)raw.size());
    auto cont = parseDat(dec.data(), dec.size());
    std::printf("entries=%u\n", cont.entryCount);

    auto twBytes = cont.getEntryData(1);
    auto twDat = parseDat(twBytes.data(), twBytes.size());
    std::printf("TextureWork tiles=%u\n", twDat.entryCount);

    auto mwBytes = cont.getEntryData(2);
    auto mwDat = parseDat(mwBytes.data(), mwBytes.size());
    if (mwDat.entryCount > 0) {
        auto m0 = mwDat.getRawData(0);
        std::printf("ModelWork entry0 size=%zu\n", m0.size());
        if (m0.size() >= 0x0ca) {
            uint16_t slot4id = 0;
            std::memcpy(&slot4id, m0.data() + 0x0c8, 2);
            std::printf("slot4 tile id=0x%04x\n", slot4id);
            // also dump all 5 material slots
            for (int s = 0; s < 5; ++s) {
                uint16_t id = 0;
                std::memcpy(&id, m0.data() + 0x0af + s * 6, 2);
                std::printf("  slot%d id=0x%04x\n", s, id);
            }
            for (unsigned ti = 0; ti < twDat.entryCount; ++ti) {
                auto r = twDat.getRawData(ti);
                if (r.size() < 0x10) continue;
                uint16_t id = 0;
                std::memcpy(&id, r.data() + 0x0e, 2);
                if (id == slot4id) {
                    std::printf("slot4 -> TextureWork tile[%u]\n", ti);
                    break;
                }
            }
        }
    }
    // Decode every tile to PPM.
    std::string outdir = argv[2];
    for (unsigned ti = 0; ti < twDat.entryCount; ++ti) {
        auto r = twDat.getRawData(ti);
        if (r.size() < 0x10) continue;
        uint16_t tw = 0, th = 0;
        std::memcpy(&tw, r.data() + 2, 2);
        std::memcpy(&th, r.data() + 4, 2);
        if (tw == 0 || th == 0 || tw > 512 || th > 512) continue;
        std::vector<uint8_t> rgb((size_t)tw * th * 3);
        if (!decodeTextureWorkTileRgb8(r.data(), r.size(), rgb.data())) continue;
        double mean = 0;
        for (uint8_t v : rgb) mean += v;
        mean /= rgb.size();
        char path[256];
        std::snprintf(path, sizeof path, "%s/tile%02u_%ux%u_m%.0f.ppm",
                      outdir.c_str(), ti, tw, th, mean);
        std::FILE* o = std::fopen(path, "wb");
        if (!o) continue;
        std::fprintf(o, "P6\n%u %u\n255\n", tw, th);
        std::fwrite(rgb.data(), 1, rgb.size(), o);
        std::fclose(o);
        std::printf("tile[%u] %ux%u mean=%.0f -> %s\n", ti, tw, th, mean, path);
    }
    return 0;
}
