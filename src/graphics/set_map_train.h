// src/graphics/set_map_train.h - the byte-exact port of setMapTrain (0x1ece65),
// the per-frame map-train (rail-train) state driver.
//
// setMapTrain is the per-frame "update the map's own train" routine. It
// (1) re-resolves the main map mode, (2) latches the run route id / distance
// and (non-replay) speed into the player's _riltrain, (3) runs a
// game-mode / GameCondition / map-mode / ViewType state machine that turns
// the rail train ON/OFF and latches the onoffFlg, then (4) walks the
// player-train's car array and, for each in-use event slot, compares the
// event's route position against the train's running position and, when the
// event has been passed, fires a switch-brightness pulse (setBriTrainRgbA)
// from the 4-entry CSWTCH_4449 table and advances the event pointer.
//
// Source of truth: Ghidra program `dgf` - setMapTrain @ 0x1ece65
// (938 bytes, 185 Thumb instructions, body 0x1ece64-0x1ed090, literal pool at
// 0x1ed090-0x1ed094: the 0x6d89f0 ev_exec array and the 0.0f f12 literal).
// Raw disassembly (GROUND TRUTH) is mirrored line-by-line below in the impl.
//
// Globals/callees (seams, see setmaptrain_detail):
//   mTrainAddr     0x6d89e8 -> _riltrain (speed +0x10, trainSysPtr +0x54,
//                          route0RouteID +0x58, route0Dist +0x5c)
//   onoffFlg       0x6d89ec (mTrainAddr word + 4)
//   _RunRoutePos   0x6f0434 (route id +0x00 int, dist +0x04 raw word)
//   _RunMove       0x6f0450 (float, -> absf)
//   GameCondition  0x6d74cc (int32; bit 19 is the gate)
//   ViewType       0x6d55dc (int32)
//   _RunPos        0x6ec1f0 (float, the train's running position)
//   _RunDir        0x6f0458 (int32, +1 forward / -1 reverse)
//   ev_exec        0x6d89f0 (32-slot int32 event-pointer array; read+written)
//   CSWTCH_4449    0x42c4a8 (4-entry bri table, index type-0xb4)
//   setMainMapMode 0x1e7974  int  (int)     [called twice with -1]
//   checkSReplay   0x1ec8f8  int  ()        [returns 0/1; stub says no-op]
//   getGameMode    0x1c3e3c  int  ()
//   onRilTrain     0x1b59b0  void (_riltrain*)
//   offRilTrain    0x1b59c8  void (_riltrain*)
//   checkEventListUse 0x1bb680 bool (int, const void*)
//   setBriTrainRgbA   0x1b21b4 void (_britrain*, int carIdx, int bri)
//   absf           0x199160  float (float)  [inlined as std::fabs]
//
// The trainSysPtr (mTrainAddr->+0x54, a 32-bit token) is dereferenced here as
// a 64-bit pointer: +0x08 carCount, +0x28 _britrain* (bri target), +0x298
// carArray (base of 0x60-byte car records; the car struct is at
// carArray[carOff/4 + 0x10], carPos = *(car + 0x20)).
#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>

#include "riltrain.h" // dgf::gfx::RilTrain (the _riltrain mirror)

