// texture_mesh.h — Texture and mesh loaders (ALTX, ALIG, TXM, ALMS, ALOD).
// Spec: spec/structs/dgf_file_format_structs.h, BLOCK_G_PROGRESSION.md G5, BLOCK_J_RENDERING.md.
// This is NEW code written against the spec, not decompiled C.
#pragma once
#include "allz.h"
#include "dat_loader.h"
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <array>
#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <string_view>
#include <vector>
#include <map>
#include <stdexcept>
#include <fstream>

namespace dgf {

// PDB MODEL PASS DECODE (areapac model catalog, G3) ──────────────────────
// The areapacNN.dat outer entry 1 is a DAT directory of PDB model records.
// Each record is {u32 boundType (=0), f32 boundBallSize} + three 8-byte
// {offset,size} pass slots at +0x08. The vertex pass (slot 1, sometimes a
// later slot) holds a variable control block followed by a quad-list
// vertex stream: rows of {f32 x, f32 y, f32 z, u32 quadFlag}; rows with
// quadFlag == 0x00008000 open a new quad that spans the next 4 rows
// (flagged corners repeat on the first two vertices of each quad, e.g.
// F,F,0,0 for the mod5 building shell). Rows between quad streams are
// attribute tiles (u16 UV/normal data) and never carry the flag word, so
// the quad scan is self-delimiting without the control-block semantics.
// GS coordinates grow +y DOWNWARD; the decoder flips y to world-up.
struct PdbPassGeometry {
    std::vector<float> xyz;       // 3 floats per vertex (meters, y up)
    std::vector<uint32_t> quads;  // 4 vertex indices per quad
    // Per-QUAD corner UVs (4 x 2 s16 per quad, GS 12.4 fixed: the raw
    // attribute tiles that follow each quad's 4 vertex rows — the u16 UV
    // tiles the quad scan used to skip; the real texture coordinates the
    // original samples the scene atlas with). Signed: negative = the
    // texture wrap (e.g. 61467 = -4069 = -4069/4096 in atlas units).
    std::vector<int16_t> quadUv;  // 8 s16 per quad
    std::vector<float> quadCell;  // 4 x {a,b} cell pairs per quad (the
                                  // strip-unwrap coords, cycle 280)

    int quadCount() const { return static_cast<int>(quads.size() / 4); }
    bool empty() const { return quads.empty(); }
};

inline PdbPassGeometry decodePdbPassGeometry(const uint8_t* pass,
                                             size_t passSize,
                                             int maxQuads = 0) {
    PdbPassGeometry g;
    if (!pass || passSize < 0x60) return g;
    constexpr uint32_t kQuadFlag = 0x00008000u;
    constexpr float kCoordLimit = 400.0f;  // meters; rejects attr-tile rows
    for (size_t i = 0x40; i + 16 <= passSize; i += 16) {
        uint32_t w = 0;
        std::memcpy(&w, pass + i + 12, 4);
        if (w != kQuadFlag) continue;      // not a quad-open row
        if (i + 64 > passSize) break;      // quad needs 4 full rows
        bool ok = true;
        for (int k = 0; k < 4; ++k) {
            const size_t r = i + 16 * static_cast<size_t>(k);
            float x = 0, y = 0, z = 0;
            std::memcpy(&x, pass + r, 4);
            std::memcpy(&y, pass + r + 4, 4);
            std::memcpy(&z, pass + r + 8, 4);
            if (x != x || y != y || z != z ||          // NaN guard
                std::fabs(x) > kCoordLimit ||
                std::fabs(y) > kCoordLimit ||
                std::fabs(z) > kCoordLimit) {
                ok = false;
                break;
            }
        }
        if (!ok) {
            i += 16;      // skip this row; keep scanning for next quad
            continue;
        }
        if (maxQuads > 0 && g.quadCount() >= maxQuads) break;
        const uint32_t base = static_cast<uint32_t>(g.xyz.size() / 3);
        for (int k = 0; k < 4; ++k) {
            const size_t r = i + 16 * static_cast<size_t>(k);
            float x = 0, y = 0, z = 0;
            std::memcpy(&x, pass + r, 4);
            std::memcpy(&y, pass + r + 4, 4);
            std::memcpy(&z, pass + r + 8, 4);
            // Converter-authored floats are y-UP with the model base at
            // y == 0 (verified: mod0 box y [0, 3.02], mod5 shell
            // [-0.40, 7.64] — the roof is positive, the base touches the
            // ground plane); store the coordinates unchanged.
            g.xyz.push_back(x);
            g.xyz.push_back(y);
            g.xyz.push_back(z);
            g.quads.push_back(base + static_cast<uint32_t>(k));
        }
        // The attribute tile immediately following the quad's 4 rows is the
        // corner-UV record: 4 x 16-byte rows, the first u16 pair of each =
        // the GS 12.4-fixed (u,v) of the quad's 4 corners (verified: the
        // mod3 tile-quad rows carry the {0,4096} corner combos). When the
        // quad sits at the pass tail (no after-window), the tile precedes
        // the quad instead (cycle 240: the pass-final quads carried the
        // zero-UV placeholder).
        size_t tile = i + 64;
        if (tile + 64 > passSize && i >= 64 + 0x40) tile = i - 64;
        if (tile + 64 <= passSize) {
            for (int k = 0; k < 4; ++k) {
                const size_t t = tile + 16 * static_cast<size_t>(k);
                int16_t u = 0, v = 0;
                float a = 0.0f, b = 0.0f;
                std::memcpy(&u, pass + t, 2);
                std::memcpy(&v, pass + t + 2, 2);
                std::memcpy(&a, pass + t + 4, 4);
                std::memcpy(&b, pass + t + 8, 4);
                g.quadUv.push_back(u);
                g.quadUv.push_back(v);
                g.quadCell.push_back(a);
                g.quadCell.push_back(b);
            }
        } else {
            for (int k = 0; k < 8; ++k) g.quadUv.push_back(0);
            for (int k = 0; k < 8; ++k) g.quadCell.push_back(0.0f);
        }
        i += 48;   // consumed rows 1..3 of this quad (row 0 consumed by the
                   // flag check above; loop ++ advances past row 3)
        if (maxQuads > 0 && g.quadCount() >= maxQuads) break;
    }
    return g;
}

// ── PDB model catalog loader ──
// areapacNN.dat file bytes (ALLZ-wrapped DAT): outer entry 1 = catalog DAT;
// each catalog entry is one PDB model record. Returns the models that carry
struct PdbCatalogModel {
    std::vector<float> xyz;       // 3 floats per vertex (meters, y up)
    std::vector<uint32_t> quads;  // 4 vertex indices per quad
    std::vector<int16_t> quadUv;  // 8 s16 per quad (GS 12.4 corner UVs)
    std::vector<float> quadCell;  // 4 x {a,b} cell pairs per quad
    // Validated in-game UV (2026-09-20, see local/research/uvderivate/):
    // the areapac `e`-section per-corner pairs ARE the local UVs (0..4096,
    // 12.4-fixed), and the final GPU s16 = perQuadCellOrigin + e·cellSize/4096
    // (separable; ~99% of seam-resolved oracle within 1 texel). quadE holds
    // 8 u16 per quad (4 corners x {e.s,e.t}); quadCellUV holds 4 i16 per quad
    // {originU,originV,cellW,cellH}. Filled by decodePdbModelCatalog from the
    // precomputed Data/pdb_uv_cells.bin (the per-quad texture cell, the ALTX
    // `bounds` rect). hasCellUV gates cookPdbModelUVs to the validated path.
    std::vector<uint16_t> quadE;     // 8 u16 per quad (c0.s,c0.t,c1.s,c1.t,c2.s,c2.t,c3.s,c3.t)
    std::vector<int16_t> quadCellUV; // 4 i16 per quad (originU,originV,cellW,cellH)
    bool hasCellUV = false;
    int catalogIndex = -1;      // the areapac catalog entry index (m); the
                                // per-quad (e,cell) table is keyed by it, and
                                // the impl's out-vector skips geometry-less
                                // models, so this (not the vector index) is
                                // the stable identity.
    float height = 0.0f;          // bbox height (m)

    // 2026-10-05 (the DB2/TDB texture decode): the pass head IS the original's
    // TDB block — {u8 flags, u8 texCount, tex-index array {u16 texIdx,
    // u16 st0, u16 st1} × texCount, ..., the DB2 at ((texCount*6+0x11)&0xff0)
    // + 0x80 when flags bit0 is clear} (TdbGetTexTag/TdbGetTexMax/
    // TdbGetModelAddress 0x196f3c/0x196f40/0x196f1c, byte-identical to the
    // ported tdb_render.h laws). The original binds textures per pass via
    // TdbTransTexAll (0x196e68): texIdx → the runtime section-texture TXM
    // table (the sectxm streams, absent from the shipped data) — so texIdx is
    // the faithful per-model texture IDENTITY, not resolvable to a plane
    // offline. Stashed here per slot 1..3 (index = slot-1) so the oki bind
    // site can apply the calibrated texIdx→plane override.
    std::array<std::vector<uint32_t>, 3> tdbTexIdx;  // per slot 1..3
    std::array<std::vector<uint32_t>, 3> tdbSt;      // {st0,st1} pairs, same order

    int quadCount() const { return static_cast<int>(quads.size() / 4); }
};

// ── Per-quad texture-cell table (Data/pdb_uv_cells.bin) ──────────────────
// One entry per (pack, model) → sorted list of (quad, 4x e.s, 4x e.t,
// originU, originV, cellW, cellH). Loaded once; decodePdbModelCatalog looks
// up (pack, model) and fills each model's per-quad quadE/quadCellUV. The
// cell is the ALTX `bounds` rect the quad's texture face occupies in the
// 4096 atlas; the e pair is the areapac local UV. See local/research/uvderivate/
// UV_DERIVATION_2026-09-20.md §10-13.
struct PdbUvCellTable {
    struct Entry {
        uint32_t quad = 0;
        uint16_t e_s[4] = {0, 0, 0, 0};
        uint16_t e_t[4] = {0, 0, 0, 0};
        int16_t originU = 0, originV = 0, cellW = 0, cellH = 0;
    };
    // Global fallback cell (see the struct comment): the most frequent
    // (originU,originV,cellW,cellH) over every entry that ALSO lies inside
    // the emitter's unclamped v-band (oV+cellH <= 3072, oU+cellW <= 4096,
    // nonzero size) — the fallback quad spans the whole cell, so a cell in
    // the clamped band would collapse to one atlas row. Computed at load.
    int16_t modalCell[4] = {0, 0, 0, 0};
    // (pack << 16 | model) -> entries (sorted by quad).
    std::map<uint32_t, std::vector<Entry>> byModel;
    bool empty() const { return byModel.empty(); }
    const Entry* find(int pack, int model, uint32_t quad) const {
        auto it = byModel.find((static_cast<uint32_t>(pack) << 16) |
                               static_cast<uint32_t>(model));
        if (it == byModel.end()) return nullptr;
        const auto& v = it->second;
        auto lo = std::lower_bound(v.begin(), v.end(), quad,
                                   [](const Entry& e, uint32_t q) { return e.quad < q; });
        if (lo == v.end() || lo->quad != quad) return nullptr;
        return &*lo;
    }
};

inline bool loadPdbUvCellTable(const std::string& path, PdbUvCellTable& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)),
                             std::istreambuf_iterator<char>());
    size_t p = 0;
    auto rd = [&](auto& v) -> bool {
        const size_t n = sizeof(v);
        if (p + n > raw.size()) return false;
        std::memcpy(&v, raw.data() + p, n);
        p += n;
        return true;
    };
    uint32_t modelCount = 0;
    if (!rd(modelCount) || modelCount > 100000) return false;
    for (uint32_t i = 0; i < modelCount; ++i) {
        uint16_t pack = 0, model = 0;
        uint32_t n = 0;
        if (!rd(pack) || !rd(model) || !rd(n) || n > 100000) return false;
        auto& vec = out.byModel[(static_cast<uint32_t>(pack) << 16) | model];
        vec.reserve(n);
        for (uint32_t q = 0; q < n; ++q) {
            PdbUvCellTable::Entry e;
            if (!rd(e.quad)) return false;
            for (int k = 0; k < 4; ++k) if (!rd(e.e_s[k])) return false;
            for (int k = 0; k < 4; ++k) if (!rd(e.e_t[k])) return false;
            if (!rd(e.originU) || !rd(e.originV) || !rd(e.cellW) || !rd(e.cellH))
                return false;
            vec.push_back(e);
        }
    }
    // Global modal cell over all entries (the fallback region, see the
    // struct comment).
    {
        std::map<std::array<int16_t, 4>, int> cellCount;
        for (const auto& kv : out.byModel) {
            for (const auto& e : kv.second) {
                std::array<int16_t, 4> key = {e.originU, e.originV, e.cellW,
                                              e.cellH};
                if (key == std::array<int16_t, 4>{0, 0, 0, 0}) continue;
                if (e.cellW <= 0 || e.cellH <= 0) continue;
                if (e.originV + e.cellH > 3072 || e.originU + e.cellW > 4096)
                    continue;
                ++cellCount[key];
            }
        }
        int best = 0;
        for (const auto& kv : cellCount)
            if (kv.second > best) {
                best = kv.second;
                out.modalCell[0] = kv.first[0];
                out.modalCell[1] = kv.first[1];
                out.modalCell[2] = kv.first[2];
                out.modalCell[3] = kv.first[3];
            }
    }
    return true;
}

// Process-wide cell table, loaded once (main.cpp) before the area-pack
// decode. Empty when the file is absent -> the impl falls back to the
// legacy quadUv path (no behavioural change).
inline PdbUvCellTable& pdbUvCellTable() {
    static PdbUvCellTable t;
    return t;
}

// 2026-10-06 (366i progress 44): the TDB-ONLY light parse for the wall
// bridge — the wall's block needs the per-model {texIdx, st0, st1}
// entries BEFORE the full catalog decode (the main.cpp's wall block
// precedes the catalog declaration). Returns [mid] → the slot-1 TDB
// arrays (the same law as decodePdbModelCatalog's slot loop, the no
// quad/vertex decode).
inline std::map<uint32_t, PdbCatalogModel> decodePdbModelTdbOnly(
    const uint8_t* file, size_t fileSize, uint32_t maxModels = 0) {
    std::map<uint32_t, PdbCatalogModel> out;
    if (!file || fileSize < 8) return out;
    std::vector<uint8_t> outerRaw = allzDecompress(file, fileSize);
    if (outerRaw.size() < 8) return out;
    DatContainer outer = parseDat(outerRaw.data(), outerRaw.size());
    if (outer.entryCount < 2) return out;
    std::vector<uint8_t> catalogRaw = outer.getEntryData(1);
    if (catalogRaw.size() < 8) return out;
    DatContainer catalog = parseDat(catalogRaw.data(), catalogRaw.size());
    for (uint32_t m = 0;
         m < catalog.entryCount && (maxModels == 0 || m < maxModels); ++m) {
        std::vector<uint8_t> rec = catalog.getRawData(m);
        if (rec.size() < 0x30) continue;
        PdbCatalogModel model;
        for (int slot = 1; slot <= 3; ++slot) {
            uint32_t toff = 0, tsz = 0;
            std::memcpy(&toff, rec.data() + 0x08 + slot * 8, 4);
            std::memcpy(&tsz, rec.data() + 0x0c + slot * 8, 4);
            if (tsz == 0 || toff > rec.size() || tsz > rec.size() - toff)
                continue;
            const uint8_t* tdb = rec.data() + toff;
            const uint8_t texCount = tdb[1];
            if (texCount == 0 || texCount > 64) continue;
            if (2 + static_cast<size_t>(texCount) * 6 > tsz) continue;
            auto& idxs = model.tdbTexIdx[slot - 1];
            auto& sts = model.tdbSt[slot - 1];
            for (int k = 0; k < texCount; ++k) {
                const uint8_t* e = tdb + 2 + static_cast<size_t>(k) * 6;
                uint16_t texIdx = 0, st0 = 0, st1 = 0;
                std::memcpy(&texIdx, e, 2);
                std::memcpy(&st0, e + 2, 2);
                std::memcpy(&st1, e + 4, 2);
                idxs.push_back(texIdx);
                sts.push_back(st0);
                sts.push_back(st1);
            }
        }
        out.emplace(m, std::move(model));
    }
    return out;
}

inline std::vector<PdbCatalogModel> decodePdbModelCatalog(
    const uint8_t* file, size_t fileSize, size_t maxModels = 0,
    int maxQuadsPerModel = 0, int pack = -1) {
    std::vector<PdbCatalogModel> out;
    if (!file || fileSize < 8) return out;
    std::vector<uint8_t> outerRaw = allzDecompress(file, fileSize);
    if (outerRaw.size() < 8) return out;
    DatContainer outer = parseDat(outerRaw.data(), outerRaw.size());
    if (outer.entryCount < 2) return out;
    std::vector<uint8_t> catalogRaw = outer.getEntryData(1);
    if (catalogRaw.size() < 8) return out;
    DatContainer catalog = parseDat(catalogRaw.data(), catalogRaw.size());
    for (uint32_t m = 0; m < catalog.entryCount; ++m) {
        if (maxModels > 0 && out.size() >= maxModels) break;
        std::vector<uint8_t> rec = catalog.getRawData(m);
        if (rec.size() < 0x30) continue;
        // bound type at +0x00, bound ball size at +0x04; pass pairs +0x08.
        PdbCatalogModel model;
        // 2026-10-05 (the DB2/TDB texture decode): each pass's head = the
        // TDB block; its tex-index array = the original's per-pass texture
        // binding (TdbTransTexAll 0x196e68). texCount = byte[1]; entries =
        // {u16 texIdx, u16 st0, u16 st1} at byte[2], 6-byte stride.
        for (int slot = 1; slot <= 3; ++slot) {
            uint32_t toff = 0, tsz = 0;
            std::memcpy(&toff, rec.data() + 0x08 + slot * 8, 4);
            std::memcpy(&tsz, rec.data() + 0x0c + slot * 8, 4);
            if (tsz == 0 || toff > rec.size() || tsz > rec.size() - toff)
                continue;
            const uint8_t* tdb = rec.data() + toff;
            const uint8_t texCount = tdb[1];
            if (texCount == 0 || texCount > 64) continue;
            if (2 + static_cast<size_t>(texCount) * 6 > tsz) continue;
            auto& idxs = model.tdbTexIdx[slot - 1];
            auto& sts = model.tdbSt[slot - 1];
            idxs.reserve(texCount);
            sts.reserve(texCount * 2);
            for (int k = 0; k < texCount; ++k) {
                const uint8_t* e = tdb + 2 + static_cast<size_t>(k) * 6;
                uint16_t texIdx = 0, st0 = 0, st1 = 0;
                std::memcpy(&texIdx, e, 2);
                std::memcpy(&st0, e + 2, 2);
                std::memcpy(&st1, e + 4, 2);
                idxs.push_back(texIdx);
                sts.push_back(st0);
                sts.push_back(st1);
            }
        }
        float lo = 1e9f, hi = -1e9f;
        bool got = false;
        for (int slot = 1; slot <= 3; ++slot) {
            uint32_t off = 0, sz = 0;
            std::memcpy(&off, rec.data() + 0x08 + slot * 8, 4);
            std::memcpy(&sz, rec.data() + 0x0c + slot * 8, 4);
            if (sz == 0 || off > rec.size() || sz > rec.size() - off) continue;
            PdbPassGeometry g =
                decodePdbPassGeometry(rec.data() + off, sz, maxQuadsPerModel);
            if (g.empty()) continue;
            model.xyz = std::move(g.xyz);
            model.quads = std::move(g.quads);
            model.quadUv = std::move(g.quadUv);
            model.quadCell = std::move(g.quadCell);
            for (size_t v = 0; v + 2 < model.xyz.size(); v += 3) {
                lo = std::min(lo, model.xyz[v + 1]);
                hi = std::max(hi, model.xyz[v + 1]);
            }
            got = true;
            break;
        }
        if (!got) continue;
        model.catalogIndex = static_cast<int>(m);
        // Fill the validated per-quad (e, cell) from the precomputed table,
        // keyed by (pack, catalog-model-index m). Each quad index q maps to a
        // table entry; the e pairs + cell rect let cookPdbModelUVs emit
        // final_uv = cellOrigin + e·cellSize/4096 (the original's load-time
        // atlas composition). No-op when the table is empty or pack < 0.
        if (pack >= 0) {
            PdbUvCellTable& t = pdbUvCellTable();
            if (!t.empty()) {
                const int qn = model.quadCount();
                model.quadE.resize(qn * 8, 0);
                model.quadCellUV.resize(qn * 4, 0);
                int filled = 0;
                for (int q = 0; q < qn; ++q) {
                    // The table is keyed by the CATALOG ENTRY INDEX m (stable,
                    // independent of the decode's model-skip order) — NOT the
                    // out-vector index, which drifts between the dumper and
                    // this decode.
                    const PdbUvCellTable::Entry* e = t.find(pack, (int)m, (uint32_t)q);
                    if (!e) continue;
                    uint16_t* es = &model.quadE[q * 8];
                    int16_t* cc = &model.quadCellUV[q * 4];
                    for (int k = 0; k < 4; ++k) { es[k * 2 + 0] = e->e_s[k]; es[k * 2 + 1] = e->e_t[k]; }
                    cc[0] = e->originU; cc[1] = e->originV; cc[2] = e->cellW; cc[3] = e->cellH;
                    ++filled;
                }
                if (filled > 0) model.hasCellUV = true;
            }
        }
        model.height = (hi > lo) ? (hi - lo) : 0.0f;
        out.push_back(std::move(model));
    }
    return out;
}

// decodePdbModelCatalog indexed by the RAW catalog entry: out[m] is catalog entry m, and an entry whose geometry
// does not decode stays an empty PdbCatalogModel. The oki records (OkiModelTable remap), the oki token tables
// (sized by the raw entry count) and the UV-cell table all use the raw index. decodePdbModelCatalog drops the
// undecodable entries and compacts the vector, so every model after a drop lands on the wrong index (the Osaka
// packs drop 1-8 entries each, from the first few indices on). maxModels > 0 keeps the compacted behaviour.
inline std::vector<PdbCatalogModel> decodePdbModelCatalogRaw(
    const uint8_t* file, size_t fileSize, size_t maxModels = 0,
    int maxQuadsPerModel = 0, int pack = -1) {
    if (maxModels > 0)
        return decodePdbModelCatalog(file, fileSize, maxModels, maxQuadsPerModel, pack);
    std::vector<PdbCatalogModel> dense =
        decodePdbModelCatalog(file, fileSize, 0, maxQuadsPerModel, pack);
    if (!file || fileSize < 8) return dense;
    std::vector<uint8_t> outerRaw = allzDecompress(file, fileSize);
    if (outerRaw.size() < 8) return dense;
    DatContainer outer = parseDat(outerRaw.data(), outerRaw.size());
    if (outer.entryCount < 2) return dense;
    std::vector<uint8_t> catalogRaw = outer.getEntryData(1);
    if (catalogRaw.size() < 8) return dense;
    const uint32_t rawCount =
        parseDat(catalogRaw.data(), catalogRaw.size()).entryCount;
    std::vector<PdbCatalogModel> out(rawCount);
    for (uint32_t m = 0; m < rawCount; ++m)
        out[m].catalogIndex = static_cast<int>(m);
    for (auto& d : dense) {
        const int m = d.catalogIndex;
        if (m >= 0 && static_cast<uint32_t>(m) < rawCount)
            out[static_cast<size_t>(m)] = std::move(d);
    }
    return out;
}

// Cook a PDB quad model into LOCAL-space triangle soup for the ambient
// object cache. The PDB stores quad corners as (a,b,d,c) perimeter: a and d
// are OPPOSITE corners, so the diagonal is a-d (not a-c) — each quad becomes
// two triangles (a,b,d)+(a,d,c). The standard (a,b,c)+(a,c,d) split used the
// a-c diagonal and sheared every quad into the crossed-triangle flank soup.
inline std::vector<float> cookPdbModelTriangles(const PdbCatalogModel& m,
                                                int maxTris = 0) {
    std::vector<float> out;
    if (m.quads.size() % 4 != 0) return out;
    const size_t vcount = m.xyz.size() / 3;
    for (size_t q = 0; q + 3 < m.quads.size(); q += 4) {
        if (maxTris > 0 &&
            static_cast<int>(out.size() / 9) >= maxTris) {
            break;
        }
        const uint32_t a = m.quads[q + 0];
        const uint32_t b = m.quads[q + 1];
        const uint32_t c = m.quads[q + 2];
        const uint32_t d = m.quads[q + 3];
        if (a >= vcount || b >= vcount || c >= vcount || d >= vcount) continue;
        if (a == b || a == c || a == d || b == c || b == d || c == d) continue;
        const uint32_t tris[6] = {a, b, d, a, d, c};
        for (uint32_t vi : tris) {
            out.push_back(m.xyz[3 * vi + 0]);
            out.push_back(m.xyz[3 * vi + 1]);
            out.push_back(m.xyz[3 * vi + 2]);
        }
    }
    return out;
}

