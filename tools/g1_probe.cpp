// g1_probe.cpp — G1 analysis: separate the three same-size AMS streams
// (position/normal/UV columns) of real v10 rail blocks. Reads every
// decodable block of YamanoteAModel.aar, and for each checks two layout
// hypotheses against the 3×12N byte region after the header:
//   H1 consecutive:  [pos 12N][nrm 12N][uv 12N]
//   H2 interleaved:  rows of pos(12) nrm(12) uv(8)+pad
// Validators: positions live in the 16 m cell and the FIRST chunk must
// look like positions (we already know that); normals decoded from the
// second 12N span must be unit-length (|v| ≈ 4096 raw); the third span
// read as int16 pairs must look like small UVs (0..~4096, slowly varying
// along a row). A column count of unit normals over the candidate spans
// selects the true layout. Header-only build, run from the repo root.
#include <cstdio>
#include <fstream>
#include <vector>
#include <string>
#include <cmath>
#include "assets/alar.h"
#include "assets/texture_mesh.h"

using namespace dgf;

static int countUnitTriples(const int16_t* p, int n) {
    int hits = 0;
    const float tol = 1.3f;   // expanded |4096-|v|| bound (packed 16-bit)
    for (int i = 0; i < n; ++i) {
        const float x = p[3 * i + 0], y = p[3 * i + 1], z = p[3 * i + 2];
        const float mag = std::sqrt(x * x + y * y + z * z);
        if (std::fabs(mag - 4096.0f) < tol) ++hits;
    }
    return hits;
}

static int countSmallPairs(const int16_t* p, int n, float maxAbs) {
    int hits = 0;
    for (int i = 0; i < n; ++i) {
        const float u = p[2 * i + 0], v = p[2 * i + 1];
        if (std::fabs(u) < maxAbs && std::fabs(v) < maxAbs) ++hits;
    }
    return hits;
}

int main() {
    const char* path = "Data/YamanoteAModel.aar";
    std::ifstream f(path, std::ios::binary);
    if (!f) path = "$HOME/code/dgtyp3zzzz.tar/Data/YamanoteAModel.aar";
    std::ifstream g(path, std::ios::binary);
    if (!g) { std::printf("cannot open YamanoteAModel.aar\n"); return 1; }
    std::vector<uint8_t> araw((std::istreambuf_iterator<char>(g)),
                              std::istreambuf_iterator<char>());
    auto entries = loadAlar(araw.data(), araw.size());
    std::printf("entries: %zu\n", entries.size());
    int h1Best = 0, h2Best = 0, total = 0, blocks = 0;
    for (const auto& e : entries) {
        auto payload = extractAlarEntry(araw.data(), araw.size(), e);
        if (payload.size() < 4 || std::memcmp(payload.data(), "ALMS", 4) != 0)
            continue;
        auto res = parseAmsResource(payload.data(), payload.size());
        for (const auto& blk : res.blocks) {
            std::vector<uint8_t> b(blk.raw.begin(), blk.raw.end());
            const AmsDecodedMesh m = decodeAmsV10RailBlock(b.data(), b.size());
            if (m.vertexCount <= 0) continue;
            uint32_t w0 = 0, w1 = 0;
            std::memcpy(&w0, b.data() + 0x30, 4);
            std::memcpy(&w1, b.data() + 0x34, 4);
            const uint32_t byteCount = w1 & 0xfffffu;
            const int N = m.vertexCount;
            if (0x4c + 3ull * N * 12 > b.size()) {
                // Region holds pos + one more span at most: report.
                std::printf("blk verts=%d region-short (has %.1f spans)\n",
                            N, (b.size() - 0x4c) / 12.0 / N);
                continue;
            }
            const int16_t* pos = reinterpret_cast<const int16_t*>(b.data() + 0x4c);
            const int16_t* nrm = pos + 3 * N;
            const int16_t* uv3 = pos + 6 * N;   // H1: third span = uv (12N)
            // H2 interleaved rows: row stride 32 B = 16 int16s; pos at col 0,
            // normal at col 3, uv at col 6; candidate normal column:
            const int16_t* row = reinterpret_cast<const int16_t*>(b.data() + 0x4c);
            const int rowStride = 16;   // 32 bytes
            // Sample both hypotheses for unit normals / small uv values.
            int h1N = countUnitTriples(nrm, N);
            // H2 normals at cols 3..5 of each 16-wide row (pos 0..2).
            int h2N = 0;
            for (int i = 0; i < N; ++i) {
                const int16_t* r = row + rowStride * i;
                const float x = r[3], y = r[4], z = r[5];
                const float mag = std::sqrt(x * x + y * y + z * z);
                if (std::fabs(mag - 4096.0f) < 1.3f) ++h2N;
                // uv column at row col 12..13 (H2 candidate)
            }
            int h1Uv = countSmallPairs(uv3, N, 4096.0f * 0.75f);
            // H2 uv: cols 12..13 (int16), value check
            int h2Uv = 0;
            for (int i = 0; i < N; ++i) {
                const int16_t* r = row + rowStride * i;
                const float u = r[12], v = r[13];
                if (std::fabs(u) < 4096.0f * 0.75f &&
                    std::fabs(v) < 4096.0f * 0.75f) ++h2Uv;
            }
            std::printf("blk verts=%-4d byteCount=0x%04x | H1 nrm=%-4d uv=%-4d | "
                        "H2 nrm=%-4d uv=%-4d | pos[0..2]=%d,%d,%d\n",
                        N, byteCount, h1N, h1Uv, h2N, h2Uv,
                        pos[0], pos[1], pos[2]);
            ++blocks;
            total += N;
        }
    }
    std::printf("blocks=%d verts_total=%d\n", blocks, total);
    (void)h1Best; (void)h2Best; (void)countUnitTriples;
    return 0;
}
