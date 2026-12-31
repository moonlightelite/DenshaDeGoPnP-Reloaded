// rail_spans.cpp - the sight run the port selects for a position, and the neighbouring runs: cursor (nearest RailTable slot of BaseVector), SightPtrTable slot, and every bit-14-clear span
// (record range) of the runs of slot - D .. slot + D, with the chain of runs the sub-rail emitter would start from each span start.
// usage: rail_spans DATADIR MAPDIR PACKFILE BVX BVY BVZ [D=2] [pass0=1] [RECS=lo:hi]      (g++ -std=c++17 -I src, run on the lane against Data/)
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include "../../src/assets/alar.h"
#include "../../src/assets/allz.h"
#include "../../src/assets/map_data.h"
#include "../../src/assets/rail_select.h"

using namespace dgf;

static std::vector<uint8_t> readFile(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

int main(int argc, char** argv) {
    if (argc < 7) return 2;
    const std::string dir = argv[1], md = argv[2], pack = argv[3];
    const float bv[3] = {static_cast<float>(atof(argv[4])), static_cast<float>(atof(argv[5])), static_cast<float>(atof(argv[6]))};
    const int D = argc > 7 ? atoi(argv[7]) : 2;
    const bool pass0 = argc > 8 ? atoi(argv[8]) != 0 : true;
    std::vector<uint8_t> praw = readFile(dir + "/cddata/mapdata/" + md + "/" + pack);
    uint32_t magic = 0;
    std::memcpy(&magic, praw.data(), 4);
    std::vector<uint8_t> pdec = magic == kAllzMagic ? allzDecompress(praw.data(), praw.size()) : praw;
    DatContainer pc = parseDat(pdec.data(), pdec.size());
    AreaPackData ap = parseAreaPack(pc);
    const int railMax = static_cast<int>(ap.railTable.entries.size());
    const int cursor = railCursorNearest(ap, bv);
    std::printf("pack %s/%s railStart %d rails %d sub %zu cursor %d (global %d) pass0 %d\n", md.c_str(), pack.c_str(), static_cast<int>(ap.railStart), railMax, ap.subRailTable.entries.size(), cursor,
                cursor + static_cast<int>(ap.railStart), pass0 ? 1 : 0);
    // the nearest few records
    for (int k = -3; k <= 3; ++k) {
        const int i = cursor + k;
        if (i < 0 || i >= railMax) continue;
        const auto& r = ap.railTable.entries[static_cast<size_t>(i)];
        const float dx = r.x - bv[0], dy = r.y - bv[1], dz = r.z - bv[2];
        std::printf("  rail %d  d=%.4f  type %d flags %04x\n", i, std::sqrt(dx * dx + dy * dy + dz * dz), r.railTypeAndFlags & 0x3ff, r.railTypeAndFlags);
    }
    const int slot0 = sightSlotForCursor(cursor, pass0);
    std::printf("slot %d\n", slot0);
    const SightTable& sight = pass0 ? ap.sightTable : ap.sightTable2;
    const SightTableIndexTable& ptrs = pass0 ? ap.sightPtrTable : ap.sightPtrTable2;
    for (int d = -D; d <= D; ++d) {
        const int slot = slot0 + d;
        if (slot < 0 || slot >= static_cast<int>(ptrs.entries.size())) continue;
        const int32_t start = ptrs.entries[static_cast<size_t>(slot)].sightSpanStartIndex;
        std::printf("== slot %d (%+d) run starts at sight entry %d\n", slot, d, start);
        if (start < 0 || static_cast<size_t>(start) >= sight.entries.size()) continue;
        int n = 0;
        for (size_t i = static_cast<size_t>(start); i < sight.entries.size(); ++i) {
            const SightTableEntry& e = sight.entries[i];
            if (!e.isWall() && e.railTagCount > 0)
                std::printf("   sub span entry %zu: records [%d, %d) count %d (global %d..)\n", i, static_cast<int>(e.railTagOffsetUnits), static_cast<int>(e.railTagOffsetUnits) + static_cast<int>(e.railTagCount),
                            static_cast<int>(e.railTagCount), static_cast<int>(e.railTagOffsetUnits) + static_cast<int>(ap.railStart));
            ++n;
            if ((e.flags & 0x8000u) != 0) break;
        }
        std::printf("   (%d entries)\n", n);
    }
    if (argc > 9) {
        int lo = 0, hi = 0;
        std::sscanf(argv[9], "%d:%d", &lo, &hi);
        std::vector<RailTableEntry> all = ap.railTable.entries;
        for (const auto& e : ap.subRailTable.entries) {
            RailTableEntry r;
            std::memcpy(&r, &e, sizeof(r));
            all.push_back(r);
        }
        for (int i = lo; i < hi && i < static_cast<int>(all.size()); ++i)
            std::printf("rec %d %.6f %.6f %.6f %04x\n", i, all[static_cast<size_t>(i)].x, all[static_cast<size_t>(i)].y, all[static_cast<size_t>(i)].z, all[static_cast<size_t>(i)].railTypeAndFlags);
    }
    return 0;
}
