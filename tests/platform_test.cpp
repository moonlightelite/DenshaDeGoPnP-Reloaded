// platform_test.cpp — Tests for SDL2 platform input mapping and audio routing.
// These tests verify the input mapping logic (notch/brake/controller type) and
// audio mixer routing (source/buffer/stream lifecycle) without requiring SDL2
// or OpenAL to be installed. The SDL2/OpenAL calls are behind #ifdef guards.

#include "../src/platform/sdl2_platform.h"
#include "../src/platform/sdl2_audio.h"
#include "../src/gamelogic/core_types.h"
#include <cstdio>
#include <cmath>
#include <stdexcept>
#include <cstring>

using namespace dgf;

// ── Test 1: Controller type detection ──
// Controller types: 0=digital (keyboard), 2=detent (SDL2 GameController),
// 3=detent variant, 4=analog (raw axis)
static void test_controller_type_detection() {
    InputState input{};

    // Type 0: digital (keyboard) — notch/brake are discrete values
    input.controllerType = 0;
    input.rawNotch = 3;
    input.rawBrake = 0;
    auto mapped = mapControllerInput(input);
    if (mapped.notch != 3 || mapped.brake != 0) {
        throw std::runtime_error("Digital controller mapping failed");
    }
    printf("[PASS] Digital controller (type 0): notch=%d, brake=%d\n", mapped.notch, mapped.brake);

    // Type 2: detent (SDL2 GameController) — notch/brake from axis with deadzone
    input.controllerType = 2;
    input.rawNotch = 4;
    input.rawBrake = 2;
    mapped = mapControllerInput(input);
    if (mapped.notch != 4 || mapped.brake != 2) {
        throw std::runtime_error("Detent controller mapping failed");
    }
    printf("[PASS] Detent controller (type 2): notch=%d, brake=%d\n", mapped.notch, mapped.brake);

    // Type 4: analog — notch > 2 adds 1 (getEngineNoch type 4 adjustment)
    input.controllerType = 4;
    input.rawNotch = 3;
    input.rawBrake = 1;
    mapped = mapControllerInput(input);
    // Type 4: if notch > 2, adds 1 (so notch 3 → 4)
    if (mapped.notch != 4 || mapped.brake != 1) {
        throw std::runtime_error("Analog controller type-4 notch adjustment failed");
    }
    printf("[PASS] Analog controller (type 4): notch=%d (3+1=4), brake=%d\n", mapped.notch, mapped.brake);

    // Type 4: notch <= 2, no adjustment
    input.controllerType = 4;
    input.rawNotch = 2;
    input.rawBrake = 0;
    mapped = mapControllerInput(input);
    if (mapped.notch != 2 || mapped.brake != 0) {
        throw std::runtime_error("Analog controller type-4 low-notch adjustment failed");
    }
    printf("[PASS] Analog controller (type 4): notch=%d (no adjustment), brake=%d\n", mapped.notch, mapped.brake);

    // Recovered 2026-08-07: getEngineBrake type-3/type-4 adjustments.
    // Type 3: brake > 5 → +1 (and notch capped at 5)
    input.controllerType = 3;
    input.rawNotch = 4;
    input.rawBrake = 6;
    mapped = mapControllerInput(input);
    if (mapped.notch != 4 || mapped.brake != 7) {
        throw std::runtime_error("Detent-variant (type 3) brake adjustment failed");
    }
    printf("[PASS] Detent-variant controller (type 3): brake=%d (6+1=7), notch=%d\n", mapped.brake, mapped.notch);

    // Type 3: notch over max is capped at 5
    input.controllerType = 3;
    input.rawNotch = 6;
    input.rawBrake = 3;
    mapped = mapControllerInput(input);
    if (mapped.notch != 5) {
        throw std::runtime_error("Detent-variant (type 3) notch cap failed");
    }
    printf("[PASS] Detent-variant controller (type 3): notch=6 → 5 (cap)\n");

    // Type 4: brake > 2 → +1, then if result > 4 → +1 more (B4 → 6)
    input.controllerType = 4;
    input.rawNotch = 0;
    input.rawBrake = 4;
    mapped = mapControllerInput(input);
    if (mapped.brake != 6) {
        throw std::runtime_error("Analog controller type-4 double brake adjustment failed");
    }
    printf("[PASS] Analog controller (type 4): brake=%d (4+1+1=6)\n", mapped.brake);
}

