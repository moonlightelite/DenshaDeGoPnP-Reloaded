// sdl2_audio.h — OpenAL-soft audio mixer and ALSN loading.
// Spec: BLOCK_K_SOUND.md K1-K5, PORTING_SPEC §5 (OpenAL + ALSA).
// The audio routing logic (source/buffer/stream state machine) is testable
// without OpenAL; OpenAL calls are behind #ifdef DGF_HAS_OPENAL.
//
// Source/buffer/stream lifecycle (BLOCK_K K2a):
// - ALSoundImpOAL::Setup (0x395a40): non-streaming → one ALuint buffer at this+0x74 +
//   one alBufferData upload. Streaming → stream buffer of 2*StreamBufferSize.
// - ALVoiceImpOAL::Setup (0x395634): one OpenAL source per voice at this+0x44.
//   Static sounds bind with AL_BUFFER (0x1009), set AL_LOOPING (0x1007).
//   Streaming sounds queue two buffers, force looping off, attach LoopUpdateFunc.
// - ALVoiceImpOAL::Play (0x39547c): alSourcePlay, SetVolume (AL_GAIN 0x100a),
//   SetPitch (AL_PITCH 0x1003). DALPlaySound supplies summed stereo volume,
//   then applies normalized L/R difference as pan.
// - LoopUpdateFunc (0x395d64): polls AL_BUFFERS_PROCESSED (0x1016), unqueues
//   completed buffers, decodes/refills next stream chunk, requeues.
// - IsComplete (0x395854): AL_SOURCE_STATE (0x1010) + stream completion flag.
// - Stop (0x3957f4): stops source, destroys both updater hooks, marks voice released.
// - SetSound (0x396184): tears down old source before binding new sound.
//
// Sound file naming: SeTrainNNCCC.asn (engine-specific), SeIDCCC.asn (generic),
// SeIDXCCC.asn (judgment-type-variant).

#pragma once
#include "../gamelogic/core_types.h"
#include "../assets/alsn.h"
#include "../assets/file_slurp.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <fstream>
#if defined(DGF_HAS_OPENAL) && defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>   // AddVectoredExceptionHandler (DGF_AUDIO_TRACE_CRASH)
#endif
#ifdef DGF_HAS_OPENAL
#include <AL/al.h>
#include <AL/alc.h>
#include <AL/alext.h>   // ALC_SOFT_loopback (DGF_AUDIO_RENDER)
#endif

namespace dgf {

// ── OpenAL format constants ──
// When DGF_HAS_OPENAL is defined, AL/al.h provides these as macros.
// Otherwise, we define them here for the mixer state machine.
#ifndef DGF_HAS_OPENAL
static constexpr uint16_t AL_FORMAT_MONO8    = 0x1100;
static constexpr uint16_t AL_FORMAT_MONO16   = 0x1101;
static constexpr uint16_t AL_FORMAT_STEREO8  = 0x1102;
static constexpr uint16_t AL_FORMAT_STEREO16 = 0x1103;

// ── OpenAL source state constants ──
static constexpr uint32_t AL_SOURCE_STATE     = 0x1010;
static constexpr uint32_t AL_BUFFER           = 0x1009;
static constexpr uint32_t AL_LOOPING          = 0x1007;
static constexpr uint32_t AL_GAIN             = 0x100A;
static constexpr uint32_t AL_PITCH            = 0x1003;
static constexpr uint32_t AL_BUFFERS_PROCESSED = 0x1016;
#endif

// ── Voice state ──
enum class VoiceState {
    Stopped = 0,
    Playing = 1,
    Paused = 2,
    Streaming = 3,  // streaming (queued buffers, LoopUpdateFunc active)
};

// ── Voice slot (24-slot voice pool, SeManKeyOnVPMon) ──
struct VoiceSlot {
    VoiceState state = VoiceState::Stopped;
    uint32_t sourceId = 0;       // OpenAL source name
    uint32_t bufferId = 0;       // OpenAL buffer name (static sounds)
    uint32_t streamBufferId[2] = {0, 0};  // OpenAL streaming buffer names
    uint32_t seId = 0;           // SE ID for this voice
    float gain = 1.0f;           // AL_GAIN
    float pitch = 1.0f;          // AL_PITCH
    float pan = 0.0f;            // L/R pan (0=center, -1=left, +1=right)
    bool looping = false;        // AL_LOOPING
    int streamPosition = 0;      // current stream decode position
    int streamSize = 0;          // total stream data size
};

// ── Audio mixer state (testable without OpenAL) ──
// Implements the 24-source voice pool (SeManKeyOnVPMon) and BGM-stop takeover.
struct AudioMixerState {
    static constexpr int MAX_VOICES = 24;
    VoiceSlot voices[MAX_VOICES];
    int voiceCount = 0;          // total allocated voices
    int activeVoices = 0;        // currently playing
    bool bgmSuppressed = false;  // BGM-stop takeover for announcements
    int bgmVoiceSlot = -1;       // BGM voice slot index
    bool initialized = false;

    void init(int voiceCount_ = MAX_VOICES) {
        voiceCount = voiceCount_;
        activeVoices = 0;
        bgmSuppressed = false;
        bgmVoiceSlot = -1;
        initialized = true;
        for (int i = 0; i < voiceCount; ++i) {
            voices[i].state = VoiceState::Stopped;
            voices[i].sourceId = 0;
            voices[i].bufferId = 0;
            voices[i].streamBufferId[0] = 0;
            voices[i].streamBufferId[1] = 0;
            voices[i].seId = 0;
            voices[i].gain = 1.0f;
            voices[i].pitch = 1.0f;
            voices[i].pan = 0.0f;
            voices[i].looping = false;
            voices[i].streamPosition = 0;
            voices[i].streamSize = 0;
        }
    }

    // Find a free voice slot. Returns -1 if all 24 slots are in use.
    int findFreeVoice() const {
        for (int i = 0; i < voiceCount; ++i) {
            if (voices[i].state == VoiceState::Stopped) {
                return i;
            }
        }
        return -1;
    }

    // Play a sound effect (SE ID). Returns voice slot index, or -1 if pool exhausted.
    // SE IDs: 0x3B=penalty, 0x57=item activation, 0x0C=item completion, 0xa0=departure
    int playSe(uint32_t seId, float gain = 1.0f) {
        if (!initialized) return -1;
        int slot = findFreeVoice();
        if (slot < 0) return -1;
        voices[slot].state = VoiceState::Playing;
        voices[slot].seId = seId;
        voices[slot].gain = gain;
        voices[slot].pitch = 1.0f;
        voices[slot].looping = false;
        activeVoices++;
        return slot;
    }

    // Play BGM (background music). Returns voice slot index, or -1 if pool exhausted.
    int playBgm(uint32_t bgmId, float gain = 1.0f, bool looping = true) {
        if (!initialized) return -1;
        int slot = findFreeVoice();
        if (slot < 0) return -1;
        voices[slot].state = VoiceState::Playing;
        voices[slot].seId = bgmId;
        voices[slot].gain = gain;
        voices[slot].pitch = 1.0f;
        voices[slot].looping = looping;
        bgmVoiceSlot = slot;
        activeVoices++;
        return slot;
    }

    // Play a station announcement. BGM-stop takeover: suppresses BGM while announcement plays.
    void playStationAnnounce(int stationId) {
        if (!initialized) return;
        // BGM-stop takeover: suppress BGM voice while announcement plays
        if (bgmVoiceSlot >= 0 && voices[bgmVoiceSlot].state == VoiceState::Playing) {
            bgmSuppressed = true;
            voices[bgmVoiceSlot].gain *= 0.0f;  // mute BGM
        }
        int slot = playSe(0x100 + stationId, 1.0f);  // station announce SE ID
        (void)slot;
    }

