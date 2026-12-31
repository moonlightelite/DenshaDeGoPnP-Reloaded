// enjoy_judge_test.cpp - the Enjoy-mode flag (getDiaStatus()+0x20 = VA 0x6d3650 = game_status+0x358) in the judge / score / life family.
//
// The flag is NOT a lecture profile: 1 = Enjoy Mode, 0 = Normal Mode (written only by Get_CopyGameStates 0x1f0790, loot_play 0x1f0bc8 and
// Get_CopyGameStatesReplay 0x1f0cf4). Every function below indexes judgeTbl (stride 0x1dc) or ScoreTbl (stride 0x10c) with it. Ghidra and
// Binary Ninja pseudo-C of each function, and the ELF words of both table rows (rd.py), are the references; the numbers in this file
// are read from them, not from the previous port.
#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "gamelogic/scoring.h"
#include "gamelogic/judge_tbl.h"

#include <cstdio>
#include <cstring>
#include <memory>
#include <tuple>
#include <utility>

using namespace dgf;

static int g_fail = 0;
#define CHECK(cond, msg) do { \
    if (cond) { std::printf("[PASS] %s\n", msg); } \
    else { std::printf("[FAIL] %s (%s:%d)\n", msg, __FILE__, __LINE__); g_fail++; } \
} while (0)

static int g_seCalls = 0, g_seLast = 0;
static int g_subjCalls = 0;
static int g_reactCalls = 0, g_reactLast = 0;
static void seHook(int code) { ++g_seCalls; g_seLast = code; }
static void subjHook(int) { ++g_subjCalls; }
static void reactHook(int seq) { ++g_reactCalls; g_reactLast = seq; }
static int g_optionValue = 1;
static int g_itemW = 0;
static int g_kiraCalls = 0;
static int g_chainPopups = 0, g_chainLastPoints = 0;
static bool optionOnHook() { return g_optionValue != 0; }
static bool itemTwiceHook() { return g_itemW == 1; }
static void kiraHook() { ++g_kiraCalls; }
static void chainHook(int, int points) { ++g_chainPopups; g_chainLastPoints = points; }

static void resetHooks() {
    g_seCalls = g_subjCalls = g_reactCalls = g_kiraCalls = g_chainPopups = 0;
    g_optionValue = 1; g_itemW = 0;
    p_sePlayHook = nullptr; p_inScoresubjHook = nullptr; p_inReactionHook = nullptr;
    p_bonusOptionOnHook = nullptr; p_bonusItemTwiceHook = nullptr; p_bonusItemKiraHook = nullptr; p_chainScoreHook = nullptr;
    p_gameSoundHook = nullptr;
}

