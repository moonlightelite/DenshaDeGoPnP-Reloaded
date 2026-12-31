// train_formation.h - decode one formation of the original's AMS train archives into renderer-neutral buffers.
//
// The body of the player's formation loader (main.cpp loadOriginalTrainFormationAms) moved here so the same decode serves the other
// trains (taikou): every formation row of the ELF's trainform table (train_tables.h) names cars of exactly ONE archive (tools/
// extract_train_tables.py: 0 of 93 rows mix archives), and queueTrainModelTime 0x1b3a64 creates that archive's TexD/TexN atlas once per
// train (piVar12[0xa8] / [0xa9] from the first car's file id), so the formation owns one colour atlas and one alpha plane.
#pragma once

#include "alar.h"
#include "allz.h"
#include "texture_mesh.h"
#include "train_model.h"

#include <algorithm>

#include <cstdint>
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>

namespace dgf {

struct TrainFormationRange {
    int vertexFirst = 0;
    int vertexCount = 0;
    int triangleFirst = 0;
    int triangleCount = 0;
    // The range's mesh sphere of ALModelDrawGLES::Draw's frustum test (ALMS header boundsF, graphics/model_cull.h): centre offset (file axes) and radius; extent 0 = unknown
    float cullOff[3] = {0.0f, 0.0f, 0.0f};
    float cullExtent = 0.0f;
};

// One light-slot group (fb0/fb1/ff0/ff1) of a car, in the shared vertex pool at its own local origin: the other trains draw it at
// trans + scale * local, the scale being _lightscale's per-frame value (0x1b4868) of the car's projected Z. `rear`: shown on the last car
// of the train's car list (fb*, draw flag 0x4); else on the first (ff*, flag 0x2); `bright`: the 4.0 -> 1.0 curve (ff*), else 2.0 -> 1.0.
struct TrainFormationLampData {
    TrainFormationRange range;
    float trans[3] = {0.0f, 0.0f, 0.0f};   // (along, lateral, up)
    bool bright = false;
    bool rear = false;
};

// One part of a car in draw order terms (see trainCarAmsPartDrawOrder): triangle indices [first, first + count) of the formation's list.
struct TrainFormationSpan {
    int first = 0;
    int count = 0;
    int order = 0;
    int cls = 0;
    int group = 0;   // 0: the car's own range (body prefix), 1: the front markers (lf, mf), 2: the back markers (lb, mb)
    float cullOff[3] = {0.0f, 0.0f, 0.0f};   // the part's mesh sphere (see TrainFormationRange)
    float cullExtent = 0.0f;
};

struct TrainFormationPartData {
    int vertexFirst = 0;
    int vertexCount = 0;
    int triangleFirst = 0;
    int triangleCount = 0;
    float routeOffset = 0.0f;   // cumulative authored pitch behind the first car (the player's formation walk)
    int passIndex = 0;
    int texIndex = -1;
    int bodyTriangleCount = -1; // leading body triangles of the range (-1: the whole range)
    // Extra ranges after the car's own (same vertex pool): the `bre` environment/highlight part (drawn additively, attr 0x10000) and the front
    // (lf, mf) / back (lb, mb) marker parts the car shows when it is the first / last of the train's car list.
    TrainFormationRange bre, front, back;
    std::vector<TrainFormationLampData> lamps;   // every light-slot group of the car (both ends); the host picks the end by list position
    std::vector<TrainFormationSpan> spans;       // the car's parts one by one: body prefix parts, then the front / back marker parts
};

struct TrainFormationLightData {
    int carIndex = 0;
    int slot = -1;
    bool bright = false;
    float trans[3] = {0.0f, 0.0f, 0.0f};
    int vertexFirst = 0;
    int vertexCount = 0;
    int triangleFirst = 0;
    int triangleCount = 0;
};

struct DecodedTrainFormation {
    int formationId = 0;
    int cars = 0;
    std::vector<float> xyz, uv, shade;
    // The integers and part laws of the exact (direct) car draw, parallel to xyz (3 int16 per vertex, file axes; the lamp pool has none: lawIdx = kTrainNoLaw).
    std::vector<int16_t> raw;
    std::vector<uint16_t> lawIdx;
    std::vector<TrainPartLaw> laws;
    std::vector<uint16_t> triangles;
    // One byte per triangle (parallel to `triangles`): 1 = the under-frame
    // class (TrainCarAmsMesh::underframe) — drawn through the no-discard
    // train pass, the way the original's trace splits the masked body draws
    // from the under-frame ones.
    std::vector<uint8_t> underframe;
    std::vector<TrainFormationPartData> parts;
    std::vector<float> lightXyz, lightUv;
    std::vector<uint16_t> lightTriangles;
    std::vector<TrainFormationLightData> lightParts;
    std::string atlasName;
    // The colour atlas (RGB8) and the alpha plane (the ETC1 red of the EC1A alpha stream, one byte per texel; empty = opaque).
    int atlasW = 0, atlasH = 0;
    std::vector<uint8_t> atlasRgb, atlasMask;
    // The vertical extent (the model file's up axis, metres) of the first car's `b` body part: the bound box procMenuTrainModel 0x1fef98
    // reads ((box[+4] - box[+0x44]) * 0.5 = half the extent) for the route-select page's camera. has == false: the part was not found.
    bool firstCarBodyHas = false;
    float firstCarBodyUpMin = 0.0f, firstCarBodyUpMax = 0.0f;
    float firstCarBodyLaw[4] = {0, 0, 0, 0}, lastCarBodyLaw[4] = {0, 0, 0, 0};   // the `b` part's position law (offset xyz, scale): diagnostics
};

using TrainAarReader = std::function<const std::vector<uint8_t>*(const std::string&)>;

// Appends one decoded mesh's integers and laws to the formation's pool (the vertices of `mesh` were just appended to out.xyz): a mesh without them (the decode of an older
// structure) leaves the exact path off for its vertices.
inline void mergeLaws(DecodedTrainFormation& out, const TrainCarAmsMesh& mesh, size_t verts) {
    const size_t lawBase = out.laws.size();
    if (mesh.raw.size() == verts * 3 && mesh.lawIdx.size() == verts) {
        out.raw.insert(out.raw.end(), mesh.raw.begin(), mesh.raw.end());
        for (uint16_t l : mesh.lawIdx) out.lawIdx.push_back(l == kTrainNoLaw ? kTrainNoLaw : static_cast<uint16_t>(l + lawBase));
        out.laws.insert(out.laws.end(), mesh.laws.begin(), mesh.laws.end());
    } else {
        out.raw.insert(out.raw.end(), verts * 3, static_cast<int16_t>(0));
        out.lawIdx.insert(out.lawIdx.end(), verts, kTrainNoLaw);
    }
}

// `bodyFirst`: put each car's body parts before its marker parts (the other trains draw the body prefix only).
// `wayno` (default nullptr = the earlier rule, the part named `zz00` on every car): the train's (waynoA, waynoB) = trainsys +0x14 / +0x18;
// each car then draws the sign copies __settrainobjlink 0x1b2478 links for it (trainSignLinks, by the car's trainmdl row).
inline bool decodeTrainFormationAms(const OriginalTrainFormation& formation, TrainModelVariant variant, const TrainAarReader& readAar,
                                    bool bodyFirst, bool withAtlas, DecodedTrainFormation& out, const TrainSignWayno* wayno = nullptr) {
    out = DecodedTrainFormation{};
    out.formationId = formation.formationId;
    if (formation.carModelIds == nullptr || formation.carCount == 0) return false;
    float alongOffset = 0.0f;
    for (size_t i = 0; i < formation.carCount; ++i) {
        const OriginalTrainModelReference ref = originalTrainModel(formation.carModelIds[i]);
        if (!ref.valid()) return false;
        const std::vector<uint8_t>* aar = readAar(ref.archiveName);
        if (aar == nullptr) return false;
        TrainCarAmsMesh mesh;
        // Consist position is a real draw gate, not decoration: `__settrainattr` (0x001b259c) hides the front markers/flares on every car
        // but car 0 and the rear ones on every car but the last (evidence block in assets/train_model.h).
        const bool isFirstCar = i == 0;
        const bool isLastCar = i + 1 == formation.carCount;
        TrainSignSelect signSel;
        if (wayno != nullptr) {
            const TrainMdlRow* mdlRow = originalTrainMdlRow(formation.carModelIds[i]);   // the car type (cTD) of __settrainobjlink
            if (mdlRow != nullptr) signSel = trainSignSelectFor(*mdlRow, wayno->a, wayno->b);
        }
        if (!decodeTrainCarAmsMesh(aar->data(), aar->size(), ref.auxiliaryIndex, mesh, isFirstCar, isLastCar, bodyFirst, 0,
                                   wayno != nullptr ? &signSel : nullptr))
            return false;
        if (i == 0 || i + 1 == formation.carCount) {
            TrainCarAmsMesh body;
            if (decodeTrainCarAmsMesh(aar->data(), aar->size(), ref.auxiliaryIndex, body, false, false, false, 4) && !body.xyz.empty()) {
                float lo = body.xyz[2], hi = body.xyz[2];
                for (size_t v = 0; v < body.xyz.size() / 3; ++v) {
                    lo = std::min(lo, body.xyz[3 * v + 2]);
                    hi = std::max(hi, body.xyz[3 * v + 2]);
                }
                if (i == 0) {
                    out.firstCarBodyHas = true;
                    out.firstCarBodyUpMin = lo;
                    out.firstCarBodyUpMax = hi;
                    for (int k = 0; k < 3; ++k) out.firstCarBodyLaw[k] = body.lawOffset[k];
                    out.firstCarBodyLaw[3] = body.lawScale;
                }
                if (i + 1 == formation.carCount) {
                    for (int k = 0; k < 3; ++k) out.lastCarBodyLaw[k] = body.lawOffset[k];
                    out.lastCarBodyLaw[3] = body.lawScale;
                }
            }
        }
        const int vertexFirst = static_cast<int>(out.xyz.size() / 3);
        if (vertexFirst + static_cast<int>(mesh.xyz.size() / 3) > 0xffff) break;  // one draw buffer stays u16-indexed
        const int triangleFirst = static_cast<int>(out.triangles.size());
        out.xyz.insert(out.xyz.end(), mesh.xyz.begin(), mesh.xyz.end());
        mergeLaws(out, mesh, mesh.xyz.size() / 3);
        out.uv.insert(out.uv.end(), mesh.uv.begin(), mesh.uv.end());
        out.shade.insert(out.shade.end(), mesh.shade.begin(), mesh.shade.end());
        out.underframe.insert(out.underframe.end(), mesh.underframe.begin(),
                              mesh.underframe.end());
        for (uint16_t index : mesh.triangles) out.triangles.push_back(static_cast<uint16_t>(vertexFirst + index));
        TrainFormationPartData part;
        part.vertexFirst = vertexFirst;
        part.vertexCount = static_cast<int>(out.xyz.size() / 3) - vertexFirst;
        part.triangleFirst = triangleFirst;
        part.triangleCount = static_cast<int>(out.triangles.size()) - triangleFirst;
        part.routeOffset = alongOffset;
        part.bodyTriangleCount = mesh.bodyIndexCount;
        auto addSpans = [&](const TrainCarAmsMesh& m, int triBase, int group) {
            for (const TrainCarAmsMesh::Span& sp : m.spans) {
                TrainFormationSpan o;
                o.first = triBase + sp.first;
                o.count = sp.count;
                o.group = group;
                for (int k = 0; k < 3; ++k) o.cullOff[k] = sp.cullOff[k];
                o.cullExtent = sp.cullExtent;
                trainCarAmsPartDrawOrder(sp.part, o.order, o.cls);
                part.spans.push_back(o);
            }
        };
        addSpans(mesh, triangleFirst, 0);
        auto appendExtra = [&](int partSet, TrainFormationRange& range) {
            TrainCarAmsMesh extra;
            if (!decodeTrainCarAmsMesh(aar->data(), aar->size(), ref.auxiliaryIndex, extra, false, false, false, partSet)) return;
            if (static_cast<int>(out.xyz.size() / 3) + static_cast<int>(extra.xyz.size() / 3) > 0xffff) return;
            const int base = static_cast<int>(out.xyz.size() / 3);
            range.vertexFirst = base;
            range.vertexCount = static_cast<int>(extra.xyz.size() / 3);
            range.triangleFirst = static_cast<int>(out.triangles.size());
            out.xyz.insert(out.xyz.end(), extra.xyz.begin(), extra.xyz.end());
            mergeLaws(out, extra, extra.xyz.size() / 3);
            out.uv.insert(out.uv.end(), extra.uv.begin(), extra.uv.end());
            out.shade.insert(out.shade.end(), extra.shade.begin(), extra.shade.end());
            out.underframe.insert(out.underframe.end(), extra.underframe.begin(),
                                  extra.underframe.end());
            for (uint16_t index : extra.triangles) out.triangles.push_back(static_cast<uint16_t>(base + index));
            range.triangleCount = static_cast<int>(out.triangles.size()) - range.triangleFirst;
            if (!extra.spans.empty()) {   // the extra part's mesh sphere (a set of several parts keeps the first one's)
                for (int k = 0; k < 3; ++k) range.cullOff[k] = extra.spans.front().cullOff[k];
                range.cullExtent = extra.spans.front().cullExtent;
            }
            if (partSet == 2 || partSet == 3) addSpans(extra, range.triangleFirst, partSet - 1);
        };
        appendExtra(1, part.bre);
        appendExtra(2, part.front);
        appendExtra(3, part.back);
        const int fileId = originalTrainFileIdForArchive(ref.archiveName);
        {
            // The light-slot groups join the shared pool (local vertices, shade 1) as ranges of their own, tagged with their translation.
            TrainCarLightMesh lamps;
            if (fileId >= 0 && decodeTrainCarLightMesh(aar->data(), aar->size(), ref.auxiliaryIndex, fileId, lamps, false, false, /*allEnds=*/true) &&
                static_cast<int>(out.xyz.size() / 3) + static_cast<int>(lamps.xyz.size() / 3) <= 0xffff) {
                const int base = static_cast<int>(out.xyz.size() / 3);
                const int triBase = static_cast<int>(out.triangles.size());
                out.xyz.insert(out.xyz.end(), lamps.xyz.begin(), lamps.xyz.end());
                // The lamp pool: the integers and L of each lamp vertex list (the exact lamp draw, the node of trainLampNode); a decode without them leaves the legacy placement
                // (lampTrans + scale * local) for the vertices.
                if (lamps.raw.size() == lamps.xyz.size() && lamps.lawIdx.size() == lamps.xyz.size() / 3) {
                    const size_t lawBase = out.laws.size();
                    out.raw.insert(out.raw.end(), lamps.raw.begin(), lamps.raw.end());
                    for (uint16_t l : lamps.lawIdx) out.lawIdx.push_back(l == kTrainNoLaw ? kTrainNoLaw : static_cast<uint16_t>(l + lawBase));
                    out.laws.insert(out.laws.end(), lamps.laws.begin(), lamps.laws.end());
                } else {
                    out.raw.insert(out.raw.end(), lamps.xyz.size(), static_cast<int16_t>(0));
                    out.lawIdx.insert(out.lawIdx.end(), lamps.xyz.size() / 3, kTrainNoLaw);
                }
                out.uv.insert(out.uv.end(), lamps.uv.begin(), lamps.uv.end());
                out.shade.insert(out.shade.end(), lamps.xyz.size() / 3, 1.0f);
                out.underframe.insert(out.underframe.end(),
                                      lamps.triangles.size() / 3, 0u);
                for (uint16_t index : lamps.triangles) out.triangles.push_back(static_cast<uint16_t>(base + index));
                for (const TrainCarLightPart& lp : lamps.parts) {
                    TrainFormationLampData o;
                    o.range.vertexFirst = base + lp.vertexFirst;
                    o.range.vertexCount = lp.vertexCount;
                    o.range.triangleFirst = triBase + lp.triangleFirst;
                    o.range.triangleCount = lp.triangleCount;
                    for (int k = 0; k < 3; ++k) o.range.cullOff[k] = lp.cullOff[k];
                    o.range.cullExtent = lp.cullExtent;
                    for (int k = 0; k < 3; ++k) o.trans[k] = lp.trans[k];
                    o.bright = lp.bright;
                    o.rear = lp.rear;
                    part.lamps.push_back(o);
                }
            }
        }
        out.parts.push_back(part);
        TrainCarLightMesh lights;
        if (fileId >= 0 && decodeTrainCarLightMesh(aar->data(), aar->size(), ref.auxiliaryIndex, fileId, lights, isFirstCar, isLastCar)) {
            const int lightBase = static_cast<int>(out.lightXyz.size() / 3);
            if (lightBase + static_cast<int>(lights.xyz.size() / 3) <= 0xffff) {
                const int triBase = static_cast<int>(out.lightTriangles.size());
                out.lightXyz.insert(out.lightXyz.end(), lights.xyz.begin(), lights.xyz.end());
                out.lightUv.insert(out.lightUv.end(), lights.uv.begin(), lights.uv.end());
                for (uint16_t index : lights.triangles) out.lightTriangles.push_back(static_cast<uint16_t>(lightBase + index));
                for (const TrainCarLightPart& lp : lights.parts) {
                    TrainFormationLightData o;
                    o.carIndex = static_cast<int>(out.parts.size()) - 1;
                    o.slot = lp.slot;
                    o.bright = lp.bright;
                    o.trans[0] = lp.trans[0];
                    o.trans[1] = lp.trans[1];
                    o.trans[2] = lp.trans[2];
                    o.vertexFirst = lightBase + lp.vertexFirst;
                    o.vertexCount = lp.vertexCount;
                    o.triangleFirst = triBase + lp.triangleFirst;
                    o.triangleCount = lp.triangleCount;
                    out.lightParts.push_back(o);
                }
            }
        }
        const float authored = originalTrainCarPitchMeters(normalizeOriginalTrainModelId(formation.carModelIds[i]));
        alongOffset += authored > 0.0f ? authored : std::max(mesh.alongSpan, 20.0f);
        if (out.atlasName.empty()) out.atlasName = trainCarAmsTextureArchiveName(ref.archiveName, variant);
        ++out.cars;
    }
    if (out.cars == 0 || out.xyz.empty() || out.triangles.size() < 3) return false;
    if (!withAtlas || out.atlasName.empty()) return true;
    // The car atlas travels with the archive; a missing/undecodable sheet leaves the geometry-coloured draw intact.
    const std::vector<uint8_t>* tex = readAar(out.atlasName);
    if (tex == nullptr) return true;
    try {
        auto texEntries = loadAlar(tex->data(), tex->size());
        if (texEntries.empty()) return true;
        auto atx = extractAlarEntry(tex->data(), tex->size(), texEntries[0]);
        auto children = walkAltxChildren(atx.data(), atx.size());
        AligEtc1Image img;
        if (children.empty() || !decodeAligEc1aMip0(atx.data(), atx.size(), children[0].aligOffset, img) || img.width <= 0 ||
            img.height <= 0 || img.rgba8.empty())
            return true;
        out.atlasW = img.width;
        out.atlasH = img.height;
        out.atlasRgb.resize(static_cast<size_t>(img.width) * img.height * 3);
        // (2026-10-03) NO row flip: with the u16/4096 UV scale the car's v maps directly onto the atlas rows.
        for (size_t p = 0; p < out.atlasRgb.size() / 3; ++p) {
            out.atlasRgb[3 * p + 0] = img.rgba8[4 * p + 0];
            out.atlasRgb[3 * p + 1] = img.rgba8[4 * p + 1];
            out.atlasRgb[3 * p + 2] = img.rgba8[4 * p + 2];
        }
        // The alpha plane: the ETC1 red of the EC1A alpha stream, the same plane the scene's EC1A atlases sample on unit 1 (the
        // original's train draws bind it with the colour atlas: ids 110 and 405 in the lane traces).
        AligEtc1Image mask;
        if (decodeAligEc1aEtc1Mask(atx.data(), atx.size(), children[0].aligOffset, mask) && mask.width == img.width &&
            mask.height == img.height)
            out.atlasMask = mask.ec1aMaskR8;
    } catch (...) {
        out.atlasRgb.clear();
        out.atlasMask.clear();
        out.atlasW = out.atlasH = 0;
    }
    return true;
}

}  // namespace dgf
