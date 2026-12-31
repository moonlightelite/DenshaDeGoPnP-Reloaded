// sun_flare_effect.h - the models and textures of the sun flare objects: the Android build draws them from assets of Data/Effect.aar, not from the PS2 display lists of
// sun_flare_pdb.dat. InitSunFlare 0x210cd4 opens three objects per diagram (SunFlarTbl words 6..8, sun_flare_data.h kFlareObjDefs) and, for the object definition's
// first word k (the "pdb index"), queues a DAL object command (DALObjectAdd 0x19b0b8) whose first word is the ALAssemble asset id
//     k = 0: 0x530050 (sun.aod / sun_0.ams)       k = 1: 0x530060 (sun0.aod / sun0_0.ams)     k = 2: 0x5300a0 (sun2.aod / sun2_0.ams)
//     k = 3: 0x530030 (moon1.aod / moon1_0.ams)   k = 4: 0x530040 (moon2.aod / moon2_0.ams)
// (the switch at 0x210ee8..0x210f1a; Ghidra and Binary Ninja agree, the Binary Ninja listing shows the values as `data_530050` etc.). DALObjectExecCommand 0x19a454 hands the id to
// ALAssemble::AssembleTry (the range check `id - 0x530030 < 0x71` is this asset family); Effect.aar names them: ALMS 0x44000000 | id (the mesh), ALIG 0x42000000 | the texture id the
// mesh carries at +0x38 (the same low 24 bits).
//
// The ALMS block of these meshes (verified on the six hex dumps of Effect.aar and, vertex for vertex, on the original's GL trace of the Tokaido 44 start frame, frame 3293 of
// orig_envgl44b: draw 2 = sun_0, draw 3 = sun0_0, draw 4 = sun2_0):
//   +0x00 "ALMS"; +0x0c four floats {dx, dy, dz, extent}; +0x38 u32 texture id; +0x3c u32 0x40;
//   +0x70 the attribute table, 8 bytes per attribute {u16 offset, ...}: position (3 x s16), normal (3 x u8), [colour: u16 RGBA 4444], texcoord (2 x u16 in 1/4096);
//   then u32 index count, the vertices (13 bytes, or 15 with the colour attribute; the stream is padded to 4 bytes), the u16 triangle list up to the end of the block.
//   position = raw * (extent * 0x38000100 = extent / 32767) + {dx, dy, dz}  (the assembler's SetPosTransParam law, ams_oki.h decodeAmsOkiBlock, assets/ams_pos_law.h): sun0_0 reads (+-39.80, +-40.07, 0.7125), the
//   original's draw 3 vertices are the raw shorts (+-23090, +-23249) and its depth is 0.7127 behind draw 2's.
// The draws run with the back-face cull on (GL_BACK, GL_CCW, the trace's `cull` field), depth test off, blend (SRC_ALPHA, ONE): sun_0 carries a front and a back quad, only the
// counter-clockwise one is drawn. decodeFlareAms therefore keeps the counter-clockwise triangles of the model plane (x right, y up, z away from the camera: the clip w of the
// original's three draws is D + z with D = 501.298: 501.298, 502.011, 496.298 for z = 0, 0.7125, -5.0).
#pragma once