namespace dgf {

// -- Seams ------------------------------------------------------------------
namespace setmaptrain_detail {

using SetMainMapModeFn = int (*)(int);       // 0x1e7974
inline SetMainMapModeFn s_setMainMapMode = nullptr;
using CheckSReplayFn = int (*)();            // 0x1ec8f8
inline CheckSReplayFn s_checkSReplay = nullptr;
using GetGameModeFn = int (*)();             // 0x1c3e3c
inline GetGameModeFn s_getGameMode = nullptr;
using OnRilTrainFn = void (*)(gfx::RilTrain*); // 0x1b59b0
inline OnRilTrainFn s_onRilTrain = nullptr;
using OffRilTrainFn = void (*)(gfx::RilTrain*); // 0x1b59c8
inline OffRilTrainFn s_offRilTrain = nullptr;
using CheckEventListUseFn = bool (*)(int, const void*); // 0x1bb680
inline CheckEventListUseFn s_checkEventListUse = nullptr;
using SetBriTrainRgbAFn = void (*)(void* britrain, int carIdx, int bri); // 0x1b21b4
inline SetBriTrainRgbAFn s_setBriTrainRgbA = nullptr;

// mTrainAddr (0x6d89e8) -> _riltrain.
inline gfx::RilTrain** p_mTrainAddr = nullptr;
// onoffFlg (0x6d89ec) - the rail-train on/off latch.
inline int32_t* p_onoffFlg = nullptr;
// _RunRoutePos (0x6f0434) - 2 words: [0] route id (int), [1] dist (raw word).
inline const int32_t* p_runRoutePos = nullptr;
// _RunMove (0x6f0450) - float.
inline const float* p_runMove = nullptr;
// GameCondition (0x6d74cc) - int32.
inline const int32_t* p_gameCondition = nullptr;
// ViewType (0x6d55dc) - int32.
inline const int32_t* p_viewType = nullptr;
// _RunPos (0x6ec1f0) - float running position.
inline const float* p_runPos = nullptr;
// _RunDir (0x6f0458) - int32 (+1 fwd / -1 rev).
inline const int32_t* p_runDir = nullptr;
// ev_exec (0x6d89f0) - 32-slot event-pointer array (read + written).
inline int32_t* p_evExec = nullptr;
// CSWTCH_4449 (0x42c4a8) - 4-entry bri table.
inline const int32_t* p_cswtch = nullptr;

} // namespace setmaptrain_detail

// -- setMapTrain (0x1ece65) - the byte-exact port ---------------------------
inline void impl_setMapTrain() {
    namespace st = setmaptrain_detail;

    // 0x1ece70-0x1ece84: iVar4 = setMainMapMode(-1).
    const int iVar4 = st::s_setMainMapMode ? st::s_setMainMapMode(-1) : 0;

    // 0x1ece7c-0x1ece7e: mTrain = *mTrainAddr; if (!mTrain) RETURN.
    gfx::RilTrain* rt = st::p_mTrainAddr ? *st::p_mTrainAddr : nullptr;
    if (rt == nullptr) return;

    // 0x1ece80-0x1ece90: route0RouteID = _RunRoutePos[0];
    //                    route0Dist   = raw word _RunRoutePos[1].
    if (st::p_runRoutePos) {
        rt->route0RouteID = st::p_runRoutePos[0];
        std::memcpy(&rt->route0Dist, &st::p_runRoutePos[1], 4); // raw bits
    }

    // 0x1ece92-0x1ece98: if (checkSReplay() == 0) { speed block }
    const int sr = st::s_checkSReplay ? st::s_checkSReplay() : 0;
    if (sr == 0) {
        // 0x1ecf2c-0x1ecf3e: speed = absf(_RunMove); +0x10 = speed.
        const float runMove = st::p_runMove ? *st::p_runMove : 0.0f;
        rt->speed = std::fabs(runMove); // absf (0x199160)
    }

    // 0x1ece9a-0x1ece9c: if (iVar4 == 8) RETURN.
    if (iVar4 == 8) return;

    // 0x1ece9e-0x1ecea4: mode = getGameMode(); if (mode != 4) skip block C.
    const int mode = st::s_getGameMode ? st::s_getGameMode() : 0;

    // 0x1ecea6-0x1ed074 (block C):
    //   if (mode == 4) { if ((GameCondition << 12) < 0) { if (iVar4 == 9) {...} } }
    if (mode == 4) {
        const int cond = st::p_gameCondition ? *st::p_gameCondition : 0;
        // 0x1eceb0-0x1eceb2: lsls r0, r3, #12; bmi  (bit 19 of GameCondition).
        const bool gate = (static_cast<int32_t>(static_cast<uint32_t>(cond) << 12)) < 0;
        if (gate) {
            // 0x1ed062-0x1ed074: if (iVar4 == 9) { ... }
            if (iVar4 == 9) {
                const int onoff = st::p_onoffFlg ? *st::p_onoffFlg : 0;
                if (onoff != 1) return; // 0x1ed072-0x1ed074: RETURN (no change)
                // LAB_001ed078: offRilTrain + onoffFlg = 0 + RETURN.
                if (st::s_offRilTrain) st::s_offRilTrain(rt);
                if (st::p_onoffFlg) *st::p_onoffFlg = 0;
                return;
            }
        }
    }

    // 0x1eceb6-0x1eceba: uVar6 = setMainMapMode(-1) (second call).
    const int uVar6 = st::s_setMainMapMode ? st::s_setMainMapMode(-1) : 0;

    // 0x1ecebe-0x1ecee0 (map-mode < 6 branch):
    //   if (uVar6 < 6 && ((1 << uVar6) & 0x31) != 0) { ... }
    if (uVar6 < 6 && (static_cast<int>(1 << (uVar6 & 0xff)) & 0x31) != 0) {
        const int onoff = st::p_onoffFlg ? *st::p_onoffFlg : 0;
        if (onoff != 1) {
            // 0x1ecede-0x1ecee0: onoffFlg = 0; RETURN.
            if (st::p_onoffFlg) *st::p_onoffFlg = 0;
            return;
        }
        // LAB_001ed078: offRilTrain + onoffFlg = 0 + RETURN.
        if (st::s_offRilTrain) st::s_offRilTrain(rt);
        if (st::p_onoffFlg) *st::p_onoffFlg = 0;
        return;
    }

    // 0x1eceea-0x1ed08a (ViewType branch): compute the new onoffFlg (newFlg)
    // and, on the onRilTrain path, call onRilTrain; on the shared tail call
    // offRilTrain when the value changes.
    int newFlg;
    const int vt = st::p_viewType ? *st::p_viewType : 0;
    const int curFlg = st::p_onoffFlg ? *st::p_onoffFlg : 0;
    if (vt < 9) { // 0x1ecef4-0x1ecef6: if (ViewType <= 8)
        const int bit = 1 << (vt & 0xff); // 0x1ecf02 lsl r3, #1 << vt
        if ((bit & 0x107) == 0) { // 0x1ecf04-0x1ecf06: if ((1<<vt) & 0x107) == 0
            if ((bit & 0x78) != 0) { // 0x1ecf0a-0x1ecf0e: if ((1<<vt) & 0x78) != 0
                // onRilTrain path: newFlg = 1 (0x1ecf10-0x1ecf28).
                if (curFlg != 1) { // 0x1ecf1a-0x1ecf1c: if (onoffFlg != 1)
                    newFlg = 1;
                    if (st::s_onRilTrain) st::s_onRilTrain(rt); // 0x1ecf24
                } else {
                    newFlg = curFlg; // = 1 (0x1ecf1c beq 0x1ed08a)
                }
                if (st::p_onoffFlg) *st::p_onoffFlg = newFlg; // 0x1ecf62
                // -> straight to the trainSys walk (LAB_001ecf64).
                goto trainSysWalk;
            }
            newFlg = -1; // 0x1ecf44: newFlg = -1 (0x1ecf0e beq 0x1ecf44)
        } else {
            newFlg = 0; // 0x1ed086: newFlg = 0 (0x1ecf06 bne 0x1ed086)
        }
    } else {
        newFlg = -1; // 0x1ecef6 bhi 0x1ecf44: newFlg = -1
    }

    // Shared tail (newFlg in {-1, 0}): 0x1ecf48-0x1ecf62.
    if (newFlg != curFlg) { // 0x1ecf52-0x1ecf54: if (newFlg != onoffFlg)
        if (st::s_offRilTrain) st::s_offRilTrain(rt); // 0x1ecf5c
    }
    if (st::p_onoffFlg) *st::p_onoffFlg = newFlg; // 0x1ecf62

trainSysWalk:
    // 0x1ecf64-0x1ecf94 (the trainSys + car-array walk).
    //   tsTok = mTrainAddr->+0x54 (trainSysPtr); s16 = _RunPos.
    const uint32_t tsTok = rt->trainSysPtr;
    const uint32_t* ts = reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(tsTok));
    if (ts == nullptr) return; // 0x1ecf76 beq guard (trainSysPtr == 0)
    // 0x1ecf72-0x1ecf76: if (ts->+0x28 == 0) RETURN (no _britrain).
    const uint32_t britrain = ts[0x28 / 4];
    if (britrain == 0) return;
    // 0x1ecf78-0x1ecf7c: if (ts->+8 <= 0) RETURN (no cars).
    const int32_t carCount = static_cast<int32_t>(ts[8 / 4]);
    if (carCount <= 0) return;

