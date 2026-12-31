// rain_txm_probe.cpp (2026-11-05): dump rain_pdb.dat (VIF rows of every entry; model 2 = the cab headlight patch) and decode every rain_txm.dat entry to <OutDir>/rain_texN.rgba (int w, int h, RGBA).
//   rain_txm_probe <DataDir> <OutDir> [all]
// probe_rain.cpp: dump rain_pdb.dat entries (VIF display list rows) and decode rain_txm.dat entries to RGBA files.
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "assets/allz.h"
#include "assets/dat_loader.h"
#include "assets/texture_mesh.h"

using namespace dgf;

static std::vector<uint8_t> readFile(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}
static std::vector<uint8_t> decode(const std::vector<uint8_t>& raw) {
    const auto us = allzHeaderCheck(raw.data(), raw.size());
    return us > 0 ? allzDecompress(raw.data(), raw.size()) : raw;
}

int main(int argc, char** argv) {
    const std::string base = std::string(argv[1]) + "/cddata/3d/effect/";
    const std::string out = argv[2];
    {
        auto dec = decode(readFile(base + "rain_pdb.dat"));
        DatContainer c = parseDat(dec.data(), dec.size());
        std::printf("pdb entries %u\n", c.entryCount);
        for (uint32_t i = 0; i < c.entryCount; ++i) {
            auto e = c.getRawData(i);
            std::printf("entry %u raw %zu bytes\n", i, e.size());
            for (int slot = 0; slot < 4; ++slot) {
                uint32_t off = 0, sz = 0;
                std::memcpy(&off, e.data() + 8 + slot * 8, 4);
                std::memcpy(&sz, e.data() + 12 + slot * 8, 4);
                std::printf(" slot%d off %u size %u\n", slot, off, sz);
            }
            if (i != 2 && argc < 4) continue;
            for (size_t k = 0; k + 16 <= e.size(); k += 16) {
                uint32_t w[4]; float v[3];
                std::memcpy(w, e.data() + k, 16); std::memcpy(v, e.data() + k, 12);
                std::printf("  +%03zx %08x %08x %08x %08x | %10.5f %10.5f %10.5f\n", k, w[0], w[1], w[2], w[3], v[0], v[1], v[2]);
            }
        }
    }
    {
        auto dec = decode(readFile(base + "rain_txm.dat"));
        DatContainer c = parseDat(dec.data(), dec.size());
        std::printf("txm entries %u\n", c.entryCount);
        for (uint32_t i = 0; i < c.entryCount; ++i) {
            auto e = c.getEntryData(i);
            TxmHeader h = parseTxmHeader(e.data(), e.size());
            std::printf(" tex %u: %zu bytes imageFmt 0x%x clutFmt %u texFmt 0x%x\n", i, e.size(), h.imageMemoryFormat, h.clutMemoryFormat, h.textureFormat);
            try {
                auto [w, hgt, rgba] = decodeTxmToRgba(e.data(), e.size(), true);
                std::printf("   %dx%d\n", w, hgt);
                std::string p = out + "/rain_tex" + std::to_string(i) + ".rgba";
                std::ofstream o(p, std::ios::binary);
                o.write(reinterpret_cast<const char*>(&w), 4);
                o.write(reinterpret_cast<const char*>(&hgt), 4);
                o.write(reinterpret_cast<const char*>(rgba.data()), static_cast<std::streamsize>(rgba.size()));
            } catch (const std::exception& ex) {
                std::printf("   decode failed: %s\n", ex.what());
            }
        }
    }
    return 0;
}
