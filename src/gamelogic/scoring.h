// scoring.h — Score tracking and penalty system (clean-room reimplementation of Block F).
// Spec: BLOCK_F_SCORE.md, spec/tables/score_judge_tables.md, spec/calls/scoring_menu_call_graphs.md.
// This is NEW code written against the spec, not decompiled C.

#pragma once
#include "core_types.h"
#include "judge_tbl.h"
#include <cstdint>
#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace dgf {

// ── ScoreTbl (0x429760) ──
// The local ELF symbol is exactly two rows of 67 int32 values. The first 41
// values contain start/bonus data; the penalty subtable begins at row+0xa4.
constexpr int kScoreTblProfileStride = 0x10C;
constexpr int kScoreTblProfileCount = 2;
constexpr int kScoreTblEntriesPerProfile = 0x43;
constexpr int kScoreTblPenaltyOffset = 0x29;

struct ScoreTableProfile {
    int32_t value[kScoreTblEntriesPerProfile];
};
static_assert(sizeof(ScoreTableProfile) == 0x10C, "ScoreTableProfile layout");

struct ScoreTable {
    ScoreTableProfile profile[kScoreTblProfileCount];
};
static_assert(sizeof(ScoreTable) == 0x218, "ScoreTable layout");

// ── ScoreTbl (0x429760) — EXACT ELF values (2026-08-13o) ──
// The prior hardcoded rows drifted from the shipped table at row0[28..29]
// ((25,10) vs the authored (50,100)); read verbatim from the ELF's
// _ZL8ScoreTbl (536 bytes, 2 x 67 int32; tools + the function-comparison
// doc verify). Keep this block as the byte-exact source of truth.
inline constexpr ScoreTable kScoreTable{{
    {{
        100, 90, 80, 70, 50, 50, 10, 50,
        100, 200, 400, 20, 40, 60, 80, 100,
        20, 50, 100, 1, 5, 15, 10, 30,
        50, 10, 100, 25, 50, 100, 25, 25,
        10, 50, 10, 10, 10, 20, 200, 100,
        400, -10, -20, -20, -20, -10, -10, -10,
        -20, -20, -10, -5, -5, -10, -5, -10,
        -5, -5, -10, -20, -5, -10, -10, -10,
        -20, -15, -15,
    }},
    {{
        100, 90, 80, 70, 50, 20, 20, 30,
        50, 100, 200, 40, 50, 60, 70, 80,
        30, 50, 80, 5, 5, 10, 20, 30,
        40, 15, 80, 0, 0, 0, 25, 25,
        10, 0, 10, 10, 10, 20, 200, 100,
        400, -5, -10, -10, -10, -5, -5, -5,
        -10, -20, -5, 0, 0, 0, -5, -5,
        0, 0, -5, 0, -5, -5, -5, -5,
        -10, -5, -5,
    }}
}};

inline int scoreTableStartValue(int profile, int scheduleType) {
    if (profile < 0 || profile >= kScoreTblProfileCount ||
        scheduleType < 0 || scheduleType >= kScoreTblEntriesPerProfile) {
        return 0;
    }
    return kScoreTable.profile[profile].value[scheduleType];
}

inline int scoreTablePenaltyValue(int profile, int category, int severity) {
    if (profile < 0 || profile >= kScoreTblProfileCount) return 0;
    const int* values = kScoreTable.profile[profile].value;
    switch (category) {
    case 0:
        return (severity >= 0 && severity <= 2)
                   ? values[kScoreTblPenaltyOffset + severity] : 0;
    case 1: return values[kScoreTblPenaltyOffset + 3];
    case 2:
        return (severity >= 0 && severity <= 3)
                   ? values[kScoreTblPenaltyOffset + 4 + severity] : 0;
    case 3: return values[kScoreTblPenaltyOffset + 8];
    case 4: return values[kScoreTblPenaltyOffset + 9];
    case 5: return values[kScoreTblPenaltyOffset + 10];
    case 6: return values[kScoreTblPenaltyOffset + 11];
    case 7: return values[kScoreTblPenaltyOffset + 12];
    case 8: return values[kScoreTblPenaltyOffset + 13];
    case 9: return values[kScoreTblPenaltyOffset + 17];
    case 10: return values[kScoreTblPenaltyOffset + 18];
    case 0xb: return values[kScoreTblPenaltyOffset + 21];
    case 0xc: return values[kScoreTblPenaltyOffset + 22];
    case 0xd: return values[kScoreTblPenaltyOffset + 23];
    case 0xe: return values[kScoreTblPenaltyOffset + 24];
    default: return 0;
    }
}

inline int scoreTableBonusValue(int profile, int bonusType) {
    if (profile < 0 || profile >= kScoreTblProfileCount ||
        bonusType < 0 || bonusType > 0x29) return 0;
    int index;
    if (bonusType <= 0x12) index = 6 + bonusType;
    else if (bonusType <= 0x1b) index = 25;
    else if (bonusType <= 0x1f) index = bonusType - 2;
    else if (bonusType >= 0x20 && bonusType <= 0x29) {
        // 2026-08-13 (cycle 34): the bonus rows 0x20..0x29 are the ELF's
        // setBonusScore tbh bodies — DISASSEMBLED, not the doc guesses:
        // each case loads ScoreTbl rows 31..40 (the case-INDEX = the
        // bonus TYPE; the call-site anchors: setAtcLimit passes 0x24,
        // controlHorn 0x21, controlAts 0x23, setSpeedLimitEvent 0x25;
        // 0x13..0x1b share row 25 per the spec; row 30 is skipped).
        //  0x20 hide-horn -> row 31, 0x21 visible-horn -> 32,
        //  0x22 door -> 33, 0x23 ATS-safe -> 34, 0x24 ant-ATC -> 35,
        //  0x25 ant-limit -> 36, 0x26 smooth-ride -> 37,
        //  0x27 join-speed -> 38, 0x28 join-horn -> 39,
        //  0x29 join-stop -> 40 (the 400 exact-stop value).
        return kScoreTable.profile[profile].value[31 + (bonusType - 0x20)];
    } else {
        index = bonusType - 1;
    }
    return kScoreTable.profile[profile].value[index];
}
// The complete binary table is judge_tbl.h (kJudgeTbl, both 0x1dc-byte rows verbatim from the ELF, row = the Enjoy-mode flag
// getDiaStatus()+0x20, see judgeProfile()). JudgeTimingProfile is the slice of a row the scoring helpers below consume; it is BUILT
// from kJudgeTbl, not retyped (the earlier hand-typed copy had a wrong row-1 station band {5,5,2}: the ELF has {5,2,0} in both rows).
struct JudgeTimingProfile {
    int32_t arrivalTimeBand[5][5]; // +0x0b4: tier, then five absolute-error bands
    int32_t stationTimeBand[3];    // +0x140: judgePassStationTime
    int32_t passTimeBand[3];       // +0x158: judgePassTime/checkPassTime
    float hideHornDistance[5];     // +0x1a0: tier-indexed metres
    float judgeDistance[5];        // +0x1b4: tier-indexed metres
};

