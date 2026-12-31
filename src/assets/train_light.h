// ─────────────────────────────────────────────────────────────────────────────
// train_light.h — the CAB-VIEW ego-train headlight patch
// (`InitTrainLight` 0x001db6a8 / `DispTrainLight` 0x001db78c), 2026-08-11g.
//
// This is a DIFFERENT subsystem from the `carTypeDef+0x30` fb0/fb1/ff0/ff1
// light slots implemented in 2026-08-11f (`train_model.h`).  Those are AMS
// parts bolted to the car bodies and both of their draw sites sit in the
// renderer's WIDE branch.  This one is the lit patch the ego train casts on
// the track AHEAD of itself, and it draws only in cab view.
//
// EVERYTHING BELOW IS READ OUT OF THE SHIPPED ARM BINARY (`dgf`,
// ARM:LE:32:v8) OR THE SHIPPED DATA.  The task briefing that motivated this
// pass described the mechanism as "a pool" of lights with an alpha ramp
// "0 -> 0x14" and a colour "objRGBA(0x80,0x80,0x80,0x40)".  Two thirds of
// that is wrong and the corrections come first:
//
//   * THERE IS NO POOL.  `TrainLight` (0x006d5564) is ONE `_objctl*`.
//     `InitTrainLight` opens one object, `DispTrainLight` issues exactly one
//     `objMatrix` and one `objRGBA` per frame.  No array, no per-distance
//     instancing, no index falloff.
//   * `0x40` IS DEAD.  It is the alpha `InitTrainLight` seeds the object
//     with; `DispTrainLight` overwrites the whole RGBA every cab-view frame
//     with `objRGBA(TrainLight, 0x80, 0x80, 0x80, LightAlpha)`.  The alpha
//     that is ever displayed is 0..0x14, never 0x40.
//   * The ramp IS temporal, not spatial: `LightAlpha += 2` capped at 0x14
//     while the switch is on (0x001db8dc), `-= 2` floored at 0 otherwise
//     (0x001db7cc).  Nothing in the path varies with distance or index.
//   * There is no red/rear variant anywhere in this path.  One object, one
//     colour.
//
// ── The function, transcribed (0x001db78c) ──────────────────────────────────
//
//   if (ViewType != 0) { objAttrSet(TrainLight, 0x20000000); return; }  // hide
//   objAttrReset(TrainLight, 0x20000000);                              // show
//   if (TrainLightOn == 1) LightAlpha = min(LightAlpha + 2, 0x14);
//   else                   LightAlpha = max(LightAlpha - 2, 0);
//   dir = (float)_RunDir;
//   ypos = YPos_L[TrainHType];
//   trRilRoutePosToVector(_RunRoutePos.routeID, _RunRoutePos.dist + dir*2.3, &near);
//   trRilVec2BaseVec(&near, &near);
//   trRilRoutePosToVector(_RunRoutePos.routeID, _RunRoutePos.dist + dir*3.3, &far);
//   trRilVec2BaseVec(&far, &far);
//   ZVectorToMatrix(near - far, M);          // M is a 3x4 row-major affine
//   M[0][3] = (far.x + near.x) * 0.5;        // translation = the MIDPOINT
//   M[1][3] = (far.y + near.y) * 0.5;
//   M[2][3] = (far.z + near.z) * 0.5;
//   sceVu0UnitMatrix(B); B[0][3] = 0; B[1][3] = ypos;
//   sceVu0MulMatrix(M, M, B);                // M = M * B
//   objMatrix(TrainLight, M);
//   objRGBA(TrainLight, 0x80, 0x80, 0x80, LightAlpha);
//
// `0x20000000` is the HIDE bit, measured: `__rendobj` (0x00201478) opens with
// `if ((int)(objAttr << 2) < 0)` — bit 29 — and takes the no-geometry early
// return.  So the visibility gate is `ViewType == 0` and nothing else: this
// object is cab-view-only by construction, not by convention.
//
// ── ALMatrix is 3x4, not 4x4 ────────────────────────────────────────────────
// Proved by the frame, not assumed: `DispTrainLight` reserves 0x98 bytes and
// the two matrices live at sp+0x38 and sp+0x68 — 0x30 apart, and the second
// ends exactly at sp+0x98.  `objMatrix` (0x00200f98) likewise copies exactly
// 0x30 bytes into `objctl+0x50`.  Rows are 0x10 apart; element 3 of each row
// is the translation (the stores at 0x001db882/86/8a are sp+0x44/0x54/0x64 =
// M+0x0c/0x1c/0x2c).
//
// `ZVectorToMatrix` (0x00199804) fills it as, in byte offsets:
//   +0x00,+0x10,+0x20 = X axis = normalize(cross(v, (0,-1,0)))
//   +0x04,+0x14,+0x24 = Y axis = cross(Zaxis, Xaxis)
//   +0x08,+0x18,+0x28 = Z axis = normalize(v)
// i.e. the AXES ARE THE COLUMNS, so world = origin + X*lx + Y*ly + Z*lz.
//
// THE Z AXIS POINTS BACKWARD, at the train: the argument is
// `sceVu0SubVector(&d, &near, &far)` = near - far, and near is the 2.3 m
// sample while far is the 3.3 m one.  Locked by test — a sign slip here
// mirrors the patch and passes every other check.
//
// M = M * B with B = identity translated by (0, ypos, 0) gives
// translation = R*(0,ypos,0) + midpoint, i.e. THE Y TRIM IS APPLIED IN THE
// PATCH'S OWN FRAME (along the basis Y), not in world Y.
//
// ── The two sample distances ────────────────────────────────────────────────
// DAT_001db8f4 = `33 33 13 40` = 2.3, DAT_001db8f8 = `33 33 53 40` = 3.3
// (raw bytes; the vldr literal bases are 0x001db7f0+0x104 and
// 0x001db820+0xd8, both landing on those words).  Midpoint 2.8 m ahead.
// `_RunDir` is an int fed through `VectorSignedToFloat`, so reverse running
// mirrors the offsets rather than flipping the basis.
//
// ── YPos_L (0x0042a3c0) ─────────────────────────────────────────────────────
// Indexed by `TrainHType`, which `InitTrainLight` loads from
// `getTrain_direct2()->train_se_selector_1c` (DGF_TrainDataRecord +0x1c).
// That field was previously annotated in the Ghidra database as "no load
// occurs in the named current-ELF train-data consumer set" — `InitTrainLight`
// IS its consumer, and its documented authored domain is 0..7, which is
// exactly the run of distinct values below before the table tails off.
//
// ── Colour, and what 0x80 / 0x14 are worth ──────────────────────────────────
// `objRGBA` (0x00200d50) is a plain `vcvt.f32.s32` — NO fractional bits — so
// the object stores the raw floats 128,128,128,alpha.  `__rendobj` scales by
// `DAT_00201744` = `00 00 00 3c` = 1/128 when it builds the draw command, so
// the normalised colour is RGB (1,1,1) and alpha = LightAlpha/128, i.e. a
// maximum of 0x14/128 = 0.15625.  This is a very faint wash by design.
// `InitTrainLight` sets attribute `0x08800000`-worth of bits
// (`objAttrSet(0x28800000)`, minus the 0x20000000 hide bit that
// `DispTrainLight` clears): 0x08000000 routes `__rendobj` down
// `WinSetDBBaseColorRGBF(a*r, a*g, a*b)` — premultiplied colour, the same
// path the 08-11f light slots take — and 0x00800000 makes `objCalcCoord`
// (0x00200ff0, `else if (-1 < (int)(objAttr << 8))`) SKIP rebuilding the
// local matrix from translation/rotation/scale, which is what lets
// `objMatrix` drive the object directly.  Neither bit is guessed.
//
// ── The geometry: rain PDB model 2 ──────────────────────────────────────────
// `InitTrainLight` calls `objLinkPdb(TrainLight, getRainPdbCtl(), 2)` and
// `objLinkPdb` (0x00200fc4) indexes `pdbctl->dataTag + index*8`, i.e. DAT
// directory entry 2 of the file `ReadFallRainEffect` (0x001caeb0) loads:
// `cddata/3d/effect/rain_pdb.dat` (_FileNameData[0x12], 0x004046d4) with
// `rain_txm.dat` (0x13).  Entry 0 is the fog patch and entry 1 the raindrop
// (`InitFallRain` links those); entry 2 is ours.
//
// Decoded from the shipped file (see `decodeTrainLightMesh`): pass slot 1
// holds two GS triangle strips, 5 and 3 vertices, all at local z = 0:
//   strip A (-1.26114, 0.55275) (0, 0.55275) (0, 2.89916)
//            (1.26114, 0.55275) (1.26114, 2.89916)
//   strip B (-1.26114, 0.55275) (0, 2.89916) (-1.26114, 2.89916)
// = 4 triangles covering the rectangle x [-1.26114, +1.26114],
// y [0.55275, 2.89916] exactly, and the model's own bound box (pass slot 0,
// eight 16-byte corner rows) reads exactly those extents with z = 0 — the
// independent check that the strip reading is right.
//
// So the patch is a FLAT PLANE 2.52 m wide by 2.35 m tall, standing upright
// across the track 2.8 m ahead with its face (local +Z) toward the driver.
// With the most common YPos_L trim (-0.6) its lower edge lands at -0.05 m —
// on the railhead — and its top at 2.30 m.  That every authored trim lands
// the bottom edge near track level is the check that local +Y is UP here
// (the alternative, GS +y down, would bury the patch under the rails).
//
// RESOLVED 2026-11-10 (route audit Tokaido / Osaka): the two points below were assumptions of the PS2-data reading. The Android build does not draw the rain PDB model: InitTrainLight
// queues `DALObjectAdd` with the asset id 0x530120 (Ghidra and Binary Ninja: `local_88[0] = 0x530120`), i.e. Effect.aar 'train__front_flare' (mesh 0x44530120, texture ALIG 0x42530120, 64 x 128),
// and the original's draw on the Tokaido 48 start frame is TEXTURED, additive (SRC_ALPHA, ONE), depth test on with the depth mask off, uColor (1, 1, 1, LightAlpha / 128).
// gl_renderer.h draws that asset (sun_flare_effect.h); the untextured plane below is only the fallback when Effect.aar does not decode.
//
// The fallback model (used only when Effect.aar does not decode), RESOLVED 2026-11-05 (night start of Yamanote 6 against the original: the flat grey patch lit the whole rectangle, a pale box over the track):
//   * The TEXTURE is rain_txm.dat entry 2 (the high half of the pass's first word, 0x00020101): a 64 x 128 PSM_T8 half light pool, black outside the pool.
//     The pass is a VIF display list with V2-16 UV blocks after the vertex blocks (decodePdbPassUv): the patch maps u = 0.0198 at the outer edges
//     (|x| = 1.26114) to 0.98 at x = 0 (the image's right edge = the pool's centre), v = 0.98 at the bottom edge to 0.0198 at the top.
//   * The BLEND is additive (SRC_ALPHA, ONE) with depth test on (LESS) and depth mask off, uColor = (LightColor, LightAlpha / 128), fragment shader
//     `texture2D(s_texture[0], uv) * vColor` (GL trace of the original, Yamanote 2 first live frame, the 12-index draw of program 16 with the
//     64 x 128 RGBA4444 texture; the trace's frames have LightAlpha 0, so the colour is read from the uniform values and the decompile).
//     The earlier GL_ONE / GL_ONE_MINUS_SRC_ALPHA flat reading is kept behind DGF_TRAINLIGHT_FLAT=1 (renderer) for A/B.
// ─────────────────────────────────────────────────────────────────────────────
#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#include "allz.h"
#include "dat_loader.h"

