// src/graphics/outer_view.h - the original's EXTERIOR view camera (ViewType 3): the scripted "outer view" macro system.
//
// runMapFunc 0x1e940c toggles ViewType 0 <-> 3 on the exterior-view button (changeGameViewType 0x1dc230). GameViewProc 0x1dc358
// calls setOuterView(&_RunRoutePos) 0x1dd89c EVERY frame, resolves ViewType 3 to 2 when the current macro's command index is 0
// (the cab's default eye), and otherwise places the camera with GameViewUpdate 0x1ddaa4. The camera is authored data: a per-
// diagram "vcamera" file (cddata/view/vmac_*.vma, ViewComReadData 0x1ddd28 -> setCamera 0x1ddc80) holds
//   * ViewMacroList: 1000 VIEW_CTR_MACRO records of 0x30 bytes - +0 s16 station, +2 s16 command index, +4 f32 length (m),
//     +8 s32 start route id, +0xc f32 start distance (the last two are written at run start by InitOuterView 0x1dde70);
//   * ViewCommandList: VIEW_CTR_CMD records of 0x60 bytes (24 floats, see stage()).
// DAT container: "DAT\0", count 2, then (offset, size) pairs: pair 0 = the macro list, pair 1 = the command list
// (DatGetTag 0x1b1d91 and the (ptr,size) layout of tdb_render.h; setCamera reads pair 0 ptr and pair 1 ptr).
//
// Everything below is a transcription of the decompile (Ghidra and Binary Ninja pseudo-C, both read):
//   InitOuterView 0x1dde70, ViewComSetStation 0x1dddb4, ViewComSetMacro 0x1dd330, ViewComSet 0x1dd0f0, setOuterView 0x1dd89c,
//   GameViewUpdate 0x1ddaa4, RilGetRoutePosDistForword 0x209104. SetRendPowDist (called by setOuterView) only touches a
//   function-local static guard (0x209e0c: both decompilers show no state write), so it is not mirrored.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "../assets/map_data.h"
#include "math.h"

namespace dgf {
namespace outerview {

constexpr int kMacroBytes = 0x30;     // VIEW_CTR_MACRO stride (setOuterView: ViewMacroID * 0x30)
constexpr int kCmdBytes = 0x60;       // VIEW_CTR_CMD stride (setOuterView: cmd * 0x60)
constexpr int kMacroMax = 1000;       // InitOuterView loop end: 48000 / 0x30 (BN: 0xbb80)
constexpr float kLookAhead = 10.0f;   // GameViewUpdate: the look-at sample is dist + _RunDir * 10.0

struct Macro {
    int16_t station = 0;   // +0
    int16_t cmd = 0;       // +2
    float len = 0.0f;      // +4
};

struct Cmd {
    float f[24] = {};
};

// ViewComSet outputs (the globals the original keeps at 0x6d5748..0x6d5804), with the two run points expressed as route-
// coordinate offsets from the train (see OuterView::init).
struct Staged {
    float areaPos = 0.0f;      // AreaPos @0x6d5778
    float mul = 0.0f;          // ViewMacroMul
    float deltaA = 0.0f;       // _CameraRunRoutepos distA - train dist
    float deltaB = 0.0f;       // _CameraRunRoutepos distB - train dist
    float ofsA[3] = {};        // _CameraOfs + 0x00
    float ofsB[3] = {};        // _CameraOfs + 0x10
    float scale = 1.0f;        // _CameraScale
    float roll = 0.0f;         // _CameraRoll
};

struct Pose {
    bool valid = false;
    float eye[3] = {};
    float look[3] = {};
    float roll = 0.0f;
    float scale = 1.0f;
    // The ingredients of the original's chain (GameViewUpdate 0x1ddaa4, view_chain_types.h): A, A' - A, B, B' - B (world) and the two offsets.
    float a[3] = {}, aDir[3] = {}, b[3] = {}, bDir[3] = {}, ofsA[3] = {}, ofsB[3] = {};
};

// Parse the decompressed DAT: header 8 bytes, then (offset, size) pairs.
inline bool parseVma(const std::vector<uint8_t>& d, std::vector<Macro>* macros, std::vector<Cmd>* cmds) {
    if (d.size() < 8 + 16 || std::memcmp(d.data(), "DAT", 3) != 0) return false;
    uint32_t w[4];
    std::memcpy(w, d.data() + 8, sizeof w);
    const uint32_t mOff = w[0], mSize = w[1], cOff = w[2], cSize = w[3];
    // The shipped vmac_a_a_0.vma pair 1 says 0x9000 bytes at 0xbba0 but the container ends 8 bytes short of that (84888 bytes:
    // 383 whole records + 56 bytes): the original reads a zero-padded buffer (CdBuffLoadFileB rounds the size up to 0x800), so the
    // missing tail reads as zero.
    if (static_cast<size_t>(mOff) > d.size() || static_cast<size_t>(cOff) > d.size()) return false;
    macros->resize(std::min<uint32_t>(mSize / kMacroBytes, kMacroMax));
    for (size_t i = 0; i < macros->size(); ++i) {
        uint8_t p[kMacroBytes] = {};
        const size_t at = static_cast<size_t>(mOff) + i * kMacroBytes;
        if (at < d.size()) std::memcpy(p, d.data() + at, std::min<size_t>(kMacroBytes, d.size() - at));
        Macro& m = (*macros)[i];
        std::memcpy(&m.station, p + 0, 2);
        std::memcpy(&m.cmd, p + 2, 2);
        std::memcpy(&m.len, p + 4, 4);
    }
    cmds->resize(cSize / kCmdBytes);
    for (size_t i = 0; i < cmds->size(); ++i) {
        const size_t at = static_cast<size_t>(cOff) + i * kCmdBytes;
        std::memset((*cmds)[i].f, 0, kCmdBytes);
        if (at < d.size()) std::memcpy((*cmds)[i].f, d.data() + at, std::min<size_t>(kCmdBytes, d.size() - at));
    }
    return !macros->empty();
}

class OuterView {
public:
    bool ready() const { return ready_; }
    int macroId() const { return macroId_; }
    int fileId() const { return fileId_; }
    float progress() const { return t_; }
    const Staged& staged() const { return st_; }
    const Macro& macro(int i) const { return macros_[static_cast<size_t>(i)]; }
    int macroCount() const { return static_cast<int>(macros_.size()); }
    float macroStartDist(int i) const { return cum_[static_cast<size_t>(i)]; }
    // GameViewProc 0x1dc376: the macro's +2 field is 0 -> ViewType 2 (the cab's default eye), else ViewType 3.
    int currentCmd() const {
        return ready_ && macroId_ >= 0 && macroId_ < static_cast<int>(macros_.size()) ? macros_[static_cast<size_t>(macroId_)].cmd : 0;
    }