struct ScoreStatus;  // defined below (0x6D3300 layout)
inline void setBonusScore(ScoreStatus&, int, int profile);  // defined below

// 0x1c697d judgeHideHorn(int) — hide-horn judgment: awards bonus type 0x20
// (BLOCK_F_SCORE.md category value for the horn-hiding bonus).
inline void judgeHideHorn(ScoreStatus& score, int profile = 0) {
    setBonusScore(score, 0x20, profile);
}

// 0x1c6985 getHideHornJudgeDist() — judgeTbl row +0x1a0 + 4 * tier (Ghidra and Binary Ninja agree: BN reads
// 0x426100 + ((flag * 0x77 + tier) << 2)): Normal [100,100,50,50,50] m, Enjoy [100,100,80,80,80] m.
inline float getHideHornJudgeDist(int profile, int tier) {
    if (profile < 0 || profile > 1 || tier < 0 || tier > 4) return 0.0f;
    return kJudgeTbl[profile].hideHornDist[tier];
}

namespace judge_detail {
constexpr JudgeTimingProfile timingOf(const JudgeTblRow& r) {
    JudgeTimingProfile p{};
    for (int t = 0; t < 5; ++t) {
        for (int i = 0; i < 5; ++i) p.arrivalTimeBand[t][i] = r.arrivalBand[t][i];
        p.hideHornDistance[t] = r.hideHornDist[t];
        p.judgeDistance[t] = r.judgeDist[t];
    }
    for (int i = 0; i < 3; ++i) {
        p.stationTimeBand[i] = r.stationBand[i];
        p.passTimeBand[i] = r.passTimeBand[i];
    }
    return p;
}
}  // namespace judge_detail

inline constexpr JudgeTimingProfile kJudgeTimingProfiles[2]{
    judge_detail::timingOf(kJudgeTbl[0]),
    judge_detail::timingOf(kJudgeTbl[1]),
};

inline const JudgeTimingProfile* judgeTimingProfile(int profile) {
    return profile >= 0 && profile < 2 ? &kJudgeTimingProfiles[profile] : nullptr;
}

// judgeTbl +0x118 late_onset_seconds[tier] (bytes read from the ELF at 0x426078: 15 15 10 10 6; the second profile row, +0x1dc, holds the same
// values). getJudgeTimeColor 0x1c6410 (Ghidra and Binary Ninja): `if (p >= late_onset[tier]) return 2`.
inline constexpr int kJudgeLateOnset[5] = {15, 15, 10, 10, 6};

// 0x1c6410 getJudgeTimeColor(p), p = now - scheduled arrival (the argument __update_drawtime 0x1cdb48 passes: `getJudgeTimeColor(*live - sched)`).
// Late onset first (2); else the grading band is arrivalTimeBand[tier][0] (+0xb4 + tier*0x14: 10 10 8 8 5) when getStationStop of the next station
// is 1, or stationTimeBand[0] (+0x140: 5) when the next station is passed; p > band -> 1, p >= -band -> 0, else 3. tier = getDiaStatus()+0x14,
// profile = getDiaStatus()+0x20 (the row stride 0x1dc).
inline int judgeTimeColorBand(int p, bool nextStationStops, int profile, int tier) {
    if (profile < 0 || profile > 1) profile = 0;
    if (tier < 0) tier = 0;
    if (tier > 4) tier = 4;
    if (p >= kJudgeTbl[profile].lateOnset[tier]) return 2;
    const int band = nextStationStops ? kJudgeTimingProfiles[profile].arrivalTimeBand[tier][0]
                                      : kJudgeTimingProfiles[profile].stationTimeBand[0];
    if (p > band) return 1;
    if (p >= -band) return 0;
    return 3;
}

inline int judgeAbsError(int value) {
    return value < 0 ? -value : value;
}

// Returns bonus type 5..9, or -1 when the arrival-time band is missed or a
// stop-line penalty has already disqualified arrival scoring.
inline int judgeArriveTimeBonusType(int profile, int tier, int timeError,
                                    int stopLinePenaltyAccum) {
    const JudgeTimingProfile* table = judgeTimingProfile(profile);
    if (!table || tier < 0 || tier >= 5 || stopLinePenaltyAccum != 0) return -1;
    const int error = judgeAbsError(timeError);
    const int* band = table->arrivalTimeBand[tier];
    if (error > band[0]) return -1;
    for (int i = 1; i < 5; ++i) {
        if (error > band[i]) return 4 + i;
    }
    return 9;
}

// Returns bonus type 0xa..0xc, or -1 when outside the station-arrival band.
inline int judgePassStationTimeBonusType(int profile, int timeError) {
    const JudgeTimingProfile* table = judgeTimingProfile(profile);
    if (!table) return -1;
    const int error = judgeAbsError(timeError);
    if (error > table->stationTimeBand[0]) return -1;
    if (error > table->stationTimeBand[1]) return 0xa;
    if (error > table->stationTimeBand[2]) return 0xb;
    return 0xc;
}

// Returns bonus type 0x10..0x12, or -1 when outside the pass-point band.
inline int judgePassTimeBonusType(int profile, int timeError) {
    const JudgeTimingProfile* table = judgeTimingProfile(profile);
    if (!table) return -1;
    const int error = judgeAbsError(timeError);
    if (error > table->passTimeBand[0]) return -1;
    if (error > table->passTimeBand[1]) return 0x10;
    if (error > table->passTimeBand[2]) return 0x11;
    return 0x12;
}

inline float judgeDistanceForTier(int profile, int tier) {
    const JudgeTimingProfile* table = judgeTimingProfile(profile);
    return table && tier >= 0 && tier < 5 ? table->judgeDistance[tier] : 0.0f;
}

