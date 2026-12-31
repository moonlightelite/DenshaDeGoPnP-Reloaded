// src/video/movie.h — VIDEO subsystem (movie playback + library sort).
//
// Byte-exact port of the movie subsystem from the Densha de Go ARM binary
// (Ghidra program `dgf` + BinaryNinja `dgf.bndb`, both consulted):
//
//   moviePlay      @ 0x2001f4 (272B) — the main movie playback routine.
//   movietbl       @ 0x430208 (26 × 12B) — [id, volume, x] per movie.
//   movienametbl   @ 0x430340 (26 × 8B)  — [name ptr, audio ptr] per movie.
//   DAT_0043020c   = movietbl + 4 — the volume field (every 3rd int).
//   demoPlayer     @ 0x7583c0 — the XPlayer instance the wrappers drive.
//   Video wrappers  0x19414c InitVideo / 0x194158 SetSourceAndPlay /
//                    0x194198 IsPlayVideo / StopVideo / 0x194174 DestroyVideo.
//
// The library-position lookup (movie_libPlay @ 0x2001a5) lives in
// native_ports.h (it needs the session's libraryMoviesort / movieFileno
// bindable pointers); it forwards to video::moviePlay below.
//
// Video/audio are DEAD in the clean-room build (no .asn / .mp4 assets), so
// the wrappers drive the clean-room VideoPlayer state machine (which
// completes on the next update()) and the ALSound seam (s_soundCreateTry)
// is null-guarded. The CONTROL FLOW is byte-exact: the 26-entry ID scan,
// the volume lookup, the "/root/Data/" + name path, IntStop(), the
// ((vol*bgmVol)/0x3fff) * 6.103888e-05 gain, the IsPlayVideo/ALYield/
// getMenuInKey(0)&0x820 skip loop, and the Stop/Destroy teardown.
#pragma once

#include <cstdint>
#include <cstring>

#include "../gamelogic/core_types.h"  // nativeGameSession (GameState*)
#include "../gamelogic/game_loop.h"  // GameState (soundFadeTarget, mninkey)
#include "../assets/cd_file_table.h"  // cdDataRoot(): the runtime data root (the original's "/root/Data")
#include "../sound/sound.h"  // VideoPlayer (the demoPlayer state machine)
#include "../sound/bgm.h"  // getBgmVolume (0x201821)
#include "../graphics/al_sound.h"  // ALSoundImp / ALSoundPlayerImp / s_soundCreateTry
#include "../engine/task_scheduler.h"  // alYield (ALYield_)

