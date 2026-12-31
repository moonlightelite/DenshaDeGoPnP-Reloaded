// cab_camera_test.cpp - the in-cab camera through a curve that crosses a route join, and under uneven loop pacing.
//
// Provenance (Ghidra + Binary Ninja pseudo-C, read 2026-10-21):
//   GameViewProc @0x001dc358 samples the route with trRilRoutePosToVector(_RunRoutePos.routeID, dist +/- _RunDir * 10 / 5) and builds the cab
//   look-at point from P(0), P(+10) and P(-10) (see scene_camera.h sceneCameraLookOriginal).
//   trRilRoutePosToVector @0x00208128 first WALKS a distance outside the route into the neighbouring route
//   (dist < 0: RilBackwordRoute, dist > 0: RilForwordRoute; both are 'walk to the next/previous route and carry the remainder') and only then
//   samples the rail table. The renderer sampled the single route (AreaRouteBinding::samplePosition refuses dist < 0), so for the first 10 m of
//   every route the look fell back to the 5 m forward chord: on a curve a step of ~4/R rad in the view yaw at the join and again 10 m later.
//
// What is asserted:
//   1. the walk sampler returns, 5 m before the start of route B, the point 45 m along route A (what the original samples);
//   2. across the join of two routes on a circular curve the look-at is available at every position (no fallback) and the camera yaw advances
//      by the curvature per metre (1/R) with no step (the old sampler's step is measured too, to show the test would catch it);
//   3. the presented yaw is a pure function of the sim state: an uneven loop pattern (0, 1 and 2 sim steps per presented frame, the
//      FrameTimer of the main loop) gives a yaw sequence whose per-frame change is steps * (yaw per sim step), never more, and presenting
//      twice without a sim step repeats the pose exactly (no lag state that could catch up later).

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "assets/map_data.h"
#include "platform/frame_pacer.h"
#include "platform/sdl2_platform.h"
#include "render/cab_camera.h"

using namespace dgf;

static int g_fail = 0;
#define CHECK(cond, ...)                                     \
    do {                                                     \
        if (!(cond)) {                                       \
            std::printf("FAIL %s:%d: ", __FILE__, __LINE__); \
            std::printf(__VA_ARGS__);                        \
            std::printf("\n");                               \
            g_fail++;                                        \
        }                                                    \
    } while (0)