// ── Test 2: Notch/brake clamping ──
// Notch: 0=N, 1-5=P1-P5. Brake: 0=release, 1-8=B1-B8, 9=EB.
static void test_notch_brake_clamping() {
    InputState input{};

    // Notch clamp: 0-5
    input.controllerType = 0;
    input.rawNotch = 10;  // over range
    input.rawBrake = 0;
    auto mapped = mapControllerInput(input);
    if (mapped.notch != 5) {
        throw std::runtime_error("Notch over-range clamp failed");
    }
    printf("[PASS] Notch clamp: raw=10 → mapped=5\n");

    // Notch negative clamp: 0
    input.rawNotch = -3;
    input.rawBrake = 0;
    mapped = mapControllerInput(input);
    if (mapped.notch != 0) {
        throw std::runtime_error("Notch negative clamp failed");
    }
    printf("[PASS] Notch clamp: raw=-3 → mapped=0\n");

    // Brake clamp: 0-9
    input.rawNotch = 0;
    input.rawBrake = 15;  // over range
    mapped = mapControllerInput(input);
    if (mapped.brake != 9) {
        throw std::runtime_error("Brake over-range clamp failed");
    }
    printf("[PASS] Brake clamp: raw=15 → mapped=9 (EB)\n");

    // Brake negative clamp: 0
    input.rawBrake = -2;
    mapped = mapControllerInput(input);
    if (mapped.brake != 0) {
        throw std::runtime_error("Brake negative clamp failed");
    }
    printf("[PASS] Brake clamp: raw=-2 → mapped=0\n");
}

// ── Test 3: Menu navigation input ──
// Menu navigation maps controller buttons to menu actions.
static void test_menu_navigation() {
    InputState input{};

    // Up/Down/Left/Right/Confirm/Cancel
    input.upPressed = true;
    auto nav = mapMenuNavigation(input);
    if (nav != MenuAction::Up) {
        throw std::runtime_error("Up navigation failed");
    }
    printf("[PASS] Menu navigation: Up → Up action\n");

    input.upPressed = false;
    input.downPressed = true;
    nav = mapMenuNavigation(input);
    if (nav != MenuAction::Down) {
        throw std::runtime_error("Down navigation failed");
    }
    printf("[PASS] Menu navigation: Down → Down action\n");

    input.downPressed = false;
    input.leftPressed = true;
    nav = mapMenuNavigation(input);
    if (nav != MenuAction::Left) {
        throw std::runtime_error("Left navigation failed");
    }
    printf("[PASS] Menu navigation: Left → Left action\n");

    input.leftPressed = false;
    input.rightPressed = true;
    nav = mapMenuNavigation(input);
    if (nav != MenuAction::Right) {
        throw std::runtime_error("Right navigation failed");
    }
    printf("[PASS] Menu navigation: Right → Right action\n");

    input.rightPressed = false;
    input.confirmPressed = true;
    nav = mapMenuNavigation(input);
    if (nav != MenuAction::Confirm) {
        throw std::runtime_error("Confirm navigation failed");
    }
    printf("[PASS] Menu navigation: Confirm → Confirm action\n");

    input.confirmPressed = false;
    input.cancelPressed = true;
    nav = mapMenuNavigation(input);
    if (nav != MenuAction::Cancel) {
        throw std::runtime_error("Cancel navigation failed");
    }
    printf("[PASS] Menu navigation: Cancel → Cancel action\n");

    // No input → None
    input.cancelPressed = false;
    nav = mapMenuNavigation(input);
    if (nav != MenuAction::None) {
        throw std::runtime_error("No-input navigation failed");
    }
    printf("[PASS] Menu navigation: No input → None action\n");
}

// ── Test 4: Keyboard fallback mapping ──
// Keyboard maps to the same InputState as controller.
static void test_keyboard_fallback() {
    // Up arrow → upPressed, Down arrow → downPressed, etc.
    InputState input = mapKeyboardInput(
        /*up=*/true, /*down=*/false, /*left=*/false, /*right=*/false,
        /*confirm=*/false, /*cancel=*/false, /*notchUp=*/false, /*notchDown=*/false,
        /*brake=*/false);
    if (!input.upPressed) {
        throw std::runtime_error("Keyboard up mapping failed");
    }
    printf("[PASS] Keyboard: Up arrow → upPressed\n");

    // Notch up/down via keyboard (1-5 keys)
    input = mapKeyboardInput(
        /*up=*/false, /*down=*/false, /*left=*/false, /*right=*/false,
        /*confirm=*/false, /*cancel=*/false, /*notchUp=*/true, /*notchDown=*/false,
        /*brake=*/false);
    if (input.rawNotch != 1 || input.rawBrake != 0) {
        throw std::runtime_error("Keyboard notch-up mapping failed");
    }
    printf("[PASS] Keyboard: notch-up → rawNotch=1\n");

    // Brake via keyboard (space or B key)
    input = mapKeyboardInput(
        /*up=*/false, /*down=*/false, /*left=*/false, /*right=*/false,
        /*confirm=*/false, /*cancel=*/false, /*notchUp=*/false, /*notchDown=*/false,
        /*brake=*/true);
    if (input.rawBrake != 1) {
        throw std::runtime_error("Keyboard brake mapping failed");
    }
    printf("[PASS] Keyboard: brake → rawBrake=1\n");
}