// Cook the matching per-vertex UV soup for cookPdbModelTriangles' output:
// the same triangle expansion order (0,1,2)+(0,2,3) per quad, emitting 2
// floats per cooked vertex. The corner UVs are emitted as raw ATLAS-TEXEL
// floats (the s16 value verbatim; a signed value = the texture wrap) — the
// by the actual scene-atlas dimensions, which differ per line/pack.
inline std::vector<float> cookPdbModelUVs(const PdbCatalogModel& m,
                                          int maxTris = 0) {
    std::vector<float> out;
    if (m.quads.size() % 4 != 0) return out;
    // Validated in-game UV (2026-09-20, §10-13): final = perQuadCellOrigin +
    // e·cellSize/4096, emitted in RAW ATLAS-TEXEL units (the draw divides by
    // sceneTexW_/texH). Same (a,b,d)+(a,d,c) tri expansion as
    // cookPdbModelTriangles, so the 6 cooked vertices map to corners
    // 0,1,3,0,3,2. Applies to every model that has the (pack, cell-table)
    // buffers, entry or not.
    //
    // Fallback (2026-09-21): a quad with no table entry (the zero cell) —
    // including every quad of a model with no entry at all — spans the whole
    // fallback cell: the model's own modal cell (safe-band-first) when it has
    // entries, else the table's global fallback cell (the most frequent
    // in-band region, computed at load). The previous behaviours were the
    // defect sources: missing quads sampled the single atlas texel (0,0) —
    // flat grey patches — and models with no table entry fell through to the
    // legacy quadUv raw-s16 (a misparse of neighbour position floats,
    // u ∈ [-32743..26912]) REPEAT-wrapped across the whole atlas — the
    // shattered black/white centre track and the right-side black voids.
    if (m.quads.size() >= 4 &&
        m.quadCellUV.size() == (m.quads.size() / 4) * 4 &&
        m.quadE.size() == (m.quads.size() / 4) * 8) {
        const size_t vcount = m.xyz.size() / 3;
        const size_t qn = m.quads.size() / 4;
        // The model's modal cells (the fallback for its missing quads):
        // most-frequent nonzero cell, and its safe-band variant.
        int16_t modelModal[4] = {0, 0, 0, 0};
        int16_t modelModalSafe[4] = {0, 0, 0, 0};
        {
            std::map<std::array<int16_t, 4>, int> counts;
            for (size_t q = 0; q < qn; ++q) {
                std::array<int16_t, 4> key = {
                    m.quadCellUV[q * 4 + 0], m.quadCellUV[q * 4 + 1],
                    m.quadCellUV[q * 4 + 2], m.quadCellUV[q * 4 + 3]};
                if (key == std::array<int16_t, 4>{0, 0, 0, 0}) continue;
                ++counts[key];
            }
            int best = 0, bestSafe = 0;
            for (const auto& kv : counts) {
                if (kv.second > best) {
                    best = kv.second;
                    for (int k = 0; k < 4; ++k) modelModal[k] = kv.first[k];
                }
                const bool safe =
                    kv.first[2] > 0 && kv.first[3] > 0 &&
                    kv.first[0] + kv.first[2] <= 4096 &&
                    kv.first[1] + kv.first[3] <= 3072;
                if (safe && kv.second > bestSafe) {
                    bestSafe = kv.second;
                    for (int k = 0; k < 4; ++k) modelModalSafe[k] = kv.first[k];
                }
            }
        }
        const PdbUvCellTable& t = pdbUvCellTable();
        // (2026-10-03) Default ON: the buildings show facade detail with
        // the quadUv pass-through vs the flat gray modal fallback (the
        // pvDN capture). DGF_QUADUV_DIRECT=0 restores the fallback.
        static const bool useQuadUvDirect = [] {
            const char* e = std::getenv("DGF_QUADUV_DIRECT");
            return !e || e[0] != '0';
        }();
        int cooked = 0;
        for (size_t q = 0; q + 3 < m.quads.size(); q += 4) {
            if (maxTris > 0 && cooked >= maxTris) break;
            const uint32_t a = m.quads[q + 0], b = m.quads[q + 1];
            const uint32_t c = m.quads[q + 2], d = m.quads[q + 3];
            if (a >= vcount || b >= vcount || c >= vcount || d >= vcount) continue;
            if (a == b || a == c || a == d || b == c || b == d || c == d) continue;
            const size_t qi = q / 4;
            if (qi * 8 + 8 > m.quadE.size() || qi * 4 + 4 > m.quadCellUV.size())
                continue;
            const int16_t* cc = &m.quadCellUV[qi * 4];
            const uint16_t* es = &m.quadE[qi * 8];
            const float oU = cc[0], oV = cc[1], cW = cc[2], cH = cc[3];
            auto T = [&](float u, float v) {
                out.push_back(u);
                out.push_back(v);
            };
            if (oU || oV || cW || cH) {
                // Validated cell: final = origin + e·cellSize/4096.
                // (2026-10-04) The e pairs are the areapac LOCAL texels with
                // PS2 REPEAT semantics — the raw u16 values wrap past the
                // cell (the model-61 quad 6 carries e_s = 4096 exactly: the
                // direct scale spilled a full cell width into the neighbour
                // tile = the noisy right-side ground panels). Wrap the e
                // per cell before scaling.
                auto Te = [&](int k) {
                    const float eS =
                        (float)(es[k * 2 + 0] % 4096u) * cW / 4096.0f;
                    const float eT =
                        (float)(es[k * 2 + 1] % 4096u) * cH / 4096.0f;
                    T(oU + eS, oV + eT);
                };
                Te(0); Te(1); Te(3); Te(0); Te(3); Te(2);   // (a,b,d)+(a,d,c)
                        } else if (useQuadUvDirect && m.quadUv.size() >= (qi + 1) * 8) {
                // (2026-10-03) QUADUV DIRECT: the cell table has no entry
                // for this model - pass the quadUv raw s16 values through
                // as texel/4096 with the wrap (the addendum 140 REPEAT
                // theory: the values ARE the shipped texel coordinates).
                auto Tq = [&](int corner) {
                    // (2026-10-03) /4096 + the draw's wrap = the best A/B
                    // (the buildings show the facade structure, the pvDN).
                    // The wrapped-texel variant loses the buildings (the
                    // v lands past the plane's content area). The
                    // per-plane content window = the future calibration.
                    float u = (float)(uint16_t)m.quadUv[qi * 8 + corner * 2 + 0]
                              / 4096.0f;
                    float v = (float)(uint16_t)m.quadUv[qi * 8 + corner * 2 + 1]
                              / 4096.0f;
                    T(u, v);
                };
                Tq(0); Tq(1); Tq(3); Tq(0); Tq(3); Tq(2);
            }
            cooked += 2;
        }
        return out;
    }
    // DGF_CELL_UV (A/B, cycle 280): the {a,b} cell pairs as the texture
    // addresses — u-texel = a-cell x 64, v-texel = b-cell x 64 (the
    // 64-texel cells of the 4096 square) — the buildings' strip layout.
    if (const char* cu = std::getenv("DGF_CELL_UV")) {
        if (cu[0] != '0' && !m.quadCell.empty()) {
            std::vector<float> cellOut;
            const size_t qn = m.quads.size() / 4;
            const size_t cn = m.quadCell.size() / 8;
            const size_t n = std::min(qn, cn);
            for (size_t q = 0; q < n; ++q) {
                if (maxTris > 0 && static_cast<int>(cellOut.size() / 2) >=
                                       maxTris * 2)
                    break;
                const float* cell = &m.quadCell[q * 8];
                for (int k = 0; k < 4; ++k) {
                    cellOut.push_back(cell[k * 2 + 0] * 64.0f);
                    cellOut.push_back(cell[k * 2 + 1] * 64.0f);
                }
                cellOut.push_back(cell[0] * 64.0f);
                cellOut.push_back(cell[1] * 64.0f);
                cellOut.push_back(cell[4] * 64.0f);
                cellOut.push_back(cell[5] * 64.0f);
            }
            return cellOut;
        }
    }
    if (m.quadUv.size() < 8) return out;
    const size_t vcount = m.xyz.size() / 3;
    int cooked = 0;
    for (size_t q = 0; q + 3 < m.quads.size(); q += 4) {
        if (maxTris > 0 && cooked >= maxTris) break;
        const uint32_t a = m.quads[q + 0];
        const uint32_t b = m.quads[q + 1];
        const uint32_t c = m.quads[q + 2];
        const uint32_t d = m.quads[q + 3];
        if (a >= vcount || b >= vcount || c >= vcount || d >= vcount) continue;
        if (a == b || a == c || a == d || b == c || b == d || c == d) continue;
        const size_t uvq = (q / 4) * 8;
        if (uvq + 8 > m.quadUv.size()) continue;
        auto T = [&](int16_t u, int16_t v) {
            out.push_back(static_cast<float>(u));
            out.push_back(static_cast<float>(v));
        };
        // The PDB stores quad corners as (a,b,d,c) perimeter: a and d are
        // OPPOSITE corners, so the diagonal is a-d (not a-c). The UV order
        // follows the same (a,b,d)+(a,d,c) split as cookPdbModelShaded so the
        // texture corners stay in sync with the geometry.
        T(m.quadUv[uvq + 0], m.quadUv[uvq + 1]);
        T(m.quadUv[uvq + 2], m.quadUv[uvq + 3]);
        T(m.quadUv[uvq + 6], m.quadUv[uvq + 7]);
        T(m.quadUv[uvq + 0], m.quadUv[uvq + 1]);
        T(m.quadUv[uvq + 6], m.quadUv[uvq + 7]);
        T(m.quadUv[uvq + 4], m.quadUv[uvq + 5]);
        cooked += 2;
    }
    return out;
}

// Vu0-lit shading equivalent (item 4, 2026-08-13o): pre-shade each cooked
// vertex with the face-normal lambert against a fixed sun, folded into the
// flat-color path as per-vertex RGB (no per-frame light uniforms). The
// original's VU0 lighting darkens the shadowed faces (the G21 porch delta:
// the clean room ran +20 luma bright/grey vs the original's shadowed grade).
// The produced soup is 6 floats/vertex: {x,y,z, r,g,b} in the SAME triangle
// expansion order as cookPdbModelTriangles. |dot| keeps both faces lit (the
// double-sided wall normals the authored rows carry).
inline std::vector<float> cookPdbModelShaded(const PdbCatalogModel& m,
                                             int maxTris = 0) {
    std::vector<float> out;
    if (m.quads.size() % 4 != 0) return out;
    const size_t vcount = m.xyz.size() / 3;
    if (vcount == 0) return out;
    // The authored light (BLOCK_J, lightdef 0x5c8a00 decoded 2026-08-13):
    // direction (-0.31, -0.357, -0.88) normalized (illumination toward the
    // scene = the negated), colors 0.48/0.84/0.733 — set once at startup,
    // never modified. The clean room shades with the toward-light vector
    // and a slightly stronger facet ratio (the original's shadowed grade).
    static const float kLight[3] = {0.31f, 0.357f, 0.88f};
    static const float kDiff = 0.28f;
    // Ambient floor: the lightdef ambient is runtime-filled from the
    // per-env lightinfo (G22 boundary; the file carries no day slot), so
    // the scalar 0.72 grey stays the default, tunable via DGF_AMBIENT
    // "r,g,b" for A/B sweeps toward the footage's warm far band.
    const std::array<float,3> kAmb0 = [] {
        const char* e = std::getenv("DGF_AMBIENT");
        if (e) { float a, b, c; if (std::sscanf(e, "%f,%f,%f", &a, &b, &c) == 3)
            return std::array<float,3>{a, b, c}; }
        return std::array<float,3>{0.92f, 0.92f, 0.92f};
    }();
    // Per-VERTEX normals (the VU0 smooth light): accumulate the face
    // normals over every incident quad corner, then normalize. The banded
    // per-face flat shading turned the scene into high-frequency noise.
    std::vector<float> acc(3 * vcount, 0.0f);
    std::vector<char> touched(vcount, 0);
    auto faceNormal = [&](const float* pa, const float* pb, const float* pc,
                          float n[3]) {
        float ux = pb[0] - pa[0], uy = pb[1] - pa[1], uz = pb[2] - pa[2];
        float vx = pc[0] - pa[0], vy = pc[1] - pa[1], vz = pc[2] - pa[2];
        n[0] = uy * vz - uz * vy;
        n[1] = uz * vx - ux * vz;
        n[2] = ux * vy - uy * vx;
    };
    for (size_t q = 0; q + 3 < m.quads.size(); q += 4) {
        const uint32_t a = m.quads[q + 0];
        const uint32_t b = m.quads[q + 1];
        const uint32_t c = m.quads[q + 2];
        const uint32_t d = m.quads[q + 3];
        if (a >= vcount || b >= vcount || c >= vcount || d >= vcount) continue;
        if (a == b || a == c || a == d || b == c || b == d || c == d) continue;
        float n[3];
        faceNormal(&m.xyz[3 * a], &m.xyz[3 * b], &m.xyz[3 * c], n);
        const uint32_t corners[4] = {a, b, c, d};
        for (uint32_t ci : corners) {
            acc[3 * ci + 0] += n[0];
            acc[3 * ci + 1] += n[1];
            acc[3 * ci + 2] += n[2];
            touched[ci] = 1;
        }
    }
    int cooked = 0;
    for (size_t q = 0; q + 3 < m.quads.size(); q += 4) {
        if (maxTris > 0 && cooked >= maxTris) break;
        const uint32_t a = m.quads[q + 0];
        const uint32_t b = m.quads[q + 1];
        const uint32_t c = m.quads[q + 2];
        const uint32_t d = m.quads[q + 3];
        if (a >= vcount || b >= vcount || c >= vcount || d >= vcount) continue;
        if (a == b || a == c || a == d || b == c || b == d || c == d) continue;
        auto V = [&](uint32_t vi, const float* p) {
            float nx = acc[3 * vi + 0], ny = acc[3 * vi + 1],
                  nz = acc[3 * vi + 2];
            const float nl = std::sqrt(nx * nx + ny * ny + nz * nz) + 1e-6f;
            nx /= nl; ny /= nl; nz /= nl;
            float dd = nx * kLight[0] + ny * kLight[1] + nz * kLight[2];
            // DGF_LIT_SIGNED (A/B, cycle 354): the double-sided abs -------------------------------------------------
            // was the R-side's residual light (the smol: the R should drop
            // toward ~62 with the signed); the signed clamps the negative
            // faces to the ambient.
            static const bool litSigned = [] {
                const char* e = std::getenv("DGF_LIT_SIGNED");
                return e && e[0] == '1';
            }();
            if (dd < 0.0f) {
                if (litSigned) dd = 0.0f;
                else dd = -dd;
            }
            // The authored light COLOUR (the decompile note above: the
            // lighting is "colors 0.48/0.84/0.733 set once at startup,
            // never modified") scales the DIFFUSE term per channel. The
            // prior cook wrote one scalar `s` to all three channels — a
            const float s0 = kAmb0[0] + kDiff * dd * 0.48f;
            const float s1 = kAmb0[1] + kDiff * dd * 0.84f;
            const float s2 = kAmb0[2] + kDiff * dd * 0.733f;
            out.push_back(p[0]); out.push_back(p[1]); out.push_back(p[2]);
            out.push_back(s0); out.push_back(s1); out.push_back(s2);
        };
        // The PDB stores quad corners as (a,b,d,c) perimeter: a and d are
        // OPPOSITE corners, so the diagonal is a-d (not a-c). The standard
        // (a,b,c)+(a,c,d) split used the a-c diagonal and sheared every quad
        // into the crossed-triangle flank soup; (a,b,d)+(a,d,c) splits along
        // the correct a-d diagonal (the original's trRilRendQuad).
        V(a, &m.xyz[3 * a]); V(b, &m.xyz[3 * b]); V(d, &m.xyz[3 * d]);
        V(a, &m.xyz[3 * a]); V(d, &m.xyz[3 * d]); V(c, &m.xyz[3 * c]);
        cooked += 2;
    }
    (void)touched;
    return out;
}

}  // namespace dgf

namespace dgf {

// PDB model records contain a four-entry DatGetTag-style pair array at +0x08;
// they do not begin with a standalone DAT magic/count header. PdbRendModelWin
// selects slots 1..3; slot 0 is the bound/header block. Keep the target-image
// offsets and sizes as file-relative tokens until a caller applies pointer
// fixup.
struct PdbModelPassSlot {
    uint32_t offset = 0;
    uint32_t size = 0;

    bool empty() const { return size == 0; }
};

struct PdbModelRecordDirectory {
    uint32_t entryCount = 0;
    std::vector<PdbModelPassSlot> slots;
};

inline PdbModelRecordDirectory parsePdbModelRecordDirectory(
    const uint8_t* data, size_t dataSize) {
    constexpr size_t kPairArrayOffset = 0x08;
    constexpr size_t kEntryCount = 4;
    if (dataSize < kPairArrayOffset + kEntryCount * sizeof(PdbModelPassSlot)) {
        throw std::runtime_error("PDB model: truncated pass pair array");
    }
    PdbModelRecordDirectory result;
    result.entryCount = kEntryCount;
    result.slots.reserve(kEntryCount);
    for (size_t i = 0; i < kEntryCount; ++i) {
        PdbModelPassSlot slot;
        const size_t entryOffset = kPairArrayOffset + i * sizeof(PdbModelPassSlot);
        std::memcpy(&slot.offset, data + entryOffset, sizeof(slot.offset));
        std::memcpy(&slot.size, data + entryOffset + sizeof(slot.offset), sizeof(slot.size));
        if (slot.offset > dataSize || slot.size > dataSize - slot.offset) {
            throw std::runtime_error("PDB model: pass slot out of bounds");
        }
        result.slots.push_back(slot);
    }
    return result;
}

// ── PDB/TDB render-pass envelope ──
// PDB model records expose a DatGetTag-style four-entry pointer/size pair
// array at +0x08 (the outer car_pdb.dat file is the recursive DAT container).
// PdbRendModelWin renders pass slots 1..3; each non-empty pass is handed to
// TdbRendModel*, which skips this small envelope before queuing the raw DB2
// payload. This is distinct from the AMS mesh container and intentionally does
// not guess the GS/GIF vertex layout inside the payload.
struct PdbPassEnvelope {
    uint8_t flags = 0;             // +0x00; bit 0 adds a fixed 0x80 bytes
    uint8_t sizeScale = 0;         // +0x01; contributes six bytes per unit
    size_t headerSize = 0;
    std::vector<uint8_t> header;
    std::vector<uint8_t> payload;
};

inline PdbPassEnvelope parsePdbPassEnvelope(const uint8_t* data, size_t dataSize) {
    if (dataSize < 2) {
        throw std::runtime_error("PDB pass: too small for envelope header");
    }
    PdbPassEnvelope result;
    result.flags = data[0];
    result.sizeScale = data[1];
    result.headerSize = (static_cast<size_t>(result.sizeScale) * 6u + 0x11u) & 0xff0u;
    if ((result.flags & 1u) != 0) {
        result.headerSize += 0x80u;
    }
    if (result.headerSize > dataSize) {
        throw std::runtime_error("PDB pass: envelope header exceeds payload");
    }
    result.header.assign(data, data + result.headerSize);
    result.payload.assign(data + result.headerSize, data + dataSize);
    return result;
}

// ── ALTX texture container (.atx extension, magic 0x58544C41 = "ALTX") ──
// DGF_ALTX_Header (12 bytes):
//   +0x00: magic (uint32, 0x58544C41)
//   +0x04: descriptor_offset_mode (uchar)
//   +0x05: image_source_flags (uchar)
//   +0x06: child_descriptor_count (ushort)
//   +0x08: image_data_offset (uint32)
// DGF_ALTX_DescriptorHeader (8 bytes): resource_id, bounds_count, flags
// One .atx file bundles multiple texture resources, each described by its own descriptor.

static constexpr uint32_t kAltxMagic = 0x58544C41;  // "ALTX" little-endian

struct AltxHeader {
    uint32_t magic;
    uint8_t  descriptorOffsetMode;
    uint8_t  imageSourceFlags;
    uint16_t childDescriptorCount;
    uint32_t imageDataOffset;
};

struct AltxDescriptorHeader {
    uint32_t resourceId;
    uint16_t boundsCount;   // or width/height depending on mode
    uint16_t flags;
};

inline AltxHeader parseAltxHeader(const uint8_t* data, size_t dataSize) {
    if (dataSize < 12) throw std::runtime_error("ALTX: too small");
    AltxHeader h;
    std::memcpy(&h.magic, data, 4);
    h.descriptorOffsetMode = data[4];
    h.imageSourceFlags = data[5];
    std::memcpy(&h.childDescriptorCount, data + 6, 2);
    std::memcpy(&h.imageDataOffset, data + 8, 4);
    return h;
}

// ── KTX v1 ETC texture container ──
// ALKtxImageHandler::HeaderCheck (0x3d1100) accepts the standard Khronos KTX
// v1 identifier. Its Load (0x3d1164) reads the standard glInternalFormat at
// +0x1c and accepts only GL_ETC1_RGB8_OES (0x8d64), then passes a fixed stream
// offset of 0x44 to ALImageImp::SetDataStream. The handler does not derive that
// offset from bytesOfKeyValueData, so retain both the standard field and the
// native offset rather than normalizing them together.

static constexpr uint8_t kKtxV1Identifier[12] = {
    0xab, 0x4b, 0x54, 0x58, 0x20, 0x31, 0x31, 0xbb,
    0x0d, 0x0a, 0x1a, 0x0a
};
static constexpr uint32_t kKtxEtc1Rgb8Oes = 0x8d64;

struct KtxV1Header {
    uint32_t endianness = 0;             // +0x0c, normally 0x04030201
    uint32_t glType = 0;                 // +0x10
    uint32_t glTypeSize = 0;             // +0x14
    uint32_t glFormat = 0;               // +0x18
    uint32_t glInternalFormat = 0;       // +0x1c
    uint32_t glBaseInternalFormat = 0;   // +0x20
    uint32_t pixelWidth = 0;             // +0x24
    uint32_t pixelHeight = 0;            // +0x28
    uint32_t pixelDepth = 0;             // +0x2c
    uint32_t numberOfArrayElements = 0;  // +0x30
    uint32_t numberOfFaces = 0;          // +0x34
    uint32_t numberOfMipmapLevels = 0;   // +0x38
    uint32_t bytesOfKeyValueData = 0;    // +0x3c
    size_t nativeImageSectionOffset = 0x44;
    std::vector<uint8_t> rawHeader;

    bool nativeEtc1Supported() const { return glInternalFormat == kKtxEtc1Rgb8Oes; }
};

inline KtxV1Header parseKtxV1Header(const uint8_t* data, size_t dataSize) {
    if (dataSize < 64) throw std::runtime_error("KTX: truncated v1 header");
    if (std::memcmp(data, kKtxV1Identifier, sizeof(kKtxV1Identifier)) != 0) {
        throw std::runtime_error("KTX: invalid v1 identifier");
    }
    KtxV1Header h;
    std::memcpy(&h.endianness, data + 0x0c, 4);
    std::memcpy(&h.glType, data + 0x10, 4);
    std::memcpy(&h.glTypeSize, data + 0x14, 4);
    std::memcpy(&h.glFormat, data + 0x18, 4);
    std::memcpy(&h.glInternalFormat, data + 0x1c, 4);
    std::memcpy(&h.glBaseInternalFormat, data + 0x20, 4);
    std::memcpy(&h.pixelWidth, data + 0x24, 4);
    std::memcpy(&h.pixelHeight, data + 0x28, 4);
    std::memcpy(&h.pixelDepth, data + 0x2c, 4);
    std::memcpy(&h.numberOfArrayElements, data + 0x30, 4);
    std::memcpy(&h.numberOfFaces, data + 0x34, 4);
    std::memcpy(&h.numberOfMipmapLevels, data + 0x38, 4);
    std::memcpy(&h.bytesOfKeyValueData, data + 0x3c, 4);
    h.rawHeader.assign(data, data + 64);
    return h;
}

// The native handler's stream cursor starts at +0x44. For the minimal KTX
// images used by this engine, that section begins with the standard imageSize
// word followed by the compressed ETC1 bytes.
inline std::vector<uint8_t> extractKtxV1Image(const uint8_t* data, size_t dataSize,
                                              const KtxV1Header& header) {
    if (header.nativeImageSectionOffset != 0x44 || dataSize < 0x48) {
        throw std::runtime_error("KTX: truncated native image section");
    }
    uint32_t imageSize = 0;
    std::memcpy(&imageSize, data + 0x44, sizeof(imageSize));
    if (imageSize > dataSize - 0x48) {
        throw std::runtime_error("KTX: image payload exceeds input");
    }
    return std::vector<uint8_t>(data + 0x48, data + 0x48 + imageSize);
}

// ── ALIG image container (3 layout sub-modes) ──
// ALAigImageHandler::Load (0x3be190) selects the header layout from +0x04.
// Mode 0 is 28 bytes; modes 1 and 2 are 32 bytes with different field widths.
// The normalized fields below make the mode-dependent values convenient for a
// caller while rawHeader and the mode-specific offsets preserve the exact file
// boundary. paletteEntryCount includes the flag-bit extensions performed by
// the native loader (mode 1: flags bit 5 adds 0x10000; mode 2: bits 5/6 add
// 0x10000/0x20000).

static constexpr uint32_t kAligMagic = 0x47494c41;  // "ALIG" little-endian

struct AligHeader {
    uint32_t magic = 0;
    uint8_t layoutMode = 0;             // 0, 1, or 2
    uint8_t flags = 0;
    uint16_t paletteEntryCountLow16 = 0; // +0x06
    uint32_t pixelFourcc = 0;            // +0x08; native loader's format word
    uint32_t reserved0 = 0;              // +0x0c

