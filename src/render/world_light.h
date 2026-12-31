// world_light.h - the original's per-environment world light data and LightColor.
//
// Why this exists (2026-10-17, area world_light): the original colours every world model with
//     gl_FragColor = texture(atlas) * uColor,  uColor = (LightColor.rgb, distance fade alpha),  aColor = (1,1,1,1)
// (GL traces of the original: all world draws carry uColor.rgb == LightColor of the diagram's environment).
// There is no vertex lighting, no fog and no gamma in the world pass.  See
// local/research/area_world_light_2026-10-17.md for the evidence chain.
//
// Data source: the 14 `lightdat_bg_*` `_lightinfo` datasets (0x84 bytes each at 0x5675f0..) are filled at
// process start by the C++ static initialiser `_GLOBAL__sub_I_HwinSKY` (0x17f208); the ELF image itself holds
// zeros for the light part (the older "all light colours are zero / dead code" reading in scene_light.h was
// taken from that pre-init image).  Layout: +0x00/+0x10/+0x20 three light directions (x,y,z,w), +0x30/+0x40/+0x50
// three light ALColors (r,g,b,a=1), +0x60 ambient ALColor, +0x70 the fog block (kSceneLightEnv, dead consumers).
// The `win_bg_*`, `amb_bg_*`, `trbri_bg_*` ALColors (0x6cd6ec/0x6cd6dc/0x6cd6cc + 0x30*k) are bg_unitenv words
// 1,2,3 (window / ambient / train-brightness colours of the environment, same initialiser).
//
// LightColor rule (DALScreenExecCommand 0x199b34 case 4, disassembly 0x199c16..0x199ce4): of the three lights
// (lightinfo+0x30,+0x40,+0x50) keep the one with the largest 0.2*R + 0.4*G + 0.1*B (strict '>' so the earlier
// light wins ties; the start value is black).  WinAddPacketDBCommonInfo (0x1962a4) packs the four colours.
#pragma once

#include <cstdint>

