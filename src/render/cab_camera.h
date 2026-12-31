// cab_camera.h — the in-cab camera's look-at point as a pure function of the sim state (route position + route data).
//
// GL-free: the renderer (gl_renderer.h writeScenePackets), the per-frame camera log (cam_log.h) and the tests
// (tests/cab_camera_test.cpp) all call the same code, so the pose that is drawn is, by construction, the pose the
// sim state at the draw call implies, with no state of its own (no iteration-dependent lag).
#pragma once
#include <cmath>
#include "scene_camera.h"
#include "../assets/map_data.h"

namespace dgf {

// trRilRoutePosToVector(routeID, dist, out) @0x208128 (Ghidra + Binary Ninja pseudo-C, read 2026-10-21):
//     local.routeID = routeID; local.dist = dist;
//     if (dist != 0) { if (dist < 0) RilBackwordRoute(&local) else RilForwordRoute(&local); }   // 0x208140..0x208158
//     if (result >= 0) trRilPosToVector2(RailTable + RouteTable[local.routeID].+0x34*16, local.dist, limit, out);
// i.e. a distance outside [0, route length] is first WALKED into the neighbouring route (the link chosen by the
// _CurrentPoint mask bit), and only then sampled. AreaRouteBinding::samplePosition is the single-route sampler (it
// refuses dist < 0 and extrapolates past the route end), so the cross-route walk is done here with the binding's
// RilForwordRoute/RilBackwordRoute ports (moveForward/moveBackward). Returns false where the original returns -1.
inline bool cabSampleRouteWalk(const AreaRouteBinding& binding, int routeId, float dist, int currentPoint,
                               float out[3]) {
    RoutePosition p;
    p.routeId = routeId;
    p.dist = dist;
    if (p.dist != 0.0f) {
        const bool ok = p.dist < 0.0f ? binding.moveBackward(p, currentPoint) : binding.moveForward(p, currentPoint);
        if (!ok) return false;
    }
    return binding.samplePosition(p.routeId, p.dist, out);
}

// The sampler the look-at below uses. DGF_CAM_LEGACY_LOOK=1 (A/B only, default off) restores the single-route
// sampler of the pre-2026-10-21 renderer: no sample 10 m behind the first 10 m of a route (the look then falls back to the 5 m
// forward chord), and the +10 m sample extrapolated along the last segment at a route's end.
inline bool cabSampleRoute(const AreaRouteBinding& binding, int routeId, float dist, int currentPoint,
                           float out[3]) {
    static const bool legacy = std::getenv("DGF_CAM_LEGACY_LOOK") != nullptr;
    if (legacy) return binding.samplePosition(routeId, dist, out);
    return cabSampleRouteWalk(binding, routeId, dist, currentPoint, out);
}

// The original's look-at point of the driving views (GameViewProc @0x1dc358, scene_camera.h sceneCameraLookOriginal):
//     P(d) = trRilRoutePosToVector(_RunRoutePos.routeID, _RunRoutePos.dist + _RunDir * d)
//     look = (P(0) + P(+10))/2 + 10 m * unit(P(0) - P(-10))
// `pos` is P(0) (the run position the sim keeps in route.positionXYZ). Returns false when a sample failed (the caller
// then keeps its own stand-in: the renderer's forward 5 m chord).
inline bool cabLookSamples(const AreaRouteBinding& binding, int routeId, float baseDist, float runDir, int currentPoint,
                           float pBack[3], float pFwd[3]) {
    const float dirSign = runDir >= 0 ? 1.0f : -1.0f;
    if (!cabSampleRoute(binding, routeId, baseDist - dirSign * 10.0f, currentPoint, pBack)) return false;
    if (!cabSampleRoute(binding, routeId, baseDist + dirSign * 10.0f, currentPoint, pFwd)) return false;
    return true;
}
inline bool cabLookAtOriginal(const AreaRouteBinding& binding, int routeId, float baseDist, float runDir,
                              int currentPoint, const float pos[3], float out[3]) {
    float pBack[3], pFwd[3];
    if (!cabLookSamples(binding, routeId, baseDist, runDir, currentPoint, pBack, pFwd)) return false;
    sceneCameraLookOriginal(pos, pBack, pFwd, out);
    return true;
}

// The view direction (unit) of a pose and its yaw / pitch in degrees (world frame: yaw = atan2(x, z)).
inline void poseForward(const SceneCameraPose& c, float fwd[3]) {
    fwd[0] = c.center[0] - c.eye[0];
    fwd[1] = c.center[1] - c.eye[1];
    fwd[2] = c.center[2] - c.eye[2];
    vec3Normalize(fwd);
}
inline float poseYawDeg(const SceneCameraPose& c) {
    float f[3];
    poseForward(c, f);
    return std::atan2(f[0], f[2]) * 57.29577951308232f;
}
inline float posePitchDeg(const SceneCameraPose& c) {
    float f[3];
    poseForward(c, f);
    return std::asin(std::fmax(-1.0f, std::fmin(1.0f, f[1]))) * 57.29577951308232f;
}

}  // namespace dgf
