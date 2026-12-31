// src/graphics/dal_sound.h — DALPlaySound (the game's one-call sound playback).
//
// Source of truth: Ghidra program `dgf` — `DALPlaySound` @ 0x20ab60
// (fully decompiled, 180 instructions). The game calls it with (type, id,
// loop, volL, volR) and it resolves the .asn sound file name through a
// 3-stage cascade, loads it, computes the stereo gain + pan, plays it, and
// returns the voice token.
//
// THE NAME CASCADE (verified against the disassembly + .rodata):
//   1. if (type == 0 && engine != -1):
//        e = engine;
//        if (id == 100 && e in {5,7,8,0xb,0xd,0xe,0x11,0x12}) e = 6;
//        name = "SeTrain%02d%03d.asn" (e, id);            // 0x4307c0
//        if (CreateTry(name) succeeds) -> play.
//   2. name = "Se%d%03d.asn" (type, id);                  // 0x4307b0
//      if (CreateTry(name) succeeds) -> play.
//   3. jt = *(int*)(getGameStatus() + 0x338);             // judgment type
//      off = (id >= 0xb7) ? 100*jt : 0;
//      name = "Se%d%c%03d.asn" (type, driver[jt], id+off); // 0x4307d4
//      driver = {'A','B','D','E',0,0,0,0}                  // 0x4307a8
//      if (CreateTry(name) fails) -> return 0.
//
// THE PLAY (after a successful load):
//   gain = (volL + volR) * 3.051944e-05   (== (volL+volR) / 32768)
//   voice = player->play(sound, gain, 0.0)
//   pan  = (volL == volR) ? 0.0 : (volR - volL) / (volL + volR)
//   player->setPan(pan)
//   if (loop) player->setLooping(true)          (the original's loop vtable setup)
//   sound->start()                               (the original's imp trigger)
//   return voice
//
// 64-bit hybrid re-implementation: the cascade / gain / pan are reproduced
// exactly; the .asn loader (CreateTry) and the two game queries (GetEngineType,
// getGameStatus) are seams the host binds. The `driver` table is the original's
// literal 8 bytes at 0x4307a8.
#pragma once

#include <cstdint>
#include <cstdio>
#include <cstring>

#include "al_sound.h"
#include "al_system.h"

namespace dgf {
namespace gfx {

// The original's `DALPlaySound::driver` table (0x4307a8, 8 bytes): the
// judgment-type variant letter — {A, B, D, E, 0, 0, 0, 0} (note: no 'C').
inline const char driverLetters[8] = {'A', 'B', 'D', 'E', 0, 0, 0, 0};

// Game-query seams (the host binds the real implementations; the test binds
// fixtures). Unbound => the engine type reads as -1 (skip the SeTrain path)
// and the game status is null (skip the judgment-variant path).
inline int (*s_getEngineType)() = nullptr;


// ── DALPlaySound (0x20ab60) ──────────────────────────────────────────────────
// Resolves the .asn name through the 3-stage cascade, loads it, computes the
// gain + pan, plays it, and returns the voice token (0 on failure).
inline uint32_t DALPlaySound(uint32_t type, uint32_t id, bool loop,
                             uint32_t volL, uint32_t volR) {
    char name[260];
    std::memset(name, 0, sizeof(name));

    const int engine = s_getEngineType ? s_getEngineType() : -1;
    al::ALSoundImp* sound = nullptr;

    // Stage 1: the per-engine train sound (type 0 only, engine resolved).
    if (type == 0 && engine != -1) {
        int e = engine;
        if (id == 100 && (e == 5 || e == 7 || e == 8 || e == 0xb || e == 0xd ||
                          e == 0xe || e == 0x11 || e == 0x12)) {
            e = 6;
        }
        std::snprintf(name, sizeof(name), "SeTrain%02d%03d.asn", e, id);
        if (al::s_soundCreateTry) sound = al::s_soundCreateTry(name, 0xffffffffu);
    }

    // Stage 2: the generic sound.
    if (!sound) {
        std::snprintf(name, sizeof(name), "Se%d%03d.asn", type, id);
        if (al::s_soundCreateTry) sound = al::s_soundCreateTry(name, 0xffffffffu);
    }

    // Stage 3: the judgment-type variant (offset for id >= 0xb7).
    if (!sound) {
        int* gs = s_getGameStatus ? s_getGameStatus() : nullptr;
        if (gs) {
            const int jt = *(int*)((char*)gs + 0x338);
            const uint32_t off = (id >= 0xb7) ? (uint32_t)(100 * jt) : 0u;
            // The original reads driver[jt] with no bounds check (the table is
            // the 8 bytes at 0x4307a8, the .rodata strings start right after).
            // Guard the realistic range (0..7 -> A/B/D/E/NUL); out-of-range
            // judgment types emit no letter.
            const char letter =
                (jt >= 0 && jt < 8) ? driverLetters[jt] : (char)0;
            std::snprintf(name, sizeof(name), "Se%d%c%03d.asn", type, letter,
                          id + off);
            if (al::s_soundCreateTry)
                sound = al::s_soundCreateTry(name, 0xffffffffu);
        }
        if (!sound) return 0;
    }

    // The play: gain + pan + (loop) + trigger.
    al::ALSoundPlayerImp* player = sound->getPlayer();
    const float gain = (float)(volL + volR) * 3.051944e-05f;  // /32768
    const uint32_t voice = player->play(sound, gain, 0.0f);
    float pan = 0.0f;
    if (volL != volR) pan = (float)(volR - volL) / (float)(volL + volR);
    player->setPan(pan);
    if (loop) player->setLooping(true);
    sound->start();
    return voice;
}

}  // namespace gfx
}  // namespace dgf
