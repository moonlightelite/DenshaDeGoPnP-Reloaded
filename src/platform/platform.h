// platform.h — Platform abstraction layer (clean-room reimplementation of Block A).
// Spec: PORTING_SPEC.md §3-§7, BLOCK_A_PLATFORM.md, spec/abi/imports_exports.md.
// This is NEW code written against the spec, not decompiled C.
//
// The platform contract is fully specified:
// - EGL/GLES2: standard, RGBA8888/depth24/no-stencil/no-MSAA, no load-bearing extensions
// - Input: evdev EVIOCGKEY, controller types 0/2/3/4 (dencon/shincon/rjcon)
// - Audio: OpenAL-soft + ALSA
// - Video: ffmpeg replacing CedarX XPlayer (12-symbol contract)
// - Save: SaveReg.xml Base64 payload
// - Threading: DrawThreadFunc owns GL context; game logic on cooperative fibers

#pragma once
#include "../gamelogic/core_types.h"
#include <cstdint>
#include <string>
#include <functional>
#include <memory>

namespace dgf {

// ── Display configuration (PORTING_SPEC §4.1) ──
// ALInit sets 1280×720 (default), -480 flag sets 854×480.
struct DisplayConfig {
    int width = 1280;   // _SystemScreenWidth
    int height = 720;   // _SystemScreenHeight
    bool use480 = false; // -480 flag

    // GL/EGL config attributes (PORTING_SPEC §4.1)
    int redBits = 8;        // EGL_RED_SIZE
    int greenBits = 8;      // EGL_GREEN_SIZE
    int blueBits = 8;       // EGL_BLUE_SIZE
    int alphaBits = 8;      // EGL_ALPHA_SIZE
    int depthBits = 24;     // EGL_DEPTH_SIZE
    int stencilBits = 0;    // EGL_STENCIL_SIZE
    int samples = 0;        // EGL_SAMPLES
    int sampleBuffers = 0;  // EGL_SAMPLE_BUFFERS
    int renderableType = 1; // EGL_OPENGL_ES2_BIT (GLES2)
    int surfaceType = 6;    // EGL_WINDOW_BIT | EGL_PIXMAP_BIT

    void set720p() { width = 1280; height = 720; use480 = false; }
    void set480() { width = 854; height = 480; use480 = true; }  // -480 flag
};

// ── EGL/GLES2 initialization (PORTING_SPEC §4.1) ──
// Standard EGL with zero extension dependencies.
// CONFIG_ATTRIBS: RGBA8888, depth24, no stencil, no MSAA, GLES2 renderable.
struct EglConfig {
    int redSize = 8;
    int greenSize = 8;
    int blueSize = 8;
    int alphaSize = 8;
    int bufferSize = 32;
    int depthSize = 24;
    int stencilSize = 0;
    int samples = 0;
    int sampleBuffers = 0;
    int renderableType = 1;  // EGL_OPENGL_ES2_BIT
    int surfaceType = 6;     // EGL_WINDOW_BIT | EGL_PIXMAP_BIT
};

// ── Input contract (PORTING_SPEC §7, CONTROLLER_INPUT.md) ──
// Controller types: 0=digital pad, 2/3=detent controller, 4=analog 8-level.
// EVIOCGKEY reads button state; ALPad translates to menu/game keys.
struct InputState {
    int notch = 0;       // _Noch (0=N, 1-5=P1-P5)
    int brake = 0;       // _Brake (0=release, 1-8=B1-B8, 9=EB)
    int controllerType = 0; // 0=digital, 2/3=detent, 4=analog
    uint32_t playKeys = 0;   // getPlayKey() held keys
    uint32_t playKeysJust = 0; // getPlayKey_just() just-pressed keys
    uint32_t menuKeys = 0;   // getMenuKey() menu keys

    // Button state for menu navigation (SDL2/keyboard)
    bool upPressed = false;
    bool downPressed = false;
    bool leftPressed = false;
    bool rightPressed = false;
    bool confirmPressed = false;
    bool cancelPressed = false;

