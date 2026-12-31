// taikou_read_wait_test.cpp - the other trains' model read lands on a deterministic sim frame in the fixed-step lanes.
//
// The departure intro's hold (startMapFunc 0x1e9968: `checkTaikouRead() == 1 || ++morimori_wait < 0x3c`) lasts until the taikou trains' model read is over
// (__readwait 0x1b5524 / checkTrainReady 0x1b3918). The port decodes on a worker thread; polled by wall time, a cold loaded lane run ended the hold ~65 sim frames
// later than a warm one at the same swap, which shifted the game clock the intro unfreezes (the Osaki gate frame's clock digits and navi speed plate fade phase,
// draw_stream_diff_2026-11-10.md section 10). taikou_read_wait.h makes the landing frame a function of the request frame only.
//
// The test replays the rule against decodes of different durations (counted in sim frames, the quantity the wall time turns into) and against startMapFunc's
// prologue counter (the hold ends on the frame ++morimori_wait reaches 0x3c, counting only the frames the read is over): with the fixed rule the frame the
// intro leaves the hold at is the same for all of them, while the wall-time rule moves with the decode.
#include <cstdio>
#include <vector>

#include "gamelogic/taikou_read_wait.h"

using namespace dgf::tkrun;

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); ++failures; } } while (0)

// One sim-frame loop of the port: the decode thread finishes at sim frame `decodeFrames` (a wall-time artefact: the number of sim frames that elapsed while
// it ran); returns the sim frame the read lands on (the frame modelReady flips) and sets `blocked` when the loop had to wait for the thread.
static int landFrame(int fixedTicks, int launch, int decodeFrames, bool* blocked) {
    *blocked = false;
    for (int tick = launch;; ++tick) {
        const bool done = tick >= launch + decodeFrames;
        switch (readWaitStep(fixedTicks, tick, launch, done)) {
        case ReadStep::Wait: break;
        case ReadStep::Land: return tick;
        case ReadStep::BlockThenLand: *blocked = true; return tick;
        }
        if (tick > launch + 100000) return -1;
    }
}

// startMapFunc's prologue as a frame counter: the hold ends on the frame ++morimori_wait reaches 0x3c, counting only the frames the read is over.
static int holdEndFrame(int landTick, int launch) {
    int wait = 0;
    for (int tick = launch;; ++tick) {
        const bool reading = tick < landTick;
        if (reading) continue;                     // checkTaikouRead() == 1: the counter does not run
        if (++wait >= 0x3c) return tick;
    }
}

int main() {
    // fixed rule (K = 0): the landing frame is the request frame whatever the decode duration; a slow decode is waited for
    {
        bool b = false;
        CHECK(landFrame(0, 100, 0, &b) == 100 && !b, "K=0: a decode that finished at once lands at the request frame");
        CHECK(landFrame(0, 100, 30, &b) == 100 && b, "K=0: a decode that has not finished blocks, lands at the request frame");
        CHECK(landFrame(0, 100, 5000, &b) == 100 && b, "K=0: a very slow decode (a cold lane) lands at the same frame");
    }
    // fixed rule with K ticks: the frame is launch + K for every decode duration; the thread is waited for only when it is slower than K frames
    {
        bool b = false;
        for (int d : {0, 1, 10, 24, 25, 26, 400}) {
            const int f = landFrame(25, 40, d, &b);
            CHECK(f == 65, "K=25: the landing frame is launch + 25 whatever the decode duration");
            CHECK(b == (d > 25), "K=25: blocks only when the decode is slower than the read ticks");
        }
    }
    // the intro hold ends on the same frame for a warm (5 frames) and a cold (70 frames) decode with the fixed rule ...
    {
        bool b = false;
        const int warm = holdEndFrame(landFrame(0, 12, 5, &b), 12);
        const int cold = holdEndFrame(landFrame(0, 12, 70, &b), 12);
        CHECK(warm == cold, "fixed rule: the hold ends on the same sim frame for a warm and a cold decode");
        CHECK(warm == 12 + 0x3c - 1, "fixed rule, K=0: 59 counted frames after the request");
    }
    // ... and moves with the decode under the wall-time rule (the behaviour the fix removes from the fixed-step lanes)
    {
        bool b = false;
        const int warm = holdEndFrame(landFrame(-1, 12, 5, &b), 12);
        const int cold = holdEndFrame(landFrame(-1, 12, 70, &b), 12);
        CHECK(cold - warm == 65, "wall-time rule: the hold ends 65 sim frames later for the cold decode");
    }
    // the environment selection: only a fixed-step run (DGF_FIXED_DT_MS > 0) takes the deterministic rule
    CHECK(readTicksFromEnv(nullptr, nullptr) == -1, "no DGF_FIXED_DT_MS: wall-time landing");
    CHECK(readTicksFromEnv("0", nullptr) == -1, "DGF_FIXED_DT_MS=0: wall-time landing");
    CHECK(readTicksFromEnv("100", nullptr) == kDefaultFixedReadTicks, "DGF_FIXED_DT_MS=100: the default tick count");
    CHECK(readTicksFromEnv("17", "12") == 12, "DGF_TAIKOU_READ_FRAMES overrides the tick count");
    CHECK(readTicksFromEnv("100", "-1") == -1, "DGF_TAIKOU_READ_FRAMES=-1: the natural landing in a fixed-step run");

    if (failures == 0) std::printf("taikou_read_wait_test: all checks passed\n");
    return failures == 0 ? 0 : 1;
}
