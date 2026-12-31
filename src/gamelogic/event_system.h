// ─────────────────────────────────────────────────────────────────────────────
// event_system.h — clean-room port of the original's normalized EVENT_TAG
// pipeline (BLOCK_B_GAMELOOP.md §commonMapFunc, BLOCK_G_PROGRESSION.md,
// BLOCK_J_RENDERING.md §controlRoofEvent).
//
// Ported functions (original anchors):
//   setEventTag         0x1c1f69   RAIL_TRIG -> EVENT_TAG normalization
//   trEvInitMainEventGrpTable 0x1c18e4  per-group list build (searchEvent)
//   searchEvent         0x1bb3ac   selector -> group membership/id
//   checkEventFunc_sub  0x1bb129   scan-side callback (front/back)
//   checkEventFunc      0x1bb3f5   per-group per-frame dispatch
//   trEvCheckEventI     0x1c1fb5   per-frame scan/advance pass
//   MakeStationEvent    0x20e565   per-station next-event anchors
//   controlRoofEvent    0x1bba94   tunnel entry/exit (weather + lights)
//   checkTriggerPassNonstop 0x1bb6a1  position-crossing gate
//   GetBgTrainTimeMode  0x1a5009   time-of-day slot (used by OffTrainLight)
// Event handlers (registry rows, tables @0x595690/.5be0/.5d80/.5eb0):
//   setSlopeEvent 0x1bb0d5, setSlowEvent 0x1be105, setHeisokuEvent
//   0x1bcd99, setJyounaiEvent 0x1bce41, setChuukeiEvent 0x1bcef1,
//   setHornEvent 0x1bb7e9, setSpeedLimitEvent 0x1bdea1, setAtcEvent
//   0x1bae71, setRailTapSE 0x1bbd89, setSideWindSE 0x1bbdd9,
//   setGroundSE (0x1bbd89 family), setBranchPoint 0x1bbced,
//   changeBg 0x1a51d1 (bg_renderer.h), setWideView 0x1bb085 /
//   TaikouOikosiFunc 0x1bed11 (native_ports.h).
//
// Registry data (verbatim dumps): the four type tables carry selector keys
// in each row's first word; row index == searchEvent dispatch id. Row keys:
//   Game   0x02..0x55 (id = sel-2; handlers at the 0x22..0x55 bands)
//   Sound  0x15(0), 0x82..0x97(1..22), 0xb4/0xb5(23/24)
//   Effect 0x15(0), 0xb4..0xc4(1..17)   (0xb4..0xb7 = roof band)
//   Taikou 0x15(0), 0xd2..0x135(1..100)
// ATS aspect table @0x425294: {25,-1,-1},{-1,65,45},{25,65,45},{25,65,45}
//   km/h per (dia x aspect); limSpeed = (idx+1)*5 km/h; the atcSpeed rows are
//   the 10-float table @0x4251c8 {0,15,25,45,55,65,75,90,0,0} (physics.h
//   kAtcSpeedTable) — the old (idx+1)*15 guess here was wrong for idx >= 2.
//
// Slice notes:
//   * build() runs at run start from the bound line map's EventTable
//     (1155 RAIL_TRIG records on Yamanote A). Cumulative positions use the
//     chain-meter space shared with buildStationChainPositions, relative to
//     the run start (setEventTag: RilGetRoutePosDistForword from
//     _StartRoute); events behind the departure point get negative pos.
//   * Dispatch ids are searchEvent row indexes; null rows fire nothing (the
//     station band 0x02..0x14 etc. is consumed outside this dispatcher).
//   * controlRoofEvent walks the Effect-group tunnel band 0xb4..0xb7 and is
//     the live writer of the weather OnFallRain/OffFallRain flags.
//   * SpeedLimitCtrl is 0 in the slice (the main driving branch).
// ─────────────────────────────────────────────────────────────────────────────
#pragma once

#include <cmath>
#include <cstdint>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "../assets/map_data.h"
#include "../assets/station_table.h"   // buildMainEventList / buildMainStationTable (the ATS signal records' station tags and sections)
#include "../assets/run_stations.h"    // diagramChainStationIds
#include "game_loop.h"
#include "../render/bg_renderer.h"   // changeBg / BgEventTag (pulls native_ports.h)
#include "../render/weather.h"       // OnFallRain / OffFallRain / wea::rainMeta
#include "teitsu_data.h"
#include "kanko_data.h"
#include "stage_data.h"              // diagramLineId (the global-id resolver)
#include "line_schedule_data.h"      // kLineSchedules (getFrontTrainPos: GetStartTime / GetArrivalTime of every schedule row)
#include "sigctl_data.h"             // kSigctlTables (the front train offsets of every diagram, getFrontTrainPos)

