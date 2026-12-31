// gfx_dal_sound_test.cpp — Tests for DALPlaySound (src/graphics/dal_sound.h +
// al_sound.h): the byte-exact .asn name cascade (SeTrain / Se / Se%c), the
// stereo gain + pan mapping, the loop flag, and the load-failure no-op.
//
// The cascade (the decompiled 0x20ab60):
//   1. if type==0 && engine!=-1: e=engine (id==100 + e in {5,7,8,0xb,0xd,0xe,
//      0x11,0x12} -> e=6); name="SeTrain%02d%03d.asn"; load.
//   2. name="Se%d%03d.asn"; load.
//   3. jt=*(getGameStatus()+0x338); off=(id>=0xb7)?100*jt:0;
//      name="Se%d%c%03d.asn" (type, driver[jt], id+off); load (fail -> return 0).
// On a successful load: gain=(volL+volR)/32768; pan=(volL==volR)?0:(volR-volL)/
// (volL+volR); player->play; setPan; (if loop) setLooping; sound->start();
// return the voice token.
//
// The .asn loader (s_soundCreateTry) is a seam: the test binds a fixture that
// records every name tried and succeeds only for a target name, so the cascade
// order + the per-stage name format are both asserted.

#include "../src/graphics/dal_sound.h"
#include "../src/graphics/al_sound.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>

using namespace dgf::gfx;

// The s_soundCreateTry fixture: records every name, succeeds only for the
// target (empty target => every stage fails).
static char g_namesTried[8][260];
static int g_namesCount = 0;
static char g_target[260] = {0};
static al::ALSoundImp g_sound;
static al::ALSoundImp* fixtureCreateTry(const char* name, uint32_t flags) {
    (void)flags;
    if (g_namesCount < 8) {
        std::strcpy(g_namesTried[g_namesCount], name);
        g_namesCount++;
    }
    if (g_target[0] != 0 && std::strcmp(name, g_target) == 0) {
        std::memset(&g_sound, 0, sizeof(g_sound));
        std::strcpy(g_sound.name, name);
        return &g_sound;
    }
    return nullptr;
}

static int g_engine = -1;
static int fixtureEngine() { return g_engine; }

// The game-status backing (the judgment type at +0x338).
static int g_status[0x340] = {0};
static int* fixtureGameStatus() { return g_status; }

static bool feq(float a, float b) {
    const float d = a - b;
    return (d < 0 ? -d : d) < 1e-6f;
}
static void resetFixture() {
    g_namesCount = 0;
    for (int i = 0; i < 8; ++i) g_namesTried[i][0] = 0;
    g_target[0] = 0;
    g_engine = -1;
    std::memset(g_status, 0, sizeof(g_status));
}

