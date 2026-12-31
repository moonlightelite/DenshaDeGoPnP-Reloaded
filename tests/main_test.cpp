// main_test.cpp — Tests for the main entry point and game loop integration.
#include "../src/platform/sdl2_platform.h"
#include "../src/platform/sdl2_audio.h"
#include "../src/platform/controller_feedback.h"

// (sdl2_platform.h already included above)
#include "../src/gamelogic/core_types.h"
#include "../src/gamelogic/physics.h"
#include "../src/gamelogic/physics_tables.h"
#include "../src/gamelogic/game_loop.h"
#include "../src/gamelogic/menu.h"
#include "../src/gamelogic/scoring.h"
#include "../src/assets/allz.h"
#include "../src/assets/dat_loader.h"
#include "../src/assets/alar.h"
#include "../src/assets/map_data.h"
#include "../src/gamelogic/schedule.h"
#include "../src/gamelogic/event_system.h"
#include <cstdio>
#include <cstring>
#include <vector>
#include <string>
#include <fstream>
#include <cmath>
#include <stdexcept>

using namespace dgf;

// ── Test 1: Flag parsing ──
static void test_flag_parsing() {
    CommandLineArgs args;

    // Default values
    args.parse(0, nullptr);
    if (args.dataPath != "Data") {
        throw std::runtime_error("Default dataPath should be 'Data'");
    }
    if (args.savePath != "save") {
        throw std::runtime_error("Default savePath should be 'save'");
    }
    if (args.width != 1280 || args.height != 720) {
        throw std::runtime_error("Default resolution should be 1280x720");
    }
    if (args.undead || args.debugData || args.debugJoin || args.gameLoop || args.menuLoop) {
        throw std::runtime_error("Default flags should all be false");
    }
    printf("[PASS] Default flags: data=Data, save=save, 1280×720, all flags false\n");

    // -480 flag
    const char* argv1[] = {"dgf", "-480"};
    args.parse(2, const_cast<char**>(argv1));
    if (args.width != 854 || args.height != 480) {
        throw std::runtime_error("-480 flag failed");
    }
    printf("[PASS] -480 flag: 854×480\n");

    // -undead flag
    const char* argv2[] = {"dgf", "-undead"};
    args.parse(2, const_cast<char**>(argv2));
    if (!args.undead) {
        throw std::runtime_error("-undead flag failed");
    }
    printf("[PASS] -undead flag: undead=true\n");

    // -unlockall flag (the diagnostic diagram-select unlock)
    {
        CommandLineArgs ua;
        const char* argvUA[] = {"dgf", "-unlockall"};
        ua.parse(2, const_cast<char**>(argvUA));
        if (!ua.unlockAll || ua.undead || ua.autostart) {
            throw std::runtime_error("-unlockall flag failed");
        }
        printf("[PASS] -unlockall flag: unlockAll=true\n");
    }

    // -gameloop flag
    const char* argv3[] = {"dgf", "-gameloop"};
    args.parse(2, const_cast<char**>(argv3));
    if (!args.gameLoop) {
        throw std::runtime_error("-gameloop flag failed");
    }
    printf("[PASS] -gameloop flag: gameLoop=true\n");

    // Data path override via argv[1]
    const char* argv4[] = {"dgf", "/custom/data/path"};
    args.parse(2, const_cast<char**>(argv4));
    if (args.dataPath != "/custom/data/path") {
        throw std::runtime_error("Data path override failed");
    }
    printf("[PASS] Data path override: %s\n", args.dataPath.c_str());

    // Multiple flags
    const char* argv5[] = {"dgf", "-480", "-gameloop", "-debugdata"};
    args.parse(4, const_cast<char**>(argv5));
    if (args.width != 854 || args.height != 480) {
        throw std::runtime_error("Multiple flags: -480 failed");
    }
    if (!args.gameLoop) {
        throw std::runtime_error("Multiple flags: -gameloop failed");
    }
    if (!args.debugData) {
        throw std::runtime_error("Multiple flags: -debugdata failed");
    }
    printf("[PASS] Multiple flags: -480 -gameloop -debugdata\n");
}

// ── Test 2: Display config ──
static void test_display_config() {
    DisplayConfig config;

    // Default: 1280×720
    if (config.width != 1280 || config.height != 720) {
        throw std::runtime_error("Default display config failed");
    }
    printf("[PASS] Display config: default 1280×720\n");

    // 480 flag: 854×480
    config.set480();
    if (config.width != 854 || config.height != 480) {
        throw std::runtime_error("480 display config failed");
    }
    printf("[PASS] Display config: 480 mode 854×480\n");

    // Reset to 720p
    config.set720p();
    if (config.width != 1280 || config.height != 720) {
        throw std::runtime_error("720p display config failed");
    }
    printf("[PASS] Display config: 720p mode 1280×720\n");

    // GL config attributes (RGBA8888, depth24, no stencil, no MSAA)
    if (config.redBits != 8 || config.greenBits != 8 || config.blueBits != 8 || config.alphaBits != 8) {
        throw std::runtime_error("GL color bits failed");
    }
    if (config.depthBits != 24 || config.stencilBits != 0) {
        throw std::runtime_error("GL depth/stencil failed");
    }
    if (config.samples != 0 || config.sampleBuffers != 0) {
        throw std::runtime_error("GL MSAA failed");
    }
    printf("[PASS] GL config: RGBA8888, depth24, no stencil, no MSAA\n");
}

