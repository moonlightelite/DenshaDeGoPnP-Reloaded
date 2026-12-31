// grade_stage_literal_test.cpp - the station-result walk's grade stage (graphics/grade_stage_init.h: initGradeStg 0x1c4318, procGradeStg 0x1c50c8,
// __putgradebase through grade_stage.h) against the original's behaviour as read from the decompiles (Ghidra and Binary Ninja agree; the BN
// assembly decides the signedness of the compares): the construction of the eight attach groups and the 43-slot sprite pool, and the per-frame
// timeline (slides, alpha ramp, colour fade, five pages 0x51 frames apart, the manner page, the exit). The values are the decompile's
// literals (and the original's timeline: gradestg frame counter against the sr mode, tools/lane/stop_post.py), not measured port behaviour.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "graphics/grade_stage_init.h"
#include "graphics/hud_gamesp.h"
using namespace dgf;
namespace gs = dgf::gradestg;

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); ++failures; } } while (0)

static GameState g;

struct Head {
    uint16_t pad0, width, height, pad1;
    uint32_t pad2, pad3;
};
static Head heads[0x200];

static int rdI(const void* rec, int off) { int v = 0; std::memcpy(&v, static_cast<const char*>(rec) + off, 4); return v; }
static uint32_t rdU(const void* rec, int off) { uint32_t v = 0; std::memcpy(&v, static_cast<const char*>(rec) + off, 4); return v; }
// the TXM head id behind a record's +0x50 handle (the id is encoded in the synthetic head's pad word)
static int headIdOf(const void* rec) {
    const auto* h = static_cast<const Head*>(spResolveHandle(rdU(rec, 0x50)));
    return h ? static_cast<int>(h->pad2) : -1;
}

static int nInScore = 0, nInLife = 0, nOutScore = 0, nOutLife = 0;

static void resetSession() {
    std::memset(static_cast<void*>(&g), 0, sizeof(g));
    nativeGameSession() = &g;
    initPoly(0x80);
    initSprPool(0x200);
    initSprAttach(0x20, 0x20);
    initSprMove(0x40);
    g.score.life = 80;
    g.mainMapMode = MainMapMode::ShortReplay;
    nInScore = nInLife = nOutScore = nOutLife = 0;
    gs::hooks() = gs::Hooks{};
    gs::hooks().head = [](int id) -> void* { return id >= 0 && id < 0x200 ? &heads[id] : nullptr; };
    gs::hooks().inScore = [] { ++nInScore; };
    gs::hooks().inLife = [] { ++nInLife; };
    gs::hooks().outScore = [] { ++nOutScore; };
    gs::hooks().outLife = [] { ++nOutLife; };
}

