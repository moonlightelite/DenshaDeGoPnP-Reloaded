// src/graphics/set_train_join_stop_trigger.h — the byte-exact port of
// setTrainJoinStopTrigger (0x1c0471), the join-stop tag installer: it
// resolves the current station id (*(int*)(getStationStatus()+0x18)), bails
// unless the TaikouJoinTrig table (0x6d2eb0 = mainDir+4) is non-null, then
// scans the 0x2c8-stride TaikouJoinTrig records for a record whose
// (short)(rec+0xcc) equals the CURRENT station id (+1 when mainDir < 0) —
// phase 1 — and, on a miss, re-reads getTaikouList_num() and scans again
// for (short)(rec+0xcc) equal to the station id + mainDir (+1 when
// mainDir < 0) — phase 2. A phase-1 hit fires with r12 = 1 (the copies come
// from rec + 0xb4), a phase-2 hit with r12 = 0 (from rec + 0x00): in both,
// name = trStStationIDToName(*0x6f044c, stationId [+ mainDir in phase 2]),
// ev = trStGetMainStationEvent(name) (an int[2] of destination pointers),
// then 0x20 bytes + the trailing pointer are copied: ev[0] <- recbase+0xa8,
// *(int*)(ev[0]+0x20) = *(int*)(recbase+0xc8); ev[1] <- recbase+0xcc,
// *(int*)(ev[1]+0x20) = *(int*)(recbase+0xec).
//
// Source of truth: Ghidra program `dgf` — setTrainJoinStopTrigger @
// 0x1c0471 (Thumb; the disassembly lists the entry at 0x1c0470, 117
// instructions, body to 0x1c05c0). Raw disassembly (GROUND TRUTH) verified
// instruction-by-instruction. KEY DECODE FACTS:
//
//   * No parameters (the original reads only process-globals).
//   * 0x6d2eac = mainDir; 0x6d2eb0 = TaikouJoinTrig (r7 = 0x6d2eac, the
//     table is read at [r7,#4]); 0x6f044c = _LineName (READ once per fire:
//     the value is the lineName argument).
//   * mainDir is read TWICE in total: at 001c048e (r1 — used for the
//     phase-1 target AND, because r1 survives the call-free scan loop, for
//     the phase-2 target BASE at 001c04cc) and at 001c04d4 (AFTER the 2nd
//     getTaikouList_num call clobbers r1 — used for the phase-2 +1
//     correction AND the fire-B name argument at 001c05a4).
//   * Scan shape (BOTH phases, identical): record 0 is checked first
//     (001c04a2 / 001c04e0), then i = 1..: the gate (001c04c2 / 001c0500)
//     stops BEFORE checking record i when i == num, and the cap
//     (001c04be cmp #0x60 / 001c04fc) fires when i+1 == 96 — i.e. records
//     i = 0..min(num-1, 95) are examined (96 records max, index 0x5f last),
//     tag = (int16)(rec + 0xcc) (ldrsh), rec = tjt + i*0x2c8. A miss in
//     phase 1 (or num == 0, which SKIPS phase 1 entirely via 001c049c ->
//     001c05ba's re-check of tjt != 0 -> 001c04cc) falls into phase 2; a
//     phase-2 miss (or num2 == 0, cbz 001c04dc) RETURNS.
//   * The scan base is RE-READ from 0x6d2eb0 at the start of each phase
//     (001c04a0 / 001c04de), distinct from the null-gate read at 001c0480.
//   * Fire copy sizes: two 16-byte-block loops (2 iterations each) + two
//     pointer stores, exactly as the disasm renders.
//
// ── Process-global layout (32-bit ARM, verified) ────────────────────────────
//   0x6d2eac  mainDir          s32 — READ twice (001c048e, 001c04d4)
//   0x6d2eb0  TaikouJoinTrig   s32 — READ at gate + once per phase
//   0x6f044c  _LineName        s32 — READ once per fire
//
// ── Callee side-effects (verified against their disassembly / stubs) ────────
//   getStationStatus @ 0x20ec08: void*() — record: station id at +0x18.
//   getTaikouList_num @ 0x1bed4c: int() — number of join-trig records.
//   trStStationIDToName @ 0x20ecec: int(int lineName, int stationId).
//   trStGetMainStationEvent @ 0x2103d0: void*(int name) — an int[2]: the
//     two destination pointer slots the fire copies fill.
//
// ── Porting conventions (matching check_event_lecture.h / auto_run_init.h) ──
//  * The 4 callees are SEAMS: bindable function pointers. Unbound seams are
//    skipped (the original always calls); an unbound trStGetMainStationEvent
//    yields a null ev and the copies are skipped.
//  * The 3 process-globals are SEAMS: bindable slot pointers.
//  * Hardening (not in the original, noted per site): a null getStationStatus
//    result uses stationId = 0; null dest pointers skip the copy; the
//    original would fault.
//
// ── UNBOUND in the host (not live yet) ──────────────────────────────────────
//  The stub dgf::setTrainJoinStopTrigger() in native_ports.h:7363 is
//  replaced by a forwarder to impl_setTrainJoinStopTrigger at integration.
#pragma once

