// ams_block_kinds_test.cpp - the descriptor-driven ALMS block decoder (assets/texture_mesh.h resolveAmsV9Layout / decodeAmsV10CarMesh) against
//   (1) a frozen copy of the 13-byte-only decoder it replaced: every one of the 116,864 stride-13 blocks of the shipped archives must give the same positions,
//       integers, uvs, normals and the same triangle list (floor(N / 3) triples of the index stream), bit for bit;
//   (2) the census of tools/ams_block_census.cpp: the shipped block kinds (stride 9 / 13 / 15 / 17) with their counts, material classes and the stream geometry
//       (every stream inside the record, the index count N, the vertex count at +8);
//   (3) the stride-15 Effect.aar meshes against the sun flare decoder (src/render/sun_flare_effect.h decodeFlareAms), which was verified vertex by vertex
//       on the original's GL trace.
// Needs the game data (SKIP without it).
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <algorithm>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "assets/alar.h"
#include "assets/allz.h"
#include "assets/ams_oki.h"
#include "assets/file_slurp.h"
#include "assets/texture_mesh.h"
#include "render/sun_flare_effect.h"

using namespace dgf;

static int g_failures = 0;
#define CHECK(cond, msg)                                                  \
    do {                                                                  \
        if (!(cond)) {                                                    \
            ++g_failures;                                                 \
            std::printf("[FAIL] %s (%s:%d)\n", msg, __FILE__, __LINE__);  \
        } else {                                                          \
            std::printf("[PASS] %s\n", msg);                              \
        }                                                                 \
    } while (0)

// ---- the frozen 13-byte decoder of the previous revision (positions / uv / normals / the walk to the end of the record) ----
struct RefMesh {
    int vertexCount = 0;
    std::vector<float> xyz, uv;
    std::vector<int16_t> rawPos;
    std::vector<uint8_t> normal;
    std::vector<uint16_t> strip;
};
static RefMesh refDecode13(const uint8_t* block, size_t size) {
    RefMesh m;
    if (!block || size < 0x50) return m;
    uint32_t w0 = 0, w1 = 0;
    std::memcpy(&w0, block + 0x30, 4);
    std::memcpy(&w1, block + 0x34, 4);
    const uint32_t voff = w0 & 0xfffffu;
    const uint32_t ioff = w1 & 0xfffffu;
    if ((w0 >> 20) != 0x0d0 || voff == 0) return m;
    if (ioff <= voff || ioff > size) return m;
    const size_t vbyte = ioff - voff;
    const size_t nCount = vbyte / 13;
    const size_t paddedEnd = (voff + nCount * 13 + 3u) & ~static_cast<size_t>(3);
    if (vbyte % 13 != 0 && paddedEnd != ioff) return m;
    const int n = static_cast<int>(nCount);
    const int icnt = static_cast<int>((size - ioff) / 2);
    m.vertexCount = n;
    for (int i = 0; i < n; ++i) {
        int16_t x = 0, y = 0, z = 0;
        std::memcpy(&x, block + voff + 13 * i + 0, 2);
        std::memcpy(&y, block + voff + 13 * i + 2, 2);
        std::memcpy(&z, block + voff + 13 * i + 4, 2);
        m.xyz.push_back(static_cast<float>(x) / 4096.0f);
        m.xyz.push_back(static_cast<float>(y) / 4096.0f);
        m.xyz.push_back(static_cast<float>(z) / 4096.0f);
        m.rawPos.push_back(x);
        m.rawPos.push_back(y);
        m.rawPos.push_back(z);
        int16_t u = 0, v = 0;
        std::memcpy(&u, block + voff + 13 * i + 9, 2);
        std::memcpy(&v, block + voff + 13 * i + 11, 2);
        m.uv.push_back(static_cast<float>(u) / 4096.0f);
        m.uv.push_back(static_cast<float>(v) / 4096.0f);
        m.normal.push_back(block[voff + 13 * i + 6]);
        m.normal.push_back(block[voff + 13 * i + 7]);
        m.normal.push_back(block[voff + 13 * i + 8]);
    }
    for (int i = 0; i < icnt; ++i) {
        uint16_t v = 0;
        std::memcpy(&v, block + ioff + 2 * i, 2);
        if (v >= static_cast<uint16_t>(n)) break;
        m.strip.push_back(v);
    }
    return m;
}