// ── Penalty categories (BLOCK_F_SCORE.md F1-F2) ──
// All 14 categories confirmed via subLifePoint callers (spec/calls/scoring_menu_call_graphs.md).
enum class PenaltyCat : int {
    StopLine        = 0,  // judgeStopLine — stop position overrun
    LateTime        = 1,  // judgeLateTime — train lateness
    OverSpeed       = 2,  // judgeOverSpeed / judgeOverSpeedATS
    LongStop        = 3,  // judgeGameManner — stopped too long (1800+ frames)
    Reserved4       = 4,  // unused/reserved
    OpenDoorRun     = 5,  // judgeOpenDoorRun — notch>0 with brake==0 before departure
    RoughControl    = 6,  // judgeGameManner — 10+ notch/brake changes in 30 frames
    GSensor         = 7,  // judgeGSensor — G-sensor power >= 90
    MaxBrakeMoving  = 8,  // judgeGameManner — max brake while moving
    HornNoise       = 9,  // judgeNoiseHorn — 5 horn presses OR 300-frame hold
    ReAccessNear    = 10, // judgeGameManner — notch increase within 50m of station
    AtcOverSpeed    = 0xB,// judgeAtcOverSpeed — ATC overspeed
    AtsAckTimeout   = 0xC,// controlAts — ATS acknowledgment timeout (300 frames)
    AnnounceFail    = 0xD,// MakeAnnouceQuestion — conductor announcement failure
    WrongDoorSide   = 0xE,// CheckConductorRunDoor/CheckDoorClose — wrong door side/timeout
};

// ── Score state (matches score_status at 0x6D3300) ──
struct ScoreStatus {
    int  life = 100;       // +0x00: life points (starts at 100, clamps to 0)
    int  totalBonus = 0;   // +0x04: total bonus (cap 999999)
    int  chainCount = 0;   // +0x08: chain count (resets on penalty, max 999)
    int  maxChain = 0;     // +0x0C: max chain
    int  stopGrade = 0;    // +0x14: stop position grade (0=none, 1=bonus, 2=penalty)
    int  kiraStarFlash = 0;   // outKiraStar (BLOCK_F): the exact-stop ★
                              // flash window — set 30 frames by the exact
                              // band at ARRIVAL, decremented by the sim
                              // tick; the HUD draws the star while > 0
    int  stopBonusType = -1;  // judgeArriveTime input: the stop bonus type
                              // awarded at the LAST judged stop (0 = good
                              // band 10pts, 4 = exact band 400pts; -1 =
                              // unjudged/too-short, BLOCK_F stop-bonus types)
    int  stopOverrun = 0;     // judgeArriveTime input: stop-line penalty
                              // fired at the LAST judged stop (overrun or
                              // severe override — the grade collapses to 0)
    int  penaltyAccum[16] = {}; // +0xC0 + 4*category: per-category penalty accumulator (floor -999)
    int  bonusAccum[42] = {};   // +0x18 + 4*type: per-type bonus accumulator (cap 99999)

    void init() {
        life = 100;
        totalBonus = 0;
        chainCount = 0;
        stopGrade = 0;
        kiraStarFlash = 0;
        stopBonusType = -1;
        stopOverrun = 0;
        for (auto& v : penaltyAccum) v = 0;
        for (auto& v : bonusAccum) v = 0;
    }
};

// ── judgeArriveStationGrade — the persisted per-station grade byte ──
// BLOCK_F_SCORE.md (judgeArriveTime's pre-existing comment + the
// setClearData cross-ref): station_grade is 0 when neither the stop nor the
// arrival-timing judgment produced a qualifying bonus (or an overrun penalty
// occurred), 1 for stop bonus type 0/1, 2 for stop bonus type 2-4, and 3
// only when BOTH the stop bonus was type 3/4 AND the arrival bonus was type
// 7-9 (excellence on both precision-stop and precision-timing).
// Grade value semantics: 0 worst .. 3 best (the route clear_rank maps
// min-grade 0-3 → rank 1-4 per BLOCK_G G4a). The stop-line judge emits only
// types 0 and 4 in the clean-room slice (the intermediate 10/100-point bands
// aren't separated), which still hits the documented classes.
inline int judgeArriveStationGrade(int stopBonusType, int arrivalBonusType,
                                   int overrun) {
    if (overrun) return 0;
    if (stopBonusType >= 3 && arrivalBonusType >= 7) return 3;
    if (stopBonusType >= 0 && stopBonusType <= 1) return 1;
    if (stopBonusType >= 2) return 2;
    return 0;  // unjudged / no qualifying bonus
}

// ── subLifePoint (0x1cbb94) — penalty deduction ──
// `profile` = the Enjoy-mode flag (getDiaStatus()+0x20, judgeProfile()): the ScoreTbl row of the penalty value. Ghidra and Binary Ninja agree:
//   value = ScoreTbl[flag].value[0x29 + slot(category, severity)]; if (value != 0) { inScoresubj(cat + 0x2a); chain = 0;
//   accum[cat] = max(accum[cat] + value, -999);
//   if (getGameMode() != 1 && flag == 0) { SePlay(0x3b); life = max(life + value, 0); } }
// So in Normal Mode (flag 0) a driver run (game mode != 1) loses life and plays the penalty sound; in Enjoy Mode (flag 1) - and in the tutorial,
// game mode 1 - the penalty only lands in the accumulator and resets the chain (the grade screen charges the Enjoy-mode manner total with
// setLifePointDamage, procGradeStg 0x1c50c8). The Enjoy row (ScoreTbl row 1) has 0 for categories 5, 6, 7 and 10 and halves most others, so those
// four are completely silent there: no caption, no chain reset, no accumulator.
// The original's first instruction is the judgment-suppression early exit `if (GameCondition << 0x19 < 0) return` (0x1cbb94: movw/movt
// r3 = 0x6d74cc GameCondition; ldr; lsls r3, r3, #25; bpl; bx lr): the shifted-out sign bit is bit 31 - 25 = 6, GameCond::SUPPRESSION_6
// (0x40). (An earlier port read the shift count as the bit number, 25.) The direct callers pass the condition word; the default 0 never
// suppresses.
inline constexpr int kJudgmentSuppressBit = GameCond::SUPPRESSION_6;
inline void subLifePoint(ScoreStatus& score, int category, int severity, int gameMode, int profile,
                         int gameCondition = 0) {
    if ((gameCondition & kJudgmentSuppressBit) != 0) return;

    const int penaltyValue = scoreTablePenaltyValue(profile, category, severity);

    if (std::getenv("DGF_LIFE_DBG"))
        std::fprintf(stderr, "[life-call] cat=%d sev=%d profile=%d mode=%d penalty=%d life=%d\n", category, severity, profile,
                     gameMode, penaltyValue, score.life);
    if (penaltyValue == 0) return;

    // 0x1cbbf0: inScoresubj(category + 0x2a) precedes the accumulators (null hook unless DGF_REACTION=1).
    if (p_inScoresubjHook) p_inScoresubjHook(category + 0x2a);

    // Category score accumulation (floor -999)
    if (category >= 0 && category < 16) {
        score.penaltyAccum[category] += penaltyValue;
        if (score.penaltyAccum[category] < -999) score.penaltyAccum[category] = -999;
    }

    // Reset chain count on penalty
    score.chainCount = 0;

    // Life reduction (only when gameMode != 1 AND the Enjoy flag is 0)
    if (gameMode != static_cast<int>(GameMode::Lecture) && judgeProfile(profile) == 0) {
        if (p_sePlayHook) p_sePlayHook(0x3b);   // 0x1cbc26: SePlay(0x3b), the penalty sound (before the life is reduced)
        int newLife = penaltyValue + score.life;
        if (newLife < 0) newLife = 0;
        if (newLife != score.life && std::getenv("DGF_LIFE_DBG")) {
            std::fprintf(stderr, "[life] %d -> %d (cat=%d sev=%d penalty=%d)\n",
                         score.life, newLife, category, severity, penaltyValue);
        }
        score.life = newLife;
    }
}

