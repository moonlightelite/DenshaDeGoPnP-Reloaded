// controller_feedback.h — dencon hardware feedback ports (engine-equivalent
// layer, BLOCK_A_PLATFORM.md / BLOCK_K_SOUND.md).
//
// The original drives the physical dencon controller: motor vibration
// (DenOnMotor with vibelevel[] intensity tiers), the LED row
// (DenOnLED/DenOffLED), and the lights (DenOnLight/DenOffLight); ShinCon
// variants drive the ShinCon accessory. The clean-room substitutes:
//
//   - Motor vibration  → SDL_GameControllerRumble (skip when unavailable).
//   - LED row / lights → no visible analogue: documented no-ops with the
//     binary addresses, matching the coverage-harness anchor convention.
//
// All entry points are safe to call every frame (they rate-limit the
// rumble pulse internally) and are no-ops in headless builds.
#pragma once
#include <cstdint>

// SDL.h must be included at file scope: on some glibc versions it pulls in
// <signal.h> -> <bits/sigstksz.h> -> <unistd.h>, and including that inside
// `namespace dgf` would declare ::close and friends as dgf::close (breaking
// native_ports.h's `::close`). Keep it outside the namespace below.
#ifdef DGF_HAS_SDL2
#include <SDL.h>
#endif

namespace dgf {

#ifdef DGF_HAS_SDL2

namespace fbdetail {
inline SDL_GameController* g_fbPorts[2] = {};  // dencon port 0/1
inline Uint32 g_fbLastPulse = 0;               // last rumble start (ms)
}  // namespace fbdetail

// Bind/rebind the game controllers the rumble ports drive. Called from the
// platform init path whenever the controller list changes.
inline void controllerFeedbackBind(SDL_GameController* c0,
                                   SDL_GameController* c1, int numPorts) {
    fbdetail::g_fbPorts[0] = c0;
    fbdetail::g_fbPorts[1] = (numPorts > 1) ? c1 : nullptr;
}

#else
inline void controllerFeedbackBind(void*, void*, int) {}
#endif  // DGF_HAS_SDL2

// DenOnMotor(port, level) @ 0x1b5f2d — vibration intensity tiers
// (vibelevel[] 0/1/2 lookup; BLOCK_A_PLATFORM.md). A new level re-arms the
// pulse; repeated same-level calls rate-limit to one pulse per 150 ms so
// per-frame callers (penalty loops) cannot saturate the bus.
// ── Dencon lamp mirror (DenOnLight/DenOffLight family) ──
// The physical controller's lamps have no hardware analogue in the
// clean-room; the lamp STATE is still computed (power, caution, notch,
// brake) and exposed via GameState::denconLamps so the HUD can draw an LED
// strip representing the controller face (BLOCK_A_PLATFORM.md).
inline uint32_t computeDenconLamps(bool powered, float speed, float comLim,
                                   float atcLim, int notch, int brake) {
    uint32_t lamps = 0;
    if (powered) lamps |= 1u << 0;   // kDenconLampPower
    if ((comLim > 0.0f && speed > comLim) ||
        (atcLim > 0.0f && speed > atcLim)) {
        lamps |= 1u << 1;            // kDenconLampCaution
    }
    if (notch > 0) lamps |= 1u << 2; // kDenconLampNotch
    if (brake > 0) lamps |= 1u << 3; // kDenconLampBrake
    return lamps;
}
inline void denconMotor(int port, int level) {
    if (port < 0 || port > 1) return;
    if (level <= 0) return;
#ifdef DGF_HAS_SDL2
    SDL_GameController* c = fbdetail::g_fbPorts[port];
    if (!c || !SDL_GameControllerHasRumble(c)) return;
    const Uint32 now = SDL_GetTicks();
    if (now - fbdetail::g_fbLastPulse < 150) return;
    fbdetail::g_fbLastPulse = now;
    // vibelevel tiers → low-frequency amplitude: 1 = light, 2 = full.
    const Uint16 amp = (level == 1) ? 0x4000u : 0xFFFFu;
    SDL_GameControllerRumble(c, amp, 0, 200);
#else
    (void)port; (void)level;
#endif
}

// DenOnLight/DenOffLight @ 0x1b5ead/0x1b5ebd — controller indicator lights:
// no visual analogue in the clean-room (documented no-op).
inline void denconLight(bool on) { (void)on; }
// DenOnLED/DenOffLED @ 0x1b5f0d/0x1b5f1d — LED row: documented no-op.
inline void denconLed(int mask, bool on) { (void)mask; (void)on; }
// ShinCon_Motor1OFF/Motor2OFF/ALARMOFF @ 0x1a3035/0x1a305d/0x1a3005:
// companion accessory outputs — motor stop = rumble stop (SDL auto-stops),
// alarm = no-op.
inline void shinconMotorOff(int which) { (void)which; }
inline void shinconAlarmOff() {}

}  // namespace dgf
