// schedule.h — Station catalog and per-diagram timetables for the playable
// vertical slice (clean-room authored data, values recovered from the binary's
// static `schedule_Yam_*` tables this session — see docs/PLAYABLE_SLICE.md).
// Spec: BLOCK_G_PROGRESSION.md (StationScheduleData 0x28-byte records).
// This is NEW data written against the spec, not decompiled C.
//
// Record layout recovered from the ELF (matches map_data.h StationScheduleData):
//   +0x00 int16 station key (-1 = terminator)
//   +0x02 int16 mode (1 = stop, 0 = non-stop)
//   +0x04 hour, +0x05 minute, +0x06 departure second, +0x07 zero
//   +0x08 time adjust seconds, +0x0C rate display, +0x10 threshold
//   +0x14 dwell seconds, +0x24 door side (0/1)
//
// Station keys are Yamanote-loop order 0..28: 0=Tokyo, 1=Kanda, 2=Akihabara,
// 3=Okachimachi, 4=Ueno, 5=Uguisudani, 6=Nippori, 7=Nishi-Nippori, 8=Tabata,
// 9=Komagome, 10=Sugamo, 11=Otsuka, 12=Ikebukuro, 13=Mejiro, 14=Takadanobaba,
// 15=Shin-Okubo, 16=Shinjuku, 17=Yoyogi, 18=Harajuku, 19=Shibuya, 20=Ebisu,
// 21=Meguro, 22=Gotanda, 23=Osaki, 24=Shinagawa, 25=Tamachi, 26=Hamamatsucho,
// 27=Shimbashi, 28=Yurakucho.  The physical loop closes 28 → 0.

#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <vector>
#include "line_schedule_data.h"
#include "announce_data.h"
#include "stage_data.h"   // diagramLineId / globalDiagramForScheduleName