    uint32_t width = 0;                  // normalized; mode 2 widens its u16
    uint32_t height = 0;                 // normalized; mode 2 widens its u16
    uint16_t width16 = 0;                // raw mode-2 +0x10
    uint16_t height16 = 0;               // raw mode-2 +0x12
    uint16_t mipCount = 1;               // mode 0 has one image implicitly
    uint16_t paletteDataOffset = 0;      // mode 0 +0x18; mode 1 +0x1a; mode 2 +0x16
    uint16_t imageDataOffset = 0;        // mode-0 +0x1a only
    uint16_t inlineCopySize = 0;         // mode-2 +0x18 only
    uint16_t reserved1 = 0;              // mode-2 +0x1a only
    uint32_t firstMipDataOffset = 0;     // mode 1/2 +0x1c
    uint32_t paletteEntryCount = 0;      // expanded count used by ALPaletteImp
    size_t headerSize = 0;
    std::vector<uint8_t> rawHeader;
};

inline AligHeader parseAligHeader(const uint8_t* data, size_t dataSize) {
    if (dataSize < 0x10) throw std::runtime_error("ALIG: truncated common header");
    AligHeader h;
    std::memcpy(&h.magic, data, 4);
    h.layoutMode = data[4];
    h.flags = data[5];
    std::memcpy(&h.paletteEntryCountLow16, data + 6, 2);
    std::memcpy(&h.pixelFourcc, data + 8, 4);
    std::memcpy(&h.reserved0, data + 0x0c, 4);

    switch (h.layoutMode) {
    case 0:
        if (dataSize < 28) throw std::runtime_error("ALIG: truncated mode-0 header");
        std::memcpy(&h.width, data + 0x10, 4);
        std::memcpy(&h.height, data + 0x14, 4);
        std::memcpy(&h.paletteDataOffset, data + 0x18, 2);
        std::memcpy(&h.imageDataOffset, data + 0x1a, 2);
        h.mipCount = 1;
        h.headerSize = 28;
        break;
    case 1:
        if (dataSize < 32) throw std::runtime_error("ALIG: truncated mode-1 header");
        std::memcpy(&h.width, data + 0x10, 4);
        std::memcpy(&h.height, data + 0x14, 4);
        std::memcpy(&h.mipCount, data + 0x18, 2);
        std::memcpy(&h.paletteDataOffset, data + 0x1a, 2);
        std::memcpy(&h.firstMipDataOffset, data + 0x1c, 4);
        h.paletteEntryCount = h.paletteEntryCountLow16 +
                              ((h.flags & 0x20u) ? 0x10000u : 0u);
        h.headerSize = 32;
        break;
    case 2:
        if (dataSize < 32) throw std::runtime_error("ALIG: truncated mode-2 header");
        std::memcpy(&h.width16, data + 0x10, 2);
        std::memcpy(&h.height16, data + 0x12, 2);
        h.width = h.width16;
        h.height = h.height16;
        std::memcpy(&h.mipCount, data + 0x14, 2);
        std::memcpy(&h.paletteDataOffset, data + 0x16, 2);
        std::memcpy(&h.inlineCopySize, data + 0x18, 2);
        std::memcpy(&h.reserved1, data + 0x1a, 2);
        std::memcpy(&h.firstMipDataOffset, data + 0x1c, 4);
        h.paletteEntryCount = h.paletteEntryCountLow16 +
                              ((h.flags & 0x20u) ? 0x10000u : 0u) +
                              ((h.flags & 0x40u) ? 0x20000u : 0u);
        h.headerSize = 32;
        break;
    default:
        throw std::runtime_error("ALIG: unsupported layout mode");
    }
    if (h.layoutMode == 0) {
        h.paletteEntryCount = h.paletteEntryCountLow16;
    }
    h.rawHeader.assign(data, data + h.headerSize);
    return h;
}

// ── TXM texture+CLUT pair (PS2/PSP-style, 16 bytes) ──
// DGF_TXM_Header (16 bytes):
//   +0x00: image_memory_format (uchar)
//   +0x01: texture_format (uchar)
//   +0x02: image_width (short)
//   +0x04: image_height (short)
//   +0x06: image_runtime_bits (ushort)
//   +0x08: clut_memory_format (uchar)
//   +0x09: level_count_flags (uchar)
//   +0x0a: clut_width (short)
//   +0x0c: clut_height (short)
//   +0x0e: clut_runtime_bits (ushort)
// Used for .txm files (85 files in Data/, mostly 2D UI backgrounds).
// PS2 GS pixel formats: PSM_T4 (0x14 = 4bpp indexed), PSM_T8 (0x13 = 8bpp indexed).

struct TxmHeader {
    uint8_t  imageMemoryFormat;  // +0x00
    uint8_t  textureFormat;       // +0x01
    int16_t  imageWidth;          // +0x02
    int16_t  imageHeight;         // +0x04
    uint16_t imageRuntimeBits;    // +0x06
    uint8_t  clutMemoryFormat;    // +0x08
    uint8_t  levelCountFlags;     // +0x09
    int16_t  clutWidth;           // +0x0a
    int16_t  clutHeight;          // +0x0c
    uint16_t clutRuntimeBits;     // +0x0e
};

inline TxmHeader parseTxmHeader(const uint8_t* data, size_t dataSize) {
    if (dataSize < 16) throw std::runtime_error("TXM: too small");
    TxmHeader h;
    h.imageMemoryFormat = data[0];
    h.textureFormat = data[1];
    std::memcpy(&h.imageWidth, data + 2, 2);
    std::memcpy(&h.imageHeight, data + 4, 2);
    std::memcpy(&h.imageRuntimeBits, data + 6, 2);
    h.clutMemoryFormat = data[8];
    h.levelCountFlags = data[9];
    std::memcpy(&h.clutWidth, data + 10, 2);
    std::memcpy(&h.clutHeight, data + 12, 2);
    std::memcpy(&h.clutRuntimeBits, data + 14, 2);
    return h;
}

// PDB texture directories are ordinary ALLZ -> DAT containers whose entries
// are TXM_HEAD records followed by their CLUT/image bytes.  The original
// mapPdbTexture walks this directory by index; keep the directory ownership
// explicit so a pass binding's TXM index can be resolved without retaining a
// pointer into a temporary ALLZ buffer.
struct TxmDirectory {
    std::vector<std::vector<uint8_t>> entries;
    std::vector<TxmHeader> headers;

