// pcm_voice.h - which file PlayPcmVoice (0x1a5e30) plays for a PCM code, and how long it keeps the PCM voice busy.
//
// PlayPcmVoice(code): a code in the chime map (sound/pcm_chime_tbl.h, 82 entries built by straight-line code at the first call) plays the file of its
// entry ("new_bell.wav" for the 71 bell codes 0x298..0x2b2, 0x708..0x72d, 0x939, 0xc38..0xc3c; "TITLE_CALL.wav" for 0x81b; an empty name for the placeholder
// codes 0x72e..0x735, 0x937, 0x938, which end the play at once) and, for a non-zero frame count, starts BellCountFunc 0x1a57dc (the voice is stopped
// after that many 60 Hz frames); every other code plays "Voice%04d.asn". The play goes through ALSoundImp::CreateTry (the same loader for .asn and .wav),
// and the voice gain is (PcmRVolume + PcmLVolume) * 3.05194408e-05, set by PcmSetMVol from optiondata +0x26.
#pragma once
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>
#include "../platform/sdl2_audio.h"
#include "pcm_chime_tbl.h"

namespace dgf {
namespace pcmvoice {

// The chime map lookup (std::map<short, belldata>::find); null for a plain voice code.
inline const tbl::PcmChime* chimeFor(int code) {
    for (int i = 0; i < tbl::kPcmChimeCount; ++i)
        if (tbl::kPcmChimes[i].code == code) return &tbl::kPcmChimes[i];
    return nullptr;
}

// The file PlayPcmVoice plays for `code` under `root` ("" = nothing to play: an empty chime name).
inline std::string fileFor(int code, const std::string& root) {
    if (const tbl::PcmChime* c = chimeFor(code)) return c->file[0] ? root + "/" + c->file : std::string();
    char name[64];
    std::snprintf(name, sizeof name, "Voice%04d.asn", code);
    return root + "/" + name;
}

// The number of 60 Hz frames the voice stays busy: the decoded length of the file, cut at BellCountFunc's count when the chime has one. 0 = no playable
// file (PlayPcmVoice returns 0). The decode is cached per code.
// DGF_PCM_PLAYS=<file> (lane tooling, default off; the pin of the PCM end like DGF_COMP_REPLAY / DGF_SWAY_REPLAY): the original's PCM plays of a capture, one `code frames` line per play in the order they
// started (tools/lane/cond_pins.py from the gate timeline: the rows of one play with the end flag 0 + 1, i.e. the voice's length in the capture's LOGIC ticks). A voice ends in WALL time on the
// original (OpenAL's source state, file length; ALVoiceImpOAL::IsComplete 0x395854) and a chime after its BellCountFunc frames, so a capture taken at N logic ticks per second has N / 60 of the
// cabinet's tick count; the port's model is ceil(samples * 60 / rate) (the cabinet at 60 Hz). With the pin the port plays the captured lengths and the machine that follows the end of the voice
// (the lecture's minimum display count, the door windows, the departure chain) can be compared tick for tick. A play whose code differs from the queue's next one falls back to the model.
inline int pinnedFrames(int code, bool& used) {
    static std::vector<std::pair<int, int>> plays;
    static size_t next = 0;
    static bool loaded = false;
    used = false;
    if (!loaded) {
        loaded = true;
        if (const char* path = std::getenv("DGF_PCM_PLAYS")) {
            if (FILE* f = std::fopen(path, "r")) {
                int c, n;
                while (std::fscanf(f, "%i %i", &c, &n) == 2) plays.emplace_back(c, n);
                std::fclose(f);
                std::fprintf(stderr, "[pcm-pin] %zu plays from %s\n", plays.size(), path);
            }
        }
    }
    if (next >= plays.size()) return 0;
    if (plays[next].first != code) {
        std::fprintf(stderr, "[pcm-pin] play %zu: code 0x%x asked, the capture has 0x%x: model\n", next, static_cast<unsigned>(code), static_cast<unsigned>(plays[next].first));
        return 0;
    }
    used = true;
    return plays[next++].second;
}

// The busy window of a chime that has a BellCountFunc 0x1a57dc count. Measured on the unpatched audit hold r1 for all four chimes (0x719 / 0x709 / 0x71b / 0x711): `_BgmEndFlag` stays clear for 541 / 1321 /
// 601 / 661 ROWS for the counts 540 / 1320 / 600 / 660 = count + 1, independent of the lane's rate. The file is far SHORTER than the count: new_bell.wav is 44.1 kHz stereo 16-bit, 597 306 bytes = 3.39 s =
// 204 frames at 60 Hz, and every chime count is >= 300 frames, so the original plays the bell until BellCountFunc stops it (PlayPcmVoice 0x1a5e30 plays it through CreateTry(file, -1), a looped sound;
// `_BellCnt` counts the frames, BellCountFunc stops the voice, PcmWaitFunc, an updater after PcmMan, sees the stop one tick later). The old model `min(file, count)` returned the 204 frames of the file for EVERY
// chime (hundreds of ticks short: 0x709 ended at 204 instead of 1321 rows); it was never seen because the replays pinned the windows. The port's machine (src/gamelogic/pcm_playlist.h) keeps the flag
// clear for N - 1 rows for N frames (the first PcmMan call runs on the start tick; the pinned replays reproduce the windows with N = rows + 1), so a counted chime is busy for count + 2 frames. A chime
// without a count (TITLE_CALL.wav, the empty placeholders) ends with its file. DGF_PCM_CHIME_PAD=0 restores the old min(file, count). NOTE the audio: the port's mixer plays the file once (the original loops it).
inline int chimePad() {
    static const int pad = [] { const char* e = std::getenv("DGF_PCM_CHIME_PAD"); return (e != nullptr && e[0] == '0') ? 0 : 2; }();
    return pad;
}
inline int chimeBusyFrames(int fileFrames, int bellFrames) {
    if (bellFrames > 0) {
        if (chimePad() == 0) return bellFrames < fileFrames ? bellFrames : fileFrames;   // the old model
        return bellFrames + chimePad();
    }
    return fileFrames;
}

inline int framesFor(int code, const std::string& root) {
    {
        bool used = false;
        const int pinned = pinnedFrames(code, used);
        if (used) return pinned;
    }
    static std::unordered_map<int, int> cache;
    const auto it = cache.find(code);
    if (it != cache.end()) return it->second;
    int frames = 0;
    const std::string path = fileFor(code, root);
    if (!path.empty()) {
        const DecodedSound snd = decodeSoundFile(path);
        if (snd.ok && snd.rate > 0 && snd.channels > 0 && snd.bits > 0) {
            const uint64_t samples = snd.pcm.size() / (static_cast<uint64_t>(snd.channels) * (snd.bits / 8));
            frames = static_cast<int>((samples * 60 + snd.rate - 1) / snd.rate);   // ceil(seconds * 60)
            if (const tbl::PcmChime* c = chimeFor(code))
                frames = chimeBusyFrames(frames, c->frames);                        // BellCountFunc stops the voice first (+ the updater's ticks)
        }
    }
    cache[code] = frames;
    return frames;
}

}  // namespace pcmvoice
}  // namespace dgf
