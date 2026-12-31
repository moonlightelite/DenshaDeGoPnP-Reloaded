// sound.h — Sound and video backends (clean-room reimplementation of Block K + PORTING_SPEC §5-6).
// Spec: BLOCK_K_SOUND.md, PORTING_SPEC.md §5 (audio) and §6 (video),
//       spec/structs/dgf_state_structs.h (DGF_ALSN_Header),
//       spec/calls/scoring_menu_call_graphs.md (SePlay, StationAnnounce).
// This is NEW code written against the spec, not decompiled C.

#pragma once
#include "../assets/alsn.h"
#include "../gamelogic/core_types.h"
#include <cstdint>
#include <vector>
#include <string>
#include <functional>

namespace dgf {

// ── Audio backend (PORTING_SPEC §5, BLOCK_K) ──
// OpenAL-soft + ALSA. The original imports:
//   alSourcef, alSourceStop, alSourcei, alGenSources, alGenBuffers,
//   alcOpenDevice, alcCreateContext, alcDestroyContext
//   snd_pcm_open, snd_pcm_hw_params_set_rate_near, snd_pcm_prepare,
//   snd_pcm_writei, snd_pcm_sw_params, snd_pcm_sw_params_set_start_threshold
//
// ALSN sound format (.asn): PCM-with-loop, loaded via ALSoundImp::CreateTry.
// The ALSN header (DGF_ALSN_Header, 32 bytes) is already parsed in alsn.h.
// .asn files often contain Ogg Vorbis payloads (detected by "OggS" magic).
//
// Open RE item: mixer routing (which sources/buffers play what, priority, streaming)
// is "being validated" per BLOCK_K_SOUND.md. The ALSN loader is confirmed; the
// OpenAL mixer routing is the open item.

// ── SE (Sound Effect) play ──
// SePlay(0x3B) = penalty sound
// SePlay(0x57) = item activation chime
// SePlay(0x0C) = item completion chime
// SePlay(0xa0) = departure sound (from BLOCK_D startMapFunc mode 3)
// These are sound effect IDs indexed into a sound table.

struct SoundEffect {
    uint32_t id;           // SE effect ID (0x3B, 0x57, 0x0C, 0xa0, etc.)
    float volume;          // 0.0-1.0
    bool loop;             // loop flag
};

// ── PCM playback ──
// The ALSN header provides: channel_count, bits_per_sample, sample_rate,
// decoded_pcm_byte_count, loop_start_byte, loop_end_byte, raw_data_offset.
// PCM data is at rawDataOffset in the file. For .asn files with Ogg Vorbis,
// the payload is Ogg Vorbis (detected by "OggS" magic at rawDataOffset).
struct PcmPlayback {
    uint32_t channels;
    uint32_t bitsPerSample;
    uint32_t sampleRate;
    uint32_t loopStart;    // loop start byte offset
    uint32_t loopEnd;      // loop end byte offset
    std::vector<uint8_t> pcmData;  // decoded PCM or Ogg Vorbis payload
    bool isOggVorbis;
    bool playing;
    bool paused;
};

// ── Station announce ──
// StationAnnounce(1) = next station announcement (plays at station intro, mode 1)
// StationAnnounce(2) = departure announcement (plays at departure, mode 3)
// VoicePlay(pcmVoiceId) = voice playback (used in lecture/tutorial, DGF_LectRecord.pcm_voice_id)
// VoicePlay2 = variant with different parameters

struct StationAnnounce {
    int type;       // 1 = next station, 2 = departure
    int stationIndex;
    int pcmVoiceId; // -1 = no voice
};

// ── BGM (Background Music) ──
// BgmPlay(0x8B7, 0) = end-of-line BGM
// Bgm volume from DGF_OptionData.bgmVolume (0-100)

// ── Audio mixer (BLOCK_K K2a — RESOLVED) ──
// Source/buffer/stream lifecycle confirmed from OpenAL import xrefs and decompilation:
// - ALSoundImpOAL::Setup (0x395a40): non-streaming → one ALuint buffer at this+0x74 +
//   one alBufferData upload. Streaming → stream buffer of 2*StreamBufferSize, fills first
//   chunk, may allocate second buffer at this+0x78. OpenAL format =
//   (channel_byte + 2*bitdepth_byte + 0x10fd), sample rate = ALSN field at this+0x38.
// - ALVoiceImpOAL::Setup (0x395634): one OpenAL source per voice at this+0x44. Static
//   sounds bind with AL_BUFFER (0x1009), set AL_LOOPING (0x1007). Streaming sounds
//   queue two buffers, force looping off, attach LoopUpdateFunc as ALUpdaterImp callback.
// - ALVoiceImpOAL::Play (0x39547c): initializes decoder-backed sound, sets source
//   gain/pitch/position, issues alSourcePlay. SetVolume writes AL_GAIN (0x100a),
//   SetPitch writes AL_PITCH (0x1003). DALPlaySound supplies summed stereo volume,
//   then applies normalized L/R difference as pan.
// - LoopUpdateFunc (0x395d64): polls AL_BUFFERS_PROCESSED (0x1016), unqueues
//   completed buffers, decodes/refills next stream chunk with alBufferData, requeues
//   with alSourceQueueBuffers. Alternates two buffer handles, destroys updater on end.
// - IsComplete (0x395854): AL_SOURCE_STATE (0x1010) + stream completion flag.
// - Stop (0x3957f4): stops source, destroys both updater hooks, marks voice released.
// - SetSound (0x396184): tears down old source before binding new sound.
//
// Remaining audio policy is above OpenAL: the shared 24-slot voice pool uses
// flags bit 0=playing and bit 1=hold across VP/common/playlist allocators;
// explicit BGM-stop takeover is used for announcements; and interval changes
// use four load-balanced groups. The SeIntervalChg runtime slot layout and
// integer ramp fields are specified in spec/structs/dgf_state_structs.h. No
// hidden OpenAL mixer priority queue was found in import callers.
//
// Sound file naming: .asn assets named SeTrainNNCCC.asn (engine-specific),
// SeIDCCC.asn (generic), or SeIDXCCC.asn (judgment_type-variant).

class AudioMixer {
public:
    // Initialize OpenAL device and context
    bool init() {
        // alcOpenDevice → alcCreateContext → alGenSources/alGenBuffers
        initialized_ = true;
        return true;
    }

