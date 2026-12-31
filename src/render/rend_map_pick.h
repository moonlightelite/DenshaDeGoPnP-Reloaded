// rend_map_pick.h - the ONE per-frame RendMap dispatch decision (0x209784).
//
// RendMap decides ONCE per frame which of rend_map_0 / rend_map_1 runs, and that
// single choice drives every record window of the frame: the rail window
// (trRilRendRail), the oki ground/props window (trRilRendOki), the sight run
// (sub-rails, walls, wires: SightPtrTable vs SightPtrTable2) and the train hide
// distances. The port had three independent copies of the decision (the rail
// pass, the sight/wire pass and the oki window); the rail and sight copies fed
// GameCheckInnerDir a roll of 0 while the oki copy fed the camera roll, so on a
// rolled staged camera the oki plates took rend_map_0's AHEAD window while the
// rails and the wires took rend_map_1's BEHIND window: the bed, ballast and
// rails under/ahead of the exterior camera vanished while the plates beside
// them stayed ("rails / beddings under the full train sometimes missing").
//
// GameCheckInnerDir 0x1dcec4 (Ghidra + Binary Ninja pseudo-C, and the Thumb-2
// disassembly, agree):
//   rail  = RailTable[cursor + RunDir] - RailTable[cursor]   (x, z; y := 0)
//   V     = *(ALVector*)(Win0(HwgpMain)->viewPtr + 0x10)
//   M     = ZVectorToMatrix(V)                 (0x199804)
//   test  = sceVu0InnerProduct(normalize(rail), normalize(ground(M col 2))) <= 0
// ZVectorToMatrix stores normalize(V) at byte offsets 8/0x18/0x28 (= column 2:
// m[2], m[6], m[10]; the disassembly loads exactly [sp+0x88/0x98/0xa8] of the
// 0x80-based matrix into the vector that is dotted; the lateral axis at
// 0x80/0x90/0xa0 is normalised too but never read by the return value), and
// viewPtr+0x10 is the camera's FORWARD direction: WinSetView 0x196644 writes
// normalize(look - eye) to viewPtr[4..6] and WinSetViewXYZ 0x196724 the rotated
// forward; WinUpdateView 0x196420 feeds viewPtr+0x00/+0x10/+0x20 to
// sceVu0CameraMatrix as (up, z direction, eye). So the test is "does the camera
// look against the run direction on the ground plane" - roll plays no part. (The
// 2026-11-08 port read it as column 1 of a lateral-axis matrix and reduced it to
// runVec.z * sign(roll); that reads words the function never loads.)
//
// sceVu0Normalize of a zero vector returns it unchanged (0x1991e4 -> ALVectorImp
// ::Normalize), so a degenerate rail vector or a vertical camera gives dot 0, and
// 0 <= 0 reads as inner (the return is `ite ls`: <= 0 -> 1, > 0 or unordered -> 0).
#pragma once

#include "../assets/rail_select.h"
#include "scene_camera.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace dgf {

struct RendMapPick {
    int cursor = -1;        // pack-local RailTable slot the frame's windows key on
    bool staged = false;    // ViewType > 2 with a live staged pose: keyed on the VIEW rail
    bool inner = false;     // GameCheckInnerDir (only read for ViewType > 2)
    bool pass0 = true;      // rend_map_0 (else rend_map_1)
    float dot = 0.0f;       // the test's dot product (diagnostics)
};

// GameCheckInnerDir over a camera forward vector (the ground plane test).
inline bool gameCheckInnerDirFwd(const AreaPackData& ap, int cursor, float runDir,
                                 const float fwd[3], float* dotOut = nullptr) {
    if (dotOut) *dotOut = 0.0f;
    const auto& rt = ap.railTable.entries;
    const int n = static_cast<int>(rt.size());
    if (cursor < 0 || cursor >= n) return false;
    const int next = cursor + (runDir < 0.0f ? -1 : 1);
    if (next < 0 || next >= n) return false;
    float rx = rt[static_cast<size_t>(next)].x - rt[static_cast<size_t>(cursor)].x;
    float rz = rt[static_cast<size_t>(next)].z - rt[static_cast<size_t>(cursor)].z;
    float fx = fwd[0], fz = fwd[2];
    const float rl = std::sqrt(rx * rx + rz * rz);
    const float fl = std::sqrt(fx * fx + fz * fz);
    if (rl != 0.0f) { rx /= rl; rz /= rl; }
    if (fl != 0.0f) { fx /= fl; fz /= fl; }
    const float dot = rx * fx + rz * fz;
    if (dotOut) *dotOut = dot;
    return !(dot > 0.0f);   // `ite ls`: <= 0 -> 1; > 0 or NaN -> 0
}