    // Raw controller axis values (before type adjustment)
    int rawNotch = 0;  // raw notch value (before getEngineNoch type adjustment)
    int rawBrake = 0;  // raw brake value (before clamping)
};

// H2set key mask table (CONTROLLER_INPUT.md, __setpadcontrol):
// Index 0: 0x1000 (bit 12) = notch up (A key)
// Index 1: 0x04 (bit 2) = notch down (Z key)
// Index 2: 0x80 (bit 7) = notch zero (just-pressed)
// Index 3: 0x40 (bit 6) = brake up
// Index 4: 0x10 (bit 4) = brake down
// Index 5: 0x80 (bit 7) = brake max (just-pressed)
// Index 6: 0x08 (bit 3) = brake set (just-pressed)
static constexpr uint32_t kKeyNotchUp    = 0x1000;
static constexpr uint32_t kKeyNotchDown  = 0x04;
static constexpr uint32_t kKeyNotchZero  = 0x80;
static constexpr uint32_t kKeyBrakeUp    = 0x40;
static constexpr uint32_t kKeyBrakeDown  = 0x10;
static constexpr uint32_t kKeyBrakeMax   = 0x80;
static constexpr uint32_t kKeyBrakeSet   = 0x08;
static constexpr uint32_t kKeyPause      = 0x100000; // menu key bit 20
static constexpr uint32_t kKeyDoorOpen   = 0x820;    // menu key for door open

// ── Controller limits (DGF_ControllerLimits, spec/structs/dgf_state_structs.h) ──
struct ControllerLimits {
    int nochMax;      // max notch position (5 for P1-P5)
    int brakeMax;     // max brake position (8 for B1-B8, 9 for EB)
    int Dnoch;        // notch delta
    int Dbrake;       // brake delta
    int DbrakeMax;    // brake delta max
    int hardBrakeFlg; // hard brake flag
};

// ── Fiber scheduler (BLOCK_A A6, PORTING_SPEC §4.4) ──
// The original uses ALFiber with a 120KB stack, cooperative yield.
// The clean-room uses a simple fixed-order function list or std::thread.
// ttDelayTask(1) yields one frame (60Hz).
using FrameCallback = std::function<void()>;

class FiberScheduler {
public:
    void setMainCallback(FrameCallback cb) { mainCallback_ = std::move(cb); }
    void setDrawCallback(FrameCallback cb) { drawCallback_ = std::move(cb); }

    // Run one frame: call main callback, then draw callback, then yield.
    void runFrame() {
        if (mainCallback_) mainCallback_();
        if (drawCallback_) drawCallback_();
        frameCount_++;
    }

    int frameCount() const { return frameCount_; }

private:
    FrameCallback mainCallback_;
    FrameCallback drawCallback_;
    int frameCount_ = 0;
};

// ── FBO render targets (PORTING_SPEC §4.2) ──
// ALScreenImpGLES builds FBO + RGBA texture targets.
// The clean-room uses standard GL framebuffer objects.
struct FboConfig {
    int width;
    int height;
    int colorFormat;  // GL_RGBA8
    int depthFormat;  // GL_DEPTH_COMPONENT24
};

// ── Draw-packet interpreter opcode table (PORTING_SPEC §4.2, BLOCK_J J3/J17) ──
// ALDrawPacketGLES::ExecPacketMain dispatches opcodes 0x00-0x41, each mapping
// 1:1 to a GLES2 call. The AUTHORITATIVE full table (recovered in J17 — every
// value verified against the binary and live gdb traces) lives in
// src/render/draw_packet.h (DrawPacketOpcode). The old partial J3-era enum
// that used to live here had WRONG values (e.g. 0x02=BindTexture, while the
// real table says 0x04=BindTexture) and was removed; do not reintroduce it —
// include render/draw_packet.h instead. The render target pipelines below
// (FBO, packet replay) are implemented there and in render/render_thread.h.

// ── Video backend (PORTING_SPEC §6) ──
// 12 XPlayer symbols: XPlayerCreate, XPlayerSetDataSourceUrl, XPlayerSetNotifyCallback,
// XPlayerInitCheck, XPlayerSetVideoSurfaceTexture, XPlayerSetAudioSink, XPlayerSetSubCtrl,
// XPlayerSetDeinterlace, XPlayerPrepareAsync, XPlayerStart, XPlayerReset, XPlayerDestroy.
// Completion: cb(cookie, 2, 0, NULL) fires shortly after XPlayerStart.
// The clean-room VideoPlayer (sound.h) tracks playback state: idle → preparing →
// playing → complete, and fires the completion callback (msg=2) via update().
// The clean-room OpenALMixer (sdl2_audio.h) wraps OpenAL when DGF_HAS_OPENAL is
// defined: alcOpenDevice, alcCreateContext, alGenSources, alSourceStopv,
// alDeleteSources, alcDestroyContext, alcCloseDevice.

// ── Save path (PORTING_SPEC §3.1, GAME_ENGINE_RE save section) ──
// SaveReg.xml: one <Value> with Base64-encoded payload (exactly 0x245c chars).
// Decoded payload: 0x1b44 (6980) bytes = optiondata(0x4c) + continueGs(0x36c) + playerdata(0x178c).
// No checksum, no compression, no encryption.
// Path: /var/lib/save/SaveReg.xml (original), or configurable for clean-room.

}  // namespace dgf
