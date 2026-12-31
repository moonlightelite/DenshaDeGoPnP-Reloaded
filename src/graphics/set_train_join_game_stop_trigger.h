// src/graphics/set_train_join_game_stop_trigger.h — the byte-exact port of
// setTrainJoinGameStopTrigger (0x1c01f5), the game-stop tag installer: same
// two-phase TaikouJoinTrig scan as setTrainJoinStopTrigger (stationId from
// getStationStatus()+0x18, table null-gated at 0x6d2eb0, phase 1 target =
// stationId (+1 if mainDir<0), phase 2 target = stationId + mainDir (+1 if
// mainDir<0), 0x2c8-stride records, (short)(rec+0xcc) tags, 96-record cap,
// num/num2 caps, getTaikouList_num called once per phase), but a phase hit
// fires the GAME-STOP body: name = trStStationIDToName(*0x6f044c, stationId
// [phase 1] / stationId + mainDir2 [phase 2]), ev =
// trStGetMainStationEvent(name) (an int[5] of destination pointers), then
// FIVE 0x20-byte blocks + five trailing pointers are copied from the matched
// record (offsets 0x210/0x234/0x258/0x27c/0x2a0, trailing words at
// 0x230/0x254/0x278/0x29c/0x2c0 — no r12 base offset, identical for both
// phases) into ev[0..4], and the shared tail resolves the stop route:
// rp2 = *(int*)(ev[1]+0x20); (route_id, dist) = (*(int*)(rp2+8),
// *(float*)(rp2+0xc)) -> _NextRoutePos (0x6ec184) and _StopRoutePos
// (0x6ec1a8, dist stored first), then id = trStStationNameToID(*0x6f044c,
// mainDir3 + stationId), rp = trStGetStationRoutePos(id, *0x6ec138,
// getStationStop(mainDir4 + stationId), setStationTrainMax(-1)), and the
// final four stores: _SerchDirStop (0x6ec1c0) = mainDir5,
// _RunRoutePos.route_id (0x6f0434) = rp[0], _RunRoutePos.dist = *(float*)&
// rp[1], _SerchDirNext (0x6ec19c) = mainDir5.
//
// Source of truth: Ghidra program `dgf` — setTrainJoinGameStopTrigger @
// 0x1c01f5 (Thumb; the disassembly lists the entry at 0x1c01f4, 206
// instructions, body to 0x1c046a). Raw disassembly (GROUND TRUTH) verified
// instruction-by-instruction. KEY DECODE FACTS:
//
//   * No parameters (the original reads only process-globals).
//   * mainDir (0x6d2eac) is read FIVE times: 001c0212 (r1 — phase-1 target
//     + phase-2 target BASE at 001c0252, r1 survives the call-free scan),
//     001c0258 (AFTER the 2nd getTaikouList_num — phase-2 +1 correction +
//     fire-B name arg at 001c044c), 001c03d4 (tail: the NameToID arg),
//     001c03f6 (tail: the getStationStop arg), 001c041c (tail: the two
//     _SerchDir stores). The port reads the seam at each site.
//   * Scan shape (BOTH phases): record 0 first (001c0228/001c0268), then
//     i = 1..: gate (001c0248/001c028c) stops BEFORE record i when
//     i == num; cap (001c0244/001c0288) when i+1 == 96 — records examined
//     i = 0..min(num-1, 95). num == 0 SKIPS phase 1 (001c021e -> 001c0460
//     re-checks tjt != 0 -> 001c0252); num2 == 0 returns (cbz 001c0262).
//     The scan base is RE-READ from 0x6d2eb0 per phase (001c0224/001c0264),
//     distinct from the gate read at 001c0204.
//   * Fire A (001c029e): IDtoName(ln, stationId) -> GetMainStationEvent ->
//     b into the shared copy block at 001c02b4. Fire B (001c0448):
//     IDtoName(ln, stationId + mainDir2) -> GetMainStationEvent -> b
//     001c02b4. r5 = matched record in both.
//   * Copy blocks (disasm order): for i in 0..4: 2×16-byte blocks from
//     rec + src[i] to ev[i], then [ev[i]+0x20] = *(rec + src[i]+0x20) — the
//     pointer store of block i happens AFTER block i+1's destination is
//     loaded (ev[0]+0x20 at 001c02f0, ev[1]+0x20 at 001c0326, ev[2]+0x20 at
//     001c035c, ev[3]+0x20 at 001c0392, ev[4]+0x20 at 001c03d0). The tail
//     then reads rp2 = *(int*)(ev[1]+0x20) — i.e. *(rec+0x254), the value
//     just copied.
//   * Tail store order (001c03d0..001c0442): [ev[4]+0x20]; _NextRoutePos
//     .route_id; .dist; _StopRoutePos.dist; .route_id; (calls);
//     _SerchDirStop; _RunRoutePos.route_id; _RunRoutePos.dist;
//     _SerchDirNext.
//   * _RunRoutePos.dist is a raw 32-bit store of rp[1] (f32 bits) — ported
//     as a float store of *(float*)&rp[1].
//
// ── Process-global layout (32-bit ARM, verified) ────────────────────────────
//   0x6d2eac  mainDir          s32 — READ five times
//   0x6d2eb0  TaikouJoinTrig   s32 — gate + per-phase re-read
//   0x6f044c  _LineName        s32 — READ once per fire + once in the tail
//   0x6ec138  _StationList     s32 — READ once in the tail
//   0x6ec184  _NextRoutePos    {s32 route_id, f32 dist}
//   0x6ec1a8  _StopRoutePos    {s32 route_id, f32 dist}
//   0x6ec19c  _SerchDirNext    s32
//   0x6ec1c0  _SerchDirStop    s32
//   0x6f0434  _RunRoutePos     {s32 route_id, f32 dist}
//
// ── Callee side-effects (verified against their disassembly / stubs) ────────
//   getStationStatus @ 0x20ec08: void*() — record: station id at +0x18.
//   getTaikouList_num @ 0x1bed4c: int().
//   trStStationIDToName @ 0x20ecec: int(int lineName, int stationId).
//   trStGetMainStationEvent @ 0x2103d0: void*(int name) — here an int[5].
//   trStStationNameToID @ 0x20ece8: int(int lineName, int name).
//   getStationStop @ 0x20ec74: int(int stationId).
//   setStationTrainMax @ 0x20ec2c: int(int) — always called with -1.
//   trStGetStationRoutePos @ 0x20fddc: void*(int id, int stationList, int
//     stop, int trainMax) — record: route_id @0, route_distance @4.
//
// ── Porting conventions (matching check_event_lecture.h / auto_run_init.h) ──
//  * The 8 callees are SEAMS (bindable function pointers); unbound = skip.
//  * The 9 process-globals are SEAMS (bindable slot pointers); a null
//    pointer seam uses 0 for reads.
//  * Hardening (not in the original, noted per site): null ev destinations
//    skip their copy block; a null rp2/rp skips the dependent work; the
//    original would fault.
//
// ── UNBOUND in the host (not live yet) ──────────────────────────────────────
//  The stub dgf::setTrainJoinGameStopTrigger() in native_ports.h:9133 is
//  replaced by a forwarder to impl_setTrainJoinGameStopTrigger at
//  integration.
#pragma once

