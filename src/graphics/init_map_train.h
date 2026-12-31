// src/graphics/init_map_train.h - the byte-exact port of initMapTrain (0x1ecbcd),
// the map-load-time counterpart to setMapTrain's per-frame per-car brightness walk.
//
// initMapTrain pre-scans all 32 car slots against the SAME EVENT_TAG group-2
// stream (getEventGrpPointAddr(2)) and the SAME CSWTCH_4449 bri table (types
// 0xb4-0xb7) that setMapTrain's live per-frame walk uses, calling
// changeBriTrain1Frm (the _britrain initial-brightness mutator) to seed each
// car's brightness at map-load time, BEFORE setMapTrain's per-frame walk takes
// over. For each car it (a) finds the last in-use event on the train's side of
// the running position (first-scan), stores that event pointer into ev_exec,
// (b) finds the first switch event (CSWTCH bri) the train is at/past
// (bri-scan), (c) writes the bri into initBright, (d) accumulates the running
// position by +/- 2*carPos (signed by the stage direction), and (e) pulses the
// car's initial brightness.
//
// Source of truth: Ghidra program `dgf` - initMapTrain @ 0x1ecbcd
// (1038 bytes, 191 Thumb instructions, body 0x1ecbcc-0x1ecdfc, literal pool
// 0x1ece00-0x1ece10: s17=0.0f @0x1ece04, initBright base 0x6d8a70 @0x1ece08,
// ev_exec 0x6d89f0 @0x1ece0c). Raw disassembly (GROUND TRUTH) mirrored below.
//
// Globals/callees (seams, see initmaptrain_detail):
//   mTrainAddr   0x6d89e8 -> _riltrain (trainSysPtr +0x54)
//   trainSysPtr  +0x54 (a 32-bit token, deref'd here): +0x08 carCount,
//                +0x28 _britrain*, +0x298 carArray (0x60-byte car records;
//                the car struct is at carArray[carOff/4 + 0x10], carPos =
//                *(car + 0x20))
//   ev_exec      0x6d89f0 (32 int32 event-pointer slots; WRITTEN here only)
//   initBright   0x6d8a70 (32 int32 per-car brightness slots; WRITTEN here)
//   _RunPos      0x6ec1f0 (float running position)
//   _LineName    0x6f044c (the line-name value passed to GetLineDir)
//   CSWTCH_4449  0x42c4a8 (4-entry bri table, index type-0xb4)
//   getEventGrpPointAddr(2) 0x1c1644  const void* (int)  [group-2 stream base]
//   GetStageDir()           0x1a0fa8  int ()             [stage direction]
//   GetLineDir(line,flag)   0x20ecdc  int (const void*, int) [line dir +/-1]
//   checkEventListUse(2,tag)0x1bb680  bool (int, const void*)
//   changeBriTrain1Frm      0x1b207c  void (_britrain*, int carIdx, int bri)
//   evNullPath              0x17c374  void (ev_exec, 0, 0x80) [dead PLT thunk;
//                          Ghidra mis-names it oggpackB_write; the (base,0,0x80)
//                          args read as a 128-byte clear of ev_exec]
//
// Float-comparison flag semantics (VFP vcmpe -> integer flags -> branch),
// verified against the disasm and ported NaN-safe:
//   first-scan dir>0   : exit when pos > (f16+runPos)            (bgt, ordered)
//   first-scan dir<=0  : exit when pos < (runPos-f16)            (bmi, ordered)
//   bri-scan   dir>0   : skip   when pos < (f16+runPos) OR NaN   (blt)
//   bri-scan   dir<=0  : skip   when pos > (runPos-f16) OR NaN   (bhi)
// where f16 = (type == 0xb7) ? carPos : 0.0f. The runPos update uses the
// ACTUAL carPos (*(car + 0x20)), not f16.
#pragma once

#include <cmath>
#include <cstdint>