namespace dgf {
namespace evtsys {

using EventTag = EventTagEntry;
// EVENT_TAG +0x18 of the ORIGINAL is the event position in the absolute walk frame (setEventTag 0x1c1f68: RilGetRoutePosDistForword({_StartRoute, 0.0}, {route, dist}), float32), and the event
// scan compares it with _RunPos = _StopPos - DistStop (moveMap 0x1ee579, float32, same frame). The port's `pos` is the position relative to the run start (and, for a reverse run, the distance
// ahead), computed from the accumulated runDist: float32 rounding of the accumulation (ulp 0.001 m at 10 km) drifts it by centimetres over a leg, which moved a few events by one tick
// (Tokaido 44 leg 2: three of the eight branch-point events fired one tick late). The absolute position rides in the +0x1c word (the original's distance-to-section-end, kept in AtsSigMeta by the
// port, read by nothing else here) as float bits; DGF_EVENT_ABS (default on, =0 opts out).
inline float evTagPosAbs(const EventTag& e) { float f; std::memcpy(&f, &e.unknown1C, sizeof f); return f; }
inline void evTagSetPosAbs(EventTag& e, float f) { std::memcpy(&e.unknown1C, &f, sizeof f); }

// ── selector -> dispatch id (searchEvent tables, verbatim) ──────────────────
inline int selectorToId(int group, int sel) {
    switch (group) {
        case 0: return (sel >= 0x02 && sel <= 0x55) ? sel - 0x02 : -1;
        case 1:
            if (sel == 0x15) return 0;
            if (sel >= 0x82 && sel <= 0x97) return sel - 0x82 + 1;
            if (sel >= 0xb4 && sel <= 0xb5) return sel - 0xb4 + 23;
            return -1;
        case 2:
            if (sel == 0x15) return 0;
            if (sel >= 0xb4 && sel <= 0xc4) return sel - 0xb4 + 1;
            return -1;
        case 3:
            if (sel == 0x15) return 0;
            if (sel >= 0xd2 && sel <= 0x135) return sel - 0xd2 + 1;
            return -1;
        default: return -1;
    }
}

// ── The limit-end pairing pass (trEvInitMainEventTable 0x1c1adc, its tail) ──────────────────────────────────────────────────────────
// After the main list is built and sorted by position, the original walks it once in the run direction (head for _RunDir > 0, _EventListBottom backwards
// otherwise; Ghidra and Binary Ninja read side by side, BN 0x1c1ec4..0x1c1f18) and pairs every limit-end (type 0x4e) with the posted limit (0x35..0x4d)
// before it through the events' link id (+0x0c, the rail-trig record's aux trigger id, EventTagEntry::auxTriggerId):
//     pending = -2
//     for each entry e (while checkEventListUse(4, e)) with 0x35 <= e.type <= 0x4e:
//         if e.type != 0x4e: pending = e.link                                   (a posted limit remembers its id)
//         else:  if pending is -2 or -1:  if e.link == 0 -> e.type = 0x436 (= 0x4e + 0x3e8), next entry
//                else:                    if e.link == -1 -> e.type = 0x436, next entry
//                if pending == e.link: pending = -2                              (the end consumes its limit)
// A limit-end that finds no limit to end becomes type 0x436: no searchEvent table (0x1bb3ac, the group tables of trEvInitMainEventGrpTable 0x1c18e4) knows it, so it
// is in no group list: the navi strip draws no bow-tie for it (_put_eventtrigger dispatches on 0x4e only) and setSpeedLimitEvent never fires for it.
// `order` = the entries in run order (the caller sorts by position and reverses for a descending walk). Returns the number of entries retyped.
inline int pairLimitEnds(std::vector<EventTag*>& order, bool dump = false) {
    int pending = -2;   // 0x1c1ec4: iVar17 = -2 (Ghidra), r6 = 0xfffffffe (BN)
    int retyped = 0;
    for (EventTag* e : order) {
        if (dump) {   // DGF_EVENT_DUMP: every limit event in run order with the pairing state before it
            std::fprintf(stderr, "[evpair] type=%#x pos=%.2f link=%d pending=%d\n", e->type, e->pos, e->auxTriggerId, pending);
        }
        const unsigned rel = static_cast<unsigned>(static_cast<uint16_t>(e->type)) - 0x35u;   // Ghidra (ushort)type - 0x35 < 0x1a
        if (rel >= 0x1au) continue;
        if (e->type != 0x4e) {
            pending = e->auxTriggerId;                                    // Ghidra: iVar17 = pEVar14->aux_trigger_id
            continue;
        }
        const int link = e->auxTriggerId;
        if (pending == -2 || pending == -1) {
            if (link == 0) { e->type = 0x436; ++retyped; continue; }     // Ghidra LAB_001c1f18: type = 0x436
        } else if (link == -1) {
            e->type = 0x436;
            ++retyped;
            continue;
        }
        if (pending == link) pending = -2;
    }
    return retyped;
}
// DGF_EVENT_PAIR=0 opts the pairing pass out (the unpaired list the port had before).
inline bool evPairKnob() {
    static const bool on = [] {
        const char* v = std::getenv("DGF_EVENT_PAIR");
        return !(v != nullptr && v[0] == '0');
    }();
    return on;
}

// ── Handlers (original names; single definitions) ───────────────────────────
inline int setSlopeEvent(EventTag*);
inline int setSlowEvent(EventTag*);
inline int setHeisokuEvent(EventTag*);
inline int setJyounaiEvent(EventTag*);
inline bool atsRecordHandler(GameState* gs, bool jyounai);   // the atsSig record form of the two handlers (defined with the ATS records below)
inline bool atcBufActive();                                   // the atcSigBuf of controlAtc is live (index world, defined with primeAtcAtStart)
inline int atcBufRank(int evIdx, int idx);                    // setAtcEvent / controlAtc: min(sign index, the buffer value of the event)
inline void atcAfterPass(GameState* gs, int evIdx);           // setAtcEvent (frontChk == 0): b_Frm = 0x1e and atcEventTop steps to the next ATC sign
inline int setChuukeiEvent(EventTag*);
inline void setHornEvent(EventTag*);
inline int setSpeedLimitEvent(EventTag*);
inline bool evGuideKnob();                // DGF_EVENT_FRAME=orig + DGF_EVENT_PRIME=1: the guide-badge wiring (defined below)
inline bool& evPrimeActive();             // true while primeAtcAtStart/primeSpeedAtStart run (the original's frontChk == 1)
inline int setAtcEvent(EventTag*);
inline int setRailTapSE(EventTag*);
inline int setSideWindSE(EventTag*);
inline int setGroundSE(EventTag*);
inline int setBranchPoint(EventTag*);
inline int changeBgEvent(EventTag*);
inline int setWideViewAdapter(EventTag*);
inline int taikouOikosiAdapter(EventTag*);
inline int setHornEventAdapter(EventTag*);

// The shipped signal-kind triples ARE the aspect grades: the heisoku
// band 0x24..0x26 and the jyounai band 0x27..0x29 each carry aspect 1..3
// (65/45/25 km/h) — census: Tokaido 49/90/3 + 30/86/18, Chuo 77/35/15 +
// 35/67/69, Osaka 20/5/1 + 15/10/0; the ATC-only Yamanote ships zero of
// both bands. The kind maps onto the doc's `atsTmp` restriction grade.
inline int atsAspectForKind(int kind) {
    if (kind >= 0x24 && kind <= 0x29) return (kind - 0x24) % 3 + 1;
    return 0;
}

// ATS aspect limit: DAT_00425294 {dia x aspect} km/h; aspect = atsTopAspect.
inline float atsAspectLimit(GameState* gs) {
    // DAT_00425294 read straight from the ELF: the restriction table is
    // row = dia, col = aspect grade 1..3, values (65, 45, 25) km/h for
    // the ATS lines; dia 0 (the ATC-only Yamanote) ships -1 (no ATS).
    // The earlier rows here were a rotation of the binary's row -- they
    // made the Osaka departure zone 65 and pinned the whole first leg at
    // 25, which is backwards (aspect 1 = 65, aspect 2 = 45, aspect 3 =
    // 25 per the shipped kind-triple comment and the ELF bytes at
    // 0x4252a4). The 05:20:00 Fukushima arrival only closes at 45/65.
    static const float kAtsAspect[4][3] = {
        {-1.0f, -1.0f, -1.0f}, {65.0f, 45.0f, 25.0f},
        {65.0f, 45.0f, 25.0f}, {65.0f, 45.0f, 25.0f},
    };
    if (!gs) return -1.0f;
    // Dia = the LINE band, not diagramIndex & 3: diagramIndex is the
    // GLOBAL catalog id, so masking it made Chuo-1 read the Yamanote row:
    // limAts=-1, and controlAtsStep's `kmh >= lim + 1` re-armed on every
    // frame (-1+1=0) -- no ack could ever stick.  The line-banded rows are
    // the shipped (65,45,25) per ATS line.
    //
    // The band comes from the ELF-extracted kDiagramLineId (stage_data.h),
    // NOT from a range test: the authored id space is sparse (Chuo 11..29,
    // Osaka 30..42, Tokaido 43..60) and the conductor block 61..64 holds
    // one diagram of each line at four consecutive ids.  The former
    // 11/26/39 ladder was the dense space and mis-banded every Osaka and
    // Tokaido diagram.
    const int line = diagramLineId(gs->diagramIndex);
    const int dia = (line >= 0 && line < 4) ? line : 0;
    const int aspect = gs->atsTopAspect;
    if (aspect < 1 || aspect > 3) return -1.0f;
    return kAtsAspect[dia][aspect - 1];
}

// Event registry tables. Row index = dispatch id; a shorter initializer
// zero-fills the tail (ids with no handler fire nothing).
inline int (*const kGameHandler[0x55])(EventTag*) = {
    // 0x02..0x17: station band / unhandled
    nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
    nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
    nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
    // 0x18..0x1a setSlopeEvent (gradient guide; saka_flg track-condition
    // band, BLOCK_B samp_event2 — the shipped rail-trig records carry real
    // slope events per line: Yamanote 29, Tokaido/Chuo/Osaka denser)
    setSlopeEvent, setSlopeEvent, setSlopeEvent,
    // 0x1b..0x21 station band / unhandled
    nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
    // 0x22/0x23 setSlowEvent
    setSlowEvent, setSlowEvent,
    // 0x24..0x26 setHeisokuEvent
    setHeisokuEvent, setHeisokuEvent, setHeisokuEvent,
    // 0x27..0x29 setJyounaiEvent
    setJyounaiEvent, setJyounaiEvent, setJyounaiEvent,
    // 0x2a..0x2c setHeisokuEvent
    setHeisokuEvent, setHeisokuEvent, setHeisokuEvent,
    // 0x2d setChuukeiEvent
    setChuukeiEvent,
    // 0x2e/0x2f unhandled
    nullptr, nullptr,
    // 0x30..0x34 setHornEvent
    setHornEventAdapter, setHornEventAdapter, setHornEventAdapter,
    setHornEventAdapter, setHornEventAdapter,
    // 0x35..0x4e setSpeedLimitEvent (26)
    setSpeedLimitEvent, setSpeedLimitEvent, setSpeedLimitEvent,
    setSpeedLimitEvent, setSpeedLimitEvent, setSpeedLimitEvent,
    setSpeedLimitEvent, setSpeedLimitEvent, setSpeedLimitEvent,
    setSpeedLimitEvent, setSpeedLimitEvent, setSpeedLimitEvent,
    setSpeedLimitEvent, setSpeedLimitEvent, setSpeedLimitEvent,
    setSpeedLimitEvent, setSpeedLimitEvent, setSpeedLimitEvent,
    setSpeedLimitEvent, setSpeedLimitEvent, setSpeedLimitEvent,
    setSpeedLimitEvent, setSpeedLimitEvent, setSpeedLimitEvent,
    setSpeedLimitEvent, setSpeedLimitEvent,
    // 0x4f..0x55 setAtcEvent (7)
    setAtcEvent, setAtcEvent, setAtcEvent, setAtcEvent,
    setAtcEvent, setAtcEvent, setAtcEvent,
};
inline int (*const kSoundHandler[0x1a])(EventTag*) = {
    nullptr,                        // 0x15
    setBranchPoint,                 // 0x82
    nullptr, nullptr,               // 0x83/0x84
    setRailTapSE, setRailTapSE, setRailTapSE, setRailTapSE, setRailTapSE,
    setRailTapSE,                   // 0x85..0x8a
    setSideWindSE, setSideWindSE, setSideWindSE, setSideWindSE,
    setSideWindSE, setSideWindSE, setSideWindSE, setSideWindSE,  // 0x8b..0x92
    setGroundSE, setGroundSE, setGroundSE, setGroundSE, setGroundSE,  // 0x93..0x97
    setSideWindSE, setSideWindSE,   // 0xb4/0xb5
};
inline int (*const kEffectHandler[0x13])(EventTag*) = {
    nullptr,                            // 0x15
    nullptr, nullptr, nullptr, nullptr, // 0xb4..0xb7 (roof band)
    setWideViewAdapter, setWideViewAdapter,   // 0xb8/0xb9
    nullptr, nullptr, nullptr, nullptr, nullptr,  // 0xba..0xbe
    changeBgEvent, changeBgEvent, changeBgEvent,  // 0xbf..0xc1
    nullptr, nullptr, nullptr,          // 0xc2..0xc4
};
inline int (*const kTaikouHandler[0x66])(EventTag*) = {
    nullptr, taikouOikosiAdapter,       // 0x15, 0xd2
};
inline int (*const* kHandlers[4])(EventTag*) = {
    kGameHandler, kSoundHandler, kEffectHandler, kTaikouHandler,
};
inline const int kHandlerCount[4] = {0x55, 0x1a, 0x13, 0x66};

// ── Helpers reading the session ─────────────────────────────────────────────
inline EventState& state() { return nativeGameSession()->evt; }

// checkEventListUse 0x1bb681 — +0x04 == -1 sentinel, bounds-guarded.
inline bool checkEventListUse(int g, int idx) {
    GameState* gs = nativeGameSession();
    if (!gs || g < 0 || g > 3) return false;
    const EventState& st = gs->evt;
    if (idx < 0 || idx >= st.groupCount[g]) return false;
    return st.groups[g][idx].sectionIndexOrUse != -1;
}
inline int nowSection() {
    GameState* gs = nativeGameSession();
    return gs ? gs->nowSection : 0;
}
inline float runPos() {
    GameState* gs = nativeGameSession();
    return gs ? gs->runPos : 0.0f;
}
inline float runDirFloat() {
    GameState* gs = nativeGameSession();
    return (gs && gs->train.runDir < 0.0f) ? -1.0f : 1.0f;
}
// The list-order walk direction: the reversed event frame's lists are ascending distance-ahead (EventState::posReversed), so their walk ascends the index.
inline int evWalkDir(const EventState& st) { return st.posReversed ? 1 : ((runDirFloat() < 0.0f) ? -1 : 1); }

// ── Handlers (original bodies versus GameState mirrors) ────────────────────
// setSlopeEvent 0x1bb0d5 — slope guide slots (0x18 = 0x46, 0x1a = 0x47,
// 0x19 = 0x48); slice: guide-slot mirror (grades come from route data).
inline int setSlopeEvent(EventTag* p) {
    GameState* gs = nativeGameSession();
    if (!p || !gs) return 0;
    gs->slopeGuide = (p->type == 0x18) ? 0 : (p->type == 0x1a) ? 2 : 1;
    // 0x1bb0d4 setSlopeEvent (BN pseudo-C + Ghidra): type 0x19 -> inGuide(0, 0x48); 0x1a -> inGuide(0, 0x47); 0x18 -> inGuide(0, 0x46);
    // each followed by flushoffGuide(0); any other type only flushoffGuide(0). No frontChk gate and no priming caller (the only
    // references are the dispatch table), so it is live fire; inGuide ignores a slot that is not active (state 1..4).
    if (evGuideKnob()) {
        const int t = p->type;
        if (t == 0x19) inGuide(0, 0x48);       // 0x1bb0d4: r3 == 0x19 -> inGuide(0, 0x48)
        else if (t == 0x1a) inGuide(0, 0x47);  // 0x1bb0d4: r3 == 0x1a -> inGuide(0, 0x47)
        else if (t == 0x18) inGuide(0, 0x46);  // 0x1bb0d4: r3 == 0x18 -> inGuide(0, 0x46)
        flushoffGuide(0);
    }
    return 0;
}

struct EvPendSpd { int mode; int idx; };   // mode 0 none, 1 inGuide(1, idx)+flushoffGuide(1), 2 outGuide(1)
inline EvPendSpd& evPrimePendingSpd() { static EvPendSpd v{0, 0}; return v; }
// setSpeedLimitEvent 0x1bdea1 — posted limit: 0x35..0x4d -> limSpeed index
// (km/h = (idx+1)*5); 0x4e cancels. SpeedLimitCtrl == 0 in the slice.
inline int& evSpdAnnCursor();      // spdEventTop (below)
inline void evSpdSkipToClass(int dir, int& cur);
// limSpeed 0x425380 (physics.h kLimSpeedTable): 5, 10 .. 125 km/h (index 0..24), 25 (index 25: the slow-zone limit of setSlowEvent), 0 (index 26 = 0x1a: no posted limit).
inline float evLimSpeed(int idx) { return (idx >= 0 && idx < 27) ? kLimSpeedTable[idx] : 0.0f; }
// setSpeedLimit 0x1bdab8 (Ghidra and Binary Ninja): the posted limit limSpeed[idx] becomes the source lim[0] (comLim = the minimum positive source), the
// announced next limit lim_n[0] is cleared (comLimNext = the minimum positive of lim_n[1], lim_n[2]), speedLimit = idx, b_Frm = 0; the over-speed counter is
// reset when SpeedLimitCtrl == 0 (live fire, not the priming). TrainState::comLim keeps the posted limit for the game loop's over-speed judge.
inline void evSetSpeedLimit(GameState* gs, int idx) {
    if (!evPrimeActive()) initJudgeOverSpeed();
    const float v = evLimSpeed(idx);
    setCommonSpeedLim(0, v);
    gs->train.comLim = v;
    setCommonSpeedLimNext(0, 0.0f);
    gs->speedLimit = idx;
    gs->bFrm = 0;
}
// The spdEventTop step of setSpeedLimitEvent (0x4e) and setSlowEvent (0x23): on to the next limit-class event.
inline void evSpdStepCursor(GameState* gs) {
    int& cur = evSpdAnnCursor();
    if (cur < 0) return;
    const int dir = evWalkDir(gs->evt);
    cur += dir;
    evSpdSkipToClass(dir, cur);
}
// setSpeedLimitEvent 0x1bdea0 (Ghidra and Binary Ninja agree). frontChk (the priming) == 1: nothing when lim_n[0] != 0; the limit is applied
// (setSpeedLimit), b_Frm = 0x78 and the guide call is deferred until slot 1 is active. Live: setSpeedLimit, inGuide(1, sel - 0x35) + flushoffGuide(1),
// b_Frm = 0x1e, the spoken limit and the bonus 0x25. Selector 0x4e removes the posted limit (setSpeedLimit(0x1a)): priming outGuide(1); live
// inGuide(1, 0x19) + flushoffGuide(1), the cancel announce, spdEventTop steps on, b_Frm = 0x1e.
inline int setSpeedLimitEvent(EventTag* p) {
    GameState* gs = nativeGameSession();
    if (!p || !gs) return 0;
    const int sel = p->type;
    if (evPrimeActive() && gs->limNext[0] != 0.0f) return 0;
    if (sel != 0x4e) {
        const int idx = sel - 0x35;
        const float next = evLimSpeed(idx);
        evSetSpeedLimit(gs, idx);
        gs->bFrm = evPrimeActive() ? 0x78 : 0x1e;
        // 0x1bdea0 setSpeedLimitEvent (BN/Ghidra): setSpeedLimit(sel-0x35); inGuide(1, sel-0x35); flushoffGuide(1); the
        // sound/bonus only when frontChk == 0. The priming (frontChk == 1) defers the guide call until slot 1 is active.
        if (evGuideKnob()) {
            if (evPrimeActive()) evPrimePendingSpd() = {1, idx};
            else { inGuide(1, idx); flushoffGuide(1); }
        }
        if (!evPrimeActive()) PlayKanko_SpeedLimit(sel);   // 0x1bdef2: the spoken limit (frontChk == 0 only), before the bonus
        // Bonus 0x25 (25 pts, its popup plays SePlay(0x53)): setSpeedLimitEvent 0x1bdea0 (Ghidra and Binary Ninja agree) awards it on EVERY posted
        // limit (frontChk == 0, SpeedLimitCtrl == 0) outside conductor mode (getGameMode() != 2) while getSpeed() - limSpeed[speedLimit] < 1.0 km/h;
        // the port's earlier "stricter than the previous limit" test missed the rest (the original's recording pays it at the first 65 km/h sign).
        if (!evPrimeActive() && gs->gameMode != GameMode::Conductor && gs->train.speedKmh() - next < 1.0f) {
            const int profile = judgeProfile(gs->diaStatus20);   // the Enjoy flag picks the ScoreTbl row (judge_tbl.h)
            setBonusScore(gs->score, 0x25, profile);
        }
        return 0;
    }
    evSetSpeedLimit(gs, 0x1a);
    if (evPrimeActive()) {
        if (evGuideKnob()) evPrimePendingSpd() = {2, 0};   // 0x1bdea0 sel 0x4e with frontChk: outGuide(1)
        return 0;
    }
    if (evGuideKnob()) { inGuide(1, 0x19); flushoffGuide(1); }   // 0x1bdea0 sel 0x4e, live: inGuide(1, 0x19); flushoffGuide(1)
    PlayKanko_SpeedLimit(sel);                             // 0x1bdf78: the limit cancel (selector 0x4e) is announced too
    evSpdStepCursor(gs);
    gs->bFrm = 0x1e;
    return 0;
}

inline int setAtcEvent(EventTag* p) {
    GameState* gs = nativeGameSession();
    if (!p || !gs) return 0;
    int idx = p->type - 0x4e;
    if (!evPrimeActive() && atcBufActive()) {
        // setAtcEvent 0x1bae70 (frontChk == 0): the sign index is clamped by the buffer value of the event (the rank behind a front train, 7 = free), then
        // b_Frm = 0x1e and atcEventTop steps on to the next ATC sign
        const int evIdx = static_cast<int>(p - gs->evt.groups[0].data());
        idx = atcBufRank(evIdx, idx);
        atcAfterPass(gs, evIdx);
    }
    if (std::getenv("DGF_LIFE_DBG"))
        std::fprintf(stderr, "[atc] setAtcEvent idx=%d pos=%.2f runPos=%.2f prevSign=%d primeActive=%d\n", idx, p->pos, runPos(),
                     gs->atcSign, evPrimeActive() ? 1 : 0);
    const int oldSign = gs->atcSign;
    gs->atcSign = idx;
    // setAtcEvent 0x1bae70 ends in setAtcLimit 0x1ba940: a sign that CHANGES the ATC limit (frontChk == 0, live fire) plays the limit-change tone
    // MytrainPlayVol(0x19, 0x3fff) (0x1ba9e2) and the spoken limit PlayKanko_Atc(kanko_no[atcSign]) (0x1ba9f0); the priming does it through setAtcLimit.
    if (!evPrimeActive() && oldSign != idx) {
        (void)MytrainPlayVol(0x19, 0x3fff);
        PlayKanko_Atc(getAtcLimitKanko());
        // Bonus 0x24 (25 pts, its popup plays SePlay(0x53)): setAtcLimit 0x1ba940 (Ghidra and Binary Ninja agree) awards it on EVERY change of the
        // sign (frontChk == 0) outside conductor mode (getGameMode() != 2) while getSpeed() - atcSpeed[atcSign] < 1.0 (km/h): the train is
        // within a km/h of the new limit or under it; the port's earlier "stricter limit and speed <= limit" test missed the rest.
        if (gs->gameMode != GameMode::Conductor && idx >= 0 && idx <= 7 && gs->train.speedKmh() - kAtcSpeedTable[idx] < 1.0f) {
            const int profile = judgeProfile(gs->diaStatus20);
            setBonusScore(gs->score, 0x24, profile);
        }
    }
    if (idx >= 0 && idx <= 7) {   // idx 0 only through the buffer rank behind a front train (a sign event itself carries 1..7)
        gs->speedLimits.limAtc = kAtcSpeedTable[idx];  // atcSpeed[idx] row (@0x4251c8)
        // setAtcEvent 0x1bae70 ends in setAtcLimit 0x1ba940: 001ba96c setCommonSpeedLim(1, atcSpeed[idx])
        // and 001ba976 setCommonSpeedLimNext(1, 0.0) — the common limit the cab reads follows every
        // applied sign, live or primed (the priming's comAtc seed replicates the same calls).
        setCommonSpeedLim(1, kAtcSpeedTable[idx]);
        setCommonSpeedLimNext(1, 0.0f);
    }
    // (setAtcEvent 0x1bae70 sets the ATC group's own b_Frm (0x6d26a0 = atcGrp + 0x20c) to 0x1e when frontChk == 0; that is not the posted-limit b_Frm of
    // controlSpeedLimit (0x6d2e44 = GameState::bFrm), which the former `gs->bFrm = 0x1e` here wrote. The ATC mirror is left to the native controlAtc port.)
    // 0x1ba940 setAtcLimit (live fire, frontChk == 0): inGuide(2, gtype[atcSign]); flushoffGuide(2). The priming does it
    // through evPrimeFlush.
    if (evGuideKnob() && !evPrimeActive() && idx >= 0 && idx <= 7) { inGuide(2, kAtcGuideType[idx]); flushoffGuide(2); }
    return 0;
}

// setHornEvent 0x1bb7e9 — horn quiz trigger (SetEntryLecture(0x37); the
// lecture layer is a later phase — record the arm). The prompt KIND is the
// event selector (binary controlHorn 0x1bb80d, decoded 2026-08-09):
// selector 0x30 -> prompt mode 1 -> setBonusScore(0x21) — the VISIBLE/
// guide horn (rail worker in sight; bonus table row 0x21 = 25/10);
// selectors 0x31..0x34 -> mode 2 -> judgeHideHorn -> 0x20 (100/25) after
// the hide-window distance check. Shipped maps contain ONLY selector 0x34,
// so the 0x30 visible path is unreachable on real data (census-locked).
inline void setHornEvent(EventTag* p) {
    GameState* gs = nativeGameSession();
    if (gs) {
        const int profile = judgeProfile(gs->diaStatus20);
        const int sel = p ? p->type : 0;
        if (sel == 0x30) {
            // Visible-horn prompt: fires the 0x21 bonus at once on the
            // next blast (no hide window — the worker is in sight).
            gs->evt.hornPromptArmed = 1;
            gs->evt.hornPromptVisible = 1;
            gs->hornEventArm = 1;
            gs->evtHornLatched = 0;
        } else {
            // Hidden-window prompt (0x31..0x34): stays live for the judge
            // distance (getHideHornJudgeDist by tier); a blast inside the
            // window pays judgeHideHorn (0x20: 100 prof 0 / 25 prof 1)
            // once.
            gs->hornEventArm = 1;
            gs->evtHornLatched = 0;
            gs->evt.hornPromptArmed = 1;
            gs->evt.hornPromptVisible = 0;
            gs->evt.hornPromptEnd =
                p ? p->pos + getHideHornJudgeDist(profile, gs->diaDiffTier)
                  : 0.0f;
        }
    }
}
inline int setHornEventAdapter(EventTag* p) { setHornEvent(p); return 0; }

// setHeisokuEvent 0x1bcd99 / setJyounaiEvent 0x1bce41 — ATS section signals:
inline int setHeisokuEvent(EventTag* p) {
    GameState* gs = nativeGameSession();
    if (!p || !gs) return 0;
    if (atsRecordHandler(gs, false)) return 0;   // the original's handler: the aspect of the atsSig record atsTop stands on
    gs->sigChk = 0;
    gs->atsCTm = 0;
    gs->atsFrm = 0;      // fresh restriction = fresh 300-frame ack window
    // the signal's current aspect comes from the event kind (measured):
    // 0x24/0x27 -> restriction grade 1 (65 km/h), 0x25/0x28 -> 2 (45),
    // 0x26/0x29 -> 3 (25); atsTmp = 4 is the stop signal, 6 the clear.
    const int aspect = atsAspectForKind(p->type);
    if (aspect > 0) gs->atsTopAspect = aspect;
    gs->atsTmp = gs->atsTopAspect;
    gs->atsChk = 1;
    const float limit = atsAspectLimit(gs);
    gs->speedLimits.limAts = limit;
    setCommonSpeedLim(2, limit);
    // Block-signal announce (the original's PlayKanko_HeisokuSignal),
    // the same 0x42a818 aspect-tone family the jyounai uses; the
    // original's second slot (2009+state) is a corpus-gap family.
    gs->kankoSingleTone = dgf::kankoSignalToneForAspect(gs->atsTopAspect);
    return 0;
}
inline int setJyounaiEvent(EventTag* p) {
    GameState* gs = nativeGameSession();
    if (!p || !gs) return 0;
    if (atsRecordHandler(gs, true)) return 0;
    gs->sigChk = 0;
    gs->atsCTm = 0;
    gs->atsFrm = 0;      // fresh restriction = fresh 300-frame ack window
    if (gs->atsTopAspect != 6) {
        const int aspect = atsAspectForKind(p->type);
        if (aspect > 0) gs->atsTopAspect = aspect;
        gs->atsTmp = gs->atsTopAspect;
        gs->atsChk = 1;
        const float limit = atsAspectLimit(gs);
        gs->speedLimits.limAts = limit;
        setCommonSpeedLim(2, limit);
    }
    // In-station signal announce (the original's PlayKanko_JonaiSignal
    // aspect tones): the clear aspect (6) -> Voice 2088; the
    // restriction aspects 1..3 -> the 2031/2030/2032 corpus gaps (the
    // single-tone slot no-ops the missing files). Played on the
    // signal-change events only.
    gs->kankoSingleTone = dgf::kankoSignalToneForAspect(gs->atsTopAspect);
    return 0;
}

// setChuukeiEvent 0x1bcef1 — repeater clear (dead in the original build).
inline int setChuukeiEvent(EventTag* p) {
    GameState* gs = nativeGameSession();
    if (gs) gs->sigChk = 0;
    (void)p;
    return 0;
}

// Sound-group handlers (registry rows 0x82..0x97 and 0xb4 / 0xb5): they write gamese_lowerneeds (sound/gamese_needs.h), the facts the
// running-noise control (sound/run_se.h controlGameSe) reads. frontChk == 1 is the priming of setFrontSectionSE (evPrimeActive()).
// The tunnel flag: the original's setSideWindSE 0x1bbdd8 (the registry rows of the selectors 0xb4 / 0xb5; Ghidra and Binary Ninja read the same code) calls setTunnelFlg(1) with the side-wind
// levels 5 / 4, and setFrontSectionSE 0x1bbe60 does the same for the nearest tunnel event BEHIND a leg start. controlRoofEvent 0x1bba94 only CLEARS the flag (0xb7); it never sets it
// (its entry branch is OffFallRain + OnTrainLight). The port left the flag to the roof event on the assumption that it set it too; it never did, so on the Chuo map, the only one that carries
// 0xb5 events (8), the tunnel resistance (TunnelRegist) and the brake weather terms were missing inside every dark tunnel: the natural-drive replay of the Chuo 23 hold (the 420 m tunnel at
// 6 569 .. 6 989 m) drifted 128 m from the original's position by the end of the leg (speed 61.7754 against 61.7254 km/h at the tunnel entry, growing). DGF_TUNNEL_FLAG=0 restores the old behaviour.
inline bool tunnelFlagFromSideWindOn() {
    static const bool on = [] { const char* e = std::getenv("DGF_TUNNEL_FLAG"); return !(e != nullptr && e[0] == '0' && e[1] == '\0'); }();
    return on;
}
//
// 0x1bbd14 setRailTapSE: the rail-tap category (selectors 0x85..0x8a -> 3, 4, 5, 0, 1, 2); the priming also stamps the reference position.
inline int setRailTapSE(EventTag* p) {
    GameseNeeds& N = gameseNeeds();
    int v;
    switch (p->type) {
        case 0x85: v = 3; break;
        case 0x86: v = 4; break;
        case 0x87: v = 5; break;
        case 0x88: v = 0; break;
        case 0x89: v = 1; break;
        case 0x8a: v = 2; break;
        default: N.i(ln::kTapCat) = 1; return 1;
    }
    N.i(ln::kTapCat) = v;
    if (evPrimeActive()) N.setF(ln::kRefPos, runPos());
    return 0;
}
// 0x1bbdd8 setSideWindSE: the right (0x8b..0x8e -> 3..0) and left (0x8f..0x92 -> 3..0) side-wind levels; 0xb5 / 0xb4 (tunnel) -> 4 / 5 on both.
inline int setSideWindSE(EventTag* p) {
    GameseNeeds& N = gameseNeeds();
    switch (p->type) {
        case 0x8b: N.i(ln::kSideWindR) = 3; break;
        case 0x8c: N.i(ln::kSideWindR) = 2; break;
        case 0x8d: N.i(ln::kSideWindR) = 1; break;
        case 0x8e: N.i(ln::kSideWindR) = 0; break;
        case 0x8f: N.i(ln::kSideWindL) = 3; break;
        case 0x90: N.i(ln::kSideWindL) = 2; break;
        case 0x91: N.i(ln::kSideWindL) = 1; break;
        case 0x92: N.i(ln::kSideWindL) = 0; break;
        case 0xb5: N.i(ln::kSideWindR) = 4; N.i(ln::kSideWindL) = 4; if (tunnelFlagFromSideWindOn()) setTunnelFlg(1); if (std::getenv("DGF_EVENT_DUMP")) std::fprintf(stderr, "[tunnel] 0xb5 tagPos=%.2f runPos=%.2f flag=%d\n", static_cast<double>(p->pos), static_cast<double>(runPos()), nativeGameSession() ? nativeGameSession()->inTunnel : -1); break;   // 0x1bbdd8: setTunnelFlg(1)
        case 0xb4: N.i(ln::kSideWindR) = 5; N.i(ln::kSideWindL) = 5; if (tunnelFlagFromSideWindOn()) setTunnelFlg(1); break;
        default: break;
    }
    return 0;
}
// 0x1bbd88 setGroundSE: the rail (ground) type (selectors 0x93..0x97 -> 4, 0, 1, 2, 3).
inline int setGroundSE(EventTag* p) {
    GameseNeeds& N = gameseNeeds();
    switch (p->type) {
        case 0x93: N.i(ln::kRailType) = 4; return 0;
        case 0x94: N.i(ln::kRailType) = 0; return 0;
        case 0x95: N.i(ln::kRailType) = 1; return 0;
        case 0x96: N.i(ln::kRailType) = 2; return 0;
        case 0x97: N.i(ln::kRailType) = 3; return 0;
        default: N.i(ln::kRailType) = 0; return 1;
    }
}
// 0x1bbcec setBranchPoint (selector 0x82): the branch-point flag, DistStop and RunPos at the points.
inline int setBranchPoint(EventTag* p) {
    GameseNeeds& N = gameseNeeds();
    {
        static const bool trace = std::getenv("DGF_BRANCH_TRACE") != nullptr;   // diagnostic, default off: who sets the branch-point flag (gamese_lowerneeds+0x1c), and when
        if (trace) {
            GameState* gs = nativeGameSession();
            std::fprintf(stderr, "[branch] set tagPos=%.3f runPos=%.3f distStop=%.3f prime=%d flagWas=%d cursor=%d,%d,%d,%d back=%d,%d,%d,%d\n",
                         p ? static_cast<double>(p->pos) : -1.0, static_cast<double>(runPos()), static_cast<double>(getDistStop()), evPrimeActive() ? 1 : 0,
                         N.i(ln::kBranch), gs ? gs->evt.cursor[0] : -1, gs ? gs->evt.cursor[1] : -1, gs ? gs->evt.cursor[2] : -1, gs ? gs->evt.cursor[3] : -1,
                         gs ? gs->evt.backCursor[0] : -1, gs ? gs->evt.backCursor[1] : -1, gs ? gs->evt.backCursor[2] : -1, gs ? gs->evt.backCursor[3] : -1);
        }
    }
    N.i(ln::kBranch) = 1;
    N.setF(ln::kBranchStop, getDistStop());
    N.setF(ln::kRefPos, runPos());
    return 0;
}

// changeBgEvent — Effect 0xbf..0xc1 into bg_renderer's changeBg.
inline int changeBgEvent(EventTag* p) {
    if (!p) return 0;
    BgEventTag bg;
    bg.type = static_cast<uint32_t>(p->type);
    return changeBg(&bg);
}

// Registry adapters: setWideView/TaikouOikosiFunc take void* (native_ports).
inline int setWideViewAdapter(EventTag* p)  { return setWideViewSel(p ? p->type : 0); }
inline int taikouOikosiAdapter(EventTag* p) { return TaikouOikosiFunc(p); }

// setSlowEvent 0x1be105 (Ghidra): selector 0x22 starts the slow zone: setSpeedLimit(0x19), the posted limit limSpeed[0x19] = 25 km/h (the former 130 was a
// guess), b_Frm = 0x1e live (the priming returns after setSpeedLimit). Selector 0x23 ends it: the posted source lim[0] and the announced next limit lim_n[0]
// are cleared (comLim / comLimNext = the minimum positive of the ATC and ATS sources), speedLimit = 0x1a, b_Frm = 0, over-speed counter reset live; live
// the spdEventTop cursor steps on and b_Frm = 0x1e.
inline int setSlowEvent(EventTag* p) {
    GameState* gs = nativeGameSession();
    if (!p || !gs) return 0;
    if (p->type == 0x22) {
        evSetSpeedLimit(gs, 0x19);
        if (!evPrimeActive()) gs->bFrm = 0x1e;
        return 0;
    }
    if (!evPrimeActive()) initJudgeOverSpeed();
    setCommonSpeedLim(0, 0.0f);
    gs->train.comLim = 0.0f;
    setCommonSpeedLimNext(0, 0.0f);
    gs->speedLimit = 0x1a;
    gs->bFrm = 0;
    if (evPrimeActive()) return 0;
    evSpdStepCursor(gs);
    gs->bFrm = 0x1e;
    return 0;
}

// ── Build (setEventTag + trEvInitMainEventGrpTable) ────────────────────────
// The chain index is finalized once per map load in the original (main's
// routeLineMap.buildChainMeterIndex()); a caller that parsed a map without
// that finalize pass (the event pipeline runs straight off the parsed
// EventTable) still resolves every route here, so finalize lazily on first
// use. Identical walk, identical meters — just deferred.
inline float chainMetersAt(MapData& lineMap, int routeId, float dist) {
    // (2026-10-02) Use the map's built chain index — the hardcoded route-2
    // walk here used the Yamanote A origin for EVERY line; the B map's main
    // chain starts at route 34, so the walk resolved -1 for every event on
    // the B chain and the normalization dropped all 201 taikou rows
    // (selectors 0x105/0x107) — the passing trains never fired.
    if (lineMap.routeChainMeter.empty()) lineMap.buildChainMeterIndex();
    if (routeId < 0 ||
        static_cast<size_t>(routeId) >= lineMap.routeChainMeter.size())
        return -1.0f;
    // Main-chain membership. The native normalizes a RAIL_TRIG through
    // RilGetRoutePosDistForword, which walks the FORWARD chain from the
    // start route; the branch/parallel tracks the map finalize's feeder
    // pass assigns meters to (passing loops, the opposite-direction track)
    // are NOT on it and resolve to nothing. Census on Yamanote A: the
    // main-chain gate-0 records give the binary's group counts
    // (126/120/74/94 Game/Sound/Effect/Taikou); letting the feeder routes
    // through inflates every list (282/259/176/354) and interleaves the
    // reverse-track roof events into the tunnel pairs.
    std::vector<uint8_t> seen(lineMap.routeTable.count, 0);
    int cur = MapData::chainOriginRoute(lineMap);
    bool onChain = false;
    while (cur >= 0 && static_cast<size_t>(cur) < seen.size() && !seen[cur]) {
        seen[static_cast<size_t>(cur)] = 1;
        if (cur == routeId) { onChain = true; break; }
        const RouteTableEntry& e = lineMap.routeTable.entries[static_cast<size_t>(cur)];
        cur = (e.forwardLinkAlt0 >= 0) ? e.forwardLinkAlt0 : e.forwardLinkAlt1;
    }
    if (!onChain) return -1.0f;
    const float base = lineMap.routeChainMeter[static_cast<size_t>(routeId)];
    if (base < 0.0f) return -1.0f;
    const RouteTableEntry& e =
        lineMap.routeTable.entries[static_cast<size_t>(routeId)];
    const float len = (e.pointCount - 1) * 1.25f;
    return base + (dist < len ? dist : len);
}

inline void evtsysSetStationCount(GameState* gs);
inline void MakeStationEvent(int group);

// DGF_EVENT_FRAME (default on; =0 opts out): the event positions in the original's frame. setEventTag (BN 0x1c1f68)
// takes the event pos as RilGetRoutePosDistForword({_StartRoute, 0.0}, {rid, dist}), and _StartRoute is the map's base
// route (GetStartRoute / SetBaseStartRoute; 35 on the Yamanote B map). moveMap (Ghidra 0x1ee578) keeps
// _RunPos = _StopPos - DistStop in that same absolute frame. The port's runDist starts at the cab, so the knob-on
// base is the run start's absolute meters (see build()).
inline bool eventFrameOrigKnob() {
    static const bool on = [] {
        return knobDefaultOn("DGF_EVENT_FRAME");   // default on; DGF_EVENT_FRAME=0 keeps the master frame
    }();
    return on;
}
// DGF_EVENT_DUMP=1 (debug, default off): one [evdump] line per chain record in the knob-on frame.
inline bool evDumpOn() {
    static const bool on = std::getenv("DGF_EVENT_DUMP") != nullptr;
    return on;
}
// DGF_EVENT_PRIME (sub-knob of DGF_EVENT_FRAME, default on; =0 opts out): keep the records behind the run start in the
// group lists (negative pos, dispatch-inert) and prime the ATC state at run start like setAtcEventPointTop
// (BN/Ghidra 0x1baf28), see primeAtcAtStart().
inline bool evPrimeKnob() {
    static const bool on = [] {
        return knobDefaultOn("DGF_EVENT_PRIME");   // default on; DGF_EVENT_PRIME=0 opts out
    }();
    return on;
}
// DGF_EVENT_PRIME: the setAtcLimit call of the priming, deferred until the guide slot is active. 0x1ba940 setAtcLimit:
// setCommonSpeedLim(1, v), setCommonSpeedLimNext, inGuide(2, gtype[atcSign]) (0x1cf7e8, needs guide state 1..4, set by
// initGuide 0x1cf51e-0x1cf554), flushoffGuide(2); the sound and the bonus run only when frontChk (+0x208) == 0, so the
// port's byte-exact setAtcLimit is called with its p_atcGrp seam bound to a local group holding frontChk = 1.
inline bool evGuideKnob() { return eventFrameOrigKnob() && evPrimeKnob(); }
inline bool& evPrimeActive() { static bool v = false; return v; }
inline int& evPrimePendingSign() { static int v = -1; return v; }
inline void evPrimeFlush(GameState* gs) {
    {   // slot 1 (the posted speed limit badge): setSpeedLimitEvent 0x1bdea0 with frontChk == 1
        EvPendSpd& ps = evPrimePendingSpd();
        const int st1 = gs->signalGuide.state[1];
        if (ps.mode != 0 && st1 >= 1 && st1 <= 4) {
            if (std::getenv("DGF_GUIDE_DBG")) std::fprintf(stderr, "[guide] evPrimeFlush slot1 mode=%d idx=%d st1=%d\n", ps.mode, ps.idx, st1);
            if (ps.mode == 1) { inGuide(1, ps.idx); flushoffGuide(1); }
            else outGuide(1);
            ps.mode = 0;
        }
    }
    const int sign = evPrimePendingSign();
    if (sign < 0) return;
    const int st = gs->signalGuide.state[2];
    if (st < 1 || st > 4) return;               // the HUD's initGuide has not run yet
    evPrimePendingSign() = -1;
    static uint8_t atcGrp[0x214];
    std::memset(atcGrp, 0, sizeof atcGrp);
    *reinterpret_cast<int32_t*>(atcGrp + 0x208) = 1;
    uint8_t* const prevGrp = set_atc_detail::p_atcGrp;
    set_atc_detail::p_atcGrp = atcGrp;
    setAtcLimit(sign);
    set_atc_detail::p_atcGrp = prevGrp;
}
// ═══ The ATC sign buffer of controlAtc 0x1baa4c / setAtcEventPointTop 0x1baf28 / setAtcEvent 0x1bae70, in the index world ═══════════════════════════════
// (Ghidra and Binary Ninja read side by side.) atcSigBuf is a ring of 64 {EVENT_TAG*, value} slots: setAtcEventPointTop fills it at every leg start with the ATC sign
// events (selector 0x4f..0x55) from atcEventTop to the third station boundary event (0x15) ahead, every value 7 (a free sign). controlAtc then ranks the slots behind a
// front train (getFrontTrainPos): the slot just behind it gets 0, the next 1 ... capped at 7, and an event's sign index is the MINIMUM of its own (selector - 0x4e) and its
// value (setAtcEvent when it is passed, the announce of the next sign below): an ATC sign near a front train is a stricter limit than its own. controlAtc's other half, the
// announce of the next sign (b_Frm: 0x1e frames after a passed sign, then a lookahead of getJudgeDist before atcEventTop: inGuide(2) + setCommonSpeedLimNext(1) = the
// grey "next" badge and the 予告 label), runs on the same buffer. The port's native controlAtc (physics.h impl_controlAtc) works on a raw memory mirror nothing filled, so
// none of this ever ran live; its announce blocks stand down while this one is active (atc_detail::indexWorld).
//
// The station frame (getStationStatus +0x18 / +0x1c, the station positions, EVENT_TAG +4 and +0x1c of every event) is the run's authored sequence here: station id = the
// row of runStationSeqPos, the event's section / distance to its section end are computed like trEvSetEventDist 0x210060 (forward walk, the first station ahead starts at
// 1). Forward runs with an authored sequence only (the reverse multi-segment Yamanote diagrams keep the old behaviour).
struct AtcBufState {
    int ev[64];                  // group-0 index of the slot's event, -1 = the null pointer
    int val[64];                 // the rank (0..7)
    int bFrm = 0;                // the ATC group's own b_Frm (atcGrp + 0x20c): -1 waits for a pass, 0 checks the lookahead, > 0 counts down
    bool active = false;
    std::vector<int> section;    // EVENT_TAG +4 per group-0 index (loose frame)
    std::vector<float> endDist;  // EVENT_TAG +0x1c per group-0 index
    AtcBufState() { for (int i = 0; i < 64; ++i) { ev[i] = -1; val[i] = 0; } }
};
inline AtcBufState& atcBuf() { static AtcBufState s; return s; }
inline bool atcBufActive() { return atcBuf().active; }
inline bool atcAnnounceKnob() {
    static const bool on = knobDefaultOn("DGF_ATC_ANNOUNCE");   // default on; =0 opts out (the pre-port behaviour: no live ATC announce)
    return on;
}
// DGF_ATC_REVERSE (default on; =0 opts out): the ATC buffer on the reverse diagrams (A06-A10) too. The reversed event frame's lists ascend along the travel (evWalkDir) and the station sequence is
// monotone along the travel, so the index-world code below works there once its walk direction is evWalkDir. Measured on the original's Yamanote 07 (evening, A07, reverse) motion hold nry07, textured
// records of 95 ticks (mo_1 .. mo_688): the signal-guide plates of the lower right BLINK in the original from the first tick (the announce of the next sign, ATC 65 behind the current 75: controlAtc 0x1baa4c
// `inGuide(2, gtype[sign]); if (atcSign == sign) flushoffGuide(2)`, no flush) and the port held them constant: 372 alpha differences (4 per tick) -> 0, ticks fully exact 2 -> 88 of 95 (the rest is the
// station sign's random rate digits, hud_ststart.h).
// The front-train RANKING of the buffer (the slots behind a front train get a stricter sign index, setAtcEvent: min(sign, rank)) is not enabled on the reverse runs (DGF_ATC_REVERSE_RANK=1 does): its
// mirrored frame has no original capture to check against, and a wrong rank would change the applied ATC limit, not just a picture; with every slot free (value 7) the applied limit is the sign's own,
// as before this knob.
inline bool atcReverseKnob() {
    static const bool on = knobDefaultOn("DGF_ATC_REVERSE");
    return on;
}
inline bool atcReverseRankKnob() {
    static const bool on = [] { const char* e = std::getenv("DGF_ATC_REVERSE_RANK"); return e != nullptr && e[0] == '1'; }();
    return on;
}
// The frame is usable: a run with an authored station sequence in the port's own event frame (the forward runs; the reverse ones unless DGF_ATC_REVERSE=0).
inline bool atcFrameOk(const GameState* gs) {
    return atcAnnounceKnob() && evGuideKnob() && !gs->runStationSeqPos.empty() && gs->runStationSeqPos.size() == gs->runStationSeqMode.size() &&
           (atcReverseKnob() || (!gs->runReverse && !gs->evt.posReversed)) && gs->gameMode != GameMode::Lecture;
}
// trEvSetEventDist 0x210060 (stage direction 1) on the run's station positions: the sections and the distances to the section ends of every group-0 event.
inline void atcLooseMeta(GameState* gs) {
    AtcBufState& B = atcBuf();
    const std::vector<EventTag>& L = gs->evt.groups[0];
    const std::vector<float>& P = gs->runStationSeqPos;
    const int last = static_cast<int>(P.size()) - 1;
    B.section.assign(L.size(), 0);
    B.endDist.assign(L.size(), 0.0f);
    int s = 1;
    for (size_t i = 0; i < L.size(); ++i) {
        const int sc = std::min(s, last);
        const float d = P[static_cast<size_t>(sc)] - L[i].pos;
        B.section[i] = s - 1;
        B.endDist[i] = d;
        if (last >= s && d <= 0.0f) ++s;
    }
}
inline bool atcIsSign(int sel) { return sel >= 0x4f && sel <= 0x55; }
// setAtcEventPointTop's buffer fill (after atcEventTop has been set): ATC signs from atcEventTop on, up to the third station boundary (0x15) or 64 entries; b_Frm = 0.
inline void atcPrimeBuffer(GameState* gs) {
    AtcBufState& B = atcBuf();
    B.active = atcFrameOk(gs);
    if (!B.active) return;
    atcLooseMeta(gs);
    const int dir = evWalkDir(gs->evt);   // (the forward runs: runDirFloat; the reversed frame ascends the index)
    const std::vector<EventTag>& L = gs->evt.groups[0];
    int n = 0, bounds = 0;
    for (int p = gs->evt.atcTop; gs->evt.atcTop >= 0 && checkEventListUse(0, p); p += dir) {
        const int sel = L[static_cast<size_t>(p)].type;
        if (atcIsSign(sel)) {
            B.ev[n] = p; B.val[n] = 7; ++n;
            if (n == 64) break;
        } else if (sel == 0x15 && ++bounds == 3) {
            B.ev[n] = -1;   // the terminator: (&atcSigBuf)[n * 2] = 0
            break;
        }
    }
    B.bFrm = 0;
}
// The value of the first slot that holds the event (the buffer search of setAtcEvent / controlAtc), else the sign index itself.
inline int atcBufRank(int evIdx, int idx) {
    const AtcBufState& B = atcBuf();
    for (int i = 0; i < 64; ++i) {
        if (B.ev[i] < 0) break;
        if (B.ev[i] == evIdx) return B.val[i] <= idx ? B.val[i] : idx;
    }
    return idx;
}
// setAtcEvent after the sign is passed (frontChk == 0): b_Frm = 0x1e; atcEventTop steps by _RunDir to the next ATC sign.
inline void atcAfterPass(GameState* gs, int evIdx) {
    AtcBufState& B = atcBuf();
    B.bFrm = 0x1e;
    EventState& st = gs->evt;
    if (st.atcTop < 0) return;
    const int dir = evWalkDir(st);
    // The original steps atcEventTop itself (atcEventTop + _RunDir, then on to the next ATC sign); the sign that is passed IS atcEventTop in a driven run, so stepping from the
    // passed sign is the same there. A jump of the audit teleport passes the signs it skipped one per frame: the cursor then never moves back (only ahead of atcEventTop).
    int nxt = evIdx + dir;
    while (checkEventListUse(0, nxt) && !atcIsSign(st.groups[0][static_cast<size_t>(nxt)].type)) nxt += dir;
    if (dir > 0 ? nxt > st.atcTop : nxt < st.atcTop) st.atcTop = nxt;
}
// The audit teleport (main.cpp DGF_TELEPORT, tooling only): the cab jumps to `progress` and the signs behind it fire one per frame afterwards, so the buffer of the run start (or the
// last leg start) is stale: re-prime it from the first sign ahead of the new position, as setAtcEventPointTop would at a leg start there.
inline void atcReprimeAfterTeleport(GameState* gs, float progress) {
    AtcBufState& B = atcBuf();
    if (!B.active) return;
    EventState& st = gs->evt;
    const std::vector<EventTag>& L = st.groups[0];
    int top = -1;
    for (size_t i = 0; i < L.size(); ++i) {
        if (L[i].pos > progress && atcIsSign(L[i].type) && checkEventListUse(0, static_cast<int>(i))) { top = static_cast<int>(i); break; }
    }
    st.atcTop = top;
    for (int i = 0; i < 64; ++i) { B.ev[i] = -1; B.val[i] = 0; }
    atcPrimeBuffer(gs);
}

// setAtcEventPointTop (0x1baf28), index form (the byte-exact pointer port graphics/set_atc_event_point_top.h
// walks raw 32-bit event pointers at a 36-byte stride and cannot read the port's lists). atcEventTop = the group-0
// cursor at run start. Step 2 (frontChk = 1): walk BACKWARD (step -_RunDir) over in-use entries; the first ATC-class
// entry (selector 0x4f..0x55, the (u16)(sel-0x4f) <= 6 test) gets setAtcEvent ONCE, then stop. Step 3 (frontChk = 0):
// walk FORWARD from atcEventTop to the first ATC-class entry, which becomes atcEventTop. The atcSigBuf fill of the
// original (value 7 per upcoming ATC entry) is not stored: nothing in the live port reads atcSigBuf. The common ATC
// limit the HUD reads (train.comAtc) follows the limit setAtcEvent applied (original: setAtcLimit ->
// setCommonSpeedLim(1, v) writes comAtc).
inline void primeAtcAtStart(GameState* gs) {
    EventState& st = gs->evt;
    // The walk direction follows the list order: the original's step -_RunDir walks the entries behind
    // the cursor in its absolute-ordered list; the reversed event frame's lists are ascending
    // distance-ahead, so the backward walk descends the index (dir +1 in the p = top - dir form).
    const int dir = gs->evt.posReversed ? 1 : ((runDirFloat() < 0.0f) ? -1 : 1);
    std::vector<EventTag>& L = st.groups[0];
    const int top = st.cursor[0];
    for (int p = top - dir; checkEventListUse(0, p); p -= dir) {
        const int sel = L[static_cast<size_t>(p)].type;
        if (sel >= 0x4f && sel <= 0x55) {
            const int prevBFrm = gs->bFrm;
            setAtcEvent(&L[static_cast<size_t>(p)]);
            gs->bFrm = prevBFrm;   // setAtcEvent 0x1bae70 sets b_Frm = 0x1e only when frontChk == 0 (the priming runs with frontChk = 1)
            if (gs->speedLimits.limAtc > 0.0f) gs->train.comAtc = gs->speedLimits.limAtc;
            // setAtcEvent 0x1bae70 (frontChk != 0 branch) ends in setAtcLimit(sel - 0x4e): the guide part runs once the HUD's
            // initGuide has made the slot active (see evPrimeFlush).
            evPrimePendingSign() = sel - 0x4e;
            if (evDumpOn())
                std::fprintf(stderr, "[evprime] setAtcEvent idx=%d sel=%#x pos=%.4f limAtc=%.1f atcSign=%d\n", p, sel,
                             L[static_cast<size_t>(p)].pos, gs->speedLimits.limAtc, gs->atcSign);
            break;
        }
    }
    int cur = top;
    while (checkEventListUse(0, cur)) {
        const int sel = L[static_cast<size_t>(cur)].type;
        if (sel >= 0x4f && sel <= 0x55) break;
        cur += dir;
    }
    st.atcTop = checkEventListUse(0, cur) ? cur : -1;
    atcPrimeBuffer(gs);   // the atcSigBuf fill and b_Frm = 0 of setAtcEventPointTop's tail
}

// setSpeedEventPointTop (0x1bdfd8, BN decompile; same walk as the ATC one): frontChk = 1, walk BACKWARD (step -_RunDir)
// from the group-0 cursor over in-use entries; the first selector 0x35..0x4e entry gets setSpeedLimitEvent ONCE (-> setSpeedLimit,
// inGuide(1, sel-0x35), flushoffGuide(1); sel 0x4e -> outGuide(1)), the first 0x22/0x23 entry sets setSpeedLimit(0x19/0x1a);
// then stop. The forward part (spdEventTop, frontChk = 0) is the port's st.spdTop, left unchanged.
inline void primeSpeedAtStart(GameState* gs) {
    EventState& st = gs->evt;
    // The list-order walk direction (see primeAtcAtStart): the reversed event frame's backward walk
    // descends the index.
    const int dir = gs->evt.posReversed ? 1 : ((runDirFloat() < 0.0f) ? -1 : 1);
    std::vector<EventTag>& L = st.groups[0];
    for (int p = st.cursor[0] - dir; checkEventListUse(0, p); p -= dir) {
        EventTag& e = L[static_cast<size_t>(p)];
        const int sel = e.type;
        if (sel >= 0x35 && sel <= 0x4e) {
            setSpeedLimitEvent(&e);   // frontChk == 1: setSpeedLimit, b_Frm = 0x78 (the announce pause after the priming)
            if (evDumpOn())
                std::fprintf(stderr, "[evprime] setSpeedLimitEvent idx=%d sel=%#x pos=%.4f speedLimit=%d limRoute=%.1f\n", p, sel,
                             static_cast<double>(e.pos), gs->speedLimit, static_cast<double>(gs->speedLimits.limRoute));
            break;
        }
        if (sel == 0x22 || sel == 0x23) { evSetSpeedLimit(gs, sel == 0x22 ? 0x19 : 0x1a); break; }   // 0x1be05c: setSpeedLimit(0x19 / 0x1a)
    }
}

// setFrontSectionSE (0x1bbe60, Ghidra and BN agree; the sound-group member of setEventFuncTblPos 0x1bb73e, once per leg from
// initMapStationStop): (1) fumikiriTop = the first two level-crossing events (selector 0x83 / 0x84) at or ahead of the group-1 cursor,
// onFumikiri = 0; (2) frontChk = 1 and walk BACKWARD (step -_RunDir) over in-use entries from the entry behind the cursor, filling the
// facts the running noise starts from: the rail-tap category (0x85..0x8a; the first match also stamps the reference position), the rail
// type (0x93..0x97), the left and right side-wind levels (0x8f..0x92 / 0x8b..0x8e, 0xb4 / 0xb5 both). Each class takes the NEAREST
// matching event behind; until it is found a class shows its default (tap category 1, rail type 0) on every entry examined.
inline bool isFumikiriSelector(int sel) { return sel == 0x83 || sel == 0x84; }
inline void primeSectionSEAtStart(GameState* gs) {
    EventState& st = gs->evt;
    // The list-order walk direction (see primeAtcAtStart): the original's step -_RunDir backward walk
    // (setFrontSectionSE 0x1bbeac-0x1bbebc) meets its absolute-ordered list from the front; the reversed
    // event frame's lists are ascending distance-ahead, so its backward walk descends the index and the
    // fumikiri lookahead walk ascends it.
    const int dir = st.posReversed ? 1 : ((runDirFloat() < 0.0f) ? -1 : 1);
    std::vector<EventTag>& L = st.groups[1];
    const int top = st.cursor[1];
    FumikiriTop& F = fumikiriTop();
    F.top[0] = F.top[1] = -1;
    F.on = 0;
    for (int p = top; checkEventListUse(1, p); p += dir) {
        if (!isFumikiriSelector(L[static_cast<size_t>(p)].type)) continue;
        F.top[0] = p;
        for (int q = p + dir; checkEventListUse(1, q); q += dir)
            if (isFumikiriSelector(L[static_cast<size_t>(q)].type)) { F.top[1] = q; break; }
        break;
    }
    GameseNeeds& N = gameseNeeds();
    bool tap = false, rail = false, sideL = false, sideR = false;
    for (int q = top - dir; checkEventListUse(1, q) && !(tap && rail && sideL && sideR); q -= dir) {
        EventTag& e = L[static_cast<size_t>(q)];
        const int sel = e.type;
        if (!tap) {
            if (sel >= 0x85 && sel <= 0x8a) { setRailTapSE(&e); tap = true; continue; }
            N.i(ln::kTapCat) = 1;
        }
        if (!rail) {
            if (sel >= 0x93 && sel <= 0x97) { setGroundSE(&e); rail = true; continue; }
            N.i(ln::kRailType) = 0;
        }
        if (!sideL) {
            if ((sel >= 0x8f && sel <= 0x92) || sel == 0xb4 || sel == 0xb5) {
                setSideWindSE(&e);
                sideL = true;
                if (sel >= 0xb4) sideR = true;
                continue;
            }
        }
        if (!sideR && ((sel >= 0x8b && sel <= 0x8e) || sel == 0xb4 || sel == 0xb5)) {
            setSideWindSE(&e);
            sideR = true;
            if (sel >= 0xb4) sideL = true;
            continue;
        }
    }
    if (evDumpOn())
        std::fprintf(stderr, "[evprime] setFrontSectionSE cursor=%d tapCat=%d rail=%d sideL=%d sideR=%d ref=%.3f fumikiri=%d,%d\n", top,
                     N.i(ln::kTapCat), N.i(ln::kRailType), N.i(ln::kSideWindL), N.i(ln::kSideWindR), static_cast<double>(N.f(ln::kRefPos)),
                     F.top[0], F.top[1]);
}

// controlSpeedLimit 0x1be2a8 (Ghidra and Binary Ninja read side by side), the announce of the next posted limit. spdEventTop is a cursor over the
// group-0 list that rests on the next limit-class event: selector 0x22, 0x23 or 0x35..0x4e (setSpeedEventPointTop 0x1bdfd8 scans it forward from the
// group cursor; every step of the announce skips to the next such event). Per frame: GameCondition & 0x302 -> nothing; b_Frm < 0 -> the announce
// waits (the posted limit that was announced has not been applied yet); b_Frm != 0 -> b_Frm - 1 (the 30 frame pause after an applied limit, 120 after the
// priming); at 0 checkTriggerPass(0, spdEventTop, getJudgeDist()) (0x1bb5bc: _RunPos + lookahead * _RunDir past the record's +0x18 position;
// getJudgeDist 0x1c5fa0 = judgeTbl row +0x1b4, scoring.h judgeDistanceForTier, 300 m on tier 0) fires ONE event: selectors 0x4e and 0x23 do nothing
// (their dispatch handlers advance the cursor), 0x35..0x4d whose limit differs from lim_n[0] call inGuide(1, sel - 0x35) (no flushoffGuide: the badge
// keeps blinking until the sign is passed) and store lim_n[0] (comLimNext = the minimum positive next source), selector 0x22 stores lim_n[0] = 25; then
// the cursor steps to the next limit-class event and b_Frm = -1. The setSpeedLimit of the posted limit event (setSpeedLimitEvent) clears lim_n[0] and
// b_Frm = 0 -> 0x1e. The section gate of checkTriggerPass 0x1bb5bc (a limit beyond the next STOP station is announced only once _NowSection reaches the
// event's section) is the one of the signal pass (atsTriggerSectionOk, the ATS section tags of the point-to-point frame); DGF_SPD_SECTION_GATE=0 opts out.
// Without it a limit just behind the next stop was announced at the stop (Chuo 13 first stop, original capture: no announce row, steady plate; port: the
// announced 50 km/h row, a second limit fan and a blinking plate for the whole result). Maps without the point-to-point frame (loops) stay ungated.
// (The over-speed judge at the end of controlSpeedLimit is the per-frame block of GameLoop::frame, which reads TrainState::comLim = the posted limit.)
inline bool atsTriggerSectionOk(GameState* gs, int idx);   // checkTriggerPass's section gate, defined with the ATS records below
inline bool spdSectionGateKnob() { static const bool on = knobDefaultOn("DGF_SPD_SECTION_GATE"); return on; }
inline int& evSpdAnnCursor() { static int v = -1; return v; }
inline bool atsStationIds(const GameState* gs, int& cur, int& next);   // defined with the ATS records below
inline bool evRunPosAbs(const GameState* gs, float& out);
// checkTriggerPass 0x1bb5bc's position half in the original's frame: `_RunPos + lookahead * _RunDir` (float32, absolute) against EVENT_TAG +0x18, forward `pos < f`, backward `f < pos`. Returns -1 when the
// absolute frame is not available (the caller keeps the port's relative test).
inline int evLookPassedAbs(const GameState* gs, const EventTag& e, float look) {
    float a = 0.0f;
    if (!evRunPosAbs(gs, a)) return -1;
    const float od = (gs->evStageDir == 0) ? -1.0f : 1.0f;
    const float f = a + look * od;
    return od > 0.0f ? (evTagPosAbs(e) < f ? 1 : 0) : (f < evTagPosAbs(e) ? 1 : 0);
}
inline int atsGetStationStop(const GameState* gs, int id);
// checkTriggerPass 0x1bb5bc, the section half (Ghidra): when the NEXT station is a scheduled stop (getStationStop(stationStatus + 0x1c) == 1) the event only passes once _NowSection has reached
// its section (forward: section <= _NowSection, backward: _NowSection <= section); with a pass station next it is a plain position test. Callers: controlSpeedLimit, controlHorn, controlAts,
// controlAtc (the ATS and ATC ports carry the same test inline). True = the section does not hold the event back.
inline bool evTriggerSectionOk(const GameState* gs, int sec) {
    if (!gs->evt.sectionsValid) return true;
    int cur = 0, next = 0;
    if (!atsStationIds(gs, cur, next)) return true;
    if (atsGetStationStop(gs, next) != 1) return true;
    return (gs->evStageDir == 0) ? (gs->nowSection <= sec) : (sec <= gs->nowSection);
}
inline bool evSpdClass(int sel) { return sel == 0x22 || sel == 0x23 || (sel >= 0x35 && sel <= 0x4e); }
inline void evSpdSkipToClass(int dir, int& cur) {
    GameState* gs = nativeGameSession();
    while (gs && checkEventListUse(0, cur) && !evSpdClass(gs->evt.groups[0][static_cast<size_t>(cur)].type)) cur += dir;
}
inline void evControlSpeedLimit(GameState* gs) {
    if ((gs->gameCondition & 0x302u) != 0) return;        // 0x1be2a8 controlSpeedLimit: 0x302 & GameCondition -> return
    EventState& st = gs->evt;
    // The list-order walk direction (see primeAtcAtStart): the original's cursor steps by _RunDir
    // (controlSpeedLimit 0x1be358) against its absolute-ordered list; the reversed event frame's lists
    // are ascending distance-ahead, so its walk ascends the index and the lookahead measures
    // runPos + look on the distance-ahead axis (checkTriggerPass 0x1bb5bc's forward form).
    const int dir = st.posReversed ? 1 : ((runDirFloat() < 0.0f) ? -1 : 1);
    std::vector<EventTag>& L = st.groups[0];
    int& cur = evSpdAnnCursor();
    if (cur < 0) { cur = st.cursor[0]; evSpdSkipToClass(dir, cur); }   // setSpeedEventPointTop: spdEventTop = the first limit-class event at / ahead of the cursor
    if (gs->bFrm < 0) return;
    if (gs->bFrm != 0) { --gs->bFrm; return; }
    if (!checkEventListUse(0, cur)) return;                // checkTriggerPass of an event that is not in the list: false
    const EventTag& e = L[static_cast<size_t>(cur)];
    const int profile = judgeProfile(gs->diaStatus20);
    const float look = judgeDistanceForTier(profile, gs->diaDiffTier);
    const float f = runPos() + look * static_cast<float>(dir);
    const int absPassed = evLookPassedAbs(gs, e, look);
    if (absPassed >= 0) { if (!absPassed) return; }        // the original's absolute frame (evLookPassedAbs)
    else if (dir > 0 ? !(e.pos < f) : !(f < e.pos)) return;     // checkTriggerPass: the projected position has not crossed the event yet
    if (spdSectionGateKnob() && !atsTriggerSectionOk(gs, cur)) return;   // checkTriggerPass: a stop ahead holds the event back until its section is reached
    const int sel = e.type;
    if (sel == 0x4e || sel == 0x23) return;
    if (sel >= 0x35 && sel <= 0x4d) {
        const float lim = static_cast<float>((sel - 0x35 + 1) * 5);   // limSpeed[sel - 0x35] (0x425380)
        if (gs->limNext[0] != lim) {
            const int st1 = gs->signalGuide.state[1];
            if (st1 < 1 || st1 > 4) return;                 // the HUD's initGuide has not made slot 1 active yet: retry next frame (the original's HUD is always up here)
            if (std::getenv("DGF_GUIDE_DBG")) std::fprintf(stderr, "[guide] evControlSpeedLimit announce sel=%#x bFrm=%d gc=%#x\n", sel, gs->bFrm, static_cast<unsigned>(gs->gameCondition));
            inGuide(1, sel - 0x35);                         // 0x1be3de
            setCommonSpeedLimNext(0, lim);                  // lim_n[0] = the limit; comLimNext = the minimum positive of lim_n[0..2]
            if (evDumpOn())
                std::fprintf(stderr, "[evprime] announce idx=%d sel=%#x pos=%.4f runPos=%.4f look=%.0f lim=%.0f\n", cur, sel, static_cast<double>(e.pos),
                             static_cast<double>(runPos()), static_cast<double>(look), static_cast<double>(lim));
        }
    } else if (sel == 0x22) {
        setCommonSpeedLimNext(0, 25.0f);                    // 0x1be3a0: setCommonSpeedLimNext(0, 25.0)
    }
    cur += dir;                                            // spdEventTop = spdEventTop + _RunDir, then on to the next limit-class event
    evSpdSkipToClass(dir, cur);
    gs->bFrm = -1;
}

// ═══ ATS signal records (the runtime atsSig of the original) ══════════════════════════════════════════════════════════════════════════════════════════
// initSignal 0x1bc6d8, setSigEventPointTop 0x1bc740, changeStartSignalGo 0x1bcf28, setSigEventFront 0x1bcc68 with setHeisokuEventFront 0x1bc3f8 and
// setJyounaiEventFront 0x1bc2a0 (Ghidra and Binary Ninja read side by side; the records are 0x1c bytes at 0x6d26e0, atsTop 0x6d26dc, SigEventTop 0x6d2df4).
// Each signal-class event (selector 0x24..0x2d) ahead of the leg start becomes a record {idx +0, type +4 (the signal pattern 0..3), aspect inputs +8 / +0xc /
// +0x10, chain state +0x14, EVENT_TAG +0x18}. The aspect of a signal is the maximum of its three inputs (5 and 6 read as 4 = stop); the guide badge of slot 2 is
// guide_id[type] + aspect, the lamp animation mdlno[aspect + type * 5] (SetSigAnim). Not ported (static start state only): controlAts' per-frame update of the
// inputs from the other trains (getFrontTrainPos: the port runs no other trains by default), the front / passing handlers during the run (the port's
// setHeisokuEvent / setJyounaiEvent keep their kind-based approximation), changeAtsSignal's chains, the sounds PlayKanko_StartSignal / HeisokuSignal /
// JonaiSignal and SetEntryLecture.
struct AtsSigRec {
    int idx = 0;       // +0x00: the record number (the SetSigAnim / SetSigAnimData slot)
    int type = 1;      // +0x04: pattern 0..3 (3 = the type of selector 0x2d)
    int a8 = 0;        // +0x08: aspect input (the train ahead: controlAts)
    int ac = 0;        // +0x0c: aspect input (4 = the signal of the next stop station, 0 once changeStartSignalGo released it)
    int a10 = 0;       // +0x10: aspect input (the pattern propagated back from the 0x17 marker)
    int chain = 0;     // +0x14: 0 = unused, -1 = single heisoku, -2 / -3.. = jyounai chain, 1 = type 3, 2.. = heisoku chain counter
    int ev = -1;       // +0x18: the group-0 index of the signal's EVENT_TAG (-1 = none)
};
struct AtsSigMeta {            // the EVENT_TAG words that the original's station / event tables write, per group-0 event
    std::vector<int> tag2;      // +0x02: trStInitMainStationTable (the station tag of a 0x15 delimiter event)
    std::vector<int> section;   // +0x04: trEvSetEventDist (the station section of the event)
    std::vector<int> route;     // the source RAIL_TRIG route (-1 = no match in the original's list)
    std::vector<float> dist;    // the source RAIL_TRIG distance
    std::vector<float> endDist; // EVENT_TAG +0x1c (trEvSetEventDist 0x210060): the distance of the event to the end of its section (the station ahead in the stage direction)
};
struct AtsSigState {
    AtsSigRec rec[64];
    int atsTop = -1;           // 0x6d26dc
    int sigEventTop = -1;      // 0x6d2df4: group-0 index, -1 = null
    int throughJsig = 0;       // 0x6d2df8
    AtsSigMeta meta;
    bool metaValid = false;
    std::vector<int> chainIds; // the station IDs of the diagram's chain rows (initGameData)
    std::vector<float> stopPos; // trStGetStationPos of every station ID of the table (the stop slot or the pass position), getFrontTrainPos' leg length
};
inline AtsSigState& atsSigState() { static AtsSigState s; return s; }
// SetSigAnimData 0x213b88 (the siganim bridge, the signal render half): binds the record's slot to the stage's signal trigger of the event (type, route, dist).
using AtsSetSigAnimDataFn = void (*)(int slot, int eventType, int routeId, float routeDist);
inline AtsSetSigAnimDataFn& atsSetSigAnimDataHook() { static AtsSetSigAnimDataFn f = nullptr; return f; }

inline constexpr int kAtsGuideId[4] = {52, 57, 62, 67};   // setSigGuide(_atssig*)::guide_id 0x4252c8
inline constexpr int kAtsMdlNo[20] = {1, 0, 2, 0, 3, 1, 4, 2, 0, 3, 1, 4, 2, 5, 3, 1, 0, 2, 0, 3};   // getSigAnimPatNo(_atssig*)::mdlno 0x4252d8 (aspect + type * 5)
inline constexpr int kAtsNextPat[20] = {0, 0, 2, 2, 4, 0, 1, 2, 2, 4, 0, 1, 2, 3, 4, 0, 0, 2, 2, 2};   // changeAtsSignal(int,int,int)::next_pat 0x425328
inline constexpr int kAtsChuPat[5] = {0, 2, 2, 2, 4};     // changeAtsSignal(int,int,int)::chu_pat 0x425368

// The aspect of a record: max(+0xc, +8, +0x10), 5 and 6 read as 4 (setSigEventFront 0x1bcd00 .. / changeStartSignalGo 0x1bcf40).
inline int atsAspectMax(const AtsSigRec& r) {
    int a = r.ac;
    if (a < r.a8) a = r.a8;
    if (a < r.a10) a = r.a10;
    if (static_cast<unsigned>(a - 5) < 2u) a = 4;
    return a;
}
// getTriggerSignal 0x1bcc2c + choiceSinal 0x1bcf08 for the event at group-0 index `groupIdx` (what the navi strip's _put_signal 0x1d45b4 asks): the first record whose +0x18 EVENT_TAG is the event
// (the scan ends at the first record with +0x14 == 0, Ghidra getTriggerSignal), its aspect max(+8, +0xc, +0x10) with 5 / 6 read as 4; no record -> 0.
inline int atsSignalAspectOfEvent(int groupIdx) {
    const AtsSigState& A = atsSigState();
    for (int k = 0; k < 64; ++k) {
        const AtsSigRec& r = A.rec[k];
        if (r.chain == 0) return 0;
        if (r.ev == groupIdx) return atsAspectMax(r);
    }
    return 0;
}
// The guide icon offset of a record (setSigEventFront): type 3 halves the aspect (5 and 6 -> 2), the others read 5 and 6 as 4.
inline int atsGuideAspect(const AtsSigRec& r) {
    int m = r.ac;
    if (m < r.a8) m = r.a8;
    if (m < r.a10) m = r.a10;
    if (r.type == 3) return static_cast<unsigned>(m - 5) < 2u ? 2 : m / 2;
    return static_cast<unsigned>(m - 5) < 2u ? 4 : m;
}
// DAT_00425294[line * 3 + aspect] (the ATS speed of an aspect 1..3; line 0, the ATC-only Yamanote, ships -1): aspect < 1 -> -1, 1..3 -> table, else 0.
inline float atsLimitOfAspect(const GameState* gs, int aspect) {
    static const float kTbl[4][3] = {{-1.0f, -1.0f, -1.0f}, {65.0f, 45.0f, 25.0f}, {65.0f, 45.0f, 25.0f}, {65.0f, 45.0f, 25.0f}};
    if (aspect < 1) return -1.0f;
    if (aspect >= 4) return 0.0f;
    const int line = diagramLineId(gs->diagramIndex);
    return kTbl[(line >= 0 && line < 4) ? line : 0][aspect - 1];
}

// initSignal 0x1bc6d8: the 64 records back to their defaults, atsHit = sigChk = atsChk = atsCTm = atsFrm = atsTmp = 0, SigEventTop = null, atsTop = -1.
inline void atsInitSignal(GameState* gs) {
    AtsSigState& A = atsSigState();
    for (int i = 0; i < 64; ++i) { A.rec[i] = AtsSigRec{}; A.rec[i].idx = i; }
    A.atsTop = -1;
    A.sigEventTop = -1;
    A.throughJsig = 0;
    gs->atsHit = 0; gs->sigChk = 0; gs->atsChk = 0; gs->atsCTm = 0; gs->atsFrm = 0; gs->atsTmp = 0;
}

// The schedule mode of a station ID of the run's chain (getScheduleToStNo 0x1a1... via stChainData): a pass row -> pass, an unknown ID (NULL record) -> stop.
inline bool atsStationIsPass(const GameState* gs, int id) {
    const AtsSigState& A = atsSigState();
    const int n = static_cast<int>(gs->runStationSeqKeys.size());
    for (int i = 0; i < n; ++i) {
        const int row = gs->legSeqOffset + i;
        if (row >= 0 && row < static_cast<int>(A.chainIds.size()) && A.chainIds[static_cast<size_t>(row)] == id && i < static_cast<int>(gs->runStationSeqMode.size()))
            return gs->runStationSeqMode[static_cast<size_t>(i)] == 0;
    }
    return false;
}
// getStationStop 0x1a1...: pass -> 0, stop (and an unknown ID) -> 1.
inline int atsGetStationStop(const GameState* gs, int id) { return atsStationIsPass(gs, id) ? 0 : 1; }
// _RunPos of the original (moveMap 0x1ee579): `_StopPos - DistStop` for _RunDir >= 1, `DistStop + _StopPos` for the reverse direction, float32, in the absolute walk frame of the events
// (EventState::absFrame). _StopPos = trStGetStationStopPos of the next STOP station (trStInitMainStation 0x210780: the first station ahead of the cab, passes skipped), DistStop = the register the
// port already keeps bit-for-bit (train.distStop).
inline bool evRunPosAbs(const GameState* gs, float& out) {
    if (!gs->evt.absFrame) return false;
    const AtsSigState& A = atsSigState();
    if (!A.metaValid || A.stopPos.empty()) return false;
    int cur = 0, next = 0;
    if (!atsStationIds(gs, cur, next)) return false;
    const int step = (gs->evStageDir == 0) ? -1 : 1;
    const int n = static_cast<int>(A.stopPos.size());
    int id = next;
    while (id + step >= 0 && id + step < n && atsStationIsPass(gs, id)) id += step;
    id = std::min(std::max(id, 0), n - 1);
    const float stopAbs = A.stopPos[static_cast<size_t>(id)];
    out = (gs->evStageDir == 0) ? (gs->train.distStop + stopAbs) : (stopAbs - gs->train.distStop);
    return true;
}

// The station IDs of the leg: stationStatus +0x18 (the station the cab stands at) and +0x1c (the next station, one step in the stage direction). -1 when the
// run has no station-table frame.
inline bool atsStationIds(const GameState* gs, int& cur, int& next) {
    const AtsSigState& A = atsSigState();
    const int row = gs->legSeqOffset + gs->activeStation;
    if (!gs->evPtp || row < 0 || row >= static_cast<int>(A.chainIds.size())) return false;
    cur = A.chainIds[static_cast<size_t>(row)];
    next = cur + (gs->evStageDir == 1 ? 1 : -1);
    return true;
}

// The EVENT_TAG words of the original's tables for the group-0 list (see AtsSigMeta). The original-exact list (buildMainEventList, assets/station_table.h) is
// matched to the port's group-0 events by selector and absolute position; the tags are computed on it the way the original does:
//   trStInitMainStationTable 0x20ed5c, stage direction 1: event i gets tag0 = the number of 0x15 delimiters before it and tag2 = max(tag0 - 1, 0); direction 0 (the
//   backward walk): tag0 = tag2 = the number of delimiters at or before it.
//   trEvSetEventDist 0x1c... (Ghidra): direction 1 walks the list forward with the index s of the next station ahead (starts at 1): the event's section is s - 1
//   and s steps on once the station's stop marker is at or behind the event (the step applies to the next event); past the last station the section stays s - 1.
//   Direction 0 walks the list backward from s = _StationMax - 1 with section = s + 1 (s steps down when the marker is at or behind the event, below 0 the
//   section is 0).
// DGF_EVENT_SECTION (default on, =0 opts out): the group lists carry trEvSetEventDist's sections, _NowSection is kept (evtsysSetNowSection) and the game / taikou cursors are section-gated like
// checkEventFunc_sub 0x1bb128 (the group's gate word CSWTCH.4466 @0x425278 = {0, 1, 1, 0}: groups 0 and 3 gated in BOTH scans, 1 and 2 never). Off: every section is 0 and _NowSection stays 0.
inline bool eventSectionKnob() {
    static const bool on = knobDefaultOn("DGF_EVENT_SECTION");
    return on;
}
// DGF_EVENT_ABS (default on, =0 opts out): the event scan compares in the original's absolute float32 frame (evRunPosAbs, evTagPosAbs).
inline bool eventAbsKnob() {
    static const bool on = knobDefaultOn("DGF_EVENT_ABS");
    return on;
}
inline void atsComputeMeta(GameState* gs) {
    AtsSigState& A = atsSigState();
    A.metaValid = false;
    gs->evt.sectionsValid = false;
    gs->evt.absFrame = false;
    A.meta = AtsSigMeta{};
    A.chainIds.clear();
    if (!gs->evPtp || gs->route.binding == nullptr || gs->route.binding->lineMap == nullptr) return;
    const MapData& map = *gs->route.binding->lineMap;
    const int stageDir = (gs->evStageDir == 0) ? 0 : 1;
    const EventState& st = gs->evt;
    const std::vector<StationEvent> ev = buildMainEventList(map, stageDir, gs->evCurrentPoint);
    const std::vector<StationRecord> recs = buildMainStationTable(ev, stageDir);
    if (ev.empty() || recs.empty()) return;
    A.chainIds = diagramChainStationIds(gs->diagramIndex);
    const int ordinal = diagramLineOrdinal(gs->diagramIndex);
    const int trainMax = std::max(1, static_cast<int>(originalTrainFormation(diagramLineId(gs->diagramIndex), ordinal).carCount));
    const int stationMax = static_cast<int>(recs.size());
    // the stop marker of a station: the train-length slot, the pass marker for a pass row (the 0x27c record of trEvSetEventDist)
    auto stopAbs = [&](int id) -> float {
        if (id < 0) id = 0;
        if (id >= stationMax) id = stationMax - 1;
        const StationRecord& r = recs[static_cast<size_t>(id)];
        return atsStationIsPass(gs, id) ? r.passPos : r.slotPos[stationStopSlot(r, trainMax)];
    };
    const size_t n = ev.size();
    std::vector<int> evTag2(n, 0), evSection(n, 0);
    std::vector<float> evEndDist(n, 0.0f);   // EVENT_TAG +0x1c (trEvSetEventDist 0x210060, Ghidra and Binary Ninja read)
    A.stopPos.assign(static_cast<size_t>(stationMax), 0.0f);
    for (int id = 0; id < stationMax; ++id) A.stopPos[static_cast<size_t>(id)] = stopAbs(id);
    if (stageDir == 1) {
        int bounds = 0;
        for (size_t i = 0; i < n; ++i) {
            evTag2[i] = std::max(bounds - 1, 0);
            if (ev[i].type == kStationBoundaryType) ++bounds;
        }
        int s = 1;
        const int last = stationMax - 1;
        for (size_t i = 0; i < n; ++i) {
            // +0x1c: iVar10 (the last station) < s: -RilGetRoutePosDistForword(last stop, event) = last stop - event; else RilGetRoutePosDistForword(event, station s stop)
            if (last < s) { evSection[i] = s - 1; evEndDist[i] = stopAbs(last) - ev[i].pos; continue; }
            const float d = stopAbs(s) - ev[i].pos;       // RilGetRoutePosDistForword(event, station s stop)
            evSection[i] = s - 1;
            evEndDist[i] = d;
            if (d <= 0.0f) ++s;
        }
    } else {
        int total = 0;
        for (const StationEvent& e : ev) if (e.type == kStationBoundaryType) ++total;
        int bounds = total;
        for (size_t k = n; k-- > 0;) {
            evTag2[k] = bounds;
            if (ev[k].type == kStationBoundaryType) --bounds;
        }
        int s = stationMax - 1;
        for (size_t k = n; k-- > 0;) {
            // +0x1c: s == -1: -RilGetRoutePosDistForword(event, station 0 stop) = event - station 0 stop; else RilGetRoutePosDistForword(station s stop, event)
            if (s == -1) { evSection[k] = 0; evEndDist[k] = ev[k].pos - stopAbs(0); continue; }
            const float d = ev[k].pos - stopAbs(s);       // RilGetRoutePosDistForword(station s stop, event)
            evSection[k] = s + 1;
            evEndDist[k] = d;
            if (d <= 0.0f) --s;
        }
    }
    // match the port's group-0 events to the original-exact list
    std::vector<size_t> order(n);
    for (size_t i = 0; i < n; ++i) order[i] = i;
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return ev[a].pos < ev[b].pos; });
    const float base = st.runStartChain;
    const size_t cnt = static_cast<size_t>(std::max(0, st.groupCount[0]));
    A.meta.tag2.assign(cnt, 0);
    A.meta.section.assign(cnt, 0);
    A.meta.route.assign(cnt, -1);
    A.meta.dist.assign(cnt, 0.0f);
    A.meta.endDist.assign(cnt, 0.0f);
    for (size_t i = 0; i < cnt; ++i) {
        const EventTag& e = st.groups[0][i];
        const float abs = (stageDir == 0) ? base - e.pos : e.pos + base;
        size_t lo = 0, hi = n;
        while (lo < hi) { const size_t mid = (lo + hi) / 2; if (ev[order[mid]].pos < abs - 0.05f) lo = mid + 1; else hi = mid; }
        size_t best = n;
        float bestD = 1.0e30f;
        for (size_t j = lo; j < n && ev[order[j]].pos <= abs + 0.05f; ++j) {
            const StationEvent& m = ev[order[j]];
            if (m.type != e.type) continue;
            const float d = std::fabs(m.pos - abs);
            if (d < bestD) { bestD = d; best = order[j]; }
        }
        if (best == n) continue;
        A.meta.tag2[i] = evTag2[best];
        A.meta.section[i] = evSection[best];
        A.meta.endDist[i] = evEndDist[best];
        A.meta.route[i] = ev[best].route;
        A.meta.dist[i] = ev[best].dist;
    }
    A.metaValid = true;
    gs->evt.absFrame = eventAbsKnob() && gs->evFrameOn;
    // EVENT_TAG +4 of EVERY group list: trEvSetEventDist 0x210060 writes the section into the main list (_EventList) and trEvInitMainEventGrpTable 0x1c18e4 copies the first 0x20 bytes of every
    // record into the game / sound / effect / taikou lists (setEvent 0x1ed7c8 runs them in that order; trStInitMainStation 0x210780 repeats the pair at every leg start with the same inputs).
    // The port's group events are matched to the original-exact main list by selector and absolute position, like the ATS ones above; an event with no counterpart takes the section of the
    // previous event of its list (the lists are in main-list order), 0 at the head.
    if (eventSectionKnob()) {
        EventState& es = gs->evt;
        size_t unmatched = 0, total = 0;
        for (int g = 0; g < 4; ++g) {
            int lastSec = 0;
            for (int i = 0; i < es.groupCount[g]; ++i) {
                EventTag& e = es.groups[g][static_cast<size_t>(i)];
                const float abs = (stageDir == 0) ? base - e.pos : e.pos + base;
                size_t lo = 0, hi = n;
                while (lo < hi) { const size_t mid = (lo + hi) / 2; if (ev[order[mid]].pos < abs - 0.05f) lo = mid + 1; else hi = mid; }
                size_t best = n;
                float bestD = 1.0e30f;
                for (size_t j = lo; j < n && ev[order[j]].pos <= abs + 0.05f; ++j) {
                    if (ev[order[j]].type != e.type) continue;
                    const float d = std::fabs(ev[order[j]].pos - abs);
                    if (d < bestD) { bestD = d; best = order[j]; }
                }
                ++total;
                if (best == n) { ++unmatched; e.sectionIndexOrUse = lastSec; continue; }
                lastSec = evSection[best];
                e.sectionIndexOrUse = lastSec;
            }
        }
        es.sectionsValid = true;
        if (std::getenv("DGF_EVENT_LISTDUMP") != nullptr) {   // debug (default off): the group lists as the original's evlists_<tag>.json (tools/lane/orig_nat_census.sh dump_event_lists) holds them
            for (int g = 0; g < 4; ++g)
                for (int i = 0; i < es.groupCount[g]; ++i) {
                    const EventTag& e = es.groups[g][static_cast<size_t>(i)];
                    std::fprintf(stderr, "[evgrp] g=%d i=%d type=%#x sec=%d abs=%.6f rel=%.6f\n", g, i, e.type, e.sectionIndexOrUse, static_cast<double>(evTagPosAbs(e)), static_cast<double>(e.pos));
                }
        }
        if (evDumpOn() || std::getenv("DGF_EVENT_SECTION_DBG"))
            std::fprintf(stderr, "[evsection] sections assigned to %zu group events (%zu without a main-list counterpart), stageDir=%d stationMax=%d\n", total, unmatched, stageDir, stationMax);
    }
}
// _NowSection 0x6ec174 = the station index trStSetMainStationEvent 0x20e870 was called with: the station the cab stands at (trStInitMainStation at a run / leg start, trStThroughMainStation at a
// non-stop pass). The port's atsStationIds `cur` is that station (stationStatus +0x18 follows the same two steps).
inline void evtsysSetNowSection(GameState* gs) {
    if (!gs || !gs->evt.sectionsValid) return;
    int cur = 0, next = 0;
    if (!atsStationIds(gs, cur, next)) return;
    gs->nowSection = cur;
}

