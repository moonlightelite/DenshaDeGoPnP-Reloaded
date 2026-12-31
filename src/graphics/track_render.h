// src/graphics/track_render.h — the track (rail) model-draw emitter (L4),
// ported byte-exact from the original ARM game's `trRilRendRail` (0x205de4).
//
// This is a pure CPU-side emitter: it walks a chain of RAIL_TAG records,
// LOD-tier-selects each segment by view distance, merges consecutive
// same-type rails, computes the segment's orientation + position + scale,
// looks up the model in the rail-model table, and appends an 84-byte
// DALModelCommand (via DALModelAdd) to the deferred model-draw queue. It does
// NOT touch GL — the queue is consumed later by the model-draw path (DALDraw).
//
// Source of truth: Ghidra program `dgf` — `trRilRendRail` @ 0x205de4 (decompile
// + the ARM disassembly, which fixed the float-branch directions the decompile
// renders ambiguously). Confirmed 2026-08-20.
//
// THE FUNCTION (faithful port). For each rail group (a run of consecutive
// same-type RAIL_TAG records, merged by the LOD tier):
//   1. d = | viewMatrix * (railPos - basePos) |.z   (view-space distance)
//   2. tier (0..5) by comparing d against the per-view-type threshold table
//      (5 floats, checked high->low; d > thr[k] selects the far tier).
//   3. run-walk: count consecutive same-type rails (RAIL_TAG.rail_type_flags
//      low 10 bits) from rail[1], capped at the tier's run-max. The group size
//      is the full tier stride when the run fills the cap, else the run length.
//   4. orientation = ZVectorToMatrix(rail[0] - endRail, +0.005 on Y); the
//      segment's Z-offset (the tier segment length) is rotated by it and added
//      to (endRail - basePos) to get the model origin.
//   5. model index from the rail-model table (near tier: int16 @ 2*(tier +
//      (type*4+bit12)*4) [lsl #1]; far tier: int16 @ ((type*4+bit12)*8 + 6)); scale from
//      the Decompose of the orientation (identity for a full near run), with
//      the partial-tier / far scaling applied.
//   6. emit DALModelCommand {winGroup, model, pos, scale, quat, color, flags}.
//
// INPUT SEAM. The original reads process globals directly (BaseVector, ViewType,
// the view matrix, the rail-model table, _BaseColor, the window group). This
// port reads them from a TrackRenderState so it can be driven by the
// reimplementation's game state (the "other subsystems"). buildTrackRenderState
// below maps the reimplementation's game state onto those inputs.

#pragma once
#include "vmla.h"

#include <cmath>
#include <cstdio>
#include <cstddef>
#include <cstdint>
#include <cstdlib>

#include "math.h"      // ALVector, ALMatrix, ALQuat, the L0 ops
#include "model_cmd.h" // DALModelCommand, DALModelAdd
#include "tdb_render.h" // the PdbRend* family (the trRil*Model leaves' sink)
#include "../gamelogic/game_loop.h" // GameState (the buildTrackRenderState input)
#include "../render/bg_renderer.h"  // g_bgBaseColor (bgstate); must follow game_loop.h

