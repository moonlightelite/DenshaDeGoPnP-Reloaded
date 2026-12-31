// tests/gfx_grade_stage_test.cpp — stageInfoResult (0x1c4108) and the grade stage driver (initGradeStg 0x1c4318 / procGradeStg 0x1c50c8,
// graphics/grade_stage_init.h) wiring checks: both are defined, no-op cleanly without a session, and the state words follow the
// original's state machine (state 3 shown, exitGradeStg -> state 1 with frame 0x1c, the frame counts down to 0, state 0). The full
// per-frame behaviour (slides, alpha, colour, pages) is in station_result_test.cpp.

#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "graphics/grade_stage_init.h"

using namespace dgf;

static int checks = 0;
#define CHECK(cond) do { \
    if (cond) { ++checks; } \
    else { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); return 1; } \
} while (0)

int main() {
    auto* sif = &stageInfoResult;
    auto* pgs = &procGradeStg;
    auto* igs = &initGradeStg;
    CHECK(sif != nullptr && pgs != nullptr && igs != nullptr);

    // Without a session everything no-ops (no crash).
    stageInfoResult();
    procGradeStg();
    initGradeStg();
    CHECK(nativeGameSession() == nullptr);

    GameState gs{};
    nativeGameSession() = &gs;

    // gradestg.state 0: procGradeStg does nothing.
    procGradeStg();
    CHECK(gs.gradeStgState == 0 && gs.gradeStgFrame == 0);

    // exitGradeStg: state 1, frame 0x1c. The frame counts down one per call (the exit animation) and the call that reaches 0 frees the
    // pools and clears state and frame.
    exitGradeStg();
    CHECK(gs.gradeStgState == 1 && gs.gradeStgFrame == 0x1c);
    procGradeStg();
    CHECK(gs.gradeStgState == 1 && gs.gradeStgFrame == 0x1b);
    gs.gradeStgFrame = 2;
    procGradeStg();
    CHECK(gs.gradeStgState == 1 && gs.gradeStgFrame == 1);
    procGradeStg();
    CHECK(gs.gradeStgState == 0 && gs.gradeStgFrame == 0);
    CHECK(chkGradeStgExec() == false);
    CHECK(chkGradeStgStay() == true);   // state != 3: the original returns 1 (chkGradeStgStay 0x1c5ad4)

    // state 3 counts the frame up (one per call, three at a time once held and aligned): no sprites exist, the call must still be safe.
    gs.gradeStgState = 3;
    gs.gradeStgFrame = 0;
    procGradeStg();
    CHECK(gs.gradeStgFrame == 1);
    gs.resultSkipHeld = true;
    procGradeStg();                      // 1 % 3 != 0: +1
    CHECK(gs.gradeStgFrame == 2);
    gs.gradeStgFrame = 3;
    procGradeStg();                      // 3 % 3 == 0: +3
    CHECK(gs.gradeStgFrame == 6);
    CHECK(chkGradeStgStay() == true);
    gs.gradeStgFrame = 0x2bd;
    CHECK(chkGradeStgStay() == false);
    // sr mode 5 may end at 0x2bd, the panel stays: the original's timeline has gradestg state 3, frame 702 .. 1001 under sr mode 6's key / 300-frame
    // wait; only exitGradeStg starts the fade-out.
    procGradeStg();
    CHECK(gs.gradeStgState == 3 && gs.gradeStgFrame == 0x2be);
    gs.gradeStgFrame = 1001;
    procGradeStg();
    CHECK(gs.gradeStgState == 3 && gs.gradeStgFrame == 1002);
    exitGradeStg();
    CHECK(gs.gradeStgState == 1 && gs.gradeStgFrame == 0x1c);

    nativeGameSession() = nullptr;
    std::printf("gfx_grade_stage_test: %d checks passed\n", checks);
    return 0;
}