    // Stop a specific voice
    void stopVoice(int slot) {
        if (slot < 0 || slot >= voiceCount) return;
        if (voices[slot].state != VoiceState::Stopped) {
            voices[slot].state = VoiceState::Stopped;
            voices[slot].seId = 0;
            voices[slot].looping = false;
            if (slot == bgmVoiceSlot) {
                bgmSuppressed = false;
                bgmVoiceSlot = -1;
            }
            if (activeVoices > 0) activeVoices--;
        }
    }

    // Stop all voices
    void stopAll() {
        for (int i = 0; i < voiceCount; ++i) {
            voices[i].state = VoiceState::Stopped;
            voices[i].seId = 0;
            voices[i].looping = false;
        }
        activeVoices = 0;
        bgmSuppressed = false;
        bgmVoiceSlot = -1;
    }

    // Set BGM volume (0-100, from DGF_OptionData.bgmVolume)
    void setBgmVolume(int volume) {
        if (bgmVoiceSlot < 0) return;
        float v = volume / 100.0f;
        if (v < 0.0f) v = 0.0f;
        if (v > 1.0f) v = 1.0f;
        voices[bgmVoiceSlot].gain = bgmSuppressed ? 0.0f : v;
    }
};

// ── ALSN runtime header (convenience struct for OpenAL format selection) ──
// Distinct from the binary AlsnHeader in alsn.h; this holds parsed runtime fields.
struct AlsnRuntimeHeader {
    uint16_t channelCount = 0;       // 1=mono, 2=stereo
    uint16_t bitsPerSample = 0;      // 8 or 16
    uint32_t sampleRate = 0;         // 22050, 44100, etc.
    uint32_t loopStartByte = 0;      // loop start offset in PCM data
    uint32_t loopEndByte = 0;        // loop end offset (0 = no loop)
    uint32_t rawDataOffset = 0;      // offset to raw PCM data
    uint32_t decodedPcmByteCount = 0; // total decoded PCM bytes
};

// Compute OpenAL format from ALSN header (BLOCK_K K2a)
// OpenAL format = (channel_byte + 2*bitdepth_byte + 0x10fd)
// channel_byte: 0x00 for mono, 0x01 for stereo
// bitdepth_byte: 0x01 for 16-bit, 0x00 for 8-bit
inline uint16_t computeOpenAlFormat(int channelCount, int bitsPerSample) {
    if (channelCount == 1 && bitsPerSample == 8)  return AL_FORMAT_MONO8;
    if (channelCount == 1 && bitsPerSample == 16) return AL_FORMAT_MONO16;
    if (channelCount == 2 && bitsPerSample == 8)  return AL_FORMAT_STEREO8;
    if (channelCount == 2 && bitsPerSample == 16) return AL_FORMAT_STEREO16;
    return AL_FORMAT_MONO16;  // fallback
}

// ── SE asset filename resolution (BLOCK_K_SOUND.md K3/K4, exact sprintf forms) ──
// Fallback order, per spec: engine-specific -> generic -> judgment-type-variant.
inline std::string seTrainFilename(int engine, int code) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "SeTrain%02d%03d.asn", engine, code);
    return buf;
}
inline std::string seGenericFilename(int id, int code) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "Se%d%03d.asn", id, code);
    return buf;
}
inline std::string seJudgmentFilename(int id, char driverChar, int code) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "Se%d%c%03d.asn", id, driverChar, code);
    return buf;
}

// Read a whole file into memory. Returns false if the file doesn't exist/is empty.
inline bool loadFileBytes(const std::string& path, std::vector<uint8_t>& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    out = slurp(f);
    return !out.empty();
}

// ── Shared decode path (both OpenAL and headless variants) ──
// Decode a .asn file to linear PCM: ALSN header parse (with ALLZ container
// unwrap) + Ogg Vorbis decode when the payload is Ogg (the real assets are
// Ogg-wrapped; libvorbis is compiled in as DGF_HAS_VORBIS).
struct DecodedSound {
    std::vector<uint8_t> pcm;
    uint16_t channels = 0;
    uint16_t bits = 0;
    uint32_t rate = 0;
    bool ok = false;
    // The ALSN header's loop region (loopStartByte / loopEndByte of the decoded PCM, in sample frames here); 0/0 = none. A looping
    // voice plays frames [0, loopEnd) once and then repeats [loopStart, loopEnd) (the horn: attack, then the sustain); without a
    // region the whole sound loops.
    uint32_t loopStartFrame = 0;
    uint32_t loopEndFrame = 0;
};
inline DecodedSound decodeAsnToPcm(const std::string& path) {
    DecodedSound out;
    std::vector<uint8_t> raw;
    if (!loadFileBytes(path, raw)) return out;
    AlsnSound sound;
    try {
        sound = loadAlsnCompressed(raw.data(), raw.size());
    } catch (const std::exception&) {
        return out;
    }
    if (sound.pcmData.empty()) return out;
    if (sound.isOggVorbis) {
        int ch = 0;
        uint32_t rate = 0;
        std::vector<uint8_t> pcm =
            decodeOggVorbis(sound.pcmData.data(), sound.pcmData.size(), &ch, &rate);
        if (pcm.empty() || ch == 0 || rate == 0) return out;
        out.pcm = std::move(pcm);
        out.channels = static_cast<uint16_t>(ch);
        out.bits = 16;
        out.rate = rate;
        out.ok = true;
        const uint32_t frameBytes = static_cast<uint32_t>(ch) * 2u;
        if (sound.header.loopEndByte > sound.header.loopStartByte && frameBytes) {
            out.loopStartFrame = sound.header.loopStartByte / frameBytes;
            out.loopEndFrame = sound.header.loopEndByte / frameBytes;
        }
        return out;
    }
    out.pcm = std::move(sound.pcmData);
    out.channels = sound.header.channelCount;
    out.bits = sound.header.bitsPerSample;
    out.rate = sound.header.sampleRate;
    out.ok = true;
    const uint32_t frameBytes = static_cast<uint32_t>(out.channels) * (out.bits / 8u);
    if (sound.header.loopEndByte > sound.header.loopStartByte && frameBytes) {
        out.loopStartFrame = sound.header.loopStartByte / frameBytes;
        out.loopEndFrame = sound.header.loopEndByte / frameBytes;
    }
    return out;
}

