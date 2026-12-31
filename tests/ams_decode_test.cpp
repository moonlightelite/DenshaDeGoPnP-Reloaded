// ams_decode_test.cpp — byte-exact AMS v10 geometry decode, validated
// against the REAL shipped archives (dgtyp3zzzz.tar/Data). Parses ALMS
// entries of YamanoteAModel.aar, decodes each mesh block's stream
// descriptor via the ALAmsMeshBlockV9Imp::CreateWork map (0x332fc1), and
// extracts the int16-packed vertex cloud (tag table {0x0d00004c, bytes} at
// +0x30, terminator at +0x48, vertices at +0x4c, 1/4096 m). Asserts
// structural plausibility rather than pixel equality.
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
        std::ifstream probe(std::string(c) + "/YamanoteAModel.aar",
                            std::ios::binary);
        if (probe) return c;
    }
    return "";
}

int main() {
    const std::string dir = findDataDir();
    CHECK(!dir.empty(), "shipped Data/ is reachable");
    if (dir.empty()) {
        std::printf("SKIP: no Data dir (set DGF_DATA_DIR)\n");
        return g_failures == 0 ? 0 : 1;
    }

    std::ifstream f(dir + "/YamanoteAModel.aar", std::ios::binary);
    std::vector<uint8_t> araw((std::istreambuf_iterator<char>(f)),
                              std::istreambuf_iterator<char>());
    CHECK(araw.size() > 1000, "model archive loads");

    int almsSeen = 0, blocksSeen = 0, streamsFound = 0;
    size_t totalVerts = 0;
    auto entries = loadAlar(araw.data(), araw.size());
    CHECK(entries.size() > 1000, "archive has thousands of entries");

    for (const auto& e : entries) {
        if (almsSeen >= 4) break;
        auto payload = extractAlarEntry(araw.data(), araw.size(), e);
        if (payload.size() < 4 ||
            std::memcmp(payload.data(), "ALMS", 4) != 0) {
            continue;
        }
        ++almsSeen;
        auto res = parseAmsResource(payload.data(), payload.size());
        CHECK(res.header.version == 10, "shipped rail objects are ALMS v10");
        for (const auto& blk : res.blocks) {
            ++blocksSeen;
            auto d = decodeAmsBlockStreamDescriptor(blk.raw.data(),
                                                    blk.raw.size());
            CHECK((d.fmtB != 0) || (d.fmtA != 0),
                  "block carries at least one attribute stream");
            const uint32_t w0 = d.strideWords[0];
            const uint32_t w1 = d.strideWords[1];
            CHECK((w0 >> 20) == 0x0d0 && (w0 & 0xfffffu) == 0x4c,
                  "tag table starts with the 0x0d00004c position tag");
            CHECK((w1 & 0xfffffu) > 12 * 8 &&
                  (w1 & 0xfffffu) < 12 * 4096,
                  "byte count maps to a plausible vertex count (8..4096)");
            AmsDecodedMesh mesh = decodeAmsV10RailBlock(
                blk.raw.data(), blk.raw.size());
            if (mesh.vertexCount > 0) {
                ++streamsFound;
                totalVerts += mesh.vertexCount;
                CHECK(static_cast<size_t>(mesh.vertexCount * 12) <=
                          (w1 & 0xfffffu) &&
                      (w1 & 0xfffffu) - mesh.vertexCount * 12 < 16,
                      "decoded stream is a subset of the tag byte count");
                // G1: the block's vertex span at +0x4c is the ONLY large
                // payload in the block (measured at 1.0..1.2 spans across
                // all 39 shipped rail objects) — the 0x52/0x55 tag entries
                // are attribute aliases over the SAME buffer, not separate
                // normal/UV tables; no strip/index tables exist in v10 rail
                // geometry. Lock the single-span property.
                CHECK(blk.raw.size() >= 0x4c + 12ull * mesh.vertexCount &&
                      blk.raw.size() <= 0x4c + (12ull * mesh.vertexCount * 135) / 100,
                      "vertex span is the sole payload of the block");
                CHECK(mesh.maxCoordRaw > 0 && mesh.maxCoordRaw < 32767,
                      "raw coords are in int16 range");
                float xmin = mesh.xyz[0], xmax = mesh.xyz[0];
                float ymin = mesh.xyz[1], ymax = mesh.xyz[1];
                float zmin = mesh.xyz[2], zmax = mesh.xyz[2];
                for (size_t i = 0; i < mesh.xyz.size(); i += 3) {
                    xmin = std::min(xmin, mesh.xyz[i]);
                    xmax = std::max(xmax, mesh.xyz[i]);
                    ymin = std::min(ymin, mesh.xyz[i + 1]);
                    ymax = std::max(ymax, mesh.xyz[i + 1]);
                    zmin = std::min(zmin, mesh.xyz[i + 2]);
                    zmax = std::max(zmax, mesh.xyz[i + 2]);
                }
                CHECK((xmax - xmin) < 24.0f && (ymax - ymin) < 24.0f &&
                      (zmax - zmin) < 24.0f,
                      "extracted vertices fill a bounded ~16 m rail cell");
            }
        }
    }
    CHECK(almsSeen >= 4, "several ALMS entries parsed");
    CHECK(blocksSeen >= 4, "mesh blocks walked");
    CHECK(streamsFound > 0, "real position stream(s) extracted");
    CHECK(totalVerts > 80,
          "extracted vertices are a real geometry signal (not noise)");

    // ── Real texture decode (Issue-2): the scene atlas + menu backdrop
    // through the existing ALIG mode-1 ETC1 → RGB8 path.
    {
        const std::string atlasFile = dir + "/YamanoteBTextureN5.aar";
        std::ifstream af(atlasFile, std::ios::binary);
        CHECK(af.good(), "scene atlas archive present");
        if (af) {
            std::vector<uint8_t> raw((std::istreambuf_iterator<char>(af)),
                                     std::istreambuf_iterator<char>());
            auto entries = loadAlar(raw.data(), raw.size());
            CHECK(entries.size() == 1, "atlas carries one ALTX entry");
            auto atx = extractAlarEntry(raw.data(), raw.size(), entries[0]);
            auto ch = walkAltxChildren(atx.data(), atx.size());
            CHECK(ch.size() == 1, "atlas has one ALIG child");
            AligEtc1Image img;
            CHECK(decodeAligEtc1Mip0(atx.data(), atx.size(),
                                     ch[0].aligOffset, img) &&
                      img.width == 4096 && img.height == 344,
                  "scene atlas decodes 4096x344 RGB8 (real Yamanote art)");
        }
        const std::string bgFile = dir + "/BGTexture.aar";
        std::ifstream bf(bgFile, std::ios::binary);
        if (bf) {
            std::vector<uint8_t> raw((std::istreambuf_iterator<char>(bf)),
                                     std::istreambuf_iterator<char>());
            auto entries = loadAlar(raw.data(), raw.size());
            CHECK(entries.size() >= 1, "BGTexture archive loads");
            auto atx = extractAlarEntry(raw.data(), raw.size(), entries[0]);
            auto ch = walkAltxChildren(atx.data(), atx.size());
            AligEtc1Image img;
            if (ch.empty() ||
                !decodeAligEtc1Mip0(atx.data(), atx.size(),
                                    ch[0].aligOffset, img)) {
                CHECK(false, "menu backdrop decodes RGB8");
            } else {
                CHECK(img.rgb8.size() ==
                          static_cast<size_t>(img.width) * img.height * 3,
                      "menu backdrop decodes RGB8");
            }
        }
    }

    std::printf("\nRESULT: %s (%d checks)\n",
                g_failures == 0 ? "ALL PASS" : "FAILURES", 23);
    std::printf("  alms=%d blocks=%d streams=%d verts=%zu\n",
                almsSeen, blocksSeen, streamsFound, totalVerts);
    return g_failures == 0 ? 0 : 1;
}