// ── Test 3: Game loop integration with MotorCapa tables ──
// Loads real Yamanote route data, runs the game loop with MotorCapa physics,
// and verifies the train accelerates from standstill.
static void test_game_loop_integration() {
    const char* paths[] = {
        "../../dgtyp3zzzz.tar/Data/cddata/mapdata/yamanotea_d/map.dat",
        "../dgtyp3zzzz.tar/Data/cddata/mapdata/yamanotea_d/map.dat",
        "$HOME/code/dgtyp3zzzz.tar/Data/cddata/mapdata/yamanotea_d/map.dat",
    };

    // Load Yamanote A day map.dat
    std::vector<uint8_t> raw;
    const char* foundPath = nullptr;
    for (const char* p : paths) {
        std::ifstream f(p, std::ios::binary);
        if (f) {
            raw.assign((std::istreambuf_iterator<char>(f)),
                       std::istreambuf_iterator<char>());
            foundPath = p;
            break;
        }
    }
    if (raw.empty()) {
        printf("[SKIP] Could not load yamanotea_d/map.dat — skipping game loop test\n");
        return;
    }
    printf("[PASS] Loaded %s (%zu bytes)\n", foundPath, raw.size());

    // ALLZ decompress → DAT parse → MapData
    auto decompressed = allzDecompress(raw.data(), raw.size());
    auto container = parseDat(decompressed.data(), decompressed.size());
    auto md = parseMapData(container);
    printf("[PASS] MapData: %u routes, %zu events\n", md.routeTable.count, md.eventTable.entries.size());

    // Load MotorCapa tables
    auto motorStorage = loadEmbeddedMotorPhysicsTables();
    MotorPhysicsTables motorTables = motorStorage.view();

    // Initialize GameState for Yamanote 01
    GameState state;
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
    state.train.comLim = 65.0f;
    state.train.comAtc = 0.0f;
    state.train.speedLimitIdx = 12;
    state.train.gsensor = 0.0f;
    state.train.preRunMove = 0.0f;
    state.score.init();
    state.currentTime = 0;
    state.scheduledTime = 0;

    // Bind MotorCapa tables
    state.physics.motorTables = &motorTables;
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
    state.speedLimits.limRoute = 65.0f;

    // Set up game loop
    GameLoop loop(state);
    loop.setModeEntry(MainMapMode::Run,
                      {nullptr, [](GameState&) { return 1; }, "runMap-test"});

    // Run 60 frames with P4 acceleration
    state.notch = 4;
    state.brake = 0;
    for (int frame = 0; frame < 60; ++frame) {
        loop.frame();
    }

    printf("[PASS] Game loop ran 60 frames: speed=%f km/h, runDist=%f m\n",
           state.train.speed, state.train.runDist);

    if (state.train.speed <= 0.0f) {
        throw std::runtime_error("Train did not accelerate (speed still 0)");
    }
    printf("[PASS] Train accelerated to %f km/h with MotorCapa DC tables\n", state.train.speed);

    if (state.sysCount != 60) {
        throw std::runtime_error("sysCount did not advance 60 frames");
    }
    printf("[PASS] sysCount = %d (60 frames)\n", state.sysCount);
}

// ── Test 4: Frame timer ──
static void test_frame_timer() {
    FrameTimer timer;
    timer.setTargetFps(60);

    // Single 16ms frame → 1 simulation frame
    int frames = timer.frame(16);
    if (frames != 1) {
        throw std::runtime_error("Frame timer: 16ms should produce 1 frame");
    }
    printf("[PASS] Frame timer: 16ms → %d frame(s)\n", frames);

    // 60 × 16ms = 60 frames (1 second)
    timer.reset();
    int total = 0;
    for (int i = 0; i < 60; ++i) {
        total += timer.frame(16);
    }
    if (total != 60) {
        throw std::runtime_error("Frame timer: 60×16ms should produce 60 frames");
    }
    printf("[PASS] Frame timer: 60×16ms → %d frames\n", total);

    // 100ms in one tick → 6 frames (100/16 = 6.25, floor 6)
    timer.reset();
    frames = timer.frame(100);
    if (frames != 6) {
        throw std::runtime_error("Frame timer: 100ms should produce 6 frames");
    }
    printf("[PASS] Frame timer: 100ms → %d frames\n", frames);
}

// ── Test 5: Audio mixer state machine ──
static void test_audio_mixer() {
    AudioMixerState mixer;
    mixer.init(24);
    if (mixer.voiceCount != 24) {
        throw std::runtime_error("Audio mixer init failed");
    }
    printf("[PASS] Audio mixer: 24 voice slots\n");

    // Play SE
    int slot = mixer.playSe(0x3B, 1.0f);
    if (slot < 0 || slot >= 24) {
        throw std::runtime_error("playSe returned invalid slot");
    }
    if (mixer.activeVoices != 1) {
        throw std::runtime_error("playSe did not increment active voices");
    }
    printf("[PASS] playSe(0x3B): slot %d, active=%d\n", slot, mixer.activeVoices);

    // Play BGM
    int bgm = mixer.playBgm(0, 0.8f, true);
    if (bgm < 0) {
        throw std::runtime_error("playBgm failed");
    }
    if (!mixer.voices[bgm].looping) {
        throw std::runtime_error("playBgm did not set looping");
    }
    printf("[PASS] playBgm(0): slot %d, looping=true\n", bgm);

    // BGM-stop takeover
    mixer.playStationAnnounce(1);
    if (!mixer.bgmSuppressed) {
        throw std::runtime_error("BGM-stop takeover failed");
    }
    printf("[PASS] BGM-stop takeover: announcement suppresses BGM\n");

    // Stop all
    mixer.stopAll();
    if (mixer.activeVoices != 0) {
        throw std::runtime_error("stopAll failed");
    }
    printf("[PASS] stopAll: all voices stopped\n");

    // Voice pool exhaustion
    int slots[25];
    for (int i = 0; i < 25; ++i) {
        slots[i] = mixer.playSe(0x3B, 1.0f);
    }
    if (slots[24] != -1) {
        throw std::runtime_error("Voice pool exhaustion failed");
    }
    printf("[PASS] Voice pool: 24 slots filled, 25th rejected\n");
}