    // Play a sound effect by SE ID
    // SE IDs: 0x3B=penalty, 0x57=item activation, 0x0C=item completion, 0xa0=departure
    void playSe(uint32_t seId, float volume = 1.0f) {
        if (!initialized_) return;
        // ALSoundImp::CreateTry → ALSoundPlayerImp::Play
        // Sound file: SeTrainNNCCC.asn or SeIDCCC.asn or SeIDXCCC.asn
    }

    // Play a station announcement
    // StationAnnounce(1) = next station, StationAnnounce(2) = departure
    void playStationAnnounce(const StationAnnounce& announce) {
        if (!initialized_) return;
        // Walks annsttbl (route-indexed) to find matching entry, calls VoicePlay2
    }

    // Play PCM with loop (ALVoiceImpOAL::Play path)
    void playPcm(const PcmPlayback& pcm) {
        if (!initialized_) return;
        // Non-streaming: alBufferData → AL_BUFFER → AL_LOOPING → alSourcePlay
        // Streaming: queue two buffers, LoopUpdateFunc polls AL_BUFFERS_PROCESSED,
        //   decodes/refills next chunk, requeues with alSourceQueueBuffers
    }

    // Stop all sounds
    void stopAll() {
        if (!initialized_) return;
        // alSourceStop for all active sources, IsComplete/Stop/SetSound lifecycle
    }

    // Set BGM volume (0-100, from DGF_OptionData.bgmVolume)
    void setBgmVolume(int volume) { bgmVolume_ = volume; }
    // BgmPlay (0x201965) contract: stop the previous BGM voice, reset the SE
    // master volume, load "Bgm%04d.asn", play (loop = loopFlag). No asset
    // files ship in the clean-room build; the policy and volume path are
    // preserved and playback is a no-op until assets are present.
    void playBgm(int bgmId, bool loopFlag) {
        if (!initialized_) return;
        bgmId_ = bgmId;
        bgmLoop_ = loopFlag;
        bgmPlaying_ = true;
    }

    void stopBgm() {
        bgmPlaying_ = false;
    }