namespace {

constexpr double kR = 300.0;          // curve radius (m)
constexpr int kRoutePoints = 41;      // 40 intervals x 1.25 m = 50 m per route
constexpr float kRouteLen = 50.0f;

// Two routes A (rails 0..40) and B (rails 40..80) on one circular arc; the last rail of A is the first rail of B, the edge distances are 0.
struct Fixture {
    MapData lineMap;
    AreaPackData area;
    AreaRouteBinding binding{};
    Fixture() {
        lineMap.hasRouteTable = true;
        lineMap.routeTable.count = 2;
        lineMap.routeTable.entries.resize(2);
        lineMap.pointPack.resize(2);
        area.hasSceneryTables = true;
        area.railStart = 0;
        area.routeTable.count = 2;
        area.routeTable.entries.resize(2);
        const int rails = 81;
        area.railTable.count = rails;
        area.railTable.entries.resize(rails);
        for (int i = 0; i < rails; ++i) {
            const double th = i * 1.25 / kR;
            auto& e = area.railTable.entries[static_cast<size_t>(i)];
            e.x = static_cast<float>(kR * std::sin(th));
            e.y = -3.0f;
            e.z = static_cast<float>(kR * std::cos(th));
        }
        auto& a = area.routeTable.entries[0];
        a.pointCount = kRoutePoints;
        a.railStartIdx = 0;
        a.railEndIdx = 40;
        a.railTagStartIdx = 0;
        a.railTagEndIdx = 40;
        a.forwardLinkAlt0 = 1;
        a.forwardLinkAlt1 = -1;
        a.backwardLinkAlt0 = -1;
        a.backwardLinkAlt1 = -1;
        auto& b = area.routeTable.entries[1];
        b.pointCount = kRoutePoints;
        b.railStartIdx = 40;
        b.railEndIdx = 80;
        b.railTagStartIdx = 40;
        b.railTagEndIdx = 80;
        b.backwardLinkAlt0 = 0;
        b.backwardLinkAlt1 = -1;
        b.forwardLinkAlt0 = -1;
        b.forwardLinkAlt1 = -1;
        binding = AreaRouteBinding{&lineMap, &area};
    }
};

// The cab pose of a run position (what the renderer builds: DefaultEye table of train type 2, the original's look-at when it can be sampled).
struct Pose {
    bool exact;
    float yawDeg;
};
Pose cabPose(const AreaRouteBinding& b, int routeId, float dist, bool legacySampler) {
    Pose r{false, 0.0f};
    float p0[3], ahead[3];
    if (!b.samplePosition(routeId, dist, p0)) return r;
    if (!b.samplePosition(routeId, dist + 5.0f, ahead)) return r;   // the renderer's samples[1] stand-in
    if (legacySampler) {
        float pBack[3], pFwd[3];
        if (b.samplePosition(routeId, dist - 10.0f, pBack) && b.samplePosition(routeId, dist + 10.0f, pFwd)) {
            sceneCameraLookOriginal(p0, pBack, pFwd, ahead);
            r.exact = true;
        }
    } else {
        r.exact = cabLookAtOriginal(b, routeId, dist, 1.0f, 0, p0, ahead);
    }
    const SceneCameraPose c = sceneCameraPose(SceneViewKind::DefaultEye, 2, p0, ahead, 0.0f);
    r.yawDeg = poseYawDeg(c);
    return r;
}

// Run position at `s` metres from the start of route A (routes A and B in sequence).
RoutePosition runPos(const AreaRouteBinding& b, float s) {
    RoutePosition rp{0, s};
    if (s > kRouteLen) b.moveForward(rp, 0);
    return rp;
}

}  // namespace

static void test_walk_sampler() {
    Fixture fx;
    float viaWalk[3], direct[3];
    CHECK(!fx.binding.samplePosition(1, -5.0f, viaWalk), "the single-route sampler must refuse a negative distance (the old fallback trigger)");
    CHECK(cabSampleRouteWalk(fx.binding, 1, -5.0f, 0, viaWalk), "walk sampler: 5 m before the start of route B");
    CHECK(fx.binding.samplePosition(0, kRouteLen - 5.0f, direct), "direct sample of route A at 45 m");
    for (int k = 0; k < 3; ++k) CHECK(std::fabs(viaWalk[k] - direct[k]) < 1e-3f, "walk sample [%d] %.4f vs route A 45 m %.4f", k, viaWalk[k], direct[k]);
    // past the end of route A the walk continues on route B: A at 55 m is B at 5 m
    float beyond[3], onB[3];
    CHECK(cabSampleRouteWalk(fx.binding, 0, kRouteLen + 5.0f, 0, beyond), "walk sampler: 5 m past the end of route A");
    CHECK(fx.binding.samplePosition(1, 5.0f, onB), "direct sample of route B at 5 m");
    for (int k = 0; k < 3; ++k) CHECK(std::fabs(beyond[k] - onB[k]) < 1e-3f, "walk sample past the end [%d] %.4f vs route B 5 m %.4f", k, beyond[k], onB[k]);
}

