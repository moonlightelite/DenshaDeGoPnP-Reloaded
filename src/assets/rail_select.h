// rail_select.h - WHICH rail records the original draws in a frame (selection
// only: no GL, no emitter). The emitters (trackRendRail 0x205de4, subRailRendRail
// 0x2063dc) are the byte-exact ports in graphics/track_render.h; this header is
// the input side that RendMap (0x209784) / rend_map_0 (0x20948c) / rend_map_1
// (0x209338) compute from the active area pack and the train position.
//
// What the original draws (decompiled in Ghidra AND BinaryNinja, 2026-10-17):
//   RendMap
//     cursor   = _MainRailTagID (or _ViewRailTagID when ViewType > 2) - RailStart:
//                the pack-local RailTable slot NEAREST the train, refreshed every
//                frame by GameViewProc (RiGetRoutePosAnsMainIDBroad 0x208814: the
//                3-D nearest slot among [prev-0x32, prev+0x32], coarse step 8 then
//                +-8). If _MainRailTagID < RailStart nothing is drawn.
//     limits   = _RailDispLimit = _SubRailDispLimit = 300 * _RendPow, _WallDispLimit
//                = 135 * _RendPow, _OkiDispLimit = 500 * _RendPow, _RendPow = 0.75
//                (set in both dispatch branches, constants).
//     pass     = rend_map_0 when RunDir >= 1 and ViewType <= 2 (the cab), else
//                rend_map_1 (ViewType <= 2). (ViewType > 2 also looks at
//                GameCheckInnerDir; the cab never does.)
//   rend_map_0: trRilRendRail(RailTable[max(cursor - (ViewType>2 ? 10 : 0), 0)],
//                 min((int)(_RailDispLimit*0.8), RailTableMax - start)),
//               sight run = SightPtrTable [ (cursor >> 4) - 3 ] (clamped >= 0)
//   rend_map_1: trRilRendRail(RailTable[max(cursor - 180 + 6, 0)], 180)  (no table
//                 clamp), sight run = SightPtrTable2[ (cursor >> 4) + 2 ]
//   trRilRendSight(run): per SIGHT_TAG entry {RAIL_TAG* (= RailTable base + 16 *
//     railTagOffsetUnits), count, flags}: bit 14 clear -> trRilRendRailSub (the
//     sub-rails: every OTHER track in view - parallel tracks, the switch lane,
//     sidings, branch routes - all of them live in the SubRailTable zone of the
//     combined RailTable+SubRailTable stream; the main axis is the RailTable
//     window), bit 14 set -> trRilRendWall2; bit 15 ends the run.
//   trRilRendRailSub draws a run iff  -7.0 <= viewZ <= _SubRailDispLimit  (viewZ =
//     view-space depth of the run-start record; skipped by the "NoClip" debug
//     registry flag, which is off). trRilRendRail has no depth cull, only the
//     record window above.
//
// The window sizes below are the ones the per-frame values reduce to; the same
// math is ported (and traced) in graphics/rend_map.h.
#pragma once

#include "map_data.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace dgf {

// ── RendMap display limits (0x209784) ──────────────────────────────────────
inline constexpr float kRendPow = 0.75f;                       // _RendPow
inline constexpr float kRailDispLimit = 300.0f * kRendPow;     // _RailDispLimit    225 m
inline constexpr float kSubRailDispLimit = 300.0f * kRendPow;  // _SubRailDispLimit 225 m
inline constexpr float kWallDispLimit = 135.0f * kRendPow;     // _WallDispLimit    101.25 m
inline constexpr float kOkiDispLimit = 500.0f * kRendPow;      // _OkiDispLimit     375 m
// (int)(_RailDispLimit * 0.8): the record window (1.25 m per record -> 225 m).
inline constexpr int kRailWindowRecords = 180;
// trRilRendRailSub's near bound: a run starting more than 7 m behind the view
// origin is skipped.
inline constexpr float kSubRailNearZ = -7.0f;

// ── the rail cursor (_MainRailTagID - RailStart) ───────────────────────────
// The pack-local RailTable slot nearest `pos` (3-D distance, first minimum on
// ties). The original searches a +-0x32 window around last frame's cursor
// (RiGetRoutePosAnsMainIDBroad, coarse step 8 then +-8); a global scan returns
// the same slot whenever the train moves continuously and the main axis does
// not pass back within 50 records of itself (true in every shipped pack
// window), and needs no state. Returns -1 for an empty table.
inline int railCursorNearest(const AreaPackData& ap, const float pos[3]) {
    const auto& rt = ap.railTable.entries;
    int best = -1;
    float bestD2 = 3.4e38f;
    for (int i = 0, n = static_cast<int>(rt.size()); i < n; ++i) {
        const float dx = rt[static_cast<size_t>(i)].x - pos[0];
        const float dy = rt[static_cast<size_t>(i)].y - pos[1];
        const float dz = rt[static_cast<size_t>(i)].z - pos[2];
        const float d2 = dx * dx + dy * dy + dz * dz;
        if (d2 < bestD2) { bestD2 = d2; best = i; }
    }
    return best;
}

// ── the main rail window (trRilRendRail's record range) ────────────────────
struct RailWindow {
    int start = 0;   // first RailTable record
    int count = 0;   // number of records handed to trRilRendRail
};

