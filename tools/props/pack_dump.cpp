// pack_dump.cpp (props area) - dump the object-related tables of one areapacNN.dat as TSV for offline
// analysis (python): the OkiTable records, the OkiPtrTable slots, the OkiModelTable remap, the RailTable.
//   pack_dump Data/cddata/mapdata/yamanoteb_d/areapac01.dat /tmp/out
// Writes: oki.tsv (idx flags x y z rotY modelIndexRaw slot term dsc remap), ptr.tsv (slot start),
//         rail.tsv (idx x y z cantQ8 typeFlags), summary.txt
// Build: g++ -std=c++17 -O1 -I src tools/props/pack_dump.cpp -o pack_dump
#include <cstdio>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "assets/allz.h"
#include "assets/dat_loader.h"
#include "assets/map_data.h"

using namespace dgf;

int main(int argc, char** argv) {
    if (argc < 3) { std::fprintf(stderr, "usage: pack_dump <areapac.dat> <outdir>\n"); return 1; }
    std::ifstream f(argv[1], std::ios::binary);
    if (!f) { std::fprintf(stderr, "open failed\n"); return 1; }
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (allzHeaderCheck(raw.data(), raw.size()) <= 0) { std::fprintf(stderr, "not ALLZ\n"); return 1; }
    auto dec = allzDecompress(raw.data(), raw.size());
    AreaPackData ap = parseAreaPack(parseDat(dec.data(), dec.size()));
    std::string out = argv[2];
    auto open = [&](const char* n) { return std::fopen((out + "/" + n).c_str(), "w"); };
    if (FILE* s = open("summary.txt")) {
        std::fprintf(s, "railStart=%d railCount=%zu okiRecords=%zu okiPtr=%zu okiModelTable=%zu leading=%u raw=%u wallModel=%zu hasScenery=%d\n",
                     ap.railStart, ap.railTable.entries.size(), ap.okiTable.entries.size(), ap.okiPtrTable.entries.size(),
                     ap.okiModelTable.entries.size(), ap.okiModelTable.leadingWord, ap.okiModelTable.rawSlotCount,
                     ap.wallModelTable.entries.size(), (int)ap.hasSceneryTables);
        std::fclose(s);
    }
    if (FILE* o = open("oki.tsv")) {
        std::fprintf(o, "idx\tflags\tx\ty\tz\trotY\tmodelIndexRaw\tslot\tterm\tdsc\tremap\n");
        const auto& remap = ap.okiModelTable.entries;
        for (size_t i = 0; i < ap.okiTable.entries.size(); ++i) {
            const auto& e = ap.okiTable.entries[i];
            const uint32_t slot = e.modelIndex & 0x7fffu;
            const int rm = (slot != 0x7fffu && slot < remap.size()) ? (int)remap[slot] : -9999;
            std::fprintf(o, "%zu\t0x%x\t%.4f\t%.4f\t%.4f\t%.5f\t0x%04x\t%u\t%d\t%u\t%d\n", i, e.flags, e.x, e.y, e.z, e.rotY,
                         e.modelIndex, slot, e.isTerminator() ? 1 : 0, (unsigned)(e.distanceScaleClass & 0x1fff), rm);
        }
        std::fclose(o);
    }
    if (FILE* o = open("ptr.tsv")) {
        std::fprintf(o, "slot\tstart\n");
        for (size_t i = 0; i < ap.okiPtrTable.entries.size(); ++i)
            std::fprintf(o, "%zu\t%u\n", i, ap.okiPtrTable.entries[i]);
        std::fclose(o);
    }
    if (FILE* o = open("rail.tsv")) {
        std::fprintf(o, "idx\tx\ty\tz\tcantQ8\ttypeFlags\n");
        for (size_t i = 0; i < ap.railTable.entries.size(); ++i) {
            const auto& r = ap.railTable.entries[i];
            std::fprintf(o, "%zu\t%.4f\t%.4f\t%.4f\t%d\t0x%04x\n", i, r.x, r.y, r.z, (int)r.cantDegQ8, r.railTypeAndFlags);
        }
        std::fclose(o);
    }
    if (FILE* o = open("route.tsv")) {
        std::fprintf(o, "idx\tstartX\tstartY\tstartZ\tendX\tendY\tendZ\trailStartIdx\trailEndIdx\tpointCount\ttagStart\ttagEnd\n");
        for (size_t i = 0; i < ap.routeTable.entries.size(); ++i) {
            const auto& r = ap.routeTable.entries[i];
            std::fprintf(o, "%zu\t%.3f\t%.3f\t%.3f\t%.3f\t%.3f\t%.3f\t%d\t%d\t%d\t%d\t%d\n", i, r.startX, r.startY, r.startZ,
                         r.endX, r.endY, r.endZ, r.railStartIdx, r.railEndIdx, (int)r.pointCount, r.railTagStartIdx, r.railTagEndIdx);
        }
        std::fclose(o);
    }
    if (FILE* o = open("okimodel.tsv")) {
        std::fprintf(o, "slot\tmodel\n");
        for (size_t i = 0; i < ap.okiModelTable.entries.size(); ++i)
            std::fprintf(o, "%zu\t%d\n", i, (int)ap.okiModelTable.entries[i]);
        std::fclose(o);
    }
    std::printf("ok: oki=%zu ptr=%zu rail=%zu okimodel=%zu\n", ap.okiTable.entries.size(), ap.okiPtrTable.entries.size(),
                ap.railTable.entries.size(), ap.okiModelTable.entries.size());
    return 0;
}
