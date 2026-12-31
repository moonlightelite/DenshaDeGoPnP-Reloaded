// world_light_test.cpp - locks the original's per-environment world light data and the
// LightColor selection rule (src/render/world_light.h), against two independent measurements
// of the ORIGINAL's GL uniforms:
//   * Osaki (diagram 01, bg_light_no 9 = noon_3): every world draw has uColor.rgb = 0.9453,0.9141,0.6484
//     (local/research/captures: trace of tools/inplay/run_orig_trace_world.sh, 150 draws x 4 frames)
//   * Yamanote A02 (bg_light_no 12 = cloudy_1): uColor.rgb = 0.6797,0.6797,0.6641 on all 8184 world draws
//     (captures/gldump_yamanoteA02/glt2_yamanoteA02.log)
// The rule itself is DALScreenExecCommand 0x199b34 case 4: of lights 0..2 keep the largest
// 0.2*R + 0.4*G + 0.1*B (strict '>', start value black).

#include <cmath>
#include <cstdio>

#include "render/world_light.h"

using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                              \
    do {                                                              \
        if (!(cond)) { ++failures; std::printf("[FAIL] %s\n", msg); } \
        else         { std::printf("[PASS] %s\n", msg); }             \
    } while (0)

static bool feq(float a, float b) { return std::fabs(a - b) < 1e-6f; }

int main() {
    float c[3];

    // The two measured uniforms.
    int w = worldLightColor(9, c);
    CHECK(w == 1 && feq(c[0], 121.0f / 128.0f) && feq(c[1], 117.0f / 128.0f) && feq(c[2], 83.0f / 128.0f),
          "bg_light_no 9 (noon_3) -> light 1 = (121,117,83)/128 = the Osaki trace uColor");
    w = worldLightColor(12, c);
    CHECK(w == 1 && feq(c[0], 87.0f / 128.0f) && feq(c[1], 87.0f / 128.0f) && feq(c[2], 85.0f / 128.0f),
          "bg_light_no 12 (cloudy_1) -> light 1 = (87,87,85)/128 = the A02 trace uColor");

    // bg_light_no 0 falls back to entry 7 (noon_1), like BgReadData.
    float d[3];
    worldLightColor(0, c);
    worldLightColor(7, d);
    CHECK(feq(c[0], d[0]) && feq(c[1], d[1]) && feq(c[2], d[2]),
          "bg_light_no 0 uses the noon_1 default (entry 7)");
    CHECK(feq(d[0], 120.0f / 128.0f) && feq(d[1], 120.0f / 128.0f) && feq(d[2], 115.0f / 128.0f),
          "noon_1 winner = light 0 = (120,120,115)/128");

    // The winning light per bg_light_no (rule A: lights 0..2, not 1..3).
    const int expectWinner[15] = {1, 1, 1, 1, 0, 0, 0, 0, 0, 1, 2, 2, 1, 1, 2};
    bool ok = true;
    for (int n = 1; n <= 14; ++n) {
        const int got = worldLightColor(n, c);
        if (got != expectWinner[n]) {
            ok = false;
            std::printf("  bg_light_no %d: winner %d, expected %d\n", n, got, expectWinner[n]);
        }
    }
    CHECK(ok, "winning light index per environment (entries 1..14)");

    // Every colour is an exact multiple of 1/128 (authored as 8-bit/128) and alpha-less here.
    bool grid = true;
    for (int e = 0; e < kWorldLightEnvCount; ++e)
        for (int k = 0; k < 4; ++k)
            for (int j = 0; j < 3; ++j) {
                const float v = kWorldLightEnv[e].col[k][j] * 128.0f;
                if (std::fabs(v - std::round(v)) > 1e-4f) grid = false;
            }
    CHECK(grid, "all 14x4 lightdat colours are multiples of 1/128");

    // A few raw values lifted from the initialiser (0x17f208).
    CHECK(feq(kWorldLightEnv[8].col[1][0], 0.9453125f) && feq(kWorldLightEnv[8].col[1][2], 0.6484375f),
          "noon_3 light 1 = 0x3f720000, ., 0x3f260000");
    CHECK(feq(kWorldLightEnv[5].col[0][0], 0.9765625f) && feq(kWorldLightEnv[5].col[0][1], 0.8046875f),
          "evening_3 light 0 = (0x3f7a0000, 0x3f4e0000, 0x3f240000)");
    CHECK(feq(kWorldLightEnv[11].amb[0], 0.28f) && feq(kWorldLightEnv[11].amb[2], 0.33f),
          "cloudy_1 amb_bg ALColor = (0.28, 0.29, 0.33)");

    // Entries 0 and 1 share morning_1; 15 entries map onto 14 datasets.
    CHECK(kBgUnitenvLightDataset[0] == 0 && kBgUnitenvLightDataset[1] == 0 &&
              kBgUnitenvLightDataset[14] == 13,
          "bg_unitenv entry -> dataset map (0,1 -> morning_1 ... 14 -> cloudy_3)");

    // worldLightForRun: the timezone gate (gameStatus+0x354 == 3 = night skips the multiply).
    w = worldLightForRun(9, 1, c);  // Osaki, 14:xx = class 1
    CHECK(w == 1 && feq(c[0], 121.0f / 128.0f) && feq(c[2], 83.0f / 128.0f),
          "worldLightForRun(bg 9, class 1) = LightColor(noon_3)");
    for (int tz = 0; tz <= 2; ++tz) {
        worldLightForRun(9, tz, c);
        if (!(feq(c[0], 121.0f / 128.0f) && feq(c[1], 117.0f / 128.0f))) ok = false;
    }
    CHECK(ok, "classes 0..2 (morning / day / evening) keep LightColor");
    w = worldLightForRun(10, 3, c);  // a night diagram: night_1 dataset, class 3
    CHECK(w == -1 && feq(c[0], 1.0f) && feq(c[1], 1.0f) && feq(c[2], 1.0f),
          "worldLightForRun(night, class 3) = (1,1,1): the night textures are drawn unmodulated");

    std::printf("%s (%d failures)\n", failures ? "FAILED" : "ALL PASSED", failures);
    return failures ? 1 : 0;
}