namespace dgf {

// DAT_001db8f4 / DAT_001db8f8 — the two route samples, in metres of route
// distance, taken at `_RunRoutePos.dist + _RunDir * k`.
inline constexpr float kTrainLightSampleNear = 2.3f;
inline constexpr float kTrainLightSampleFar = 3.3f;

// `LightAlpha` bounds and step (0x001db7cc / 0x001db8dc).
inline constexpr int kTrainLightAlphaStep = 2;
inline constexpr int kTrainLightAlphaMax = 0x14;

// `objRGBA(TrainLight, 0x80, 0x80, 0x80, LightAlpha)` (0x001db8b6) and the
// 1/128 that `__rendobj` applies (DAT_00201744).
inline constexpr int kTrainLightRgbByte = 0x80;
inline constexpr float kObjColorScale = 1.0f / 128.0f;

// `DispTrainLight()::YPos_L` @ 0x0042a3c0 — ten authored floats, read as raw
// little-endian words.  The authored `train_se_selector_1c` domain is 0..7;
// entries 8 and 9 are tabulated because they are inside the same run of
// float data (the int table at 0x0042a3e8 begins right after) but no shipped
// train record is known to reach them.
inline constexpr float kTrainLightYPos[10] = {
    -0.6f,  // 0  bf19999a
    -0.5f,  // 1  bf000000
    -0.4f,  // 2  becccccd
    -0.3f,  // 3  be99999a
    -0.1f,  // 4  bdcccccd
    -0.6f,  // 5  bf19999a
     0.5f,  // 6  3f000000
    -0.8f,  // 7  bf4ccccd
    -0.6f,  // 8  bf19999a
     0.0f,  // 9  00000000
};

inline float trainLightYPosForType(int trainHType) {
    if (trainHType < 0 || trainHType >= 10) return kTrainLightYPos[0];
    return kTrainLightYPos[trainHType];
}

// `DispTrainLight`'s ramp, verbatim.  `on` is DAT_006d5568 == 1.
inline int trainLightStepAlpha(int alpha, bool on) {
    if (on) {
        alpha += kTrainLightAlphaStep;
        if (alpha > kTrainLightAlphaMax) alpha = kTrainLightAlphaMax;
        return alpha;
    }
    const int next = alpha - kTrainLightAlphaStep;
    return next < 0 ? 0 : next;
}

// The normalised alpha `__rendobj` hands the draw command.
inline float trainLightNormalizedAlpha(int alpha) {
    return static_cast<float>(alpha) * kObjColorScale;
}

// ── The world placement (ZVectorToMatrix + midpoint + Y trim) ───────────────
struct TrainLightPlacement {
    float origin[3] = {0.0f, 0.0f, 0.0f};  // M's translation column
    float axisX[3] = {1.0f, 0.0f, 0.0f};   // M column 0 (lateral)
    float axisY[3] = {0.0f, 1.0f, 0.0f};   // M column 1 (up)
    float axisZ[3] = {0.0f, 0.0f, 1.0f};   // M column 2 (toward the train)
    bool valid = false;
};

// `near` = the 2.3 m sample, `far` = the 3.3 m sample, both already in base
// space (`trRilVec2BaseVec` subtracts one global origin vector, which the
// clean room's route sampler already returns relative to).
inline TrainLightPlacement trainLightPlacement(const float nearP[3],
                                               const float farP[3],
                                               float ypos) {
    TrainLightPlacement p;
    if (!nearP || !farP) return p;
    const float v[3] = {nearP[0] - farP[0], nearP[1] - farP[1],
                        nearP[2] - farP[2]};
    const float vl = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (!(vl > 1e-6f)) return p;
    p.axisZ[0] = v[0] / vl;
    p.axisZ[1] = v[1] / vl;
    p.axisZ[2] = v[2] / vl;
    // X = normalize(cross(v, (0,-1,0))) — the cross uses the UNNORMALISED v,
    // which does not change the direction.
    const float dn[3] = {0.0f, -1.0f, 0.0f};
    float x[3] = {v[1] * dn[2] - v[2] * dn[1], v[2] * dn[0] - v[0] * dn[2],
                  v[0] * dn[1] - v[1] * dn[0]};
    const float xl = std::sqrt(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]);
    if (!(xl > 1e-6f)) return p;
    p.axisX[0] = x[0] / xl;
    p.axisX[1] = x[1] / xl;
    p.axisX[2] = x[2] / xl;
    // Y = cross(Z, X) — taken from the matrix rows the two writes above just
    // filled, i.e. from the NORMALISED axes.
    p.axisY[0] = p.axisZ[1] * p.axisX[2] - p.axisZ[2] * p.axisX[1];
    p.axisY[1] = p.axisZ[2] * p.axisX[0] - p.axisZ[0] * p.axisX[2];
    p.axisY[2] = p.axisZ[0] * p.axisX[1] - p.axisZ[1] * p.axisX[0];
    for (int i = 0; i < 3; ++i) {
        const float mid = (farP[i] + nearP[i]) * 0.5f;
        p.origin[i] = mid + p.axisY[i] * ypos;
    }
    p.valid = true;
    return p;
}