namespace dgf {

// ── Station catalog (29 Yamanote stations, loop order) ──
struct StationInfo {
    int key;                 // 0..28
    const char* name;        // display name
    const char* romaji;      // subtitle
};

inline const StationInfo kYamanoteStations[29] = {
    {0, "SHINJUKU", "Shinjuku"}, {1, "YOYOGI", "Yoyogi"},
    {2, "HARAJUKU", "Harajuku"}, {3, "SHIBUYA", "Shibuya"},
    {4, "EBISU", "Ebisu"}, {5, "MEGURO", "Meguro"},
    {6, "GOTANDA", "Gotanda"}, {7, "OSAKI", "Osaki"},
    {8, "SHINAGAWA", "Shinagawa"}, {9, "TAMACHI", "Tamachi"},
    {10, "HAMAMATSUCHO", "Hamamatsucho"}, {11, "SHIMBASHI", "Shimbashi"},
    {12, "YURAKUCHO", "Yurakucho"}, {13, "TOKYO", "Tokyo"},
    {14, "KANDA", "Kanda"}, {15, "AKIHABARA", "Akihabara"},
    {16, "OKACHIMACHI", "Okachimachi"}, {17, "UENO", "Ueno"},
    {18, "UGUISUDANI", "Uguisudani"}, {19, "NIPPORI", "Nippori"},
    {20, "NISHI-NIPPORI", "Nishi-Nippori"}, {21, "TABATA", "Tabata"},
    {22, "KOMAGOME", "Komagome"}, {23, "SUGAMO", "Sugamo"},
    {24, "OTSUKA", "Otsuka"}, {25, "IKEBUKURO", "Ikebukuro"},
    {26, "MEJIRO", "Mejiro"}, {27, "TAKADANOBABA", "Takadanobaba"},
    {28, "SHIN-OKUBO", "Shin-Okubo"},
};

inline const char* stationName(int key) {
    if (key >= 0 && key < 29) return kYamanoteStations[key].name;
    return "?";
}

// ── Recovered authored schedule-chain station positions, Yamanote B ──
// Read from the original's runtime station table (_StationList 0x6ec138,
// tag +0x58 — trStInitMainStationTable 0x20ed5c copies the event source's
// +0xc chain metres) while it drove the yamanoteb_d map on the RPI5.
// These are the timetable distances the original's HUD 停車 display uses
// (OSAKI→SHINAGAWA 2052.2 m ≈ the HUD's 2054 m at departure) and they
// match the real-world Yamanote leg lengths. s[0] = OSAKI … s[18] =
// IKEBUKURO, the yamanoteb_d variant's 19 stations in run order;
// kYamanoteBSchedKeys maps them onto this clean room's station keys
// (the loop order TOKYO=0 … YURAKUCHO=28).
// The yamanotea_d variant's table is NOT yet recovered (the original only
// populates the active variant's tags); its keys keep the maphead-zone
// estimates until a yamanotea run is captured on the RPI5.
constexpr float kYamanoteBSchedChain[19] = {
    1197.2f,  // OSAKI          (key 23)
    3249.4f,  // SHINAGAWA      (key 24)
    5487.5f,  // TAMACHI        (key 25)
    6934.4f,  // HAMAMATSUCHO   (key 26)
    8198.7f,  // SHIMBASHI      (key 27)
    9277.4f,  // YURAKUCHO      (key 28)
    10081.2f, // TOKYO          (key 0)
    11286.8f, // KANDA          (key 1)
    12113.1f, // AKIHABARA      (key 2)
    13090.5f, // OKACHIMACHI    (key 3)
    13798.1f, // UENO           (key 4)
    14854.8f, // UGUISUDANI     (key 5)
    15751.2f, // NIPPORI        (key 6)
    16415.5f, // NISHI-NIPPORI  (key 7)
    17159.3f, // TABATA         (key 8)
    18624.9f, // KOMAGOME       (key 9)
    19464.8f, // SUGAMO         (key 10)
    20628.6f, // OTSUKA         (key 11)
    22485.6f, // IKEBUKURO      (key 12)
};
constexpr int kYamanoteBSchedKeys[19] = {
    7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25,
};
// Station-keyed start markers on the Yamanote B map (yamanoteb_d; base start
// route kYamanoteBBaseStartRoute), raw schedule keys: the station's sel-0x15
// event (route, dist) ON the Alt0 walk from the OSAKI marker (the player's
// route law: _CurrentPoint = stage point bank 0, see main.cpp), exact event
// floats. Every station has several parallel sel-0x15 events within a few map
// positions of each other (one per track); the earlier table picked, for
// HAMAMATSUCHO / SHIMBASHI / TOKYO / KANDA / AKIHABARA / UENO / IKEBUKURO, the
// parallel event on a branch track that the Alt0 walk never visits (generic
// routes 1596, 1722, 2644, 2741, 2795, 1883, 2311). The on-path events fit the
// station chain (kYamanoteBSchedChain) like the verified ones: the walk
// distance from the OSAKI marker minus the tag gap is 0..18 m at all 19 stations;
// at SHINAGAWA the original's own _StopRoutePos is exactly this event
// (route 671 d186.043884, read from its memory by the hud_data agent).
//
// These are WORLD positions: where the original puts the cab (the train front)
// when the run starts / the train stops at that station (MapSet @0x1ed92c,
// trStInitMainStation @0x210780). The schedule chain TAGS (kYamanoteBSchedChain)
// are ~101-121 m behind the markers (about half an 11-car E231, captures/
// 2026-10-17_inplay/marker_table.txt): the tag is the platform reference, the
// marker is the cab stop. Evidence for OSAKI (2026-10-17): the original's Osaki
// standstill frame (orig_p0.png) shows the crossover (end of route 2265, branch
// 552) 35-65 m ahead and the platform ending ~13 m ahead; with the cab at route
// 2336 d20.8 the projected rails land on the visible rails (a rail-line
// brightness fit over the cab's rail index peaks at route 2336 d19.7-20.3),
// with the cab at route 45 d12.2 (tag 1197.2 read as a world rail metre) the
// crossover would be 140 m ahead. The HUD distance agrees: the route-graph walk
// from this marker to the SHINAGAWA marker (route 671 d186.04) is 2054.000 m,
// the original's "2054 m" (trStUpdateDist = RilGetRoutePosDistForword between
// route positions, not tag-chain metres: the tag gap is 2052.2).
struct StationRouteMarker {
    int stationKey;   // raw schedule key
    int routeId;
    float dist;
};
constexpr int kYamanoteBBaseStartRoute = 35;
constexpr StationRouteMarker kYamanoteBStartMarkers[19] = {
    {7, 2336, 20.79024f}, {8, 671, 186.04388f}, {9, 74, 153.77039f}, {10, 81, 96.14303f}, {11, 1719, 20.04867f}, {12, 99, 71.12386f}, {13, 2632, 3.53827f}, {14, 2544, 101.76218f}, {15, 2550, 149.47255f}, {16, 1824, 53.59244f}, {17, 110, 161.33968f}, {18, 115, 129.03450f}, {19, 122, 20.94713f}, {20, 126, 14.94429f}, {21, 18, 13.30626f}, {22, 9, 130.06526f}, {23, 131, 11.71451f}, {24, 7, 208.84302f}, {25, 2312, 41.24209f},
};
// SUPERSEDED (2026-10-17, unused): an inference of the OSAKI stop from the station
// chain tag 1197.2 (kYamanoteBSchedChain[0]) walked from the base start route
// (route 518 at 71.1 m). The tag is not the cab position (see the marker table
// above): the original's cab starts at the OSAKI marker, route 2336 d20.79.
constexpr StationRouteMarker kYamanoteBOsakiStop = {7, 518, 71.1f};


// ── Recovered authored schedule-chain station positions, Yamanote A ──
// The same route-graph walk recovery as the yamanoteb table (addendum 237:
// the strict Alt0 walk accumulating (pointCount-1)*1.25 + the transition
// edges, recording the cumulative metres at each sel-0x15 station marker).
// The walk order = IKEBUKURO..OSAKI (the counterclockwise YamanoteA
// direction); every leg matches the real-world Yamanote length.
// s[0] = IKEBUKURO (key 12) … s[11] = OSAKI (key 23).
constexpr float kYamanoteASchedChain[12] = {
    1496.49f,  // IKEBUKURO      (key 12)
    2668.13f,  // MEJIRO         (key 13)
    3534.77f,  // TAKADANOBABA   (key 14)
    4905.68f,  // SHIN-OKUBO     (key 15)
    6055.39f,  // SHINJUKU       (key 16)
    6854.94f,  // YOYOGI         (key 17)
    8281.72f,  // HARAJUKU       (key 18)
    9745.95f,  // SHIBUYA        (key 19)
    11261.36f, // EBISU          (key 20)
    12744.90f, // MEGURO         (key 21)
    13882.40f, // GOTANDA        (key 22)
    14741.12f, // OSAKI          (key 23)
};
constexpr int kYamanoteASchedKeys[12] = {
    25, 26, 27, 28, 0, 1, 2, 3, 4, 5, 6, 7,
};

// ── One schedule stop ──
struct ScheduleStop {
    int stationKey;    // 0..28
    int hour;          // scheduled arrival hour (24h)
    int minute;        // scheduled arrival minute
    int depSecond;     // departure second (scheduled, seconds after minute)
    int dwellSeconds;  // dwell at the platform (game-clock seconds)
    // Conductor mode: schedule record +0x24 (extracted lines carry the ELF
    // value 0/1; authored Yamanote rows default to 1 = doors at every stop).
    int doorSide = 1;
    // Schedule record +0x08 word (ELF row stride 0x28; ExtractedScheduleEntry::timeAdjust). GetStartTime 0x2135d4 (Ghidra and BN):
    // h*3600 + m*60 + s, plus this word for every row but the first. NOT the dwell (+0x14): Shinagawa row 1 has +8 = 60, dwell 24.
    int timeAdjust = 0;
    // Schedule record +0x10 word (ExtractedScheduleEntry::threshold; DGF_StationScheduleData time_adjust_threshold_seconds_10): InitTimeCtl
    // 0x213630 (Ghidra and BN) compares the lateness at the stop with it when the next leg starts (see GameLoop::initTimeCtlLegStart).
    int timeThreshold = 0;
    // Schedule record +0x0c (rate_display_value_0c; ExtractedScheduleEntry::rateDisplay): the passenger load percentage that
    // ttTrainInit (0x1b975c) reads as Josyaritsu_ for the station the train is stopped at, TrnAllWeight = mass + Josyaritsu_ * 0.0007 * capacity.
    int rateDisplay = 0;
};

// ── One diagram: the stop list + run metadata ──
struct DiagramSchedule {
    // The AUTHORED GLOBAL diagram id (gameDataAll index): Yamanote 0..10,
    // Chuo 11..29, Osaka 30..42, Tokaido 43..60 — sparse, see stage_data.h.
    int diagramId;
    const char* title;          // menu display (ASCII)
    int startStationKey;        // first stop (departure point)
    int endStationKey;          // final stop (route completion)
    std::vector<ScheduleStop> stops;  // in run order (start..end, inclusive)
    const char* titleJp = nullptr;     // menu display (JP — the original's
                                       // row labels; §44t/u capture set,
                                       // falls back to [title] when null)
    int rowStars = 0;                  // ★ difficulty (0 none, 1 star, 2 stars)
    int rowPrice = 0;                  // mileage/price cell (25000/68000/…),
                                       // 0 = none
    int rowDir = 0;                    // 0 内回り, 1 外回り
    bool rowLocked = false;            // the original's "?" locked slot
    bool joinDiagram = false;   // G7: final leg is a two-train coupling
    // The FULL authored station sequence in run order (mode 0 = pass, 1 =
    // stop) — eventPassLine (0x1be958) advances the active station at
    // mode-0 stations, so teitsu/taikou chains and the schedule cursor
    // must see them (mode-0 entries were previously dropped).
    std::vector<int> stationSeqKeys;   // keys in authored run order
    std::vector<int> stationSeqModes;  // parallel: 0 = pass, 1 = stop
    // parallel: the schedule record word +0x1c of every authored row (ExtractedScheduleEntry::camWord): setCameraLib's replay camera record
    // index (low byte) and the lateral flag (0x100), read through scheduleRowWord1c(activeStation + 1) by the ViewType 4 camera.
    std::vector<int> stationSeqCamWords;
    // parallel: the scheduled time of day of every authored row, hour * 3600 + minute * 60 + seconds byte (record +0x04 / +0x05 / +0x06, the sum
    // InitTimeCtl 0x213630 forms for gs+0x318): the reference judgePassStationTime 0x1c65cc grades a passed station against. Empty where the
    // diagram carries no pass station (the Yamanote copies).
    std::vector<int> stationSeqTimes;
    // parallel: GetStartTime 0x2135d4 of every authored row (Ghidra: schedule_ptr_14[idx] arrival hour * 3600 + minute * 60 + the seconds byte (+0x06), plus the row's +8 word (time_adjust_seconds_08)
    // for every row but the first): what the time challenge's getDispData(0) 0x1d9c54 adds the record's seconds to, with idx = stationStatus + 8 = the row of the active station, which
    // steps at every station PASS as well as at every stop. Empty like stationSeqTimes.
    std::vector<int> stationSeqStart;
};

// ── Decode one 40-byte schedule record (verified byte layout) ──
inline int stationRecordKey(const uint8_t* rec) {
    int16_t v;
    std::memcpy(&v, rec + 0, 2);
    return v;
}

// ── The 11 Yamanote diagrams (recovered from schedule_Yam_A00..A10) ──
// Filled by buildYamanoteSchedules(); declared as a function so the table
// lives next to its recovery notes without a hand-edited blob.
std::vector<DiagramSchedule>& yamanoteSchedules();

// Build the schedule tables from the compact static data below.
inline void appendYamanoteDiagrams(std::vector<DiagramSchedule>& out);

// ── Lookup helpers ──
inline const DiagramSchedule* findDiagram(const std::vector<DiagramSchedule>& v, int diagramId) {
    for (const auto& d : v) if (d.diagramId == diagramId) return &d;
    return nullptr;
}

// ── Compact authored rows: (key, hour, minute, depSec, dwell) ──
// Recovered from the binary's static tables (see docs/PLAYABLE_SLICE.md
// section "Timetable recovery"). -1 terminates each diagram list.
#define SCHED_STOP(k, h, m, d, w) {k, h, m, d, w}

inline void appendYamanoteDiagrams(std::vector<DiagramSchedule>& out) {
    // A00: 2 stations (lecture-length run)
    out.push_back({0, "YAMANOTE LECTURE", 7, 8, {
        SCHED_STOP(7, 14, 31, 0, 20),
        SCHED_STOP(8, 14, 33, 30, 20),
    }, "入門ダイヤ", 1, 0, 0, false});
    out.push_back({1, "YAMANOTE 01", 7, 7, {
        SCHED_STOP(7, 14, 31, 0, 20), SCHED_STOP(8, 14, 33, 30, 24),
        SCHED_STOP(9, 14, 37, 0, 21), SCHED_STOP(10, 14, 39, 50, 21),
        SCHED_STOP(11, 14, 42, 30, 25), SCHED_STOP(12, 14, 44, 50, 24),
        SCHED_STOP(13, 14, 47, 0, 21), SCHED_STOP(14, 14, 49, 50, 23),
        SCHED_STOP(15, 14, 51, 50, 22), SCHED_STOP(16, 14, 54, 30, 20),
        SCHED_STOP(17, 14, 56, 30, 20), SCHED_STOP(18, 14, 59, 0, 21),
        SCHED_STOP(19, 15, 1, 30, 24), SCHED_STOP(20, 15, 3, 30, 23),
        SCHED_STOP(21, 15, 5, 50, 20), SCHED_STOP(22, 15, 8, 0, 21),
        SCHED_STOP(23, 15, 10, 30, 20), SCHED_STOP(24, 15, 12, 50, 25),
        SCHED_STOP(25, 15, 16, 0, 23), SCHED_STOP(26, 15, 18, 30, 20),
        SCHED_STOP(27, 15, 21, 30, 21), SCHED_STOP(28, 15, 23, 30, 24),
        SCHED_STOP(0, 15, 26, 0, 21), SCHED_STOP(1, 15, 28, 30, 21),
        SCHED_STOP(2, 15, 31, 0, 20), SCHED_STOP(3, 15, 34, 0, 21),
        SCHED_STOP(4, 15, 36, 30, 20), SCHED_STOP(5, 15, 39, 0, 20),
        SCHED_STOP(6, 15, 42, 0, 20), SCHED_STOP(7, 15, 44, 0, 20),
    }, "普通 E231系", 1, 0, 0, false});
    // A02: early-morning shorter run 25..28..0..7
    out.push_back({2, "YAMANOTE 02", 25, 7, {
        SCHED_STOP(25, 4, 33, 0, 20), SCHED_STOP(26, 4, 34, 50, 20),
        SCHED_STOP(27, 4, 36, 30, 21), SCHED_STOP(28, 4, 39, 0, 21),
        SCHED_STOP(0, 4, 41, 30, 21), SCHED_STOP(1, 4, 44, 0, 20),
        SCHED_STOP(2, 4, 46, 30, 20), SCHED_STOP(3, 4, 49, 0, 20),
        SCHED_STOP(4, 4, 51, 30, 20), SCHED_STOP(5, 4, 54, 0, 20),
        SCHED_STOP(6, 4, 57, 0, 20), SCHED_STOP(7, 4, 59, 0, 20),
    }, "普通 205系", 2, 0, 0, false});
    // A03: 2 stations (another short diagram)
    out.push_back({3, "YAMANOTE 03", 7, 8, {
        SCHED_STOP(7, 1, 15, 0, 20),
        SCHED_STOP(8, 1, 17, 30, 20),
    }, "普通 205系", 0, 25000, 0, false});
    // A04: 9..28..0..7 (28 stops)
    out.push_back({4, "YAMANOTE 04", 9, 7, {
        SCHED_STOP(9, 7, 3, 0, 21), SCHED_STOP(10, 7, 5, 30, 21),
        SCHED_STOP(11, 7, 7, 30, 20), SCHED_STOP(12, 7, 9, 30, 24),
        SCHED_STOP(13, 7, 11, 30, 20), SCHED_STOP(14, 7, 14, 0, 20),
        SCHED_STOP(15, 7, 16, 0, 21), SCHED_STOP(16, 7, 18, 30, 20),
        SCHED_STOP(17, 7, 20, 30, 21), SCHED_STOP(18, 7, 23, 0, 21),
        SCHED_STOP(19, 7, 25, 0, 20), SCHED_STOP(20, 7, 27, 30, 20),
        SCHED_STOP(21, 7, 29, 30, 21), SCHED_STOP(22, 7, 32, 0, 20),
        SCHED_STOP(23, 7, 34, 0, 21), SCHED_STOP(24, 7, 36, 30, 20),
        SCHED_STOP(25, 7, 39, 0, 20), SCHED_STOP(26, 7, 42, 0, 20),
        SCHED_STOP(27, 7, 44, 30, 21), SCHED_STOP(28, 7, 47, 0, 20),
        SCHED_STOP(0, 7, 49, 30, 21), SCHED_STOP(1, 7, 51, 30, 21),
        SCHED_STOP(2, 7, 54, 0, 21), SCHED_STOP(3, 7, 57, 0, 21),
        SCHED_STOP(4, 8, 0, 0, 20), SCHED_STOP(5, 8, 2, 30, 20),
        SCHED_STOP(6, 8, 5, 0, 21), SCHED_STOP(7, 8, 7, 30, 20),
    }, "普通 E231系", 0, 68000, 0, false});
    // A05: full loop again 7..7 (30 stops), evening
    out.push_back({5, "YAMANOTE 05", 7, 7, {
        SCHED_STOP(7, 17, 38, 0, 20), SCHED_STOP(8, 17, 40, 30, 20),
        SCHED_STOP(9, 17, 44, 0, 20), SCHED_STOP(10, 17, 46, 0, 21),
        SCHED_STOP(11, 17, 49, 0, 20), SCHED_STOP(12, 17, 51, 30, 20),
        SCHED_STOP(13, 17, 53, 30, 20), SCHED_STOP(14, 17, 55, 30, 21),
        SCHED_STOP(15, 17, 57, 30, 21), SCHED_STOP(16, 18, 0, 0, 20),
        SCHED_STOP(17, 18, 2, 0, 21), SCHED_STOP(18, 18, 4, 30, 21),
        SCHED_STOP(19, 18, 6, 30, 20), SCHED_STOP(20, 18, 8, 30, 21),
        SCHED_STOP(21, 18, 10, 30, 20), SCHED_STOP(22, 18, 12, 30, 20),
        SCHED_STOP(23, 18, 14, 30, 21), SCHED_STOP(24, 18, 17, 0, 21),
        SCHED_STOP(25, 18, 20, 0, 21), SCHED_STOP(26, 18, 22, 30, 21),
        SCHED_STOP(27, 18, 24, 30, 20), SCHED_STOP(28, 18, 27, 0, 20),
        SCHED_STOP(0, 18, 29, 30, 21), SCHED_STOP(1, 18, 31, 30, 20),
        SCHED_STOP(2, 18, 34, 0, 20), SCHED_STOP(3, 18, 36, 30, 21),
        SCHED_STOP(4, 18, 39, 0, 20), SCHED_STOP(5, 18, 42, 0, 20),
        SCHED_STOP(6, 18, 44, 30, 20), SCHED_STOP(7, 18, 46, 30, 20),
    }, "", 0, 0, 0, true});
    // A06: reverse short run 7..25 (12 stops, counter-clockwise)
    out.push_back({6, "YAMANOTE 06", 7, 25, {
        SCHED_STOP(7, 19, 34, 0, 20), SCHED_STOP(6, 19, 35, 30, 20),
        SCHED_STOP(5, 19, 37, 30, 21), SCHED_STOP(4, 19, 40, 0, 21),
        SCHED_STOP(3, 19, 43, 0, 20), SCHED_STOP(2, 19, 46, 0, 20),
        SCHED_STOP(1, 19, 48, 30, 21), SCHED_STOP(0, 19, 50, 30, 21),
        SCHED_STOP(28, 19, 53, 0, 21), SCHED_STOP(27, 19, 56, 0, 20),
        SCHED_STOP(26, 19, 58, 0, 21), SCHED_STOP(25, 20, 0, 0, 20),
    }, "普通 E231系", 1, 0, 1, false});
    // A07: 25..7 (19 stops, reverse)
    out.push_back({7, "YAMANOTE 07", 25, 7, {
        SCHED_STOP(25, 15, 53, 0, 20), SCHED_STOP(24, 15, 55, 30, 20),
        SCHED_STOP(23, 15, 57, 30, 21), SCHED_STOP(22, 15, 59, 30, 21),
        SCHED_STOP(21, 16, 2, 0, 20), SCHED_STOP(20, 16, 4, 30, 20),
        SCHED_STOP(19, 16, 6, 30, 21), SCHED_STOP(18, 16, 8, 30, 21),
        SCHED_STOP(17, 16, 10, 30, 20), SCHED_STOP(16, 16, 13, 0, 20),
        SCHED_STOP(15, 16, 15, 0, 21), SCHED_STOP(14, 16, 16, 30, 20),
        SCHED_STOP(13, 16, 19, 0, 20), SCHED_STOP(12, 16, 21, 30, 21),
        SCHED_STOP(11, 16, 23, 30, 20), SCHED_STOP(10, 16, 25, 30, 20),
        SCHED_STOP(9, 16, 28, 0, 20), SCHED_STOP(8, 16, 31, 0, 20),
        SCHED_STOP(7, 16, 35, 0, 20),
    }, "普通 E231系", 2, 0, 1, false});
    // A08: 25..7 reverse (19 stops)
    out.push_back({8, "YAMANOTE 08", 25, 7, {
        SCHED_STOP(25, 4, 26, 0, 20), SCHED_STOP(24, 4, 28, 30, 21),
        SCHED_STOP(23, 4, 30, 30, 20), SCHED_STOP(22, 4, 32, 30, 21),
        SCHED_STOP(21, 4, 35, 0, 20), SCHED_STOP(20, 4, 37, 30, 21),
        SCHED_STOP(19, 4, 39, 30, 20), SCHED_STOP(18, 4, 41, 30, 20),
        SCHED_STOP(17, 4, 43, 30, 21), SCHED_STOP(16, 4, 46, 0, 20),
        SCHED_STOP(15, 4, 48, 0, 20), SCHED_STOP(14, 4, 49, 30, 21),
        SCHED_STOP(13, 4, 52, 0, 21), SCHED_STOP(12, 4, 54, 30, 20),
        SCHED_STOP(11, 4, 56, 30, 20), SCHED_STOP(10, 4, 58, 30, 21),
        SCHED_STOP(9, 5, 1, 0, 21), SCHED_STOP(8, 5, 4, 0, 21),
        SCHED_STOP(7, 5, 8, 0, 20),
    }, "普通 205系", 0, 40000, 1, false});
    // A09: reverse full loop 7..8 (30 stops)
    out.push_back({9, "YAMANOTE 09", 7, 8, {
        SCHED_STOP(7, 12, 22, 0, 20), SCHED_STOP(6, 12, 23, 30, 20),
        SCHED_STOP(5, 12, 25, 30, 21), SCHED_STOP(4, 12, 28, 0, 21),
        SCHED_STOP(3, 12, 30, 30, 20), SCHED_STOP(2, 12, 33, 0, 21),
        SCHED_STOP(1, 12, 35, 30, 20), SCHED_STOP(0, 12, 37, 30, 20),
        SCHED_STOP(28, 12, 40, 0, 21), SCHED_STOP(27, 12, 42, 30, 21),
        SCHED_STOP(26, 12, 44, 30, 20), SCHED_STOP(25, 12, 46, 30, 21),
        SCHED_STOP(24, 12, 50, 0, 20), SCHED_STOP(23, 12, 52, 30, 21),
        SCHED_STOP(22, 12, 54, 30, 20), SCHED_STOP(21, 12, 57, 0, 21),
        SCHED_STOP(20, 12, 59, 30, 20), SCHED_STOP(19, 13, 1, 30, 20),
        SCHED_STOP(18, 13, 3, 30, 21), SCHED_STOP(17, 13, 5, 30, 21),
        SCHED_STOP(16, 13, 7, 30, 20), SCHED_STOP(15, 13, 10, 0, 21),
        SCHED_STOP(14, 13, 11, 30, 20), SCHED_STOP(13, 13, 14, 0, 20),
        SCHED_STOP(12, 13, 16, 30, 21), SCHED_STOP(11, 13, 18, 30, 20),
        SCHED_STOP(10, 13, 20, 30, 21), SCHED_STOP(9, 13, 23, 0, 20),
        SCHED_STOP(8, 13, 26, 0, 20), SCHED_STOP(7, 13, 30, 0, 20),
    }, "普通 205系", 0, 72000, 1, false});
    // A10: reverse full loop 7..8 (29 stops)
    out.push_back({10, "YAMANOTE 10", 7, 8, {
        SCHED_STOP(7, 0, 15, 0, 20), SCHED_STOP(6, 0, 16, 30, 20),
        SCHED_STOP(5, 0, 18, 30, 21), SCHED_STOP(4, 0, 21, 0, 20),
        SCHED_STOP(3, 0, 24, 0, 21), SCHED_STOP(2, 0, 26, 30, 21),
        SCHED_STOP(1, 0, 29, 0, 20), SCHED_STOP(0, 0, 31, 30, 20),
        SCHED_STOP(28, 0, 33, 30, 21), SCHED_STOP(27, 0, 36, 0, 20),
        SCHED_STOP(26, 0, 38, 30, 20), SCHED_STOP(25, 0, 40, 30, 21),
        SCHED_STOP(24, 0, 43, 0, 21), SCHED_STOP(23, 0, 46, 0, 20),
        SCHED_STOP(22, 0, 48, 30, 21), SCHED_STOP(21, 0, 50, 30, 20),
        SCHED_STOP(20, 0, 53, 0, 20), SCHED_STOP(19, 0, 55, 30, 20),
        SCHED_STOP(18, 0, 57, 30, 20), SCHED_STOP(17, 0, 59, 30, 21),
        SCHED_STOP(16, 1, 1, 30, 20), SCHED_STOP(15, 1, 4, 0, 20),
        SCHED_STOP(14, 1, 6, 0, 21), SCHED_STOP(13, 1, 8, 30, 21),
        SCHED_STOP(12, 1, 10, 30, 20), SCHED_STOP(11, 1, 13, 0, 20),
        SCHED_STOP(10, 1, 15, 30, 20), SCHED_STOP(9, 1, 18, 0, 20),
        SCHED_STOP(8, 1, 21, 30, 20),
    }, "", 0, 0, 0, true});
    // Station keys are the original's raw schedule keys (the binary's
    // schedule_Yam_* records; kYamanoteStations is indexed by the same keys).
    // A01 starts at raw 7 (OSAKI) and its next stop is raw 8 (SHINAGAWA).
    // The full authored sequence for every Yamanote diagram is its stop
    // list — all mode 1 (Yamanote schedules carry no pass entries).
    for (DiagramSchedule& d : out) {
        if (d.stationSeqKeys.empty() && !d.stops.empty()) {
            d.stationSeqKeys.reserve(d.stops.size());
            d.stationSeqModes.reserve(d.stops.size());
            for (const ScheduleStop& s : d.stops) {
                d.stationSeqKeys.push_back(s.stationKey);
                d.stationSeqModes.push_back(1);
            }
        }
    }
    // The camera words (record +0x1c) of every row of the same diagram ("YAM Axx"): the authored Yamanote rows carry all stops (mode 1).
    for (DiagramSchedule& d : out) {
        if (d.diagramId < 0 || d.diagramId > 10 || !d.stationSeqCamWords.empty()) continue;
        char name[8];
        std::snprintf(name, sizeof name, "YAM A%02d", d.diagramId);
        for (const ExtractedSchedule& es : kLineSchedules) {
            if (std::strcmp(es.name, name) != 0) continue;
            if (es.count != static_cast<int>(d.stationSeqKeys.size())) break;   // the rows must line up one for one
            for (int i = 0; i < es.count; ++i) {
                if (es.entries[i].key != d.stationSeqKeys[static_cast<size_t>(i)]) { d.stationSeqCamWords.clear(); break; }
                d.stationSeqCamWords.push_back(es.entries[i].camWord);
            }
        }
    }
    // timeAdjust (record +0x08) of the authored rows: the extracted ELF table of the same diagram ("YAM Axx" in kLineSchedules),
    // matched stop by stop on the station key.
    for (DiagramSchedule& d : out) {
        if (d.diagramId < 0 || d.diagramId > 10) continue;
        char name[8];
        std::snprintf(name, sizeof name, "YAM A%02d", d.diagramId);
        for (const ExtractedSchedule& es : kLineSchedules) {
            if (std::strcmp(es.name, name) != 0) continue;
            size_t k = 0;
            for (int i = 0; i < es.count && k < d.stops.size(); ++i) {
                if (es.entries[i].mode != 1) continue;
                if (es.entries[i].key == d.stops[k].stationKey) {
                    // The arrival time and the dwell of the shipped record too: the hand-typed rows above differ from the ELF's in 197 of
                    // 213 stops (Yamanote 01 row 10: 14:56:30 here, 14:56:20 in schedule_Yam_A01). The original's game clock at a route
                    // start is the record's arrival time (orig capture: chip 1 of Yamanote 01 starts at 53780 = 14:56:20, next stop 53940).
                    // The authored arrival second and dwell of the ELF record (GetArrivalTime 0x213604 reads hour / minute / the seconds byte;
                    // dwell = record +0x14). The hand-recovered rows above carry the right hour and minute but rounded seconds (148 of the 213 rows
                    // differ, e.g. Kanda 14:49:50 against the record's 14:49:40) and approximate dwells (168 of 213 differ). The route audit's
                    // original frames show the record's value in every one of the six leg starts compared (the "Arr." row at the Tokyo, Akihabara
                    // and Okachimachi departures: 14:49:40 / 14:54:10 / 14:56:20).
                    d.stops[k].hour = es.entries[i].hour;
                    d.stops[k].minute = es.entries[i].minute;
                    d.stops[k].depSecond = es.entries[i].depSec;
                    d.stops[k].dwellSeconds = es.entries[i].dwell;
                    d.stops[k].timeAdjust = es.entries[i].timeAdjust;
                    d.stops[k].timeThreshold = es.entries[i].threshold;
                    d.stops[k].rateDisplay = es.entries[i].rateDisplay;
                }
                ++k;
            }
        }
    }
}

#undef SCHED_STOP

// Lazy singleton so the table is built once.
inline std::vector<DiagramSchedule>& yamanoteSchedules() {
    static std::vector<DiagramSchedule> s = [] {
        std::vector<DiagramSchedule> v;
        appendYamanoteDiagrams(v);
        return v;
    }();
    return s;
}

// ── Schedule time helpers ──
// Scheduled arrival time of stop i as seconds-of-day.
inline int stopScheduledSeconds(const ScheduleStop& s) {
    // GetArrivalTime 0x213604 (BinaryNinja): hour*3600 + minute*60 + the record's seconds byte (+0x06).
    // InitTimeCtl 0x213630 takes the next stop's scheduled arrival (sched, gs+0x318) the same way.
    return s.hour * 3600 + s.minute * 60 + s.depSecond;
}

// Departure time seconds-of-day = arrival + dwell.
inline int stopDepartureSeconds(const ScheduleStop& s) {
    return stopScheduledSeconds(s) + s.dwellSeconds;
}

// 0x20d7dd _getidnofromG(int, int*, int*) — split a route diagram code into
// its line id (code/1000) and within-line diagram number (code%1000).
// "G" is the original's route-table class (also feeds getDianoNor).
inline void getidnofromG(int code, int& lineId, int& diagramNo) {
    lineId = code / 1000;
    diagramNo = code % 1000;
}

// 0x1a1565 getTimeZone_direct(short, DGF_GameData*) — time-zone policy class
// from the first schedule record's arrival hour/minute and the
// time_zone_policy flag (policy < 2 changes hour-10 handling). Classes:
//   mode 0: h<4 → 3; 4..9 → 0; 10 → policy<2 ? 1 : (min>29 ? 1 : 0);
//           11..14 → 1; 15 → min<30 ? 1 : 2; 16..18 → 2; h>18 → 3
//   mode ≠0: 4..18 → 1; outside → 3
inline int getTimeZoneDirect(int timeZonePolicy, int arrivalHour,
                             int arrivalMinute, int timeMode) {
    const int h = arrivalHour;
    if (timeMode != 0) {
        return (h >= 4 && h <= 18) ? 1 : 3;
    }
    int cls = 3;
    if (h >= 4 && h <= 9) {
        cls = 0;
    } else if (h == 10) {
        cls = (timeZonePolicy < 2) ? 1 : ((arrivalMinute > 29) ? 1 : 0);
    } else if (h >= 11 && h <= 14) {
        cls = 1;
    } else if (h == 15) {
        cls = (arrivalMinute < 30) ? 1 : 2;
    } else if (h >= 16 && h <= 18) {
        cls = 2;
    }
    return cls;
}


// ── Chuo/Osaka/Tokaido schedules (extracted from the arcade ELF) ──
// The 51 non-empty schedule_Chu_B* / Osa_C* / Tok_D* (+ Tok_COND) arrays are
// decoded from line_schedule_data.h (generated by tools/extract_schedules.py,
// validated byte-exact against the authored Yamanote rows above). mode-1
// records become stops (InitStationInt semantics); mode-0 are pass-throughs
// kept in the sequence with their times. The per-line station-name catalogs
// come from the ELF's StAnnounce symbol set (see the header's notes; keys
// beyond the announced span are tagged [inh]/ST n).

// One extracted diagram → the runtime shape.
//
// The diagram id is the AUTHORED GLOBAL id, looked up by schedule name in
// the ELF-extracted kDiagramScheduleName table (stage_data_tbl.h, from
// gameDataAll[i] +0x14 resolved against the symbol table) — NOT a dense
// running counter over the shipped schedules.  The authored space is
// sparse: Chuo owns 11..29, INCLUDING B01/B03/B05/B07, which ship as
// 40-byte terminator-only arrays and so are absent from kLineSchedules.
// Counting the shipped rows densely (the pre-2026-08-13 behaviour: Chuo
// base 11, Osaka base 26, Tokaido base 39) compacted those four holes out
// and shifted every Osaka and Tokaido diagram by 4 — which made an Osaka
// run load ChuoTextureD0.aar and a Tokaido run load OsakaTextureN0.aar.
// `TOK COND` is likewise NOT a Tokaido line-menu row: it is global 64, in
// the conductor block, so it is skipped here.
inline void appendExtractedLineDiagrams(std::vector<DiagramSchedule>& out,
                                        int lineId) {
    const char* prefix = nullptr;
    switch (lineId) {
        case 1: prefix = "CHU"; break;   // B00..B18 -> 11..29
        case 2: prefix = "OSA"; break;   // C00..C12 -> 30..42
        case 3: prefix = "TOK"; break;   // D00..D17 -> 43..60
        default: return;
    }
    for (const ExtractedSchedule& es : kLineSchedules) {
        const char* c = es.name;
        if (c[0] != prefix[0] || c[1] != prefix[1] || c[2] != prefix[2]) continue;
        const int gid = globalDiagramForScheduleName(es.name);
        if (gid < 0) continue;   // TOK COND (global 64, conductor block)
        DiagramSchedule d;
        d.diagramId = gid;
        d.title = es.name;
        for (int i = 0; i < es.count; ++i) {
            const ExtractedScheduleEntry& e = es.entries[i];
            // The FULL authored station sequence keeps both modes: mode 0
            // = pass station (eventPassLine advances the active station at
            // mode-0 stations, selector-2/0x15 gate), mode 1 = stop.
            d.stationSeqKeys.push_back(e.key);
            d.stationSeqModes.push_back(e.mode != 0 ? 1 : 0);
            d.stationSeqCamWords.push_back(e.camWord);
            d.stationSeqTimes.push_back(e.hour * 3600 + e.minute * 60 + e.depSec);
            d.stationSeqStart.push_back(e.hour * 3600 + e.minute * 60 + e.depSec + (i == 0 ? 0 : e.timeAdjust));
            if (e.mode != 1) continue;   // pass-through (InitStationInt)
            ScheduleStop s;
            s.stationKey = e.key;
            s.hour = e.hour;
            s.minute = e.minute;
            s.depSecond = e.depSec;
            s.dwellSeconds = e.dwell;
            s.doorSide = e.doorSide;
            s.timeAdjust = e.timeAdjust;
            s.timeThreshold = e.threshold;
            s.rateDisplay = e.rateDisplay;
            d.stops.push_back(s);
        }
        if (d.stops.empty()) continue;
        d.startStationKey = d.stops.front().stationKey;
        d.endStationKey = d.stops.back().stationKey;
        out.push_back(std::move(d));
    }
}

inline std::vector<DiagramSchedule>& lineSchedules(int lineId) {
    static std::vector<DiagramSchedule> s = [] {
        std::vector<DiagramSchedule> v;
        appendYamanoteDiagrams(v);
        appendExtractedLineDiagrams(v, 1);
        appendExtractedLineDiagrams(v, 2);
        appendExtractedLineDiagrams(v, 3);
        return v;
    }();
    (void)lineId;
    return s;
}

// ── Conductor courses (the original's type-15 conductor selector) ──
// One course per line, the SAME authored stops as its driver diagram:
// 61 = Yamanote A09, 62 = Chuo B02, 63 = Osaka C04, 64 = Tokaido COND.
// The conductor engine (departure door window, door judging, auto-run —
// conductor.h) is complete; this exposes the courses to the menu
// (menu_flow route 4). The driver bases are resolved by their global id
// so the mapping never depends on menu-row ordering (sparse holes).
inline std::vector<DiagramSchedule>& conductorSchedules() {
    static std::vector<DiagramSchedule> v = [] {
        std::vector<DiagramSchedule> out;
        auto findGid = [](int gid) -> const DiagramSchedule* {
            for (const DiagramSchedule& d : lineSchedules(-1))
                if (d.diagramId == gid) return &d;
            return nullptr;
        };
        auto retitle = [&out](int gid, const char* title,
                              const DiagramSchedule* base) {
            if (!base) return;
            DiagramSchedule c = *base;
            c.diagramId = gid;
            c.title = title;
            out.push_back(std::move(c));
        };
        retitle(61, "YAM CONDUCTOR A09", findGid(9));      // Yamanote A09
        retitle(62, "CHU CONDUCTOR B02", findGid(13));     // Chuo B02
        retitle(63, "OSA CONDUCTOR C04", findGid(34));     // Osaka C04
        // 64 = the explicit Tokaido COND table.
        for (const ExtractedSchedule& es : kLineSchedules) {
            if (es.name && std::strcmp(es.name, "TOK COND") == 0) {
                DiagramSchedule d;
                d.diagramId = 64;
                d.title = "TOK CONDUCTOR";
                for (int i = 0; i < es.count; ++i) {
                    const ExtractedScheduleEntry& e = es.entries[i];
                    d.stationSeqKeys.push_back(e.key);
                    d.stationSeqModes.push_back(e.mode != 0 ? 1 : 0);
                    d.stationSeqCamWords.push_back(e.camWord);
                    d.stationSeqTimes.push_back(e.hour * 3600 + e.minute * 60 + e.depSec);
            d.stationSeqStart.push_back(e.hour * 3600 + e.minute * 60 + e.depSec + (i == 0 ? 0 : e.timeAdjust));
                    if (e.mode != 1) continue;
                    ScheduleStop s;
                    s.stationKey = e.key;
                    s.hour = e.hour;
                    s.minute = e.minute;
                    s.depSecond = e.depSec;
                    s.dwellSeconds = e.dwell;
                    s.doorSide = e.doorSide;
                    s.timeAdjust = e.timeAdjust;
                    s.timeThreshold = e.threshold;
                    d.stops.push_back(s);
                }
                if (!d.stops.empty()) {
                    d.startStationKey = d.stops.front().stationKey;
                    d.endStationKey = d.stops.back().stationKey;
                }
                out.push_back(std::move(d));
                break;
            }
        }
        return out;
    }();
    return v;
}

// Per-line station-name resolver (keys are the schedule keys). Yamanote
// uses the existing catalog; the extracted lines use the announcement
// catalogs (bounds-checked; unknown keys fall back to "ST n").
inline const char* lineStationName(int lineId, int key) {
    if (lineId == 0) return stationName(key);
    const char* const* names = nullptr;
    int count = 0;
    switch (lineId) {
        case 1: names = kCHUStationNames; count = 32; break;
        case 2: names = kOSAStationNames; count = 19; break;
        case 3: names = kTOKStationNames; count = 28; break;
        default: return "?";
    }
    if (key < 0 || key >= count) return "ST?";
    return names[key];
}

// Display form of lineStationName for user-visible labels (the HUD "NEXT:"
// field).  The catalogs carry the extractor's provenance annotation "[inh]"
// on the keys past the ELF StAnnounce span (tools/extract_schedules.py: CHU
// 25..31, TOK 26..27 are inferred real-line continuations, not ELF-attested)
// — that annotation belongs in the data, not on screen, so it is stripped
// here.  Returned buffer is a per-thread static; copy it if it must outlive
// the next call.
inline const char* lineStationDisplayName(int lineId, int key) {
    const char* raw = lineStationName(lineId, key);
    const char* tag = std::strstr(raw, "[inh]");
    if (tag == nullptr) return raw;
    static thread_local char buf[64];
    const size_t n = std::min(static_cast<size_t>(tag - raw), sizeof(buf) - 1);
    std::memcpy(buf, raw, n);
    buf[n] = '\0';
    return buf;
}

// Station-name catalogs aligned with schedule keys: Yamanote keys 4..28
// index the 29-entry catalog (0..28); the extracted lines use their native
// catalogs (keys are catalog indices). The conductor announcement quiz
// (conductor.h) resolves names through this return-by-array form.
inline const char* const* lineStationCatalog(int lineId, int& count) {
    static const char* kYamanoteNames[29];
    static bool once = false;
    if (!once) {
        for (int i = 0; i < 29; ++i) kYamanoteNames[i] = kYamanoteStations[i].name;
        once = true;
    }
    switch (lineId) {
        case 0: count = 29; return kYamanoteNames;
        case 1: count = 32; return kCHUStationNames;
        case 2: count = 19; return kOSAStationNames;
        case 3: count = 28; return kTOKStationNames;
        default: count = 0; return nullptr;
    }
}

// G6: station-announce voice selection — NOW the real annsttbl: each
// line's table (extracted, tools/extract_announce.py) holds per-station
// {0, voice, 0} slot chains; the first slot is the station's primary
// announcement and its value IS the VoiceNNNN.asn file name shipped in the
// Data root (the test verifies existence for the emitted ids). Stations
// beyond the table (or with an empty set) fall back to the deterministic
// in-band pick the conductor quiz answers against.
inline int announceVoiceFor(int lineId, int stationKey) {
    if (lineId < 0 || lineId > 3) lineId = 0;
    if (stationKey < 0) stationKey = 0;
    const AnnounceLine& line = kAnnounceLines[lineId];
    if (line.count > 0) {
        const int idx = stationKey < line.count ? stationKey
                                                : line.count - 1;
        const AnnounceStation& st = line.stations[idx];
        for (int v = 0; v < st.voiceCount && v < 4; ++v) {
            if (st.voices[v] >= 691) return st.voices[v];
        }
    }
    return 700 + ((stationKey * 5 + lineId * 7) % 100);
}
inline int stationAnnounceVoiceNumber(int lineId, int stationKey) {
    return announceVoiceFor(lineId, stationKey);
}

// Diagrams available for a line (menu count): 11 Yamanote, 15 Chuo
// (19 authored − 4 unshipped), 13 Osaka, 18 Tokaido (D00..D17; COND is
// global 64 in the conductor block, not a line-menu row).
//
// The line test goes through the ELF-extracted kDiagramLineId, never a
// range test on the id: the authored blocks are 0..10 / 11..29 / 30..42 /
// 43..60, and the conductor block 61..64 holds one diagram of EACH line at
// four consecutive ids, which no range formula can express.
inline bool diagramIsLineMenuRow(const DiagramSchedule& d, int lineId) {
    return isDriverDiagram(d.diagramId) && diagramLineId(d.diagramId) == lineId;
}

inline int extractedDiagramCountForLine(int lineId) {
    int n = 0;
    for (const DiagramSchedule& d : lineSchedules(-1))
        if (diagramIsLineMenuRow(d, lineId)) n++;
    return n;
}

inline const DiagramSchedule* extractedDiagram(int lineId, int index) {
    int n = 0;
    for (const DiagramSchedule& d : lineSchedules(-1)) {
        if (!diagramIsLineMenuRow(d, lineId)) continue;
        if (n++ == index) return &d;
    }
    return nullptr;
}


// ── Day/night scene-atlas selection (run-start) ──
// The original picks a per-segment D0..N5 scene atlas via its own map
// tables; the run layer approximates with the line's D0/N0 variant picked
// from the scheduled START hour (05:00-17:59 = day, else night). The
// in-run `changeBgEvent` dawn/dusk transitions stay a documented
// reduction; the start-hour split is test-locked on the real diagrams
// (Yamanote A02 04:33/A03 01:15/A06 19:34 = night, A01 14:31/A04 07:03 =
// day).
inline int diagramStartHour(const DiagramSchedule& d) {
    return d.stops.empty() ? 12 : d.stops[0].hour;
}

inline bool isNightDiagram(const DiagramSchedule& d) {
    const int h = diagramStartHour(d);
    return !(h >= 5 && h < 18);
}

inline const char* sceneAtlasPrefixForLine(int line) {
    switch (line) {
        case 1: return "ChuoTexture";
        case 2: return "OsakaTexture";
        case 3: return "TokaidoTexture";
        default: return "YamanoteBTexture";
    }
}
}  // namespace dgf
