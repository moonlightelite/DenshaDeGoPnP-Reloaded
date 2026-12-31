// route_loader.h — Route selection and game state initialization.
// Given a line (Yamanote/Chuo/Osaka/Tokaido), diagram (01-03+), and direction,
// loads the corresponding map.dat + areapacNN.dat, builds AreaRouteBinding,
// and initializes GameState with route-specific speed limits and MotorCapa tables.
//
// Spec: BLOCK_G_PROGRESSION.md G1-G3, BLOCK_E_PHYSICS.md (MotorCapa tables),
//       BLOCK_B_GAMELOOP.md (GameState initialization).

#pragma once
#include "asset_pipeline.h"
#include "../gamelogic/core_types.h"
#include "../gamelogic/physics.h"
#include "../gamelogic/physics_tables.h"
#include "../gamelogic/game_loop.h"
#include "../gamelogic/scoring.h"
#include "../gamelogic/menu.h"
#include <string>
#include <vector>

namespace dgf {

// ── Route selection ──
struct RouteSelection {
    int lineId = 0;       // 0=Yamanote, 1=Chuo, 2=Osaka, 3=Tokaido
    int diagramId = 1;    // 00=lecture, 01+=normal
    int direction = 0;    // 0=forward, 1=reverse
    const char* lineName = nullptr;
    const char* dirVariant = nullptr;  // "d" or "n"

