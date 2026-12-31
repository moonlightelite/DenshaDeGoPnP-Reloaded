// src/graphics/al_system.h — ALSystemImp (the AL framework system singleton) +
// DALInit, the 64-bit re-implementation of the original's system bootstrap.
//
// Source of truth: Ghidra program `dgf` — `DALInit` @ 0x19aeb0 (decompiled in
// docs/GFX_PORT_SCOPE.md, the "Decompilation Findings" section):
//
//     void DALInit(void) {
//         ALSystemImp::BeforeHierarchyCalcFunc = 0x19e74d;  // SetAfterUpdateFunc
//         ALSystemImp::BeforeHierarchyCalcData = 0;
//     }
//
// The original's `ALSystemImp` keeps a per-frame "before-hierarchy-calc"
// callback + its associated data as two STATIC class members. The draw thread
// invokes the callback once per frame just before the retained-mode scene
// hierarchy is recalculated; the original points it at `SetAfterUpdateFunc`
// (0x19e74d), the per-frame dispatcher that walks the camera list and then
// drains the six DAL command queues in a fixed order (DALUpdaterExecCommand,
// DALPrimExecCommand, DALSpriteExecCommand, DALModelExecCommand,
// DALObjectExecCommand, DALScreenExecCommand).
//
// 64-bit hybrid re-implementation: the two statics are kept as process-global
// function-local-statics (the same objects, no real global symbol). The
// callback it installs is `dalBeforeHierarchyCalc` below — the reimplementation's
// minimal `SetAfterUpdateFunc`: it dispatches the DAL*ExecCommand consumers in
// the original's order. (The original's camera-update prologue is out of this
// ticket's scope; the consumer dispatch — the part the 10 ported DAL functions
// depend on — is reproduced.)
//
// NAMESPACE: the ALSystemImp type lives in the `dgf::gfx::al` sub-namespace
// (with the other AL framework re-implementations: ALScreenImp, ALUpdaterImp,
// ALSoundImp, ALHashPoolImp) so it does not collide with the existing dgf::gfx
// engine types (object_exec.h's ALModel/NodeImpl/ALMaterial, scene's ALNode,
// ...). The DALInit function + the dispatcher + the game-status seam stay in
// dgf::gfx (they are DAL / system-level, not AL framework types).
#pragma once

namespace dgf {
namespace gfx {
namespace al {

// ── ALSystemImp ─────────────────────────────────────────────────────────────
// The original's static BeforeHierarchyCalcFunc/Data members, kept as
// process-global accessors (behavioral match; 64-bit-clean).
class ALSystemImp {
public:
    using BeforeHierarchyCalcFuncT = void(*)();

    // The per-frame before-hierarchy-calc callback (the original's
    // ALSystemImp::BeforeHierarchyCalcFunc static; DALInit installs it).
    static BeforeHierarchyCalcFuncT& beforeHierarchyCalcFunc() {
        static BeforeHierarchyCalcFuncT f = nullptr;
        return f;
    }
    // The callback's associated data (the original's
    // ALSystemImp::BeforeHierarchyCalcData static; DALInit sets it to 0).
    static void*& beforeHierarchyCalcData() {
        static void* d = nullptr;
        return d;
    }
};

}  // namespace al

// The game-status seam (the original's getGameStatus(), the system-level game
// state object). Shared by the dal_*.h consumers (dal_screen's case-4 render-
// mode gate reads +0x354; dal_sound's stage-3 judgment type reads +0x338), so
// it's defined once here. The host binds the real one; the tests bind fixtures.
inline int* (*s_getGameStatus)() = nullptr;

// The DAL*ExecCommand consumers this port provides (defined in the dal_*.h
// headers; forward-declared here so the dispatcher below is self-contained and
// DALInit can be tested in isolation). The original's SetAfterUpdateFunc order
// is: Updater, Prim, Sprite, Model, Object, Screen. This port dispatches the
// three it provides (Updater, Prim, Screen) in that relative order.
void DALUpdaterExecCommand();
void DALPrimExecCommand();
void DALScreenExecCommand();

// The reimplementation's before-hierarchy-calc hook (the original points the
// static at SetAfterUpdateFunc, 0x19e74d). It drains the DAL command queues in
// the original's order; the host extends it as more consumers land.
inline void dalBeforeHierarchyCalc() {
    DALUpdaterExecCommand();
    DALPrimExecCommand();
    DALScreenExecCommand();
}

// ── DALInit (0x19aeb0) ──────────────────────────────────────────────────────
// Installs the before-hierarchy-calc callback + data. Byte-exact behavior: the
// func static is set to a live dispatcher (non-null) and the data static to 0.
inline void DALInit() {
    al::ALSystemImp::beforeHierarchyCalcFunc() = &dalBeforeHierarchyCalc;
    al::ALSystemImp::beforeHierarchyCalcData() = nullptr;
}

}  // namespace gfx
}  // namespace dgf
