// hud_gamesp.h - the native in-game HUD driver: the original's game-sprite
// HUD (procGameSp 0x1d1be0 and its widgets) running on the port's sprite
// pool, and the glue the host loop calls.
//
// The visible HUD is NOT drawn by the renderer any more: every widget creates
// raw sprite records (entrySprite / entryFastSprite) from the game2d packages,
// attaches them to a group whose base is eased by procSprMove, and rewrites
// alpha / position / digit cells every frame. The records then flow through
// the same chain the menus use: procSprMove -> procSprAttach -> procSprShade
// -> sortSprite -> DALSpriteExecCommand -> writeSpriteBatchPackets.
//
// Host usage (main.cpp):
//   once per Playing entry:   hudsp::hudStart(state)       (queueGameSp + initGameSp
//                                                           + onGameSp + inGameSp)
//   each logic frame:         hudsp::hudFrame(state)       (feed + procGameSp; BEFORE
//                                                           procSprMove/Attach/Shade)
//                             ... drain ...
//                             hudsp::cancelEntry1()        (after the drain)
//   when Playing ends:        hudsp::hudStop()
//
// Widgets ported so far: see hudWidgetMask(). The legacy hand-drawn
// writeHudPackets skips the elements whose native widget is live.
#pragma once

#include "hud_common.h"
#include "sprite_batch.h"
#include "dal_prim.h"
#include "hud_speedmeter.h"
#include "hud_noch_brake.h"
#include "hud_gsensor.h"
#include "hud_life.h"
#include "hud_navi.h"
#include "hud_diatime.h"
#include "hud_dist.h"
#include "hud_camerasp.h"
#include "hud_chain.h"
#include "hud_score.h"
#include "hud_reaction.h"
#include "hud_scoresubj.h"
#include "hud_teitsu.h"
#include "hud_ststart.h"
#include "hud_intro.h"
#include "hud_spsign.h"
#include "../gamelogic/physics.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_map>

