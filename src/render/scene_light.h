// ── Scene light / fog environment table (BLOCK_J) ──────────────────────────
//
// 2026-08-11e.  Decoded from the shipped ARM binary (`dgf`, ARM:LE:32:v8) as
// part of the scene exposure / tone-mapping investigation that surveys
// 08-11, 08-11b, 08-11c and 08-11d all ranked #1 and all deferred.
//
// CORRECTION (2026-10-17, area world_light): the FOG half of the conclusion
// below stands (no GL fog anywhere: SetFog/trSetFogColor have no consumer and
// the type-9 screen command is dropped), but the LIGHT half is WRONG.  Point 3
// was read from the pre-initialisation ELF image: the light directions and
// colours of the 14 `lightdat_bg_*` datasets are written at process start by
// the C++ static initialiser `_GLOBAL__sub_I_HwinSKY` (0x17f208), so they are
// NOT zero at run time.  The live type-4 path of point 5 therefore carries a
// real per-environment colour (`LightColor`, 0x6c8c3c), and the original
// multiplies every world texel by it (all GL traces of the original show
// uColor.rgb == LightColor on every world draw).  The decoded datasets and the
// selection rule are in `render/world_light.h`; the evidence chain is in
// local/research/area_world_light_2026-10-17.md.  The fog table below is
// still right (its bytes are plain ELF data).
//
// RESULT OF THE ORIGINAL (2026-08-11e) INVESTIGATION, fog part still valid:
// the original's scene FOG path is dead code in this ARM port.  The data
// below is authored in the ELF and is decoded here for completeness, but
// nothing in the original consumes it.  The full evidence chain:
//
//  1. `BgReadData` (0x001a5220) selects a per-background-environment light
//     dataset — `bg_unitenv[BgLightNo]` (0x00567398, 15 entries x 40 B, field
//     0 = an `_lightinfo*`), defaulting to `lightdat_bg_noon_1` — and calls
//     `entryLight` (0x001e2a40) with it.  So the driving path DOES install a
//     real per-time-of-day light environment; this is not a debug-only path.
//  2. `entryLight` / `setLight` (0x001e2cb0) `memcpy` the 0x84-byte dataset
//     into `lightinfo` (0x006d66c8), scale every light colour by
//     `global_bri * (1/128)` (`global_bri` = 128.0 from `initLight`
//     0x001e2e9c, the 1/128 literal at DAT_001e2e94 = 0x3C000000 — so the
//     scale is exactly 1.0 and the operation is idempotent, which is why
//     `initLight` can call `setLight` twice), then hand the result to
//     `ttTrSetLightColor` / `ttTrSetLightMatrix` and queue a screen command.
//  3. [SUPERSEDED, see the CORRECTION above] The ELF IMAGE has all-zero light
//     directions and colours in the 14 datasets (bytes 0x00..0x6F), only the
//     trailing fog block (0x70..0x83) carries data there; the static
//     initialiser fills the light part before main().
//  4. The fog block has no consumer either:
//     - `trSetFogColor` (0x0019519c) writes `trFogColor` (0x006c3bf0), which
//       has exactly ONE cross-reference in the whole binary: that write.
//       Never read.
//     - `SetFog` (0x00195154) computes the PS2 GS coefficients `FA`/`FB`;
//       both are likewise never read (prior sessions already annotated this).
//     - `entryLight`/`setLight` also submit a `DALScreenAdd` (0x0019aed0)
//       command whose type slot (+0x14, word index 5) is **9**.  The only
//       reader of `ScreenCommandList` (0x006c8b90) is `DALScreenExecCommand`
//       (0x00199b34), whose `switch (cmd[5])` handles cases **0..7 only** —
//       there is no case 9, and no default.  The fog command is enqueued,
//       walked over (0xcc stride), and discarded.
//  5. There IS a second, LIVE command carrying light colour —
//     `WinAddPacketDBCommonInfo` (0x001962a4) emits **type 4**, which
//     `DALScreenExecCommand` does handle: it luma-ranks the three lights and
//     calls `ALScreenImpGLES::SetDrawBindColor(ALDMapScreen, ...)` (a global
//     screen tint) behind an `ALTextureImp::ConvTextureUse16 != 0 &&
//     getGameStatus()[0x354] != 3` gate.  But the colours that command packs
//     come from `getLightInfo()` at `(3+i)*0x10` for i=0..3, i.e.
//     `lightinfo + 0x30 .. 0x6F` — precisely the region that is **zero in all
//     14 shipped datasets**.  So the live path exists but can carry no
//     per-time-of-day tint: every dataset feeds it the same zeros.  (Whether
//     the `ConvTextureUse16` gate is even taken at runtime is UNVERIFIED —
//     see the open item in docs/UNRESOLVED_ITEMS.md.  A live all-zero
//     `SetDrawBindColor` acting as a multiply would render the scene black,
//     which the original demonstrably does not, so either the gate is false
//     or draw-bind is not a modulate.)
//
// Ergo: no gamma curve, no tone map, no exposure constant, no live fog.  A
// grep of the ELF symbol table for gamma/tone/expo/bright/lum turns up only
// audio volume symbols plus `setLightBright`/`GetColBright`/`InBrightCarLight`
// (all inside the dead light path or the cab-light logic), and the binary
// contains no sRGB framebuffer/texture usage at all — nor does the clean-room,
// so a double-gamma-decode mismatch is ruled out on both sides.
//
// The remaining live signal in this table is the LAST TWO fields of
// `bg_unitenv` (0x1e = 30 and 0x2bc = 700 / 0x190 = 400) and the three
// per-entry flag words — those are separate from the light path and are NOT
// claimed here to be exposure-related.