#include <algorithm>
#include "../assets/ams_pos_law.h"
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace dgf {
namespace sunflare {

struct EffectMeshData {
    std::vector<float> tri;       // x, y, z, u, v per vertex (3 vertices per triangle), the counter-clockwise triangles only
    std::vector<float> raw;       // the same vertices as the original draws them: the raw s16 positions as floats (x, y, z) + u, v (ALVertexListImpShaderIndexGLES::Draw 0x38df00, GL_SHORT attributes)
    float lawS = 0.0f;            // the mesh law L (ConvIndexBlock 0x3924c0): position = raw * lawS + lawOff
    float lawOff[3] = {0.0f, 0.0f, 0.0f};
    float vcol[4] = {1.0f, 1.0f, 1.0f, 1.0f};   // the vertex colour (the same on every vertex); (1, 1, 1, 1) when the mesh has no colour attribute
    uint32_t texId = 0;           // the ALIG id, low 24 bits
    int vertexCount = 0;
    int triangleCount = 0;        // triangles in the block
    int culled = 0;               // the clockwise ones dropped
};

// Decodes one flare ALMS block. Returns false (with `why`) when the block is not of the layout above; nothing is guessed for another layout.
inline bool decodeFlareAms(const uint8_t* b, size_t n, EffectMeshData& out, std::string* why = nullptr) {
    auto fail = [&](const char* m) {
        if (why != nullptr) *why = m;
        return false;
    };
    auto rd16 = [&](size_t o) { uint16_t v = 0; if (o + 2 <= n) std::memcpy(&v, b + o, 2); return v; };
    auto rd32 = [&](size_t o) { uint32_t v = 0; if (o + 4 <= n) std::memcpy(&v, b + o, 4); return v; };
    if (n < 0x94 || std::memcmp(b, "ALMS", 4) != 0) return fail("not an ALMS block");
    float bounds[4];
    std::memcpy(bounds, b + 0x0c, sizeof(bounds));
    if (!(bounds[3] > 0.0f)) return fail("no extent");
    const uint32_t base = rd32(0x3c);
    const uint32_t off0 = rd16(0x70);
    if (base != 0x40) return fail("unexpected data base");
    const uint32_t dataStart = off0 + base;
    if (dataStart < 0x70 + 8 * 3 + 4 || dataStart > n || ((dataStart - 4 - 0x70) % 8) != 0) return fail("attribute table");
    const uint32_t nd = (dataStart - 4 - 0x70) / 8;
    if (nd != 3 && nd != 4) return fail("attribute count");
    uint32_t o[4] = {};
    for (uint32_t k = 0; k < nd; ++k) o[k] = rd16(0x70 + 8 * k);
    // position (6 bytes) then normal (3) [then the 4444 colour (2)], the texcoord (4) last
    if (o[1] - o[0] != 6 || o[2] - o[1] != 3 || (nd == 4 && o[3] - o[2] != 2)) return fail("attribute layout");
    const uint32_t stride = o[nd - 1] - o[0] + 4;
    const uint32_t colOff = nd == 4 ? o[2] - o[0] : 0;
    const uint32_t uvOff = o[nd - 1] - o[0];
    const uint32_t idxCount = rd32(dataStart - 4);
    if (idxCount < 3 || idxCount % 3 != 0 || idxCount > 3072 || dataStart + 2u * idxCount > n) return fail("index count");
    const size_t idxStart = n - 2u * idxCount;
    uint32_t maxIdx = 0;
    for (uint32_t i = 0; i < idxCount; ++i) maxIdx = std::max<uint32_t>(maxIdx, rd16(idxStart + 2u * i));
    const uint32_t nV = maxIdx + 1;
    if (dataStart + ((nV * stride + 3u) & ~3u) != idxStart) return fail("vertex stream does not end at the index table");
    struct V { float x, y, z, u, v; float rx, ry, rz; };
    std::vector<V> vs(nV);
    const float sc = amsPosScale(bounds[3]);   // bounds[3] * 0x38000100 (ConvIndexBlock 0x3924c0, assets/ams_pos_law.h); DGF_OKI_AMS=0: bounds[3] / 32768
    bool haveCol = false;
    for (uint32_t i = 0; i < nV; ++i) {
        const size_t p = dataStart + static_cast<size_t>(i) * stride;
        int16_t rx, ry, rz;
        std::memcpy(&rx, b + p, 2);
        std::memcpy(&ry, b + p + 2, 2);
        std::memcpy(&rz, b + p + 4, 2);
        vs[i].rx = static_cast<float>(rx); vs[i].ry = static_cast<float>(ry); vs[i].rz = static_cast<float>(rz);
        vs[i].x = static_cast<float>(rx) * sc + bounds[0];
        vs[i].y = static_cast<float>(ry) * sc + bounds[1];
        vs[i].z = static_cast<float>(rz) * sc + bounds[2];
        vs[i].u = static_cast<float>(rd16(p + uvOff)) / 4096.0f;
        vs[i].v = static_cast<float>(rd16(p + uvOff + 2)) / 4096.0f;
        if (nd == 4) {
            // RGBA 4444 (GL_UNSIGNED_SHORT_4_4_4_4 order). Only a colour with four equal nibbles is taken (the flare meshes carry 0x8888 = 8/15 on every vertex): another
            // value would need the original's own channel order, which no trace shows yet.
            const uint16_t c = rd16(p + colOff);
            const uint32_t nib = c & 15u;
            if (((c >> 4) & 15u) != nib || ((c >> 8) & 15u) != nib || ((c >> 12) & 15u) != nib) return fail("vertex colour nibbles differ");
            const float f = static_cast<float>(nib * 17u) / 255.0f;
            if (!haveCol) {
                out.vcol[0] = out.vcol[1] = out.vcol[2] = out.vcol[3] = f;
                haveCol = true;
            } else if (out.vcol[0] != f) {
                return fail("vertex colours differ");
            }
        }
    }
    out.texId = rd32(0x38) & 0xffffffu;
    out.vertexCount = static_cast<int>(nV);
    out.tri.clear();
    out.raw.clear();
    out.lawS = sc;
    for (int k = 0; k < 3; ++k) out.lawOff[k] = bounds[k];
    out.triangleCount = static_cast<int>(idxCount / 3);
    out.culled = 0;
    for (uint32_t t = 0; t + 2 < idxCount; t += 3) {
        const uint32_t ia = rd16(idxStart + 2u * t), ib = rd16(idxStart + 2u * (t + 1)), ic = rd16(idxStart + 2u * (t + 2));
        if (ia >= nV || ib >= nV || ic >= nV) return fail("index out of range");
        const V& a = vs[ia];
        const V& bb = vs[ib];
        const V& c = vs[ic];
        const float cross = (bb.x - a.x) * (c.y - a.y) - (bb.y - a.y) * (c.x - a.x);
        if (!(cross > 0.0f)) {   // clockwise (or degenerate): the back-face cull of the original's draws
            ++out.culled;
            continue;
        }
        for (const V* q : {&a, &bb, &c}) {
            out.tri.push_back(q->x);
            out.tri.push_back(q->y);
            out.tri.push_back(q->z);
            out.tri.push_back(q->u);
            out.tri.push_back(q->v);
            out.raw.push_back(q->rx);
            out.raw.push_back(q->ry);
            out.raw.push_back(q->rz);
            out.raw.push_back(q->u);
            out.raw.push_back(q->v);
        }
    }
    return true;
}

// ALIG image (Effect.aar 0x42530000 | id): "ALIG", u32 1, "BGRA", u32 0, u32 width, u32 height, 8 bytes, then width * height BGRA bytes at +0x20. Returns RGBA bytes in the 4444 the
// original uploads (ALTextureImp ConvTextureUse16 = 1: GL_UNSIGNED_SHORT_4_4_4_4, every channel keeps its top 4 bits; the original's uploaded pixels of the Tokaido 44 start frame equal this
// conversion of sun.aig, sun2.aig and sun5.aig bit for bit: 16384, 16384 and 4096 of 4096 / 16384 texels), expanded to 8 bits as c4 * 17. `alphaMask` receives the alpha channel
// as an RGBA image (r = g = b = a4 * 17) for the renderer's mask unit.
inline bool decodeAlig4444(const uint8_t* b, size_t n, int& w, int& h, std::vector<uint8_t>& rgba, std::vector<uint8_t>& alphaMask) {
    if (n < 0x20 || std::memcmp(b, "ALIG", 4) != 0 || std::memcmp(b + 8, "BGRA", 4) != 0) return false;
    uint32_t uw = 0, uh = 0;
    std::memcpy(&uw, b + 0x10, 4);
    std::memcpy(&uh, b + 0x14, 4);
    if (uw == 0 || uh == 0 || uw > 1024 || uh > 1024 || 0x20 + 4ull * uw * uh > n) return false;
    w = static_cast<int>(uw);
    h = static_cast<int>(uh);
    rgba.assign(4ull * uw * uh, 0);
    alphaMask.assign(4ull * uw * uh, 255);
    for (size_t i = 0; i < static_cast<size_t>(uw) * uh; ++i) {
        const uint8_t* s = b + 0x20 + 4 * i;
        rgba[4 * i + 0] = static_cast<uint8_t>((s[2] >> 4) * 17u);
        rgba[4 * i + 1] = static_cast<uint8_t>((s[1] >> 4) * 17u);
        rgba[4 * i + 2] = static_cast<uint8_t>((s[0] >> 4) * 17u);
        rgba[4 * i + 3] = static_cast<uint8_t>((s[3] >> 4) * 17u);
        alphaMask[4 * i + 0] = alphaMask[4 * i + 1] = alphaMask[4 * i + 2] = rgba[4 * i + 3];
    }
    return true;
}

// The cab-view ego headlight patch (InitTrainLight 0x1db6a8, Ghidra and Binary Ninja: `local_88[0] = 0x530120; DALObjectAdd`) is the same kind of object: asset 0x530120 of Effect.aar,
// train__front_flare_0.ams (4 triangles over x +-1.26, y 0.55..2.90) with the texture train__front_flare.aig (64 x 128). The original's draw on the Tokaido 48 start frame (orig_tko_t48g
// frame 4514, draw 101): blend (SRC_ALPHA, ONE), depth test LESS with the depth mask off, back-face cull, uColor (1, 1, 1, 0.15625 = LightAlpha 20 / 128), 6 vertices / 12 indices.
constexpr uint32_t kTrainFrontFlareAsset = 0x530120u;

// The asset id InitSunFlare passes to DALObjectAdd for the object definition's model index (see the header).
inline uint32_t flareAssetId(int pdbIndex) {
    switch (pdbIndex) {
        case 0: return 0x530050u;
        case 1: return 0x530060u;
        case 2: return 0x5300a0u;
        case 3: return 0x530030u;
        case 4: return 0x530040u;
        default: return 0;
    }
}

}  // namespace sunflare
}  // namespace dgf
