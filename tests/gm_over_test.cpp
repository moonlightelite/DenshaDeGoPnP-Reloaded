// gm_over_test.cpp - the game-over overlay (graphics/gm_over.h, gmOverInit 0x1e6bbc / gmOverFuncMain 0x1e6f14 and the goFunc* /
// title_* / cursor_* family) against the original's behaviour as read from the decompiles (Ghidra and Binary Ninja agree) and
// measured on the original running on the RPi5 (tools/lane/orig_gameover_capture.sh): the sprite setup of gmOverInit, the
// frame timeline of the state machine (120 frames after the standstill, the title, the 300 count, the title leaving, the
// prompt), the yes / no keys and the commit (setEndMapMode 2 / 3, GameConditionBk bit 2 cleared, the fade-out mode 8).
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "graphics/gm_over.h"
#include "graphics/hud_gamesp.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); ++failures; } } while (0)

static GameState gs;

// A mode-0 TXM package: getTxmDatHead(pkg, i) == pkg + 4 + i*0x14; the width / height are the shorts at +2 / +4 of a head.
struct TxmPkg {
    int mode;
    char heads[0x120 * 0x14];
    void setSize(int i, short w, short h) {
        *reinterpret_cast<short*>(heads + i * 0x14 + 2) = w;
        *reinterpret_cast<short*>(heads + i * 0x14 + 4) = h;
    }
};
static TxmPkg pkg;

static int rdI(const void* rec, int off) { int v = 0; std::memcpy(&v, static_cast<const char*>(rec) + off, 4); return v; }
static uint32_t rdU(const void* rec, int off) { uint32_t v = 0; std::memcpy(&v, static_cast<const char*>(rec) + off, 4); return v; }

static std::vector<int> seCodes;
static std::vector<int> modeReq;
static int outGameSpCalls = 0, pcmStopCalls = 0;

static void bindHooks() {
    gmover::hooks().sePlay = [](int c) { seCodes.push_back(c); };
    gmover::hooks().setMainMapMode = [](int m) { modeReq.push_back(m); };
    gmover::hooks().outGameSp = [] { ++outGameSpCalls; };
    gmover::hooks().pcmStop = [] { ++pcmStopCalls; };
}

static int countSe(int code) {
    int n = 0;
    for (int c : seCodes) n += (c == code);
    return n;
}

