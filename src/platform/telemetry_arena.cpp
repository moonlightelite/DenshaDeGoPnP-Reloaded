#if defined(_WIN32) || defined(__APPLE__)
// The fixed-address arena is a Linux autodrive-attachment shim; the Windows
// cross-build and the macOS build (no MAP_FIXED_NOREPLACE, no /proc/<pid>/mem)
// keep a no-op (the game core does not depend on it).
#include "telemetry_arena.h"
namespace dgf {
bool telemetryArenaInit() { return false; }
bool telemetryArenaActive() { return false; }
void* dgfTelemetryArenaBase() { return nullptr; }
void telemetrySync(const GameState&) {}
}  // namespace dgf
#else
// telemetry_arena.cpp — fixed-address telemetry mirror (see telemetry_arena.h).
#include "telemetry_arena.h"

#include <sys/mman.h>
#include <unistd.h>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>

namespace dgf {

namespace {

uint8_t* g_arena = nullptr;

template <typename T>
inline T* at(uintptr_t addr) {
    return reinterpret_cast<T*>(g_arena + (addr - kTelemetryBase));
}

// ── Script-compatible condition synthesis ──
// GameCondition bit semantics match the original's GameCond flags
// (core_types.h): 1 = RUNNING, 0x100 = DOORS, 0x104 = DOORS|EB (boarding
// initial), 0x500 = DOORS|REPLAY (section transition). The autodrive model
// keys driving on (gc==1 && station_start in 4,7); it acknowledges boarding
// (0x104) and never receives the game-over encodings 0x102/0x205/0x209/0x20D.
struct Synthesized {
    uint32_t gc;
    uint32_t ss;
    uint32_t scene;
};

Synthesized synthesize(const GameState& s) {
    if (s.menuFlow.saveWritten) {
        // Route complete: scene 15 is the script's exclusive final-result
        // signal (RESULT_SCENE_ID); gc 0x100 + scene 15 also completes.
        return {0x100u, 0u, 15u};
    }
    const GameScreen scr = s.menuFlow.screen;
    switch (scr) {
        case GameScreen::StartCheck:
            return {0u, 0u, 5u};       // controller inspection (N + EB)
        case GameScreen::GameOver:
            return {0u, 0u, 5u};       // honest failure: script sees life 0
        case GameScreen::Playing:
            break;
        default:
            return {0x100u, 0u, 5u};   // title / menus: DOORS state
    }
    if (s.mainMapMode == MainMapMode::Run &&
        (s.gameConditionBk & GameCond::RUNNING)) {
        return {1u, 4u, 13u};          // running a section
    }
    return {0x104u, 0u, 13u};          // boarding / departure interlude
}

void writeMenuWork(const MenuFlowState& m) {
    uint16_t type = 0;
    uint16_t selection = 0;
    uint16_t state = 0;
    bool active = true;
    switch (m.screen) {
        case GameScreen::Title:
            active = false;   // the attract title shows no menu work (the
                              // original's menu-work region reads 0 until
                              // MMenu_Open after the title accept)
            break;
        case GameScreen::TopMenu:
            type = 0;                              // MMenu_Open(0), the top menu
            selection = static_cast<uint16_t>(m.topCursor);
            state = 2;
            break;
        case GameScreen::LineSelect:
            type = static_cast<uint16_t>(11 + m.routeCursor);  // 11..14
            selection = static_cast<uint16_t>(m.diagramCursor);
            state = 2;
            break;
        case GameScreen::SubChoose:
            type = static_cast<uint16_t>(11 + m.routeCursor);
            selection = static_cast<uint16_t>(m.subCursor);
            state = 2;
            break;
        default:
            active = false;   // no menu open (Playing/StartCheck/Lock/game-over)
            break;
    }
    if (!active) {
        *at<uint32_t>(kMenuWorkPointerAddr) = 0;
        return;
    }
    *at<uint32_t>(kMenuWorkPointerAddr) = static_cast<uint32_t>(kMenuWorkStructAddr);
    uint8_t* work = g_arena + (kMenuWorkStructAddr - kTelemetryBase);
    std::memset(work, 0, 0x20);
    std::memcpy(work + 0x00, &type, 2);
    std::memcpy(work + 0x0A, &selection, 2);
    std::memcpy(work + 0x18, &state, 2);
}

}  // namespace

bool telemetryArenaInit() {
    const std::size_t size = static_cast<std::size_t>(kTelemetryEnd - kTelemetryBase);
    // Canonical base first (the autodrive scripts read /proc/<pid>/mem at
    // the original's absolute addresses - on x86-64 the range is free, so
    // they keep working unmodified). On 32-bit ARM the canonical range can
    // be occupied by this process's OWN brk heap (the binary loads at
    // 0x10000; after the boot asset loads the heap already spans
    // 0x200000..0x710000, verified on RPI5 armhf), so fall back to the 1 GB
    // alternate base.
    // MAP_FIXED_NOREPLACE ONLY: an arena mmap must never clobber live
    // mappings. The pre-fix fallback here was a plain MAP_FIXED, which on
    // armhf silently destroyed the live heap (heap chunk headers zeroed)
    // -> free(): invalid pointer -> SIGABRT before "Main loop started".
    void* p = mmap(reinterpret_cast<void*>(kTelemetryBase), size,
                   PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (p == MAP_FAILED) {
        p = mmap(reinterpret_cast<void*>(kTelemetryAltBase), size,
                 PROT_READ | PROT_WRITE,
                 MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    }
    if (p == MAP_FAILED) {
        std::fprintf(stderr,
                     "telemetry arena: cannot map 0x%x..0x%x or 0x%x..0x%x (%s) "
                     "- autodrive attachment unavailable\n",
                     static_cast<unsigned>(kTelemetryBase),
                     static_cast<unsigned>(kTelemetryEnd),
                     static_cast<unsigned>(kTelemetryAltBase),
                     static_cast<unsigned>(kTelemetryAltBase + size),
                     std::strerror(errno));
        return false;
    }
    g_arena = static_cast<uint8_t*>(p);

    // ── Static tables (never change at runtime) ──
    // TrainFormation[f] = {front_car_type, rear_car_type} i16 pair, stride 4.
    // All formations are the slice's single DC car; rear == -1 marks single-car.
    for (int f = 0; f < 32; ++f) {
        const int16_t pair[2] = {0, -1};
        std::memcpy(g_arena + (kTrainFormationTableAddr - kTelemetryBase) + f * 4, pair, 4);
    }
    // ExtCapa[car_type]: motor_model i16 @+0, weight_factor f32 @+4,
    // axle_count i16 @+8, zero-padded to 0x1C stride. Row 0 = the DC car
    // (motor model < 0x16 → DC family; 6 axles).
    for (int c = 0; c < 8; ++c) {
        uint8_t* row = g_arena + (kExtCapaTableAddr - kTelemetryBase) + c * kExtCapaStride;
        std::memset(row, 0, kExtCapaStride);
        const int16_t motor = 0;
        const int16_t axles = 6;
        const float weight = 1.0f;
        std::memcpy(row + 0x00, &motor, 2);
        std::memcpy(row + 0x04, &weight, 4);
        std::memcpy(row + 0x08, &axles, 2);
    }
    // Report the ACTUAL mapped range: on 32-bit ARM this is the alternate
    // base - external absolute-address tools must offset by
    // (base - kTelemetryBase) (parse this line).
    std::printf("telemetry arena: mapped 0x%x..0x%x - autodrive attach OK\n",
                (unsigned)reinterpret_cast<uintptr_t>(p),
                (unsigned)(reinterpret_cast<uintptr_t>(p) + size));
    return true;
}

bool telemetryArenaActive() { return g_arena != nullptr; }
void* dgfTelemetryArenaBase() { return g_arena; }

void telemetrySync(const GameState& s) {
    if (!g_arena) return;

    const Synthesized syn = synthesize(s);

    // (2026-10-14, the departure-sticks harness diagnostic) The periodic
    // sync marker: the arena mirror's own view of life/notch/cond every
    // 300 frames — cross-checks the harness's /proc reads against what
    // the game core actually wrote.
    {
        static int syncDbgFrame = 0;
        if (std::getenv("DGF_DEPART_DBG") && (syncDbgFrame++ % 300) == 0)
            std::fprintf(stderr,
                         "[tsync] life=%d notch=%d brake=%d cond=%#x "
                         "runDist=%.1f\n",
                         s.score.life, s.notch, s.brake, syn.gc,
                         s.train.runDist);
    }

    *at<uint32_t>(0x6D1A3C) = static_cast<uint32_t>(s.brake);        // brake
    *at<uint32_t>(0x6D1A44) = static_cast<uint32_t>(s.notch);        // notch
    *at<float>(0x6D2470)    = s.train.speed * kKmhPerMps;            // Speed (getSpeedP): km/h like the original's word (train.speed is m/s)
    *at<int16_t>(0x6D2450)  = static_cast<int16_t>(s.inTunnel);      // in_tunnel
    *at<float>(0x6D245C)    = s.train.gsensor;                       // GSensePower
    *at<int16_t>(0x6D2468)  = static_cast<int16_t>(s.physics.trainConfig.formation > 0
                                                       ? s.physics.trainConfig.formation : 0);
    *at<int32_t>(0x6D246C)  = s.physics.weather;                     // weather
    *at<float>(0x6D2478)    = static_cast<float>(s.trainRc);         // curve resistance
    *at<int32_t>(0x6D247C)  = s.train.acceleUp;                      // item boost flag
    *at<float>(0x6D248C)    = s.physics.trainConfig.totalWeight;     // mass divisor
    *at<int32_t>(0x6D26A8)  = 0;                                     // horn_state
    *at<uint32_t>(0x6D26AC) = 0;                                     // horn_event
    *at<float>(0x6D2E2C)    = s.train.comLim;                        // track_limit
    *at<float>(0x6D2E3C)    = s.train.comLimNext;                    // next_limit
    *at<int32_t>(0x6D2E40)  = s.train.speedLimitIdx;                 // spdlidx
    *at<float>(0x6D2E48)    = s.train.comAtc;                        // atc_limit
    // Run-mode mirrors (2026-08-13, the departure-hold diagnostic): the
    // autoDriving gate = gameMode == Conductor/2 && RUNNING && autoRunFlg
    // — none was probe-able, so the parked-run branch was invisible.
    // The original's gs slot holds the game mode; the free neighbours
    // carry the RUNNING bit + the autopilot flag.
    *at<int32_t>(0x6D32F8)  = static_cast<int32_t>(s.gameMode);      // game mode
    *at<int32_t>(0x6D32F4)  = s.gameConditionBk;                     // condition bits
    *at<int32_t>(0x6D32F0)  = s.autoRunFlg;                          // autopilot flag
    *at<int32_t>(0x6D3300)  = s.score.life;                          // life
    *at<int32_t>(0x6D3304)  = s.score.totalBonus;                    // total bonus
    // ATS enforcement state (the binary's own words, native_globals.h
    // 0x6d2de0 family): the ack window runs on atsHit/atsTmp/atsChk/atsFrm —
    // driver-side ack logic keys off these exactly as the game does.
    *at<float>(0x6D2E4C)    = s.speedLimits.limAts;                    // limAts (ATS limit)
    *at<int32_t>(0x6D2DE0)  = s.atsTmp;                                // atsTmp
    *at<int32_t>(0x6D2DE4)  = s.atsHit;                                // atsHit
    *at<int32_t>(0x6D2DE8)  = s.atsChk;                                // atsChk
    *at<int32_t>(0x6D2DF0)  = s.atsFrm;                                // atsFrm
    // Replay VCR mirror (C7): recording/playing flags + the recorded
    // frame count, for the live replay-picker check.
    *at<int32_t>(0x6D2E50)  = s.replay.frameCount;                    // frames recorded
    *at<int32_t>(0x6D2E54)  = s.replay.playing ? 1 : 0;               // playing flag
    *at<int32_t>(0x6D2E58)  = s.replay.recording ? 1 : 0;             // recording flag
    *at<int32_t>(0x6D2E5C)  = s.replay.playFrame;                     // playback cursor
    *at<int32_t>(0x6D2E68)  = s.atsAckKey;                              // ack key state
    for (int i = 0; i < 42; ++i) {
        *at<int32_t>(0x6D3318 + 4u * static_cast<uint32_t>(i)) = s.score.bonusAccum[i];
    }
    for (int i = 0; i < 15; ++i) {
        *at<int32_t>(0x6D33C0 + 4u * static_cast<uint32_t>(i)) = s.score.penaltyAccum[i];
    }
    *at<int32_t>(0x6D360C) = s.currentTime;                          // game clock (s)
    *at<int32_t>(0x6D3610) = s.scheduledTime;                        // next-stop arrival (s)
    *at<int32_t>(0x6D427C) = s.overSpdCnt > 0 ? 1 : 0;               // overspd flag
    *at<int32_t>(0x6D4280) = s.atcOverSpdCnt > 0 ? 1 : 0;            // ATC overspeed flag
    *at<uint32_t>(0x6D74CC) = syn.gc;                                // game_condition
    *at<uint32_t>(0x6D7978) = syn.ss;                                // station_start
    *at<uint32_t>(0x6DCB64) = syn.scene;                             // scene_id
    *at<int32_t>(0x6DCE20)  = 0;                                     // exam
    *at<float>(0x6EC1C4)    = s.train.distStop;                      // distance_to_stop
    *at<float>(0x6F0454)    = s.train.runDist;                       // run_distance
    *at<int32_t>(0x6F0458)  = s.train.runDir > 0.0f ? 1 : 0;         // run direction
    // Next-restriction lookahead (harness intel, mirrors the original's
    // spdEventTop scanner): distance to the next speed-limiting marker
    // ahead of the train (limSpeed selector 0x35..0x4e or a heisoku/
    // jyounai ATS section 0x24..0x29) and the limit it will post.
    float nextRestrDist = 0.0f, nextRestrKmh = 0.0f;
    if (s.evt.built && s.evt.groupCount[0] > 0) {
        const float pos = s.runPos;
        float best = 1e30f, bestKmh = 0.0f;
        for (int i = 0; i < s.evt.groupCount[0]; ++i) {
            const auto& ev = s.evt.groups[0][i];
            if (ev.pos <= pos) continue;
            float kmh = 0.0f;
            if (ev.type >= 0x35 && ev.type <= 0x4e) {
                kmh = (ev.type == 0x4e) ? 0.0f
                                        : static_cast<float>((ev.type - 0x35 + 1) * 5);
            } else if (ev.type >= 0x24 && ev.type <= 0x29) {
                // aspect grade 1..3 -> the ELF's ATS row (65/45/25 km/h).
                constexpr float kAtsKmh[3] = {65.0f, 45.0f, 25.0f};
                kmh = kAtsKmh[(ev.type - 0x24) % 3];
            }
            if (kmh == 0.0f) continue;
            const float d = ev.pos - pos;
            if (d < best) { best = d; bestKmh = kmh; }
        }
        if (best < 1e29f) { nextRestrDist = best; nextRestrKmh = bestKmh; }
    }
    *at<float>(0x6D2E60) = nextRestrDist;                            // m to next restriction
    *at<float>(0x6D2E64) = nextRestrKmh;                             // km/h it posts

    writeMenuWork(s.menuFlow);
}

}  // namespace dgf

#endif  // !_WIN32