    void reset() {
        ready_ = false;
        macros_.clear();
        cmds_.clear();
        cum_.clear();
        macroId_ = 0;
        st_ = Staged{};
        fileId_ = -1;
        t_ = 0.0f;
    }

    // InitOuterView 0x1dde70 (the part the exterior camera consumes). The original lays the macros end to end from the first
    // station of the part: macro k starts C_k = sum of the lengths of macros 0..k-1 further along the run
    // (`fVar19 += _RunDir * macro.len`, written to macro +8/+0xc), and AreaPos is the walked distance from the macro start to
    // the train (RilGetRoutePosDistForword). The train's walked distance from the first station is therefore T = C_k + AreaPos
    // for the current macro k, and every position the camera needs is a route offset from the TRAIN:
    //   A = RoutePosToVector(macro.start + dir * (c0*mul + AreaPos*runMoveA)) = train + dir * (c0*mul + AreaPos*(runMoveA - 1)).
    // So the clean room keeps T (init: the walked distance first -> train when the active area holds both, else the start
    // macro's C_k; then + |runMove| per frame) instead of the 1000 absolute macro positions, which would need route-table rows
    // outside the loaded area window.
    // Then ViewComSetStation(startStation) selects the macro cursor and ViewComSetMacro stages its camera.
    // `walked` = the walked distance first station -> train (RilGetRoutePosDistForword), < 0 = unknown: the train is taken at the start macro's C_k.
    void initData(std::vector<Macro> macros, std::vector<Cmd> cmds, int runDir, int startStation, float walked) {
        reset();
        macros_ = std::move(macros);
        cmds_ = std::move(cmds);
        runDir_ = runDir >= 1 ? 1 : -1;
        cum_.resize(macros_.size());
        float acc = 0.0f;
        for (size_t i = 0; i < macros_.size(); ++i) {
            cum_[i] = acc;
            acc += macros_[i].len;
        }
        setStation(startStation);
        t_ = walked >= 0.0f ? walked : cum_[static_cast<size_t>(macroId_)];
        st_.mul = macros_[static_cast<size_t>(macroId_)].len * 0.01f;
        st_.areaPos = 0.0f;                                 // ViewComSetMacro: AreaPos = 0 - |TrainTopOffset|
        stage(macros_[static_cast<size_t>(macroId_)]);
        ready_ = true;
    }

