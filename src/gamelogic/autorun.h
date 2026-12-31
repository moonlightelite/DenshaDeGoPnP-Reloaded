// autorun.h — the conductor-mode autopilot (BLOCK_B B6, AutoRun 0x1a40cc).
// Spec: ttTrainGo branches ENTIRELY to AutoRun whenever gameMode == 2
// (conductor) and GameCondition & 3 == 1 (RUNNING); the train's speed is
// steered directly toward a computed target, bypassing the traction-force
// simulation. Clean-room: the per-diagram-class cap `_T_auto_maxspeed`
// {60,100,70,100} km/h and the ATC/curve event table `_T_atc_kmspeed`
// {10,20,40,50,60,70,85} km/h are extracted verbatim from the ELF; the
// Notch/Brake conversion follows B6 exactly (below: full power notch 5;
// at: coast; above: Brake 1 — or 40 when the target <= 30 km/h). The
// accel/decel curve band constants (the DAT_001a44xx family) are NOT
// mapped in the docs; the stepping constants here are documented
// stand-ins that reproduce the structure, not the original tuning.

#pragma once
#include <algorithm>
#include "../assets/map_data.h"

namespace dgf {

// _T_auto_maxspeed: autopilot cap per diagram class (line): Yamanote 60,
// Chuo 100, Osaka 70, Tokaido 100 km/h.
inline constexpr int kAutoMaxSpeedKmh[4] = {60, 100, 70, 100};
// _T_atc_kmspeed: curve/ATC event type 0x4f..0x55 -> km/h limit.
inline constexpr int kAtcKmspeed[7] = {10, 20, 40, 50, 60, 70, 85};

// Stand-in curve constants (B6 tuning family unmapped in the docs).
// Keep these in the same order of magnitude as the traction model: the
// old 2.5/3.0 km/h-per-frame steps were ~50x too fast (150-180 km/h/s),
// making the conductor/attract train snap to line speed and pegging the
// G-sensor at its 100 cap. 0.05/0.06 km/h per 60 Hz frame is ~3-3.6 km/h/s.
inline constexpr float kAutoAccelKmhPerFrame = 0.05f;  // acceleration step
inline constexpr float kAutoDecelKmhPerFrame = 0.06f;  // deceleration step
inline constexpr float kAutoStopBandM        = 400.0f; // approach band
inline constexpr float kAutoStopMinKmh       = 8.0f;   // crawl speed at the platform
// eventStopLine (0x1be6cc) judges the arrival only when _RunMove == 0.0, so the autopilot must reach an exact 0 speed at the line (the original
// AutoRun's stop state targets km 0.0 at 0.03 km/h per frame, AutoRun 0x1a4878). The stand-in brakes its own crawl to 0 once the line is within
// kAutoStopHoldM, derived from the crawl speed and kAutoDecelKmhPerFrame; autorunStep also caps the remaining stopping distance when the line is
// inside the hold window, so the stop cannot cross the line.
inline constexpr float autoStopHoldM() {
    const float crawl = kAutoStopMinKmh + 0.5f;
    float km = crawl + crawl;
    for (float v = crawl - kAutoDecelKmhPerFrame; v > 0.0f; v -= kAutoDecelKmhPerFrame) km += v;
    return km * 0.00462963013f;   // DAT_001b9d08, km/h -> m per frame (core_types.h kKmPerMFrame)
}
inline constexpr float kAutoStopHoldM = autoStopHoldM();

// The speed-relevant event scanner (B6 `samp_event`): the nearest event
// ahead of `runPos` on the normalized list caps the target. Curves/ATC
// 0x4f..0x55 map through _T_atc_kmspeed, posted limits 0x35..0x4d carry
// (idx+1)*5 km/h, 0x4e is the posted-limit CANCEL (setSpeedLimitEvent
// clears limRoute for it — NOT a stop request; the train runs on at the
// next limit / maxspeed), 0x22 arms the manual 130, 0x15 (restart
// marker) frees the section. The list is sorted by position, so the
// first hit ahead is the nearest one.
inline int autorunNearestSpeedLimit(const EventTagEntry* events, size_t count,
                                    float runPos) {
    for (size_t i = 0; i < count; ++i) {
        const EventTagEntry& e = events[i];
        if (e.pos <= runPos) continue;
        const int t = e.type;
        if (t >= 0x4f && t <= 0x55) return kAtcKmspeed[t - 0x4f];
        if (t >= 0x35 && t <= 0x4d) return (t - 0x35 + 1) * 5;
        // 0x4e = the CANCEL: returning 0 here full-braked the autopilot
        // at every cancel event — the live demo froze at the loop tail
        // (the 0x4e at pos 10851, train 4 km short of the stop line).
        if (t == 0x4e) continue;
        if (t == 0x22) return 130;
        if (t == 0x15) return -1;
    }
    return -1;
}

}  // namespace dgf
