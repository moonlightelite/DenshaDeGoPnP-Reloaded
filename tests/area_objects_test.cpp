// area_objects_test.cpp — route-area object decode (G3): the per-line
// .aar archives (Yam02_1 etc.) hold 51 paired object entries each — the
// buildings use the SAME 13-byte vertex + {voff,ioff} strip layout as the
// train cars (verified: 13 divides the spans, strips in-bounds). The test
// locks that generalization + the cook path the scene pass consumes.
#include <cstdio>
#include <fstream>
#include <vector>
#include <string>
#include <cstring>
#include <cstdlib>
#include <algorithm>
#include "assets/alar.h"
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
        std::ifstream probe(std::string(c) + "/Yam02_1.aar",
                            std::ios::binary);
        if (probe) return c;
    }
    return "";
}

int main() {
    const std::string dir = findDataDir();
    CHECK(!dir.empty(), "shipped Data/ is reachable");
    if (dir.empty()) return g_failures == 0 ? 0 : 1;

    std::ifstream f(dir + "/Yam02_1.aar", std::ios::binary);
    if (!f) {
        std::printf("SKIP: Yam02_1.aar not present\n");
        return g_failures == 0 ? 0 : 1;
    }
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)),
                             std::istreambuf_iterator<char>());
    std::vector<ArchiveEntry> entries;
    try {
        entries = loadAlar(raw.data(), raw.size());
    } catch (std::exception& e) {
        std::printf("FAIL: %s\n", e.what());
        return 1;
    }
    CHECK(entries.size() >= 90, "an area archive is the 51-object pair set");

    int objects = 0, verts = 0, cookedTris = 0;
    float hMin = 1e9f, hMax = -1e9f;
    bool anyDivBy13 = false, anyNotDiv = false;
    for (const auto& e : entries) {
        if (e.name.size() < 4 ||
            e.name.compare(e.name.size() - 4, 4, ".ams") != 0) continue;
        std::vector<uint8_t> payload;
        try {
            payload = extractAlarEntry(raw.data(), raw.size(), e);
        } catch (std::exception&) {
            continue;
        }
        if (payload.size() < 40 ||
            std::memcmp(payload.data(), "ALMS", 4) != 0) continue;
        AmsResource res;
        try {
            res = parseAmsResource(payload.data(), payload.size());
        } catch (std::exception&) {
            continue;
        }
        for (const auto& blk : res.blocks) {
            const AmsCarMesh m = decodeAmsV10CarMesh(blk.raw.data(),
                                                     blk.raw.size());
            if (m.vertexCount <= 0) continue;
            uint32_t t0 = 0, t1 = 0;
            std::memcpy(&t0, blk.raw.data() + 0x30, 4);
            std::memcpy(&t1, blk.raw.data() + 0x34, 4);
            const int span = static_cast<int>((t1 & 0xfffffu) -
                                              (t0 & 0xfffffu));
            if (span > 0 && span % 13 == 0) anyDivBy13 = true;
            else if (span > 0) anyNotDiv = true;
            ++objects;
            verts += m.vertexCount;
            auto [tris, hgt] = cookAmsCarTriangles(m, /*maxTris=*/400);
            cookedTris += static_cast<int>(tris.size() / 9);
            // The index stream is a triangle LIST (primitive marker 0 = GL_TRIANGLES): the cook walks it in
            // 3-aligned triples, so it emits exactly the valid triples (capped at maxTris), never the sliding-window
            // triangles a strip walk would add across the quad seams.
            {
                int valid = 0;
                for (int t = 0; t + 2 < m.indexCount; t += 3) {
                    const int a = m.strip[t], b = m.strip[t + 1], c = m.strip[t + 2];
                    if (a == b || b == c || c == a) continue;
                    if (a >= m.vertexCount || b >= m.vertexCount || c >= m.vertexCount) continue;
                    ++valid;
                }
                CHECK(static_cast<int>(tris.size() / 9) == std::min(valid, 400),
                      "cook emits exactly the valid 3-aligned list triangles");
            }
            hMin = std::min(hMin, hgt);
            hMax = std::max(hMax, hgt);
            CHECK(!tris.empty(), "cook yields local-space triangles");
        }
    }
    CHECK(objects >= 30, "most area objects decode with the car layout");
    CHECK(anyDivBy13, "13-byte spans confirmed on area geometry");
    CHECK(verts > 1000 && cookedTris > 500,
          "area geometry volume is real");
    CHECK(hMin >= 0.0f && hMax < 60.0f,
          "object heights are plausible (0..60 m)");

    std::printf("  area: %d objects, %d verts, %d cooked tris, h [%.1f..%.1f]\n",
                objects, verts, cookedTris, hMin, hMax);
    std::printf("\nRESULT: %s\n", g_failures == 0 ? "ALL PASS" : "FAILURES");
    return g_failures == 0 ? 0 : 1;
}