    // setOuterView 0x1dd89c: advance/rewind the macro cursor to the train's walked distance, then stage the camera (ViewComSet).
    // The original recomputes the distance from the route positions every frame (RilGetRoutePosDistForword): `walkedNow` is that
    // value (first station -> train, < 0 when the active area does not hold both positions); without it the walked distance
    // accumulates the frame's |runMove|.
    void step(float runMoveMeters, float walkedNow) {
        if (!ready_) return;
        t_ += std::fabs(runMoveMeters);
        if (walkedNow >= 0.0f) t_ = walkedNow;
        for (int guard = 0; guard < kMacroMax + 2; ++guard) {
            float areaPos = t_ - cum_[static_cast<size_t>(macroId_)];   // AreaPos = fVar4 - |TrainTopOffset| (TrainTopOffset = 0)
            if (areaPos < 0.0f) {                                        // 0x1dd9b8: step back one macro
                macroId_ = std::max(macroId_ - 1, 0);
                st_.mul = macros_[static_cast<size_t>(macroId_)].len * 0.01f;
                st_.areaPos = 0.0f;                                      // ViewComSet(.., end = own start): AreaPos 0
                stage(macros_[static_cast<size_t>(macroId_)]);
                areaPos = t_ - cum_[static_cast<size_t>(macroId_)];
            }
            const Macro& cur = macros_[static_cast<size_t>(macroId_)];
            if (areaPos < cur.len) {                                     // 0x1dd93a: the train is inside this macro
                st_.mul = cur.len * 0.01f;
                st_.areaPos = areaPos;                                   // ViewComSet(.., end = train pos)
                stage(cur);
                return;
            }
            macroId_ += 1;                                               // 0x1dd93e: step forward one macro (index < 0 -> macro 0)
            if (macroId_ >= static_cast<int>(macros_.size()) || macros_[static_cast<size_t>(macroId_)].cmd < 0) macroId_ = 0;
            st_.mul = macros_[static_cast<size_t>(macroId_)].len * 0.01f;
            st_.areaPos = 0.0f;
            stage(macros_[static_cast<size_t>(macroId_)]);
        }
    }

    // GameViewUpdate 0x1ddaa4: the two-point look-at pose from the staged values, in world space.
    //   A = RoutePosToVector(train + dA), A' = RoutePosToVector(train + dA + _RunDir*10); eye = A + Z(A'-A) * ofsA;
    //   B likewise with dB and ofsB, look = B + Z(B'-B) * ofsB. (The original keeps these relative to trRilSetBaseVector(A);
    //   the renderer works in world coordinates, so A is added back here.)
    Pose pose(const AreaRouteBinding& b, int cp, const RoutePosition& train) const {
        Pose out;
        if (!ready_) return out;
        float pa[3], pa2[3], pb[3], pb2[3];
        const float look = static_cast<float>(runDir_) * kLookAhead;
        if (!world(b, cp, train, st_.deltaA, pa) || !world(b, cp, train, st_.deltaA + look, pa2)) return out;
        if (!world(b, cp, train, st_.deltaB, pb) || !world(b, cp, train, st_.deltaB + look, pb2)) return out;
        gfx::ALMatrix mA, mB;
        gfx::zVectorToMatrix(gfx::ALVector{pa2[0] - pa[0], pa2[1] - pa[1], pa2[2] - pa[2]}, mA);
        gfx::zVectorToMatrix(gfx::ALVector{pb2[0] - pb[0], pb2[1] - pb[1], pb2[2] - pb[2]}, mB);
        gfx::ALVector eyeRel, lookRel;
        gfx::sceVu0ApplyMatrix(eyeRel, mA, gfx::ALVector{st_.ofsA[0], st_.ofsA[1], st_.ofsA[2]});
        gfx::sceVu0ApplyMatrix(lookRel, mB, gfx::ALVector{st_.ofsB[0], st_.ofsB[1], st_.ofsB[2]});
        out.eye[0] = pa[0] + eyeRel.x; out.eye[1] = pa[1] + eyeRel.y; out.eye[2] = pa[2] + eyeRel.z;
        out.look[0] = pb[0] + lookRel.x; out.look[1] = pb[1] + lookRel.y; out.look[2] = pb[2] + lookRel.z;
        out.roll = st_.roll;
        out.scale = st_.scale;
        for (int k = 0; k < 3; ++k) {
            out.a[k] = pa[k]; out.aDir[k] = pa2[k] - pa[k];
            out.b[k] = pb[k]; out.bDir[k] = pb2[k] - pb[k];
            out.ofsA[k] = st_.ofsA[k]; out.ofsB[k] = st_.ofsB[k];
        }
        out.valid = true;
        return out;
    }

private:
    // trRilRoutePosToVector 0x208128 normalises (route, dist) through the route links before sampling; the offsets here are
    // route-coordinate deltas from the train.
    static bool world(const AreaRouteBinding& b, int cp, const RoutePosition& train, float delta, float out[3]) {
        RoutePosition p = train;
        if (!b.move(p, delta, cp)) return false;
        return b.samplePosition(p.routeId, p.dist, out);
    }

