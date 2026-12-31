// pdb_decode_test.cpp — PDB model-pass decode (G3): the areapacNN.dat
// area-pack model catalog (outer entry 1) holds 150 PDB records; each
// record's pass slots carry GS-style float-quad geometry. Verified layout:
//   record head {u32 boundType=0, f32 boundBallSize} + 3×(u32 off, u32 size)
//   vertex rows {f32 x, f32 y, f32 z, u32 quadFlag==0x00008000}; a flagged
//   row opens a quad spanning the next 4 rows; y is GS-down and gets
//   flipped to world-up. mod0 = utility box (±2.3 m), mod5 = building
//   shell (±6.03 x / ±10.05 z), all known catalog entries geo-bearing.
#include <cstdio>
#include <fstream>
#include <vector>
#include <string>
#include <cstring>
#include <cstdlib>
#include <algorithm>
#include <cmath>
#include "assets/texture_mesh.h"

using namespace dgf;

static int g_failures = 0;
#define CHECK(cond, msg)                                        \
    do {                                                        \
        if (!(cond)) {                                          \
            ++g_failures;                                       \
            std::printf("[FAIL] %s (%s:%d)\n", msg, __FILE__, __LINE__); \
        } else {                                                \
            std::printf("[PASS] %s\n", msg);                    \
        }                                                       \
    } while (0)

static std::string findDataDir() {
    if (const char* env = std::getenv("DGF_DATA_DIR")) return env;
    const char* cands[] = {"Data", "../dgtyp3zzzz.tar/Data",
                           "$HOME/code/dgtyp3zzzz.tar/Data"};
    for (const char* c : cands) {
        std::ifstream probe(std::string(c) + "/cddata/mapdata/yamanotea_d/areapac00.dat",
                            std::ios::binary);
        if (probe) return c;
    }
    return "";
}

static void modelBounds(const PdbCatalogModel& m, float& xLo, float& xHi,
                        float& yLo, float& yHi, float& zLo, float& zHi) {
    xLo = yLo = zLo = 1e9f;
    xHi = yHi = zHi = -1e9f;
    for (size_t v = 0; v + 2 < m.xyz.size(); v += 3) {
        xLo = std::min(xLo, m.xyz[v + 0]);
        xHi = std::max(xHi, m.xyz[v + 0]);
        yLo = std::min(yLo, m.xyz[v + 1]);
        yHi = std::max(yHi, m.xyz[v + 1]);
        zLo = std::min(zLo, m.xyz[v + 2]);
        zHi = std::max(zHi, m.xyz[v + 2]);
    }
}

int main() {
    const std::string dir = findDataDir();
    CHECK(!dir.empty(), "shipped Data/ is reachable (areapac00.dat)");
    if (dir.empty()) return g_failures == 0 ? 0 : 1;

    const std::string path = dir + "/cddata/mapdata/yamanotea_d/areapac00.dat";
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        std::printf("[FAIL] open %s\n", path.c_str());
        return 1;
    }
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)),
                             std::istreambuf_iterator<char>());
    std::vector<PdbCatalogModel> catalog;
    try {
        catalog = decodePdbModelCatalog(raw.data(), raw.size());
    } catch (std::exception& e) {
        std::printf("[FAIL] catalog decode threw: %s\n", e.what());
        return 1;
    }
    CHECK(catalog.size() >= 130, "catalog yields 130+ models with geometry");
    if (catalog.empty()) {
        std::printf("\nRESULT: FAILURES\n");
        return 1;
    }

    // Index 5 = the mod5 building: full quad list (shell + walls + roof,
    // 152 quads) with a tight ±6.03 x / ±10.05 z footprint and a real
    // ~7.6 m height sitting on the ground plane after the GS y-flip.
    float xLo, xHi, yLo, yHi, zLo, zHi;
    modelBounds(catalog[5], xLo, xHi, yLo, yHi, zLo, zHi);
    CHECK(xLo > -6.2f && xHi < 6.2f && zLo > -10.3f && zHi < 10.3f,
          "mod5 footprint matches the probed building shell (12 x 20 m)");
    CHECK(catalog[5].quadCount() >= 100,
          "mod5 building decodes a full quad set (>= 100)");
    CHECK(yLo >= -0.6f && yHi <= 8.5f && (yHi - yLo) > 7.0f,
          "mod5 is a ~7.6 m building on the ground plane (base near y=0)");

    // Index 0 = the utility box: every coordinate within ±3.02 m.
    modelBounds(catalog[0], xLo, xHi, yLo, yHi, zLo, zHi);
    CHECK(std::max({std::fabs(xLo), std::fabs(xHi), std::fabs(yLo),
                    std::fabs(yHi), std::fabs(zLo), std::fabs(zHi)}) < 3.2f,
          "mod0 utility box stays inside its ±3.02 m bound");

    // Aggregate: every quad index in range, no NaN, no in-quad duplicates,
    // generous geometry volume (the catalog is the whole scenery set).
    size_t quads = 0, badIdx = 0, badNaN = 0, badDup = 0;
    float maxAbs = 0.0f;
    for (const auto& m : catalog) {
        const size_t vcount = m.xyz.size() / 3;
        quads += m.quads.size() / 4;
        for (size_t i = 0; i < m.xyz.size(); ++i) {
            if (m.xyz[i] != m.xyz[i]) ++badNaN;
            maxAbs = std::max(maxAbs, std::fabs(m.xyz[i]));
        }
        for (size_t q = 0; q + 3 < m.quads.size() && q + 4 <= m.quads.size();
             q += 4) {
            uint32_t idx[4] = {m.quads[q + 0], m.quads[q + 1],
                               m.quads[q + 2], m.quads[q + 3]};
            for (int a = 0; a < 4; ++a)
                if (idx[a] >= vcount) ++badIdx;
            for (int a = 0; a < 4; ++a)
                for (int b = a + 1; b < 4; ++b)
                    if (idx[a] == idx[b]) ++badDup;
        }
    }
    CHECK(quads >= 500, "catalog geometry volume is real (hundreds of quads)");
    CHECK(badIdx == 0, "every quad index stays in vertex range");
    CHECK(badNaN == 0, "no NaN coordinates survive the decode");
    CHECK(badDup == 0, "no degenerate in-quad duplicates");
    CHECK(maxAbs < 400.0f, "all coordinates bounded (attr tiles rejected)");

    // Cook path: every quad becomes exactly two triangles.
    const PdbCatalogModel& m5 = catalog[5];
    std::vector<float> tris = cookPdbModelTriangles(m5, 0);
    CHECK(tris.size() == static_cast<size_t>(m5.quadCount()) * 18u,
          "cookPdbModelTriangles emits 2 tris per quad");

    // Deterministic: a second decode yields identical output.
    std::vector<PdbCatalogModel> again;
    try {
        again = decodePdbModelCatalog(raw.data(), raw.size());
    } catch (std::exception&) {
        again = {};
    }
    CHECK(again.size() == catalog.size() &&
              again.size() > 0 &&
              again[5].quads == catalog[5].quads &&
              again[5].xyz == catalog[5].xyz,
          "decode is deterministic across runs");

    std::printf("  pdb: %zu models, %zu quads (%zu tris), max |coord| %.1f m\n",
                catalog.size(), quads, quads * 2, maxAbs);
    std::printf("\nRESULT: %s\n", g_failures == 0 ? "ALL PASS" : "FAILURES");
    return g_failures == 0 ? 0 : 1;
}
