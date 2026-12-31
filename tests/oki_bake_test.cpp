// oki_bake_test.cpp - the world bake of an .ams oki object (src/graphics/oki_bake.h) and the .ams position law (src/assets/ams_oki.h).
//
// (1) The decode law. ConvIndexBlock 0x3924c0 hands SetPosTransParam `mesh[+0x28] * *(float*)0x3925cc` and the offsets mesh[+0x1c .. +0x24]; the literal at 0x3925cc is
//     0x38000100 = 1 / 32767. A synthetic one-block ALMS (v10, 13-byte vertex records) is decoded and every local float is compared bit for bit with round(round(raw * scale) + off).
// (2) The bake. Vertices of the original's merged world buffer (the stride-20 float positions of the DrawBind streams of Tokaido 44 / Osaka 32 / Yamanote 01 recorded by
//     tools/gldraw_trace.c), each with the object it comes from (position, authored angle, model scale / offset, BaseVector, the s16 integers): oki_bake.h must reproduce the
//     original's three coordinates bit for bit (tests/oki_bake_data.h, cut by tools/lane/mk_oki_bake_data.py from the lane dump of the port and the original capture).
// (3) Structure: the identity rotation gives world = round(round(t + pos) + round(s * k)) per axis, the chained sums of DrawBind.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "../src/assets/ams_oki.h"
#include "../src/graphics/oki_bake.h"
#include "oki_bake_data.h"

using namespace dgf::gfx;

static float fb(uint32_t u) { float f; std::memcpy(&f, &u, 4); return f; }
static uint32_t bb(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }
static int g_fail = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_fail; std::printf("[FAIL] " __VA_ARGS__); std::printf("\n"); } } while (0)

// A one-block ALMS (version 10): header 0x28 bytes, block table at 0x28, record at 0x30 with the stream descriptor of a real V9 block (ALAmsMeshBlockV9Imp::CreateWork 0x332fc0: flags 0x25, s16 positions with an index
// stream, s8 normals, s16 uv; the stride-word table at +0x30, the index count at its end, the vertex data 4 bytes after it): four 13-byte vertices at +0x4c, the u16 indices at +0x80.
static std::vector<uint8_t> makeAlms(const float bounds[4], const int16_t raw[4][3]) {
    std::vector<uint8_t> b(0xc0, 0);
    std::memcpy(b.data(), "ALMS", 4);
    b[4] = 10;
    b[8] = 1;                                          // one mesh block
    std::memcpy(&b[0x0c], bounds, 16);                 // header floats: offset x y z, scale
    const uint16_t tbl = 0x28;
    std::memcpy(&b[0x22], &tbl, 2);
    const uint32_t rec = 0x30;
    std::memcpy(&b[tbl], &rec, 4);
    uint8_t* r = &b[rec];
    r[2] = 0x25; r[4] = 1; r[6] = 0x01; r[7] = 0x22; r[8] = 4; r[0xa] = 0x61; r[0xb] = 0x21; r[0xc] = 4; r[0x12] = 0xc1; r[0x13] = 0x22; r[0x14] = 4; r[0x1e] = 0x30;
    const uint32_t words[6] = {0x0d00004cu, 0x02000080u, 0x0d000052u, 0x02000080u, 0x0d000055u, 0x02000080u};   // pos / pos index / normal / normal index / uv / uv index
    std::memcpy(r + 0x30, words, 24);
    const uint16_t n = 6;
    std::memcpy(r + 0x48, &n, 2);                      // the strip's index count
    for (int i = 0; i < 4; ++i) {
        uint8_t* v = r + 0x4c + 13 * i;
        std::memcpy(v + 0, &raw[i][0], 2);
        std::memcpy(v + 2, &raw[i][1], 2);
        std::memcpy(v + 4, &raw[i][2], 2);
        const int16_t uv[2] = {int16_t(i * 100), int16_t(i * 50)};
        std::memcpy(v + 9, uv, 4);
    }
    const uint16_t idx[6] = {0, 1, 2, 0, 2, 3};
    std::memcpy(r + 0x80, idx, 12);
    return b;
}