namespace dgf {
namespace video {

// ── movietbl @ 0x430208: 26 entries × 12 bytes [id, volume, x] ──────────
// The 26 movie IDs are 0xd67..0xd7f plus 0xd81 (0xd80 skipped). All volumes
// are 0x3fff except id 0xd7f (0x2fff); all x fields are 1 except id 0xd7f (0).
struct MovieEntry {
    int id;
    int volume;  // DAT_0043020c[i*3] — the gain numerator scale (0..0x3fff)
    int x;
};
constexpr MovieEntry kMovieTbl[26] = {
    {0xd67, 0x3fff, 1}, {0xd68, 0x3fff, 1}, {0xd69, 0x3fff, 1}, {0xd6a, 0x3fff, 1},
    {0xd6b, 0x3fff, 1}, {0xd6c, 0x3fff, 1}, {0xd6d, 0x3fff, 1}, {0xd6e, 0x3fff, 1},
    {0xd6f, 0x3fff, 1}, {0xd70, 0x3fff, 1}, {0xd71, 0x3fff, 1}, {0xd72, 0x3fff, 1},
    {0xd73, 0x3fff, 1}, {0xd74, 0x3fff, 1}, {0xd75, 0x3fff, 1}, {0xd76, 0x3fff, 1},
    {0xd77, 0x3fff, 1}, {0xd78, 0x3fff, 1}, {0xd79, 0x3fff, 1}, {0xd7a, 0x3fff, 1},
    {0xd7b, 0x3fff, 1}, {0xd7c, 0x3fff, 1}, {0xd7d, 0x3fff, 1}, {0xd7e, 0x3fff, 1},
    {0xd7f, 0x2fff, 0}, {0xd81, 0x3fff, 1},
};

// ── movienametbl @ 0x430340: 26 entries × 8 bytes [name, audio] ─────────
// Entries 7 (id 0xd6e) and 24 (id 0xd7f) are NULL (moviePlay returns early —
// no name to build a path from). Several audio slots share a .asn (entries
// 1/2 → ED_103_2.asn, 12/17 → ED_485.asn).
struct MovieName {
    const char* name;  // .mp4 (the video source)
    const char* audio;  // .asn (the audio track; may be shared or null)
};
constexpr MovieName kMovieNameTbl[26] = {
    {"East_OP_Take2_1280.mp4", "East_OP_Take2_1280.asn"},  // 0
    {"ED_103_1.mp4",           "ED_103_2.asn"},            // 1
    {"ED_103_2.mp4",           "ED_103_2.asn"},            // 2
    {"ED_103E.mp4",            "ED_103E.asn"},             // 3
    {"ED_201205.mp4",          "ED_201205.asn"},           // 4
    {"ED_201E.mp4",            "ED_201E.asn"},             // 5
    {"ED_205E.mp4",            "ED_205E.asn"},             // 6
    {nullptr,                  nullptr},                   // 7  (NULL)
    {"ED_221.mp4",             "ED_221.asn"},              // 8
    {"ED_221loop.mp4",         "ED_221loop.asn"},          // 9
    {"ED_223_0.mp4",           "ED_223_0.asn"},            // 10
    {"ED_223_2000.mp4",        "ED_223_2000.asn"},         // 11
    {"ED_485.mp4",             "ED_485.asn"},              // 12
    {"ED_583.mp4",             "ED_583.asn"},              // 13
    {"ED_681683.mp4",          "ED_681683.asn"},           // 14
    {"ED_DC181.mp4",           "ED_DC181.asn"},            // 15
    {"ED_E231_500_2.mp4",      "ED_E231_500.asn"},         // 16
    {"ED_E257.mp4",            "ED_485.asn"},              // 17
    {"ED_E351.mp4",            "ED_E351.asn"},             // 18
    {"ED_eastexp.mp4",         "ED_eastexp.asn"},          // 19
    {"ED_eastlocal.mp4",       "ED_eastlocal.asn"},        // 20
    {"ED_EF66.mp4",            "ED_EF66.asn"},             // 21
    {"ED_EF81.mp4",            "ED_EF81.asn"},             // 22
    {"WestOP_Take2_1280.mp4",  "WestOP_Take2_1280.asn"},   // 23
    {nullptr,                  nullptr},                   // 24 (NULL)
    {"staffroll_1127.mp4",     "staffroll.asn"},           // 25
};

// ── library_moviesort @ 0x60df70: 23 entries + terminal 0 ───────────────
// Maps a library position to a sort index (a permutation of 2..24; 1 and 25
// are absent). The host binds nativeGameSession()->libraryMoviesort to this
// array; movie_libPlay (native_ports.h) reads it. Exposed here so the host
// (and the test) can bind the byte-exact data.
constexpr int kLibraryMoviesort[24] = {
    23, 24, 16, 15, 18, 17, 19, 22, 20, 21, 6, 7, 4,
    5, 2, 8, 3, 10, 9, 14, 13, 11, 12, 0,
};

// ── The demoPlayer (0x7583c0): the XPlayer instance ─────────────────────
// The clean-room VideoPlayer (sound.h) is the re-abstracted XPlayer: a state
// machine (idle → preparing → playing → complete) that completes on the next
// update() (no video assets in the clean-room build).
inline VideoPlayer& demoPlayer() {
    static VideoPlayer p;
    return p;
}

// ── Video wrappers (drive demoPlayer) ───────────────────────────────────
// InitVideo          0x19414c — reset the XPlayer (create a fresh instance).
// SetSourceAndPlay   0x194158 — set the source path + start playback.
// IsPlayVideo        0x194198 — demoPlayer state 3 (playing) ? 1 : 0.
// StopVideo          — stop playback (reset the state).
// DestroyVideo       0x194174 — destroy the XPlayer instance.
inline void InitVideo() { demoPlayer().create(); }
inline void SetSourceAndPlay(const char* path) {
    demoPlayer().setDataSourceUrl(path);
    demoPlayer().start();
}
inline int IsPlayVideo() { return demoPlayer().isPlaying() ? 1 : 0; }
inline void StopVideo() { demoPlayer().reset(); }
inline void DestroyVideo() { demoPlayer().destroy(); }

// ── moviePlay @ 0x2001f4 (272B), byte-exact ─────────────────────────────
// Find the movie ID in kMovieTbl (26 × 12B scan), look up the volume
// (DAT_0043020c[i*3]) and the name/audio (kMovieNameTbl[i]), build the
// "/root/Data/" + name path, IntStop(), create + play the audio track with
// gain = ((vol*bgmVol)/0x3fff) * 6.103888e-05, then play the video and yield
// until it completes or getMenuInKey(0)&0x820 (skip), then Stop/Destroy.
inline void moviePlay(int param_1) {
    // 26-entry ID scan (0x1a = 26). The original increments the byte offset
    // by 0xC per entry; we index the table directly (same scan, same bound).
    int i = 0;
    for (; i != 0x1a; ++i) {
        if (kMovieTbl[i].id == param_1) break;
    }
    if (i == 0x1a) return;  // no matching movie ID
    const int volume = kMovieTbl[i].volume;  // DAT_0043020c[i*3]
    const char* name = kMovieNameTbl[i].name;
    if (name == nullptr) return;  // NULL name (entries 7/24) → no path
    const char* audio = kMovieNameTbl[i].audio;

    // "/root/Data/" + name in the original; the port resolves the file against the runtime data root (-data, /data in
    // the browser) instead.
    char path[260];
    std::snprintf(path, sizeof path, "%s/%s", cdDataRoot().c_str(), name);

    // IntStop() (0x200ef9? no — the inline seam): master-volume fade target 0x3fff.
    if (auto* s = nativeGameSession()) s->soundFadeTarget = 0x3fff;

    // Audio track: create the .asn sound, play it with the computed gain.
    uint32_t voice = 0;
    if (audio != nullptr) {
        gfx::al::ALSoundImp* snd =
            gfx::al::s_soundCreateTry ? gfx::al::s_soundCreateTry(audio, 0) : nullptr;
        if (snd != nullptr) {
            gfx::al::ALSoundPlayerImp* player = snd->getPlayer();
            const unsigned short bgmVol = getBgmVolume();
            const float gain =
                static_cast<float>(volume * static_cast<int>(bgmVol) / 0x3fff) * 6.103888e-05f;
            voice = player->play(snd, gain, 0.0f);
        }
    }

    // Video: init → set source + play → yield until complete or skip key.
    InitVideo();
    SetSourceAndPlay(path);
    do {
        if (IsPlayVideo() == 0) break;  // completed → fall through to Destroy
        engine::alYield(0);
        const int key = nativeGameSession() ? nativeGameSession()->mninkey[0] : 0;
        if (key & 0x820) break;  // start/cancel skip
    } while (true);
    StopVideo();
    DestroyVideo();
    (void)voice;  // ALVoice::Stop(&voice) — no-op in the clean-room (voice is a token)
}

}  // namespace video
}  // namespace dgf
