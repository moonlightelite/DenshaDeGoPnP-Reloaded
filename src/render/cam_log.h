// cam_log.h — DGF_CAMLOG=<path> (diagnostic, default off): the in-cab camera per SIM frame and per PRESENTED frame, to find
// camera jerks (a yaw step that does not belong to the track) and to tell their two possible origins apart:
//   * geometry: the yaw steps with the ROUTE POSITION (same S/P lines at the same route id / dist, whatever the pacing);
//   * pacing: the yaw steps with the number of sim frames a loop iteration ran (P lines with steps != 1).
// One text line per event:
//   I loop=<n> steps=<sim frames this iteration> dt=<deltaMs> wall=<ms since the first line> late=<ms> reanchor=<n>
//   S n=<sim frame> loop=<n> route=<id> dist=<m> speed=<km/h> runMove=<m> yaw=<deg> pitch=<deg> look=<exact|fwd5|none>
//     cant=<rad> pos=x,y,z mode=<MainMapMode> gc=<hex> eye=x,y,z sway=<x>,<y> amp=<oscA>,<oscB>,<oscC>
//     roll=<rad, the WinSetViewXYZ roll: _ViewCant + _addviewcant> comp=<rad, comp_addviewcant> vt=<native ViewType> cnt=<_addviewcant cnt>
//   P loop=<n> swap=<n> steps=<k> n=<last sim frame> route=<id> dist=<m> yaw=<deg> pitch=<deg> look=<..> cant=<rad>
//     eye=x,y,z center=x,y,z roll=<rad>
// S = the pose the sim state implies after sim frame n, P = the pose writeScenePackets handed to the draw.
// `look` says which look-at the cab pose used: exact = GameViewProc's (P(0)+P(10))/2 + 10*unit(P(0)-P(-10)),
// fwd5 = the renderer's stand-in (the forward 5 m chord point, used when a sample failed), none = no pose.
#pragma once
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include "cab_camera.h"
#include "../gamelogic/game_loop.h"
#include "../platform/frame_pacer.h"

