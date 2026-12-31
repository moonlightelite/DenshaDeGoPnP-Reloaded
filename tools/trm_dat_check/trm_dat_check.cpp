// trm_dat_check.cpp: decode check for an ALLZ-wrapped DAT container (the original's cddata/trm*/<name>.dat).
//
// What it checks, in order (no loader is touched; this only reads one file):
//   1. the raw file starts with the ALLZ header (dgf::allzHeaderCheck, src/assets/allz.h);
//   2. dgf::allzDecompress (the implementation's own decoder, src/assets/allz.h) returns exactly the declared size;
//   3. the decompressed stream starts with the DAT magic 0x00544144 ("DAT\0");
//   4. the object table {u32 offset, u32 size} x count is gap-free and ends at EOF (the layout documented in
//      src/assets/tlist_loader.h, lines 2-9). The same table layout is applied recursively: an object whose first
//      word is the DAT magic is a nested container; any other object is a leaf;
//   5. objects 0..3 of the outer container are walked (nested containers to depth 3). Every leaf is searched for
//      the keys 510, 511, 512 and 513 among its first 16 words (u32). Each hit is printed with its path.
// Build and run on the RPi5 only (see README.md). Exit code 0 when the four keys are each found.
#include "assets/allz.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <vector>

namespace {

const uint32_t kKeys[4] = {510, 511, 512, 513};
const uint32_t kDatMagic = 0x00544144u;  // "DAT\0"

uint32_t rd32(const std::vector<uint8_t>& b, size_t off) {
    uint32_t v = 0;
    if (off + 4 <= b.size()) std::memcpy(&v, b.data() + off, 4);
    return v;
}

// Walks one object of the stream. Containers are descended (depth-limited); leaves are searched for the keys.
void walk(const std::vector<uint8_t>& dat, size_t off, size_t size, int depth, const char* path,
          int hits[4], int* leaves) {
    if (rd32(dat, off) != kDatMagic) {
        ++*leaves;
        const uint32_t head = rd32(dat, off);
        std::printf("   leaf %s (size %zu): first word 0x%08x, words 1-2 0x%08x 0x%08x\n", path, size, head,
                    rd32(dat, off + 4), rd32(dat, off + 8));
        for (int k = 0; k < 4; ++k) {
            for (int w = 0; w < 64; ++w) {
                if (rd32(dat, off + 4 * static_cast<size_t>(w)) == kKeys[k]) {
                    ++hits[k];
                    std::printf("   leaf %s: key %u at word %d\n", path, kKeys[k], w);
                }
            }
        }
        return;
    }
    const uint32_t n = rd32(dat, off + 4);
    std::printf("   container %s (size %zu): %u objects\n", path, size, n);
    if (depth >= 3) return;
    for (uint32_t j = 0; j < n && j < 64; ++j) {
        const size_t co = off + rd32(dat, off + 8 + 8 * static_cast<size_t>(j));
        const size_t cs = rd32(dat, off + 12 + 8 * static_cast<size_t>(j));
        char sub[96];
        std::snprintf(sub, sizeof sub, "%s.%u", path, j);
        walk(dat, co, cs, depth + 1, sub, hits, leaves);
    }
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: trm_dat_check RAW.dat\n");
        return 2;
    }
    std::ifstream f(argv[1], std::ios::binary);
    if (!f) {
        std::fprintf(stderr, "cannot open %s\n", argv[1]);
        return 2;
    }
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    std::printf("raw file: %s (%zu bytes)\n", argv[1], raw.size());

    const int32_t declared = dgf::allzHeaderCheck(raw.data(), raw.size(), 0);
    std::printf("1. ALLZ header: uncompressed size %d\n", declared);
    if (declared < 0) {
        std::printf("RESULT: FAIL (no ALLZ header at offset 0)\n");
        return 1;
    }

    std::vector<uint8_t> dat;
    try {
        dat = dgf::allzDecompress(raw.data(), raw.size(), 0);
    } catch (const std::exception& e) {
        std::printf("2. allzDecompress threw: %s\nRESULT: FAIL\n", e.what());
        return 1;
    }
    std::printf("2. decompressed %zu bytes (declared %d): %s\n", dat.size(), declared,
                dat.size() == static_cast<size_t>(declared) ? "ok" : "MISMATCH");
    if (dat.size() != static_cast<size_t>(declared)) {
        std::printf("RESULT: FAIL\n");
        return 1;
    }

    const uint32_t magic = rd32(dat, 0);
    std::printf("3. DAT magic 0x%08x: %s\n", magic, magic == kDatMagic ? "ok (DAT\\0)" : "BAD");
    if (magic != kDatMagic) {
        std::printf("RESULT: FAIL\n");
        return 1;
    }

    const uint32_t count = rd32(dat, 4);
    bool gapFree = true;
    size_t expect = 8 + 8 * static_cast<size_t>(count);
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t off = rd32(dat, 8 + 8 * static_cast<size_t>(i));
        const uint32_t sz = rd32(dat, 12 + 8 * static_cast<size_t>(i));
        if (off != expect) gapFree = false;
        expect = static_cast<size_t>(off) + sz;
    }
    const bool tableOk = gapFree && expect == dat.size();
    std::printf("4. outer object count %u; table gap-free and ends at EOF: %s (end %zu, size %zu)\n", count,
                tableOk ? "ok" : "NO", expect, dat.size());
    if (!tableOk) {
        std::printf("RESULT: FAIL\n");
        return 1;
    }

    int hits[4] = {0, 0, 0, 0};
    int leaves = 0;
    std::printf("5. walk of outer objects 0..3 (keys 510, 511, 512, 513):\n");
    for (uint32_t i = 0; i < 4 && i < count; ++i) {
        const size_t off = rd32(dat, 8 + 8 * static_cast<size_t>(i));
        const size_t size = rd32(dat, 12 + 8 * static_cast<size_t>(i));
        char path[32];
        std::snprintf(path, sizeof path, "o%u", i);
        walk(dat, off, size, 1, path, hits, &leaves);
    }
    if (count < 4) std::printf("   the container has only %u outer objects\n", count);
    std::printf("   leaves visited: %d\n", leaves);
    bool allKeys = true;
    for (int k = 0; k < 4; ++k) {
        std::printf("   key %u: %d hit(s)\n", kKeys[k], hits[k]);
        if (hits[k] == 0) allKeys = false;
    }
    std::printf("RESULT: %s\n", allKeys ? "PASS (each key found in a leaf of objects 0..3)" : "NOT ALL KEYS FOUND");
    return allKeys ? 0 : 1;
}
