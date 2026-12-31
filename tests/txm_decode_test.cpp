// txm_decode_test.cpp — TXM texture decode (G4): real .txm files are
// ALLZ-compressed payloads of the 16-byte DGF_TXM_Header + CLUT + image
// block. Decodes the shipped menu backgrounds to RGBA8 and asserts
// structural invariants; also unit-drives the uncompressed path with a
// hand-built 4bpp-indexed texture.
#include <cstdio>
#include <fstream>
#include <vector>
#include <string>
#include <cstring>
#include <cstdlib>
#include <algorithm>
#include "assets/alar.h"
#include "assets/texture_mesh.h"
#include "assets/train_model.h"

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

    // ── Uncompressed hand-built T4 texture (2×2, 16-entry CLUT) ──
    {
        // Header: 4bpp indexed image, 2×2, 4×2 CLUT = 8 entries (16-bit).
        TxmHeader h{};
        h.imageMemoryFormat = 0x14;
        h.imageWidth = 2;
        h.imageHeight = 2;
        h.clutMemoryFormat = 0x14;
        h.clutWidth = 8;
        h.clutHeight = 1;
        const uint32_t total = txmDataSize(h);
        std::vector<uint8_t> buf(total, 0);
        std::memcpy(buf.data() + 0, &h.imageMemoryFormat, 1);
        std::memcpy(buf.data() + 1, &h.textureFormat, 1);
        std::memcpy(buf.data() + 2, &h.imageWidth, 2);
        std::memcpy(buf.data() + 4, &h.imageHeight, 2);
        std::memcpy(buf.data() + 6, &h.imageRuntimeBits, 2);
        std::memcpy(buf.data() + 8, &h.clutMemoryFormat, 1);
        std::memcpy(buf.data() + 10, &h.clutWidth, 2);
        std::memcpy(buf.data() + 12, &h.clutHeight, 2);
        // CLUT: entry 0 = opaque red, entry 3 = opaque blue.
        const uint16_t red = 0x8000u | (0x1F);          // A=1 R=31
        const uint16_t blue = 0x8000u | (0x1Fu << 10);  // A=1 B=31
        std::memcpy(buf.data() + 16 + 0, &red, 2);
        std::memcpy(buf.data() + 16 + 3 * 2, &blue, 2);
        // Image: 2×2 = 2 bytes (low nibble = pixel x0).
        buf[16 + 16] = 0x3;         // px0 = 3 (blue)      px1 = 0 (red)
        buf[16 + 17] = 0x30;        // px2 = 0 (red)       px3 = 3 (blue)

        auto [w, hgt, rgba] = decodeTxmToRgba(buf.data(), buf.size());
        CHECK(w == 2 && hgt == 2 && rgba.size() == 16,
              "hand-built T4 decodes to 2×2 RGBA");
        CHECK(rgba[0] < 40 && rgba[2] > 200 && rgba[3] == 0xFF,
              "px0 (low nibble) is opaque blue (entry 3)");
        CHECK(rgba[4] > 200 && rgba[5] < 40 && rgba[7] == 0xFF,
              "px1 (high nibble) is opaque red (entry 0)");
        CHECK(rgba[11] == 0xFF, "last pixel opaque");
    }

    // ── Real shipped menu backgrounds (ALLZ-wrapped) ──
    const char* files[] = {
        "cddata/menu/bg/menu_bg0.txm",
        "cddata/menu/bg/title_bg000.txm",
        "cddata/menu/bg/taitologo.txm",
    };
    int decoded = 0;
    for (const char* rel : files) {
        std::vector<uint8_t> raw = loadFile(dir + "/" + rel);
        if (raw.empty()) {
            std::printf("[INFO] %s not present, skipping\n", rel);
            continue;
        }
        std::string where = "real " + std::string(rel) + " decodes";
        try {
            auto [w, hgt, rgba] = decodeTxmToRgba(raw.data(), raw.size());
            CHECK(w > 0 && hgt > 0 && rgba.size() ==
                      static_cast<size_t>(w) * hgt * 4, where.c_str());
            ++decoded;
            // Not a blank texture: at least one non-zero channel.
            uint64_t lit = 0;
            for (size_t i = 0; i < rgba.size() && lit == 0; i += 4) {
                if (rgba[i] | rgba[i + 1] | rgba[i + 2] | rgba[i + 3]) ++lit;
            }
            CHECK(lit > 0, std::string(rel + std::string(" has pixel data")).c_str());
        } catch (const std::exception& e) {
            std::printf("[FAIL] %s threw: %s\n", rel, e.what());
            ++g_failures;
        }
    }
    CHECK(decoded >= 1, "at least one shipped TXM decodes");

    // The train/PDB texture directory is a DAT array of TXM_HEAD records,
    // rather than one standalone .txm image. This is the directory walked by
    // the original mapPdbTexture path.
    {
        const std::vector<uint8_t> raw =
            loadFile(dir + "/cddata/3d/car_txm.dat");
        if (raw.empty()) {
            std::printf("[INFO] car_txm.dat not present, skipping\n");
        } else {
            TxmDirectory directory;
            CHECK(decodeTxmDirectory(raw.data(), raw.size(), directory) &&
                      directory.entries.size() == 79,
                  "car TXM directory preserves all 79 original entries");
            if (directory.valid() && !directory.entries.empty()) {
                CHECK(directory.headers.front().imageMemoryFormat == 0x14 &&
                          directory.headers.front().imageWidth == 32 &&
                          directory.headers.front().imageHeight == 16,
                      "car TXM directory preserves the first T4 image header");
                const auto* firstEntry = txmDirectoryEntry(directory, 0);
                if (firstEntry != nullptr) {
                    try {
                        auto [w, hgt, rgba] =
                            decodeTxmToRgba(firstEntry->data(), firstEntry->size());
                        CHECK(w == 32 && hgt == 16 && rgba.size() == 32u * 16u * 4u,
                              "car TXM directory entry 0 decodes to RGBA");
                    } catch (const std::exception& e) {
                        std::printf("[FAIL] car TXM directory entry 0 threw: %s\n",
                                    e.what());
                        ++g_failures;
                    }
                }
                CHECK(txmDirectoryEntry(directory, 78) != nullptr &&
                          txmDirectoryEntry(directory, 79) == nullptr,
                      "car TXM binding indices are bounds-checked");

                TrainModelArchive yam15;
                const std::string trainPath = dir + "/cddata/trm/yam15_1.dat";
                if (loadTrainModelArchive(trainPath, yam15)) {
                    TrainModelCarGeometry car;
                    CHECK(decodeTrainModelCar(yam15, 5, car, 4096),
                          "Yam15 train pass resolves alongside the car TXM directory");
                    bool bindingsInRange = true;
                    size_t bindingCount = 0;
                    for (const auto& pass : car.passes) {
                        for (const auto& binding : pass.textureBindings) {
                            bindingsInRange &=
                                binding.textureIndex < directory.entries.size();
                            ++bindingCount;
                        }
                    }
                    CHECK(bindingCount == 19 && bindingsInRange,
                          "Yam15 TDB bindings resolve to shipped car TXM indices");
                } else {
                    std::printf("[INFO] Yam15 train archive not present, skipping binding cross-check\n");
                }
            }
        }
    }

    std::printf("\nRESULT: %s\n", g_failures == 0 ? "ALL PASS" : "FAILURES");
    return g_failures == 0 ? 0 : 1;
}