// ── The mesh ────────────────────────────────────────────────────────────────
struct TrainLightMesh {
    std::vector<float> xyz;        // 3 floats per vertex, model space
    std::vector<float> uv;         // 2 floats per vertex (the pass's V2-16 blocks, 1/4096 units -> 0..1); empty when the pass carries none
    int tex = -1;                  // the rain_txm.dat directory entry (high half of the pass's first word); -1 = unknown
    std::vector<uint32_t> indices; // 3 per triangle
    bool empty() const { return indices.empty(); }
    int triangleCount() const { return static_cast<int>(indices.size() / 3); }
};

// The UV half of a PDB pass (2026-11-05, Yamanote 6 night start vs the original): the pass is a VIF display list, the same layout the sun flare models use
// (tools/sun_flare_asset_probe.cpp): the first word's high half is the texture directory entry, UNPACK V4-32 (0x6c) = 5 header quad words and then the vertex
// rows {x, y, z, ADC}, UNPACK V3-16 (0x69) = words the renderer does not need, UNPACK V2-16 (0x65) = the UVs of the last vertex block (u16 lo = u, hi = v, 1/4096
// units). The UV blocks follow the vertex blocks in the same order, so their concatenation is parallel to decodePdbStripPass's vertices (the model 2 strips of 5 and 3
// vertices, checked by the caller). Returns false when the pass holds no V4-32 block or the counts differ.
inline bool decodePdbPassUv(const uint8_t* pass, size_t passSize, size_t expectVertices, std::vector<float>& uv, int& tex) {
    uv.clear();
    tex = -1;
    if (!pass || passSize < 0x30) return false;
    auto rd32 = [&](size_t off) { uint32_t w = 0; if (off + 4 <= passSize) std::memcpy(&w, pass + off, 4); return w; };
    tex = static_cast<int>(rd32(0) >> 16);
    size_t j = 0;
    size_t verts = 0;
    std::vector<size_t> blockVerts;
    while (j + 4 <= passSize) {
        const uint32_t code = rd32(j);
        j += 4;
        if ((code & 0x60000000u) != 0x60000000u) continue;
        const uint32_t fmt = (code >> 24) & 0xf, num = (code >> 16) & 0xff;
        if (fmt == 0xc) {   // V4-32: 5 header quad words, then the vertices
            if (num > 5) { blockVerts.push_back(num - 5); verts += num - 5; }
            else blockVerts.push_back(0);
            j += static_cast<size_t>(num) * 16;
        } else if (fmt == 0x9) {   // V3-16
            j += static_cast<size_t>(num) * 6;
            j = (j + 3) & ~size_t(3);
        } else if (fmt == 0x5) {   // V2-16: the UV pairs of the last vertex block
            for (uint32_t k = 0; k < num; ++k) {
                const uint32_t w = rd32(j + static_cast<size_t>(k) * 4);
                uv.push_back(static_cast<float>(w & 0xffff) / 4096.0f);
                uv.push_back(static_cast<float>(w >> 16) / 4096.0f);
            }
            j += static_cast<size_t>(num) * 4;
        }
    }
    if (verts != expectVertices || uv.size() != expectVertices * 2) { uv.clear(); return false; }
    return true;
}