// ── setBonusScore (0x1cb794) — bonus award ──
// Ghidra and Binary Ninja agree: value = ScoreTbl[row] (row = the Enjoy flag); doubled while optiondata +0x14 is 0 (data_6e1820); the award is made once, twice
// while an item doubles the score (checkItemWScore() == 1; the item HUD then shows its star once: inKiraStar(whichUseItemNow(3), 0, 0x32), 0x1cbb76). Each pass
// raises the chain (cap 999), scores min(ScoreTbl[5] (the chain limit: 50 Normal / 20 Enjoy), chain) * value, hands (chain, points) to setChainScore (the popup)
// and adds the points to the bonus's accumulator (cap 99999), the total (cap 999999) and the best chain.
inline void setBonusScore(ScoreStatus& score, int bonusType, int profile = 0) {
    if (bonusType < 0 || bonusType >= 42) return;
    int value = scoreTableBonusValue(profile, bonusType);
    if (value == 0) return;
    if (p_bonusOptionOnHook && !p_bonusOptionOnHook()) value <<= 1;            // 0x1cb794: `if (!data_6e1820) r7_1 <<= 1`
    const int limit = kScoreTable.profile[profile >= 0 && profile < kScoreTblProfileCount ? profile : 0].value[5];   // *(0x10c * tier + &ScoreTbl[5])
    const bool twice = p_bonusItemTwiceHook && p_bonusItemTwiceHook();         // checkItemWScore() == 1 -> twice
    const int passes = twice ? 2 : 1;
    if (twice && p_bonusItemKiraHook) p_bonusItemKiraHook();                   // inKiraStar(whichUseItemNow(3), 0, 0x32): the item HUD (null = not drawn)
    for (int pass = 0; pass < passes; ++pass) {
        // 0x1cbb8c: inScoresubj(bonusType) on the first pass of the award loop (null hook unless DGF_REACTION=1).
        if (pass == 0 && p_inScoresubjHook) p_inScoresubjHook(bonusType);
        int chain = score.chainCount + 1;
        if (chain >= 0x3e8) chain = 0x3e7;
        score.chainCount = chain;
        const int points = (limit >= chain ? chain : limit) * value;
        {   // DGF_CHAIN_DBG=1 (diagnostic, default off): every award that queues a chain popup cell (the original's setBonusScore 0x1cb794 -> setChainScore 0x1cc998)
            static const bool dbg = std::getenv("DGF_CHAIN_DBG") != nullptr;
            if (dbg) std::fprintf(stderr, "[bonus] type=%d value=%d chain=%d points=%d pass=%d\n", bonusType, value, chain, points, pass);
        }
        if (p_chainScoreHook) p_chainScoreHook(chain, points);
        score.bonusAccum[bonusType] += points;
        if (score.bonusAccum[bonusType] >= 0x1869f) score.bonusAccum[bonusType] = 0x1869f;
        score.totalBonus += points;
        if (score.totalBonus >= 999999) score.totalBonus = 999999;
        if (score.maxChain < chain) score.maxChain = chain;
    }
}

// G7: two-train coupling judgment (joinMapFunc): a 2-6 km/h approach wins
// the coupling bonus (type 39); stopping 2.75-3.26 m short of the marker
// wins the stop-accuracy bonus (type 41), otherwise the over-stop penalty.
// `profile` = the Enjoy-mode flag (setBonusScore / subLifePoint select their ScoreTbl row with it), `gameMode` the game mode of the
// run (subLifePoint's life gate); both used to be hard-wired to 0 here.
inline void judgeCoupling(float approachKmh, float distStopM,
                          ScoreStatus& score, int profile = 0, int gameMode = 0) {
    if (approachKmh >= 2.0f && approachKmh <= 6.0f) {
        setBonusScore(score, 39, profile);
    }
    if (distStopM >= 2.75f && distStopM <= 3.26f) {
        setBonusScore(score, 41, profile);
    } else {
        subLifePoint(score, static_cast<int>(PenaltyCat::StopLine), 2, gameMode, profile);
    }
}

// ── judgeOverSpeed (0x1c66e8) — Category 2, Severities 0-3 ──
// speed_excess = current_speed - limit; the severity bands are the shipped
// 5/10/20 km/h rows (judgeTbl +0x164/+0x168/+0x16C) each PLUS 1 km/h.
//
// The COOLDOWN is a modulo ref-counter, not a "have I fired yet" latch, and
// getting that wrong is what made a driven Yamanote run unsurvivable (life
// 100 -> 0 in 193 m; see UNRESOLVED_ITEMS 2026-08-12i).  The original at
// 0x1c66e8 reads:
//
//     if (overSpdCnt > 0) {
//         overSpdCnt = (overSpdCnt + 1) % cooldown;   // ticks EVERY call
//         if (overSpdCnt != 0) return;
//     }
//     if (!(excess > 0.0f)) return;
//     ... severity ladder ...
//     subLifePoint(2, severity);
//     overSpdCnt = 1;
//
// The clean room previously never advanced the counter (it only ever assigned
// 1), so `overSpdCnt < cooldown` was permanently true and the cooldown was
// inert — the only thing that could ever re-arm a penalty was the caller
// force-resetting the counter to 0, which it did on every under-limit frame.
// Cruising ON the limit therefore charged -10 on every crossing rather than
// once per 300 frames.  Both halves are fixed: the counter ticks here, and the
// caller no longer resets it (the original resets only via initJudgeOverSpeed,
// when the active limit itself changes).
inline void judgeOverSpeed(ScoreStatus& score, float speedExcess, int gameMode, int profile, int& overSpdCnt, int overSpdCooldown) {
    if (overSpdCnt > 0) {
        if (overSpdCooldown <= 0) return;
        overSpdCnt = (overSpdCnt + 1) % overSpdCooldown;
        if (overSpdCnt != 0) return;
    }
    if (!(speedExcess > 0.0f)) return;

    const float* ob = kJudgeTbl[judgeProfile(profile)].overspeedBand;   // judgeTbl +0x164/+0x168/+0x16c = 5/10/20 in both rows
    float threshold0 = ob[0] + 1.0f;  // 6 km/h
    float threshold1 = ob[1] + 1.0f;  // 11 km/h
    float threshold2 = ob[2] + 1.0f;  // 21 km/h

    int severity;
    if (speedExcess < threshold0) severity = 0;
    else if (speedExcess < threshold1) severity = 1;
    else if (speedExcess < threshold2) severity = 2;
    else severity = 3;

    subLifePoint(score, static_cast<int>(PenaltyCat::OverSpeed), severity, gameMode, profile);
    overSpdCnt = 1;
}

