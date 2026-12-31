// start_sign_test.cpp - the station start sign: EntryDispStartStation (0x1d91ac) and ProcStationStart (0x1d9258) with InProc_StationStart
// (0x1d8918) / OutProc_StationStart (0x1d8cf8) (Ghidra and Binary Ninja agree), hud_ststart.h.
//   EntryDispStartStation(-1): counters, flag and StStartMode cleared. Otherwise (runMapFunc: every frame) it arms the sign once, on the first frame
//   a run that is not a lecture moves; the sign then lives 0xfa InProc frames + 0x19 OutProc frames and ends with StStartMode = -1.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "graphics/hud_gamesp.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); ++failures; } } while (0)

static GameState gs;

int main() {
    std::memset(static_cast<void*>(&gs), 0, sizeof(gs));
    new (&gs) GameState();
    nativeGameSession() = &gs;
    initPoly(64);
    initSprPool(16);

    // -1 clears everything
    gs.stationStartDispCnt = 7; gs.stationStartOutCnt = 3; gs.startStationDispFlg = 1; gs.stStartMode = 1;
    EntryDispStartStation(-1);
    CHECK(gs.stationStartDispCnt == 0 && gs.stationStartOutCnt == 0 && gs.startStationDispFlg == 0 && gs.stStartMode == -1, "-1 clears the sign");

    // standing: nothing is armed
    gs.gameMode = GameMode::Driver;
    gs.train.speed = 0.0f;
    EntryDispStartStation(1);
    CHECK(gs.stStartMode == -1 && gs.startStationDispFlg == 0, "standing: not armed");
    // a lecture (game mode 1) never arms it
    gs.gameMode = GameMode::Lecture;
    gs.train.speed = 5.0f;
    EntryDispStartStation(1);
    CHECK(gs.stStartMode == -1 && gs.startStationDispFlg == 0, "lecture: not armed");
    // the first moving frame of a driver run arms it, once
    gs.gameMode = GameMode::Driver;
    gs.stStartType = 3; gs.dMesOffset = 9;
    EntryDispStartStation(1);
    CHECK(gs.stStartMode == 0 && gs.stStartType == 0 && gs.dMesOffset == 0 && gs.startStationDispFlg == 1, "moving: StStartMode 0, type 0, offset 0, flag 1");
    gs.stStartMode = 1;
    EntryDispStartStation(1);
    CHECK(gs.stStartMode == 1, "armed once: later frames leave the mode alone");

    // the lifetime: InProc 0xfa frames, then OutProc 0x19 frames
    EntryDispStartStation(-1);
    gs.train.speed = 5.0f;
    EntryDispStartStation(1);
    int in = 0;
    while (gs.stStartMode == 0 && in < 1000) { hudsp::ssProc(gs); ++in; }
    CHECK(gs.stStartMode == 1 && in == 0xfb, "InProc: 0xfa counted frames, the next one hands over to the exit");
    CHECK(gs.stationStartDispCnt == 0xfa, "InProc counter stays at 0xfa");
    int out = 0;
    while (gs.stStartMode == 1 && out < 1000) { hudsp::ssProc(gs); ++out; }
    CHECK(gs.stStartMode == -1 && out == 0x1a, "OutProc: 0x19 counted frames, the next one ends the sign");
    hudsp::ssProc(gs);
    CHECK(gs.stStartMode == -1, "idle: ProcStationStart does nothing");

    // the bands of the first frames (the upper four, then the lower four from DispCnt 11); fresh pools (the loops above filled them)
    initPoly(64);
    initSprPool(16);
    EntryDispStartStation(-1);
    gs.train.speed = 5.0f;
    EntryDispStartStation(1);
    gs.entry1cnt = 0;
    hudsp::ssProc(gs);
    CHECK(gs.entry1cnt == 4, "DispCnt 0: four bands");
    gs.stationStartDispCnt = 10;
    initPoly(64);
    initSprPool(16);
    hudsp::ssProc(gs);
    CHECK(gs.entry1cnt == 4, "DispCnt 10: still four bands");
    gs.stationStartDispCnt = 11;
    initPoly(64);
    initSprPool(16);
    hudsp::ssProc(gs);
    CHECK(gs.entry1cnt == 8, "DispCnt 11: eight bands");

    std::printf("%s (%d failures)\n", failures ? "FAILED" : "all passed", failures);
    return failures ? 1 : 0;
}