// DGF_EVENT_DUMP=1: the signal records, in the layout of the original's atsSig dump (tools/lane/orig_route_multi.sh "hud": 0x1c bytes per record).
inline void atsDump(const GameState* gs, const char* tag) {
    if (!evDumpOn()) return;
    const AtsSigState& A = atsSigState();
    std::fprintf(stderr, "[atsdump] %s sigChk=%d atsTop=%d atsTmp=%d atsChk=%d sigEventTop=%d metaValid=%d t=%d runPos=%.2f\n", tag, gs->sigChk, A.atsTop, gs->atsTmp, gs->atsChk, A.sigEventTop, A.metaValid ? 1 : 0, gs->currentTime,
                 static_cast<double>(gs->runPos));
    for (int k = 0; k < 64 && (k < 12 || A.rec[k].chain != 0); ++k) {
        const AtsSigRec& r = A.rec[k];
        if (r.chain == 0 && k >= 4) break;
        std::fprintf(stderr, "[atsdump]   rec %2d idx=%d type=%d a8=%d ac=%d a10=%d chain=%d ev=%d sel=%#x pos=%.2f section=%d\n", k, r.idx, r.type, r.a8, r.ac, r.a10, r.chain, r.ev,
                     r.ev >= 0 ? gs->evt.groups[0][static_cast<size_t>(r.ev)].type : -1, r.ev >= 0 ? static_cast<double>(gs->evt.groups[0][static_cast<size_t>(r.ev)].pos) : 0.0,
                     (r.ev >= 0 && static_cast<size_t>(r.ev) < A.meta.section.size()) ? A.meta.section[static_cast<size_t>(r.ev)] : -1);
    }
}