    bool valid() const {
        return !entries.empty() && entries.size() == headers.size();
    }
};

inline bool decodeTxmDirectory(const uint8_t* data, size_t dataSize,
                               TxmDirectory& result,
                               size_t maxEntries = 4096) {
    result = TxmDirectory{};
    if (!data || dataSize < 8) return false;
    try {
        std::vector<uint8_t> decoded;
        const uint8_t* rootBytes = data;
        size_t rootSize = dataSize;
        if (dataSize >= 4 && std::memcmp(data, "ALLZ", 4) == 0) {
            decoded = allzDecompress(data, dataSize);
            rootBytes = decoded.data();
            rootSize = decoded.size();
        }
        if (rootSize < 8 || std::memcmp(rootBytes, "DAT\0", 4) != 0) {
            return false;
        }
        const DatContainer root = parseDat(rootBytes, rootSize);
        if (root.entryCount == 0 || root.entryCount > maxEntries ||
            root.entries.size() != root.entryCount) {
            return false;
        }
        result.entries.reserve(root.entryCount);
        result.headers.reserve(root.entryCount);
        for (uint32_t index = 0; index < root.entryCount; ++index) {
            std::vector<uint8_t> entry = root.getEntryData(index);
            if (entry.size() < sizeof(TxmHeader)) return false;
            const TxmHeader header = parseTxmHeader(entry.data(), entry.size());
            if (header.imageWidth <= 0 || header.imageHeight <= 0 ||
                header.clutWidth < 0 || header.clutHeight < 0) {
                return false;
            }
            result.headers.push_back(header);
            result.entries.push_back(std::move(entry));
        }
    } catch (...) {
        result = TxmDirectory{};
        return false;
    }
    return result.valid();
}

inline const std::vector<uint8_t>* txmDirectoryEntry(
    const TxmDirectory& directory, size_t index) {
    if (index >= directory.entries.size()) return nullptr;
    return &directory.entries[index];
}

// ── TXM data size computation ──
// GetImageMemSize (0x1951bc) uses the format switch below. The native callers
// pass the low six GS-PSM bits (the TXM accessors mask with 0x3f).  The native
// TXM image address is [16-byte header][CLUT block][image block], with only the
// CLUT block rounded up to a 16-byte boundary.
inline uint32_t txmImageMemorySize(int32_t width, int32_t height, uint8_t format) {
    if (width < 0 || height < 0) {
        throw std::runtime_error("TXM: negative dimensions");
    }
    const int64_t pixels = static_cast<int64_t>(width) * height;
    int64_t bytes = 0;
    switch (format) {
    case 0:
    case 0x30:
    case 0x31:
        bytes = pixels * 4;
        break;
    case 1:
        bytes = pixels * 3;
        break;
    case 2:
    case 0x0a:
    case 0x32:
    case 0x3a:
        bytes = pixels * 2;
        break;
    case 0x14:
    case 0x24:
    case 0x2c:
        bytes = pixels / 2;
        break;
    case 0x13:
    case 0x1b:
    default:
        bytes = 0;
        break;
    }
    if (bytes > UINT32_MAX) {
        throw std::runtime_error("TXM: image size overflow");
    }
    return static_cast<uint32_t>(bytes);
}

inline uint32_t txmDataSize(const TxmHeader& h) {
    const uint32_t clutSize = txmImageMemorySize(
        h.clutWidth, h.clutHeight, static_cast<uint8_t>(h.clutMemoryFormat & 0x3f));
    const uint32_t roundedClutSize = (clutSize + 0x0fu) & ~0x0fu;
    const uint32_t imageSize = txmImageMemorySize(
        h.imageWidth, h.imageHeight, static_cast<uint8_t>(h.imageMemoryFormat & 0x3f));
    const uint64_t total = 16ull + roundedClutSize + imageSize;
    if (total > UINT32_MAX) {
        throw std::runtime_error("TXM: data size overflow");
    }
    return static_cast<uint32_t>(total);
}

// ── TXM decode → RGBA8 (G4) ──
// The shipped .txm files are ALLZ-compressed; the decompressed payload is
// the 16-byte DGF_TXM_Header + CLUT block + image block (see txmDataSize).
// CLUT entries are GS 16-bit: bits 0-4 R, 5-9 G, 10-14 B, bit 15 alpha
// (1 = opaque). Image formats: 0x13 = 8bpp indexed (1 byte/px), 0x14 =
// 4bpp indexed (2 px/byte, low nibble first), 0x30/0x31/0 = 32bpp
// RGBA8888, 0x02/0x0a/0x32/0x3a = 16bpp RGBA5551, 0x01 = 24bpp RGB.
// Returns {width, height, rgba} (one byte per channel, 4 channels/px).
// unswizzleT8: the PS2 8-bit CLUT order. CreateALTexture(TXM_HEAD*, bool, bool) 0x197a2c (Ghidra and Binary Ninja read) copies the palette of a T8
// (imageMemoryFormat 0x13) texture group by group: of every 32 entries, the second group of 8 goes to the third place and the third to the second
// (destination = i + 8 * ((v >> 1) + 2 * (v & 1) + 4 * block), v = the group 0..3), so the texel index t looks up source entry (t & 0xe7) | ((t & 8) << 1) |
// ((t & 0x10) >> 1). The title card's 288x46 texts (game2d_mem 0x1d2 / 0x1d6) are gray with it and orange without it, as in the original's frames.
inline std::tuple<int, int, std::vector<uint8_t>> decodeTxmToRgba(
    const uint8_t* data, size_t dataSize, bool unswizzleT8 = false) {
    // ALLZ-wrapped on disk; unwrap first when the magic is present.
    std::vector<uint8_t> raw;
    const uint8_t* txm = data;
    size_t txmSize = dataSize;
    if (dataSize >= 4 &&
        std::memcmp(data, "ALLZ", 4) == 0) {
        raw = allzDecompress(data, dataSize);
        txm = raw.data();
        txmSize = raw.size();
    }
    if (txmSize < 16) throw std::runtime_error("TXM: too small");
    const TxmHeader h = parseTxmHeader(txm, txmSize);
    // Per-format byte counts, computed directly (txmImageMemorySize keeps
    // the binary's GetImageMemSize quirks — it reports 0 for T8 — so the
    // layout here uses the pixel-density mapping instead).
    const int w = h.imageWidth;
    const int hgt = h.imageHeight;
    if (w <= 0 || hgt <= 0) throw std::runtime_error("TXM: bad dimensions");
    if (static_cast<int64_t>(w) * hgt > 64 * 1024 * 1024) {
        throw std::runtime_error("TXM: implausible dimensions");
    }
    const uint8_t fmt = static_cast<uint8_t>(h.imageMemoryFormat & 0x3f);
    const uint8_t cFmt = static_cast<uint8_t>(h.clutMemoryFormat & 0x3f);
    const uint64_t pixels = static_cast<uint64_t>(w) * hgt;
    uint64_t imageBytes = 0;
    if (fmt == 0x13) imageBytes = pixels;            // 8bpp indexed
    else if (fmt == 0x14) imageBytes = (pixels + 1) / 2;  // 4bpp indexed
    else if (fmt == 0x00 || fmt == 0x30 || fmt == 0x31) imageBytes = pixels * 4;
    else if (fmt == 0x01) imageBytes = pixels * 3;
    else if (fmt == 0x02 || fmt == 0x0a || fmt == 0x32 || fmt == 0x3a) {
        imageBytes = pixels * 2;
    } else {
        throw std::runtime_error("TXM: unsupported image format");
    }
    // CLUT: 4 bytes/entry (fmt 0), 2 bytes/entry (16-bit packs), else 3.
    uint64_t clutBytesPerEntry = 2;
    if (cFmt == 0x00 || cFmt == 0x30 || cFmt == 0x31) clutBytesPerEntry = 4;
    else if (cFmt == 0x01) clutBytesPerEntry = 3;
    const uint64_t clutEntries = static_cast<uint64_t>(h.clutWidth) * h.clutHeight;
    const uint64_t clutBytes = clutEntries * clutBytesPerEntry;
    const uint64_t roundedClut = (clutBytes + 0x0fu) & ~0x0fu;
    if (16ull + roundedClut + imageBytes > txmSize) {
        throw std::runtime_error("TXM: truncated payload");
    }

    // CLUT: entry packing follows clutBytesPerEntry (16-bit 5551 or 32-bit
    // RGBA8888; alpha in the key bit / payload byte).
    const uint8_t* clut = txm + 16;
    struct C { uint8_t r, g, b, a; };
    std::vector<C> palette(static_cast<size_t>(clutEntries));
    for (uint64_t i = 0; i < clutEntries; ++i) {
        if (clutBytesPerEntry == 4) {
            const uint8_t* e = clut + i * 4;
            palette[static_cast<size_t>(i)] = C{e[0], e[1], e[2], e[3]};
        } else if (clutBytesPerEntry == 2) {
            uint16_t c = 0;
            std::memcpy(&c, clut + i * 2, 2);
            palette[static_cast<size_t>(i)] = C{
                static_cast<uint8_t>(((c & 0x1Fu) << 3) | ((c & 0x1Fu) >> 2)),
                static_cast<uint8_t>((((c >> 5) & 0x1Fu) << 3) |
                                     (((c >> 5) & 0x1Fu) >> 2)),
                static_cast<uint8_t>((((c >> 10) & 0x1Fu) << 3) |
                                     (((c >> 10) & 0x1Fu) >> 2)),
                static_cast<uint8_t>((c & 0x8000u) ? 0xFFu : 0x00u)};
        } else {
            const uint8_t* e = clut + i * 3;
            palette[static_cast<size_t>(i)] = C{e[0], e[1], e[2], 0xFF};
        }
    }

    const uint8_t* img = txm + 16 + roundedClut;
    std::vector<uint8_t> rgba(static_cast<size_t>(w) * hgt * 4);
    const size_t pixelCount = static_cast<size_t>(w) * hgt;
    if (fmt == 0x13) {                       // 8bpp indexed
        if (pixelCount > imageBytes) throw std::runtime_error("TXM: short image");
        for (size_t i = 0; i < pixelCount; ++i) {
            size_t idx = img[i];
            if (unswizzleT8) idx = (idx & 0xe7u) | ((idx & 0x08u) << 1) | ((idx & 0x10u) >> 1);
            const C& c = palette[idx < palette.size() ? idx : 0];
            rgba[i * 4 + 0] = c.r;
            rgba[i * 4 + 1] = c.g;
            rgba[i * 4 + 2] = c.b;
            rgba[i * 4 + 3] = c.a;
        }
    } else if (fmt == 0x14) {                // 4bpp indexed (low nibble first)
        if ((pixelCount + 1) / 2 > imageBytes) {
            throw std::runtime_error("TXM: short image");
        }
        for (size_t i = 0; i < pixelCount; ++i) {
            const uint8_t byte = img[i / 2];
            const uint8_t idx = (i & 1u) ? (byte >> 4) : (byte & 0x0Fu);
            const C& c = palette[idx];
            rgba[i * 4 + 0] = c.r;
            rgba[i * 4 + 1] = c.g;
            rgba[i * 4 + 2] = c.b;
            rgba[i * 4 + 3] = c.a;
        }
    } else if (fmt == 0x00 || fmt == 0x30 || fmt == 0x31) {  // 32bpp
        if (pixelCount * 4 > imageBytes) throw std::runtime_error("TXM: short image");
        for (size_t i = 0; i < pixelCount; ++i) {
            rgba[i * 4 + 0] = img[i * 4 + 0];
            rgba[i * 4 + 1] = img[i * 4 + 1];
            rgba[i * 4 + 2] = img[i * 4 + 2];
            rgba[i * 4 + 3] = img[i * 4 + 3];
        }
    } else if (fmt == 0x02 || fmt == 0x0a || fmt == 0x32 || fmt == 0x3a) {
        if (pixelCount * 2 > imageBytes) throw std::runtime_error("TXM: short image");
        for (size_t i = 0; i < pixelCount; ++i) {
            uint16_t c = 0;
            std::memcpy(&c, img + i * 2, 2);
            const C p{
                static_cast<uint8_t>(((c & 0x1Fu) << 3) | ((c & 0x1Fu) >> 2)),
                static_cast<uint8_t>((((c >> 5) & 0x1Fu) << 3) |
                                     (((c >> 5) & 0x1Fu) >> 2)),
                static_cast<uint8_t>((((c >> 10) & 0x1Fu) << 3) |
                                     (((c >> 10) & 0x1Fu) >> 2)),
                static_cast<uint8_t>((c & 0x8000u) ? 0xFFu : 0x00u)};
            std::memcpy(&rgba[i * 4], &p, 4);
        }
    } else if (fmt == 0x01) {                // 24bpp RGB
        if (pixelCount * 3 > imageBytes) throw std::runtime_error("TXM: short image");
        for (size_t i = 0; i < pixelCount; ++i) {
            rgba[i * 4 + 0] = img[i * 3 + 0];
            rgba[i * 4 + 1] = img[i * 3 + 1];
            rgba[i * 4 + 2] = img[i * 3 + 2];
            rgba[i * 4 + 3] = 0xFF;
        }
    } else {
        throw std::runtime_error("TXM: unsupported image format");
    }
    return {w, hgt, std::move(rgba)};
}
// A BgPic texture (the menu photographs menu_bg0..3, CD ids 0x56..0x59, and the museum photographs): CreateALTexture 0x197a2c unswizzles the T8 palette (above) and the uploaded
// RGBA has alpha 255 (palette alpha 0x80 -> min(2a, 255)). The GL recorder's payload tokens of the original (tools/lane/orig_gldt_2d.sh) equal this texel for texel:
// tests/menu_bg_upload_test.cpp. `unswizzle` false is the pre-2026-11-11 decode (DGF_MENU_BG_NOSWIZZLE=1, A/B only).
inline std::tuple<int, int, std::vector<uint8_t>> decodeBgPicTxmToRgba(const uint8_t* data, size_t dataSize, bool unswizzle = true) {
    auto dec = decodeTxmToRgba(data, dataSize, unswizzle);
    auto& rgba = std::get<2>(dec);
    for (size_t i = 3; i < rgba.size(); i += 4) rgba[i] = static_cast<uint8_t>(std::min(255u, 2u * rgba[i]));
    return dec;
}
// ── _TextureWork rail-object tile decode (map.dat entry [1]) ──────────
// These DAT records are ordinary TXM files — 16-byte header + CLUT +
// image — NOT bare ETC1 streams: the header's own fields read
// imageMemoryFormat 0x14 (4bpp indexed, half a byte/px),
// clutMemoryFormat 0 (4 bytes/entry), clutWidth x clutHeight = 16
// entries, so the image sits at +16+round16(16*4) = +80 (verified:
// entrySize == 80 + w*h/2 on every tile of all four lines' map.dats,
// 2026-09-23). The pre-existing bed code (main.cpp, 2026-08-14) assumed
// a 16-byte header + ETC1 payload at +16; the CLUT bytes then decoded
// as ETC1 4x4 blocks into a 4x4 colour mosaic — the bright Yamanote
// tile 0x0274 became the radial rainbow fan on the ballast strip once
// the POT mipmap gate (gl_renderer onTexImage2D, 2026-09-23) made
// minified bed samples render instead of sampling an incomplete mipmap
// chain as black; the dark Chuo tile mis-decode read as a plain dark
// bed, which is why the defect looked line-specific. decodeTxmToRgba
// already implements the correct layout; this is its RGB8 bool-return
// variant for the GL_RGB bed upload (alpha folded out).
inline bool decodeTextureWorkTileRgb8(const uint8_t* entry, size_t entrySize,
                                      uint8_t* outRgb) {
    if (!entry || !outRgb || entrySize < 16) return false;
    const TxmHeader h = parseTxmHeader(entry, entrySize);
    if (h.imageWidth <= 0 || h.imageHeight <= 0) return false;
    // 4bpp indexed needs a >=16-entry palette; refuse the layout rather
    // than index an empty palette (no shipped tile is CLUT-less).
    if (static_cast<uint8_t>(h.imageMemoryFormat & 0x3f) == 0x14 &&
        static_cast<uint64_t>(h.clutWidth) * h.clutHeight < 16)
        return false;
    try {
        auto [w, hgt, rgba] = decodeTxmToRgba(entry, entrySize);
        for (int64_t i = 0; i < (int64_t)w * hgt; ++i) {
            outRgb[i * 3 + 0] = rgba[i * 4 + 0];
            outRgb[i * 3 + 1] = rgba[i * 4 + 1];
            outRgb[i * 3 + 2] = rgba[i * 4 + 2];
        }
        return true;
    } catch (const std::exception&) {
        return false;
    }
}


// ── ALMS mesh container (v10, 40 bytes) ──
// DGF_ALMS_v10_Header: magic, version, flags, material_count, texture_count,
// mesh_block_count, 5 offset tables (material, texture, aux, mesh_block, shader).
// Loader: ALMeshImp pipeline.

struct AlmsHeader {
    uint32_t magic;
    uint8_t  version;
    uint8_t  flags;
    uint8_t  materialCount;
    uint8_t  textureCount;
    uint8_t  meshBlockCount;
    uint8_t  headerValue9;
    uint8_t  meshBlockRepeat;
    uint8_t  materialRecordWords;
    uint32_t boundsRaw[4];        // raw words at +0x0c (interpretation
                                  // depends on version — see boundsF)
    float boundsF[4] = {0,0,0,0}; // 2026-10-04: the SAME bytes reinterpreted
                                  // as f32 — verified on v10 building/car
                                  // samples (e.g. r11ksn302s: -0.622, 4.166,
                                  // 0.011, 7.231 = the model bbox). The
                                  // assembler position law consumes THESE.
    uint16_t materialTableOffset;
    uint16_t textureIdTableOffset;
    uint16_t auxiliaryTableOffset;
    uint16_t meshBlockOffsetTable;
    uint16_t shaderIdTableOffset;
    uint8_t  shaderCount;
    uint8_t  reserved;
};

inline AlmsHeader parseAlmsHeader(const uint8_t* data, size_t dataSize) {
    if (dataSize < 40) throw std::runtime_error("ALMS: too small");
    AlmsHeader h;
    std::memcpy(&h.magic, data, 4);
    h.version = data[4];
    h.flags = data[5];
    h.materialCount = data[6];
    h.textureCount = data[7];
    h.meshBlockCount = data[8];
    h.headerValue9 = data[9];
    h.meshBlockRepeat = data[10];
    h.materialRecordWords = data[11];
    for (int i = 0; i < 4; i++) std::memcpy(&h.boundsRaw[i], data + 12 + i * 4, 4);
    for (int i = 0; i < 4; i++) std::memcpy(&h.boundsF[i], data + 12 + i * 4, 4);
    std::memcpy(&h.materialTableOffset, data + 12 + 16, 2);
    std::memcpy(&h.textureIdTableOffset, data + 12 + 18, 2);
    std::memcpy(&h.auxiliaryTableOffset, data + 12 + 20, 2);
    std::memcpy(&h.meshBlockOffsetTable, data + 12 + 22, 2);
    std::memcpy(&h.shaderIdTableOffset, data + 12 + 24, 2);
    h.shaderCount = data[12 + 26];
    h.reserved = data[12 + 27];
    return h;
}

// ALMeshLoaderAms::LoadTexture/LoadShader/LoadMaterial/LoadAms use different
// table locations as the AMS format evolved. These are byte offsets from the
// AMS header, not host pointers. The material records themselves remain
// versioned and variable; materialRecordStrideBytes is exposed only as the
// stride proven by the loader's version branches.
struct AlmsResolvedLayout {
    uint16_t materialTableOffset = 0;
    uint16_t textureIdTableOffset = 0;
    uint16_t meshBlockOffsetTable = 0;
    uint16_t shaderIdTableOffset = 0;
    uint8_t shaderCount = 0;
    uint32_t actualMeshBlockCount = 0;
    uint8_t effectiveMeshBlockRepeat = 1;
    uint32_t materialRecordStrideBytes = 0;
    bool hasShaderTable = false;
    bool hasBounds = false;
};

inline AlmsResolvedLayout resolveAlmsLayout(const AlmsHeader& h) {
    AlmsResolvedLayout result;
    // LoadMaterial: versions 0..2 use the compact v0/v1 table location;
    // version 2 itself switches to the +0x1c table location.
    // (2026-10-02 fix) For v>=2 the +0x1c word is the header FIELD holding
    // the table's actual offset (0x28 in the sampled v10 building models),
    // not the table location itself — the old hardcode parsed the header's
    // own offset words as material records (the garbage
    // variableTextureSlots). Use the field's value; fall back to 0x1c when
    // the field is zero (older writers that left it unset).
    result.materialTableOffset =
        h.version < 2 ? 0x0c
                      : (h.materialTableOffset != 0 ? h.materialTableOffset
                                                    : 0x1c);
    // LoadTexture and LoadAms share the version-2 table relocation.
    result.textureIdTableOffset = h.version < 2 ? 0x0e : 0x1e;
    result.meshBlockOffsetTable = h.version < 2 ? 0x12 : 0x22;
    result.hasBounds = h.version > 1;
    result.effectiveMeshBlockRepeat = h.meshBlockRepeat == 0 ? 1 : h.meshBlockRepeat;
    result.actualMeshBlockCount = h.meshBlockCount;
    if (h.version > 6) {
        // LoadAms multiplies the raw byte values. A zero repeat still leaves
        // the runtime repeat field normalized to one, but produces zero loop
        // iterations in the native block loader; preserve both observations.
        result.actualMeshBlockCount = static_cast<uint32_t>(h.meshBlockCount) *
                                      h.meshBlockRepeat;
    }
    // LoadShader does not allocate or walk a shader table before version 9.
    result.hasShaderTable = h.version >= 9;
    if (result.hasShaderTable) {
        result.shaderCount = h.shaderCount;
        result.shaderIdTableOffset = h.shaderIdTableOffset;
    }
    if (h.version < 3) {
        result.materialRecordStrideBytes = 8;
    } else if (h.version > 9) {
        result.materialRecordStrideBytes = static_cast<uint32_t>(h.materialRecordWords) * 4;
    } else {
        result.materialRecordStrideBytes = h.materialRecordWords;
    }
    return result;
}

inline std::vector<uint32_t> parseAlmsU32Table(const uint8_t* data, size_t dataSize,
                                               uint16_t tableOffset, size_t count) {
    const size_t offset = tableOffset;
    if (offset > dataSize || count > (dataSize - offset) / sizeof(uint32_t)) {
        throw std::runtime_error("ALMS: table exceeds resource");
    }
    std::vector<uint32_t> values;
    values.reserve(count);
    for (size_t i = 0; i < count; ++i) {
        uint32_t value = 0;
        std::memcpy(&value, data + offset + i * sizeof(uint32_t), sizeof(value));
        values.push_back(value);
    }
    return values;
}

// Material records up to AMS version 4 have bounded fields in LoadMaterial.
// Version 5+ records use a flag-driven cursor: the proven layer/index/stencil/
// sampler/shader boundaries are decoded below, while the aligned parameter
// block remains a raw tail because this consumer supplies no serialized length.
// The audited material-script/shader stubs do not expose the runtime object's
// remaining words, so preserve the aligned tail and do not infer fields from
// the 0x40-byte ALMaterial3DParam allocation.
struct AlmsMaterialRecord {
    size_t offset = 0;
    std::vector<uint8_t> raw;
    bool legacyFixedLayout = false;
    uint32_t packedColor = 0;           // v0..4 bytes 0..3 as authored
    int8_t textureSlot0 = -1;           // v0..4 byte +4
    int8_t textureSlot1 = -1;           // v1..4 byte +5
    int8_t textureSlot2 = -1;           // v4 byte +6
    int8_t textureSlot3 = -1;           // v4 byte +7
    uint32_t materialParameterToken = 0; // v3..4 bytes +8..+b
    uint16_t materialIndex = 0;         // v0..2 +6; v3..4 +c
    bool variableFlagLayout = false;    // v5+
    uint8_t variableFlags = 0;          // v5+ byte +0
    uint32_t packedControl24 = 0;       // v5+ bytes +0..+2
    uint8_t textureLayerCount = 0;      // v5+ flags bits 1..3 plus control bit 12
    std::vector<int8_t> variableTextureSlots;
    std::vector<uint8_t> samplerNibbles; // low/high nibbles are U/V wrap modes
    bool hasVariableMaterialIndex = false;
    bool hasStencilMode = false;
    uint8_t stencilMode = 0;
    bool hasShaderId = false;
    uint32_t shaderId = 0;
    bool hasParameterBlock = false;
    size_t parameterBlockOffset = 0;
};

inline AlmsMaterialRecord parseAlmsMaterialRecord(const uint8_t* data, size_t dataSize,
                                                   const AlmsHeader& header, size_t index) {
    if (index >= header.materialCount) {
        throw std::runtime_error("ALMS: material index out of range");
    }
    const AlmsResolvedLayout layout = resolveAlmsLayout(header);
    const size_t recordSize = layout.materialRecordStrideBytes;
    const size_t offset = static_cast<size_t>(layout.materialTableOffset) + index * recordSize;
    if (recordSize == 0 || offset > dataSize || recordSize > dataSize - offset) {
        throw std::runtime_error("ALMS: material record exceeds resource");
    }
    AlmsMaterialRecord result;
    result.offset = offset;
    result.raw.assign(data + offset, data + offset + recordSize);
    if (header.version < 3) {
        if (recordSize < 8) throw std::runtime_error("ALMS: short legacy material record");
        result.legacyFixedLayout = true;
        std::memcpy(&result.packedColor, data + offset, 4);
        result.textureSlot0 = static_cast<int8_t>(data[offset + 4]);
        result.textureSlot1 = static_cast<int8_t>(data[offset + 5]);
        std::memcpy(&result.materialIndex, data + offset + 6, 2);
    } else if (header.version < 5) {
        if (recordSize < 14) throw std::runtime_error("ALMS: short v3/v4 material record");
        result.legacyFixedLayout = true;
        std::memcpy(&result.packedColor, data + offset, 4);
        result.textureSlot0 = static_cast<int8_t>(data[offset + 4]);
        result.textureSlot1 = static_cast<int8_t>(data[offset + 5]);
        if (header.version > 3) {
            result.textureSlot2 = static_cast<int8_t>(data[offset + 6]);
            result.textureSlot3 = static_cast<int8_t>(data[offset + 7]);
        }
        std::memcpy(&result.materialParameterToken, data + offset + 8, 4);
        std::memcpy(&result.materialIndex, data + offset + 12, 2);
    } else {
        // LoadMaterial's v5+ cursor is flag-driven. Every cursor movement
        // below is directly represented; the pointed parameter block has no
        // serialized length in this consumer and therefore remains raw.
        if (recordSize < 4) throw std::runtime_error("ALMS: short variable material record");
        result.variableFlagLayout = true;
        result.variableFlags = data[offset];
        result.packedControl24 = static_cast<uint32_t>(data[offset]) |
                                  (static_cast<uint32_t>(data[offset + 1]) << 8) |
                                  (static_cast<uint32_t>(data[offset + 2]) << 16);
        result.textureLayerCount = static_cast<uint8_t>(
            ((result.variableFlags >> 1) & 0x7u) +
            ((data[offset + 1] & 0x10u) != 0 ? 8u : 0u));
        size_t cursor = 4;
        if ((result.variableFlags & 1u) != 0) {
            if (recordSize < cursor + 4) throw std::runtime_error("ALMS: missing alternate material color");
            cursor += 4;
        }
        if (recordSize < cursor + result.textureLayerCount) {
            throw std::runtime_error("ALMS: missing variable texture slots");
        }
        result.variableTextureSlots.reserve(result.textureLayerCount);
        for (size_t i = 0; i < result.textureLayerCount; ++i) {
            result.variableTextureSlots.push_back(
                static_cast<int8_t>(data[offset + cursor + i]));
        }
        cursor += result.textureLayerCount;
        if ((result.variableFlags & 0x10u) != 0) {
            if (recordSize < cursor + 2) throw std::runtime_error("ALMS: missing variable material index");
            result.hasVariableMaterialIndex = true;
            std::memcpy(&result.materialIndex, data + offset + cursor, 2);
            cursor += 2;
        }
        if ((result.variableFlags & 0x20u) != 0) {
            if (recordSize < cursor + 4) throw std::runtime_error("ALMS: missing variable material block");
            cursor += 4;
        }
        if (recordSize < cursor + 1) throw std::runtime_error("ALMS: missing stencil mode byte");
        result.hasStencilMode = (result.variableFlags & 0x40u) != 0;
        result.stencilMode = data[offset + cursor++];
        if ((result.variableFlags & 0x80u) != 0) {
            if (recordSize < cursor + result.textureLayerCount) {
                throw std::runtime_error("ALMS: missing sampler nibble bytes");
            }
            result.samplerNibbles.assign(data + offset + cursor,
                                         data + offset + cursor + result.textureLayerCount);
            cursor += result.textureLayerCount;
        }
        if ((result.packedControl24 & 0x800u) != 0) {
            if (recordSize < cursor + 4) throw std::runtime_error("ALMS: missing shader ID");
            result.hasShaderId = true;
            std::memcpy(&result.shaderId, data + offset + cursor, 4);
            cursor += 4;
        }
        if ((result.packedControl24 & 0x100u) != 0) {
            cursor = (cursor + 3u) & ~size_t(3u);
            if (cursor > recordSize) throw std::runtime_error("ALMS: parameter block out of bounds");
            result.hasParameterBlock = true;
            result.parameterBlockOffset = cursor;
        }
    }
    return result;
}

// ── ALOD v2 scene-graph directory ──
// A raw bace.aod entry in BG.aar begins with this 16-byte header. The offset
// directory follows at +0x10: nodeCount 16-bit offsets, then propertyCount
// 16-bit offsets. Offsets are relative to the ALOD resource. Node payloads
// are variable-length; do not parse them as fixed 20-byte records. Property
// offsets point at NUL-terminated names. The current ELF binds the observed
// ParentNodeID/Texture0ID/Texture1ID/MeshID names to engine property classes.
// ALNodeImp::Init also registers generic transform names such as Position,
// Euler, Quat, Scale, and Center; the classifier below records those registry
// identities and component shapes while this parser intentionally leaves
// variable raw value records intact.

struct AlodV2Header {
    uint32_t magic;                              // "ALOD"
    uint8_t  version;                            // observed: 2
    uint8_t  flags;
    uint8_t  nodeCountLow8;
    // ALAssembleHandlerAod consumes the full byte as property count; its high
    // two bits are also the high node-count bits.
    uint8_t  propertyCountByteNodeCountHigh2;
    // With flags bit 0x02 set, the inline-stream loader uses this as the
    // default/fallback motion ID when the requested motion cannot be loaded.
    // All shipped ALOD headers contain zero here.
    uint32_t defaultMotionId;
    // With flags bit 0x02 clear, this token is passed through the integer
    // LoadMotionTry path and resolved relative to the node motion base (+0x5c).
    // With bit 0x02 set, it is an offset sought in the ALOD stream. All
    // shipped ALOD headers contain zero here; this is a runtime contract, not
    // proof of a local authored AMT link.
    uint32_t motionResourceOrStreamOffset;
};

struct AlodV2Directory {
    AlodV2Header header{};
    std::vector<uint16_t> nodeOffsets;
    std::vector<uint16_t> propertyOffsets;
};

inline AlodV2Directory parseAlodV2Directory(const uint8_t* data, size_t dataSize) {
    if (dataSize < 16) throw std::runtime_error("ALOD: too small for v2 header");
    AlodV2Directory result;
    std::memcpy(&result.header.magic, data, 4);
    result.header.version = data[4];
    result.header.flags = data[5];
    result.header.nodeCountLow8 = data[6];
    result.header.propertyCountByteNodeCountHigh2 = data[7];
    std::memcpy(&result.header.defaultMotionId, data + 8, 4);
    std::memcpy(&result.header.motionResourceOrStreamOffset, data + 12, 4);

    const size_t nodeCount = static_cast<size_t>(data[6]) +
                             static_cast<size_t>(data[7] >> 6) * 0x100;
    // The ALOD loader allocates the property table from the complete +0x07
    // byte, while the same byte's high two bits extend the node count.
    const size_t propertyCount = static_cast<size_t>(data[7]);
    const size_t offsetCount = nodeCount + propertyCount;
    if (offsetCount > (dataSize - 16) / sizeof(uint16_t)) {
        throw std::runtime_error("ALOD: offset directory out of bounds");
    }

    result.nodeOffsets.reserve(nodeCount);
    result.propertyOffsets.reserve(propertyCount);
    size_t cursor = 16;
    for (size_t i = 0; i < nodeCount; ++i) {
        uint16_t offset;
        std::memcpy(&offset, data + cursor, sizeof(offset));
        result.nodeOffsets.push_back(offset);
        cursor += sizeof(offset);
    }
    for (size_t i = 0; i < propertyCount; ++i) {
        uint16_t offset;
        std::memcpy(&offset, data + cursor, sizeof(offset));
        result.propertyOffsets.push_back(offset);
        cursor += sizeof(offset);
    }
    return result;
}

inline std::string parseAlodV2PropertyName(const uint8_t* data, size_t dataSize,
                                           uint16_t offset) {
    if (offset >= dataSize) throw std::runtime_error("ALOD: property name out of bounds");
    const char* begin = reinterpret_cast<const char*>(data + offset);
    const void* end = std::memchr(begin, '\0', dataSize - offset);
    if (end == nullptr) throw std::runtime_error("ALOD: unterminated property name");
    return std::string(begin, static_cast<const char*>(end));
}

// The directory's node offsets point four bytes into the runtime-consumed
// header: ALAssembleHandlerAod::LoadSub computes node = base + offset - 4.
// Thus the 16-byte header begins at offset-4 and has the same bounded fields
// as the Ghidra DGF_ALOD_NodeHeader type. The payload after this header is
// variable; preserve it rather than inventing a fixed node schema.
struct AlodV2NodeHeader {
    uint32_t unknown0;
    uint32_t nodeId;
    uint32_t classId;
    uint8_t propertyRecordCount;
    uint8_t controllerRecordCount;
    uint8_t collisionCount;
    uint8_t flags;
};
static_assert(sizeof(AlodV2NodeHeader) == 16, "");

inline AlodV2NodeHeader parseAlodV2NodeHeader(const uint8_t* data, size_t dataSize,
                                              uint16_t directoryOffset) {
    if (directoryOffset < 4 ||
        static_cast<size_t>(directoryOffset - 4) + sizeof(AlodV2NodeHeader) > dataSize) {
        throw std::runtime_error("ALOD: node header out of bounds");
    }
    AlodV2NodeHeader header;
    std::memcpy(&header, data + directoryOffset - 4, sizeof(header));
    return header;
}

// LoadSub2 uses two parallel node-local arrays after the 16-byte header:
//   +0x10: (property_count + controller_count + collision_count) uint16
//          relative offsets, with property values in the first segment;
//   after that offset array: one uint8 property-table index per property.
// For a property entry i, the setter receives
//   node_base + (offset[i] & 0xfffe),
// where node_base is the directory's node offset (header + 4). The value's
// type and consumed length belong to the registered ALPropImp implementation,
// so this parser exposes the exact token and preserves the surrounding bytes.
struct AlodV2NodePropertyRef {
    uint8_t propertyIndex;          // property table index used by LoadSub2
    uint16_t valueOffsetToken;      // raw node-relative offset, low bit masked
    size_t valueOffset;             // absolute offset in the resource image
};

inline std::vector<AlodV2NodePropertyRef> parseAlodV2NodePropertyRefs(
    const uint8_t* data, size_t dataSize, uint16_t directoryOffset) {
    if (directoryOffset < 4 ||
        static_cast<size_t>(directoryOffset - 4) + sizeof(AlodV2NodeHeader) > dataSize) {
        throw std::runtime_error("ALOD: node property header out of bounds");
    }
    const AlodV2NodeHeader header =
        parseAlodV2NodeHeader(data, dataSize, directoryOffset);
    const size_t totalRecordCount = static_cast<size_t>(header.propertyRecordCount) +
                                    static_cast<size_t>(header.controllerRecordCount) +
                                    static_cast<size_t>(header.collisionCount);
    const size_t offsetTable = static_cast<size_t>(directoryOffset) + 0x0c;
    if (offsetTable > dataSize) {
        throw std::runtime_error("ALOD: node property tables out of bounds");
    }
    const size_t indexTable = offsetTable + totalRecordCount * sizeof(uint16_t);
    if (totalRecordCount > (dataSize - offsetTable) / sizeof(uint16_t) ||
        indexTable > dataSize ||
        static_cast<size_t>(header.propertyRecordCount) > dataSize - indexTable) {
        throw std::runtime_error("ALOD: node property tables out of bounds");
    }

    std::vector<AlodV2NodePropertyRef> result;
    result.reserve(header.propertyRecordCount);
    for (size_t i = 0; i < header.propertyRecordCount; ++i) {
        uint16_t valueOffsetToken;
        std::memcpy(&valueOffsetToken, data + offsetTable + i * sizeof(uint16_t),
                    sizeof(valueOffsetToken));
        const size_t valueOffset = static_cast<size_t>(directoryOffset) +
                                   (valueOffsetToken & 0xfffeu);
        if (valueOffset >= dataSize) {
            throw std::runtime_error("ALOD: node property value out of bounds");
        }
        result.push_back({data[indexTable + i], valueOffsetToken, valueOffset});
    }
    return result;
}

// ALControllerImp::ConvNumberValue (0x29d878) defines the scalar conversion
// used by LoadSub4 when it resolves a property reference into the runtime
// eight-byte canonical overlay: resource type 1 writes signed int8, type 2
// writes signed int16; otherwise GetHexLength() == 4 writes float32, and only
// when that test fails does resource type 4 write signed int32. Other
// combinations leave the destination unchanged. This overlay is not an
// authored controller schema;
// preserve the variable tail after the references independently.

// LoadSub4's controller records are referenced by the controller segment of
// the same node-local offset table. A record begins with a uint32 controller
// type, one byte of property-reference count, and one byte of variable-tail
// length. Each reference is {node_id:uint32, property_index:uint16}; the tail
// follows immediately after the references. LoadSub4 resolves the references
// into 8-byte canonical values at runtime, so this parser intentionally keeps
// the authored references and tail separate from that runtime overlay.
struct AlodV2ControllerPropertyRef {
    uint32_t nodeId;
    uint16_t propertyIndex;
};

struct AlodV2ControllerRecord {
    uint32_t typeId;
    std::vector<AlodV2ControllerPropertyRef> propertyRefs;
    std::vector<uint8_t> authoredTail;
    size_t recordOffset = 0;
};

// ANSP (0x50534e41) handler payload, after LoadSub4 has prepended the
// resolved 8-byte canonical property values.  CloneController at 0x31e888
// consumes exactly +0x00..+0x06: uint16, raw uint32, and a boolean.  Byte
// +0x07 and anything after it are not read by that handler and remain opaque.
struct AlodAnspHandlerPayload {
    uint16_t value00 = 0;
    uint32_t rawValue02 = 0;
    bool value06 = false;
    std::vector<uint8_t> opaqueTail;
};

inline AlodAnspHandlerPayload parseAlodAnspHandlerPayload(
    const uint8_t* data, size_t dataSize) {
    if (data == nullptr || dataSize < 7) {
        throw std::runtime_error("ALOD ANSP: handler payload too small");
    }
    AlodAnspHandlerPayload result;
    std::memcpy(&result.value00, data, sizeof(result.value00));
    std::memcpy(&result.rawValue02, data + 2, sizeof(result.rawValue02));
    result.value06 = data[6] != 0;
    result.opaqueTail.assign(data + 7, data + dataSize);
    return result;
}

// FODS (0x53444f46) handler payload after LoadSub4's canonical prefix.
// CloneController at 0x2bd034 consumes only the little-endian uint16 Length
// at +0x00; all later bytes are not read by this type-specific handler.
struct AlodFodsHandlerPayload {
    uint16_t length = 0;
    std::vector<uint8_t> opaqueTail;
};

inline AlodFodsHandlerPayload parseAlodFodsHandlerPayload(
    const uint8_t* data, size_t dataSize) {
    if (data == nullptr || dataSize < sizeof(uint16_t)) {
        throw std::runtime_error("ALOD FODS: handler payload too small");
    }
    AlodFodsHandlerPayload result;
    std::memcpy(&result.length, data, sizeof(result.length));
    result.opaqueTail.assign(data + sizeof(result.length), data + dataSize);
    return result;
}

// IPCT (0x54435049) handler payload after LoadSub4's canonical prefix.
// CloneController at 0x2b9724 queries the source property's value size and
// rounds it up to an even A. It consumes the resolved source binding, IPType,
// two A-byte value blocks, Length, two option bytes, and one controller-flag
// byte. Later bytes are not read by this handler and remain opaque.
struct AlodIpctHandlerPayload {
    std::vector<uint8_t> canonicalSourceBinding; // {ALPropImp*, ALPropSetImp*}
    size_t alignedValueSize = 0;
    uint16_t ipType = 0;
    std::vector<uint8_t> value1;
    std::vector<uint8_t> value2;
    uint16_t length = 0;
    bool half = false;
    bool oneShot = false;
    bool setBaseControllerFlag = false;
    std::vector<uint8_t> opaqueTail;
};

inline AlodIpctHandlerPayload parseAlodIpctHandlerPayload(
    const uint8_t* data, size_t dataSize, size_t sourceValueSize) {
    constexpr size_t kCanonicalBindingSize = 8;
    constexpr size_t kFixedConsumedSize = 15;
    if (data == nullptr || sourceValueSize >
            (std::numeric_limits<size_t>::max() - kFixedConsumedSize) / 2) {
        throw std::runtime_error("ALOD IPCT: invalid source value size");
    }
    const size_t alignedValueSize = (sourceValueSize + 1u) & ~size_t(1u);
    const size_t consumedSize = kFixedConsumedSize + 2 * alignedValueSize;
    if (dataSize < consumedSize || dataSize < kCanonicalBindingSize) {
        throw std::runtime_error("ALOD IPCT: handler payload too small");
    }
    AlodIpctHandlerPayload result;
    result.canonicalSourceBinding.assign(data, data + kCanonicalBindingSize);
    result.alignedValueSize = alignedValueSize;
    std::memcpy(&result.ipType, data + 8, sizeof(result.ipType));
    const size_t valuesOffset = 10;
    result.value1.assign(data + valuesOffset,
                         data + valuesOffset + alignedValueSize);
    result.value2.assign(data + valuesOffset + alignedValueSize,
                         data + valuesOffset + 2 * alignedValueSize);
    const size_t optionsOffset = valuesOffset + 2 * alignedValueSize;
    std::memcpy(&result.length, data + optionsOffset, sizeof(result.length));
    result.half = data[optionsOffset + 2] != 0;
    result.oneShot = data[optionsOffset + 3] != 0;
    result.setBaseControllerFlag = data[optionsOffset + 4] != 0;
    result.opaqueTail.assign(data + consumedSize, data + dataSize);
    return result;
}

// MLAD (0x44414c4d) handler payload after LoadSub4's canonical prefix.
// CloneController at 0x2bbc6c consumes four resolved property words, then
// source-sized multiplier and addend blocks. The raw addend begins immediately
// after the multiplier at +0x10 + sourceValueSize; SetMulAdd's align4 rule is
// internal storage only. Later bytes remain opaque authored tail data.
struct AlodMladHandlerPayload {
    std::vector<uint8_t> canonicalPropertyBindings;
    size_t sourceValueSize = 0;
    size_t alignedStorageSize = 0;
    std::vector<uint8_t> multiplier;
    std::vector<uint8_t> addend;
    std::vector<uint8_t> opaqueTail;
};

inline AlodMladHandlerPayload parseAlodMladHandlerPayload(
    const uint8_t* data, size_t dataSize, size_t sourceValueSize) {
    constexpr size_t kCanonicalBindingSize = 16;
    if (data == nullptr || sourceValueSize >
            (std::numeric_limits<size_t>::max() - kCanonicalBindingSize) / 2) {
        throw std::runtime_error("ALOD MLAD: invalid source value size");
    }
    const size_t consumedSize = kCanonicalBindingSize + 2 * sourceValueSize;
    if (dataSize < consumedSize) {
        throw std::runtime_error("ALOD MLAD: handler payload too small");
    }
    AlodMladHandlerPayload result;
    result.canonicalPropertyBindings.assign(data, data + kCanonicalBindingSize);
    result.sourceValueSize = sourceValueSize;
    result.alignedStorageSize = (sourceValueSize + 3u) & ~size_t(3u);
    result.multiplier.assign(data + kCanonicalBindingSize,
                             data + kCanonicalBindingSize + sourceValueSize);
    result.addend.assign(data + kCanonicalBindingSize + sourceValueSize,
                         data + consumedSize);
    result.opaqueTail.assign(data + consumedSize, data + dataSize);
    return result;
}

// AODS (0x53444f41) handler payload after LoadSub4's canonical prefix.
// CloneController at 0x31f438 consumes four little-endian ALRectUM halfwords
// at +0x00..+0x07 and a nonzero area-over-destroy bool at +0x08. Later bytes
// are not read by this type-specific handler.
struct AlodAodsHandlerPayload {
    uint16_t rect[4] = {};
    bool areaOverDestroy = false;
    std::vector<uint8_t> opaqueTail;
};

inline AlodAodsHandlerPayload parseAlodAodsHandlerPayload(
    const uint8_t* data, size_t dataSize) {
    if (data == nullptr || dataSize < 9) {
        throw std::runtime_error("ALOD AODS: handler payload too small");
    }
    AlodAodsHandlerPayload result;
    for (size_t i = 0; i < 4; ++i) {
        std::memcpy(&result.rect[i], data + i * sizeof(uint16_t), sizeof(uint16_t));
    }
    result.areaOverDestroy = data[8] != 0;
    result.opaqueTail.assign(data + 9, data + dataSize);
    return result;
}

// PMV8 (0x38564d50) handler payload after LoadSub4's canonical prefix.
// CloneController at 0x31efdc consumes a uint16 device ID, float speed,
// four signed rectangle halfwords, and a nonzero bool through byte +0x0e.
struct AlodPmv8HandlerPayload {
    uint16_t padDeviceId = 0;
    float speed = 0.0f;
    int16_t rect[4] = {};
    bool moveEnabled = false;
    std::vector<uint8_t> opaqueTail;
};

inline AlodPmv8HandlerPayload parseAlodPmv8HandlerPayload(
    const uint8_t* data, size_t dataSize) {
    if (data == nullptr || dataSize < 15) {
        throw std::runtime_error("ALOD PMV8: handler payload too small");
    }
    AlodPmv8HandlerPayload result;
    std::memcpy(&result.padDeviceId, data, sizeof(result.padDeviceId));
    std::memcpy(&result.speed, data + 2, sizeof(result.speed));
    for (size_t i = 0; i < 4; ++i) {
        std::memcpy(&result.rect[i], data + 6 + i * sizeof(int16_t), sizeof(int16_t));
    }
    result.moveEnabled = data[14] != 0;
    result.opaqueTail.assign(data + 15, data + dataSize);
    return result;
}

// TABL (0x4c424154) handler payload after LoadSub4's canonical prefix.
// CloneController at 0x34d2b8 consumes the token and the NUL-terminated name;
// bytes after that terminator are not consumed by the handler.
struct AlodTablHandlerPayload {
    uint32_t tableToken = 0;
    std::string propertyName;
    std::vector<uint8_t> opaqueTail;

