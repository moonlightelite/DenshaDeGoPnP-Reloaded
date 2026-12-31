// src/graphics/wall_render.h — the wall (barrier) model-draw emitter (L4),
// ported byte-exact from the original ARM game's `trRilRendWall2` (0x206b0c).
//
// This is a pure CPU-side emitter: it hops the wall-model table (from the
// SightTable wall type), iterates the rail chain, applies the near-cull + the
// wall-display-limit fade, computes each segment's orientation + position,
// looks up the wall model in the Oki-model directory, applies the bound cull,
// and appends an 84-byte DALModelCommand (via DALModelAdd) to the deferred
// model-draw queue. It does NOT touch GL — the queue is consumed later by the
// model-draw path (DALDraw).
//
// Source of truth: Ghidra program `dgf` — `trRilRendWall2` @ 0x206b0c (size
// 0x777, ending 0x206284). The float literals were read from the raw ELF
// literal pool (byte-exact): the near-cull -80.0 (s17), the colour scale
// 0.0078125 = 1/128 (s18), the alpha cap 128.0 (s19), the fade rate
// 128.0/70.0 = 0x3fea0ea1 (s20), the bound-box threshold 100.0 (s21). The
// branch directions were fixed against the raw ARM/THUMB disassembly (which
// renders the decompile's float branches unambiguously): the near path
// (viewZ < WallDispLimit*0.5) is full alpha; the fade path culls on
// (viewZ >= WallDispLimit) [bge 0x206bac] then on (alpha == 0) [bne 0x206bcc];
// the bound sub-check uses the ordinary PdbCheckBoundBox (0x1a9934) for
// (viewZ <= 100.0) and PdbCheckBoundBox_nz (0x1a9970) for (viewZ > 100.0).
//
// THE FUNCTION (faithful port). For each rail segment i in [0, count):
//   1. viewZ = (viewMatrix * (rail[i] - baseVector)).z.
//   2. cull if viewZ < -80.0.
//   3. alpha: full 128.0 if viewZ < WallDispLimit*0.5, else the fade
//      (WallDispLimit - viewZ) * (128/70), clamped to 128.0, culled if 0.
//   4. orientation = ZVectorToMatrix of the segment direction; the PARITY of
//      the wall type flips ONLY the Z-vector direction (even: cur - next, odd:
//      next - cur). The model origin is ALWAYS anchored at rail[i+1] (the next
//      tag), offset by m * (0,0,kWallOffsetZ). (Both emit paths load the
//      endpoint from rail[i+1] — 0x206c9a-0x206ca6 and 0x206f02-0x206f10 — so
//      the parity does NOT move the anchor.)
//   5. the wall model is an Oki model: DAT_HEAD = okiModelDatTag[modelID*8]
//      (8-byte stride) and modelDataPtr = assembleTable[modelID] (element).
//      Cull if DAT_HEAD == 0.
//   6. nearScale = (ViewType > 2) ? CameraScale : 1.0. If NoClip is set, emit
//      without the bound cull. Else: if viewZ <= nearScale*2*boundBallSize, the
//      PdbCheckBoundBox path (cull on result < 0); else the CheckBoundBall4
//      path (0 = cull, 1 = the PdbCheckBoundBox / _nz sub-check by the
//      100.0 threshold, other = emit).
//   7. emit the DALModelCommand (scale (1,1,1), colour = base grey * 1/128,
//      flag51 = 1).
//
// INPUT SEAM. The original reads process globals directly (the wall-model
// table, the Oki-model directory, BaseVector, ViewType, CameraScale,
// WallDispLimit, the view matrix, _BaseColor, the window group, the bound
// cull helpers). This port reads them from a WallRenderState so it can be
// driven by the reimplementation's game state (the "other subsystems").
// buildWallRenderState below maps the reimplementation's game state onto those
// inputs. The PENDING seams (the wall/Oki data tables, the winGroupPtr, the
// view matrix, the bound-cull helpers) are left null/0/default EXPLICITLY —
// the wall emitter is not wired until the map passes land their host bindings.

#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>

#include "math.h"          // ALVector, ALMatrix, ALMatrix44, ALQuat, the L0 ops
#include "model_cmd.h"     // DALModelCommand, DALModelAdd
#include "track_render.h"  // RAIL_TAG (the 16-byte rail record)
#include "../gamelogic/game_loop.h" // GameState (the buildWallRenderState input)