    // 0x1ecf7e-0x1ecf94: carOff = 0; carIdx = 0; ev = ev_exec.
    int carOff = 0;   // r6 (bytes)
    int carIdx = 0;   // r4 (0-based car index)
    int32_t* ev = st::p_evExec; // r5 (event pointer array)
    float runPos = st::p_runPos ? *st::p_runPos : 0.0f; // s16 (_RunPos)

    for (;;) {
        // 0x1ecfe6-0x1ecff2: inUse = checkEventListUse(2, *ev); ev += 1.
        const int32_t tagTok = ev ? *ev : 0;
        if (ev) ev += 1; // 0x1ecfe8 post-increment (r5 += 4)
        const bool inUse =
            st::s_checkEventListUse ? st::s_checkEventListUse(2,
                                                              reinterpret_cast<const void*>(static_cast<uintptr_t>(tagTok)))
                                    : false;
        if (inUse) {
            // 0x1ecff4-0x1ed012: tag, type, car, carPos, f12.
            const int32_t* tag = reinterpret_cast<const int32_t*>(static_cast<uintptr_t>(tagTok));
            const int16_t type = tag ? *reinterpret_cast<const int16_t*>(tag + 2) : 0; // (short)(tag+0x08)
            const uint32_t carArray = ts[0x298 / 4]; // 0x1ecff8: carArray = ts->+0x298
            const uint32_t* cars = reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(carArray));
            const uint32_t carTok = (cars != nullptr) ? cars[(carOff + 0x40) / 4] : 0; // 0x1ed004-0x1ed006
            const uint8_t* car = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(carTok));
            const float carPos = car ? *reinterpret_cast<const float*>(car + 0x20) : 0.0f; // 0x1ed00e/0x1ed012
            const float f12 = (type == 0xb7) ? carPos : 0.0f; // 0x1ed00c ite
            const float pos = tag ? *reinterpret_cast<const float*>(tag + 6) : 0.0f; // (float)(tag+0x18)

