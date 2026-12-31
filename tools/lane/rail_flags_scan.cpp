// flags_scan.cpp - census of RAIL_TAG flag bits 14 / 15 in the records the sub-rail walk reads (sight spans of every pack of every map directory).
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fstream>
#include <string>
#include <vector>

#include "../../src/assets/map_data.h"

using namespace dgf;

static std::vector<uint8_t> readFile(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

int main(int argc, char** argv) {
    const std::string dir = argv[1];
    const char* maps[] = {"yamanotea_d", "yamanoteb_d", "chuoa_d", "osakaa_d", "osakab_d", "tokaido_d", "tokaido_n", "yamanotea_n", "yamanoteb_n", "chuoa_n", "osakaa_n", "osakab_n", "join"};
    long first15 = 0, inside15 = 0, last15 = 0, totSpans = 0, totRecs = 0, b14 = 0, b15 = 0, b14first = 0, spansWithB14 = 0, spansWithB15only = 0, mainB14 = 0, mainB15 = 0, mainRecs = 0;
    for (const char* md : maps) {
        for (int n = 0; n < 60; ++n) {
            char fn[64];
            std::snprintf(fn, sizeof fn, "areapac%02d.dat", n);
            std::vector<uint8_t> raw = readFile(dir + "/cddata/mapdata/" + md + "/" + fn);
            if (raw.empty()) continue;
            uint32_t magic = 0;
            std::memcpy(&magic, raw.data(), 4);
            std::vector<uint8_t> dec = magic == kAllzMagic ? allzDecompress(raw.data(), raw.size()) : raw;
            DatContainer c = parseDat(dec.data(), dec.size());
            AreaPackData ap = parseAreaPack(c);
            const int railMax = static_cast<int>(ap.railTable.entries.size());
            for (const auto& r : ap.railTable.entries) {
                ++mainRecs;
                if (r.railTypeAndFlags & 0x4000) ++mainB14;
                if (r.railTypeAndFlags & 0x8000) ++mainB15;
            }
            for (int pass = 0; pass < 2; ++pass) {
                const SightTable& sight = pass == 0 ? ap.sightTable : ap.sightTable2;
                for (const auto& e : sight.entries) {
                    if (e.isWall() || e.railTagCount <= 0) continue;
                    ++totSpans;
                    bool any14 = false, any15only = false;
                    for (int k = 0; k < e.railTagCount; ++k) {
                        const int gi = static_cast<int>(e.railTagOffsetUnits) + k;
                        const RailTableEntry* r = nullptr;
                        RailTableEntry tmp;
                        if (gi < railMax) r = &ap.railTable.entries[static_cast<size_t>(gi)];
                        else if (static_cast<size_t>(gi - railMax) < ap.subRailTable.entries.size()) {
                            std::memcpy(&tmp, &ap.subRailTable.entries[static_cast<size_t>(gi - railMax)], sizeof tmp);
                            r = &tmp;
                        }
                        if (!r) continue;
                        ++totRecs;
                        if (r->railTypeAndFlags & 0x4000) { ++b14; any14 = true; if (k == 0) ++b14first; }
                        else if (r->railTypeAndFlags & 0x8000) { ++b15; any15only = true; if (k == 0) ++first15; else if (k < e.railTagCount - 1) ++inside15; if (k == e.railTagCount - 1) ++last15; }
                    }
                    spansWithB14 += any14;
                    spansWithB15only += (!any14 && any15only);
                }
            }
        }
    }
    std::printf("sub-rail sight spans: %ld, records read: %ld\n", totSpans, totRecs);
    std::printf("  records with bit 14: %ld (first record of a span: %ld; spans containing one: %ld)\n", b14, b14first, spansWithB14);
    std::printf("  records with bit 15 and not bit 14: %ld (spans containing one and no bit-14 record: %ld)\n", b15, spansWithB15only);
    std::printf("  of those bit-15 records: first record of the span (k = 0): %ld, strictly inside (0 < k < count - 1): %ld, last record of the span: %ld\n", first15, inside15, last15);
    std::printf("main RailTables: %ld records, bit 14: %ld, bit 15: %ld\n", mainRecs, mainB14, mainB15);
    return 0;
}