// setSigEventPointTop 0x1bc740: build the records of the signals between the leg start and three stations ahead.
inline void atsSetSigEventPointTop(GameState* gs) {
    AtsSigState& A = atsSigState();
    EventState& st = gs->evt;
    if (!A.metaValid) return;
    const std::vector<EventTag>& L = st.groups[0];
    const int dir = evWalkDir(st);
    int curId = 0, nextId = 0;
    if (!atsStationIds(gs, curId, nextId)) return;
    auto sel = [&](int i) { return L[static_cast<size_t>(i)].type; };
    auto inUse = [&](int i) { return checkEventListUse(0, i); };
    auto isSig = [&](int i) { return static_cast<unsigned>(sel(i) - 0x24) <= 9u; };
    // SigEventTop: the first signal-class event at / ahead of the group-0 cursor
    int top = st.cursor[0];
    while (inUse(top) && !isSig(top)) top += dir;
    A.sigEventTop = inUse(top) ? top : -1;
    for (int i = 0; i < 64; ++i) { A.rec[i] = AtsSigRec{}; A.rec[i].idx = i; }
    A.atsTop = -1;
    int stations = 0, count = 0, run = 0, firstOfChain = -1;
    for (int p = (A.sigEventTop >= 0 ? A.sigEventTop : top); inUse(p) && stations != 3; p += dir) {
        const int s = sel(p);
        switch (s) {
        case 0x15:
            if (curId != A.meta.tag2[static_cast<size_t>(p)]) ++stations;
            break;
        case 0x17: {   // the end marker of a station: the aspects propagate back from it through the records
            if (count != 0) {
                int seed = 3;
                for (int k = count - 1; k >= 0; --k) {
                    AtsSigRec& r = A.rec[k];
                    if (seed == 0) r.a10 = 0;
                    else if (r.type != 3) { seed = kAtsNextPat[seed + r.type * 5]; r.a10 = seed; }
                    else r.a10 = kAtsChuPat[seed];
                    // 0x1bc9a8: SetSigAnim(slot, mdlno[aspect + type * 5]) with the aspect max(+0xc, +8, +0x10) (5 and 6 -> 4)
                    SetSigAnim(r.idx, kAtsMdlNo[atsAspectMax(r) + r.type * 5]);
                    if (k == 0) break;
                    const AtsSigRec& prev = A.rec[k - 1];
                    if (prev.chain != 1 && seed != 0) seed = kAtsNextPat[(seed - 1) + prev.type * 5];   // 0x1bc9ee: the previous record's chain != 1 and the seed != 0
                }
            } else {
                for (int k = 0; k < 64; ++k) {
                    AtsSigRec& r = A.rec[k];
                    if (r.chain == 0) break;
                    r.a10 = 0;
                    int a = r.ac;
                    if (a < r.a8) a = r.a8;
                    if (a < 0) a = 0;
                    if (static_cast<unsigned>(a - 5) < 2u) a = 4;
                    SetSigAnim(r.idx, kAtsMdlNo[a + r.type * 5]);
                }
            }
            stations = 3;
            break;
        }
        case 0x24: case 0x25: case 0x26: case 0x2a: case 0x2b: case 0x2c: {
            if (count >= 64) break;
            AtsSigRec& r = A.rec[count];
            r.type = (s >= 0x2a) ? s - 0x2a : s - 0x24;
            run = 0;
            r.ev = p;
            r.chain = (s >= 0x2a) ? 2 : -1;
            ++count;
            break;
        }
        case 0x27: case 0x28: case 0x29: {
            if (count >= 64) break;
            AtsSigRec& r = A.rec[count];
            r.type = s - 0x27;
            if (run == 0) { r.chain = -2; firstOfChain = count; }
            else {
                if (run == 1 && firstOfChain >= 0) A.rec[firstOfChain].chain = -3;
                r.chain = -3 - run;
            }
            ++run;
            r.ev = p;
            ++count;
            break;
        }
        case 0x2d: {
            if (count >= 64) break;
            AtsSigRec& r = A.rec[count];
            r.type = 3;
            r.ev = p;
            r.chain = 1;
            ++count;
            break;
        }
        default: break;
        }
    }
    // the chain counters of the 0x2a..0x2c records (state 2): counted back from the last record
    if (count != 0) {
        int c = 0;
        for (int k = count; k >= 1; --k) {
            AtsSigRec& r = A.rec[k - 1];
            if (r.chain == 2) { r.chain = c + 2; ++c; }
            else if (r.chain != 1) c = 0;
        }
    }
    // the leg starts at a stop station that an overtake diagram passes: every signal shows stop until the pass is over; otherwise nothing
    if (atsGetStationStop(gs, curId) == 1) {
        if (checkOverTakeDiaStation() != 0) {
            for (int k = 0; k < 64 && A.rec[k].chain != 0; ++k) {
                A.rec[k].ac = 4;
                if (A.rec[k].chain != 1) break;
            }
            gs->sigChk = -1;
        }
    } else if (gs->sigChk == 1 && A.sigEventTop >= 0) {
        ++A.atsTop;
        A.sigEventTop += dir;
        while (inUse(A.sigEventTop) && !isSig(A.sigEventTop)) A.sigEventTop += dir;
    }
    // the next station is a stop: its departure signal (the first single heisoku record of the next station's section) shows stop until the departure
    if (atsGetStationStop(gs, nextId) == 1) {
        for (int k = 1; k < 64 && A.rec[k].chain != 0; ++k) {
            if (A.rec[k].chain == -1 && A.rec[k].ev >= 0 && A.meta.section[static_cast<size_t>(A.rec[k].ev)] == nextId) {
                A.rec[k].ac = 4;
                if (A.rec[k - 1].chain == 1) A.rec[k - 1].ac = 4;
                break;
            }
        }
    }
    // SetSigAnimData + SetSigAnim of every record
    for (int k = 0; k < 64 && A.rec[k].chain != 0; ++k) {
        const AtsSigRec& r = A.rec[k];
        if (atsSetSigAnimDataHook() != nullptr && r.ev >= 0)
            atsSetSigAnimDataHook()(r.idx, L[static_cast<size_t>(r.ev)].type, A.meta.route[static_cast<size_t>(r.ev)], A.meta.dist[static_cast<size_t>(r.ev)]);
        SetSigAnim(r.idx, kAtsMdlNo[atsAspectMax(r) + r.type * 5]);
    }
    A.throughJsig = 0;
    atsDump(gs, "setSigEventPointTop");
}

// changeStartSignalGo 0x1bcf28: the departure signal (and, while a record is a type-3 chain member, the next ones) is released: +0xc = 0, the lamp follows.
inline void atsChangeStartSignalGo() {
    AtsSigState& A = atsSigState();
    for (int k = 0; k < 64; ++k) {
        AtsSigRec& r = A.rec[k];
        if (r.chain == 0) return;
        r.ac = 0;
        int a = r.a8;
        if (a < 0) a = 0;
        if (a < r.a10) a = r.a10;
        if (static_cast<unsigned>(a - 5) < 2u) a = 4;
        SetSigAnim(r.idx, kAtsMdlNo[a + r.type * 5]);
        if (r.chain != 1) return;
    }
}

