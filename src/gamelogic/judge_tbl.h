// judge_tbl.h - the original's judgeTbl (VA 0x425f60), both rows, and the row selector.
//
// WHAT SELECTS THE ROW. Every judge / score / life function of the original indexes judgeTbl (stride 0x1dc bytes) and ScoreTbl
// (stride 0x10c) with the word at getDiaStatus()+0x20 (dia_status = game_status+0x338 = VA 0x6d3630, so the word is VA 0x6d3650 =
// game_status+0x358). That word is the ENJOY-MODE flag ("route_info_flag"): 1 = Enjoy Mode, 0 = Normal Mode. It is written only by
// Get_CopyGameStates 0x1f0790 (1 when loot_states+0x18 != 1, else 0), loot_play 0x1f0bc8 and Get_CopyGameStatesReplay 0x1f0cf4. It is NOT a
// lecture profile: the tutorial runs with flag 0 (its game mode is 1, the flag is 0) and a Normal run started from the route-select page
// is flag 0 / game mode 0. The port mirrors it as GameSession::diaStatus20; judgeProfile() below is the one place that turns it into a
// row index (the original indexes with the raw word; the host clamps anything but 1 to the Normal row).
//
// Readers found with Ghidra + Binary Ninja pseudo-C and an ARM register-tracking scan of the whole ELF (getDiaStatus()+0x20 /
// game_status+0x358 / the absolute word 0x6d3650), 2026-10-27:
//   judgeTbl : judgeGSensor 0x1c6c14 (+ .part 0x1c5eec), getJudgeDist 0x1c5fa0, judgeStopLine 0x1c5fc8, getJudgeStopLineDist 0x1c6234,
//              judgeArriveTime 0x1c6260, getJudgeTimeColor 0x1c6410, judgeLateTime 0x1c6498, judgePassSpeed 0x1c64fc,
//              judgePassStationTime 0x1c65cc, judgePassTime 0x1c6668, judgeOverSpeed 0x1c66e8, judgeOverSpeedATS 0x1c6798,
//              judgeAtcOverSpeed 0x1c682c, judgeNoiseHorn 0x1c6884, getHideHornJudgeDist 0x1c6984, judgeGameManner 0x1c69ac,
//              getJudgeNaviDist 0x1c6d5c, checkPassSpeed 0x1c6d80, checkPassTime 0x1c6e1c
//   ScoreTbl : setStartScore 0x1cb6a4, setBonusScore 0x1cb794, subLifePoint 0x1cbb94, getMaxLife 0x1cbefc
//   the flag itself (== 1 / != 0): procGradeStg 0x1c50c8 (setLifePointDamage on the grade screen), controlItem 0x1c5d78 and endItemJustTime
//              0x1c5ebc (the item runtime), inGameSp 0x1d1ab4, endMapFunc 0x1e7adc, joinMapFunc, setReplayEnjoyData 0x1ebbbc, setReplayData
// Only 9 of the 119 words of the two judgeTbl rows differ (dumped with rd.py from the ELF, FNV-1a of the bytes below):
//   +0x12c..+0x13c lateRepeat   {10,10,5,5,3} -> {20,20,10,10,5}   (judgeLateTime: a late train is charged half as often)
//   +0x170        overspeedCooldown 300 -> 600                      (judgeOverSpeed: the re-arm window doubles)
//   +0x1a8..+0x1b0 hideHornDist tiers 2..4: 50 m -> 80 m
// Every other word - the stop-line windows, arrival / station / pass bands, the G-sensor thresholds, the horn and manner limits - is
// identical in both rows. (Ghidra's plate comments claim station bands {5,2,0} vs {5,5,2} and a tier-4 repeat of 2: both wrong; the ELF
// words are what this file holds.)
//
// The ScoreTbl differences (the visible Enjoy effects) live in scoring.h's kScoreTable; see subLifePoint / setBonusScore there.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace dgf {

