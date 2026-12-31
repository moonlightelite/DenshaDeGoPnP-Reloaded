// hud_feed.h - the value cells the original's HUD widgets read.
//
// The original HUD does not read a struct. Each widget is wired to game state
// by pointer through setters called from initGameSp (0x1d1898):
//   setSpeedMeter(0, &Speed, &comLim, &comLimNext, &comAtc)     0x1d28c4
//   setNochBrakeInfo(&Dnoch, &Dbrake)                           0x1d5428
//   setGSensorInfo(&GSensePower, 70.0, 90.0)                    0x1cf0ec
//   setScoreInfo(&score, &count, 999999, 999)                   (game_status +0xc/+0x10)
//   setLifeInfo(&life, maxLife)                                 (game_status +8)
//   setDiatimeInfo(sched by value, &now)                        (game_status 0x318 / 0x314)
//   setNavi(judgeNaviDist, &_DistNext)                          0x1d3738
//   setGameItem(...), setDistPassRange(judgeStopLineDist)
// The port keeps ONE block of stable cells (this struct) that those setters
// point at; hudFeedUpdate() (hud_gamesp.h) refreshes it from GameState once
// per frame BEFORE procGameSp. This is the value-feed contract for the HUD
// data owner: correct values in these cells = correct HUD, no rendering code
// involved. Units are the original's (speed in km/h, distances in metres,
// clock in seconds of the day).
#pragma once

#include <cstdint>

namespace dgf {
namespace hudsp {

struct HudFeed {
    // procSpeedMeter (0x1d30a8)
    float speed      = 0.0f;   // Speed (0x6d2470): km/h (the dial needle + digits)
    float comLim     = 0.0f;   // comLim (0x6d2e2c): current speed limit km/h (0 = none)
    float comLimNext = 0.0f;   // comLimNext (0x6d2e3c): next speed limit km/h
    float comAtc     = 0.0f;   // comAtc (0x6d2e48): ATC speed limit km/h (the dial marker)
    // procNochBrake (0x1d5958)
    int   dnoch      = 0;      // Dnoch (0x6e17b8): min(Notch, 5), frozen while GameCondition & 0x102
    int   dbrake     = 0;      // Dbrake (0x6e17bc): Brake
    // procGSensor (0x1cf2a4)
    float gsense     = 0.0f;   // GSensePower (0x6d2...)
    // procScore / procChainScore (game_status +0xc / +0x10)
    int   score      = 0;      // score (bonus total)
    int   count      = 0;      // chain count
    // procLife (game_status +8)
    int   life       = 100;    // life points
    int   maxLife    = 100;    // getMaxLife()
    // procDiatime (game_status +0x318 by value / +0x314)
    int   diaSched   = 0;      // scheduled arrival (seconds of the day)
    int   diaNow     = 0;      // live clock (seconds of the day)
    // procNavi / procDist (_DistNext 0x6d4ca0 area, distance to the next stop)
    float distNext   = 0.0f;   // _DistNext: metres to the next stop
    int   naviDist   = 0;      // getJudgeNaviDist()
    float stopLineDist = 5.0f; // getJudgeStopLineDist() (distPassRange = value + 0.01)
};

inline HudFeed& hudFeed() {
    static HudFeed f;
    return f;
}

}  // namespace hudsp
}  // namespace dgf