// setHeisokuEventFront 0x1bc3f8 / setJyounaiEventFront 0x1bc2a0 (param -1: the silent form of setSigEventFront / the leg start): the front record's aspect
// lowers atsTmp (and posts the ATS speed through setCommonSpeedLim(2)), its badge goes to guide slot 2 and its speed to the next-limit source 2. The Heisoku form
// also raises the lecture hint 0x43 for a non-zero aspect (not ported).
// sound = 0: the silent form (param -1); 1: setHeisokuEventFront(0): PlayKanko_StartSignal for a single heisoku (chain -1), else PlayKanko_HeisokuSignal(chain - 2, aspect);
// 2: setJyounaiEventFront(0): PlayKanko_JonaiSignal(|chain| - 2, aspect) (0x1bc3f8 / 0x1bc2a0 tails).
inline void atsSigEventFrontCommon(GameState* gs, int sound = 0) {
    AtsSigState& A = atsSigState();
    gs->sigChk = 1;
    ++A.atsTop;
    if (A.atsTop < 0 || A.atsTop >= 64) { A.atsTop = std::min(std::max(A.atsTop, 0), 63); }
    const AtsSigRec& r = A.rec[A.atsTop];
    const int a = atsAspectMax(r);
    if (a < gs->atsTmp) {
        gs->atsTmp = a;
        setCommonSpeedLim(2, atsLimitOfAspect(gs, a));   // < 1: -1, 1..3: the line's ATS speed, >= 4: 0 (setCommonSpeedLim writes speedLimits.limAts)
    }
    inGuide(2, kAtsGuideId[r.type & 3] + atsGuideAspect(r));
    flushoffGuide(2);
    setCommonSpeedLimNext(2, atsLimitOfAspect(gs, a));
    if (sound == 1) {
        if (r.chain == -1) PlayKanko_StartSignal(a);
        else PlayKanko_HeisokuSignal(r.chain - 2, a);
    } else if (sound == 2) {
        PlayKanko_JonaiSignal((r.chain < 0 ? -r.chain : r.chain) - 2, a);
    }
}
// setSigEventFront 0x1bcc68 (the port's former impl_setSigEventFront read the test at 0x1bccf0 `lsls r1, r2, #0x16` as a shift by 16: it is 0x16 = 22, so the
// selector 0x2d branch is live).
inline void atsSetSigEventFront(GameState* gs) {
    AtsSigState& A = atsSigState();
    EventState& st = gs->evt;
    if (!A.metaValid) return;
    const std::vector<EventTag>& L = st.groups[0];
    const int dir = evWalkDir(st);
    auto inUse = [&](int i) { return checkEventListUse(0, i); };
    if (!inUse(A.sigEventTop)) return;
    const unsigned d = static_cast<unsigned>(L[static_cast<size_t>(A.sigEventTop)].type - 0x24) & 0xffffu;
    if (d < 10) {
        const unsigned bit = 1u << d;
        if ((bit & 0x1c7u) != 0) {
            atsSigEventFrontCommon(gs);            // setHeisokuEventFront(-1)
        } else if ((bit << 22) & 0x80000000u) {    // selector 0x2d
            gs->sigChk = 1;
            ++A.atsTop;
            if (A.atsTop < 0 || A.atsTop >= 64) A.atsTop = std::min(std::max(A.atsTop, 0), 63);
            const AtsSigRec& r = A.rec[A.atsTop];
            inGuide(2, kAtsGuideId[r.type & 3] + atsGuideAspect(r));
            flushoffGuide(2);
        } else if ((bit & 0x38u) != 0) {
            atsSigEventFrontCommon(gs);            // setJyounaiEventFront(-1)
        }
        if (A.sigEventTop < 0) return;
    }
    A.sigEventTop += dir;
    while (inUse(A.sigEventTop) && static_cast<unsigned>(L[static_cast<size_t>(A.sigEventTop)].type - 0x24) > 9u) A.sigEventTop += dir;
}

// ═══ controlAts 0x1bd220, the per-frame signal part (Ghidra and Binary Ninja read side by side) ══════════════════════════════════════════════════════
// The front trains (getFrontTrainPos 0x1bcfc8) and the passing of the signal events. Checked against the original's atsSig dumps at the first live frame of Chuo 13
// (records 5 / 6: a8 2 / 4), Chuo 17, Osaka 31, Tokaido 44 and 48 (tools/lane/ats_compare.py).
//
// getFrontTrainPos(A, B, k): the leg A -> B at the schedule row stationStatus + 8 + k has a front train when the diagram's signal control row (sigctl_data.h,
// DGF_GameData +0x18) names a schedule offset: the front train runs the schedule of that leg `offset` seconds ahead of the cab (window = GetStartTime(row) - offset ..
// GetArrivalTime(row + 1) - offset, plus the next row's +8 word (< 60) as its dwell at B). It returns the front train's remaining distance to B: a 20 s start ramp
// (flag bit 1: 7.5 m/s over 150 m), a 20 s stop ramp (flag bit 0: 150 m left, 7.5 m/s) and a linear run between; 0.0 while it stands at B, -1.0 when there is none.
inline int atsRunDir(const GameState* gs) { return gs->evStageDir == 0 ? -1 : 1; }   // trEvSetEventDist 0x210060: _RunDir = GetStageDir() == 0 ? -1 : 1
inline const ExtractedSchedule* atsSchedule(const GameState* gs) {
    const char* nm = diagramScheduleName(gs->diagramIndex);
    if (nm == nullptr) return nullptr;
    for (const ExtractedSchedule& es : kLineSchedules)
        if (std::strcmp(es.name, nm) == 0) return &es;
    return nullptr;
}
inline int atsSchedArrival(const ExtractedSchedule& es, int row) {   // GetArrivalTime 0x213604
    const ExtractedScheduleEntry& e = es.entries[row];
    return e.hour * 3600 + e.minute * 60 + e.depSec;
}
inline int atsSchedStart(const ExtractedSchedule& es, int row) {     // GetStartTime 0x2135d4: the arrival plus the row's +8 word for every row but the first
    return atsSchedArrival(es, row) + (row != 0 ? es.entries[row].timeAdjust : 0);
}
inline float atsFrontTrainPosAt(const GameState* gs, float posA, float posB, int dirSign, int k) {
    const int now = gs->currentTime;                  // *getTimeStatus() = game_status + 0x314
    int win[4] = {kSigctlDummy[0], kSigctlDummy[1], kSigctlDummy[2], kSigctlDummy[3]};   // dmy_sigtbl @0x596510
    const ExtractedSchedule* sch = atsSchedule(gs);
    const int diag = gs->diagramIndex;
    const int row = gs->legSeqOffset + gs->activeStation + k;                           // k + stationStatus + 8
    if (sch != nullptr && diag >= 0 && diag < 78 && kSigctlTables[diag].rows != nullptr && row >= 0 && row < kSigctlTables[diag].count && row + 1 < sch->count) {
        const SigctlRow& r = kSigctlTables[diag].rows[row];
        if (r.offset != 0 && (row < 1 || sch->entries[row].timeAdjust < 0x3c)) {
            win[0] = atsSchedStart(*sch, row) - r.offset;
            win[1] = atsSchedArrival(*sch, row + 1) - r.offset;
            int dwell = sch->entries[row + 1].timeAdjust;
            if (dwell > 0x3b) dwell = 0;
            win[2] = dwell;
            win[3] = r.flags;
        }
    }
    if (now >= win[1]) {
        if (win[2] < 1) return -1.0f;                 // arrived, no dwell
        if (win[1] + win[2] <= now) return -1.0f;     // left again
    }
    if (now < win[0]) return -1.0f;                   // not started yet
    float t = static_cast<float>(now - win[0]);
    const float dirF = static_cast<float>(dirSign);
    float T = static_cast<float>(win[1] - win[0]);
    float L = (posB - posA) * dirF;                   // (trStGetStationPos(B) - trStGetStationPos(A)) * _RunDir
    if (t < T) {
        const unsigned b2 = static_cast<unsigned>(win[3]) & 2u;
        if (b2 != 0 && t <= 20.0f) return L - t * 7.5f;
        const unsigned b1 = static_cast<unsigned>(win[3]) & 1u;
        if (b1 != 0 && T - t <= 20.0f) return 150.0f - (t - (T - 20.0f)) * 7.5f;
        float v = L;
        if (b2 != 0) { t = t - 20.0f; T = T - 20.0f; v = L - 150.0f; }
        if (b1 != 0) { T = T - 20.0f; v = v - 150.0f; }
        if (b2 != 0) L = L - 150.0f;
        return L - (v * t) / T;
    }
    return 0.0f;
}

// The station positions of the table's frame (the original's trStGetStationPos of the station IDs A and B).
inline float atsFrontTrainPos(const GameState* gs, int idA, int idB, int k) {
    const AtsSigState& A = atsSigState();
    const int n = static_cast<int>(A.stopPos.size());
    if (n == 0) return -1.0f;
    const float fB = A.stopPos[static_cast<size_t>(std::min(std::max(idB, 0), n - 1))];
    const float fA = A.stopPos[static_cast<size_t>(std::min(std::max(idA, 0), n - 1))];
    return atsFrontTrainPosAt(gs, fA, fB, atsRunDir(gs), k);
}

// checkSignalChange 0x1bc570: the aspect of record i changed from `prev`: the badge of guide slot 2, the next-limit source 2, atsTmp / the limit when it is lower.
inline void atsCheckSignalChange(GameState* gs, int i, int prev) {
    AtsSigState& A = atsSigState();
    const AtsSigRec& r = A.rec[i];
    const int asp = atsAspectMax(r);
    if (prev == asp) return;
    inGuide(2, kAtsGuideId[r.type & 3] + atsGuideAspect(r));
    flushoffGuide(2);
    setCommonSpeedLimNext(2, asp < 1 ? -1.0f : atsLimitOfAspect(gs, asp));
    if (asp < gs->atsTmp && r.chain != 1) {
        gs->atsTmp = asp;
        setCommonSpeedLim(2, atsLimitOfAspect(gs, asp));
    }
    if ((gs->gameCondition & 0x100) == 0 && asp < prev) PlayKanko_HeisokuSignal(0x14, asp);   // -1 < GameCondition << 0x17: bit 8 clear
}

// controlAts, the front train block (GameMode != 2): the aspects the front trains impose (+8) on the records behind them, and the reset when no front train is on the three legs ahead.
inline void atsControlFrontTrains(GameState* gs) {
    AtsSigState& A = atsSigState();
    int cur = 0, next = 0;
    if (!A.metaValid || !atsStationIds(gs, cur, next)) return;
    const int dir = atsRunDir(gs);
    const int endId = A.chainIds.empty() ? 0 : A.chainIds.back();     // trStGetEndStation: the last row of the chain
    bool found = false;      // bVar5 (carried over the three legs)
    bool processed = false;  // bVar4
    for (int k = 0; k < 3; ++k) {
        const int idA = cur + dir * k;
        const int idB = next + dir * k;
        if (idB < 0) break;
        if (dir < 1) { if (idB < endId) break; } else { if (endId < idB) break; }
        const float pos = atsFrontTrainPos(gs, idA, idB, k);
        if (pos == -1.0f) continue;
        int chainRun = 0;   // iVar7: the type-3 (chain 1) records just before the match
        int i = 0;
        bool b1;
        for (;;) {
            if (i == 0x40) { b1 = true; break; }
            const AtsSigRec& r = A.rec[i];
            if (r.chain == 0) { b1 = i >= 1; break; }
            const int sec = (r.ev >= 0 && static_cast<size_t>(r.ev) < A.meta.section.size()) ? A.meta.section[static_cast<size_t>(r.ev)] : -1;
            if (idA == sec) {
                if (r.chain == 1) {
                    ++chainRun;
                } else {
                    const float endDist = (r.ev >= 0 && static_cast<size_t>(r.ev) < A.meta.endDist.size()) ? A.meta.endDist[static_cast<size_t>(r.ev)] : 0.0f;   // EVENT_TAG +0x1c
                    if (endDist <= pos) { i -= chainRun; found = true; b1 = i > 0; break; }
                    chainRun = 0;
                }
            } else if (idB == sec) {
                found = true; b1 = i > 0; break;
            }
            ++i;
        }
        if (b1 && found) {
            int j = i - 1;
            int seed = 4;
            while (j >= 0 && j < 64) {
                AtsSigRec& r = A.rec[j];
                const int prev = atsAspectMax(r);      // the aspect before the front train's input
                if (seed == 0) r.a8 = 0;
                else if (r.type != 3) { seed = kAtsNextPat[seed + r.type * 5]; r.a8 = seed; }
                else r.a8 = kAtsChuPat[seed];
                if (j == A.atsTop && gs->sigChk == 1) atsCheckSignalChange(gs, j, prev);
                SetSigAnim(r.idx, kAtsMdlNo[atsAspectMax(r) + r.type * 5]);
                if (j == 0) break;
                --j;
                if (A.rec[j].chain != 1 && seed != 0) seed = kAtsNextPat[A.rec[j].type * 5 + seed - 1];
            }
            processed = true;
        }
    }
    if (!processed) {
        for (int i = 0; i < 64; ++i) {
            AtsSigRec& r = A.rec[i];
            if (r.chain == 0) break;
            int prev = r.ac;                      // the aspect with the OLD +8 (the original reads it before clearing it)
            if (prev < r.a8) prev = r.a8;
            if (prev < r.a10) prev = r.a10;
            if (static_cast<unsigned>(prev - 5) < 2u) prev = 4;
            r.a8 = 0;
            if (i == A.atsTop && gs->sigChk == 1) atsCheckSignalChange(gs, i, prev);
            SetSigAnim(r.idx, kAtsMdlNo[atsAspectMax(r) + r.type * 5]);
        }
    }
}

// DGF_ATS_RECORDS (default on, =0 opts out): the ATS signal handlers and controlAts' per-frame signal part run on the atsSig records like the original; off, the
// kind-based approximation of the earlier port stands (setHeisokuEvent / setJyounaiEvent read the aspect from the event kind).
inline bool atsRecordsKnob() {
    static const bool on = knobDefaultOn("DGF_ATS_RECORDS");
    return on;
}

// setHeisokuEvent 0x1bcd99 / setJyounaiEvent 0x1bce41 (Ghidra and Binary Ninja read): the event at the signal is passed. The restriction comes from the record atsTop
// stands on (the announce, setHeisokuEventFront(0), moved atsTop onto it): atsChk = 1, atsTmp = its aspect, the ATS speed posted as source 2; a clear aspect (0)
// takes the guide badge away. Returns false when the records are not live (no signal table, ATC line) so that the caller keeps the kind-based form.
inline bool atsRecordHandler(GameState* gs, bool jyounai) {
    AtsSigState& A = atsSigState();
    if (!atsRecordsKnob() || !A.metaValid || A.atsTop < 0 || A.atsTop >= 64) return false;
    const AtsSigRec& r = A.rec[A.atsTop];
    gs->sigChk = 0;
    gs->atsCTm = 0;
    if (!jyounai || r.a10 != 6) {
        gs->atsChk = 1;
        const int asp = atsAspectMax(r);     // max(+0xc, +8, +0x10), 5 and 6 = stop (atsTmp 4, limit 0)
        gs->atsTmp = asp;
        setCommonSpeedLim(2, atsLimitOfAspect(gs, asp));
        if (gs->atsTmp == 0) outGuide(2);
    }
    if (gs->atsHit != 2) off_seAts();
    return true;
}

// controlAts, the passing block (sigChk neither 1 nor -1): checkTriggerPass(0, SigEventTop, getJudgeDist()) announces the next signal ahead one judge distance
// early: setHeisokuEventFront(0) / setJyounaiEventFront(0) (selectors 0x24..0x26, 0x2a..0x2c / 0x27..0x29) or the join signal (0x2d: badge and tone), then
// SigEventTop steps to the next signal-class event. checkTriggerPass 0x1bb5bc: the projected position (_RunPos + lookahead * _RunDir) has passed the event, and when
// the next station is a stop the event's section must have been reached (_NowSection = the station the cab stands at: section <= it forward, it <= section backward).
// checkTriggerPass 0x1bb5bc, the section half: with the next station a stop, the event of group-0 index `idx` fires only once its section (EVENT_TAG +0x04, the
// ATS meta of trEvSetEventDist) has been reached: section <= the station the cab stands at forward, the reverse otherwise (the same test as the signal pass below).
inline bool atsTriggerSectionOk(GameState* gs, int idx) {
    const AtsSigState& A = atsSigState();
    int cur = 0, next = 0;
    if (!atsStationIds(gs, cur, next)) return true;
    if (atsGetStationStop(gs, next) != 1) return true;
    const int sec = (idx >= 0 && static_cast<size_t>(idx) < A.meta.section.size()) ? A.meta.section[static_cast<size_t>(idx)] : 0;
    return atsRunDir(gs) > 0 ? sec <= cur : cur <= sec;
}
inline void atsControlSigPass(GameState* gs) {
    AtsSigState& A = atsSigState();
    if (gs->sigChk == 1 || gs->sigChk == -1) return;
    EventState& st = gs->evt;
    const std::vector<EventTag>& L = st.groups[0];
    if (!checkEventListUse(0, A.sigEventTop)) return;
    const EventTag& e = L[static_cast<size_t>(A.sigEventTop)];
    const int dir = evWalkDir(st);
    const float look = judgeDistanceForTier(judgeProfile(gs->diaStatus20), gs->diaDiffTier);   // getJudgeDist 0x1c5fa0
    const float f = runPos() + look * static_cast<float>(dir);
    const int absPassed = evLookPassedAbs(gs, e, look);
    if (absPassed >= 0) { if (!absPassed) return; }
    else if (dir > 0 ? !(e.pos < f) : !(f < e.pos)) return;
    int cur = 0, next = 0;
    if (!atsStationIds(gs, cur, next)) return;
    if (atsGetStationStop(gs, next) == 1) {
        const int sec = (static_cast<size_t>(A.sigEventTop) < A.meta.section.size()) ? A.meta.section[static_cast<size_t>(A.sigEventTop)] : 0;
        if (atsRunDir(gs) > 0 ? !(sec <= cur) : !(cur <= sec)) return;
    }
    auto inUse = [&](int i) { return checkEventListUse(0, i); };
    const unsigned d = static_cast<unsigned>(e.type - 0x24) & 0xffffu;
    bool stepped = true;
    if (d < 10) {
        const unsigned bit = 1u << d;
        if ((bit & 0x1c7u) != 0) {
            atsSigEventFrontCommon(gs, 1);                 // setHeisokuEventFront(0)
        } else if ((bit & 0x200u) != 0) {                  // 0x2d: the join signal
            gs->sigChk = 1;
            ++A.atsTop;
            if (A.atsTop < 0 || A.atsTop >= 64) A.atsTop = std::min(std::max(A.atsTop, 0), 63);
            const AtsSigRec& r = A.rec[A.atsTop];
            inGuide(2, kAtsGuideId[r.type & 3] + atsGuideAspect(r));
            flushoffGuide(2);
            PlayKanko_HeisokuSignal(0x14, atsAspectMax(r));
        } else if ((bit & 0x38u) != 0) {
            atsSigEventFrontCommon(gs, 2);                 // setJyounaiEventFront(0)
        }
        if (A.sigEventTop < 0) stepped = false;
    }
    if (!stepped) return;
    A.sigEventTop += dir;
    while (inUse(A.sigEventTop) && static_cast<unsigned>(L[static_cast<size_t>(A.sigEventTop)].type - 0x24) > 9u) A.sigEventTop += dir;
}

// DGF_ATS_PROBE=t1,t2,... (debug, default off): at the first live frame (mapstart_DoorClose) evaluate the front trains of the leg's records at the given game clocks (seconds
// of day) and print one [atsdump] "probe" block each (tools/lane/ats_compare.py ... probe IDX): the a8 inputs are a function of the clock and the record list alone, so the
// original's atsSig dumps at its captures (same clock, same records) check getFrontTrainPos and the record logic without driving to the position. The records are restored.
inline void atsProbeClocks(GameState* gs) {
    const char* pr = std::getenv("DGF_ATS_PROBE");
    if (pr == nullptr || !atsSigState().metaValid) return;
    AtsSigState& A = atsSigState();
    AtsSigRec keep[64];
    for (int i = 0; i < 64; ++i) keep[i] = A.rec[i];
    const int savedTime = gs->currentTime, savedTmp = gs->atsTmp;
    for (const char* c = pr; *c != '\0';) {
        char* e = nullptr;
        const long t = std::strtol(c, &e, 10);
        if (e == c) break;
        gs->currentTime = static_cast<int>(t);
        atsControlFrontTrains(gs);
        atsDump(gs, "probe");
        for (int i = 0; i < 64; ++i) A.rec[i].a8 = 0;
        c = (*e == ',') ? e + 1 : e;
    }
    for (int i = 0; i < 64; ++i) A.rec[i] = keep[i];
    gs->currentTime = savedTime;
    gs->atsTmp = savedTmp;
}

// The per-frame record work of controlAts 0x1bd220 (called from GameLoop::frame right before controlAtsStep, the enforcement half): skipped while GameCondition & 0x302; the
// front train block runs outside the conductor mode (getGameMode() != 2).
inline void atsRecordsFrame(GameState& s) {
    AtsSigState& A = atsSigState();
    if (!atsRecordsKnob() || !A.metaValid) return;
    if ((s.gameConditionBk & 0x302) != 0) return;
    if (static_cast<int>(s.gameMode) != 2) atsControlFrontTrains(&s);
    if (s.mainMapMode == MainMapMode::Run) atsControlSigPass(&s);   // the Start mode (departure intro) only runs the front trains: the first signal is announced by mapstart_DoorClose's setSigEventFront
    if (evDumpOn()) {   // DGF_EVENT_DUMP=1: one [atsdump] block whenever a record's aspect inputs, atsTop or atsTmp change (the register comparison against the original's dumps)
        static unsigned long long last = 0;
        unsigned long long h = 1469598103934665603ull;
        for (int i = 0; i < 64 && A.rec[i].chain != 0; ++i) {
            h = (h ^ static_cast<unsigned>(A.rec[i].a8)) * 1099511628211ull;
            h = (h ^ static_cast<unsigned>(A.rec[i].ac)) * 1099511628211ull;
            h = (h ^ static_cast<unsigned>(A.rec[i].a10)) * 1099511628211ull;
        }
        h = (h ^ static_cast<unsigned>(A.atsTop + 2)) * 1099511628211ull;
        h = (h ^ static_cast<unsigned>(s.atsTmp + 2)) * 1099511628211ull;
        h = (h ^ static_cast<unsigned>(s.sigChk + 2)) * 1099511628211ull;
        if (h != last) { last = h; atsDump(&s, "change"); }
    }
}