// ── Test 5: Audio mixer routing (without OpenAL) ──
// Verify the audio mixer source/buffer/stream state machine without requiring OpenAL.
static void test_audio_mixer_routing() {
    AudioMixerState mixer{};

    // Init: 24 voice slots
    mixer.init(24);
    if (mixer.voiceCount != 24) {
        throw std::runtime_error("Audio mixer init failed (voice count)");
    }
    if (mixer.activeVoices != 0) {
        throw std::runtime_error("Audio mixer init failed (active voices)");
    }
    printf("[PASS] Audio mixer init: 24 voice slots\n");

    // Play SE (sound effect)
    uint32_t seId = 0x3B;  // penalty SE
    int voiceSlot = mixer.playSe(seId, 1.0f);
    if (voiceSlot < 0 || voiceSlot >= 24) {
        throw std::runtime_error("playSe returned invalid voice slot");
    }
    if (mixer.activeVoices != 1) {
        throw std::runtime_error("playSe did not increment active voices");
    }
    if (mixer.voices[voiceSlot].seId != seId) {
        throw std::runtime_error("playSe did not set SE ID");
    }
    if (mixer.voices[voiceSlot].state != VoiceState::Playing) {
        throw std::runtime_error("playSe did not set Playing state");
    }
    printf("[PASS] playSe(0x3B): voice slot %d, state=Playing\n", voiceSlot);

    // Play BGM (background music)
    int bgmSlot = mixer.playBgm(0, 1.0f, true);
    if (bgmSlot < 0 || bgmSlot >= 24) {
        throw std::runtime_error("playBgm returned invalid voice slot");
    }
    if (mixer.activeVoices != 2) {
        throw std::runtime_error("playBgm did not increment active voices");
    }
    if (!mixer.voices[bgmSlot].looping) {
        throw std::runtime_error("playBgm did not set looping");
    }
    printf("[PASS] playBgm(0): voice slot %d, looping=true\n", bgmSlot);

    // Stop SE
    mixer.stopVoice(voiceSlot);
    if (mixer.voices[voiceSlot].state != VoiceState::Stopped) {
        throw std::runtime_error("stopVoice did not set Stopped state");
    }
    if (mixer.activeVoices != 1) {
        throw std::runtime_error("stopVoice did not decrement active voices");
    }
    printf("[PASS] stopVoice(%d): state=Stopped\n", voiceSlot);

    // Stop BGM
    mixer.stopVoice(bgmSlot);
    if (mixer.activeVoices != 0) {
        throw std::runtime_error("stopVoice BGM did not decrement active voices");
    }
    printf("[PASS] stopVoice(%d): state=Stopped, activeVoices=0\n", bgmSlot);

    // BGM-stop takeover for announcements
    mixer.playBgm(0, 1.0f, true);
    mixer.playStationAnnounce(1);  // announcement should take over BGM voice
    if (mixer.voices[bgmSlot].state == VoiceState::Playing && mixer.bgmSuppressed) {
        printf("[PASS] BGM-stop takeover: announcement suppresses BGM\n");
    } else {
        throw std::runtime_error("BGM-stop takeover failed");
    }
    mixer.stopAll();
    if (mixer.activeVoices != 0) {
        throw std::runtime_error("stopAll did not stop all voices");
    }
    printf("[PASS] stopAll: all voices stopped\n");

    // Voice pool exhaustion
    int slots[25];
    for (int i = 0; i < 25; ++i) {
        slots[i] = mixer.playSe(0x3B, 1.0f);
    }
    if (slots[24] != -1) {
        throw std::runtime_error("Voice pool exhaustion failed (24 slots, 25th should be -1)");
    }
    if (slots[23] < 0) {
        throw std::runtime_error("24th voice slot should be valid");
    }
    printf("[PASS] Voice pool: 24 slots filled, 25th rejected (-1)\n");
    mixer.stopAll();
}