static void test_yaw_through_route_join() {
    Fixture fx;
    const double perMetreDeg = 180.0 / M_PI / kR;   // yaw advance of a circle per metre
    const float step = 0.25f;
    double worstNew = 0.0, worstOld = 0.0;
    int fallbackNew = 0, fallbackOld = 0;
    float prevNew = 0.0f, prevOld = 0.0f;
    bool first = true;
    for (float s = 12.0f; s <= 70.0f; s += step) {   // 12..70 m: the first 10 m of route A are skipped (no route behind them), the join is at 50 m
        const RoutePosition rp = runPos(fx.binding, s);
        const Pose nw = cabPose(fx.binding, rp.routeId, rp.dist, false);
        const Pose od = cabPose(fx.binding, rp.routeId, rp.dist, true);
        if (!nw.exact) ++fallbackNew;
        if (!od.exact) ++fallbackOld;
        if (!first) {
            const double dn = std::fabs((nw.yawDeg - prevNew) - step * perMetreDeg);
            const double dold = std::fabs((od.yawDeg - prevOld) - step * perMetreDeg);
            if (dn > worstNew) worstNew = dn;
            if (dold > worstOld) worstOld = dold;
        }
        prevNew = nw.yawDeg;
        prevOld = od.yawDeg;
        first = false;
    }
    // On a circle the whole configuration rotates with the run position, so the yaw advances by 1/R per metre; the polyline sampling (1.25 m
    // chords) and the float math allow a small residual. A look-at step would be ~4/R rad = 0.76 deg here (R 300 m).
    const double stepYaw = step * perMetreDeg;
    CHECK(fallbackNew == 0, "the original's look-at must be available everywhere along the join (fallbacks: %d)", fallbackNew);
    CHECK(fallbackOld > 0, "the legacy sampler is expected to fall back in the first 10 m of route B (fallbacks: %d)", fallbackOld);
    CHECK(worstNew < 0.25 * stepYaw + 0.002, "walk sampler: worst deviation from the circle's yaw rate %.5f deg per %.2f m step (rate %.5f)", worstNew, step, stepYaw);
    CHECK(worstOld > 20.0 * worstNew && worstOld > 0.1, "legacy sampler must show the join step this test guards against: worst %.5f deg (new %.5f)", worstOld, worstNew);
    std::printf("[yaw through the join] circle R=%.0f m, %.2f m steps: yaw rate %.5f deg/step; worst deviation new %.5f deg, legacy %.5f deg; "
                "fallback frames new %d legacy %d\n", kR, step, stepYaw, worstNew, worstOld, fallbackNew, fallbackOld);
}

static void test_pacing_is_not_in_the_pose() {
    Fixture fx;
    // A train at 20 m/s (72 km/h) moves 20 * 16/1000 m per sim step of the main loop's FrameTimer (16 ms).
    const double mPerStep = 20.0 * 0.016;
    const double yawPerStep = mPerStep * 180.0 / M_PI / kR;
    // Loop iteration lengths: a 60 Hz display (16/17/17 ms), a hitch, a fast stretch (4 ms iterations: mostly 0 sim steps), then 16 ms again.
    std::vector<int> dts;
    for (int i = 0; i < 60; ++i) dts.push_back(i % 3 == 0 ? 16 : 17);
    for (int i = 0; i < 4; ++i) dts.push_back(2);
    dts.push_back(48);   // a hitch: 3 steps in one iteration
    for (int i = 0; i < 40; ++i) dts.push_back(4);
    for (int i = 0; i < 60; ++i) dts.push_back(16);

    FrameTimer ft;
    ft.setTargetFps(60);
    ft.reset();
    double s = 12.0;           // metres along the route chain (run position)
    float prev = 0.0f;
    bool first = true;
    int zeroSteps = 0, multiSteps = 0, maxSteps = 0;
    double worstExcess = 0.0;
    for (int dt : dts) {
        const int steps = ft.frame(dt);
        s += steps * mPerStep;
        const RoutePosition rp = runPos(fx.binding, static_cast<float>(s));
        const Pose a = cabPose(fx.binding, rp.routeId, rp.dist, false);
        const Pose again = cabPose(fx.binding, rp.routeId, rp.dist, false);   // presenting again without a sim step
        CHECK(a.exact && again.exact, "look-at available at s=%.2f", s);
        CHECK(a.yawDeg == again.yawDeg, "the pose must be a pure function of the sim state (%.6f vs %.6f)", a.yawDeg, again.yawDeg);
        if (!first) {
            const double d = a.yawDeg - prev;
            const double expect = steps * yawPerStep;
            const double excess = std::fabs(d - expect);
            if (excess > worstExcess) worstExcess = excess;
            CHECK(d >= -1e-4, "yaw must never run backwards (%.5f)", d);
            CHECK(excess < 0.25 * yawPerStep + 0.002, "yaw change %.5f deg for %d sim step(s), expected %.5f", d, steps, expect);
        }
        prev = a.yawDeg;
        first = false;
        if (steps == 0) ++zeroSteps;
        if (steps > 1) ++multiSteps;
        if (steps > maxSteps) maxSteps = steps;
    }
    CHECK(zeroSteps > 20 && multiSteps >= 1 && maxSteps >= 3, "the pattern must contain 0-step, 2-step and 3-step iterations (%d, %d, max %d)", zeroSteps, multiSteps, maxSteps);
    std::printf("[pacing] %zu iterations, %d with 0 sim steps, %d with 2 or more (max %d); yaw per sim step %.5f deg; worst deviation from steps*rate %.6f deg\n",
                dts.size(), zeroSteps, multiSteps, maxSteps, yawPerStep, worstExcess);
}

