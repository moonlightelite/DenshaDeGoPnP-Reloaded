// src/graphics/riltrain.h — the _riltrain per-train run-state struct + the
// procRilTrain (0x1b588c) per-frame "other-train" dispatcher.
//
// The original's procRilTrain is the per-frame other-train process: for each
// of the 3 _riltrain instances (base 0x6d1618, 0x6d168c, 0x6d1700; 0x74-byte
// stride), gate on runState (+0x28, nonzero) and GameCondition bit 1 (the
// 0x6d74cc global, must be CLEAR); when the gate passes, call
// windowSetTrain(index, speed * (1/9) * (float)negTrainId); then dispatch the
// run-state handler via the shared 8-entry moveF table (base 0x425028)
// indexed by runState+2; finally tail-call procTrainModel (0x1b4a8c) exactly
// once, after the 3-instance loop.
//
// Source of truth: Ghidra program `dgf`. The field offsets are pinned to the
// procRilTrain disassembly (the gate load at +0x28 and the windowSetTrain arg
// loads at +0x00/+0x04/+0x10) and by checkRTFreeReady (0x1b5865), which reads
// the 3 runStates at 0x6d1640/0x6d16b4/0x6d1728 (= base + 0x28). The moveFunc
// offset (+0x0c, a function pointer called as code) is confirmed by the __on
// handler (0x1b5369), whose decompile is `(*param_1->moveFunc)()`. The moveF
// table entries (0x425028) and the 1/9 scale literal (0x3de38e39) are read
// from the binary.
//
// The moveF handlers (the 5 real run-state update functions at entries
// [3]-[7]) and the index/negTrainId/speed fields are populated by entryRilTrain
// (0x1b5774) + the handler ports (to be ported). Until then the handlers are
// null (no-op) and the port exercises the runState routing (gate + handler
// selection) + the windowSetTrain args + the procTrainModel tail call. Every
// dispatch is recorded (windowSetTrainLog / dispatchLog / procTrainModelCount)
// so the byte-exact routing is testable in isolation.

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>
#include "../assets/map_data.h"   // RoutePosition (the ROUTE_POS mirror)