// judgeOverSpeed's re-arm modulus: judgeTbl +0x170 of the Enjoy-flag row (Ghidra + BN 0x1c66e8 `idivmod(cnt + 1, row[0x170])`):
// 300 frames in Normal Mode, 600 in Enjoy Mode (a limit-breaking train is charged half as often).
inline int overSpeedCooldown(int profile) { return kJudgeTbl[judgeProfile(profile)].overspeedCooldown; }

// ── judgeOverSpeedATS (0x1c6798) — Category 2, called by controlAts (0x1bd220) at every ATS hit ──
// Ghidra and Binary Ninja agree: `if (excess > 0) subLifePoint(2, severity)` with the severity ladder of judgeOverSpeed (bands +0x164/
// +0x168/+0x16c each + 1.0) but NO cooldown counter and no checkSpeedOverLect. (controlAtsStep used to go through judgeOverSpeed's
// counter, which swallowed every ATS penalty after the first one of a run.)
// The firing rate is the caller's (controlAts only invokes it at the atsChk arm transitions, 0x1bd8a6 / 0x1bd946); `gameCondition` is the
// word subLifePoint tests for its suppression bit.
inline void judgeOverSpeedATS(ScoreStatus& score, float speedExcess, int gameMode, int profile, int gameCondition = 0) {
    if (!(speedExcess > 0.0f)) return;
    const float* ob = kJudgeTbl[judgeProfile(profile)].overspeedBand;
    int severity;
    if (speedExcess < ob[0] + 1.0f) severity = 0;
    else if (speedExcess < ob[1] + 1.0f) severity = 1;
    else if (speedExcess < ob[2] + 1.0f) severity = 2;
    else severity = 3;
    subLifePoint(score, static_cast<int>(PenaltyCat::OverSpeed), severity, gameMode, profile, gameCondition);
}

// resetOverSpeedCooldown (the original's initJudgeOverSpeed) — the original's counter reset, called when the active
// speed limit CHANGES (controlSpeedLimit), not when the train dips back under
// it.  A fresh limit gets a fresh cooldown; merely slowing down does not.
inline void resetOverSpeedCooldown(int& overSpdCnt) { overSpdCnt = 0; }

// ── judgeLateTime (0x1c6498) — Category 1 ──
// Called by TimeCtl (0x2137ec) once per simulated second with (Time now - Time scheduled). Ghidra and Binary Ninja agree:
//     if (getGameMode() != 2) {                                     // only the conductor mode 2 skips (no mode-3 gate)
//         if (delta == 0x3c) PlayKanko_LateStation();
//         onset = judgeTbl[flag].lateOnset[tier];                    // +0x118 + 4 * tier: {15,15,10,10,6} in both rows
//         if (delta >= onset && (delta - onset) % judgeTbl[flag].lateRepeat[tier] == 0)   // +0x12c + 4 * tier (BN reads 0x42608c)
//             { inReaction(1); subLifePoint(1, 0); }                 // Normal {10,10,5,5,3} s, Enjoy {20,20,10,10,5} s between charges
//     }
// `profile` is the Enjoy flag (judgeProfile(getDiaStatus()+0x20)), `tier` getDiaStatus()+0x14. (The clean room used to charge EVERY
// second once more than 15 s late, at every tier, and skipped mode 3: neither is in the binary.)
inline void judgeLateTime(ScoreStatus& score, int timeDelta, int gameMode, int profile, int tier = 0) {
    if (gameMode == 2) return;
    if (timeDelta == 0x3c && p_gameSoundHook) p_gameSoundHook(GsLateStation, 0);   // 0x1c64f4: PlayKanko_LateStation() at exactly 60 s late
    const JudgeTblRow& row = kJudgeTbl[judgeProfile(profile)];
    const int t = judgeTier(tier);
    const int onset = row.lateOnset[t];
    if (timeDelta < onset) return;
    if ((timeDelta - onset) % row.lateRepeat[t] != 0) return;
    if (p_inReactionHook) p_inReactionHook(1);   // 0x1c64e4: inReaction(1), then 0x1c64f0 tail-calls subLifePoint(1, 0) (null hook unless DGF_REACTION=1)
    subLifePoint(score, static_cast<int>(PenaltyCat::LateTime), 0, gameMode, profile);
}

// ── Difficulty-tier stop windows (BLOCK_H H3, judgeTbl 0x425F60 stride
// 0x1DC × 6 floats; tier from getDiaStatus()+0x14, 0-4) ──
// Per-tier tuple: (outer short, band1, band2, exact window, overrun 1,
// overrun 2, overrun 3).
struct StopLineTier {
    float outer; float band1; float band2; float exact;
    float over1; float over2; float over3;
    float outerBand = 0.0f;   // stop_window[tier][1] (judgeStopLine's "inside the window" test; equal to [0] in every shipped row)
    float zero = 0.0f;        // stop_window[tier][5] (the exact-stop edge, 0.0)
};
// The six-float record of judgeTbl row `profile` (the Enjoy-mode flag) for `tier`: [0] outer, [1] outerBand, [2] band1, [3] band2,
// [4] exact (0.3), [5] zero; overrun thresholds profile + 0x78 + tier * 0xc. Both rows are identical here (judge_tbl.h).
inline StopLineTier stopLineTier(int profile, int tier) {
    const JudgeTblRow& r = kJudgeTbl[profile == 1 ? 1 : 0];
    const int t = judgeTier(tier);
    const float* w = r.stopWindow[t];
    return {w[0], w[2], w[3], w[4], r.overrun[t][0], r.overrun[t][1], r.overrun[t][2], w[1], w[5]};
}