#include <cstddef>
#include <cstdint>

namespace dgf {

namespace set_train_join_game_stop_trigger_detail {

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

// ── Global-data seams (32-bit addresses in comments) ────────────────────────
inline int32_t* p_mainDir        = nullptr;  // 0x6d2eac
inline int32_t* p_taikouJoinTrig = nullptr;  // 0x6d2eb0
inline int32_t* p_lineName       = nullptr;  // 0x6f044c
inline int32_t* p_stationList    = nullptr;  // 0x6ec138
inline int32_t* p_nextRoutePos   = nullptr;  // 0x6ec184 {s32, f32}
inline int32_t* p_stopRoutePos   = nullptr;  // 0x6ec1a8 {s32, f32}
inline int32_t* p_serchDirNext   = nullptr;  // 0x6ec19c
inline int32_t* p_serchDirStop   = nullptr;  // 0x6ec1c0
inline int32_t* p_runRoutePos    = nullptr;  // 0x6f0434 {s32, f32}

// One phase's scan (001c0228..001c0250 / 001c0268..001c0294): records
// i = 0..min(num-1, 95) for (int16)(rec + 0xcc) == target.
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

// The shared copy block (001c02b4..001c03d0): five 0x20-byte tag blocks +
// the five trailing pointers from the matched record into ev[0..4].
inline void fireCopies(const int32_t* ev, int32_t* rec) {
    // src block bases and trailing-word offsets (disasm order)
    static const int32_t kSrc[5]  = {0x210, 0x234, 0x258, 0x27c, 0x2a0};
    static const int32_t kTrail[5] = {0x230, 0x254, 0x278, 0x29c, 0x2c0};
    const char* r = reinterpret_cast<const char*>(rec);
    int32_t* dests[5];
    for (int i = 0; i < 5; ++i)
        dests[i] = reinterpret_cast<int32_t*>(static_cast<uintptr_t>(ev[i]));
    // 001c02b4..001c03bc: the five 2×16-byte block copies
    for (int i = 0; i < 5; ++i) {
        if (!dests[i]) continue;  // hardening
        const char* s = r + kSrc[i];
        char* t = reinterpret_cast<char*>(dests[i]);
        for (int k = 0; k < 2; ++k) {
            const char* ss = s + k * 0x10;
            char* tt = t + k * 0x10;
            *reinterpret_cast<int32_t*>(tt) =
                *reinterpret_cast<const int32_t*>(ss);
            *reinterpret_cast<int32_t*>(tt + 4) =
                *reinterpret_cast<const int32_t*>(ss + 4);
            *reinterpret_cast<int32_t*>(tt + 8) =
                *reinterpret_cast<const int32_t*>(ss + 8);
            *reinterpret_cast<int32_t*>(tt + 0xc) =
                *reinterpret_cast<const int32_t*>(ss + 0xc);
        }
    }
    // 001c02f0/001c0326/001c035c/001c0392/001c03d0: the trailing pointers
    for (int i = 0; i < 5; ++i) {
        if (!dests[i]) continue;
        *reinterpret_cast<int32_t*>(reinterpret_cast<char*>(dests[i]) + 0x20) =
            *reinterpret_cast<const int32_t*>(r + kTrail[i]);
    }
}

}  // namespace set_train_join_game_stop_trigger_detail

// ── setTrainJoinGameStopTrigger (0x1c01f5) — the byte-exact port ────────────
inline void impl_setTrainJoinGameStopTrigger() {
    namespace d = set_train_join_game_stop_trigger_detail;

    // 001c0200: bl getStationStatus
    int32_t* st = d::s_getStationStatus ? d::s_getStationStatus() : nullptr;
    // 001c0204: r3 = TaikouJoinTrig (the null gate, read FIRST)
    const int32_t tjt0 = d::p_taikouJoinTrig ? *d::p_taikouJoinTrig : 0;
    // 001c0208: r7 = *(int*)(r0 + 0x18) = stationId
    const int32_t stationId =
        st ? *reinterpret_cast<int32_t*>(reinterpret_cast<char*>(st) + 0x18)
           : 0;
    // 001c020a/001c020c: tjt == 0 -> return
    if (tjt0 == 0) return;

    // 001c020e: bl getTaikouList_num (1st call)
    const int32_t num = d::s_getTaikouListNum ? d::s_getTaikouListNum() : 0;
    // 001c0212: r1 = mainDir (1st read — survives into 001c0252)
    const int32_t mainDir1 = d::p_mainDir ? *d::p_mainDir : 0;
    // 001c0216..001c021c: ite lt — target1 = stationId + (mainDir < 0)
    const int32_t target1 = stationId + (mainDir1 < 0 ? 1 : 0);

    int32_t* matched = nullptr;
    if (num != 0) {
        // 001c0224: r5 = TaikouJoinTrig (RE-READ) ; phase-1 scan
        matched = d::scanPhase(
            reinterpret_cast<int32_t*>(
                static_cast<uintptr_t>(d::p_taikouJoinTrig ?
                                            *d::p_taikouJoinTrig
                                            : 0)),
            num, target1);
    }
    int32_t* ev = nullptr;
    if (matched) {
        // ── 001c029e: FIRE A (phase-1 hit) ────────────────────────────────
        // 001c02a8/001c02a2/001c02ac: IDtoName(*0x6f044c, stationId)
        const int32_t ln = d::p_lineName ? *d::p_lineName : 0;
        const int32_t name = d::s_trStStationIDToName
                                 ? d::s_trStStationIDToName(ln, stationId)
                                 : 0;
        ev = d::s_trStGetMainStationEvent
                 ? d::s_trStGetMainStationEvent(name)
                 : nullptr;
    } else {
        // 001c0252: r6 = stationId + mainDir1 (target BASE, 1st read)
        int32_t target2 = stationId + mainDir1;
        // 001c0254: bl getTaikouList_num (2nd call — clobbers r1)
        const int32_t num2 =
            d::s_getTaikouListNum ? d::s_getTaikouListNum() : 0;
        // 001c0258: r1 = mainDir (2nd read, AFTER the bl)
        const int32_t mainDir2 = d::p_mainDir ? *d::p_mainDir : 0;
        // 001c025c..001c0260: it lt — target2 += (mainDir2 < 0)
        if (mainDir2 < 0) ++target2;
        // 001c0262: cbz num2 -> return
        if (num2 == 0) return;
        // 001c0264: r5 = TaikouJoinTrig (RE-READ) ; phase-2 scan
        matched = d::scanPhase(
            reinterpret_cast<int32_t*>(
                static_cast<uintptr_t>(d::p_taikouJoinTrig ?
                                            *d::p_taikouJoinTrig
                                            : 0)),
            num2, target2);
        if (matched) {
            // ── 001c0448: FIRE B (phase-2 hit) ────────────────────────────
            // 001c044c: r1 = stationId + mainDir2 (2nd read; NO +1)
            const int32_t ln = d::p_lineName ? *d::p_lineName : 0;
            const int32_t name = d::s_trStStationIDToName
                                     ? d::s_trStStationIDToName(
                                           ln, stationId + mainDir2)
                                     : 0;
            ev = d::s_trStGetMainStationEvent
                     ? d::s_trStGetMainStationEvent(name)
                     : nullptr;
        }
    }
    if (!ev) return;  // no fire (both phases missed)

    // 001c02b4..001c03d0: the five copy blocks + trailing pointers
    d::fireCopies(ev, matched);

    // 001c03d2/001c03dc: rp2 = *(int*)(ev[1]+0x20) (= *(rec+0x254))
    const int32_t rp2w =
        *reinterpret_cast<const int32_t*>(
            reinterpret_cast<const char*>(static_cast<uintptr_t>(ev[1])) +
            0x20);
    const char* rp2 =
        reinterpret_cast<const char*>(static_cast<uintptr_t>(rp2w));
    // 001c03e0/001c03e2: (route_id, dist) from rp2+8 / rp2+0xc
    const int32_t rtRid = rp2 ? *reinterpret_cast<const int32_t*>(rp2 + 8) : 0;
    const float rtDist =
        rp2 ? *reinterpret_cast<const float*>(rp2 + 0xc) : 0.0f;
    // 001c03e4/001c03e6: _NextRoutePos
    if (d::p_nextRoutePos) {
        d::p_nextRoutePos[0] = rtRid;
        *reinterpret_cast<float*>(&d::p_nextRoutePos[1]) = rtDist;
    }
    // 001c03e8/001c03ea: _StopRoutePos (dist FIRST, then route_id)
    if (d::p_stopRoutePos) {
        *reinterpret_cast<float*>(&d::p_stopRoutePos[1]) = rtDist;
        d::p_stopRoutePos[0] = rtRid;
    }
    // 001c03d4/001c03d8/001c03de/001c03ec: mainDir3 (3rd read); ln';
    // id = trStStationNameToID(ln', mainDir3 + stationId)
    const int32_t mainDir3 = d::p_mainDir ? *d::p_mainDir : 0;
    const int32_t ln2 = d::p_lineName ? *d::p_lineName : 0;
    const int32_t id = d::s_trStStationNameToID
                           ? d::s_trStStationNameToID(ln2,
                                                      mainDir3 + stationId)
                           : 0;
    // 001c03f0/001c03fe: sl = *0x6ec138
    const int32_t sl = d::p_stationList ? *d::p_stationList : 0;
    // 001c03f6/001c0400/001c0402: mainDir4 (4th read);
    // stop = getStationStop(mainDir4 + stationId)
    const int32_t mainDir4 = d::p_mainDir ? *d::p_mainDir : 0;
    const int32_t stop = d::s_getStationStop
                             ? d::s_getStationStop(mainDir4 + stationId)
                             : 0;
    // 001c0408/001c040c: tmax = setStationTrainMax(-1)
    const int32_t tmax =
        d::s_setStationTrainMax ? d::s_setStationTrainMax(-1) : 0;
    // 001c0418: rp = trStGetStationRoutePos(id, sl, stop, tmax)
    int32_t* rp = d::s_trStGetStationRoutePos
                      ? d::s_trStGetStationRoutePos(id, sl, stop, tmax)
                      : nullptr;
    // 001c041c: mainDir5 (5th read)
    const int32_t mainDir5 = d::p_mainDir ? *d::p_mainDir : 0;
    // 001c043c: _SerchDirStop
    if (d::p_serchDirStop) *d::p_serchDirStop = mainDir5;
    // 001c043e/001c0440: _RunRoutePos = {rp[0], rp[1] (f32 bits)}
    if (d::p_runRoutePos && rp) {
        d::p_runRoutePos[0] = rp[0];
        *reinterpret_cast<float*>(&d::p_runRoutePos[1]) =
            *reinterpret_cast<float*>(&rp[1]);
    }
    // 001c0442: _SerchDirNext
    if (d::p_serchDirNext) *d::p_serchDirNext = mainDir5;
}

}  // namespace dgf