// A RIFF/WAVE PCM file (the original loads new_bell.wav and TITLE_CALL.wav through the same ALSoundImp::CreateTry as the .asn sounds).
inline DecodedSound decodeWavToPcm(const std::string& path) {
    DecodedSound out;
    std::vector<uint8_t> raw;
    if (!loadFileBytes(path, raw) || raw.size() < 44 || std::memcmp(raw.data(), "RIFF", 4) != 0 || std::memcmp(raw.data() + 8, "WAVE", 4) != 0)
        return out;
    auto u16 = [&raw](size_t o) { return static_cast<uint16_t>(raw[o] | (raw[o + 1] << 8)); };
    auto u32 = [&raw](size_t o) { return static_cast<uint32_t>(raw[o] | (raw[o + 1] << 8) | (raw[o + 2] << 16) | (static_cast<uint32_t>(raw[o + 3]) << 24)); };
    uint16_t fmt = 0, ch = 0, bits = 0;
    uint32_t rate = 0;
    size_t pos = 12;
    while (pos + 8 <= raw.size()) {
        const uint32_t sz = u32(pos + 4);
        if (std::memcmp(&raw[pos], "fmt ", 4) == 0 && pos + 8 + 16 <= raw.size()) {
            fmt = u16(pos + 8);
            ch = u16(pos + 10);
            rate = u32(pos + 12);
            bits = u16(pos + 22);
        } else if (std::memcmp(&raw[pos], "data", 4) == 0) {
            if (fmt != 1 || (bits != 8 && bits != 16) || (ch != 1 && ch != 2) || rate == 0) return out;
            const size_t n = std::min<size_t>(sz, raw.size() - (pos + 8));
            out.pcm.assign(raw.begin() + static_cast<long>(pos + 8), raw.begin() + static_cast<long>(pos + 8 + n));
            out.channels = ch;
            out.bits = bits;
            out.rate = rate;
            out.ok = !out.pcm.empty();
            return out;
        }
        pos += 8 + static_cast<size_t>(sz) + (sz & 1u);
    }
    return out;
}
// A sound file by extension: .wav = RIFF PCM, anything else = ALSN (.asn).
inline DecodedSound decodeSoundFile(const std::string& path) {
    if (path.size() > 4 && (path.compare(path.size() - 4, 4, ".wav") == 0 || path.compare(path.size() - 4, 4, ".WAV") == 0))
        return decodeWavToPcm(path);
    return decodeAsnToPcm(path);
}

// ── audio event log and deterministic render (NEW code, no original counterpart; measurement only, default off) ──
//
//   DGF_AUDIO_LOG=1      one "[audio] t=<s> f=<loop> <event> ..." line per voice start / stop / end, plus the device line at start-up
//                        (t is wall seconds since the mixer started, or the rendered audio time in render mode; f is the main-loop
//                        iteration set by main.cpp). DGF_AUDIO_LOG=2 also logs every gain / pitch / pan change.
//   DGF_AUDIO_RENDER=<file.wav>
//                        render the whole mix into a 16-bit stereo WAV with OpenAL Soft's loopback device (ALC_SOFT_loopback):
//                        the audio clock is the simulation clock (pump(deltaMs) renders deltaMs of audio per main-loop iteration),
//                        so the WAV time of an event is its sim time on every host, whatever the frame rate or load. Implies the log.
//   DGF_AUDIO_RENDER_RATE=<Hz>   render sample rate (default 44100, the rate the original's OpenAL context ran at)
//
// A build without OpenAL (the headless stub below) keeps a virtual audio clock instead: voices end when their decoded length has elapsed
// on that clock, so the voice pool, the reaping and the event log behave the same without a device.
struct AudioLog {
    bool on = false;
    int level = 0;
    long frame = 0;         // main-loop iteration (main.cpp sets it every iteration)
    double renderSec = 0.0; // audio time rendered so far (render mode)
    bool render = false;
    std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
    void configure() {
        const char* l = std::getenv("DGF_AUDIO_LOG");
        const char* r = std::getenv("DGF_AUDIO_RENDER");
        level = (l && *l) ? std::atoi(l) : 0;
        if (r && *r && level == 0) level = 1;
        on = level > 0;
        t0 = std::chrono::steady_clock::now();
    }
    double now() const {
        return render ? renderSec : std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    }
    void line(const char* fmt, ...) const {
        if (!on) return;
        char buf[512];
        va_list ap;
        va_start(ap, fmt);
        std::vsnprintf(buf, sizeof(buf), fmt, ap);
        va_end(ap);
        std::printf("[audio] t=%.3f f=%ld %s\n", now(), frame, buf);
    }
};
inline AudioLog& audioLog() { static AudioLog g; return g; }

// 16-bit stereo PCM WAV writer for the render mode (the header is patched every few seconds so a killed run keeps a valid file).
struct WavWriter {
    std::FILE* f = nullptr;
    uint32_t rate = 44100;
    uint64_t frames = 0;
    uint64_t lastPatch = 0;
    bool open(const std::string& path, uint32_t sampleRate) {
        f = std::fopen(path.c_str(), "wb");
        if (!f) return false;
        rate = sampleRate;
        frames = lastPatch = 0;
        patch();
        return true;
    }
    void patch() {
        if (!f) return;
        const uint32_t dataBytes = static_cast<uint32_t>(frames * 4);
        uint8_t h[44];
        auto w32 = [&h](int o, uint32_t v) { for (int i = 0; i < 4; ++i) h[o + i] = static_cast<uint8_t>(v >> (8 * i)); };
        auto w16 = [&h](int o, uint16_t v) { h[o] = static_cast<uint8_t>(v); h[o + 1] = static_cast<uint8_t>(v >> 8); };
        std::memcpy(h, "RIFF", 4); w32(4, 36 + dataBytes); std::memcpy(h + 8, "WAVEfmt ", 8); w32(16, 16); w16(20, 1); w16(22, 2);
        w32(24, rate); w32(28, rate * 4); w16(32, 4); w16(34, 16); std::memcpy(h + 36, "data", 4); w32(40, dataBytes);
        std::fseek(f, 0, SEEK_SET);
        std::fwrite(h, 1, 44, f);
        std::fseek(f, 0, SEEK_END);
        lastPatch = frames;
    }
    void write(const int16_t* stereo, size_t n) {
        if (!f || n == 0) return;
        std::fwrite(stereo, 4, n, f);
        frames += n;
        if (frames - lastPatch >= static_cast<uint64_t>(rate) * 5) { patch(); std::fflush(f); }
    }
    void close() {
        if (!f) return;
        patch();
        std::fclose(f);
        f = nullptr;
    }
};

// ── Mixer: the ALVoice layer ──
// 24 SE voices (the original's _DALVoice[24] pool, owned by the SeMan layer in sound/seman.h) plus the two voices the original keeps
// outside that pool: the BGM voice (BgmVoice, 0x201964 BgmPlay) and the announcement voice (PcmVoice, PcmPlay / VoicePlay2). Every voice
// is one OpenAL source (ALVoiceImpOAL::Setup 0x395634: one source per voice). A sound is an AL buffer: ALSoundImpOAL::Setup (0x395a40)
// uploads a non-streaming sound once and the voice binds it with AL_BUFFER; here a decoded sound is uploaded once per file and kept in
// a cache, so a repeated SE (rail joints, chimes) costs no decode and no upload after its first play.
//
// ALVoiceImpOAL: SetVolume (0x39537c) = AL_GAIN, SetPitch (0x3957c4) = AL_PITCH, SetPan (0x395440) = AL_POSITION (pan * 50, 0, 0) with
// the default (inverse-distance-clamped) distance model and the listener at the origin (the original imports no alDistanceModel /
// alListener*), Play (0x395500) = AL_GAIN, AL_PITCH 1.0, AL_POSITION 0, alSourcePlay.
#ifdef DGF_HAS_OPENAL
struct OpenALMixer {
    static constexpr int kPoolVoices = 24;                 // _DALVoice[24]
    static constexpr int kBgmVoice = 24;                   // BgmVoice (outside the pool)
    static constexpr int kPcmVoice = 25;                   // PcmVoice (outside the pool)
    static constexpr int kToneVoice = 26;                  // host voices of the clean-room Voice%04d tone / chime plays (legacy slots 3 and 1)
    static constexpr int kChimeVoice = 27;
    static constexpr int kVoiceTotal = 28;