int main() {
    for (int i = 0; i < 0x200; ++i) heads[i] = Head{0, 20, 16, 0, static_cast<uint32_t>(i), 0};
    for (int d = 0; d < 10; ++d) heads[0xc7 + d].width = static_cast<uint16_t>(14);
    // ── 5. the grade stage: initGradeStg ──
    {
        resetSession();
        g.stopNowTime = 52437; g.scheduledTime = 52410;       // 27 s late (the Yamanote 01 Shinagawa stop of the original's probe)
        g.gradeStgDistStopCm = -250;                          // setStopLine: (int)(DistStop * -100): 2.509 m short -> -250
        g.diaDiffTier = 0;
        g.score.bonusAccum[3] = 60; g.score.bonusAccum[5] = 100;     // chain total 160
        g.score.penaltyAccum[1] = -20; g.score.penaltyAccum[7] = -5;
        initGradeStg();
        gs::Pools& P = gs::pools();
        CHECK(g.gradeStgState == 3 && g.gradeStgFrame == 0 && P.word4100 == 0, "initGradeStg: state 3, frame 0, 0x6d4100 = 0");
        CHECK(P.stopDiff == 27, "0x6d4104 = GetStopStationTime() - game_status+0x318");
        CHECK(g.gradeStgChainTotal == 160 && g.gradeStgMannerPenaltyTotal == -25, "stageInfoResult ran: chain total 160, manner total -25");
        // the eight groups: slot counts (athno), start positions (xy2), slowdown 0.2 towards the start
        const int counts[8] = {2, 10, 6, 8, 2, 5, 5, 5};
        for (int k = 0; k < 8; ++k) {
            auto* a = static_cast<gfx::SprAttachGroup*>(P.attach[k]);
            CHECK(a && a->count == counts[k], "attach group slot counts 2,10,6,8,2,5,5,5 (athno 0x425e80)");
            if (!a) continue;
            CHECK(a->base_x == gs::kXy2[k][0] && a->base_y == gs::kXy2[k][1], "group start = xy2 (0x425e40)");
            auto* mv = static_cast<SprMoveEntry*>(P.move[k]);
            CHECK(mv && mv->tgtX == a->base_x && mv->tgtY == a->base_y && mv->factor > 0.199f && mv->factor < 0.201f, "slowdown move 0.2 towards the start");
        }
        // the sprite pool: heads by slot (the digits get their glyph below)
        CHECK(headIdOf(P.spr[0]) == 0xd9 && headIdOf(P.spr[1]) == 0xd9 && headIdOf(P.spr[26]) == 0xda && headIdOf(P.spr[27]) == 0xda, "panels 0xd9 / 0xda with shadows");
        CHECK(rdU(P.spr[0], 0x30) == 0x80c0c0c0u && rdU(P.spr[1], 0x30) == 0x60101010u && rdI(P.spr[0], 0x08) == 0x28 && rdI(P.spr[1], 0x08) == 0x29,
              "panel colour 0x80c0c0c0 depth 0x28, shadow 0x60101010 depth 0x29");
        {
            auto* subs = static_cast<gfx::SprAttachSub*>(static_cast<gfx::SprAttachGroup*>(P.attach[0])->sub_ptr);
            CHECK(subs[0].obj == P.spr[0] && subs[0].dx == 0 && subs[1].obj == P.spr[1] && subs[1].dx == 2 && subs[1].dy == 2, "attach[0]: panel at 0,0, shadow at 2,2");
        }
        CHECK(headIdOf(P.spr[2]) == 0xd4 && headIdOf(P.spr[3]) == 0xc4 && headIdOf(P.spr[4]) == 0xc5 && headIdOf(P.spr[5]) == 0xc6, "stop-time panel sprites 0xd4 0xc4 0xc5 0xc6");
        {
            auto* subs = static_cast<gfx::SprAttachSub*>(static_cast<gfx::SprAttachGroup*>(P.attach[1])->sub_ptr);
            CHECK(subs[1].dx == 0x64 && subs[2].dx == 0x8b && subs[3].dx == 0xbe && subs[4].dx == 0x93 && subs[5].dx == 0x37, "attach[1] slot offsets 0x64 0x8b 0xbe 0x93 0x37");
            CHECK(subs[6].dx == 0x79 && subs[7].dx == 0x6a && subs[8].dx == 0x52 && subs[9].dx == 0x43, "attach[1] digit offsets (stoptime_no_x 0x425ea0)");
        }
        CHECK(rdU(P.spr[3], 0x30) == 0x80727860u && rdU(P.spr[3], 0x34) == 0, "0xc4 tinted 0x727860 keeping the alpha 0x80");
        // the stop time: 27 s late = 00:27: the digits 7, 2, 0, 0 (units first), the sign '+' (0xd1), the late colour 2: sprites 0xc5 / 0xc6 shown, 0xd8
        CHECK(headIdOf(P.spr[8]) == 0xc7 + 7 && headIdOf(P.spr[9]) == 0xc7 + 2 && headIdOf(P.spr[10]) == 0xc7 && headIdOf(P.spr[11]) == 0xc7,
              "stop time digits (0x26e8 limit not reached): 7 2 0 0");
        CHECK(gs::judgeTimeColor(27, 0) == 2 && gs::judgeTimeColor(15, 0) == 2 && gs::judgeTimeColor(14, 0) == 1 && gs::judgeTimeColor(11, 0) == 1 && gs::judgeTimeColor(10, 0) == 0 &&
                  gs::judgeTimeColor(9, 0) == 0 && gs::judgeTimeColor(-10, 0) == 0 && gs::judgeTimeColor(-11, 0) == 3 && gs::judgeTimeColor(5, 4) == 0 &&
                  gs::judgeTimeColor(6, 4) == 2,
              "getJudgeTimeColor: late onset {15,15,10,10,6}, band {10,10,8,8,5}: 2 late / 1 / 0 / 3 early");
        CHECK(headIdOf(P.spr[6]) == 0xd8 && rdI(P.spr[4], 0x20) == 20 && rdI(P.spr[5], 0x20) == 20 && rdI(P.spr[6], 0x20) == 20, "colour != 0: 0xc5 / 0xc6 / 0xd8 shown at their head widths");
        CHECK(headIdOf(P.spr[7]) == 0xd1 && rdI(P.spr[7], 0x20) == 20, "stop time sign: diff > 0 -> 0xd1");
        // the stop position: -250 cm -> '-' (0xd2) and 250: digits 0 5 2, label 'cm' (u offset 0), the three digits at 0x74 0x61 0x52 0x43
        CHECK(headIdOf(P.spr[13]) == 0xd2, "stop position sign: -250 cm -> 0xd2");
        CHECK(headIdOf(P.spr[15]) == 0xc7 && headIdOf(P.spr[16]) == 0xc7 + 5 && headIdOf(P.spr[17]) == 0xc7 + 2, "stop position digits 0 5 2 (units first)");
        CHECK(rdI(P.spr[14], 0x28) == 0 && rdI(P.spr[14], 0x20) == 20, "|cm| < 1000: the 'cm' label (u offset 0, head width)");
        {
            auto* subs = static_cast<gfx::SprAttachSub*>(static_cast<gfx::SprAttachGroup*>(P.attach[2])->sub_ptr);
            CHECK(subs[2].dx == 0x74 && subs[3].dx == 0x61 && subs[4].dx == 0x52 && subs[5].dx == 0x43, "stop position slot offsets for a value >= 100");
        }
        // the score total: 160 -> digits 0 6 1, the others hidden; label at 0x73, digits right-aligned
        CHECK(headIdOf(P.spr[20]) == 0xc7 && headIdOf(P.spr[21]) == 0xc7 + 6 && headIdOf(P.spr[22]) == 0xc7 + 1 && rdI(P.spr[23], 0x20) == 0 &&
                  rdI(P.spr[24], 0x20) == 0 && rdI(P.spr[25], 0x20) == 0 && rdI(P.spr[22], 0x20) == 14,
              "score total digits 0 6 1, the three higher digits hidden (width 0)");
        {
            auto* subs = static_cast<gfx::SprAttachSub*>(static_cast<gfx::SprAttachGroup*>(P.attach[3])->sub_ptr);
            CHECK(subs[1].dx == 0x73 && subs[2].dx == 0x61 && subs[3].dx == 0x52 && subs[4].dx == 0x43 && subs[5].dx == 0x34 && subs[6].dx == 0x25 && subs[7].dx == 0x16,
                  "score total offsets: label 0x73, digits base + 0x6f .. 0x24 with base -0xe (n < 1000)");
        }
        // the right-hand rows: icon 0xeb (0x606060), sign 0xd2 and three digits (0x2a6ea0): alpha 0 until procGradeStg fades them in
        for (int k = 0; k < 3; ++k) {
            const int sj = gs::kSubj[k];
            CHECK(headIdOf(P.spr[sj]) == 0xeb && rdU(P.spr[sj], 0x30) == 0x606060u && headIdOf(P.spr[sj + 1]) == 0xd2 && rdU(P.spr[sj + 1], 0x30) == 0x2a6ea0u &&
                      headIdOf(P.spr[sj + 2]) == 0xc7 && rdU(P.spr[sj + 4], 0x30) == 0x2a6ea0u,
                  "row sprites: 0xeb (0x606060), 0xd2 + 3 x 0xc7 (0x2a6ea0), alpha 0");
            auto* subs = static_cast<gfx::SprAttachSub*>(static_cast<gfx::SprAttachGroup*>(P.attach[gs::kAth[k]])->sub_ptr);
            CHECK(subs[1].dx == 0xc3 && subs[1].dy == 2 && subs[2].dx == 0xfc && subs[3].dx == 0xed && subs[4].dx == 0xde, "row slot offsets 0xc3, 0xfc 0xed 0xde");
        }
        // |cm| >= 1000 shows the metre glyph and divides by 100
        g.gradeStgDistStopCm = 1234;
        initGradeStg();
        CHECK(rdI(gs::pools().spr[14], 0x28) == 0xd && rdI(gs::pools().spr[14], 0x20) == 0x12 && headIdOf(gs::pools().spr[13]) == 0xd1 &&
                  headIdOf(gs::pools().spr[15]) == 0xc7 + 2 && headIdOf(gs::pools().spr[16]) == 0xc7 + 1 && rdI(gs::pools().spr[17], 0x20) == 0,
              "1234 cm: the 'm' glyph (u 0xd, width 0x12), '+' sign, 12 -> digits 2 1");
        g.gradeStgDistStopCm = 0;
        initGradeStg();
        CHECK(rdI(gs::pools().spr[13], 0x20) == 0, "0 cm: no sign (width 0)");
    }

    // ── 6. the grade stage: procGradeStg ──
    {
        resetSession();
        g.stopNowTime = 52437; g.scheduledTime = 52410;
        g.gradeStgDistStopCm = -250;
        g.score.bonusAccum[3] = 160;
        g.score.penaltyAccum[0] = -7; g.score.penaltyAccum[1] = -20; g.score.penaltyAccum[7] = -5;   // categories 0, 1, 7: page 0 j 0 / 1, page 2 j 1
        g.diaStatus20 = 0;
        initGradeStg();
        gs::Pools& P = gs::pools();
        gs::hooks().lifeDamage = [&](int d) { g.score.life += d; };
        auto alphaOf = [&](int sprIdx) { return rdU(P.spr[sprIdx], 0x30) >> 24; };
        auto low24 = [&](int sprIdx) { return rdU(P.spr[sprIdx], 0x30) & 0xffffffu; };
        // frames 1 .. 0x14: the bar grows (no boxes without a ledger here), nothing else
        for (int i = 1; i <= 0x14; ++i) procGradeStg();
        CHECK(g.gradeStgFrame == 0x14 && nInScore == 0 && nInLife == 0, "frames 1..0x14: no slide yet (frame < 0x14 returns after the bar, 0x14 has t = -1)");
        procGradeStg();   // frame 0x15: t = 0
        CHECK(g.gradeStgFrame == 0x15 && nInScore == 1 && nInLife == 1, "frame 0x15 (t = 0): inScore() and inLife() (frame - 0xd < 0x11)");
        auto* m0 = static_cast<SprMoveEntry*>(P.move[0]);
        CHECK(m0->tgtX == 6 && m0->tgtY == 287 && m0->done == 0, "t = 0: group athtbl[0] = 0 slides to xy[0] = (6, 287)");
        // page 0, column 0 starts at t = 0: icon 0xdb, the sum -7: sign 0xd2, digit 7 at the 1-digit offsets
        CHECK(headIdOf(P.spr[28]) == 0xdb && headIdOf(P.spr[29]) == 0xd2 && headIdOf(P.spr[30]) == 0xc7 + 7, "page 0 column 0: icon 0xdb, sign 0xd2, digit 7");
        CHECK(rdI(P.spr[31], 0x20) == 0 && rdI(P.spr[32], 0x20) == 0, "the two higher digits of 7 are hidden");
        {
            auto* subs = static_cast<gfx::SprAttachSub*>(static_cast<gfx::SprAttachGroup*>(P.attach[5])->sub_ptr);
            CHECK(subs[2].dx == -0xf + 0xde && subs[3].dx == -0xf + 0xcf && subs[4].dx == -0xf + 0xc0, "a one-digit sum: digit offsets 0xcf, 0xc0, 0xb1");
        }
        auto* m5 = static_cast<SprMoveEntry*>(P.move[5]);
        CHECK(m5->curX == 732.0f && m5->tgtX == 332 && m5->done == 0, "page start: the row group restarts at xy2.x and slides to xy.x");
        CHECK(alphaOf(28) == 0, "page start: alpha 0");
        procGradeStg();   // t = 1
        CHECK(alphaOf(28) == 4 && alphaOf(29) == 4 && alphaOf(30) == 4, "t = 1: alpha (1 * 0x80) / 0x1e = 4 on the five sprites");
        // column 1 (j = 1) is six frames behind: its page starts at t = 6
        for (int i = 0; i < 4; ++i) procGradeStg();      // t = 5
        CHECK(headIdOf(P.spr[33]) != 0xdc, "t = 5: column 1 not started yet");
        procGradeStg();                                  // t = 6
        CHECK(headIdOf(P.spr[33]) == 0xdc && headIdOf(P.spr[34]) == 0xd2 && headIdOf(P.spr[35]) == 0xc7, "t = 6: column 1 (category 1, sum -20): icon 0xdc, sign 0xd2, digit 0 (units)");
        CHECK(headIdOf(P.spr[36]) == 0xc7 + 2 && rdI(P.spr[37], 0x20) == 0, "the tens digit 2, no hundreds");
        procGradeStg();                                  // t = 7
        // t = 9 (frame 0x1e): the slide of athtbl[1] = 4
        procGradeStg(); procGradeStg();                  // t = 9
        auto* m4 = static_cast<SprMoveEntry*>(P.move[4]);
        CHECK(g.gradeStgFrame == 0x1e && m4->tgtX == 310 && m4->tgtY == 287 && m4->done == 0, "t = 9: group athtbl[1] = 4 slides to xy[4] = (310, 287)");
        CHECK(nInScore == 1, "inScore() only at t = 0");
        // t = 30: the ramp ends at 0x80; t = 31: the colour fade starts (grey 0xbe on the icon, orange on the sign and digits)
        while (g.gradeStgFrame < 0x33) procGradeStg();   // frame 0x33 = t 30
        CHECK(alphaOf(28) == 0x80 && alphaOf(29) == 0x80 && alphaOf(32) == 0x80, "t = 30: alpha 0x80");
        procGradeStg();                                  // t = 31
        CHECK(low24(28) == 0xbebebeu, "t = 31: the icon's colour c = 0xc0 - 64 / 30 = 0xbe (grey)");
        CHECK(low24(29) == (static_cast<uint32_t>((0xbe * 0x79) >> 7) | (static_cast<uint32_t>((0xbe * 0x55) >> 7) << 8) | (static_cast<uint32_t>(0xbe >> 2) << 16)),
              "t = 31: the sign / digits' colour: R = c*0x79>>7, G = c*0x55>>7, B = c>>2 (orange)");
        CHECK(alphaOf(28) == 0x80, "the colour write keeps the alpha");
        while (g.gradeStgFrame < 0x15 + 0x3c) procGradeStg();   // t = 60
        CHECK(low24(28) == 0x808080u, "t = 60 (0x3c): c = 0x80");
        const uint32_t fin = low24(29);
        procGradeStg();                                  // t = 61: past the page: untouched
        CHECK(low24(29) == fin && alphaOf(28) == 0x80, "t = 61: the page no longer writes the sprites");
        // page 1 (i = 1) starts 0x51 frames later: icon 0xdb + 3
        while (g.gradeStgFrame < 0x15 + 0x51) procGradeStg();
        CHECK(headIdOf(P.spr[28]) == 0xdb + 3, "page 1 (t = 0x51): column 0 shows category 3's icon (0xde)");
        // page 2 (i = 2), column 1 (category 7, sum -5): icon 0xdb + 7 at t = 0x51 * 2 + 6
        while (g.gradeStgFrame < 0x15 + 0xa2 + 6) procGradeStg();
        CHECK(headIdOf(P.spr[33]) == 0xdb + 7 && headIdOf(P.spr[35]) == 0xc7 + 5, "page 2 column 1: category 7: icon 0xe2, digit 5");
        // the last page (i == 5): tI = t - 0x1fd = 0 at frame 0x15 + 405
        g.score.life = 50;
        while (g.gradeStgFrame < 0x15 + 405 - 1) procGradeStg();
        procGradeStg();
        CHECK(headIdOf(P.spr[33]) == 0xea && headIdOf(P.spr[34]) == 0xd2 && headIdOf(P.spr[35]) == 0xc7 + 2 && headIdOf(P.spr[36]) == 0xc7 + 3 && rdI(P.spr[37], 0x20) == 0,
              "last page: the middle row shows the manner total -32: icon 0xea, sign, digits 2 3");
        CHECK(alphaOf(33) == 0 && alphaOf(28) == 0 && alphaOf(38) == 0, "last page frame 0: alpha 0 (the other two rows hidden)");
        CHECK(g.score.life == 50, "diaStatus+0x20 != 1: no setLifePointDamage");
        for (int i = 0; i < 45; ++i) procGradeStg();
        CHECK(alphaOf(33) == static_cast<uint32_t>(45 * 128 / 0x5a) && alphaOf(34) == static_cast<uint32_t>(45 * 128 / 0x5a) && alphaOf(37) == static_cast<uint32_t>(45 * 128 / 0x5a) &&
                  alphaOf(28) == 0,
              "last page t = 45: the middle row's alpha (t << 7) / 0x5a");
        // profile 1: the manner total is taken from the life
        resetSession();
        g.score.penaltyAccum[2] = -30;
        g.diaStatus20 = 1;
        g.score.life = 90;
        initGradeStg();
        gs::hooks().lifeDamage = [&](int d) { g.score.life = g.score.life + d < 0 ? 0 : g.score.life + d; };
        g.gradeStgFrame = 0x15 + 405 - 1;
        procGradeStg();
        CHECK(g.score.life == 60, "last page frame 0, DiaStatus+0x20 == 1: setLifePointDamage(manner total) -> life 90 - 30");
        // the exit: exitGradeStg -> state 1, frame 0x1c: outScore / outLife, the groups slide back to xy2, 28 frames, the pools freed
        exitGradeStg();
        const int outs0 = nOutScore;
        procGradeStg();
        CHECK(nOutScore == outs0 + 1 && nOutLife == 1 && g.gradeStgFrame == 0x1b, "exit: outScore() / outLife() on frame 0x1c");
        for (int k = 0; k < 8; ++k) {
            auto* mv = static_cast<SprMoveEntry*>(gs::pools().move[k]);
            CHECK(mv && mv->tgtX == gs::kXy2[k][0] && mv->tgtY == gs::kXy2[k][1] && mv->done == 0, "exit: every group's target = its start xy2");
        }
        int nExit = 1;
        while (g.gradeStgState == 1 && nExit < 100) { procGradeStg(); ++nExit; }
        CHECK(nExit == 28 && g.gradeStgState == 0 && g.gradeStgFrame == 0 && gs::pools().spr[0] == nullptr && gs::pools().attach[0] == nullptr,
              "the exit takes 28 frames, then the pools are freed and the state is 0");
    }

    std::printf(failures ? "grade_stage_literal_test: %d FAILED\n" : "grade_stage_literal_test: all passed\n", failures);
    return failures ? 1 : 0;
}
