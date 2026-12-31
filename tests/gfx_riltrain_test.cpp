// tests/gfx_riltrain_test.cpp — the procRilTrain (0x1b588c) per-frame
// "other-train" dispatcher port test.
//
// The dispatcher walks the 3 _riltrain instances (the runState gate, the
// GameCondition bit-1 gate, the windowSetTrain args, the moveF handler
// dispatch by runState+2, and the procTrainModel tail call). The test pins the
// instances + GameCondition, installs the moveF handlers, and verifies the
// byte-exact routing: which windowSetTrain args, which handler per runState
// (1-5 -> moveF[3]-[7]), and the procTrainModel tail call.
//
// Run: ctest --test-dir build -R gfx_riltrain_test --output-on-failure

#include "../src/graphics/riltrain.h"
#include "../src/gamelogic/game_loop.h"
#include "../src/gamelogic/native_ports.h"  // the 5 real moveF handlers + checkTrainReady/onTrain/offTrain
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>

using namespace dgf::gfx;

static int g_fails = 0;
static void check(bool cond, const char* fmt, ...) {
    if (cond) return;
    va_list ap;
    va_start(ap, fmt);
    std::fprintf(stderr, "FAIL: ");
    std::vfprintf(stderr, fmt, ap);
    std::fprintf(stderr, "\n");
    va_end(ap);
    ++g_fails;
}
#define CHECK(cond, ...) check(cond, __VA_ARGS__)

// The fake moveF handlers (record which handler was called, per table entry).
static int g_handlerCalls[8] = {};
static void fakeHandler3(RilTrain*) { ++g_handlerCalls[3]; }
static void fakeHandler4(RilTrain*) { ++g_handlerCalls[4]; }
static void fakeHandler5(RilTrain*) { ++g_handlerCalls[5]; }
static void fakeHandler6(RilTrain*) { ++g_handlerCalls[6]; }
static void fakeHandler7(RilTrain*) { ++g_handlerCalls[7]; }

// The fake windowSetTrain + procTrainModel seams (record the calls).
static int g_winCalls = 0;
static int g_winIndex = 0;
static float g_winSpeed = 0.0f;
static void fakeWindowSetTrain(int index, float speed) {
    ++g_winCalls;
    g_winIndex = index;
    g_winSpeed = speed;
}
static int g_procTrainModelCalls = 0;
static void fakeProcTrainModel() { ++g_procTrainModelCalls; }
// The fake __disptrain + moveFunc seams (record the calls).
static int g_disptrainCalls = 0;
static int g_disptrainIndex = 0;
static RilTrain* g_disptrainRt = nullptr;
static void fakeDisptrain(int index, RilTrain* rt) {
    ++g_disptrainCalls;
    g_disptrainIndex = index;
    g_disptrainRt = rt;
}
static int g_moveCalls = 0;
static RilTrain* g_moveRt = nullptr;
static void fakeRilTrainMove(RilTrain* rt) {
    ++g_moveCalls;
    g_moveRt = rt;
}

// Reset the instances + seams + handler table + recording between cases.
static void resetAll() {
    for (auto& rt : riltrainInstances()) rt = RilTrain{};
    for (auto& f : moveFTable()) f = nullptr;
    s_windowSetTrain = nullptr;
    s_procTrainModel = nullptr;
    s_gameCondition = 0;
    s_disptrain = nullptr;
    s_riltrainMove = nullptr;
    for (auto& c : g_handlerCalls) c = 0;
    g_winCalls = 0; g_winIndex = 0; g_winSpeed = 0.0f;
    g_procTrainModelCalls = 0;
    g_disptrainCalls = 0; g_disptrainIndex = 0; g_disptrainRt = nullptr;
    g_moveCalls = 0; g_moveRt = nullptr;
    clearRilTrainLog();
}

