// sdl2_platform.h — SDL2 window, GL context, and input mapping.
// Spec: PORTING_SPEC.md §3 (ALInit), §4.1 (InitOpenGLES), §4.2 (render model),
//       BLOCK_A_PLATFORM.md (input: EVIOCGKEY, controller types 0/2/3/4).
// The input mapping logic is testable without SDL2; SDL2 calls are behind #ifdef.
//
// The original uses EGL/GLES2 on ARM Mali. On desktop we use SDL2 + OpenGL 3.3 core
// (a GLES2 superset) for cross-platform window/input/GL. evdev EVIOCGKEY is replaced
// by SDL2 GameController + keyboard. The Aqualead fiber scheduler is replaced by a
// single-threaded SDL2 main loop at 60 Hz.

#pragma once
#include "platform.h"
#include "../gamelogic/core_types.h"
#include <cstdint>
#include <cstring>
#include <string>

namespace dgf {

// InputState is now defined in platform.h (with button state and raw axis fields).
// MappedInput and MenuAction are defined here.

// ── Mapped controller input ──
struct MappedInput {
    int notch = 0;  // 0=N, 1-5=P1-P5
    int brake = 0;  // 0=release, 1-8=B1-B8, 9=EB
};

// ── Menu action (from button presses) ──
enum class MenuAction {
    None,
    Up,
    Down,
    Left,
    Right,
    Confirm,
    Cancel,
};

// ── Display configuration (PORTING_SPEC §4.1) ──
// EGL config: RGBA8888, depth24, no stencil, no MSAA, GLES2 renderable.
// On desktop: SDL_GL_SetAttribute with GL 3.3 core profile.
// DisplayConfig is now defined in platform.h (with GL config attributes and set720p/set480).

// ── Frame timer (60 Hz accumulator) ──
// The original uses ALFiber::InitStack(120000) cooperative scheduling at 60 Hz.
// On desktop we use SDL_GetTicks() with a fixed-timestep accumulator.
struct FrameTimer {
    int targetFps = 60;
    int64_t lastTick = 0;       // ms since SDL_Init
    int64_t accumulator = 0;    // ms accumulated
    static constexpr int64_t TARGET_FRAME_MS = 16;  // 1000/60 ≈ 16.67, rounded to 16

    void setTargetFps(int fps) {
        targetFps = fps;
    }

    void reset() {
        accumulator = 0;
        accumulatorNs = 0;
        lastTick = 0;
    }

    // Real-time stepping on a sub-millisecond clock. The original runs exactly 60 game frames per second (GameTask 0x1e718c ends every
    // frame with ttDelayTask(1)); the 16 ms step above is 62.5 Hz (4 % too fast) and, with the 1 ms SDL_GetTicks clock, steps unevenly
    // against a 60 Hz display (a 0- or 2-step iteration every ~24 frames). The main loop uses this when the sim follows the wall clock
    // (no DGF_FIXED_DT_MS); the fixed-step lanes keep frame().
    // A step is taken once the accumulator is within SNAP_NS of a full step (the accumulator may then be slightly negative). On a loop that
    // runs at the display's 60 Hz the residual then stays around 0 and every iteration takes exactly one step; without the snap the residual
    // sits ON the step boundary of such a loop and the 0.1 ms jitter of the swap flips it between 0 and 2 steps. The long-run rate is exactly
    // 60 steps per second either way.
    static constexpr int64_t TARGET_FRAME_NS = 16666667;   // 1e9 / 60
    // (TARGET_FRAME_NS = 1e9/60 is the original's frame rate, GameTask's one game frame per ttDelayTask(1). SNAP_NS is a host pacing constant
    // with no counterpart in the binary: the original is paced by its display, this port by a clock.)
    static constexpr int64_t SNAP_NS = 1500000;            // 1.5 ms
    int64_t accumulatorNs = 0;
    int frameNs(int64_t deltaNs) {
        accumulatorNs += deltaNs;
        int frames = 0;
        while (accumulatorNs >= TARGET_FRAME_NS - SNAP_NS) {
            accumulatorNs -= TARGET_FRAME_NS;
            frames++;
        }
        return frames;
    }