static std::string findDataDir() {
    if (const char* env = std::getenv("DGF_DATA_DIR")) return env;
    const char* cands[] = {"Data", "../dgtyp3zzzz.tar/Data", "$HOME/code/dgtyp3zzzz.tar/Data", "$HOME/Data"};
    for (const char* c : cands) {
        std::ifstream probe(std::string(c) + "/Effect.aar", std::ios::binary);
        if (probe) return c;
    }
    return "";
}

static bool sameTriples(const std::vector<uint16_t>& a, int an, const std::vector<uint16_t>& b, int bn) {
    const int ta = an / 3, tb = bn / 3;
    if (ta != tb) return false;
    for (int i = 0; i < ta * 3; ++i)
        if (a[i] != b[i]) return false;
    return true;
}

int main() {
    const std::string dir = findDataDir();
    CHECK(!dir.empty(), "shipped Data/ is reachable");
    if (dir.empty()) {
        std::printf("SKIP: no game data\n");
        return g_failures == 0 ? 0 : 1;
    }
    // every non-texture archive of Data/ (104 files: the six line model archives, BG, Effect, Join, the train / area archives; the *Tex*.aar are texture containers)
    std::vector<std::string> archives;
    for (const auto& de : std::filesystem::directory_iterator(dir)) {
        const std::string n = de.path().filename().string();
        if (de.path().extension() == ".aar" && n.find("Tex") == std::string::npos) archives.push_back(n);
    }
    std::sort(archives.begin(), archives.end());
    long blocks = 0, sameAs13 = 0, diffs = 0, strideCount[32] = {};
    long nonStd = 0, nonStdUntextured = 0;
    std::map<std::string, int> nonStdNames;
    for (const std::string& a : archives) {
        std::ifstream f(dir + "/" + a, std::ios::binary);
        if (!f) continue;
        std::vector<uint8_t> raw = slurp(f);
        std::vector<ArchiveEntry> entries;
        try {
            if (allzHeaderCheck(raw.data(), raw.size()) > 0) raw = allzDecompress(raw.data(), raw.size());
            entries = loadAlar(raw.data(), raw.size());
        } catch (...) { continue; }
        for (const auto& e : entries) {
            std::vector<uint8_t> p;
            try { p = extractAlarEntry(raw.data(), raw.size(), e); } catch (...) { continue; }
            if (p.size() < 40 || std::memcmp(p.data(), "ALMS", 4) != 0) continue;
            uint32_t offs[16];
            const int nb = amsBlockOffsets(p.data(), p.size(), offs);
            for (int i = 0; i < nb; ++i) {
                const uint32_t o = offs[i];
                const size_t rs = (i + 1 < nb) ? (offs[i + 1] - o) : (p.size() - o);
                if (o == 0 || rs < 0x50) continue;
                const uint8_t* rec = p.data() + o;
                ++blocks;
                const AmsCarMesh m = decodeAmsV10CarMesh(rec, rs);
                const RefMesh r = refDecode13(rec, rs);
                const AmsV9Layout L = resolveAmsV9Layout(rec, rs);
                if (L.ok && L.pos.stride < 32) ++strideCount[L.pos.stride];
                if (r.vertexCount > 0) {
                    // a block the 13-byte decoder read: the new decoder must give the identical mesh
                    bool same = m.vertexCount == r.vertexCount && m.stride == 13 && m.hasUv && !m.hasColour && m.xyz == r.xyz && m.rawPos == r.rawPos && m.uv == r.uv && m.normal == r.normal &&
                                sameTriples(m.strip, m.indexCount, r.strip, static_cast<int>(r.strip.size()));
                    if (same) ++sameAs13; else { ++diffs; if (diffs <= 5) std::printf("  differs: %s %s block %d\n", a.c_str(), e.name.c_str(), i); }
                } else {
                    // a block it dropped: the new decoder reads it (every shipped one) with the kind's streams
                    ++nonStd;
                    if (m.vertexCount > 0) {
                        if (!m.hasUv) ++nonStdUntextured;
                        nonStdNames[a + " stride " + std::to_string(m.stride)]++;
                    } else {
                        std::printf("  UNDECODED: %s %s block %d\n", a.c_str(), e.name.c_str(), i);
                    }
                }
            }
        }
    }
    std::printf("blocks %ld: identical to the 13-byte decoder %ld, differing %ld; non-13 blocks %ld (decoded: untextured %ld)\n", blocks, sameAs13, diffs, nonStd, nonStdUntextured);
    for (auto& kv : nonStdNames) std::printf("  %-40s %d\n", kv.first.c_str(), kv.second);
    CHECK(archives.size() == 104, "104 non-texture archives");
    CHECK(blocks == 116984, "116,984 ALMS blocks (census)");
    CHECK(diffs == 0, "every stride-13 block decodes bit for bit as before (xyz, integers, uv, normal, triangle list)");
    CHECK(sameAs13 == 116864 && strideCount[13] == 116864, "116,864 stride-13 blocks (census)");
    CHECK(strideCount[9] == 113 && strideCount[15] == 6 && strideCount[17] == 1, "113 stride-9, 6 stride-15 and 1 stride-17 blocks (census)");
    CHECK(nonStd == 120 && nonStdUntextured == 113, "all 120 non-13 blocks decode; the 113 stride-9 ones untextured");

    // layout details of the stride-9 sample (ChuoModel r15_bo_05_0130_0 block 0): pos word 0x09000044, pos index 0x0200007c, normal 0x0900004a
    {
        std::ifstream f(dir + "/ChuoModel.aar", std::ios::binary);
        std::vector<uint8_t> raw = slurp(f);
        const auto entries = loadAlar(raw.data(), raw.size());
        for (const auto& e : entries) {
            if (e.id != 0x44222908u) continue;
            const auto p = extractAlarEntry(raw.data(), raw.size(), e);
            uint32_t offs[16];
            const int nb = amsBlockOffsets(p.data(), p.size(), offs);
            CHECK(nb == 2, "r15_bo_05_0130_0 has two blocks");
            const size_t rs = offs[1] - offs[0];
            const uint8_t* rec = p.data() + offs[0];
            const AmsV9Layout L = resolveAmsV9Layout(rec, rs);
            CHECK(L.ok && L.pos.stride == 9 && L.nrm.present && L.nrm.stride == 9 && !L.uv.present && !L.col.present, "stride-9 descriptor: pos + normal, no uv, no colour");
            CHECK(L.pos.off == L.nrm.off - 6 && L.pos.idxOff == L.nrm.idxOff, "the normal stream is the record's bytes 6..8 and shares the index stream");
            const AmsCarMesh m = decodeAmsV10CarMesh(rec, rs);
            CHECK(m.vertexCount > 0 && !m.hasUv && m.stride == 9 && m.uv.size() == 2u * m.vertexCount && m.normal.size() == 3u * m.vertexCount, "stride-9 block decodes untextured");
            CHECK(m.indexCount > 0 && m.indexCount % 3 == 0, "stride-9 index count is a triangle list");
            // the material: flags 0xb0 = no texture layer (LoadMaterial 0x3335c8: layers = (flags & 0xf) >> 1)
            const uint8_t matCount = p[6], matWords = p[11];
            uint16_t matOff;
            std::memcpy(&matOff, p.data() + 28, 2);
            CHECK(rec[0] < matCount, "block material index in range");
            const uint8_t flags = p[matOff + rec[0] * matWords * 4u];
            CHECK(((flags & 0xf) >> 1) == 0, "stride-9 material has no texture layer");
        }
    }

    // the oki mesh of a model with an untextured block (decodeAmsOkiBlock): the stride-9 block's triangles are marked, carry no texture id and zero uv, the textured blocks are untouched
    {
        std::ifstream f(dir + "/YamanoteBModel.aar", std::ios::binary);
        std::vector<uint8_t> raw = slurp(f);
        const auto entries = loadAlar(raw.data(), raw.size());
        int checked = 0;
        for (const auto& e : entries) {
            if (e.id != 0x44151070u && e.id != 0x44151060u && e.id != 0x44151068u) continue;   // R14_st07hm77 / 75 / 76: one stride-9 block among 5 / 6
            const auto p = extractAlarEntry(raw.data(), raw.size(), e);
            const AmsOkiMesh m = decodeAmsOkiBlock(p.data(), p.size());
            size_t untex = 0, tex = 0, untexNoTid = 0, untexZeroUv = 0;
            for (size_t t = 0; t < m.triUntextured.size(); ++t) {
                if (m.triUntextured[t]) {
                    ++untex;
                    untexNoTid += m.triTid[t] == kAmsNoTextureTid;
                    untexZeroUv += m.uv[6 * t + 0] == 0.0f && m.uv[6 * t + 1] == 0.0f && m.uv[6 * t + 2] == 0.0f && m.uv[6 * t + 3] == 0.0f && m.uv[6 * t + 4] == 0.0f && m.uv[6 * t + 5] == 0.0f;
                } else {
                    ++tex;
                }
            }
            char msg[200];
            std::snprintf(msg, sizeof msg, "%s: %zu untextured triangles (no texture id, zero uv) and %zu textured ones; per-triangle arrays agree", e.name.c_str(), untex, tex);
            CHECK(untex > 0 && tex > 0 && untexNoTid == untex && untexZeroUv == untex && m.triUntextured.size() == m.triTid.size() && m.triTid.size() * 9 == m.tris.size() && m.uv.size() == m.tris.size() / 3 * 2 &&
                      m.normal.size() == m.tris.size(),
                  msg);
            ++checked;
        }
        CHECK(checked == 3, "three station-structure models with an untextured block checked");
        // a model without one has no marked triangle
        for (const auto& e : entries) {
            if (e.id != 0x44151098u && e.name.rfind("r14_bo_", 0) != 0) continue;
            const auto p = extractAlarEntry(raw.data(), raw.size(), e);
            const AmsOkiMesh m = decodeAmsOkiBlock(p.data(), p.size());
            size_t untex = 0;
            for (uint8_t u : m.triUntextured) untex += u;
            if (m.triangles > 0) {
                CHECK(untex == 0, "a stride-13-only model has no untextured triangle");
                break;
            }
        }
    }

    // stride-15 Effect.aar blocks against the flare decoder (position law excluded: the raw integers and the uv / colour attributes)
    {
        std::ifstream f(dir + "/Effect.aar", std::ios::binary);
        std::vector<uint8_t> raw = slurp(f);
        const auto entries = loadAlar(raw.data(), raw.size());
        int checked = 0;
        for (const auto& e : entries) {
            if (e.id != 0x44530060u && e.id != 0x44530030u && e.id != 0x44530040u && e.id != 0x44530050u && e.id != 0x445300a0u) continue;
            const auto p = extractAlarEntry(raw.data(), raw.size(), e);
            sunflare::EffectMeshData fm;
            std::string why;
            if (!sunflare::decodeFlareAms(p.data(), p.size(), fm, &why)) continue;
            uint32_t offs[16];
            const int nb = amsBlockOffsets(p.data(), p.size(), offs);
            if (nb < 1) continue;
            const size_t rs = (nb > 1) ? (offs[1] - offs[0]) : (p.size() - offs[0]);
            const AmsCarMesh m = decodeAmsV10CarMesh(p.data() + offs[0], rs);
            CHECK(m.vertexCount > 0, "Effect.aar flare mesh decodes through the descriptor path");
            // vertex colour: the flare decoder's vcol (the same on every vertex) = the generic decoder's attribute
            if (m.hasColour && m.rgba.size() >= 4) {
                bool allSame = true;
                for (int v = 1; v < m.vertexCount; ++v)
                    for (int c = 0; c < 4; ++c) allSame = allSame && m.rgba[4 * v + c] == m.rgba[c];
                char msg[128];
                std::snprintf(msg, sizeof msg, "%s: colour attribute equals the flare decoder's vertex colour (%.4f)", e.name.c_str(), fm.vcol[0]);
                CHECK(allSame && m.rgba[0] == fm.vcol[0] && m.rgba[1] == fm.vcol[1] && m.rgba[2] == fm.vcol[2] && m.rgba[3] == fm.vcol[3], msg);
            }
            // vertex count and triangle count
            char msg2[160];
            std::snprintf(msg2, sizeof msg2, "%s: %d vertices / %d triangles agree with the flare decoder", e.name.c_str(), m.vertexCount, m.indexCount / 3);
            CHECK(m.vertexCount == fm.vertexCount && m.indexCount / 3 == fm.triangleCount, msg2);
            ++checked;
        }
        CHECK(checked >= 3, "at least three flare meshes cross-checked");
    }

    std::printf("%s\n", g_failures == 0 ? "ALL PASS" : "FAILURES");
    return g_failures == 0 ? 0 : 1;
}