    uint32_t baseResourceId() const { return tableToken & 0x00ffffffu; }
    bool usesRecordPropertyBind() const {
        return (tableToken & 0xff000000u) == 0x49000000u;
    }
    uint32_t recordResourceId() const {
        return baseResourceId() | 0x49000000u;
    }
};

inline AlodTablHandlerPayload parseAlodTablHandlerPayload(
    const uint8_t* data, size_t dataSize) {
    if (data == nullptr || dataSize < 5) {
        throw std::runtime_error("ALOD TABL: handler payload too small");
    }
    AlodTablHandlerPayload result;
    std::memcpy(&result.tableToken, data, sizeof(result.tableToken));
    size_t terminator = 4;
    while (terminator < dataSize && data[terminator] != 0) {
        ++terminator;
    }
    if (terminator == dataSize) {
        throw std::runtime_error("ALOD TABL: property name is not terminated");
    }
    result.propertyName.assign(reinterpret_cast<const char*>(data + 4), terminator - 4);
    result.opaqueTail.assign(data + terminator + 1, data + dataSize);
    return result;
}

// ALControllerImp::EntryAll registers 23 built-in ALOD controller handlers.
// These are runtime dispatch IDs, not a fixed on-disk payload schema: the
// controller record's variable tail remains authored and must be preserved.
struct AlodControllerRegistryEntry {
    uint32_t typeId;
    const char* name;
};

// MLAD (0x44414c4d) is a positive dynamic payload contract in this ELF. Its
// handler overlay is four resolved property words {source ALPropImp*, source
// ALPropSetImp*, destination ALPropImp*, destination ALPropSetImp*}, followed
// at +0x10 by a source-sized multiplier and then a source-sized addend at
// +0x10 + source_value_size. CloneController does not align the raw addend
// offset; SetMulAdd applies align4 only to its internal three-block storage.
// The generic parser retains the runtime-handle prefix as raw bytes because
// those pointers are not portable on-disk IDs.

// TABL (0x4c424154) consumes a uint32 table token at payload +0x00 and a
// NUL-terminated property name at +0x04. A non-'I' high byte uses the low
// 24-bit token as an ALTableImp resource ID; high byte 'I' selects the
// ALRecordPropBind/archive path. Bytes after the string terminator remain
// opaque authored tail data.

// PMV8 (0x38564d50) consumes a 15-byte handler overlay:
// {uint16 pad_device_id, float speed, int16 rect[4], bool move_enabled} at
// offsets 0x00, 0x02, 0x06, and 0x0e respectively. The runtime controller
// stores the resolved ALPadImp at +0x3c, the rectangle at +0x40..+0x47, speed
// at +0x48, and the boolean at +0x4c. The generic parser keeps this as raw
// bytes because LoadSub4 prepends runtime property handles and because the
// authored tail after +0x0e is not consumed by the PMV8 handler.

// FODS (0x53444f46) consumes only a little-endian uint16 Length at handler
// payload +0x00; the runtime ALFadeoutDestroyControllerImp stores it at +0x4c
// in its 0x60-byte ALIPControllerImp-derived object. Bytes after +0x01 remain
// opaque authored tail data and must be preserved by the generic parser.

// IPCT (0x54435049) begins with resolved {ALPropImp*, ALPropSetImp*} handles,
// then uint16 IPType at +0x08. If A=align2(source-property value size), Value1
// occupies +0x0a..+0x0a+A-1 and Value2 occupies +0x0a+A..+0x0a+2A-1;
// uint16 Length and two option bytes follow, then one control byte that sets
// the base controller flag bit 4. The property bind exposes Half and OneShot.
// This variable runtime overlay is documented here but retained as raw bytes;
// any bytes after the final control byte remain authored tail data.

// IPMV (0x564d5049) has a runtime factory at 0x2b9b40 and clone handler at
// 0x2be53c. The factory stores target property/set, Length, IP type, options,
// and a dynamically sized converted-value buffer. The clone handler copies an
// existing runtime ALIPMove object; it does not decode a portable serialized
// tail. Keep IPMV ALOD bytes lossless until an authored/runtime bridge is
// independently recovered.

// BLMI (0x494d4c42) derives its runtime bind from MotionIPPropBind. Its clone
// handler copies an existing ALBlendMotionIPControllerImp runtime object and
// only consumes fields +0x3c, +0x40, +0x44, and +0x50, resetting +0x48; it does
// not define a portable serialized tail schema. Preserve BLMI ALOD bytes
// losslessly until an authored/runtime bridge is recovered.

// AODS (0x53444f41) consumes a 9-byte handler overlay: four little-endian
// ALRectUM halfwords at +0x00,+0x02,+0x04,+0x06 and a bool at +0x08. Runtime
// fields are rectangle +0x3c..+0x42, area-over-destroy +0x44, and an internal
// initialized flag +0x45. Bytes after +0x08 remain opaque authored tail data.

// DLSE (0x45534c44) is a runtime delay-set controller. Its clone path copies
// target property/set, delay length, current state, and a dynamically sized
// value buffer; it does not define a portable serialized tail schema. Keep
// DLSE ALOD bytes lossless until an authored/runtime bridge is recovered.

// DLST (0x54534c44) is a runtime delay-start controller. Its clone path copies
// SleepProp/target, delay length, current state, dynamic value bytes, and the
// target controller; it does not define a portable serialized tail schema.
// Keep DLST ALOD bytes lossless until an authored/runtime bridge is recovered.

// DLDS (0x53444c44) is a runtime delay-destroy controller. Its bind is created
// at 0x2bcad0 and the script Create factory at 0x2c13ec stores the integer delay
// length at runtime +0x3c and clears +0x40. CloneController at 0x2bde88 copies
// only the 0x44-byte runtime object fields; it consumes no portable serialized
// payload fields. Keep DLDS ALOD bytes lossless until an authored/runtime bridge
// is recovered.

// DLSP (0x50534c44) is a runtime delay-stop controller. Its bind is created at
// 0x2bcc60; script factories at 0x2c1678/0x2c1520 allocate a 0x4c-byte object
// with delay length +0x3c, state +0x40, target controller +0x44, and UseSleep
// +0x48. The class vtable +0xf8 slot is SetNode (0x2b7110), not a serialized
// payload decoder. Preserve DLSP ALOD bytes losslessly until an authored/runtime
// bridge is recovered.

// DLFC (0x43464c44) is a runtime delay-function controller. Its bind is created
// at 0x2bcbd4 and script EntryFunc at 0x2bf1f8. Create/GetDelayFunc are no-op
// stubs and SetDelayFunc does not mutate the receiver. EntryAll creates a
// 0x48-byte object with fields +0x3c/+0x40/+0x44 cleared and base flag bit 4
// set; GetLength/SetLength use runtime vtable +0x130/+0x134. Its +0xf8 slot is
// generic CloneController (0x29bdc0), delegating to the runtime function object
// at +0x08; preserve DLFC ALOD bytes losslessly until a decoder is recovered.

// CHDS (0x53444843) is a runtime chain-destroy controller. Its bind is created
// at 0x2bc3d8 and script EntryFunc at 0x2bef98; Create/SetTargetController/
// GetTargetController are 0x2c1248/0x2bd4f0/0x2bf6a8 and use controller-reference
// variants (type 10). The runtime object is 0x44 bytes with target +0x3c and
// active byte +0x40. SetNode (0x2b70c8) attaches the target and uses updater
// event 12; CloneController (0x2be028) creates a fresh object without decoding
// a serialized tail, so preserve CHDS ALOD bytes losslessly.

// D3MV (0x564d3344) is ALDebug3DMoveControllerImp. Its bind/EntryFunc are
// 0x322208/0x322724; EntryAll creates a 0x5c-byte object with default speed
// 0.1f. Fields +0x3c..+0x4a are eight uint16 directional/shift button masks,
// +0x4c/+0x50 are scale floats, +0x54 is an ALPadImp*, and +0x58 is speed.
// GetSpeed and the button accessors are functional; speed/scale setters are
// stubs. DoUpdate (0x321ca0) reads pad mask +0x88/index +10 and moves the
// attached node. CloneController (0x321b78) copies runtime state but does not
// decode an authored tail, so preserve D3MV ALOD bytes losslessly.

// DBCM (0x4d434244) is ALDebugCameraControllerImp. Its bind/EntryFunc are
// 0x322314/0x322a9c; EntryAll creates a 0x78-byte object. Runtime fields retain
// a helper camera node at +0x3c, ALPadImp* at +0x50, and ALPointingDeviceImp*
// at +0x74. SetNode creates/configures the helper and DoUpdate applies pointing
// device camera transforms. The script Create/SetPointingDevice/GetPointingDevice
// methods are stubs. Its +0xf8 slot is generic CloneController, with no
// authored-tail decoder; preserve DBCM ALOD bytes losslessly.

// FSM_ (0x5f4d5346) is ALFsmControllerImp. Its bind is 0x359e34 and controller/
// state script entry points are 0x35aa40/0x35acf0. EntryAll creates a 0x68-byte
// runtime controller with state array +0x3c and transition/current/previous
// fields +0x40..+0x50; AddState uses 0x24-byte records with ID +0x0c, four
// callbacks +0x10..+0x1c, and user data +0x20. Script construction/setters are
// mostly stubs, while runtime update and state-ID queries are functional.
// CloneController (0x359ae8) copies runtime states without decoding an authored
// tail, so preserve FSM_ ALOD bytes losslessly.

// HMG2 (0x32474d48) is ALHoming2DControllerImp. Its bind is 0x31f938 and its
// script entry function is 0x32135c. EntryAll and the native factories allocate
// a 0x60-byte runtime controller: target +0x3c, speed +0x44, angular-step/
// initial-angle fields +0x48/+0x50, hit +0x4c, auto-rot +0x54, and target offset
// vector +0x58/+0x5c. SetNode/DoUpdate home toward the offset target in 2D,
// clamp angular motion, move by the trig table, and set hit on arrival. Script
// construction, speed/angle/target mutators, and their getters are stubs or
// empty results; IsHit, IsAutoRot, and SetAutoRot are functional. The vtable
// uses generic CloneController and has no authored-tail decoder, so preserve
// HMG2 ALOD bytes losslessly.

// NRMI (0x494d524e) is ALNormalMotionIPControllerImp. EntryAll creates a
// 0x70-byte runtime prototype; bind/entry points are 0x2ba4f0/0x2bd899.
// Runtime state includes target motion +0x3c, fixed-point frame +0x40, length
// +0x44, property array +0x4c, stride/count +0x58/+0x5c, frame-value buffer
// +0x68, and transient named-property list +0x6c. SetNode resolves named node
// properties; InitStartValue/InitEndValue capture endpoints; Apply interpolates
// each property; DoUpdate advances and finalizes at length * 0x1000. Native and
// script Create/CreateRelease build the controller and return a controller ref.
// CloneController copies runtime property/frame state without an NRMI-specific
// authored-tail decoder, so preserve NRMI ALOD bytes losslessly.

// Type 0 is ALFuncControllerImp: EntryAll allocates a 0x50-byte callback
// controller, bind/entry points 0x2b8798/0x2bd789, with callback slots update
// +0x44, init +0x48, and exit +0x4c. Script Create is a stub; clone copies the
// runtime callback fields without decoding an authored tail.
// OWPR (0x5250574f) is ALOwnerPropControllerImp. Its bind/entry points are
// 0x2bc628/0x2bd8e1; it allocates a 0x40-byte controller with an embedded
// property bind and writes the attached node into the owner slot. Clone copies
// runtime owner state without a tail decoder.
// CPPR (0x52505043) is ALCopyPropControllerImp. Its bind/entry points are
// 0x2bbef8/0x2beeb5; the 0x54-byte controller stores source/destination
// property references at +0x3c..+0x48 and a source-byte snapshot at +0x50.
// DoUpdate writes only on source changes; Copy forces the destination write.
// Preserve all three families' raw ALOD bytes losslessly.

inline constexpr AlodControllerRegistryEntry kAlodControllerRegistry[] = {
    {0x44414c4du, "ALMulAddPropControllerImp"},       // MLAD
    {0x4c424154u, "ALTableControllerImp"},            // TABL
    {0x38564d50u, "ALPadMove8ControllerImp"},         // PMV8
    {0x50534e41u, "ALAngleSpeedControllerImp"},       // ANSP
    {0x53444f41u, "ALAreaOverDestroyControllerImp"},  // AODS
    {0x53444c44u, "ALDelayDestroyControllerImp"},     // DLDS
    {0x50534c44u, "ALDelayStopControllerImp"},        // DLSP
    {0x54534c44u, "ALDelayStartControllerImp"},       // DLST
    {0x45534c44u, "ALDelaySetControllerImp"},         // DLSE
    {0x43464c44u, "ALDelayFuncControllerImp"},        // DLFC
    {0x54435049u, "ALIPControllerImp"},               // IPCT
    {0x564d5049u, "ALIPMoveControllerImp"},           // IPMV
    {0x53444f46u, "ALFadeoutDestroyControllerImp"},   // FODS
    {0x494d4c42u, "ALBlendMotionIPControllerImp"},    // BLMI
    {0x53444843u, "ALChainDestroyControllerImp"},     // CHDS
    {0x564d3344u, "ALDebug3DMoveControllerImp"},      // D3MV
    {0x4d434244u, "ALDebugCameraControllerImp"},      // DBCM
    {0x5f4d5346u, "ALFsmControllerImp"},              // FSM_
    {0x00000000u, "ALFuncControllerImp"},             // EntryAll supplies type 0
    {0x32474d48u, "ALHoming2DControllerImp"},         // HMG2
    {0x494d524eu, "ALNormalMotionIPControllerImp"},   // NRMI
    {0x5250574fu, "ALOwnerPropControllerImp"},        // OWPR
    {0x52505043u, "ALCopyPropControllerImp"},         // CPPR
};

inline const AlodControllerRegistryEntry* findAlodControllerType(uint32_t typeId) {
    for (const auto& entry : kAlodControllerRegistry) {
        if (entry.typeId == typeId) return &entry;
    }
    return nullptr;
}

struct AlodCollisionRegistryEntry {
    uint32_t typeId;
    const char* name;
};

// ALCollisionImp::Init registers these ten concrete factories. IDs are the
// little-endian FourCC values passed to EntryImpCreateFunc; keep the numeric
// value because that is what ALOD records carry.
inline constexpr AlodCollisionRegistryEntry kAlodCollisionRegistry[] = {
    {0x52494332u, "AL2DCircleCollisionImp"},   // CIR2
    {0x544e5032u, "AL2DPointCollisionImp"},    // TNP2
    {0x45524432u, "AL2DRectCollisionImp"},     // 2DRE
    {0x444c5943u, "ALCylinderCollisionImp"},  // CYLD
    {0x4e494c33u, "AL3DLineCollisionImp"},    // 3LIN
    {0x4853454du, "ALMeshCollisionImp"},      // MESH
    {0x49464548u, "ALHeightFieldCollisionImp"},// HEFI
    {0x4c535043u, "ALCapsuleCollisionImp"},   // CPSL
    {0x5f584f42u, "ALBoxCollisionImp"},        // BOX_
    {0x45485053u, "ALSphereCollisionImp"},    // SPHE
};

inline const AlodCollisionRegistryEntry* findAlodCollisionType(uint32_t typeId) {
    for (const auto& entry : kAlodCollisionRegistry) {
        if (entry.typeId == typeId) return &entry;
    }
    return nullptr;
}

// BOX_ runtime properties (BoxSize/Quat/Euler) are installed after factory
// creation; the ALOD collision record itself carries only the 32-bit factory
// type ID in the traced loader path. Keep those runtime editing properties
// separate from this serialized registry image.
// The native BOX_ orientation image is a 16-byte quaternion at collision
// +0x90..+0x9c. SetQuat/SetEuler also forward the resulting quaternion to an
// attached node and maintain the non-identity flag at +0xb0; GetQuat exposes
// the quaternion through the variant ring buffer, while the script class has
// no GetEuler method. These are runtime bind effects, not serialized fields.
// Native BOX_ hit tests then consume that runtime image: CheckHitBox uses the
// oriented-box separating axes, CheckHitSphere uses closest-point clamping,
// and CheckHit3DLine uses the finite line/box path. They are not additional
// serialized collision-record fields.
// The runtime bind stores Radius at +0x90 for 2D circles/common 3D shapes and
// at +0xa0 for capsules; those slots are intentionally not added to this raw
// record because LoadSub7 consumes no shape-specific bytes.
// 2DRE runtime Rect is four int16 values at collision +0x90..+0x96; it is
// likewise a post-factory property image, not part of AlodV2CollisionRecord.

struct AlodV2CollisionRecord {
    uint32_t typeId;
    size_t recordOffset = 0;
};

// LoadSub7 and ALCollisionImp::AssembleTry consume only typeId. The ten
// concrete factories registered by ALCollisionImp::Init receive that ID and
// construct runtime defaults; no shape-specific authored bytes are consumed
// by this generic path. Keep recordOffset so callers can retain the raw node
// payload for asset-defined extensions or later property mutation.

inline AlodV2CollisionRecord parseAlodV2CollisionRecord(
    const uint8_t* data, size_t dataSize, uint16_t directoryOffset,
    uint16_t recordOffsetToken) {
    const size_t recordOffset = static_cast<size_t>(directoryOffset) +
                                (recordOffsetToken & 0xfffeu) + 4;
    if (recordOffset > dataSize || dataSize - recordOffset < sizeof(uint32_t)) {
        throw std::runtime_error("ALOD: collision record type ID out of bounds");
    }
    AlodV2CollisionRecord result{0, recordOffset};
    std::memcpy(&result.typeId, data + recordOffset, sizeof(result.typeId));
    return result;
}

inline std::vector<AlodV2CollisionRecord> parseAlodV2CollisionRecords(
    const uint8_t* data, size_t dataSize, uint16_t directoryOffset) {
    const AlodV2NodeHeader header =
        parseAlodV2NodeHeader(data, dataSize, directoryOffset);
    const size_t offsetTable = static_cast<size_t>(directoryOffset) + 0x0c;
    const size_t totalRecordCount = static_cast<size_t>(header.propertyRecordCount) +
                                    static_cast<size_t>(header.controllerRecordCount) +
                                    static_cast<size_t>(header.collisionCount);
    if (offsetTable > dataSize ||
        totalRecordCount > (dataSize - offsetTable) / sizeof(uint16_t)) {
        throw std::runtime_error("ALOD: collision offset table out of bounds");
    }

    std::vector<AlodV2CollisionRecord> result;
    result.reserve(header.collisionCount);
    for (size_t i = 0; i < header.collisionCount; ++i) {
        uint16_t recordOffsetToken;
        const size_t entryOffset = offsetTable +
                                   (static_cast<size_t>(header.propertyRecordCount) +
                                    static_cast<size_t>(header.controllerRecordCount) + i) *
                                       sizeof(uint16_t);
        std::memcpy(&recordOffsetToken, data + entryOffset, sizeof(recordOffsetToken));
        result.push_back(parseAlodV2CollisionRecord(
            data, dataSize, directoryOffset, recordOffsetToken));
    }
    return result;
}

enum class AlodPropertyKind {
    // ALNodeImp::Init registers a much larger runtime namespace, including
    // identity, hierarchy, display/material, render-state, posture, and
    // collision properties. Only the names below have explicit clean-room
    // classifier entries; the local ALOD corpus authored-property audit found
    // ParentNodeID, MeshID, and Texture0ID, while the remaining registry names
    // are runtime capabilities or asset-extension candidates rather than proof
    // of serialized ALOD fields.
    Unknown,
    ParentNodeId,
    TextureId,
    MeshId,
    Position,
    Position2D,
    Position2DProxy,
    WorldPosition,
    EulerRotationOrder,
    Euler,
    Quaternion,
    LocalMatrix,
    Scale,
    Rotation,
    Center,
    Marker,
    HFlip,
    VFlip,
};

// ParentCalcType is a runtime posture selector in the native node system: the
// native setter stores a ParentCalcTypeList table index in posture +0x33 and
// the getter maps that index back to a 16-bit enum. It is intentionally not
// classified as an authored ALOD field here because the generic ALOD loader
// path does not consume such a field.
// CollisionEnable is likewise runtime-only: node word +0x14 bit 24 stores the
// inverse enable state, and changing it refreshes attached collision objects;
// group nodes propagate the state to descendants. The generic ALOD collision
// loader consumes only the shape type ID and does not read this flag. The
// generic property getter/setter mirrors this inverse bit and dispatches the
// setter through the node vtable, while the script getter remains a stub.
// CompleteDestroy is another runtime-only node flag: its generic property
// vtable maps a one-byte boolean to node word +0x14 bit 23 (0x00800000), while
// the shipped script wrappers are stubs. It is not an authored ALOD field.
// FamilyBits is also runtime-only: the generic property maps a 32-bit value to
// node/updater +0x40, and node/group setters maintain scene family membership,
// update state, and group-child propagation. The authored ALOD parser leaves
// this runtime scene-control value out.
// Enable is a runtime/update flag: node/updater +0x14 bit 9 stores inverse
// enabled state, bit 0 is derived active state, and node enable also forwards
// to ALDraw. The generic property is retained as a runtime contract only.
// Draw-priority properties read/write ALDraw +0x06 through the 4096.0 fixed
// point conversion and group nodes propagate/clamp the live render-order value;
// script setters are stubs, so this remains runtime-only here.
// TotalDisp is read-only through the generic property: it reflects ALDraw
// +0x10 halfword bit 8, while the script getter is a stub and no setter is
// available. Keep it out of the fixed authored ALOD model.
// PostureType is a generic property conversion: its getter classifies posture
// kinds into 0/1/2, while setting 1 or 2 can replace the node posture object
// and invalidate attached collision links. Preserve the property payload and
// do not model it as a fixed serialized enum field here.
// MotionIDBase is a generic 32-bit node property at +0x5c. GetCurrentMotionID
// subtracts it from the active motion ID; keep it as a generic property/value
// contract and do not conflate it with the ALOD header defaultMotionId field.
// Native skew is another runtime posture path: SetSkewCheck upgrades to the
// 0x80-byte AL2DParentSkewPosture (kind 5), whose X/Y values live at +0x78/+0x7c;
// the generic SkewX/SkewY property vtables do read/write those fields and mark
// the posture dirty, while the shipped script skew setters/getters are stubs.
// This remains runtime-only and is not an authored ALOD field represented by
// the asset parser.

// Runtime material state word at ALMaterialImp +0x0c. These helpers mirror
// the native node/material setters; this is not an assertion that an ALOD
// property payload is serialized as this word.
struct AlodMaterialStateWord {
    uint32_t raw = 0;

    // ColorOperationRate is registered by the native node property system,
    // but has no getter/setter or storage consumer in this ELF; it is not
    // represented in this packed word.

    static constexpr uint32_t kAlphaTestRefMask = 0x000000ffu;
    static constexpr uint32_t kAlphaTestEnableMask = 0x00000100u;
    static constexpr uint32_t kStencilTestEnableMask = 0x00000200u;
    static constexpr uint32_t kColorWriteEnableMask = 0x00002000u;
    static constexpr uint32_t kZWriteEnableMask = 0x00004000u;
    static constexpr uint32_t kZTestEnableMask = 0x00008000u;
    static constexpr uint32_t kColorOperationMask = 0x00030000u;
    static constexpr uint32_t kCullModeMask = 0x00180000u;
    static constexpr uint32_t kStencilWriteEnableMask = 0x00400000u;
    static constexpr uint32_t kBlendModeMask = 0xf0000000u;

    uint8_t alphaTestRef() const {
        return static_cast<uint8_t>(raw & kAlphaTestRefMask);
    }
    bool alphaTestEnable() const { return (raw & kAlphaTestEnableMask) != 0; }
    bool stencilTestEnable() const { return (raw & kStencilTestEnableMask) != 0; }
    bool colorWriteEnable() const { return (raw & kColorWriteEnableMask) != 0; }
    bool zWriteEnable() const { return (raw & kZWriteEnableMask) != 0; }
    bool zTestEnable() const { return (raw & kZTestEnableMask) != 0; }
    uint8_t colorOperation() const {
        return static_cast<uint8_t>((raw & kColorOperationMask) >> 16);
    }
    uint8_t cullMode() const {
        return static_cast<uint8_t>((raw & kCullModeMask) >> 19);
    }
    bool stencilWriteEnable() const {
        return (raw & kStencilWriteEnableMask) != 0;
    }
    uint8_t blendMode() const {
        return static_cast<uint8_t>((raw & kBlendModeMask) >> 28);
    }

    void setAlphaTestRef(uint8_t value) {
        raw = (raw & ~kAlphaTestRefMask) | value;
    }
    void setAlphaTestEnable(bool enabled) {
        raw = enabled ? raw | kAlphaTestEnableMask : raw & ~kAlphaTestEnableMask;
    }
    void setStencilTestEnable(bool enabled) {
        raw = enabled ? raw | kStencilTestEnableMask : raw & ~kStencilTestEnableMask;
    }
    void setColorWriteEnable(bool enabled) {
        raw = enabled ? raw | kColorWriteEnableMask : raw & ~kColorWriteEnableMask;
    }
    void setZWriteEnable(bool enabled) {
        raw = enabled ? raw | kZWriteEnableMask : raw & ~kZWriteEnableMask;
    }
    void setZTestEnable(bool enabled) {
        raw = enabled ? raw | kZTestEnableMask : raw & ~kZTestEnableMask;
    }
    void setColorOperation(uint32_t value) {
        raw = (raw & ~kColorOperationMask) | (value << 16);
    }
    void setCullMode(uint32_t value) {
        raw = (raw & ~kCullModeMask) | (value << 19);
    }
    void setStencilWriteEnable(bool enabled) {
        raw = enabled ? raw | kStencilWriteEnableMask : raw & ~kStencilWriteEnableMask;
    }
    void setBlendMode(uint32_t value) {
        raw = (raw & ~kBlendModeMask) | (value << 28);
    }
};

// ALDraw +0x10 carries a separate parent-color-link flag at bit 13. The
// native SetParentColorLink path uses this flag to share/refresh the parent
// material color block; it is not part of ALMaterialImp +0x0c.
struct AlodDrawStateWord {
    uint16_t raw = 0;
    static constexpr uint16_t kParentColorLinkMask = 0x2000u;