namespace dgf {
namespace gfx {

// ── The wall fade constants (byte-exact against the trRilRendWall2 literals) ──
inline constexpr float kWallNearCull = -80.0f;       // s17 — the near-cull (viewZ < -80)
inline constexpr float kWallColorScale = 0.0078125f; // s18 — 1/128 (the colour tint divisor)
inline constexpr float kWallAlphaCap = 128.0f;       // s19 — the alpha cap
inline constexpr float kWallFadeRate = 1.8285714f;   // s20 — 128/70 (0x3fea0ea1)
inline constexpr float kWallBoundThresh = 100.0f;    // s21 — the PdbCheckBoundBox threshold
inline constexpr float kWallOffsetZ = 5.0f;          // the Z-offset along the track direction

// WallRenderState — the explicit input seam. Mirrors TrackRenderState /
// OkiRenderState: the data tables, the train-origin (baseVector), the base-
// space view matrix, the colours, and the window-group handles. The PENDING
// seams (the data tables, the winGroupPtr, the view matrix, the bound-cull
// helpers) are bindable/default — the emitter is not wired until the map
// passes land their host bindings.
struct WallRenderState {
    // The wall-model table hop (outer area-pack entry 3).
    const int16_t* wallModelTable;    // the WallModelTable int16 entries.
    int            wallModelTableMax; // _WallModelTableMax (0x6f0544) = entryCount.
    // The Oki-model directory (the wall model is an Oki model).
    const int32_t* assembleTable;     // _AssembleOkiModelTable (0x6f0528) — int, [modelID].
    const uint8_t* datTag;            // _OkiModelDatTag (0x6f057c) — DAT_HEAD*, 8-byte
                                      //   stride (the DAT_HEAD is at byte offset modelID*8).
    // The train-origin (baseVector) — the record positions are relative to this.
    float baseVector[3];
    // The view params.
    int   viewType;        // ViewType (0x6d55dc).
    float cameraScale;     // _CameraScale (0x6d5800).
    float wallDispLimit;   // _WallDispLimit (0x6e6ce0) — the fade range.
    float baseColor[4];    // the DB base colour (the grey 128,128,128,128).
    // The emit target + the map window def (PENDING seams).
    uint32_t winGroupPtr;  // *(*(HwgpMain) + 8 + 0x334) (0x6f05a4).
    uint32_t mapHwinDef;   // _MapHwinDef (*[0x6e6ca0+0x1c]).
    // The base-space world->view matrix (*(_MapHwinDef+0x14)+0x30).
    ALMatrix44 viewMatrix;
    // The bindable/default helper seams (the helpers are not yet ported).
    // noClipCheck() -> int (0 = no NoClip, take the bound-cull path).
    int (*noClipCheck)();
    // WgpGetWin0(wingroup) -> uint32_t (the window-0 handle).
    uint32_t (*wgpGetWin0)(uint32_t wingroup);
    // PdbGetBoundBallSize(datHead) -> float (the bound-ball size).
    float  (*pdbGetBoundBallSize)(const void* datHead);
    // PdbCheckBoundBox(_MapHwinDef, m, datHead) -> int (<0=cull).
    int    (*pdbCheckBoundBox)(uint32_t mapHwinDef, const ALMatrix& m, const void* datHead);
    // PdbCheckBoundBox_nz(_MapHwinDef, m, datHead) -> int (<0=cull).
    int    (*pdbCheckBoundBoxNz)(uint32_t mapHwinDef, const ALMatrix& m, const void* datHead);
    // CheckBoundBall4(win0, &rel, viewZ, size) -> int (0=cull, 1=in, other=skip box).
    int    (*checkBoundBall4)(uint32_t win0, const float* rel, float vz, float size);
    // WinSetDBBaseColorF(r, g, b, a) — the DB base-colour setter (no-op default).
    void   (*dbColorFn)(float, float, float, float);
    // WinSetDBBaseAlphaF(a) — the DB base-alpha setter (no-op default).
    void   (*dbAlphaFn)(float);
};

// The default helper seams (no cull / no-op — the helpers are not yet ported).
// checkBoundBall4 returns 1 (in-bounds) and the PdbCheckBoundBox* return 0
// (not < 0), so the default path EMITS (the bound cull is a no-op until the
// model data + the helpers land).
inline int wallDefaultNoClipCheck() { return 0; }
inline uint32_t wallDefaultWgpGetWin0(uint32_t wg) { return wg; }
inline float wallDefaultPdbGetBoundBallSize(const void*) { return 0.0f; }
inline int wallDefaultPdbCheckBoundBox(uint32_t, const ALMatrix&, const void*) { return 0; }
inline int wallDefaultPdbCheckBoundBoxNz(uint32_t, const ALMatrix&, const void*) { return 0; }
inline int wallDefaultCheckBoundBall4(uint32_t, const float*, float, float) { return 1; }
inline void wallDefaultDbColor(float, float, float, float) {}
inline void wallDefaultDbAlpha(float) {}

// buildWallRenderState — the WallRenderState CONSTRUCTION SITE. Maps the
// reimplementation's game state onto the wall emitter's inputs. The PENDING
// seams (the wall/Oki data tables, the winGroupPtr, the view matrix, the
// bound-cull helpers) are left null/0/default EXPLICITLY — the wall emitter
// is not wired until the map passes land their host bindings.
inline WallRenderState buildWallRenderState(const GameState& s) {
    WallRenderState st{};
    st.baseVector[0] = s.baseVector[0];
    st.baseVector[1] = s.baseVector[1];
    st.baseVector[2] = s.baseVector[2];
    st.viewType = s.viewTypeNative;
    st.cameraScale = s.cameraScale;
    // The PENDING data tables (null/0 — not yet mirrored in the clean room).
    st.wallModelTable = nullptr;
    st.wallModelTableMax = 0;
    st.assembleTable = nullptr;
    st.datTag = nullptr;
    st.wallDispLimit = 0.0f;
    // The DB base colour (the grey 128,128,128,128 — trRilRendWall2 sets this
    // at entry via WinSetDBBaseColorF).
    st.baseColor[0] = 128.0f; st.baseColor[1] = 128.0f;
    st.baseColor[2] = 128.0f; st.baseColor[3] = 128.0f;
    st.winGroupPtr = 0;
    st.mapHwinDef = 0;
    // The default helper seams.
    st.noClipCheck = wallDefaultNoClipCheck;
    st.wgpGetWin0 = wallDefaultWgpGetWin0;
    st.pdbGetBoundBallSize = wallDefaultPdbGetBoundBallSize;
    st.pdbCheckBoundBox = wallDefaultPdbCheckBoundBox;
    st.pdbCheckBoundBoxNz = wallDefaultPdbCheckBoundBoxNz;
    st.checkBoundBall4 = wallDefaultCheckBoundBall4;
    st.dbColorFn = wallDefaultDbColor;
    st.dbAlphaFn = wallDefaultDbAlpha;
    return st;
}

// trRilRendWall2 — the wall (barrier) renderer, 0x206b0c, byte-exact.
//
// Hops the wall-model table, iterates the rail chain, applies the near-cull +
// the wall-display-limit fade, computes each segment's orientation + position,
// looks up the wall model in the Oki-model directory, applies the bound cull,
// and appends a DALModelCommand (via DALModelAdd) for each drawable segment.
inline void trRilRendWall2(const RAIL_TAG* rail, int count, short wallType,
                           const WallRenderState& st) {
    // ── 0. the wall-type gate (0x206b10) ──
    if (wallType <= 1) return;

    // ── 1. the wall-model table hop (0x206b18) ──
    // idx = ((wallType - 2) >> 1) + 2  (the arithmetic shift is signed).
    const int idx = ((wallType - 2) >> 1) + 2;
    if (idx >= st.wallModelTableMax) return;
    if (st.wallModelTable == nullptr) return;
    const int modelID = st.wallModelTable[idx];  // signed int16 (ldrsh).
    if (modelID < 0) return;

    // The DB base colour (the grey). The original calls WinSetDBBaseColorF
    // here; the clean room's setter is a no-op seam.
    st.dbColorFn(128.0f, 128.0f, 128.0f, 128.0f);

    if (count <= 0) return;

    // The model lookups: the DAT_HEAD is at byte offset modelID*8 (8-byte
    // stride) in the Oki-model directory; the model data pointer is the
    // assembleTable element modelID (4-byte stride). Both are hoisted out of
    // the segment loop (they are per-call, not per-segment).
    const void* const* datHeadPtr = st.datTag ?
        reinterpret_cast<const void* const*>(st.datTag + modelID * 8) : nullptr;
    const uint32_t modelDataPtr = st.assembleTable ?
        static_cast<uint32_t>(st.assembleTable[modelID]) : 0;

    // ── 2. the segment loop (0x206bce) ──
    for (int i = 0; i < count; i++) {
        const RAIL_TAG& cur = rail[i];
        const RAIL_TAG& next = rail[i + 1];

        // ── 2a. view-space position (0x206bd8) ──
        const ALVector rel{ cur.x - st.baseVector[0],
                            cur.y - st.baseVector[1],
                            cur.z - st.baseVector[2] };
        ALVector view;
        sceVu0ApplyMatrix44(view, st.viewMatrix, rel);
        const float viewZ = view.z;

        // ── 2b. the near-cull (0x206638) ──
        if (viewZ < kWallNearCull) continue;  // viewZ < -80 -> cull

        // ── 2c. the alpha (near path / fade block) ──
        float alpha;
        if (viewZ < st.wallDispLimit * 0.5f) {
            // Near path (viewZ < WallDispLimit*0.5): full alpha (0x206b50).
            alpha = kWallAlphaCap;
        } else {
            // Fade block (0x206ba4): cull on viewZ >= WallDispLimit (bge),
            // else the fade (WallDispLimit - viewZ) * (128/70), clamped to 128,
            // culled on alpha == 0 (bne 0x206bcc).
            if (viewZ >= st.wallDispLimit) continue;
            alpha = (st.wallDispLimit - viewZ) * kWallFadeRate;
            if (alpha > kWallAlphaCap) alpha = kWallAlphaCap;
            if (alpha == 0.0f) continue;
        }

        // The DB base alpha (the original calls WinSetDBBaseAlphaF here).
        st.dbAlphaFn(alpha);

        // ── 2d. orientation + anchor (0x206c9c) ──
        // The PARITY of the wall type flips ONLY the Z-vector direction. The
        // model origin is ALWAYS anchored at rail[i+1] (the next tag) — both
        // emit paths load the endpoint from rail[i+1] (0x206c9a-0x206ca6 and
        // 0x206f02-0x206f10), so the parity does NOT move the anchor.
        ALVector orient;
        if ((wallType & 1) == 0) {
            orient = { cur.x - next.x, cur.y - next.y, cur.z - next.z };
        } else {
            orient = { next.x - cur.x, next.y - cur.y, next.z - cur.z };
        }
        const ALVector pos{ next.x, next.y, next.z };  // always rail[i+1]

        // ── 2e. the orientation matrix (0x206ca8) ──
        ALMatrix m;
        zVectorToMatrix(orient, m);

        // ── 2f. the final origin (0x206cb8) ──
        // (anchor - baseVector) + m * (0,0,kWallOffsetZ).
        const ALVector off{ 0.0f, 0.0f, kWallOffsetZ };
        ALVector rotOff;
        sceVu0ApplyMatrix(rotOff, m, off);
        const ALVector finalPos{ pos.x - st.baseVector[0] + rotOff.x,
                                 pos.y - st.baseVector[1] + rotOff.y,
                                 pos.z - st.baseVector[2] + rotOff.z };

        // ── 2g. the model lookup (0x206d24) ──
        const void* datHead = datHeadPtr ? *datHeadPtr : nullptr;
        if (datHead == nullptr) continue;  // DAT_HEAD == 0 -> cull

        // ── 2h. the bound cull (0x206db8) ──
        const float nearScale = (st.viewType > 2) ? st.cameraScale : 1.0f;
        bool emit = true;
        if (st.noClipCheck() != 0) {
            // NoClip debug: emit without the bound cull (LAB_00206e1c).
            emit = true;
        } else {
            const float boundSize = st.pdbGetBoundBallSize(datHead);
            if (viewZ <= nearScale * 2.0f * boundSize) {
                // PdbCheckBoundBox path (0x206f2c): cull on result < 0.
                const int r = st.pdbCheckBoundBox(st.mapHwinDef, m, datHead);
                if (r < 0) emit = false;
            } else {
                // CheckBoundBall4 path (0x206da0): 0 = cull, 1 = the sub-check,
                // other = emit.
                const uint32_t win0 = st.wgpGetWin0(st.winGroupPtr);
                const int r = st.checkBoundBall4(win0, &finalPos.x, viewZ, boundSize);
                if (r == 0) {
                    emit = false;
                } else if (r != 1) {
                    emit = true;
                } else {
                    // The sub-check (0x206e0e): ordinary PdbCheckBoundBox for
                    // viewZ <= 100.0, PdbCheckBoundBox_nz for viewZ > 100.0.
                    // Cull on result < 0.
                    if (viewZ <= kWallBoundThresh) {
                        const int r2 = st.pdbCheckBoundBox(st.mapHwinDef, m, datHead);
                        if (r2 < 0) emit = false;
                    } else {
                        const int r2 = st.pdbCheckBoundBoxNz(st.mapHwinDef, m, datHead);
                        if (r2 < 0) emit = false;
                    }
                }
            }
        }

        if (!emit) continue;

        // ── 2i. the emit (0x206e1c) ──
        DALModelCommand cmd{};
        cmd.winGroupPtr = st.winGroupPtr;
        cmd.modelDataPtr = modelDataPtr;
        cmd.posX = finalPos.x; cmd.posY = finalPos.y; cmd.posZ = finalPos.z;
        ALQuat q;
        quatAssign(q, m);
        cmd.quatX = q.x; cmd.quatY = q.y; cmd.quatZ = q.z; cmd.quatW = q.w;
        cmd.scaleX = 1.0f; cmd.scaleY = 1.0f; cmd.scaleZ = 1.0f;
        cmd.flag48 = 0; cmd.flag4C = 0;
        cmd.flag50 = 0; cmd.flag51 = 1; cmd.flag52 = 0;
        cmd.colorR = st.baseColor[0] * kWallColorScale;
        cmd.colorG = st.baseColor[1] * kWallColorScale;
        cmd.colorB = st.baseColor[2] * kWallColorScale;
        cmd.colorA = st.baseColor[3] * kWallColorScale;
        DALModelAdd(cmd);
    }
}

}  // namespace gfx
}  // namespace dgf