// controlAtc 0x1baa4c, the buffer half (the speed / overspeed half is physics.h impl_controlAtc, which runs right after): the ranking of the sign slots behind the front
// trains of the next three legs, the fallback that frees every slot when there is none, and the announce of the next sign (b_Frm). See the block above atcBuf.
inline void atcAnnounceFrame(GameState& s) {
    GameState* gs = &s;
    AtcBufState& B = atcBuf();
    atc_detail::indexWorld = B.active;
    if (!B.active) return;
    if (evDumpOn()) {   // DGF_EVENT_DUMP=1: the ATC registers whenever one changes (the original's captures read lim / atc / limn: orig_route_multi.sh captures.jsonl "pre")
        static int lastSign = 99; static float lastNext = -1.0f, lastCom = -1.0f, lastAtc = -1.0f;
        if (gs->atcSign != lastSign || gs->train.comLimNext != lastNext || gs->train.comLim != lastCom || gs->train.comAtc != lastAtc) {
            lastSign = gs->atcSign; lastNext = gs->train.comLimNext; lastCom = gs->train.comLim; lastAtc = gs->train.comAtc;
            std::fprintf(stderr, "[atcstate] t=%d runPos=%.1f atcSign=%d comLim=%.0f comAtc=%.0f comLimNext=%.0f limNext=%.0f/%.0f/%.0f bFrm=%d top=%d\n", gs->currentTime,
                         static_cast<double>(runPos()), gs->atcSign, static_cast<double>(gs->train.comLim), static_cast<double>(gs->train.comAtc), static_cast<double>(gs->train.comLimNext),
                         static_cast<double>(gs->limNext[0]), static_cast<double>(gs->limNext[1]), static_cast<double>(gs->limNext[2]), B.bFrm, gs->evt.atcTop);
        }
    }
    if (gs->atcSign == 8 || (gs->gameCondition & 0x102) != 0) return;   // controlAtc: atcSign 8 = no ATC, GameCondition & 0x102
    if ((gs->gameCondition & 0x200) != 0) return;
    EventState& st = gs->evt;
    const std::vector<EventTag>& L = st.groups[0];
    const std::vector<float>& P = gs->runStationSeqPos;
    const int endId = static_cast<int>(P.size()) - 1;
    const int cur = gs->activeStation;
    // the announce of the event at group-0 index ev: its sign index clamped by its slot value, the guide badge and the next limit (source 1)
    auto announce = [&](int ev, bool flushIfCurrent) {
        const int sign = L[static_cast<size_t>(ev)].type - 0x4e;
        int idx = atcBufRank(ev, sign);
        if (idx < 0) idx = 0;
        if (idx > 7) idx = 7;
        inGuide(2, kAtcGuideType[idx]);
        if (flushIfCurrent && gs->atcSign == idx) flushoffGuide(2);
        setCommonSpeedLimNext(1, kAtcSpeedTable[idx]);
        if (evDumpOn()) std::fprintf(stderr, "[atcann] t=%d runPos=%.1f ev=%d pos=%.1f sign=%d rank-idx=%d next=%.0f atcSign=%d\n", gs->currentTime, static_cast<double>(runPos()),
                                     ev, static_cast<double>(L[static_cast<size_t>(ev)].pos), sign, idx, static_cast<double>(kAtcSpeedTable[idx]), gs->atcSign);
    };
    bool anyLeg = false;   // bVar11
    const bool rankFront = !(gs->runReverse || st.posReversed) || atcReverseRankKnob();   // the reverse runs: every slot stays free (value 7), see atcReverseKnob
    if (static_cast<int>(gs->gameMode) != 2) {
        for (int k = 0; k < 3 && rankFront; ++k) {
            const int idA = cur + k, idB = cur + 1 + k;     // stationStatus +0x18 / +0x1c plus _RunDir * k (_RunDir = 1)
            if (idB < 0) break;
            if (endId < idB) break;                        // trStGetEndStation
            const float pos = atsFrontTrainPosAt(gs, P[static_cast<size_t>(idA)], P[static_cast<size_t>(idB)], 1, k);
            if (pos == -1.0f) continue;
            int slot = -1;                                  // iVar5: the last slot behind the front train
            bool skip = false;
            for (int i = 0;; ++i) {
                if (i == 64) { slot = 0x3f; break; }
                const int ev = B.ev[i];
                bool stop = ev < 0;
                if (!stop) {
                    const int sec = B.section[static_cast<size_t>(ev)];
                    if (sec == idA) { if (B.endDist[static_cast<size_t>(ev)] <= pos) stop = true; }
                    else if (sec == idB) stop = true;
                }
                if (stop) { if (i == 0) skip = true; else slot = i - 1; break; }
            }
            if (skip) continue;
            int rank = 0;
            for (int i = slot; i >= 0; --i) {
                const int ev = B.ev[i];
                const int old = B.val[i];
                B.val[i] = rank;
                if (ev >= 0 && ev == st.atcTop && old != rank && B.bFrm == -1) announce(ev, true);
                if (rank < 7) ++rank;
            }
            anyLeg = true;
            if (evDumpOn()) {   // DGF_EVENT_DUMP=1: the front train of the leg and the ranks it gave (printed when they change)
                static int lastSlot = -2, lastK = -2; static float lastPos = -9.0f;
                if (slot != lastSlot || k != lastK || std::fabs(pos - lastPos) > 100.0f) {
                    lastSlot = slot; lastK = k; lastPos = pos;
                    std::fprintf(stderr, "[atcrank] t=%d runPos=%.1f cur=%d k=%d front pos=%.1f lastSlot=%d | slot:ev@pos(sign,rank,sec,endDist)", gs->currentTime, static_cast<double>(runPos()), cur, k,
                                 static_cast<double>(pos), slot);
                    for (int i = 0; i < 14 && B.ev[i] >= 0; ++i)
                        std::fprintf(stderr, " %d:%d@%.0f(%d,%d,%d,%.0f)", i, B.ev[i], static_cast<double>(L[static_cast<size_t>(B.ev[i])].pos), L[static_cast<size_t>(B.ev[i])].type - 0x4e, B.val[i],
                                     B.section[static_cast<size_t>(B.ev[i])], static_cast<double>(B.endDist[static_cast<size_t>(B.ev[i])]));
                    std::fprintf(stderr, "\n");
                }
            }
        }
        if (!anyLeg) {   // no front train on the three legs: every slot is free again (value 7)
            for (int i = 63; i >= 0; --i) {
                const int ev = B.ev[i];
                const int old = B.val[i];
                B.val[i] = 7;
                if (ev >= 0 && ev == st.atcTop && old != 7 && B.bFrm == -1) announce(ev, true);
            }
        }
    }
    if (B.bFrm >= 0) {
        if (B.bFrm == 0) {
            // checkTriggerPass(0, atcEventTop, getJudgeDist()): the projected position has passed the event; with a stop as the next station the event's section must be reached
            const int top = st.atcTop;
            if (checkEventListUse(0, top)) {
                const EventTag& e = L[static_cast<size_t>(top)];
                const float look = judgeDistanceForTier(judgeProfile(gs->diaStatus20), gs->diaDiffTier);   // getJudgeDist 0x1c5fa0
                const int absPassed = evLookPassedAbs(gs, e, look);
                bool pass = absPassed >= 0 ? (absPassed != 0) : (e.pos < runPos() + look);
                if (pass) {
                    const int nextRow = cur + 1;
                    const bool nextStops = nextRow >= static_cast<int>(gs->runStationSeqMode.size()) || gs->runStationSeqMode[static_cast<size_t>(nextRow)] != 0;
                    if (nextStops && !(B.section[static_cast<size_t>(top)] <= cur)) pass = false;
                }
                if (pass) {
                    int idx = atcBufRank(top, e.type - 0x4e);
                    if (idx < 0) idx = 0;
                    if (idx > 7) idx = 7;
                    if (gs->atcSign != idx) {
                        inGuide(2, kAtcGuideType[idx]);
                        setCommonSpeedLimNext(1, kAtcSpeedTable[idx]);
                        if (evDumpOn()) std::fprintf(stderr, "[atcann] t=%d runPos=%.1f lookahead ev=%d pos=%.1f idx=%d next=%.0f atcSign=%d\n", gs->currentTime, static_cast<double>(runPos()), top,
                                                     static_cast<double>(e.pos), idx, static_cast<double>(kAtcSpeedTable[idx]), gs->atcSign);
                    }
                    B.bFrm = -1;
                }
            }
        } else {
            --B.bFrm;
        }
    }
}

// The original's forward walk from {base, 0.0} (RilGetRoutePosDistForword, BN 0x209104 / Ghidra 0x209104): the absolute
// start meters of every route on the walk. The hop is the run's _CurrentPoint (cp): cp 0 = Alt0 (link +0x20, edge
// +0x44); cp > 0 = the PointPack forward mask bit cp-1 (set -> Alt0, clear -> Alt1), as in the run-path rebuild
// (main.cpp). Accumulation is float32 in the original's order: acc = (acc + (pointCount-1)*1.25f) + edge, where
// 1.25f is the 0x3fa00000 constant of RilGetRoutePosDistForword. Routes off the walk stay -1.
inline std::vector<float> originFrameStarts(const MapData& lineMap, int base, int cp) {
    std::vector<float> start(lineMap.routeTable.count, -1.0f);
    std::vector<uint8_t> seen(lineMap.routeTable.count, 0);
    float acc = 0.0f;
    int cur = base;
    while (cur >= 0 && static_cast<size_t>(cur) < lineMap.routeTable.count && !seen[static_cast<size_t>(cur)]) {
        seen[static_cast<size_t>(cur)] = 1;
        start[static_cast<size_t>(cur)] = acc;
        const RouteTableEntry& e = lineMap.routeTable.entries[static_cast<size_t>(cur)];
        const float len = static_cast<float>(e.pointCount - 1) * 1.25f;
        int nxt = e.forwardLinkAlt0;
        float edge = e.cantDivA;
        if (cp != 0) {
            const uint32_t mask = lineMap.pointPack[static_cast<size_t>(cur)].forwardBranchMask;
            if (((mask >> (static_cast<unsigned>(cp - 1) & 31u)) & 1u) == 0u) {
                nxt = e.forwardLinkAlt1;
                edge = e.cantDivB;
            }
        }
        if (nxt < 0) break;
        acc = (acc + len) + edge;
        cur = nxt;
    }
    return start;
}

// setEventTag 0x1c1f69 + trEvInitMainEventGrpTable 0x1c18e4 + searchEvent
// 0x1bb3ac. Call once per run (original: setEvent()). Returns the number of
// eligible normalized events.
inline int build() {
    GameState* gs = nativeGameSession();
    if (!gs) return 0;
    EventState& st = gs->evt;
    st = EventState{};
    atsRecordsHook() = &atsRecordsFrame;   // controlAts' record half (front trains, signal passing), called by the frame before controlAtsStep
    atcAnnounceHook() = &atcAnnounceFrame; // controlAtc's buffer half (the sign ranking, the announce), called before impl_controlAtc
    atcBuf() = AtcBufState{};              // a new run: atcSigBuf empty
    st.runStartChain = gs->runStartAbs;
    evtsysSetStationCount(gs);
    if (!gs->route.binding || !gs->route.binding->lineMap) return 0;
    const MapData& lineMap = *gs->route.binding->lineMap;
    // The chain-meter index is finalized once per map load in the original
    // (main's routeLineMap.buildChainMeterIndex()); the binding view is
    // const, but the finalize is a pure, idempotent cache fill on the
    // externally-owned map, so fill it here when the loader skipped it.
    if (lineMap.routeChainMeter.empty())
        const_cast<MapData&>(lineMap).buildChainMeterIndex();

    // Knob-on frame (DGF_EVENT_FRAME=orig): the origin walk from the base route and the run start's absolute meters.
    // Needs a keyed start on a loop line whose start route lies on that walk; otherwise the master path runs.
    gs->evFrameOn = false;
    bool frameOrig = eventFrameOrigKnob() && (gs->loopLength > 0.0f || gs->evPtp) && gs->evStartRoute >= 0 &&
                     lineMap.routeTable.baseStartRoute >= 0;
    std::vector<float> originStarts;
    if (frameOrig) {
        originStarts = originFrameStarts(lineMap, lineMap.routeTable.baseStartRoute, gs->evCurrentPoint);
        frameOrig = gs->evStartRoute < static_cast<int>(originStarts.size()) &&
                    originStarts[static_cast<size_t>(gs->evStartRoute)] >= 0.0f;
    }
    gs->evFrameOn = frameOrig;
    if (frameOrig) {
        gs->evAbsStart = originStarts[static_cast<size_t>(gs->evStartRoute)] + gs->evStartDist;
        st.runStartChain = gs->evAbsStart;        // the event base (t.pos = absolute - base); the navi POSBASE sum uses it
        // After a segment change (changeLoadMap 0x1ee3a8 readMode 2 / 1 -> setEvent 0x1ed7c8) the list is that of the new map and starts at the seat of the
        // cab; the run's travel metres continue (train.runDist is cumulative in the port), so the list is shifted by the metres already travelled.
        if (gs->evSegBase != 0.0f) st.runStartChain -= ((gs->evPtp && gs->evStageDir == 0) ? -1.0f : 1.0f) * gs->evSegBase;
        if (evDumpOn())
            std::fprintf(stderr, "[evframe] base=%d cp=%d start=(%d,%.5f) absStart=%.6f runStartAbs=%.3f\n",
                         lineMap.routeTable.baseStartRoute, gs->evCurrentPoint, gs->evStartRoute,
                         gs->evStartDist, gs->evAbsStart, gs->runStartAbs);
    }

    st.monotoneCursor = false;
    st.posReversed = false;
    const bool primeOn = frameOrig && evPrimeKnob();   // DGF_EVENT_PRIME: keep the behind-start records
    std::vector<EventTag> behind;
    evPrimePendingSign() = -1;                         // a new run clears an unflushed priming
    for (const RailTrigEntry& r : lineMap.eventTable.entries) {
        if (r.routeID < 0) break;                 // terminator
        if (r.eventGate != 0) continue;           // normalized-path gate
        // Position space: Yamanote runs live in the route-2 chain space
        // (the locked 29-station chain, loopLength > 0). Point-to-point
        // lines (loopLength == 0) run in the universal rail space, where
        // the route-2 walk would DROP 62-99% of each map's events (chain
        // coverage TOK 17%, OSA 6%, CHU 1%) and place the rest in the
        // wrong coordinate system — the rail resolver (map_data.h) covers
        // every route at the same positions the itinerary uses.
        const bool railSpace = (gs->loopLength <= 0.0f);
        float m;
        if (frameOrig) {
            // The original's own list membership: only records on the origin walk (Alt0 from the base route).
            // trEvInitMainEventTable 0x1c1adc also keeps only the events of the stage direction (line direction == (GetStageDir() == 1)) and
            // the direction-free selector 0. The Yamanote B walks carry no event of the other direction (event_list_probe --dirstat: 0 dropped
            // for diagram 1), so the filter runs on the point-to-point maps only, where every station and sign exists once per direction.
            if (gs->evPtp && !(r.lineDirection == (gs->evStageDir == 1 ? 1 : 0) || r.selector == 0)) continue;
            const int rid = r.routeID;
            if (rid >= static_cast<int>(originStarts.size()) || originStarts[static_cast<size_t>(rid)] < 0.0f)
                continue;
            m = r.dist + originStarts[static_cast<size_t>(rid)];   // (dist - 0.0) + acc, RilGetRoutePosDistForword
        } else {
            m = railSpace
                ? railPositionAt(lineMap, r.routeID, r.dist)
                : chainMetersAt(const_cast<MapData&>(lineMap), r.routeID, r.dist);
            if (m < 0.0f) continue;
        }
        EventTag t;
        std::memset(&t, 0, sizeof t);
        t.pos = m - st.runStartChain;             // RilGetRoutePosDistForword (knob-on: minus the run start)
        // A reverse run (stage direction 0, _RunDir -1) meets the events of the list from its end: the distance ahead is the start minus the position.
        if (frameOrig && gs->evPtp && gs->evStageDir == 0) t.pos = st.runStartChain - m;
        if (frameOrig) evTagSetPosAbs(t, m);   // EVENT_TAG +0x18 of the original: the absolute walk position (see evTagPosAbs)
        t.type = r.selector;
        t.auxTriggerId = r.auxTriggerId;
        t.lineDirection = r.lineDirection;   // default-reached; read only under DGF_TAIKOU_SIDE_SRC
        t.sourcePtr = static_cast<int32_t>(reinterpret_cast<uintptr_t>(&r) & 0xffffffffu);
        t.eventDispatchClass = -1;
        t.eventDispatchId = -1;
        t.sectionIndexOrUse = 0;
        if (frameOrig) {
            if (evDumpOn())
                std::fprintf(stderr, "[evdump] rec=%d route=%d dist=%.4f sel=%d abs=%.4f pos=%.4f kept=%d\n",
                             static_cast<int>(&r - lineMap.eventTable.entries.data()), r.routeID, r.dist,
                             r.selector, m, t.pos, t.pos >= 0.0f ? 1 : 0);
            // Behind the run start: passed at the start and not listed (the master list holds none of these).
            if (t.pos < gs->evSegBase) {
                if (primeOn) behind.push_back(t);  // listed (dispatch-inert) for the priming and the navi walk
                continue;
            }
        }
        st.normalized.push_back(t);
    }
    // The reversed frame's flag (the same condition the t.pos reversal above used).
    st.posReversed = frameOrig && gs->evPtp && gs->evStageDir == 0;
    // The limit-end pairing pass of trEvInitMainEventTable (see pairLimitEnds) runs on the MAIN list before any group is derived from it: the walk is in run order over the
    // position-sorted list (the behind-start records of the priming included; the group lists below sort the same way, stable). An unpaired limit-end becomes type 0x436, which
    // no group table lists; the master list (st.normalized, read by the autorun) carries the retyped entry too.
    if (evPairKnob()) {
        std::vector<EventTag*> order;
        if (primeOn)
            for (EventTag& t : behind)
                if (t.type >= 0x35 && t.type <= 0x4e) order.push_back(&t);
        for (EventTag& t : st.normalized)
            if (t.type >= 0x35 && t.type <= 0x4e) order.push_back(&t);
        std::stable_sort(order.begin(), order.end(), [](const EventTag* a, const EventTag* b) { return a->pos < b->pos; });
        if (evWalkDir(st) < 0) std::reverse(order.begin(), order.end());   // _EventListBottom backwards for _RunDir <= 0
        const int n = pairLimitEnds(order, evDumpOn());
        if (evDumpOn()) std::fprintf(stderr, "[evpair] %d limit-end(s) retyped to 0x436 of %d limit events\n", n, static_cast<int>(order.size()));
    }
    // Knob-on + prime: the group lists also hold the behind-start records (they sort first by their negative pos).
    std::vector<EventTag> listSrc;
    if (primeOn) {
        listSrc = behind;
        listSrc.insert(listSrc.end(), st.normalized.begin(), st.normalized.end());
    }
    const std::vector<EventTag>& groupSrc = primeOn ? listSrc : st.normalized;
    for (int g = 0; g < 4; ++g) {
        for (const EventTag& t : groupSrc) {
            const int id = selectorToId(g, t.type);
            if (id < 0) continue;                 // searchEvent membership
            EventTag c = t;
            c.eventDispatchClass = g;
            c.eventDispatchId = id;
            // Behind the run start: passed before the start, never dispatched (class/id -1 = no handler).
            if (primeOn && t.pos < 0.0f) { c.eventDispatchClass = -1; c.eventDispatchId = -1; }
            st.groups[g].push_back(c);
        }
        // Position order (the original lists follow route-walk order; the
        // authoring order of RAIL_TRIGs is not chain order for every band).
        std::stable_sort(st.groups[g].begin(), st.groups[g].end(),
                         [](const EventTag& a, const EventTag& b) {
                             return a.pos < b.pos;
                         });
        EventTag term;
        std::memset(&term, 0, sizeof term);
        term.sectionIndexOrUse = -1;              // list sentinel
        st.groups[g].push_back(term);
        st.groupCount[g] = static_cast<int>(st.groups[g].size()) - 1;
    }
    // Band cursors (setRoofEventPointTop / setAtcEventPointTop equivalents).
    // The roof cursor starts on the ENTRY side: the next fire must turn the
    // rain OFF (a 0xb7 exit at the cursor would flip the run-start weather
    // state), so seed it at the first entry-class roof-band event.
    st.roofTop = st.spdTop = st.atcTop = -1;
    for (int i = 0; i < st.groupCount[2]; ++i) {
        if (primeOn && st.groups[2][i].pos < 0.0f) continue;
        const int sel = st.groups[2][i].type;
        if (sel >= 0xb4 && sel < 0xb8) {
            if (sel != 0xb7) { st.roofTop = i; break; }
        }
    }
    for (int i = 0; i < st.groupCount[0]; ++i) {
        if (primeOn && st.groups[0][i].pos < 0.0f) continue;
        const int sel = st.groups[0][i].type;
        if (sel >= 0x4f && sel <= 0x55) { st.atcTop = i; break; }
    }
    if (primeOn) {
        // The cursors start on the first entry at or ahead of the run start (master's index 0), not on the
        // behind-start records; the original's group-0 cursor at run start is the atcEventTop of the priming.
        for (int g = 0; g < 4; ++g) {
            int first = 0;
            while (first < st.groupCount[g] && st.groups[g][static_cast<size_t>(first)].pos < 0.0f) ++first;
            st.cursor[g] = st.backCursor[g] = first;
        }
        // DGF_EVENT_RING=1 (A/B knob, default off) keeps the legacy 'ring pointer' that re-fires every passed event once per pass.
        st.monotoneCursor = std::getenv("DGF_EVENT_RING") == nullptr;   // the original's forward-only cursor (EventState::monotoneCursor)
        evPrimePendingSpd() = {0, 0};
        evSpdAnnCursor() = -1;
        // setEventFuncTblPos 0x1bb711 (initMapStationStop / initMapStationNext) runs initCommonSpeedLim 0x1bdbe4 before the set*PointTop scans: every limit
        // source, comLim / comLimNext / comAtc and the ATC sign are cleared, speedLimit = 0x1a, b_Frm = 0. Without it the boot values (the Yamanote 65 km/h
        // posted limit) stayed on the HUD of every run that has no limit event behind its start (Chuo 13, Tokaido 44: "制限 65 km" and the limit pie where
        // the original shows no posted limit).
        initCommonSpeedLim();
        evPrimeActive() = true;
        primeAtcAtStart(gs);
        primeSpeedAtStart(gs);
        primeSectionSEAtStart(gs);
        evPrimeActive() = false;
        // setEventFuncTblPos 0x1bb711: initSignal, then setSigEventPointTop builds the signal records of the leg (the ATS lines: the Yamanote ATC maps ship none).
        atsInitSignal(gs);
        atsComputeMeta(gs);
        gs->nowSection = 0;
        evtsysSetNowSection(gs);   // trStInitMainStation 0x210780 -> trStSetMainStationEvent: _NowSection = the station the run starts at
        atsSetSigEventPointTop(gs);
    }
    for (int g = 0; g < 4; ++g) MakeStationEvent(g);
    st.built = true;
    return static_cast<int>(st.normalized.size());
}

// setEventFuncTblPos 0x1bb711 at the start of a later leg (initMapStationStop -> setEventFuncTblPos: the lookahead scanners of every group restart at the
// re-seated cab). The first leg's priming is build(). Here: initCommonSpeedLim, the ATC and posted-limit priming over the events behind the cursor, the
// signal records of the new leg. The group cursors keep their (monotone) positions: the re-seat moves the cab by the stop error only.
inline int legStartReseat(GameState* gs);   // defined after primeRoofAtPass below
inline void primeRoofAtPass(GameState* gs);
inline void legStartPrime(GameState* gs) {
    if (!gs || !gs->evt.built || !evPrimeKnob() || !gs->evFrameOn) return;
    const int reseated = legStartReseat(gs);   // the event cursors a stop-line overrun left AHEAD of the new leg's seat go back to it (trStSetMainStationEvent 0x20e870)
    // initMapStationStop 0x1e75c0 calls setEventFuncTblPos 0x1bb72c (Ghidra: setSpeedEventPointTop, setHornEventPointTop, setSigEventPointTop, setAtcEventPointTop,
    // setFrontSectionSE, setRoofEventPointTop, GetTeitsuTeisokuEventTop, setDeadLineEventPointTop), NOT initEventFunc 0x1bb711 (initCommonSpeedLim, initHornEvent,
    // initSectionEvent, initSignal, InitTeitsuTeisokuEvent: no caller on the leg path, the map-load family). The port ran initCommonSpeedLim and initSignal here, so a leg >= 2
    // started with atsChk 0 / sigChk 0 where the original keeps the words of the leg before (Tokaido 44 timeline: atschk 1 from the first signal of leg 1 through the leg change
    // and the whole of leg 2, sigchk 0; the port read 0 until the first signal of leg 2, 2 800 ticks). DGF_LEG_INITSIGNAL=1 restores the two calls.
    evtsysSetNowSection(gs);   // changeStation(0/2, N) -> changeLoadMap -> trStInitMainStation 0x210780 -> trStSetMainStationEvent: _NowSection = the station the leg starts at
    static const bool legInit = std::getenv("DGF_LEG_INITSIGNAL") != nullptr;
    if (legInit) initCommonSpeedLim();
    evSpdAnnCursor() = -1;
    evPrimePendingSpd() = {0, 0};
    evPrimePendingSign() = -1;
    evPrimeActive() = true;
    primeAtcAtStart(gs);
    primeSpeedAtStart(gs);
    evPrimeActive() = false;
    if (legInit) atsInitSignal(gs);
    atsSetSigEventPointTop(gs);
    // setEventFuncTblPos's section-SE and roof scanners (setFrontSectionSE 0x1bbe60, setRoofEventPointTop 0x1bb9cc: the tunnel flag, the rail tap category and the tap reference position
    // `kRefPos` (setRailTapSE 0x1bbd14: gamese_lowerneeds+0x2c = _RunPos while frontChk == 1), rail type / side wind facts and the roof band cursor of the seat), in the order of the original.
    // setEventFuncTblPos runs them at EVERY leg start (initMapStationStop 0x1e75c0; Ghidra and Binary Ninja agree: setFrontSectionSE is called unconditionally, there is no moved-cursor
    // test). The port ran them only where a cursor moved (`reseated != 0`): at the leg-2 start of Yamanote 01 the tap reference stayed at the branch-point stamp of leg 1 (58.756 m), so the
    // rail-tap variant draw (controlRailTapSe 0x1df280: soundRand(3) = getRand(3), the shared libc stream) fell 4.79 m late (run 5.80 m instead of 1.014 m) and every 25 m after it
    // 44 .. 137 ticks off: original rand.log of swf_y01_s1, leg 2: the extra draw at the runs 1.014, 26.03, 51.40, 76.46, 101.44 m (j 1517, 1917, 2119, 2273, 2403 of the leg).
    // DGF_LEG_SECTION_SE=0 restores the moved-cursor condition.
    static const bool sectionSeAlways = knobDefaultOn("DGF_LEG_SECTION_SE");
    if (reseated != 0 || sectionSeAlways) {
        evPrimeActive() = true;
        primeSectionSEAtStart(gs);
        evPrimeActive() = false;
        primeRoofAtPass(gs);
    }
}