    ALCdevice* device = nullptr;
    ALCcontext* context = nullptr;
    ALuint sources[kVoiceTotal] = {};
    ALuint ownBuffers[kVoiceTotal] = {};   // per-voice buffer for sounds that are not cached (BGM / prefetched decodes)
    ALuint ownIntro[kVoiceTotal] = {};     // ... and the intro buffer of such a sound that has a loop region (frames before the loop start)
    int sourceCount = 0;                   // OpenAL sources actually allocated (<= kVoiceTotal)
    AudioMixerState state;                 // legacy voice-pool bookkeeping (kept for the unit tests and the old call sites)
    bool initialized = false;

    struct VoiceInfo {
        std::string file;
        bool loop = false;
        bool active = false;      // a play was issued and the voice has not ended / been stopped
        float gain = 1.0f, pitch = 1.0f, pan = 0.0f;
        double dur = 0.0;
        // Buffers the source holds (the loop machinery below): the intro and the loop body, or the one-shot's buffer in held[1]; eviction and
        // the top-up read them. topUp != 0: the loop body to queue again whenever a queued buffer has been played (LoopUpdateFunc 0x395d64).
        ALuint held[2] = {0, 0};
        ALuint topUp = 0;
    } vinfo[kVoiceTotal];

    // decoded-sound cache: path -> AL buffer (uploaded once)
    // buf: the sound (a loop entry: the loop body); intro: the frames before the loop start of a loop entry (0 = none); loopSec: the loop body's length
    struct CacheEntry { ALuint buf = 0; ALuint intro = 0; size_t bytes = 0; double dur = 0.0; double loopSec = 0.0; uint64_t used = 0; };
    std::unordered_map<std::string, CacheEntry> cache_;
    std::unordered_set<std::string> missing_;   // paths that did not load (the SeTrain / Se%d%c probes of DALPlaySound miss often)
    bool traceCrash_ = false;                   // DGF_AUDIO_TRACE_CRASH (diagnostic, default off): the voice states before each render, printed when the process faults
    // The state of every active voice right before alcRenderSamplesSOFT, kept in a static buffer that a (Windows) vectored exception handler prints
    // on an access violation: which voice was near the end of which buffer when the OpenAL Soft mixer crashed.
    static char* traceBuf() { static char b[16384]; return b; }
    void traceVoices(size_t n) {
        char* b = traceBuf();
        size_t o = 0;
        auto add = [&](const char* fmt, ...) {
            va_list ap; va_start(ap, fmt);
            if (o < 16000) o += static_cast<size_t>(std::max(0, std::vsnprintf(b + o, 16380 - o, fmt, ap)));
            va_end(ap);
        };
        add("[trace] render %zu frames at %.3f s\n", n, audioLog().now());
        for (int v = 0; v < sourceCount; ++v) {
            if (!vinfo[v].active) continue;
            ALint st = 0, off = 0, bufId = 0, size = 0, freq = 0;
            alGetSourcei(sources[v], AL_SOURCE_STATE, &st);
            alGetSourcei(sources[v], AL_SAMPLE_OFFSET, &off);
            alGetSourcei(sources[v], AL_BUFFER, &bufId);
            if (bufId) { alGetBufferi(static_cast<ALuint>(bufId), AL_SIZE, &size); alGetBufferi(static_cast<ALuint>(bufId), AL_FREQUENCY, &freq); }
            add("[trace] v=%d %s st=0x%x loop=%d pitch=%.4f gain=%.4f pan=%.2f off=%d buf=%d bytes=%d freq=%d\n", v, vinfo[v].file.c_str(), st,
                vinfo[v].loop ? 1 : 0, static_cast<double>(vinfo[v].pitch), static_cast<double>(vinfo[v].gain), static_cast<double>(vinfo[v].pan), off,
                bufId, size, freq);
        }
    }
    size_t cacheBytes_ = 0;
    uint64_t useTick_ = 0;
    static constexpr size_t kCacheCapBytes = 96u * 1024u * 1024u;

    // deterministic render (ALC_SOFT_loopback)
    bool loopback_ = false;
    uint32_t renderRate_ = 44100;
    double renderCarry_ = 0.0;             // fractional samples carried between pump() calls
    WavWriter wav_;
    std::vector<int16_t> renderBuf_;
    LPALCRENDERSAMPLESSOFT renderFn_ = nullptr;

    bool alOk(const char* where) {
        const ALenum e = alGetError();
        if (e == AL_NO_ERROR) return true;
        audioLog().line("alerror where=%s code=0x%x", where, static_cast<unsigned>(e));
        std::fprintf(stderr, "OpenAL: error 0x%x in %s\n", static_cast<unsigned>(e), where);
        return false;
    }