// ── judgeStopLine (0x1c5fc8) — Category 0, Severities 0-2 ──
// stopDist = distance from stop marker (negative = overshoot, positive = short)
// Judgment flow (BLOCK_H H3): too-short → no judgment; game-over active
// (GameCondition bit 9, 0x200) → no judgment; conductor mode (2) → bypass
// with return 1 (the train is autorun — no stop judgment); severe override
// (GameCondition bit 18, 0x40000) → immediate severe penalty, grade 2.
// RETURN VALUE (Binary Ninja 0x1c5fc8; Ghidra shows the function as void): 0 for the two early exits - stopDist >=
// stop_window[tier][0] + 0.01 (the train is not inside the tier's outer window yet; StopTrainLect_Check10m in lecture mode) and
// GameCondition & 0x200 - and 1 for EVERY other path (the mode-2 bypass, the 0x40000 override, the cat-10 / outside-all fallback,
// every bonus band and every overrun severity). eventStopLine (0x1be6cc) judges the arrival only when it returns 1: a train that
// stands outside the window is simply not judged and keeps its RUNNING bit.
inline int judgeStopLine(ScoreStatus& score, float stopDist, int gameMode,
                         int profile, int difficultyTier = 0,
                         int gameCondition = 0) {
    if (difficultyTier < 0) difficultyTier = 0;
    if (difficultyTier > 4) difficultyTier = 4;
    const StopLineTier t = stopLineTier(profile, difficultyTier);
    // Fresh per-stop input state for judgeArriveTime's grade byte: the
    // LAST stop's bonus type and overrun flag (reset before any early
    // return so an unjudged stop reads as "no qualifying bonus").
    score.stopBonusType = -1;
    score.stopOverrun = 0;
    // Every comparison of the original carries the same bias, DAT_001c6230 = 0.01f (0x3c23d70a, BN 0x1c5fc8 `*(&q4 + 4) =
    // 0x3c23d70a`), added to the window values and subtracted from the overrun thresholds.
    constexpr float kBias = 0.01f;
    // Too-short check: stop_window[tier][0] + 0.01 <= DistStop -> StopTrainLect_Check10m, return 0.
    if (t.outer + kBias <= stopDist) return 0;
    if ((gameCondition & 0x200) != 0) return 0;          // game-over active
    if (gameMode == 2) return 1;                          // conductor bypass
    if ((gameCondition & 0x40000) != 0) {               // severe override
        subLifePoint(score, static_cast<int>(PenaltyCat::StopLine), 2,
                     gameMode, profile);
        score.stopGrade = 2;
        score.stopOverrun = 1;
        return 1;
    }
    // Overrun thresholds (profile + 0x78 + tier*0xc): a stop PAST the line by more than over1 + 0.01 is the severe path (BN
    // `q4 == o0 || q4 < o0`, o0 = over1 - 0.01 i.e. DistStop <= over1 - 0.01): subLifePoint(StopLine, severity) with severity 0 for
    // DistStop in (over2 - 0.01, over1 - 0.01], 1 for (over3 - 0.01, over2 - 0.01], 2 below; lecture 0x69, grade 2. It is tested
    // BEFORE the cat-10 accumulator and the bands.
    if (stopDist <= t.over1 - kBias) {
        int severity;
        if (t.over2 - kBias < stopDist) severity = 0;
        else if (t.over3 - kBias < stopDist) severity = 1;
        else severity = 2;
        score.stopGrade = 2;
        score.stopOverrun = 1;
        subLifePoint(score, static_cast<int>(PenaltyCat::StopLine), severity,
                     gameMode, profile);
        return 1;
    }
    // Cat-10 re-access disqualification (the `*(iVar2 + 0xe8) == 0` test of judgeStopLine 0x1c5fc8, score_status+0xE8 =
    // penaltyAccum[10]): if the re-access-near-station penalty accumulator is non-zero the whole near-stop ladder is skipped and
    // the stop falls to the outside-all path: entryStopLecture(0x6c), score_status+0x14 = 2 and NO life penalty (neither decompile
    // calls subLifePoint on this path; the clean room used to charge the far-overrun severity here).
    // The near-stop ladder (stop_window[tier][5] = 0.0, [1] outer, [2] band1, [3] band2, [4] exact, each + 0.01) grades the ABSOLUTE
    // distance: |d| < 0.01 -> EXACT STOP (setBonusScore 4, stars + PcmPlay 0x8A4); inside [4] -> 3; inside [3] -> 2; inside [2] -> 1;
    // inside [1] -> 0 ("poor stop"); outside [1] (only possible past the line, the short side returned above) -> 0x6c, grade 2.
    const bool reaccess = score.penaltyAccum[static_cast<int>(PenaltyCat::ReAccessNear)] != 0;
    const auto inside = [stopDist](float edge) { return stopDist < edge + kBias && -(edge + kBias) < stopDist; };
    if (reaccess || !inside(t.outerBand)) {
        score.stopGrade = 2;            // penalty grade (score_status+0x14)
        score.stopOverrun = 1;
        return 1;
    }
    if (inside(t.zero)) {
        // The ORIG's exact-stop path (0x1c61ee..) sets the bonus and returns
        // WITHOUT touching score_status+0x14 (stopGrade): only the bonus-0/1
        // tail sets it (`if (+0x14 == 0) +0x14 = 1`), and the overrun /
        // 0x6c tails set 2.
        score.stopBonusType = 4;                          // exact: type 4
        score.kiraStarFlash = 30;  // outKiraStar before the exact-stop bonus
        if (p_gameSoundHook) p_gameSoundHook(GsExactStop, 0);   // 0x1c61ee: PcmPlay(0x8a4, 0), the exact-stop voice (Voice2212)
        setBonusScore(score, 4, profile);
    } else if (!inside(t.exact)) {
        // outside the exact band: the ladder walks outward from [4]
        if (!inside(t.band2)) {
            if (!inside(t.band1)) {
                if (score.stopGrade == 0) score.stopGrade = 1;
                score.stopBonusType = 0;                  // poor stop: type 0 (outside [2], inside [1])
                setBonusScore(score, 0, profile);
            } else {
                if (score.stopGrade == 0) score.stopGrade = 1;
                score.stopBonusType = 1;                  // fair stop: type 1 (outside [3], inside [2])
                setBonusScore(score, 1, profile);
            }
        } else {
            score.stopBonusType = 2;                      // good stop: type 2 (outside [4], inside [3])
            setBonusScore(score, 2, profile);
        }
    } else {
        score.stopBonusType = 3;                          // near-exact: type 3 (inside [4], outside the exact edge)
        setBonusScore(score, 3, profile);
    }
    return 1;
}