// Decode one PDB pass into triangles by walking its GS strips.
//
// The pass is 16-byte rows {f32 x, f32 y, f32 z, u32 flag}.  A strip opens on
// TWO consecutive rows flagged 0x00008000 (the PS2 "do not kick yet" pair)
// and continues through rows flagged 0; any other flag word, or a row whose
// coordinates leave the model's plausible range, ends it.  A run of n rows is
// a triangle strip: (0,1,2), (1,2,3), ...  This is a stricter reading than
// `decodePdbPassGeometry`'s area-scenery quad scan, which mis-parses this
// model (it reports one bogus quad); the strip reading reproduces the model's
// own bound box exactly, which the quad scan does not.
inline TrainLightMesh decodePdbStripPass(const uint8_t* pass, size_t passSize,
                                         float coordLimit = 400.0f) {
    TrainLightMesh m;
    if (!pass || passSize < 16) return m;
    constexpr uint32_t kOpen = 0x00008000u;
    auto row = [&](size_t i, float* out, uint32_t* flag) -> bool {
        std::memcpy(out + 0, pass + i + 0, 4);
        std::memcpy(out + 1, pass + i + 4, 4);
        std::memcpy(out + 2, pass + i + 8, 4);
        std::memcpy(flag, pass + i + 12, 4);
        for (int k = 0; k < 3; ++k) {
            if (out[k] != out[k] || std::fabs(out[k]) > coordLimit) return false;
        }
        return true;
    };
    for (size_t i = 0; i + 32 <= passSize; i += 16) {
        float a[3], b[3];
        uint32_t fa = 0, fb = 0;
        if (!row(i, a, &fa) || fa != kOpen) continue;
        if (!row(i + 16, b, &fb) || fb != kOpen) continue;
        std::vector<uint32_t> strip;
        const uint32_t base = static_cast<uint32_t>(m.xyz.size() / 3);
        for (int k = 0; k < 3; ++k) m.xyz.push_back(a[k]);
        for (int k = 0; k < 3; ++k) m.xyz.push_back(b[k]);
        strip.push_back(base);
        strip.push_back(base + 1);
        size_t j = i + 32;
        for (; j + 16 <= passSize; j += 16) {
            float c[3];
            uint32_t fc = 0;
            if (!row(j, c, &fc) || fc != 0) break;
            strip.push_back(static_cast<uint32_t>(m.xyz.size() / 3));
            for (int k = 0; k < 3; ++k) m.xyz.push_back(c[k]);
        }
        // A GS strip alternates facing per triangle; emit the same
        // alternation so the winding survives conversion to GL_TRIANGLES.
        // No pass in this renderer currently enables GL_CULL_FACE, so this
        // is invisible today and correct the moment one does.
        for (size_t s = 2; s < strip.size(); ++s) {
            if ((s & 1) == 0) {
                m.indices.push_back(strip[s - 2]);
                m.indices.push_back(strip[s - 1]);
            } else {
                m.indices.push_back(strip[s - 1]);
                m.indices.push_back(strip[s - 2]);
            }
            m.indices.push_back(strip[s]);
        }
        i = j - 16;  // loop ++ resumes at the terminating row
    }
    return m;
}