// rend_map_0 (pass0) / rend_map_1 windows. `railTableMax` = RailTableMax.
inline RailWindow mainRailWindow(int cursor, int railTableMax, bool pass0,
                                 int viewType = 0) {
    RailWindow w;
    if (pass0) {
        w.start = viewType > 2 ? cursor - 10 : cursor;   // 0x209492: ViewType > 2 -> -10
        if (w.start < 0) w.start = 0;                    // uVar1 & ~(uVar1 >> 31)
        w.count = kRailWindowRecords;
        if (railTableMax <= w.count + w.start) w.count = railTableMax - w.start;
    } else {
        w.start = cursor - kRailWindowRecords + 6;       // rend_map_1: back 180, +6
        if (w.start < 0) w.start = 0;
        w.count = kRailWindowRecords;                    // not clamped to the table
    }
    return w;
}

// ── the sight run (trRilRendSight's input) ─────────────────────────────────
// SightPtrTable slot for a cursor: rend_map_0 (cursor >> 4) - 3, rend_map_1
// ((cursor + 15 if negative) >> 4) + 2; both clamped to >= 0.
inline int sightSlotForCursor(int cursor, bool pass0) {
    int64_t slot;
    if (pass0) {
        slot = (static_cast<int64_t>(cursor < 0 ? 0 : cursor) >> 4) - 3;
    } else {
        slot = ((static_cast<int64_t>(cursor) + (cursor < 0 ? 15 : 0)) >> 4) + 2;
    }
    if (slot < 0) slot = 0;
    return static_cast<int>(slot);
}

// ── viewZ for the sub-rail depth cull ───────────────────────────────────────
// View-space depth (z along the view direction) of a world point for a camera at
// `eye` looking at `center` (the original applies the view matrix to
// rail - BaseVector; BaseVector is the view origin, so this is the same depth).
inline float railViewDepth(const float eye[3], const float center[3],
                           const float p[3]) {
    float f[3] = { center[0] - eye[0], center[1] - eye[1], center[2] - eye[2] };
    const float len = std::sqrt(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    if (len < 1e-6f) return 0.0f;
    return ((p[0] - eye[0]) * f[0] + (p[1] - eye[1]) * f[1] +
            (p[2] - eye[2]) * f[2]) / len;
}

// trRilRendRailSub's cull (0x206508): draw iff -7 <= viewZ <= _SubRailDispLimit.
inline bool subRailRunVisible(float viewZ,
                              float subRailDispLimit = kSubRailDispLimit) {
    return viewZ <= subRailDispLimit && viewZ >= kSubRailNearZ;
}

// ── one frame's selection ──────────────────────────────────────────────────
struct RailSelection {
    int cursor = -1;       // pack-local RailTable slot nearest the train
    bool pass0 = true;     // rend_map_0 (else rend_map_1)
    RailWindow window;     // trRilRendRail's record window
    int sightSlot = -1;    // SightPtrTable(2) slot
    std::vector<SightWallSpan> subRails;  // the run's bit-14-clear spans, in run order
};

// The RendMap dispatch predicate (0x209784): rend_map_0 iff
//   RunDir < 1 ? (ViewType > 2 && innerDir) : (ViewType <= 2 || !innerDir)
// (innerDir = GameCheckInnerDir(view direction); only ViewType > 2 reads it, so
// the cab views reduce to RunDir >= 1).
inline bool rendMapUsesPass0(float runDir, int viewType, bool innerDir = false) {
    return runDir < 1.0f ? (viewType > 2 && innerDir)
                         : (viewType <= 2 || !innerDir);
}

// GameCheckInnerDir (0x1dcec4): see render/rend_map_pick.h (gameCheckInnerDirFwd) -
// dot(normalize(RailTable[c + RunDir] - RailTable[c]) on the ground, the camera's
// forward direction on the ground) <= 0, one decision per frame for every window
// (rails, oki, sight run). It lives next to the camera code because its input is the
// window view's forward vector (viewPtr+0x10, WinSetView 0x196644).

inline RailSelection selectRailRender(const AreaPackData& ap, const float pos[3],
                                      float runDir, int viewType = 0,
                                      bool innerDir = false) {
    RailSelection s;
    s.cursor = railCursorNearest(ap, pos);
    if (s.cursor < 0) return s;
    s.pass0 = rendMapUsesPass0(runDir, viewType, innerDir);
    s.window = mainRailWindow(s.cursor,
                              static_cast<int>(ap.railTable.entries.size()),
                              s.pass0, viewType);
    s.sightSlot = sightSlotForCursor(s.cursor, s.pass0);
    // collectSubRailSpansForRail: reversePass == rend_map_0.
    s.subRails = collectSubRailSpansForRail(ap, s.cursor, s.pass0);
    return s;
}

// Views above 2 (native ViewType 3, 4, 5, 6, 8): the original's rule (_ViewRailTagID and the -10 of rend_map_0) is
// not in this port. Master draws its rail field for every view type as the forward walk from the nearest record
// while the records lie within 305 m (gl_renderer.h, "the real rail field": reach 305 m, guard 600). This window is
// that walk, so the chain keeps master's main selection for those views. The sub-rail spans are already master's
// selectRailRender(..., 0) in both.
inline constexpr float kMasterRailReachM = 305.0f;
inline constexpr int kMasterRailWalkGuard = 600;
inline RailWindow masterForwardWindow(const AreaPackData& ap, const float pos[3], int cursor) {
    RailWindow w;
    const auto& rt = ap.railTable.entries;
    const int n = static_cast<int>(rt.size());
    if (cursor < 0 || cursor >= n) return w;
    w.start = cursor;
    for (int i = cursor, guard = 0; i < n && guard < kMasterRailWalkGuard; ++i, ++guard) {
        const auto& r = rt[static_cast<size_t>(i)];
        const float dx = r.x - pos[0];
        const float dy = r.y - pos[1];
        const float dz = r.z - pos[2];
        if (std::sqrt(dx * dx + dy * dy + dz * dz) > kMasterRailReachM) break;
        ++w.count;
    }
    return w;
}

}  // namespace dgf