// ── maybeAwardSmoothRide (judgeGSensor(-2), BLOCK_F bonus 0x26) ──
// Smooth-ride bonus (10/10 P0/P1): awarded when the G-sensor penalty-
// disqualify flag is still CLEAR at the segment end (no rough-ride events
// this leg). Fires once per station arrival; the flag re-arms there.
inline void maybeAwardSmoothRide(ScoreStatus& score, int& gsensorFlg,
                                 int profile) {
    if (gsensorFlg == 0) {
        setBonusScore(score, 0x26, profile);
    }
    gsensorFlg = 0;   // re-arm: the next leg starts clean
}
// getBrakeMax() (0x2005dc) = nochMax.brakeMax, set by setNochBrakeMax (0x2005f8) from brakeMaxData[isdencon] @0x4306f8 = {9,0,9,9,9,0}: 9 for
// the controller type 2 the original reports (isdencon @0x6d557c, read from the running original), i.e. the EB position, NOT 8. The ATC
// hold of setNochBrake brakes at DbrakeMax-1 = 8 and so never counts as "max brake while moving" (judgeGameManner 0x1c69ac, Ghidra +
// Binary Ninja 2026-10-20: the cat-8 branch tests `Brake == getBrakeMax() && Brake != brkBk && !(GameCondition & 4)`).
inline constexpr int kBrakeMaxController2 = 9;

// ── judgeGSensor (0x1c5eec) + judgeGameManner (0x1c69ac) — Category 3/6/7/8/10 ──
// Recovered 2026-08-07: the binary runs one combined per-frame state machine,
// NOT fresh edge triggers. `judgeGameManner` is called from commonMapFunc every
// active frame (and with -1 to reset from initMapStationStop); it keeps
// persistent counters (longStay cnt/frm, roughControl cnt/frm/nchBk/brkBk,
// stReaccess flg/nchBk) and calls `judgeGSensor` internally each frame.
// Constants verified from judgeTbl 0x425F60 hexdump (both 0x1DC-byte profiles
// identical): long_stop_start_frames=1800, long_stop_repeat_seconds=5,
// rough_control_reset_frames=30, rough_control_change_limit=10,
// reaccess_distance_m=50.0, gsensor_penalty_threshold=90.0,
// gsensor_clear_threshold=70.0, gsensor_cooldown_frames=300.
struct MannerJudgeState {
    int longStayCnt = 0;    // judgeLongStay.cnt — long-stop violations fired
    int longStayFrm = 0;    // judgeLongStay.frm — consecutive stopped frames
    int roughCnt = 0;       // judgeRoughControl.cnt — control changes
    int roughFrm = 0;       // judgeRoughControl.frm — frames since first change
    int roughNchBk = 0;     // judgeRoughControl.nchBk — last notch
    int roughBrkBk = kBrakeMaxController2;   // judgeRoughControl.brkBk — last brake (init=getBrakeMax)
    int reaccessFlg = 0;    // judgeStReaccess.flg — fired this stop
    int reaccessNchBk = -1; // judgeStReaccess.nchBk — last notch (init=-1)
    int gsensorSysPass = 0; // judgeGSensor.sysPass
    int gsensorCooldown = 0;// judgeGSensor.overSpdCtrl_base
    int gsensorFlg = 0;     // judgeGSensor.flg
    int openDoorRunFlg = 0; // judgeOpenDoorRun.flg
    void reset() {
        longStayCnt = 0; longStayFrm = 0;
        roughCnt = 0; roughFrm = 0; roughNchBk = 0; roughBrkBk = kBrakeMaxController2;
        reaccessFlg = 0; reaccessNchBk = -1;
        gsensorSysPass = 0; gsensorCooldown = 0; gsensorFlg = 0;
        openDoorRunFlg = 0;
    }
};

// judgeGSensor — per-frame cooldown state machine (called from judgeGameManner
// every frame while gameMode != conductor). Penalty fires only when the
// 300-frame cooldown has expired; sysPass latches while ATC/emergency is
// suppressing. DEADLINE_EVENT (bit 13) also raises the warning flag.
inline void judgeGSensorFrame(ScoreStatus& score, float gsensorValue, int gameCondition,
                              int gameMode, int profile, MannerJudgeState& st) {
    const JudgeTblRow& jr = kJudgeTbl[judgeProfile(profile)];   // +0x194 / +0x198 / +0x19c: 90.0 / 70.0 / 300 in both ELF rows
    if (st.gsensorCooldown < 1) {
        if (gsensorValue >= jr.gsensorPenalty) {   // gsensor_penalty_threshold
            if (((gameCondition & 0xcU) == 0) && st.gsensorSysPass == 0) {
                if (p_inReactionHook) p_inReactionHook(0);   // 0x1c5f74: inReaction(0) precedes subLifePoint(7, 0) (null hook unless DGF_REACTION=1)
                subLifePoint(score, static_cast<int>(PenaltyCat::GSensor), 0, gameMode, profile);
                st.gsensorCooldown = 1;
            } else {
                st.gsensorSysPass = 1;
            }
            st.gsensorFlg = 1;
            return;
        }
        if (gsensorValue >= jr.gsensorClear || (gameCondition & GameCond::DEADLINE_EVENT)) {
            st.gsensorFlg = 1;         // warning flag, no penalty
        }
        st.gsensorSysPass = 0;
    } else {
        st.gsensorCooldown++;
        if (st.gsensorCooldown >= jr.gsensorCooldown) st.gsensorCooldown = 0;  // cooldown_frames
    }
}