int main() {
    // ── 1. the judgeTbl mirror is the ELF: FNV-1a of each 0x1dc-byte row (python3 rd.py 425f60 476 / 42613c 476) ──
    {
        CHECK(sizeof(JudgeTblRow) == 0x1dc, "judgeTbl row stride 0x1dc");
        CHECK(judgeTblRowFnv(0) == kJudgeTblFnvRow0 && kJudgeTblFnvRow0 == 0x46af0b85u, "row 0 bytes == the ELF at 0x425f60 (FNV-1a 0x46af0b85)");
        CHECK(judgeTblRowFnv(1) == kJudgeTblFnvRow1 && kJudgeTblFnvRow1 == 0xfcc07ae2u, "row 1 bytes == the ELF at 0x42613c (FNV-1a 0xfcc07ae2)");
        // exactly 9 words differ between the rows
        uint32_t w0[sizeof(JudgeTblRow) / 4], w1[sizeof(JudgeTblRow) / 4];
        std::memcpy(w0, &kJudgeTbl[0], sizeof w0);
        std::memcpy(w1, &kJudgeTbl[1], sizeof w1);
        int diff = 0; uint32_t offs[16] = {};
        for (unsigned i = 0; i < sizeof w0 / 4; ++i) if (w0[i] != w1[i]) { if (diff < 16) offs[diff] = i * 4; ++diff; }
        CHECK(diff == 9, "exactly 9 words differ between judgeTbl row 0 and row 1");
        CHECK(offs[0] == 0x12c && offs[1] == 0x130 && offs[2] == 0x134 && offs[3] == 0x138 && offs[4] == 0x13c && offs[5] == 0x170 &&
              offs[6] == 0x1a8 && offs[7] == 0x1ac && offs[8] == 0x1b0, "the differing offsets: +0x12c..+0x13c, +0x170, +0x1a8..+0x1b0");
        const JudgeTblRow& n = kJudgeTbl[0]; const JudgeTblRow& e = kJudgeTbl[1];
        CHECK(n.lateRepeat[0] == 10 && n.lateRepeat[1] == 10 && n.lateRepeat[2] == 5 && n.lateRepeat[3] == 5 && n.lateRepeat[4] == 3,
              "Normal lateRepeat {10,10,5,5,3} (tier 4 is 3: Ghidra's plate comment says 2, the ELF word is 3)");
        CHECK(e.lateRepeat[0] == 20 && e.lateRepeat[1] == 20 && e.lateRepeat[2] == 10 && e.lateRepeat[3] == 10 && e.lateRepeat[4] == 5,
              "Enjoy lateRepeat {20,20,10,10,5}");
        CHECK(n.overspeedCooldown == 300 && e.overspeedCooldown == 600, "overspeedCooldown +0x170: 300 / 600");
        CHECK(n.hideHornDist[2] == 50.0f && e.hideHornDist[2] == 80.0f && n.hideHornDist[0] == 100.0f && e.hideHornDist[1] == 100.0f,
              "hideHornDist +0x1a0: tiers 2..4 50 m / 80 m, tiers 0..1 100 m");
        CHECK(n.stationBand[0] == 5 && n.stationBand[1] == 2 && n.stationBand[2] == 0 && e.stationBand[0] == 5 && e.stationBand[1] == 2 &&
              e.stationBand[2] == 0, "station bands {5,2,0} in BOTH rows (the old port had {5,5,2} for Enjoy)");
        CHECK(kJudgeTimingProfiles[1].stationTimeBand[1] == 2 && kJudgeTimingProfiles[1].stationTimeBand[2] == 0,
              "JudgeTimingProfile built from the ELF row: Enjoy station band {5,2,0}");
        CHECK(n.passTimeBand[0] == 3 && n.passTimeBand[1] == 1 && n.passTimeBand[2] == 0 && e.passSpeedBand[0] == 2.0f && e.passSpeedBand[1] == 1.0f,
              "pass bands {3,1,0} s / {2,1,0} km/h in both rows");
        CHECK(n.gsensorPenalty == 90.0f && e.gsensorClear == 70.0f && e.gsensorCooldown == 300 && n.atcCooldown == 300 && e.atcCooldown == 300,
              "G-sensor 90/70/300 and ATC cooldown 300 in both rows");
        CHECK(judgeProfile(0) == 0 && judgeProfile(1) == 1 && judgeProfile(2) == 0 && judgeProfile(-1) == 0, "judgeProfile: only the word 1 selects the Enjoy row");
    }

    // ── 2. ScoreTbl rows (0x429760, 2 x 0x10c): the whole table is the ELF; the Enjoy deltas that matter on screen ──
    {
        uint8_t b[sizeof(kScoreTable)];
        std::memcpy(b, &kScoreTable, sizeof b);
        uint32_t h = 0x811c9dc5u;
        for (uint8_t x : b) { h ^= x; h *= 0x01000193u; }
        CHECK(sizeof(kScoreTable) == 536 && h == 0x8b34ba4fu, "ScoreTbl bytes == the ELF (FNV-1a 0x8b34ba4f over 536 bytes)");
        CHECK(scoreTableStartValue(0, 5) == 50 && scoreTableStartValue(1, 5) == 20, "ScoreTbl value[5] = the chain limit: 50 (Normal) / 20 (Enjoy)");
        for (int t = 0; t < 5; ++t)
            CHECK(scoreTableStartValue(0, t) == scoreTableStartValue(1, t), "start life / getMaxLife[tier] identical in both rows");
        CHECK(scoreTableStartValue(1, 0) == 100 && scoreTableStartValue(1, 4) == 50, "start life 100..50 by tier");
        // penalty slots (subLifePoint 0x1cbb94: value[0x29 + slot]): Normal | Enjoy
        CHECK(scoreTablePenaltyValue(0, 0, 0) == -10 && scoreTablePenaltyValue(1, 0, 0) == -5, "cat 0 sev 0: -10 | -5");
        CHECK(scoreTablePenaltyValue(0, 1, 0) == -20 && scoreTablePenaltyValue(1, 1, 0) == -10, "cat 1 late: -20 | -10");
        CHECK(scoreTablePenaltyValue(0, 2, 3) == -20 && scoreTablePenaltyValue(1, 2, 3) == -10, "cat 2 sev 3 overspeed: -20 | -10");
        CHECK(scoreTablePenaltyValue(0, 3, 0) == -20 && scoreTablePenaltyValue(1, 3, 0) == -20, "cat 3 long stop: -20 | -20");
        CHECK(scoreTablePenaltyValue(1, 5, 0) == 0 && scoreTablePenaltyValue(1, 6, 0) == 0 && scoreTablePenaltyValue(1, 7, 0) == 0 &&
              scoreTablePenaltyValue(1, 10, 0) == 0, "Enjoy: categories 5, 6, 7 and 10 are 0 (silent)");
        CHECK(scoreTablePenaltyValue(0, 5, 0) == -5 && scoreTablePenaltyValue(0, 6, 0) == -5 && scoreTablePenaltyValue(0, 7, 0) == -10 &&
              scoreTablePenaltyValue(0, 10, 0) == -20, "Normal: categories 5, 6, 7, 10 are -5, -5, -10, -20");
        CHECK(scoreTableBonusValue(0, 4) == 400 && scoreTableBonusValue(1, 4) == 200, "bonus type 4 (exact stop): 400 | 200");
        CHECK(scoreTableBonusValue(0, 0x1d) == 25 && scoreTableBonusValue(1, 0x1d) == 0 && scoreTableBonusValue(1, 0x22) == 0,
              "bonus 0x1d and the door bonus 0x22 are 0 in Enjoy");
    }

    // ── 3. subLifePoint: life, the penalty sound, the accumulator, the chain ──
    {
        resetHooks();
        p_sePlayHook = &seHook; p_inScoresubjHook = &subjHook;
        ScoreStatus s; s.init(); s.chainCount = 7;
        subLifePoint(s, 2, 3, 0, 0);   // overspeed severity 3, driver mode, Normal row
        CHECK(s.life == 80 && s.penaltyAccum[2] == -20 && s.chainCount == 0, "Normal: life 100 -> 80, accumulator -20, chain reset");
        CHECK(g_seCalls == 1 && g_seLast == 0x3b && g_subjCalls == 1, "Normal: SePlay(0x3b) and inScoresubj");
        g_seCalls = g_subjCalls = 0;
        ScoreStatus e; e.init(); e.chainCount = 7;
        subLifePoint(e, 2, 3, 0, 1);   // Enjoy row
        CHECK(e.life == 100 && e.penaltyAccum[2] == -10 && e.chainCount == 0, "Enjoy: life untouched, the Enjoy value -10 recorded, chain reset");
        CHECK(g_seCalls == 0 && g_subjCalls == 1, "Enjoy: no SePlay(0x3b), the caption still queued");
        ScoreStatus l; l.init();
        subLifePoint(l, 2, 3, 1, 0);   // the tutorial: game mode 1 with flag 0
        CHECK(l.life == 100 && l.penaltyAccum[2] == -20, "tutorial (mode 1, flag 0): life untouched, the NORMAL row value -20 recorded");
        // the four silent categories in Enjoy
        ScoreStatus q; q.init(); q.chainCount = 9; g_subjCalls = 0; g_seCalls = 0;
        subLifePoint(q, 5, 0, 0, 1); subLifePoint(q, 6, 0, 0, 1); subLifePoint(q, 7, 0, 0, 1); subLifePoint(q, 10, 0, 0, 1);
        CHECK(q.chainCount == 9 && q.life == 100 && g_subjCalls == 0 && g_seCalls == 0 && q.penaltyAccum[5] == 0 && q.penaltyAccum[6] == 0 &&
              q.penaltyAccum[7] == 0 && q.penaltyAccum[10] == 0, "Enjoy cat 5/6/7/10: value 0 -> nothing at all (no caption, no chain reset)");
        ScoreStatus n5; n5.init(); n5.chainCount = 9;
        subLifePoint(n5, 7, 0, 0, 0);
        CHECK(n5.life == 90 && n5.chainCount == 0, "Normal cat 7 (G-sensor): life 100 -> 90");
        // floors
        ScoreStatus f; f.init(); f.life = 5;
        subLifePoint(f, 3, 0, 0, 0);
        CHECK(f.life == 0, "life floors at 0");
        for (int i = 0; i < 100; ++i) subLifePoint(f, 3, 0, 0, 1);
        CHECK(f.penaltyAccum[3] == -999, "the accumulator floors at -999");
        resetHooks();
    }

    // ── 4. setBonusScore: value * min(chain, limit), the option doubling, the double-score item ──
    {
        resetHooks();
        ScoreStatus n; n.init();
        setBonusScore(n, 4, 0); setBonusScore(n, 4, 0); setBonusScore(n, 4, 0);
        CHECK(n.chainCount == 3 && n.totalBonus == 400 * (1 + 2 + 3) && n.bonusAccum[4] == 2400 && n.maxChain == 3,
              "Normal: three exact stops pay 400 * 1, 400 * 2, 400 * 3 (chain multiplier)");
        ScoreStatus e; e.init();
        setBonusScore(e, 4, 1); setBonusScore(e, 4, 1); setBonusScore(e, 4, 1);
        CHECK(e.totalBonus == 200 * (1 + 2 + 3), "Enjoy: the exact stop is worth 200 per chain step");
        // the chain limit: 50 (Normal) / 20 (Enjoy)
        ScoreStatus ln; ln.init();
        for (int i = 0; i < 60; ++i) setBonusScore(ln, 1, 0);   // type 1 = 50 points in Normal
        CHECK(ln.chainCount == 60 && ln.maxChain == 60, "chain count keeps counting past the limit");
        // 50 * (1..50) sum = 50 * 1275 = 63750, then 10 awards at the capped multiplier 50: 10 * 2500 = 25000 -> 88750 (accumulator cap 99999 not reached)
        CHECK(ln.totalBonus == 50 * 1275 + 10 * 50 * 50 && ln.bonusAccum[1] == 88750, "Normal: the multiplier stops growing at ScoreTbl value[5] = 50");
        ScoreStatus le; le.init();
        for (int i = 0; i < 30; ++i) setBonusScore(le, 1, 1);   // type 1 = 30 points in Enjoy
        // 30 * (1..20) = 30 * 210 = 6300, then 10 awards at the capped multiplier 20: 10 * 600 = 6000
        CHECK(le.totalBonus == 30 * 210 + 10 * 30 * 20, "Enjoy: the multiplier stops growing at ScoreTbl value[5] = 20");
        // a penalty resets the chain, the next award restarts at x1
        subLifePoint(ln, 3, 0, 0, 0);
        const int before = ln.totalBonus;
        setBonusScore(ln, 1, 0);
        CHECK(ln.chainCount == 1 && ln.totalBonus - before == 50, "after a penalty the chain restarts: the next bonus is x1");
        // caps: per-type 99999, total 999999
        ScoreStatus cap; cap.init();
        for (int i = 0; i < 400; ++i) setBonusScore(cap, 4, 0);
        CHECK(cap.bonusAccum[4] == 99999, "per-type accumulator caps at 99999");
        for (int i = 0; i < 400; ++i) { setBonusScore(cap, 3, 0); setBonusScore(cap, 2, 0); setBonusScore(cap, 0x29, 0); setBonusScore(cap, 0x27, 0); }
        CHECK(cap.totalBonus == 999999, "total bonus caps at 999999");
        // chain cap 999
        ScoreStatus ch; ch.init(); ch.chainCount = 998;
        setBonusScore(ch, 0x21, 0); setBonusScore(ch, 0x21, 0);
        CHECK(ch.chainCount == 999 && ch.maxChain == 999, "chain count caps at 999");
        // a type whose value is 0 in Enjoy changes nothing (not even the chain)
        ScoreStatus z; z.init(); z.chainCount = 4;
        setBonusScore(z, 0x22, 1);
        CHECK(z.chainCount == 4 && z.totalBonus == 0, "Enjoy bonus 0x22 (door, value 0): no award, chain untouched");
        // the option (optiondata+0x14 == 0) doubles the value; 1 leaves it
        p_bonusOptionOnHook = &optionOnHook;
        g_optionValue = 0;
        ScoreStatus od; od.init();
        setBonusScore(od, 4, 0);
        CHECK(od.totalBonus == 800, "option +0x14 == 0: the value doubles (400 -> 800)");
        g_optionValue = 1;
        ScoreStatus o1; o1.init();
        setBonusScore(o1, 4, 0);
        CHECK(o1.totalBonus == 400, "option +0x14 == 1 (the default): the table value");
        // the double-score item: two passes, the chain advances twice, the caption once, the KiraStar hook once
        resetHooks();
        p_bonusItemTwiceHook = &itemTwiceHook; p_bonusItemKiraHook = &kiraHook; p_inScoresubjHook = &subjHook; p_chainScoreHook = &chainHook;
        g_itemW = 1;
        ScoreStatus w; w.init();
        setBonusScore(w, 4, 0);
        CHECK(w.chainCount == 2 && w.totalBonus == 400 * 1 + 400 * 2 && g_subjCalls == 1 && g_kiraCalls == 1 && g_chainPopups == 2 &&
              g_chainLastPoints == 800, "double-score item: two award passes (x1 then x2), one caption, one KiraStar, two chain popups");
        g_itemW = 0;
        ScoreStatus w0; w0.init();
        setBonusScore(w0, 4, 0);
        CHECK(w0.chainCount == 1 && w0.totalBonus == 400, "item off: one pass");
        resetHooks();
    }

    // ── 5. judgeLateTime: onset and repeat by tier and flag ──
    {
        resetHooks();
        p_inReactionHook = &reactHook;
        auto hits = [](int flag, int tier, int mode, int from, int to) {
            ScoreStatus s; s.init();
            int n = 0;
            for (int d = from; d <= to; ++d) {
                const int before = s.penaltyAccum[1];
                judgeLateTime(s, d, mode, flag, tier);
                if (s.penaltyAccum[1] != before) ++n;
            }
            return n;
        };
        CHECK(hits(0, 0, 0, 0, 14) == 0, "tier 0 Normal: nothing before the 15 s onset");
        CHECK(hits(0, 0, 0, 15, 15) == 1 && hits(0, 0, 0, 16, 24) == 0 && hits(0, 0, 0, 25, 25) == 1, "tier 0 Normal: charged at 15, 25, ... (repeat 10)");
        CHECK(hits(0, 0, 0, 0, 100) == 9, "tier 0 Normal: 0..100 s late = charges at 15,25,...,95 (9)");
        CHECK(hits(1, 0, 0, 0, 100) == 5, "tier 0 Enjoy: charges at 15,35,55,75,95 (repeat 20): 5");
        CHECK(hits(0, 2, 0, 0, 30) == 5, "tier 2 Normal: onset 10, repeat 5: 10,15,20,25,30");
        CHECK(hits(1, 2, 0, 0, 30) == 3, "tier 2 Enjoy: onset 10, repeat 10: 10,20,30");
        CHECK(hits(0, 4, 0, 0, 12) == 3, "tier 4 Normal: onset 6, repeat 3: 6, 9, 12");
        CHECK(hits(1, 4, 0, 0, 16) == 3, "tier 4 Enjoy: onset 6, repeat 5: 6, 11, 16");
        CHECK(hits(0, 0, 2, 0, 100) == 0, "conductor mode 2 skips");
        CHECK(hits(0, 0, 3, 15, 15) == 1, "conductor mode 3 does NOT skip (only getGameMode() == 2 does, BN and Ghidra 0x1c6498)");
        // life: Normal driver loses 20 per charge, Enjoy loses nothing (its accumulator takes -10)
        ScoreStatus n; n.init();
        judgeLateTime(n, 15, 0, 0, 0);
        CHECK(n.life == 80 && n.penaltyAccum[1] == -20, "Normal: a late charge costs 20 life");
        ScoreStatus e; e.init();
        judgeLateTime(e, 15, 0, 1, 0);
        CHECK(e.life == 100 && e.penaltyAccum[1] == -10, "Enjoy: a late charge is -10 in the accumulator, life untouched");
        g_reactCalls = 0;
        judgeLateTime(e, 16, 0, 1, 0);
        CHECK(g_reactCalls == 0, "no charge, no inReaction");
        judgeLateTime(e, 35, 0, 1, 0);
        CHECK(g_reactCalls == 1 && g_reactLast == 1, "a charge calls inReaction(1) first");
        // PlayKanko_LateStation at exactly 60 s
        resetHooks();
        static int lateStation = 0;
        lateStation = 0;
        p_gameSoundHook = [](int kind, int) { if (kind == GsLateStation) ++lateStation; };
        ScoreStatus s60; s60.init();
        judgeLateTime(s60, 60, 0, 0, 0); judgeLateTime(s60, 59, 0, 0, 0); judgeLateTime(s60, 61, 0, 0, 0);
        CHECK(lateStation == 1, "PlayKanko_LateStation exactly at 60 s");
        resetHooks();
    }

    // ── 6. judgeOverSpeed re-arm window 300 / 600, judgeOverSpeedATS without a cooldown ──
    {
        auto fires = [](int flag, int calls) {
            ScoreStatus s; s.init();
            int cnt = 0, n = 0;
            for (int i = 0; i < calls; ++i) {
                const int before = s.penaltyAccum[2];
                judgeOverSpeed(s, 3.0f, 0, flag, cnt, overSpeedCooldown(flag));
                if (s.penaltyAccum[2] != before) ++n;
            }
            return n;
        };
        CHECK(overSpeedCooldown(0) == 300 && overSpeedCooldown(1) == 600, "overSpeedCooldown: 300 | 600");
        // first call fires (cnt 0 -> 1); then cnt = (cnt + 1) % cooldown per call: next fire on the (cooldown - 1)th call after the first
        CHECK(fires(0, 300) == 2 && fires(0, 299) == 1, "Normal: the second charge lands on call 300 (cnt wraps at 300)");
        CHECK(fires(1, 600) == 2 && fires(1, 599) == 1, "Enjoy: the second charge lands on call 600 (cnt wraps at 600)");
        CHECK(fires(0, 1000) == 4 && fires(1, 1000) == 2, "1000 calls: 4 charges Normal, 2 Enjoy");
        // severity bands 5/10/20 + 1.0
        ScoreStatus s1; s1.init(); int c1 = 0;
        judgeOverSpeed(s1, 5.5f, 0, 0, c1, 300);
        CHECK(s1.penaltyAccum[2] == -10, "5.5 km/h over: severity 0 (-10)");
        ScoreStatus s2; s2.init(); int c2 = 0;
        judgeOverSpeed(s2, 21.5f, 0, 1, c2, 600);
        CHECK(s2.penaltyAccum[2] == -10 && s2.life == 100, "21.5 km/h over, Enjoy: severity 3 (-10 in the Enjoy row), life untouched");
        // ATS: no cooldown (every call is charged)
        ScoreStatus a; a.init();
        for (int i = 0; i < 3; ++i) judgeOverSpeedATS(a, 2.0f, 0, 0);
        CHECK(a.penaltyAccum[2] == -30 && a.life == 70, "judgeOverSpeedATS: charged on every call (no cooldown counter)");
        ScoreStatus a2; a2.init();
        judgeOverSpeedATS(a2, 0.0f, 0, 0); judgeOverSpeedATS(a2, -3.0f, 0, 0);
        CHECK(a2.penaltyAccum[2] == 0, "judgeOverSpeedATS: nothing at excess <= 0");
        ScoreStatus a3; a3.init();
        judgeOverSpeedATS(a3, 25.0f, 0, 1);
        CHECK(a3.penaltyAccum[2] == -10 && a3.life == 100, "judgeOverSpeedATS Enjoy, 25 km/h: severity 3, -10, life untouched");
    }

    // ── 7. the hide-horn and judge distances, the stop-line tier records ──
    {
        CHECK(getHideHornJudgeDist(0, 0) == 100.0f && getHideHornJudgeDist(0, 2) == 50.0f && getHideHornJudgeDist(0, 4) == 50.0f, "hide-horn Normal 100/100/50/50/50");
        CHECK(getHideHornJudgeDist(1, 1) == 100.0f && getHideHornJudgeDist(1, 2) == 80.0f && getHideHornJudgeDist(1, 4) == 80.0f, "hide-horn Enjoy 100/100/80/80/80");
        CHECK(judgeDistanceForTier(0, 0) == 300.0f && judgeDistanceForTier(1, 2) == 250.0f && judgeDistanceForTier(1, 4) == 200.0f, "judge distance 300/300/250/250/200");
        const float expectOuter[5] = {5.0f, 5.0f, 4.0f, 3.0f, 2.0f};
        bool ok = true;
        for (int t = 0; t < 5; ++t) for (int f = 0; f < 2; ++f) {
            const StopLineTier st = stopLineTier(f, t);
            ok = ok && st.outer == expectOuter[t] && st.outerBand == st.outer && st.exact == 0.3f && st.zero == 0.0f && st.over2 == -10.0f && st.over3 == -20.0f;
        }
        CHECK(ok, "stopLineTier(flag, tier) = the ELF stop_window / overrun records (identical in both rows)");
        // the stop bonuses pay the row's value, chain x1
        ScoreStatus n; n.init();
        judgeStopLine(n, 0.005f, 0, 0, 0);
        ScoreStatus e; e.init();
        judgeStopLine(e, 0.005f, 0, 1, 0);
        CHECK(n.totalBonus == 400 && e.totalBonus == 200 && n.stopBonusType == 4 && e.stopBonusType == 4, "exact stop: 400 (Normal) | 200 (Enjoy)");
        ScoreStatus o; o.init();
        judgeStopLine(o, -7.0f, 0, 1, 0);
        CHECK(o.life == 100 && o.penaltyAccum[0] == -5 && o.stopGrade == 2, "Enjoy: a 7 m overrun is graded 2 and recorded as -5, life untouched");
        ScoreStatus o0; o0.init();
        judgeStopLine(o0, -7.0f, 0, 0, 0);
        CHECK(o0.life == 90 && o0.penaltyAccum[0] == -10, "Normal: the same overrun costs 10 life");
    }

    // ── 8. the native judges that read the session's flag (GameState::diaStatus20) ──
    {
        static GameState gs;
        nativeGameSession() = &gs;
        gs.score.init();
        gs.gameMode = GameMode::Driver;
        gs.diaDiffTier = 2;
        gs.diaStatus20 = 0;
        initOptionData();    // the original's initOptionData (0x2017bc) stores 1 at optiondata+0x14 (and +0 .. +0x10, +0x30): no bonus doubling by default
        CHECK(gs.save.options.flag_14 == 1, "initOptionData: optiondata+0x14 == 1 (setBonusScore's doubling option is off by default)");
        CHECK(getJudgeDist() == 250.0f, "getJudgeDist: judgeTbl[flag].judgeDist[tier 2] = 250 (the old latch was always 0)");
        gs.diaStatus20 = 1; gs.diaDiffTier = 4;
        CHECK(getJudgeDist() == 200.0f, "getJudgeDist tier 4 = 200");
        gs.diaStatus20 = 0;
        CHECK(checkPassTime(0) == 3 && checkPassTime(1) == 2 && checkPassTime(-2) == 1 && checkPassTime(4) == 0, "checkPassTime: bands {3,1,0}");
        gs.diaStatus20 = 1;
        CHECK(checkPassTime(0) == 3 && checkPassTime(1) == 2 && checkPassTime(-2) == 1 && checkPassTime(4) == 0, "checkPassTime Enjoy: the same bands");
        // judgePassTime / judgePassSpeed pay the session flag's row
        gs.score.init(); gs.diaStatus20 = 0;
        CHECK(judgePassTime(0) == 4 && gs.score.totalBonus == 50, "judgePassTime(0) Normal: bonus 0x12 = 50");
        gs.score.init(); gs.diaStatus20 = 1;
        CHECK(judgePassTime(0) == 4 && gs.score.totalBonus == 40, "judgePassTime(0) Enjoy: bonus 0x12 = 40");
        gs.score.init(); gs.diaStatus20 = 0;
        CHECK(judgePassTime(1) == 3 && gs.score.totalBonus == 30, "judgePassTime(1) Normal: inside band[1] = 1 but outside band[2] = 0 -> bonus 0x11 = 30");
        gs.score.init(); gs.diaStatus20 = 0;
        CHECK(judgePassTime(2) == 2 && gs.score.totalBonus == 10 && judgePassTime(5) == 0, "judgePassTime(2): outside band[1] -> bonus 0x10 = 10; 5 s is outside band[0]");
        gs.score.init(); gs.diaStatus20 = 1;
        CHECK(judgePassSpeed(0.5f) == 4 && gs.score.totalBonus == 10, "judgePassSpeed(0.5) Enjoy: bonus 0xf = 10");
        gs.score.init(); gs.diaStatus20 = 0;
        CHECK(judgePassSpeed(0.5f) == 4 && gs.score.totalBonus == 15 && judgePassSpeed(3.5f) == 0, "judgePassSpeed(0.5) Normal: bonus 0xf = 15 (x1); 3.5 km/h is outside");
        // setLifePointDamage: the Enjoy-mode grade-screen charge
        resetHooks();
        p_sePlayHook = &seHook;
        gs.score.init(); gs.diaStatus20 = 1;
        setLifePointDamage(-35);
        CHECK(gs.score.life == 65 && g_seCalls == 1 && g_seLast == 0x3b, "setLifePointDamage(-35): life 100 -> 65 and SePlay(0x3b)");
        g_seCalls = 0;
        setLifePointDamage(0);
        CHECK(gs.score.life == 65 && g_seCalls == 0, "setLifePointDamage(0): no sound");
        setLifePointDamage(-500);
        CHECK(gs.score.life == 0, "setLifePointDamage floors at 0");
        resetHooks();
        nativeGameSession() = nullptr;
    }

    // ── 9. the run loop reads the flag, not the game mode: a late charge in a driver run ──
    {
        struct Leg {
            GameState s;
            GameLoop loop;
            Leg() : loop(s) { loop.setModeEntry(MainMapMode::Run, {nullptr, [](GameState&) { return 1; }, "run"}); }
        };
        auto lateCharge = [](int flag, GameMode mode) {
            auto l = std::make_unique<Leg>();
            GameState& gs = l->s;
            gs.mainMapMode = MainMapMode::Run;
            gs.gameConditionBk = GameCond::RUNNING;
            gs.gameCondition = GameCond::RUNNING;
            gs.score.init();
            gs.gameMode = mode;
            gs.diaStatus20 = flag;
            gs.diaDiffTier = 0;
            gs.train.speed = 0.0f;
            gs.train.distStop = 6.0f;          // outside the stop window: not judged
            gs.scheduledTime = 52000;
            gs.currentTime = 52000 + 14;       // the next clock tick makes it 15 s late (tier 0 onset)
            gs.timecnt = 59;
            l->loop.frame();
            return std::make_pair(gs.score.life, gs.score.penaltyAccum[1]);
        };
        const auto normal = lateCharge(0, GameMode::Driver);
        CHECK(normal.first == 80 && normal.second == -20, "run loop, Normal flag, driver mode: the 15 s late charge costs 20 life");
        const auto enjoy = lateCharge(1, GameMode::Driver);
        CHECK(enjoy.first == 100 && enjoy.second == -10, "run loop, Enjoy flag, driver mode: -10 recorded, life untouched (the port used to read the game mode)");
        const auto tut = lateCharge(0, GameMode::Lecture);
        CHECK(tut.first == 100 && tut.second == -20, "run loop, flag 0, game mode 1 (tutorial): the Normal row is recorded, life untouched");
    }

    // ── 10. controlAts: one over-limit arm = one charge; the acknowledge is the emergency hold and holding the keys never re-charges ──
    {
        auto atsRun = [](int flag) {
            auto s = std::make_unique<GameState>();
            s->gameMode = GameMode::Driver;
            s->diaStatus20 = flag;
            s->score.init();
            s->speedLimits.limAts = 65.0f;
            s->atsTmp = 2;
            s->atsChk = 1;
            s->train.speed = 70.0f / 3.6f;      // 5 km/h over: severity 0
            controlAtsStep(*s);                  // arm -> judgeOverSpeedATS (0x1c6798)
            const int armed = s->atsHit;
            s->atsAckKey = 1;
            s->brake = 1;
            for (int f = 0; f < 60; ++f) controlAtsStep(*s);   // acknowledge (atsChk 2 -> emergency hold), then hold the keys
            return std::make_tuple(armed, s->atsHit, s->atsChk, s->score.life, s->score.penaltyAccum[2]);
        };
        const auto n = atsRun(0);
        CHECK(std::get<0>(n) == 1 && std::get<1>(n) == -1 && std::get<2>(n) == 2, "ATS arm -> acknowledge: atsHit 1 then -1 (emergency hold), atsChk stays 2");
        CHECK(std::get<3>(n) == 90 && std::get<4>(n) == -10, "Normal: exactly one charge (-10) for 60 frames of acknowledge + hold");
        const auto e = atsRun(1);
        CHECK(std::get<3>(e) == 100 && std::get<4>(e) == -5, "Enjoy: exactly one charge, -5 in the accumulator, life untouched");
    }

    std::printf("\nenjoy_judge_test: %s (%d failures)\n", g_fail == 0 ? "OK" : "FAILED", g_fail);
    return g_fail == 0 ? 0 : 1;
}
