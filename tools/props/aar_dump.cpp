// aar_dump.cpp (props area) - decompress every entry of an ALAR archive into <outdir>/<id:08x>.bin
// so offline scripts can search the original's model bytes (e.g. match GL vertex dumps to models).
//   aar_dump Data/YamanoteBModel.aar /tmp/outdir
// Build (needs only the asset headers):  g++ -std=c++17 -O1 -I src tools/props/aar_dump.cpp -o aar_dump
#include <cstdio>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "assets/alar.h"
#include "assets/allz.h"

using namespace dgf;

int main(int argc, char** argv) {
    if (argc < 3) { std::fprintf(stderr, "usage: aar_dump <archive.aar> <outdir>\n"); return 1; }
    std::ifstream f(argv[1], std::ios::binary);
    if (!f) { std::fprintf(stderr, "open failed\n"); return 1; }
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    std::vector<ArchiveEntry> entries = loadAlar(raw.data(), raw.size());
    std::printf("entries=%zu\n", entries.size());
    size_t written = 0;
    for (const auto& e : entries) {
        std::vector<uint8_t> blk;
        try {
            blk = extractAlarEntry(raw.data(), raw.size(), e);
        } catch (...) { continue; }
        char name[512];
        std::snprintf(name, sizeof name, "%s/%08x.bin", argv[2], e.id);
        if (std::FILE* o = std::fopen(name, "wb")) {
            std::fwrite(blk.data(), 1, blk.size(), o);
            std::fclose(o);
            ++written;
        }
    }
    std::printf("written=%zu\n", written);
    return 0;
}