// setEventFuncTblPos 0x1bb72c at a NON-STOP station pass (eventPassLine 0x1be958 -> changeStation(1, ..) 0x1e7a04 -> trStThroughMainStation + initMapStationNext 0x1e7660 ->
// setEventFuncTblPos; Ghidra decompile, and measured: the Chuo 23 natural-drive timeline of 2026-11-12 shows the 1.7 kgf/t tunnel resistance (TunnelRegist 0x1ba524:
// coefficient * 1.7 = 0.00092 km/h per tick at the 201 series' coefficient 1) from the tick after the pass at 6 358.8 m to the 0xb7 exit trigger at 6 368.4 m, where the
// nearest 0xb4/0xb5 behind the pass is the 6 061.6 m entry of a tunnel that ended at 6 129 m: setFrontSectionSE sees only the SOUND list (no 0xb7 in it) and sets the tunnel
// flag; setRoofEventPointTop, which runs after it, only clears it when the nearest roof tag BEHIND is a 0xb7 (here the 0xb6 canopy at 6 355 m is: flag stays, the 0xb7 at 6 373.6 m
// clears it)). The re-prime of the roof band: setRoofEventPointTop 0x1bb9cc (Ghidra decompile): walk BACKWARD from the effect cursor over in-use tags; the list exhausted or a
// 0xb7 = outside (flag 0, OnFallRain when the weather is rainy, OffTrainLight); a 0xb4..0xb6 = inside (OffFallRain, OnTrainLight unless 0xb6; the flag is left alone); then the
// roof cursor steps forward to the next 0xb4..0xb7 tag.
// DGF_EVENT_PASS_SKIP (default on, =0 opts out): the frame of a non-stop station pass skips checkEventFunc(0..3) (trEvCheckEventI 0x1c1fb4: `if (eventPassLine() == 1) return;`).
inline bool eventPassSkipKnob() {
    static const bool on = knobDefaultOn("DGF_EVENT_PASS_SKIP");
    return on;
}
// DGF_EVENT_STEP1 (default on, =0 opts out): the head cursor of checkEventFunc advances only through checkEventFunc_sub, one event per frame. The original's third pass of checkEventFunc walks
// the separate _Event*Point1000 cursors (0x6d3120..0x6d312c, read by nothing else) with the +0xc word of the handler tables, which is 0 in all 0x55 + 0x1a + 0x13 + 0x66 rows (read from the ELF at
// 0x595690 / 0x595be0 / 0x595d80 / 0x595eb0): it never touches the head cursor. The port's version moved the head cursor past every handler-less event behind the train in one frame.
inline bool eventStep1Knob() {
    static const bool on = knobDefaultOn("DGF_EVENT_STEP1");
    return on;
}
inline bool passPrimeEnabled() {   // DGF_PASS_PRIME=0 opts out (the pre-2026-11-12 behaviour: a pass re-primed nothing)
    static const bool on = [] { const char* e = std::getenv("DGF_PASS_PRIME"); return !(e && e[0] == '0'); }();
    return on;
}
inline void primeRoofAtPass(GameState* gs) {
    EventState& st = gs->evt;
    const int dir = st.posReversed ? 1 : ((runDirFloat() < 0.0f) ? -1 : 1);
    int p = st.cursor[2];
    bool outside = true;
    for (;;) {
        p -= dir;
        if (!checkEventListUse(2, p)) break;
        const int sel = st.groups[2][static_cast<size_t>(p)].type;
        if (sel >= 0xb4 && sel <= 0xb6) {
            if (wea::rainMeta > 1) OffFallRain();
            if (sel != 0xb6) OnTrainLight();
            outside = false;
            break;
        }
        if (sel == 0xb7) break;
    }
    if (outside) {
        setTunnelFlg(0);
        if (wea::rainMeta > 1) OnFallRain();
        OffTrainLight();
    }
    int idx = st.cursor[2];
    while (checkEventListUse(2, idx)) {
        const int sel = st.groups[2][static_cast<size_t>(idx)].type;
        if (sel >= 0xb4 && sel <= 0xb7) break;
        idx += dir;
    }
    st.roofTop = checkEventListUse(2, idx) ? idx : -1;
}
// The event cursors at the start of a later leg (stop start). changeStation(0 / 2, N) -> changeLoadMap -> trStInitMainStation 0x210780 seats the cab at the station's stop position (_RunPos = _StartPos,
// _RunDist = 0) and calls trStSetMainStationEvent 0x20e870 (Ghidra and Binary Ninja agree) which SETS all four cursors (_EventGamePoint / _EventSoundPoint / _EventEffectPoint / _EventTaikouPoint, the generic
// _EventPoint, each with its Back twin) from the station's pointer record: the first tag at or ahead of the station's anchor (MakeStationEvent 0x20e564: the first list entry whose +0x18 position is not behind
// the station's tag). The port's cursors are forward-only, so after a leg that ended in a stop-line overrun (the ATS stop of Chuo 13 leg 3: the train stopped 188 m beyond the next leg's seat, inside the
// 6 569.3 m dark tunnel) the cursors of the new leg stayed beyond the tags between the seat and the overrun point, and those tags never fired again: the original's tunnel entry (0xb5, setSideWindSE 0x1bbdd8
// -> setTunnelFlg(1)) 107 m after the seat set the tunnel flag at the tick 3896 of the leg (the timeline's speed step 0.0351982 -> 0.0361176 km/h per tick = TunnelRegist 0x1ba524, coefficient 1 * 1.7 kgf/t), the
// port's stayed 0 for the 420 m of the tunnel and the speed ran away (0.05 -> 8.9 km/h by the stop, the ATS stop 21 ticks early). Here: every head and tail cursor that stands AHEAD of the seat's
// first-ahead tag in travel order is moved back to it (never forward: a stop short of the seat keeps the port's cursor, which is what every validated leg of the natural-drive holds does), `seat` = the
// run metres of the leg's start, the tail at the seat minus the train length like checkEventFunc. Returns the number of cursors moved; DGF_LEG_EVRESEAT=0 opts out.
inline int legStartReseat(GameState* gs) {
    static const bool on = knobDefaultOn("DGF_LEG_EVRESEAT");
    if (!on || !gs || !gs->evt.built || !gs->evt.monotoneCursor) return 0;
    EventState& st = gs->evt;
    const bool revFrame = st.posReversed;
    const float dir = (gs->train.runDir < 0.0f) ? -1.0f : 1.0f;
    const int listDir = revFrame ? 1 : static_cast<int>(dir);
    const float seat = gs->runPos;
    const float backPos = seat - gs->stationTrainLen * (revFrame ? 1.0f : dir);
    int moved = 0;
    for (int g = 0; g < 4; ++g) {
        const std::vector<EventTag>& L = st.groups[static_cast<size_t>(g)];
        // the first tag, in travel order, that is not behind `pos` (the head of the list for a forward walk, its last entry for a backward one)
        auto firstAhead = [&](float pos) {
            int i = listDir > 0 ? 0 : st.groupCount[g] - 1;
            while (checkEventListUse(g, i)) {
                const float tp = L[static_cast<size_t>(i)].pos;
                if (listDir > 0 ? !(tp < pos) : !(tp > pos)) break;
                i += listDir;
            }
            return i;
        };
        const int head = firstAhead(seat);
        const int tail = firstAhead(backPos);
        if ((head - st.cursor[g]) * listDir < 0 || (tail - st.backCursor[g]) * listDir < 0) {
            std::fprintf(stderr, "[evreseat] group %d seat=%.3f head %d -> %d tail %d -> %d\n", g, static_cast<double>(seat), st.cursor[g], (head - st.cursor[g]) * listDir < 0 ? head : st.cursor[g],
                         st.backCursor[g], (tail - st.backCursor[g]) * listDir < 0 ? tail : st.backCursor[g]);
            if ((head - st.cursor[g]) * listDir < 0) { st.cursor[g] = head; ++moved; }
            if ((tail - st.backCursor[g]) * listDir < 0) { st.backCursor[g] = tail; ++moved; }
        }
    }
    return moved;
}
// setSigEventPointTop 0x1bc740 is the third scanner of setEventFuncTblPos: the signal records of the three stations ahead are rebuilt at the pass (the Chuo 23 timeline's `atstop` column steps 3 -> 0 at the
// tick of the pass at 6 358.8 m, then 0 -> 1 at the next signal), and when the NEXT station is a stop its departure signal is set to stop (+0xc = 4). initSignal 0x1bc6d8 and initCommonSpeedLim 0x1bdbe4 are NOT in
// setEventFuncTblPos (Ghidra: initSignal's only caller is initEventFunc 0x1bb710, which initMapMainBefore and endMapFunc call), so the ATS state words (atsTmp, atsChk, ...) and the posted limits stay as they are at a pass.
// The port built the records once at the leg start, which cannot reach a stop four stations away (setSigEventPointTop stops at the third station delimiter): Tokaido 45 shows the red lamp of Takatsuki's
// departure signal on the navi strip 187 m before the stop in the original, the port had no record for it.
inline void passStationPrime(GameState* gs) {
    if (!gs || !gs->evt.built || !evPrimeKnob() || !gs->evFrameOn) return;
    // eventPassLine 0x1be958 -> changeStation(1, ..) -> trStThroughMainStation 0x210b40 -> trStSetMainStationEvent: _NowSection = the passed station, and trEvCheckEventI returns before
    // checkEventFunc(0..3) of that frame (eventPassLine == 1): the port's pass step runs at the end of the sim frame, so the next frame's event pass is the original's pass frame.
    evtsysSetNowSection(gs);
    if (gs->evt.sectionsValid && eventPassSkipKnob()) gs->evt.passSkipNext = true;
    if (!passPrimeEnabled()) return;
    // setEventFuncTblPos 0x1bb72c, in its order: setSpeedEventPointTop, setHornEventPointTop, setSigEventPointTop, setAtcEventPointTop, setFrontSectionSE, setRoofEventPointTop,
    // GetTeitsuTeisokuEventTop, setDeadLineEventPointTop. The speed scanner (0x1bdfd8: b_Frm = 0, the nearest limit event behind the cursor applied again with frontChk = 1 -> b_Frm 0x78, spdEventTop
    // forward to the next limit-class event) and the ATC scanner (0x1baf28: the nearest ATC sign behind, atcEventTop and the atcSigBuf fill, b_Frm = 0) are the leg-start priming functions
    // (legStartPrime): DGF_PASS_SCAN (default on, =0 opts out). GetTeitsuTeisokuEventTop 0x1c1005 is teitsuArmTop (run at every station-key change). Not ported: the horn scanner (the port's horn is dispatch based, no hornEventTop; setHornEventPointTop 0x1bb794) and the dead-line
    // scanner (setDeadLineEventPointTop 0x1be9cc; eventDeadLine 0x1bea59 is a stub; selector 0x17 occurs only in the Chuo 23 list, at the route end: local/research/event_system_2026-11-12.md section 3).
    static const bool passScan = knobDefaultOn("DGF_PASS_SCAN");
    if (passScan) {
        evSpdAnnCursor() = -1;
        evPrimePendingSpd() = {0, 0};
        evPrimePendingSign() = -1;
        gs->bFrm = 0;            // setSpeedEventPointTop's first statement (b_Frm = 0)
        evPrimeActive() = true;
        primeSpeedAtStart(gs);   // setSpeedEventPointTop
        evPrimeActive() = false;
    }
    atsSetSigEventPointTop(gs);  // setSigEventPointTop 0x1bc740 (no initSignal: see above)
    if (passScan) {
        evPrimeActive() = true;
        primeAtcAtStart(gs);     // setAtcEventPointTop
        evPrimeActive() = false;
    }
    evPrimeActive() = true;
    primeSectionSEAtStart(gs);   // setFrontSectionSE 0x1bbe60
    evPrimeActive() = false;
    primeRoofAtPass(gs);         // setRoofEventPointTop 0x1bb9cc (the tail of setEventFuncTblPos's chain after setFrontSectionSE)
}

// The seat of a Continue (endMapFunc 0x1e7adc case 2 -> changeStation(0, N) -> changeLoadMap -> trStInitMainStation 0x210780 -> trStSetMainStationEvent 0x20e870
// (Ghidra and Binary Ninja agree): the event cursors of EVERY list are SET from the seat station's record (_EventGamePoint / _EventSoundPoint / _EventEffectPoint /
// _EventTaikouPoint and the generic _EventPoint, each with its Back twin), so the tags behind the seat never fire; setEventFuncTblPos (initMapStationStop) then primes
// the limit / ATC / signal / section-SE state by scanning BACKWARD from those cursors (legStartPrime). The port rebuilds the event lists at the run start (cursors on the
// first tag at or ahead of run metre 0) and then teleports the cab to the seat: every tag behind the seat fired one per frame in the new leg's intro, among them the
// stale 0xb8 (setWideView: the judged flag, stationStat+0x28) of the stop before - the judged flag was up again in the first frames of the continued leg and a
// second Game Over in it seated the NEXT stop - and the priming walked back from a cursor at the run start. This moves the head and tail cursor of the four lists
// (game / sound / effect / taikou: groups 0..3) past the tags the seat has reached without firing them, and applies the NEAREST changeBgEvent (effect group,
// 0xbf..0xc1) behind the seat once (the background a run that drove there has; applyBackground = false for a segment change, whose run goes on in the background it has: Map_Change /
// setMapData 0x1ed7e8 end in trStInitMainStation(stationStat+0x18) -> trStSetMainStationEvent, no background tag is read). `seatPos` = the run metres of the seat.
inline void skipEffectEventsBehind(GameState* gs, float seatPos, bool applyBackground = true) {
    if (!gs || !gs->evt.built || !gs->evt.monotoneCursor) return;
    EventState& st = gs->evt;
    const bool revFrame = st.posReversed;
    const float dir = (gs->train.runDir < 0.0f) ? -1.0f : 1.0f;
    const int listDir = revFrame ? 1 : static_cast<int>(dir);
    const float len = gs->stationTrainLen;   // trainLen 0x6ec178 (setStationTrainLen), not the camera's trainLen
    auto reached = [&](const EventTag& p, float pos) {   // checkEventFunc_sub's "reached" test (the opposite of its early return 0)
        return revFrame ? (pos >= p.pos) : (dir > 0.0f ? (pos >= p.pos) : (p.pos >= pos));
    };
    for (int group = 0; group < 4; ++group) {
        int idx = st.cursor[group];
        int lastBg = -1;
        while (checkEventListUse(group, idx) && reached(st.groups[group][static_cast<size_t>(idx)], seatPos)) {
            if (applyBackground && group == 2 && st.groups[group][static_cast<size_t>(idx)].type >= 0xbf && st.groups[group][static_cast<size_t>(idx)].type <= 0xc1) lastBg = idx;
            idx += listDir;
        }
        st.cursor[group] = idx;
        int bidx = st.backCursor[group];
        const float backPos = seatPos - len * (revFrame ? 1.0f : dir);   // the reversed frame counts travelled metres: the tail is `len` BEHIND the head on that axis
        while (checkEventListUse(group, bidx) && reached(st.groups[group][static_cast<size_t>(bidx)], backPos)) bidx += listDir;
        st.backCursor[group] = bidx;
        if (lastBg >= 0) {
            const EventTag& e = st.groups[group][static_cast<size_t>(lastBg)];
            if (e.eventDispatchClass == group && e.eventDispatchId >= 0 && e.eventDispatchId < kHandlerCount[group] && kHandlers[group][e.eventDispatchId])
                kHandlers[group][e.eventDispatchId](const_cast<EventTag*>(&e));
        }
    }
    // setEventFuncTblPos 0x1bb711 (initMapStationStop) also runs the sound group's member setFrontSectionSE 0x1bbe60 from the sound cursor just set: the level-crossing
    // lookahead and the running-noise facts (rail tap, rail type, side wind) of the entries behind it. (legStartPrime does the game group's three.)
    evPrimeActive() = true;
    primeSectionSEAtStart(gs);
    evPrimeActive() = false;
}

inline void evtsysSetStationCount(GameState* gs) {
    if (!gs) return;
    gs->evt.stationCount = gs->stationChainCount;
    for (int k = 0; k < 32; ++k)
        for (int g = 0; g < 4; ++g) gs->evt.stationEvents[k][g] = -1;
}

// ── Dispatch (checkEventFunc_sub 0x1bb129 / checkEventFunc 0x1bb3f5) ───────
// Scan hook: fires the type handler when position/section gates pass.
// Returns 1 = passed (cursor advance). The tables' +8 back-scan hooks are
// null in the shipped build, so one path serves both directions.
inline int checkEventFunc_sub(int scanMode, int group, int& idx, float pos, float posA = 0.0f, bool useAbs = false) {
    GameState* gs = nativeGameSession();
    if (!gs || !checkEventListUse(group, idx)) return 0;
    const EventTag& p = gs->evt.groups[group][idx];
    const int sec = p.sectionIndexOrUse;
    if (sec < 0) return 0;
    const float dir = runDirFloat();
    // The reversed event frame (point-to-point stage direction 0): the lists are ordered ascending
    // distance-ahead (t.pos = runStartChain - m) and runPos counts travelled metres, so "reached" is
    // p.pos <= pos regardless of _RunDir and the cursor walks the list head-first (the same
    // ascending-distance order the original's RunDir-signed walk meets its absolute-ordered list in).
    const bool revFrame = gs->evt.posReversed;
    const int listDir = revFrame ? 1 : static_cast<int>(dir);
    // checkEventFunc_sub 0x1bb128's position test: an event beyond the position returns 0 (forward `pos < event`, backward `event < pos`). In the original's absolute float32 frame when the port
    // has it (EventState::absFrame: evRunPosAbs / evTagPosAbs), else in the port's relative frame.
    auto notReached = [&]() {
        if (useAbs) {
            const float ta = evTagPosAbs(p);
            return (gs->evStageDir == 0) ? (ta < posA) : (posA < ta);
        }
        return revFrame ? (pos < p.pos) : (dir > 0.0f ? (pos < p.pos) : (p.pos < pos));
    };
    // The section gate (checkEventFunc_sub 0x1bb128, the group's gate word `param_5` = CSWTCH.4466 @0x425278 = {0, 1, 1, 0}; `param_5 == 0` = gated): the game (0) and taikou (3) groups, in the head
    // AND the tail scan; the sound and effect groups are never gated. The comparison follows the ORIGINAL's _RunDir (-1 for stage direction 0, whose sections count down), not the port's list order.
    if (gs->evt.sectionsValid && (group == 0 || group == 3)) {
        const int origDir = (gs->evStageDir == 0) ? -1 : 1;
        if (origDir < 0) { if (sec < nowSection()) return 0; }
        else            { if (nowSection() < sec) return 0; }
    }
    if (scanMode == 0) {
        if (gs->evt.monotoneCursor) {
            // checkEventFunc_sub 0x1bb128: an event not reached yet returns 0 with the cursor UNCHANGED.
            if (notReached()) return 0;
        } else if (pos < p.pos) {
            // The cursor is a ring pointer: it walks on even when the
            // event is still ahead of the run position (the fire stays
            // gated). The list sentinel wraps it back to the head at the
            // top of the next frame, so each pass re-reads every event
            // with pos <= runPos — the steady state after a full pass is
            // "last fired limit-band event with pos <= runPos".
            idx += listDir;
            return 0;
        }
    } else {
        if (notReached()) return 0;
    }
    // The tail scan runs the +8 word of the handler tables (checkEventFunc_sub 0x1bb128: param_1 == 0 -> +4, else +8). Every +8 word of the four tables is 0 (read from the ELF:
    // eventGameTypeFunc 0x595690, eventSoundTypeFunc 0x595be0, eventEffectTypeFunc 0x595d80, eventTaikouTypeFunc 0x595eb0), so the tail scan only advances the cursor, in every
    // group. The port fired the FORWARD handler of the sound and taikou groups on the tail pass (a calibration made while the tail position was 1101004800 m behind in a leg 1,
    // so the pass never ran, and exactly the head position in a leg >= 2 after clearCameraLib zeroed the train length, where the pass fired every event the leg before had
    // left behind it at the leg start: the branch point flag of Yamanote 01 leg 2, the whole sound list at the intro of a reverse run). DGF_TAIL_SCAN_FIRE=1 restores it.
    static const bool tailFire = std::getenv("DGF_TAIL_SCAN_FIRE") != nullptr;
    if (gs->evt.monotoneCursor && scanMode == 1 && (group == 0 || group == 2 || !tailFire)) {
        // The back cursor (the train's tail) fires table +8, which is zero for every game-group entry (eventGameTypeFunc 0x595690,
        // read from memory): it only advances. The forward cursor alone fires the handlers, once per event.
        // The effect group (eventEffectTypeFunc 0x595d80, 18 records of {selector, +4 forward, +8 back, +c}) is the same: every +8 word is 0 (read from the
        // binary), so checkEventFunc_sub 0x1bb128 with the back scan (arg1 != 0) only advances there too. The port fired the FORWARD handler on the tail pass: the
        // 0xb8 / 0xb9 wide-view tags (setWideView) ran a second time one train length (227 m) after the head - at the stop, and at the next leg's re-seat, where the
        // stale 0xb8 raised the judged flag (stationStat+0x28) again, so a Continue in the new leg's intro seated the NEXT station instead of the leg's start (the
        // original's goj2 poll: st28 stays 0 through the leg). The sound (0x595be0) and taikou (0x595eb0) tables also have no +8 handler in the binary; their
        // tail pass still fires here (not changed: rail-tap / side-wind sound and the passing-train chain were calibrated with it).
        idx += listDir;
        return 1;
    }
    const int cls = p.eventDispatchClass;
    const int id  = p.eventDispatchId;
    int (*fn)(EventTag*) = nullptr;
    if (cls >= 0 && cls < 4 && id >= 0 && id < kHandlerCount[cls]) {
        fn = kHandlers[cls][id];
        if (fn) {
            {
                static const bool fireTrace = std::getenv("DGF_EVFIRE_TRACE") != nullptr;   // diagnostic, default off: every sound-group handler fire (scan mode, list index, tag position)
                if (fireTrace && cls == 1 && p.type == 0x82)
                    std::fprintf(stderr, "[evfire] scan=%d group=%d idx=%d sel=%#x tagPos=%.3f pos=%.3f dir=%.0f revFrame=%d mono=%d sec=%d nowSec=%d\n", scanMode, group, idx, p.type,
                                 static_cast<double>(p.pos), static_cast<double>(pos), static_cast<double>(dir), revFrame ? 1 : 0, gs->evt.monotoneCursor ? 1 : 0, sec,
                                 nowSection());
            }
            if ((p.type == 0xb8 || p.type == 0xb9) && std::getenv("DGF_CLOCK_TRACE"))   // diagnostic (default off): who hands the wide-view tags over (scan mode 0 = the head cursor, 1 = the tail's)
                std::fprintf(stderr, "[wide] dispatch scan=%d group=%d idx=%d sel=%#x tagPos=%.3f runPos=%.3f\n", scanMode, group, idx, p.type, static_cast<double>(p.pos),
                             static_cast<double>(pos));
            if (fn(const_cast<EventTag*>(&p)) != 0) return 1;   // keep cursor
        }
    }
    if (!fn && cls == 3) {
        // Taikou-class events (0xd2..0x130): the rows without a live
        // handler seat fire the passing config when they match a static
        // Taikou chain record — makeTaikouList's (+0x04 selector,
        // +0x30 aux) match (BLOCK_G), consumed as the passing state.
        const TaikouTable* tt =
            taikouTableForDiagramName(gs->taikouDiagramTitle);
        if (tt) {
            const TaikouRecord* r = taikouMatch(tt, p.type,
                                                static_cast<uint32_t>(p.auxTriggerId));
            if (r) taikouFireEvent(*gs, *r, p.lineDirection);
        }
    }
    idx += listDir;                                               // advance
    return 1;
}

// checkEventFunc(group) — cursor walk + dispatch, verbatim semantics.
inline void checkEventFunc(int group) {
    GameState* gs = nativeGameSession();
    if (!gs || group < 0 || group > 3) return;
    EventState& st = gs->evt;
    const float pos = runPos();
    const float len = setStationTrainLen(-1.0f);
    // checkEventFunc 0x1bb3f4: the tail scan runs at _RunPos - trainLen * _RunDir. The reversed event frame counts travelled metres (t.pos = distance ahead of the start,
    // runPos increasing), where the tail is `len` behind the head whatever _RunDir is.
    const float backPos = pos - len * (st.posReversed ? 1.0f : runDirFloat());

    int& cur = st.cursor[group];
    if (!st.monotoneCursor && !checkEventListUse(group, cur)) cur = 0;
    // the original's frame: _RunPos = _StopPos - DistStop (absolute, float32) and the tail at _RunPos - trainLen * _RunDir (checkEventFunc 0x1bb3f4)
    float posA = 0.0f, backA = 0.0f;
    const bool useAbs = evRunPosAbs(gs, posA);
    if (useAbs) backA = posA - len * ((gs->evStageDir == 0) ? -1.0f : 1.0f);
    checkEventFunc_sub(0, group, cur, pos, posA, useAbs);
    checkEventFunc_sub(1, group, st.backCursor[group], backPos, backA, useAbs);
    if (!st.monotoneCursor && !checkEventListUse(group, cur)) cur = 0;

    if (st.monotoneCursor && eventStep1Knob()) return;   // the third pass works on the dead *Point1000 cursor (see eventStep1Knob)
    if (!checkEventListUse(group, cur)) return;
    const EventTag& first = st.groups[group][cur];
    if (runDirFloat() < 0.0f && !st.posReversed) {
        if (first.pos <= pos) return;
    } else if (pos <= first.pos) {
        return;
    }
    int idx = cur;
    for (;;) {
        const EventTag& p = st.groups[group][idx];
        const int id = p.eventDispatchId;
        if (id >= 0 && id < kHandlerCount[group] && kHandlers[group][id]) break;
        idx += (runDirFloat() < 0.0f && !st.posReversed) ? -1 : 1;
        if (!checkEventListUse(group, idx)) break;
    }
    st.cursor[group] = idx;
}
// Pass-line trigger check: does the authored station-band event (selector
// 2 or 0x15 — group 0, the same stream setEventFuncTblPos uses) sit at the
// given position? This is the eventPassLine SELECTOR gate (0x1be958: the
// station must be a pass-through AND carry the scripted trigger to step
// the schedule cursor).
inline int passLineTriggerAt(const GameState& gs, float pos) {
    if (!gs.evt.built) return 0;
    const EventState& st = gs.evt;
    for (int i = 0; i < st.groupCount[0]; ++i) {
        const EventTag& p = st.groups[0][i];
        if (p.pos < pos - 2.0f) continue;   // behind the station
        if (p.pos > pos + 2.0f) return 0;   // no event AT the station
        return (p.type == 2 || p.type == 0x15) ? 1 : 0;
    }
    return 0;
}

// eventPassLine 0x1be958 — non-stop-station pass-through gate: return 1
// when the train has already passed the next authored station, that
// station is a mode-0 pass-through (getStationStop()==0), and a
// selector-2/0x15 station-band trigger sits at that position — the
// condition under which the original calls changeStation(1, key) to step
// the schedule cursor. The Run frame applies the step (activeStation
// advance); this is the pure gate.
inline int eventPassLine(GameState* gs) {
    if (!gs || gs->runStationSeqPos.empty()) return 0;
    if (gs->distNext <= 0.0f) {
        const int next = gs->activeStation + 1;
        if (next >= 0 &&
            next < static_cast<int>(gs->runStationSeqKeys.size()) &&
            next < static_cast<int>(gs->runStationSeqMode.size()) &&
            gs->runStationSeqMode[next] == 0) {
            return passLineTriggerAt(*gs, gs->runStationSeqPos[next]);
        }
    }
    return 0;
}

// trEvCheckEventI 0x1c1fb5 — per-frame scan/advance pass.
inline void evtCheck(GameState* gs) {
    if (!gs || !gs->evt.built) return;
    evPrimeFlush(gs);   // DGF_EVENT_PRIME only (the pending sign is -1 otherwise)
    if (gs->startSignalRequest) {   // mapstart_DoorClose 0x1e98b8: changeStartSignalGo(); setSigEventFront();
        if (!evGuideKnob()) {
            gs->startSignalRequest = false;
        } else {
            atsChangeStartSignalGo();   // idempotent
            // the original's HUD is up at this point (inGameSp ran just before); here its guide slot may still be waiting for the deferred HUD entry: keep the
            // request until slot 2 is active (inGuide ignores a slot that is not)
            const int st2 = gs->signalGuide.state[2];
            if (st2 >= 1 && st2 <= 4) { atsSetSigEventFront(gs); gs->startSignalRequest = false; atsDump(gs, "mapstart_DoorClose"); atsProbeClocks(gs); }
        }
    }
    // commonMapFunc 0x1e777c: trEvCheckEventI (the group scans) first, controlEventFunc 0x1bb754 (controlSpeedLimit first) after it in the same frame: the handler of a limit event sets b_Frm = 0x1e and
    // controlSpeedLimit counts it down in that frame. The port ran the announce before the scans (one tick longer pause: Chuo 23 comlimn 4 ticks). DGF_EVT_SPD_ORDER=0 opts out.
    static const bool spdAfter = knobDefaultOn("DGF_EVT_SPD_ORDER");
    if (!spdAfter && evGuideKnob()) evControlSpeedLimit(gs);
    if ((gs->gameCondition & 0x1400u) == 0) {   // pause-class bits
        eventPassLine(gs);
        if (gs->evt.passSkipNext) {
            gs->evt.passSkipNext = false;   // the pass frame: eventPassLine == 1 returns before checkEventFunc(0..3)
        } else {
            checkEventFunc(0);
            checkEventFunc(1);
            checkEventFunc(2);
            checkEventFunc(3);
        }
    }
    if (spdAfter && evGuideKnob()) evControlSpeedLimit(gs);
}

