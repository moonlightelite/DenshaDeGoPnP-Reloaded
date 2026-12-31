// src/gamelogic/taikou_run.h - the original's other-train ("taikou") run system, ported from the dgf decompile.
//
// Scope: makeTaikouList (0x1bedd0) builds one list entry per _EventTable record that matches a row of the diagram's
// taikou table by (selector, aux id); TaikouControl (0x1bf5d4, every game frame before RendMap) spawns a train on an
// entry when the player comes within 400 m of the entry's rail trigger, brakes it at its stop marker and despawns it
// 450 m away; procRilTrain (0x1b588c) then runs each live train's move function (___run 0x1b5548 / ___accel 0x1b5388)
// once per frame, which advances the train's route position with RilMoveRoute. All of it is game-frame time (60 Hz);
// step() converts wall time to frames.
//
// Every literal below carries the address of the decompile line it was read from (Ghidra program `dgf` and Binary
// Ninja agree; the BN literal-pool values are quoted where the Ghidra line shows a float constant).
//
// Not ported (documented, state-neutral for the Yamanote tables): the join demo kinds (row +0x24 in {5,6,7,10,11,12}:
// setTaikouJoin/TaikouStopRp, STrainDemo), the overtake contact flags (setTaikouContactFlg / setJoinBackFlg, rows
// +0x24 in {2,3,6,7,10}), the oikosi hold (row +0x1c is 0 in all 1,999 rows), setTaikouBri (lamp frames),
// checkPassTrainSe (the pass sound) and the 0x5f-entry cap beyond list build.
//
// Seam: pure data + the AreaRouteBinding route walker (RilMoveRoute / RilGetRoutePosDistForword / trRilRoutePosToVector
// equivalents); no GL, no GameState dependency.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "../assets/map_data.h"
#include "../assets/train_model.h"
#include "bg_time_mode.h"
#include "train_bri.h"
#include "taikou_data.h"
#include "taikou_data_ext.h"