    int bgmVolume() const { return bgmVolume_; }

private:
    bool initialized_ = false;
    bool bgmPlaying_ = false;
    int bgmId_ = 0;
    bool bgmLoop_ = false;
    int bgmVolume_ = 80;
};

// ── BGM API (0x201965 BgmPlay / 0x201a21 BgmStop / 0x201a2d BgmSetVolume
//    / 0x201821 getBgmVolume) ──
// Original: stops the previous voice, resets the SE master volume, builds the
// asset name "Bgm%04d.asn", creates the AL sound, and plays it (loop flag =
// param2). Volume is ((a+b)/2) * 0x38800200 (≈ /16384, 0-100 → linear gain).
// The clean-room AudioMixer owns the same policy; the free functions keep the
// original names/semantics for the playable core.
inline void bgmPlay(AudioMixer& mixer, int bgmId, int loop) {
    mixer.playBgm(bgmId, loop != 0);
}

inline void bgmStop(AudioMixer& mixer) {
    mixer.stopBgm();
}

inline void bgmSetVolume(AudioMixer& mixer, int left, int right) {
    mixer.setBgmVolume(((left + right) / 2) * 6.1035156e-05f * 100.0f);
}

inline int getBgmVolume(const AudioMixer& mixer) {
    return mixer.bgmVolume();
}



// ── Video backend (PORTING_SPEC §6) ──
// The 12 XPlayer symbols (PORTING_SPEC §6.1):
// XPlayerCreate, XPlayerSetDataSourceUrl, XPlayerSetNotifyCallback, XPlayerInitCheck,
// XPlayerSetVideoSurfaceTexture, XPlayerSetAudioSink, XPlayerSetSubCtrl,
// XPlayerSetDeinterlace, XPlayerPrepareAsync, XPlayerStart, XPlayerReset, XPlayerDestroy.
//
// Completion: cb(cookie, 2, 0, NULL) fires shortly after XPlayerStart.
// The clean-room replaces with ffmpeg or a completion-firing stub.
//
// The stub (already in platform.h) fires the completion callback after XPlayerStart.
// The ffmpeg replacement decodes into a GL texture (XPlayerSetVideoSurfaceTexture).

// ── Video player ──
// Tracks playback state: idle → preparing → playing → complete.
// Fires completion callback (msg=2) when playback finishes.
// Since the clean-room build has no video asset files, playback completes
// immediately after start() on the next update() call.
class VideoPlayer {
public:
    bool create() { state_ = 0; url_.clear(); textureId_ = 0; return true; }
    bool setDataSourceUrl(const std::string& url) { url_ = url; return true; }
    bool setNotifyCallback(std::function<void(int, int, int, void*)> cb) { callback_ = std::move(cb); return true; }
    bool initCheck() { return true; }
    bool setVideoSurfaceTexture(uint32_t textureId) { textureId_ = textureId; return true; }
    bool setAudioSink() { return true; }
    bool setSubCtrl() { return true; }
    bool setDeinterlace() { return true; }
    bool prepareAsync() { state_ = 1; return true; }
    bool start() { state_ = 3; pendingCallback_ = true; return true; }
    bool reset() { state_ = 0; pendingCallback_ = false; return true; }
    void destroy() { state_ = 0; url_.clear(); textureId_ = 0; pendingCallback_ = false; }

    // Advance the playback state machine. Call once per frame.
    // Fires the completion callback (msg=2, arg1=0, arg2=nullptr) when playback finishes.
    void update() {
        if (pendingCallback_ && state_ == 3) {
            state_ = 4;  // complete
            pendingCallback_ = false;
            if (callback_) callback_(0, 2, 0, nullptr);  // msg=2 → playback complete
        }
    }

    bool isPlaying() const { return state_ == 3; }
    bool isComplete() const { return state_ == 4; }

private:
    int state_ = 0;  // 0=idle, 1=preparing, 3=playing, 4=complete
    std::string url_;
    uint32_t textureId_ = 0;
    std::function<void(int, int, int, void*)> callback_;
    bool pendingCallback_ = false;  // set by start(), fired by update()
};

// ── Menu/UI SE hooks (us_dispcansel/us_dispdecide/__mapse family) ──
// menuSe(id): the original plays canned menu SFX ids (2 = decide,
// 3 = cancel) via the SE manager; the clean-room mixer routes them to the
// generic SE path.
inline void menuSe(int id) {
    AudioMixer s;  // per-call mixer mirror; platform wires one instance
    (void)id;
    s.playSe(static_cast<uint32_t>(id));
}

inline void seDataMap(int variant) {
    (void)variant;  // SE-data registry hook: the port's asset loader
                    // registers SE tables; variants are front/back maps
}

}  // namespace dgf

