// src/render/rail_lag.h - the emission history behind DGF_RAIL_LAG (local/research/rail_lod_lag_2026-11-12.md).
//
// At a MOVING frame the original's rail instances are not the ones trRilRendRail / trRilRendRailSub would emit for the picture's own state: the set the GL stream carries is the union of
// two emissions made with the state (cursor, camera block, BaseVector) of EARLIER logic steps (measured on 8 frame-synchronous freezes of Yamanote 01: the instances of the camera of the
// previous picture alone cover 57 of 70 original-present run instances against 44 for the picture's own camera; adding the emission three steps back covers 67 of 70).  The emitters are
// byte-exact ports, so the port reproduces the set by running them for the earlier states.  This header keeps the per-pass inputs of the last passes: a state is recorded only when it
// differs from the newest one (a frozen / repeated sim state must not flush the history: the original's unit is the logic step, not the presented frame).
#pragma once

#include <cstdlib>
#include <cstring>
#include <vector>

#include "../graphics/math.h"

namespace dgf {

struct RailEmitState {
    bool valid = false;
    float pos[3] = {0.0f, 0.0f, 0.0f};    // state.route.positionXYZ (the cursor's reference point)
    float runDir = 1.0f;
    float base[3] = {0.0f, 0.0f, 0.0f};   // BaseVector
    gfx::ALMatrix44 view;                  // the window view matrix of the pass (camera block + 0x30)
    float eye[3] = {0.0f, 0.0f, 0.0f};
    float center[3] = {0.0f, 0.0f, 1.0f};
};

class RailEmitHistory {
public:
    static constexpr int kCap = 8;

    // Records `cur` when it differs from the newest recorded state (position, BaseVector or view matrix). Returns whether it was recorded.
    bool record(const RailEmitState& cur) {
        if (n_ > 0) {
            const RailEmitState& last = at_(n_ - 1);
            if (std::memcmp(last.pos, cur.pos, sizeof(cur.pos)) == 0 && std::memcmp(last.base, cur.base, sizeof(cur.base)) == 0 &&
                std::memcmp(&last.view, &cur.view, sizeof(cur.view)) == 0 && last.runDir == cur.runDir)
                return false;
        }
        s_[n_ % kCap] = cur;
        ++n_;
        return true;
    }
    int size() const { return n_ < kCap ? n_ : kCap; }
    // The state `lag` recorded states before the newest (0 = the newest), clamped to the oldest kept; nullptr when nothing is recorded.
    const RailEmitState* lagged(int lag) const {
        if (n_ == 0) return nullptr;
        int idx = n_ - 1 - lag;
        const int oldest = n_ > kCap ? n_ - kCap : 0;
        if (idx < oldest) idx = oldest;
        return &s_[idx % kCap];
    }

private:
    const RailEmitState& at_(int i) const { return s_[i % kCap]; }
    RailEmitState s_[kCap];
    int n_ = 0;
};

// "1,3" -> {1, 3}: the emission passes of DGF_RAIL_LAG (0 = the current state, at most 7). Anything after a malformed number is ignored.
inline std::vector<int> parseRailLags(const char* e) {
    std::vector<int> v;
    if (e == nullptr) return v;
    for (const char* p = e; *p;) {
        char* endp = nullptr;
        const long n = std::strtol(p, &endp, 10);
        if (endp == p) break;
        if (n >= 0 && n < 8) v.push_back(static_cast<int>(n));
        if (*endp != ',') break;
        p = endp + 1;
    }
    return v;
}

}  // namespace dgf
