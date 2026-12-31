// progression.h — Station progression & timetable (clean-room reimplementation of Block G1-G3).
// Spec: BLOCK_G_PROGRESSION.md, spec/structs/dgf_state_structs.h, spec/tables/unlock_dependency.md.
// This is NEW code written against the spec, not decompiled C.

#pragma once
#include "core_types.h"
#include "scoring.h"
#include "../save/save.h"
#include <cstdint>
#include <vector>

namespace dgf {

// ── Station status (DGF_StationStatus, spec/structs/dgf_state_structs.h) ──
struct StationStatus {
    int  stationId;           // +0x00
    int  changeGameDataNo;    // +0x04
    int  stationFlags;        // +0x0c
    int  maxEndStation;       // +0x10
    int  nextStationIndex;    // +0x14
    int  trainMax;            // +0x34
};

// ── Game data record (0x28 bytes per station, schedule at +0x14) ──
struct GameDataRecord {
    uint32_t scheduleTime;    // +0x14: scheduled arrival time (seconds)
    uint32_t dwellTime;       // dwell time at station (seconds)
    uint32_t runDistance;     // section run distance
};

// ── Route/diagram data ──
struct RouteData {
    int lineId;          // 0=Yamanote, 1=Chuo, 2=Osaka, 3=Tokaido
    int diagramId;       // 00=lecture, 01+=normal
    int direction;       // 0=forward, 1=reverse (or sub-route index)
    int maxStations;     // number of stations in this diagram
};

// ── Timetable ──
struct Timetable {
    std::vector<GameDataRecord> records;  // per-station schedule
    int currentTime = 0;       // gameStatus+0x314 (current game time, seconds)
    int scheduledTime = 0;    // gameStatus+0x318 (scheduled time, seconds)
    int dwellTime = 0;        // dwell time at current station
};

// ── InitTimeCtl (0x2137ec) — initialize time control ──
inline void initTimeCtl(Timetable& tt, int startTime) {
    tt.currentTime = startTime;
    tt.scheduledTime = startTime;
    tt.dwellTime = 0;
}

// ── TimeCtl — advance game time by one second ──
// Called from commonMapFunc each active frame.
// Freezes if GameCondition & TIME_STOP_MASK (0x402) is set.
inline void timeCtl(Timetable& tt, const GameState& state) {
    if (state.gameCondition & GameCond::TIME_STOP_MASK) return;  // frozen
    // TimeCtl increments by 1 second per simulated second (not per frame)
    // The original uses a sub-frame accumulator; simplified to 1/sec here
    tt.currentTime++;
}

// ── judgeLateTime (0x1c6498) — Category 1 penalty ──
// Timetable form of scoring.h's judgeLateTime(delta, mode, profile, tier): the onset and the repeat interval come from judgeTbl
// (row = the Enjoy flag, tier = dia_status+0x14), not a fixed 15 s.
inline void judgeLateTime(ScoreStatus& score, const Timetable& tt, int gameMode, int profile, int tier = 0) {
    judgeLateTime(score, tt.currentTime - tt.scheduledTime, gameMode, profile, tier);
}

// ── getStationStatus (0x20ec08) ──
inline StationStatus getStationStatus(int stationIndex, const std::vector<StationStatus>& stations) {
    if (stationIndex >= 0 && stationIndex < static_cast<int>(stations.size())) {
        return stations[stationIndex];
    }
    return {};
}

// ── setStationStatus (0x20ec10) ──
inline void setStationStatus(std::vector<StationStatus>& stations, int index, const StationStatus& status) {
    if (index >= 0 && index < static_cast<int>(stations.size())) {
        stations[index] = status;
    }
}

// ── Get_Diano_Nor (0x219d10) — diagram number from menuwk ──
// Returns the selected diagram index.
// diagram 00 = lecture/tutorial, 01+ = normal driving
// Now in menu.h (getDianoNor is a MenuState accessor)

// ── Route/diagram selection ──
// 4 driver lines: Yamanote (0), Chuo (1), Osaka (2), Tokaido (3)
// Each line has multiple diagrams (01-03+), each diagram has sub-routes (horizontal Left/Right).
// Diagram 00 is always lecture/tutorial.
// Credit-priced diagrams (like Yamanote 03, cost 25,000) start at
// availability_state 2 and are bought in the menu (trainbuyq_choice).

struct DiagramInfo {
    int lineId;       // 0=Yamanote, 1=Chuo, 2=Osaka, 3=Tokaido
    int diagramId;    // 00=lecture, 01+=normal
    int direction;    // sub-route index (horizontal selection)
    int availability; // 0=cleared, 1=playable, 2=purchasable, 3=secret
    bool isLecture;   // true if diagramId == 0
};

// ── Route availability check ──
// Checks if a diagram is selectable in the diagram-select menu.
// availability_state (initPlayerData 0x2059c8 / Tableset_Perflg_Yam 0x2221e0 /
// trainbuyq_choice 0x1f0118, both decompilers):
//   0 = fully cleared (every sub-route done, setRouteRunDone's flip) — playable,
//       and the whole-route chip of the route-select page unlocks
//   1 = playable (the fresh-card default of every diagram without a price)
//   2 = purchasable (a fresh-card diagram with a metadata +0x38 price: the menu
//       row shows the price; trainbuyq_choice buys it for credits)
//   3 = secret (the fresh-card default of {5,10,24,29,40,42,56,60}: the menu row
//       shows the "?" lock; setClearData's unlock table promotes it to 2)
inline bool isDiagramAvailable(const SavePayload& save, int diagramIdx) {
    if (diagramIdx < 0 || diagramIdx >= 78) return false;
    const int st = save.diagrams[diagramIdx].availability_state;
    return st == 0 || st == 1;
}

// ── getRouteMax_direct(diagram) — route-selection upper bound ──
// The original does not derive this from the save file or from a fixed common
// value.  It reads six metadata boundary words at DGF_DiagramMetadata+0x20,
// then returns the index immediately before the first -1 sentinel.  If all
// six words are populated, the upper bound is 5; if the first word is -1, the
// result is -1 (no selectable sub-route).  Callers use this as an inclusive
// selection maximum when updating route-completion state.
struct DiagramRouteBounds {
    int32_t boundary[6] = {-1, -1, -1, -1, -1, -1};
};

inline int getRouteMaxDirect(const DiagramRouteBounds& bounds) {
    for (int i = 0; i < 6; ++i) {
        if (bounds.boundary[i] == -1) return i - 1;
    }
    return 5;
}

// ── setRouteRunDone — mark one route_complete flag ──
// (already implemented in save.h)

// ── setClearData — persist a completed run ──
// (already implemented in save.h)

}  // namespace dgf