#pragma once

#include <cstdint>
#include <cstddef>

namespace dgf {

// One shipped `lightdat_bg_*` dataset (0x84 bytes).  Bytes 0x00..0x6F —
// three light direction vectors and four ALColors — are zero in every shipped
// dataset, so only the trailing fog block is modelled.
struct SceneLightEnv {
    const char* name;     // ELF symbol (lightdat_bg_*)
    uint32_t    addr;     // ELF virtual address of the 0x84-byte dataset
    uint8_t     fogR;     // +0x70
    uint8_t     fogG;     // +0x71
    uint8_t     fogB;     // +0x72
    float       f74;      // +0x74 — SetFog param_1 (feeds the dead FA/FB)
    float       f78;      // +0x78 — SetFog param_2 (dead)
    float       f7c;      // +0x7c — SetFog param_4 / screen-command near (dead)
    float       f80;      // +0x80 — SetFog param_3 / screen-command far  (dead)
};

// Measured bytes, `readelf`-resolved from the shipped ELF.  Order is the ELF
// layout order (0x005675f0 .. 0x00567ca4, 132 bytes apart, contiguous).
inline constexpr SceneLightEnv kSceneLightEnv[14] = {
    {"lightdat_bg_morning_1", 0x005675f0,  99,  95,  99, 130.0f, 180.0f,  50.0f, 255.0f},
    {"lightdat_bg_morning_2", 0x00567674, 165, 161, 167, 170.0f, 225.0f,  30.0f, 255.0f},
    {"lightdat_bg_morning_3", 0x005676f8, 123, 117, 109, 180.0f, 225.0f,  30.0f, 255.0f},
    {"lightdat_bg_evening_1", 0x0056777c, 107,  57,  41, 135.0f, 155.0f,  50.0f, 245.0f},
    {"lightdat_bg_evening_2", 0x00567800,  33,  30,  24,   9.0f,  95.0f, 190.0f, 255.0f},
    {"lightdat_bg_evening_3", 0x00567884,  91,  81,  99, 200.0f, 230.0f,  40.0f, 190.0f},
    {"lightdat_bg_noon_1",    0x00567908,  91,  81,  99, 200.0f, 230.0f,  40.0f, 190.0f},
    {"lightdat_bg_noon_2",    0x0056798c,  91,  81,  99, 140.0f, 230.0f, 130.0f, 255.0f},
    {"lightdat_bg_noon_3",    0x00567a10,  85,  79,  87, 135.0f, 155.0f,  25.0f, 245.0f},
    {"lightdat_bg_night_1",   0x00567a94,  28,  28,  24, 175.0f, 185.0f,  40.0f, 255.0f},
    {"lightdat_bg_night_2",   0x00567b18,  30,  32,  32, 175.0f, 185.0f,  40.0f, 255.0f},
    {"lightdat_bg_cloudy_1",  0x00567b9c,  78,  81,  83, 145.0f, 185.0f,  30.0f, 255.0f},
    {"lightdat_bg_cloudy_2",  0x00567c20,  60,  60,  54, 135.0f, 220.0f,  10.0f, 255.0f},
    {"lightdat_bg_cloudy_3",  0x00567ca4,  16,  22,  24, 100.0f, 185.0f,  20.0f, 255.0f},
};

// `bg_unitenv` (0x00567398, 600 B = 15 entries x 40 B), indexed by `BgLightNo`
// (0x006cd6b0).  Field 0 is the `_lightinfo*` handed to `entryLight`.  Fields
// 1..3 are per-entry runtime slots (0x6cd6ec.. — bss), field 4 is a shared
// table pointer (0x567d88 / 0x567d28), fields 5..7 are flag words, and fields
// 8/9 are the two trailing scalars.
struct SceneLightUnitEnv {
    uint8_t  lightEnv;   // index into kSceneLightEnv
    uint8_t  flag5;      // +0x14
    uint8_t  flag6;      // +0x18
    uint8_t  flag7;      // +0x1c
    uint16_t near30;     // +0x20 — 0x1e (30) in every shipped entry
    uint16_t far_;       // +0x24 — 0x2bc (700), or 0x190 (400) for the two noons
};

inline constexpr SceneLightUnitEnv kSceneLightUnitEnv[15] = {
    { 0, 0, 0, 0, 30, 700},  //  0 -> morning_1
    { 0, 0, 0, 0, 30, 700},  //  1 -> morning_1
    { 1, 0, 0, 0, 30, 700},  //  2 -> morning_2
    { 2, 0, 0, 0, 30, 700},  //  3 -> morning_3
    { 3, 0, 0, 0, 30, 700},  //  4 -> evening_1
    { 4, 1, 1, 0, 30, 700},  //  5 -> evening_2
    { 5, 0, 0, 0, 30, 700},  //  6 -> evening_3
    { 6, 0, 0, 0, 30, 400},  //  7 -> noon_1
    { 7, 0, 0, 0, 30, 400},  //  8 -> noon_2
    { 8, 0, 0, 0, 30, 700},  //  9 -> noon_3
    { 9, 1, 1, 1, 30, 700},  // 10 -> night_1
    {10, 1, 1, 1, 30, 700},  // 11 -> night_2
    {11, 0, 0, 0, 30, 700},  // 12 -> cloudy_1
    {12, 0, 0, 2, 30, 700},  // 13 -> cloudy_2
    {13, 1, 1, 1, 30, 700},  // 14 -> cloudy_3
};

// `global_bri` is initialised to 128.0 (`initLight`, 0x43000000) and every
// light-colour scale in `entryLight`/`setLight` is `global_bri * kBriScale`,
// i.e. exactly 1.0 — the light pipeline is a no-op even before the all-zero
// data is taken into account.
inline constexpr float kGlobalBriInit = 128.0f;      // 0x43000000
inline constexpr float kBriScale      = 0.0078125f;  // DAT_001e2e94 = 0x3C000000 = 1/128
inline constexpr float kColorByteToF  = 0.003921569f;// DAT_001e2e98 = 0x3B808081 ~ 1/255

// The `DALScreenAdd` command type emitted by `entryLight`/`setLight` for the
// light+fog state, and the highest type `DALScreenExecCommand` actually
// dispatches.  `kSceneLightCommandType > kScreenCommandMaxHandled` is the
// proof that the command is discarded.
inline constexpr int kSceneLightCommandType    = 9;  // local_d0/local_d8 = 9, slot +0x14
inline constexpr int kScreenCommandMaxHandled  = 7;  // switch cases 0..7, no default
inline constexpr size_t kScreenCommandStride   = 0xcc;  // ExecCommand walk stride

// The live sibling: `WinAddPacketDBCommonInfo` (0x001962a4) emits type 4, and
// `DALScreenExecCommand`'s case 4 reaches `SetDrawBindColor`.  The four
// ALColors it packs are read from `getLightInfo()` at `(3+i)*0x10`, i.e.
// `lightinfo + 0x30/0x40/0x50/0x60` — the all-zero region of every dataset.
inline constexpr int kDbCommonInfoCommandType = 4;
inline constexpr uint32_t kLightInfoColorOffsets[4] = {0x30u, 0x40u, 0x50u, 0x60u};
// Bytes 0x00..0x6F of every shipped dataset are zero — three ALVector light
// directions (0x00/0x10/0x20) and the four ALColors above.
inline constexpr uint32_t kLightInfoZeroPrefixBytes = 0x70u;

// Convenience: the environment BgReadData falls back to when the
// `bg_unitenv` slot is null (`PTR_lightdat_bg_noon_1_005674b0`).
inline constexpr int kSceneLightDefaultEnv = 6;  // lightdat_bg_noon_1

}  // namespace dgf