    // Speed limits for this route (km/h)
    float routeSpeedLimit = 65.0f;   // Yamanote: 65, Chuo: 95, Osaka: 95, Tokaido: 130
    float atcSpeedLimit = 0.0f;      // 0 = no ATC
};

// ── Route speed limits by line ──
static constexpr float kYamanoteSpeedLimit = 65.0f;
static constexpr float kChuoSpeedLimit = 95.0f;
static constexpr float kOsakaSpeedLimit = 95.0f;
static constexpr float kTokaidoSpeedLimit = 130.0f;

inline float getRouteSpeedLimit(int lineId) {
    switch (lineId) {
        case 0: return kYamanoteSpeedLimit;  // Yamanote: 65 km/h
        case 1: return kChuoSpeedLimit;      // Chuo: 95 km/h
        case 2: return kOsakaSpeedLimit;     // Osaka: 95 km/h
        case 3: return kTokaidoSpeedLimit;   // Tokaido: 130 km/h
        default: return 65.0f;
    }
}

// ── Select a route by line ID and direction ──
inline RouteSelection selectRoute(int lineId, int diagramId, int direction) {
    RouteSelection sel;
    sel.lineId = lineId;
    sel.diagramId = diagramId;
    sel.direction = direction;
    sel.routeSpeedLimit = getRouteSpeedLimit(lineId);

    const char* lineNames[] = {"yamanote", "chuo", "osaka", "tokaido"};
    const char* dirVariants[] = {"d", "n"};
    sel.lineName = (lineId >= 0 && lineId <= 3) ? lineNames[lineId] : "unknown";
    sel.dirVariant = (direction >= 0 && direction <= 1) ? dirVariants[direction] : "d";

    return sel;
}

// ── Initialize game state for a route ──
// Loads MotorCapa tables, sets up physics, and binds the route to the game loop.
inline bool initRouteState(AssetPipeline& pipeline, RouteSelection& sel,
                           GameState& state, GameLoop& loop) {
    // Load MotorCapa tables if not already loaded
    if (!pipeline.motorTablesLoaded) {
        pipeline.loadMotorTables();
    }
    // Use the pipeline's persistent motorTablesView (outlives this call).
    // The view's pointers point into pipeline.motorTables storage.

    // Find the route data for this line/direction
    LoadedRoute* route = pipeline.loadRoute(sel.lineId, sel.dirVariant);
    if (!route || !route->valid) {
        return false;
    }

    // Initialize GameState
    state.mainMapMode = MainMapMode::Run;
    state.gameMode = GameMode::Driver;
    state.gameConditionBk = GameCond::RUNNING;
    state.gameCondition = state.gameConditionBk;
    state.train.speed = 0.0f;
    state.train.runMove = 0.0f;
    state.train.runDir = 1.0f;
    state.train.distStop = 1000.0f;
    state.train.runDist = 0.0f;
    state.train.notch = 0;
    state.train.brake = 0;
    state.train.comLim = sel.routeSpeedLimit;
    state.train.comAtc = sel.atcSpeedLimit;
    state.train.speedLimitIdx = 12;  // 65 km/h (index into limSpeed)
    state.train.gsensor = 0.0f;
    state.train.preRunMove = 0.0f;
    state.score.init();
    state.currentTime = 0;
    state.scheduledTime = 0;

    // Bind MotorCapa tables (DC motor model 0, formation 6: 6 axles, 460 kg)
    state.physics.motorTables = &pipeline.motorTablesView;
    state.physics.trainConfig.frontMotorModel = 0;
    state.physics.trainConfig.frontMotorWeight = 1.0f;
    state.physics.trainConfig.frontAxles = 6;
    state.physics.trainConfig.totalAxles = 6;
    state.physics.trainConfig.totalWeight = 460.0f;
    state.physics.trainConfig.frontRollingResistanceCoeff = 0.5f;
    state.physics.trainConfig.rearRollingResistanceCoeff = 0.5f;
    state.physics.trainConfig.totalLength = 20.0f;
    state.physics.weather = 0;
    state.physics.direc = 0;
    state.physics.limCr = 1;
    state.speedLimits.limRoute = sel.routeSpeedLimit;
    state.speedLimits.limAtc = sel.atcSpeedLimit;

    // Set up game loop mode
    loop.setModeEntry(MainMapMode::Run,
                      {nullptr, [](GameState&) { return 1; }, "runMap-test"});
    loop.setMainMapMode(static_cast<int>(MainMapMode::Run));
    return true;
}

// ── Station chain positions (playable slice) ──
// The Yamanote loop parameterized by global rail index 0..(loopEnd-1) with
// 29 station zones. Each zone's boundaries are the maphead lower bounds
// (which equal the areapac railStarts from the prior forensic pass). This
// derives a per-station chain position (meters along the loop from rail 0)
// by walking the recovered forward chain and mapping each boundary rail
// index onto it. Returns false when the line map is absent/incomplete.
// Loop order is fixed: chain origin at rail 0, closing back through station
// 28 (Yurakucho) to 0 (Tokyo).
inline bool buildStationChainPositions(const MapData& lineMap, float outPos[32],
                                       float* outLoopLength = nullptr) {
    // Walk the forward chain from the shared origin (see chainOriginRoute).
    int origin = MapData::chainOriginRoute(lineMap);
    std::vector<int> chain;
    std::vector<bool> seen(lineMap.routeTable.count, false);
    int cur = origin;
    while (cur >= 0 && static_cast<size_t>(cur) < lineMap.routeTable.count && !seen[cur]) {
        seen[cur] = true;
        chain.push_back(cur);
        const RouteTableEntry& e = lineMap.routeTable.entries[cur];
        cur = (e.forwardLinkAlt0 >= 0) ? e.forwardLinkAlt0 : e.forwardLinkAlt1;
    }
    if (chain.empty()) return false;

    // Cumulative meters along the chain (per-route length formula), plus the
    // transition edge consumed by RilForwordRoute between each route and its
    // successor — without the edges the station chains run short by the sum
    // of all edges (~238 m on the Yamanote B loop) and every stop distance
    // computed from them (runStopDist → the HUD 停車 display) skews.
    std::vector<double> cum(chain.size() + 1, 0.0);
    for (size_t i = 0; i < chain.size(); i++) {
        const RouteTableEntry& e = lineMap.routeTable.entries[chain[i]];
        cum[i + 1] = cum[i] + (e.pointCount - 1) * 1.25;
        if (i + 1 < chain.size()) {
            const int nxt = chain[i + 1];
            const float edge = (e.forwardLinkAlt0 == nxt) ? e.cantDivA
                               : (e.forwardLinkAlt1 == nxt) ? e.cantDivB
                                                            : 0.0f;
            if (edge > 0.0f && std::isfinite(edge)) cum[i + 1] += edge;
        }
    }
    const double loopLength = cum.back();
    if (loopLength <= 0.0) return false;
    // The rail axis is the route-length sum alone: every route satisfies
    // (railEndIdx-railStartIdx)*1.25 == (pointCount-1)*1.25, so routes tile
    // the axis exactly and the loop length has no room for the inter-route
    // transition edges (15326.25 m on the Yamanote A loop, not the
    // edge-inclusive 15525 m). The edge-augmented `cum` stays for station
    // positions (the ~238 m stop-distance skew fix above).
    double routeLengthSum = 0.0;
    for (size_t i = 0; i < chain.size(); i++) {
        const RouteTableEntry& e = lineMap.routeTable.entries[chain[i]];
        routeLengthSum += (e.pointCount - 1) * 1.25;
    }
    if (outLoopLength != nullptr) *outLoopLength = static_cast<float>(routeLengthSum);

    // Vehicle: rail index -> position on the chain. For an index exactly at a
    // route boundary, resolve to that route's span.
    auto posAtRail = [&](int rail) -> double {
        for (size_t i = 0; i < chain.size(); i++) {
            const RouteTableEntry& e = lineMap.routeTable.entries[chain[i]];
            if (rail >= e.railStartIdx && rail <= e.railEndIdx) {
                const int span = e.railEndIdx - e.railStartIdx;
                const double frac = (span > 0) ? (double)(rail - e.railStartIdx) / (double)span : 0.0;
                return cum[i] + frac * (e.pointCount - 1) * 1.25;
            }
        }
        return -1.0;
    };
    // Station k zone spans [head[k].lower, head[k+1].lower) for k in 0..26;
    // the closing segment beyond head[27].lower holds the final two stations
    // (27 Shimbashi, 28 Yurakucho) before the loop closes back to rail 0
    // (Tokyo). Use the zone midpoint so every adjacent pair — including the
    // 27→28→0 wrap — has a short, monotone delta.
    for (size_t k = 0; k < 27 && k + 1 < lineMap.mapHeads.size(); k++) {
        const int lo = lineMap.mapHeads[k].lowerBound;
        const int hi = lineMap.mapHeads[k + 1].lowerBound;
        if (lo < 0 || hi < lo) return false;
        const double p = posAtRail((lo + hi) / 2);
        if (p < 0.0) return false;
        outPos[k] = static_cast<float>(p);
    }
    // Station 27 / 28 split the closing segment [head27.lower, head27.upper].
    if (lineMap.mapHeads.size() <= 27) return false;
    {
        const int lo = lineMap.mapHeads[27].lowerBound;
        const int hi = lineMap.mapHeads[27].upperBound;
        if (lo < 0 || hi < lo) return false;
        const double p27 = posAtRail(lo + (hi - lo) * 0.40);
        const double p28 = posAtRail(lo + (hi - lo) * 0.85);
        if (p27 < 0.0 || p28 < 0.0) return false;
        outPos[27] = static_cast<float>(p27);
        outPos[28] = static_cast<float>(p28);
    }
    // The zones above are the clean-room loop order (zone c = station c, Tokyo
    // first); the station keys are the original's raw schedule keys
    // (raw = clean + 13 mod 29), so re-key the table to raw keys.
    {
        float clean[29];
        for (int c = 0; c < 29; ++c) clean[c] = outPos[c];
        for (int raw = 0; raw < 29; ++raw) outPos[raw] = clean[(raw + 16) % 29];
    }
    return true;
}

// ── Chain meters → route position ──
// Maps absolute loop meters (chain space, origin at rail 0) back onto the
// (routeId, within-route meters) used by AreaRouteBinding/samplePosition and
// the renderer. Walks the same forward chain as buildStationChainPositions
// (the shared chainOriginRoute — the two chains MUST agree).
inline RoutePosition routePositionAtChainMeters(const MapData& lineMap, float meters) {
    std::vector<int> chain;
    std::vector<bool> seen(lineMap.routeTable.count, false);
    int cur = MapData::chainOriginRoute(lineMap);
    while (cur >= 0 && static_cast<size_t>(cur) < lineMap.routeTable.count && !seen[cur]) {
        seen[cur] = true;
        chain.push_back(cur);
        const RouteTableEntry& e = lineMap.routeTable.entries[cur];
        cur = (e.forwardLinkAlt0 >= 0) ? e.forwardLinkAlt0 : e.forwardLinkAlt1;
    }
    float acc = 0.0f;
    for (size_t ci = 0; ci < chain.size(); ++ci) {
        const int routeId = chain[ci];
        const RouteTableEntry& e = lineMap.routeTable.entries[routeId];
        const float len = (e.pointCount - 1) * 1.25f;
        if (meters <= acc + len) return RoutePosition{routeId, meters - acc};
        acc += len;
        // The walker consumes the transition edge before entering the next
        // chain route — the resolver must mirror that or the resolved dist
        // skews by the accumulated edges.
        if (ci + 1 < chain.size()) {
            const int nxt = chain[ci + 1];
            const float edge = (e.forwardLinkAlt0 == nxt) ? e.cantDivA
                               : (e.forwardLinkAlt1 == nxt) ? e.cantDivB
                                                            : 0.0f;
            if (edge > 0.0f && std::isfinite(edge)) acc += edge;
        }
    }
    if (!chain.empty()) return RoutePosition{chain.back(), (lineMap.routeTable.entries[chain.back()].pointCount - 1) * 1.25f};
    return RoutePosition{-1, 0.0f};
}

// ── Rail-space meters → route position (point-to-point lines) ──
// Inverse of railPositionAt: finds the route whose rail span
// [railStartIdx*1.25, +len) contains the absolute meters and returns its
// map-space route id + within-route meters. The area pack's route table
// mirrors the map's by index (same count, same authoring order), so this
// route id/distance feeds AreaRouteBinding::samplePosition directly on the
// line switch — the chain walk cannot: it measures along the route-2 spur
// and would bind the run to the wrong corridor or fail hasPositionXYZ
// entirely. O(n) once per run start (n <= 3.2k) — fine.
inline RoutePosition railRoutePositionAt(const MapData& lineMap, float meters) {
    for (uint32_t i = 0; i < lineMap.routeTable.count; ++i) {
        const RouteTableEntry& e = lineMap.routeTable.entries[i];
        if (e.railStartIdx < 0) continue;
        const float start = e.railStartIdx * 1.25f;
        const float len = (e.pointCount - 1) * 1.25f;
        if (meters >= start && meters < start + len) {
            return RoutePosition{static_cast<int32_t>(i), meters - start};
        }
    }
    return RoutePosition{-1, 0.0f};
}

// ── Universal rail-space position resolver ──
// pos = railStartIdx*1.25 + dist for ANY (routeID, dist) on ANY line.
// DEFINED in map_data.h (shared with the event pipeline — the position
// rule must be the single one the run layer uses); see there for the
// kilometer-post proof and the chain-walk coverage comparison.
// The event-system build() picks this resolver when
// loopLength == 0 (point-to-point lines) and the chainMetersAt route-2
// walk when loopLength > 0 (the locked Yamanote loop).

// ── Travel step between consecutive authored stops (SHARED by
// buildRunItinerary and buildRunStationSequence — the two lists MUST agree
// or the stop itinerary and the active-station/DistNext cursor drift
// apart) ──
// loopLength > 0 = closed loop (Yamanote). A FORWARD run's chain ascends,
// so a negative delta is the seam crossing: travel the long way around.
// A REVERSE run (stage direction 0 — the train runs AGAINST the route
// links: A09/A10, the outer-loop full course) walks the chain DOWN, one
// station spacing per leg; only the seam crossing increments. Negate the
// delta first, then apply the same wrap rule. (The former direction-blind
// rule wrapped EVERY decrementing step by a full loop: each reverse
// full-course leg became loopLength - spacing ~14 km, the train served one
// station per lap and the row-9 autodrive census reached 171 km / 12
// arrivals in 3 h without completing.)
// loopLength == 0 = point-to-point line (Tokaido/Chuo): the train reverses
// at the terminal, so each step is the short arc |delta| — cumulative
// travel stays monotone.
// loopLength < 0 = BIDIRECTIONAL ring (Osaka: 9 of 13 diagrams cross
// the S18<->S0 seam, incl. two full-loop runs): the signed minimal arc
// on the ring closes the seam at |1429 m| in BOTH directions. Ring
// magnitude = the last station's position (27359 m; the station arcs
// partition the ring exactly: pos[18]-pos[0] + 1429 m seam).
inline float runTravelStep(float prevAbs, float abs, float loopLength,
                           bool reverse) {
    float delta = abs - prevAbs;
    if (loopLength > 0.0f) {
        if (reverse) delta = -delta;
        if (delta < -1.0f) delta += loopLength;
    } else if (loopLength < 0.0f) {
        const float L = -loopLength;
        if (delta > L * 0.5f) delta -= L;
        if (delta < -L * 0.5f) delta += L;
        if (delta < 0.0f) delta = -delta;
    } else if (delta < 0.0f) {
        delta = -delta;
    }
    return delta;
}

// Run travel direction from the authored stop order: a reverse diagram
// lists its stops in DESCENDING station-key order (A09/A10). Same rule
// buildRunItinerary has always used for its outReverse output; hoisted
// here so both builders know the direction BEFORE the walk (the loop wrap
// rule needs it) and stay in agreement.
inline bool runOrderIsReverse(const std::vector<int>& keys) {
    for (size_t i = 1; i < keys.size(); ++i) {
        if (keys[i] == keys[i - 1]) continue;
        return keys[i] < keys[i - 1];
    }
    return false;
}

inline bool buildRunItinerary(const DiagramSchedule& dia, const float stationPos[32],
                              float loopLength, std::vector<float>& outDist,
                              std::vector<int>& outKeys, bool& outReverse,
                              const std::vector<float>* rowPos = nullptr) {
    outDist.clear();
    outKeys.clear();
    outReverse = false;
    if (dia.stops.empty()) return false;
    if (rowPos != nullptr) {
        // Per-ROW positions (run_stations.h framePos: the station table's metres in the run's continuous frame, one per authored row): the stops
        // are the rows of mode 1 in order, the travel step is the plain |delta| (a station key can appear twice in a run, a loop-closing diagram's
        // first and last stop; the key-indexed table cannot place both).
        size_t stop = 0;
        float cursor = 0.0f, prev = 0.0f;
        for (size_t r = 0; r < rowPos->size() && r < dia.stationSeqModes.size() && stop < dia.stops.size(); ++r) {
            if (dia.stationSeqModes[r] == 0) continue;
            const float p = (*rowPos)[r];
            if (stop > 0) cursor += std::fabs(p - prev);
            prev = p;
            outDist.push_back(cursor);
            outKeys.push_back(dia.stops[stop].stationKey);
            ++stop;
        }
        if (stop != dia.stops.size()) { outDist.clear(); outKeys.clear(); return false; }
        for (size_t i = 1; i < dia.stops.size(); i++) {
            if (dia.stops[i].stationKey == dia.stops[i - 1].stationKey) continue;
            outReverse = dia.stops[i].stationKey < dia.stops[i - 1].stationKey;
            break;
        }
        return true;
    }
    outKeys.reserve(dia.stops.size());
    for (const ScheduleStop& s : dia.stops) {
        if (s.stationKey < 0 || s.stationKey >= 32) return false;
        outKeys.push_back(s.stationKey);
    }
    const bool reverse = runOrderIsReverse(outKeys);
    outReverse = reverse;
    float cursor = 0.0f;      // cumulative travel distance
    float prevAbs = -1.0f;    // previous stop's absolute loop position
    for (size_t i = 0; i < dia.stops.size(); i++) {
        const ScheduleStop& s = dia.stops[i];
        const float abs = stationPos[s.stationKey];
        if (abs < 0.0f) return false;
        if (i > 0) cursor += runTravelStep(prevAbs, abs, loopLength, reverse);
        prevAbs = abs;
        outDist.push_back(cursor);
    }
    return true;
}

// ── Per-line station positions (sel-0x15 first-N, order-matched) ──
// The binary builds each line's StationList at runtime from the normalized
// event list, counting selector-0x15 events (trStInitMainStationTable
// 0x20ed5c: count loop matches selector == group-header +0x50 == 0x15) and
// storing each event's route/dist into the 0x500-byte stop records. The
// clean-room equivalent: schedule station keys are contiguous 0..N-1 per
// lines, menu order: CHUO 0..31, OSAKA 0..18, TOKAIDO 0..27 (verified from
// the diagram key spans), catalog order = ascending rail order, so the k-th sorted
// sel-0x15 position maps to key k. Validated against real line lengths:
// CHUO 0.95..43.1 km, OSAKA 1.43..25.9 km, TOKAIDO 1.16..54.4 km — the spans
// match the real sections; sel-2 events mixed in compress them to
// 46/16.7 km, so 0x15-only is the correct station class). Yamanote keeps
// the locked 29-mapHead zone-midpoint path (buildStationChainPositions).
inline int buildLineStationPositions(const MapData& lineMap, int stationCount,
                                     float outPos[], int outCount) {
    if (stationCount <= 0 || outCount <= 0 || stationCount > outCount) return 0;
    std::vector<float> ev;
    ev.reserve(256);
    for (const RailTrigEntry& r : lineMap.eventTable.entries) {
        if (r.routeID < 0) break;
        if (r.selector != 0x15) continue;
        const float p = railPositionAt(lineMap, r.routeID, r.dist);
        if (p >= 0.0f) ev.push_back(p);
    }
    if (ev.size() < static_cast<size_t>(stationCount)) return 0;
    std::sort(ev.begin(), ev.end());
    // Dedup platform-adjacent markers (one per 100 m zone: the two-door
    // sides and approach repeaters collapse; distinct stations are km
    // apart). The 0x15 spans are validated above; 100 m is safe on every
    // line (OSA 38 markers -> 19 zones = exactly 2x the 19 keys).
    std::vector<float> ded;
    for (float p : ev) {
        if (ded.empty() || p - ded.back() > 100.0f) ded.push_back(p);
    }
    if (ded.size() < static_cast<size_t>(stationCount)) return 0;
    for (int i = 0; i < stationCount; ++i) outPos[i] = ded[static_cast<size_t>(i)];
    return stationCount;
}

// ── Stop scheduled times (seconds-of-day) from a diagram ──
inline std::vector<int> stopTimesOfDay(const DiagramSchedule& dia) {
    std::vector<int> times;
    times.reserve(dia.stops.size());
    for (const ScheduleStop& s : dia.stops) times.push_back(stopScheduledSeconds(s));
    return times;
}

// ── Start a run from a selected diagram (called at departure) ──
// Populates GameState.runStopDist/runStopKeys/loopLength/runReverse and seeds
// the train at the first stop's platform (runStartAbs; distStop = 0 there,
// matching getDistStop at the departure platform).
// ── Run station sequence (full authored order, incl. pass stations) ──
// The binary keys the teitsu/taikou chains and the schedule cursor against
// the ACTIVE station, which advances at every authored station — including
// mode-0 pass stations (eventPassLine 0x1be958, selector-2/0x15 gate). The
// itinerary stop list covers mode-1 only; this builder mirrors the full
// authored sequence (stationSeqKeys/Modes) with cumulative meters in the
// same run space as runStopDist (wrap-aware, like buildRunItinerary).
inline int buildRunStationSequence(const DiagramSchedule& dia,
                                   const float stationPos[32],
                                   float loopLength,
                                   std::vector<int>& outKeys,
                                   std::vector<float>& outPos,
                                   std::vector<int>& outModes,
                                   const std::vector<float>* rowPos = nullptr) {
    outKeys.clear();
    outPos.clear();
    outModes.clear();
    const std::vector<int>& keys = dia.stationSeqKeys;
    const std::vector<int>& modes = dia.stationSeqModes;
    if (keys.empty()) return 0;
    if (rowPos != nullptr && rowPos->size() != keys.size()) return 0;
    // Same direction law as buildRunItinerary: the authored key order
    // decides (a reverse diagram lists DESCENDING keys), and the travel
    // step is the shared runTravelStep — the stop itinerary and this
    // cursor MUST stay in one travel space.
    const bool reverse = runOrderIsReverse(keys);
    float cursor = 0.0f;
    float prevAbs = -1.0f;
    for (size_t i = 0; i < keys.size(); ++i) {
        if (keys[i] < 0 || keys[i] >= 32) return 0;
        const float abs = rowPos != nullptr ? (*rowPos)[i] : stationPos[keys[i]];
        if (rowPos == nullptr && abs < 0.0f) return 0;
        if (i > 0) cursor += rowPos != nullptr ? std::fabs(abs - prevAbs) : runTravelStep(prevAbs, abs, loopLength, reverse);
        prevAbs = abs;
        outKeys.push_back(keys[i]);
        outPos.push_back(cursor);
        outModes.push_back((i < modes.size() && modes[i] != 0) ? 1 : 0);
    }
    return static_cast<int>(outKeys.size());
}

inline bool beginRunFromDiagram(const DiagramSchedule& dia, const float stationPos[32],
                                float loopLength, GameState& state,
                                const std::vector<float>* rowPos = nullptr) {
    if (dia.stops.empty()) return false;
    bool reverse = false;
    if (!buildRunItinerary(dia, stationPos, loopLength, state.runStopDist,
                           state.runStopKeys, reverse, rowPos)) {
        return false;
    }
    ++state.runSerial;   // a run starts (the original's initMapMainAfter: InitSunFlare)
    state.runStationSeqCam = dia.stationSeqCamWords;   // the schedule rows' +0x1c words (scheduleRowWord1c)
    state.runStationSeqTime = dia.stationSeqTimes;     // the schedule rows' times of day (judgePassStationTime's reference)
    state.runStationSeqStart = dia.stationSeqStart;    // GetStartTime of every row (the time challenge's base: GameState::getStartTimeActive)
    state.runDoorSides.clear();
    state.runDoorSides.reserve(dia.stops.size());
    for (const ScheduleStop& s : dia.stops) state.runDoorSides.push_back(s.doorSide);
    state.runStopDwell.clear();
    state.runStopDwell.reserve(dia.stops.size());
    for (const ScheduleStop& s : dia.stops)
        state.runStopDwell.push_back((s.dwellSeconds & 0xffff) + 2183);
    state.runStopDwellSec.clear();
    for (const ScheduleStop& s : dia.stops) state.runStopDwellSec.push_back(s.dwellSeconds);
    state.runStopRate.clear();
    for (const ScheduleStop& s : dia.stops) state.runStopRate.push_back(s.rateDisplay);
    state.runReverse = reverse;
    state.loopLength = loopLength;
    state.runStartAbs = stationPos[dia.stops[0].stationKey];
    state.runProgress = 0.0f;
    // Full authored station sequence (mode 0 + 1): the active-station cursor
    // the teitsu/taikou chains and the schedule key off (eventPassLine
    // advances it through pass stations). activeStation = the CURRENT
    // authored station (seq[0] = the departure platform); the arm key and
    // DistNext target seq[activeStation+1] — the next station AHEAD.
    const int seqN = buildRunStationSequence(
        dia, stationPos, loopLength, state.runStationSeqKeys,
        state.runStationSeqPos, state.runStationSeqMode, rowPos);
    state.activeStation = 0;
    state.activeStationKey =
        seqN > 1 ? state.runStationSeqKeys[1] : -1;
    // The departure platform is stop 0 (already served); the first *target*
    // is stop 1, so the run starts pointed at the first real hop.
    state.itineraryIndex = state.runStopDist.size() > 1 ? 1 : 0;
    state.stationIndex = 0;
    state.contStation = 0;    // stationStat+0x24 (0x6ec160): the run-start ordinal (initMapFunc 0x1e76c0 stores stationStat+8 = activeStation = 0)
    state.wideStopFlag = 0;   // stationStat+0x28 (0x6ec164): trStInitMainStation 0x2107f0 clears the judged flag at the map start
    // The run starts parked AT stop 0's platform — that stop is already
    // served (the departure IS the arrival); latch it so the departure
    // platform does not re-trigger the stop-line judgment.
    state.arrivalJudged = true;
    state.departureDone = false;
    state.runStopTimes = stopTimesOfDay(dia);
    state.runStopTimeAdjust.clear();
    state.runStopTimeThreshold.clear();
    for (const ScheduleStop& s : dia.stops) {
        state.runStopTimeAdjust.push_back(s.timeAdjust);
        state.runStopTimeThreshold.push_back(s.timeThreshold);
    }
    state.runStopDepart.clear();   // GetStartTime 0x2135d4: h*3600 + m*60 + s, plus the row's +8 word (timeAdjust) for every stop but the first
    for (size_t i = 0; i < dia.stops.size(); ++i)
        state.runStopDepart.push_back(stopScheduledSeconds(dia.stops[i]) + (i == 0 ? 0 : dia.stops[i].timeAdjust));
    // TimeCtl seeding (binary InitTimeCtl path): the game clock starts at the
    // departure station's scheduled time, and the late-time reference is the
    // NEXT stop's scheduled arrival (judgeLateTime compares the growing game
    // clock against it once per simulated second; a 0-vs-0 reference would
    // go >15 s late before the first hop even starts).
    state.currentTime = state.runStopTimes.empty() ? 0 : state.runStopTimes[0];
    state.scheduledTime = state.runStopTimes.size() > 1
                              ? state.runStopTimes[1]
                              : state.currentTime;
    // InitTimeCtl 0x213630 (param -1 / 1): gs+0x318 = the scheduled time of the next RECORD, row 1 of the authored sequence - a pass station when one follows the
    // departure (Chuo 20: the original's Arr. row reads the pass station's 08:31:17, not the first stop's time).
    if (state.runStationSeqTime.size() > 1) state.scheduledTime = state.runStationSeqTime[1];
    state.timecnt = 0;
    // distStop = distance from the current position to the next stop along
    // the travel direction. At the departure platform, stop 0 is *behind*
    // the train; the first real target is stop 1 (or stop 0 for a 1-stop
    // lecture). Seeds the same value trStUpdateDist would produce.
    state.train.distStop = state.runStopDist.size() > 1 ? state.runStopDist[1] : 0.0f;
    // Conductor station judging restarts at the departure platform.
    state.conductor = ConductorStationState{};
    // Replay VCR restarts with the run (fresh or continued); the recording
    // itself is armed by the run layer after this call.
    state.replay.reset();
    return true;
}

// ── Save loader ──
// SaveReg.xml filesystem wiring. The save format is already implemented in save.h
// (SavePayload, Base64 encode/decode, setClearData, setRouteRunDone).
// This module provides the filesystem path resolution and load/save wrappers.
struct SaveLoader {
    std::string savePath;

