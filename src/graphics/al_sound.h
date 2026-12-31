// src/graphics/al_sound.h — ALSoundImp / ALSoundPlayerImp / ALVoice (the AL
// framework sound object), the 64-bit re-implementation of the original's
// sound playback object.
//
// Source of truth: Ghidra program `dgf` — `DALPlaySound` @ 0x20ab60
// (the consumer that drives every method here) and the facts it confirms:
//   * `ALSoundImp::CreateTry(name, 0xffffffff)` loads a .asn sound file and
//     returns the sound object (nullptr on failure);
//   * the sound's player is reached via `ALSoundImp::GetPlayer(sound)`
//     (the original's `*(sound+12)` imp);
//   * `ALSoundPlayerImp::Play(player, sound, gain, 0.0)` starts the sound and
//     returns a voice token;
//   * `ALVoice::SetPan(pan)` steers the (current) voice;
//   * a final `imp->vtable[2](imp)` triggers the sound.
//
// 64-bit re-implementation: the player + voice are members of the sound
// object (the original's imp indirection is re-abstracted). `CreateTry` is
// the platform seam (the .asn loader) — the host binds the real loader; the
// test binds a recording fixture.
#pragma once

#include <cstdint>
#include <cstring>

namespace dgf {
namespace gfx {
namespace al {

struct ALSoundImp;

// The voice (the original's ALVoice): the steering pan.
struct ALVoice {
    float pan = 0.0f;
    void setPan(float p) { pan = p; }
};

// The player (the original's ALSoundPlayerImp). Play starts the sound and
// returns a voice token; setPan steers it; setLooping records the loop setup
// (the original's loop vtable calls, modelled as a flag — engine-internal).
struct ALSoundPlayerImp {
    uint32_t play(const ALSoundImp* sound, float gain, float arg3) {
        lastGain = gain;
        lastArg3 = arg3;
        lastSound = sound;
        return ++plays;
    }
    void setPan(float p) { voice.setPan(p); }
    void setLooping(bool l) { looping = l; }

    ALVoice voice;
    float lastGain = 0.0f;
    float lastArg3 = 0.0f;
    const ALSoundImp* lastSound = nullptr;
    uint32_t plays = 0;
    bool looping = false;
};

// The sound object (the original's ALSoundImp). Holds the loaded .asn name +
// its embedded player/voice. `start()` is the original's final imp trigger.
struct ALSoundImp {
    char name[260] = {0};
    ALSoundPlayerImp player;
    bool started = false;

    ALSoundPlayerImp* getPlayer() { return &player; }
    void start() { started = true; }
};

// The original's `ALSoundImp::CreateTry(name, flags)`: load the .asn sound
// file and return the sound object (the name copied in), or nullptr on
// failure. THE platform seam — the host binds the real loader; the test binds
// a recording fixture (which copies `name` into the returned object).
inline ALSoundImp* (*s_soundCreateTry)(const char* name, uint32_t flags) = nullptr;

// Test/host seam: drop every created sound (between test cases). The host's
// real loader owns the objects; this is the port's reset for isolation.
inline void (*s_soundReset)() = nullptr;

}  // namespace al
}  // namespace gfx
}  // namespace dgf