int main() {
    // (1) the decode law
    {
        const float bounds[4] = {-0.622f, 4.166f, 0.011f, 7.231f};
        const int16_t raw[4][3] = {{-32768, 32767, 0}, {1000, -2000, 3000}, {12345, -321, 777}, {-1, 1, 2}};
        std::vector<uint8_t> blob = makeAlms(bounds, raw);
        dgf::AmsOkiMesh m = dgf::decodeAmsOkiBlock(blob.data(), blob.size());
        CHECK(m.triangles == 2 && m.tris.size() == 18, "synthetic ALMS decodes to 2 triangles (got %d, %zu floats)", m.triangles, m.tris.size());
        if (dgf::okiAmsEnabled() && m.tris.size() == 18) {
            CHECK(m.rawValid && m.rawPos.size() == 18, "the integers are kept (rawValid %d, %zu)", (int)m.rawValid, m.rawPos.size());
            const float lit = fb(dgf::kAmsPosScaleLitBits);
            CHECK(bb(lit) == 0x38000100u && lit == 1.0f / 32767.0f, "the literal at 0x3925cc is 1/32767 (0x%08x)", bb(lit));
            const float sc = bounds[3] * lit;
            CHECK(bb(m.posScale) == bb(sc), "posScale = bounds[3] * 0x38000100 (%08x vs %08x)", bb(m.posScale), bb(sc));
            const int order[6] = {0, 1, 2, 0, 2, 3};
            int bad = 0;
            for (int v = 0; v < 6; ++v)
                for (int a = 0; a < 3; ++a) {
                    volatile float p = static_cast<float>(raw[order[v]][a]) * sc;
                    const float want = p + bounds[a];
                    if (bb(m.tris[3 * v + a]) != bb(want)) ++bad;
                    if (m.rawPos[3 * v + a] != raw[order[v]][a]) ++bad;
                }
            CHECK(bad == 0, "local floats = round(round(raw * scale) + off), %d mismatches", bad);
            // the earlier law (raw * bounds[3] / 32768) is 32767 / 32768 of the original's: raw 32767 on x of vertex 0's y
            const float oldv = static_cast<float>(32767) * (bounds[3] / 32768.0f) + bounds[1];
            CHECK(std::fabs(oldv - m.tris[1]) > 1e-4f, "the old /32768 law differs from the original's law by more than 0.1 mm at full scale (%g vs %g)", oldv, m.tris[1]);
        }
    }
    // (3) structure: identity rotation
    {
        const float pos[3] = {15016.7f, -8.1f, -14004.8f}, bv[3] = {15026.6f, -2.65f, -14004.9f}, off[3] = {-0.622f, 4.166f, 0.011f};
        const float s = 7.231f * fb(0x38000100u);
        OkiBake b;
        okiBakeObject(pos, 0.0f, bv, s, off, b);
        const int16_t k[3] = {1234, -2345, 3456};
        float w[3];
        okiBakeVertex(b, k, w);
        for (int a = 0; a < 3; ++a) {
            float rel;
            { volatile float t = pos[a] - bv[a]; rel = t; }
            volatile float t1 = rel + bv[a];                 // R(i, 3) = A(i, 3) + BaseVector
            const float T = static_cast<volatile float>(off[a] + t1);   // C(i, 3) = ((t R0) + 0 + 0) + R3
            volatile float pr = s * static_cast<float>(k[a]);
            const float want = T + pr;                        // + 0 * l + 0 * m (exact)
            CHECK(bb(w[a]) == bb(want), "identity bake axis %d: %08x vs %08x", a, bb(w[a]), bb(want));
        }
    }
    // (2) vertices of the original
    int hit = 0;
    for (int i = 0; i < kOkiBakeCaseCount; ++i) {
        const OkiBakeCase& C = kOkiBakeCases[i];
        const float pos[3] = {fb(C.pos[0]), fb(C.pos[1]), fb(C.pos[2])};
        const float bv[3] = {fb(C.bv[0]), fb(C.bv[1]), fb(C.bv[2])};
        const float off[3] = {fb(C.off[0]), fb(C.off[1]), fb(C.off[2])};
        OkiBake b;
        okiBakeObject(pos, fb(C.rotY), bv, fb(C.scale), off, b);
        for (int v = 0; v < C.nv; ++v) {
            const OkiBakeVertex& V = kOkiBakeVerts[C.first + v];
            const int16_t raw[3] = {V.raw[0], V.raw[1], V.raw[2]};
            float w[3];
            okiBakeVertex(b, raw, w);
            for (int a = 0; a < 3; ++a) {
                CHECK(bb(w[a]) == V.want[a], "case %d (%s) vertex %d axis %d: %08x vs the original's %08x", i, C.tag, v, a, bb(w[a]), V.want[a]);
            }
            ++hit;
        }
    }
    std::printf("oki_bake_test: %d original vertices checked, %d failures\n", hit, g_fail);
    return g_fail ? 1 : 0;
}
