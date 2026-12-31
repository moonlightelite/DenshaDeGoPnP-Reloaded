// rail_grade_probe - how much of the shipped track has a grade at all?
//
// CurveGradeRegist (0x1ba58c) takes the grade of a car from the RailTable y values 20 m ahead of and one car length behind the run
// position (grade = dy * 1000 / carLength). The e2e physics runs of the first kilometre of Yamanote 01 read grade = 0.000 on every
// frame; this tool answers whether that is the data (a flat track) or the sampling: for every areapacNN.dat of the given line directories
// it walks the RailTable (1.25 m between rails) and reports the y range and the steepest grade over 20 m (16 rails; the physics uses
// the car length instead, the same order of size), in kgf/t (per mille), plus the count of spans steeper than 0.5 per mille.
//
//   rail_grade_probe DATA_DIR/line1 [DATA_DIR/line2 ...]
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#include "assets/allz.h"
#include "assets/dat_loader.h"
#include "assets/map_data.h"
using namespace dgf;

static std::vector<uint8_t> readFile(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

int main(int argc, char** argv) {
    if (argc < 2) { std::printf("usage: rail_grade_probe LINE_DIR [LINE_DIR ...]\n"); return 1; }
    for (int a = 1; a < argc; ++a) {
        std::vector<std::string> packs;
        for (auto& e : std::filesystem::directory_iterator(argv[a])) {
            const std::string n = e.path().filename().string();
            if (n.rfind("areapac", 0) == 0 && e.path().extension() == ".dat") packs.push_back(e.path().string());
        }
        std::sort(packs.begin(), packs.end());
        std::printf("%s: %zu packs\n", argv[a], packs.size());
        double lineMax = 0.0;
        for (auto& p : packs) {
            auto raw = readFile(p);
            if (allzHeaderCheck(raw.data(), raw.size()) <= 0) continue;
            auto dec = allzDecompress(raw.data(), raw.size());
            AreaPackData ap = parseAreaPack(parseDat(dec.data(), dec.size()));
            const auto& rt = ap.railTable.entries;
            const int n = static_cast<int>(rt.size());
            if (n < 20) continue;
            float yMin = rt[0].y, yMax = rt[0].y;
            for (const auto& r : rt) { yMin = std::min(yMin, r.y); yMax = std::max(yMax, r.y); }
            double maxG20 = 0.0;
            int steep = 0;
            for (int i = 0; i + 16 < n; ++i) {
                const double g = std::fabs(static_cast<double>(rt[i + 16].y) - rt[i].y) * 1000.0 / 20.0;
                maxG20 = std::max(maxG20, g);
                if (g > 0.5) ++steep;
            }
            lineMax = std::max(lineMax, maxG20);
            std::printf("  %-14s rails %5d..%5d  y %9.3f .. %9.3f  max|grade over 20 m| %8.3f  spans>0.5: %d\n",
                        std::filesystem::path(p).filename().string().c_str(), ap.railStart, ap.railStart + n, static_cast<double>(yMin),
                        static_cast<double>(yMax), maxG20, steep);
        }
        std::printf("  line max grade (20 m): %.3f\n", lineMax);
    }
    return 0;
}
