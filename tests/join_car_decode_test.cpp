// join_car_decode_test.cpp — train-car mesh decode (G2): JoinModel.aar is
// the 446-entry train archive. Each ALMS block's tag pair at +0x30 is
// {0x0d0000<voff>, <ioff>} — vertex-buffer offset and u16 strip-index-table
// offset (NOT a byte count). Vertices are 13-byte records
// {i16 xyz (1/4096 m), u8×3 normal, u16×2 texel uv}; strip restarts as
// quads (k,k+1,k+2,k,k+2,k+3) so count-2 = triangles. Validated against
// the shipped archive (256 decodable blocks; 38,348 vertices).
#include <cstdio>
#include <fstream>
#include <vector>
#include <string>
#include <cstring>
#include <cstdlib>
#include <cmath>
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
        std::ifstream probe(std::string(c) + "/JoinModel.aar",
                            std::ios::binary);
        if (probe) return c;
    }
    return "";
}

static std::vector<uint8_t> loadFile(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return {};
    f.seekg(0, std::ios::end);
    const std::streamoff n = f.tellg();
    if (n < 0) return {};
    f.seekg(0, std::ios::beg);
    std::vector<uint8_t> buf(static_cast<size_t>(n));
    f.read(reinterpret_cast<char*>(buf.data()), n);
    return buf;
}

