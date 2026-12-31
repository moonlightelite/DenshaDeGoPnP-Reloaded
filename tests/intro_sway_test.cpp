// intro_sway_test.cpp - the "settling eye" of the departure intro is the random cab sway (osc C) and the port has it; DGF_SWAY_TRIGGER_CNT pins its trigger.
//
// Intro camera audit (local/research/intro_camera_2026-11-11.md). The original's GL ring 3296 .. 3303 of `orig_dsd_y01` (Yamanote 01, the dwell after the departure
// intro) shows the cab eye moving 16.5 mm in height and ~34 mm along the view axis over 8 presented frames while the port's fixed-step lane holds one pose. The first merged
// world draw's uMVPMatrix entry [1][3] (the view-space y translation x 2.74738646, the projection's f) of the ring frames, against the port's rest pose, reads
// (published in local/research/vertex_precision_2026-11-11.md section 3, mm of the entry / 2.74738646):  +5.6 +2.3 -1.2 -4.5 -7.4 -9.6 -10.8 -10.9 .
// The entry is the NEGATIVE of the eye height (the view translation is -R * eye; R maps world y to view y), so the eye height against the rest pose is the negated row.
// startMapFunc case 3 (0x1e99e4) fires set_cantrange (0x1dd084: osc C amp = 0x3e051eb8 = 0.13, out = phase = 0) at random and GameViewProc steps the oscillator every tick:
// the port's gameViewSwayStep reproduces the ring with ONE trigger 44 ticks before ring frame 3296 and 5 sim ticks per presented frame (the loaded RPi5 ran about 5
// logic frames per swap): the eye height of osc C is 0.0868 m per unit out (ENGINE_DIVERGENCE V32: the probe's CameraVec0 displacement (0.0845, 0.0868, 0.1543)).
// Also locks DGF_SWAY_TRIGGER_CNT's parser and its effect on startMapFunc case 3 (src/gamelogic/sway_pin.h).
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "gamelogic/game_loop.h"
#include "gamelogic/departure.h"
#include "gamelogic/sway_pin.h"
#include "graphics/game_view.h"

using namespace dgf;

static int g_fail = 0;
#define CHECK(cond, ...) \
    do { \
        if (!(cond)) { \
            std::printf("FAIL %s:%d: ", __FILE__, __LINE__); \
            std::printf(__VA_ARGS__); \
            std::printf("\n"); \
            g_fail++; \
        } \
    } while (0)

// The ring: eye height against the rest pose, mm = -(the published [1][3] difference).
static const double kRingEyeMm[8] = {-5.6, -2.3, 1.2, 4.5, 7.4, 9.6, 10.8, 10.9};
static const int kTriggerToFirstRingFrame = 44;   // ticks between the trigger tick and ring frame 3296 (the fit of the 8 frames: RMS 0.046 mm, 43 / 45 give 0.30 / 0.23 mm)
static const int kTicksPerRingFrame = 5;          // fitted gap (4 / 6 do not fit)
static const double kEyeHeightPerOut = 0.0868;    // m per unit of osc C's output (V32, probe; the port's own model gives 0.0868)