            // 0x1ed016-0x1ed01a: runDir = _RunDir; if (runDir > 0) forward else reverse.
            const int runDir = st::p_runDir ? *st::p_runDir : 0;
            if (runDir > 0) {
                // FORWARD (0x1ecf96-0x1ecfd6):
                //   bri iff pos < (runPos - f12)   [0x1ecfa8 ble = skip when <=]
                if (pos < (runPos - f12)) {
                    // 0x1ecfaa-0x1ecfba: bri from CSWTCH[type-0xb4] (idx in [0,3]).
                    const uint32_t idx = static_cast<uint32_t>(static_cast<int>(type) - 0xb4);
                    if (idx <= 3) {
                        const int bri = st::p_cswtch ? st::p_cswtch[idx] : -1;
                        if (bri != -1 && st::s_setBriTrainRgbA) {
                            st::s_setBriTrainRgbA(reinterpret_cast<void*>(static_cast<uintptr_t>(britrain)),
                                                  carIdx, bri); // r0=britrain, r1=carIdx, r2=bri
                        }
                    }
                    // 0x1ecfbe-0x1ecfca: advance the event slot.
                    if (ev) *(ev - 1) = tagTok + runDir * 36;
                }
                // 0x1ecfce-0x1ecfd6: runPos -= 2*carPos (actual carPos).
                runPos = runPos - carPos - carPos;
            } else {
                // REVERSE (0x1ed01c-0x1ed05c):
                //   bri iff (f12 + runPos) < pos   [0x1ed02e bpl = skip when N==0]
                if ((f12 + runPos) < pos) {
                    const uint32_t idx = static_cast<uint32_t>(static_cast<int>(type) - 0xb4);
                    if (idx <= 3) {
                        const int bri = st::p_cswtch ? st::p_cswtch[idx] : -1;
                        if (bri != -1 && st::s_setBriTrainRgbA) {
                            st::s_setBriTrainRgbA(reinterpret_cast<void*>(static_cast<uintptr_t>(britrain)),
                                                  carIdx, bri);
                        }
                    }
                    // 0x1ed044-0x1ed050: advance the event slot.
                    if (ev) *(ev - 1) = tagTok + runDir * 36;
                }
                // 0x1ed054-0x1ed05c: runPos += 2*carPos (actual carPos).
                runPos = runPos + carPos + carPos;
            }
        }

        // 0x1ecfda-0x1ecfe2: carIdx++; carOff += 0x60; if (carIdx >= carCount) done.
        carIdx += 1;
        carOff += 0x60;
        if (carIdx >= carCount) break;
    }
}

} // namespace dgf