// The real-time sim step: exactly 60 frames per second on a sub-ms clock (FrameTimer::frameNs) against the old 16 ms step on the 1 ms
// SDL_GetTicks clock, for a display loop at 60.0 Hz and at 59.94 Hz: iterations at t = (k + phase) * period (+-0.15 ms of swap jitter).
struct StepRun { int odd, steps; };
static StepRun runStep(bool newStep, double periodMs, double phase) {
    uint32_t rng = 12345u;
    auto jitter = [&] { rng = rng * 1664525u + 1013904223u; return (static_cast<double>(rng >> 8) / 16777216.0 - 0.5) * 0.3; };
    FrameTimer ft;
    ft.reset();
    const int N = 3000;   // 50 s
    double tPrev = phase * periodMs;
    uint32_t tickPrev = static_cast<uint32_t>(tPrev);
    StepRun r{0, 0};
    for (int k = 1; k <= N; k++) {
        const double t = (k + phase) * periodMs + jitter();
        const uint32_t tick = static_cast<uint32_t>(t);               // SDL_GetTicks: whole ms
        const int s = newStep ? ft.frameNs(static_cast<int64_t>((t - tPrev) * 1.0e6)) : ft.frame(static_cast<int>(tick - tickPrev));
        tickPrev = tick;
        tPrev = t;
        if (s != 1) r.odd++;
        r.steps += s;
    }
    return r;
}
static void test_sim_step_60hz() {
    for (double phase : {0.0, 0.4, 0.97}) {   // 0 and 0.97 put the loop right on the step boundary
        const StepRun nw = runStep(true, 1000.0 / 60.0, phase), od = runStep(false, 1000.0 / 60.0, phase);
        CHECK(nw.steps >= 2995 && nw.steps <= 3001, "phase %.2f: %d sim frames in 50 s at 60.0 Hz (want 3000)", phase, nw.steps);
        CHECK(nw.odd <= 5, "phase %.2f: %d of 3000 iterations ran 0 or 2 sim frames with the real-time step (old step: %d)", phase, nw.odd, od.odd);
        CHECK(od.steps > 3100 && od.odd > 50, "phase %.2f: the old 16 ms step is the A/B reference: %d frames, %d odd", phase, od.steps, od.odd);
        std::printf("[60 Hz step] phase %.2f: 0/2-step iterations of 3000: real-time step %d, 16 ms step %d; sim frames in 50 s: %d vs %d\n",
                    phase, nw.odd, od.odd, nw.steps, od.steps);
    }
    // a 59.94 Hz display: the sim (60.000 Hz) gains one frame per 1000 iterations, a correction every ~17 s; the old step: one 2-step iteration per ~24
    const StepRun slow = runStep(true, 1000.0 / 59.94, 0.4), slowOld = runStep(false, 1000.0 / 59.94, 0.4);
    CHECK(slow.odd <= 30 && slow.steps >= 3000 && slow.steps <= 3005, "59.94 Hz: %d odd iterations, %d sim frames in 3000 iterations", slow.odd, slow.steps);
    CHECK(slowOld.odd > 3 * slow.odd, "59.94 Hz: the old step is clearly worse (%d vs %d)", slowOld.odd, slow.odd);
    std::printf("[60 Hz step] 59.94 Hz display: %d odd iterations of 3000, %d sim frames in 50 s\n", slow.odd, slow.steps);
    // a 100 ms hitch (the main loop clamps the step to 100 ms) = 6 sim frames, no more
    FrameTimer h;
    CHECK(h.frameNs(100000000) == 6, "100 ms = 6 frames");
}

