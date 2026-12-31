// taikou_readwait_frame_test.cpp - the __readwait frame of the other trains (taikou_run.h readwaitMoves, procRilTrain 0x1b588c / __readwait 0x1b5524).
//
// __readwait (Ghidra and Binary Ninja): `if (checkTrainReady(train) != 1) return; __disptrain(train); runState = 3;` - the call that finds the model ready runs __disptrain and sets
// runState 3 but does not move the train; the runState-3 move function first runs on the next procRilTrain call. The port moved the train in the frame its model landed, one frame
// early (Yamanote 01 start: the neighbouring E231's train ROI error against the original's picture 4.2 at the HUD-matched swap, 0.48 with the frame consumed).
#include <cstdio>
#include <cstdlib>

#include "assets/map_data.h"
#include "assets/route_loader.h"
#include "gamelogic/taikou_run.h"

using namespace dgf::tkrun;

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); ++failures; } } while (0)

// the frame (1-based age) of the first move for a train whose model lands after `landAfterAge` frames of life (0 = ready from the spawn)
static int firstMoveAge(int landAfterAge) {
    Train t;
    for (int age = 1; age <= 40; ++age) {
        ++t.ageFrames;                                  // moveAll: ++ageFrames
        if (age > landAfterAge) t.modelReady = true;    // the main loop's landing before this frame's step
        if (readwaitMoves(t)) return age;
    }
    return -1;
}

int main() {
    // a model ready before the spawn: the spawn frame consumes __readwait, the first move is age 2 (the earlier behaviour, unchanged)
    CHECK(firstMoveAge(0) == 2, "model ready from the spawn: first move at age 2");
    // a model landing after the spawn frame: ready at age 2 -> that call is __readwait, the first move is age 3 (one frame later than the earlier behaviour: age 2)
    CHECK(firstMoveAge(1) == 3, "model lands at age 2: first move at age 3");
    CHECK(firstMoveAge(5) == 7, "model lands at age 6: first move at age 7");
    // never ready: never moves
    {
        Train t;
        bool moved = false;
        for (int i = 0; i < 50; ++i) {
            ++t.ageFrames;
            moved = moved || readwaitMoves(t);
        }
        CHECK(!moved, "a train whose model never lands never moves");
    }
    std::printf("%s\n", failures ? "FAILED" : "all taikou readwait-frame checks passed");
    return failures ? 1 : 0;
}