    bool init(int voiceCount = 24) {
        audioLog().configure();
        const char* renderPath = std::getenv("DGF_AUDIO_RENDER");
        const bool wantRender = renderPath && *renderPath;
        if (wantRender) {
            if (const char* r = std::getenv("DGF_AUDIO_RENDER_RATE")) renderRate_ = static_cast<uint32_t>(std::max(8000, std::atoi(r)));
            if (alcIsExtensionPresent(nullptr, "ALC_SOFT_loopback")) {
                auto openFn = reinterpret_cast<LPALCLOOPBACKOPENDEVICESOFT>(alcGetProcAddress(nullptr, "alcLoopbackOpenDeviceSOFT"));
                renderFn_ = reinterpret_cast<LPALCRENDERSAMPLESSOFT>(alcGetProcAddress(nullptr, "alcRenderSamplesSOFT"));
                if (openFn && renderFn_) device = openFn(nullptr);
            }
            if (!device) {
                std::fprintf(stderr, "OpenAL: DGF_AUDIO_RENDER needs ALC_SOFT_loopback (not available); using the normal device\n");
            }
        }
        if (device) {
            const ALCint attrs[] = { ALC_FORMAT_CHANNELS_SOFT, ALC_STEREO_SOFT, ALC_FORMAT_TYPE_SOFT, ALC_SHORT_SOFT,
                                     ALC_FREQUENCY, static_cast<ALCint>(renderRate_), ALC_HRTF_SOFT, ALC_FALSE, 0 };
            context = alcCreateContext(device, attrs);
            if (context && wav_.open(renderPath, renderRate_)) {
                loopback_ = true;
                audioLog().render = true;
            } else {
                std::fprintf(stderr, "OpenAL: render context / WAV '%s' failed; using the normal device\n", renderPath);
                if (context) { alcDestroyContext(context); context = nullptr; }
                alcCloseDevice(device);
                device = nullptr;
                renderFn_ = nullptr;
            }
        }
        if (!device) {
            device = alcOpenDevice(nullptr);
            if (!device) {
                std::fprintf(stderr, "OpenAL: alcOpenDevice failed (no audio device); sound is silent\n");
                audioLog().line("device open=failed");
                return false;
            }
            ALCint attrs[] = { ALC_FREQUENCY, 44100, 0 };   // the original's context runs at OpenAL Soft's default 44100 Hz
            context = alcCreateContext(device, attrs);
            if (!context) {
                std::fprintf(stderr, "OpenAL: alcCreateContext failed\n");
                alcCloseDevice(device);
                device = nullptr;
                return false;
            }
        }
        alcMakeContextCurrent(context);
        ALCint freq = 0;
        alcGetIntegerv(device, ALC_FREQUENCY, 1, &freq);
        const char* devName = loopback_ ? "(loopback render)" : alcGetString(device, ALC_DEVICE_SPECIFIER);
        // The output endpoint behind the generic "OpenAL Soft" device name (the system default): ALC_ENUMERATE_ALL_EXT's default device name.
        const char* endpoint = (!loopback_ && alcIsExtensionPresent(nullptr, "ALC_ENUMERATE_ALL_EXT")) ? alcGetString(nullptr, ALC_DEFAULT_ALL_DEVICES_SPECIFIER) : nullptr;
        std::printf("Audio: OpenAL device '%s' opened, %d Hz, %s %s (%s)%s%s%s%s\n", devName ? devName : "?", static_cast<int>(freq),
                    alGetString(AL_VENDOR), alGetString(AL_VERSION), alGetString(AL_RENDERER),
                    loopback_ ? " -> WAV render" : "", endpoint ? ", default output '" : "", endpoint ? endpoint : "", endpoint ? "'" : "");
        audioLog().line("device open=ok name=%s freq=%d render=%d output=%s", devName ? devName : "?", static_cast<int>(freq), loopback_ ? 1 : 0,
                        endpoint ? endpoint : "-");
        sourceCount = 0;
        alGetError();
        alGenSources(kVoiceTotal, sources);
        if (alGetError() == AL_NO_ERROR) sourceCount = kVoiceTotal;
        else { for (int i = 0; i < kVoiceTotal; ++i) { alGenSources(1, &sources[i]); if (alGetError() != AL_NO_ERROR) break; ++sourceCount; } }
        alGenBuffers(kVoiceTotal, ownBuffers);
        alGenBuffers(kVoiceTotal, ownIntro);
        alGetError();
        if (std::getenv("DGF_AUDIO_TRACE_CRASH")) {
            traceCrash_ = true;
#ifdef _WIN32
            AddVectoredExceptionHandler(1, [](EXCEPTION_POINTERS* ep) -> LONG {
                if (ep->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION) {
                    std::fprintf(stderr, "\n[trace] ACCESS VIOLATION at %p, address %p, OpenAL32.dll base %p\n%s", ep->ExceptionRecord->ExceptionAddress,
                                 reinterpret_cast<void*>(ep->ExceptionRecord->ExceptionInformation[1]),
                                 reinterpret_cast<void*>(GetModuleHandleA("OpenAL32.dll")), traceBuf());
                    std::fflush(stderr);
                }
                return EXCEPTION_CONTINUE_SEARCH;
            });
#endif
        }
        state.init(voiceCount > kPoolVoices ? kPoolVoices : voiceCount);
        initialized = sourceCount > 0;
        if (sourceCount < kVoiceTotal) std::fprintf(stderr, "OpenAL: only %d of %d sources\n", sourceCount, kVoiceTotal);
        return initialized;
    }
    void shutdown() {
        if (initialized) {
            state.stopAll();
            if (sourceCount > 0) {
                alSourceStopv(sourceCount, sources);
                for (int i = 0; i < sourceCount; ++i) alSourcei(sources[i], AL_BUFFER, 0);
                alDeleteSources(sourceCount, sources);
            }
            alDeleteBuffers(kVoiceTotal, ownBuffers);
            alDeleteBuffers(kVoiceTotal, ownIntro);
            for (auto& kv : cache_) {
                if (kv.second.buf) alDeleteBuffers(1, &kv.second.buf);
                if (kv.second.intro) alDeleteBuffers(1, &kv.second.intro);
            }
            cache_.clear();
            cacheBytes_ = 0;
            sourceCount = 0;
        }
        if (loopback_) {
            audioLog().line("render done frames=%llu sec=%.3f", static_cast<unsigned long long>(wav_.frames),
                            static_cast<double>(wav_.frames) / renderRate_);
            wav_.close();
        }
        if (context) { alcMakeContextCurrent(nullptr); alcDestroyContext(context); context = nullptr; }
        if (device) { alcCloseDevice(device); device = nullptr; }
        initialized = false;
        loopback_ = false;
    }

    // Per main-loop iteration: render deltaMs of audio (render mode) and retire the voices whose source has stopped
    // (ALVoiceImpOAL::IsComplete 0x395854 reads AL_SOURCE_STATE; SeManTask 0x20bfa8 reaps with it).
    void pump(int deltaMs) {
        if (!initialized) return;
        topUpLoops();
        if (loopback_ && renderFn_ && deltaMs > 0) {
            renderCarry_ += static_cast<double>(deltaMs) * renderRate_ / 1000.0;
            const size_t n = static_cast<size_t>(renderCarry_);
            renderCarry_ -= static_cast<double>(n);
            if (n > 0) {
                if (traceCrash_) traceVoices(n);
                renderBuf_.resize(n * 2);
                renderFn_(device, renderBuf_.data(), static_cast<ALCsizei>(n));
                wav_.write(renderBuf_.data(), n);
                audioLog().renderSec = static_cast<double>(wav_.frames) / renderRate_;
            }
        }
        for (int v = 0; v < sourceCount; ++v) {
            if (!vinfo[v].active) continue;
            ALint st = 0;
            alGetSourcei(sources[v], AL_SOURCE_STATE, &st);
            if (st != AL_PLAYING && st != AL_PAUSED) endVoice(v, "end");
        }
    }

    bool voiceIsPlaying(int v) const {
        if (!initialized || v < 0 || v >= sourceCount || !vinfo[v].active) return false;
        ALint st = 0;
        alGetSourcei(sources[v], AL_SOURCE_STATE, &st);
        return st == AL_PLAYING || st == AL_PAUSED;
    }
    const std::string& voiceFile(int v) const { static const std::string none; return (v >= 0 && v < kVoiceTotal) ? vinfo[v].file : none; }

    void endVoice(int v, const char* why) {
        if (v < 0 || v >= kVoiceTotal) return;
        if (vinfo[v].active) audioLog().line("%s v=%d file=%s", why, v, vinfo[v].file.c_str());
        vinfo[v].active = false;
        if (v < state.voiceCount && state.voices[v].state != VoiceState::Stopped) state.stopVoice(v);
    }

    // Stop a voice (ALVoice::Stop 0x2b5280 -> ALVoiceImpOAL::Stop 0x3957f4: alSourceStop).
    void voiceStop(int v) {
        if (!initialized || v < 0 || v >= sourceCount) return;
        alSourceStop(sources[v]);
        endVoice(v, "stop");
    }
    void stopVoice(int slot) {
        if (slot >= 0 && slot < sourceCount) voiceStop(slot);
        else state.stopVoice(slot);
    }
    void stopAll() {
        for (int v = 0; v < sourceCount; ++v) voiceStop(v);
        state.stopAll();
    }

    void voiceSetGain(int v, float gain) {
        if (!initialized || v < 0 || v >= sourceCount) return;
        alSourcef(sources[v], AL_GAIN, gain);
        vinfo[v].gain = gain;
        if (v < state.voiceCount) state.voices[v].gain = gain;
        if (audioLog().level >= 2 && vinfo[v].active) audioLog().line("gain v=%d g=%.3f", v, static_cast<double>(gain));
    }
    void voiceSetPitch(int v, float pitch) {
        if (!initialized || v < 0 || v >= sourceCount) return;
        alSourcef(sources[v], AL_PITCH, pitch);
        vinfo[v].pitch = pitch;
        if (audioLog().level >= 2 && vinfo[v].active) audioLog().line("pitch v=%d p=%.3f", v, static_cast<double>(pitch));
    }
    // ALVoiceImpOAL::SetPan 0x395440: alSource3f(AL_POSITION, pan * 50, 0, 0).
    void voiceSetPan(int v, float pan) {
        if (!initialized || v < 0 || v >= sourceCount) return;
        alSource3f(sources[v], AL_POSITION, pan * 50.0f, 0.0f, 0.0f);
        vinfo[v].pan = pan;
        if (audioLog().level >= 2 && vinfo[v].active) audioLog().line("pan v=%d p=%.3f", v, static_cast<double>(pan));
    }
    void setVoiceGain(int voiceSlot, float gain) { voiceSetGain(voiceSlot, gain); }
    void setBgmVolume(int volume) { state.setBgmVolume(volume); }
    void playStationAnnounce(int stationId) { state.playStationAnnounce(stationId); }