// judgeGameManner — combined per-frame state machine for categories 3 (long
// stop), 6 (rough control), 8 (max brake while moving), 10 (re-access notch).
// Gate: gameMode != conductor(2) && none of JOIN_GAME|GAME_OVER|DOORS|PAUSE.
inline void judgeGameMannerFrame(ScoreStatus& score, int notch, int brake, float speed,
                                 float distStop, float gsensorValue, int gameCondition,
                                 int gameMode, int profile, MannerJudgeState& st) {
    if (gameMode == 2) return;                                  // conductor
    if ((gameCondition & 0x1302) != 0) return;                  // join/gameover/doors/pause
    const JudgeTblRow& jr = kJudgeTbl[judgeProfile(profile)];   // +0x174..+0x18c: identical in both ELF rows
    const bool running = (gameCondition & GameCond::RUNNING) != 0;

    // ── cat 6 rough control + cat 8 max-brake-moving (on control change) ──
    const bool controlChanged = (notch != st.roughNchBk) || (brake != st.roughBrkBk);
    if (controlChanged) {
        // count changes only outside lecture, or while running (decompiled
        // gate: gameMode != 1 || RUNNING)
        if (gameMode != 1 || running) {
            if (notch != st.roughNchBk) st.roughCnt++;
            if (brake != st.roughBrkBk) st.roughCnt++;
            if (st.roughCnt >= jr.roughChangeLimit) {            // rough_control_change_limit (+0x188)
                subLifePoint(score, static_cast<int>(PenaltyCat::RoughControl), 0, gameMode,
                             profile);
                st.roughFrm = 0;
                st.roughCnt = 0;
            }
        }
        // cat 8: max brake (getBrakeMax = 9, the EB position) while moving, gated off
        // the ATS emergency (GameCondition bit 2); the ATC hold's B8 does not count
        if (speed != 0.0f && brake == kBrakeMaxController2 && brake != st.roughBrkBk &&
            (gameCondition & 4U) == 0) {
            subLifePoint(score, static_cast<int>(PenaltyCat::MaxBrakeMoving), 0, gameMode,
                         profile);
        }
    }
    st.roughBrkBk = brake;
    st.roughNchBk = notch;
    // rough-control change counter resets after 30 quiet frames (while cnt != 0)
    if (st.roughCnt != 0) {
        st.roughFrm++;
        if (st.roughFrm >= jr.roughResetFrames) {   // rough_control_reset_frames (+0x184)
            st.roughFrm = 0;
            st.roughCnt = 0;
        }
    }

    if (!running) return;

    // ── cat 10 re-access: notch increase within 50m of the station, once ──
    if (st.reaccessFlg != 1) {
        if (distStop <= jr.reaccessDist && notch > st.reaccessNchBk && st.reaccessNchBk != -1) {   // reaccess_distance_m (+0x18c)
            subLifePoint(score, static_cast<int>(PenaltyCat::ReAccessNear), 0, gameMode,
                         profile);
            // SetEntryLecture(0x60) — lecture hook, not modeled
            st.reaccessFlg = 1;
        }
    }
    st.reaccessNchBk = notch;

    // ── judgeGSensor every frame while running ──
    if (gameMode != 2) {
        judgeGSensorFrame(score, gsensorValue, gameCondition, gameMode, profile, st);
    }

    // ── cat 3 long stop: 1800 frames, re-fire every 5s (300 frames) ──
    if (speed != 0.0f) {
        if (st.longStayCnt != 0) {
            if (p_gameSoundHook) p_gameSoundHook(GsLongStopNoPro, 0);   // 0x1c6b5e: PlayKanko_LongStopNoPro()
        }
        st.longStayCnt = 0;
        st.longStayFrm = 0;
        return;
    }
    st.longStayFrm++;
    if (st.longStayFrm >= jr.longStopStart &&       // long_stop_start_frames (+0x174)
        st.longStayFrm % 60 == 0 &&     // frame multiple of 60 (divisor 0x3c)
        (st.longStayFrm / 60) % jr.longStopRepeat == 0) {  // long_stop_repeat_seconds (+0x178)
        if (p_gameSoundHook) p_gameSoundHook(GsLongStop, 0);   // 0x1c6be4: PlayKanko_LongStop();
        if (p_inReactionHook) p_inReactionHook(4);             // inReaction(4), then cnt++ and subLifePoint(3, 0)
        st.longStayCnt++;
        subLifePoint(score, static_cast<int>(PenaltyCat::LongStop), 0, gameMode, profile);
    }
}

// Legacy per-category helpers — kept for callers that feed a single penalty
// directly (tests, menu flows). The gameplay path uses judgeGameMannerFrame.
inline void judgeGameManner_LongStop(ScoreStatus& score, int gameMode, int profile) {
    subLifePoint(score, static_cast<int>(PenaltyCat::LongStop), 0, gameMode, profile);
}
inline void judgeGameManner_RoughControl(ScoreStatus& score, int gameMode, int profile) {
    subLifePoint(score, static_cast<int>(PenaltyCat::RoughControl), 0, gameMode, profile);
}
inline void judgeGameManner_MaxBrakeMoving(ScoreStatus& score, int gameMode, int profile) {
    subLifePoint(score, static_cast<int>(PenaltyCat::MaxBrakeMoving), 0, gameMode, profile);
}
inline void judgeGameManner_ReAccessNear(ScoreStatus& score, int gameMode, int profile) {
    subLifePoint(score, static_cast<int>(PenaltyCat::ReAccessNear), 0, gameMode, profile);
}

// ── judgeOpenDoorRun (0x1c6d04) — Category 5 ──
// Triggered when notch > 0 and brake == 0 before StaStart == 4 (departure)
inline void judgeOpenDoorRun(ScoreStatus& score, int notch, int brake, int staStart, int gameMode, int profile) {
    if (notch > 0 && brake == 0 && staStart != 4) {
        subLifePoint(score, static_cast<int>(PenaltyCat::OpenDoorRun), 0, gameMode, profile);
    }
}

// ── judgeNoiseHorn (0x1c6884) — Category 9 ──
// 5 horn presses OR 300-frame horn hold
inline void judgeNoiseHorn(ScoreStatus& score, int hornPresses, int hornHoldFrames, int gameMode, int profile) {
    const JudgeTblRow& jr = kJudgeTbl[judgeProfile(profile)];   // +0x17c / +0x180 = 5 / 300 in both rows
    if (hornPresses >= jr.hornPressLimit || hornHoldFrames >= jr.hornHoldLimit) {
        subLifePoint(score, static_cast<int>(PenaltyCat::HornNoise), 0, gameMode, profile);
    }
}

// ── judgeAtcOverSpeed (0x1c682c) — Category 0xB ──
// The ORIG's signature is (int param), NOT a speed excess: param 0 = the
// per-frame tick (advances the modulo counter when armed), param 1 = the ATC
// brake application (fires the single severity-0 penalty when the counter is
// 0, then arms it). The gameplay path is the native port (native_ports.h,
// bound into physics.h's controlAtc); this ScoreStatus& form exists for the
// direct unit tests.
inline void judgeAtcOverSpeed(ScoreStatus& score, int param, int gameMode, int profile,
                              int& atcOverSpdCnt) {
    if (gameMode == 2) return;
    if (param == 0) {
        if (atcOverSpdCnt > 0) atcOverSpdCnt = (atcOverSpdCnt + 1) % 300;
    } else if (atcOverSpdCnt == 0) {
        subLifePoint(score, static_cast<int>(PenaltyCat::AtcOverSpeed), 0, gameMode, profile);
        atcOverSpdCnt = 1;
    }
}

}  // namespace dgf
