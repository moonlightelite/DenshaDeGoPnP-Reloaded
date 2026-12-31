// src/graphics/set_train_join_trigger.h — the byte-exact port of
// setTrainJoinTrigger (0x1bfb9d), the train-join trigger builder: given a
// join index, it (1) copies the 3×0x10-byte RAIL_TRIG view (plus the two
// tail words) from the caller's source into the 0x38-byte rail element at
// base + idx*0x38, (2) moves that element's route position by
// (float)angle * mult with RilMoveRoute, (3) rewrites the element's x/y/z as
// doubles via trRilRoutePosToVector, (4) stamps the EVENT_TAG at
// elem = base + idx*0xb4 (+0xa8..+0xe8 region: the *ev fields at
// +0xcc..+0xe0, the two 0x10-byte tag blocks copied from +0xcc to +0xa8,
// the +0xec pointer stamped at +0xc8, and the final distance word at
// +0xe8), (5) publishes into the station array (stArr) at
// +idx*0x14+0x4c4/+0x4c8, +idx*0x04+0x60, +idx*0x18+0x2ac/+0x2b0, and
// stationId ± 1 (sign follows mainDir: > 0 -> +1, <= 0 -> -1; an extra +1
// was applied up front when mainDir < 0) through
// trStStationIDToName / trStStationNameToID / trStStationIDToName /
// getStationStop / setStationTrainMax(-1) / trStGetStationRoutePos, storing
// RilGetRoutePosDistForword's distance (argument order SWAPPED between the
// two branches) into [elem + 0xe8].
//
// Source of truth: Ghidra program `dgf` — setTrainJoinTrigger @ 0x1bfb9d
// (Thumb; the disassembly lists the entry at 0x1bfb9c, 181 instructions,
// body to 0x1bfdc0). Raw disassembly (GROUND TRUTH) verified
// instruction-by-instruction. KEY DECODE FACTS:
//
//   * The ORIGINAL takes 9 args but in a different register order than the
//     stub: r0 = idx, r1 = stationId, r2 = stArr (STATION_TAG*), r3 = evPtr
//     (a pointer to a pointer), s0 = mult (float), s1 = UNUSED (never
//     read), [sp+0] = base84 (the array base — 0xb4 stride for the tag
//     element, 0x38 stride for the rail element, both derived from the SAME
//     base), [sp+4] = railSrc (the 0x38-byte copy source), [sp+8] = angle
//     (an INT, converted with vcvt.f32.s32 and multiplied by mult). The
//     stub (native_ports.h:8640) lists the two stack pointers in slots 5/6
//     before the floats — the port's parameter order follows the STUB:
//     (idx, stationId, stArr, evPtr, base84, railSrc, mult, unused, angle).
//   * angle is a genuine int32: 001bfbfe vldr.32 s14,[sp,#0x70] +
//     001bfc0c vcvt.f32.s32 s15,s14 + 001bfc1c vmul.f32 s0,s15,s0. Ported
//     as (float)angle * mult (two RN steps, -ffp-contract=off safe).
//   * 001bfbb2/001bfce4: mainDir = *0x6d2eac is read TWICE (the up-front
//     sid += (mainDir < 0) and the branch). 001bfd14: `ble` -> the LOW
//     branch is mainDir <= 0; the HIGH branch is mainDir > 0.
//   * The 0x38 rail element: +0x00..+0x2f = 3×0x10 RAIL_TRIG (copied),
//     +0x30/+0x34 = tail words (copied from src+0x30/+0x34), then +8/+0xc
//     (routeID/dist of record 0) are moved, +0x18/+0x20/+0x28 receive
//     DOUBLES (vcvt.f64.f32 exact widening) overwriting records 1/2.
//   * The 0xb4 tag element (elem = base + idx*0xb4): setEventTag is called
//     FIRST (r0 = elem+0xcc, r1 = rail), then the *evPtr fields
//     (s16 @+0, s16 @+2, s32 @+4, s16 @+8, s32 @+0xc, s32 @+0x10, s32
//     @+0x14) are stored to elem+0xcc..+0xe0, then 2×0x10 bytes are copied
//     from elem+0xcc to elem+0xa8, then [elem+0xc8] = *(int*)(elem+0xec) —
//     the store lands at elem+0xc8 (the copy-loop's lr end, 001bfcc8/
//     001bfcd6), NOT elem+0xd8 as the decompiler renders.
//   * stArr stores (disassembly order; strides from the r2 = 3*idx /
//     r3 = 5*idx register math at 001bfcca..001bfde): [stArr+idx*0x14+
//     0x4c4] = (int)(elem+0xa8); [stArr+idx*0x14+0x4c8] = (int)(elem+0xcc);
//     [stArr+idx*0x04+0x60] = *(int*)(elem+0xe4); [stArr+idx*0x18+0x2ac] =
//     moved routeID; [stArr+idx*0x18+0x2b0] = moved dist. The local_40
//     pair = { *(int*)(evec+8), *(float*)(evec+0xc) } with evec =
//     *(int*)(elem+0xec) (read AFTER setEventTag).
//   * Branch call sequence (high, mainDir > 0, sid = stationId + 1):
//     ln1 = *0x6f044c; n1 = trStStationIDToName(ln1, sid); id =
//     trStStationNameToID(ln1, n1); ln2 = *0x6f044c (RE-READ); n2 =
//     trStStationIDToName(ln2, sid); stop = getStationStop(n2); tmax =
//     setStationTrainMax(-1); rp = trStGetStationRoutePos(id, *0x6ec138,
//     stop, tmax); d = RilGetRoutePosDistForword(local_40, rp). LOW branch
//     (mainDir <= 0, sid = stationId + (mainDir<0) - 1): identical except
//     the FINAL call is RilGetRoutePosDistForword(rp, local_40) — ARGUMENTS
//     SWAPPED (001bfd5c/001bfd5e vs 001bfbdb4/001bfbdb6).
//   * [elem + 0xe8] = d is the function's final store.
//
// ── Process-global layout (32-bit ARM, verified) ────────────────────────────
//   0x6d2eac  mainDir        s32 — READ twice
//   0x6f044c  _LineName      s32 — READ once per branch call (the value is
//                                the lineName argument; re-read before the
//                                3rd call of each branch)
//   0x6ec138  _StationList   s32 — READ once per branch
//
// ── Callee side-effects (verified against their disassembly / stubs) ────────
//   RilMoveRoute @ 0x208310: void(ROUTE_POS* pos, float delta) — moves
//     {routeID, dist} in place by the signed delta.
//   trRilRoutePosToVector @ 0x208128: void(int routeID, float dist,
//     float* vec3) — writes x/y/z (3 floats).
//   setEventTag @ 0x1c1f68: void(EVENT_TAG* tag, void* rail) — stamps the
//     tag record at elem+0xcc from the rail element (in the original it
//     leaves the +0xec word as a pointer the function dereferences next).
//   trStStationIDToName @ 0x20ecec: int(int lineName, int stationId).
//   trStStationNameToID @ 0x20ece8: int(int lineName, int name).
//   getStationStop @ 0x20ec74: int(int stationId).
//   setStationTrainMax @ 0x20ec2c: int(int) — always called with -1.
//   trStGetStationRoutePos @ 0x20fddc: void*(int id, int stationList, int
//     stop, int trainMax) — record: route_id @0, route_distance @4.
//   RilGetRoutePosDistForword @ 0x209104: float(const ROUTE_POS* a, const
//     ROUTE_POS* b) — forward distance; the branch picks the argument
//     ORDER.
//
// ── Porting conventions (matching check_event_lecture.h / auto_run_init.h) ──
//  * The 9 callees are SEAMS: bindable function pointers in the detail
//    namespace. Unbound seams are skipped (the original always calls).
//  * The 3 process-globals are SEAMS: bindable slot pointers.
//  * Hardening (not in the original, noted per site): null base84 / railSrc
//    / stArr / evPtr skip the work that would fault; the original always
//    dereferences.
//
// ── UNBOUND in the host (not live yet) ──────────────────────────────────────
//  The stub dgf::setTrainJoinTrigger(...) in native_ports.h:8640 is
//  replaced by a forwarder to impl_setTrainJoinTrigger at integration; the
//  seams are bound there. Until then the byte-exact test
//  (tests/set_train_join_trigger_test.cpp) is the only consumer.
#pragma once