    // Decode (once) and upload a one-shot sound file; the buffer stays in the cache for later plays.
    ALuint cachedBuffer(const std::string& path, double* durOut = nullptr) {
        auto it = cache_.find(path);
        if (it == cache_.end()) {
            if (missing_.count(path)) return 0;
            DecodedSound snd = decodeSoundFile(path);
            if (!snd.ok) { missing_.insert(path); return 0; }
            CacheEntry ce;
            alGetError();
            alGenBuffers(1, &ce.buf);
            if (!uploadFrames(ce.buf, snd, 0, frameCount(snd))) { alDeleteBuffers(1, &ce.buf); return 0; }
            ce.bytes = snd.pcm.size();
            ce.dur = pcmSeconds(snd);
            cacheBytes_ += ce.bytes;
            evictCache();
            it = cache_.emplace(path, ce).first;
        }
        it->second.used = ++useTick_;
        if (durOut) *durOut = it->second.dur;
        return it->second.buf;
    }
    // The looping variant of a cached sound: the loop body [loopStart, loopEnd) and, when the ALSN header's loop region starts after frame 0,
    // the intro [0, loopStart) as a second buffer (a sound without a loop region loops as a whole).
    const CacheEntry* cachedLoop(const std::string& path) {
        const std::string key = path + "|loop";
        auto it = cache_.find(key);
        if (it == cache_.end()) {
            if (missing_.count(path)) return nullptr;
            DecodedSound snd = decodeSoundFile(path);
            if (!snd.ok) { missing_.insert(path); return nullptr; }
            CacheEntry ce;
            alGetError();
            if (!uploadLoop(ce.intro, ce.buf, ce.loopSec, snd)) { dropBuffer(ce.intro); dropBuffer(ce.buf); return nullptr; }
            ce.bytes = snd.pcm.size();
            ce.dur = pcmSeconds(snd);
            cacheBytes_ += ce.bytes;
            evictCache();
            it = cache_.emplace(key, ce).first;
        }
        it->second.used = ++useTick_;
        return &it->second;
    }
    static void dropBuffer(ALuint& b) { if (b) { alDeleteBuffers(1, &b); b = 0; } }
    static size_t frameBytes(const DecodedSound& snd) {
        return static_cast<size_t>(snd.channels ? snd.channels : 1) * ((snd.bits ? snd.bits : 16) / 8);
    }
    static size_t frameCount(const DecodedSound& snd) { return snd.pcm.size() / frameBytes(snd); }
    // Upload frames [first, first + n) of `snd` to `buf`.
    bool uploadFrames(ALuint buf, const DecodedSound& snd, size_t first, size_t n) {
        alGetError();
        if (n == 0) return false;
        const size_t fb = frameBytes(snd);
        alBufferData(buf, computeOpenAlFormat(snd.channels, snd.bits), snd.pcm.data() + first * fb, static_cast<ALsizei>(n * fb), static_cast<ALsizei>(snd.rate));
        return alOk("alBufferData");
    }
    // Upload the looping form of `snd`: `body` = frames [loopStart, loopEnd) (the whole sound when the header has no region), `intro` = frames
    // [0, loopStart) when loopStart > 0 (else the intro buffer is released, 0); loopSec = the body's length in seconds.
    // The original plays the region as a static buffer with AL_SOFT_loop_points; here the loop is a buffer QUEUE (see startVoice): OpenAL Soft
    // 1.24.x (core/voice.cpp, LoadBufferStatic) computes `remaining = min(size, loopEnd - dataPosInt)` with the UNWRAPPED position, and a mix
    // that needs a second resampler pass (source step above ~1.02 with the 1024-frame mix line: every engine slot at speed) whose second pass
    // starts exactly at the loop end gets remaining = 0, an empty span, and reads on to the first unmapped page (access violation in
    // alcRenderSamplesSOFT, a minute or two into a run). The queue path (LoadBufferQueue) has no such case, and plays the same samples
    // (bit-identical to the loop-point scheme in a single-pass mix, checked against a stock OpenAL Soft).
    bool uploadLoop(ALuint& intro, ALuint& body, double& loopSec, const DecodedSound& snd) {
        const size_t frames = frameCount(snd);
        if (frames == 0) return false;
        size_t ls = snd.loopStartFrame, le = snd.loopEndFrame;
        if (!(le > ls && le <= frames)) { ls = 0; le = frames; }
        if (!body) alGenBuffers(1, &body);
        if (ls > 0 && !intro) alGenBuffers(1, &intro);
        if (ls > 0 && !uploadFrames(intro, snd, 0, ls)) return false;
        if (!uploadFrames(body, snd, ls, le - ls)) return false;
        loopSec = snd.rate ? static_cast<double>(le - ls) / snd.rate : 0.0;
        return true;
    }
    static double pcmSeconds(const DecodedSound& snd) {
        const uint64_t bytesPerFrame = static_cast<uint64_t>(snd.channels ? snd.channels : 1) * ((snd.bits ? snd.bits : 16) / 8);
        return snd.rate ? static_cast<double>(snd.pcm.size() / bytesPerFrame) / snd.rate : 0.0;
    }
    // Drop the least recently used buffers (not held by any source) while the cache is over its cap.
    void evictCache() {
        while (cacheBytes_ > kCacheCapBytes) {
            auto victim = cache_.end();
            for (auto it = cache_.begin(); it != cache_.end(); ++it) {
                bool bound = false;
                for (int v = 0; v < sourceCount && !bound; ++v) {
                    for (ALuint h : { vinfo[v].held[0], vinfo[v].held[1] })
                        if (h && (h == it->second.buf || h == it->second.intro)) bound = true;
                }
                if (bound) continue;
                if (victim == cache_.end() || it->second.used < victim->second.used) victim = it;
            }
            if (victim == cache_.end()) break;
            dropBuffer(victim->second.buf);
            dropBuffer(victim->second.intro);
            cacheBytes_ -= victim->second.bytes;
            cache_.erase(victim);
        }
    }