    // Load SaveReg.xml from disk
    // Returns empty payload on failure (new game)
    // (Implementation in save.h: decodeSaveReg)

    // Save SaveReg.xml to disk
    // (Implementation in save.h: encodeSaveReg)

    // Resolve save path
    static std::string resolveSavePath() {
#ifdef _WIN32
        const char* appdata = std::getenv("APPDATA");
        if (appdata) return std::string(appdata) + "/DenshaDeGo";
        return "save";
#else
        const char* home = std::getenv("XDG_DATA_HOME");
        if (!home) home = std::getenv("HOME");
        if (home) return std::string(home) + "/.local/share/densha_de_go";
        return "save";
#endif
    }
};

// ── Replay station-seek (entryReplay mode 3: changeStation then resume) ──
// Repositions a run whose itinerary is already built so it resumes at the
// selected stop's platform, pointed at the next hop. Returns the index the
// train now sits at (-1 when the range is invalid and nothing changes).
inline int applyReplaySeek(GameState& state, int fromStation) {
    const int count = static_cast<int>(state.runStopDist.size());
    if (fromStation < 0 || fromStation >= count) return -1;
    state.runProgress = state.runStopDist[fromStation];
    state.itineraryIndex = fromStation + 1;
    state.stationIndex = fromStation;
    // DGF_EVENT_FRAME=orig (knob-on, evtsys::build): the run's frame base stays the run start (evAbsStart). runProgress
    // is already in that frame (cab-relative, the same origin as the knob-on event list), so the seek must not replace
    // the base with the progress. Knob off: master (runStartAbs = runProgress).
    if (!state.evFrameOn) state.runStartAbs = state.runProgress;
    state.train.distStop =
        (fromStation + 1 < count) ? state.runStopDist[fromStation + 1]
                                        - state.runProgress
                                  : 0.0f;
    return fromStation;
}

}  // namespace dgf