namespace dgf {

// -- Seams ------------------------------------------------------------------
namespace initmaptrain_detail {

using GetEventGrpPointAddrFn = const int32_t* (*)(int); // 0x1c1644
inline GetEventGrpPointAddrFn s_getEventGrpPointAddr = nullptr;
using GetStageDirFn = int (*)();                        // 0x1a0fa8
inline GetStageDirFn s_getStageDir = nullptr;
using GetLineDirFn = int (*)(const void* lineName, int stageDirIsZero); // 0x20ecdc
inline GetLineDirFn s_getLineDir = nullptr;
using CheckEventListUseFn = bool (*)(int, const void*); // 0x1bb680
inline CheckEventListUseFn s_checkEventListUse = nullptr;
using ChangeBriTrain1FrmFn = void (*)(void* britrain, int carIdx, int bri); // 0x1b207c
inline ChangeBriTrain1FrmFn s_changeBriTrain1Frm = nullptr;
using EvNullPathFn = void (*)(void* evExec, int value, int size); // 0x17c374
inline EvNullPathFn s_evNullPath = nullptr;

// mTrainAddr (0x6d89e8) -> _riltrain (32-bit word array).
inline const int32_t** p_mTrainAddr = nullptr;
// ev_exec (0x6d89f0) - 32 int32 event-pointer slots (written).
inline int32_t* p_evExec = nullptr;
// initBright (0x6d8a70) - 32 int32 per-car brightness slots (written).
inline int32_t* p_initBright = nullptr;
// _RunPos (0x6ec1f0) - float.
inline const float* p_runPos = nullptr;
// _LineName (0x6f044c) - the line-name value.
inline const void* s_lineName = nullptr;
// CSWTCH_4449 (0x42c4a8) - 4-entry bri table.
inline const int32_t* p_cswtch = nullptr;

} // namespace initmaptrain_detail

// -- initMapTrain (0x1ecbcd) - the byte-exact port ---------------------------
inline void impl_initMapTrain() {
    namespace st = initmaptrain_detail;

    // 0x1ecbd8-0x1ecbe0: eventGrp = getEventGrpPointAddr(2); if (!eventGrp) {
    //   evNullPath(ev_exec, 0, 0x80); return; }
    const int32_t* eventGrp = st::s_getEventGrpPointAddr ? st::s_getEventGrpPointAddr(2) : nullptr;
    if (eventGrp == nullptr) {
        if (st::s_evNullPath) st::s_evNullPath(st::p_evExec, 0, 0x80);
        return;
    }

    // 0x1ecbe4-0x1ecc10: mTrain = *mTrainAddr; trainSysPtr = mTrain->+0x54.
    const int32_t* mTrain = st::p_mTrainAddr ? *st::p_mTrainAddr : nullptr;
    if (mTrain == nullptr) return;
    const uint32_t tsTok = static_cast<uint32_t>(mTrain[0x54 / 4]); // +0x54 trainSysPtr
    const int32_t* ts = reinterpret_cast<const int32_t*>(static_cast<uintptr_t>(tsTok));
    if (ts == nullptr) return;
    const int32_t carCount = static_cast<int32_t>(ts[8 / 4]);       // +0x08 carCount
    const uint32_t carArray = static_cast<uint32_t>(ts[0x298 / 4]); // +0x298 carArray
    const int32_t* cars = reinterpret_cast<const int32_t*>(static_cast<uintptr_t>(carArray));
    const uint32_t britrain = static_cast<uint32_t>(ts[0x28 / 4]);  // +0x28 _britrain*

    // 0x1ecc14-0x1ecc32: uVar8 = (GetStageDir() == 0); runPos = _RunPos.
    // (the original computes this as clz(r0)>>5 == (r0 == 0))
    const int stageDir = st::s_getStageDir ? st::s_getStageDir() : 0;
    const int uVar8 = (stageDir == 0) ? 1 : 0;
    float runPos = st::p_runPos ? *st::p_runPos : 0.0f;

    int carIdx = 0; // r6
    int evOff = 0;  // r7 (bytes)
    int carOff = 0; // r8 (bytes)

    // 0x1ecc34/0x1ecc4e: do { ... } over cars 0..31 (carIdx < 0x20).
    for (;;) {
        // 0x1ecc4e-0x1ecc54: if (carCount <= carIdx) { clear ev_exec; advance }
        if (carCount <= carIdx) {
            if (st::p_evExec) st::p_evExec[evOff / 4] = 0; // 0x1ecc44
            carIdx += 1; // 0x1ecc38
            if (carIdx == 0x20) return; // 0x1ecc3a/0x1ecc4a
            carOff += 0x60; // 0x1ecc40
            evOff += 4; // 0x1ecc46
            continue;
        }

        // 0x1ecc56-0x1ecc60: car = carArray[carOff/4 + 0x40/4]; carPos = *(car + 0x20).
        const uint32_t carTok = (cars != nullptr) ? static_cast<uint32_t>(cars[(carOff + 0x40) / 4]) : 0;
        const int8_t* car = reinterpret_cast<const int8_t*>(static_cast<uintptr_t>(carTok));
        const float carPos = car ? *reinterpret_cast<const float*>(car + 0x20) : 0.0f;

        // 0x1ecc64-0x1ecc6a: dir = GetLineDir(_LineName, uVar8) (first call).
        const int dir = st::s_getLineDir ? st::s_getLineDir(st::s_lineName, uVar8) : 0;
        const int stride = dir * 9; // 36 bytes / 4 = 9 int32 per event

        // 0x1ecc74-0x1eccb4 (first-scan): find the last in-use event on the
        // train's side of runPos; the scan base is the group-2 stream and the
        // first candidate is one stride past it.
        const int32_t* lastUsed = eventGrp;
        for (;;) {
            const int32_t* tag = lastUsed + stride;
            const bool inUse =
                st::s_checkEventListUse ? st::s_checkEventListUse(2, tag) : false;
            if (!inUse) break;
            const int16_t type = *reinterpret_cast<const int16_t*>(tag + 2); // (short)(tag+0x08)
            const float pos = *reinterpret_cast<const float*>(tag + 6); // (float)(tag+0x18)
            const float f16 = (type == 0xb7) ? carPos : 0.0f;
            const bool cont = (dir > 0)
                                  ? !(pos > (f16 + runPos)) // continue if pos <= f16+runPos or NaN
                                  : !(pos < (runPos - f16)); // continue if pos >= runPos-f16 or NaN
            if (!cont) break;
            lastUsed = tag;
        }

        // 0x1eccc0-0x1eccc2: ev_exec[evOff/4] = lastUsed (lower 32-bit token).
        if (st::p_evExec) {
            st::p_evExec[evOff / 4] = static_cast<int32_t>(reinterpret_cast<uintptr_t>(lastUsed));
        }

        // 0x1eccc6-0x1eccd0: dir = GetLineDir(_LineName, uVar8) (second call).
        const int dir2 = st::s_getLineDir ? st::s_getLineDir(st::s_lineName, uVar8) : dir;
        const int stride2 = dir2 * 9;

        // 0x1eccd6-0x1ecd26 (bri-scan): find the first switch (CSWTCH) event
        // the train is at/past; r4 defaults to 0 (the -1 sentinel -> 0).
        int bri = 0;
        const int32_t* scan = lastUsed;
        for (;;) {
            const bool inUse =
                st::s_checkEventListUse ? st::s_checkEventListUse(2, scan) : false;
            if (!inUse) break;
            const int16_t type = *reinterpret_cast<const int16_t*>(scan + 2);
            const float pos = *reinterpret_cast<const float*>(scan + 6);
            const int idx = static_cast<int>(type) - 0xb4;
            const float f16 = (type == 0xb7) ? carPos : 0.0f;
            // reachedBriCheck = NOT skip, where skip is NaN-safe per the disasm.
            const bool reached = (dir2 > 0)
                                     ? ((f16 + runPos) <= pos) // skip when pos < f16+runPos or NaN
                                     : (pos <= (runPos - f16)); // skip when pos > runPos-f16 or NaN
            if (reached && static_cast<uint32_t>(idx) <= 3) {
                const int briVal = st::p_cswtch ? st::p_cswtch[idx] : -1;
                if (briVal != -1) {
                    bri = briVal;
                    break;
                }
            }
            scan += stride2;
        }

        // 0x1ecd2e-0x1ecd36: initBright[evOff/4] = bri.
        if (st::p_initBright) st::p_initBright[evOff / 4] = bri;

        // 0x1ecd38-0x1ecd40/0x1ecde8: runPos += / -= 2*carPos (actual carPos),
        // signed by uVar8 (stage direction): uVar8 == 0 (stageDir != 0) -> -=.
        runPos = (uVar8 == 0) ? (runPos - carPos - carPos) : (runPos + carPos + carPos);

        // 0x1ecd44-0x1ecd4e: changeBriTrain1Frm(britrain, carIdx, bri) (OLD carIdx).
        if (st::s_changeBriTrain1Frm) {
            st::s_changeBriTrain1Frm(reinterpret_cast<void*>(static_cast<uintptr_t>(britrain)),
                                     carIdx, bri);
        }

        // 0x1ecd4c-0x1ecd5c: carIdx++; evOff += 4; carOff += 0x60; if (carIdx != 0x20) loop.
        carIdx += 1;
        evOff += 4;
        carOff += 0x60;
        if (carIdx != 0x20) continue;
        return;
    }
}

} // namespace dgf