    // ViewComSetStation 0x1dddb4 (BN pseudo-C): pick the macro whose station field brackets `target` (trStStationNameToID is the
    // identity). Forward run: the first macro with station >= target, minus one; a non-monotone station field ends the scan.
    void setStation(int target) {
        const int n = static_cast<int>(macros_.size());
        int idx = 0;
        if (target < 0) { macroId_ = std::min(kMacroMax - 1, n - 1); return; }
        if (runDir_ > 0) {
            int prev = -1;
            int s = macros_[0].station;
            if (target <= s) { macroId_ = 0; return; }
            for (;;) {
                if (idx == 0) { idx = 1; prev = s; }
                else {
                    if (s < prev) { macroId_ = idx - 1; return; }
                    idx += 1;
                    if (idx == kMacroMax || idx >= n) { macroId_ = std::min(kMacroMax - 1, n - 1); return; }
                    prev = s;
                }
                s = macros_[static_cast<size_t>(idx)].station;
                if (target <= s) { macroId_ = idx ? idx - 1 : 0; return; }
            }
        } else {
            int prev = -1;
            for (;;) {
                const int s = macros_[static_cast<size_t>(idx)].station;
                if (target >= s) { macroId_ = idx ? idx - 1 : 0; return; }
                if (idx == 0) { idx = 1; }
                else {
                    if (prev < s) { macroId_ = idx - 1; return; }
                    idx += 1;
                    if (idx == kMacroMax || idx >= n) { macroId_ = std::min(kMacroMax - 1, n - 1); return; }
                }
                prev = s;
            }
        }
    }

    // ViewComSet 0x1dd0f0 / ViewComSetMacro 0x1dd330 (cmd = ViewCommandList + m.cmd * 0x60, len = m.len); st_.mul and
    // st_.areaPos are set by the caller. The run-point outputs are the route-coordinate offsets from the train (see init).
    void stage(const Macro& m) {
        if (cmds_.empty()) return;
        const size_t ci = m.cmd >= 0 && static_cast<size_t>(m.cmd) < cmds_.size() ? static_cast<size_t>(m.cmd) : 0;
        const float* c = cmds_[ci].f;
        const float inv = 1.0f / m.len;
        const float mul = st_.mul;
        const float dir = static_cast<float>(runDir_);
        const float runMoveA = inv * (c[2] - c[0]) * mul;
        const float runMoveB = inv * (c[3] - c[1]) * mul;
        st_.deltaA = dir * (c[0] * mul + st_.areaPos * (runMoveA - 1.0f));
        st_.deltaB = dir * (c[1] * mul + st_.areaPos * (runMoveB - 1.0f));
        for (int k = 0; k < 3; ++k) {
            st_.ofsA[k] = c[4 + k] + st_.areaPos * (inv * (c[0xc + k] - c[4 + k]));
            st_.ofsB[k] = c[8 + k] + st_.areaPos * (inv * (c[0x10 + k] - c[8 + k]));
        }
        st_.scale = c[0x14] + inv * (c[0x15] - c[0x14]) * st_.areaPos;
        st_.roll = c[0x16] + inv * (c[0x17] - c[0x16]) * st_.areaPos;
    }

    bool ready_ = false;
    int runDir_ = 1;
    int fileId_ = -1;
    int macroId_ = 0;
    float t_ = 0.0f;                 // walked distance from the part's first station to the train
    std::vector<Macro> macros_;
    std::vector<Cmd> cmds_;
    std::vector<float> cum_;         // C_k
    Staged st_;
};

}  // namespace outerview
}  // namespace dgf