namespace dgf {

struct WorldLightEnv {
    const char* name;      // ELF symbol suffix: lightdat_bg_<name>
    float dir[3][3];       // light directions (lightdat +0x00, +0x10, +0x20); not consumed by the GLES world pass
    float col[4][3];       // lights 0..2 (+0x30,+0x40,+0x50) and ambient (+0x60); alpha is 1
    float win[3];          // win_bg_*   (bg_unitenv word 1)
    float amb[3];          // amb_bg_*   (bg_unitenv word 2)
    float trbri[3];        // trbri_bg_* (bg_unitenv word 3)
};

inline constexpr int kWorldLightEnvCount = 14;
inline constexpr WorldLightEnv kWorldLightEnv[kWorldLightEnvCount] = {
    {"morning_1",
     {{0.0467480011f, -0.961543024f, -0.270646989f}, {-0.618541002f, -0.00532600004f, -0.785735011f}, {0.037411999f, -0.680329025f, 0.731952012f}},
     {{0.3125f, 0.3125f, 0.28125f}, {0.703125f, 0.734375f, 0.7421875f}, {0.3203125f, 0.28125f, 0.3359375f}, {0.375f, 0.390625f, 0.390625f}},
     {0.639999986f, 0.589999974f, 0.629999995f}, {0.349999994f, 0.360000014f, 0.409999996f}, {0.310000002f, 0.310000002f, 0.330000013f}},
    {"morning_2",
     {{0.0315390006f, -0.973040998f, 0.228468001f}, {0.981544018f, -0.017128f, -0.190467f}, {0.037411999f, -0.693374991f, 0.719605029f}},
     {{0.21875f, 0.21875f, 0.21875f}, {0.9609375f, 0.8515625f, 0.6484375f}, {0.28125f, 0.40625f, 0.40625f}, {0.1875f, 0.171875f, 0.203125f}},
     {0.370000005f, 0.340000004f, 0.349999994f}, {0.479999989f, 0.439999998f, 0.49000001f}, {0.25f, 0.25f, 0.280000001f}},
    {"morning_3",
     {{0.0467480011f, -0.961543024f, -0.270646989f}, {-0.618541002f, -0.000661000027f, -0.785751998f}, {0.0303070005f, -0.680682003f, 0.731950998f}},
     {{0.09375f, 0.15625f, 0.1640625f}, {0.9921875f, 0.9453125f, 0.5703125f}, {0.25f, 0.1875f, 0.15625f}, {0.078125f, 0.09375f, 0.09375f}},
     {0.409999996f, 0.370000005f, 0.379999995f}, {0.159999996f, 0.230000004f, 0.239999995f}, {0.150000006f, 0.159999996f, 0.159999996f}},
    {"evening_1",
     {{0.579226971f, -0.700037003f, -0.417665988f}, {-0.421368986f, -0.507687986f, 0.751465976f}, {-0.0265219994f, -0.999567986f, -0.0126400003f}},
     {{0.9921875f, 0.8828125f, 0.6484375f}, {0.09375f, 0.078125f, 0.109375f}, {0.109375f, 0.078125f, 0.0625f}, {0.203125f, 0.203125f, 0.203125f}},
     {0.610000014f, 0.389999986f, 0.25999999f}, {0.639999986f, 0.409999996f, 0.280000001f}, {0.219999999f, 0.209999993f, 0.209999993f}},
    {"evening_2",
     {{0.579226971f, -0.700037003f, -0.417665988f}, {-0.935733974f, 0.00544100022f, 0.352663994f}, {-0.0141030001f, 0.997420013f, 0.0703950003f}},
     {{0.9921875f, 0.71875f, 0.421875f}, {0.171875f, 0.125f, 0.109375f}, {0.546875f, 0.546875f, 0.5f}, {0.59375f, 0.59375f, 0.546875f}},
     {0.270000011f, 0.239999995f, 0.209999993f}, {0.180000007f, 0.140000001f, 0.150000006f}, {0.5f, 0.5f, 0.479999989f}},
    {"evening_3",
     {{0.618618011f, -0.0348270014f, 0.784919977f}, {-0.751963019f, 0.658855975f, 0.0214690007f}, {0.0042460002f, -0.981404006f, 0.191905007f}},
     {{0.9765625f, 0.8046875f, 0.640625f}, {0.2421875f, 0.203125f, 0.1875f}, {0.8359375f, 0.8125f, 0.796875f}, {0.140625f, 0.140625f, 0.15625f}},
     {0.419999987f, 0.389999986f, 0.409999996f}, {0.560000002f, 0.5f, 0.540000021f}, {0.209999993f, 0.200000003f, 0.200000003f}},
    {"noon_1",
     {{0.618625998f, -0.743124008f, 0.255084991f}, {0.883081973f, -0.344926f, 0.318107992f}, {0.01633f, -0.991870999f, 0.126193002f}},
     {{0.9375f, 0.9375f, 0.8984375f}, {0.5625f, 0.5625f, 0.515625f}, {0.140625f, 0.140625f, 0.125f}, {0.453125f, 0.46875f, 0.453125f}},
     {0.460000008f, 0.479999989f, 0.5f}, {0.629999995f, 0.730000019f, 0.800000012f}, {0.310000002f, 0.310000002f, 0.300000012f}},
    {"noon_2",
     {{0.618625998f, -0.743124008f, 0.255084991f}, {0.883081973f, -0.344926f, 0.318107992f}, {0.01633f, -0.991870999f, 0.126193002f}},
     {{0.9375f, 0.9375f, 0.921875f}, {0.6015625f, 0.59375f, 0.59375f}, {0.140625f, 0.140625f, 0.125f}, {0.328125f, 0.34375f, 0.328125f}},
     {0.610000014f, 0.550000012f, 0.569999993f}, {0.879999995f, 0.889999986f, 0.860000014f}, {0.310000002f, 0.310000002f, 0.300000012f}},
    {"noon_3",
     {{0.618625998f, -0.743124008f, 0.255084991f}, {0.883081973f, -0.344926f, 0.318107992f}, {0.01633f, -0.991870999f, 0.126193002f}},
     {{0.6953125f, 0.703125f, 0.640625f}, {0.9453125f, 0.9140625f, 0.6484375f}, {0.3515625f, 0.40625f, 0.4375f}, {0.25f, 0.25f, 0.234375f}},
     {0.540000021f, 0.50999999f, 0.5f}, {0.519999981f, 0.639999986f, 0.779999971f}, {0.300000012f, 0.300000012f, 0.289999992f}},
    {"night_1",
     {{0.0232009999f, 0.997959018f, 0.0594939999f}, {-0.998170972f, 0.0336389989f, 0.0502349995f}, {0.564553022f, -0.438594013f, 0.699223995f}},
     {{0.21875f, 0.21875f, 0.1875f}, {0.078125f, 0.0625f, 0.078125f}, {0.8515625f, 0.8671875f, 0.8046875f}, {0.6484375f, 0.6640625f, 0.6796875f}},
     {0.0f, 0.0f, 0.0f}, {0.0799999982f, 0.0700000003f, 0.0500000007f}, {0.600000024f, 0.600000024f, 0.600000024f}},
    {"night_2",
     {{0.0232009999f, 0.997959018f, 0.0594939999f}, {-0.998170972f, 0.0336389989f, 0.0502349995f}, {0.564553022f, -0.438594013f, 0.699223995f}},
     {{0.203125f, 0.21875f, 0.1875f}, {0.078125f, 0.078125f, 0.078125f}, {0.2890625f, 0.3046875f, 0.1953125f}, {0.6953125f, 0.7265625f, 0.7265625f}},
     {0.0f, 0.0f, 0.0f}, {0.100000001f, 0.109999999f, 0.0900000036f}, {0.600000024f, 0.600000024f, 0.600000024f}},
    {"cloudy_1",
     {{0.0467480011f, -0.961543024f, -0.270646989f}, {-0.618541002f, -0.000661000027f, -0.785751998f}, {0.037411999f, -0.680329025f, 0.731952012f}},
     {{0.390625f, 0.375f, 0.359375f}, {0.6796875f, 0.6796875f, 0.6640625f}, {0.09375f, 0.125f, 0.125f}, {0.140625f, 0.171875f, 0.1875f}},
     {0.449999988f, 0.460000008f, 0.469999999f}, {0.280000001f, 0.289999992f, 0.330000013f}, {0.280000001f, 0.280000001f, 0.289999992f}},
    {"cloudy_2",
     {{0.0467480011f, -0.961543024f, -0.270646989f}, {-0.618541002f, -0.000661000027f, -0.785751998f}, {0.037411999f, -0.680329025f, 0.731952012f}},
     {{0.328125f, 0.296875f, 0.28125f}, {0.3515625f, 0.3203125f, 0.3046875f}, {0.09375f, 0.078125f, 0.078125f}, {0.078125f, 0.078125f, 0.0625f}},
     {0.280000001f, 0.270000011f, 0.25999999f}, {0.119999997f, 0.100000001f, 0.0900000036f}, {0.300000012f, 0.289999992f, 0.289999992f}},
    {"cloudy_3",
     {{0.0232009999f, 0.997959018f, 0.0594939999f}, {-0.271019012f, -0.955932021f, 0.112887003f}, {0.674381018f, 0.0217320006f, 0.738063991f}},
     {{0.2578125f, 0.234375f, 0.21875f}, {0.34375f, 0.328125f, 0.25f}, {0.3671875f, 0.34375f, 0.2109375f}, {0.8359375f, 0.8671875f, 0.8671875f}},
     {0.0f, 0.0f, 0.0f}, {0.0199999996f, 0.0399999991f, 0.0399999991f}, {0.909999013f, 0.909999013f, 0.909999013f}},
};

// bg_unitenv entry (0..14, the clamped bg_light_no; see bgLightEnvIndex) -> lightdat dataset index.
// kSceneLightUnitEnv[].lightEnv in scene_light.h: entries 0 and 1 share morning_1.
inline constexpr uint8_t kBgUnitenvLightDataset[15] = {0, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13};

// The LightColor the original multiplies into every world texel for bg_light_no `bgLightNo`
// (0 -> 7 like BgReadData; out of range -> 7).  Returns the index (0..2) of the winning light.
inline int worldLightColor(int bgLightNo, float out[3]) {
    int entry = bgLightNo;
    if (entry == 0) entry = 7;
    if (entry < 0 || entry > 14) entry = 7;
    const WorldLightEnv& e = kWorldLightEnv[kBgUnitenvLightDataset[entry]];
    float best[3] = {0.0f, 0.0f, 0.0f};
    int bi = -1;
    for (int j = 0; j < 3; ++j) {
        const float lj = e.col[j][0] * 0.2f + e.col[j][1] * 0.4f + e.col[j][2] * 0.1f;
        const float lb = best[0] * 0.2f + best[1] * 0.4f + best[2] * 0.1f;
        if (lj > lb) {
            best[0] = e.col[j][0];
            best[1] = e.col[j][1];
            best[2] = e.col[j][2];
            bi = j;
        }
    }
    out[0] = best[0];
    out[1] = best[1];
    out[2] = best[2];
    return bi;
}

// The multiplier an in-run world draw really uses: LightColor of the diagram's environment, or (1,1,1) when the
// timezone class gameStatus+0x354 (getTimeZone_direct of the first schedule record, GameState::gameStatus354) is 3
// = night: DALScreenExecCommand 0x199b34 case 4 / DALModelExecCommand 0x19be54 / DALObjectExecCommand 0x19a454 only
// multiply when `ALTextureImp::ConvTextureUse16 != 0 && getGameStatus()[0x354] != 3` (ConvTextureUse16 is 1 in a run,
// 0 in the menus).  Use this for every world draw: uColor = (rgb, per-object distance fade).
inline int worldLightForRun(int bgLightNo, int timezoneClass, float out[3]) {
    const int winner = worldLightColor(bgLightNo, out);
    if (timezoneClass == 3) {
        out[0] = out[1] = out[2] = 1.0f;
        return -1;
    }
    return winner;
}

}  // namespace dgf