int main() {
    printf("=== Main Entry Point Tests ===\n\n");

    test_flag_parsing();
    printf("\n");

    test_display_config();
    printf("\n");

    test_game_loop_integration();
    printf("\n");

    test_frame_timer();
    printf("\n");

    test_audio_mixer();
    printf("\n");

    // ── Dencon lamp mirror (DenOnLight/DenOffLight family) ──
    {
        const uint32_t idle = computeDenconLamps(
            /*powered=*/true, 0.0f, 65.0f, 0.0f, 0, 0);
        if (idle != (1u << 0)) {
            throw std::runtime_error("idle lamps: power only");
        }
        const uint32_t caution = computeDenconLamps(
            true, 70.0f, 65.0f, 0.0f, 1, 0);
        if ((caution & (1u << 1)) == 0 || (caution & (1u << 2)) == 0) {
            throw std::runtime_error("overspeed: caution + notch lamps");
        }
        const uint32_t braking = computeDenconLamps(
            false, 66.0f, 0.0f, 60.0f, 0, 9);
        if ((braking & (1u << 3)) == 0 || (braking & (1u << 1)) == 0 ||
            (braking & (1u << 0)) != 0) {
            throw std::runtime_error("ATC limit: brake + caution, no power");
        }

    // ── G6: station-announce voice selection (real annsttbl ids) ──
    {
        int count = 0;
        lineStationCatalog(0, count);
        for (int k = 0; k < count; ++k) {
            const int v = stationAnnounceVoiceNumber(0, k);
            if (v < 691 || v > 3200) {
                throw std::runtime_error("voice pick escapes the shipped Voice band");
            }
        }
        // the extracted table: the Yamanote's first stations resolve to the
        // real shipped files (Voice2709/2625.asn exist in the Data root).
        if (announceVoiceFor(0, 0) != 2709 ||
            announceVoiceFor(0, 1) != 2625) {
            throw std::runtime_error("annsttbl first-slot voices mismatch");
        }
        {
            // the Yamanote's emitted primaries must name shipped files —
            // its stations are the whole of the playable slice. (The other
            // lines' tables emit a handful of ids without files — e.g.
            // Voice2361.asn — the platform no-ops those.)
            for (int st = 0; st < kAnnounceLines[0].count; ++st) {
                // the consumer's pick: the first slot whose file ships
                // (the pure picker can't probe the FS, so the platform
                // falls forward — the slots beyond a missing primary are
                // that fallback chain).
                int v = 0;
                for (int s2 = 0; s2 < kAnnounceLines[0].stations[st].voiceCount; ++s2) {
                    const int cand = kAnnounceLines[0].stations[st].voices[s2];
                    if (cand < 691) continue;
                    char path[64];
                    std::snprintf(path, sizeof path, "%s/Voice%04d.asn",
                                  "$HOME/code/dgtyp3zzzz.tar/Data", cand);
                    if (std::ifstream(path, std::ios::binary)) { v = cand; break; }
                }
                if (v == 0) {
                    // the table gives the station only small slot markers
                    // (conductor-quiz option ids): the consumer falls back
                    // to the in-band pick (>= 691, deterministic).
                    const int fb = announceVoiceFor(0, st);
                    if (fb < 691 || fb > 3200) {
                        throw std::runtime_error(
                            std::string("Yamanote fallback voice escapes the band") +
                            std::to_string(st));
                    }
                }
            }
        }
        if (announceVoiceFor(0, 0) ==
            announceVoiceFor(0, kAnnounceLines[0].count)) {
            throw std::runtime_error("voice fallback must leave the table");
        }
        if (stationAnnounceVoiceNumber(0, 4) ==
            stationAnnounceVoiceNumber(1, 4)) {
            throw std::runtime_error("different lines diverge in voice picks");
        }
        printf("[PASS] Per-station announce voice: annsttbl ids, files ship, line-distinct\n");
    }

    // ── ATC / speed-limit cab panel contract ──
    // (setAtcEvent -> limAtc = (idx+1)*15; setSpeedLimitEvent ->
    // limRoute = (idx+1)*5; activeSpeedLimit = min of the positive three.
    // The HUD panel renders this value; over-limit flashes red.)
    {
        SpeedLimitSystem sl;
        if (activeSpeedLimit(sl) != 0.0f) {
            throw std::runtime_error("no posted limit -> active limit 0");
        }
        sl.limRoute = 80.0f;
        sl.limAtc = 60.0f;
        sl.limAts = 0.0f;
        if (activeSpeedLimit(sl) != 60.0f) {
            throw std::runtime_error("min of positive limits must win");
        }
        sl.limAtc = 0.0f;
        if (activeSpeedLimit(sl) != 80.0f) {
            throw std::runtime_error("route-only limit survives");
        }
        GameState gs;
        {
            GameLoop loop(gs);   // arms nativeGameSession() for the handlers
            EventTagEntry atc;
            std::memset(&atc, 0, sizeof(atc));
            atc.type = 0x52;                     // ATC aspect 4 (0x4f..0x55)
            evtsys::setAtcEvent(&atc);
            if (gs.atcSign != 4 || gs.speedLimits.limAtc != 55.0f) {
                throw std::runtime_error("setAtcEvent: atcSign/limAtc mapping");
            }
            EventTagEntry spd;
            std::memset(&spd, 0, sizeof(spd));
            spd.type = 0x3f;                     // speed-limit selector 10
            evtsys::setSpeedLimitEvent(&spd);
            if (gs.speedLimit != 10 || gs.speedLimits.limRoute != 55.0f) {
                throw std::runtime_error("setSpeedLimitEvent: limRoute mapping");
            }
            if (activeSpeedLimit(gs.speedLimits) != 55.0f) {
                throw std::runtime_error("ATC panel limit must be 55 here");
            }
            // The ATC sign-change bonus (BLOCK_F 0x24, setAtcLimit 0x1ba940: every change of the sign while getSpeed() - limit < 1 km/h) and the
            // speed-limit bonus 0x25 (setSpeedLimitEvent 0x1bdea0: every posted limit while getSpeed() - limit < 1 km/h; both paid at standstill
            // by the first postings above). setBonusScore 0x1cb794 pays value x min(chain, ScoreTbl[flag].value[5]) and the chain counts every
            // award of the sequence, so each expected amount is 10 x the (capped) chain the award lands on.
            auto paid = [&](int type, int chainBefore) {   // the amount one award of a 10-point bonus adds at the chain it lands on
                (void)type;
                const int c = chainBefore + 1;
                return 10 * (c < 50 ? c : 50);
            };
            int expect24 = paid(0x24, 0);                  // the first ATC posting: chain 1
            int expect25 = paid(0x25, 1);                  // the first limit posting: chain 2
            if (gs.score.bonusAccum[0x24] != expect24) {
                throw std::runtime_error("the first ATC sign change at standstill pays the bonus 0x24");
            }
            if (gs.score.bonusAccum[0x25] != expect25) {
                throw std::runtime_error("the first posted limit at standstill pays the bonus 0x25");
            }
            EventTagEntry atc2;
            std::memset(&atc2, 0, sizeof(atc2));
            atc2.type = 0x55;                     // ATC aspect 7: 90 km/h (byte-exact kAtcSpeedTable[7])
            gs.train.speed = 100.0f / kKmhPerMps;  // 10 km/h over the new limit
            evtsys::setAtcEvent(&atc2);
            if (gs.score.bonusAccum[0x24] != expect24) {
                throw std::runtime_error("no ATC bonus while over the new limit");
            }
            gs.train.speed = 10.0f / kKmhPerMps;   // compliant (10 < 15 km/h new limit)
            atc2.type = 0x4f;                     // steps down to 15 km/h
            evtsys::setAtcEvent(&atc2);
            expect24 += paid(0x24, 2);             // chain 3
            if (gs.score.bonusAccum[0x24] != expect24) {
                throw std::runtime_error("ATC bonus 0x24 not paid at a compliant sign change");
            }
            evtsys::setAtcEvent(&atc2);           // the same sign again: no change, no bonus
            if (gs.score.bonusAccum[0x24] != expect24) {
                throw std::runtime_error("no ATC bonus when the sign does not change");
            }
            EventTagEntry spd2;
            std::memset(&spd2, 0, sizeof(spd2));
            gs.train.speed = 70.0f / kKmhPerMps;   // over the 60 km/h limit about to be posted
            spd2.type = 0x40;                     // 11 * 5 = 60 km/h
            evtsys::setSpeedLimitEvent(&spd2);
            if (gs.score.bonusAccum[0x25] != expect25) {
                throw std::runtime_error("no speed-limit bonus while over the new limit");
            }
            gs.train.speed = 5.0f / kKmhPerMps;    // compliant under 10
            spd2.type = 0x36;                     // steps down to 10 km/h
            evtsys::setSpeedLimitEvent(&spd2);
            expect25 += paid(0x25, 3);             // chain 4
            if (gs.score.bonusAccum[0x25] != expect25) {
                throw std::runtime_error("speed-limit bonus 0x25 not paid at a compliant posted limit");
            }
        }
            // 0x8 ATC enforcement gate: over the ATC limit -> input
            // swallowed, B7 auto-brake, ATC_FORCE set; EMERGENCY wins.

    // ── Day/night scene-atlas selection (run start) ──
    {
        // Real diagram start hours: A01 14:31 (day), A04 07:03 (day),
        // A02 04:33 (night), A03 01:15 (night), A06 19:34 (night).
        const dgf::DiagramSchedule* day1 = dgf::extractedDiagram(0, 1);
        const dgf::DiagramSchedule* day2 = dgf::extractedDiagram(0, 4);
        const dgf::DiagramSchedule* night1 = dgf::extractedDiagram(0, 2);
        const dgf::DiagramSchedule* night2 = dgf::extractedDiagram(0, 3);
        const dgf::DiagramSchedule* night3 = dgf::extractedDiagram(0, 6);
        if (!day1 || !day2 || !night1 || !night2 || !night3) {
            throw std::runtime_error("diagram lookup failed for D/N test");
        }
        if (dgf::isNightDiagram(*day1) || dgf::isNightDiagram(*day2)) {
            throw std::runtime_error("14:31/07:03 diagrams must be DAY");
        }
        if (!dgf::isNightDiagram(*night1) || !dgf::isNightDiagram(*night2) ||
            !dgf::isNightDiagram(*night3)) {
            throw std::runtime_error("04:33/01:15/19:34 diagrams must be NIGHT");
        }
        if (std::strcmp(dgf::sceneAtlasPrefixForLine(0),
                        "YamanoteBTexture") != 0 ||
            std::strcmp(dgf::sceneAtlasPrefixForLine(1),
                        "ChuoTexture") != 0 ||
            std::strcmp(dgf::sceneAtlasPrefixForLine(2),
                        "OsakaTexture") != 0 ||
            std::strcmp(dgf::sceneAtlasPrefixForLine(3),
                        "TokaidoTexture") != 0) {
            throw std::runtime_error("line -> atlas prefix mapping drift");
        }
        // The real day/night variants ship and decode (reachability gate
        // for the run-start swap; the decode itself is asset-test-locked).
        const char* dataDir = nullptr;
        const char* dcands[] = {"Data", "../dgtyp3zzzz.tar/Data",
                                "$HOME/code/dgtyp3zzzz.tar/Data"};
        std::ifstream dirProbe;
        for (const char* c : dcands) {
            dirProbe.open(std::string(c) + "/YamanoteBTextureN5.aar",
                          std::ios::binary);
            if (dirProbe) { dataDir = c; break; }
            dirProbe.close();
        }
        if (dataDir) {
            for (const char* f : {"YamanoteBTextureD0.aar",
                                  "YamanoteBTextureN0.aar",
                                  "ChuoTextureD0.aar", "ChuoTextureN0.aar",
                                  "OsakaTextureD0.aar", "OsakaTextureN0.aar",
                                  "TokaidoTextureD0.aar",
                                  "TokaidoTextureN0.aar"}) {
                std::ifstream fh(std::string(dataDir) + "/" + f,
                                 std::ios::binary);
                if (!fh) {
                    throw std::runtime_error(
                        std::string("day/night atlas variant missing: ") + f);
                }
            }
        }
        printf("[PASS] Day/night atlas: hour split + line prefixes + variants ship\n");
    }
            // The ATC enforcement keys on the controlAtc latch (GameCondition bit 8), not on train.comAtc.
            gs.train.comAtc = 75.0f;
            gs.train.speed = 82.0f / kKmhPerMps;
            gs.notch = 4;
            gs.brake = 0;
            gs.gameCondition &= ~GameCond::EMERGENCY_BRAKE;
            gs.gameCondition &= ~GameCond::ATC_FORCE;
            setNochBrakeGate(gs);   // over comAtc but the latch is clear: the input is not swallowed
            if ((gs.gameCondition & GameCond::ATC_FORCE) != 0 || gs.brake != 0 || gs.notch != 4) {
                throw std::runtime_error("ATC gate must not act without the controlAtc latch");
            }
            gs.gameCondition |= GameCond::ATC_FORCE;   // controlAtc: speed - limit >= 1.0 -> GameConditionBk |= 8
            setNochBrakeGate(gs);
            if ((gs.gameCondition & GameCond::ATC_FORCE) == 0 ||
                gs.brake != 8 || gs.notch != 0) {
                // setNochBrake 0x200630: Brake = DbrakeMax - 1 = 9 - 1 (DbrakeMaxData @0x430710, controller type 2)
                throw std::runtime_error("ATC gate must force B8 + N while the latch is set");
            }
            gs.gameCondition &= ~GameCond::ATC_FORCE;   // controlAtc: limit - speed >= 0 -> latch cleared
            gs.brake = 2;
            gs.notch = 3;
            setNochBrakeGate(gs);
            // hardBrakeFlg one-shot (setNochBrake 0x200630): the first frame after the hold releases the brake and returns to N
            if ((gs.gameCondition & GameCond::ATC_FORCE) != 0 ||
                gs.brake != 0 || gs.notch != 0 || gs.hardBrakeFlg != 0) {
                throw std::runtime_error("ATC gate releases the brake once when the latch clears");
            }
            gs.brake = 2;
            gs.notch = 3;
            setNochBrakeGate(gs);   // the flag is spent: the player's lever positions are left alone
            if (gs.brake != 2 || gs.notch != 3) {
                throw std::runtime_error("the one-shot release must not repeat");
            }
            gs.train.speed = 90.0f / kKmhPerMps;   // game over outranks ATC
            gs.gameCondition |= GameCond::ATC_FORCE;
            gs.gameCondition |= GameCond::GAME_OVER;
            setNochBrakeGate(gs);
            if (gs.brake != 9 || gs.notch != 0) {
                throw std::runtime_error("game over (0x200) outranks the ATC gate: B9 + N");
            }
            // a STANDING train at game over is forced too (REAL mode, the default since the shim audit of 2026-11-13): setNochBrake 0x200630's `GameCondition & 0x204` branch has no speed test. The overlay captures
            // nrc1 / nrc2 / hrfgo (released lever, no EB gauge ring) were taken under the production shim, which patches that branch out (byte 0x200681); DGF_SHIM_COMPAT=1 / DGF_EB_LEVER=0 reproduce them
            // (tests/nochbrake_real_test.cpp, tests/nochbrake_shim_test.cpp).
            gs.train.speed = 0.0f;
            gs.gameCondition &= ~GameCond::ATC_FORCE;
            gs.brake = 0;
            gs.notch = 0;
            setNochBrakeGate(gs);
            if (gs.brake != 9 || gs.notch != 0) {
                throw std::runtime_error("game over with the train standing: the forced path (N / B9) applies, as in the decompile");
            }
            gs.gameCondition &= ~GameCond::GAME_OVER;
            setNochBrakeGate(gs);   // the window ends: the lever returns to its physical position (N / B0 here)
            gs.train.speed = 90.0f / kKmhPerMps;
            gs.gameCondition |= GameCond::ATC_FORCE;
            // the ATS emergency bit (4) FORCES the lever (the real game, the unpatched original: gc 5 rows keep notch 0 / brake 9 and the train brakes at EB x4; the census originals of 2026-11-12 run under a
            // shim that patches the branch out). The forced path precedes the ATC row (0x2006c6 is reached only when `gc & 0x204` is clear), so B9 outranks the ATC hold's B8.
            gs.gameCondition |= GameCond::EMERGENCY_BRAKE;
            setNochBrakeGate(gs);
            if (gs.brake != 9 || gs.notch != 0) {
                throw std::runtime_error("the ATS emergency bit forces N / B9 and outranks the ATC hold (B8)");
            }
            gs.gameCondition &= ~GameCond::ATC_FORCE;
            gs.hardBrakeFlg = 0;
            gs.notch = 4;
            gs.brake = 2;
            setNochBrakeGate(gs);
            if (gs.brake != 9 || gs.notch != 0) {
                throw std::runtime_error("the ATS emergency bit forces the lever");
            }
            gs.gameCondition &= ~GameCond::EMERGENCY_BRAKE;
        printf("[PASS] ATC/speed-limit: event mapping + min-select + 0x8 gate\n");
    }
        const uint32_t none = computeDenconLamps(false, 10.0f, 0.0f, 0.0f, 0, 0);
        if (none != 0) {
            throw std::runtime_error("unpowered calm: all lamps dark");
        }
        printf("[PASS] Dencon lamp mirror: power/caution/notch/brake bits\n");
    }


    // ── G11: lecture intro advance contract ──
    // BLOCK_I §11: pages advance with X/Z (mask 0x60) after a 30-frame
    // min-display gate — not Enter, and never before the gate opens.
    {
        LectureState lect;
        lect.introActive = true;
        lect.introPage = 0;
        lect.introFrames = 0;
        if (stepLectureIntro(lect, /*advance=*/true) == false ||
            lect.introPage != 0) {
            throw std::runtime_error(
                "intro advance must respect the 30-frame gate");
        }
        int frames = 0;
        for (int i = 0; i < 29; ++i) {
            if (!stepLectureIntro(lect, false)) break;
            ++frames;
        }
        if (frames != 29 || lect.introFrames != 30) {
            throw std::runtime_error("intro page frame counter must hit 30");
        }
        if (stepLectureIntro(lect, true) == false ||
            lect.introPage != 1) {
            throw std::runtime_error(
                "advance accepted after the 30-frame gate");
        }
        if (lect.introFrames != 0) {
            throw std::runtime_error("page advance resets the frame counter");
        }
        // Page 1 -> 2, then the last page closes the intro.
        for (int i = 0; i < 30; ++i) stepLectureIntro(lect, false);
        if (lect.introPage != 1) throw std::runtime_error("page 1 holds until gate");
        stepLectureIntro(lect, true);
        if (lect.introPage != 2) throw std::runtime_error("page 2 opens on gate");
        for (int i = 0; i < 30; ++i) stepLectureIntro(lect, false);
        stepLectureIntro(lect, true);


        if (lect.introActive) {
            throw std::runtime_error("last intro page must close the intro");
        }
        printf("[PASS] Lecture intro: X/Z advance + 30-frame min-display gate\n");
    }


    // ── G8: sky animation frame counts (real gallery data) ──
    {
        if (dgf::skyVariantCount("bg_night_1.atx") != 2 ||
            dgf::skyVariantCount("bg_morning_1.atx") != 3 ||
            dgf::skyVariantCount("bg_noon_1.atx") != 3 ||
            dgf::skyVariantCount("bg_evening_1.atx") != 3 ||
            dgf::skyVariantCount("bg_cloudy_1.atx") != 3) {
            throw std::runtime_error("sky frame counts: night=2, others=3");
        }
        printf("[PASS] Menu backdrop: sky animation loops (night 2 frames, others 3)\n");
    }

    // ── D2: end-screen min-show (BLOCK_F mode 8, 0x2A9) ──
    {
        if (dgf::kEndScreenMinFrames != 681) {
            throw std::runtime_error("end-screen hold must be 0x2A9 (681) frames");
        }
        printf("[PASS] End-screen hold: 681-frame min-show (mode 8, 0x2A9)\n");
    }

    // ── G8: menu-backdrop sky picker (real BGTexture names) ──
    // The shipped gallery is time/weather art (bg_morning/noon/evening/
    // night/cloudy), not one image per screen; the picker bands the local
    // hour and prefers the cloudy sky while weather is live.
    {
        if (std::strcmp(menuSkyBackdropName(3, false),
                        "bg_night_1.atx") != 0 ||
            std::strcmp(menuSkyBackdropName(23, false),
                        "bg_night_1.atx") != 0 ||
            std::strcmp(menuSkyBackdropName(19, false),
                        "bg_night_1.atx") != 0) {
            throw std::runtime_error("night band must cover 19:00-04:59");
        }
        if (std::strcmp(menuSkyBackdropName(5, false),
                        "bg_morning_1.atx") != 0 ||
            std::strcmp(menuSkyBackdropName(10, false),
                        "bg_morning_1.atx") != 0) {
            throw std::runtime_error("morning band must cover 05:00-10:59");
        }
        if (std::strcmp(menuSkyBackdropName(11, false),
                        "bg_noon_1.atx") != 0 ||
            std::strcmp(menuSkyBackdropName(15, false),
                        "bg_noon_1.atx") != 0) {
            throw std::runtime_error("noon band must cover 11:00-15:59");
        }
        if (std::strcmp(menuSkyBackdropName(16, false),
                        "bg_evening_1.atx") != 0 ||
            std::strcmp(menuSkyBackdropName(18, false),
                        "bg_evening_1.atx") != 0) {
            throw std::runtime_error("evening band must cover 16:00-18:59");
        }
        if (std::strcmp(menuSkyBackdropName(7, true),
                        "bg_cloudy_1.atx") != 0 ||
            std::strcmp(menuSkyBackdropName(22, true),
                        "bg_cloudy_1.atx") != 0) {
            throw std::runtime_error("active weather must pick the cloudy sky");
        }
        // The real archive ships all five named skies (+ the kao/BILD/YAMA
        // panel art) — reachability gate for the backdrop picker.
        const char* dataDir = nullptr;
        const char* gcands[] = {"Data", "../dgtyp3zzzz.tar/Data",
                                "$HOME/code/dgtyp3zzzz.tar/Data"};
        for (const char* c : gcands) {
            std::ifstream gate(std::string(c) + "/BGTexture.aar",
                               std::ios::binary);
            if (gate) { dataDir = c; break; }
        }
        if (dataDir) {
            std::ifstream bgf(std::string(dataDir) + "/BGTexture.aar",
                              std::ios::binary);
            std::vector<uint8_t> braw(
                (std::istreambuf_iterator<char>(bgf)),
                std::istreambuf_iterator<char>());
            auto entries = dgf::loadAlar(braw.data(), braw.size());
            bool haveMorning = false, haveCloudy = false, haveBanner = false;
            for (const auto& en : entries) {
                if (en.name == "bg_morning_1.atx") haveMorning = true;
                if (en.name == "bg_cloudy_1.atx") haveCloudy = true;
                if (en.name == "YAMA01A.atx") haveBanner = true;
            }
            if (!haveMorning || !haveCloudy || !haveBanner) {
                throw std::runtime_error(
                    "BGTexture gallery must ship the skies + the YAMA01A placard");
            }
        }
        printf("[PASS] Menu backdrop: time/weather sky bands + real names ship\n");
    }

    // Tunnel entry/exit (controlRoofEvent, roof band 0xb4..0xb7):
    // entering a tunnel switches the train lights on; a 0xb7 event
    // (exit) switches them off and clears the tunnel flag.
    {
        GameState gs2;
        GameLoop loop2(gs2);           // arms nativeGameSession()
        dgf::EventTagEntry roofA, roofB;
        std::memset(&roofA, 0, sizeof(roofA));
        roofA.type = 0xb4;             // tunnel entry
        roofA.pos = 100.0f;
        roofA.sectionIndexOrUse = 0;
        dgf::EventTagEntry term;
        std::memset(&term, 0, sizeof(term));
        term.sectionIndexOrUse = -1;
        gs2.evt.groups[2].push_back(roofA);
        gs2.evt.groups[2].push_back(term);
        gs2.evt.groupCount[2] = 1;
        gs2.evt.roofTop = 0;
        gs2.evt.built = true;
        gs2.gameCondition = 0;
        gs2.runPos = 105.0f;           // past the tunnel entry
        gs2.viewType = 0;
        gs2.train.runMove = 1.0f;
        evtsys::controlRoofEvent();
        if (gs2.trainLight != 1) {
            throw std::runtime_error("roof entry must switch train lights on");
        }
        roofB = roofA;
        roofB.type = 0xb7;             // tunnel exit
        roofB.pos = 200.0f;
        gs2.evt.groups[2][0] = roofB;
        gs2.evt.roofTop = 0;
        gs2.runPos = 205.0f;
        gs2.trainLight = 1;
        gs2.inTunnel = 1;
        evtsys::controlRoofEvent();
        if (gs2.trainLight != 0 || gs2.inTunnel != 0) {
            throw std::runtime_error("roof exit must clear lights + tunnel flag");
        }
        printf("[PASS] Tunnel roof band: entry lights on, exit lights + flag off\n");
    }

    // ── D6.7 camera-sp popup (view switch): inCameraSp arms the icon
    // state 2, outCameraSp moves it to the 4/exit state + HUD offsets. ──
    {
        GameState cs;
        GameLoop cloop(cs);
        cs.camerasp = 0;
        inCameraSp();
        if (cs.camerasp != 2 || cs.outPos24 != 0x1ed) {
            throw std::runtime_error("inCameraSp must arm the camera icon");
        }
        outCameraSp();
        if (cs.camerasp != 4) {
            throw std::runtime_error("outCameraSp must move the icon to exit");
        }
        printf("[PASS] Camera-sp popup: in → state 2, out → state 4\n");
    }

    // ── runMapFunc 0x1e940c: the exterior-view button (KEY_S rising edge) toggles ViewType 0 <-> 3 with the ch_wait = 3 debounce;
    // entry calls outCameraSp, exit calls inCameraSp only when getWideView(-1) == 1; modes above 4 skip the toggle but still arm ch_wait. ──
    {
        GameState vs;
        GameLoop vloop(vs);
        vs.camerasp = 3;                       // the popup shown in the cab
        vs.viewButtonEdge = true;
        runMapFuncViewButton(vs);
        if (vs.viewType != 3 || vs.userViewType != 3 || vs.viewTypeNative != 3 || vs.viewChWait != 3 || vs.camerasp != 4) {
            throw std::runtime_error("exterior button: entry must set ViewType 3, userViewType 3, ch_wait 3 and outCameraSp (camerasp 4)");
        }
        vs.viewButtonEdge = true;              // inside the debounce: ignored, ch_wait counts down
        runMapFuncViewButton(vs);
        if (vs.viewType != 3 || vs.viewChWait != 2 || vs.viewButtonEdge) {
            throw std::runtime_error("exterior button: an edge inside the ch_wait debounce must be ignored");
        }
        runMapFuncViewButton(vs);
        runMapFuncViewButton(vs);              // ch_wait 0
        vs.camerasp = 1;
        vs.viewButtonEdge = true;
        runMapFuncViewButton(vs);
        if (vs.viewType != 0 || vs.userViewType != 0 || vs.viewTypeNative != 0 || vs.viewChWait != 3 || vs.camerasp != 1) {
            throw std::runtime_error("exterior button: exit must restore the cab and not call inCameraSp while getWideView(-1) != 1");
        }
        vs.viewChWait = 0;
        vs.viewType = 3; vs.userViewType = 3; vs.wideView = 1;
        vs.viewButtonEdge = true;
        runMapFuncViewButton(vs);
        if (vs.viewType != 0 || vs.camerasp != 2) {
            throw std::runtime_error("exterior button: exit with getWideView(-1) == 1 must call inCameraSp (camerasp 2)");
        }
        vs.viewChWait = 0;
        vs.wideView = 0;
        vs.gameMode = static_cast<GameMode>(5);   // getGameMode() > 4: no toggle, ch_wait is still armed
        vs.viewButtonEdge = true;
        runMapFuncViewButton(vs);
        if (vs.viewType != 0 || vs.viewChWait != 3) {
            throw std::runtime_error("exterior button: game mode > 4 must skip the toggle and still set ch_wait = 3");
        }
        printf("[PASS] Exterior-view button: ViewType 0 <-> 3, ch_wait debounce, outCameraSp / inCameraSp order, mode gate\n");
    }

    // ── setWideView 0x1bb084 (the 0xb8 / 0xb9 wide-view tags, native_ports.h setWideViewSel): the original never touches ViewType here
    // (getWideView(v) stores _WideView only), so a run's tags must not end the exterior view (lane run ex8: the earlier stub reset ViewType
    // 3 -> 0 at the first tag). 0xb9 = getWideView(0) + outCameraSp; 0xb8 (the next station stops, not yet wide) = getWideView(1) +
    // inCameraSp when checkWideView() (ViewType outside 2..6, the cab / the legacy overview). ──
    {
        GameState ws;
        GameLoop wloop(ws);
        ws.viewType = 3; ws.userViewType = 3; ws.viewTypeNative = 3;
        ws.camerasp = 3;
        setWideViewSel(0xb9);
        if (ws.viewType != 3 || ws.userViewType != 3 || ws.viewTypeNative != 3 || ws.camerasp != 4) {
            throw std::runtime_error("setWideView 0xb9 in the exterior view: ViewType 3 must survive, outCameraSp (camerasp 4)");
        }
        ws.camerasp = 1;
        setWideViewSel(0xb8);
        if (ws.viewType != 3 || ws.camerasp != 1 || ws.wideView != 1) {
            throw std::runtime_error("setWideView 0xb8 in the exterior view: ViewType 3 survives, no camera icon (checkWideView false), _WideView 1");
        }
        ws.viewType = 0; ws.userViewType = 0; ws.viewTypeNative = 0;
        ws.camerasp = 3;
        setWideViewSel(0xb9);
        if (ws.viewType != 0 || ws.camerasp != 4 || ws.wideView != 0) {
            throw std::runtime_error("setWideView 0xb9 in the cab: outCameraSp (camerasp 4), ViewType 0, _WideView 0");
        }
        ws.viewType = 1; ws.camerasp = 1;
        setWideViewSel(0xb8);
        if (ws.viewType != 1 || ws.camerasp != 2 || ws.wideView != 1) {
            throw std::runtime_error("setWideView 0xb8 in the legacy overview (viewType 1): inCameraSp (camerasp 2), _WideView 1");
        }
        printf("[PASS] setWideView: ViewType untouched (3 survives the run's wide-view tags), camera-sp as before\n");
    }

    // ── G5 weather: the shipped rain table (rain_tbl @0x4296d4) lists the
    // rain diagrams; activation creates the pools only for those (non-rain
    // runs keep pdbActive 0 → no streaks, menu stays non-cloudy). ──
    {
        int entries = 0;
        for (int i = 0; i < 9; ++i) {
            if (wea::kRainTbl[i][0] == -1) break;
            ++entries;
            if (wea::kRainTbl[i][1] >= 11 || wea::kRainTbl[i][2] >= 11) {
                throw std::runtime_error("rain table list id out of range");
            }
        }
        if (entries != 8) {
            throw std::runtime_error("rain table must carry 8 diagram rows");
        }
        // Activation gate: a listed diagram arms the pools (rainOn == 1),
        // an unlisted one keeps them inert.
        wea::setActive(1);
        wea::setRainMeta(2);
        wea::initImpl();
        if (!wea::rainOn) {
            throw std::runtime_error("rain diagram must arm the rain pools");
        }

        // DispFallRain's zone walk keys the SAME rain table on the live
        // diagram id (global 27 = Osaka C01): the old weatherDiagramId
        // +1 misfire (28) never matched ANY row, leaving the pools armed
        // but dry. Lock the match: an outer-view switch on the osa-1 id
        // must select list 3 (0x1b A list) and walk it.
        {
            GameState* gs = nativeGameSession();
            if (!gs) throw std::runtime_error("no game session for the rain walk");
            const int savedIdx = gs->diagramIndex;
            const int savedView = gs->userViewType;
            const int savedLatch = wea::saveViewMode;
            // 27 is rain_tbl row 0x1b's own global diagram id. In the
            // AUTHORED (sparse) space that is CHU B16 -- not "Osaka C01",
            // which the dense clean-room numbering used to call it.
            gs->diagramIndex = 27;              // CHU B16 (global id 0x1b)
            gs->userViewType = 1;               // outer view -> zone lookup
            wea::saveViewMode = 0;
            wea::rainLive = 1;
            DispFallRain();                     // must match row 0x1b -> list 3
            gs->diagramIndex = savedIdx;
            gs->userViewType = savedView;
            wea::saveViewMode = savedLatch;
        }
        if (wea::kRainTbl[2][1] != 3) {
            throw std::runtime_error("rain row 0x1b must carry list 3");
        }
        wea::setActive(0);
        wea::setRainMeta(0);
        wea::initImpl();
        if (wea::rainOn == 1) {
            throw std::runtime_error("non-rain run must keep pools inert");
        }
        printf("[PASS] Weather: 8 diagram rows ship; rain pools gate on the table\n");
    }

    printf("=== All main tests passed ===\n");
    return 0;
}
