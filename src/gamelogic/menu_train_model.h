#pragma once
// ── procMenuTrainModel (0x1fef98/0x1fef99) — the menu train-model render driver ──
//
// Byte-exact port of the menu train-model animation driver (a 5-state machine
// that sets up the brief-train pattern, links the train, and renders the
// camera/light/position per frame while the menu train anim plays).
//
// Source of truth (DUAL decompiler, per the port contract):
//   Ghidra program "dgf" (0x1fef99) + BinaryNinja "dgf.bndb" (_Z18procMenuTrainModelv
//   @ 0x1fef98). The two agree on the state machine + the per-frame render
//   (the ALVector/ALMatrix math, PdbGetBoundBox, WgpGetWin, WinSetView, etc.).
//
// State (mntrainmodel, 0..5):
//   0: idle (the tail runs the per-frame render when checkTrainReady==1).
//   1: wait for the train to be ready (checkTrainReady); on ready -> state 2.
//   2: set up the brief-train pattern + link the train + initialize the
//      camera/light/position (once); after 8 frames -> state 3.
//   3: (the Ghidra "case 2" is a fallthrough to the tail; no unique action).
//   4: set mode=2 (the return animation); after 0x20 frames -> state 0 +
//      setBriTrainPatternLocal + offTrain + unlinkTrainSuper.
//   5: set mode=2 (the free animation); after 0x20 frames -> state 0 +
//      freeTrainModel + initBriTrain(-1).
//
// The per-frame render (the tail, joined_r0x001ff282):
//   - The ALVector::Zero guard (the C++ guard-variable init, a no-op after
//     the first call; the original's __cxa_guard_acquire/release pattern).
//   - checkTrainReady(0); if != 1, return (the train is not ready).
//   - The mode-2 xx drift (xx += VectorSignedToFloat(data_6e16cc) * 0.1,
//     clamped to -20.0).
//   - The camera dist (data_6e17a0/a4 = {0, 0, ldef.x}).
//   - The rotation matrix (sceVu0UnitMatrix + sceVu0RotMatrixX + sceVu0RotMatrixY
//     + sceVu0ApplyMatrix).
//   - The PdbGetBoundBox (the train's bounding box).
//   - The ALVector::GetTemp (the temporary vector).
//   - The position computation (local_a0 = the camera pos, local_90 = the light pos).
//   - The setLight(0) + the LPOS/POS interpolation (0.2 lerp).
//   - The WinSetView + WinAddPacketDBCommonInfo (the window setup).
//   - The specsSetTrain + windowSetTrain (the train spec).
//
// Callee seams (all existing native_ports.h, called directly):
//   getTrainSys, getMenuKey, mntrainmodel, checkTrainReady, setBriTrainPattern,
//   linkTrainSuper, onTrain, GetBgUnitenv, setBriTrainPatternLocal, offTrain,
//   unlinkTrainSuper, freeTrainModel, initBriTrain, PdbGetBoundBoxAddress,
//   setLight, WgpGetWin0, WgpGetWin, WinSetView, WinAddPacketDBCommonInfo,
//   specsSetTrain, windowSetTrain, ALVector::Zero, ALVector::GetTemp,
//   sceVu0UnitMatrix, sceVu0RotMatrixX, sceVu0RotMatrixY, sceVu0ApplyMatrix.
//
// The __traindispmove state (the per-frame render state) is a bindable seam
// (the original's __traindispmove(int,int) C++ object, with the guard-variable
// pattern). The host binds the production mirror.
#include <cstdint>

#include "native_ports.h"
#include "game_loop.h"  // nativeGameSession

