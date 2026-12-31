// bgm.h — real BGM/SE playback (original Bgm* API bound to the OpenAL mixer).
// Spec: BLOCK_K_SOUND.md (BGM API), BLOCK_A_PLATFORM.md (optiondata volume
// cluster: +0x24 BGM on a 0..0x4000 scale, default 0x3000).
//
// Ports of the original functions (bound to the platform mixer registered by
// main.cpp via audioMount):
//   BgmPlay(id, loop)      0x201965 — stop the previous BGM voice, reset the
//      SE master volume (SeManResetChangeMasterVolume + SetMasterVolume
//      0x3fff/0x3fff), PcmStop() announcements, load "Bgm%04d.asn", play with
//      the loop flag, gain = optiondata.bgmVolume * 6.103888e-05 (1/16384;
//      default 0x3000 → 0.75).
//   BgmStop()              0x201a21 — ALVoice::Stop(&BgmVoice) only.
//   BgmSetVolume(l, r)     0x201a2d — gain = ((l+r)/2) * 6.103888e-05 on the
//      BGM voice (14-bit pair scale, like the SE master 0x3fff).
//   getBgmVolume()         0x201821 — returns optiondata.bgmVolume (ushort).
//   The SE path is sound/seman.h (SePlay / MytrainPlay / playSeG ... on the 24-voice pool, asset names per DALPlaySound 0x20ab60).
#pragma once

#include "../gamelogic/game_loop.h"     // nativeGameSession (optiondata)
#include "../platform/sdl2_audio.h"
#include <cstdio>
#include <future>
#include <string>

namespace dgf {
namespace bgmimpl {

inline OpenALMixer* g_mixer = nullptr;
inline std::string g_dataRoot;
inline int   g_bgmId = -1;          // current BGM id mirror
inline int   g_bgmSlot = -1;        // BGM voice slot (-1 = none)
inline bool  g_bgmPlaying = false;
inline bool  g_bgmLoop = false;
inline int   g_seMasterL = 0x3fff;  // SeMan master volume mirrors
inline int   g_seMasterR = 0x3fff;
inline int   g_announceSlot = -1;   // PcmStop target (announcement voice: PcmVoice, outside the SE pool)
// BgmPrefetch: the BGM that BgmPlay will start next, decoded on a worker thread (host-only: the original streams the BGM through ALVoice).
inline std::future<DecodedSound> g_prefetch;
inline int   g_prefetchId = -1;

}  // namespace bgmimpl

// Register the platform mixer + asset root (main.cpp, after mixer init).
inline void audioMount(OpenALMixer* mixer, const std::string& dataRoot) {
    bgmimpl::g_mixer = mixer;
    bgmimpl::g_dataRoot = dataRoot;
    seman::bind(mixer, dataRoot);
    bgmimpl::g_bgmSlot = -1;
    bgmimpl::g_bgmPlaying = false;
    bgmimpl::g_announceSlot = mixer ? OpenALMixer::kPcmVoice : -1;
}

// Decodes "Bgm%04d.asn" on a worker thread so that the BgmPlay(id) that follows does not decode the whole file on the main thread (the
// departure BGM, 2.3 MB of Ogg Vorbis, took ~190 ms there: the hitch at the first movement). The original starts the BGM as a stream
// (BgmPlay 0x201965 -> ALVoice::Play) and decodes on the sound side; the decoded PCM is the same either way. A BgmPlay for another id (or
// a failed decode) takes the synchronous path as before.
inline void BgmPrefetch(int id) {
    using namespace bgmimpl;
    if (!g_mixer) return;
    if (g_prefetch.valid()) g_prefetch.wait();   // a previous prefetch that was never played
    char name[64];
    std::snprintf(name, sizeof(name), "Bgm%04d.asn", id);
    g_prefetchId = id;
    g_prefetch = std::async(std::launch::async, [path = g_dataRoot + "/" + name]() { return decodeAsnToPcm(path); });
}

// 0x201965 BgmPlay(int id, int loop)
inline void BgmPlay(int id, int loop) {
    using namespace bgmimpl;
    if (g_mixer) {
        g_mixer->voiceStop(OpenALMixer::kBgmVoice);  // ALVoice::Stop(&BgmVoice): the BGM voice is outside the 24-voice SE pool
        // SeManResetChangeMasterVolume + SeManSetMasterVolume(0x3fff, 0x3fff)
        g_mixer->state.bgmSuppressed = false;
    }
    g_seMasterL = g_seMasterR = 0x3fff;
    if (g_mixer) {  // PcmStop()
        g_mixer->voiceStop(OpenALMixer::kPcmVoice);
    }

    g_bgmId = id;
    g_bgmLoop = loop != 0;
    uint16_t optVol = 0;
    if (GameState* s = nativeGameSession()) optVol = s->save.options.bgmVolume;
    const float gain = static_cast<float>(optVol) * 6.103888e-05f;  // 0x3000 → .75

    char name[64];
    std::snprintf(name, sizeof(name), "Bgm%04d.asn", id);
    g_bgmPlaying = false;
    if (g_mixer) {
        const int slot = OpenALMixer::kBgmVoice;
        bool ok;
        if (g_prefetch.valid() && g_prefetchId == id) {
            ok = g_mixer->playDecodedSound(g_prefetch.get(), slot, gain, g_bgmLoop, name);
            g_prefetchId = -1;
        } else {
            ok = g_mixer->playDecodedSound(decodeAsnToPcm(g_dataRoot + "/" + name), slot, gain, g_bgmLoop, name);
        }
        g_bgmSlot = ok ? slot : -1;
        g_bgmPlaying = ok;
    } else {
        g_bgmPlaying = true;  // headless policy state (no platform mixer)
    }
    printf("BGM: %s %s (%s, loop=%d, gain=%.2f)\n", name,
           g_bgmPlaying ? "playing" : "no asset",
           g_mixer ? "openal" : "headless", loop, static_cast<double>(gain));
}

// 0x201a21 BgmStop()
inline void BgmStop() {
    using namespace bgmimpl;
    if (g_mixer) g_mixer->voiceStop(OpenALMixer::kBgmVoice);
    g_bgmPlaying = false;
    g_bgmSlot = -1;
}

// 0x201a2d BgmSetVolume(int left, int right) — 14-bit gain pair on the BGM voice.
inline void BgmSetVolume(int left, int right) {
    using namespace bgmimpl;
    const float gain = static_cast<float>((left + right) / 2) * 6.103888e-05f;
    if (g_mixer) g_mixer->voiceSetGain(OpenALMixer::kBgmVoice, gain);
}

// 0x201821 getBgmVolume() — optiondata.bgmVolume (ushort, 0..0x4000 scale).
inline unsigned short getBgmVolume() {
    if (GameState* s = nativeGameSession()) return s->save.options.bgmVolume;
    return 0;
}

// Announcement voice slot registration (PcmStop target for BgmPlay).
inline void audioSetAnnounceSlot(int slot) { bgmimpl::g_announceSlot = slot; }

}  // namespace dgf