    // Returns true if a simulation frame should run this tick
    bool shouldRunFrame() {
        return accumulator >= TARGET_FRAME_MS;
    }

    // Advance the timer by deltaMs milliseconds. Returns the number of simulation
    // frames that should run. Consumes TARGET_FRAME_MS from the accumulator per frame.
    int frame(int deltaMs) {
        accumulator += deltaMs;
        int frames = 0;
        while (accumulator >= TARGET_FRAME_MS) {
            accumulator -= TARGET_FRAME_MS;
            frames++;
        }
        return frames;
    }
};

// ── Controller input mapping (PORTING_SPEC §3, BLOCK_A_PLATFORM.md) ──
// Controller types: 0=digital (keyboard), 2=detent (SDL2 GameController),
// 3=detent variant, 4=analog (raw axis).
// Type 4: getEngineNoch adds 1 to notch > 2 (PORTING_SPEC §3 input dispatch).
inline MappedInput mapControllerInput(const InputState& input) {
    MappedInput mapped;

    // Notch: 0=N, 1-5=P1-P5. Clamp to [0, 5].
    mapped.notch = input.rawNotch;
    if (mapped.notch < 0) mapped.notch = 0;
    if (mapped.notch > 5) mapped.notch = 5;

    // Brake: 0=release, 1-8=B1-B8, 9=EB. Clamp to [0, 9].
    mapped.brake = input.rawBrake;
    if (mapped.brake < 0) mapped.brake = 0;
    if (mapped.brake > 9) mapped.brake = 9;

    // getEngineNoch/getEngineBrake controller-type adjustments, recovered
    // 2026-08-07 from decompiles (only when checkCondPlayer1P() == 0 — i.e.
    // P1 active and not in a cond that blocks it; approximated as always).
    // Type 3 (detent variant): notch capped at 5; brake > 5 gets +1.
    // Type 4 (analog): notch > 2 gets +1; brake > 2 gets +1, and if that
    // result exceeds 4 it gets +1 more (B4→B6 style mapping: 3→4, 4→6, 5→7...).
    if (input.controllerType == 3) {
        if (mapped.notch > 5) mapped.notch = 5;
        if (mapped.brake > 5) mapped.brake++;
    } else if (input.controllerType == 4) {
        if (mapped.notch > 2) mapped.notch++;
        if (mapped.brake > 2) mapped.brake++;
        if (mapped.brake > 4) mapped.brake++;
    }
    // Clamp again after adjustments (adjustments only ever push up; keep the
    // notch within controller range and brake within [0,9]).
    if (mapped.notch > 5) mapped.notch = 5;
    if (mapped.brake > 9) mapped.brake = 9;

    return mapped;
}

// ── Menu navigation mapping ──
// Maps button presses to menu actions. Priority: Up > Down > Left > Right > Confirm > Cancel.
inline MenuAction mapMenuNavigation(const InputState& input) {
    if (input.upPressed)    return MenuAction::Up;
    if (input.downPressed)  return MenuAction::Down;
    if (input.leftPressed)  return MenuAction::Left;
    if (input.rightPressed) return MenuAction::Right;
    if (input.confirmPressed) return MenuAction::Confirm;
    if (input.cancelPressed)  return MenuAction::Cancel;
    return MenuAction::None;
}

// ── Keyboard fallback mapping ──
// Maps keyboard inputs to the same InputState as a controller.
inline InputState mapKeyboardInput(bool up, bool down, bool left, bool right,
                                   bool confirm, bool cancel,
                                   bool notchUp, bool notchDown, bool brake) {
    InputState input{};
    input.controllerType = 0;  // digital (keyboard)
    input.upPressed = up;
    input.downPressed = down;
    input.leftPressed = left;
    input.rightPressed = right;
    input.confirmPressed = confirm;
    input.cancelPressed = cancel;
    // Notch up/down via keyboard (1-5 keys): notchUp increments, notchDown decrements
    if (notchUp)   input.rawNotch = 1;
    if (notchDown)  input.rawNotch = 0;
    if (brake)      input.rawBrake = 1;
    return input;
}

// ── Command-line argument parsing (PORTING_SPEC §3.1, ALInit flags) ──
struct CommandLineArgs {
    std::string dataPath = "Data";     // default ./Data
    std::string savePath = "save";     // default /var/lib/save
    int width = 1280;                  // default 1280×720
    int height = 720;
    bool undead = false;               // -undead: invincible/no-fail debug
    bool debugData = false;            // -debugdata: debug data set
    bool debugJoin = false;            // -debugjoin: debug join
    bool gameLoop = false;             // -gameloop: auto-loop gameplay (attract)
    bool menuLoop = false;             // -menuloop: auto-loop menu
    bool menuBoot = false;             // -menuboot: the byte-exact MenuTask
                                       //   stack smoke (menu_boot.h S1)
    bool autostart = false;            // -autostart: skip the menu and start
                                       //   a non-tutorial run immediately
    bool unlockAll = false;            // -unlockall: diagnostic-only, every diagram
                                       //   selectable in the menu (the card is not
                                       //   written)
    int autostartLine = 0;             //   0 Yamanote, 1 Chuo, 2 Osaka,
                                       //   3 Tokaido, 4 Conductor
    int autostartDiagram = 1;          //   zero-based row within the line
                                       //   (row 0 = tutorial; lifted to 1)

