// cam_timeline_replay_test.cpp - replays GameViewProc's per-frame cab state (the three sway oscillators 0x1dca7e..0x1dcb04 incl. the speed ratchet, and _addviewcant 0x1dc030)
// against what the ORIGINAL really did, frame by frame and bit by bit.
//
// Source of the data (tests/cam_timeline_replay_data.h): the frame gate's timeline.csv of tools/lane/orig_cam_sync.sh (the original on the RPi5, run cams_c13b, Chuo 13 first leg from Tokyo, 0 .. 66 km/h):
// one row per LOGIC frame, taken at the end of the frame's update step (the entry of ALMaterialImp::BeginProcess 0x2a6d78), i.e. the registers of the picture that frame
// presents - not a probe that reads the live memory while the game runs (tools/lane/orig_physics_probe.sh CAM=1, whose reads tear: tests/addviewcant_replay_test.cpp has to
// tolerate two-step pairs). Floats are written as hexadecimal float literals of the exact float32 values (the gate prints 9 digits). tools/lane/cam_timeline_to_header.py cuts the blocks.
//
// Per pair of consecutive frames (row k -> row k+1) the replay sets the port's state to row k, feeds the frame's own inputs (_RunMove, the branch-point flag gamese_lowerneeds+0x1c,
// the getRand(2) draw read back from the cnt step: cnt(k+1) = cnt(k) + 1 + draw) and runs what GameViewProc does in that order: the sway block (the ratchet
// `trainsway = max(trainsway, min(max(|_RunMove * 216| - 40, 0), 30) * 0.001)` and the three oscillators, game_view.h gameViewSwayBlock), then `_addviewcant`
// (native_ports.h addViewCantStep). Every register of row k+1 (oscillator amplitude / out / phase, ril_point, cant_comprange, cnt, cycle, addviewcant, comp_addviewcant) must equal
// the port's result bit for bit.
// What the series does NOT exercise: oscillators B and C (their amplitudes stay 0 in this stretch: no boarding sway, no `set_cantrange`), the branch-point seed (g1c stays 0), and
// the _ViewCant cant EMA (the route has no cant here: vcant = 0 in every frame); `tests/addviewcant_replay_test.cpp` covers the seeds from the older probe series.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "graphics/game_view.h"
#include "cam_timeline_replay_data.h"

using namespace dgf;

static int g_fail = 0;
#define CHECK(cond, ...) \
    do { \
        if (!(cond)) { \
            if (g_fail < 40) { std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } \
            g_fail++; \
        } \
    } while (0)

static uint32_t bits(float f) {
    uint32_t u;
    std::memcpy(&u, &f, 4);
    return u;
}
// Distance in float ulps (same sign). The wave value `addviewcant` is getSinCurveValue's sin() of the platform's libm: the ORIGINAL's libm (armhf glibc, the RPi5 lane) is reproduced bit for bit,
// a different libm (MinGW / macOS x86) differs in the last bit of a few samples (Windows PC: 19 of 934 pairs, all 1 ulp), and comp_addviewcant (the EMA of the wave) carries that along. Every
// other register (oscillator amplitude / out / phase, ril_point, cant_comprange, cnt, cycle) is compared bit for bit on every host.
static long ulpDiff(float a, float b) {
    const int32_t ia = static_cast<int32_t>(bits(a)), ib = static_cast<int32_t>(bits(b));
    if ((ia < 0) != (ib < 0)) return (a == b) ? 0 : 1000000;
    return std::labs(static_cast<long>(ia) - static_cast<long>(ib));
}