// GameCheckInnerDir for a staged exterior pose (WinSetView / WinSetViewXYZ arguments): the forward
// vector the window view holds at viewPtr+0x10 is the pose's look direction after the roll / rotation
// (sceneCameraPoseFromView reproduces both entry points), so the test is dot(rail, forward) <= 0.
inline bool stagedPoseInnerDir(const AreaPackData& ap, int cursor, float runDir, const float eye[3],
                               const float look[3], float rx, float ry, float rz,
                               float* dotOut = nullptr) {
    const SceneCameraPose cam = sceneCameraPoseFromView(eye, look, rx, ry, rz);
    const float fwd[3] = { cam.center[0] - cam.eye[0], cam.center[1] - cam.eye[1],
                           cam.center[2] - cam.eye[2] };
    return gameCheckInnerDirFwd(ap, cursor, runDir, fwd, dotOut);
}

// The frame's decision. `viewTypeNative` is the original's ViewType (<= 2 the cab
// views, > 2 the exterior views); `staged` = the staged exterior pose is live
// (specialCamActive); eye/look/rx/ry/rz are that pose (WinSetView / WinSetViewXYZ
// arguments). The cab and the un-staged views key on the train's own rail slot
// and reduce to RunDir >= 1.
inline RendMapPick rendMapPick(const AreaPackData& ap, int viewTypeNative, bool staged,
                               float runDir, const float trainPos[3], const float eye[3],
                               const float look[3], float rx, float ry, float rz) {
    RendMapPick p;
    p.cursor = railCursorNearest(ap, trainPos);
    p.pass0 = rendMapUsesPass0(runDir, 0, false);
    if (p.cursor < 0) return p;
    if (viewTypeNative > 2 && staged) {
        const int vc = railCursorNearest(ap, eye);
        if (vc >= 0) {
            p.cursor = vc;
            p.staged = true;
            p.inner = stagedPoseInnerDir(ap, vc, runDir, eye, look, rx, ry, rz, &p.dot);
            p.pass0 = rendMapUsesPass0(runDir, viewTypeNative, p.inner);
        }
    }
    return p;
}

// The same decision from the live game state: every consumer of the frame's windows
// (rail pass, sight/wire pass, oki window) calls this with the same area pack, so they
// cannot disagree. DGF_RENDMAP_FORCE=0 / 1 forces rend_map_0 / rend_map_1 for A/B
// captures, DGF_RENDMAP_DBG=1 prints the decision (the dot product and the pass).
// `State` is the game state (dgf::GameState); a template keeps this header free of game_loop.h.
template <class State>
inline RendMapPick rendMapPickOf(const State& st, const AreaPackData& ap) {
    RendMapPick p = rendMapPick(ap, st.viewTypeNative, st.specialCamActive, st.train.runDir,
                                st.route.positionXYZ, st.specialCamEye, st.specialCamLook,
                                st.specialCamRx, st.specialCamRy, st.specialCamRz);
    static const char* const force = std::getenv("DGF_RENDMAP_FORCE");
    if (force && p.staged) {
        p.inner = (force[0] == '1');
        p.pass0 = rendMapUsesPass0(st.train.runDir, st.viewTypeNative, p.inner);
    }
    static const bool dbg = std::getenv("DGF_RENDMAP_DBG") != nullptr;
    if (dbg && p.staged) {
        static int tick = 0;
        if ((tick++ % 300) == 0)
            std::fprintf(stderr, "[rendmap] view=%d cur=%d runDir=%.0f dot=%.3f inner=%d pass0=%d\n",
                         st.viewTypeNative, p.cursor, (double)st.train.runDir, (double)p.dot,
                         p.inner ? 1 : 0, p.pass0 ? 1 : 0);
    }
    return p;
}

}  // namespace dgf