    bool parentColorLink() const { return (raw & kParentColorLinkMask) != 0; }
    void setParentColorLink(bool enabled) {
        raw = enabled ? static_cast<uint16_t>(raw | kParentColorLinkMask)
                      : static_cast<uint16_t>(raw & ~kParentColorLinkMask);
    }
};

struct AlodPropertyBinding {
    AlodPropertyKind kind = AlodPropertyKind::Unknown;
    int slot = -1;                 // Texture0ID/Texture1ID slot; otherwise -1
};

inline AlodPropertyBinding classifyAlodPropertyName(std::string_view name) {
    if (name == "ParentNodeID") return {AlodPropertyKind::ParentNodeId, -1};
    if (name == "Texture0ID") return {AlodPropertyKind::TextureId, 0};
    if (name == "Texture1ID") return {AlodPropertyKind::TextureId, 1};
    if (name == "MeshID") return {AlodPropertyKind::MeshId, -1};
    // These names are registered by ALNodeImp::Init in the target ELF. They
    // are generic node-property registry entries, not proof that an authored
    // AMT stream uses the same name or selects a particular channel index.
    if (name == "Pos" || name == "Position") return {AlodPropertyKind::Position, -1};
    if (name == "Pos2D") return {AlodPropertyKind::Position2D, -1};
    if (name == "2DPos") return {AlodPropertyKind::Position2DProxy, -1};
    if (name == "WorldPos") return {AlodPropertyKind::WorldPosition, -1};
    if (name == "EulerRotOrder") return {AlodPropertyKind::EulerRotationOrder, -1};
    if (name == "Euler") return {AlodPropertyKind::Euler, -1};
    if (name == "Quat") return {AlodPropertyKind::Quaternion, -1};
    if (name == "LocalMatrix") return {AlodPropertyKind::LocalMatrix, -1};
    if (name == "Scale") return {AlodPropertyKind::Scale, -1};
    if (name == "Rot") return {AlodPropertyKind::Rotation, -1};
    if (name == "Center") return {AlodPropertyKind::Center, -1};
    if (name == "Marker") return {AlodPropertyKind::Marker, -1};
    if (name == "HFlip") return {AlodPropertyKind::HFlip, -1};
    if (name == "VFlip") return {AlodPropertyKind::VFlip, -1};
    return {};
}

// Component shapes recovered from ALNodeImp::Init. A zero result means that
// the registry entry is scalar or has a variable/opaque property payload.
inline unsigned alodPropertyComponentCount(AlodPropertyKind kind) {
    switch (kind) {
    case AlodPropertyKind::Position:
    case AlodPropertyKind::WorldPosition:
    case AlodPropertyKind::Euler:
    case AlodPropertyKind::Scale:
    case AlodPropertyKind::Center:
        return 3;
    case AlodPropertyKind::Position2D:
        return 2;
    case AlodPropertyKind::Position2DProxy:
        return 1;
    case AlodPropertyKind::Quaternion:
        return 4;
    case AlodPropertyKind::EulerRotationOrder:
    case AlodPropertyKind::Rotation:
    case AlodPropertyKind::Marker:
    case AlodPropertyKind::HFlip:
    case AlodPropertyKind::VFlip:
        return 1;
    case AlodPropertyKind::LocalMatrix:
    case AlodPropertyKind::Unknown:
    case AlodPropertyKind::ParentNodeId:
    case AlodPropertyKind::TextureId:
    case AlodPropertyKind::MeshId:
        return 0;
    }
    return 0;
}

struct AlodPropertyValueShape {
    uint32_t nativeValueType = 0;
    uint32_t valueBytes = 0;
    unsigned componentCount = 0;
    bool opaque = true;
};

// Native value contracts recovered from the property-class vtables. A zero
// nativeValueType means the class's value type is not yet identified; it does
// not mean that the payload is zero bytes. The two-dimensional node proxy is
// intentionally distinct from the Pos2D vector composite.
inline AlodPropertyValueShape alodPropertyValueShape(AlodPropertyKind kind) {
    switch (kind) {
    case AlodPropertyKind::Position:
    case AlodPropertyKind::WorldPosition:
    case AlodPropertyKind::Scale:
    case AlodPropertyKind::Center:
        return {9, 12, 3, false}; // ALVectorPropImp
    case AlodPropertyKind::Position2D:
        return {7, 8, 2, false}; // ALVector2PropImp
    case AlodPropertyKind::Position2DProxy:
        return {0x25, 4, 1, false}; // ALNode2DPosProp
    case AlodPropertyKind::Euler:
        // The class metadata reports 12 bytes/3 elements, but its native
        // GetValueCopy copies three halfwords while its vector adapter reads
        // and writes three signed int32 components. Keep the metadata shape
        // and leave the copy representation non-direct below.
        return {0x11, 12, 3, false}; // ALEulerAnglesPropImp
    case AlodPropertyKind::Quaternion:
        return {10, 16, 4, false}; // ALVector4PropImp
    case AlodPropertyKind::LocalMatrix:
        return {0x15, 64, 16, false}; // ALLocalMatrixPropImp
    case AlodPropertyKind::Rotation:
        return {0x0f, 4, 1, false}; // ALAnglePropImp-backed node rotation
    case AlodPropertyKind::EulerRotationOrder:
        // ALEulerRotOrderPropImp copies one byte: values 0..5 select XYZ,
        // XZY, YXZ, YZX, ZXY, and ZYX. The property-class type code is not
        // exposed by this ELF, so nativeValueType remains zero.
        return {0, 1, 1, false};
    case AlodPropertyKind::Marker:
        // ALNodeMarkerProp copies one uint16 marker ID. Its GetHexLength is
        // four characters, but the value payload itself is two bytes.
        return {0, 2, 1, false};
    case AlodPropertyKind::HFlip:
    case AlodPropertyKind::VFlip:
        // The node flip properties copy one boolean byte and dispatch it to
        // posture state; their registry type code is not needed here.
        return {0, 1, 1, false};
    case AlodPropertyKind::ParentNodeId:
    case AlodPropertyKind::TextureId:
    case AlodPropertyKind::MeshId:
        return {0, 4, 1, false};
    case AlodPropertyKind::Unknown:
        return {};
    }
    return {};
}

// ALVectorPropImp/ALVector2PropImp/ALVector4PropImp and the node's direct
// vector properties use ALMemCopyFunc for their complete value payload. Euler
// is intentionally excluded: its adapter rounds float components to signed
// int32 values and its GetValueCopy currently copies three halfwords despite
// the class's 12-byte metadata. Rot's proxy, 2DPos's four-byte proxy, and
// LocalMatrix remain opaque despite their known value sizes because their
// property-specific copy semantics are not the same direct-vector contract.
inline bool alodPropertyUsesDirectFloatArray(AlodPropertyKind kind) {
    switch (kind) {
    case AlodPropertyKind::Position:
    case AlodPropertyKind::Position2D:
    case AlodPropertyKind::WorldPosition:
    case AlodPropertyKind::Quaternion:
    case AlodPropertyKind::Scale:
    case AlodPropertyKind::Center:
        return true;
    case AlodPropertyKind::Unknown:
    case AlodPropertyKind::ParentNodeId:
    case AlodPropertyKind::TextureId:
    case AlodPropertyKind::MeshId:
    case AlodPropertyKind::Position2DProxy:
    case AlodPropertyKind::EulerRotationOrder:
    case AlodPropertyKind::Euler:
    case AlodPropertyKind::LocalMatrix:
    case AlodPropertyKind::Rotation:
    case AlodPropertyKind::Marker:
    case AlodPropertyKind::HFlip:
    case AlodPropertyKind::VFlip:
        return false;
    }
    return false;
}

// WorldPos is registered with the native 0x4000 access flags and its class
// exposes only GetValueCopy in this ELF. It is a resolved runtime projection,
// not a mutable authored transform property.
inline bool alodPropertyIsReadOnly(AlodPropertyKind kind) {
    return kind == AlodPropertyKind::WorldPosition;
}

// Runtime setter boundaries recovered from the native node-property classes:
// Quat consumes 16 bytes and converts/upgrades the resolved posture as needed;
// Scale consumes three floats but multiplies them by the property-instance
// factor at +0x24 before writing posture state. These are engine contracts,
// not claims that an authored ALOD record contains a matching property name.

inline std::vector<float> parseAlodDirectFloatPropertyValue(
    const uint8_t* data, size_t dataSize, size_t offset, AlodPropertyKind kind) {
    if (!alodPropertyUsesDirectFloatArray(kind)) {
        throw std::runtime_error("ALOD: property is not a direct float array");
    }
    const AlodPropertyValueShape shape = alodPropertyValueShape(kind);
    if (shape.valueBytes == 0 || shape.valueBytes % sizeof(float) != 0 ||
        offset > dataSize || shape.valueBytes > dataSize - offset) {
        throw std::runtime_error("ALOD: direct float property out of bounds");
    }
    std::vector<float> values(shape.valueBytes / sizeof(float));
    std::memcpy(values.data(), data + offset, shape.valueBytes);
    return values;
}

inline uint32_t parseAlodFourBytePropertyValue(const uint8_t* data, size_t dataSize,
                                               size_t offset) {
    if (offset > dataSize || dataSize - offset < sizeof(uint32_t)) {
        throw std::runtime_error("ALOD: four-byte property value out of bounds");
    }
    uint32_t value;
    std::memcpy(&value, data + offset, sizeof(value));
    return value;
}

// The registered 2DPos proxy (native type 0x25) exposes a four-byte value,
// but its property class treats that value as two signed 16-bit coordinates.
// GetValueCopy truncates the underlying float pair to int16; SetValue converts
// the two int16 values back to floats and marks the node posture dirty.
struct AlodNode2DPosPropertyValue {
    int16_t x = 0;
    int16_t y = 0;
};
static_assert(sizeof(AlodNode2DPosPropertyValue) == 4, "");

inline AlodNode2DPosPropertyValue parseAlodNode2DPosPropertyValue(
    const uint8_t* data, size_t dataSize, size_t offset) {
    if (offset > dataSize || dataSize - offset < sizeof(AlodNode2DPosPropertyValue)) {
        throw std::runtime_error("ALOD: 2DPos proxy value out of bounds");
    }
    AlodNode2DPosPropertyValue result;
    std::memcpy(&result, data + offset, sizeof(result));
    return result;
}

// LocalMatrix is a native 0x15/64-byte property. The getter obtains a
// temporary ALMatrixUM and copies exactly sixteen float words; no current
// consumer proves row/column naming, so retain the ordered raw float image.
inline std::vector<float> parseAlodLocalMatrixPropertyValue(
    const uint8_t* data, size_t dataSize, size_t offset) {
    constexpr size_t kMatrixFloatCount = 16;
    constexpr size_t kMatrixBytes = kMatrixFloatCount * sizeof(float);
    if (offset > dataSize || dataSize - offset < kMatrixBytes) {
        throw std::runtime_error("ALOD: LocalMatrix value out of bounds");
    }
    std::vector<float> result(kMatrixFloatCount);
    std::memcpy(result.data(), data + offset, kMatrixBytes);
    return result;
}

// Rot is the node's native four-byte angle property (type 0x0f). The
// property getter/setter pass an int32 directly to/from posture vtable slots
// +0xa0/+0x9c. Preserve the raw integer; this ELF does not prove its authored
// angular unit or a portable degree conversion.
inline int32_t parseAlodRotationPropertyValue(const uint8_t* data, size_t dataSize,
                                              size_t offset) {
    if (offset > dataSize || dataSize - offset < sizeof(int32_t)) {
        throw std::runtime_error("ALOD: Rot value out of bounds");
    }
    int32_t value;
    std::memcpy(&value, data + offset, sizeof(value));
    return value;
}

// ALAnglePropImp::SetAsString/GetAsString establish the native fixed-angle
// conversion: raw = degrees * (65536/360), with symmetric nearest-integer
// rounding; display conversion rounds to hundredths before applying 0.01.
inline int32_t alodRotationRawFromDegrees(float degrees) {
    constexpr float kRawUnitsPerDegree = 182.04444444444445f;
    const float scaled = degrees * kRawUnitsPerDegree;
    return static_cast<int32_t>(scaled < 0.0f ? scaled - 0.5f : scaled + 0.5f);
}

inline float alodRotationDegreesFromRaw(int32_t rawValue) {
    constexpr float kDegreesPerRawUnit = 0.0054931640625f;
    return static_cast<float>(rawValue) * kDegreesPerRawUnit;
}

inline float alodRotationDisplayDegreesFromRaw(int32_t rawValue) {
    constexpr float kHundredthsPerRawUnit = 0.54931640625f;
    const float hundredths = static_cast<float>(rawValue) * kHundredthsPerRawUnit;
    const float rounded = hundredths < 0.0f ? hundredths - 0.5f : hundredths + 0.5f;
    return static_cast<float>(static_cast<int32_t>(rounded)) * 0.01f;
}

inline uint8_t parseAlodEulerRotationOrderPropertyValue(const uint8_t* data,
                                                         size_t dataSize,
                                                         size_t offset) {
    if (offset >= dataSize) {
        throw std::runtime_error("ALOD: Euler rotation-order value out of bounds");
    }
    return data[offset];
}

inline uint16_t parseAlodMarkerPropertyValue(const uint8_t* data, size_t dataSize,
                                             size_t offset) {
    if (offset > dataSize || dataSize - offset < sizeof(uint16_t)) {
        throw std::runtime_error("ALOD: marker value out of bounds");
    }
    uint16_t value;
    std::memcpy(&value, data + offset, sizeof(value));
    return value;
}

inline bool alodPropertyZeroClears(AlodPropertyKind kind) {
    return kind == AlodPropertyKind::TextureId || kind == AlodPropertyKind::MeshId;
}

inline AlodV2ControllerRecord parseAlodV2ControllerRecord(
    const uint8_t* data, size_t dataSize, uint16_t directoryOffset,
    uint16_t recordOffsetToken) {
    const size_t recordOffset = static_cast<size_t>(directoryOffset) +
                                (recordOffsetToken & 0xfffeu) + 4;
    if (recordOffset > dataSize || dataSize - recordOffset < 6) {
        throw std::runtime_error("ALOD: controller record header out of bounds");
    }

    AlodV2ControllerRecord result;
    result.recordOffset = recordOffset;
    std::memcpy(&result.typeId, data + recordOffset, sizeof(result.typeId));
    const uint8_t propertyRefCount = data[recordOffset + 4];
    const uint8_t tailLength = data[recordOffset + 5];
    const size_t refsOffset = recordOffset + 6;
    const size_t tailOffset = refsOffset + static_cast<size_t>(propertyRefCount) * 6;
    if (propertyRefCount > (dataSize - refsOffset) / 6 ||
        tailOffset > dataSize || static_cast<size_t>(tailLength) > dataSize - tailOffset) {
        throw std::runtime_error("ALOD: controller record payload out of bounds");
    }

    result.propertyRefs.reserve(propertyRefCount);
    for (size_t i = 0; i < propertyRefCount; ++i) {
        AlodV2ControllerPropertyRef ref;
        std::memcpy(&ref.nodeId, data + refsOffset + i * 6, sizeof(ref.nodeId));
        std::memcpy(&ref.propertyIndex, data + refsOffset + i * 6 + 4,
                    sizeof(ref.propertyIndex));
        result.propertyRefs.push_back(ref);
    }
    result.authoredTail.assign(data + tailOffset, data + tailOffset + tailLength);
    return result;
}

inline std::vector<AlodV2ControllerRecord> parseAlodV2ControllerRecords(
    const uint8_t* data, size_t dataSize, uint16_t directoryOffset) {
    const AlodV2NodeHeader header =
        parseAlodV2NodeHeader(data, dataSize, directoryOffset);
    const size_t totalRecordCount = static_cast<size_t>(header.propertyRecordCount) +
                                    static_cast<size_t>(header.controllerRecordCount) +
                                    static_cast<size_t>(header.collisionCount);
    const size_t offsetTable = static_cast<size_t>(directoryOffset) + 0x0c;
    if (offsetTable > dataSize ||
        totalRecordCount > (dataSize - offsetTable) / sizeof(uint16_t)) {
        throw std::runtime_error("ALOD: controller offset table out of bounds");
    }

    std::vector<AlodV2ControllerRecord> result;
    result.reserve(header.controllerRecordCount);
    for (size_t i = 0; i < header.controllerRecordCount; ++i) {
        uint16_t recordOffsetToken;
        const size_t entryOffset = offsetTable +
                                   (static_cast<size_t>(header.propertyRecordCount) + i) *
                                       sizeof(uint16_t);
        std::memcpy(&recordOffsetToken, data + entryOffset, sizeof(recordOffsetToken));
        result.push_back(parseAlodV2ControllerRecord(
            data, dataSize, directoryOffset, recordOffsetToken));
    }
    return result;
}


// ── ETC1 RGB8 block decoder (Khronos ETC1 spec, public format) ──
// The Yamanote scene textures are ALIG mode-1 containers whose pixelFourcc is
// ETC1 (verified against YamanoteBTextureN0.aar: 4096×4096, mip0 payload
// 8 MiB = (4096/4)*(4096/4)*8 bytes). This decoder expands a block stream to
// tightly-packed RGB8 (3 bytes/pixel, row-major).
//
// Block layout — the ETC1 / OES_compressed_ETC1_RGB8_texture spec layout,
// stated in BYTES so there is no endianness ambiguity (the block is a
// big-endian 64-bit word; expressing it as bytes avoids the trap the previous
// version of this decoder fell into — it assembled the word little-endian and
// then indexed it with big-endian bit numbers, so every field was scrambled).
//
//   byte3 [1] diff   1 = differential mode (base2 = base1 + 3-bit signed)
//   byte3 [0] flip   0 = two vertical 2x4 halves side-by-side (split by
//                     column: sub-block 0 = columns 0-1, sub-block 1 =
//                     columns 2-3); 1 = two horizontal 4x2 halves stacked
//                     (split by row: sub-block 0 = rows 0-1, sub-block 1 =
//                     rows 2-3). OES_compressed_ETC1_RGB8_texture:
//                     "If flipbit=0, the block is divided into two 2x4
//                     subblocks side-by-side ... If flipbit=1, the block is
//                     divided into two 4x2 subblocks on top of each other"
//                     (sub-block 1 = the first in reading order, cf. the
//                     R1/table-cw1 codewords). An earlier version of this
//                     decoder had the flip test reversed — it decoded each
//                     block with the wrong half's base+table, which smears
//                     facade art into a pale, low-contrast blur (the
//                     2026-09-23 "washed-out red-brick city" defect).
//   diff = 1 (differential):
//     byte0 [7:3] R1(5)  byte0 [2:0] dR(3, signed)
//     byte1 [7:3] G1(5)  byte1 [2:0] dG(3, signed)
//     byte2 [7:3] B1(5)  byte2 [2:0] dB(3, signed)
//   diff = 0 (individual):
//     byte0 [7:4] R1(4)  byte0 [3:0] R2(4)
//     byte1 [7:4] G1(4)  byte1 [3:0] G2(4)
//     byte2 [7:4] B1(4)  byte2 [3:0] B2(4)
//   byte3 [7:5] intensity-table index, sub-block 0
//   byte3 [4:2] intensity-table index, sub-block 1
//   bytes 4-5   pixel-index MSB plane   bytes 6-7  pixel-index LSB plane
//     Both planes are indexed COLUMN-major: bit (x*4 + y) of the 16-bit plane
//     belongs to pixel (x, y), bit 0 = pixel (0, 0).
// Per-pixel: rgb = clamp(base[subblock] + table[tableIndex][(msb<<1)|lsb]).
//
// Modifier table in spec order — the 2-bit pixel index selects the column
// directly (0 = +small, 1 = +large, 2 = -small, 3 = -large).
static constexpr int kEtc1IntensityTables[8][4] = {
    {2, 8, -2, -8},     {5, 17, -5, -17},   {9, 29, -9, -29},   {13, 42, -13, -42},
    {18, 60, -18, -60}, {24, 80, -24, -80}, {33, 106, -33, -106}, {47, 183, -47, -183},
};

inline int etc1Extend5(int v) { return (v << 3) | (v >> 2); }
inline int etc1Extend4(int v) { return (v << 4) | v; }

inline bool decodeEtc1Block(const uint8_t block[8], uint8_t outRgb[4][4][3]) {
    const int flip = block[3] & 1;
    const int diff = (block[3] >> 1) & 1;

    int base[2][3];  // base[0] = sub-block 0, base[1] = sub-block 1
    if (diff) {
        for (int c = 0; c < 3; ++c) {
            const int b1 = block[c] >> 3;                 // 5-bit base
            int d = block[c] & 0x7;                       // 3-bit two's complement
            if (d & 0x4) d -= 8;
            base[0][c] = etc1Extend5(b1);
            // ETC1 encoders keep b1+d inside 0..31 (ETC2 reuses the overflow
            // for other modes); clamp defensively rather than wrap.
            base[1][c] = etc1Extend5(std::clamp(b1 + d, 0, 31));
        }
    } else {
        for (int c = 0; c < 3; ++c) {
            base[0][c] = etc1Extend4(block[c] >> 4);
            base[1][c] = etc1Extend4(block[c] & 0xF);
        }
    }

    const int tblIdx[2] = { (block[3] >> 5) & 0x7, (block[3] >> 2) & 0x7 };
    const uint32_t msbPlane = static_cast<uint32_t>(block[4]) << 8 | block[5];
    const uint32_t lsbPlane = static_cast<uint32_t>(block[6]) << 8 | block[7];

    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
            const int bit = x * 4 + y;   // column-major pixel-index ordering
            const int code = static_cast<int>(((msbPlane >> bit) & 1) << 1 |
                                              ((lsbPlane >> bit) & 1));
            // Sub-block assignment (spec flipbit): flip=0 divides the
            // block into two 2x4 vertical halves side-by-side (sub-block 0
            // = columns 0-1, sub-block 1 = columns 2-3); flip=1 divides it
            // into two 4x2 horizontal halves on top of each other
            // (sub-block 0 = rows 0-1, sub-block 1 = rows 2-3). Cross-
            // checked against the Khronos-conformant reference decoder
            // (android frameworks/native ETC1/etc1.cpp decode_subblock:
            // `if (second) { if (flipped) baseY = 2; else baseX = 2; }`).
            const int half = flip ? (y >= 2 ? 1 : 0) : (x >= 2 ? 1 : 0);
            const int m = kEtc1IntensityTables[tblIdx[half]][code];
            outRgb[y][x][0] = static_cast<uint8_t>(std::clamp(base[half][0] + m, 0, 255));
            outRgb[y][x][1] = static_cast<uint8_t>(std::clamp(base[half][1] + m, 0, 255));
            outRgb[y][x][2] = static_cast<uint8_t>(std::clamp(base[half][2] + m, 0, 255));
        }
    }
    return true;
}

// Table-driven ETC1 decode of a whole image (the speed path of decodeEtc1Rgb8 and the EC1A decoders; decodeEtc1Block above is the
// per-block reference the tests compare against). A block's two sub-blocks have four colours each (base + the table's four
// modifiers, clamped exactly like decodeEtc1Block, through a 768-entry clamp table), packed as r | g << 8 | b << 16, so a pixel is
// a 2-bit lookup and a store instead of three std::clamp calls. Output: kStride bytes per pixel; the pixel's colour goes to bytes
// 0..2 (kRedOnly: only the red byte is written, the stride is then 1 for the EC1A mask), the other bytes of a pixel are left
// untouched. Interior blocks (full 4x4) are unrolled; for the RGB8 stride a 4-byte store is used where the byte past the pixel
// belongs to a pixel of the next block, which is written later (the last block column and the edges store byte by byte).
inline const uint8_t* etc1ClampTable() {
    struct Table {
        uint8_t v[768];   // v[i] = clamp(i - 256, 0, 255): base (0..255) + modifier (-183..183) + 256
        Table() {
            for (int i = 0; i < 768; ++i) v[i] = static_cast<uint8_t>(std::clamp(i - 256, 0, 255));
        }
    };
    static const Table t;
    return t.v;
}

// The 4-byte store of an r|g<<8|b<<16 word writes r, g, b, 0 in memory order only on a little-endian host.
#if defined(__BYTE_ORDER__) && (__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__)
static constexpr bool kEtc1WideStore = true;
#else
static constexpr bool kEtc1WideStore = false;
#endif