    // Looping voices are buffer queues, not static buffers with AL_LOOPING (uploadLoop): a loop body alone is queued once with AL_LOOPING (a
    // queue loops back to its first buffer, so a lone body loops forever with nothing to service); a sound with an intro queues
    // [intro, body x K] without AL_LOOPING and topUpLoops() queues one more body behind every buffer OpenAL reports as played, the unqueue /
    // requeue of ALVoiceImpOAL::LoopUpdateFunc (0x395d64: AL_BUFFERS_PROCESSED 0x1016 -> alSourceUnqueueBuffers -> alSourceQueueBuffers).
    // The original refills its two stream halves with freshly decoded data; the body here is the same cached buffer every time, so K bodies
    // are queued up front: K x body covers kLoopQueueSec of audio at pitch 1.0, so a main-thread stall of kLoopQueueSec / maxPitch (4.8 s at
    // the engine slots' highest pitch 2.5) cannot starve the queue (a starved queue stops the source and pump() would reap it as ended).
    static constexpr double kLoopQueueSec = 12.0;
    static constexpr int kLoopQueueMin = 3, kLoopQueueMax = 96;
    // Start `buffer` on voice v (ALVoiceImpOAL::Play 0x395500: gain, pitch 1.0, position 0, alSourcePlay). The source is detached from
    // its previous buffers first: alBufferData on a buffer that is still bound to a source is an OpenAL error. loop: `buffer` is the loop
    // body and `intro` (0 = none) the frames played once before it (uploadLoop); loopSec is the body's length.
    bool startVoice(int v, ALuint buffer, const std::string& tag, double dur, float gain, bool loop, ALuint intro = 0, double loopSec = 0.0) {
        ALuint src = sources[v];
        alSourceStop(src);
        alSourcei(src, AL_BUFFER, 0);
        if (vinfo[v].active) endVoice(v, "cut");
        vinfo[v].held[0] = loop ? intro : 0;
        vinfo[v].held[1] = buffer;
        vinfo[v].topUp = 0;
        if (!loop) {
            alSourcei(src, AL_BUFFER, static_cast<ALint>(buffer));
            alSourcei(src, AL_LOOPING, AL_FALSE);
        } else if (!intro) {
            alSourcei(src, AL_LOOPING, AL_FALSE);
            alSourceQueueBuffers(src, 1, &buffer);
            alSourcei(src, AL_LOOPING, AL_TRUE);
        } else {
            const int k = std::max(kLoopQueueMin, std::min(kLoopQueueMax, static_cast<int>(std::ceil(kLoopQueueSec / std::max(loopSec, 0.01)))));
            std::vector<ALuint> q(static_cast<size_t>(k) + 1, buffer);
            q[0] = intro;
            alSourcei(src, AL_LOOPING, AL_FALSE);
            alSourceQueueBuffers(src, static_cast<ALsizei>(q.size()), q.data());
            vinfo[v].topUp = buffer;
        }
        alSourcef(src, AL_GAIN, gain);
        alSourcef(src, AL_PITCH, 1.0f);
        alSource3f(src, AL_POSITION, 0.0f, 0.0f, 0.0f);
        alSourcePlay(src);
        if (!alOk("startVoice")) return false;
        vinfo[v].file = tag;
        vinfo[v].loop = loop;
        vinfo[v].active = true;
        vinfo[v].gain = gain;
        vinfo[v].pitch = 1.0f;
        vinfo[v].pan = 0.0f;
        vinfo[v].dur = dur;
        audioLog().line("play v=%d file=%s gain=%.3f loop=%d dur=%.3f", v, tag.c_str(), static_cast<double>(gain), loop ? 1 : 0, dur);
        if (v < state.voiceCount) {
            state.voices[v].state = VoiceState::Playing;
            state.voices[v].gain = gain;
            state.voices[v].looping = loop;
        }
        return true;
    }
    // Queue one more loop body behind every buffer a looping voice has played (first thing in every pump, before the render and the reaping).
    void topUpLoops() {
        for (int v = 0; v < sourceCount; ++v) {
            if (!vinfo[v].active || !vinfo[v].topUp) continue;
            ALint processed = 0;
            alGetSourcei(sources[v], AL_BUFFERS_PROCESSED, &processed);
            for (; processed > 0; --processed) {
                ALuint done = 0;
                alSourceUnqueueBuffers(sources[v], 1, &done);
                alSourceQueueBuffers(sources[v], 1, &vinfo[v].topUp);
                vinfo[v].held[0] = 0;   // the intro (the first buffer to be played) is gone from the queue
            }
        }
    }

    // Play a .asn file on voice v (through the decoded-sound cache).
    bool voicePlayFile(int v, const std::string& path, float gain, bool loop) {
        if (!initialized || v < 0 || v >= sourceCount) return false;
        if (loop) {
            const CacheEntry* ce = cachedLoop(path);
            if (!ce) return false;
            return startVoice(v, ce->buf, baseName(path), ce->dur, gain, true, ce->intro, ce->loopSec);
        }
        double dur = 0.0;
        const ALuint buf = cachedBuffer(path, &dur);
        if (!buf) return false;
        return startVoice(v, buf, baseName(path), dur, gain, false);
    }
    // The playback half for a sound decoded earlier (BgmPrefetch decodes on a worker thread; the OpenAL calls stay on the calling thread).
    bool playDecodedSound(const DecodedSound& snd, int voiceSlot, float gain = 1.0f, bool loop = false, const char* tag = "<decoded>") {
        if (!initialized || voiceSlot < 0 || voiceSlot >= sourceCount || !snd.ok) return false;
        ALuint src = sources[voiceSlot];
        alSourceStop(src);
        alSourcei(src, AL_BUFFER, 0);
        if (!loop) {
            if (!uploadFrames(ownBuffers[voiceSlot], snd, 0, frameCount(snd))) return false;
            return startVoice(voiceSlot, ownBuffers[voiceSlot], tag, pcmSeconds(snd), gain, false);
        }
        double loopSec = 0.0;
        if (!uploadLoop(ownIntro[voiceSlot], ownBuffers[voiceSlot], loopSec, snd)) return false;
        const bool region = snd.loopEndFrame > snd.loopStartFrame && snd.loopEndFrame <= frameCount(snd);
        return startVoice(voiceSlot, ownBuffers[voiceSlot], tag, pcmSeconds(snd), gain, true, region && snd.loopStartFrame > 0 ? ownIntro[voiceSlot] : 0, loopSec);
    }
    // Legacy call sites (main.cpp's Voice%04d announcement / tone / chime plays) name the voice slots 2, 3 and 1: those are announcement
    // voices, not SE pool voices, so they are mapped onto the PCM-side voices and can never cut a SeMan pool voice.
    static int legacySlot(int slot) { return slot == 2 ? kPcmVoice : slot == 3 ? kToneVoice : slot == 1 ? kChimeVoice : slot; }
    bool playAsnFile(const std::string& path, int voiceSlot, float gain = 1.0f, bool loop = false) {
        return voicePlayFile(legacySlot(voiceSlot), path, gain, loop);
    }
    // Resolve and play a sound effect by its three-tier filename convention (BLOCK_K_SOUND.md K3/K4), generic then judgment-variant.
    int playSeFromDisk(const std::string& dataPath, int id, int code, int judgmentType = -1, char driverChar = 0, float gain = 1.0f) {
        int slot = state.playSe(static_cast<uint32_t>(id * 1000 + code), gain);
        if (slot < 0) return -1;
        bool ok = voicePlayFile(slot, dataPath + "/" + seGenericFilename(id, code), gain, false);
        if (!ok && judgmentType >= 0 && driverChar != 0)
            ok = voicePlayFile(slot, dataPath + "/" + seJudgmentFilename(id, driverChar, code), gain, false);
        if (!ok) state.stopVoice(slot);
        return slot;
    }
    static std::string baseName(const std::string& p) {
        const size_t s = p.find_last_of("/\\");
        return s == std::string::npos ? p : p.substr(s + 1);
    }
};
#else
// Headless stub (no OpenAL): the same voice API over a virtual audio clock. A voice ends when its decoded length has elapsed on that
// clock (pump(deltaMs) advances it), so voice-pool reaping, the end-of-voice checks and the event log behave as with a device.
struct OpenALMixer {
    static constexpr int kPoolVoices = 24;
    static constexpr int kBgmVoice = 24;
    static constexpr int kPcmVoice = 25;
    static constexpr int kToneVoice = 26;
    static constexpr int kChimeVoice = 27;
    static constexpr int kVoiceTotal = 28;