// Decode `cddata/3d/effect/rain_pdb.dat` DAT entry `modelIndex` (2 = the
// cab-view headlight patch).  The record is the usual PDB model header
// {u32 boundType, f32 boundBall} + four {offset,size} pass slots at +0x08;
// slot 0 is the eight-corner bound box and slot 1 the geometry for model 2.
inline TrainLightMesh decodeTrainLightMesh(const uint8_t* file, size_t size,
                                           int modelIndex = 2) {
    TrainLightMesh m;
    if (!file || size < 8) return m;
    std::vector<uint8_t> raw = allzDecompress(file, size);
    if (raw.size() < 8) return m;
    DatContainer dat = parseDat(raw.data(), raw.size());
    if (modelIndex < 0 || static_cast<uint32_t>(modelIndex) >= dat.entryCount)
        return m;
    std::vector<uint8_t> rec = dat.getRawData(static_cast<uint32_t>(modelIndex));
    if (rec.size() < 0x30) return m;
    for (int slot = 1; slot <= 3; ++slot) {
        uint32_t off = 0, sz = 0;
        std::memcpy(&off, rec.data() + 0x08 + slot * 8, 4);
        std::memcpy(&sz, rec.data() + 0x0c + slot * 8, 4);
        if (sz == 0 || off > rec.size() || sz > rec.size() - off) continue;
        TrainLightMesh g = decodePdbStripPass(rec.data() + off, sz);
        if (g.empty()) continue;
        decodePdbPassUv(rec.data() + off, sz, g.xyz.size() / 3, g.uv, g.tex);
        return g;
    }
    return m;
}