#include <cstddef>
#include <cstdint>

namespace dgf {

namespace set_train_join_stop_trigger_detail {

// ── Function seams (original addresses, exact call shapes) ──────────────────
using GetStationStatusFn = int32_t* (*)();  // 0x20ec08
inline GetStationStatusFn s_getStationStatus = nullptr;
inline void bindGetStationStatus(GetStationStatusFn f) {
    s_getStationStatus = f;
}

using GetTaikouListNumFn = int32_t (*)();  // 0x1bed4c
inline GetTaikouListNumFn s_getTaikouListNum = nullptr;
inline void bindGetTaikouListNum(GetTaikouListNumFn f) {
    s_getTaikouListNum = f;
}

using TrStStationIDToNameFn = int32_t (*)(int32_t lineName, int32_t stationId);
inline TrStStationIDToNameFn s_trStStationIDToName = nullptr;
inline void bindTrStStationIDToName(TrStStationIDToNameFn f) {
    s_trStStationIDToName = f;
}

using TrStGetMainStationEventFn = int32_t* (*)(int32_t name);  // 0x2103d0
inline TrStGetMainStationEventFn s_trStGetMainStationEvent = nullptr;
inline void bindTrStGetMainStationEvent(TrStGetMainStationEventFn f) {
    s_trStGetMainStationEvent = f;
}

// ── Global-data seams (32-bit addresses in comments) ────────────────────────
inline int32_t* p_mainDir        = nullptr;  // 0x6d2eac
inline int32_t* p_taikouJoinTrig = nullptr;  // 0x6d2eb0
inline int32_t* p_lineName       = nullptr;  // 0x6f044c (value = lineName arg)

// One phase's scan (001c04a2..001c04c0 / 001c04e0..001c0508): examines
// records i = 0..min(num-1, 95) for (int16)(rec + 0xcc) == target and
// returns the matched record pointer or nullptr. The 96-record cap applies
// even when num <= 0 (the original only skips the scan for num == 0 via the
// caller's branch; a negative num scans 0..95).
inline int32_t* scanPhase(int32_t* tjt, int32_t num, int32_t target) {
    const int32_t limit = (num <= 0) ? 96 : (num < 96 ? num : 96);
    for (int32_t i = 0; i < limit; ++i) {
        if (*reinterpret_cast<int16_t*>(
                reinterpret_cast<char*>(tjt) + static_cast<size_t>(i) * 0x2c8 +
                0xcc) == target)
            return tjt + static_cast<size_t>(i) * (0x2c8 / 4);
    }
    return nullptr;
}

// The shared fire block (001c052a..001c059c): copies the two 0x20-byte tag
// blocks + the trailing pointer from rec + 0xb4*r12 into ev[0]/ev[1].
inline void fireCopies(const int32_t* ev, int32_t* rec, int32_t r12) {
    const char* recbase = reinterpret_cast<char*>(rec) + 0xb4 * r12;
    char* d0 = reinterpret_cast<char*>(static_cast<uintptr_t>(ev[0]));
    char* d1 = reinterpret_cast<char*>(static_cast<uintptr_t>(ev[1]));
    // 001c0538..001c055e: recbase+0xa8 -> ev[0] (2 × 16-byte blocks)
    for (int k = 0; k < 2; ++k) {
        const char* s = recbase + 0xa8 + k * 0x10;
        char* t = d0 + k * 0x10;
        *reinterpret_cast<int32_t*>(t) = *reinterpret_cast<const int32_t*>(s);
        *reinterpret_cast<int32_t*>(t + 4) =
            *reinterpret_cast<const int32_t*>(s + 4);
        *reinterpret_cast<int32_t*>(t + 8) =
            *reinterpret_cast<const int32_t*>(s + 8);
        *reinterpret_cast<int32_t*>(t + 0xc) =
            *reinterpret_cast<const int32_t*>(s + 0xc);
    }
    // 001c0560/001c0568: [ev[0]+0x20] = *(recbase+0xc8)
    *reinterpret_cast<int32_t*>(d0 + 0x20) =
        *reinterpret_cast<const int32_t*>(recbase + 0xc8);
    // 001c0572..001c0596: recbase+0xcc -> ev[1] (2 × 16-byte blocks)
    for (int k = 0; k < 2; ++k) {
        const char* s = recbase + 0xcc + k * 0x10;
        char* t = d1 + k * 0x10;
        *reinterpret_cast<int32_t*>(t) = *reinterpret_cast<const int32_t*>(s);
        *reinterpret_cast<int32_t*>(t + 4) =
            *reinterpret_cast<const int32_t*>(s + 4);
        *reinterpret_cast<int32_t*>(t + 8) =
            *reinterpret_cast<const int32_t*>(s + 8);
        *reinterpret_cast<int32_t*>(t + 0xc) =
            *reinterpret_cast<const int32_t*>(s + 0xc);
    }
    // 001c0598/001c059a: [ev[1]+0x20] = *(recbase+0xec)
    *reinterpret_cast<int32_t*>(d1 + 0x20) =
        *reinterpret_cast<const int32_t*>(recbase + 0xec);
}

}  // namespace set_train_join_stop_trigger_detail

// ── setTrainJoinStopTrigger (0x1c0471) — the byte-exact port ────────────────
inline void impl_setTrainJoinStopTrigger() {
    namespace d = set_train_join_stop_trigger_detail;

    // 001c047c: bl getStationStatus
    int32_t* st = d::s_getStationStatus ? d::s_getStationStatus() : nullptr;
    // 001c0480: r3 = TaikouJoinTrig (the null gate, read FIRST)
    const int32_t tjt0 = d::p_taikouJoinTrig ? *d::p_taikouJoinTrig : 0;
    // 001c0482: r8 = *(int*)(r0 + 0x18) = stationId
    const int32_t stationId =
        st ? *reinterpret_cast<int32_t*>(reinterpret_cast<char*>(st) + 0x18)
           : 0;
    // 001c0486/001c0488: tjt == 0 -> return
    if (tjt0 == 0) return;

    // 001c048a: bl getTaikouList_num (1st call)
    const int32_t num = d::s_getTaikouListNum ? d::s_getTaikouListNum() : 0;
    // 001c048e: r1 = mainDir (1st read — survives into 001c04cc)
    const int32_t mainDir1 = d::p_mainDir ? *d::p_mainDir : 0;
    // 001c0490..001c0498: ite lt — target1 = stationId + (mainDir < 0)
    const int32_t target1 = stationId + (mainDir1 < 0 ? 1 : 0);

    int32_t* matched = nullptr;
    if (num != 0) {
        // 001c04a0: r5 = TaikouJoinTrig (RE-READ) ; phase-1 scan
        matched = d::scanPhase(
            reinterpret_cast<int32_t*>(
                static_cast<uintptr_t>(d::p_taikouJoinTrig ?
                                            *d::p_taikouJoinTrig
                                            : 0)),
            num, target1);
    }
    if (matched) {
        // ── 001c0512: FIRE A (phase-1 hit, r12 = 1) ───────────────────────
        // 001c051c/001c0516/001c051e: name = IDtoName(*0x6f044c, stationId)
        const int32_t ln = d::p_lineName ? *d::p_lineName : 0;
        const int32_t name = d::s_trStStationIDToName
                                 ? d::s_trStStationIDToName(ln, stationId)
                                 : 0;
        // 001c0522: ev = trStGetMainStationEvent(name)
        int32_t* ev = d::s_trStGetMainStationEvent
                          ? d::s_trStGetMainStationEvent(name)
                          : nullptr;
        if (ev) d::fireCopies(ev, matched, 1);  // 001c0526/001c052a..
        return;
    }

    // 001c04cc: r6 = stationId + r1 — the phase-2 target BASE uses the
    // 1st mainDir read (r1 survived the call-free phase-1 scan).
    int32_t target2 = stationId + mainDir1;
    // 001c04d0: bl getTaikouList_num (2nd call — clobbers r1)
    const int32_t num2 = d::s_getTaikouListNum ? d::s_getTaikouListNum() : 0;
    // 001c04d4: r1 = mainDir (2nd read, AFTER the bl)
    const int32_t mainDir2 = d::p_mainDir ? *d::p_mainDir : 0;
    // 001c04d6..001c04da: it lt — target2 += (mainDir2 < 0)
    if (mainDir2 < 0) ++target2;
    // 001c04dc: cbz num2 -> return
    if (num2 == 0) return;

    // 001c04de: r5 = TaikouJoinTrig (RE-READ) ; phase-2 scan
    matched = d::scanPhase(
        reinterpret_cast<int32_t*>(
            static_cast<uintptr_t>(d::p_taikouJoinTrig ? *d::p_taikouJoinTrig
                                                       : 0)),
        num2, target2);
    if (matched) {
        // ── 001c05a0: FIRE B (phase-2 hit, r12 = 0) ───────────────────────
        // 001c05a4: r1 = stationId + mainDir2 (the 2nd read; NO +1)
        const int32_t ln = d::p_lineName ? *d::p_lineName : 0;
        const int32_t name = d::s_trStStationIDToName
                                 ? d::s_trStStationIDToName(ln,
                                                            stationId + mainDir2)
                                 : 0;
        // 001c05b0: ev = trStGetMainStationEvent(name)
        int32_t* ev = d::s_trStGetMainStationEvent
                          ? d::s_trStGetMainStationEvent(name)
                          : nullptr;
        if (ev) d::fireCopies(ev, matched, 0);  // 001c05b4/001c05b8 -> 052a
    }
}

}  // namespace dgf