struct JudgeTblRow {
    float   stopWindow[5][6];   // +0x000, tier * 0x18: [0] outer window (judgeStopLine: DistStop >= [0] + 0.01 is not judged), [1..5] ladder edges
    float   overrun[5][3];      // +0x078, tier * 0x0c: minor / medium / severe overrun thresholds (DistStop - 0.01 compared)
    int32_t arrivalBand[5][5];  // +0x0b4, tier * 0x14: judgeArriveTime absolute-error bands (s)
    int32_t lateOnset[5];       // +0x118, tier: judgeLateTime / getJudgeTimeColor: seconds late before the first charge
    int32_t lateRepeat[5];      // +0x12c, tier: judgeLateTime: seconds between charges after the onset
    int32_t stationBand[3];     // +0x140: judgePassStationTime bands (s); getJudgeTimeColor's pass-through band is [0]
    float   passSpeedBand[3];   // +0x14c: judgePassSpeed / checkPassSpeed bands (km/h, each + 1.0 in the compare)
    int32_t passTimeBand[3];    // +0x158: judgePassTime / checkPassTime bands (s)
    float   overspeedBand[3];   // +0x164: judgeOverSpeed / judgeOverSpeedATS severity edges (km/h, each + 1.0)
    int32_t overspeedCooldown;  // +0x170: judgeOverSpeed re-arm modulus (frames)
    int32_t longStopStart;      // +0x174: judgeGameManner long-stop onset (frames)
    int32_t longStopRepeat;     // +0x178: judgeGameManner long-stop repeat (seconds)
    int32_t hornPressLimit;     // +0x17c: judgeNoiseHorn presses
    int32_t hornHoldLimit;      // +0x180: judgeNoiseHorn hold frames
    int32_t roughResetFrames;   // +0x184: judgeGameManner rough-control window
    int32_t roughChangeLimit;   // +0x188: judgeGameManner rough-control changes
    float   reaccessDist;       // +0x18c: judgeGameManner re-access distance (m)
    int32_t atcCooldown;        // +0x190: judgeAtcOverSpeed re-arm modulus (frames)
    float   gsensorPenalty;     // +0x194: judgeGSensor penalty threshold
    float   gsensorClear;       // +0x198: judgeGSensor qualification threshold
    int32_t gsensorCooldown;    // +0x19c: judgeGSensor cooldown (frames)
    float   hideHornDist[5];    // +0x1a0, tier: getHideHornJudgeDist (m)
    float   judgeDist[5];       // +0x1b4, tier: getJudgeDist (m)
    int32_t naviIdx[5];         // +0x1c8, tier: getJudgeNaviDist (index into NaviDistTbl)
};
static_assert(sizeof(JudgeTblRow) == 0x1dc, "judgeTbl row stride");
static_assert(offsetof(JudgeTblRow, overrun) == 0x078 && offsetof(JudgeTblRow, arrivalBand) == 0x0b4, "judgeTbl layout");
static_assert(offsetof(JudgeTblRow, lateOnset) == 0x118 && offsetof(JudgeTblRow, lateRepeat) == 0x12c, "judgeTbl layout");
static_assert(offsetof(JudgeTblRow, stationBand) == 0x140 && offsetof(JudgeTblRow, passTimeBand) == 0x158, "judgeTbl layout");
static_assert(offsetof(JudgeTblRow, overspeedCooldown) == 0x170 && offsetof(JudgeTblRow, reaccessDist) == 0x18c, "judgeTbl layout");
static_assert(offsetof(JudgeTblRow, gsensorCooldown) == 0x19c && offsetof(JudgeTblRow, hideHornDist) == 0x1a0, "judgeTbl layout");
static_assert(offsetof(JudgeTblRow, judgeDist) == 0x1b4 && offsetof(JudgeTblRow, naviIdx) == 0x1c8, "judgeTbl layout");