namespace dgf {
namespace camlog {

struct Log {
    std::FILE* f = nullptr;
    std::mutex mtx;
    std::chrono::steady_clock::time_point t0{};
    bool t0set = false;
    long loop = 0;        // main-loop iterations since the start
    int steps = 0;        // sim frames of the current iteration
    long simN = 0;        // sim frames since the start
    Log() {
        const char* p = std::getenv("DGF_CAMLOG");
        if (p && *p) f = std::fopen(p, "w");
    }
    ~Log() { if (f) std::fclose(f); }
    double wallMs() {
        const auto now = std::chrono::steady_clock::now();
        if (!t0set) { t0 = now; t0set = true; }
        return std::chrono::duration<double, std::milli>(now - t0).count();
    }
};
inline Log& log() {
    static Log l;
    return l;
}
inline bool on() { return log().f != nullptr; }

// The cab pose of a sim state (the renderer's driving-view branch: DefaultEye table, the original's look-at, the cant roll).
// look: 0 = none (no route position), 1 = exact, 2 = fwd5 stand-in.
inline bool cabPose(const GameState& s, SceneCameraPose* out, int* look) {
    *look = 0;
    if (!s.route.hasPositionXYZ || s.route.binding == nullptr) return false;
    const AreaRouteBinding& b = *s.route.binding;
    const int routeId = s.route.position.routeId;
    const float baseDist = s.route.position.dist;
    float ahead[3];
    if (!b.samplePosition(routeId, baseDist + 5.0f, ahead)) return false;   // samples[1] of the renderer
    *look = 2;
    if (cabLookAtOriginal(b, routeId, baseDist, s.train.runDir, s.route.currentPoint, s.route.positionXYZ, ahead)) *look = 1;
    *out = sceneCameraPose(SceneViewKind::DefaultEye, s.trainHType, s.route.positionXYZ, ahead, s.viewRoll(), s.swayOffset);
    return true;
}

inline const char* lookName(int look) { return look == 1 ? "exact" : look == 2 ? "fwd5" : "none"; }

inline void beginIteration(int simFrames, double deltaMs) {
    Log& l = log();
    if (!l.f) return;
    std::lock_guard<std::mutex> lock(l.mtx);
    ++l.loop;
    l.steps = simFrames;
    // late = how far past its 1/60 s slot the previous paced present went (ms; 0 = on time or the pacer is off), reanchor = grid re-anchors so far
    std::fprintf(l.f, "I loop=%ld steps=%d dt=%.3f wall=%.3f late=%.3f reanchor=%lld\n", l.loop, simFrames, deltaMs, l.wallMs(),
                 static_cast<double>(g_pacerLastLateNs.load(std::memory_order_relaxed)) / 1.0e6,
                 static_cast<long long>(g_pacerReanchors.load(std::memory_order_relaxed)));
}

inline void simFrame(const GameState& s) {
    Log& l = log();
    if (!l.f) return;
    std::lock_guard<std::mutex> lock(l.mtx);
    ++l.simN;
    SceneCameraPose c{};
    int look = 0;
    const bool have = cabPose(s, &c, &look);
    std::fprintf(l.f,
                 "S n=%ld loop=%ld route=%d dist=%.4f speed=%.4f runMove=%.5f yaw=%.5f pitch=%.5f look=%s cant=%.6f "
                 "pos=%.4f,%.4f,%.4f mode=%d gc=%x eye=%.4f,%.4f,%.4f sway=%.5f,%.5f amp=%.4f,%.4f,%.4f roll=%.6f comp=%.6f vt=%d cnt=%d\n",
                 l.simN, l.loop, s.route.position.routeId, s.route.position.dist, static_cast<double>(s.train.speed),
                 static_cast<double>(s.train.runMove), have ? poseYawDeg(c) : 0.0f, have ? posePitchDeg(c) : 0.0f,
                 lookName(look), static_cast<double>(s.cantAngle), s.route.positionXYZ[0], s.route.positionXYZ[1],
                 s.route.positionXYZ[2], static_cast<int>(s.mainMapMode), static_cast<unsigned>(s.gameCondition),
                 have ? c.eye[0] : 0.0f, have ? c.eye[1] : 0.0f, have ? c.eye[2] : 0.0f,
                 static_cast<double>(s.swayOffset[0]), static_cast<double>(s.swayOffset[1]),
                 static_cast<double>(s.trainsway.sway), static_cast<double>(s.trainsway.amp3), static_cast<double>(s.trainsway.amp2),
                 static_cast<double>(s.viewRoll()), static_cast<double>(s.addviewcantComp), s.viewTypeNative, s.addviewcantCnt);
}

// `look` as the renderer used it (0 none / 1 exact / 2 fwd5).
inline void presented(const GameState& s, const SceneCameraPose& c, int look, bool wide, int swap = -1) {
    Log& l = log();
    if (!l.f) return;
    std::lock_guard<std::mutex> lock(l.mtx);
    std::fprintf(l.f,
                 "P loop=%ld swap=%d steps=%d n=%ld route=%d dist=%.4f yaw=%.5f pitch=%.5f look=%s cant=%.6f wide=%d "
                 "eye=%.4f,%.4f,%.4f center=%.4f,%.4f,%.4f roll=%.6f\n",
                 l.loop, swap, l.steps, l.simN, s.route.position.routeId, s.route.position.dist, poseYawDeg(c), posePitchDeg(c),
                 lookName(look), static_cast<double>(s.cantAngle), wide ? 1 : 0, c.eye[0], c.eye[1], c.eye[2], c.center[0],
                 c.center[1], c.center[2], static_cast<double>(s.viewRoll()));
    std::fflush(l.f);
}

}  // namespace camlog
}  // namespace dgf