int main() {
    // the replay always draws its own sway / rocking terms (the policy only decides what reaches the draw)
    int pairs = 0, withDraw = 0, oscMoved = 0, seeds = 0, valExact = 0, compExact = 0;
    for (int i = 0; i + 1 < kCamRowCount; i++) {
        const CamRow& a = kCamRows[i];
        const CamRow& b = kCamRows[i + 1];
        if (a.L < 0 || b.L < 0) continue;            // block break
        if (b.L != a.L + 1) continue;                // only consecutive logic frames
        if (a.vt != 0 || b.vt != 0) continue;        // the cab (native ViewType 0) only
        const int step = b.acnt - a.acnt;            // 1 + the getRand(2) != 0 draw
        if (step != 1 && step != 2) continue;        // (a frame whose cnt did not step: the pause path)
        GameState s;
        s.viewTypeNative = 0;
        s.trainsway.sway = a.amp1; s.trainsway.out1 = a.out1; s.trainsway.phase1 = a.ph1;
        s.trainsway.amp3 = a.amp3; s.trainsway.out3 = a.out3; s.trainsway.phase3 = a.ph3;
        s.trainsway.amp2 = a.amp2; s.trainsway.out2 = a.out2; s.trainsway.phase2 = a.ph2;
        s.addviewcantRilPoint = a.ril;
        s.addviewcantCantRange = a.crange;
        s.addviewcantCnt = a.acnt;
        s.addviewcantCycle = a.acyc;
        s.addviewcantVal = a.aval;
        s.addviewcantComp = a.acomp;
        s.train.runMove = b.runmove;                 // ttTrainGo has already moved the train when GameViewProc runs (GameTask 0x1e718c): this frame's _RunMove
        gameViewSwayBlock(s);
        addViewCantStep(s, b.runmove, b.g1c, step == 2);
        pairs++;
        if (step == 2) withDraw++;
        if (a.out1 != b.out1 || a.out3 != b.out3 || a.out2 != b.out2) oscMoved++;
        if (a.g1c == 0 && b.g1c == 1) seeds++;
        const int L = b.L;
        CHECK(bits(s.trainsway.sway) == bits(b.amp1), "L=%d osc A amp %g vs %g", L, s.trainsway.sway, b.amp1);
        CHECK(bits(s.trainsway.out1) == bits(b.out1), "L=%d osc A out %g vs %g", L, s.trainsway.out1, b.out1);
        CHECK(s.trainsway.phase1 == b.ph1, "L=%d osc A phase %d vs %d", L, s.trainsway.phase1, b.ph1);
        CHECK(bits(s.trainsway.amp3) == bits(b.amp3), "L=%d osc B amp %g vs %g", L, s.trainsway.amp3, b.amp3);
        CHECK(bits(s.trainsway.out3) == bits(b.out3), "L=%d osc B out %g vs %g", L, s.trainsway.out3, b.out3);
        CHECK(s.trainsway.phase3 == b.ph3, "L=%d osc B phase %d vs %d", L, s.trainsway.phase3, b.ph3);
        CHECK(bits(s.trainsway.amp2) == bits(b.amp2), "L=%d osc C amp %g vs %g", L, s.trainsway.amp2, b.amp2);
        CHECK(bits(s.trainsway.out2) == bits(b.out2), "L=%d osc C out %g vs %g", L, s.trainsway.out2, b.out2);
        CHECK(s.trainsway.phase2 == b.ph2, "L=%d osc C phase %d vs %d", L, s.trainsway.phase2, b.ph2);
        CHECK(s.addviewcantRilPoint == b.ril, "L=%d ril_point %d vs %d", L, s.addviewcantRilPoint, b.ril);
        CHECK(bits(s.addviewcantCantRange) == bits(b.crange), "L=%d cant_comprange %g vs %g", L, s.addviewcantCantRange, b.crange);
        CHECK(s.addviewcantCnt == b.acnt, "L=%d cnt %d vs %d", L, s.addviewcantCnt, b.acnt);
        CHECK(s.addviewcantCycle == b.acyc, "L=%d cycle %d vs %d", L, s.addviewcantCycle, b.acyc);
        if (bits(s.addviewcantVal) == bits(b.aval)) valExact++;
        if (bits(s.addviewcantComp) == bits(b.acomp)) compExact++;
#if defined(__arm__)
        // the original's own platform (armhf glibc libm): bit for bit
        CHECK(ulpDiff(s.addviewcantVal, b.aval) == 0, "L=%d addviewcant %.9g vs %.9g", L, s.addviewcantVal, b.aval);
        CHECK(ulpDiff(s.addviewcantComp, b.acomp) == 0, "L=%d comp_addviewcant %.9g vs %.9g", L, s.addviewcantComp, b.acomp);
#else
        CHECK(ulpDiff(s.addviewcantVal, b.aval) <= 2, "L=%d addviewcant %.9g vs %.9g", L, s.addviewcantVal, b.aval);
        CHECK(ulpDiff(s.addviewcantComp, b.acomp) <= 4, "L=%d comp_addviewcant %.9g vs %.9g", L, s.addviewcantComp, b.acomp);
#endif
    }
    std::printf("cam_timeline_replay_test: %d frame pairs replayed (%d with the extra cnt step, %d with a moving oscillator, %d branch seeds); addviewcant bit-exact in %d, comp_addviewcant in %d\n", pairs, withDraw, oscMoved, seeds, valExact, compExact);
    CHECK(pairs >= 100, "the embedded series is long enough (%d pairs)", pairs);
    if (g_fail) {
        std::printf("cam_timeline_replay_test: %d FAILURES\n", g_fail);
        return 1;
    }
    std::printf("cam_timeline_replay_test: all passed\n");
    return 0;
}