#include <cstddef>
#include <cstdint>

namespace dgf {

namespace set_train_join_trigger_detail {

// ── Function seams (original addresses, exact call shapes) ──────────────────
// pos is an 8-byte pair: pos[0] = routeID (s32), pos[1] = dist (f32 bits).
using RilMoveRouteFn = void (*)(int32_t* pos, float delta);  // 0x208310
inline RilMoveRouteFn s_rilMoveRoute = nullptr;
inline void bindRilMoveRoute(RilMoveRouteFn f) { s_rilMoveRoute = f; }

using TrRilRoutePosToVectorFn =
    void (*)(int32_t routeID, float dist, float* vec3);  // 0x208128
inline TrRilRoutePosToVectorFn s_trRilRoutePosToVector = nullptr;
inline void bindTrRilRoutePosToVector(TrRilRoutePosToVectorFn f) {
    s_trRilRoutePosToVector = f;
}

using SetEventTagFn = void (*)(void* evtag, void* rail);  // 0x1c1f68
inline SetEventTagFn s_setEventTag = nullptr;
inline void bindSetEventTag(SetEventTagFn f) { s_setEventTag = f; }

using TrStStationIDToNameFn = int32_t (*)(int32_t lineName, int32_t stationId);
inline TrStStationIDToNameFn s_trStStationIDToName = nullptr;
inline void bindTrStStationIDToName(TrStStationIDToNameFn f) {
    s_trStStationIDToName = f;
}

using TrStStationNameToIDFn = int32_t (*)(int32_t lineName, int32_t name);
inline TrStStationNameToIDFn s_trStStationNameToID = nullptr;
inline void bindTrStStationNameToID(TrStStationNameToIDFn f) {
    s_trStStationNameToID = f;
}

using GetStationStopFn = int32_t (*)(int32_t stationId);  // 0x20ec74
inline GetStationStopFn s_getStationStop = nullptr;
inline void bindGetStationStop(GetStationStopFn f) { s_getStationStop = f; }

using SetStationTrainMaxFn = int32_t (*)(int32_t v);  // 0x20ec2c
inline SetStationTrainMaxFn s_setStationTrainMax = nullptr;
inline void bindSetStationTrainMax(SetStationTrainMaxFn f) {
    s_setStationTrainMax = f;
}

using TrStGetStationRoutePosFn =
    int32_t* (*)(int32_t id, int32_t stationList, int32_t stop,
                 int32_t trainMax);  // 0x20fddc
inline TrStGetStationRoutePosFn s_trStGetStationRoutePos = nullptr;
inline void bindTrStGetStationRoutePos(TrStGetStationRoutePosFn f) {
    s_trStGetStationRoutePos = f;
}

using RilGetRoutePosDistForwordFn =
    float (*)(const int32_t* a, const int32_t* b);  // 0x209104
inline RilGetRoutePosDistForwordFn s_rilGetRoutePosDistForword = nullptr;
inline void bindRilGetRoutePosDistForword(RilGetRoutePosDistForwordFn f) {
    s_rilGetRoutePosDistForword = f;
}

// ── Global-data seams (32-bit addresses in comments) ────────────────────────
inline int32_t* p_mainDir     = nullptr;  // 0x6d2eac
inline int32_t* p_lineName    = nullptr;  // 0x6f044c (value = lineName arg)
inline int32_t* p_stationList = nullptr;  // 0x6ec138

}  // namespace set_train_join_trigger_detail

// ── setTrainJoinTrigger (0x1bfb9d) — the byte-exact port ────────────────────
// Parameter order follows the native_ports.h stub (the two stack pointers
// base84/railSrc in slots 5/6, the floats in 7/8, the angle int in 9 — see
// the header note for the original's register layout).
inline void impl_setTrainJoinTrigger(int32_t idx, int32_t stationId,
                                     void* stArr, void* evPtr, void* base84,
                                     void* railSrc, float mult, float unused,
                                     int32_t angle) {
    namespace d = set_train_join_trigger_detail;
    (void)unused;  // s1 is never read by the original

    if (!base84 || !railSrc || !stArr || !evPtr) return;  // hardening

    // 001bfbb2: ldr r0,[0x6d2eac] — mainDir (1st read)
    const int32_t mainDir1 = d::p_mainDir ? *d::p_mainDir : 0;
    // 001bfbc4..001bfbca: it lt — sid = stationId + (mainDir < 0 ? 1 : 0)
    int32_t sid = stationId + (mainDir1 < 0 ? 1 : 0);

    // 001bfbb4/001bfbc0: r10 = base84 + idx*0x38 (rail element)
    char* rail = static_cast<char*>(base84) + static_cast<size_t>(idx) * 0x38;
    // 001bfbb0/001bfbbc: r4 = base84 + idx*0xb4 + 0xa8 (tag element region)
    char* elem = static_cast<char*>(base84) + static_cast<size_t>(idx) * 0xb4;
    const char* src = static_cast<const char*>(railSrc);

    // 001bfbd4..001bfbfc: copy 3×0x10 RAIL_TRIG records (16-byte blocks)
    for (int k = 0; k < 3; ++k) {
        const char* s = src + k * 0x10;
        char* t = rail + k * 0x10;
        *reinterpret_cast<int32_t*>(t) = *reinterpret_cast<const int32_t*>(s);
        *reinterpret_cast<int32_t*>(t + 4) =
            *reinterpret_cast<const int32_t*>(s + 4);
        *reinterpret_cast<int32_t*>(t + 8) =
            *reinterpret_cast<const int32_t*>(s + 8);
        *reinterpret_cast<int32_t*>(t + 0xc) =
            *reinterpret_cast<const int32_t*>(s + 0xc);
    }
    // 001bfc04..001bfc14: tail words past the 3 records
    *reinterpret_cast<int32_t*>(rail + 0x30) =
        *reinterpret_cast<const int32_t*>(src + 0x30);
    *reinterpret_cast<int32_t*>(rail + 0x34) =
        *reinterpret_cast<const int32_t*>(src + 0x34);

    // 001bfbfe/001bfc0c: s15 = (float)(int32)angle ; 001bfc1c: s0 = s15 * s0
    const float f = static_cast<float>(angle) * mult;

    // 001bfc18..001bfc26: pos = { rail[8] (routeID), rail[0xc] (dist) }
    int32_t pos[2];
    pos[0] = *reinterpret_cast<int32_t*>(rail + 8);
    *reinterpret_cast<float*>(&pos[1]) =
        *reinterpret_cast<float*>(rail + 0xc);
    // 001bfc28: bl RilMoveRoute(sp+0x10, s0)
    if (d::s_rilMoveRoute) d::s_rilMoveRoute(pos, f);
    // 001bfc2c..001bfc3a: write the moved pair back
    *reinterpret_cast<int32_t*>(rail + 8) = pos[0];
    *reinterpret_cast<float*>(rail + 0xc) = *reinterpret_cast<float*>(&pos[1]);

    // 001bfc3e: bl trRilRoutePosToVector(routeID, s0=dist, sp)
    float vec3[3] = {0.0f, 0.0f, 0.0f};
    if (d::s_trRilRoutePosToVector) {
        d::s_trRilRoutePosToVector(pos[0], *reinterpret_cast<float*>(&pos[1]),
                                   vec3);
    }
    // 001bfc52..001bfc66: vcvt.f64.f32 + vstr.64 (exact widening)
    *reinterpret_cast<double*>(rail + 0x18) = static_cast<double>(vec3[0]);
    *reinterpret_cast<double*>(rail + 0x20) = static_cast<double>(vec3[1]);
    *reinterpret_cast<double*>(rail + 0x28) = static_cast<double>(vec3[2]);

    // 001bfc6a: bl setEventTag(elem+0xcc, rail)
    if (d::s_setEventTag) d::s_setEventTag(elem + 0xcc, rail);

    // 001bfc6e..001bfc9c: *evPtr fields -> elem+0xcc..+0xe0
    // (s16 @+0, s16 @+2, s32 @+4, s16 @+8, s32 @+0xc, s32 @+0x10, s32 @+0x14)
    const char* ev = static_cast<const char*>(*reinterpret_cast<void**>(evPtr));
    if (ev) {
        *reinterpret_cast<int16_t*>(elem + 0xcc) =
            *reinterpret_cast<const int16_t*>(ev + 0);
        *reinterpret_cast<int16_t*>(elem + 0xce) =
            *reinterpret_cast<const int16_t*>(ev + 2);
        *reinterpret_cast<int32_t*>(elem + 0xd0) =
            *reinterpret_cast<const int32_t*>(ev + 4);
        *reinterpret_cast<int16_t*>(elem + 0xd4) =
            *reinterpret_cast<const int16_t*>(ev + 8);
        *reinterpret_cast<int32_t*>(elem + 0xd8) =
            *reinterpret_cast<const int32_t*>(ev + 0xc);
        *reinterpret_cast<int32_t*>(elem + 0xdc) =
            *reinterpret_cast<const int32_t*>(ev + 0x10);
        *reinterpret_cast<int32_t*>(elem + 0xe0) =
            *reinterpret_cast<const int32_t*>(ev + 0x14);
    }

    // 001bfc9e..001bfcc6: copy 2×0x10 from elem+0xcc to elem+0xa8
    for (int k = 0; k < 2; ++k) {
        const char* s = elem + 0xcc + k * 0x10;
        char* t = elem + 0xa8 + k * 0x10;
        *reinterpret_cast<int32_t*>(t) = *reinterpret_cast<const int32_t*>(s);
        *reinterpret_cast<int32_t*>(t + 4) =
            *reinterpret_cast<const int32_t*>(s + 4);
        *reinterpret_cast<int32_t*>(t + 8) =
            *reinterpret_cast<const int32_t*>(s + 8);
        *reinterpret_cast<int32_t*>(t + 0xc) =
            *reinterpret_cast<const int32_t*>(s + 0xc);
    }

    // 001bfcc8/001bfcd6: [elem+0xc8] = *(int*)(elem+0xec) — lr sits at
    // elem+0xc8 (the copy-loop end), NOT elem+0xd8 (decompiler misrender).
    const int32_t evec = *reinterpret_cast<int32_t*>(elem + 0xec);
    *reinterpret_cast<int32_t*>(elem + 0xc8) = evec;

    // 001bfce2: r2 = *(int*)(elem+0xec) (RE-READ — same value)
    const int32_t evec2 = *reinterpret_cast<int32_t*>(elem + 0xec);
    // 001bfce4: mainDir (2nd read)
    const int32_t mainDir2 = d::p_mainDir ? *d::p_mainDir : 0;
    // 001bfce6: e4 = *(int*)(elem+0xe4)
    const int32_t e4 = *reinterpret_cast<int32_t*>(elem + 0xe4);
    // 001bfcea/001bfcec: local_40 = { *(int*)(evec+8), *(float*)(evec+0xc) }
    int32_t l40[2];
    const char* evrec =
        reinterpret_cast<const char*>(static_cast<uintptr_t>(evec2));
    l40[0] = evrec ? *reinterpret_cast<const int32_t*>(evrec + 8) : 0;
    *reinterpret_cast<float*>(&l40[1]) =
        evrec ? *reinterpret_cast<const float*>(evrec + 0xc) : 0.0f;
    // 001bfcf2/001bfcf4: the moved route position
    const int32_t newRid = pos[0];
    const float newDist = *reinterpret_cast<float*>(&pos[1]);

    // 001bfcf6..001bfd10: the five stArr publishes (disassembly order).
    // Strides from the register math (r2 = 3*idx, r3 = 5*idx before the
    // shifts): [stArr+idx*0x14+0x4c4], [stArr+idx*0x14+0x4c8],
    // [stArr+idx*0x04+0x60], [stArr+idx*0x18+0x2ac], [stArr+idx*0x18+0x2b0].
    char* sa = static_cast<char*>(stArr);
    *reinterpret_cast<int32_t*>(sa + static_cast<size_t>(idx) * 0x14 + 0x4c4) =
        static_cast<int32_t>(reinterpret_cast<uintptr_t>(elem + 0xa8) &
                             0xffffffffu);
    *reinterpret_cast<int32_t*>(sa + static_cast<size_t>(idx) * 0x14 + 0x4c8) =
        static_cast<int32_t>(reinterpret_cast<uintptr_t>(elem + 0xcc) &
                             0xffffffffu);
    *reinterpret_cast<int32_t*>(sa + static_cast<size_t>(idx) * 4 + 0x60) = e4;
    *reinterpret_cast<int32_t*>(sa + static_cast<size_t>(idx) * 0x18 + 0x2ac) =
        newRid;
    *reinterpret_cast<float*>(sa + static_cast<size_t>(idx) * 0x18 + 0x2b0) =
        newDist;

    // 001bfd14: ble — HIGH branch iff mainDir > 0
    int32_t ln1 = d::p_lineName ? *d::p_lineName : 0;
    float dval = 0.0f;
    if (mainDir2 > 0) {
        // 001bfd1a: r7 = sid + 1
        const int32_t s = sid + 1;
        // 001bfd1c..001bfd22: n1 = trStStationIDToName(ln1, s)
        int32_t n1 = 0;
        if (d::s_trStStationIDToName) n1 = d::s_trStStationIDToName(ln1, s);
        // 001bfd26..001bfd2a: id = trStStationNameToID(ln1, n1)
        int32_t id = 0;
        if (d::s_trStStationNameToID) id = d::s_trStStationNameToID(ln1, n1);
        // 001bfd3a: ln2 = *0x6f044c (RE-READ)
        const int32_t ln2 = d::p_lineName ? *d::p_lineName : 0;
        // 001bfd3e: n2 = trStStationIDToName(ln2, s)
        int32_t n2 = 0;
        if (d::s_trStStationIDToName) n2 = d::s_trStStationIDToName(ln2, s);
        // 001bfd42: stop = getStationStop(n2)
        int32_t stop = 0;
        if (d::s_getStationStop) stop = d::s_getStationStop(n2);
        // 001bfd48/001bfd4c: tmax = setStationTrainMax(-1)
        int32_t tmax = 0;
        if (d::s_setStationTrainMax) tmax = d::s_setStationTrainMax(-1);
        // 001bfd58: rp = trStGetStationRoutePos(id, *0x6ec138, stop, tmax)
        int32_t sl = d::p_stationList ? *d::p_stationList : 0;
        int32_t* rp = nullptr;
        if (d::s_trStGetStationRoutePos) {
            rp = d::s_trStGetStationRoutePos(id, sl, stop, tmax);
        }
        // 001bfd5c/001bfd5e/001bfd60: (local_40, rp) — normal order
        if (d::s_rilGetRoutePosDistForword) {
            dval = d::s_rilGetRoutePosDistForword(l40, rp);
        }
    } else {
        // 001bfd72: r7 = sid - 1
        const int32_t s = sid - 1;
        int32_t n1 = 0;
        if (d::s_trStStationIDToName) n1 = d::s_trStStationIDToName(ln1, s);
        int32_t id = 0;
        if (d::s_trStStationNameToID) id = d::s_trStStationNameToID(ln1, n1);
        const int32_t ln2 = d::p_lineName ? *d::p_lineName : 0;
        int32_t n2 = 0;
        if (d::s_trStStationIDToName) n2 = d::s_trStStationIDToName(ln2, s);
        int32_t stop = 0;
        if (d::s_getStationStop) stop = d::s_getStationStop(n2);
        int32_t tmax = 0;
        if (d::s_setStationTrainMax) tmax = d::s_setStationTrainMax(-1);
        int32_t sl = d::p_stationList ? *d::p_stationList : 0;
        int32_t* rp = nullptr;
        if (d::s_trStGetStationRoutePos) {
            rp = d::s_trStGetStationRoutePos(id, sl, stop, tmax);
        }
        // 001bfbdb4/001bfbdb6/001bfbdb6: (rp, local_40) — SWAPPED order
        if (d::s_rilGetRoutePosDistForword) {
            dval = d::s_rilGetRoutePosDistForword(rp, l40);
        }
    }

    // 001bfd64/001bfbdba: vstr.32 s0,[r4,#0x40] — [elem+0xe8] = d
    *reinterpret_cast<float*>(elem + 0xe8) = dval;
}

}  // namespace dgf