namespace dgf {
namespace gfx {

// The original's _riltrain (0x74 = 116 bytes, 3 instances at 0x6d1618/
// 0x6d168c/0x6d1700). Every mapped field is pinned to its source offset below;
// the reserved words keep the exact stride on any host.
struct RilTrain {
    uint32_t index = 0;              // +0x00 windowSetTrain / __disptrain index
    int32_t negTrainId = 0;          // +0x04 windowSetTrain scale (negated train id; vcvt.f32.s32)
    int32_t moveMode = 0;            // +0x08 (entryRilTrain param_6, the moveF selector)
    uint32_t moveFunc = 0;           // +0x0c code* (called as a function by the handlers)
    float speed = 0.0f;              // +0x10 windowSetTrain speed
    float posParamA = 0.0f;          // +0x14 (entryRilTrain param_7)
    float posParamB = 0.0f;          // +0x18 (entryRilTrain param_8 * 0x3b97b425 = 0.004629629)
    float cumDist = 0.0f;            // +0x1c (entry zeroed)
    uint32_t gap20 = 0;              // +0x20 (the __disptrain packet word:
                                     //   0x48f42400 = '$','$',-0x0c,'H')
    float accelPhase = 0.0f;         // +0x24 (entry zeroed)
    int32_t runState = 0;            // +0x28 the gate field (0 = idle; 1-5 = run states)
    int32_t pendingState = 0;        // +0x2c the pending run-state (__exist/__stop)
    uint32_t pad30 = 0;              // +0x30 the +0x30 field (cleared by the handlers)
    float frontX = 0.0f;             // +0x34 (the front position: trRilRoute-
    float frontY = 0.0f;             // +0x38  PosToVector outputs, __disptrain)
    float frontZ = 0.0f;             // +0x3c
    uint32_t pad40 = 0;              // +0x40
    float rearX = 0.0f;              // +0x44 (the rear position)
    float rearY = 0.0f;              // +0x48
    float rearZ = 0.0f;              // +0x4c
    uint32_t pad50 = 0;              // +0x50 reserved
    uint32_t trainSysPtr = 0;        // +0x54 (getTrainSys(slot) u32 token)
    uint32_t route0RouteID = 0;      // +0x58 (trRilRoutePosToVector's route arg)
    float route0Dist = 0.0f;         // +0x5c (the distance along the route)
    uint32_t route1RouteID = 0;      // +0x60 (route[1].routeID)
    float route1Dist = 0.0f;         // +0x64 (route[1].dist)
    uint32_t route2RouteID = 0;      // +0x68 (route[2].routeID)
    float route2Dist = 0.0f;         // +0x6c (route[2].dist)
    int32_t trainType = 0;           // +0x70 (-> _CurrentPoint 0x6ec208 in
                                     //   __disptrain's head)
};

static_assert(sizeof(RilTrain) == 0x74, "_riltrain is 116 bytes (the 3-instance stride)");
static_assert(offsetof(RilTrain, gap20) == 0x20, "gap20 @ +0x20");
static_assert(offsetof(RilTrain, trainType) == 0x70, "trainType @ +0x70");
static_assert(offsetof(RilTrain, frontX) == 0x34, "frontX @ +0x34");
static_assert(offsetof(RilTrain, rearX) == 0x44, "rearX @ +0x44");
static_assert(offsetof(RilTrain, route0RouteID) == 0x58, "route0RouteID @ +0x58");
static_assert(offsetof(RilTrain, route0Dist) == 0x5c, "route0Dist @ +0x5c");
static_assert(offsetof(RilTrain, index) == 0x00, "index @ +0x00");
static_assert(offsetof(RilTrain, negTrainId) == 0x04, "negTrainId @ +0x04");
static_assert(offsetof(RilTrain, moveFunc) == 0x0c, "moveFunc @ +0x0c");
static_assert(offsetof(RilTrain, speed) == 0x10, "speed @ +0x10");
static_assert(offsetof(RilTrain, runState) == 0x28, "runState @ +0x28");

// The 3 instances (base 0x6d1618, 0x6d168c, 0x6d1700).
inline RilTrain (&riltrainInstances())[3] {
    static RilTrain inst[3] = {};
    return inst;
}

// The shared 8-entry moveF handler table (base 0x425028). The original's
// entries (little-endian u32, read from the binary):
//   [0]=0x1b5549  [1]=0x1b5389  [2]=NULL  [3]=0x1b5525
//   [4]=0x1b5369 (__on)  [5]=0x1b5349  [6]=0x1b532d  [7]=0x1b530d (__off)
// The dispatcher indexes it by runState+2 (runState 1-5 -> entries [3]-[7]);
// entries [0]/[1] are the moveMode-direct indices (chgRilTrainRunMode) and
// [2] is NULL (runState 0, gated out by the cbz).
using RilTrainFn = void (*)(RilTrain*);
inline RilTrainFn (&moveFTable())[8] {
    static RilTrainFn t[8] = {};
    return t;
}

// ── Seams (the "other subsystems" the port works with) ──
// windowSetTrain (0x1b4520) — sets the train's window; a seam so the test can
// record the args and the production can bind the real (to-be-ported) function.
using WindowSetTrainFn = void (*)(int index, float speed);
inline WindowSetTrainFn s_windowSetTrain = nullptr;
inline void BindWindowSetTrain(WindowSetTrainFn f) { s_windowSetTrain = f; }

// procTrainModel (0x1b4a8c) — the train-model render driver the dispatcher
// tail-calls; a seam so the production can bind the already-ported byte-exact
// procTrainModel and the test can record the tail call.
using ProcTrainModelFn = void (*)();
inline ProcTrainModelFn s_procTrainModel = nullptr;
inline void BindProcTrainModel(ProcTrainModelFn f) { s_procTrainModel = f; }

// __disptrain (0x1b4ee8) — the per-car train dispatch/physics the 5 run-state
// handlers call with (index, riltrain). A seam so the handlers can be ported
// and tested before the 343-instruction body is ported; the production binds
// the real __disptrain once it lands and the test records the (index, riltrain)
// args.
using DisptrainFn = void (*)(int index, RilTrain* rt);
inline DisptrainFn s_disptrain = nullptr;
inline void BindDisptrain(DisptrainFn f) { s_disptrain = f; }

// The (index, riltrain) args the handlers passed to __disptrain (for the test).
struct DisptrainCall {
    int index = 0;       // the __disptrain index arg
    int instance = -1;   // the _riltrain slot (0-2)
};
inline std::vector<DisptrainCall> (&disptrainLog()) {
    static std::vector<DisptrainCall> v;
    return v;
}

// The moveFunc callback (the _riltrain's +0x0c field, a 32-bit code* in the
// original ARM binary). The original calls it as moveFunc(riltrain); the
// reimplementation cannot execute the original's ARM code on this host, so the
// handlers call a bound callback instead (the test records the call; the
// production binds the ported moveFunc once it lands). moveFunc != 0 gates the
// call (the original's blx r3 runs unconditionally, but r3 == 0 is never
// installed by entryRilTrain, so the guard is a no-op for real data).
using RilTrainMoveFn = void (*)(RilTrain*);
inline RilTrainMoveFn s_riltrainMove = nullptr;
inline void BindRilTrainMove(RilTrainMoveFn f) { s_riltrainMove = f; }
inline int (&riltrainMoveCalls()) {
    static int c = 0;
    return c;
}
inline void callRilTrainMove(RilTrain* r) {
    if (!r || !r->moveFunc) return;
    ++riltrainMoveCalls();
    if (s_riltrainMove) s_riltrainMove(r);
}


// GameCondition (the 0x6d74cc global) — bit 1 (PAUSE) gates the windowSetTrain
// path. A seam so the production binds the reimplementation's GameCondition and
// the test sets it directly.
inline int s_gameCondition = 0;
inline void BindGameCondition(int v) { s_gameCondition = v; }

// Bind the 5 run-state handlers (runState 1-5 -> moveF[3]-[7]) into the moveF
// table. The 2 moveMode-direct entries [0]/[1] are left as-is (they're the
// chgRilTrainRunMode path, a separate dispatcher). entry2 is NULL (runState 0,
// gated out by the cbz).
inline void BindMoveFTable(RilTrainFn readwait, RilTrainFn on, RilTrainFn exist,
                           RilTrainFn stop, RilTrainFn off) {
    moveFTable()[3] = readwait;  // runState 1
    moveFTable()[4] = on;        // runState 2
    moveFTable()[5] = exist;     // runState 3
    moveFTable()[6] = stop;      // runState 4
    moveFTable()[7] = off;       // runState 5
}

// The speed scale (1/9, the 0x3de38e39 literal-pool constant). 1.0f/9.0f is the
// nearest float to 1/9 (bits 0x3de38e39), so the multiply is byte-exact.
inline constexpr float kSpeedScale = 1.0f / 9.0f;

// ── Dispatch recording (for the byte-exact routing test) ──
struct WindowSetTrainCall {
    int index = 0;       // the windowSetTrain index arg
    float speed = 0.0f;  // the windowSetTrain speed arg (speed * 1/9 * negTrainId)
};
inline std::vector<WindowSetTrainCall> (&windowSetTrainLog()) {
    static std::vector<WindowSetTrainCall> v;
    return v;
}

struct RilTrainDispatch {
    int instance = -1;         // the _riltrain slot (0-2)
    int runState = 0;          // the runState that was dispatched
    RilTrainFn handler = nullptr;  // the moveF handler selected (null = none bound)
};
inline std::vector<RilTrainDispatch> (&dispatchLog()) {
    static std::vector<RilTrainDispatch> v;
    return v;
}

// The procTrainModel tail-call count (the original tail-calls it exactly once,
// after the 3-instance loop, regardless of the runStates).
inline int (&procTrainModelCount()) {
    static int c = 0;
    return c;
}

inline void clearRilTrainLog() {
    windowSetTrainLog().clear();
    dispatchLog().clear();
    disptrainLog().clear();
    procTrainModelCount() = 0;
    riltrainMoveCalls() = 0;
}

// procRilTrain (0x1b588c) — the byte-exact per-frame "other-train" dispatcher.
//
//   for i in 0..2:
//     rt = _riltrain[i]
//     if rt.runState == 0: continue            (cbz r3)
//     if (GameCondition & 2) == 0:             (lsl r0,r2,#0x1e; bpl)
//         t = rt.speed * (1/9)                  (vmul.f32 s0,s0,s15)
//         t = t * (float)rt.negTrainId          (vcvt+vmul.f32 s0,s0,s15)
//         windowSetTrain(rt.index, t)           (bl 0x1b4520)
//     fn = moveF[rt.runState + 2]              (table base 0x425028)
//     if fn: fn(rt)                            (blx r3)
//   procTrainModel()                            (bl 0x1b4a8c, the tail call)
inline void procRilTrain() {
    auto& inst = riltrainInstances();
    for (int i = 0; i < 3; ++i) {
        RilTrain& rt = inst[i];
        if (rt.runState == 0) continue;  // the runState gate (cbz)
        if ((s_gameCondition & 0x2) == 0) {  // GameCondition bit 1 (PAUSE) clear
            // The FMA order is two separate multiplies (vmul.f32 s0,s0,s15
            // twice); the compiler must not fuse/reorder (-ffp-contract=off).
            // The negTrainId -> float is a SIGNED conversion (vcvt.f32.s32
            // s15,s14 at 0x1b5936), so the field is int32_t.
            float t = rt.speed * kSpeedScale;
            t = t * static_cast<float>(rt.negTrainId);
            if (s_windowSetTrain) s_windowSetTrain(static_cast<int>(rt.index), t);
            windowSetTrainLog().push_back({static_cast<int>(rt.index), t});
        }
        // The moveF dispatch (runState 1-5 -> entries [3]-[7]). The original
        // assumes runState is in [0,5] (0 is gated out by the cbz); the guard
        // bounds the table access to the valid handler range, so a corrupted
        // negative runState cannot index the moveMode-direct entries [0]/[1]
        // and runState > 5 cannot run past the 8-entry table (a no-op for the
        // original data, which never does either).
        RilTrainFn fn = nullptr;
        if (rt.runState >= 1 && rt.runState <= 5) {
            fn = moveFTable()[rt.runState + 2];
            if (fn) fn(&rt);
        }
        dispatchLog().push_back({i, rt.runState, fn});
    }
    // The procTrainModel tail call — exactly once, after the loop, always.
    if (s_procTrainModel) s_procTrainModel();
    procTrainModelCount()++;
}

// ── entryRilTrain (0x1b5774) — the train-slot creator ──
// Byte-exact from the 75-instruction disassembly. Receives already-forwarded
// form/way values; contains no load of DGF_TrainDataRecord +0x1c. 12 params:
//   (r0,r1)  waylineId, entryId        -> queueTrainModelTime
//   (r2)     routePos: ROUTE_POS[3] ({u32 routeID, f32 dist} x3, 0x18 B)
//   (r3)     trainType                 -> +0x70
//   stack    trainId(=param_5; 0 -> -1), moveMode(=param_6),
//            posParamA(=param_7), posParamB(=param_8), wayno_a(=param_9),
//            wayno_b(=param_10), qmt_a11(=param_11), qmt_a12(=param_12)
// Callee seams (the other subsystems):
//   queueTrainModelTime (0x1b3a64) — the slot allocator; slot < 0 -> nullptr

//   getTrainSys (0x1b3948) — landed (native_ports.h); +0x54 stores its token
using GetTrainSysEntryFn = void* (*)(int);   // 0x1b3949 getTrainSys (landed in
inline GetTrainSysEntryFn s_entryGetTrainSys = nullptr;  // native_ports.h; the
inline void BindEntryGetTrainSys(GetTrainSysEntryFn f) { s_entryGetTrainSys = f; }  // wiring binds it)
//   setTrainWayno (0x1b49c0) / setTrainAttr (0x1b4a28) — post-init hooks
using QueueTrainModelTimeFn = int (*)(int, int, int, int, int);
inline QueueTrainModelTimeFn s_queueTrainModelTime = nullptr;
inline void BindQueueTrainModelTime(QueueTrainModelTimeFn f) { s_queueTrainModelTime = f; }
using SetTrainWaynoFn = void (*)(int, int, int);
inline SetTrainWaynoFn s_setTrainWayno = nullptr;
inline void BindSetTrainWayno(SetTrainWaynoFn f) { s_setTrainWayno = f; }
using SetTrainAttrFn = void (*)(int, uint32_t);
inline SetTrainAttrFn s_setTrainAttr = nullptr;
inline void BindSetTrainAttr(SetTrainAttrFn f) { s_setTrainAttr = f; }

// The literal-pool float at 0x1b5860 (vldr.32 s15,[pc,#0xb8] at 0x1b57a6):
// exactly 0x3b97b425 (= 0.004629629198...). Kept as a raw bit pattern so the
// product of posParamB is bit-exact.
inline float entryPosBScale() {
    const uint32_t u = 0x3b97b425u;
    float f;
    std::memcpy(&f, &u, 4);
    return f;
}

inline RilTrain* entryRilTrain(int waylineId, int entryId, const RoutePosition* routePos,
                               int trainType_, int trainId, int moveMode,
                               float posParamA, float posParamB,
                               int wayno_a, int wayno_b, int qmt_a11, int qmt_a12) {
    if (trainId == 0) trainId = -1;                    // cmp r4,#0 / it eq
    const int slot = s_queueTrainModelTime
        ? s_queueTrainModelTime(waylineId, entryId, trainId, qmt_a11, qmt_a12)
        : -1;                                          // bl 0x001b3a64
    if (slot < 0) return nullptr;                      // subs r6,#0 / blt
    RilTrain* rt = &riltrainInstances()[slot];         // base + 0x74*slot
    rt->index = slot;                                  // str r6,[base+0x74*slot]
    rt->negTrainId = -trainId;                         // str r9 (rsb.w r9,r4,#0)
    rt->trainType = trainType_;                        // str +0x70
    rt->runState = 1;                                  // str +0x28 (r12 = 1)
    rt->pendingState = 0;                              // str +0x2c (lr = 0)
    rt->speed = 0.0f;                                  // str +0x10 (r1 = 0 bits)
    rt->cumDist = 0.0f;                                // str +0x1c
    rt->accelPhase = 0.0f;                             // str +0x24
    rt->frontZ = 0.0f;                                 // str +0x3c
    rt->frontY = 0.0f;                                 // str +0x38
    rt->frontX = 0.0f;                                 // str +0x34
    rt->posParamA = posParamA;                         // vstr.32 s16,[+0x14]
    rt->posParamB = posParamB * entryPosBScale();      // vmul s17,s17,s15; vstr +0x18
    if (auto* ts = s_entryGetTrainSys ? s_entryGetTrainSys(slot) : nullptr)
        rt->trainSysPtr = static_cast<uint32_t>(
            reinterpret_cast<uintptr_t>(ts) & 0xffffffffu);  // str +0x54
    rt->route0RouteID = routePos[0].routeId;           // str +0x58
    rt->route0Dist = routePos[0].dist;                 // str +0x5c
    rt->route1RouteID = routePos[1].routeId;           // str +0x60
    rt->route1Dist = routePos[1].dist;                 // str +0x64
    rt->route2RouteID = routePos[2].routeId;           // str +0x68
    rt->route2Dist = routePos[2].dist;                 // str +0x6c
    rt->moveMode = moveMode;                           // str r7,[+0x08]
    RilTrainFn fn = nullptr;
    if (moveMode >= 0 && moveMode < 8) fn = moveFTable()[moveMode];  // ldr [tbl+m*4]
    rt->moveFunc = fn ? static_cast<uint32_t>(             // str r8,[+0x0c]
        reinterpret_cast<uintptr_t>(fn) & 0xffffffffu) : 0;
    if (s_setTrainWayno) s_setTrainWayno(slot, wayno_a, wayno_b);  // bl 0x1b49c0
    if (s_setTrainAttr) s_setTrainAttr(slot, 0x20000000u);         // bl 0x1b4a28
    return rt;                                         // mov r0,r4
}

// Static offsets for the entry-written fields (the str-offset proof).
static_assert(offsetof(RilTrain, moveMode) == 0x08, "moveMode @ +0x08");
static_assert(offsetof(RilTrain, posParamA) == 0x14, "posParamA @ +0x14");
static_assert(offsetof(RilTrain, posParamB) == 0x18, "posParamB @ +0x18");
static_assert(offsetof(RilTrain, cumDist) == 0x1c, "cumDist @ +0x1c");
static_assert(offsetof(RilTrain, accelPhase) == 0x24, "accelPhase @ +0x24");
static_assert(offsetof(RilTrain, trainSysPtr) == 0x54, "trainSysPtr @ +0x54");
static_assert(offsetof(RilTrain, route1RouteID) == 0x60, "route1RouteID @ +0x60");
static_assert(offsetof(RilTrain, route2Dist) == 0x6c, "route2Dist @ +0x6c");

}  // namespace gfx
}  // namespace dgf