template <int kStride, bool kRedOnly>
inline void decodeEtc1Pixels(const uint8_t* stream, int width, int height, uint8_t* out) {
    const uint8_t* const clampT = etc1ClampTable();
    const size_t W = static_cast<size_t>(width), H = static_cast<size_t>(height);
    const size_t blocksX = (W + 3) / 4;
    const size_t blocksY = (H + 3) / 4;
    const size_t rowBytes = W * kStride;
    for (size_t by = 0; by < blocksY; ++by) {
        const size_t y0 = by * 4;
        const int rows = (y0 + 4 <= H) ? 4 : static_cast<int>(H - y0);
        const uint8_t* block = stream + by * blocksX * 8;
        uint8_t* rowOut = out + y0 * rowBytes;
        for (size_t bx = 0; bx < blocksX; ++bx, block += 8) {
            const int flip = block[3] & 1;
            const int diff = (block[3] >> 1) & 1;
            int base[2][3];
            if (diff) {
                for (int c = 0; c < 3; ++c) {
                    const int b1 = block[c] >> 3;
                    int d = block[c] & 0x7;
                    if (d & 0x4) d -= 8;
                    base[0][c] = etc1Extend5(b1);
                    base[1][c] = etc1Extend5(std::clamp(b1 + d, 0, 31));
                }
            } else {
                for (int c = 0; c < 3; ++c) {
                    base[0][c] = etc1Extend4(block[c] >> 4);
                    base[1][c] = etc1Extend4(block[c] & 0xF);
                }
            }
            const int tblIdx[2] = {(block[3] >> 5) & 0x7, (block[3] >> 2) & 0x7};
            uint32_t pal[2][4];
            for (int h = 0; h < 2; ++h) {
                for (int code = 0; code < 4; ++code) {
                    const int m = kEtc1IntensityTables[tblIdx[h]][code] + 256;
                    uint32_t col = clampT[base[h][0] + m];
                    if (!kRedOnly) col |= static_cast<uint32_t>(clampT[base[h][1] + m]) << 8 |
                                          static_cast<uint32_t>(clampT[base[h][2] + m]) << 16;
                    pal[h][code] = col;
                }
            }
            // the pixel-index planes, column-major (bit x*4 + y): the 4-bit column x of each plane, one bit per row y
            const uint32_t msbPlane = static_cast<uint32_t>(block[4]) << 8 | block[5];
            const uint32_t lsbPlane = static_cast<uint32_t>(block[6]) << 8 | block[7];
            uint32_t ms[4], ls[4];
            for (int x = 0; x < 4; ++x) {
                ms[x] = (msbPlane >> (x * 4)) & 0xF;
                ls[x] = (lsbPlane >> (x * 4)) & 0xF;
            }
            const size_t x0 = bx * 4;
            const int cols = (x0 + 4 <= W) ? 4 : static_cast<int>(W - x0);
            uint8_t* d = rowOut + x0 * kStride;
            auto store = [](uint8_t* dp, uint32_t col, bool wide) {
                if (kRedOnly) {
                    dp[0] = static_cast<uint8_t>(col);
                } else if (wide) {
                    std::memcpy(dp, &col, 4);   // little-endian: r, g, b, 0; the 4th byte is overwritten by the next pixel
                } else {
                    dp[0] = static_cast<uint8_t>(col);
                    dp[1] = static_cast<uint8_t>(col >> 8);
                    dp[2] = static_cast<uint8_t>(col >> 16);
                }
            };
            if (rows == 4 && cols == 4) {
                // kStride 3 and a following block in the row: the byte past the 4th pixel is the next block's first pixel
                const bool wide = kEtc1WideStore && (kStride == 3) && (bx + 1 < blocksX);
                for (int y = 0; y < 4; ++y, d += rowBytes) {
                    const int hy = flip ? (y >> 1) : 0;
                    // flip = 0: the sub-block is the column pair (x >> 1); flip = 1: the row pair (y >> 1)
                    store(d + 0 * kStride, pal[flip ? hy : 0][(((ms[0] >> y) & 1) << 1) | ((ls[0] >> y) & 1)], wide);
                    store(d + 1 * kStride, pal[flip ? hy : 0][(((ms[1] >> y) & 1) << 1) | ((ls[1] >> y) & 1)], wide);
                    store(d + 2 * kStride, pal[flip ? hy : 1][(((ms[2] >> y) & 1) << 1) | ((ls[2] >> y) & 1)], wide);
                    store(d + 3 * kStride, pal[flip ? hy : 1][(((ms[3] >> y) & 1) << 1) | ((ls[3] >> y) & 1)], wide);
                }
            } else {
                for (int y = 0; y < rows; ++y, d += rowBytes) {
                    for (int x = 0; x < cols; ++x) {
                        const int code = static_cast<int>((((ms[x] >> y) & 1) << 1) | ((ls[x] >> y) & 1));
                        const int half = flip ? (y >> 1) : (x >> 1);
                        store(d + static_cast<size_t>(x) * kStride, pal[half][code], false);
                    }
                }
            }
        }
    }
}

// ETC1 stream → RGB8. Width/height are the image dimensions; the stream must
// hold ceil(w/4)*ceil(h/4)*8 bytes. Out of `outRgb8` must be w*h*3 bytes.
inline bool decodeEtc1Rgb8(const uint8_t* stream, size_t streamSize,
                           int width, int height, uint8_t* outRgb8) {
    if (width <= 0 || height <= 0) return false;
    const size_t blocksX = static_cast<size_t>((width + 3) / 4);
    const size_t blocksY = static_cast<size_t>((height + 3) / 4);
    if (streamSize < blocksX * blocksY * 8) return false;
    decodeEtc1Pixels<3, false>(stream, width, height, outRgb8);
    return true;
}

// ETC1 stream size for a given dimension (ceil(w/4)*ceil(h/4)*8).
inline size_t etc1StreamSize(int width, int height) {
    return static_cast<size_t>((width + 3) / 4) * ((height + 3) / 4) * 8;
}


// ── ALIG mode-1 ETC1 payload: extract + decode ──
// ALTX children are ALIG images; the scene atlases (MergeImage*.atx) are
// mode-1 ALIG with pixelFourcc "ETC1" and a single mip (verified against
// YamanoteBTextureN0.aar/N5.aar). firstMipDataOffset is relative to the ALIG
// header start. The stream holds mipCount levels, each
// ceil(w/2^i/4)*ceil(h/2^i/4)*8 bytes (ETC1 is not mip-chained).
struct AligEtc1Image {
    int width = 0;
    int height = 0;
    int mipCount = 1;
    size_t streamOffset = 0;   // offset of the ETC1 stream within the file
    size_t streamSize = 0;
    std::vector<uint8_t> rgb8; // mip0 decoded (width*height*3) when requested
    std::vector<uint8_t> rgba8; // mip0 decoded RGBA (EC1A alpha variant)
    bool hasEc1aAlpha = false;  // true when the source fourcc was EC1A
                                // (rgba8's A holds the 4-bpp alpha plane)
    // The world-plane discard mask (decodeAligEc1aEtc1Mask): the alpha
    // stream as the original uploads it, ETC1 RED at colour size, w*h bytes.
    std::vector<uint8_t> ec1aMaskR8;
};

inline bool parseAligEtc1Image(const uint8_t* data, size_t dataSize, size_t aligOffset,
                               AligEtc1Image& out) {
    if (aligOffset >= dataSize) return false;
    try {
        AligHeader ah = parseAligHeader(data + aligOffset, dataSize - aligOffset);
        if (ah.pixelFourcc != 0x31435445u) return false;  // "ETC1" LE
        out.width = static_cast<int>(ah.width);
        out.height = static_cast<int>(ah.height);
        out.mipCount = ah.mipCount > 0 ? ah.mipCount : 1;
        out.streamOffset = aligOffset + ah.firstMipDataOffset;
        if (out.streamOffset > dataSize) return false;
        size_t avail = dataSize - out.streamOffset;
        size_t need = 0;
        int w = out.width, h = out.height;
        for (int m = 0; m < out.mipCount; ++m) {
            const size_t sz = etc1StreamSize(w, h);
            need += sz;
            w = (w + 1) / 2;
            h = (h + 1) / 2;
        }
        if (avail < need) return false;
        out.streamSize = need;
        return true;
    } catch (std::exception&) {
        return false;
    }
}

// Decode the mip-0 level of an ALIG ETC1 image into out.rgb8. Returns false
// on any parse/bounds failure (caller keeps out untouched then).
inline bool decodeAligEtc1Mip0(const uint8_t* data, size_t dataSize, size_t aligOffset,
                               AligEtc1Image& out) {
    if (!parseAligEtc1Image(data, dataSize, aligOffset, out)) return false;
    out.rgb8.resize(static_cast<size_t>(out.width) * out.height * 3);
    if (!decodeEtc1Rgb8(data + out.streamOffset, out.streamSize, out.width, out.height,
                        out.rgb8.data())) {
        out.rgb8.clear();
        return false;
    }
    return true;
}

// ── ALIG "EC1A" (ETC1 + 4-bpp alpha) decoder ──
// A second ALIG texture variant next to ETC1 (the gallery's BILD/YAMA
// placard art): identical container/header, fourcc "EC1A" (0x41314345),
// payload = the ETC1 RGB mip stream (w*h/16 8-byte blocks) followed by a
// 4-bpp alpha plane (w*h/2 bytes, low nibble per pixel). Returns RGBA8.
static constexpr uint32_t kAligFourccEc1a = 0x41314345u;  // "EC1A" LE

inline bool parseAligEc1aImage(const uint8_t* data, size_t dataSize,
                               size_t aligOffset, AligEtc1Image& out) {
    if (aligOffset >= dataSize) return false;
    try {
        AligHeader ah = parseAligHeader(data + aligOffset, dataSize - aligOffset);
        if (ah.pixelFourcc != kAligFourccEc1a) return false;
        out.width = static_cast<int>(ah.width);
        out.height = static_cast<int>(ah.height);
        out.mipCount = ah.mipCount > 0 ? ah.mipCount : 1;
        out.streamOffset = aligOffset + ah.firstMipDataOffset;
        if (out.streamOffset > dataSize) return false;
        const size_t rgbSize = etc1StreamSize(out.width, out.height);
        const size_t alphaSize =
            (static_cast<size_t>(out.width) * out.height) / 2;
        size_t need = rgbSize + alphaSize;
        int w = (out.width + 1) / 2, h = (out.height + 1) / 2;
        for (int m = 1; m < out.mipCount; ++m) {
            need += etc1StreamSize(w, h) + (static_cast<size_t>(w) * h) / 2;
            w = (w + 1) / 2;
            h = (h + 1) / 2;
        }
        if (dataSize - out.streamOffset < need) return false;
        out.streamSize = need;
        return true;
    } catch (std::exception&) {
        return false;
    }
}

// Decode mip-0 of an EC1A image into out.rgba8. The payload is the ETC1 RGB
// mip stream followed by a 4-bpp alpha plane (w*h/2 bytes): each byte packs
// TWO pixels — the even pixel takes the LOW nibble, the odd pixel the HIGH
// nibble — and a nibble n expands to alpha n*17 (n<<4|n), so 0→0, 1→17,
// F→255 (the BILD/YAMA placard art's ~55% opacity comes from mid nibbles).
inline bool decodeAligEc1aMip0(const uint8_t* data, size_t dataSize,
                               size_t aligOffset, AligEtc1Image& out) {
    if (!parseAligEc1aImage(data, dataSize, aligOffset, out)) return false;
    const size_t pixels = static_cast<size_t>(out.width) * out.height;
    const size_t rgbSize = etc1StreamSize(out.width, out.height);
    if (out.streamSize < rgbSize + (pixels + 1) / 2) {
        out.rgba8.clear();
        return false;
    }
    out.rgba8.assign(pixels * 4, 0xff);
    // s0 = the RGB color stream, decoded straight into the RGBA buffer (stride 4; the alpha byte is set below)
    if (rgbSize > out.streamSize || out.width <= 0 || out.height <= 0) {
        out.rgba8.clear();
        return false;
    }
    decodeEtc1Pixels<4, false>(data + out.streamOffset, out.width, out.height, out.rgba8.data());
    const uint8_t* alpha = data + out.streamOffset + rgbSize;
    for (size_t i = 0; i < pixels; ++i) {
        const uint8_t packed = alpha[i / 2];
        const int nib = (i & 1) ? (packed >> 4) : (packed & 0x0f);
        out.rgba8[i * 4 + 3] = static_cast<uint8_t>(nib * 17);
    }
    return true;
}

// World-plane discard mask. The original uploads the EC1A secondary (the
// alpha stream after the RGB stream) as GL_ETC1_RGB8_OES at colour size
// (the 2026-10-16 trace: a 2048x392 EC1A pair, both uploads 0x62000 bytes =
// w*h/2), and the world FS samples its RED channel. So the plane mask is the
// ETC1 red of that stream, not the nibble plane above (which stays the
// placard / rgba8 alpha). Fills out.ec1aMaskR8 (w*h bytes); false on any
// parse or bounds failure, leaving it empty.
inline bool decodeAligEc1aEtc1Mask(const uint8_t* data, size_t dataSize,
                                   size_t aligOffset, AligEtc1Image& out) {
    out.ec1aMaskR8.clear();
    if (!parseAligEc1aImage(data, dataSize, aligOffset, out)) return false;
    const size_t pixels = static_cast<size_t>(out.width) * out.height;
    const size_t rgbSize = etc1StreamSize(out.width, out.height);
    const size_t maskSize = etc1StreamSize(out.width, out.height);
    if (out.streamSize < rgbSize + maskSize) return false;
    if (out.width <= 0 || out.height <= 0 || maskSize > out.streamSize - rgbSize) return false;
    out.ec1aMaskR8.resize(pixels);   // the ETC1 RED of the alpha stream only (decodeEtc1Pixels<1, true>)
    decodeEtc1Pixels<1, true>(data + out.streamOffset + rgbSize, out.width, out.height, out.ec1aMaskR8.data());
    return true;
}

// ── Format-agnostic ALIG → RGB8 decode (scene atlases) ──
// The shipped scene atlases are NOT all ETC1: the slot-0 atlas of the
// Osaka (`OsakaTextureD0/N0`, 4096×2384) and Yamanote-A
// (`YamanoteATextureD0/N0`, 4096×2256) stage rows is authored as EC1A
// (ETC1 + a 4-bpp alpha plane), as are several slot-1 atlases on every
// line (`*TextureD1/N1`) and `JoinTextureD1`.  A decoder that only
// accepts ETC1 silently rejects them, which is exactly the 2026-08-13
// FLAG 5 "banded ribbon on Osaka" defect: the loader failed, no new
// texture was queued, and the ribbon kept sampling whatever atlas was
// uploaded before it (at boot, the 4096×344 YamanoteB N5 baseline).
//
// Fills `out.rgb8` for both fourccs. EC1A sources set
// `out.hasEc1aAlpha`; the world-plane discard mask the FS samples on
// unit 1 is the ETC1 red of the alpha stream (decodeAligEc1aEtc1Mask),
// and the 4-bpp nibble alpha plane is decodeAligEc1aMip0's rgba8 (this
// function does not fill rgba8: no scene-atlas caller reads it, and the
// RGBA temporary cost a 64 MB allocation + two full passes per plane);
// plain-ETC1 sources leave the flag false.  Returns false only when
// neither variant parses.
inline bool decodeAligSceneRgb8(const uint8_t* data, size_t dataSize,
                                size_t aligOffset, AligEtc1Image& out) {
    out.hasEc1aAlpha = false;
    if (decodeAligEtc1Mip0(data, dataSize, aligOffset, out)) {
        return out.width > 0 && out.height > 0 && !out.rgb8.empty();
    }
    if (!parseAligEc1aImage(data, dataSize, aligOffset, out)) return false;
    if (out.width <= 0 || out.height <= 0) return false;
    const size_t pixels = static_cast<size_t>(out.width) * out.height;
    const size_t rgbSize = etc1StreamSize(out.width, out.height);
    if (out.streamSize < rgbSize + (pixels + 1) / 2) return false;
    out.hasEc1aAlpha = true;
    out.rgb8.resize(pixels * 3);
    decodeEtc1Pixels<3, false>(data + out.streamOffset, out.width, out.height, out.rgb8.data());
    return true;
}

// ── ALTX payload walk (MergeImage.atx shape) ──
// ALTX header (12 bytes) + childDescriptorCount * 8-byte descriptors, then
// the ALIG children. Resolves every child to its ALIG blob (the first child
// of the scene atlases carries the ETC1 mip stream).
struct AltxImageChild {
    uint32_t resourceId = 0;
    uint16_t bounds = 0;
    uint16_t flags = 0;
    size_t aligOffset = 0;      // file offset of the child's ALIG header
    size_t aligSize = 0;        // bytes from the ALIG header to the end
};

inline std::vector<AltxImageChild> walkAltxChildren(const uint8_t* data, size_t dataSize,
                                                    size_t altxOffset = 0) {
    std::vector<AltxImageChild> children;
    if (altxOffset >= dataSize || dataSize - altxOffset < 12) return children;
    const uint8_t* p = data + altxOffset;
    const size_t rem = dataSize - altxOffset;
    if (std::memcmp(p, "ALTX", 4) != 0) return children;
    uint16_t childCount = 0;
    uint32_t imageDataOffset = 0;
    std::memcpy(&childCount, p + 6, 2);
    std::memcpy(&imageDataOffset, p + 8, 4);
    if (childCount == 0) return children;
    size_t descStart = 12;
    if (descStart + childCount * 8 > rem) return children;
    for (uint32_t i = 0; i < childCount; ++i) {
        AltxImageChild c;
        const uint8_t* d = p + descStart + i * 8;
        std::memcpy(&c.resourceId, d, 4);
        std::memcpy(&c.bounds, d + 4, 2);
        std::memcpy(&c.flags, d + 6, 2);
        // Child data region begins after the descriptor run (the atlases are
        // single-child; the ALIG sits at the first 8-byte-aligned position).
        const size_t region = descStart + childCount * 8;
        size_t off = region;
        if (off < imageDataOffset) off = imageDataOffset;
        // Skip padding to the ALIG magic.
        while (off + 4 <= rem) {
            if (std::memcmp(p + off, "ALIG", 4) == 0) break;
            off += 4;
        }
        c.aligOffset = altxOffset + off;
        c.aligSize = rem - off;
        children.push_back(c);
    }
    return children;
}


// ── AMS mesh resource walk (BLOCK_J J10, ALMeshLoaderAms family) ──
// Resolves the documented AMS surface: versioned header (parseAlmsHeader),
// the version-driven table layout (resolveAlmsLayout), material records,
// texture-ID table, and the mesh-block offset table. The per-block inline
// geometry layout is version-dependent and only partially documented (the
// <6 path uses the CreateWork bitfield header at block base+0x2c; newer
// versions build an inline representation in LoadAms itself); this walk
// therefore resolves each block's envelope (offset + size + the CreateWork
// bitfields when the header shape matches) and hands the raw bytes over.
struct AmsMeshBlock {
    size_t offset = 0;          // file offset of the block
    size_t size = 0;            // bytes to the next block / end of resource
    std::vector<uint8_t> raw;   // block bytes
    // CreateWork header bitfields (blocks whose layout matches):
    bool   hasGeometry = false; // hdr+1 == 1
    uint8_t flags2 = 0;         // hdr+2 (0x02 multi-UV, 0x04 bone-ID array)
    uint8_t posFormat = 0;      // hdr+3: 0=unused, 1=4B/f32, 3=2B/half
    uint8_t normalFormat = 0;   // hdr+4 low nibble
    uint8_t uv0Format = 0;      // hdr+5
    uint8_t attr3Format = 0;    // hdr+6
    uint8_t boneWeightFormat = 0; // hdr+7 low nibble
    int    weightsPerVertex = 0;  // hdr+7 high nibble + 1
    std::vector<uint8_t> headerBytes;
};

struct AmsResource {
    AlmsHeader header;
    AlmsResolvedLayout layout;
    std::vector<AlmsMaterialRecord> materials;
    std::vector<uint32_t> textureIds;
    std::vector<uint32_t> shaderIds;
    std::vector<AmsMeshBlock> blocks;
};

inline AmsResource parseAmsResource(const uint8_t* data, size_t dataSize) {
    AmsResource res;
    res.header = parseAlmsHeader(data, dataSize);
    res.layout = resolveAlmsLayout(res.header);

    // Table locations: version 10 headers carry the offsets themselves
    // (parseAlmsHeader fields); the resolveAlmsLayout heuristics cover the
    // compact older headers where the fields are absent. Prefer the inline
    // fields when they are plausibly in-bounds — verified against a real
    // v10 tree010_0.ams (material table at 0x28, texture table at 0x38,
    // mesh block table at 0x3c → block at 0x40).
    const uint16_t matTable = (res.header.materialTableOffset != 0 &&
                               res.header.materialTableOffset <= dataSize)
                                  ? res.header.materialTableOffset
                                  : static_cast<uint16_t>(res.layout.materialTableOffset);
    const uint16_t texTable = (res.header.textureIdTableOffset != 0 &&
                               res.header.textureIdTableOffset <= dataSize)
                                  ? res.header.textureIdTableOffset
                                  : static_cast<uint16_t>(res.layout.textureIdTableOffset);
    const uint16_t meshTable = (res.header.meshBlockOffsetTable != 0 &&
                                res.header.meshBlockOffsetTable <= dataSize)
                                   ? res.header.meshBlockOffsetTable
                                   : static_cast<uint16_t>(res.layout.meshBlockOffsetTable);

    // Material records (count from the header; stride per version). The
    // flag-driven cursor parser is spec-strict; an opaque record tail stops
    // the walk instead of failing the whole resource (the parameter block is
    // deliberately raw — BLOCK_J J10 notes the loader stores the aligned tail
    // pointer without a serialized length).
    for (uint32_t i = 0; i < res.header.materialCount; ++i) {
        if (res.layout.materialRecordStrideBytes == 0) break;
        const size_t off = matTable +
                           static_cast<size_t>(i) * res.layout.materialRecordStrideBytes;
        if (off > dataSize) break;
        const size_t avail = dataSize - off;
        try {
            res.materials.push_back(
                parseAlmsMaterialRecord(data + off, avail, res.header, i));
        } catch (std::exception&) {
            break;   // opaque tail: records beyond this point are unreliably
                     // positioned — stop rather than fabricate entries.
        }
    }

    // Texture-ID table (one u32 per texture).
    if (texTable != 0) {
        size_t avail = dataSize - texTable;
        size_t tableCount = avail / 4;
        if (res.header.textureCount > 0 &&
            res.header.textureCount < tableCount) {
            tableCount = res.header.textureCount;
        }
        res.textureIds = parseAlmsU32Table(data, dataSize, texTable, tableCount);
    }
    const uint32_t blockCount = res.layout.actualMeshBlockCount;
    if (meshTable != 0 && blockCount > 0 &&
        meshTable <= dataSize && blockCount <= (dataSize - meshTable) / 4) {
        std::vector<uint32_t> offsets = parseAlmsU32Table(data, dataSize, meshTable,
                                                          blockCount);
        // Block sizes: next block's offset minus this block's offset, clamped
        // to the resource end. The final block extends to the end of the
        // geometry stream (after the last table).
        std::vector<size_t> bounds;  // candidate stream ends
        bounds.push_back(dataSize);
        for (const auto& off : offsets) if (off <= dataSize) bounds.push_back(off);
        for (uint32_t i = 0; i < blockCount; ++i) {
            const size_t off = offsets[i];
            if (off > dataSize) continue;
            AmsMeshBlock b;
            b.offset = off;
            b.size = dataSize - off;
            for (const auto& end : bounds) {
                if (end > off && end - off < b.size) b.size = end - off;
            }
            b.raw.assign(data + off, data + off + std::min<size_t>(b.size, dataSize - off));
            // CreateWork-style bitfield interpretation (v<6 block header).
            if (b.raw.size() >= 12 && res.header.version < 6) {
                b.headerBytes.assign(b.raw.begin(), b.raw.begin() + 12);
                const uint8_t* h = b.raw.data();
                b.hasGeometry = h[1] == 1;
                b.flags2 = h[2];
                b.posFormat = h[3];
                b.normalFormat = h[4] & 0x0F;
                b.uv0Format = h[5];
                b.attr3Format = h[6];
                b.boneWeightFormat = h[7] & 0x0F;
                b.weightsPerVertex = (h[7] >> 4) + 1;
            }
            res.blocks.push_back(std::move(b));
        }
    }
    return res;
}

// ── AMS v10 block geometry decode ──
// ALAmsMeshBlockV9Imp::CreateWork (0x332fc1) — the class the v>=9 loader
// instantiates inline per mesh block — was decompiled to produce this
// byte-exact header map (block-relative offsets; nibble fields; the u16 at
// +0x1e dispatches between inline (+0x20/+0x24/...) and table-driven
// stride-word reads):
//
//   +0x01       primitive marker (stored at descriptor word 0)
//   +0x02       flags: bit0 → stride words at +0x30 (else +0x20),
//               bit4 → tangent block present
//   +0x03       position format byte (descriptor +0x14 / +0x51..53)
//   +0x06 low/hi  attribute-A channel count / extra
//   +0x07 low/hi  attribute-A format / count        (descriptor [1]/[6])
//   +0x0a low/hi  attribute-A sub-counts            (descriptor +0x35/+0x3b)
//   +0x0b low/hi  attribute-B format / count        (descriptor [2]/[7])
//   +0x0e low/hi  attribute-B sub-counts            (+0x36/+0x3e)
//   +0x0f low/hi  attribute-C format / count        ([3]/[8])
//   +0x12 low/hi  attribute-D channel count         (+0x37 = UV channels,
//                                                    [0xf])
//   +0x13 low/hi  attribute-D format / count        ([4]/[9])
//   +0x16 low/hi  blend channel count               (+0x39)
//   +0x17 hi      blend/element count               ([0xb])
//   +0x1a low/hi  attribute-E counts                ([0xe]/+0x3d)
//   +0x1b low/hi  attribute-E format / count        ([5]/[10])
//   +0x1e u16     table length; 0 → inline stride words
//   +0x20..       stride words (u32 LE, top byte = per-stream stride byte)
//                 at +0x20|+0x24|+0x28|+0x2c|+0x30|+0x34 (inline form) or
//                 offset table entries (u16 at +0x1e form)
//
// The decoded descriptor mirrors the runtime struct's byte fields; the
// per-attribute top bytes are the STRIDE bytes the render path multiplies
// by vertex counts to walk the stream data (LoadIndexBlock's GetPos et al).
struct AmsBlockStreamDescriptor {
    uint8_t primitive = 0;       // +0x01
    uint8_t flags = 0;           // +0x02
    uint8_t posFormat = 0;       // +0x03
    uint8_t fmtA = 0, cntA = 0;  // +0x07 lo/hi
    uint8_t fmtB = 0, cntB = 0;  // +0x0b lo/hi
    uint8_t fmtC = 0, cntC = 0;  // +0x0f lo/hi
    uint8_t fmtD = 0, cntD = 0;  // +0x13 lo/hi
    uint8_t fmtE = 0, cntE = 0;  // +0x1b lo/hi
    uint8_t uvChannels = 0;      // +0x12 lo
    uint8_t blendCount = 0;      // +0x17 hi
    uint16_t tableLen = 0;       // +0x1e
    uint32_t strideWords[6] = {};// inline words @ +0x20 (or +0x30 with flag0)
    uint8_t stride[6] = {};      // top bytes = per-stream stride bytes
    size_t streamHeaderSize = 0; // (attrIndexSum + 8) * 4
};