// ── controlRoofEvent 0x1bba94 ──────────────────────────────────────────────
// checkTriggerPassNonstop 0x1bb6a1 — position-crossing gate (index world).
// The reversed event frame (point-to-point stage direction 0): the group-2 list is ordered ascending
// distance-ahead and runPos counts travelled metres, so the lookahead measures runPos + look on that
// axis and the gate/cursor follow the list order — the same ascending-distance encounter order the
// original's _RunDir-signed walk meets its absolute-ordered list in (the 55d5edf1 law).
inline int checkTriggerPassNonstop(int group, int idx, float lookahead) {
    GameState* gs = nativeGameSession();
    if (!gs || !checkEventListUse(group, idx)) return 0;
    const EventTag& p = gs->evt.groups[group][idx];
    float a = 0.0f;
    if (evRunPosAbs(gs, a)) {   // the original's frame: `_RunPos + lookahead * _RunDir` against EVENT_TAG +0x18, both absolute float32
        const float od = (gs->evStageDir == 0) ? -1.0f : 1.0f;
        const float fa = a + lookahead * od;
        const float ta = evTagPosAbs(p);
        if (od < 0.0f) { if (ta <= fa) return 0; }
        else if (fa <= ta) return 0;
        return 1;
    }
    const float dir = gs->evt.posReversed ? 1.0f : runDirFloat();
    const float f = runPos() + lookahead * dir;
    if (dir < 0.0f) {
        if (p.pos <= f) return 0;
    } else if (f <= p.pos) {
        return 0;
    }
    return 1;
}

// controlRoofEvent — tunnel entry/exit; owns weather + exterior lights.
inline void controlRoofEvent() {
    GameState* gs = nativeGameSession();
    if (!gs || !gs->evt.built) return;
    if ((gs->gameCondition & 0x102u) != 0) return;
    EventState& st = gs->evt;
    const float look = std::fabs(gs->train.runMove) * 20.0f;
    if (!checkTriggerPassNonstop(2, st.roofTop, look)) return;
    const EventTag& p = gs->evt.groups[2][st.roofTop];
    if (p.type == 0xb7) {
        setTunnelFlg(0);
        if (wea::rainMeta > 1) OnFallRain();
        OffTrainLight();
    } else {
        if (wea::rainMeta > 1) OffFallRain();
        if (p.type != 0xb6) OnTrainLight();
    }
    int idx = st.roofTop;
    const int walkDir = st.posReversed ? 1 : ((runDirFloat() < 0.0f) ? -1 : 1);
    idx += walkDir;
    while (checkEventListUse(2, idx)) {
        const int sel = gs->evt.groups[2][idx].type;
        if (sel >= 0xb4 && sel < 0xb8) break;
        idx += walkDir;
    }
    st.roofTop = checkEventListUse(2, idx) ? idx : -1;
}

// ── MakeStationEvent 0x20e565 — per-station next-event anchors ─────────────
inline void MakeStationEvent(int group) {
    GameState* gs = nativeGameSession();
    if (!gs || !gs->evt.built || group < 0 || group > 3) return;
    EventState& st = gs->evt;
    for (int k = 0; k < st.stationCount; ++k) {
        const float anchor = gs->stationChainPos[k] - st.runStartChain;
        int best = -1;
        for (int i = 0; i < st.groupCount[group]; ++i) {
            if (st.groups[group][i].pos >= anchor) { best = i; break; }
        }
        st.stationEvents[k][group] = best;
    }
}

// ── Teitsu Teisoku checkpoint evaluator (BLOCK_F_SCORE.md F3) ─────────────
// 0x1c1089 CheckTeitsuTeisokuEvent() — the route-checkpoint challenge:
// per-diagram chains of {tt_flg, station_key, dist_m, target} records
// (teitu_teisokutbl_dia 0x425a40, 1,370 records / 53 chains, extracted in
// teitsu_data.h). Per-station arming walks the chain for the current
// station; the evaluator arms at the NaviDist window and judges at the
// point: TT_Flg 0 = time challenge (judgePassTime, bonus 0x10-0x12),
// 1 = speed challenge (judgePassSpeed, bonus 0xd-0xf, target km/h),
// 2 = speed-belt corridor (judgePassSpeedBelt, bonus 0x13+count). Calling
// convention: no-arg entry (native name) drives the singleton session.
inline int teitsuPassError(const GameState& gs, const TeitsuRecord& rec) {
    // Text-book port of getDispData(±2) (0x1d9c54): TT_Flg==1 passes
    // |current speed − target| (km/h); TT_Flg==0 passes the projected
    // arrival-vs-target offset in seconds — expected arrival = now +
    // TeitsusokuDist / speed, target = scheduled station time + rec.target.
    const float kmh = gs.train.speedKmh();
    if (rec.ttFlg == 1) {
        return static_cast<int>(kmh < 0.f ? -kmh : kmh) - rec.target;
    }
    const float secondsToPoint =
        (kmh > 1.0f) ? gs.teitsusokuDist * 3.6f / kmh : 0.0f;
    const int projected = static_cast<int>(gs.currentTime + secondsToPoint);
    // getDispData(0): TargetTime = GetStartTime(stationStatus + 8) + ttdtbl[3] (0x1dafd8, Ghidra and BN): the scheduled
    // departure of the CURRENT station plus the record's seconds, not the next stop's arrival.
    int startT = gs.scheduledTime;
    if (!gs.runStopDepart.empty()) {
        const int n = static_cast<int>(gs.runStopDepart.size());
        const int i = gs.stationIndex < 0 ? 0 : (gs.stationIndex >= n ? n - 1 : gs.stationIndex);
        startT = gs.runStopDepart[static_cast<size_t>(i)];
    }
    startT = gs.getStartTimeActive(startT);   // GetStartTime(stationStatus + 8): the active row, passes included (GameState::getStartTimeActive)
    const int targetArrival = startT + rec.target;
    return projected - targetArrival;
}

// Advance the chain cursor to the next record for the SAME station (the
// records of one station are contiguous runs); -1 on chain end. The
// original walks `evteitsu + 1` scanning for station_key == the current
// schedule station slot (CheckTeitsuTeisokuEvent advance step).
inline int teitsuAdvance(GameState& gs) {
    const int cur = gs.teitsuRecIdx;
    if (cur < 0) return -1;
    const int dia = gs.diagramIndex;
    const int start = (dia >= 0 && dia < kTeitsuDiagramSlots)
                          ? kTeitsuChainStart[dia] : -1;
    const int count = (start >= 0) ? kTeitsuChainCount[dia] : 0;
    for (int i = cur + 1; i < start + count; ++i) {
        if (kTeitsuRecords[i].stationKey == kTeitsuRecords[cur].stationKey)
            return i;
    }
    return -1;
}

// 0x1c1005 GetTeitsuTeisokuEventTop() — per-station chain arm: locate the
// first record whose station matches the current schedule station, else
// disarm. Called on every station transition (stationKey change). The key
// is the ACTIVE station (runStationSeqKeys[activeStation+1] — the next
// authored station ahead, pass or stop): eventPassLine advances the cursor
// through mode-0 stations so chains keyed there arm. Falls back to the
// itinerary stop key when no full sequence is present (unit-test path).
inline void teitsuArmTop(GameState& gs) {
    const int curKey =
        !gs.runStationSeqKeys.empty()
            ? gs.activeStationKey
            : (gs.itineraryIndex >= 0 &&
                       gs.itineraryIndex <
                           static_cast<int>(gs.runStopKeys.size()))
                  ? gs.runStopKeys[gs.itineraryIndex]
                  : -1;
    gs.teitsuStationKey = curKey;
    gs.teitsuRecIdx = -1;
    gs.ttaiFlg = 0;
    gs.ttaiOkCnt = 0;
    gs.ttTblCnt = 0;
    gs.ttEvent = 0;
    const int dia = gs.diagramIndex;
    if (dia < 0 || dia >= kTeitsuDiagramSlots || curKey < 0) return;
    const int start = kTeitsuChainStart[dia];
    const int count = kTeitsuChainCount[dia];
    if (start < 0 || count <= 0) return;
    for (int i = start; i < start + count; ++i) {
        if (kTeitsuRecords[i].stationKey == curKey) {
            gs.teitsuRecIdx = i;
            gs.ttTblCnt = count;
            return;
        }
    }
}

// NaviDistTbl (0x425b78): the arm window per getJudgeNaviDist index.
inline constexpr float kNaviDistTbl[5] = {100.0f, 200.0f, 300.0f, 400.0f,
                                          500.0f};

// 0x1c1089 — main evaluator, ported state machine (see above).
inline void teitsuCheck(GameState& gs) {
    // Gate (CheckTeitsuTeisokuEvent 0x1c1088, Ghidra and Binary Ninja agree): (GameCondition & 0x302) != 0 -> return (pause / game over / doors
    // class); getStartStationDispFlg() == 0 (0x1d923c, StartStationDispFlg 0x6d5524) -> return; getGameMode() == 2 (conductor) -> return.
    // StartStationDispFlg is cleared by EntryDispStartStation(-1) at every leg start (startMapFunc 0x1e9968) and set by EntryDispStartStation(1)
    // (runMapFunc 0x1e940c, every frame) on the first frame the run MOVES (getSpeed() != 0, 0x1d91ac; ported in native_ports.h), so a
    // 定通ポイント challenge whose point lies inside the navi window at the leg start arms only once the train has started, not at the first
    // live frame (Yamanote 6 night start: the port armed the banner while standing, the original after the first movement).
    // The former stand-in (the RUNNING condition, "the flag is never set in this build") is gone: the flag is live in this build.
    if ((gs.gameCondition & 0x302u) != 0) return;
    {
        // DGF_TT_START_GATE=0 restores the former RUNNING-condition gate (A/B of the audit only; default on = the original's StartStationDispFlg gate).
        static const bool startGate = [] { const char* v = std::getenv("DGF_TT_START_GATE"); return !(v && v[0] == '0'); }();
        if (startGate ? gs.startStationDispFlg == 0 : (gs.gameCondition & GameCond::RUNNING) == 0) return;
    }
    if (gs.gameMode == GameMode::Conductor) return;
    if (gs.optTeitsuTeisoku == 0) { gs.ttTblCnt = 0; return; }
    const int curKey =
        !gs.runStationSeqKeys.empty()
            ? gs.activeStationKey
            : (gs.itineraryIndex >= 0 &&
                       gs.itineraryIndex <
                           static_cast<int>(gs.runStopKeys.size()))
                  ? gs.runStopKeys[gs.itineraryIndex]
                  : -1;
    if (curKey != gs.teitsuStationKey) teitsuArmTop(gs);
    if (gs.teitsuRecIdx < 0) return;   // no chain / record for this station
    const TeitsuRecord& rec = kTeitsuRecords[gs.teitsuRecIdx];
    // TeitsusokuDist: the display/arming distance to the record's point.
    // Belt (tt_flg==2) inside the zone gets the +225 m fudge
    // (CheckTeitsuTeisokuEvent's _DistNext / unk_08 arithmetic).
    const float dn = gs.distNext;
    float tdist;
    if (dn < 0.0f) {
        tdist = 1000.0f;
    } else if (rec.ttFlg != 2 || rec.distM < dn) {
        tdist = dn - rec.distM;
    } else {
        tdist = (dn + 225.0f) - rec.distM;
    }
    gs.teitsusokuDist = tdist;
    if (gs.ttEvent == 0) {
        // Arm when within the NaviDist window of the point.
        const int wi = gs.judgeNaviDist;
        const float window = (wi >= 0 && wi < 5) ? kNaviDistTbl[wi] : 100.0f;
        if (tdist <= window) {
            if (std::getenv("DGF_TEITSU_DBG"))   // diagnostic, default off: the arming state next to the original's timeline words (TTEvent 0x6d2ec0, TeitsusokuDist 0x6d2ed0, _DistNext 0x6ec1a0, StartStationDispFlg 0x6d5524)
                std::fprintf(stderr, "[teitsu] arm: rec %d flg %d point %.1f m, distNext %.3f, tdist %.3f <= window %.0f, startFlg %d, speed %.3f m/s, runDist %.3f\n", gs.teitsuRecIdx, rec.ttFlg,
                             static_cast<double>(rec.distM), static_cast<double>(dn), static_cast<double>(tdist), static_cast<double>(window), gs.startStationDispFlg,
                             static_cast<double>(gs.train.speed), static_cast<double>(gs.train.runDist));
            // InitTeituTeisokuFunc + SetTeitsuTeisokuDataTbl(rec) (TTmode = -1,
            // display statics reset) then SetTeitsuTeisokuSpMode(0): the
            // InProc slide-in; inDistInfo(1, 6/7/8/9, ..., &TeitsusokuDist)
            // switches the stop strip to the "定通ポイント まで" variant
            // (hudFeedsStep derives the strip mode from ttEvent/ttMode).
            gs.ttMode = 0;
            gs.ttDispCnt = 0;
            gs.ttModePrev = 0;
            gs.ttEvent = 1;
            if (p_inDistInfoHook)   // 0x1c1088: inDistInfo(1, 6 time / 7 speed / 8,9 belt, 0, 0, &TeitsusokuDist)
                p_inDistInfoHook(rec.ttFlg == 1 ? 7 : (rec.ttFlg == 2 ? (rec.distM < dn ? 8 : 9) : 6), &gs.teitsusokuDist);
        }
        return;
    }
    // Armed; judge once the train reaches the point.
    if (gs.ttMode == 1) return;      // PassPointProc display phase holds
    if (dn > rec.distM) return;
    if (rec.ttFlg == 2) {
        // Speed-belt corridor: each qualifying frame within ±2 km/h at a
        // fresh 25 m step counts; exact target or target−1 wins the bonus
        // chain 0x13+count. The corridor exit (miss) or the 10th count
        // finishes the event (GetTeitsuTeisokuEventTop advance is the
        // station-change re-arm; the original also plays 0x4f + SpMode(1)).
        const int speed = static_cast<int>(gs.train.speedKmh());
        if (rec.target - 2 <= speed && speed <= rec.target + 2) {
            if (dn < rec.distM - gs.ttaiFlg * 25.0f) {
                if (speed == rec.target || speed == rec.target - 1) {
                    judgePassSpeedBelt(gs.ttaiOkCnt);   // 0x13+count
                    gs.ttaiOkCnt++;
                }
                if (gs.ttaiFlg == 0) {                  // inDistInfo arm
                    gs.ttMode = 0;
                    if (p_inDistInfoHook) p_inDistInfoHook(rec.distM < dn ? 8 : 9, &gs.teitsusokuDist);
                }
                gs.ttaiFlg++;
            }
            if (gs.ttaiFlg < 10) return;
        }
        gs.ttEvent = 0;              // belt finished (window miss or 10/10)
        gs.ttaiFlg = 0;
        gs.ttaiOkCnt = 0;
        gs.ttMode = 1;               // SetTeitsuTeisokuSpMode(1): PassPointProc
        gs.ttDispCnt = 0;
    } else {
        // Single-point time (0) / speed (1) challenge: judge the pass error
        // against the profile bands (bonus 0xd-0xf / 0x10-0x12).
        const int err = teitsuPassError(gs, rec);
        const int grade = (rec.ttFlg == 1)
                              ? judgePassSpeed(static_cast<float>(err))
                              : judgePassTime(err);
        if (grade == 0) {
            SetEntryLecture(rec.ttFlg == 1 ? 0x42 : 0x3d);  // miss lecture
        }
        if (gs.ttMode == 0) {        // if (GetTeitsuTeisokuSpMode() == 0) SetTeitsuTeisokuSpMode(1)
            gs.ttMode = 1;           // PassPointProc: the result panel
            gs.ttDispCnt = 0;
        }
        gs.ttEvent = 0;
    }
    gs.teitsusokuDist = 0.0f;
    // Chain advance: next record for the same station (original walk).
    gs.teitsuRecIdx = teitsuAdvance(gs);
    if (gs.teitsuRecIdx < 0) gs.ttTblCnt = 0;
    setMapDistInfo();      // 0x1c1088 (both branches): the distance box returns to the next stop
    SePlay(0x4f);
}

// The TTmode timeline of the three display procs, so the HUD state is right
// even where the ported display procs are not driving it: PassPointProc
// (0x1da734) shows the result panel for 300 calls, then TTmode = 2; OutProc
// (0x1db1c4) slides the panel out for 16 calls (15 + the cleanup call), then
// TTmode = -1 (idle). A 2-frame grace lets a driving display proc make the
// transition first (it resets the counter through the mode change).
inline void teitsuModeStep(GameState& gs) {
    if (gs.ttNativeDrive) return;   // hud_teitsu.h runs the original's InProc/PassPoint/OutProc and sets TTmode itself
    if (gs.ttMode != gs.ttModePrev) {
        gs.ttModePrev = gs.ttMode;
        gs.ttDispCnt = 0;
        return;
    }
    if (gs.ttMode == 1) {
        if (++gs.ttDispCnt >= 300 + 2) { gs.ttMode = 2; gs.ttDispCnt = 0; gs.ttModePrev = 2; }
    } else if (gs.ttMode == 2) {
        if (++gs.ttDispCnt >= 16 + 2) { gs.ttMode = -1; gs.ttDispCnt = 0; gs.ttModePrev = -1; }
    } else {
        gs.ttDispCnt = 0;
    }
}

// DGF_GUIDE_PROBE=<pass>:<slot>:<icon>[,<pass>:<slot>:<icon>...] (diagnostic, default off): at the <pass>-th per-frame
// event pass run inGuide(slot, icon) + flushoffGuide(slot) (the same two calls the event handlers make), so a guide icon
// (slope 0x46..0x48, speed limit, ATC) can be captured at a fixed swap on any host without driving to its event.
inline void guideProbe() {
    struct Step { long pass; int slot; int icon; };
    static const std::vector<Step> steps = [] {
        std::vector<Step> v;
        if (const char* e = std::getenv("DGF_GUIDE_PROBE")) {
            for (const char* p = e; *p;) {
                Step st{};
                int n = 0;
                if (std::sscanf(p, "%ld:%i:%i%n", &st.pass, &st.slot, &st.icon, &n) == 3) v.push_back(st);
                const char* c = std::strchr(p, ',');
                if (!c) break;
                p = c + 1;
            }
        }
        return v;
    }();
    if (steps.empty()) return;
    static long pass = 0;
    ++pass;
    for (const Step& st : steps) {
        if (st.pass == pass) {
            inGuide(st.slot, st.icon);
            flushoffGuide(st.slot);
            std::fprintf(stderr, "[guideprobe] pass %ld: inGuide(%d, 0x%x) state=%d\n", pass, st.slot, st.icon,
                         nativeGameSession() && st.slot >= 0 && st.slot < 3 ? nativeGameSession()->signalGuide.state[st.slot] : -1);
        }
    }
}

// controlFumikiriEvent (0x1bc0cc, Ghidra and BN agree): the level-crossing bell. fumikiriTop[0] is the crossing in front (or being passed),
// [1] the next one; d0 / d1 are their signed distances ahead (100000 for none). When the next one is at least as near the cursors advance
// (onFumikiri = 0); a crossing within +-20 m starts the bell (on_seFumikiri0 for the selector 0x83, on_seFumikiri1 for 0x84) and feeds the
// distance to controlFumikiriSe (gamese_lowerneeds+0x14); beyond +20 m the bell is switched off again; once the crossing is passed by more
// than 20 m the cursors advance and the bell stops.
inline void controlFumikiriEvent() {
    GameState* gs = nativeGameSession();
    if (!gs || (gs->gameConditionBk & 0x302) != 0) return;
    EventState& st = gs->evt;
    const std::vector<EventTag>& L = st.groups[1];
    FumikiriTop& F = fumikiriTop();
    // The reversed event frame (point-to-point stage direction 0): the group-1 list is ordered ascending
    // distance-ahead, so the crossing distances measure pos - runPos and the cursor walk follows the list
    // order — the same ascending-distance encounter order the original's _RunDir-signed walk
    // (controlFumikiriEvent 0x1bc0cc) meets its absolute-ordered list in (the 55d5edf1 law).
    const int dir = st.posReversed ? 1 : ((runDirFloat() < 0.0f) ? -1 : 1);
    const float rp = runPos();
    auto distTo = [&](int idx) -> float {
        if (idx < 0 || !checkEventListUse(1, idx)) return 100000.0f;
        const float pos = L[static_cast<size_t>(idx)].pos;
        return dir < 0 ? rp - pos : pos - rp;
    };
    auto nextAfter = [&](int idx) -> int {
        if (idx < 0) return -1;
        for (int q = idx + dir; checkEventListUse(1, q); q += dir)
            if (isFumikiriSelector(L[static_cast<size_t>(q)].type)) return q;
        return -1;
    };
    float d0 = distTo(F.top[0]);
    const float d1 = distTo(F.top[1]);
    if (std::fabs(d1) <= std::fabs(d0)) {
        F.top[0] = F.top[1];
        F.top[1] = nextAfter(F.top[1]);
        F.on = 0;
        d0 = d1;
    }
    if (d0 >= -20.0f) {
        if (d0 > 20.0f) {
            if (F.on == 1) { off_seFumikiri(); F.on = 0; }
        } else {
            if (F.on == 0) {
                if (L[static_cast<size_t>(F.top[0])].type == 0x83) on_seFumikiri0(); else on_seFumikiri1();
                F.on = 1;
            }
            gameseNeeds().i(ln::kFumiDist) = static_cast<int>(d0);   // 0x1bc196 vcvt.s32.f32
        }
        return;
    }
    F.top[0] = F.top[1];
    F.top[1] = nextAfter(F.top[1]);
    off_seFumikiri();
    F.on = 0;
}

// controlEventFunc 0x1bb755 — master per-frame event reaction pass: the
// original chains nine subsystems. controlSectionEvent is provably dead in
// this build (secFlg never leaves -1 — BLOCK_B); controlHorn/controlAts/
// controlAtc have no standalone ports (ATS/ATC live in the physics loop).
inline void controlEventFuncChain() {
    guideProbe();                // diagnostic, DGF_GUIDE_PROBE (default off)
    controlSpeedLimit();         // BLOCK_E speed enforcement (port)
    // controlEventFunc 0x1bb754 runs controlSpeedLimit, controlHorn, controlSectionEvent, controlAts, controlAtc, ... right after trEvCheckEventI in the same frame: the record half of controlAts
    // (the announce of the next signal) follows the pass handler of the signal in that frame. The port's end-of-frame call runs before the event pass of the iteration (main.cpp calls trEvCheckEventI
    // after loop.frame()), so the announce came one tick after the handler (Osaka 32 tick 2367, Chuo 13 tick 2392: sigchk / atstop one tick late). DGF_ATS_AFTER_EVT (default on, =0 opts out): Chuo 23 sigchk / atstop 41 ticks -> exact (natural-drive pair, 2026-11-12).
    {
        static const bool atsAfterEvt = knobDefaultOn("DGF_ATS_AFTER_EVT");
        if (atsAfterEvt) { if (GameState* g = nativeGameSession()) atsRecordsFrame(*g); }
    }
    controlFumikiriEvent();      // level-crossing driver (port)
    controlRoofEvent();          // tunnel entry/exit (weather + lights)
    CheckTeitsuTeisokuEvent();   // route-checkpoint bonus (port)
    CheckEventLecture();         // scripted lecture triggers (port)
}

}  // namespace evtsys

// ── Original-named entry points (single definitions) ───────────────────────
// 0x1c1fb5 trEvCheckEventI().
inline void trEvCheckEventI() { evtsys::evtCheck(nativeGameSession()); }
// 0x1bb3f5 checkEventFunc(int).
inline void checkEventFunc(int g) { evtsys::checkEventFunc(g); }
// 0x20e565 MakeStationEvent(int).
inline void MakeStationEvent(int g) { evtsys::MakeStationEvent(g); }
// 0x1bba94 controlRoofEvent().
inline void controlRoofEvent() { evtsys::controlRoofEvent(); }
// 0x1bb755 controlEventFunc() — master per-frame event reaction pass.
inline void controlEventFunc() { evtsys::controlEventFuncChain(); }
// ── the roadside signal markers (the shipped heisoku/jyounai events) ──
// The rail-trig events in the 0x24..0x29 bands are the signal-post
// positions; the clean-room's scene renders the posts + the aspect lamp
// at each (the ATS aspect model consumes the same kinds).
struct SignalMarker {
    float pos = 0.0f;        // route-relative meters (the normalized t.pos)
    int   kind = 0;          // 0x24..0x29
};

inline size_t collectSignalMarkers(const EventTagEntry* events, size_t n,
                                   SignalMarker* out, size_t cap) {
    size_t k = 0;
    for (size_t i = 0; i < n && k < cap; ++i) {
        const int ty = events[i].type;
        if (ty >= 0x24 && ty <= 0x29) {
            out[k].pos = events[i].pos;
            out[k].kind = ty;
            ++k;
        }
    }
    return k;
}

// The siganim lamp-state selection: the two shipped frame streams per
// signal are the lamp arrangements; the aspect grade picks the frame and
// the caution grade (2) adds the classic DDG flicker — the lamp
// alternates to the other frame every 30 frames of the always-running
// time counter. Grades 1 (red) and 3 (green) hold their frame steady.
inline int signalFrameIndex(int aspect, int timecnt) {
    if (aspect <= 1) return 1;
    if (aspect >= 3) return 2;
    return ((timecnt / 30) & 1) ? 1 : 2;   // grade 2: the flickering lamp
}

// The lamp color from the siganim CLUT families (measured): heisoku
// (0x24..0x26) = the restriction grades red/amber/green (grade 1 = the
// most restrictive); jyounai (0x27..0x29) = the yard blue.
inline void signalLampColor(int kind, float out[3]) {
    const int aspect = evtsys::atsAspectForKind(kind);
    if (kind <= 0x26) {
        if (aspect == 1) { out[0] = 0.6f;  out[1] = 0.0f; out[2] = 0.0f; }
        else if (aspect == 2) { out[0] = 0.86f; out[1] = 0.46f; out[2] = 0.0f; }
        else { out[0] = 0.05f; out[1] = 0.73f; out[2] = 0.6f; }
    } else {
        out[0] = 0.0f; out[1] = 0.01f; out[2] = 1.0f;
    }
}

}  // namespace dgf