    AudioMixerState state;
    bool initialized = false;
    int sourceCount = 0;

    struct VoiceInfo {
        std::string file;
        bool loop = false;
        bool active = false;
        float gain = 1.0f, pitch = 1.0f, pan = 0.0f;
        double dur = 0.0;
        double endAt = 0.0;   // virtual clock second the voice ends at (non-looping)
    } vinfo[kVoiceTotal];
    double vclock_ = 0.0;
    std::unordered_map<std::string, double> durCache_;   // path -> seconds (0 = not decodable)

    bool init(int voiceCount = 24) {
        audioLog().configure();
        state.init(voiceCount > kPoolVoices ? kPoolVoices : voiceCount);
        sourceCount = kVoiceTotal;
        initialized = true;
        std::printf("Audio: OpenAL not compiled in (silent build): the mixer is the headless stub, no sound is produced\n");
        audioLog().line("device open=none name=headless-stub");
        return true;
    }
    void shutdown() { state.stopAll(); initialized = false; }
    void pump(int deltaMs) {
        if (!initialized) return;
        vclock_ += deltaMs / 1000.0;
        for (int v = 0; v < kVoiceTotal; ++v)
            if (vinfo[v].active && !vinfo[v].loop && vclock_ >= vinfo[v].endAt) endVoice(v, "end");
    }
    bool voiceIsPlaying(int v) const { return initialized && v >= 0 && v < kVoiceTotal && vinfo[v].active; }
    const std::string& voiceFile(int v) const { static const std::string none; return (v >= 0 && v < kVoiceTotal) ? vinfo[v].file : none; }
    void endVoice(int v, const char* why) {
        if (v < 0 || v >= kVoiceTotal) return;
        if (vinfo[v].active) audioLog().line("%s v=%d file=%s", why, v, vinfo[v].file.c_str());
        vinfo[v].active = false;
        if (v < state.voiceCount && state.voices[v].state != VoiceState::Stopped) state.stopVoice(v);
    }
    void voiceStop(int v) { if (initialized && v >= 0 && v < kVoiceTotal) endVoice(v, "stop"); }
    void stopVoice(int slot) {
        if (slot >= 0 && slot < kVoiceTotal) voiceStop(slot);
        else state.stopVoice(slot);
    }
    void stopAll() { for (int v = 0; v < kVoiceTotal; ++v) voiceStop(v); state.stopAll(); }
    void voiceSetGain(int v, float gain) {
        if (!initialized || v < 0 || v >= kVoiceTotal) return;
        vinfo[v].gain = gain;
        if (v < state.voiceCount) state.voices[v].gain = gain;
        if (audioLog().level >= 2 && vinfo[v].active) audioLog().line("gain v=%d g=%.3f", v, static_cast<double>(gain));
    }
    void voiceSetPitch(int v, float pitch) {
        if (!initialized || v < 0 || v >= kVoiceTotal) return;
        vinfo[v].pitch = pitch;
        if (audioLog().level >= 2 && vinfo[v].active) audioLog().line("pitch v=%d p=%.3f", v, static_cast<double>(pitch));
    }
    void voiceSetPan(int v, float pan) {
        if (!initialized || v < 0 || v >= kVoiceTotal) return;
        vinfo[v].pan = pan;
        if (audioLog().level >= 2 && vinfo[v].active) audioLog().line("pan v=%d p=%.3f", v, static_cast<double>(pan));
    }
    void setVoiceGain(int voiceSlot, float gain) { voiceSetGain(voiceSlot, gain); }
    void setBgmVolume(int volume) { state.setBgmVolume(volume); }
    void playStationAnnounce(int stationId) { state.playStationAnnounce(stationId); }
    int playSe(uint32_t seId, float gain = 1.0f) { return state.playSe(seId, gain); }
    int playBgm(uint32_t bgmId, float gain = 1.0f, bool looping = true) { return state.playBgm(bgmId, gain, looping); }

    static double pcmSeconds(const DecodedSound& snd) {
        const uint64_t bytesPerFrame = static_cast<uint64_t>(snd.channels ? snd.channels : 1) * ((snd.bits ? snd.bits : 16) / 8);
        return snd.rate ? static_cast<double>(snd.pcm.size() / bytesPerFrame) / snd.rate : 0.0;
    }
    static std::string baseName(const std::string& p) {
        const size_t s = p.find_last_of("/\\");
        return s == std::string::npos ? p : p.substr(s + 1);
    }
    bool startVoice(int v, const std::string& tag, double dur, float gain, bool loop) {
        if (vinfo[v].active) endVoice(v, "cut");
        vinfo[v].file = tag;
        vinfo[v].loop = loop;
        vinfo[v].active = true;
        vinfo[v].gain = gain;
        vinfo[v].pitch = 1.0f;
        vinfo[v].pan = 0.0f;
        vinfo[v].dur = dur;
        vinfo[v].endAt = vclock_ + dur;
        audioLog().line("play v=%d file=%s gain=%.3f loop=%d dur=%.3f", v, tag.c_str(), static_cast<double>(gain), loop ? 1 : 0, dur);
        if (v < state.voiceCount) {
            state.voices[v].state = VoiceState::Playing;
            state.voices[v].gain = gain;
            state.voices[v].looping = loop;
        }
        return true;
    }
    // No OpenAL backend: the pipeline still validates that the asset loads and decodes; playback is silent (duration is cached per file).
    bool voicePlayFile(int v, const std::string& path, float gain, bool loop) {
        if (!initialized || v < 0 || v >= kVoiceTotal) return false;
        auto it = durCache_.find(path);
        if (it == durCache_.end()) {
            const DecodedSound snd = decodeSoundFile(path);
            it = durCache_.emplace(path, snd.ok ? pcmSeconds(snd) : 0.0).first;
            if (!snd.ok) it->second = -1.0;
        }
        if (it->second < 0.0) return false;
        return startVoice(v, baseName(path), it->second, gain, loop);
    }
    // Legacy call sites (main.cpp's Voice%04d announcement / tone / chime plays) name the voice slots 2, 3 and 1: those are announcement
    // voices, not SE pool voices, so they are mapped onto the PCM-side voices and can never cut a SeMan pool voice.
    static int legacySlot(int slot) { return slot == 2 ? kPcmVoice : slot == 3 ? kToneVoice : slot == 1 ? kChimeVoice : slot; }
    bool playAsnFile(const std::string& path, int voiceSlot, float gain = 1.0f, bool loop = false) {
        return voicePlayFile(legacySlot(voiceSlot), path, gain, loop);
    }
    bool playDecodedSound(const DecodedSound& snd, int voiceSlot, float gain = 1.0f, bool loop = false, const char* tag = "<decoded>") {
        if (!initialized || voiceSlot < 0 || voiceSlot >= kVoiceTotal || !snd.ok) return false;
        return startVoice(voiceSlot, tag, pcmSeconds(snd), gain, loop);
    }
    int playSeFromDisk(const std::string&, int id, int code, int = -1, char = 0, float gain = 1.0f) {
        int slot = state.playSe(static_cast<uint32_t>(id * 1000 + code), gain);
        if (slot >= 0) state.stopVoice(slot);
        return slot;
    }
};
#endif

}  // namespace dgf