inline AmsBlockStreamDescriptor decodeAmsBlockStreamDescriptor(
    const uint8_t* b, size_t size) {
    AmsBlockStreamDescriptor d;
    if (!b || size < 0x20) return d;
    d.primitive = b[0x01];
    d.flags = b[0x02];
    d.posFormat = b[0x03];
    d.fmtA = b[0x07] & 0x0F; d.cntA = b[0x07] >> 4;
    d.fmtB = b[0x0b] & 0x0F; d.cntB = b[0x0b] >> 4;
    d.fmtC = b[0x0f] & 0x0F; d.cntC = b[0x0f] >> 4;
    d.fmtD = b[0x13] & 0x0F; d.cntD = b[0x13] >> 4;
    d.fmtE = b[0x1b] & 0x0F; d.cntE = b[0x1b] >> 4;
    d.uvChannels = b[0x12] & 0x0F;
    d.blendCount = b[0x17] >> 4;
    std::memcpy(&d.tableLen, b + 0x1e, 2);
    if (d.tableLen == 0) {
        // Inline stride words: +0x20, +0x24 ... (flag0 → +0x30 onwards).
        const size_t wbase = (d.flags & 1) ? 0x30 : 0x20;
        if (wbase + 24 <= size) {
            for (int i = 0; i < 6; ++i) {
                std::memcpy(&d.strideWords[i], b + wbase + 4 * i, 4);
                d.stride[i] = static_cast<uint8_t>(d.strideWords[i] >> 24);
            }
        }
    } else {
        const size_t wbase = d.tableLen;   // table of u32 stride words
        if (wbase + 24 <= size) {
            const size_t off = (b[0x01] ? 0 : 0) + (d.flags & 1 ? 0 : 0);
            (void)off;
            for (int i = 0; i < 6; ++i) {
                std::memcpy(&d.strideWords[i], b + wbase + 4 * i, 4);
                d.stride[i] = static_cast<uint8_t>(d.strideWords[i] >> 24);
            }
        }
    }
    // (attr-index sum + 8) * 4 — CreateWork's sVar2 (= stream header size).
    const int attrIdx = (d.fmtA != 0 ? d.cntA + 1 : 0) +
                        (d.fmtB != 0 ? d.cntB + 1 : 0) +
                        (d.fmtC != 0 ? d.cntC + 1 : 0) +
                        (d.fmtD != 0 ? d.cntD + 1 : 0) +
                        (d.fmtE != 0 ? d.cntE + 1 : 0);
    d.streamHeaderSize = static_cast<size_t>(attrIdx + 8) * 4;
    return d;
}

// Extracts the position stream of an AMS block, walking the documented
// formats: 0=none, 1=float32 (stride 12), 3=packed int16 (stride 6) for
// positions; normals use 1=f32 / 4=int8; colors 1=f32/2=RGBA8/3=int16; UV
// 1=f32 / 3=int16. Real v10 rail blocks (verified against
// YamanoteAModel.aar entries, BLOCK_J J10) carry fmtA/B/D streams; callers
// that only need positions pass the stream start offset (default: after
// the shared stream header) and a count.
inline size_t decodeAmsPositions(const uint8_t* stream, size_t streamSize,
                                 int count, int format,
                                 std::vector<float>& outXYZ) {
    outXYZ.clear();
    if (!stream || count <= 0) return 0;
    if (format == 1) {           // float32 xyz
        const size_t stride = 12;
        if (stride * static_cast<size_t>(count) > streamSize) return 0;
        outXYZ.reserve(3 * count);
        for (int i = 0; i < count; ++i) {
            const float* p = reinterpret_cast<const float*>(stream + stride * i);
            outXYZ.push_back(p[0]); outXYZ.push_back(p[1]); outXYZ.push_back(p[2]);
        }
        return count;
    }
    if (format == 2) {           // packed int16 xyz (fixed 1/4096 units)
        const size_t stride = 6;
        if (stride * static_cast<size_t>(count) > streamSize) return 0;
        outXYZ.reserve(3 * count);
        for (int i = 0; i < count; ++i) {
            const int16_t* p = reinterpret_cast<const int16_t*>(stream + stride * i);
            outXYZ.push_back(static_cast<float>(p[0]) / 4096.0f);
            outXYZ.push_back(static_cast<float>(p[1]) / 4096.0f);
            outXYZ.push_back(static_cast<float>(p[2]) / 4096.0f);
        }
        return count;
    }
    return 0;                    // format 0 / unknown: no position stream
}

// The CONFIRMED v10 rail-object geometry layout (verified byte-for-byte on
// the shipped YamanoteAModel.aar entries r14_bo_00_008{1,2,3,4}_0.ams,
// cross-checked against ALAmsMeshBlockV9Imp::CreateWork's stride words):
// after the 0x30-byte header region a 24-byte tag table
// {0x0d00004c, <byteCount>} ×3 sits, a 0x00000090 terminator at +0x48, and
// the vertex region begins at +0x4c as int16 triples (x, y, z) with unit
// 1/4096 m. byteCount = vertexCount * 12. All vertices of real blocks land
// in a ~16 m cube (the rail-object cell). Streams 2 and 3 (0x52/0x55 tags)
// hold the same byte count; their interleave with the position column is
// not yet column-separated, so this decode yields the vertex CLOUD.
struct AmsDecodedMesh {
    int vertexCount = 0;
    std::vector<float> xyz;          // 3 floats per vertex (real units m)
    int16_t maxCoordRaw = 0;         // largest |raw| component (sanity bound)
};

inline AmsDecodedMesh decodeAmsV10RailBlock(const uint8_t* block, size_t size,
                                            int expectedVerts = 0) {
    AmsDecodedMesh m;
    if (!block || size < 0x4c + 12) return m;
    // Tag table {tag, byteCount} × 3 at +0x30; count = low 20 bits of the
    // second word of the FIRST pair (verified equal across all three tags).
    uint32_t w0 = 0, w1 = 0;
    std::memcpy(&w0, block + 0x30, 4);
    std::memcpy(&w1, block + 0x34, 4);
    if ((w0 >> 20) != 0x0d0 || (w0 & 0xfffffu) != 0x4c) return m;
    const uint32_t byteCount = w1 & 0xfffffu;
    const int verts = static_cast<int>(byteCount / 12);
    if (verts <= 0) return m;
    if (expectedVerts > 0 && verts != expectedVerts) return m;
    if (0x4c + static_cast<size_t>(byteCount) > size) return m;
    m.vertexCount = verts;
    m.xyz.reserve(3 * verts);
    const int16_t* p = reinterpret_cast<const int16_t*>(block + 0x4c);
    for (int i = 0; i < verts; ++i) {
        const int16_t x = p[3 * i + 0];
        const int16_t y = p[3 * i + 1];
        const int16_t z = p[3 * i + 2];
        m.xyz.push_back(static_cast<float>(x) / 4096.0f);
        m.xyz.push_back(static_cast<float>(y) / 4096.0f);
        m.xyz.push_back(static_cast<float>(z) / 4096.0f);
        const int16_t a = std::max(std::abs(x), std::max(std::abs(y), std::abs(z)));
        if (a > m.maxCoordRaw) m.maxCoordRaw = a;
    }
    return m;
}

// ── Train-car mesh (G2, JoinModel.aar — layout CONFIRMED against all 256
// decodable blocks of the shipped 446-entry archive) ──
// Each ALMS block's tag table at +0x30 is pair {0x0d0000<voff>, <ioff>}
// (NOT a byte count): voff = vertex-buffer offset within the block, ioff =
// index-table offset. The indices are u16 from <ioff> to the block end and
// form a plain TRIANGLE LIST (quads as k, k+1, k+2, k, k+2, k+3): the block's
// primitive marker (byte +0x01, ALAmsMeshBlockV9Imp::CreateWork 0x332fc1) is 0
// in all 116,984 ALMS blocks of the shipped archives (tools/ams_prim_scan.cpp),
// and ALVertexListImpShaderIndexGLES::Draw 0x38df00 turns marker 0 into
// glDrawElements(GL_TRIANGLES) (marker 1 would be GL_TRIANGLE_STRIP: no block
// uses it). The original draws floor(N / 3) triangles; N is the strip's own index count (the u16 at the end of the stride-word table, 1749 = 583 triangles for the
// car body; every shipped block has N % 3 = 0). The "1750" this comment used to quote was the record's alignment word read as an index by the earlier walk to the
// end of the record (2,438 blocks carry one such word, no triangle ever came of it).
// Walking the list as a strip builds spurious triangles across the quad
// seams and flips the winding of every other triangle. Vertices are 13 bytes:
//   +0  int16 x   (1/4096 m, along-track)
//   +2  int16 y   (1/4096 m, lateral)
//   +4  int16 z   (1/4096 m, vertical)
//   +6  uint8 nx  (+7 ny, +8 nz — unsigned normal, box-quantized)
//   +9  uint16 u  (+11 v — UV in 1/4096 fixed point, NOT texel coords)
// Vertex count = (ioff - voff) / 13, with the vertex stream padded up to a
// 4-byte boundary before the index table: ioff == align4(voff + n*13).
// That rule holds with ZERO exceptions over 116,864 decodable blocks across
// every shipped .aar (Yam*/Chu*/Osa*/Tok*/JoinModel/…Model.aar), and it is
// what unlocks the large car-body blocks (e.g. Yam15_1S00_b_0.ams: span
// 11092 = 853*13 + 3 pad → 853 verts) that an exact-divisibility test
// rejected. Every strip index in all 116,864 blocks is < n under this count.
//
// UV scale: the u16 pair is normalized UV in 1/4096, not texel coordinates.
// Proof: JoinModel.aar's atlas (MergeImage.atx) is 4096x1040 and its car
// meshes reach vmax=4076 — a texel reading would need the v divisor to be
// 1040 and would wrap ~3.9x, while u/4096 and v/4096 both land inside [0,1].
// One divisor cannot be both 4096 and 1040, so the shared 1/4096 constant is
// the only self-consistent reading. Yam15_1's atlas is 2048x392 and its
// sub-object UVs still land in [0,1] under /4096 in mutually disjoint atlas
// regions (body 0.034..0.997 x 0.002..0.666, bogies 0.195..0.224 x
// 0.506..0.653, …). Values above 4096 appear only in scenery archives and
// only as exact multiples of 4096 (16384/32768/57344), consistent with
// GL_REPEAT tiling. Decode returns positions (1/4096 m), UVs, normals and the
// triangle-list index stream.
// The block KINDS (census of all 116,984 ALMS blocks of the 104 non-texture archives of Data/, tools/ams_block_census.cpp; every model is ALMS version 10,
// mesh_block_repeat 1, one strip, stride words at +0x30, flags 0x25 = index merge): the stream descriptor of ALAmsMeshBlockV9Imp::CreateWork 0x332fc0 carries per
// attribute a format nibble, a shift nibble and the stream's stride byte (top byte of its stride word, low 24 bits = its offset). The shipped kinds differ only
// in the interleaved record:
//   stride 13  116,864 blocks  pos s16 x3 (shift 0) | normal s8 x3 (shift 6) | uv s16 x2 (shift 12)               material flags 0xb2 (one layer)
//   stride  9      113 blocks  pos s16 x3 | normal s8 x3, no uv, no colour (ConvIndexBlock 0x3924c0 hands AddVertex UV = ALVector2UM::Zero, colour = White)   flags 0xb0 (NO layer)
//   stride 15        6 blocks  pos | normal | colour u16 RGBA 4444 (ALMeshBlockImp::GetColor 0x3300e0 case 3) | uv    Effect.aar sun / moon meshes
//   stride 17        1 block   pos | normal | uv s16 x2 | second uv set (channel count 2; its material has a second layer slot 0xff = none)   TokaidoModel r1725_obj_017 block 7
// decodeAmsV10CarMesh reads every kind from the descriptor (resolveAmsV9Layout) instead of the 13-byte assumption, and takes the vertex count and the index count from the
// block's own counts (u16 at +8 = ALAmsMeshBlockV6Imp::GetPosCount 0x333e88, u16 at the end of the stride-word table = GetStripVertexCount 0x331f6c).
struct AmsCarMesh {
    int vertexCount = 0;
    int indexCount = 0;         // raw index count of the triangle list (floor(N / 3) triangles)
    int stride = 13;            // the position stream's element stride byte (see the kinds above)
    bool hasUv = true;          // false: no uv attribute (the stride-9 kind); uv is then zero-filled, one (0, 0) per vertex, as the original's AddVertex gets ALVector2UM::Zero
    int uvChannels = 1;         // descriptor +0x12 low nibble (the original's GetUV reads one stream for every channel)
    bool hasColour = false;     // a colour attribute (the stride-15 kind)
    std::vector<float> rgba;    // 4 per vertex when hasColour: GetColor case 3 = (u & 0xf, (u & 0xff) >> 4, (u & 0xfff) >> 8, u >> 12) * 0.06666667
    std::vector<float> xyz;     // 3 floats per vertex (meters)
    std::vector<int16_t> rawPos;  // the s16 x / y / z of the same vertices (3 per vertex): the integers the original's DrawBind bakes (ConvIndexBlock 0x3924c0, ams_oki.h)
    std::vector<float> uv;      // 2 floats per vertex (normalized UV, s16 / 4096)
    std::vector<uint8_t> normal;  // 3 bytes per vertex (record offset 6-8): the
                                  // per-vertex normal the original expands into
                                  // the stride-20 VBO's offset-16 slot; was
                                  // dropped (the "flat shading" gap).
    std::vector<uint16_t> strip; // the index stream, a triangle LIST despite the historical name (see above)
    int16_t maxCoordRaw = 0;
};

// One attribute stream of the descriptor (CreateWork 0x332fc0: work+0x04.. format, +0x3a.. shift, +0x3f.. stride bytes; the word index follows the cursor `iVar11`).
struct AmsV9Stream {
    bool present = false;
    int fmt = 0;            // ALMESH_VERTEX_FORMAT of the data stream: 1 = s8 (normal) / u8 x4 (colour), 2 = s16 (pos, uv) / RGBA 5551, 3 = RGBA 4444, 4 = float
    int shift = 0;          // value = integer / (1 << shift)
    int stride = 0;         // top byte of the stream's stride word
    uint32_t off = 0;       // low 24 bits of the stride word: the stream's byte offset in the block
    int idxMode = 0;        // the index group's mode nibble (2 = u16 indices, anything else non-zero = u8)
    int idxStride = 0;
    uint32_t idxOff = 0;
};

struct AmsV9Layout {
    bool ok = false;
    uint8_t flags = 0;
    AmsV9Stream pos, nrm, col, uv;
    int uvChannels = 0;
    uint32_t posCount = 0;      // u16 at +8
    uint32_t stripCount = 0;    // u16 at +4
    size_t headerEnd = 0;       // the end of the stride-word table (work+0x56 & ~1): the u16 strip vertex count lives here, the vertex data 4 bytes later
    uint32_t indexCount = 0;    // N = the strip's vertex (index) count
};

// ALAmsMeshBlockV9Imp::CreateWork 0x332fc0 line for line (Ghidra + Binary Ninja): the stride-word cursor, the group order pos [+ index words] / normal / colour / uv / blend /
// extra, the table located inline at +0x20 (+0x30 with flag bit 0) or at the u16 at +0x1e. A block whose descriptor is not one of the shipped kinds (format / index
// merge / merged index streams) is rejected rather than guessed.
inline AmsV9Layout resolveAmsV9Layout(const uint8_t* b, size_t size) {
    AmsV9Layout L;
    if (!b || size < 0x34) return L;
    auto rd16 = [&](size_t o) -> uint32_t { uint16_t v = 0; if (o + 2 <= size) std::memcpy(&v, b + o, 2); return v; };
    auto rd32 = [&](size_t o) -> uint32_t { uint32_t v = 0; if (o + 4 <= size) std::memcpy(&v, b + o, 4); return v; };
    L.flags = b[2];
    const uint32_t tableLen = rd16(0x1e);
    const size_t base = tableLen ? static_cast<size_t>(tableLen & ~3u) : ((L.flags & 1) ? 0x30u : 0x20u);
    auto word = [&](int i) -> uint32_t { return rd32(base + 4u * static_cast<size_t>(i)); };
    // position group: the data word is word 0 whatever the format; with an index mode the index words follow (b[6] & 0xf of them)
    L.pos.present = (b[7] & 0xf) != 0;
    L.pos.fmt = b[7] & 0xf;
    L.pos.shift = b[6] >> 4;
    L.pos.idxMode = b[7] >> 4;
    L.pos.stride = static_cast<int>(word(0) >> 24);
    L.pos.off = word(0) & 0xffffffu;
    int cur = 1;
    if (L.pos.idxMode != 0) {
        L.pos.idxStride = static_cast<int>(word(1) >> 24);
        L.pos.idxOff = word(1) & 0xffffffu;
        cur = static_cast<int>(b[6] & 0xf) + 1;
    }
    auto group = [&](AmsV9Stream& s, int fmt, int idxMode, int channels, int shift) {
        s.fmt = fmt;
        s.shift = shift;
        s.idxMode = idxMode;
        if (fmt == 0) return;
        s.present = true;
        s.stride = static_cast<int>(word(cur) >> 24);
        s.off = word(cur) & 0xffffffu;
        int next = cur + 1;
        if (idxMode != 0) {
            s.idxStride = static_cast<int>(word(cur + 1) >> 24);
            s.idxOff = word(cur + 1) & 0xffffffu;
            next = cur + 1 + channels;
        }
        cur = next;
    };
    group(L.nrm, b[0xb] & 0xf, b[0xb] >> 4, b[0xa] & 0xf, b[0xa] >> 4);
    group(L.col, b[0xf] & 0xf, b[0xf] >> 4, b[0xe] & 0xf, b[0xe] >> 4);
    group(L.uv, b[0x13] & 0xf, b[0x13] >> 4, b[0x12] & 0xf, b[0x12] >> 4);
    L.uvChannels = b[0x12] & 0xf;
    // blend group (hi nibble of +0x17 = mode, +0x16 low nibble = channels) and extra group (+0x1b low nibble = format, +0x1a low nibble = channels): words, not read
    if ((b[0x17] >> 4) != 0) cur += static_cast<int>(b[0x16] & 0xf);
    if ((b[0x1b] & 0xf) != 0) cur += static_cast<int>(b[0x1a] & 0xf);
    L.headerEnd = tableLen ? static_cast<size_t>(tableLen) + 4u * static_cast<size_t>(cur)
                           : (static_cast<size_t>(cur) + 8u) * 4u + ((L.flags & 1) ? 0x10u : 0u);
    L.headerEnd &= ~static_cast<size_t>(1);
    L.posCount = rd16(8);
    L.stripCount = rd16(4);
    L.indexCount = rd16(L.headerEnd);
    // the shipped kinds: s16 positions, merged index streams (flag bit 5, ALAmsMeshBlockV6Imp::IsIndexMerge 0x333eb8) shared by every attribute
    if (L.pos.fmt != 2 || L.pos.idxMode == 0 || (L.flags & 0x20) == 0 || L.stripCount != 1) return L;
    if (L.pos.stride < 6 || L.pos.idxStride < 1 || L.pos.idxStride > 2) return L;
    if (L.nrm.present && (L.nrm.fmt != 1 || L.nrm.stride < 3 || L.nrm.idxOff != L.pos.idxOff)) return L;
    if (L.col.present && (L.col.fmt != 3 || L.col.stride < 2 || L.col.idxOff != L.pos.idxOff)) return L;
    if (L.uv.present && (L.uv.fmt != 2 || L.uv.stride < 4 || L.uv.idxOff != L.pos.idxOff)) return L;
    L.ok = true;
    return L;
}

inline AmsCarMesh decodeAmsV10CarMesh(const uint8_t* block, size_t size) {
    AmsCarMesh m;
    if (!block || size < 0x50) return m;
    const AmsV9Layout L = resolveAmsV9Layout(block, size);
    if (!L.ok || L.posCount == 0) return m;
    const int n = static_cast<int>(L.posCount);
    // every stream must lie inside the record
    auto fits = [&](const AmsV9Stream& s, size_t bytes) {
        return !s.present || (static_cast<size_t>(s.off) + static_cast<size_t>(s.stride) * static_cast<size_t>(n - 1) + bytes <= size);
    };
    if (!fits(L.pos, 6) || !fits(L.nrm, 3) || !fits(L.col, 2) || !fits(L.uv, 4)) return m;
    if (static_cast<size_t>(L.pos.idxOff) >= size) return m;
    m.stride = L.pos.stride;
    m.hasUv = L.uv.present;
    m.hasColour = L.col.present;
    m.uvChannels = L.uvChannels;
    m.vertexCount = n;
    m.xyz.reserve(3 * n);
    m.uv.reserve(2 * n);
    m.normal.reserve(3 * n);
    const float uvDiv = static_cast<float>(1 << (L.uv.shift & 15));
    for (int i = 0; i < n; ++i) {
        // the records are interleaved at an odd stride: read the fields at their byte offsets (no aligned int16 array walk)
        const size_t pp = static_cast<size_t>(L.pos.off) + static_cast<size_t>(L.pos.stride) * static_cast<size_t>(i);
        int16_t x = 0, y = 0, z = 0;
        std::memcpy(&x, block + pp + 0, 2);
        std::memcpy(&y, block + pp + 2, 2);
        std::memcpy(&z, block + pp + 4, 2);
        m.xyz.push_back(static_cast<float>(x) / 4096.0f);
        m.xyz.push_back(static_cast<float>(y) / 4096.0f);
        m.xyz.push_back(static_cast<float>(z) / 4096.0f);
        m.rawPos.push_back(x);
        m.rawPos.push_back(y);
        m.rawPos.push_back(z);
        if (L.uv.present) {
            // (2026-10-17) SIGNED s16: ALMeshBlockImp::GetUV (0x32fa98) reads the pool UV as `signed s16 / 2^Q` (fmt 2: VectorSignedToFloat(s16) / (1 << shift)) and the
            // world GL attribute is GL_SHORT (the A02 capture holds u in [-496, 3102]). The unsigned reading (61040 -> 14.9 instead of -1.1) only matched under REPEAT;
            // the oki materials sample with CLAMP_TO_EDGE, where the sign decides which edge texel a clamped coordinate lands on. Shift 12 in every shipped block.
            const size_t up = static_cast<size_t>(L.uv.off) + static_cast<size_t>(L.uv.stride) * static_cast<size_t>(i);
            int16_t u = 0, v = 0;
            std::memcpy(&u, block + up + 0, 2);
            std::memcpy(&v, block + up + 2, 2);
            m.uv.push_back(static_cast<float>(u) / uvDiv);
            m.uv.push_back(static_cast<float>(v) / uvDiv);
        } else {
            m.uv.push_back(0.0f);
            m.uv.push_back(0.0f);
        }
        if (L.nrm.present) {
            // normal: 3 raw bytes (s8, shift 6 in every shipped block), the per-vertex normal.
            const size_t np = static_cast<size_t>(L.nrm.off) + static_cast<size_t>(L.nrm.stride) * static_cast<size_t>(i);
            m.normal.push_back(block[np + 0]);
            m.normal.push_back(block[np + 1]);
            m.normal.push_back(block[np + 2]);
        } else {
            m.normal.push_back(0);
            m.normal.push_back(0);
            m.normal.push_back(0);
        }
        if (L.col.present) {
            // ALMeshBlockImp::GetColor 0x3300e0 case 3 (RGBA 4444 in a u16): the nibbles * 0.06666667
            const size_t cp = static_cast<size_t>(L.col.off) + static_cast<size_t>(L.col.stride) * static_cast<size_t>(i);
            const uint32_t c = static_cast<uint32_t>(block[cp]) | (static_cast<uint32_t>(block[cp + 1]) << 8);
            m.rgba.push_back(static_cast<float>(c & 0xfu) * 0.06666667f);
            m.rgba.push_back(static_cast<float>((c & 0xffu) >> 4) * 0.06666667f);
            m.rgba.push_back(static_cast<float>((c & 0xfffu) >> 8) * 0.06666667f);
            m.rgba.push_back(static_cast<float>(block[cp + 1] >> 4) * 0.06666667f);
        }
        const int16_t a = std::max(std::abs(x), std::max(std::abs(y), std::abs(z)));
        if (a > m.maxCoordRaw) m.maxCoordRaw = a;
    }
    // The index list: N = the u16 strip vertex count at the end of the stride-word table (clamped to the record), idxStride bytes each.
    size_t idxN = L.indexCount;
    const size_t avail = (size - L.pos.idxOff) / static_cast<size_t>(L.pos.idxStride);
    if (idxN > avail) idxN = avail;
    m.strip.reserve(idxN);
    for (size_t i = 0; i < idxN; ++i) {
        uint16_t v = 0;
        const size_t io = static_cast<size_t>(L.pos.idxOff) + i * static_cast<size_t>(L.pos.idxStride);
        if (L.pos.idxStride == 2) std::memcpy(&v, block + io, 2);
        else v = block[io];
        if (v >= static_cast<uint16_t>(n)) break;  // index-stream terminator (no shipped block has one)
        m.strip.push_back(v);
    }
    m.indexCount = static_cast<int>(m.strip.size());
    return m;
}

// ── Cook a decoded mesh into LOCAL-space triangle soup (G3) ──
// Straight 3-aligned triangle-list walk (the index stream is a GL_TRIANGLES list, see AmsCarMesh above; the same
// law as cookAmsCarSoup in ams_oki.h), degenerate triples skipped, no winding flip; the result is cached once at load
// so the per-frame scene pass only translates. Returns {triangle verts (3f per vertex), bbox height m}.
inline std::pair<std::vector<float>, float> cookAmsCarTriangles(
    const AmsCarMesh& m, int maxTris = 0) {
    std::vector<float> out;
    float lo = 1e9f, hi = -1e9f;
    int emitted = 0;
    for (int t = 0; t + 2 < m.indexCount; t += 3) {
        if (maxTris > 0 && emitted >= maxTris) break;
        const int a = m.strip[t];
        const int b = m.strip[t + 1];
        const int c = m.strip[t + 2];
        if (a == b || b == c || c == a) continue;      // authored degenerate triple
        if (a >= m.vertexCount || b >= m.vertexCount || c >= m.vertexCount) {
            continue;
        }
        const int tri[3] = {a, b, c};
        for (int k = 0; k < 3; ++k) {
            const int vi = tri[k];
            const float x = m.xyz[3 * vi + 0];
            const float y = m.xyz[3 * vi + 1];
            const float z = m.xyz[3 * vi + 2];
            out.push_back(x);
            out.push_back(y);
            out.push_back(z);
            lo = std::min(lo, z);
            hi = std::max(hi, z);
        }
        ++emitted;
    }
    const float height = (hi > lo) ? (hi - lo) : 0.0f;
    return {std::move(out), height};
}

}  // namespace dgf
