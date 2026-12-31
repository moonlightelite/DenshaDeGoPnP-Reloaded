// scene_light_test.cpp — locks the shipped scene light/fog environment table
// decoded from the original ARM binary (the FOG block is plain ELF data and is
// dead code in the original; the light part of these datasets is filled by a
// static initialiser, see world_light_test.cpp).  See src/render/scene_light.h
// for the full disassembly-address chain.

#include <cstdio>
#include <cmath>

#include "render/scene_light.h"

using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                    \
    do {                                                    \
        if (!(cond)) { ++failures; std::printf("[FAIL] %s\n", msg); } \
        else         { std::printf("[PASS] %s\n", msg); }   \
    } while (0)

static bool feq(float a, float b) { return std::fabs(a - b) < 1e-4f; }

int main() {
    // ── The 14 shipped lightdat_bg_* datasets ──────────────────────────────
    CHECK(sizeof(kSceneLightEnv) / sizeof(kSceneLightEnv[0]) == 14,
          "14 shipped lightdat_bg_* datasets");

    // Contiguous, 0x84 bytes apart, starting at 0x005675f0 (ELF layout).
    bool contiguous = (kSceneLightEnv[0].addr == 0x005675f0u);
    for (int i = 1; i < 14; ++i)
        contiguous &= (kSceneLightEnv[i].addr == kSceneLightEnv[i - 1].addr + 0x84u);
    CHECK(contiguous, "datasets are contiguous 0x84-byte records from 0x005675f0");

    // Spot-locks against the measured ELF bytes.
    CHECK(kSceneLightEnv[6].fogR == 91 && kSceneLightEnv[6].fogG == 81 &&
              kSceneLightEnv[6].fogB == 99,
          "noon_1 fog colour = (91, 81, 99)");
    CHECK(feq(kSceneLightEnv[6].f74, 200.0f) && feq(kSceneLightEnv[6].f78, 230.0f) &&
              feq(kSceneLightEnv[6].f7c, 40.0f) && feq(kSceneLightEnv[6].f80, 190.0f),
          "noon_1 fog params = 200 / 230 / 40 / 190");
    CHECK(kSceneLightEnv[9].fogR == 28 && kSceneLightEnv[9].fogG == 28 &&
              kSceneLightEnv[9].fogB == 24,
          "night_1 fog colour = (28, 28, 24) — the darkest daytime-family entry");
    CHECK(kSceneLightEnv[3].fogR == 107 && kSceneLightEnv[3].fogG == 57 &&
              kSceneLightEnv[3].fogB == 41,
          "evening_1 fog colour = (107, 57, 41) — the warm sunset tint");
    CHECK(kSceneLightEnv[1].fogR == 165 && kSceneLightEnv[1].fogG == 161 &&
              kSceneLightEnv[1].fogB == 167,
          "morning_2 fog colour = (165, 161, 167) — the brightest entry");
    // evening_3 and noon_1 are byte-identical in the shipped ELF.
    CHECK(kSceneLightEnv[5].fogR == kSceneLightEnv[6].fogR &&
              kSceneLightEnv[5].fogG == kSceneLightEnv[6].fogG &&
              kSceneLightEnv[5].fogB == kSceneLightEnv[6].fogB &&
              feq(kSceneLightEnv[5].f80, kSceneLightEnv[6].f80),
          "evening_3 duplicates noon_1 byte-for-byte");

    // ── bg_unitenv index table ─────────────────────────────────────────────
    CHECK(sizeof(kSceneLightUnitEnv) / sizeof(kSceneLightUnitEnv[0]) == 15,
          "bg_unitenv holds 15 x 40-byte entries (600 B at 0x00567398)");
    CHECK(kSceneLightUnitEnv[0].lightEnv == 0 && kSceneLightUnitEnv[1].lightEnv == 0,
          "bg_unitenv entries 0 and 1 both point at morning_1");
    CHECK(kSceneLightUnitEnv[7].lightEnv == 6 && kSceneLightUnitEnv[8].lightEnv == 7,
          "bg_unitenv entries 7/8 point at noon_1/noon_2");
    bool near30 = true, farOk = true;
    for (int i = 0; i < 15; ++i) {
        near30 &= (kSceneLightUnitEnv[i].near30 == 30);
        farOk  &= (kSceneLightUnitEnv[i].far_ == ((i == 7 || i == 8) ? 400 : 700));
    }
    CHECK(near30, "bg_unitenv +0x20 is 30 in every entry");
    CHECK(farOk, "bg_unitenv +0x24 is 700 everywhere except the two noons (400)");
    // The flag triples: night_1/night_2/cloudy_3 are the 1/1/1 entries.
    CHECK(kSceneLightUnitEnv[10].flag5 == 1 && kSceneLightUnitEnv[10].flag6 == 1 &&
              kSceneLightUnitEnv[10].flag7 == 1,
          "bg_unitenv entry 10 (night_1) carries the 1/1/1 flag triple");
    CHECK(kSceneLightUnitEnv[13].flag7 == 2,
          "bg_unitenv entry 13 (cloudy_2) carries the unique flag7 = 2");
    CHECK(kSceneLightDefaultEnv == 6,
          "BgReadData's null-slot fallback is lightdat_bg_noon_1");

    // ── The brightness scale is exactly 1.0 ────────────────────────────────
    CHECK(feq(kGlobalBriInit * kBriScale, 1.0f),
          "global_bri (128.0) * DAT_001e2e94 (1/128) == 1.0 — light scaling is a no-op");
    CHECK(feq(kBriScale, 1.0f / 128.0f), "DAT_001e2e94 == 1/128 (0x3C000000)");
    CHECK(kColorByteToF > 0.0039f && kColorByteToF < 0.003923f,
          "DAT_001e2e98 == 0x3B808081 ~ 1/255");

    // ── The dead-command proof ─────────────────────────────────────────────
    CHECK(kSceneLightCommandType > kScreenCommandMaxHandled,
          "DALScreenAdd type 9 exceeds DALScreenExecCommand's handled range 0..7 "
          "— the light/fog screen command is enqueued and discarded");
    CHECK(kScreenCommandStride == 0xcc,
          "DALScreenExecCommand walks the command list with a 0xcc stride");

    // The LIVE sibling command (type 4) is handled — but the colours it packs
    // come from the all-zero region of the dataset, so it cannot carry any
    // per-time-of-day tint.
    CHECK(kDbCommonInfoCommandType <= kScreenCommandMaxHandled,
          "WinAddPacketDBCommonInfo's type 4 IS dispatched (reaches SetDrawBindColor)");
    bool inZero = true;
    for (int i = 0; i < 4; ++i) {
        inZero &= (kLightInfoColorOffsets[i] == static_cast<uint32_t>((3 + i) * 0x10));
        inZero &= (kLightInfoColorOffsets[i] + 0x10u <= kLightInfoZeroPrefixBytes);
    }
    CHECK(inZero,
          "the four ALColors type 4 packs are lightinfo+(3+i)*0x10 = 0x30..0x6F, "
          "entirely inside the all-zero 0x00..0x6F prefix of every shipped dataset");
    CHECK(kLightInfoZeroPrefixBytes == 0x70u,
          "the zero prefix is 0x70 bytes; only the 0x70..0x83 fog block carries data");

    std::printf(failures ? "\nFAILURES: %d\n" : "\nAll scene-light checks passed\n",
                failures);
    return failures ? 1 : 0;
}