namespace dgf {
namespace hudsp {

// Bits of the widgets that are drawn natively (the legacy hand-drawn
// counterparts are suppressed while the bit is set).
enum HudWidget : unsigned {
    kWidgetSpeedMeter = 1u << 0,   // dial + limit label + limit pie (legacy blocks 1-3)
    kWidgetNochBrake = 1u << 1,    // notch/brake readout + brake gauge (legacy block 3 tail)
    kWidgetGSensor = 1u << 2,      // G-sensor gauge (legacy block 6)
    kWidgetLife = 1u << 3,         // passenger (life) icons (legacy block 10)
    kWidgetDiatime = 1u << 4,      // Arr./Now clock (legacy block 11)
    kWidgetDist = 1u << 5,         // the distance box "STOP <station> NNNm" (legacy block 5, stop-line rows)
    kWidgetTeitsu = 1u << 6,       // the 定通ポイント panel (legacy block 4)
};
inline unsigned& hudWidgetMaskRef() {
    static unsigned m = 0;
    return m;
}
inline unsigned hudWidgetMask() { return hudWidgetMaskRef(); }
inline bool hudActive() { return hudWidgetMaskRef() != 0; }

// DGF_TrainDataRecord.speed_meter_type_14 of the single train record of each
// diagram (gameDataAll[i] -> train_data_ptr_08 -> +0x14), read from the ELF
// (dgf, gameDataAll @0x422848; every diagram has exactly one record).
inline int speedMeterTypeForDiagram(int diagramGlobalIndex) {
    static const uint8_t t[78] = {
        9, 9, 6, 6, 9, 8, 9, 9, 6, 6, 8, 1, 0, 1, 0, 1, 0, 1, 0, 1,
        3, 7, 3, 3, 1, 3, 7, 3, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 3,
        4, 3, 4, 1, 1, 3, 4, 3, 1, 3, 4, 3, 5, 1, 3, 3, 1, 5, 3, 5,
        1, 6, 1, 1, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    if (diagramGlobalIndex < 0 || diagramGlobalIndex >= 78) return 0;
    return t[diagramGlobalIndex];
}

// Refresh the cells the widgets read through their setter pointers. The data
// owner (hud_data) refines the mapping from GameState; the rendering side
// reads only these cells.
inline void hudFeedUpdate(const GameState& st) {
    HudFeed& f = hudFeed();
    f.speed = st.train.speedKmh();
    f.comLim = activeSpeedLimit(st.speedLimits);
    f.comLimNext = st.train.comLimNext;
    f.comAtc = st.train.comAtc;
    f.dnoch = st.drawNoch;             // Dnoch = min(Notch,5), held while GameCondition & 0x102 (hudFeedsStep)
    f.dbrake = st.drawBrake;           // Dbrake
    f.gsense = st.train.gsensor;
    f.score = st.score.totalBonus;
    f.count = st.score.chainCount;
    f.life = st.score.life;
    // getMaxLife() 0x1cbefc = ScoreTbl[(Enjoy flag) * 0x43 + tier] (Ghidra + Binary Ninja): 100 / 90 / 80 / 70 / 50 by the diagram's difficulty tier, latched into GameState::maxLife at the run start.
    // setLifeInfo(&life, getMaxLife()) at initGameSp hands it to the life widget: initLife 0x1d0fe8 hides the back-row icons beyond it (alpha 0 once the remaining life is < 1, 10 per icon)
    // and procLife's colour ramp is keyed on maxLife / 2. The feed kept its default 100, so every diagram below tier 0 drew the full 10 dark slots and the ramp of a 100-point life
    // (Tokaido 58, tier 2, life 60: ten slots and a yellow-green fill, the original shows eight slots and a green one).
    f.maxLife = st.maxLife;
    // After a passed station (PassNow != 0, InitTimeCtl(0) 0x213630): the widget reads the passed row's time and the clock frozen at the passing moment for 300 clock
    // frames (setDiatimeInfo(PassArv, &PassNow)); TimeCtl's expiry re-points it at gs+0x318 and the live clock.
    const bool passing = st.passNow != 0;
    f.diaSched = passing ? st.passArv : st.scheduledTime;
    f.diaNow = passing ? st.passNow : st.currentTime;
    // The "Arr." row shows the scheduled arrival BY VALUE (hud_diatime.h: refreshed only while the dirty flag is up). The
    // original raises it again with setDiatimeInfo from InitTimeCtl (0x213630) at the start of every leg; here the widget was
    // only seeded once at the HUD start, so after the first stop the row kept the first stop's time (Osaki -> Shinagawa
    // 14:33:30 stayed on screen on the Shinagawa -> Tamachi leg). Re-seed when the leg starts running (departure permitted, staStart == 4) and the schedule moved.
    // (2026-11-10, clock audit) The ORIGINAL raises setDiatimeInfo(next stop, &clock) in InitTimeCtl(1) (0x213630, initMapStationStop 0x1e75c0), i.e. at the
    // START MODE ENTRY of the leg, before the widget slides in (mapstart_DoorClose's inGameSp, 0x1e98bc): the first __update_drawtime of the slide-in already
    // writes the next stop's Arr value and tints the Now row by (clock - next stop). The port re-seeded only at the departure (staStart 4), so for the whole door-close
    // wait (the 19-26 s count-up from SaveStartNowTime - dwell) the Arr row showed the stop just served and the Now row was tinted late/early against it, then both
    // jumped at the departure. initTimeCtlLegStart moves scheduledTime at the Start-mode entry, so the Start mode re-seeds as well (the walk, mainMapMode ShortReplay,
    // keeps the served stop's value: the widget is still up there).
    if (((st.mainMapMode == MainMapMode::Run && st.staStart == 4) || st.mainMapMode == MainMapMode::Start) && diah().sched != f.diaSched)
        setDiatimeInfoHud(f.diaSched, &f.diaNow);
    f.distNext = st.distNext;          // _DistNext (route-graph distance to the next stop)
    // getJudgeStopLineDist(): the approach window of the diagram-difficulty tier
    // (kStopLineTiers outer distance; setDistPassRange adds 0.01 in the widget).
    int tier = st.diaDiffTier;
    if (tier < 0) tier = 0;
    if (tier > 4) tier = 4;
    f.stopLineDist = stopLineTier(judgeProfile(st.diaStatus20), tier).outer;   // getJudgeStopLineDist 0x1c6234: judgeTbl row (Enjoy flag), stop_window[tier][0]
}

// The navi strip wiring is default ON (DGF_NAVI_WIRED=0 opts out): Osaki standstill navi strip ROI MAE 47.99 -> 0.28 against the original.
inline bool naviWiredKnob() {
    static const bool on = [] {
        const char* v = std::getenv("DGF_NAVI_WIRED");
        return !(v != nullptr && v[0] == '0');   // default on; DGF_NAVI_WIRED=0 opts out
    }();
    return on;
}

// 0x1d1898 initGameSp (the parts that exist so far): queueGameSp binds the
// two packages; the setters point the widgets at the feed cells; the widgets
// initialise; the fade clock resets and queueGameSpState latches to 1.
inline void hudInitGameSp(const GameState& st) {
    auto* s = nativeGameSession();
    if (!s) return;
    gfx::game2dBindSession();
    hudFeedUpdate(st);
    HudFeed& f = hudFeed();
    setSpeedMeterHud(0, &f.speed, &f.comLim, &f.comLimNext, &f.comAtc);
    setNochBrakeInfoHud(&f.dnoch, &f.dbrake);          // setNochBrakeInfo(getDrawNochP, getDrawBrakeP)
    setGSensorInfoHud(&f.gsense, 70.0f, 90.0f);        // setGSensorInfo(getGsensorP, 70, 90)
    setGameItem(s->itemSlotA, &s->itemSlotACount, s->itemSlotB, &s->itemSlotBCount);  // setGameItem(dia+0x24, &dia+0x28, dia+0x2c, &dia+0x30) 0x1d1898
    setScoreInfoHud(scoh(), &f.score, &f.count, 999999, 999);   // setScoreInfo(score, chain count, caps)
    setLifeInfoHud(&f.life, f.maxLife);                // setLifeInfo(&life, getMaxLife())
    setDiatimeInfoHud(f.diaSched, &f.diaNow);          // setDiatimeInfo(sched, &nowClock)
    distSetPassRange(dish(), f.stopLineDist);          // setDistPassRange(getJudgeStopLineDist())
    dish().live = &f.distNext;                         // &_DistNext
    smInit(smh());                     // initSpeedMeter() at type 0 (then inGameSp re-inits)
    nbInit(nbh());                     // initNochBrake
    gsInit(gsh());                     // initGSensor
    if (naviWiredKnob()) naviSetNavi(naviHud(), s->judgeNaviDist, &f.distNext);   // setNavi(getJudgeNaviDist(), &_DistNext); n = max(2, judge)
    if (naviWiredKnob()) naviInit(naviHud());  // initNavi (the strip starts hidden, state 1)
    distInit(dish(), 1, s->gameStatus0 == 2 ? 1 : 0);  // initDist(1, (uint)(gameStatus0 == 2))
    scoreInit(scoh());                 // initScore (the RNG draws of its six digit cells)
    lifeInit(lifeh());                 // initLife
    diaInit(diah());                   // initDiatime
    initGuide();                       // initGuide (initGameSp, after initDiatime)
    if (reactionKnob()) subjInit();    // initScoresubj (0x1d6cc1; initGameSp: after initGuide, before initChainScore)
    initChainScore();                  // initChainScore (0x1ccba4; initGameSp: after initScoresubj, before initGameItem / initReaction): the state half
    chainSpritesInit();                // ... and its sprites (hud_chain.h): the "N chain" caption, the points digits, the 16 burst particles
    initGameItem();                    // initGameItem (0x1d03b8; initGameSp: after initScoresubj / initChainScore, before initReaction; unconditional)
    if (reactionKnob()) {
        reactionInit(reah());          // initReaction (0x1d5cd0)
    }
    if (cameraSpKnob()) csInit(csh()); // initCameraSp (0x1cbf20; initGameSp: after initReaction, before initSpSign)
    s->gameSpAnim = 0;                 // 0x6d4ba0
    s->gameSpFlg = 0;                  // 0x6d4ba4
    s->queueGameSpState = 1;           // 0x6d4b9c
    hudWidgetMaskRef() |= kWidgetSpeedMeter | kWidgetNochBrake | kWidgetGSensor |
                          kWidgetLife | kWidgetDiatime | kWidgetDist;
    spsignInit(*s);                    // initSpSign (0x1d7208; initGameSp: before initIntroduction): the course-end banner, idle (hud_spsign.h)
    introInit(*s);                     // initIntroduction (0x1cfe78; initGameSp: after initSpSign, before initKiraStar): the four banner sprites, hidden
    initKiraStar();                    // initKiraStar (0x1d78cc; initGameSp: the last widget): two pools of 24 additive star sprites, idle
    if (teitsuNativeKnob()) {
        hudWidgetMaskRef() |= kWidgetTeitsu;
        s->ttNativeDrive = true;
        ttFree();
    }
}

// 0x1d1ab4 inGameSp (the parts that exist so far).
inline void hudInGameSp(const GameState& st) {
    auto* s = nativeGameSession();
    if (!s) return;
    const bool notConductor = (s->gameStatus0 != 2);
    if ((s->gameStatus0 == 1 || s->save.options.flag_00 != 0) && notConductor) {
        int type = 0;
        if (s->save.options.flag_00 != 2) type = speedMeterTypeForDiagram(st.menuFlow.diagramId);
        setSpeedMeterTypeHud(type);
        smInit(smh());
        smIn(smh());
    }
    // inGSensor gate (0x1d1ab4): (gameStatus0 == 1 || option+8 == 1) && not conductor.
    if ((s->gameStatus0 == 1 || s->save.options.flag_08 == 1) && notConductor) gsIn(gsh());
    // inNavi (BN 0x1d1ab4): (gameStatus0 == 1 || option+0x0c == 1), with no conductor gate.
    if (naviWiredKnob() && (s->gameStatus0 == 1 || s->save.options.flag_0c == 1)) naviIn(naviHud());
    // inGameItem (0x1d1ab4): gated on game_status[0xd6] = dia_status+0x20, the Enjoy flag; Normal runs never slide the item panel in.
    if (s->diaStatus20 != 0) inGameItem();
    // The guide gate (gameStatus0 == 1 or option+0x10 == 1, not in conductor mode) runs
    // inGuideAll; the tail (inNochBrake, inDiatime, inScore, inLife) runs when not in
    // conductor mode, and inScore/inLife run in every case.
    if ((s->gameStatus0 == 1 || s->save.options.flag_10 == 1) && notConductor) inGuideAll();  // structural gate: gameStatus0 == 1 (inGameSp 0x1d1ab4 *piVar2 == 1) or option +0x10 == 1 (0x1d1ab4 *(iVar6+0x10) == 1)
    if (notConductor) {
        nbIn(nbh());
        diaIn(diah());
    }
    scoreIn(scoh());                   // inScore (both paths)
    lifeIn(lifeh());
}

// 0x1d1be1 procGameSp: the fade clock, then the widget procs (in the original's
// order; only the ported ones run).
inline void hudProcGameSp() {
    auto* s = nativeGameSession();
    if (!s || s->queueGameSpState == 0) return;
    if (introProcSkip()) return;       // a frame of the start demo's loops without the procGameSp call (start_demo.h)
    if (s->gameSpFlg == 1) {
        s->gameSpAnim += 4;
        if (s->gameSpAnim > 0x80) s->gameSpAnim = 0x80;
    } else {
        s->gameSpAnim -= 4;
        if (s->gameSpAnim < 0) s->gameSpAnim = 0;
    }
    // procGameSp order (0x1d1be0): SpeedMeter, NochBrake, GSensor, Navi, Dist,
    // Score, Life, Diatime, Guide, ... (only the ported procs run here).
    smProc(smh());
    nbProc(nbh());
    gsProc(gsh());
    if (naviWiredKnob()) naviProc(naviHud());  // procNavi (BN 0x1d39ec): after GSensor, before Dist (the procGameSp order)
    distProc(dish());
    scoreProc(scoh());
    lifeProc(lifeh());
    diaProc(diah());
    procGuide();                       // the guide queue (procGameSp: after Diatime)
    if (reactionKnob()) subjProc();    // procScoresubj (0x1d6fec; procGameSp: after Guide, before procChainScore)
    procChainScore();                  // procChainScore (0x1cd070; procGameSp: after Scoresubj, before GameItem / Reaction): the chain popup's state machine and SEs
    procGameItem();                    // procGameItem (0x1d0790; procGameSp: after procChainScore, before procReaction)
    if (reactionKnob()) {
        reactionProc(reah());          // procReaction (0x1d5ee4)
    }
    if (cameraSpKnob()) csProc(csh()); // procCameraSp (0x1cc128; procGameSp: after procReaction, before procSpSign / procIntroduction)
    procSpSign();                      // procSpSign (0x1d73b8; procGameSp: after procCameraSp, before procIntroduction): the banner's zoom / fade ramps
    procIntroduction();                // procIntroduction (0x1d00f8; procGameSp: after procSpSign, before procKiraStar): the start banner's fade
    procKiraStar();                    // procKiraStar (0x1d7c08; procGameSp: after procIntroduction, before procTeitsuTeisoku)
    if (auto* gs = nativeGameSession()) ttProc(*gs);   // procTeitsuTeisoku (0x1dafb4; procGameSp: after procKiraStar)
    // ProcStationStart (0x1d9258; procGameSp: after procTeitsuTeisoku): the station start sign. DGF_START_SIGN=0 opts out.
    if (auto* gs = nativeGameSession()) { if (knobDefaultOn("DGF_START_SIGN")) ssProc(*gs); }
}

// -- host glue ---------------------------------------------------------------
// outNavi through the hook: the legacy outGameSp calls outNavi (BN 0x1d1b95 -> 0x1d3988), which lands here while the HUD runs.
inline void hudNaviOutHook() { naviOut(naviHud()); }

// inReaction through the hook (judgeNoiseHorn and the other penalty judges land here while the HUD runs).
inline void hudInReactionHook(int seqId) {
    reactionIn(reah(), seqId);
    if (std::getenv("DGF_HUD_DEBUG")) {
        auto* s = nativeGameSession();
        std::fprintf(stderr, "[reaction] in seq=%d state=%d move=%p\n", seqId, s ? s->reaction : -1, reah().move);
    }
}

inline bool& hudStartedRef() {
    static bool v = false;
    return v;
}
inline bool hudStarted() { return hudStartedRef(); }
// outGameSp has slid the widgets out (the station-result walk, the game-over overlay) and no inGameSp has brought them back yet: the next
// mapstart_DoorClose (every departure, 0x1e98bc) runs inGameSp again.
inline bool& hudOutDoneRef() {
    static bool v = false;
    return v;
}

// The score and life widgets on their own (procGradeStg 0x1c50c8: inScore() / inLife() at the grade stage's frame 0x15, outScore() /
// outLife() when it leaves, frame 0x1c of state 1): the same calls the full inGameSp / outGameSp make.
inline void hudScoreIn() { if (hudStartedRef()) scoreIn(scoh()); }
inline void hudLifeIn() { if (hudStartedRef()) lifeIn(lifeh()); }
inline void hudScoreOut() { if (hudStartedRef()) { scoreOut(scoh()); hudOutDoneRef() = true; } }   // the next mapstart_DoorClose brings it back
inline void hudLifeOut() { if (hudStartedRef()) { lifeOut(lifeh()); hudOutDoneRef() = true; } }

// 0x1d1b94 outGameSp (Ghidra and BN read): every widget slides out. The original's order: outSpeedMeter, outNochBrake,
// outGSensor, outNavi, outScore, outLife, outDiatime, outGameItem, outReaction, outDist, outScoresubj, outCameraSp,
// outKiraStar(0), outKiraStar(1), outGuideAll, OutTeitsuTeisoku. The native widgets use their own Out functions; the
// ones without a native widget keep the session-state versions of native_ports.h. Called by the game-over overlay
// (gmover::goFuncIn, 0x1e6a7c, 120 frames after the standstill); the other callers of the legacy outGameSp are unchanged.
inline void hudOutGameSp() {
    if (!hudStartedRef()) return;
    smOut(smh());                                    // outSpeedMeter 0x1d303d
    nbOut(nbh());                                    // outNochBrake 0x1d58f5
    gsOut(gsh());                                    // outGSensor 0x1cf241
    if (naviWiredKnob()) naviOut(naviHud());         // outNavi 0x1d3988
    scoreOut(scoh());                                // outScore
    lifeOut(lifeh());                                // outLife
    diaOut(diah());                                  // outDiatime
    outGameItem();                                   // outGameItem 0x1d0705 (session state)
    if (reactionKnob()) reactionOut(reah());         // outReaction 0x1d5e75
    distOut(dish());                                 // outDist
    outScoresubj();                                  // outScoresubj 0x1d6f7d (session state)
    outCameraSp();                                   // outCameraSp 0x1cc0b9 (session state)
    outKiraStar(0);                                  // outKiraStar 0x1d7ba9
    outKiraStar(1);
    outGuideAll();                                   // outGuideAll 0x1cfab8
    OutTeitsuTeisoku();                              // OutTeitsuTeisoku 0x1db5d5 (session state)
    hudOutDoneRef() = true;
}

// setMapDistInfo (changeStation / startMapFunc) -> the byte-exact port, fed by the
// distance feed cell (_DistNext).
inline void hudSetMapDistInfoHook() { distSetMapInfo(dish(), &hudFeed().distNext); }
// inDistInfo(1, mode, 0, 0, live): the Teitsu event switches the box to the "定通ポイント まで" variant (modes 6..9).
inline void hudInDistInfoHook(int mode, float* live) { distInDistInfo(dish(), 1, mode, 0, 0, live); }

// The HUD widgets' slide-in (inGameSp 0x1d1ab4) of a normal run waits for the end of the departure intro: the original's
// only inGameSp call of a normal (non-conductor, non-lecture) run is mapstart_DoorClose (0x1e98bc; xrefs of 0x1d1ab4:
// 0x1c8a4e lecture, 0x1e907c joinMapFunc, 0x1e9c24 / 0x1e9dc8 startMapFunc conductor paths, 0x1e98c0), so the intro (the
// route-map panel on the dark letterboxed scene) has no HUD. hudStart defers the call for a driver run that has not left
// the intro; main.cpp runs it when mapstart_DoorClose raises GameState::inGameSpRequest (or at the latest when the run
// goes live). DGF_INTRO_HUD_LATE=0 restores the immediate slide-in.
inline bool& hudInPendingRef() {
    static bool v = false;
    return v;
}
inline bool hudInDeferred(const GameState& st) {
    // A run that has not reached the running mode yet (the first start and the retry after a game over both begin in
    // Init / Start); the legs after the first keep the widgets that are already in.
    const bool beforeRun = st.mainMapMode == MainMapMode::Init || st.mainMapMode == MainMapMode::Start;
    if (!beforeRun || !knobDefaultOn("DGF_INTRO_HUD_LATE")) return false;
    // The ORIG's slide-in law: inGameSp runs ONLY in mapstart_DoorClose
    // (0x1e98bc) — for the conductor modes the first departure's door-close
    // entry is the mode-8 lecture exit (startMapFunc case 8 ->
    // conductorDoorCloseEntry, departure.h), so the departure-intro cab view
    // AND the first-departure door-close lecture both run HUD-less (the
    // ab_lecture_r3 ORIG captures: no HUD under the word menu). The driver
    // mode defers the same way (the intro demo view); the release fires on
    // the mapstart_DoorClose request either mode raises.
    return st.gameMode == GameMode::Driver || st.gameMode == GameMode::Conductor ||
           st.gameMode == GameMode::Conductor2;
}
// The deferred inGameSp: once; and again after an outGameSp (the legs after the first: the station-result walk slid the widgets out at the stop
// and mapstart_DoorClose's inGameSp brings them back when the next departure's intro closes — without it every later leg ran without the cab
// HUD: speedometer, ATC badge, score, clock).
inline void hudInGameSpRelease(const GameState& st) {
    if (!hudStartedRef() || !(hudInPendingRef() || hudOutDoneRef())) return;
    hudInPendingRef() = false;
    hudOutDoneRef() = false;
    hudInGameSp(st);
    hudSetMapDistInfoHook();           // mapstart_DoorClose: inGameSp(); InCarLight(); setMapDistInfo() (0x1e98bc..0x1e98c8)
}

inline void hudStart(const GameState& st) {
    if (hudStartedRef()) return;
    hudStartedRef() = true;
    initItem();                        // the first leg's initMapStationStop (0x1e75c0 -> initItem 0x1e7624): the item run state of an earlier run is gone
    hudInitGameSp(st);
    onGameSp();                        // 0x1d1a94: gameSpFlg = 1 (the fade-in clock runs)
    if (hudInDeferred(st)) hudInPendingRef() = true;
    else hudInGameSp(st);
    p_setMapDistInfoHook = &hudSetMapDistInfoHook;
    p_inDistInfoHook = &hudInDistInfoHook;
    if (naviWiredKnob()) p_naviOut = &hudNaviOutHook;
    if (cameraSpKnob()) {
        p_inCameraSpHook = &csIn;
        p_outCameraSpHook = &csOut;
    }
    if (reactionKnob()) {
        p_inReactionHook = &hudInReactionHook;
        p_inScoresubjHook = &subjIn;
    }
    if (!hudInPendingRef()) hudSetMapDistInfoHook();   // startMapFunc: inGameSp(); setMapDistInfo(); (deferred with the slide-in)
    if (auto* s = nativeGameSession()) {
        std::fprintf(stderr,
                     "[hud] start: diagram=%d meterType=%d state=%d opt0=%d gameStatus0=%d "
                     "g2d mem=%u vram=%u attach=%p move=%p face=%p mapMode=%d gameMode=%d inPending=%d\n",
                     st.menuFlow.diagramId, smh().type, smh().state,
                     s->save.options.flag_00, s->gameStatus0, gfx::game2dMem().count,
                     gfx::game2dVram().count, smh().attach, smh().move, smh().sp[12],
                     static_cast<int>(st.mainMapMode), static_cast<int>(st.gameMode), hudInPendingRef() ? 1 : 0);
        std::fflush(stderr);
    }
}

inline void hudStop() {
    if (!hudStartedRef()) return;
    hudStartedRef() = false;
    hudInPendingRef() = false;
    hudOutDoneRef() = false;
    smFree(smh());
    nbFree(nbh());
    gsFree(gsh());
    if (naviWiredKnob()) naviFree(naviHud());  // freeNavi (BN 0x1d39b4)
    distFree(dish());
    scoreFree(scoh());
    lifeFree(lifeh());
    diaFree(diah());
    freeGuide();                       // freeGuide (0x1cfbe0; freeGameSp 0x1d1a10: after freeScoresubj): the signal guide badges (ATC / limit plates) leave with the HUD
    p_setMapDistInfoHook = nullptr;
    p_inDistInfoHook = nullptr;
    p_naviOut = nullptr;
    p_inCameraSpHook = nullptr;
    p_outCameraSpHook = nullptr;
    if (cameraSpKnob()) csFree(csh());   // freeCameraSp
    if (reactionKnob()) {
        p_inReactionHook = nullptr;
        p_inScoresubjHook = nullptr;
        subjFree();                    // freeScoresubj (0x1d6fa1)
    }
    chainSpritesFree();                // freeChainScore (0x1ccff4)
    freeChainScore();
    freeGameItem();                    // freeGameItem (0x1d0750; freeGameSp: after freeChainScore, before freeReaction)
    if (reactionKnob()) reactionFree(reah());  // freeReaction (0x1d5e94)
    if (auto* s = nativeGameSession()) {
        s->queueGameSpState = 0;
        s->gameSpAnim = 0;
        s->gameSpFlg = 0;
    }
    ttFree();
    if (auto* gs = nativeGameSession()) { gs->ttNativeDrive = false; introFree(*gs); spsignFree(*gs); }   // freeIntroduction (0x1d02c8), freeSpSign (0x1d7384)
    freeKiraStar();                    // freeKiraStar (0x1d7bc4; freeGameSp: after freeIntroduction)
    hudWidgetMaskRef() = 0;
}

inline void hudFrame(const GameState& st) {
    if (!hudStartedRef()) return;
    hudFeedUpdate(st);
    hudProcGameSp();
    static const bool dbg = std::getenv("DGF_HUD_DEBUG") != nullptr;
    if (dbg && reactionKnob() && reah().tbl) {
        auto& r = reah();
        auto* mv = static_cast<SprMoveEntry*>(r.move);
        static int rn = 0;
        if ((rn++ % 10) == 0)
            std::fprintf(stderr, "[reaction] st=%d fade=%d entry=%d frame=%d a=%d,%d,%d,%d mv=(%.1f,%.1f)->(%d,%d) done=%d rec0=%08x\n",
                         nativeGameSession()->reaction, r.fade, r.entry, r.frame, r.alpha[0], r.alpha[1], r.alpha[2], r.alpha[3],
                         mv ? mv->curX : 0.f, mv ? mv->curY : 0.f, mv ? mv->tgtX : 0, mv ? mv->tgtY : 0, mv ? mv->done : -1,
                         r.sp[0] ? RU(r.sp[0], 0x30) : 0);

    }
    if (dbg && reactionKnob() && nativeGameSession()->scoresubj.done24 > 0) {
        auto& q = nativeGameSession()->scoresubj;
        static int sn = 0;
        if ((sn++ % 10) == 0) {
            void* ra = q.recA[0];
            auto* ma = static_cast<SprMoveEntry*>(q.cond[0]);
            std::fprintf(stderr, "[subj] done24=%d st=%d fade=%d decay=%d ma=(%.1f,%.1f)->(%d,%d) done=%d recA xy=(%d,%d) w=%d h=%d col=%08x prio=%d tex=%08x head=%p\n",
                         q.done24, q.state[0], q.fade[0], q.decay[0], ma ? ma->curX : 0.f, ma ? ma->curY : 0.f,
                         ma ? ma->tgtX : 0, ma ? ma->tgtY : 0, ma ? ma->done : -1,
                         ra ? RI(ra, 0x18) : 0, ra ? RI(ra, 0x1c) : 0, ra ? RI(ra, 0x20) : 0, ra ? RI(ra, 0x24) : 0,
                         ra ? RU(ra, 0x30) : 0, ra ? RI(ra, 0x08) : 0, ra ? RU(ra, 0x50) : 0, ra ? (void*)recHead(ra) : nullptr);
        }
    }
    if (dbg) {
        static int n = 0;
        static const bool dbgEvery = std::getenv("DGF_HUD_DEBUG") != nullptr && std::getenv("DGF_HUD_DEBUG")[0] == '2';   // =2: every frame
        if (n < 40 || (n % 60) == 0 || dbgEvery) {
            auto& m = smh();
            auto* g = static_cast<SprGroup*>(m.attach);
            std::fprintf(stderr,
                         "[hud] f%d state=%d fade=%d anim=%d base=(%d,%d) needle.rot=%d "
                         "speed=%.1f lim=%.1f atc=%.1f digA=%d a0=%d a5=%d\n",
                         n, m.state, m.fade, nativeGameSession()->gameSpAnim,
                         g ? g->base_x : 0, g ? g->base_y : 0,
                         m.sp[13] ? RI(m.sp[13], 0x64) : 0, hudFeed().speed,
                         hudFeed().comLim, hudFeed().comAtc, m.digA, m.alpha[0], m.alpha[5]);
            std::fflush(stderr);
        }
        ++n;
    }
}

// DGF_POLY (default ON, =0 opts out): the box pool is allocated (CRinit2DMan 0x1af2cc -> initPoly(0x15e), BN/Ghidra 0x1af36a)
// and drained into the HUD sprite batch. DGF_POLY=0: the pool stays null as on the old master, so entryFastBox1 refuses every
// box and the HUD output is master's.
inline bool polyKnob() {
    static const bool on = [] {
        const char* v = std::getenv("DGF_POLY");
        return !(v != nullptr && v[0] == '0');   // default on; DGF_POLY=0 opts out
    }();
    return on;
}

// ── The retained prim nodes of the last tick (DGF_POLY_GHOST=0 opts out) ─────────────────────────────────────────────────────────────────────────────────
// sortPoly 0x1ae0d0 hands every accepted record to DALPrimAdd; the flush (DALPrimExecCommand 0x19e17c -> DALPrimDraw 0x19da24) draws a RETAINED node per
// command, found by the key {screen, scale, point[8], primType} (draw_family.h PrimKey; the colour and the draw priority are NOT in the key). A record whose
// vertices (or scale) change from one tick to the next therefore gets a NEW node, and the node of the previous key stays alive for one more frame: the
// destroy queue only takes it at the next DALPrimDrawStart 0x19b65c (nodes beyond the key's use count; dal_prim.h), and it draws with the properties
// of its last flush. The same rule as the sprite nodes (sprite_batch.h, DGF_SPRITE_GHOST). A record that is not drawn any more (cancelled) leaves its node for one
// frame, too. A record whose key repeats (a colour or depth change only) keeps its node and draws once.
// Measured on the original's recorded frames of the departure intro (tools/lane/orig_gldt_seq.sh run sqa, Yamanote 01, tags p1_403 .. p1_420; the per-record
// comparison tools/lane/seq_sprdump_cmp.py): the closing route panel's letterbox bars (three boxes, the middle two shrinking 10.3 px a tick) are drawn twice in
// every tick from the second closing tick on, the previous tick's pair first (draws 217/218 = the 135.4 px pair, 219/220 = the 125.1 px pair at ev 403,
// same depth, the older one first), and so are the five navi marks that slide 34 px a tick (alpha 0 -> 0.063 -> 0.125 ...); the static bars (ev 400 .. 402) are
// drawn once. The port drew the current records only, so the bars' edge came one tick (10 px) early.
// The batch draws the ghosts ahead of the live records of the same depth (the original's node order: the older node first). A ghost whose depth lies under
// every sprite is drawn by the batch too (its prim command does not exist; the order against the live prim-path record of the same depth is not reproduced).
// polyGhostClock (the host's swap counter; unbound = never stale): the retained set is dropped when the drain was not called for more than 2 swaps (a HUD that
// went away and came back has no nodes).
inline int& polyGhostForce() { static int v = -1; return v; }   // tests: 0 / 1 overrides the environment, -1 = DGF_POLY_GHOST (default on)
inline bool polyGhostOn() {
    if (polyGhostForce() >= 0) return polyGhostForce() != 0;
    static const bool on = [] { const char* v = std::getenv("DGF_POLY_GHOST"); return !(v != nullptr && v[0] == '0'); }();
    return on;
}
inline int (*polyGhostClock)() = nullptr;
// DGF_POLY_GRADIENT_QUAD (default on, =0 opts out): a sortPoly bit-13 record (per-vertex colour quad, DALPrimDraw primType 2) with four different corner colours is ONE batch record
// (SpriteDrawRec::corner, drawn by the batch writer as the two triangles of DALPrimDraw 0x19da24 with a colour per vertex, render/sprite_corner_quad.h) instead of a fill of
// 4 x 4 cells with the bilinear colour. Measured on the original's station-result panel (st2 capture, gradestg frames gs3_f039 .. gs3_f093, tools/lane/result_dsd2d.py):
// the two grade bars are 2 `flat` records of 6 vertices each (draws 127 and 128 of 162, between the flat boxes 117 .. 126 and the textured sprite 129); the cell fill made 888 port-only
// records of them. =0 restores the cells.
inline int& polyGradientForce() { static int v = -1; return v; }   // tests: 0 / 1 overrides the environment, -1 = DGF_POLY_GRADIENT_QUAD (default on)
inline bool polyGradientQuadOn() {
    if (polyGradientForce() >= 0) return polyGradientForce() != 0;
    static const bool on = [] { const char* v = std::getenv("DGF_POLY_GRADIENT_QUAD"); return !(v != nullptr && v[0] == '0'); }();
    return on;
}
struct PolyNode {
    uint64_t key = 0;
    std::array<char, 0x7c> rec{};   // the record as it was at its last flush
};
struct PolyGhostState {
    std::vector<PolyNode> nodes;    // the nodes alive after the last flush, in flush order
    int lastClock = 0;
    bool valid = false;
};
inline PolyGhostState& polyGhostState() { static PolyGhostState s; return s; }
// PrimKey of a record (sortPoly 0x1ae0d0): the win handle (screen, rec[0x10]), the scale words rec[0x4c] / rec[0x50], the primType (flags bits 12 / 13)
// and the eight vertex words rec[0x14,0x18,0x20,0x24,0x2c,0x30,0x38,0x3c] truncated to 16 bits.
inline uint64_t polyNodeKey(const char* rec) {
    namespace sd = dgf::gfx::spritedrain;
    uint64_t h = 1469598103934665603ull;
    auto mix = [&](uint32_t w) { h = (h ^ w) * 1099511628211ull; };
    mix(sd::recLoad(rec, 0x0c) & 0x3000u);
    mix(sd::recLoad(rec, 0x10));
    mix(sd::recLoad(rec, 0x4c));
    mix(sd::recLoad(rec, 0x50));
    static const uint32_t voff[8] = {0x14, 0x18, 0x20, 0x24, 0x2c, 0x30, 0x38, 0x3c};
    for (uint32_t o : voff) mix(sd::recLoad(rec, o) & 0xffffu);
    return h;
}

// sortPoly (0x1ae0d0, Ghidra and BN read) 4-colour path (flags bit 12): for every record with active (+4) != 0 and
// flags (+0xc) >= 0 the original builds a DALPrimCommand of the quad rec[0x14/0x18] (x0,y-1), rec[0x20/0x24] (x1,y-1),
// rec[0x2c/0x30] (x0,y+1), rec[0x38/0x3c] (x1,y+1), colour = the four bytes of rec[0x1c] times 0x3c008081 (2/255)
// clamped to 1.0 (0x1ae0fe), depth = rec[8] * 0x3b800000 (1/256) (0x1ae102). The box is submitted here as a scaled
// flat-white sprite on the HUD batch (the Exam_Crossline recipe in gl_renderer.h), so it shares the sprite depth sort.
inline void polyDrain(std::vector<dgf::gfx::spritebatch::SpriteDrawRec>& out, uint32_t whiteGl) {
    namespace sd = dgf::gfx::spritedrain;
    auto* s = nativeGameSession();
    if (!s || !s->polyBuff || !whiteGl) return;
    // DGF_POLY_DRAIN=0 (diagnostic, default on): this drain adds nothing (the 2D prim path, writePrimPackets, then draws the box pool alone).
    static const bool drainOff = [] { const char* v = std::getenv("DGF_POLY_DRAIN"); return v != nullptr && v[0] == '0'; }();
    if (drainOff) return;
    const char* p = static_cast<const char*>(s->polyBuff);
    const char* e = static_cast<const char*>(s->polyBuffEnd);
    const float k255 = 0.007843138f;   // 0x3c008081 (2/255), sortPoly 0x1ae0fe
    {   // DGF_POLY_LIST=1 (diagnostic, default off): every active record each time the active set changes (at most 40 times), for the owner-path audit
        static const bool listOn = std::getenv("DGF_POLY_LIST") != nullptr;
        static uint64_t lastSig = 0;
        static int printed = 0, drainCalls = 0;
        uint64_t sig = 1469598103934665603ull;
        if (listOn) {
            for (const char* q = p; q < e; q += 0x7c) {
                if (static_cast<int32_t>(sd::recLoad(q, 0x04)) == 0) continue;
                for (uint32_t off : {0x0cu, 0x08u, 0x14u, 0x18u, 0x20u, 0x24u, 0x2cu, 0x30u, 0x38u, 0x3cu, 0x1cu, 0x28u, 0x34u, 0x40u})
                    sig = (sig ^ sd::recLoad(q, off)) * 1099511628211ull;
                sig = (sig ^ static_cast<uint64_t>((q - p) / 0x7c)) * 1099511628211ull;
            }
        }
        ++drainCalls;
        if (listOn && sig != lastSig && printed < 40) {
            lastSig = sig;
            ++printed;
            std::fprintf(stderr, "[polylist] --- drain call %d ---\n", drainCalls - 1);
            for (const char* q = p; q < e; q += 0x7c) {
                if (static_cast<int32_t>(sd::recLoad(q, 0x04)) == 0) continue;
                std::fprintf(stderr,
                             "[polylist] slot=%d flags=%08x depth=%d win=%08x v0=(%d,%d) v1=(%d,%d) v2=(%d,%d) v3=(%d,%d) col=%08x,%08x,%08x,%08x\n",
                             static_cast<int>((q - p) / 0x7c), sd::recLoad(q, 0x0c), static_cast<int>(sd::recLoad(q, 0x08)), sd::recLoad(q, 0x10),
                             static_cast<int32_t>(sd::recLoad(q, 0x14)), static_cast<int32_t>(sd::recLoad(q, 0x18)),
                             static_cast<int32_t>(sd::recLoad(q, 0x20)), static_cast<int32_t>(sd::recLoad(q, 0x24)),
                             static_cast<int32_t>(sd::recLoad(q, 0x2c)), static_cast<int32_t>(sd::recLoad(q, 0x30)),
                             static_cast<int32_t>(sd::recLoad(q, 0x38)), static_cast<int32_t>(sd::recLoad(q, 0x3c)),
                             sd::recLoad(q, 0x1c), sd::recLoad(q, 0x28), sd::recLoad(q, 0x34), sd::recLoad(q, 0x40));
            }
            {   // the sprites the boxes sort against: the distinct depths of the pending sprite draws
                std::vector<float> dz;
                for (const auto& r : dgf::gfx::spritebatch::SpritePendingDraws()) dz.push_back(r.cmd.depth);
                std::sort(dz.begin(), dz.end());
                dz.erase(std::unique(dz.begin(), dz.end()), dz.end());
                std::fprintf(stderr, "[polylist] pending sprites %zu, distinct depths:", dgf::gfx::spritebatch::SpritePendingDraws().size());
                for (float z : dz) std::fprintf(stderr, " %.4f", static_cast<double>(z));
                std::fprintf(stderr, "\n");
            }
            std::fflush(stderr);
        }
    }
    {   // DGF_SPR_LIST=1 (diagnostic, default off): every pending sprite draw of the drain calls 50, 150, ... (14 lists at most), in the 600x420 canvas
        static const bool sprList = std::getenv("DGF_SPR_LIST") != nullptr;
        static int sprCalls = 0, sprPrinted = 0;
        if (sprList && (sprCalls++ % 100) == 50 && sprPrinted < 14) {
            ++sprPrinted;
            std::fprintf(stderr, "[sprlist] --- drain call %d: %zu sprites ---\n", sprCalls - 1, dgf::gfx::spritebatch::SpritePendingDraws().size());
            for (const auto& r : dgf::gfx::spritebatch::SpritePendingDraws())
                std::fprintf(stderr, "[sprlist] pos=(%.1f,%.1f) wh=(%u,%u) crop=(%.0f,%.0f) scale=(%.3f,%.3f) depth=%.4f col=(%.2f,%.2f,%.2f,%.2f) tex=%zu flag=%u\n",
                             static_cast<double>(r.cmd.posX), static_cast<double>(r.cmd.posY), static_cast<unsigned>(r.cmd.width), static_cast<unsigned>(r.cmd.height),
                             static_cast<double>(r.cmd.cropW), static_cast<double>(r.cmd.cropH), static_cast<double>(r.cmd.scaleX), static_cast<double>(r.cmd.scaleY),
                             static_cast<double>(r.cmd.depth), static_cast<double>(r.cmd.colorR), static_cast<double>(r.cmd.colorG), static_cast<double>(r.cmd.colorB),
                             static_cast<double>(r.cmd.colorA), static_cast<size_t>(r.cmd.texHandle), static_cast<unsigned>(r.cmd.flagMask));
            std::fflush(stderr);
        }
    }
    {   // DGF_POLY_DBG=1: the number of active box slots per drain (a stale pool shows as a count that only grows)
        static const bool dbgN = std::getenv("DGF_POLY_DBG") != nullptr;
        static int drains = 0, maxActive = 0;
        if (dbgN) {
            int act = 0;
            for (const char* q = p; q < e; q += 0x7c) if (static_cast<int32_t>(sd::recLoad(q, 0x04)) != 0) ++act;
            if (act > maxActive) maxActive = act;
            if ((drains++ % 300) == 0) std::fprintf(stderr, "[polydbg] drain=%d active=%d max=%d\n", drains - 1, act, maxActive);
        }
    }
    // One owner path per box record. sortPoly (0x1ae0d0) hands every accepted record to the 2D prim path (DALPrimAdd -> writePrimPackets, drawn UNDER the
    // whole sprite batch) and this drain would add the same record to the sprite batch too, so a translucent box was blended twice (the sun veil: the
    // frame came out 13..17 levels too bright) and the prim path's half-pixel quad geometry spoiled the exact batch boxes (the navi plates' 3 px connector
    // lines gain a row). The original draws each record once, in depth order with the sprites: a record that lies under every pending sprite
    // (depth <= the lowest sprite depth) is the prim path's (its true two-triangle geometry and corner colours; nothing can cover it); a record above
    // some sprite is the batch's (depth-sorted with them) and its prim command is withdrawn. A record without a prim command stays the batch's.
    // DGF_POLY_OWNER=0 restores the old both-paths behaviour (diagnostic).
    static const bool ownerOn = [] { const char* v = std::getenv("DGF_POLY_OWNER"); return !(v != nullptr && v[0] == '0'); }();
    auto& primList = dgf::gfx::primCommandList();
    float minSpriteDepth = 1e30f, maxSpriteDepth = -1e30f;
    std::vector<char> primGone(ownerOn ? primList.size() : 0, 0);
    if (ownerOn)
        for (const auto& r : dgf::gfx::spritebatch::SpritePendingDraws()) {
            if (r.cmd.depth < minSpriteDepth) minSpriteDepth = r.cmd.depth;
            if (r.cmd.depth > maxSpriteDepth) maxSpriteDepth = r.cmd.depth;
        }
    // DGF_POLY_OWNER_BEHIND (default on, =0 opts out): the original draws sprites and boxes in ONE list, the larger depth value first (the batch's painter order,
    // gl_renderer.h writeSpriteBatchPackets); a box whose depth value is below some sprite's is drawn AFTER that sprite, i.e. over it. The prim path is drawn under the whole batch, so a
    // box may only go there when no sprite lies behind it. Measured in the departure intro (tools/lane/orig_gldt_seq.sh run sqa, original draw order at tick 410: the HUD sprites,
    // depth 0x41 / 0x42, draws 150..234, then the letterbox bars, depth 0x28, draws 243..246, then the panel map 247): the closing panel's letterbox bars cover the HUD's top row there.
    static const bool ownerBehind = [] { const char* v = std::getenv("DGF_POLY_OWNER_BEHIND"); return !(v != nullptr && v[0] == '0'); }();
    long pendingPrim = -1;             // the prim command of the record in flight, withdrawn once the batch really took the record
    size_t outBefore = 0;
    auto settle = [&]() {
        if (pendingPrim >= 0 && out.size() > outBefore) primGone[static_cast<size_t>(pendingPrim)] = 1;
        pendingPrim = -1;
    };
    // The work list: the retained nodes the last flush left unused (the ghosts, in their flush order) ahead of the pool's records (see PolyGhostState).
    std::vector<PolyNode> keepOld;     // the previous flush's nodes: the ghost entries of the work list point into them until the loop ends
    std::vector<const char*> work;
    size_t nGhost = 0;
    {
        PolyGhostState& gst = polyGhostState();
        const bool ghostOn = polyGhostOn();
        const int clk = polyGhostClock ? polyGhostClock() : 0;
        if (!ghostOn || (gst.valid && clk - gst.lastClock > 2)) gst.nodes.clear();
        if (ghostOn) {
            std::vector<PolyNode> live;                      // the commands sortPoly made of this tick's records
            for (const char* q = p; q < e; q += 0x7c) {
                if (static_cast<int32_t>(sd::recLoad(q, 0x04)) == 0) continue;
                if (static_cast<const void*>(q) == sd::polyDrainSkip()) continue;
                const uint32_t qfl = sd::recLoad(q, 0x0c);
                if (static_cast<int32_t>(qfl) < 0 || (qfl & 0x3000u) == 0) continue;
                PolyNode n;
                n.key = polyNodeKey(q);
                std::memcpy(n.rec.data(), q, n.rec.size());
                live.push_back(n);
            }
            std::unordered_map<uint64_t, int> liveCnt, seen;
            for (const auto& n : live) ++liveCnt[n.key];
            keepOld = std::move(gst.nodes);
            for (const auto& n : keepOld)                    // a key's first use-count nodes are reused, the later ones are the unused nodes
                if (seen[n.key]++ >= liveCnt[n.key]) work.push_back(n.rec.data());
            nGhost = work.size();
            gst.nodes = std::move(live);
        }
        gst.lastClock = clk;
        gst.valid = true;
    }
    for (const char* q = p; q < e; q += 0x7c) work.push_back(q);
    for (size_t ri = 0; ri < work.size(); ++ri) {   // record stride 0x7c: initPoly 0x1ae088 (n * 0x7c), sortPoly 0x1ae0d0 (puVar6 + 0x1f words)
        p = work[ri];
        const bool isGhost = ri < nGhost;
        settle();
        if (static_cast<int32_t>(sd::recLoad(p, 0x04)) == 0) continue;
        if (static_cast<const void*>(p) == sd::polyDrainSkip()) continue;   // drawn by the prim path (the sun flare's veil)
        const uint32_t fl = sd::recLoad(p, 0x0c);
        if (static_cast<int32_t>(fl) < 0) continue;
        if (ownerOn && !isGhost) {   // a ghost has no prim command (its node's command was last tick's)
            // The record's prim command: sortPoly's DALPrimAdd of this record carries drawPriority = (float)(int32)rec[8] / 256 and the low 16 bits of the
            // eight vertex words (rec[0x14,0x18,0x20,0x24,0x2c,0x30,0x38,0x3c] -> point[0..7]).
            static const uint32_t voff[8] = {0x14, 0x18, 0x20, 0x24, 0x2c, 0x30, 0x38, 0x3c};
            const float prio = static_cast<float>(static_cast<int32_t>(sd::recLoad(p, 0x08))) * 0.00390625f;
            long found = -1;
            for (size_t i = 0; i < primList.size() && found < 0; ++i) {
                if (primGone[i] || primList[i].drawPriority != prio) continue;
                bool same = true;
                for (int k = 0; k < 8 && same; ++k)
                    same = primList[i].point[k] == static_cast<int16_t>(sd::recLoad(p, voff[k]) & 0xffffu);
                if (same) found = static_cast<long>(i);
            }
            {   // DGF_POLY_LIST=1: the owner decision of the first 120 records (prim = under every sprite, batch = above one, batch-only = no prim command)
                static const bool ownerDbg = std::getenv("DGF_POLY_LIST") != nullptr;
                static int ownerPrints = 0;
                if (ownerDbg && ownerPrints < 120) {
                    ++ownerPrints;
                    std::fprintf(stderr, "[polyowner] slot=%d flags=%08x depth=%.4f minSprite=%.4f -> %s\n", static_cast<int>((p - static_cast<const char*>(s->polyBuff)) / 0x7c), fl,
                                 static_cast<double>(prio), static_cast<double>(minSpriteDepth), found < 0 ? "batch-only" : (prio <= minSpriteDepth ? "prim" : "batch"));
                }
            }
            if (found >= 0) {
                if (prio <= minSpriteDepth && !(ownerBehind && prio < maxSpriteDepth)) continue;   // under every sprite (and none behind it): the prim path draws it
                pendingPrim = found;                    // above some sprite: the batch draws it, the prim command goes
                outBefore = out.size();
            }
        }
        if ((fl & 0x2000u) && !(fl & 0x1000u)) {
            // sortPoly 0x1ae0d0 bit 13 (`uVar8 << 0x12 < 0`): the per-vertex colour quad. Vertices rec[0x14/0x18] v0, rec[0x20/0x24] v1,
            // rec[0x2c/0x30] v2, rec[0x38/0x3c] v3 (the strip v0 v1 v2, v1 v2 v3) with the four colours rec[0x1c], rec[0x28], rec[0x34],
            // rec[0x40] (bytes * 2/255, clamped to 1.0). An axis-aligned quad with four different colours is one corner record of the batch
            // (polyGradientQuadOn, below); with DGF_POLY_GRADIENT_QUAD=0 the sprite's single colour needs the quad filled with small cells
            // carrying the bilinear colour at the cell centre (the GS interpolates per pixel). Other shapes are skipped.
            int gx[4], gy[4];
            static const uint32_t goff[4] = {0x14, 0x20, 0x2c, 0x38};
            for (int k = 0; k < 4; ++k) {
                gx[k] = static_cast<int32_t>(sd::recLoad(p, goff[k]));
                gy[k] = static_cast<int32_t>(sd::recLoad(p, goff[k] + 4));
            }
            if (!(gy[0] == gy[1] && gy[2] == gy[3] && gx[0] == gx[2] && gx[1] == gx[3]) || gx[1] <= gx[0] || gy[2] <= gy[0]) continue;
            static const uint32_t coff[4] = {0x1c, 0x28, 0x34, 0x40};
            float cc[4][4];
            for (int k = 0; k < 4; ++k) {
                const uint32_t w = sd::recLoad(p, coff[k]);
                for (int b = 0; b < 4; ++b) {
                    const float v = static_cast<float>((w >> (8 * b)) & 0xff) * k255;
                    cc[k][b] = v > 1.0f ? 1.0f : v;
                }
            }
            const float depth = static_cast<float>(static_cast<int32_t>(sd::recLoad(p, 0x08))) * 0.00390625f;
            const int W = gx[1] - gx[0], H = gy[2] - gy[0];
            if (sd::recLoad(p, 0x1c) == sd::recLoad(p, 0x28) && sd::recLoad(p, 0x1c) == sd::recLoad(p, 0x34) &&
                sd::recLoad(p, 0x1c) == sd::recLoad(p, 0x40)) {
                // Four equal corner colours (the display fade's __hide record, 0x5892dc): the bilinear fill is one flat colour,
                // so a single box gives the same pixels as the cell fill below (which would emit ~20000 cells for it).
                if (cc[0][3] <= 0.0f) continue;
                dgf::gfx::spritebatch::SpriteDrawRec box{};
                auto& q = box.cmd;
                q.texHandle = whiteGl;
                q.width = 1; q.height = 1;
                q.depth = depth;
                q.colorR = cc[0][0]; q.colorG = cc[0][1]; q.colorB = cc[0][2]; q.colorA = cc[0][3];
                q.posX = static_cast<float>(gx[0]); q.posY = static_cast<float>(gy[0]);
                q.scaleX = static_cast<float>(W); q.scaleY = static_cast<float>(H);
                out.push_back(box);
                continue;
            }
            if (polyGradientQuadOn()) {
                // Four different corner colours: ONE batch record with a colour per vertex, as the original draws it. sortPoly 0x1ae0d0 (Ghidra and BN) hands the record to
                // DALPrimAdd 0x19b814 as a primType 2 command (`local_9c = 2`, the colours rec[0x1c] / [0x28] / [0x34] / [0x40] * 2/255 clamped to 1.0 = cc above), and DALPrimDraw
                // 0x19da24 (Ghidra and BN) draws it as the two triangles T1 = (V0, V1, V3) with {c0, c1, c3}, T2 = (V0, V2, V3) with {c0, c2, c3}, V0 .. V3 = rec[0x14/0x18],
                // rec[0x20/0x24], rec[0x2c/0x30], rec[0x38/0x3c] = top-left, top-right, bottom-left, bottom-right here. The batch writer (gl_renderer.h writeSpriteBatchPackets
                // -> render/sprite_corner_quad.h) places the box exactly like the flat box record above and draws those two triangles in the same painter order slot.
                // No alpha test: sortPoly only tests rec[4] != 0 and flags >= 0, DALPrimDraw has none, so the original issues the draw of a quad whose alphas are 0 as well (the recorded
                // fade quad of the panel frames, draw 116, has alpha 0). An invisible record costs nothing and keeps the owner path whole: a record the batch took withdraws its prim
                // command (settle), which writePrimPackets would draw with the alpha-0 corners clamped to 1.0 (opaque).
                dgf::gfx::spritebatch::SpriteDrawRec quad{};
                auto& q = quad.cmd;
                q.texHandle = whiteGl;
                q.width = 1; q.height = 1;
                q.depth = depth;
                q.colorR = cc[0][0]; q.colorG = cc[0][1]; q.colorB = cc[0][2]; q.colorA = cc[0][3];   // informative only (the corner colours below are drawn)
                q.posX = static_cast<float>(gx[0]); q.posY = static_cast<float>(gy[0]);
                q.scaleX = static_cast<float>(W); q.scaleY = static_cast<float>(H);
                quad.corner = true;
                std::memcpy(quad.cornerColor, cc, sizeof(cc));
                out.push_back(quad);
                continue;
            }
            const int cw = 4, ch = 4;
            for (int y = 0; y < H; y += ch) {
                const int hh = (y + ch > H) ? H - y : ch;
                const float ty = (static_cast<float>(y) + 0.5f * static_cast<float>(hh)) / static_cast<float>(H);
                for (int x = 0; x < W; x += cw) {
                    const int ww = (x + cw > W) ? W - x : cw;
                    const float tx = (static_cast<float>(x) + 0.5f * static_cast<float>(ww)) / static_cast<float>(W);
                    float o[4];
                    for (int b = 0; b < 4; ++b) {
                        const float top = cc[0][b] + (cc[1][b] - cc[0][b]) * tx;
                        const float bot = cc[2][b] + (cc[3][b] - cc[2][b]) * tx;
                        o[b] = top + (bot - top) * ty;
                    }
                    if (o[3] <= 0.0f) continue;
                    dgf::gfx::spritebatch::SpriteDrawRec cell{};
                    auto& q = cell.cmd;
                    q.texHandle = whiteGl;
                    q.width = 1; q.height = 1;
                    q.depth = depth;
                    q.colorR = o[0]; q.colorG = o[1]; q.colorB = o[2]; q.colorA = o[3];
                    q.posX = static_cast<float>(gx[0] + x); q.posY = static_cast<float>(gy[0] + y);
                    q.scaleX = static_cast<float>(ww); q.scaleY = static_cast<float>(hh);
                    out.push_back(cell);
                }
            }
            continue;
        }
        if (!(fl & 0x1000u)) continue;     // sortPoly 0x1ae0d0 `uVar8 << 0x13 < 0` = bit 12 -> 4-colour path (bit 13 handled above)
        // sortPoly 0x1ae0d0 (Ghidra and BN read): four vertices (x,y) at rec[0x14/0x18], rec[0x20/0x24], rec[0x2c/0x30],
        // rec[0x38/0x3c] (local_ac..local_9e, one DALPrimAdd quad drawn as the strip v0 v1 v2, v1 v2 v3), one flat colour
        // rec[0x1c]. The connector lines are axis-aligned boxes; the speedometer pie (hud_speedmeter.h, poly[0] = 0x1000) is a
        // triangle (v3 == v1) and needs the general fill below.
        int vx[4], vy[4];
        for (int k = 0; k < 4; ++k) {
            static const uint32_t offx[4] = {0x14, 0x20, 0x2c, 0x38};
            vx[k] = static_cast<int32_t>(sd::recLoad(p, offx[k]));
            vy[k] = static_cast<int32_t>(sd::recLoad(p, offx[k] + 4));
        }
        const uint32_t col = sd::recLoad(p, 0x1c);
        dgf::gfx::spritebatch::SpriteDrawRec rec{};
        auto& c = rec.cmd;
        c.texHandle = whiteGl;
        c.width = 1; c.height = 1;
        c.depth = static_cast<float>(static_cast<int32_t>(sd::recLoad(p, 0x08))) * 0.00390625f;   // 1/256: s19 = 0x3b800000 at 0x1ae102 (sortPoly depth = rec[2] * s19)
        const float cr = static_cast<float>(col & 0xff) * k255, cg = static_cast<float>((col >> 8) & 0xff) * k255;
        const float cb = static_cast<float>((col >> 16) & 0xff) * k255, ca = static_cast<float>(col >> 24) * k255;
        c.colorR = cr > 1.0f ? 1.0f : cr; c.colorG = cg > 1.0f ? 1.0f : cg;
        c.colorB = cb > 1.0f ? 1.0f : cb; c.colorA = ca > 1.0f ? 1.0f : ca;
        {   // DGF_POLY_DBG=1: one line per distinct large box (swap = drain call count)
            static const bool dbg = std::getenv("DGF_POLY_DBG") != nullptr;
            static int swapN = 0, lastSeen = -1;
            if (dbg) {
                if (p == static_cast<const char*>(s->polyBuff)) ++swapN;
                const int w = std::abs(vx[1] - vx[0]), h = std::abs(vy[2] - vy[0]);
                if (w * h >= 1500) {
                    static uint64_t lastSig = 0;
                    const uint64_t sig = (static_cast<uint64_t>(vx[0] & 0xffff) << 48) ^ (static_cast<uint64_t>(vy[0] & 0xffff) << 32) ^ (static_cast<uint64_t>(vx[1] & 0xffff) << 16) ^ static_cast<uint64_t>(vy[2] & 0xffff) ^ col;
                    if (sig != lastSig || swapN != lastSeen) {
                        lastSig = sig; lastSeen = swapN;
                        std::fprintf(stderr, "[polydbg] swap=%d slot=%d flags=%08x depth=%d win=%08x col=%08x v0=(%d,%d) v1=(%d,%d) v2=(%d,%d) v3=(%d,%d)\n", swapN,
                                     static_cast<int>((p - static_cast<const char*>(s->polyBuff)) / 0x7c), fl,
                                     static_cast<int>(sd::recLoad(p, 0x08)), sd::recLoad(p, 0x10), col, vx[0], vy[0], vx[1], vy[1], vx[2], vy[2], vx[3], vy[3]);
                    }
                }
            }
        }
        const bool axisBox = vy[0] == vy[1] && vy[2] == vy[3] && vx[0] == vx[2] && vx[1] == vx[3];
        if (axisBox) {
            c.posX = static_cast<float>(vx[0]); c.posY = static_cast<float>(vy[0]);
            c.scaleX = static_cast<float>(vx[1] - vx[0]); c.scaleY = static_cast<float>(vy[2] - vy[0]);
            out.push_back(rec);
            continue;
        }
        // General quad: fill the triangles (v0,v1,v2) and (v1,v2,v3) as 1-pixel rows, GL pixel-centre sampling (a pixel is
        // covered when its centre is inside); the two triangles' row spans are merged so the translucent colour is not
        // blended twice on the shared edge.
        static const int tri[2][3] = {{0, 1, 2}, {1, 2, 3}};
        int ymin = vy[0], ymax = vy[0];
        for (int k = 1; k < 4; ++k) { if (vy[k] < ymin) ymin = vy[k]; if (vy[k] > ymax) ymax = vy[k]; }
        for (int y = ymin; y < ymax; ++y) {
            const float yc = static_cast<float>(y) + 0.5f;
            int sl[2], sr[2]; int ns = 0;
            for (int t = 0; t < 2; ++t) {
                float lo = 1e30f, hi = -1e30f;
                for (int e = 0; e < 3; ++e) {
                    const int a = tri[t][e], b = tri[t][(e + 1) % 3];
                    const float ay = static_cast<float>(vy[a]), by = static_cast<float>(vy[b]);
                    if ((ay <= yc) == (by <= yc)) continue;    // edge does not cross the row centre
                    const float xi = static_cast<float>(vx[a]) + (yc - ay) * static_cast<float>(vx[b] - vx[a]) / (by - ay);
                    if (xi < lo) lo = xi;
                    if (xi > hi) hi = xi;
                }
                if (hi < lo) continue;
                const int l = static_cast<int>(std::ceil(lo - 0.5f)), r = static_cast<int>(std::ceil(hi - 0.5f));
                if (r > l) { sl[ns] = l; sr[ns] = r; ++ns; }
            }
            if (ns == 2) {
                if (sl[0] > sl[1]) { std::swap(sl[0], sl[1]); std::swap(sr[0], sr[1]); }
                if (sl[1] <= sr[0]) { if (sr[1] > sr[0]) sr[0] = sr[1]; ns = 1; }
            }
            for (int k = 0; k < ns; ++k) {
                c.posX = static_cast<float>(sl[k]); c.posY = static_cast<float>(y);
                c.scaleX = static_cast<float>(sr[k] - sl[k]); c.scaleY = 1.0f;
                out.push_back(rec);
            }
        }
    }
    settle();
    if (ownerOn) {   // withdraw the prim commands of the records the batch took (back to front: the indices stay valid)
        for (size_t i = primGone.size(); i-- > 0;)
            if (primGone[i]) primList.erase(primList.begin() + static_cast<std::ptrdiff_t>(i));
    }
}

// 0x1abe6c __cancelentry1: the per-frame cancel of the entry1 ledger
// (transient sprites/boxes created by entrySprite1 / entryFastSprite1 /
// entryFastBox1). Type 1 = sprite (cancelSprite), type 2 = poly (cancelPoly).
// The original runs it as a low-priority task each frame; the host calls it
// right after the sprite drain.
inline void cancelEntry1() {
    auto* s = nativeGameSession();
    if (!s || !s->entry1) return;
    auto* led = static_cast<uint32_t*>(s->entry1);
    const int n = s->entry1cnt;
    for (int i = 0; i < n && i < s->entry1max; ++i) {
        const uint32_t h = led[i * 2];
        const uint32_t kind = led[i * 2 + 1];
        if (h == 0) continue;
        void* rec = spResolveHandle(h);
        if (!rec && sizeof(void*) == 4) rec = reinterpret_cast<void*>(static_cast<uintptr_t>(h));
        // 64-bit host: entryFastBox1 (0x1ac01c) stores the 32-bit word of the box slot's address, and the box slots
        // (initPoly pool, stride 0x7c) are not in the sprite sidecar. cancelPoly (0x1ae634) receives &ledger[i] and
        // clears *(slot+4); rebuild the slot address from the pool base and the low 32 bits (BN/Ghidra __cancelentry1
        // 0x1abe6c: type 2 -> cancelPoly). A word outside the pool resolves to nothing.
        if (!rec && kind == 2 && s->polyBuff && s->polyBuffEnd) {
            const uintptr_t base = reinterpret_cast<uintptr_t>(s->polyBuff);
            const uintptr_t size = reinterpret_cast<uintptr_t>(s->polyBuffEnd) - base;
            const uint32_t off = h - static_cast<uint32_t>(base);
            if (off < size && (off % 0x7c) == 0) rec = static_cast<char*>(s->polyBuff) + off;
        }
        // 64-bit host, sprite records: entrySprite1Ledger / entryFastSprite1 store the 32-bit word of the record's
        // address (the spBuff pool, stride 0x78), and the records are not in the handle sidecar (only the win/tex
        // words are registered), so on a heap above 4 GB (Windows) the lookup above misses, the record is never
        // cancelled, and the pool fills until entrySprite's ring search spins forever (the navi's per-frame ATC
        // plates). Rebuild the record address from the pool base and the low 32 bits, as for the box slots.
        if (!rec && kind == 1 && s->spBuff && s->spBuffEnd) {
            const uintptr_t base = reinterpret_cast<uintptr_t>(s->spBuff);
            const uintptr_t size = reinterpret_cast<uintptr_t>(s->spBuffEnd) - base;
            const uint32_t off = h - static_cast<uint32_t>(base);
            if (off < size && (off % 0x78) == 0) rec = static_cast<char*>(s->spBuff) + off;
        }
        if (rec) {
            // cancelSprite 0x1b15cc / cancelPoly 0x1ae634: both clear record+4.
            // (the port's cancelPoly writes record+0, which is not the poly
            // pool's active word, so the clear is done here directly)
            if (kind == 1 || kind == 2) WU(rec, 0x04, 0);
        }
        led[i * 2] = 0;
        led[i * 2 + 1] = 0;
    }
    s->entry1cnt = 0;
}

}  // namespace hudsp
}  // namespace dgf