// Bit-exact float comparison (the port + this test use the same FMA order, so
// the results are bit-identical under -ffp-contract=off).
static bool floatBitEqual(float a, float b) {
    uint32_t ua, ub;
    std::memcpy(&ua, &a, 4);
    std::memcpy(&ub, &b, 4);
    return ua == ub;
}

int main() {
    // ---- Case 1: all runStates 0 -> no windowSetTrain, no dispatch, the
    //      procTrainModel tail call is still made exactly once. ----
    {
        resetAll();
        s_procTrainModel = fakeProcTrainModel;
        procRilTrain();
        CHECK(windowSetTrainLog().size() == 0, "case 1: no windowSetTrain (got %zu)", windowSetTrainLog().size());
        CHECK(dispatchLog().size() == 0, "case 1: no dispatch (got %zu)", dispatchLog().size());
        CHECK(procTrainModelCount() == 1, "case 1: procTrainModel tail call once (got %d)", procTrainModelCount());
        CHECK(g_procTrainModelCalls == 1, "case 1: the seam procTrainModel called once (got %d)", g_procTrainModelCalls);
    }

    // ---- Case 2: instance 0 runState 1, GameCondition bit 1 clear -> the
    //      windowSetTrain path (index + the exact speed) + the moveF[3] handler. ----
    {
        resetAll();
        auto& inst = riltrainInstances();
        inst[0].runState = 1;
        inst[0].index = 42;
        inst[0].negTrainId = 7;
        inst[0].speed = 9.0f;
        s_gameCondition = 0;  // bit 1 clear
        moveFTable()[3] = fakeHandler3;
        s_windowSetTrain = fakeWindowSetTrain;
        s_procTrainModel = fakeProcTrainModel;
        procRilTrain();
        CHECK(windowSetTrainLog().size() == 1, "case 2: one windowSetTrain (got %zu)", windowSetTrainLog().size());
        if (windowSetTrainLog().size() == 1) {
            CHECK(windowSetTrainLog()[0].index == 42, "case 2: windowSetTrain index 42 (got %d)", windowSetTrainLog()[0].index);
            // speed * (1/9) * (float)negTrainId — the SAME two-multiply order
            // as the port (9.0f * (1/9) * 7.0f, not folded to 7.0f).
            float expect = 9.0f * kSpeedScale;
            expect = expect * 7.0f;
            CHECK(floatBitEqual(windowSetTrainLog()[0].speed, expect),
                  "case 2: windowSetTrain speed (got 0x%X, want 0x%X)",
                  *reinterpret_cast<uint32_t*>(&windowSetTrainLog()[0].speed),
                  *reinterpret_cast<uint32_t*>(&expect));
        }
        CHECK(g_winCalls == 1, "case 2: the seam windowSetTrain called once (got %d)", g_winCalls);
        CHECK(g_winIndex == 42, "case 2: seam windowSetTrain index 42 (got %d)", g_winIndex);
        CHECK(floatBitEqual(g_winSpeed, windowSetTrainLog().empty() ? 0.0f : windowSetTrainLog()[0].speed),
              "case 2: seam windowSetTrain speed matches the log");
        CHECK(dispatchLog().size() == 1, "case 2: one dispatch (got %zu)", dispatchLog().size());
        if (dispatchLog().size() == 1) {
            CHECK(dispatchLog()[0].instance == 0, "case 2: dispatch instance 0 (got %d)", dispatchLog()[0].instance);
            CHECK(dispatchLog()[0].runState == 1, "case 2: dispatch runState 1 (got %d)", dispatchLog()[0].runState);
            CHECK(dispatchLog()[0].handler == fakeHandler3, "case 2: dispatch handler is moveF[3]");
        }
        CHECK(g_handlerCalls[3] == 1, "case 2: moveF[3] handler called once (got %d)", g_handlerCalls[3]);
        CHECK(procTrainModelCount() == 1, "case 2: procTrainModel tail call once (got %d)", procTrainModelCount());
    }

    // ---- Case 3: instance 0 runState 1, GameCondition bit 1 SET (PAUSE) ->
    //      no windowSetTrain, but the moveF[3] handler is still dispatched. ----
    {
        resetAll();
        auto& inst = riltrainInstances();
        inst[0].runState = 1;
        inst[0].index = 5;
        inst[0].negTrainId = 3;
        inst[0].speed = 4.0f;
        s_gameCondition = 0x2;  // bit 1 set (PAUSE)
        moveFTable()[3] = fakeHandler3;
        s_windowSetTrain = fakeWindowSetTrain;
        s_procTrainModel = fakeProcTrainModel;
        procRilTrain();
        CHECK(windowSetTrainLog().size() == 0, "case 3: no windowSetTrain when PAUSE set (got %zu)", windowSetTrainLog().size());
        CHECK(g_winCalls == 0, "case 3: the seam windowSetTrain not called (got %d)", g_winCalls);
        CHECK(dispatchLog().size() == 1, "case 3: one dispatch (got %zu)", dispatchLog().size());
        CHECK(g_handlerCalls[3] == 1, "case 3: moveF[3] handler still called (got %d)", g_handlerCalls[3]);
        CHECK(procTrainModelCount() == 1, "case 3: procTrainModel tail call once (got %d)", procTrainModelCount());
    }

    // ---- Case 4: all 3 instances runState 1,2,3 -> 3 dispatches (handlers
    //      moveF[3],[4],[5]) + 3 windowSetTrain calls + one procTrainModel. ----
    {
        resetAll();
        auto& inst = riltrainInstances();
        inst[0].runState = 1; inst[0].index = 1; inst[0].negTrainId = 1; inst[0].speed = 9.0f;
        inst[1].runState = 2; inst[1].index = 2; inst[1].negTrainId = 2; inst[1].speed = 9.0f;
        inst[2].runState = 3; inst[2].index = 3; inst[2].negTrainId = 3; inst[2].speed = 9.0f;
        s_gameCondition = 0;
        moveFTable()[3] = fakeHandler3;
        moveFTable()[4] = fakeHandler4;
        moveFTable()[5] = fakeHandler5;
        s_windowSetTrain = fakeWindowSetTrain;
        s_procTrainModel = fakeProcTrainModel;
        procRilTrain();
        CHECK(dispatchLog().size() == 3, "case 4: three dispatches (got %zu)", dispatchLog().size());
        if (dispatchLog().size() == 3) {
            CHECK(dispatchLog()[0].instance == 0 && dispatchLog()[0].runState == 1, "case 4: dispatch 0 (runState 1)");
            CHECK(dispatchLog()[1].instance == 1 && dispatchLog()[1].runState == 2, "case 4: dispatch 1 (runState 2)");
            CHECK(dispatchLog()[2].instance == 2 && dispatchLog()[2].runState == 3, "case 4: dispatch 2 (runState 3)");
            CHECK(dispatchLog()[0].handler == fakeHandler3, "case 4: handler 0 is moveF[3]");
            CHECK(dispatchLog()[1].handler == fakeHandler4, "case 4: handler 1 is moveF[4]");
            CHECK(dispatchLog()[2].handler == fakeHandler5, "case 4: handler 2 is moveF[5]");
        }
        CHECK(g_handlerCalls[3] == 1 && g_handlerCalls[4] == 1 && g_handlerCalls[5] == 1,
              "case 4: handlers 3,4,5 each called once (got %d,%d,%d)", g_handlerCalls[3], g_handlerCalls[4], g_handlerCalls[5]);
        CHECK(windowSetTrainLog().size() == 3, "case 4: three windowSetTrain (got %zu)", windowSetTrainLog().size());
        CHECK(g_winCalls == 3, "case 4: the seam windowSetTrain called 3x (got %d)", g_winCalls);
        CHECK(procTrainModelCount() == 1, "case 4: procTrainModel tail call once (got %d)", procTrainModelCount());
    }

    // ---- Case 5: the runState routing maps 1-5 -> moveF[3]-[7] (the full
    //      handler range). ----
    {
        for (int rs = 1; rs <= 5; ++rs) {
            resetAll();
            riltrainInstances()[0].runState = rs;
            s_gameCondition = 0x2;  // suppress windowSetTrain (focus on the routing)
            s_procTrainModel = fakeProcTrainModel;
            RilTrainFn fh = nullptr;
            switch (rs + 2) {
                case 3: fh = fakeHandler3; break;
                case 4: fh = fakeHandler4; break;
                case 5: fh = fakeHandler5; break;
                case 6: fh = fakeHandler6; break;
                case 7: fh = fakeHandler7; break;
                default: break;
            }
            moveFTable()[rs + 2] = fh;
            procRilTrain();
            CHECK(dispatchLog().size() == 1, "case 5: rs %d: one dispatch (got %zu)", rs, dispatchLog().size());
            if (dispatchLog().size() == 1) {
                CHECK(dispatchLog()[0].runState == rs, "case 5: rs %d: dispatch runState %d (got %d)", rs, rs, dispatchLog()[0].runState);
                CHECK(dispatchLog()[0].handler == fh, "case 5: rs %d: handler is moveF[%d]", rs, rs + 2);
            }
        }
    }

    // ---- Case 6: a NULL handler (no function bound for the runState) -> no
    //      handler call, but the dispatch is still recorded. ----
    {
        resetAll();
        riltrainInstances()[0].runState = 2;  // moveF[4], which is NULL (not bound)
        s_gameCondition = 0x2;
        s_procTrainModel = fakeProcTrainModel;
        procRilTrain();
        CHECK(dispatchLog().size() == 1, "case 6: one dispatch (got %zu)", dispatchLog().size());
        if (dispatchLog().size() == 1) {
            CHECK(dispatchLog()[0].handler == nullptr, "case 6: handler is null (not bound)");
        }
        CHECK(g_handlerCalls[4] == 0, "case 6: no handler call (got %d)", g_handlerCalls[4]);
        CHECK(procTrainModelCount() == 1, "case 6: procTrainModel tail call once (got %d)", procTrainModelCount());
    }

    // ---- Case 7: a NEGATIVE negTrainId -> the SIGNED vcvt.f32.s32
    //      conversion (an unsigned cast would produce a huge positive float,
    //      not the small negative value — this is what "neg" in negTrainId
    //      means, and the 0x1b5936 vcvt.f32.s32 is a signed op). ----
    {
        resetAll();
        auto& inst = riltrainInstances();
        inst[0].runState = 1;
        inst[0].index = 11;
        inst[0].negTrainId = -7;  // negative
        inst[0].speed = 9.0f;
        s_gameCondition = 0;
        s_windowSetTrain = fakeWindowSetTrain;
        s_procTrainModel = fakeProcTrainModel;
        procRilTrain();
        CHECK(windowSetTrainLog().size() == 1, "case 7: one windowSetTrain (got %zu)", windowSetTrainLog().size());
        if (windowSetTrainLog().size() == 1) {
            // speed * (1/9) * (float)(int32_t)(-7) — the SIGNED conversion.
            float expect = 9.0f * kSpeedScale;
            expect = expect * static_cast<float>(-7);
            CHECK(floatBitEqual(windowSetTrainLog()[0].speed, expect),
                  "case 7: signed negTrainId speed (got 0x%X, want 0x%X)",
                  *reinterpret_cast<uint32_t*>(&windowSetTrainLog()[0].speed),
                  *reinterpret_cast<uint32_t*>(&expect));
            // The signed result is negative (an unsigned cast would be positive).
            CHECK(windowSetTrainLog()[0].speed < 0.0f,
                  "case 7: signed conversion is negative (got %f)", windowSetTrainLog()[0].speed);
            // The small negative value (~-7), not the huge unsigned value
            // (4294967289.0f) an unsigned cast would produce.
            CHECK(windowSetTrainLog()[0].speed > -100.0f,
                  "case 7: the value is the small negative (~-7), not the huge unsigned (got %f)",
                  windowSetTrainLog()[0].speed);
        }
        CHECK(procTrainModelCount() == 1, "case 7: procTrainModel tail call once (got %d)", procTrainModelCount());
    }

    // ---- Case 8: a NEGATIVE runState (corrupted) -> the guard (1<=rs<=5)
    //      keeps it out of the handler range: no moveF entry [0]/[1] index,
    //      no handler call, but the dispatch is still recorded (fn = null). ----
    {
        resetAll();
        auto& inst = riltrainInstances();
        inst[0].runState = -1;  // corrupted negative runState
        inst[0].index = 3;
        inst[0].negTrainId = 2;
        inst[0].speed = 9.0f;
        s_gameCondition = 0x2;  // suppress windowSetTrain (focus on the guard)
        // Bind the moveMode-direct entries [0]/[1] so we can prove they are
        // NOT indexed by a negative runState.
        moveFTable()[0] = fakeHandler3;  // stand-in for entry [0]
        moveFTable()[1] = fakeHandler4;  // stand-in for entry [1]
        s_procTrainModel = fakeProcTrainModel;
        procRilTrain();
        CHECK(dispatchLog().size() == 1, "case 8: one dispatch (got %zu)", dispatchLog().size());
        if (dispatchLog().size() == 1) {
            CHECK(dispatchLog()[0].runState == -1, "case 8: dispatch runState -1 (got %d)", dispatchLog()[0].runState);
            CHECK(dispatchLog()[0].handler == nullptr, "case 8: no handler (guard keeps it out of range)");
        }
        CHECK(g_handlerCalls[3] == 0 && g_handlerCalls[4] == 0,
              "case 8: entries [0]/[1] not indexed by a negative runState (got %d,%d)",
              g_handlerCalls[3], g_handlerCalls[4]);
        CHECK(procTrainModelCount() == 1, "case 8: procTrainModel tail call once (got %d)", procTrainModelCount());
    }

    // ---- Case 9: the 5 run-state handlers (the byte-exact ports). ----
    // Bind the real handlers + the __disptrain/moveFunc seams; verify the
    // byte-exact behavior of each handler (the __disptrain call, the moveFunc
    // call, the runState transition, the +0x30 clear).
    {
        resetAll();
        s_disptrain = fakeDisptrain;
        s_riltrainMove = fakeRilTrainMove;
        BindMoveFTable(&dgf::__readwait, &dgf::__on, &dgf::__exist, &dgf::__stop, &dgf::__off);

        // __readwait (runState 1): checkTrainReady != 1 -> no __disptrain, no
        // runState change. checkTrainReady returns 0 here (nativeGameSession is
        // null in the test), so the handler returns early.
        g_moveCalls = 0; g_disptrainCalls = 0;
        RilTrain& rt = riltrainInstances()[0];
        rt.index = 42;
        rt.runState = 1;
        moveFTable()[3](&rt);
        CHECK(g_disptrainCalls == 0, "case 9a: __readwait: no __disptrain (checkTrainReady != 1)");
        CHECK(rt.runState == 1, "case 9a: __readwait: runState unchanged");

        // __on (runState 2): moveFunc + __disptrain + onTrain + runState = 3 +
        // +0x30 = 0. (onTrain is a no-op in the test — trainRow is null.)
        g_moveCalls = 0; g_disptrainCalls = 0;
        rt = RilTrain{};
        rt.index = 7;
        rt.runState = 2;
        rt.moveFunc = 0x12345678;
        rt.pad30 = 0xdeadbeef;
        moveFTable()[4](&rt);
        CHECK(g_moveCalls == 1, "case 9b: __on: moveFunc called once (got %d)", g_moveCalls);
        CHECK(g_disptrainCalls == 1, "case 9b: __on: __disptrain called once (got %d)", g_disptrainCalls);
        CHECK(g_disptrainIndex == 7, "case 9b: __on: __disptrain index 7 (got %d)", g_disptrainIndex);
        CHECK(g_disptrainRt == &rt, "case 9b: __on: __disptrain riltrain is the instance");
        CHECK(rt.runState == 3, "case 9b: __on: runState 3 (got %d)", rt.runState);
        CHECK(rt.pad30 == 0, "case 9b: __on: +0x30 cleared (got 0x%x)", rt.pad30);

        // __exist (runState 3): moveFunc + __disptrain + pendingState != 0 ->
        // runState = pendingState, +0x2c = 0, +0x30 = 0.
        g_moveCalls = 0; g_disptrainCalls = 0;
        rt = RilTrain{};
        rt.index = 9;
        rt.runState = 3;
        rt.moveFunc = 0x12345678;
        rt.pendingState = 5;
        rt.pad30 = 0xdeadbeef;
        moveFTable()[5](&rt);
        CHECK(g_moveCalls == 1, "case 9c: __exist: moveFunc called once (got %d)", g_moveCalls);
        CHECK(g_disptrainCalls == 1, "case 9c: __exist: __disptrain called once (got %d)", g_disptrainCalls);
        CHECK(rt.runState == 5, "case 9c: __exist: runState = pendingState (got %d)", rt.runState);
        CHECK(rt.pendingState == 0, "case 9c: __exist: +0x2c cleared");
        CHECK(rt.pad30 == 0, "case 9c: __exist: +0x30 cleared");

        // __stop (runState 4): __disptrain (NO moveFunc) + pendingState == 0 ->
        // no runState change.
        g_moveCalls = 0; g_disptrainCalls = 0;
        rt = RilTrain{};
        rt.index = 3;
        rt.runState = 4;
        rt.moveFunc = 0x12345678;
        rt.pendingState = 0;
        rt.pad30 = 0xdeadbeef;
        moveFTable()[6](&rt);
        CHECK(g_moveCalls == 0, "case 9d: __stop: no moveFunc (got %d)", g_moveCalls);
        CHECK(g_disptrainCalls == 1, "case 9d: __stop: __disptrain called once (got %d)", g_disptrainCalls);
        CHECK(rt.runState == 4, "case 9d: __stop: runState unchanged (pendingState 0)");
        CHECK(rt.pad30 == 0xdeadbeef, "case 9d: __stop: +0x30 unchanged (pendingState 0)");

        // __off (runState 5): moveFunc + __disptrain + offTrain + runState = 3 +
        // +0x30 = 0.
        g_moveCalls = 0; g_disptrainCalls = 0;
        rt = RilTrain{};
        rt.index = 11;
        rt.runState = 5;
        rt.moveFunc = 0x12345678;
        rt.pad30 = 0xdeadbeef;
        moveFTable()[7](&rt);
        CHECK(g_moveCalls == 1, "case 9e: __off: moveFunc called once (got %d)", g_moveCalls);
        CHECK(g_disptrainCalls == 1, "case 9e: __off: __disptrain called once (got %d)", g_disptrainCalls);
        CHECK(rt.runState == 3, "case 9e: __off: runState 3 (got %d)", rt.runState);
        CHECK(rt.pad30 == 0, "case 9e: __off: +0x30 cleared");

        // moveFunc == 0 -> no moveFunc call (the guard).
        g_moveCalls = 0; g_disptrainCalls = 0;
        rt = RilTrain{};
        rt.index = 1;
        rt.runState = 2;
        rt.moveFunc = 0;
        moveFTable()[4](&rt);
        CHECK(g_moveCalls == 0, "case 9f: __on: moveFunc == 0 -> no moveFunc (got %d)", g_moveCalls);
        CHECK(g_disptrainCalls == 1, "case 9f: __on: __disptrain still called (got %d)", g_disptrainCalls);
    }

    if (g_fails == 0) {
        std::printf("gfx_riltrain_test: all checks passed\n");
        return 0;
    }
    std::printf("%d gfx_riltrain_test failures\n", g_fails);
    return 1;
}