// The model's own bound box (pass slot 0, eight 16-byte corner rows) — used
// as the decode self-check.
inline bool trainLightModelBounds(const uint8_t* file, size_t size,
                                  int modelIndex, float lo[3], float hi[3]) {
    if (!file || size < 8 || !lo || !hi) return false;
    std::vector<uint8_t> raw = allzDecompress(file, size);
    if (raw.size() < 8) return false;
    DatContainer dat = parseDat(raw.data(), raw.size());
    if (modelIndex < 0 || static_cast<uint32_t>(modelIndex) >= dat.entryCount)
        return false;
    std::vector<uint8_t> rec = dat.getRawData(static_cast<uint32_t>(modelIndex));
    if (rec.size() < 0x30) return false;
    uint32_t off = 0, sz = 0;
    std::memcpy(&off, rec.data() + 0x08, 4);
    std::memcpy(&sz, rec.data() + 0x0c, 4);
    if (sz < 8 * 16 || off > rec.size() || sz > rec.size() - off) return false;
    for (int k = 0; k < 3; ++k) {
        lo[k] = 1e30f;
        hi[k] = -1e30f;
    }
    for (int c = 0; c < 8; ++c) {
        for (int k = 0; k < 3; ++k) {
            float v = 0.0f;
            std::memcpy(&v, rec.data() + off + c * 16 + k * 4, 4);
            if (v < lo[k]) lo[k] = v;
            if (v > hi[k]) hi[k] = v;
        }
    }
    return true;
}

}  // namespace dgf