// judgeTbl, _ZL8judgeTbl @ 0x425f60, two rows (row 0 = Normal Mode, row 1 = Enjoy Mode). Values read verbatim from the ELF.
inline constexpr JudgeTblRow kJudgeTbl[2] = {
    {   // row 0: VA 0x425f60
        // stopWindow[tier][6] (+0x000, tier * 0x18)
        {
            {5.0f, 5.0f, 4.0f, 3.0f, 0.3f, 0.0f},
            {5.0f, 5.0f, 4.0f, 3.0f, 0.3f, 0.0f},
            {4.0f, 4.0f, 3.0f, 2.0f, 0.3f, 0.0f},
            {3.0f, 3.0f, 2.0f, 1.0f, 0.3f, 0.0f},
            {2.0f, 2.0f, 1.0f, 0.6f, 0.3f, 0.0f},
        },
        // overrun[tier][3] (+0x078, tier * 0xc)
        {
            {-5.0f, -10.0f, -20.0f},
            {-5.0f, -10.0f, -20.0f},
            {-4.0f, -10.0f, -20.0f},
            {-3.0f, -10.0f, -20.0f},
            {-2.0f, -10.0f, -20.0f},
        },
        // arrivalBand[tier][5] (+0x0b4, tier * 0x14)
        {
            {10, 8, 6, 2, 0},
            {10, 8, 6, 2, 0},
            {8, 6, 4, 2, 0},
            {8, 6, 4, 2, 0},
            {5, 4, 3, 2, 0},
        },
        {15, 15, 10, 10, 6},   // lateOnset[tier] (+0x118)
        {10, 10, 5, 5, 3},   // lateRepeat[tier] (+0x12c)
        {5, 2, 0},   // stationBand (+0x140)
        {2.0f, 1.0f, 0.0f},   // passSpeedBand (+0x14c)
        {3, 1, 0},   // passTimeBand (+0x158)
        {5.0f, 10.0f, 20.0f},   // overspeedBand (+0x164)
        300,   // overspeedCooldown (+0x170)
        1800,   // longStopStart (+0x174)
        5,   // longStopRepeat (+0x178)
        5,   // hornPressLimit (+0x17c)
        300,   // hornHoldLimit (+0x180)
        30,   // roughResetFrames (+0x184)
        10,   // roughChangeLimit (+0x188)
        50.0f,   // reaccessDist (+0x18c)
        300,   // atcCooldown (+0x190)
        90.0f,   // gsensorPenalty (+0x194)
        70.0f,   // gsensorClear (+0x198)
        300,   // gsensorCooldown (+0x19c)
        {100.0f, 100.0f, 50.0f, 50.0f, 50.0f},   // hideHornDist[tier] (+0x1a0)
        {300.0f, 300.0f, 250.0f, 250.0f, 200.0f},   // judgeDist[tier] (+0x1b4)
        {4, 4, 3, 3, 2},   // naviIdx[tier] (+0x1c8)
    },
    {   // row 1: VA 0x42613c
        // stopWindow[tier][6] (+0x000, tier * 0x18)
        {
            {5.0f, 5.0f, 4.0f, 3.0f, 0.3f, 0.0f},
            {5.0f, 5.0f, 4.0f, 3.0f, 0.3f, 0.0f},
            {4.0f, 4.0f, 3.0f, 2.0f, 0.3f, 0.0f},
            {3.0f, 3.0f, 2.0f, 1.0f, 0.3f, 0.0f},
            {2.0f, 2.0f, 1.0f, 0.6f, 0.3f, 0.0f},
        },
        // overrun[tier][3] (+0x078, tier * 0xc)
        {
            {-5.0f, -10.0f, -20.0f},
            {-5.0f, -10.0f, -20.0f},
            {-4.0f, -10.0f, -20.0f},
            {-3.0f, -10.0f, -20.0f},
            {-2.0f, -10.0f, -20.0f},
        },
        // arrivalBand[tier][5] (+0x0b4, tier * 0x14)
        {
            {10, 8, 6, 2, 0},
            {10, 8, 6, 2, 0},
            {8, 6, 4, 2, 0},
            {8, 6, 4, 2, 0},
            {5, 4, 3, 2, 0},
        },
        {15, 15, 10, 10, 6},   // lateOnset[tier] (+0x118)
        {20, 20, 10, 10, 5},   // lateRepeat[tier] (+0x12c)
        {5, 2, 0},   // stationBand (+0x140)
        {2.0f, 1.0f, 0.0f},   // passSpeedBand (+0x14c)
        {3, 1, 0},   // passTimeBand (+0x158)
        {5.0f, 10.0f, 20.0f},   // overspeedBand (+0x164)
        600,   // overspeedCooldown (+0x170)
        1800,   // longStopStart (+0x174)
        5,   // longStopRepeat (+0x178)
        5,   // hornPressLimit (+0x17c)
        300,   // hornHoldLimit (+0x180)
        30,   // roughResetFrames (+0x184)
        10,   // roughChangeLimit (+0x188)
        50.0f,   // reaccessDist (+0x18c)
        300,   // atcCooldown (+0x190)
        90.0f,   // gsensorPenalty (+0x194)
        70.0f,   // gsensorClear (+0x198)
        300,   // gsensorCooldown (+0x19c)
        {100.0f, 100.0f, 80.0f, 80.0f, 80.0f},   // hideHornDist[tier] (+0x1a0)
        {300.0f, 300.0f, 250.0f, 250.0f, 200.0f},   // judgeDist[tier] (+0x1b4)
        {4, 4, 3, 3, 2},   // naviIdx[tier] (+0x1c8)
    },
};

// FNV-1a over the 0x1dc bytes of each row as dumped from the ELF (python3 rd.py 425f60 476 / 42613c 476), 2026-10-27: the unit test
// (tests/enjoy_judge_test.cpp) recomputes them over kJudgeTbl so a transcription slip cannot hide.
inline constexpr uint32_t kJudgeTblFnvRow0 = 0x46af0b85u;
inline constexpr uint32_t kJudgeTblFnvRow1 = 0xfcc07ae2u;

inline uint32_t judgeTblRowFnv(int row) {
    uint8_t b[sizeof(JudgeTblRow)];
    std::memcpy(b, &kJudgeTbl[row ? 1 : 0], sizeof b);
    uint32_t h = 0x811c9dc5u;
    for (uint8_t x : b) { h ^= x; h *= 0x01000193u; }
    return h;
}

// The row index of the original's `0x1dc * getDiaStatus()->word20 + &judgeTbl` / `0x10c * word20 + &ScoreTbl`: the Enjoy-mode flag.
inline constexpr int judgeProfile(int diaStatus20) { return diaStatus20 == 1 ? 1 : 0; }

inline const JudgeTblRow& judgeTblRow(int diaStatus20) { return kJudgeTbl[judgeProfile(diaStatus20)]; }

inline constexpr int judgeTier(int tier) { return tier < 0 ? 0 : (tier > 4 ? 4 : tier); }

}  // namespace dgf
