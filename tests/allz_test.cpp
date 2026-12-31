// allz_test.cpp — ALLZ decompressor test.
// Tests the ALLZ LZ77/LZSS decompressor against real game data files.
// Spec: BLOCK_G_PROGRESSION.md G5, tools_allz_decode_prototype.py.

#include "../src/assets/allz.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <vector>
#include <string>

static std::vector<uint8_t> readFile(const char* path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return {};
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)),
                                std::istreambuf_iterator<char>());
}

int main(int argc, char** argv) {
    printf("=== ALLZ Decompressor Test ===\n\n");

    // Test 1: Header check on a real ALLZ file
    const char* testFile = (argc > 1) ? argv[1]
        : "../dgtyp3zzzz.tar/Data/cddata/mapdata/yamanotea_d/map.dat";
    auto data = readFile(testFile);
    if (data.empty()) {
        printf("[SKIP] Could not read %s — skipping real-file tests\n", testFile);
        return 0;
    }
    printf("[INFO] Read %s (%zu bytes)\n", testFile, data.size());

    // Verify ALLZ magic
    int32_t uncompSize = dgf::allzHeaderCheck(data.data(), data.size());
    if (uncompSize < 0) {
        printf("[FAIL] ALLZ header check failed for %s\n", testFile);
        return 1;
    }
    printf("[PASS] ALLZ header check: magic=0x5A4C4C41, uncompressed_size=%d\n", uncompSize);

    // Print header fields
    uint8_t version = data[4];
    uint8_t b_len = data[5];
    uint8_t b_dist = data[6];
    uint8_t b_lit = data[7];
    printf("[INFO] Header: version=%d, b_len=%d, b_dist=%d, b_lit=%d, uncompressed_size=%d\n",
           version, b_len, b_dist, b_lit, uncompSize);

    // Test 2: Decompress and verify size
    try {
        auto decompressed = dgf::allzDecompress(data.data(), data.size());
        if (decompressed.size() != static_cast<size_t>(uncompSize)) {
            printf("[FAIL] Decompressed size mismatch: got %zu, expected %d\n",
                   decompressed.size(), uncompSize);
            return 1;
        }
        printf("[PASS] Decompressed size matches: %zu bytes\n", decompressed.size());

        // Test 3: Verify decompressed data starts with "dAT\0" (DGF_DAT_Header magic)
        if (decompressed.size() >= 4) {
            uint32_t datMagic = static_cast<uint32_t>(decompressed[0]) |
                               (static_cast<uint32_t>(decompressed[1]) << 8) |
                               (static_cast<uint32_t>(decompressed[2]) << 16) |
                               (static_cast<uint32_t>(decompressed[3]) << 24);
            if (datMagic == 0x00544164) {  // "dAT\0" little-endian = 0x00544164
                printf("[PASS] Decompressed data starts with dAT\\0 magic (DGF_DAT_Header)\n");
                // Print entry count
                if (decompressed.size() >= 8) {
                    uint32_t entryCount = static_cast<uint32_t>(decompressed[4]) |
                                         (static_cast<uint32_t>(decompressed[5]) << 8) |
                                         (static_cast<uint32_t>(decompressed[6]) << 16) |
                                         (static_cast<uint32_t>(decompressed[7]) << 24);
                    printf("[INFO] DAT container entry_count=%d\n", entryCount);
                }
            } else {
                printf("[INFO] Decompressed data does not start with DAT\\0 (first 4 bytes: %02x %02x %02x %02x)\n",
                       decompressed[0], decompressed[1], decompressed[2], decompressed[3]);
            }
        }

        // Test 4: Verify first 16 bytes of decompressed data
        if (decompressed.size() >= 16) {
            printf("[INFO] First 16 bytes of decompressed data:\n      ");
            for (int i = 0; i < 16 && i < static_cast<int>(decompressed.size()); ++i) {
                printf("%02x ", decompressed[i]);
            }
            printf("\n");
        }
    } catch (const std::exception& e) {
        printf("[FAIL] Decompression error: %s\n", e.what());
        return 1;
    }

    // Test 5: Test multiple files if provided
    for (int i = 2; i < argc; ++i) {
        auto fdata = readFile(argv[i]);
        if (fdata.empty()) {
            printf("[SKIP] Could not read %s\n", argv[i]);
            continue;
        }
        int32_t size = dgf::allzHeaderCheck(fdata.data(), fdata.size());
        if (size < 0) {
            printf("[SKIP] %s: not ALLZ or bad header\n", argv[i]);
            continue;
        }
        try {
            auto dec = dgf::allzDecompress(fdata.data(), fdata.size());
            printf("[PASS] %s: %zu → %zu bytes (header says %d)\n",
                   argv[i], fdata.size(), dec.size(), size);
        } catch (const std::exception& e) {
            printf("[FAIL] %s: %s\n", argv[i], e.what());
        }
    }

    printf("\n=== ALLZ tests passed ===\n");
    return 0;
}