int main() {
    std::memset(&gs, 0, sizeof(gs));
    nativeGameSession() = &gs;
    initPoly(8);
    initSprPool(0x40);
    CHECK(gs.polyBuff && gs.spBuff, "pools allocated");
    pkg.mode = 0;
    pkg.setSize(0x111, 232, 39);    // "Continue ?"
    pkg.setSize(0x112, 192, 120);   // cursor glow
    pkg.setSize(0x113, 360, 53);    // "Game Over"
    pkg.setSize(0x114, 392, 85);    // blurred "Game Over"
    pkg.setSize(0x115, 64, 36);     // "no"
    pkg.setSize(0x116, 88, 36);     // "yes"
    gs.gameSpMan = &pkg;
    gs.gameStatus1 = 0;
    gs.gameConditionBk = GameCond::RUNNING | GameCond::GAME_OVER | GameCond::EMERGENCY_BRAKE;
    gs.train.runMove = 0.0f;
    bindHooks();

    // ── 1. gmOverInit: the seven sprites and the tone box ──
    gmover::init();
    gmover::Ui& u = gmover::ui();
    for (int k = 0; k < 7; ++k) CHECK(u.goSpm[k] != nullptr, "sprite created");
    CHECK(u.scrnTPoly != nullptr, "tone box created");
    CHECK(rdI(u.goSpm[0], 0x1c) == 0x96, "goSpm0 y = 0x96");
    CHECK(rdI(u.goSpm[1], 0x08) == 0x2a && rdI(u.goSpm[1], 0x1c) == 0x85, "goSpm1 depth 0x2a, y 0x85");
    CHECK((rdU(u.goSpm[1], 0x0c) & 0x40000000u) != 0, "goSpm1 flag bit 30");
    CHECK(rdI(u.goSpm[2], 0x08) == 0x28 && rdI(u.goSpm[2], 0x18) == 0x67, "goSpm2 depth 0x28, x 0x67");
    CHECK(rdI(u.goSpm[3], 0x18) == 300 && rdI(u.goSpm[3], 0x1c) == 0xfa && rdI(u.goSpm[3], 0x54) == 116, "goSpm3 (Continue ?)");
    CHECK(rdI(u.goSpm[4], 0x1c) == 0x14a && rdI(u.goSpm[4], 0x54) == 44 && rdI(u.goSpm[4], 0x58) == 18, "goSpm4 (yes)");
    CHECK(rdI(u.goSpm[5], 0x1c) == 0x186 && rdI(u.goSpm[5], 0x54) == 32 && rdI(u.goSpm[5], 0x58) == 18, "goSpm5 (no)");
    CHECK(rdI(u.goSpm[6], 0x08) == 0x2a && rdI(u.goSpm[6], 0x54) == 94 && rdI(u.goSpm[6], 0x58) == 62, "goSpm6 (cursor glow) pivot");
    CHECK((rdU(u.goSpm[3], 0x30) & 0xffffffu) == 0x808060u && (rdU(u.goSpm[3], 0x30) >> 24) == 0, "tint 0x808060, alpha 0");
    CHECK((rdU(u.scrnTPoly, 0x0c) & 0x1000u) != 0 && rdI(u.scrnTPoly, 0x08) == 0x2b, "tone box flat-colour flag (0x1000), depth 0x2b");
    CHECK(rdI(u.scrnTPoly, 0x14) == -0x4b && rdI(u.scrnTPoly, 0x38) == 0x2a2 && rdI(u.scrnTPoly, 0x3c) == 0x1df, "tone box corners");
    CHECK(gs.timeCtlMode == 1, "StopTimeCtl");

    // ── 2. the timeline ──
    // frames 1..119: nothing (the standstill counter), frame 120: outGameSp, title_in starts, the tone box starts
    int frame = 0;
    auto step = [&]() { ++frame; gmover::funcMain(gs); };
    for (int i = 0; i < 119; ++i) step();
    CHECK(outGameSpCalls == 0 && u.frm.goFunc == 0 && u.toneMode == 0, "nothing before the 120th frame");
    step();
    CHECK(outGameSpCalls == 1 && pcmStopCalls == 1, "frame 120: outGameSp and PcmStop");
    CHECK(u.frm.goFunc == 1 && u.toneMode == 1 && u.inMde == 1 && u.inFrm == 120, "frame 120: title_in, tone fade, goFuncIn mode 1");
    CHECK(u.frm.ttlInFrame == 1, "title_in already ran in frame 120");
    // the tone alpha ramps (toneFrm * 0x50) / 0x1e over 30 frames, then holds 0x50
    for (int i = 0; i < 29; ++i) step();
    CHECK(u.toneMode == 3 && u.toneFrm == 0x1e, "tone fade complete after 30 frames");
    CHECK((rdU(u.scrnTPoly, 0x1c) >> 24) == 0x50, "tone alpha 0x50");
    // title_in settles (SePlay 0x41) and title_flush runs 30 frames
    int guard = 0;
    while (u.frm.goFunc != 2 && ++guard < 200) step();
    CHECK(u.frm.goFunc == 2 && countSe(0x41) == 1, "title_in -> title_flush with SePlay(0x41)");
    CHECK(rdI(u.goSpm[0], 0x18) == 0x78, "title settled at x 0x78");
    const int flushStart = frame;
    guard = 0;
    while (u.frm.goFunc != 0 && ++guard < 100) step();
    CHECK(frame - flushStart == 30, "title_flush lasts 30 frames");
    // the 300 count runs from 120 only while the title state is title_wait
    CHECK(u.inFrm == 120 && u.inMde == 1, "the count waits for the title");
    guard = 0;
    while (u.frm.goFunc != 3 && ++guard < 400) step();
    CHECK(u.frm.goFunc == 3 && u.inFrm == 0 && u.inMde == 2, "count reached 300 -> title_out");
    CHECK(u.mainSt == 0, "no last-leg shortcut");
    const int outStart = frame;
    guard = 0;
    while (u.mainSt != 1 && ++guard < 200) step();
    CHECK(u.mainSt == 1, "title_out finished -> goFuncContinue");
    CHECK(frame - outStart >= 60, "title_out lasts 60 frames");
    // goFuncContinue: 30 frames, then the yes/no fade-in (SePlay 4), 20 frames, then the select state with cursor_in
    guard = 0;
    while (u.mainSt != 2 && ++guard < 200) step();
    CHECK(u.mainSt == 2 && u.frm.curMode == 1, "goFuncContSelect with cursor_in started");
    CHECK(countSe(4) == 1, "SePlay(4) once at the start of the fade-in");
    guard = 0;
    while (u.frm.curMode != 0 && ++guard < 50) step();
    CHECK(u.frm.curMode == 0 && u.contMde == 0, "the prompt rests");
    CHECK((rdU(u.goSpm[3], 0x30) >> 24) == 0x80 && (rdU(u.goSpm[4], 0x30) >> 24) == 0x80 && (rdU(u.goSpm[5], 0x30) >> 24) == 0x80,
          "Continue ? / yes / no fully faded in");
    CHECK(rdI(u.goSpm[6], 0x1c) == 0x14a, "cursor on yes");

    // ── 3. keys: down toggles to no (menuSe(0) = SePlay(2)), up back; decide needs a resting cursor ──
    const size_t seBefore = seCodes.size();
    gs.mnkey[0] = 0x4000;
    step();
    CHECK(u.frm.sel == 1 && u.frm.curMode == 1 && seCodes.size() == seBefore + 1 && seCodes.back() == 2, "down -> sel 1, cursor_in, SePlay(2)");
    gs.mnkey[0] = 0x20;                    // decide while the cursor still moves: ignored
    step();
    CHECK(u.mainSt == 2, "decide ignored while the cursor moves");
    guard = 0;
    while (u.frm.curMode != 0 && ++guard < 50) step();
    CHECK(rdI(u.goSpm[6], 0x1c) == 0x186, "cursor on no");
    gs.mnkey[0] = 0x1000;
    step();
    CHECK(u.frm.sel == 0, "up -> sel 0");
    guard = 0;
    while (u.frm.curMode != 0 && ++guard < 50) step();
    gs.mnkey[0] = 0x20;
    step();
    CHECK(u.mainSt == 3 && seCodes.back() == 3, "decide -> goFuncEnd, SePlay(3)");

    // ── 4. goFuncEnd: the prompt fades out for 30 frames, then yes = setEndMapMode(2), mode 8, everything cancelled ──
    gs.gameConditionBk = GameCond::RUNNING | GameCond::GAME_OVER | GameCond::EMERGENCY_BRAKE;
    guard = 0;
    while (!gmover::commit().done && ++guard < 200) step();
    CHECK(gmover::commit().done && gmover::commit().endMode == 2 && gs.endmode == 2, "yes: endmode 2");
    CHECK(!modeReq.empty() && modeReq.back() == 8, "setMainMapMode(8)");
    CHECK((gs.gameConditionBk & GameCond::EMERGENCY_BRAKE) == 0, "GameConditionBk bit 2 cleared");
    CHECK((gs.gameConditionBk & GameCond::GAME_OVER) != 0, "bit 9 stays (the map reload clears it)");
    CHECK(u.goSpm[0] == nullptr && u.goSpm[6] == nullptr && u.scrnTPoly == nullptr && !u.active, "sprites and tone box cancelled");

    // ── 5. no: sel 1 -> endmode 3 and initGameStatusContinue ──
    gs.mnkey[0] = 0;
    gs.endmode = 0;
    modeReq.clear();
    gmover::init();
    CHECK(u.active, "re-init");
    u.mainSt = 2;
    u.frm.sel = 1;
    gs.mnkey[0] = 0x20;
    step();
    CHECK(u.mainSt == 3, "no: decide");
    guard = 0;
    while (!gmover::commit().done && ++guard < 200) step();
    CHECK(gmover::commit().endMode == 3 && gs.endmode == 3, "no: endmode 3");
    CHECK(!modeReq.empty() && modeReq.back() == 8, "no: setMainMapMode(8)");

    // ── 6. the last-leg shortcut: stationStat+0x28 == 1 skips the prompt (goFuncEndLast) ──
    gs.endmode = 0;
    modeReq.clear();
    gs.arrivalJudged = true;
    gs.runStopDist = {0.0f, 1000.0f};
    gs.itineraryIndex = 2;
    gmover::init();
    guard = 0;
    while (u.inMde != 2 && u.mainSt != 4 && ++guard < 1000) step();
    CHECK(u.mainSt == 4 && u.toneMode == 2, "last leg: goFuncEndLast, tone fades out");
    guard = 0;
    while (!gmover::commit().done && ++guard < 200) step();
    CHECK(gmover::commit().endMode == 3 && !modeReq.empty() && modeReq.back() == 8, "last leg: endmode 3 without the prompt");

    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("gm_over_test: all checks passed\n");
    return 0;
}