// ── Test 6: ALSN header parsing ──
// Verify ALSN sound file header parsing without requiring OpenAL.
static void test_alsn_header_parsing() {
    // Construct a minimal ALSN header
    AlsnRuntimeHeader header{};
    header.channelCount = 1;       // mono
    header.bitsPerSample = 16;      // 16-bit
    header.sampleRate = 22050;      // 22050 Hz
    header.loopStartByte = 0;       // no loop
    header.loopEndByte = 0;
    header.rawDataOffset = 32;      // data starts after header
    header.decodedPcmByteCount = 44100;  // 1 second of 16-bit mono

    uint16_t format = computeOpenAlFormat(header.channelCount, header.bitsPerSample);
    if (format != AL_FORMAT_MONO16) {  // AL_FORMAT_MONO16 = 0x1101
        throw std::runtime_error("ALSN format computation failed");
    }
    printf("[PASS] ALSN header: mono 16-bit → OpenAL format 0x1101 (MONO16)\n");

    // Stereo 8-bit
    header.channelCount = 2;
    header.bitsPerSample = 8;
    format = computeOpenAlFormat(header.channelCount, header.bitsPerSample);
    if (format != AL_FORMAT_STEREO8) {  // AL_FORMAT_STEREO8 = 0x1102
        throw std::runtime_error("ALSN stereo 8-bit format failed");
    }
    printf("[PASS] ALSN header: stereo 8-bit → OpenAL format 0x1102\n");
}

// ── Test 7: Frame timing ──
// Verify 60 Hz frame timing accumulator.
static void test_frame_timing() {
    FrameTimer timer;
    timer.setTargetFps(60);

    // Simulate 16ms frame
    int delta1 = timer.frame(16);
    if (delta1 <= 0) {
        throw std::runtime_error("Frame timer returned zero frames");
    }
    printf("[PASS] Frame timer: 16ms → %d simulation frame(s)\n", delta1);

    // Simulate 60 frames at 16ms each (1 second)
    timer.reset();
    int frameCount = 0;
    for (int i = 0; i < 60; ++i) {
        frameCount += timer.frame(16);
    }
    if (frameCount != 60) {
        throw std::runtime_error("Frame timer: expected 60 frames, got");
    }
    printf("[PASS] Frame timer: 60 frames at 16ms → %d simulation frames\n", frameCount);
}

// ── Test 8: Display config ──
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

// ── Test 9: Flag parsing ──
static void test_flag_parsing() {
    CommandLineArgs args;

    // Default values
    args.parse(0, nullptr);
    if (args.dataPath != "Data" || args.savePath != "save") {
        throw std::runtime_error("Default flag parsing failed");
    }
    if (args.width != 1280 || args.height != 720) {
        throw std::runtime_error("Default resolution failed");
    }
    if (args.undead || args.debugData || args.debugJoin || args.gameLoop || args.menuLoop
        || args.autostart || args.unlockAll || args.autostartLine != 0 || args.autostartDiagram != 1) {
        throw std::runtime_error("Default flags should be false");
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

    // -autostart flag (skip menu, non-tutorial run)
    CommandLineArgs a2;
    const char* argv5[] = {"dgf", "-autostart"};
    a2.parse(2, const_cast<char**>(argv5));
    if (!a2.autostart || a2.autostartLine != 0 || a2.autostartDiagram != 1) {
        throw std::runtime_error("-autostart flag failed (default line/row)");
    }
    printf("[PASS] -autostart flag: line 0 row 1 (default Yamanote A01)\n");

    const char* argv6[] = {"dgf", "-autostart=1:3", "/custom/data"};
    a2.parse(3, const_cast<char**>(argv6));
    if (!a2.autostart || a2.autostartLine != 1 || a2.autostartDiagram != 3
        || a2.dataPath != "/custom/data") {
        throw std::runtime_error("-autostart=LINE:ROW parsing failed");
    }
    printf("[PASS] -autostart=1:3 flag: line 1 row 3, data path intact\n");

    CommandLineArgs a3;
    const char* argv7[] = {"dgf", "-autostart=2"};
    a3.parse(2, const_cast<char**>(argv7));
    if (!a3.autostart || a3.autostartLine != 2 || a3.autostartDiagram != 1) {
        throw std::runtime_error("-autostart=LINE parsing failed");
    }
    printf("[PASS] -autostart=2 flag: line 2, row keeps default 1\n");
}

int main() {
    printf("=== Platform Tests ===\n\n");

    test_controller_type_detection();
    printf("\n");

    test_notch_brake_clamping();
    printf("\n");

    test_menu_navigation();
    printf("\n");

    test_keyboard_fallback();
    printf("\n");

    test_audio_mixer_routing();
    printf("\n");

    test_alsn_header_parsing();
    printf("\n");

    test_frame_timing();
    printf("\n");

    test_display_config();
    printf("\n");

    test_flag_parsing();
    printf("\n");

    printf("=== All platform tests passed ===\n");
    return 0;
}