int main() {
    const std::string dir = findDataDir();
    CHECK(!dir.empty(), "shipped Data/ is reachable");
    if (dir.empty()) return g_failures == 0 ? 0 : 1;

    std::vector<uint8_t> raw = loadFile(dir + "/JoinModel.aar");
    if (raw.empty()) {
        std::printf("SKIP: JoinModel.aar not present\n");
        return g_failures == 0 ? 0 : 1;
    }
    std::vector<ArchiveEntry> entries;
    try {
        entries = loadAlar(raw.data(), raw.size());
    } catch (std::exception& e) {
        std::printf("FAIL: %s\n", e.what());
        return 1;
    }
    CHECK(entries.size() >= 200, "train archive is populated");

    int carBlocks = 0, verts = 0, tris = 0;
    long listTris = 0, listGood = 0;
    bool sawCbs02a = false;
    for (const auto& e : entries) {
        if (e.name.find("_0.ams") == std::string::npos &&
            e.name.find(".ams") != std::string::npos) { /* any ams */ }
        if (e.name.size() < 4 ||
            e.name.compare(e.name.size() - 4, 4, ".ams") != 0) continue;
        std::vector<uint8_t> payload;
        try {
            payload = extractAlarEntry(raw.data(), raw.size(), e);
        } catch (std::exception&) {
            continue;
        }
        if (payload.size() < 40 || std::memcmp(payload.data(), "ALMS", 4) != 0)
            continue;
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
            ++carBlocks;
            verts += m.vertexCount;
            tris += m.indexCount / 3;
            CHECK(m.indexCount >= 3 && m.strip.size() ==
                      static_cast<size_t>(m.indexCount),
                  "index table present with indices");
            // List semantics (the index stream is a GL_TRIANGLES list: block primitive marker +0x01 == 0, drawn as
            // floor(N / 3) triangles by ALVertexListImpShaderIndexGLES::Draw 0x38df00): walking it in 3-aligned
            // triples yields only valid triangles (the authored degenerate triples are the rare exception) and the
            // marker byte is 0.
            {
                CHECK(blk.raw[1] == 0, "primitive marker byte +0x01 is 0 (GL_TRIANGLES)");
                int good = 0;
                const int n = m.indexCount / 3;
                for (int t = 0; t + 2 < m.indexCount; t += 3) {
                    const int a = m.strip[t], b = m.strip[t + 1],
                              c = m.strip[t + 2];
                    if (a == b || b == c || c == a) continue;
                    if (a >= m.vertexCount || b >= m.vertexCount ||
                        c >= m.vertexCount) continue;
                    ++good;
                }
                listTris += n;
                listGood += good;
            }
            // Geometry bounds: car-sized extents (raw coords, /4096 m).
            CHECK(m.maxCoordRaw > 0 && m.maxCoordRaw < 32767,
                  "vertex coords within int16 range");
            if (e.name.find("cbs02a") != std::string::npos) {
                if (!sawCbs02a) {
                    CHECK(m.vertexCount == 60 && m.indexCount == 90,
                          "cbs02a lead car: 60 vertices, 90 list indices");
                    // The list starts 0,1,2,0,2,3 (first quad pair).
                    CHECK(m.strip[0] == 0 && m.strip[1] == 1 &&
                          m.strip[2] == 2 && m.strip[3] == 0 &&
                          m.strip[4] == 2 && m.strip[5] == 3,
                          "quads are listed as (k,k+1,k+2,k,k+2,k+3)");
                    const float x = m.xyz[0], y = m.xyz[1], z = m.xyz[2];
                    CHECK(std::fabs(x - 5.3f) < 0.05f &&
                          std::fabs(y - 0.246f) < 0.02f,
                          "vertex 0 lands on the known cross-section corner");
                    sawCbs02a = true;
                }
            }
        }
    }
    CHECK(sawCbs02a, "the cbs02a lead car decoded");
    CHECK(listTris > 0 && listGood * 100 >= listTris * 99,
          "the 3-aligned list walk yields >= 99% valid triangles over the archive");
    CHECK(carBlocks >= 100, "car layout generalizes across the archive");
    CHECK(verts > 5000 && tris > 5000,
          "mesh volumes are real (thousands of verts/triangles)");

    // The mesh's u16 texels are only useful when the matching shipped atlas
    // is decoded as well.  JoinTextureD0 is the daytime ETC1 variant used by
    // the renderer; keep this asset gate separate from the geometry census so
    // a missing texture can never make mesh decoding appear successful.
    const std::vector<uint8_t> texRaw = loadFile(dir + "/JoinTextureD0.aar");
    CHECK(!texRaw.empty(), "daytime train texture archive is reachable");
    if (!texRaw.empty()) {
        try {
            const auto texEntries = loadAlar(texRaw.data(), texRaw.size());
            CHECK(!texEntries.empty(), "train texture archive is populated");
            if (!texEntries.empty()) {
                const auto atx = extractAlarEntry(texRaw.data(), texRaw.size(),
                                                  texEntries[0]);
                const auto children = walkAltxChildren(atx.data(), atx.size());
                CHECK(!children.empty(), "train texture ALTX child is present");
                if (!children.empty()) {
                    AligEtc1Image tex;
                    const bool decoded = decodeAligEtc1Mip0(
                        atx.data(), atx.size(), children[0].aligOffset, tex);
                    CHECK(decoded && tex.width >= 1024 && tex.height >= 1024,
                          "train texture ETC1 atlas decodes at car scale");
                    if (decoded) {
                        bool varied = false;
                        for (size_t i = 3; i < tex.rgb8.size(); i += 3) {
                            if (tex.rgb8[i] != tex.rgb8[0] ||
                                tex.rgb8[i + 1] != tex.rgb8[1] ||
                                tex.rgb8[i + 2] != tex.rgb8[2]) {
                                varied = true;
                                break;
                            }
                        }
                        CHECK(varied, "train texture atlas contains image data");
                    }
                }
            }
        } catch (const std::exception& ex) {
            std::printf("[FAIL] train texture decode threw: %s\n", ex.what());
            ++g_failures;
        }
    }

    std::printf("  cars: %d blocks, %d verts, %d triangles\n",
                carBlocks, verts, tris);
    std::printf("\nRESULT: %s\n", g_failures == 0 ? "ALL PASS" : "FAILURES");
    return g_failures == 0 ? 0 : 1;
}