namespace dgf {
namespace tkrun {

// Literal pool of TaikouControl 0x1bf5d4 (Ghidra disassembly, loaded once at the top of the function):
//   0x1bf638 vldr s19 = 0x3b97b425 = 0.0046296294 = 1/216 (km/h -> m per frame: 1/3.6 m/s / 60 frames/s; this literal is also
//            what fixes the 60 Hz game frame the whole system runs at; entryRilTrain 0x1b57a6 loads the same word from 0x1b5860)
//   0x1bf63c vldr s18 = 0x481c4000 = 160000.0  (400 m squared)
//   0x1bf640 vldr s21 = 0x461c4000 = 10000.0   (100 m squared)
//   0x1bf644 vldr s17 = 0x4845c100 = 202500.0  (450 m squared)
//   0x1bf648 vldr s20 = 0x43200000 = 160.0     (brake distance)
inline float kmhToMetersPerFrame() {
    const uint32_t u = 0x3b97b425u;               // 0x1bf638
    float f;
    std::memcpy(&f, &u, 4);
    return f;
}
// 0x1bf77e `vcmpe s0,s18; bhi` skips the spawn when d2 > 160000; 0x1bf7fa `vcmpe s0,s18; ls` arms phase 1 when d2 <= 160000.
inline constexpr float kSpawnD2 = 160000.0f;
// 0x1bf6cc `vcmpe s16,s17; bgt 0x1bf7ce` despawns (clrPassTrainData + freeRilTrain) when d2 > 202500.
inline constexpr float kDespawnD2 = 202500.0f;
// 0x1bf82a `vcmpe s0,s21; bge 0x1bf78a`: the phase-2 (receding) spawn gate of phased rows (row +0x24 == 1).
inline constexpr float kPhase2D2 = 10000.0f;
// 0x1bf728 `vcmpe s15,s20; bpl 0x1bf66e` (s15 = stopPos - cum) brakes when < 160; 0x1bf734 `vstr s20,[r0,#0x24]` sets accelPhase = 160.
inline constexpr float kBrakeDist = 160.0f;

// The formation id of the player's loaded car mesh (set by the host when it decodes the formation), -1 = unknown.
inline int g_playerForm = -1;

// One normalised EVENT_TAG of a train's own event table (setTrainEventTbl_sub 0x1c0a60): selector 0x15 (stop marker) or 0xb4..0xb7
// (the car-brightness band events), pos = the distance along the train's path from its trigger (negative = behind it).
struct TrainEvent {
    int selector = 0;
    int aux = 0;
    float pos = 0.0f;
};

struct Entry {
    int rowIdx = -1;                           // _taikou_info +0x00 (index of the matched table row)
    const TaikouRecord* row = nullptr;         // +0x10 stationDataPtr
    const TaikouRecordExt* ext = nullptr;      // the row words taikou_data.h does not carry
    bool trigArmed = false;                    // +0x04 trigPtr1 != 0
    int trigRoute = -1;                        // RAIL_TRIG +0x08
    float trigDist = 0.0f;                     // RAIL_TRIG +0x0c
    int trigDir = 0;                           // RAIL_TRIG +0x06 line_direction
    int slot = -1;                             // +0x0c unk0c: the _riltrain slot (1 or 2) or -1
    int state = 0;                             // +0x1a4 (gap1a4[0])
    int phase = 0;                             // +0x1a8
    float phaseD2 = 0.0f;                      // +0x1ac
    bool hasStop = false;                      // +0x118 stopInfo != 0
    float stopPos = 0.0f;                      // *(stopInfo + 0x18): the 0x15 marker's pos along the train's path
    std::vector<TrainEvent> events;            // the train's event table (setTrainEventTbl 0x1c0c30), ascending by pos
};

// The live other-train (a _riltrain in slot 1 or 2).
struct Train {
    bool used = false;
    int entry = -1;
    RoutePosition route{};          // +0x58 route[0] (the head position; route[1..2] are never moved)
    float speed = 0.0f;             // +0x10
    float posA = 0.0f;              // +0x14 posParamA
    float posB = 0.0f;              // +0x18 posParamB (the running speed in m/frame)
    float cum = 0.0f;               // +0x1c cumDist
    float gap20 = 0.0f;             // +0x20: the word checkPassTrainSe / controlGameSe read as the train's distance; no decompiled code stores to it
    float accel = 0.0f;             // +0x24 accelPhase
    int neg = 0;                    // +0x04 negTrainId
    int trainType = 0;              // +0x70 -> _CurrentPoint
    int moveMode = 0;               // +0x08 (0 = ___run, 1 = ___accel)
    int form = 0;                   // the row's train form id (entryRilTrain entryId)
    int wayA = 0;                   // trainsys +0x14 waynoA: the bank-0 sign copy (setTrainWayno 0x1b49c0 <- entryRilTrain param_9 <- row +0x10)
    int wayB = 0;                   // trainsys +0x18 waynoB: the bank-1 sign copy (param_10 <- row +0x14)
    int ageFrames = 0;
    // runState 1 (__readwait 0x1b5524): the train holds at its trigger until its model is ready
    // (checkTrainReady == 1 — queueTrainModelTime's async read). The ORIG's TaikouControl live branch skips a
    // runState-1 train entirely (no distance/despawn/brake work, no setTaikouBri) and procRilTrain's move
    // function is __readwait (no movement, no cum), so the train neither drives nor fades while it reads.
    // The port's model read = the formation's off-thread decode; main.cpp flips the flag when the decoded
    // set lands in the renderer (hasTaikouFormation).
    bool modelReady = false;
    // __readwait (0x1b5524, BN and Ghidra): the call that finds the model ready runs __disptrain and sets runState 3 and does NOT move the train; the move function of runState 3
    // first runs on the NEXT procRilTrain call, and TaikouControl's live branch (which skips a runState-1 train) first sees the train in runState 3 in the next frame too. `readDone` is
    // the frame that call consumed (set in moveAll, the spawn frame included when the model is ready by then). Before this flag the port moved the train in the very frame its model
    // landed, one frame early: the Yamanote 01 start's neighbouring E231 stood 1 tick ahead of the original's picture (train ROI error 4.2 at the HUD-matched swap, 0.48 with the frame consumed).
    bool readDone = false;
    int lateLeft = -1;              // DGF_TAIKOU_LATE: the extra __readwait frames still to spend (-1: not started)
    BriTrain bri;                   // the per-car brightness / fade / category state (_britrain, train_bri.h)
    // The metres the train moved in its last move (moveTrain: advanceSpeed's `used`, route dist moved by -neg * used). __disptrain 0x1b4ee8 calls _lightscale 0x1b4868 BEFORE the loop that ends it
    // (objCalcCoord of every object of every car, which rewrites the car root's +0xb8), so the glow scale reads the +0xb8 of the previous game frame: the renderer re-poses the train one move back
    // (gl_renderer.h drawTaikouTrain).
    float lastUsed = 0.0f;
};

// The identity of the decoded formation set a train draws: the formation plus the train's sign selection. Two trains of one formation with
// different (waynoA, waynoB) show different destination cells, so they need two decoded sets. (waynoA, waynoB) = (0, 0) keys the plain form id.
inline int setKey(int form, int wayA, int wayB) { return form | ((wayA & 0xff) << 8) | ((wayB & 0xff) << 16); }
inline int setKey(const Train& t) { return setKey(t.form, t.wayA, t.wayB); }

// The route-independent half of __disptrain: the car list and each car's route offsets (the formulas are in the block comment at CarPose below).
struct CarLayout {
    int part = 0;          // index in the trainform row (= the mesh part of the formation)
    int modelId = 0;       // trainmdl id, alias normalised
    bool flipped = false;  // the model flag
    float s = 0.0f;        // s_i: the route-distance offset of the car's centre from the head position
    float mid = 0.0f;      // m_i: the half bogie spacing (route points at s +- m)
    float c = 0.0f;        // c_i: the roll sample offset
};

inline bool layoutTrain(const Train& t, std::vector<CarLayout>& out) {
    out.clear();
    const TrainFormRow* row = originalTrainFormRow(t.form);
    if (row == nullptr || row->carCount <= 0) return false;
    const int n = row->carCount;
    const int formSign = originalTrainFormSign(t.form);          // getTrainFormByID 0x1b5b84 out parameter
    const int lineDir = -t.neg;                                  // entryRilTrain: negTrainId = -trainId
    const int dirSign = lineDir * formSign;                      // trainsys +0x10 (queueTrainModelTime 0x1b3afc)
    std::vector<const TrainMdlRow*> mdl(static_cast<size_t>(n));
    out.resize(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        const int part = dirSign < 1 ? n - 1 - i : i;            // the reversed copy (0x1b3b0c branch)
        int id = row->cars[part];
        if (formSign > 0) id = id > 0x206 ? id - 0x206 : id + 0x206;   // the +-0x206 toggle loop (formSign > 0)
        const TrainMdlRow* m = originalTrainMdlRow(id);
        if (m == nullptr) { out.clear(); return false; }
        mdl[static_cast<size_t>(i)] = m;
        CarLayout& cl = out[static_cast<size_t>(i)];
        cl.part = part;
        cl.modelId = normalizeOriginalTrainModelId(id);
        cl.flipped = id >= 0x207;                                // getTrainMdlByID 0x1b5bd0 flag
    }
    const float neg = static_cast<float>(t.neg);
    const float dirF = static_cast<float>(dirSign);
    const float h0 = mdl[0]->half;
    float c = neg * h0;                                          // the second loop's running distance, in the original's order
    for (int i = 0; i < n; ++i) {
        const TrainMdlRow& m = *mdl[static_cast<size_t>(i)];
        CarLayout& cl = out[static_cast<size_t>(i)];
        cl.mid = (m.bogieA + m.bogieB) * 0.5f;
        const float e = (m.bogieB > m.bogieA ? m.bogieB : m.bogieA) - cl.mid;
        float s = neg * h0 - dirF * neg * e;
        for (int k = 0; k < i; ++k) s = s + (mdl[static_cast<size_t>(k + 1)]->half + mdl[static_cast<size_t>(k)]->half) * neg;
        cl.s = s;
        cl.c = c;
        c = c + neg * m.half;
        if (i < n - 1) c = c + neg * mdl[static_cast<size_t>(i + 1)]->half;
    }
    return true;
}

// The taikou timetable file of the diagram (cddata/taikou/TListNN_k.dat, gamelogic/taikou_tlist_table.h): a DAT container whose object i is the EVENT_TAG array of
// list entry i. makeTaikouList 0x1bedd0 (Ghidra and Binary Ninja agree) loads it when taikouAllDatTbl[diagram * 5 + segment] >= 0 (every shipped diagram but the
// Chuo rows 12 / 14 / 16 / 18; the Yamanote diagrams included) and setTaikouTrig 0x1bec54 (the load callback 0x1bec55) takes, for list entry i, `mainEventPtr =
// *(DatMapping(file) + i * 8)`, then fills the per-car cursors and `stopInfo = searchTaikouStop(mainEventPtr)` (0x1c0fb4: the first record with pos >= 0 and type
// 0x15). The objects are POSITIONAL: object i belongs to entry i whatever trigger the entry carries. For Osaka 31 the objects equal what setTrainEventTbl computes
// for the entries; for Tokaido 44 (TList44_0: 61 objects, 58 entries) the file has three extra objects (indices 0, 36, 59) so the objects of the entries 1.. 34 are those
// of the entries before them: the original's train of entry 20 stops at 420.1 m (object 20), not at its own 1405.6 m (lane run tko_t44b: slot 2 stopped dead at cum
// 420.17 on route 1178 / 107.44, exactly where the computed model keeps running at 100 km/h).
using TlistObjects = std::vector<std::vector<TrainEvent>>;

// Decode a (decompressed) TList DAT container: "DAT\0", u32 count, {u32 offset, u32 size} x count; each object is a run of 0x24-byte EVENT_TAG records (setTrainEventTbl_sub
// 0x1c0a60: +0 unknown_00 (two shorts, the second is the -1 terminator marker of searchTaikouStop), +8 type (short), +0xc aux_trigger_id, +0x18 pos (float)) ended by the
// record whose short at +2 is -1.
inline bool decodeTlistObjects(const uint8_t* data, size_t size, TlistObjects& out) {
    out.clear();
    if (data == nullptr || size < 8 || std::memcmp(data, "DAT\0", 4) != 0) return false;
    uint32_t count = 0;
    std::memcpy(&count, data + 4, 4);
    if (count == 0 || count > 4096 || size < 8 + static_cast<size_t>(count) * 8) return false;
    out.resize(count);
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t off = 0, sz = 0;
        std::memcpy(&off, data + 8 + static_cast<size_t>(i) * 8, 4);
        std::memcpy(&sz, data + 12 + static_cast<size_t>(i) * 8, 4);
        if (off > size || sz > size - off) { out.clear(); return false; }
        for (uint32_t r = 0; (r + 1) * 36u <= sz; ++r) {
            const uint8_t* p = data + off + static_cast<size_t>(r) * 36;
            int16_t marker = 0, type = 0;
            int32_t aux = 0;
            float pos = 0.0f;
            std::memcpy(&marker, p + 2, 2);
            if (marker == -1) break;                       // searchTaikouStop 0x1c0fb4: `while (*(short*)(rec + 2) != -1)`
            std::memcpy(&type, p + 8, 2);
            std::memcpy(&aux, p + 0xc, 4);
            std::memcpy(&pos, p + 0x18, 4);
            out[i].push_back(TrainEvent{type, aux, pos});
        }
    }
    return true;
}

// searchTaikouStop (0x1c0fb4) on an event array: the first record with pos >= 0 and type 0x15.
inline bool searchTaikouStopIn(const std::vector<TrainEvent>& ev, float* outPos) {
    for (const TrainEvent& e : ev) {
        if (0.0f <= e.pos && e.selector == 0x15) {
            if (outPos != nullptr) *outPos = e.pos;
            return true;
        }
    }
    return false;
}

struct Sys {
    bool built = false;
    const TlistObjects* tlist = nullptr;   // the diagram's TList objects (host-owned; nullptr = compute the entries' events: the diagrams without a file)
    std::string tlistName;                  // diagnostics: the TList file of the diagram segment (set by the host even when DGF_TAIKOU_TLIST=0 disables its use)
    const TaikouTable* table = nullptr;
    const TaikouRecordExt* ext = nullptr;
    int extCount = 0;
    std::vector<Entry> list;
    Train tr[3];                    // slot 0 is the player's train (unused here)
    int frames = 0;
    int builtFor = 0;               // diagnostics: entries built
    int playerForm = -1;            // the formation id of the player's loaded mesh (set by the host)
    int spawns = 0, despawns = 0, spawnFails = 0;
    bool prerolled = false;         // DGF_TAIKOU_PREROLL applied
    uint32_t gen = 0;               // bumped by every build(): a token naming a list entry (the pass sound's ttlBk) is only valid for one generation
    bool aheadDone = false;         // DGF_TAIKOU_AHEAD applied
};

// Seams of the sound layer (sound/run_se.h binds them; unbound = silent): checkPassTrainSe (0x1e1014) is called by TaikouControl for every live
// train with the entry and the squared distance to the player (0x1bf6c8), clrPassTrainData (0x1e11c4) when the train is freed (0x1bf7d0).
inline void (*g_onDist)(Sys&, int entryIdx, float d2) = nullptr;
inline void (*g_onDespawn)(Sys&, int entryIdx) = nullptr;

// DGF_TAIKOU_PREROLL=<game frames> (diagnostic, default off): advance the system by that many game frames on its first live step
// (once the next station key is known), as if the run had already been going for that long. The original's trains run during
// the pre-departure wait, so an original capture taken N game frames after the run start shows trains that have already
// travelled N frames; the A/B lane captures the implementation at a fixed swap, so this aligns the two on game time.
inline int prerollFrames() {
    static const int n = [] { const char* e = std::getenv("DGF_TAIKOU_PREROLL"); return e ? std::atoi(e) : 0; }();
    return n;
}
// DGF_TAIKOU_FORCEFORM=<public formation id> (diagnostic, default off): every spawned train takes that formation instead of its row's, to exercise
// the other formations' decode and draw where the original has no matching capture.
inline int forceForm() {
    static const int n = [] { const char* e = std::getenv("DGF_TAIKOU_FORCEFORM"); return e ? std::atoi(e) : 0; }();
    return n;
}
// DGF_TAIKOU_HOLD=<game frames> (diagnostic, default off): never advance past that many game frames in total (preroll included), so a lane
// capture at a fixed swap sees the system frozen at the state of an original capture whatever the (slow) wall-clock frame time was.
inline int holdFrames() {
    static const int n = [] { const char* e = std::getenv("DGF_TAIKOU_HOLD"); return e ? std::atoi(e) : 0; }();
    return n;
}

// DGF_TAIKOU_AHEAD=<game frames> (audit tooling, default off): the frames the other trains run in the original BEFORE the departure intro ends are set by
// the harness, not by the game: the intro waits for the decide key (startMapFunc case 2: `CheckStartStationInt()`, cnt pinned at 0x3d until `getMenuKey(0) & 0x20`),
// so the original's clock (which starts at the intro's end) stands 25 (Osaka 32), 35 (Yamanote 01) or 56 (Chuo 13) game frames earlier in the trains' timeline than the
// port's autostart harness puts it (measured against the `_riltrain` dumps of tko_o32 / otr_y01 / dirc13s at their leg-start captures: local/research/trains_neighbour_2026-11-11.md).
// With this knob the first frame in which a train moves is followed by that many extra full frames (TaikouControl + procRilTrain), so that a capture shows the train where
// the original's capture of the same clock value has it. Never a default: the right value depends on the key timing of the original's run.
inline int aheadFrames() {
    static const int n = [] { const char* e = std::getenv("DGF_TAIKOU_AHEAD"); return e ? std::atoi(e) : 0; }();
    return n;
}

// ---- route helpers (the original's trRilRoutePosToVector / RilMoveRoute / RilGetRoutePosDistForword) ----
// trRilRoutePosToVector (0x208128) returns -1 unless the route's active-area tag span (RouteTable +0x34/+0x38) is
// valid (`-1 < iVar2 && -1 < iVar6`): a route outside the loaded RailTable window cannot be sampled. The probed
// original (route 605 `tag -1..-1`: its entry never spawns while the player stands at Osaki) shows this gate is live.
inline bool routeInWindow(const AreaRouteBinding& b, int routeId) {
    const RouteTableEntry* r = b.activeRoute(routeId);
    return r != nullptr && r->railTagStartIdx >= 0 && r->railTagEndIdx >= 0;
}
inline bool routePosAt(const AreaRouteBinding& b, int routeId, float dist, float out[3]) {
    return routeInWindow(b, routeId) && b.samplePosition(routeId, dist, out);
}
inline bool routePos(const AreaRouteBinding& b, const RoutePosition& p, float out[3]) {
    return routePosAt(b, p.routeId, p.dist, out);
}

inline float dist2(const float a[3], const float c[3]) {   // vget_dist2 (the NEON squared distance, 3D)
    const float dx = a[0] - c[0], dy = a[1] - c[1], dz = a[2] - c[2];
    return dx * dx + dy * dy + dz * dz;
}

// Link selection of one RouteTable record (setTrainEventTbl_sub 0x1c0a60 tail, and the top-level 0x1c0c30 gate):
// forward = true follows the +0x20/+0x24 links with the PointPack +4 mask, false the +0x18/+0x1c links with +0.
// pointSel == 0 takes link 0; otherwise bit (pointSel-1) of the mask set -> link 0, clear -> link 1.
inline int nextLink(const AreaRouteBinding& b, int routeId, int pointSel, bool forward) {
    const RouteTableEntry* r = b.activeRoute(routeId);
    if (r == nullptr || b.lineMap == nullptr ||
        routeId >= static_cast<int>(b.lineMap->pointPack.size()))
        return -1;
    int idx = 0;
    if (pointSel != 0) {
        const PointPackRecord& pp = b.lineMap->pointPack[static_cast<size_t>(routeId)];
        const uint32_t mask = forward ? pp.forwardBranchMask : pp.backwardBranchMask;
        idx = ((mask >> ((pointSel - 1) & 31)) & 1u) ? 0 : 1;
    }
    return forward ? (idx == 0 ? r->forwardLinkAlt0 : r->forwardLinkAlt1)
                   : (idx == 0 ? r->backwardLinkAlt0 : r->backwardLinkAlt1);
}

// setTrainEventTbl (0x1c0c30) + setTrainEventTbl_sub (0x1c0a60) + searchTaikouStop (0x1c0fb4): the position, along the
// train's own path from its trigger, of the nearest selector-0x15 (stop marker) record with pos >= 0.
// The sub walks the route chain (call 1: forward links when line_direction > 0, else backward; call 2 the other way
// from the trigger route's first opposite link) and keeps records on each visited route whose selector is 0x15 or
// 0xb4..0xb7 and whose line_direction equals the trigger's; pos = RilGetRoutePosDistForword along the walk,
// negated on the second call (param_7 != in_stack_0000000c).
inline bool searchStop(const AreaRouteBinding& b, const Entry& e, int pointSel, float* outPos, std::vector<TrainEvent>* events = nullptr) {
    if (b.lineMap == nullptr) return false;
    const auto& ev = b.lineMap->eventTable.entries;
    const RoutePosition trig{e.trigRoute, e.trigDist};
    const int dir = e.trigDir;
    float best = 0.0f;
    bool found = false;
    auto walk = [&](int startRoute, bool forwardLinks, bool distFromTrig, bool negate) {
        int route = startRoute;
        // The sub loops `while (-1 < route)` (0x1c0a60). hop < 64 is a GUARD of this port against a cyclic link graph,
        // not a sourced value (the shipped paths reach their stop in fewer than a dozen hops).
        for (int hop = 0; route > -1 && hop < 64; ++hop) {
            for (const RailTrigEntry& r : ev) {
                if (r.routeID < 0) break;
                if (r.routeID != route) continue;
                const int sel = r.selector;
                if (!(sel == 0x15 || (sel >= 0xb4 && sel <= 0xb7))) continue;
                if (r.lineDirection != dir) continue;
                const RoutePosition evp{route, r.dist};
                // in_stack_0000000c < 1: RilGetRoutePosDistForword(event, trig); else (trig, event).
                const float d = distFromTrig ? b.distanceForward(trig, evp, pointSel)
                                             : b.distanceForward(evp, trig, pointSel);
                if (d == -1.0f || d != d) continue;
                const float pos = negate ? -d : d;
                if (events != nullptr) events->push_back(TrainEvent{sel, r.auxTriggerId, pos});
                if (sel == 0x15 && pos >= 0.0f && (!found || pos < best)) {
                    best = pos;
                    found = true;
                }
            }
            route = nextLink(b, route, pointSel, forwardLinks);
        }
    };
    // Call 1 (in_stack = line_direction): dir > 0 -> forward links, Fwd(trig, event); dir <= 0 -> backward links,
    // Fwd(event, trig). No negation (param_7 == in_stack).
    walk(trig.routeId, dir > 0, dir > 0, false);
    // Call 2 starts at the trigger route's link in the opposite sense (0x1c0c9e..0x1c0ca8 for dir > 0: backward link
    // via the +0 mask; 0x1c0dca..0x1c0df4 for dir <= 0: forward link via the +4 mask), in_stack = 0 (dir > 0) or 1
    // (dir <= 0): the distance arguments flip back and the result is negated.
    const int start2 = nextLink(b, trig.routeId, pointSel, dir <= 0);
    if (start2 != -1) walk(start2, dir <= 0, !(dir > 0), true);
    if (found && outPos != nullptr) *outPos = best;
    // setTrainEventTbl 0x1c0c30 sorts the list ascending by pos with an exchange sort (`if (later.pos < earlier.pos) swap`), ties kept in
    // the exchange order of that loop.
    if (events != nullptr) {
        std::vector<TrainEvent>& v = *events;
        for (size_t i = 0; i + 1 < v.size(); ++i)
            for (size_t j = i + 1; j < v.size(); ++j)
                if (v[j].pos < v[i].pos) std::swap(v[i], v[j]);
    }
    return found;
}

// makeTaikouList (0x1bedd0): one entry per _EventTable record (selector != 0) that matches a table row by selector
// (+0x04) and aux id (+0x08), in _EventTable order, at most 0x5f entries. The full branch (taikouAllDatTbl entry < 0,
// the Yamanote diagrams: the probed original carries stopInfo on them) also builds the train event table for the stop.
// WHEN the original builds it (Ghidra and Binary Ninja agree): makeTaikouList returns at once while `_TaikouList` is non-null (0x1bedd0 `if (_TaikouList != 0) return`), and
// only MapFree 0x1ed760 (the run's end) and Map_Change 0x1ee194 (changeLoadMap 0x1ee3a8 readMode 1: a seam whose stage data differs) free it (freeTaikouList 0x1bf0f4); its callers
// are setMapData 0x1ed7e8 (MapSet / Map_Change) and setEvent 0x1ed7c8 (changeLoadMap readMode 2, a no-op while the list exists). A plain leg change (readMode 3, trStInitMainStation
// only) and a readMode 2 seam keep the list: an entry that fired stays dead until the map ends (retries re-arm with reMake above). The host therefore calls build() once per run
// and once per readMode 1 seam, not per leg.
inline void build(Sys& S, const AreaRouteBinding& b, const char* diagramTitle) {
    S.built = true;
    ++S.gen;
    S.list.clear();
    for (Train& t : S.tr) t = Train{};
    S.table = taikouTableForDiagramName(diagramTitle);
    S.ext = nullptr;
    S.extCount = 0;
    if (S.table == nullptr || b.lineMap == nullptr) return;
    S.ext = taikouExtNamed(S.table->name, &S.extCount);
    if (S.ext == nullptr || S.extCount != S.table->count) { S.ext = nullptr; return; }
    for (const RailTrigEntry& r : b.lineMap->eventTable.entries) {
        if (r.routeID < 0) break;                       // the table terminator (0x1bef50 `routeID < 0`)
        if (r.selector == 0) continue;                  // 0x1bee68 `selector != 0`
        if (static_cast<int>(S.list.size()) > 0x5e) break;   // 0x1bef50 `0x5f < list_num`
        for (int i = 0; i < S.table->count; ++i) {
            const TaikouRecord& row = S.table->records[i];
            if (static_cast<int>(row.selector) != r.selector) continue;
            if (static_cast<int32_t>(row.auxId) != r.auxTriggerId) continue;
            Entry e;
            e.rowIdx = i;
            e.row = &row;
            e.ext = &S.ext[i];
            e.trigArmed = true;
            e.trigRoute = r.routeID;
            e.trigDist = r.dist;
            e.trigDir = r.lineDirection;
            // trEvInitMainEventTable (0x1c1adc, map init, before makeTaikouList): every _EventTable record with
            // event_gate == 0 whose (selector, aux) matches a row of the diagram's table (checkTaikouTrig 0x1c0618) is
            // moved IN PLACE by RilMoveRoute(pos, GetLineDir(line_direction) * row +0x34): GetLineDir (0x20ecdc) is
            // -1 for direction 0, else +1. The call is unconditional (Ghidra and Binary Ninja: no test of the row's +0x34), so a
            // zero scale still normalises a position that sits just before its route (the A1 row aux 0xb5 record is route 193 /
            // -0.088 in map.dat and route 2007 / 36.16 in the probed original's list, lane run tk1). The written-back position is
            // whatever RilMoveRoute left in the local ROUTE_POS (the list carries the moved positions: entries 1, 16, 28...).
            if (r.eventGate == 0) {
                RoutePosition p{r.routeID, r.dist};
                const float lineDir = (r.lineDirection == 0) ? -1.0f : 1.0f;
                b.move(p, lineDir * row.routeScale, 0);
                e.trigRoute = p.routeId;
                e.trigDist = p.dist;
            }
            float pos = 0.0f;
            const size_t entryIdx = S.list.size();
            if (S.tlist != nullptr && entryIdx < S.tlist->size()) {
                // the file path (makeTaikouList's `taikouAllDatTbl >= 0` branch + setTaikouTrig 0x1bec54): entry i takes object i of the TList file
                e.events = (*S.tlist)[entryIdx];
                e.hasStop = searchTaikouStopIn(e.events, &pos);
            } else {
                e.hasStop = searchStop(b, e, static_cast<int>(row.pointPack), &pos, &e.events);
            }
            e.stopPos = pos;
            S.list.push_back(e);
            break;
        }
    }
    S.builtFor = static_cast<int>(S.list.size());
}

// checkTaikouEvent (0x1c087c): the row's station key must equal the schedule key of the NEXT station
// (schedule_ptr_14[stationStatus+8 + 1]); then the mode word (+0x24) groups: bits 0x1b33 (0,1,4,5,8,9,11,12) pass,
// 0x4c0 (6,7,10) need setJoinBackFlg and 0xc (2,3) need setTaikouContactFlg (both 0 here), others fail.
inline bool checkEvent(const Entry& e, int nextKey) {
    if (e.row->stationKey != static_cast<int16_t>(-1) && e.row->stationKey != nextKey) return false;
    const uint32_t m = e.row->mode;
    if (m >= 0xdu) return false;
    return ((1u << m) & 0x1b33u) != 0;
}

struct Ctx {
    const AreaRouteBinding* binding = nullptr;
    float player[3] = {0, 0, 0};    // _RunRoutePos+8 (the player's world position)
    int bgLightNo = 0;              // the diagram's bg_light_no (selects the day / night brightness templates, bg_unitenv +0x10)
    int nextKey = -2;               // schedule[stationStatus+8 + 1].station_lookup_key
    bool mainRun = false;           // setMainMapMode(-1) == 2
};

// queueTrainModelTime (0x1b3a64) slot choice for waylineId < 0: slot 1 when free, else slot 2 when free, else -1.
inline int allocSlot(const Sys& S) {
    if (!S.tr[1].used) return 1;
    if (!S.tr[2].used) return 2;
    return -1;
}

inline void despawn(Sys& S, Entry& e) {            // clrPassTrainData (0x1e11c4) + freeRilTrain (0x1b59f9)
    if (g_onDespawn) g_onDespawn(S, static_cast<int>(&e - S.list.data()));
    if (e.slot >= 0) {
        S.tr[e.slot] = Train{};
        e.slot = -1;
        ++S.despawns;
    }
}

// freeTaikou_select (0x1bf200, Ghidra and Binary Ninja agree): the release of every other train of the map. The body is 13 sweeps over _TaikouList
// (entries 0 .. min(list_num, 0x60) - 1), one per value of the row's mode word (+0x24), each doing clrPassTrainData(entry) and, when the entry holds
// a train (unk0c != 0), freeRilTrain(&unk0c) - exactly despawn() above. The sweeps run in the order 0, 1, 5, 2, 3, 4, 6, 7, 8, 9, 10, 11, 12;
// param 0 runs all of them, param 2 skips 0, 1 and 5, any other value skips 0 and 1 only (0x1bf200: `if (!arg1) { 0; 1; goto 5 }`, `if (arg1 != 2) { 5 }`).
// The entries' trigger state (trigPtr1) is not touched. Callers: endMapStation 0x1e768c (the station-result walk's teardown, with setTaikouRend(0)),
// freeMapFunc 0x1e7724 and OverTake_FadeOut 0x1ca494, all with param 0.
inline void freeSelect(Sys& S, int param) {
    static constexpr int kSweepOrder[13] = {0, 1, 5, 2, 3, 4, 6, 7, 8, 9, 10, 11, 12};
    const int n = std::min(static_cast<int>(S.list.size()), 0x60);
    for (const int mode : kSweepOrder) {
        if ((mode == 0 || mode == 1) && param != 0) continue;
        if (mode == 5 && param == 2) continue;
        for (int i = 0; i < n; ++i) {
            Entry& e = S.list[static_cast<size_t>(i)];
            if (e.row != nullptr && static_cast<int>(e.row->mode) == mode) despawn(S, e);
        }
    }
}

// reMakeTaikouList (0x1bf0a8, Ghidra and Binary Ninja agree; callers: endMapFunc 0x1e7adc at 0x1e7c50 (endmode 1, the pause menu's "back to the start station") and
// 0x1e7ea2 (endmode 2, the game-over "continue"), nothing else): for every list entry (min(list_num, 0x60)) clrPassTrainData + freeRilTrain (the train is released) and
// `trigPtr1 = trigPtr2`, i.e. the entry's trigger is armed again (makeTaikouList 0x1bedd0 stored the same RAIL_TRIG pointer in both words). The list itself, the entries' state
// (+0x1a4) and phase (+0x1a8) words are NOT rebuilt or cleared. Without it a fired entry stays dead for the whole map (see `build`'s header on when the list is rebuilt).
inline void reMake(Sys& S) {
    const int n = std::min(static_cast<int>(S.list.size()), 0x60);
    for (int i = 0; i < n; ++i) {
        Entry& e = S.list[static_cast<size_t>(i)];
        despawn(S, e);
        e.trigArmed = true;
    }
}

// DGF_TAIKOU_READWAIT=0 opts the __readwait frame out (see Train::readDone).
inline bool readwaitFrameOn() {
    static const bool on = [] {
        const char* v = std::getenv("DGF_TAIKOU_READWAIT");
        return !(v != nullptr && v[0] == '0');
    }();
    return on;
}

// One procRilTrain call of a live train (slot 1 / 2), after ageFrames was counted: does its move function run this frame? The spawn frame (age 1) never moves; a train whose model is not
// ready is in runState 1 (__readwait: no move); the call that finds the model ready (`__readwait` -> __disptrain, runState 3) does not move either, so the first move is the call after it
// (readDone remembers it, the spawn frame included when the model is ready by then). DGF_TAIKOU_READWAIT=0: the move follows the landing at once (the earlier port behaviour).
// DGF_TAIKOU_LATE=<frames> (audit tooling, default 0): that many extra frames in __readwait after the model is ready, for a capture whose neighbouring train stands younger
// than the port's at the HUD-consistent tick (Osaka 32 start: the train matches 27 frames earlier than the badge / clock phase).
inline int lateFrames() {
    static const int n = [] { const char* e = std::getenv("DGF_TAIKOU_LATE"); return e ? std::atoi(e) : 0; }();
    return n;
}
inline bool readwaitMoves(Train& t) {
    const bool readWasDone = t.readDone || !readwaitFrameOn();
    if (t.modelReady && !t.readDone) {
        if (t.lateLeft < 0) t.lateLeft = lateFrames();
        if (t.lateLeft > 0) --t.lateLeft;
        else t.readDone = true;
    }
    return !(t.ageFrames <= 1 || !t.modelReady || !readWasDone);
}

// TaikouControl (0x1bf5d4): one frame of the list walk.
inline void control(Sys& S, const Ctx& c) {
    const AreaRouteBinding& b = *c.binding;
    const float perFrame = kmhToMetersPerFrame();
    for (Entry& e : S.list) {
        if (!e.trigArmed) {
            // The running-train branch: unk0c != 0 and its runState != 1.
            if (e.slot < 0) continue;
            Train& t = S.tr[e.slot];
            if (!t.modelReady || (!t.readDone && readwaitFrameOn()) || t.ageFrames <= 1) continue;   // runState 1: TaikouControl's live branch is skipped whole (readDone: __readwait's frame is over)
            float p[3];
            if (!routePos(b, t.route, p)) continue;               // trRilRoutePosToVector == -1
            const float d2 = dist2(c.player, p);
            if (g_onDist) g_onDist(S, static_cast<int>(&e - S.list.data()), d2);   // 0x1bf6c8 checkPassTrainSe(entry, d2), before the despawn test
            if (!(d2 <= kDespawnD2)) {                            // Ghidra `fVar20 < 202500.0` or == (le)
                despawn(S, e);
                continue;
            }
            const int kind = e.ext->kind;
            if (c.mainRun && e.state == 8 && (kind == 6 || kind == 7)) {          // 0x1bf8xx `iVar3 == 2 && gap1a4 == 8`
                e.state = 2;
                t.posB = static_cast<float>(e.ext->speedKmh) * perFrame;           // `*(rt + 0x18) = speed * 0.004629629`
            }
            const bool brakeKind = (kind == 7) || (kind == 4) || (kind == 5);     // `!bVar19 || == 7 || == 5`
            if (brakeKind && (e.state == 1 || e.state == 2)) {
                if (!e.hasStop) {
                    t.moveMode = 0;                                               // chgRilTrainRunMode(rt, 0)
                    t.posB = 0.0f;                                                // `*(rt + 0x18) = 0`
                } else if (e.stopPos - t.cum < kBrakeDist) {                      // `- 160.0 < 0`
                    t.accel = kBrakeDist;                                         // `accelPhase = 160.0`
                    e.state = 3;
                    t.moveMode = 0;
                    t.posB = t.speed;                                             // `*(rt + 0x18) = *(rt + 0x10)`
                }
            }
            continue;
        }
        // The armed branch: skip while a train exists (never true while armed) or the oikosi hold (row +0x1c == 1,
        // never in the shipped rows); sample the trigger.
        if (e.ext->oikosiHold == 1) continue;
        float tp[3];
        if (!routePosAt(b, e.trigRoute, e.trigDist, tp)) continue;       // trRilRoutePosToVector == -1
        const float d2 = dist2(c.player, tp);
        bool attempt;
        if (e.row->mode == 1u) {                                // row +0x24 == 1: the phased gate
            attempt = false;
            if (e.phase == 1) {
                if (d2 <= e.phaseD2) e.phaseD2 = d2; else e.phase = 2;
            } else if (e.phase == 2) {
                if (!(d2 < kPhase2D2)) attempt = true;           // goto LAB_001bf78a when d2 >= 10000
            } else if (e.phase == 0) {
                if (d2 <= kSpawnD2) { e.phaseD2 = d2; e.phase = 1; }
            }
        } else {
            attempt = d2 <= kSpawnD2;                           // `160000.0 <= fVar20` skips
        }
        if (!attempt) continue;
        if (!checkEvent(e, c.nextKey)) continue;
        // The spawn switch on row +0x20.
        const int kind = e.ext->kind;
        int moveMode = 0;
        float speedKmh = 0.0f;
        switch (kind) {
            case 0: break;
            case 1: case 3: speedKmh = static_cast<float>(e.ext->speedKmh); break;
            case 2: moveMode = 1; speedKmh = static_cast<float>(e.ext->speedKmh); break;
            case 4: e.state = 2; moveMode = 1; speedKmh = static_cast<float>(e.ext->speedKmh); break;
            case 5: e.state = 1; speedKmh = static_cast<float>(e.ext->speedKmh); break;
            case 6: case 7: moveMode = 1; e.state = 8; break;
            default: continue;                                   // switch default: no spawn
        }
        // Join/demo rows (row +0x24 in {5,6,7,10,11,12}) take the getTaikouJoin/TaikouStopRp path: not ported.
        if (e.row->mode == 5u || e.row->mode == 6u || e.row->mode == 7u || e.row->mode == 10u ||
            e.row->mode == 11u || e.row->mode == 12u)
            continue;
        const int slot = allocSlot(S);                           // entryRilTrain -> queueTrainModelTime
        if (slot < 0) {                                          // `if (p_Var4 == 0) trigPtr1 = 0`
            e.trigArmed = false;
            e.state = 0;
            ++S.spawnFails;
            continue;
        }
        Train& t = S.tr[slot];
        t = Train{};
        t.used = true;
        t.entry = static_cast<int>(&e - S.list.data());
        t.route = RoutePosition{e.trigRoute, e.trigDist};
        const int trainId = (e.trigDir == 0) ? -1 : e.trigDir;   // entryRilTrain 0x1b5788: trainId 0 -> -1
        t.neg = -trainId;                                        // `rsb.w r9,r4,#0`
        t.trainType = static_cast<int>(e.row->pointPack);        // param_4 = row +0x18
        t.posA = e.ext->posParamA;                               // param_7 = row +0x30
        t.posB = speedKmh * perFrame;                            // param_8 * 0x3b97b425
        t.speed = 0.0f;
        t.cum = 0.0f;
        t.accel = 0.0f;
        t.moveMode = moveMode;
        t.form = forceForm() > 0 ? forceForm() : e.row->trainForm;
        // entryRilTrain 0x1b5774 -> setTrainWayno(index, param_9, param_10) 0x1b49c0 with the row words +0x10 / +0x14 (TaikouControl 0x1bf5d4:
        // `str r9,[sp,#8]` = [row+0x10], `str r12,[sp,#0xc]` = [row+0x14]); a negative argument keeps the creation value 0
        // (queueTrainModelTime stores trainsys +0x14 / +0x18 = 0).
        t.wayA = e.ext->waynoA >= 0 ? e.ext->waynoA : 0;
        t.wayB = e.ext->waynoB >= 0 ? e.ext->waynoB : 0;
        if (kind == 3) t.accel = e.ext->accel2c;                 // `accelPhase = *(row + 0x2c)`
        if (kind == 5) t.speed = speedKmh * perFrame;            // `rt->speed = fVar20 * 0.004629629`
        {   // makeTaikouList 0x1bedd0 / TaikouControl 0x1bf5d4: the per-car brightness cursors and initial window types from the train's event
            // table; the car half lengths are trainmdl +0x20 of each car in the train's car list (the reversed list when dir*formSign < 1).
            std::vector<CarLayout> lay;
            if (layoutTrain(t, lay)) {
                std::vector<float> halfLens(lay.size());
                for (size_t i = 0; i < lay.size(); ++i) halfLens[i] = originalTrainMdlRow(lay[i].modelId)->length;
                std::vector<BriEvent> ev;
                for (const TrainEvent& te : e.events) ev.push_back(BriEvent{te.selector, te.pos});
                // queueTrainModelTime param_4 == GetBgTrainTimeMode(-1) == 1 (night backgrounds): flags bit 30, the TexN atlas.
                const bool night = kBgTrainTimeMode[bgLightEnvIndex(c.bgLightNo)] == 1;
                t.bri.spawn(slot, c.bgLightNo, static_cast<int>(lay.size()), halfLens.data(), ev, nullptr,
                            kBriSysSorted | (night ? kBriSysNightTex : 0u));
            }
        }
        e.slot = slot;
        e.trigArmed = false;                                     // `trigPtr1 = 0`
        e.phase = 0;                                             // `*(+0x1a8) = 0`
        e.hasStop = e.hasStop;                                   // `*(+0x118) = *(+0x114)` (stopInfo copied)
        ++S.spawns;
    }
}

// ___run (0x1b5548) / ___accel (0x1b5388): the per-frame move function of one train (moveMode 0 / 1).
// The two functions share one speed-target block; literal-pool loads (Ghidra disassembly):
//   ___run:   0x1b555e vmov 10.0 (imm 0x41200000), 0x1b556c 0.013888891 (s13), 0x1b5570 0.1 (s12), 0x1b5574 0.0139 (s15),
//             0x1b5598 0.02, 0x1b55a6 -0.02, 0x1b55c6 0.8, 0x1b5630 200.0, 0x1b563e 0.0046296306, 0x1b5642 0.1, 0x1b5664 0.0
//   ___accel: 0x1b53a0 vmov 10.0, 0x1b53ae 0.013888891, 0x1b53b2 0.1, 0x1b53b6 0.0139, 0x1b53da 0.02, 0x1b53e8 -0.02,
//             0x1b5408 0.8, 0x1b549c 200.0, 0x1b54aa 0.0046296306, 0x1b54ae 0.1, 0x1b54cc 0.0
// advanceSpeed: the speed/accel/cum part of the move function (everything before RilMoveRoute); returns the metres
// the train advances this frame. Pure state, unit-tested against the probed original's braking profile.
inline float advanceSpeed(Train& t) {
    const float acc0 = t.accel;
    float acc = acc0;
    float cur;                                   // the speed used this frame (s15 in ___run, s15/s12 in ___accel)
    auto target = [](float a) {
        float tgt;
        if (10.0f <= a) {                        // 0x1b555e/0x1b53a0: accelPhase >= 10.0 -> bpl 0x1b5630/0x1b549c
            if (200.0f <= a) tgt = 0.0f;         // 0x1b5630/0x1b549c: >= 200.0 -> target 0.0 (0x1b5664/0x1b54cc)
            else {
                tgt = a * 0.0046296306f;         // 0x1b563e/0x1b54aa (vmul s13 = acc * 0.0046296306)
                if (tgt < 0.1f) tgt = 0.1f;      // 0x1b5642/0x1b54ae + `it lt; vmov.lt` (floor 0.1)
            }
        } else {
            tgt = a * 0.013888891f;              // 0x1b556c/0x1b53ae (vmul s13 = acc * 0.013888891)
            if (tgt > 0.1f) tgt = 0.1f;          // 0x1b5570/0x1b53b2 + `it hi; vmov.hi` (cap 0.1)
            if (tgt < 0.0139f) tgt = 0.0139f;    // 0x1b5574/0x1b53b6 + `it lt; vmov.lt` (floor 0.0139)
        }
        return tgt;
    };
    if (acc == 0.0f) {
        cur = t.posB;
    } else {
        const float tgt = target(acc);
        if (acc >= 0.02f || !(acc > -0.02f)) {   // 0x1b5598 `bpl` (acc >= 0.02) else 0x1b55a6/0x1b53e8 `bgt` (acc > -0.02) -> reset
            cur = t.posB;
            if (cur != tgt && !(cur < tgt)) {    // only decelerates toward the target
                cur = cur + (tgt - cur) * 0.8f;  // 0x1b55c6/0x1b5408 `vmla s15 += (tgt - posB) * 0.8`
                t.posB = cur;
            }
        } else {
            acc = 0.0f;
            t.accel = 0.0f;
            t.posB = 0.0f;
            cur = 0.0f;
        }
    }
    float used;
    if (t.moveMode == 0) {                       // ___run 0x1b5548
        t.speed = cur;
        if (acc != 0.0f) t.accel = acc - cur;    // `accelPhase = fVar10 - fVar11` (inside the |acc| >= 0.02 arm)
        used = cur;
    } else {                                     // ___accel 0x1b5388: 0x1b5414 newSpeed = posParamA(+0x14) + speed(+0x10)
        float s = t.posA + t.speed;              // `posParamA + speed`
        if (s <= cur) t.speed = s; else { t.speed = cur; s = cur; }
        if (acc != 0.0f) t.accel = acc - s;
        used = s;
    }
    t.cum += used;
    return used;
}

inline void moveTrain(Train& t, const AreaRouteBinding& b) {
    const float used = advanceSpeed(t);
    RoutePosition p = t.route;
    if (b.move(p, -(static_cast<float>(t.neg) * used), t.trainType)) {   // RilMoveRoute; failure restores
        t.route = p;
        t.lastUsed = used;
    }
}

// procRilTrain (0x1b588c): the move functions of the live trains (slots 1,2) for one frame.
inline void moveAll(Sys& S, const AreaRouteBinding& b) {
    for (int k = 1; k < 3; ++k) {
        Train& t = S.tr[k];
        if (!t.used) continue;
        ++t.ageFrames;
        if (!readwaitMoves(t)) continue;   // the spawn frame + runState 1 / the __readwait frame: no movement yet
        t.bri.setTaikouBri(t.cum);               // TaikouControl's setTaikouBri 0x1c0f38 (one event per car per frame)
        t.bri.procDamp();                        // procBriTrain 0x1b2250's damping toward the window-type template
        moveTrain(t, b);
    }
}

// ---- __disptrain (0x1b4ee8): the pose of every car of one train ----
//
// Verified against the original's GL trace (lane run tk1: the car origins of the 11 cars of the oncoming train, see the pose test) and read
// in Ghidra and Binary Ninja. Per car i of the train's car list (queueTrainModelTime 0x1b3a64 builds the list: the trainform row's cars,
// REVERSED when lineDir * formSign < 1, then every id toggled by +-0x206 when formSign > 0; ids above 0x206 carry the model flag):
//   h = trainmdl +0x24, a = +0x28, b = +0x2c of the car's model row; m = (a + b) / 2; e = max(a, b) - m;
//   s_i = neg * h_0 - dirSign * neg * e_i + neg * sum_{k < i} (h_{k+1} + h_k)          (neg = negTrainId, dirSign = trainsys +0x10)
//   B = RoutePosToVector(route0, s_i + (dist0 - m)), A = RoutePosToVector(route0, s_i + m + dist0)   (trRilRoutePosToVector 0x208128)
//   objMatrix(root, ZVectorToMatrix(B - A)) with the translation (A + B) / 2   (no lift, no lateral term)
//   roll: objRotAbsI(body, 0, 0, angle) with angle = (int)(cant(route0, c_i + dist0) * 4096/360), negated when the car's flag is 0, + 0x1000
//         when negative, c_i = neg * h_0 + sum_{k < i} neg * (h_k + h_{k+1})        (trRilGetRouteCantAngle 0x208e40, degrees)
//   flag: __maptrain 0x1b2790 rotates the car's second object by objRotF(obj, 0, -3.14, 0) when the flag is 1 (parent of the body).
struct CarPose {
    float origin[3] = {0, 0, 0};   // objMatrix translation: the midpoint of the two bogie route points
    float axisX[3] = {1, 0, 0};    // ZVectorToMatrix columns: lateral (normalize(v x (0,-1,0))), up (Z x X), forward (normalize(v), the travel direction)
    float axisY[3] = {0, 1, 0};
    float axisZ[3] = {0, 0, 1};
    float rollRad = 0.0f;          // the cant roll about the local Z axis
    bool flipped = false;          // the model flag (the -3.14 rad turn about the local Y axis)
    // The exact inputs of graphics/train_chain.h (the absolute route points of __disptrain, before trRilVec2BaseVec, and the sampled cant in degrees).
    float front[3] = {0, 0, 0};    // A = trRilRoutePosToVector(route0, s + m + dist0)
    float rear[3] = {0, 0, 0};     // B = trRilRoutePosToVector(route0, s + dist0 - m)
    float cantDeg = 0.0f;          // trRilGetRouteCantAngle(route0, c + dist0)
    RoutePosition frontPos{}, rearPos{};   // the normalised route positions of A / B (audit dump)
    int part = 0;                  // the car's index in the trainform row (= its mesh part in the formation)
    int modelId = 0;               // the car's trainmdl id (alias normalised)
    bool valid = false;
};

inline bool routeVec(const AreaRouteBinding& b, int routeId, float dist, int trainType, float out[3], RoutePosition* normalised = nullptr) {
    RoutePosition p{routeId, 0.0f};
    if (!b.move(p, dist, trainType)) return false;      // RilForwordRoute / RilBackwordRoute normalisation of trRilRoutePosToVector
    if (normalised != nullptr) *normalised = p;
    return routePos(b, p, out);
}

inline bool poseTrain(const Train& t, const AreaRouteBinding& b, std::vector<CarPose>& out) {
    std::vector<CarLayout> lay;
    out.clear();
    if (!layoutTrain(t, lay)) return false;
    out.resize(lay.size());
    bool ok = true;
    for (size_t i = 0; i < lay.size(); ++i) {
        const CarLayout& cl = lay[i];
        CarPose& cp = out[i];
        cp.part = cl.part;
        cp.modelId = cl.modelId;
        cp.flipped = cl.flipped;
        float B[3], A[3];
        if (!routeVec(b, t.route.routeId, cl.s + (t.route.dist - cl.mid), t.trainType, B, &cp.rearPos) ||
            !routeVec(b, t.route.routeId, cl.s + cl.mid + t.route.dist, t.trainType, A, &cp.frontPos)) {
            ok = false;
            continue;
        }
        const float v[3] = {B[0] - A[0], B[1] - A[1], B[2] - A[2]};
        const float vl = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        const float dn[3] = {0.0f, -1.0f, 0.0f};
        float x[3] = {v[1] * dn[2] - v[2] * dn[1], v[2] * dn[0] - v[0] * dn[2], v[0] * dn[1] - v[1] * dn[0]};
        const float xl = std::sqrt(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]);
        if (!(vl > 1e-6f) || !(xl > 1e-6f)) { ok = false; continue; }
        for (int c = 0; c < 3; ++c) { cp.axisZ[c] = v[c] / vl; cp.axisX[c] = x[c] / xl; }
        cp.axisY[0] = cp.axisZ[1] * cp.axisX[2] - cp.axisZ[2] * cp.axisX[1];
        cp.axisY[1] = cp.axisZ[2] * cp.axisX[0] - cp.axisZ[0] * cp.axisX[2];
        cp.axisY[2] = cp.axisZ[0] * cp.axisX[1] - cp.axisZ[1] * cp.axisX[0];
        for (int c = 0; c < 3; ++c) cp.origin[c] = (A[c] + B[c]) * 0.5f;
        for (int c = 0; c < 3; ++c) { cp.front[c] = A[c]; cp.rear[c] = B[c]; }
        const float cantDeg = b.sampleCantDegrees(RoutePosition{t.route.routeId, cl.c + t.route.dist}, t.trainType);
        cp.cantDeg = cantDeg;
        int angle = static_cast<int>(cantDeg * (4096.0f / 360.0f));
        if (!cp.flipped) angle = -angle;
        if (angle < 0) angle += 0x1000;
        cp.rollRad = static_cast<float>(angle & 0xfff) * (6.2831855f / 4096.0f);   // one2pi: a 12-bit turn
        cp.valid = true;
    }
    return ok;
}