static void test_ring_frames() {
    GameState s;
    s.trainsway.amp2 = 0.13f;      // what set_cantrange stores (0x3e051eb8); out2 = phase2 = 0
    s.trainsway.out2 = 0.0f;
    s.trainsway.phase2 = 0;
    // DGF_CAB_SWAY=1 is set by main(): the draw offset is the oscillator's output
    std::vector<double> eye;   // mm after each tick (index 0 = the trigger tick's own step)
    for (int i = 0; i < 100; ++i) {
        gameViewSwayStep(s);
        eye.push_back(static_cast<double>(s.swayOffset[1]) * kEyeHeightPerOut * 1000.0);
    }
    double se = 0.0, worst = 0.0;
    for (int k = 0; k < 8; ++k) {
        const int tick = kTriggerToFirstRingFrame + kTicksPerRingFrame * k;
        const double d = eye[static_cast<size_t>(tick)] - kRingEyeMm[k];
        se += d * d;
        if (std::fabs(d) > worst) worst = std::fabs(d);
        CHECK(std::fabs(d) < 0.25, "ring frame %d (tick %d): model %.3f mm vs original %.1f mm", k, tick, eye[static_cast<size_t>(tick)], kRingEyeMm[k]);
    }
    const double rms = std::sqrt(se / 8.0);
    CHECK(rms < 0.1, "ring RMS %.3f mm (the published values are rounded to 0.1 mm)", rms);
    // the trigger tick is pinned by the data: one tick earlier or later does not fit
    for (int dt : {-2, -1, 1, 2}) {
        double s2 = 0.0;
        for (int k = 0; k < 8; ++k) {
            const double d = eye[static_cast<size_t>(kTriggerToFirstRingFrame + dt + kTicksPerRingFrame * k)] - kRingEyeMm[k];
            s2 += d * d;
        }
        CHECK(std::sqrt(s2 / 8.0) > 0.2, "a trigger shifted by %d tick(s) must not fit the ring (RMS %.3f mm)", dt, std::sqrt(s2 / 8.0));
    }
    // the ring lies inside the oscillator's first period (amplitude 0.13, no halving): the amplitude is still the constant of set_cantrange at the last ring frame
    CHECK(s.trainsway.amp2 != 0.0f, "after 100 ticks the oscillator has started its second period");
}

static void test_parse() {
    const auto a = swaypin::parseList("12,57;203 9");
    CHECK(a.size() == 4 && a[0] == 12 && a[1] == 57 && a[2] == 203 && a[3] == 9, "parse '12,57;203 9' (%zu entries)", a.size());
    CHECK(swaypin::parseList(nullptr).empty() && swaypin::parseList("").empty() && swaypin::parseList("x").empty(), "empty / null / junk -> no pin");
    CHECK(swaypin::firesIn(a, 57) && !swaypin::firesIn(a, 58), "firesIn");
    CHECK(swaypin::parseList("-3,4").size() == 1, "negative entries are dropped");
}

// startMapFunc case 3 with the pin: set_cantrange fires on exactly the pinned cnt values, whatever getRand(0x80) draws, and nowhere else.
static void test_departure_pin() {
    CHECK(swaypin::active(), "main() set DGF_SWAY_TRIGGER_CNT before the first use");
    GameState st;
    st.gameMode = GameMode::Driver;
    GameLoop loop(st);                       // arms nativeGameSession for the ports (set_cantrange)
    DepartureState dep;
    initStartMap(dep, st.gameMode);
    nativeGameSession()->mapFadeMode = 2;    // fadeInMap(0) reports 0
    dep.staStart = StationStartMode::DoorClose;
    dep.morimoriWait = 0x3b;
    dep.doorchan = -1;
    dep.saveStartNowTime = 100;              // the chime is far away: currentTime 0, w frames from the departure second 100
    st.currentTime = 0;
    std::vector<int> fired;
    for (int tick = 0; tick < 400; ++tick) {
        st.trainsway.amp2 = 0.0f;            // forget the last trigger so each one is seen
        (void)stepDeparture(dep, st, st.gameMode);
        if (st.trainsway.amp2 != 0.0f) {
            CHECK(std::fabs(st.trainsway.amp2 - 0.13f) < 1e-7f && st.trainsway.out2 == 0.0f && st.trainsway.phase2 == 0, "set_cantrange values");
            fired.push_back(dep.cnt);
        }
        if (dep.doorchan != -1) break;
    }
    // the first executed tick has cnt = 2 (StationAnnounce(2), cnt = 2), then 3, 4, ...: the pins 2, 9 and 250 are triggers, 100000 never reached
    CHECK(fired.size() == 3 && fired[0] == 2 && fired[1] == 9 && fired[2] == 250, "pinned triggers fired at cnt: %zu entries (first %d)", fired.size(), fired.empty() ? -1 : fired[0]);
}

int main() {
    // pin: cnt 2 (the entry tick), 9 and 250, plus one that is never reached; set before the first use of swaypin::list()
    setenv("DGF_SWAY_TRIGGER_CNT", "2,9,250,100000", 1);
    setenv("DGF_CAB_SWAY", "1", 1);
    test_parse();
    test_ring_frames();
    test_departure_pin();
    if (g_fail) {
        std::printf("intro_sway_test: %d FAILED\n", g_fail);
        return 1;
    }
    std::printf("intro_sway_test: all passed\n");
    return 0;
}