namespace dgf {
namespace gfx {

// RAIL_TAG — the 16-byte rail record (byte-exact, confirmed from the Ghidra
// struct + the trRilRendRail field access). The rail chain is a contiguous
// array of these (16-byte stride).
struct RAIL_TAG {
    float    x;               // +0x00
    float    y;               // +0x04
    float    z;               // +0x08
    int16_t  cant_deg_q8;     // +0x0C (signed Q8 cant-angle sample)
    uint16_t rail_type_flags; // +0x0E (bits 0-9 type; bit 12 sub-block; bit 14
                              //        wall path; bit 15 walk terminator)
};
static_assert(sizeof(RAIL_TAG) == 16, "RAIL_TAG is 16 bytes");
static_assert(offsetof(RAIL_TAG, x) == 0x00, "");
static_assert(offsetof(RAIL_TAG, cant_deg_q8) == 0x0C, "");
static_assert(offsetof(RAIL_TAG, rail_type_flags) == 0x0E, "");

// The LOD distance-threshold table (original .rodata at 0x430760): two sets of
// 5 floats, 24 bytes apart, selected by (ViewType > 2). Checked high->low; the
// tier is the first k with d > set[k]. Byte-exact against the 0x430760 dump.
inline constexpr float kRailTierThreshold[2][5] = {
    { 18.75f, 28.75f, 43.75f, 63.75f, 83.75f },   // ViewType <= 2
    { 18.75f, 28.75f, 58.75f, 203.75f, 183.75f },  // ViewType > 2
};

// The per-tier constants (segment length, run-max, tier stride, upper bound),
// byte-exact against the trRilRendRail disassembly (tiers 5..0).
struct RailTier {
    float segLen;      // the segment Z-length (fVar14 / s16)
    int   runMax;      // the max consecutive same-type rails to merge (uVar11)
    int   tierStride;  // the full-tier group size (iVar13)
    float upperBound;  // the partial-tier scale divisor (fVar15 / s17)
};
// Indexed by tier (0..5).
inline constexpr RailTier kRailTier[6] = {
    { 0.625f, 1,  1,  1.0f  },  // tier 0 (closest)
    { 1.25f,  1,  2,  2.0f  },  // tier 1
    { 2.5f,   3,  4,  4.0f  },  // tier 2
    { 5.0f,   7,  8,  8.0f  },  // tier 3
    { 10.0f,  15, 16, 16.0f  },  // tier 4
    { 20.0f,  31, 32, 32.0f  },  // tier 5 (farthest)
};

// TrackRenderState — the inputs the emitter reads (the original's process
// globals, bundled so the reimplementation's game state can drive it).
struct TrackRenderState {
    const RAIL_TAG* rail;        // the rail chain (param_1)
    int             railCount;   // the number of rails (param_2)
    ALVector        basePos;     // BaseVector (0x6e6ca0 +0xc) — the train world pos
    // The reference point of the LOD distance (rail - lodBase through the view matrix): the BaseVector the view matrix was built for. Equal to basePos unless a pass of the emission
    // history (src/render/rail_lag.h, DGF_RAIL_LAG) re-runs the LOD decisions of an earlier state: the instance positions stay relative to the current basePos.
    ALVector        lodBase{ 0.0f, 0.0f, 0.0f };
    bool            hasLodBase = false;
    int             viewType;    // ViewType (0x6d55dc)
    ALMatrix44      viewMatrix;  // the world->view matrix (*(_MapHwinDef+0x14)+0x30)
    const void*     modelTable;  // _RailModelTable (0x6f0540) — byte array; the
                                 //   model index is the int16 at a byte offset
    int             modelTableMax; // _RailModelTableMax (0x6f054c) — size in bytes
    const uint32_t* assembleTable; // _AssembleRailModelTable (0x6f0524)
    int             modelMax;    // _RailModelMax (0x6f0560)
    float           baseColor[4]; // _BaseColor (0x6c839c) — RGBA
    uint32_t        winGroup;    // the window-group handle (via HwgpMain 0x6f05a4)
    // Records readable from `rail` (>= railCount). trRilRendRail reads the RailTable past
    // the window: the run walk compares the record type of up to 31 following records without
    // looking at the count (BinaryNinja and Ghidra pseudo-C, 0x205e86..0x205eba); only the
    // OUTER loop stops at the window (`count <= consumed + group`), so the last run starts inside
    // the window but may extend past it (the Osaki frame of the original draws a full 32-tag
    // run [229, 261) although its window ends at tag 248). 0 (or < railCount) keeps the
    // host-safe behaviour of bounding the walk by the window itself; a caller that owns the
    // table past the window passes the number of records it can read (RailModelRenderer::emitMain).
    int             railAvailable = 0;
    // (2026-10-22) The hard end of readable records from `rail` (the
    // owning vector's size). The full-tier group's endRail orientation
    // read (line ~307) can land at consumed + tierStride == walkLimit —
    // one record past the last readable when the draw window reaches the
    // table's end (the ASAN heap-buffer-overflow at rend_map_0's raw-table
    // call). The original reads its authored table's adjacent slack; the
    // host's exact-size vectors need the clamp. 0 = walkLimit (the legacy
    // behaviour; the endRail read clamps to the last readable record).
    int             railReadable = 0;
};

// viewFinalToMatrix44 — the BASE-SPACE view matrix helper. viewFinal (eye/look)
// is WORLD space (baseVector + base-space); track_render.h applies the result
// to (rail - baseVector) (base-space), so the matrix is built in BASE space.
// Mirrors winSetViewXYZ (camera.h:375-415):
//   Z   = normalize(bLook - bEye)          (bEye/bLook = eye/look - base)
//   R   = Rz(rz) * Ry(ry) * Rx(rx)
//   B   = zVectorToMatrix(Z)
//   M   = B * R
//   up  = -M.column1, forward = M.column2
//   sceVu0CameraMatrix(view, bEye, forward, up)   (raw order: 3rd=forward, 4th=up)
inline ALMatrix44 viewFinalToMatrix44(const float eye[3], const float look[3],
                                      const float rot[3], const float base[3]) {
    const float bEye[3]  = { eye[0]  - base[0],  eye[1]  - base[1],  eye[2]  - base[2] };
    const float bLook[3] = { look[0] - base[0],  look[1] - base[1],  look[2] - base[2] };
    // Z = normalize(bLook - bEye) (y,z,x FMA order + reciprocal multiply).
    const float dx = bLook[0] - bEye[0];
    const float dy = bLook[1] - bEye[1];
    const float dz = bLook[2] - bEye[2];
    float len2 = dy * dy;
    len2 = dgf::vmlaf(dz, dz, len2);
    len2 = dgf::vmlaf(dx, dx, len2);
    const float inv = 1.0f / std::sqrt(len2);
    const ALVector Z{ inv * dx, inv * dy, inv * dz };
    // R = Rz(rz) * Ry(ry) * Rx(rx) (each left-multiplies in place).
    ALMatrix R;
    sceVu0UnitMatrix(R);
    sceVu0RotMatrixX(rot[0], R, R);
    sceVu0RotMatrixY(rot[1], R, R);
    sceVu0RotMatrixZ(rot[2], R, R);
    // B = zVectorToMatrix(Z); M = B * R.
    ALMatrix B;
    zVectorToMatrix(Z, B);
    ALMatrix M;
    sceVu0MulMatrix(M, B, R);
    // up = -M.column1, forward = M.column2.
    const ALVector up{ -M.m[0][1], -M.m[1][1], -M.m[2][1] };
    const ALVector forward{ M.m[0][2], M.m[1][2], M.m[2][2] };
    const ALVector bEyeV{ bEye[0], bEye[1], bEye[2] };
    ALMatrix44 view;
    sceVu0CameraMatrix(view, bEyeV, forward, up);
    return view;
}

// buildTrackRenderState — the TrackRenderState CONSTRUCTION SITE. Maps the
// reimplementation's game state + the active line map onto the rail emitter's
// inputs. Consumes viewFinalToMatrix44 (the base-space world->view matrix).
//
// Sourced now: rail window (rail/railCount), basePos (baseVector), viewType
// (viewTypeNative), viewMatrix (viewFinalToMatrix44 from viewFinal or, when
// viewFinal.set is false as for VT>=3, the special cam), modelTable
// (the line map's RailModelTable entries payload) + modelTableMax (the
// element count, shortCount), baseColor (g_bgBaseColor RAW; emitter ×1/128).
//
// PENDING seams — the original's free globals, NOT yet mirrored in the clean
// room; left null/0 EXPLICITLY (the rail emitter is not wired until the map
// passes land their host bindings): assembleTable (_AssembleRailModelTable
// 0x6f0524), modelMax (_RailModelMax 0x6f0560), winGroup (HwgpMain 0x6f05a4).
inline TrackRenderState buildTrackRenderState(const GameState& s,
                                              const RAIL_TAG* rail, int railCount) {
    TrackRenderState st{};
    st.rail       = rail;
    st.railCount  = railCount;
    st.basePos    = { s.baseVector[0], s.baseVector[1], s.baseVector[2] };
    st.viewType   = s.viewTypeNative;
    // The world->view matrix. viewFinal is set only for the driving views
    // (VT 0/1/2); VT>=3 leaves viewFinal.set=false (game_view.h), so fall
    // back to the special cam. Guard a degenerate eye==look (len2=0 would
    // make the helper emit NaNs) by returning an identity view.
    const float* eye  = s.viewFinal.set ? s.viewFinal.eye  : s.specialCamEye;
    const float* look = s.viewFinal.set ? s.viewFinal.look : s.specialCamLook;
    float rot[3];
    if (s.viewFinal.set) {
        rot[0] = s.viewFinal.rot[0];
        rot[1] = s.viewFinal.rot[1];
        rot[2] = s.viewFinal.rot[2];
    } else {
        rot[0] = s.specialCamRx;
        rot[1] = s.specialCamRy;
        rot[2] = s.specialCamRz;
    }
    const float dx = look[0]-eye[0], dy = look[1]-eye[1], dz = look[2]-eye[2];
    if (dx*dx + dy*dy + dz*dz > 0.0f)
        st.viewMatrix = viewFinalToMatrix44(eye, look, rot, s.baseVector);
    else
        st.viewMatrix = unitMatrix44();  // degenerate pose: identity, no NaN
    // The rail-model table: the line map's int16 entries (the payload byte
    // array). modelTableMax = the ELEMENT count (shortCount); the renderer
    // compares element indices against it (the "bytes" note on the field is
    // stale — the original's _RailModelTableMax bounds the short index).
    if (s.route.binding != nullptr && s.route.binding->lineMap != nullptr) {
        const auto& t = s.route.binding->lineMap->railModelTable;
        st.modelTable    = t.entries.data();
        st.modelTableMax = static_cast<int>(t.shortCount);
    }
    // PENDING seams (null/0 — see the header note above):
    st.assembleTable = nullptr;   // _AssembleRailModelTable (0x6f0524) — PENDING
    st.modelMax      = 0;         // _RailModelMax (0x6f0560) — PENDING
    st.winGroup      = 0;         // HwgpMain (0x6f05a4) — PENDING
    // baseColor: g_bgBaseColor RAW (int->float). The emitter applies ×1/128
    // (0.0078125); the default 128 -> 1.0. Do NOT pre-scale by /255.
    for (int i = 0; i < 4; ++i)
        st.baseColor[i] = static_cast<float>(bgstate::g_bgBaseColor[i]);
    return st;
}

// The int16 at a byte offset (little-endian, unaligned-safe) — the rail-model
// table is indexed by byte offset (which can be odd).
inline int16_t readInt16At(const void* base, size_t byteOff) {
    const uint8_t* p = static_cast<const uint8_t*>(base) + byteOff;
    return static_cast<int16_t>(static_cast<uint16_t>(p[0] | (p[1] << 8)));
}

// The byte-exact port of trRilRendRail (0x205de4). Reads `st`, appends the
// emitted DALModelCommands to the model-draw queue (DALModelAdd).
// (2026-11-05) RailTexFix: optnone on the web — the emscripten wasm build
// miscompiled the inlined placement math in this body (zOffRot.y/z == 0 ⇒
// every rail group half a cell off, kinked seams, sub-rail LOD collapse);
// x64/ARM and a standalone wasm module compile the identical source fine,
// so the defect is the giant inlined body under the emscripten EH/ASYNCIFY
// pipeline. Unoptimized on the web keeps the anchors exact (the demo's
// verified fix); every other target keeps full optimization.
#if defined(__EMSCRIPTEN__)
__attribute__((noinline, optnone))
#endif
inline void trackRendRail(const TrackRenderState& st) {
    const float* thr = kRailTierThreshold[st.viewType > 2 ? 1 : 0];
    // The run walk's read limit (see TrackRenderState::railAvailable): the original has none.
    const int walkLimit = st.railAvailable > st.railCount ? st.railAvailable : st.railCount;
    int consumed = 0;
    for (const RAIL_TAG* rail = st.rail; consumed < st.railCount; ) {
        // ── 1. view-space distance ──
        const ALVector& lb = st.hasLodBase ? st.lodBase : st.basePos;
        ALVector rel{ rail->x - lb.x,
                      rail->y - lb.y,
                      rail->z - lb.z };
        // view.z = row 2 of the 4x4 view matrix applied to `rel` (w=1). The
        // original calls the 4x4 transform (0x199230 -> Transform3_44 0x282124):
        // t = y*m[r][1] (plain product); t = dgf::vmlaf(x, m[r][0], t); t += m[r][3]
        // (plain add, not fused); t = dgf::vmlaf(z, m[r][2], t).
        float vz = rel.y * st.viewMatrix.m[2][1];   // plain vmul seed (0x282124)
        vz = dgf::vmlaf(rel.x, st.viewMatrix.m[2][0], vz);
        vz = vz + st.viewMatrix.m[2][3];
        vz = dgf::vmlaf(rel.z, st.viewMatrix.m[2][2], vz);
        const float d = std::fabs(vz);

        // ── 2. tier selection (d > thr[k], checked high->low) ──
        int tier;
        if      (d > thr[4]) tier = 5;
        else if (d > thr[3]) tier = 4;
        else if (d > thr[2]) tier = 3;
        else if (d > thr[1]) tier = 2;
        else if (d > thr[0]) tier = 1;
        else                 tier = 0;
        const RailTier& T = kRailTier[tier];

        // ── 3. run-walk: merge consecutive same-type rails ──
        const int type = rail->rail_type_flags & 0x3ff;
        int groupSize;
        float segLen;    // the segment Z-length
        float fVar16;    // the run length (partial-tier scale numerator)
        const RAIL_TAG* endRail;
        const bool sameTypeNext =
            (consumed + 1 < walkLimit) &&
            ((rail[1].rail_type_flags & 0x3ff) == (unsigned)type);
        if (sameTypeNext) {
            int runCount = 0;   // same-type rails after rail[0], capped at T.runMax
            const int remaining = walkLimit - consumed;  // readable rails from this one on
            int k = 1;
            while (k < remaining &&
                   (rail[k].rail_type_flags & 0x3ff) == (unsigned)type &&
                   runCount < T.runMax) {
                ++runCount;
                ++k;
            }
            if (runCount >= T.runMax) {
                // The run filled the cap: full tier.
                groupSize = T.tierStride;
                segLen    = T.segLen;
                fVar16    = T.upperBound;
                endRail   = rail + groupSize;
            } else {
                // The run ended early: the group is the run length.
                groupSize = runCount + 1;
                segLen    = (float)groupSize * 0.625f;
                fVar16    = (float)groupSize;
                endRail   = rail + groupSize;
            }
        } else {
            groupSize = 1;
            segLen    = 0.625f;
            fVar16    = 1.0f;
            endRail   = rail + 1;
        }

        // (2026-10-22) The endRail orientation read below dereferences one
        // record past the group; a full-tier group at the draw window's end
        // lands at consumed + tierStride == walkLimit, which can be past
        // the owning buffer's end (the ASAN heap-buffer-overflow at
        // rend_map_0's raw-table call). Only a caller that declares its
        // buffer's TRUE end (railReadable > 0) gets the clamp — railReadable
        // 0 keeps the original's read-past-the-window behaviour (the caller
        // owns the slack, e.g. the test fixtures' +1 records). When the
        // clamp's reference degenerates onto the group's own start (a lone
        // group at the buffer's very end), skip the group: the original
        // reads its authored table's adjacent slack there, which an
        // exact-size host buffer cannot offer.
        if (st.railReadable > 0) {
            const int endIdx = consumed + groupSize;
            if (endIdx >= st.railReadable) {
                endRail = st.rail + (st.railReadable - 1);
                if (endRail == rail) {
                    consumed += groupSize;
                    rail += groupSize;
                    continue;
                }
            }
        }
        // ── 4. orientation + position ──
        // orientation vector: from endRail to rail[0] (+0.005 on Y)
        ALVector orient{ rail->x - endRail->x,
                         (rail->y + 0.005f) - endRail->y,
                         rail->z - endRail->z };
        ALMatrix rot;
        zVectorToMatrix(orient, rot);   // ZVectorToMatrix (0x1999b0 + 0x199a64)
        // the segment Z-offset, rotated by the orientation, added to (endRail - base)
        ALVector zOff{ 0.0f, 0.0f, segLen };
        ALVector zOffRot;
        sceVu0ApplyMatrix(zOffRot, rot, zOff);   // sceVu0ApplyMatrix (0x1991e8)
        ALVector pos{ (endRail->x - st.basePos.x) + zOffRot.x,
                      (endRail->y - st.basePos.y) + zOffRot.y,
                      (endRail->z - st.basePos.z) + zOffRot.z };

        // ── 5. model lookup ──
        const int bit12  = (rail->rail_type_flags >> 12) & 1;
        const int iVar8  = type * 4 + bit12;
        const int iVar4  = tier + iVar8 * 4;
        int modelIdx = -1;
        const bool fullTier = (groupSize == T.tierStride);
        if (iVar4 < st.modelTableMax) {
            const size_t off = (tier < 4) ? (size_t)(2 * iVar4) : (size_t)(iVar8 * 8 + 6);
            modelIdx = readInt16At(st.modelTable, off);
        }
        if (modelIdx < 0 || modelIdx >= st.modelMax) {
            consumed += groupSize;
            rail += groupSize;
            continue;
        }

        // ── 6. scale + emit (byte-exact: Z-column pre-scale + Decompose/
        // IsEquals/Assign per the original's four LOD cases) ──
        DALModelCommand cmd{};
        cmd.winGroupPtr = st.winGroup;
        cmd.modelDataPtr = st.assembleTable ? st.assembleTable[modelIdx] : 0;
        cmd.posX = pos.x; cmd.posY = pos.y; cmd.posZ = pos.z;
        ALQuat q;
        ALVector scale;
        ALMatrix rotOut;
        if (tier < 4 && fullTier) {
            // Near-full: direct Assign, no Decompose. scale=(1,1,1), flag50=0.
            quatAssign(q, rot);
            scale.x = 1.0f; scale.y = 1.0f; scale.z = 1.0f;
            cmd.flag50 = 0;
        } else {
            if (tier < 4) {
                // Near-partial: one vdiv, then lane vmul by fraction.
                const float fraction = fVar16 / T.upperBound;
                rot.m[0][2] *= fraction;
                rot.m[1][2] *= fraction;
                rot.m[2][2] *= fraction;
            } else if (fullTier) {
                // Far-full: double each Z lane (vadd d,d), then ×(tier-3).
                rot.m[0][2] = rot.m[0][2] + rot.m[0][2];
                rot.m[1][2] = rot.m[1][2] + rot.m[1][2];
                rot.m[2][2] = rot.m[2][2] + rot.m[2][2];
                rot.m[0][2] *= (float)(tier - 3);
                rot.m[1][2] *= (float)(tier - 3);
                rot.m[2][2] *= (float)(tier - 3);
            } else {
                // Far-partial: double each Z lane (vadd d,d), then ×fraction, then ×(tier-3).
                const float fraction = fVar16 / T.upperBound;
                rot.m[0][2] = rot.m[0][2] + rot.m[0][2];
                rot.m[1][2] = rot.m[1][2] + rot.m[1][2];
                rot.m[2][2] = rot.m[2][2] + rot.m[2][2];
                rot.m[0][2] *= fraction;
                rot.m[1][2] *= fraction;
                rot.m[2][2] *= fraction;
                rot.m[0][2] *= (float)(tier - 3);
                rot.m[1][2] *= (float)(tier - 3);
                rot.m[2][2] *= (float)(tier - 3);
            }
            matrixDecompose(scale, rotOut, rot);
            const bool eq = vectorIsEquals(scale, ALVector{1.0f, 1.0f, 1.0f}, 0.0001f);
            quatAssign(q, rotOut);
            cmd.flag50 = eq ? 0 : 1;
        }
        cmd.quatX = q.x; cmd.quatY = q.y; cmd.quatZ = q.z; cmd.quatW = q.w;
        cmd.scaleX = scale.x; cmd.scaleY = scale.y; cmd.scaleZ = scale.z;
        cmd.flag48 = 0; cmd.flag4C = 0;
        cmd.flag51 = 1; cmd.flag52 = 0;
        cmd.colorR = st.baseColor[0] * 0.0078125f;
        cmd.colorG = st.baseColor[1] * 0.0078125f;
        cmd.colorB = st.baseColor[2] * 0.0078125f;
        cmd.colorA = st.baseColor[3] * 0.0078125f;
        DALModelAdd(cmd);

        consumed += groupSize;
        rail += groupSize;
    }
}


// ─────────────────────────────────────────────────────────────────────────
// The sub-rail emitter — trRilRendRailSub (0x2063dc), byte-exact.
//
// The sight-run rail path (trRilRendSight's bit14-clear branch draws the
// sight span's rail cells with this). It walks the RAIL_TAG chain from the
// span start for `railCount` tags, and per segment:
//   1. view = viewMatrix44 * (railPos - basePos)  (0x199230 / 0x282124
//      Transform3_44 FMA order); d = ALVectorImp::Length(|view|).
//   2. LOD cascade (0x206476): d vs the threshold table (same table as the
//      track — 0x430760, 24-byte stride per view-type set); then per-axis
//      refinement: |view.x| and |view.y| each add (thr[0..2] < axis) to the
//      LOD; LOD > 5 clamps to 5 (run 32); then the curvature gate:
//      lod > 4 -> run = 1<<lod; else (iter == 0 || remaining <= 31) ->
//      --lod; else the bend test (0x206a18) decrements lod when the
//      view-space turn between rail[-1]/rail[0]/rail[1] exceeds 0xb6/32768
//      of the circle. NOTE: the gate is `subs r4,lod,1; cmp r4,#3; bhi`
//      (unsigned), so lod 0 never decrements (run 1, lod stays 0); only
//      lod 1..4 do (there is no lod -1).
//   3. clampedRun = min(run, railCount - consumed) (0x2064e2).
//   4. cull (0x206508), skipped when the AGe debug registry "NoClip" value
//      is nonzero: view.z > _SubRailDispLimit or view.z < -7.0 -> advance by
//      clampedRun and continue (no model, no end-tag check).
//   5. run-merge (0x20652e): consecutive same-type tags (low 10 bits),
//      bounded by clampedRun.
//   6. orient = rail[0] - endTag (+0.005 on y); ZVectorToMatrix; the
//      segment Z-offset (len * 0.625) rotated by it, added to (endTag -
//      basePos) -> the model origin.
//   7. model lookup (0x20663c): block = bit12 + type*4 (0x20664c). The
//      bounds check always compares the NEAR element offset (lod + 4*block)
//      against _RailModelTableMax; the read then is: near (lod < 4)
//      int16 @ 2*(lod + 4*block) [lsl #1]; far (lod >= 4) int16 @ (8*block + 6)
//      — both far paths share that slot (0x206916 / 0x2067fc, lsl #3).
//      Valid when 0 <= idx < modelMax.
//   8. scale factor (the pre-scaled-Z-column + Decompose, shortcut as in
//      trackRendRail): near-full 1 (the original leaves the field stale);
//      far-full 2*(lod-3); near-partial len/run; far-partial
//      2*(lod-3)*(len/run). flag50 = |factor-1| > 0.0001.
//   9. tail (0x206696): endTag bit 15 ends the walk; advance by len;
//      count <= consumed or iter == count ends; next tag bit 15 ends.

// The inputs trRilRendRailSub reads (the original's process globals,
// bundled so the reimplementation's game state can drive it).
struct SubRailRenderState {
    const RAIL_TAG* rail;          // param_1: the RAIL_TAG chain
    int             railCount;     // param_2: the tag count
    ALVector        basePos;       // BaseVector (0x6e6ca0+0xc)
    ALVector        lodBase{ 0.0f, 0.0f, 0.0f };   // the LOD reference point (see TrackRenderState::lodBase); the instance positions stay relative to basePos
    bool            hasLodBase = false;
    int             viewType;      // _ViewType (0x6d55dc)
    ALMatrix44      viewMatrix;    // *( *(0x6e6ca0+0x1c) + 0x14 ) + 0x30
    const void*     modelTable;    // *(0x6e6ca0) — the rail-model byte table
    int             modelTableMax; // _RailModelTableMax (0x6f054c)
    const uint32_t* assembleTable; // _AssembleRailModelTable (0x6f0524)
    int             modelMax;      // _RailModelMax (0x6f0560)
    float           baseColor[4];  // _BaseColor (0x6c839c) — RGBA
    uint32_t        winGroup;      // *( *( *( *(0x6f05a4)+8) +0 ) +0x334 )
    float           subRailDispLimit; // _SubRailDispLimit (0x6e6ca0+0x3c)
    int             noClip;        // the AGe debug-registry "NoClip" value
};

// The curvature angle scale — the literal 0x4622f983 in the function pool
// (float32 of 32768/π).
inline constexpr float kSubRailAngleScale = 10430.3779296875f;

// The byte-exact port of trRilRendRailSub (0x2063dc). Appends the emitted
// DALModelCommands to the model-draw queue (DALModelAdd). `param3` is the
// original's third argument (trRilRendSight passes 0 on the rail path) —
// unused by the original.
inline bool gSubRailTrace = false;   // diagnostics: DGF_RAILSEL_INST window
// (2026-11-05) RailTexFix: optnone on the web for the same emscripten-wasm
// codegen defect as trackRendRail (the sub walk's LOD cascade collapsed to
// lod 0 from the same corrupted locals — sub instances ~10x the desktop's).
#if defined(__EMSCRIPTEN__)
__attribute__((noinline, optnone))
#endif
inline void subRailRendRail(const SubRailRenderState& st, int param3) {
    (void)param3;
    if (st.railCount < 1) return;
    if (st.rail[0].rail_type_flags & 0x4000) return;  // entry guard (bit 14)
    // The walk ends at a record whose flag bit 14 (0x4000) is set: `ldrh r2, [r4, #0xe]; lsls r2, r2, #0x11; bmi` at 0x206696 (the end tag of the run),
    // `ldrh r3, [r5, #0xe]; lsls r1, r3, #0x11; bpl` at 0x2066b0 (the next run's first record); Ghidra `rail_type_flags << 0x11 < 0` and Binary Ninja agree.
    // (Until 2026-11-11 the port tested bit 15 (0x8000), the main walk's terminator: a sub-rail span then ran past its bit-14 ends and stopped at bit-15
    // records the original does not look at. DGF_SUBRAIL_TAIL15=1 restores that.)
    static const uint16_t subTailMask = [] {
        const char* e = std::getenv("DGF_SUBRAIL_TAIL15");
        return static_cast<uint16_t>((e && e[0] == '1') ? 0x8000 : 0x4000);
    }();
    const float* thr = kRailTierThreshold[st.viewType > 2 ? 1 : 0];
    int consumed = 0;  // rail tags consumed so far
    int iter = 0;      // segments completed so far
    while (true) {
        const RAIL_TAG* rail = st.rail + consumed;

        // ── 1. view-space position (0x20642a) ──
        const ALVector& lb = st.hasLodBase ? st.lodBase : st.basePos;
        const ALVector rel{ rail->x - lb.x,
                            rail->y - lb.y,
                            rail->z - lb.z };
        ALVector view;
        sceVu0ApplyMatrix44(view, st.viewMatrix, rel);
        // d = ALVectorImp::Length(vabs(view)) (0x199a90 + 0x281e3c); the
        // squares make the vabs a no-op.
        const float d = vectorLength(view);

        // ── 2. LOD cascade (0x206476) ──
        int lod;
        unsigned run;  // the ARM `lsl r11, #1, r6` masks the shift to 5 bits
        if (d > thr[4]) {
            lod = 5; run = 32;  // 0x2064dc
        } else {
            lod = (d > thr[1]) ? 2 : ((d > thr[0]) ? 1 : 0);
            if (d > thr[2]) lod = 3;
            if (d > thr[3]) lod = 4;
            // per-axis refinement (0x2066c6)
            const float ax = std::fabs(view.x);
            const float ay = std::fabs(view.y);
            bool lod5 = false;
            lod += (thr[0] < ax) + (thr[1] < ax) + (thr[2] < ax);
            if (lod > 5) { lod = 5; lod5 = true; }
            if (!lod5) {
                lod += (thr[0] < ay) + (thr[1] < ay) + (thr[2] < ay);
                if (lod > 5) { lod = 5; lod5 = true; }
            }
            if (lod5) {
                run = 32;
            } else {
                // curvature gate (0x206722)
                const int remaining = st.railCount - consumed;
                // 0x206722: r4 = lod - 1; `cmp r4,#3; bhi 0x206738` is an UNSIGNED compare, so
                // lod 0 (r4 = 0xFFFFFFFF) and lod >= 5 skip the decrement and the bend test
                // (Ghidra + Binary Ninja agree): run = 1 << lod with lod unchanged. Only lod 1..4
                // decrement. (The earlier port decremented lod 0 to -1, which made the whole chain
                // tail one invalid-model run and dropped every sub-rail span whose start record is
                // within the lod-0 distance, a pop of switch/crossover rails near the cab.)
                if (lod > 4 || lod < 1) {
                    run = 1u << (lod & 31);
                } else if (iter == 0) {
                    --lod;
                    run = 1u << (lod & 31);
                } else if (remaining <= 31) {
                    --lod;
                    run = 1u << (lod & 31);
                } else {
                    // the bend test (0x206a18): rail[-1] / rail[0] / rail[1]
                    const ALVector relNext{ rail[1].x - lb.x,
                                            rail[1].y - lb.y,
                                            rail[1].z - lb.z };
                    ALVector viewNext;
                    sceVu0ApplyMatrix44(viewNext, st.viewMatrix, relNext);
                    const ALVector relPrev{ rail[-1].x - lb.x,
                                            rail[-1].y - lb.y,
                                            rail[-1].z - lb.z };
                    ALVector viewPrev;
                    sceVu0ApplyMatrix44(viewPrev, st.viewMatrix, relPrev);
                    // round-half-away-from-zero to int16 (the ±0.5 then the
                    // truncating vcvt.s32.f32 + uxth).
                    float a1 = std::atan2f(viewPrev.z - view.z,
                                           viewPrev.x - view.x) * kSubRailAngleScale;
                    a1 = (a1 < 0.0f) ? a1 - 0.5f : a1 + 0.5f;
                    const int u1 = static_cast<uint16_t>(static_cast<int32_t>(a1));
                    float a2 = std::atan2f(view.z - viewNext.z,
                                           view.x - viewNext.x) * kSubRailAngleScale;
                    a2 = (a2 < 0.0f) ? a2 - 0.5f : a2 + 0.5f;
                    const int u2 = static_cast<uint16_t>(static_cast<int32_t>(a2));
                    int bend = u2 - u1;
                    if (bend < 0) bend = -bend;
                    if (bend > 0xb6) --lod;
                    run = 1u << (lod & 31);
                }
            }
        }

        // ── 3. clamped run (0x2064e2) ──
        // Note the `run` shift above: the original's lsl masks the shift
        // amount to 5 bits, so a decremented lod of -1 gives 2^31 and the
        // clamp below takes the whole chain tail (0x20673c + 0x2064ea).
        const unsigned remainingU = static_cast<unsigned>(st.railCount - consumed);
        const int clampedRun = (run < remainingU) ? static_cast<int>(run)
                                                  : static_cast<int>(remainingU);

        // ── 4. cull (0x206508) ──
        if (gSubRailTrace)
            std::fprintf(stderr, "[subseg] cons=%d/%d iter=%d z=%.1f d=%.1f lod=%d run=%u crun=%d%s\n", consumed, st.railCount, iter, (double)view.z, (double)d, lod, run, clampedRun, (view.z > st.subRailDispLimit || view.z < -7.0f) ? " CULL" : "");
        if (st.noClip == 0 &&
            (view.z > st.subRailDispLimit || view.z < -7.0f)) {
            consumed += clampedRun;
            if (st.railCount <= consumed) return;
            ++iter;
            if (iter == st.railCount) return;
            if (st.rail[consumed].rail_type_flags & subTailMask) return;
            continue;
        }

        // ── 5. run-merge (0x20652e) ──
        int len;
        const RAIL_TAG* endTag;
        if (clampedRun <= 1) {
            len = clampedRun;
            endTag = rail + clampedRun;
        } else {
            const int type0 = rail->rail_type_flags & 0x3ff;
            const int type1 = rail[1].rail_type_flags & 0x3ff;
            if (type1 != type0) {
                len = 1;
                endTag = rail + 1;
            } else {
                int k = 0;
                const RAIL_TAG* p = rail + 1;
                bool capped = false;
                while (true) {
                    if (k > 0 && ((p->rail_type_flags & 0x3ff) != type1)) break;
                    ++k;
                    ++p;
                    if (k == clampedRun - 1) { capped = true; break; }
                }
                if (capped) { len = clampedRun; endTag = rail + clampedRun; }
                else        { len = k + 1;      endTag = p; }
            }
        }
        const float segLen = (float)len * 0.625f;

        // ── 6. orientation + position (0x20657a) ──
        const ALVector orient{ rail->x - endTag->x,
                               (rail->y + 0.005f) - endTag->y,
                               rail->z - endTag->z };
        ALMatrix rot;
        zVectorToMatrix(orient, rot);
        ALVector zOffRot;
        sceVu0ApplyMatrix(zOffRot, rot, ALVector{ 0.0f, 0.0f, segLen });
        const ALVector pos{ (endTag->x - st.basePos.x) + zOffRot.x,
                            (endTag->y - st.basePos.y) + zOffRot.y,
                            (endTag->z - st.basePos.z) + zOffRot.z };

        // ── 7. model lookup (0x20663c) ──
        const int type  = rail->rail_type_flags & 0x3ff;
        const int bit12 = (rail->rail_type_flags >> 12) & 1;
        const int block = bit12 + type * 4;
        const bool full = (clampedRun == len);
        int modelIdx = -1;
        // The bounds check always uses the NEAR element offset (lod + 4*block):
        // both the partial path (0x206664) and the full path (0x20676e)
        // compare it against _RailModelTableMax before branching near/far.
        const int nearOff = lod + block * 4;   // 0x206658: element index (lod + 4*block), bounds-checked
        if (nearOff < st.modelTableMax) {
            // near (lod < 4): int16 @ 2*(lod + 4*block) [lsl #1];
            // far (lod >= 4, full or partial): int16 @ (8*block + 6)
            // (0x206916 / 0x2067fc) — both far paths share the same slot.
            const size_t off = (lod < 4) ? (size_t)(2 * nearOff)
                              : (size_t)(block * 8 + 6);
            modelIdx = readInt16At(st.modelTable, off);
        }
        const bool valid = (modelIdx >= 0 && modelIdx < st.modelMax);
        if (gSubRailTrace)
            std::fprintf(stderr, "[subseg]   len=%d type=%d lod=%d full=%d model=%d valid=%d\n", len, type, lod, (int)full, modelIdx, (int)valid);

        // ── 8. emit (or skip) — byte-exact: Z-column pre-scale + Decompose/
        // IsEquals/Assign per the original's four LOD cases ──
        if (valid) {
            DALModelCommand cmd{};
            cmd.winGroupPtr = st.winGroup;
            cmd.modelDataPtr = st.assembleTable ? st.assembleTable[modelIdx] : 0;
            cmd.posX = pos.x; cmd.posY = pos.y; cmd.posZ = pos.z;
            ALQuat q;
            ALVector scale;
            ALMatrix rotOut;
            if (lod < 4 && full) {
                // Near-full: direct Assign, no Decompose. scale=(1,1,1), flag50=0.
                quatAssign(q, rot);
                scale.x = 1.0f; scale.y = 1.0f; scale.z = 1.0f;
                cmd.flag50 = 0;
            } else {
                if (lod < 4) {
                    // Near-partial: one vdiv, then lane vmul by fraction.
                    const float fraction = (float)len / (float)run;
                    rot.m[0][2] *= fraction;
                    rot.m[1][2] *= fraction;
                    rot.m[2][2] *= fraction;
                } else if (full) {
                    // Far-full: twoDelta = (lod-3)+(lod-3) (vadd), then ONE lane vmul by twoDelta.
                    const float lodDelta = (float)(lod - 3);
                    const float twoDelta = lodDelta + lodDelta;
                    rot.m[0][2] *= twoDelta;
                    rot.m[1][2] *= twoDelta;
                    rot.m[2][2] *= twoDelta;
                } else {
                    // Far-partial: twoDelta = (lod-3)+(lod-3) (vadd), then ONE lane vmul by twoDelta*fraction.
                    const float fraction = (float)len / (float)run;
                    const float lodDelta = (float)(lod - 3);
                    const float twoDelta = lodDelta + lodDelta;
                    const float combined = twoDelta * fraction;
                    rot.m[0][2] *= combined;
                    rot.m[1][2] *= combined;
                    rot.m[2][2] *= combined;
                }
                matrixDecompose(scale, rotOut, rot);
                const bool eq = vectorIsEquals(scale, ALVector{1.0f, 1.0f, 1.0f}, 0.0001f);
                quatAssign(q, rotOut);
                cmd.flag50 = eq ? 0 : 1;
            }
            cmd.quatX = q.x; cmd.quatY = q.y; cmd.quatZ = q.z; cmd.quatW = q.w;
            cmd.scaleX = scale.x; cmd.scaleY = scale.y; cmd.scaleZ = scale.z;
            cmd.flag48 = 0; cmd.flag4C = 0;
            cmd.flag51 = 1; cmd.flag52 = 0;
            cmd.colorR = st.baseColor[0] * 0.0078125f;
            cmd.colorG = st.baseColor[1] * 0.0078125f;
            cmd.colorB = st.baseColor[2] * 0.0078125f;
            cmd.colorA = st.baseColor[3] * 0.0078125f;
            DALModelAdd(cmd);
        }

        // ── 9. tail (0x206696) ──
        if (endTag->rail_type_flags & subTailMask) return;
        consumed += len;
        if (st.railCount <= consumed) return;
        ++iter;
        if (iter == st.railCount) return;
        if (st.rail[consumed].rail_type_flags & subTailMask) return;
    }
}

// ── The trRil* rail-family MODEL leaves (0x2074e8 / 0x207514 / 0x207584 /
//    0x2075dc) ───────────────────────────────────────────────────────────────
// These are the GLOBAL-BINDING layer for the rail-scene model draws. Each
// binds the original's process globals (HwgpMain, _RailModelDatHead,
// _OkiModelDatHead, _SectionTextureDatHead, and — for the textured path —
// _SystemTime / _SysCount) and funnels into the tdb_render.h PdbRend* family.
// The reimplementation's draw-side consumer passes those in explicitly.

// trRilRendRailModel (0x2074e8): the rail-model leaf.
//   PdbRendModel0_R(HwgpMain, m, modelIdx, _RailModelDatHead, 0)
// The 5th arg (0) of the original PdbRendModel0_R is unused; the original's
// own 3rd param (param_3) is likewise unused and is dropped here.
inline void trRilRendRailModel(const WinGroup& winGroup, const ALMatrix& matrix,
                               int modelIdx, const void* railModelDatHead) {
    pdbRendModel0_R(winGroup, matrix, modelIdx, railModelDatHead);
}

// trRilRendWallModel (0x207514): the wall-model leaf.
//   if (flag != 0x80) PdbRendModelA(HwgpMain, m, idx, _OkiModelDatHead, _SectionTextureDatHead, 0);
//   else              PdbRendModel (HwgpMain, m, idx, _OkiModelDatHead, _SectionTextureDatHead, 0);
// flag==0x80 selects the 3-sub-window base/Sis path; any other flag selects
// the single-window A path. The downstream sisFlag is 0 in both (the Sis vs
// base sub-window choice is made inside the no-texture branch by sisFlag=0
// -> base; the textured path is always base-windowed via the A/model split).
inline void trRilRendWallModel(const WinGroup& winGroup, const ALMatrix& matrix,
                               int modelIdx, int flag,
                               const void* okiModelDatHead,
                               const void* sectionTextureDatHead,
                               int systemTime, int sysCount) {
    if (flag != 0x80)
        pdbRendModelA(winGroup, matrix, modelIdx, okiModelDatHead,
                      sectionTextureDatHead, 0, systemTime, sysCount);
    else
        pdbRendModel(winGroup, matrix, modelIdx, okiModelDatHead,
                     sectionTextureDatHead, 0, systemTime, sysCount);
}

// trRilRendWallModel2 (0x207584): the wall-model leaf with a DIRECT model tag
// (modelTag = the resolved model's DAT pass-table header, NOT a table index).
//   if (flag != 0x80) PdbRendA(HwgpMain, m, modelTag, _SectionTextureDatHead, 0);
//   else              PdbRend (HwgpMain, m, modelTag, _SectionTextureDatHead, 0);
inline void trRilRendWallModel2(const WinGroup& winGroup, const ALMatrix& matrix,
                                const void* modelTag, int flag,
                                const void* sectionTextureDatHead,
                                int systemTime, int sysCount) {
    if (flag != 0x80)
        pdbRendA(winGroup, matrix, modelTag, sectionTextureDatHead,
                 0, systemTime, sysCount);
    else
        pdbRend(winGroup, matrix, modelTag, sectionTextureDatHead,
                0, systemTime, sysCount);
}

// trRilRendOkiModel (0x2075dc): the oki-model leaf — byte-identical body to
// trRilRendWallModel in the original (same HwgpMain/_OkiModelDatHead/
// _SectionTextureDatHead binding and the same flag!=0x80 A/model split).
inline void trRilRendOkiModel(const WinGroup& winGroup, const ALMatrix& matrix,
                              int modelIdx, int flag,
                              const void* okiModelDatHead,
                              const void* sectionTextureDatHead,
                              int systemTime, int sysCount) {
    if (flag != 0x80)
        pdbRendModelA(winGroup, matrix, modelIdx, okiModelDatHead,
                      sectionTextureDatHead, 0, systemTime, sysCount);
    else
        pdbRendModel(winGroup, matrix, modelIdx, okiModelDatHead,
                     sectionTextureDatHead, 0, systemTime, sysCount);
}
}  // namespace gfx
}  // namespace dgf