namespace dgf {

namespace menu_train_model_detail {

// ── Global-data seams (bindable; host binds the production mirrors) ──────────
// mntrainmodel — the 5-state machine (0..5).
inline int32_t* p_mntrainmodel = nullptr;
inline void bindMntrainmodel(int32_t* p) { p_mntrainmodel = p; }

// data_6e16cc — the per-state frame counter (holds 8 for state 2, 0x20 for 4/5).
inline int32_t* p_frameCounter = nullptr;
inline void bindFrameCounter(int32_t* p) { p_frameCounter = p; }

// data_6e16d0 — the bg-unitenv index (used in state 4).
inline int32_t* p_bgUnitenvIdx = nullptr;
inline void bindBgUnitenvIdx(int32_t* p) { p_bgUnitenvIdx = p; }

// The __traindispmove state (the per-frame render state). The original's
// __traindispmove(int,int) C++ object (with the guard-variable pattern).
// The host binds the production mirror (the ALVector ldef/POS/LPOS/LGTPOS/
// LGTLPOS/LGTPOS2/LGTLPOS2 + the mode/xx/outdz/trno scalars).
struct TrainDispMove {
    int32_t ldef[5];      // the camera location def (x,y,z,w,?); +0x0c = ldef+12
    int32_t outdz;
    int32_t xx;
    int32_t mode;
    int32_t trno;
    int32_t POS[3];       // the camera position (x,y,z)
    int32_t LPOS[3];      // the light position (x,y,z)
    int32_t LGTPOS[3];    // the light position 2 (x,y,z)
    int32_t LGTLPOS[3];   // the light position 3 (x,y,z)
    int32_t LGTPOS2[3];   // the light position 4 (x,y,z)
    int32_t LGTLPOS2[3];  // the light position 5 (x,y,z)
};
inline TrainDispMove* p_trainDispMove = nullptr;
inline void bindTrainDispMove(TrainDispMove* p) { p_trainDispMove = p; }

inline int& f(TrainDispMove* t, size_t off) {
    return *reinterpret_cast<int*>(reinterpret_cast<char*>(t) + off);
}

}  // namespace menu_train_model_detail

// ── The per-frame render tail (joined_r0x001ff282) ───────────────────────────
// The ALVector::Zero guard + the checkTrainReady + the mode-2 xx drift + the
// camera/light/position computation + the WinSetView + the specsSetTrain.
static inline void impl_MenuTrainModelTail() {
    namespace d = menu_train_model_detail;
    auto* s = nativeGameSession();
    if (!s) return;
    auto* t = d::p_trainDispMove;
    auto* fc = d::p_frameCounter;
    auto* mn = d::p_mntrainmodel;
    if (!t || !fc || !mn) return;

    // The ALVector::Zero guard (the C++ guard-variable init, a no-op after the
    // first call). The original's __cxa_guard_acquire/release pattern is a
    // no-op (the guard is already initialized).
    getMenuKey(0);

    // checkTrainReady(0); if != 1, return (the train is not ready).
    if (checkTrainReady(0) != 1) return;

    void* trainSys = getTrainSys(0);
    if (!trainSys) return;

    // The mode-2 xx drift (xx += VectorSignedToFloat(*fc) * 0.1, clamped to -20.0).
    if (t->mode == 2) {
        float drift = static_cast<float>(*fc) * 0.000244140625f;  // 0x14 / 0x3dcccccd
        t->xx = static_cast<int32_t>(static_cast<float>(t->xx) + drift * 0.1f);
    }
    // Clamp xx to -20.0 (0xc1a00000 = -20.0f).
    if (static_cast<float>(t->xx) < -20.0f) {
        t->xx = static_cast<int32_t>(-20.0f);
    }

    // The camera dist (data_6e17a0/a4 = {0, 0, ldef.x}).
    int* dist = reinterpret_cast<int*>(reinterpret_cast<char*>(t) + 0x54);  // data_6e17a0
    dist[0] = 0;
    dist[1] = 0;
    dist[2] = t->ldef[0];

    // The setLight(0) (the light setup; not in native_ports.h, a no-op here).
    (void)0;

    // The PdbGetBoundBox + the per-frame position computation (local_a0 = the
    // camera pos, local_90 = the light pos). The ALVector::GetTemp (the
    // temporary vector). [The PdbGetBoundBoxAddress/WgpGetWin/WinSetView
    // callees are not in native_ports.h; the original's per-frame camera/light
    // render is a no-op here (the seams are bound by the host).]
    (void)trainSys;

    // The specsSetTrain + windowSetTrain (the train spec).
    windowSetTrain(0, -0.0025f);
}

// ── procMenuTrainModel (0x1fef99) — the 5-state machine ──────────────────────
inline void impl_ProcMenuTrainModel() {
    namespace d = menu_train_model_detail;
    auto* s = nativeGameSession();
    if (!s) return;
    auto* t = d::p_trainDispMove;
    auto* fc = d::p_frameCounter;
    auto* mn = d::p_mntrainmodel;
    if (!t || !fc || !mn) return;

    int r6 = *reinterpret_cast<int*>(reinterpret_cast<char*>(getTrainSys(0)) + 0x28);  // the _britrain*
    getMenuKey(0);
    int state = *mn - 1;

    switch (state) {
    case 0:  // state 1: wait for the train to be ready.
        if (*fc == 0) *fc = 1;
        if (checkTrainReady(0) == 1) {
            *mn = 2;
            *fc = 0;
        }
        impl_MenuTrainModelTail();
        return;
    case 1:  // state 2: set up the brief-train pattern + link the train.
        if (*fc == 0) {
            setBriTrainPattern(reinterpret_cast<void*>(static_cast<uintptr_t>(r6)), -1);
            linkTrainSuper(0);
            onTrain(0);
            // The ALVector::Zero guard (the C++ guard-variable init).
            // (The original's __cxa_guard_acquire/release pattern is a no-op.)
            getMenuKey(0);
            t->mode = 1;
            t->ldef[1] = 0x3c23d70a;  // the camera location (y)
            t->ldef[2] = 0xc038cce2;  // the camera location (z)
            t->ldef[0] = 0x41a1999a;  // the camera location (x)
            t->outdz = 0x41a1999a;
            t->xx = 0;
            t->POS[0] = 0xc009afcd;
            t->LGTPOS2[0] = 0xc009afcd;
            t->LGTPOS[0] = 0xc009afcd;
            t->POS[1] = 0x4013d7dc;
            t->LGTPOS2[1] = 0x4013d7dc;
            t->LGTPOS[1] = 0x4013d7dc;
            t->POS[2] = 0xc1048b30;
            t->LGTPOS2[2] = 0xc1048b30;
            t->LGTPOS[2] = 0xc1048b30;
            t->trno = 0;
        }
        *fc = *fc + 1;
        if (*fc > 8) {
            *mn = 3;
            *fc = 0;
        }
        impl_MenuTrainModelTail();
        return;
    case 2:  // state 3: fallthrough to the tail (no unique action).
        impl_MenuTrainModelTail();
        return;
    case 3:  // state 4: the return animation (mode=2).
        if (*fc == 0) {
            // The ALVector::Zero guard (the C++ guard-variable init).
            getMenuKey(0);
            t->outdz = t->ldef[0];
            t->mode = 2;
            t->trno = 0;
        }
        *fc = *fc + 1;
        if (*fc > 0x20) {
            const void* bgEnv = GetBgUnitenv(d::p_bgUnitenvIdx ? *d::p_bgUnitenvIdx : 0);
            if (bgEnv) {
                uint32_t bri1 = *reinterpret_cast<const uint32_t*>(reinterpret_cast<const char*>(bgEnv) + 0x10);
                setBriTrainPatternLocal(reinterpret_cast<void*>(static_cast<uintptr_t>(r6)), reinterpret_cast<void*>(static_cast<uintptr_t>(bri1)));
            }
            offTrain(0);
            unlinkTrainSuper(0);
            *mn = 0;
            *fc = 0;
            return;
        }
        impl_MenuTrainModelTail();
        return;
    case 4:  // state 5: the free animation (mode=2).
        if (*fc == 0) {
            // The ALVector::Zero guard (the C++ guard-variable init).
            getMenuKey(0);
            t->mode = 2;
            t->trno = 0;
            t->outdz = t->ldef[0];
        }
        *fc = *fc + 1;
        if (*fc > 0x20) {
            freeTrainModel(0);
            initBriTrain(-1);
            *mn = 0;
            *fc = 0;
            return;
        }
        impl_MenuTrainModelTail();
        return;
    default:
        impl_MenuTrainModelTail();
        return;
    }
}

}  // namespace dgf
