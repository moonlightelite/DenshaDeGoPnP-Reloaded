// pack_content_band_probe.cpp — the measurement behind the 2026-08-13d
// area-pack selection rule.
//
// Two questions, both answered from the shipped corpus only:
//
//  1. Over which rails does a pack's AUTHORED content actually sit? Each
//     placement is matched to its nearest rail of the pack's own RailTable
//     (which is in GLOBAL world coordinates — verified here: the same global
//     rail resolves to the identical xz in every pack that spans it), giving
//     the pack's content band. Result: the band is the MIDDLE of the window,
//     starting ~470 rails after railStart and ending ~500 before its end,
//     with the content centroid within ~170 rails of the window centre on
//     every pack of every line. That is why the selector picks the containing
//     window whose CENTRE is nearest (dgf::selectAreaPackWindow) and why
//     "the newest window that has begun" was one step too far ahead.
//
//  2. How much content is near the CAMERA at a given global rail, per pack?
//     This is the discriminator the 2026-08-12f in-frustum count was too
//     coarse to see: a content band 250 m ahead still fills a forward-looking
//     frustum but leaves the near field empty.
//
// Build:
//   g++ -std=c++17 -O2 -Isrc -o /tmp/pack_content_band_probe \
//       tools/pack_content_band_probe.cpp
// Use:
//   pack_content_band_probe bands  <areapacNN.dat>...
//   pack_content_band_probe near <rail> <areapacNN.dat>...
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "assets/allz.h"
#include "assets/dat_loader.h"
#include "assets/map_data.h"

using namespace dgf;

static AreaPackData loadPack(const char* path) {
    std::ifstream f(path, std::ios::binary);
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)),
                             std::istreambuf_iterator<char>());
    if (raw.empty() || allzHeaderCheck(raw.data(), raw.size()) <= 0) {
        return AreaPackData{};
    }
    auto dec = allzDecompress(raw.data(), raw.size());
    return parseAreaPack(parseDat(dec.data(), dec.size()));
}

int main(int argc, char** argv) {
    if (argc < 3) {
        std::printf("usage: %s bands <pack.dat>...\n"
                    "       %s near <rail> <pack.dat>...\n",
                    argv[0], argv[0]);
        return 2;
    }
    const bool bands = std::strcmp(argv[1], "bands") == 0;
    int first = 2;
    int32_t rail = 0;
    if (!bands) {
        rail = static_cast<int32_t>(std::atoi(argv[2]));
        first = 3;
    }

    for (int i = first; i < argc; ++i) {
        AreaPackData ap = loadPack(argv[i]);
        if (ap.railTable.count == 0) {
            std::printf("%s: not an area pack\n", argv[i]);
            continue;
        }
        const int32_t start = ap.railStart;
        const int32_t end = start + static_cast<int32_t>(ap.railTable.count);
        auto places = resolveOkiPlacements(ap, 1 << 30);

        if (bands) {
            int32_t lo = end, hi = start;
            double sum = 0.0;
            long n = 0;
            for (const auto& p : places) {
                int best = -1;
                float bd = 1.0e30f;
                // Stride 4 rails (5 m): the band edges are hundreds of rails
                // wide, so this costs nothing in accuracy.
                for (size_t r = 0; r < ap.railTable.entries.size(); r += 4) {
                    const float d = std::hypot(p.x - ap.railTable.entries[r].x,
                                               p.z - ap.railTable.entries[r].z);
                    if (d < bd) { bd = d; best = static_cast<int>(r); }
                }
                if (best < 0 || bd >= 300.0f) continue;   // off-corridor
                const int32_t g = start + best;
                if (g < lo) lo = g;
                if (g > hi) hi = g;
                sum += g;
                ++n;
            }
            std::printf("%s window %d..%d (centre %d) oki=%zu  content rails "
                        "%d..%d (mean %.0f, matched %ld)\n",
                        argv[i], start, end, (start + end) / 2, places.size(),
                        lo, hi, n ? sum / n : 0.0, n);
        } else {
            const int local = rail - start;
            if (local < 0 || local >= static_cast<int>(ap.railTable.count)) {
                std::printf("%s window %d..%d: rail %d not inside\n", argv[i],
                            start, end, rail);
                continue;
            }
            const float cx = ap.railTable.entries[local].x;
            const float cz = ap.railTable.entries[local].z;
            int n50 = 0, n100 = 0, n200 = 0, n400 = 0;
            for (const auto& p : places) {
                const float d = std::hypot(p.x - cx, p.z - cz);
                if (d < 50.0f) ++n50;
                if (d < 100.0f) ++n100;
                if (d < 200.0f) ++n200;
                if (d < 400.0f) ++n400;
            }
            std::printf("%s window %d..%d rail %d -> (%.1f, %.1f) oki=%zu  "
                        "near 50m=%d 100m=%d 200m=%d 400m=%d\n",
                        argv[i], start, end, rail, cx, cz, places.size(),
                        n50, n100, n200, n400);
        }
    }
    return 0;
}
