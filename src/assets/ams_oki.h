// ams_oki.h — resolve a corridor oki placement (area, model) to its original
// `.ams` mesh (geometry + shipped per-vertex UV) via the token tables + the
// line Model.aar. This is the byte-exact scenery source (RE_cellselection.md:
// the .ams ships the per-vertex final s16 UV; the scenery .ams is a direct
// mesh decodable by decodeAmsV10CarMesh). See local/research/uvderivate/
// RE_chuo_oki_uvs.md.
#pragma once
#include "alar.h"
#include "ams_pos_law.h"
#include "texture_mesh.h"
#include "oki_line_tokens.h"
#include <cstdint>
#include <cstring>
#include <array>
#include <string>
#include <utility>
#include <vector>

namespace dgf {

// Per-line oki Model.aar + token table (oki_line_tokens.h, generated from the ELF stage_id_list tables by
// tools/props/py/gen_oki_tokens.py). Chuo (stage rows 4/5, 76 areas, chuoa_*), Yamanote A (rows 2/3, 28 areas,
// yamanotea_*), Yamanote B (rows 0/1, 41 areas, yamanoteb_*), Osaka (OsakaA = osakaa_* = stage rows 8/9, the 23-area
// table; OsakaB = osakab_* = rows 6/7, the 19-area table; both use OsakaModel.aar), Tokaido (rows 10-12, 91 areas,
// tokaido_*). A placement whose area has no table (or whose block does not decode) falls back to the PDB geometry.
constexpr const char* kChuoModelAar = "ChuoModel.aar";
constexpr const char* kYamanoteAModelAar = "YamanoteAModel.aar";
constexpr const char* kYamanoteBModelAar = "YamanoteBModel.aar";
constexpr const char* kOsakaModelAar = "OsakaModel.aar";
constexpr const char* kTokaidoModelAar = "TokaidoModel.aar";

// Which line's oki token table + Model.aar an (area, model) lookup uses (the index into kOkiLineTokenTables).
enum class OkiLine { Chuo, YamanoteA, YamanoteB, OsakaA, OsakaB, Tokaido };

// Parse an ALMS header's block-offset table. Returns the block count (0 if
// not an ALMS or malformed). Writes up to 16 offsets.
inline int amsBlockOffsets(const uint8_t* b, size_t n, uint32_t* offs) {
    if (n < 40 || std::memcmp(b, "ALMS", 4) != 0) return 0;
    const int blk = b[8];
    uint16_t tbl;
    std::memcpy(&tbl, b + 0x22, 2);
    if (blk < 1 || blk > 16 || tbl + 4u * static_cast<uint32_t>(blk) > n) return 0;
    for (int i = 0; i < blk; ++i) std::memcpy(&offs[i], b + tbl + 4 * i, 4);
    return blk;
}

// One cooked .ams mesh: triangle soup (3f/vertex) + matching per-vertex UV
// (2f/vertex, u16/4096), in the SAME expansion order (so tris.size()/3 ==
// uv.size()/2).
struct AmsOkiMesh {
    std::vector<float> tris;
    std::vector<float> uv;
    std::vector<uint8_t> normal;  // 3 bytes per vertex (the per-vertex normal)
    std::vector<uint32_t> textureIds;  // ALTexture IDs from the ALMS header's
                                       // texture-ID table (per-model plane
                                       // selection; the original resolves
                                       // textureIds[0] against the stage's
                                       // ALAR entry IDs to pick D0-D5).
    // 2026-10-02: per-triangle texture id — the original selects the texture
    // PER MESH BLOCK via the block's material index (u8[rec+0]) into the
    // model's material table, whose texture-layer byte indexes the
    // texture-ID table (GetMaterialIndex 0x333e80 / LoadMaterial 0x3335c8;
    // RE_offsettable.md §3.3). 49% of sampled building blocks use non-zero
    // material indices, so a per-MODEL textureIds[0] bind misbinds half the
    // blocks. triTid.size() == triangles (cook order).
    std::vector<uint32_t> triTid;
    // 2026-10-06 (366i progress 28): the per-tri material index — the
    // block's material byte (the rec[0]) that selected the block's tid.
    // The TDB bridge uses this: the TDB tex-index entry[triMat] = the
    // {texIdx, st0, st1} → the _TextureWork tile rect + the ST offset.
    std::vector<uint8_t> triMat;
    // 2026-10-06 (addendum 1006q): the per-tri material COLOR — the ALMS
    // material record's packedColor bytes 0..2 (the r,g,b the original's
    // untextured TdbRendModel0 path bakes into the VU display lists;
    // _SectionTextureDatHead=0 short-circuits the textured branch). 3 bytes
    // per triangle (the r,g,b), parallel to triMat/triTid.
    // 2026-10-15: the per-tri TRANSPARENT flag — the block's material's
    // flags-word sign bit (LoadMaterial 0x3335c8 vtable+0x50 = the tree/
    // fence alpha-cutout family vs the opaque buildings). 1 byte per tri,
    // parallel to triMat/triTid. Consumed by the draw as the EC1A-mask
    // discard selection (the alpha-cutout tris keep the mask, the opaque
    // draw without it).
    std::vector<uint8_t> triTransparent;
    // 2026-11-11 (block kinds, texture_mesh.h): 1 per triangle whose block material has NO texture layer (ALMeshLoaderAms::LoadMaterial 0x3335c8: layers = (flags & 0xf) >> 1,
    // flags 0xb0 = none; the 113 stride-9 blocks, every one of them: tools/ams_block_census.cpp). The original's vertex list then carries UV zero (ConvIndexBlock 0x3924c0) and the
    // material's texture is ALTextureImp::DummyTexImp (ALMaterialImp::ALMaterialImp 0x2a68b8), so the triangle is drawn untextured: the original's GL trace of Tokaido 48 / Osaki exterior shows it as its own DrawElements (program `col = texture2D(s_texture[0], 0) * vColor`, aTexCoord a constant 0, texture unit 0 unbound = (0,0,0,1): black), local/research/ams_block_kinds_2026-11-11.md. Parallel to triMat / triTid
    // (triTid = kAmsNoTextureTid there). All zero for every other block.
    std::vector<uint8_t> triUntextured;
    std::vector<uint8_t> triColor;
    float height = 0.0f;
    int vertexCount = 0;
    int triangles = 0;
    // 2026-11-11 (the original's data path, vertex_precision_2026-11-11.md section 4): the s16 position integers of every cooked vertex (3 per vertex, the
    // order of `tris`) and the model's position law. ALModelDrawGLES::ConvIndexBlock 0x3924c0 hands the vertex list SetPosTransParam(mesh[+0x28] * 1 / 32767,
    // mesh[+0x1c .. +0x24]) (the ALMS header floats +0x18 / +0x0c .. +0x14) and DrawBind 0x38d7f0 bakes world = C * (k, l, m) + T from the raw integers, so the
    // port keeps them. posScale = boundsF[3] * the float literal at 0x3925cc (0x38000100), posOff = boundsF[0..2]. rawValid = every vertex has its integers
    // (no 4x16 fallback block in the model).
    std::vector<int16_t> rawPos;
    float posScale = 0.0f;
    float posOff[3] = {0.0f, 0.0f, 0.0f};
    // The ALMS header extent boundsF[3] itself (mesh +0x28 of the original): ALModelDrawGLES::Draw 0x392240 takes it as the radius of the model's frustum-test sphere (centre =
    // node translation + posOff; src/graphics/model_cull.h). posScale = boundsExtent * 0x38000100.
    float boundsExtent = 0.0f;
    bool rawValid = false;
};

// The position law (ConvIndexBlock 0x3924c0, scale = boundsF[3] * 0x38000100 = 1 / 32767) and its opt-out DGF_OKI_AMS=0: assets/ams_pos_law.h.

// Cook a decoded .ams record into (tris, uv) in the exact order of
// cookAmsCarTriangles (per-strip-triple: skip restarts, flip b/c on odd t),
// emitting each vertex's (u,v) alongside its (x,y,z). blockTid stamps every
// cooked triangle with the block's resolved texture id; blockMat = the
// block's material index (the TDB bridge: the per-tri entry selector);
// blockTransparent = the block's material's flags-word sign bit (the
// tree/fence alpha-cutout family vs the opaque buildings, 2026-10-15).
// The block tid of a triangle whose material has no texture layer (AmsOkiMesh::triUntextured): no ALTexture id (the low 24 bits, 0xffffff, match no stage texture entry).
constexpr uint32_t kAmsNoTextureTid = 0xffffffffu;

inline void cookAmsCarSoup(const AmsCarMesh& m, AmsOkiMesh& out,
                           uint32_t blockTid, uint8_t blockMat = 0,
                           uint8_t blockTransparent = 0, bool untextured = false) {
    if (m.indexCount < 3 || m.uv.size() < 2u * m.vertexCount) return;
    float lo = 1e9f, hi = -1e9f;
    // (2026-10-12) The .ams oki index stream is a TRIANGLE LIST (3-aligned,
    // carrying authored front+back pairs), not a triangle strip: the original
    // GL bridge expands it to a clean indexed (v0,v1,v2),(v0,v2,v3) quad
    // list (glt_ib_1: zero degenerates, zero adjacent same-set flipped
    // pairs). The previous sliding-triple walk read (t,t+1,t+2) for EVERY t,
    // which on a tri list manufactures duplicate-flipped pairs and long
    // spanning triangles (proven in the cooked [ddvbo]/oki_uv dumps), and
    // its absolute-t parity flip inverted the winding after every skipped
    // triple — with the GL_BACK cull ~60% of faces vanished (the measured
    // 59-69%) and the buildings rendered as streak fans or not at all.
    // Walk the tris straight; the draw path runs no-cull like the original.
    for (int t = 0; t + 2 < m.indexCount; t += 3) {
        int a = m.strip[t], b = m.strip[t + 1], c = m.strip[t + 2];
        if (a == b || b == c || c == a) continue;
        if (a >= m.vertexCount || b >= m.vertexCount || c >= m.vertexCount) continue;
        const int tri[3] = {a, b, c};
        for (int k = 0; k < 3; ++k) {
            const int vi = tri[k];
            out.tris.push_back(m.xyz[3 * vi + 0]);
            out.tris.push_back(m.xyz[3 * vi + 1]);
            out.tris.push_back(m.xyz[3 * vi + 2]);
            if (m.rawPos.size() >= 3u * static_cast<size_t>(vi) + 3) {
                out.rawPos.push_back(m.rawPos[3 * vi + 0]);
                out.rawPos.push_back(m.rawPos[3 * vi + 1]);
                out.rawPos.push_back(m.rawPos[3 * vi + 2]);
            }
            out.uv.push_back(m.uv[2 * vi + 0]);
            out.uv.push_back(m.uv[2 * vi + 1]);
            out.normal.push_back(m.normal[3 * vi + 0]);
            out.normal.push_back(m.normal[3 * vi + 1]);
            out.normal.push_back(m.normal[3 * vi + 2]);
            lo = std::min(lo, m.xyz[3 * vi + 2]);
            hi = std::max(hi, m.xyz[3 * vi + 2]);
        }
        out.triTid.push_back(untextured ? kAmsNoTextureTid : blockTid);
        out.triMat.push_back(blockMat);
        out.triTransparent.push_back(blockTransparent);
        out.triUntextured.push_back(untextured ? 1 : 0);
        ++out.triangles;
    }
    out.vertexCount += m.vertexCount;
    out.height = (hi > lo) ? (hi - lo) : 0.0f;
}

// Decode one .ams block (starting at its "ALMS" magic) into triangle soup +
// UV. The block's mesh_block_offset_table points to sub-records; each sub-
// record is either a direct mesh (the {0x0d0, voff} tag table decodable by
// (2026-10-03) The 4×s16 oki vertex format: the mob/bld family uses a
// packed vertex encoding the car decoder misreads. The block layout:
//   offset 0-7:   the sub-header (the mat idx, the flags, the counts)
//   offset 8-9:   the vertex count (u16)
//   offset 32-47: the 4 floats = the dequantization bbox
//                 (x_min, x_max, y_min, y_max) — the z is unscaled
//   offset 48+:   the vertices, 4×s16 each (x_raw, y_raw, z_raw, extra)
//                 the dequantization: pos = bbox_min + raw/4096 × bbox_range
//   after:        the strip indices (u16)
// The detection: the car-format decode produces the coords > ±1 km.
inline AmsOkiMesh decodeAmsOki4x16(const uint8_t* block, size_t size) {
    AmsOkiMesh out;
    std::vector<float> perVertUv;  // the per-vertex uv (the tri walk expands)
    if (size < 48) return out;
    // the vertex count from the block header offset 8
    uint16_t vertCount = 0;
    std::memcpy(&vertCount, block + 8, 2);
    if (vertCount == 0 || vertCount > 4096) return out;
    // the bbox: the 4 floats at the offset 32 = (x_max, x_min, y_min,
    // y_max) — the x fields are REVERSED (the max first). The swap:
    // the dequantization uses the (min + the raw/4096 × the range).
    float bxMax, bxMin, byMin, byMax;
    std::memcpy(&bxMax, block + 32, 4);
    std::memcpy(&bxMin, block + 36, 4);
    std::memcpy(&byMin, block + 40, 4);
    std::memcpy(&byMax, block + 44, 4);
    const float bxRange = bxMax - bxMin;
    const float byRange = byMax - byMin;
    // the vertex data at the offset 48
    const size_t vdataOff = 48;
    const size_t vdataBytes = (size_t)vertCount * 8;
    if (vdataOff + vdataBytes > size) return out;
    // decode the vertices: the 4×s16, the dequantized
    for (int v = 0; v < vertCount; ++v) {
        const uint8_t* vp = block + vdataOff + (size_t)v * 8;
        int16_t rx, ry, rz, extra;
        std::memcpy(&rx, vp, 2);
        std::memcpy(&ry, vp + 2, 2);
        std::memcpy(&rz, vp + 4, 2);
        std::memcpy(&extra, vp + 6, 2);
        // the dequantization: the x = bx0 + rx/4096 × bxRange
        //                       the y = by0 + ry/4096 × byRange
        //                       the z = rz/4096 (the unscaled)
        float px = bxMin + (float)rx / 4096.0f * bxRange;
        float py = byMin + (float)ry / 4096.0f * byRange;
        float pz = (float)rz / 4096.0f;
        // the oki space: (x = along, y = lateral, z = up) — the same
        // permutation as the PDB path
        out.tris.push_back(pz);   // the along-track
        out.tris.push_back(px);   // the lateral
        out.tris.push_back(py);   // the up
        // (2026-10-14, the s16 ST law) the 4×s16 vertex = (x_raw, y_raw,
        // u s16, v s16): the (u, v) = the FULL s16 GS ST texels (the ±8
        // wrap, /4096) — the m505 pole's (12031, -18599) = the (2.94,
        // -4.54) wrap ✓, the m124 canopy's (1472, 3332) = the (0.36,
        // 0.81) tile ✓. The previous (u8, u8)/4096 = the 8-bit coarse.
        // DGF_OKI4X16_UV selects the lane order for the A/B: 1 = u=rz,
        // v=extra (default), 2 = u=extra, v=rz.
        static const int uvLane = [] {
            const char* e = std::getenv("DGF_OKI4X16_UV");
            return e ? std::atoi(e) : 1;
        }();
        float uu = 0.0f, vv = 0.0f;
        if (uvLane == 1) {
            uu = (float)rz / 4096.0f;
            vv = (float)extra / 4096.0f;
        } else if (uvLane == 2) {
            uu = (float)extra / 4096.0f;
            vv = (float)rz / 4096.0f;
        }
        // (2026-10-14) the per-vertex uv must NOT live in out.uv: the tri
        // walk below re-pushes the per-corner uv (the expanded layout the
        // tris use). The mixed layout (the per-vertex head + the expanded
        // tail) made obj.uvs.size() != tris.size()*2/6 → the textured=0 →
        // the flat-gray masses (the a2_m124 canopy/pillar family).
        perVertUv.push_back(uu);
        perVertUv.push_back(vv);
        // the placeholder normal
        out.normal.push_back(0);
        out.normal.push_back(0);
        out.normal.push_back(255);
    }
    // the strip indices after the vertex data
    const size_t idxOff = vdataOff + vdataBytes;
    if (idxOff + 6 > size) return out;
    const size_t idxBytes = size - idxOff;
    const size_t idxCount = idxBytes / 2;
    // (2026-10-12) Straight 3-aligned triangle-list walk — the same law as
    // cookAmsCarSoup above. The previous sliding-triple walk with the
    // emit-count flip manufactured duplicate/spanning triangles and broke
    // the winding after every skipped triple (the buildings' garbage).
    for (size_t t = 0; t + 2 < idxCount; t += 3) {
        uint16_t a, b, c;
        std::memcpy(&a, block + idxOff + t * 2, 2);
        std::memcpy(&b, block + idxOff + t * 2 + 2, 2);
        std::memcpy(&c, block + idxOff + t * 2 + 4, 2);
        if (a >= (uint16_t)vertCount || b >= (uint16_t)vertCount ||
            c >= (uint16_t)vertCount)
            continue;  // the restart or the out-of-range
        if (a == b || b == c || c == a) continue;
        for (int k = 0; k < 3; ++k) {
            uint16_t idx = (k == 0) ? a : (k == 1) ? b : c;
            // the parallel arrays: the tris[idx*3], the uv[idx*2], the normal[idx*3]
            const size_t srcT = (size_t)idx * 3;
            const size_t srcU = (size_t)idx * 2;
            out.tris.push_back(out.tris[srcT + 0]);
            out.tris.push_back(out.tris[srcT + 1]);
            out.tris.push_back(out.tris[srcT + 2]);
            out.uv.push_back(perVertUv[srcU + 0]);
            out.uv.push_back(perVertUv[srcU + 1]);
            out.normal.push_back(out.normal[srcT + 0]);
            out.normal.push_back(out.normal[srcT + 1]);
            out.normal.push_back(out.normal[srcT + 2]);
        }
    }
    return out;
}

inline AmsOkiMesh decodeAmsOkiBlock(const uint8_t* block, size_t size) {
    AmsOkiMesh out;
    uint32_t offs[16];
    const int blk = amsBlockOffsets(block, size, offs);
    if (blk <= 0) return out;
    // Read the ALMS header's texture-ID table (per-model plane selection).
    // The original resolves textureIds[0] against the stage's ALAR entry
    // IDs to pick the D0-D5 plane. textureCount is the u8 at +0x07, the
    // table offset is the u16 at +0x1e (header+0x12+0x0e).
    if (size >= 40) {
        const uint8_t tcount = block[7];
        uint16_t tidoff = 0;
        std::memcpy(&tidoff, block + 12 + 18, 2);
        if (tcount > 0 && tidoff > 0 &&
            tidoff + 4u * static_cast<size_t>(tcount) <= size) {
            for (uint8_t t = 0; t < tcount; ++t) {
                uint32_t tid = 0;
                std::memcpy(&tid, block + tidoff + 4u * t, 4);
                out.textureIds.push_back(tid);
            }
        }
    }
    // 2026-10-02: the model's material table — per-block texture selection.
    // Material table: v>=3 offset from the header FIELD at +0x1c (the value,
    // e.g. 0x28 in the v10 building models — see resolveAlmsLayout), stride
    // materialRecordWords*4 for v>9; the texture-layer byte sits at record
    // +4 (sampled v10 records: flags=0xb2, layer byte at +4).
    uint8_t matCount = 0;
    uint16_t matOff = 0;
    uint32_t matStride = 8;
    uint8_t ver = 0;
    if (size >= 40) {
        ver = block[4];
        matCount = block[6];
        std::memcpy(&matOff, block + 12 + 16, 2);
        const uint8_t matWords = block[11];
        if (ver >= 3) matStride = (ver > 9) ? matWords * 4u : matWords;
        if (matStride == 0) matStride = 8;
    }
    auto tidForBlock = [&](const uint8_t* rec) -> uint32_t {
        if (out.textureIds.empty()) return 0;
        if (matCount == 0 || matOff == 0) return out.textureIds[0];
        const uint8_t matIdx = rec[0];
        if (matIdx >= matCount) return out.textureIds[0];
        const size_t mo = static_cast<size_t>(matOff) +
                          static_cast<size_t>(matIdx) * matStride;
        if (mo + 5 > size) return out.textureIds[0];
        const uint8_t layer = block[mo + 4];
        if (layer == 0xff || layer >= out.textureIds.size())
            return out.textureIds[0];
        return out.textureIds[layer];
    };
    // 2026-10-15: the per-material TRANSPARENT flag — ALMeshLoaderAms::
    // LoadMaterial (0x3335c8) passes the material flags word's SIGN bit
    // ({flags0, packed1, b2<<16, b3<<24} < 0 = byte+3 bit7) to the
    // material's vtable+0x50 setter; the v10 sample record = flags 0xb2 at
    // +0. The transparent materials = the tree/fence alpha-cutout family;
    // the opaque = the buildings. Decoded per record into matTransparent[]
    // (indexed by the material index), consumed by the area-object build
    // as the per-tri alpha-test selection.
    std::vector<uint8_t> matTransparent;
    if (matCount > 0 && matOff > 0) {
        matTransparent.assign(matCount, 0);
        for (uint8_t mi = 0; mi < matCount; ++mi) {
            const size_t mo = static_cast<size_t>(matOff) +
                              static_cast<size_t>(mi) * matStride;
            if (mo + 4 > size) break;
            // The flags word = the 4 bytes {+0, +1, +2, +3}; the sign bit =
            // byte+3 bit7 (bVar4 & 0x80 in the decompile).
            matTransparent[mi] = (block[mo + 3] & 0x80) ? 1 : 0;
        }
        if (std::getenv("DGF_AMS_MAT_DBG")) {
            std::printf("[amsmat] matCount=%u transparent:",
                        (unsigned)matCount);
            for (uint8_t mi = 0; mi < matCount; ++mi)
                std::printf(" %u:%d", mi, matTransparent[mi]);
            std::printf("\n");
        }
    }
    // 2026-11-11: the block material's texture layer count, exactly as ALMeshLoaderAms::LoadMaterial 0x3335c8 reads a v5+ record: layers = (flags & 0xf) >> 1, plus 8 when
    // the record's byte 1 has bit 4 ("eight extra layers"). A block whose material has no layer is drawn untextured (AmsOkiMesh::triUntextured). A block whose material
    // index is out of range keeps the old textured reading.
    // DGF_OKI_UNTEX=0 (default on): drop the untextured blocks like the 13-byte decoder did before the block kinds (opt-out of the 2026-11-11 stride-9 port).
    static const bool untexOn = [] { const char* e = std::getenv("DGF_OKI_UNTEX"); return !(e && e[0] == '0'); }();
    auto untexturedForBlock = [&](const uint8_t* rec) -> bool {
        if (matCount == 0 || matOff == 0) return false;
        const uint8_t matIdx = rec[0];
        if (matIdx >= matCount) return false;
        const size_t mo = static_cast<size_t>(matOff) + static_cast<size_t>(matIdx) * matStride;
        if (mo + 2 > size) return false;
        int layers = (block[mo] & 0xf) >> 1;
        if (block[mo + 1] & 0x10) layers += 8;
        return layers == 0;
    };
    auto transparentForBlock = [&](const uint8_t* rec) -> uint8_t {
        if (matTransparent.empty()) return 0;
        const uint8_t matIdx = rec[0];
        if (matIdx >= matTransparent.size()) return 0;
        return matTransparent[matIdx];
    };
    // (addendum 1006q) the material's baked color — the ALMS material
    // record's packedColor bytes 0..2 (the r,g,b the original's untextured
    // TdbRendModel0 path bakes into the VU display lists). Falls back to a
    // mid-gray when the record is out of range.
    auto matColorForBlock = [&](const uint8_t* rec) -> std::array<uint8_t, 3> {
        if (matCount == 0 || matOff == 0) return {128, 128, 128};
        const uint8_t matIdx = rec[0];
        if (matIdx >= matCount) return {128, 128, 128};
        const size_t mo = static_cast<size_t>(matOff) +
                          static_cast<size_t>(matIdx) * matStride;
        if (mo + 3 > size) return {128, 128, 128};
        return {block[mo + 0], block[mo + 1], block[mo + 2]};
    };
    for (int i = 0; i < blk; ++i) {
        const uint32_t o = offs[i];
        // Record i spans [offs[i], offs[i+1]): bounding the decode range by
        // the next record's start keeps the strip-index walk (which is
        // delimited by the first out-of-range index, not a count) from
        // overreading the next record's header bytes.
        const size_t recSize = (i + 1 < blk) ? (offs[i + 1] - o) : (size - o);
        if (o == 0 || recSize < 0x50) continue;
        const uint8_t* sub = block + o;
        if (std::memcmp(sub, "ALMS", 4) == 0) {
            uint32_t offs2[16];
            const int blk2 = amsBlockOffsets(sub, recSize, offs2);
            for (int j = 0; j < blk2; ++j) {
                const uint32_t o2 = offs2[j];
                const size_t rec2 = (j + 1 < blk2) ? (offs2[j + 1] - o2)
                                                    : (recSize - o2);
                if (o2 == 0 || rec2 < 0x50) continue;
                AmsCarMesh m = decodeAmsV10CarMesh(block + o + o2, rec2);
                if (m.vertexCount > 0 && (untexOn || !untexturedForBlock(block + o + o2))) {
                    // (2026-10-03) the COORDINATE SANITY: the mob/bld family
                    // uses the 4×s16 packed format — the car decoder
                    // misreads it (the 1e9-scale garbage). The fallback:
                    // the 4×16 decoder with the bbox dequantization.
                    bool sane = true;
                    for (size_t sv = 0; sv + 2 < m.xyz.size(); sv += 3) {
                        if (std::fabs(m.xyz[sv]) > 1000.0f ||
                            std::fabs(m.xyz[sv+1]) > 1000.0f ||
                            std::fabs(m.xyz[sv+2]) > 1000.0f) {
                            sane = false;
                            break;
                        }
                    }
                    if (sane) {
                        const size_t trisBefore = out.tris.size();
                        cookAmsCarSoup(m, out, tidForBlock(block + o + o2),
                                       block[o + o2],
                                       transparentForBlock(block + o + o2),
                                       untexturedForBlock(block + o + o2));
                        // (addendum 1006q) stamp the material color per
                        // cooked triangle.
                        const std::array<uint8_t, 3> mc =
                            matColorForBlock(block + o + o2);
                        for (size_t tt = trisBefore; tt + 2 < out.tris.size();
                             tt += 9) {
                            out.triColor.push_back(mc[0]);
                            out.triColor.push_back(mc[1]);
                            out.triColor.push_back(mc[2]);
                        }
                    } else {
                        auto alt = decodeAmsOki4x16(block + o + o2, rec2);
                        if (alt.tris.size() >= 9) {
                            const size_t trisBefore = out.tris.size();
                            out.tris.insert(out.tris.end(),
                                            alt.tris.begin(), alt.tris.end());
                            out.uv.insert(out.uv.end(),
                                          alt.uv.begin(), alt.uv.end());
                            out.normal.insert(out.normal.end(),
                                              alt.normal.begin(),
                                              alt.normal.end());
                            // (addendum 1006q) the 4x16 fallback tris carry
                            // the block's material color too.
                            const std::array<uint8_t, 3> mc =
                                matColorForBlock(block + o + o2);
                            for (size_t tt = trisBefore;
                                 tt + 2 < out.tris.size(); tt += 9) {
                                out.triColor.push_back(mc[0]);
                                out.triColor.push_back(mc[1]);
                                out.triColor.push_back(mc[2]);
                            }
                        }
                    }
                }
            }
        } else {
            AmsCarMesh m = decodeAmsV10CarMesh(sub, recSize);
            if (m.vertexCount > 0 && (untexOn || !untexturedForBlock(sub))) {
                const size_t trisBefore = out.tris.size();
                cookAmsCarSoup(m, out, tidForBlock(sub), sub[0],
                               transparentForBlock(sub), untexturedForBlock(sub));
                // (addendum 1006q) stamp the material color per triangle.
                const std::array<uint8_t, 3> mc = matColorForBlock(sub);
                for (size_t tt = trisBefore; tt + 2 < out.tris.size();
                     tt += 9) {
                    out.triColor.push_back(mc[0]);
                    out.triColor.push_back(mc[1]);
                    out.triColor.push_back(mc[2]);
                }
            }
        }
    }
    // 2026-10-02: the assembler's position law (RE_assembler.md §2,
    // SetPosTransParam; WallMeshInvest corpus verification 391 Yamanote +
    // 571 Chuo models, ratios 0.99-1.00 vs the DB2 catalog bound boxes):
    //   final = raw_s16 * (ALMS.bounds[3] / 32768) + ALMS.bounds[0..2]
    // The cooked xyz carry raw/4096 — bounds[3]==8 (scale 1/4096) is the
    // ONLY case the old hardcode matched, and it occurs ZERO times in the
    // corpus, so the live oki path rendered every building 2.5-4x too
    // small. Undo the /4096 and apply the law per axis.
    if (size >= 40 && !out.tris.empty()) {
        const AlmsHeader ah = parseAlmsHeader(block, size);
        // (2026-10-04) The law's inputs are the FLOATS at +0x0c: the model's
        // bbox (verified r11ksn302s: -0.622, 4.166, 0.011, 7.231). The old
        // code reinterpreted the same bytes as uint32 -> scale 33230 and
        // offsets ~1e9 — every oki mesh landed in garbage space.
        const float scale = ah.boundsF[3] / 32768.0f;
        const float off[3] = { ah.boundsF[0], ah.boundsF[1], ah.boundsF[2] };
        // 2026-11-11: the original's scale is boundsF[3] * 0x38000100 (= 1 / 32767), ConvIndexBlock 0x3924c0 (ALMeshLoaderAms::LoadAms 0x333b08 copies the header floats
        // +0x0c .. +0x18 to mesh +0x1c .. +0x28 for ALMS versions above 1). The integers are kept (rawPos) for the world bake of the renderer (oki_bake.h); the local floats
        // below are round(round(raw * scale) + off), the vertex the bake approximates to float32 rounding.
        const bool chainOn = okiAmsEnabled() && out.rawPos.size() == out.tris.size() && !out.tris.empty() &&
                             ah.boundsF[3] > 0.0f;
        if (chainOn) {
            const float sc = amsPosScale(ah.boundsF[3]);
            out.posScale = sc;
            out.boundsExtent = ah.boundsF[3];
            for (int a = 0; a < 3; ++a) out.posOff[a] = off[a];
            out.rawValid = true;
            for (size_t k = 0; k + 2 < out.tris.size(); k += 3) {
                for (int a = 0; a < 3; ++a) {
                    volatile float pr = static_cast<float>(out.rawPos[k + a]) * sc;
                    out.tris[k + a] = pr + off[a];
                }
            }
        } else if (scale > 0.0f && scale != 1.0f / 4096.0f) {
            out.rawPos.clear();
            for (size_t k = 0; k + 2 < out.tris.size(); k += 3) {
                out.tris[k + 0] =
                    out.tris[k + 0] * 4096.0f * scale + off[0];
                out.tris[k + 1] =
                    out.tris[k + 1] * 4096.0f * scale + off[1];
                out.tris[k + 2] =
                    out.tris[k + 2] * 4096.0f * scale + off[2];
            }
        }
    }
    return out;
}

// Number of areas in a line's token table (every area pack of the line has one).
inline int okiLineAreaCount(OkiLine line) {
    return kOkiLineTokenTables[static_cast<int>(line)].areaCount;
}

// The areas the token tables covered before the full tables (Chuo 0-31, Yamanote A 0-27, Yamanote B 0-31; none on
// Osaka or Tokaido). Used only with DGF_OKI_TOKENS_LEGACY=1 (A/B against the old coverage).
inline int okiLineLegacyAreaCount(OkiLine line) {
    switch (line) {
        case OkiLine::Chuo: return 32;
        case OkiLine::YamanoteA: return 28;
        case OkiLine::YamanoteB: return 32;
        default: return 0;
    }
}

// Resolve (area, model) -> token -> AAR id (0x44 | low24) -> entry, using the
// `line`'s token table. Returns the entry pointer (into `entries`) or nullptr.
// tokenStep k >= 1: the model's variant k = the token + 8 * k (trRilRendOki EMIT_B draws assembleTable[model] + (animNo << 3), the signal heads' lit-lamp
// variants; sig_bridge.h).
inline uint32_t amsOkiToken(OkiLine line, int area, int model) {
    const OkiLineTokenTable& t = kOkiLineTokenTables[static_cast<int>(line)];
    if (area < 0 || area >= t.areaCount) return 0;
    long off = 0;
    for (int i = 0; i < area; ++i) off += t.areaSizes[i];
    if (model < 0 || model >= t.areaSizes[area]) return 0;
    return t.tokens[off + model];
}

inline const ArchiveEntry* amsOkiEntryById(const std::vector<ArchiveEntry>& entries, uint32_t id) {
    for (const auto& e : entries)
        if (e.id == id) return &e;
    return nullptr;
}

inline const ArchiveEntry* amsOkiEntry(const std::vector<ArchiveEntry>& entries,
                                       OkiLine line, int area, int model, int tokenStep = 0) {
    const uint32_t tok = amsOkiToken(line, area, model);
    if (tok == 0) return nullptr;
    return amsOkiEntryById(entries, 0x44000000u | ((tok + 8u * static_cast<uint32_t>(tokenStep)) & 0xffffffu));
}

// The OTHER ALMS meshes of a model: its ALOD object definition (the .aod entry 0x43000000 | token) lists one `MD  ` node per mesh, each carrying a MeshID property (the oki ALODs
// have exactly two node properties, ParentNodeID and MeshID: no transform, so every mesh node sits at the record's placement). The token's own .ams is the first mesh node; a model whose
// .aod is 160 bytes (instead of 84) has a second one stored as <name>_1.ams (entry id token + 1). Models with such a .aod: Yamanote B 4, Yamanote A 4, Chuo 27, Osaka 9, Tokaido 11.
// Evidence (along-route census, Yamanote 01 original frame 21852 at marker 3300 m, tools/lane/census_diff.py, local/research/route_census_2026-11-11.md): the original draws pcomg_s010_1.ams
// (316 triangles, the white 4-storey building) at the two pcomg_s010 records (-876.4, 4515.6) and (-884.3, 4534.6): the 49 triangles of its plane-D0 share have the world bounding box
// x -883.28 .. -868.55, y -3.00 .. 15.80, z 4505.67 .. 4525.62 and x -891.14 .. -876.41, z 4524.67 .. 4544.62, i.e. pcomg_s010_1.ams placed like the record (tools/lane/oki_mesh.cpp:
// -883.28 .. -868.55, -3.00 .. 15.90, 4505.67 .. 4525.62), while the port drew only pcomg_s010_0.ams (58 triangles, 10.0 x 13.2 x 17.3 m, inside it). ALOD layout of the three .aod read
// (pcomg_s010 160 bytes, pcom_h010 84 bytes): the `MD  ` tag, then nodeId, class, a 2-byte flag word and ParentNodeID, and the MeshID u32 at tag + 18 (0x00140660 / 0x00140661 / 0x001406f0);
// every id is validated against the archive's entries. Original: ALAssembleHandlerAod::LoadSub (0x2a9a64; Ghidra and Binary Ninja agree) walks ALL nodes of the ALOD
// (count = header byte 6 + (byte 7 >> 6) * 256) and creates one runtime node per record with ALNodeFactory::CreateByID(node class), parent resolved by the record's ParentNodeID: a mesh node
// per `MD  ` record, so a 160-byte .aod instantiates both meshes.
inline std::vector<uint32_t> amsOkiExtraMeshIdsTok(const std::vector<ArchiveEntry>& entries, const uint8_t* aarBytes, size_t aarSize, uint32_t tok) {
    std::vector<uint32_t> out;
    if (tok == 0) return out;
    const ArchiveEntry* aod = amsOkiEntryById(entries, 0x43000000u | (tok & 0xffffffu));
    if (!aod) return out;
    std::vector<uint8_t> p;
    try { p = extractAlarEntry(aarBytes, aarSize, *aod); } catch (...) { return out; }
    if (p.size() <= 84 || std::memcmp(p.data(), "ALOD", 4) != 0) return out;   // the single-mesh .aod is 84 bytes
    const uint32_t primary = 0x44000000u | (tok & 0xffffffu);
    for (size_t i = 16; i + 22 <= p.size(); ++i) {
        if (std::memcmp(p.data() + i, "MD  ", 4) != 0) continue;
        uint32_t mesh;
        std::memcpy(&mesh, p.data() + i + 18, 4);
        const uint32_t id = 0x44000000u | (mesh & 0xffffffu);
        if (id == primary || amsOkiEntryById(entries, id) == nullptr) continue;
        bool dup = false;
        for (uint32_t o : out) dup = dup || o == id;
        if (!dup) out.push_back(id);
    }
    return out;
}

inline std::vector<uint32_t> amsOkiExtraMeshIds(const std::vector<ArchiveEntry>& entries, const uint8_t* aarBytes, size_t aarSize, OkiLine line, int area, int model) {
    return amsOkiExtraMeshIdsTok(entries, aarBytes, aarSize, amsOkiToken(line, area, model));
}

}  // namespace dgf