    void parse(int argc, char** argv) {
        for (int i = 1; i < argc; ++i) {
            std::string arg = argv[i];
            if (arg == "-480") {
                width = 854;
                height = 480;
            } else if (arg == "-undead") {
                undead = true;
            } else if (arg == "-unlockall") {
                unlockAll = true;
            } else if (arg == "-debugdata") {
                debugData = true;
            } else if (arg == "-debugjoin") {
                debugJoin = true;
            } else if (arg == "-gameloop") {
                gameLoop = true;
            } else if (arg == "-menuboot") {
                menuBoot = true;
            } else if (arg == "-menuloop") {
                menuLoop = true;
            } else if (arg == "-autostart" ||
                       arg.rfind("-autostart=", 0) == 0) {
                // -autostart[=LINE:DIAGRAM] — start a non-tutorial run
                // immediately, skipping the menu. LINE 0..4 (Yamanote..
                // Conductor), DIAGRAM the zero-based row within that line.
                // Row 0 is the tutorial/lecture route, so it is lifted to 1.
                autostart = true;
                if (arg.size() > 11) {  // past the "=-" of "-autostart="
                    const std::string spec = arg.substr(11);
                    const size_t colon = spec.find(':');
                    if (colon != std::string::npos) {
                        autostartLine = std::atoi(spec.substr(0, colon).c_str());
                        autostartDiagram = std::atoi(spec.substr(colon + 1).c_str());
                    } else if (!spec.empty()) {
                        autostartLine = std::atoi(spec.c_str());
                    }
                }
            } else if (arg[0] != '-') {
                // First non-dash argument overrides data path (ALInit behavior)
                dataPath = arg;
            }
        }
    }
};

// ── SDL2 window + GL context (behind #ifdef DGF_HAS_SDL2) ──
// When SDL2 is available, this creates a window with a GL 3.3 core context.
// When SDL2 is not available, the game runs headless (no window, no GL).
#ifdef DGF_HAS_SDL2
struct SDL2Window {
    void* window = nullptr;      // SDL_Window*
    void* glContext = nullptr;   // SDL_GLContext
    DisplayConfig config;
    bool initialized = false;

    bool init(const DisplayConfig& cfg) {
        config = cfg;
        // SDL_Init, SDL_CreateWindow, SDL_GL_CreateContext...
        // Implemented in sdl2_platform_impl.cpp when SDL2 is available.
        initialized = true;
        return true;
    }
    void shutdown() {
        // SDL_GL_DeleteContext, SDL_DestroyWindow, SDL_Quit...
        initialized = false;
    }
    void swapBuffers() {
        // SDL_GL_SwapWindow
    }
};
#else
// Stub when SDL2 is not available (headless mode)
struct SDL2Window {
    DisplayConfig config;
    bool initialized = false;
    bool init(const DisplayConfig& cfg) { config = cfg; initialized = true; return true; }
    void shutdown() { initialized = false; }
    void swapBuffers() {}
};
#endif

}  // namespace dgf