int main() {
    s_getEngineType = fixtureEngine;
    s_getGameStatus = fixtureGameStatus;
    al::s_soundCreateTry = fixtureCreateTry;

    // ── Stage 2 (the generic sound): type 1 -> "Se1%03d.asn" ──
    {
        resetFixture();
        std::strcpy(g_target, "Se1001.asn");  // type=1, id=1
        const uint32_t v = DALPlaySound(1, 1, false, 1000, 2000);
        if (g_namesCount != 1) throw std::runtime_error("stage2: should try 1 name");
        if (std::strcmp(g_namesTried[0], "Se1001.asn") != 0)
            throw std::runtime_error("stage2: wrong name format");
        if (v == 0) throw std::runtime_error("stage2: should return a voice");
        // gain = (1000+2000) * 3.051944e-05 (the port's /32768 constant),
        // pan = (2000-1000)/(1000+2000).
        if (!feq(g_sound.player.lastGain, (float)(1000 + 2000) * 3.051944e-05f))
            throw std::runtime_error("stage2: gain");
        if (!feq(g_sound.player.voice.pan, 1000.0f / 3000.0f))
            throw std::runtime_error("stage2: pan");
        if (g_sound.player.looping) throw std::runtime_error("stage2: loop should be off");
        if (!g_sound.started) throw std::runtime_error("stage2: sound should start");
    }
    printf("[PASS] stage2_generic: Se1001 + gain + pan\n");

    // ── Stage 1 (the per-engine train sound): type 0, engine 3 -> SeTrain03 ──
    {
        resetFixture();
        g_engine = 3;
        std::strcpy(g_target, "SeTrain03007.asn");  // e=3, id=7
        const uint32_t v = DALPlaySound(0, 7, true, 5000, 5000);
        if (g_namesCount != 1) throw std::runtime_error("stage1: should try 1 name");
        if (std::strcmp(g_namesTried[0], "SeTrain03007.asn") != 0)
            throw std::runtime_error("stage1: wrong name format");
        if (!feq(g_sound.player.voice.pan, 0.0f)) throw std::runtime_error("stage1: pan 0");
        if (!g_sound.player.looping) throw std::runtime_error("stage1: loop should be on");
    }
    printf("[PASS] stage1_train: SeTrain03007 + loop\n");

    // ── Stage 1 special: id 100 + engine 5 -> engine remapped to 6 ──
    {
        resetFixture();
        g_engine = 5;
        std::strcpy(g_target, "SeTrain06100.asn");  // e remapped 5->6, id=100
        const uint32_t v = DALPlaySound(0, 100, false, 100, 100);
        if (g_namesCount != 1) throw std::runtime_error("stage1s: should try 1 name");
        if (std::strcmp(g_namesTried[0], "SeTrain06100.asn") != 0)
            throw std::runtime_error("stage1s: e should remap to 6");
        if (v == 0) throw std::runtime_error("stage1s: should return a voice");
    }
    printf("[PASS] stage1_special: id100 engine5 remaps to engine6\n");

    // ── Stage 3 (the judgment variant): stages 1+2 fail, stage 3 succeeds ──
    {
        resetFixture();
        g_status[0x338 / 4] = 0;  // jt = 0 -> 'A'
        std::strcpy(g_target, "Se2A003.asn");  // type=2, 'A', id=3
        const uint32_t v = DALPlaySound(2, 3, false, 100, 100);
        // Stage 1 skipped (type=2), stage 2 "Se2003.asn" (fails), stage 3
        // "Se2A003.asn" (succeeds) -> 2 names tried.
        if (g_namesCount != 2) throw std::runtime_error("stage3: should try 2 names");
        if (std::strcmp(g_namesTried[0], "Se2003.asn") != 0)
            throw std::runtime_error("stage3: stage 2 name");
        if (std::strcmp(g_namesTried[1], "Se2A003.asn") != 0)
            throw std::runtime_error("stage3: stage 3 name (driver letter A)");
        if (v == 0) throw std::runtime_error("stage3: should return a voice");
    }
    printf("[PASS] stage3_judgment: Se2A003 (driver letter)\n");

    // ── Stage 3 offset: id >= 0xb7 -> id + 100*jt ──
    {
        resetFixture();
        g_status[0x338 / 4] = 1;  // jt = 1 -> 'B', off = 100
        // id=0xb7 (183) + 100*1 = 283. type=2, 'B', 283.
        std::strcpy(g_target, "Se2B283.asn");
        const uint32_t v = DALPlaySound(2, 0xb7, false, 100, 100);
        if (std::strcmp(g_namesTried[1], "Se2B283.asn") != 0)
            throw std::runtime_error("stage3off: id offset (183+100=283)");
        if (v == 0) throw std::runtime_error("stage3off: should return a voice");
    }
    printf("[PASS] stage3_offset: id>=0xb7 adds 100*jt\n");

    // ── Failure: every stage fails -> return 0 ──
    {
        resetFixture();
        g_engine = -1;  // skip stage 1
        const uint32_t v = DALPlaySound(2, 3, false, 100, 100);
        if (v != 0) throw std::runtime_error("failure: should return 0");
        // Stage 2 "Se2003.asn" + stage 3 "Se2A003.asn" (jt=0) both fail.
        if (g_namesCount != 2) throw std::runtime_error("failure: should try 2 names");
    }
    printf("[PASS] failure: all stages fail -> return 0\n");

    s_getEngineType = nullptr;
    s_getGameStatus = nullptr;
    al::s_soundCreateTry = nullptr;
    printf("\nAll gfx_dal_sound tests passed.\n");
    return 0;
}