// ONE game frame: the original runs TaikouControl then procRilTrain once per game frame (commonMapFunc 0x1e777c, the 1/216 km/h literal at 0x1bf638
// is a per-frame step). The host calls this once per SIM frame, inside its sim-frame loop, so the other trains advance with the player's physics and
// the game clock at every frame rate. (It used to take the loop iteration's wall-clock dt and convert it to 60 Hz frames: called once per sim frame
// of an iteration that ran k sim frames, that advanced the trains k * k frames per iteration, 6 times too fast at 100 ms per iteration.)
// The game frames the next step() runs: one, plus the diagnostic preroll (DGF_TAIKOU_PREROLL) on the first live call, capped by the hold knob
// (DGF_TAIKOU_HOLD). Never a function of wall-clock time.
inline int framesToRun(Sys& S, const Ctx& c) {
    int n = 1;
    if (!S.prerolled && c.nextKey != -2) { S.prerolled = true; n += prerollFrames(); }
    if (holdFrames() > 0 && S.frames + n > holdFrames()) n = std::max(0, holdFrames() - S.frames);
    return n;
}

// __disptrain (0x1b4ee8, Ghidra and Binary Ninja agree), once per drawn frame after TaikouControl: the train's _riltrain +0x20 word is set to
// 500000.0 (0x48f42400) and takes the smallest, over the cars, of x^2 + z^2 + 4 y^2 of the car's midpoint (the middle of its two bogie route points)
// in base space (the player's train origin): the squared "distance" checkPassTrainSe and controlGameSe's pass-train clause read as gap20.
inline void updateMinDist(Sys& S, const Ctx& c) {
    for (int k = 1; k < 3; ++k) {
        Train& t = S.tr[k];
        if (!t.used) continue;
        std::vector<CarPose> poses;
        poseTrain(t, *c.binding, poses);
        float best = 500000.0f;
        for (const CarPose& cp : poses) {
            if (!cp.valid) continue;
            const float x = cp.origin[0] - c.player[0], y = cp.origin[1] - c.player[1], z = cp.origin[2] - c.player[2];
            const float d = x * x + z * z + y * y * 4.0f;
            if (d < best) best = d;
        }
        t.gap20 = best;
    }
}

inline void step(Sys& S, const Ctx& c, bool paused, const char* diagramTitle) {
    if (c.binding == nullptr || !c.binding->isValid()) return;
    S.playerForm = g_playerForm;
    if (!S.built) build(S, *c.binding, diagramTitle);
    if (paused) return;                          // `GameCondition << 0x1e >= 0` (PAUSE clear)
    int n = framesToRun(S, c);
    for (int i = 0; i < n; ++i) {
        control(S, c);
        moveAll(S, *c.binding);
        updateMinDist(S, c);
        ++S.frames;
        // DGF_TAIKOU_AHEAD: right after the first frame in which a train moved, run the extra frames (see aheadFrames()).
        if (!S.aheadDone && aheadFrames() > 0) {
            bool moved = false;
            for (int k = 1; k < 3; ++k)
                if (S.tr[k].used && S.tr[k].modelReady && S.tr[k].ageFrames > 1) moved = true;
            if (moved) {
                S.aheadDone = true;
                n += aheadFrames();
            }
        }
    }
}

}  // namespace tkrun
}  // namespace dgf