// The 60 Hz present pacer (platform/frame_pacer.h) against the loop it is for: frames that cost 3..9 ms and iterations that start a little
// after the present returns (0..0.8 ms of wake-up). The paced loop presents on an exact 1/60 s grid, so the wall-clock sim step runs one step
// per iteration; the same loop unpaced (iteration pace = frame cost, 10..22 ms like the Intel HD 4400's measured swap-queue pattern) does not.
struct PaceRun { int odd, steps; double minSpacingMs, maxSpacingMs; };
static PaceRun runPaced(bool paced, int N) {
    uint32_t rng = 777u;
    auto rnd = [&] { rng = rng * 1664525u + 1013904223u; return static_cast<double>(rng >> 8) / 16777216.0; };   // [0,1)
    FramePacer pacer(60);
    FrameTimer ft;
    ft.reset();
    PaceRun r{0, 0, 1.0e9, 0.0};
    int64_t start = 1000000000;        // the iteration start (ns)
    int64_t prevStart = start, prevPresent = 0;
    for (int k = 0; k < N; k++) {
        int64_t present;
        if (paced) {
            const int64_t ready = start + static_cast<int64_t>((3.0 + 6.0 * rnd()) * 1.0e6);   // frame cost 3..9 ms
            present = pacer.schedule(ready);
            start = present + static_cast<int64_t>(0.8e6 * rnd());                          // the next iteration starts just after the present
        } else {
            present = start + static_cast<int64_t>((10.0 + 12.0 * rnd()) * 1.0e6);          // the iteration lasts as long as the frame costs
            start = present;
        }
        if (k > 0) {
            const int s = ft.frameNs(start - prevStart);
            if (s != 1) r.odd++;
            r.steps += s;
            const double sp = static_cast<double>(present - prevPresent) / 1.0e6;
            if (sp < r.minSpacingMs) r.minSpacingMs = sp;
            if (sp > r.maxSpacingMs) r.maxSpacingMs = sp;
        }
        prevStart = start;
        prevPresent = present;
    }
    return r;
}
static void test_frame_pacer() {
    const PaceRun p = runPaced(true, 3000), u = runPaced(false, 3000);
    CHECK(p.odd == 0, "paced loop: %d of 3000 iterations ran 0 or 2 sim steps", p.odd);
    CHECK(p.minSpacingMs > 16.66 && p.maxSpacingMs < 16.68, "paced present spacing %.4f..%.4f ms (want 16.667)", p.minSpacingMs, p.maxSpacingMs);
    CHECK(p.steps >= 2995 && p.steps <= 3000, "paced loop: %d sim steps in 3000 iterations", p.steps);
    CHECK(u.odd > 400, "unpaced reference: %d of 3000 iterations ran 0 or 2 sim steps (the hitch pattern the pacer removes)", u.odd);
    std::printf("[pacer] 0/2-step iterations of 3000: paced %d, unpaced %d; present spacing paced %.4f..%.4f ms, unpaced %.2f..%.2f ms\n", p.odd, u.odd,
                p.minSpacingMs, p.maxSpacingMs, u.minSpacingMs, u.maxSpacingMs);

    const int64_t P = 1000000000 / 60;
    {   // one frame 5 ms late: it goes out at once, the grid stays, the next frame is early by the same 5 ms; nothing after is shifted
        FramePacer q(60);
        int64_t t0 = 5000000000LL;
        const int64_t first = q.schedule(t0);
        CHECK(first == t0, "the first frame goes out at once");
        int64_t slot = t0;
        for (int i = 1; i <= 10; i++) { slot = t0 + (i * 1000000000LL) / 60; CHECK(q.schedule(slot - 2000000) == slot, "on time frame %d", i); }
        const int64_t lateReady = t0 + (11 * 1000000000LL) / 60 + 5000000;
        CHECK(q.schedule(lateReady) == lateReady, "a frame 5 ms late is presented at once");
        const int64_t slot12 = t0 + (12 * 1000000000LL) / 60;
        CHECK(q.schedule(lateReady + 3000000) == slot12, "the next frame is back on the grid (%lld vs %lld)", (long long)(slot12 - lateReady), (long long)P);
    }
    {   // a 150 ms stall re-anchors on the stalled frame: no burst of catch-up presents afterwards
        FramePacer q(60);
        const int64_t t0 = 9000000000LL;
        q.schedule(t0);
        for (int i = 1; i <= 5; i++) q.schedule(t0 + (i * 1000000000LL) / 60 - 1000000);
        const int64_t stall = t0 + 150000000LL;
        CHECK(q.schedule(stall) == stall, "a whole-slot-late frame is presented at once");
        int64_t prev = stall;
        for (int i = 1; i <= 10; i++) {
            const int64_t t = q.schedule(prev + 4000000);
            CHECK(t - prev >= P - 1 && t - prev <= P + 1, "after the stall: spacing %lld ns (want %lld)", (long long)(t - prev), (long long)P);
            prev = t;
        }
    }
    {   // a clock that jumps back, or a grid far ahead of the clock, never waits more than one slot
        FramePacer q(60);
        q.schedule(20000000000LL);
        const int64_t t = q.schedule(10000000000LL);
        CHECK(t == 10000000000LL, "a clock jump back: present at once, got %lld", (long long)t);
    }
    {   // the real clock: 20 presents with no frame cost sit on the 1/60 s grid of the first one (never early against it; machine load only
        // delays a present, and a delayed one is caught up by the next, so the spacing of two presents is not asserted)
        FramePacer q(60);
        std::vector<int64_t> ts;
        for (int i = 0; i < 20; i++) { q.wait(); ts.push_back(FramePacer::nowNs()); }
        int early = 0;
        for (size_t i = 1; i < ts.size(); i++)
            if (ts[i] < ts[0] + (static_cast<int64_t>(i) * 1000000000LL) / 60 - 300000) early++;
        const double total = static_cast<double>(ts.back() - ts.front()) / 1.0e6;
        CHECK(early == 0, "wait(): %d presents earlier than their slot of the first present's grid - 0.3 ms", early);
        // (never early over the whole run; how far a loaded machine overshoots is informational - the pacer cannot promise that, only never to be early)
        CHECK(total >= 19 * 16.6667 - 0.5, "wait(): 19 intervals took %.2f ms, less than the grid's 316.7", total);
        std::printf("[pacer] real clock: 19 intervals took %.2f ms (grid 316.67; machine load only delays)\n", total);
    }
}

int main() {
    test_frame_pacer();
    test_sim_step_60hz();
    test_walk_sampler();
    test_yaw_through_route_join();
    test_pacing_is_not_in_the_pose();
    if (g_fail) {
        std::printf("%d check(s) failed\n", g_fail);
        return 1;
    }
    std::printf("cab_camera_test: all checks passed\n");
    return 0;
}
