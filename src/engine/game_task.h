// src/engine/game_task.h - the byte-exact port of GameTask (procman=2), the main
// game loop. It is the ORIGINAL's per-frame driver: the prologue (CdSyncRead,
// SetDiaDecisionGameData, the join-game map setup, the MapInit..startDemo(2)
// pass) + the per-frame do-while (the 12-mode state machine: init/start/run/
// replay/end/free/gameOver/pause/fadeOut/fadeOutWait/ConductDoor/joinMap, the
// station-stop transition, the physics->render pipeline ttTrainGo->moveMap->
// RendMap->...->procSprShade->OldViewType=ViewType->ttDelayTask). 60Hz
// fixed-timestep; stack 24576 bytes (6x other processes).
//
// Source of truth: Ghidra program `dgf` + BinaryNinja `dgf.bndb` (dual
// decompilation, both recorded below - they agree exactly).
//
// -- GameTask @ 0x1e718c (Ghidra) / _Z8GameTaskv (BN @ 0x1e718d) ------------
// The two decompilers agree on every call, argument, global, and branch:
//   Ghidra `piVar1 = getGameStatus(); *piVar1==4`  ==  BN `game_status != 4`
//   Ghidra `piVar2[2..4]` (join branch)            ==  BN `data_6ec144/8/c`
//   Ghidra `piVar1[0xcf/0xd0/0xd1/0xd2]`           ==  BN `data_6d3634/38/3c/40`
//   Ghidra `*st+0x28` (run-stop)                   ==  BN `data_6ec164`
//   Ghidra `getGameStatus()+8 < 1`                 ==  BN `data_6d3300 s<= 0`
// See the full pseudo-C in local/research/core_port_report.md.
//
// -- Process globals (32-bit ARM, verified) ---------------------------------
// 0x6d74cc GameCondition        - uint32 (bitfield; <<0x16 bit22, <<0x1e bit30,
//                                  &1 bit0)
// GameConditionBk               - uint32 (the backup, copied in each tick)
// chgConditionMapFunc()::gmOverFlg - int (the game-over flag)
// _RunMove    - float ; _RunRoutePos - ROUTE_POS* ; _MainRailTagID - int
// denkeyF / denkeyP - pointers (+0x2c field read) ; ViewType / OldViewType - int
// 0x6d32f8 gameStatus base (getGameStatus(): [0]=mode, +8, [0xcf],[0xd0],
//   [0xd1],[0xd2]) ; 0x6ec13c stationStatus base (getStationStatus(): +8,
//   [2],[3],[4], +0x28)
//
// -- Porting conventions (matching train_main.h / menu_task.h) ---------------
// * The prologue + the per-frame do-while are preserved byte-exact: the exact
//   call sequence, the exact arguments, the exact global reads/writes, and the
//   EXACT control flow (the 12 goto labels + the branch conditions).
// * Every leaf call is a SEAM (a bindable fn-ptr): the host binds it to the
//   existing ported function (the same one the clean-room frame() uses). An
//   unbound seam is skipped (the original always calls; the bindings are the
//   port's wiring). This keeps the engine self-contained (no native_ports.h
//   include -> no circular dependency) and testable (the tests bind the seams
//   to spies).
// * The infinite do-while follows the menu_task.h convention: a per-frame step
//   (gameTaskStep, one iteration of the do-while) + the full impl
//   (impl_gameTask) driving it forever. The host runs the step once per frame;
//   the tests drive the step N times.
// * The "active frame" block (the ttTrainGo..procSprShade physics/render
//   pipeline + OldViewType=ViewType) is grouped as a single optional seam
//   (s_activeFrameStep): when bound, the host delegates the whole block to the
//   existing frame() (the "tick alongside frame()" integration). When unbound,
//   the individual seams (s_ttTrainGo, s_moveMap, ...) run (the byte-exact
//   per-frame pipeline for the tests).
#pragma once

#include <cstdint>

#include "task_scheduler.h"  // engine::ttStartTask (the AALib engine)
#include "mother_task.h"     // engine::s_ttDelayTask (the shared yield seam)

namespace dgf {
namespace engine {

// -- The GameTask global data (bindable slot pointers) ----------------------
inline uint32_t *s_gameCondition = nullptr;    // 0x6d74cc GameCondition
inline uint32_t *s_gameConditionBk = nullptr;  // the GameCondition backup
inline int *s_gmOverFlg = nullptr;             // chgConditionMapFunc()::gmOverFlg
inline float *s_runMove = nullptr;             // _RunMove
inline void *s_runRoutePos = nullptr;          // _RunRoutePos (ROUTE_POS*)
inline int *s_mainRailTagID = nullptr;         // _MainRailTagID
inline int *s_denkeyF = nullptr;               // denkeyF
inline int *s_denkeyP = nullptr;               // denkeyP
inline int *s_viewType = nullptr;              // ViewType
inline int *s_oldViewType = nullptr;           // OldViewType

// -- The GameTask function seams (the original's external calls) ------------
// The prologue:
inline void (*s_cdSyncRead)() = nullptr;
inline void (*s_setDiaDecisionGameData)() = nullptr;
inline int * (*s_getGameStatus)() = nullptr;
inline int * (*s_getStationStatus)() = nullptr;
inline uint32_t (*s_setJoinGame)(int) = nullptr;
inline void (*s_setJoinGameData)(int) = nullptr;
inline void (*s_setStationStatus)(int, int, int, int, int) = nullptr;
inline void (*s_setMapCamera)(int) = nullptr;
inline void (*s_getStnameToAllSt)(int, int, int *, int *) = nullptr;
inline void (*s_mapInit)() = nullptr;
inline void (*s_initMapMainBefore)() = nullptr;
inline void (*s_mapRead)() = nullptr;
inline void (*s_chgMapTrain)() = nullptr;
inline void (*s_mapSet)() = nullptr;
inline void (*s_initMapMainAfter)() = nullptr;
inline void (*s_startDemo)(int) = nullptr;
// The per-frame:
inline int (*s_getGameMode)() = nullptr;
inline int (*s_setMainMapMode)(int) = nullptr;
inline int (*s_checkReplayBuff)() = nullptr;
inline void (*s_pcmChangeVolume)(int, int, int) = nullptr;
inline int * (*s_getOptionData)() = nullptr;
inline void (*s_saveStationStopTime)() = nullptr;
inline void (*s_endRunLecture)(int) = nullptr;
inline void (*s_setEndMapMode)(int) = nullptr;
inline void (*s_setNochBrake)() = nullptr;
inline void (*s_checkPause)() = nullptr;
inline int (*s_checkLectureMode)() = nullptr;
inline int (*s_getAtsCheckTimming)() = nullptr;
inline int (*s_getPlayKey)() = nullptr;
inline int (*s_checkOnGameSp)() = nullptr;
inline void (*s_offGameSp)() = nullptr;
inline void (*s_onGameSp)() = nullptr;
inline void (*s_replayProc)() = nullptr;
inline int (*s_mainMap)() = nullptr;
inline void (*s_ttTrainGo)() = nullptr;
inline void (*s_moveMap)() = nullptr;
inline void (*s_procSReplay)(void *) = nullptr;
inline void (*s_mainGameMapCheck)(int) = nullptr;
inline void (*s_gameViewProc)() = nullptr;
inline void (*s_commonMapFunc)() = nullptr;
inline void (*s_rendMap)() = nullptr;
inline void (*s_setMapTrain)() = nullptr;
inline void (*s_procRilTrain)() = nullptr;
inline void (*s_dispFallRain)() = nullptr;
inline void (*s_drawEffectAll)() = nullptr;
inline void (*s_lectDispCheck)() = nullptr;
inline void (*s_procLecture)() = nullptr;
inline void (*s_procGameSp)() = nullptr;
inline void (*s_procDispConductor)() = nullptr;
inline void (*s_procGradeStg)() = nullptr;
inline void (*s_dispStationInt)() = nullptr;
inline void (*s_procWordMenu)() = nullptr;
inline void (*s_procSprMove)() = nullptr;
inline void (*s_procSprAttach)() = nullptr;
inline void (*s_procSprShade)() = nullptr;
inline int (*s_checkCarLight)() = nullptr;
inline int (*s_checkStartStation)() = nullptr;
inline int (*s_getMenuKey)(int) = nullptr;
inline int (*s_getIsDencon)() = nullptr;

// The optional "active frame" grouping seam (the ttTrainGo..procSprShade
// pipeline + OldViewType=ViewType). When bound, the whole block is delegated to
// the existing frame() (the "tick alongside frame()" integration). When
// unbound, the individual seams above run (the byte-exact pipeline).
inline void (*s_activeFrameStep)() = nullptr;

struct GameSeams {
    uint32_t *gameCondition;
    uint32_t *gameConditionBk;
    int *gmOverFlg;
    float *runMove;
    void *runRoutePos;
    int *mainRailTagID;
    int *denkeyF;
    int *denkeyP;
    int *viewType;
    int *oldViewType;
    void (*cdSyncRead)();
    void (*setDiaDecisionGameData)();
    int *(*getGameStatus)();
    int *(*getStationStatus)();
    uint32_t (*setJoinGame)(int);
    void (*setJoinGameData)(int);
    void (*setStationStatus)(int, int, int, int, int);
    void (*setMapCamera)(int);
    void (*getStnameToAllSt)(int, int, int *, int *);
    void (*mapInit)();
    void (*initMapMainBefore)();
    void (*mapRead)();
    void (*chgMapTrain)();
    void (*mapSet)();
    void (*initMapMainAfter)();
    void (*startDemo)(int);
    int (*getGameMode)();
    int (*setMainMapMode)(int);
    int (*checkReplayBuff)();
    void (*pcmChangeVolume)(int, int, int);
    int *(*getOptionData)();
    void (*saveStationStopTime)();
    void (*endRunLecture)(int);
    void (*setEndMapMode)(int);
    void (*setNochBrake)();
    void (*checkPause)();
    int (*checkLectureMode)();
    int (*getAtsCheckTimming)();
    int (*getPlayKey)();
    int (*checkOnGameSp)();
    void (*offGameSp)();
    void (*onGameSp)();
    void (*replayProc)();
    int (*mainMap)();
    void (*ttTrainGo)();
    void (*moveMap)();
    void (*procSReplay)(void *);
    void (*mainGameMapCheck)(int);
    void (*gameViewProc)();
    void (*commonMapFunc)();
    void (*rendMap)();
    void (*setMapTrain)();
    void (*procRilTrain)();
    void (*dispFallRain)();
    void (*drawEffectAll)();
    void (*lectDispCheck)();
    void (*procLecture)();
    void (*procGameSp)();
    void (*procDispConductor)();
    void (*procGradeStg)();
    void (*dispStationInt)();
    void (*procWordMenu)();
    void (*procSprMove)();
    void (*procSprAttach)();
    void (*procSprShade)();
    int (*checkCarLight)();
    int (*checkStartStation)();
    int (*getMenuKey)(int);
    int (*getIsDencon)();
    void (*activeFrameStep)();
};

inline void bindGameSeams(const GameSeams &t) {
    s_gameCondition = t.gameCondition;
    s_gameConditionBk = t.gameConditionBk;
    s_gmOverFlg = t.gmOverFlg;
    s_runMove = t.runMove;
    s_runRoutePos = t.runRoutePos;
    s_mainRailTagID = t.mainRailTagID;
    s_denkeyF = t.denkeyF;
    s_denkeyP = t.denkeyP;
    s_viewType = t.viewType;
    s_oldViewType = t.oldViewType;
    s_cdSyncRead = t.cdSyncRead;
    s_setDiaDecisionGameData = t.setDiaDecisionGameData;
    s_getGameStatus = t.getGameStatus;
    s_getStationStatus = t.getStationStatus;
    s_setJoinGame = t.setJoinGame;
    s_setJoinGameData = t.setJoinGameData;
    s_setStationStatus = t.setStationStatus;
    s_setMapCamera = t.setMapCamera;
    s_getStnameToAllSt = t.getStnameToAllSt;
    s_mapInit = t.mapInit;
    s_initMapMainBefore = t.initMapMainBefore;
    s_mapRead = t.mapRead;
    s_chgMapTrain = t.chgMapTrain;
    s_mapSet = t.mapSet;
    s_initMapMainAfter = t.initMapMainAfter;
    s_startDemo = t.startDemo;
    s_getGameMode = t.getGameMode;
    s_setMainMapMode = t.setMainMapMode;
    s_checkReplayBuff = t.checkReplayBuff;
    s_pcmChangeVolume = t.pcmChangeVolume;
    s_getOptionData = t.getOptionData;
    s_saveStationStopTime = t.saveStationStopTime;
    s_endRunLecture = t.endRunLecture;
    s_setEndMapMode = t.setEndMapMode;
    s_setNochBrake = t.setNochBrake;
    s_checkPause = t.checkPause;
    s_checkLectureMode = t.checkLectureMode;
    s_getAtsCheckTimming = t.getAtsCheckTimming;
    s_getPlayKey = t.getPlayKey;
    s_checkOnGameSp = t.checkOnGameSp;
    s_offGameSp = t.offGameSp;
    s_onGameSp = t.onGameSp;
    s_replayProc = t.replayProc;
    s_mainMap = t.mainMap;
    s_ttTrainGo = t.ttTrainGo;
    s_moveMap = t.moveMap;
    s_procSReplay = t.procSReplay;
    s_mainGameMapCheck = t.mainGameMapCheck;
    s_gameViewProc = t.gameViewProc;
    s_commonMapFunc = t.commonMapFunc;
    s_rendMap = t.rendMap;
    s_setMapTrain = t.setMapTrain;
    s_procRilTrain = t.procRilTrain;
    s_dispFallRain = t.dispFallRain;
    s_drawEffectAll = t.drawEffectAll;
    s_lectDispCheck = t.lectDispCheck;
    s_procLecture = t.procLecture;
    s_procGameSp = t.procGameSp;
    s_procDispConductor = t.procDispConductor;
    s_procGradeStg = t.procGradeStg;
    s_dispStationInt = t.dispStationInt;
    s_procWordMenu = t.procWordMenu;
    s_procSprMove = t.procSprMove;
    s_procSprAttach = t.procSprAttach;
    s_procSprShade = t.procSprShade;
    s_checkCarLight = t.checkCarLight;
    s_checkStartStation = t.checkStartStation;
    s_getMenuKey = t.getMenuKey;
    s_getIsDencon = t.getIsDencon;
    s_activeFrameStep = t.activeFrameStep;
}

// The "active frame" block: the ttTrainGo..procSprShade physics/render pipeline
// + OldViewType=ViewType. When s_activeFrameStep is bound, the whole block is
// delegated to it (the existing frame()); otherwise the individual seams run.
inline void activeFrameBlock() {
    if (s_activeFrameStep) {
        s_activeFrameStep();
        return;
    }
    if (s_ttTrainGo) s_ttTrainGo();
    if (s_moveMap) s_moveMap();
    if (s_procSReplay) s_procSReplay(s_runRoutePos);
    if (s_mainGameMapCheck) s_mainGameMapCheck(s_mainRailTagID ? *s_mainRailTagID : 0);
    if (s_gameViewProc) s_gameViewProc();
    if (s_commonMapFunc) s_commonMapFunc();
    if (s_rendMap) s_rendMap();
    if (s_setMapTrain) s_setMapTrain();
    if (s_procRilTrain) s_procRilTrain();
    if (s_dispFallRain) s_dispFallRain();
    if (s_drawEffectAll) s_drawEffectAll();
    if (s_lectDispCheck) s_lectDispCheck();
    if (s_procLecture) s_procLecture();
    if (s_procGameSp) s_procGameSp();
    if (s_procDispConductor) s_procDispConductor();
    if (s_procGradeStg) s_procGradeStg();
    if (s_dispStationInt) s_dispStationInt();
    if (s_procWordMenu) s_procWordMenu();
    if (s_procSprMove) s_procSprMove();
    if (s_procSprAttach) s_procSprAttach();
    if (s_procSprShade) s_procSprShade();
    if (s_oldViewType && s_viewType) *s_oldViewType = *s_viewType;
}

// gameTaskInit (the prologue, runs once before the do-while).
inline void gameTaskInit() {
    int local_38[2];
    int local_30[3];
    uint32_t uVar3;
    int iVar4, iVar6;
    if (s_cdSyncRead) s_cdSyncRead();
    if (s_setDiaDecisionGameData) s_setDiaDecisionGameData();
    int *piVar1 = s_getGameStatus ? s_getGameStatus() : nullptr;
    int *piVar2 = s_getStationStatus ? s_getStationStatus() : nullptr;
    uVar3 = s_setJoinGame ? s_setJoinGame(-1) : 0;
    if (uVar3 == 2) {
        if (s_setJoinGameData) s_setJoinGameData(0);
        if (s_setStationStatus && piVar2) {
            s_setStationStatus(piVar2[0], piVar2[2], piVar2[3], piVar2[4], 0);
        }
    } else {
        if ((uVar3 & 0xfffffffd) == 0) {
            if (uVar3 == 0) {
                if (s_setMapCamera) s_setMapCamera(-1);
            }
            iVar6 = 0;
        } else {
            iVar6 = 1;
        }
        if (piVar1 && piVar1[0] == 4) {
            local_38[0] = piVar1[0xd1];
            local_30[0] = piVar1[0xd2] + 1;
        } else {
            iVar4 = piVar1 ? piVar1[0xd1] : 0;
            if (s_getStnameToAllSt) {
                s_getStnameToAllSt(piVar1 ? piVar1[0xcf] : 0,
                                   (short)(piVar1 ? piVar1[0xd0] : 0),
                                   local_38, local_30);
            }
            if ((-1 < iVar4) && (uVar3 != 1)) {
                local_38[0] = iVar4;
            }
            if (local_30[0] != -1) {
                local_30[0] = local_30[0] + 1;
            }
        }
        if (s_setStationStatus && piVar1) {
            s_setStationStatus(piVar1[0xcf], local_38[0], local_38[0], local_30[0], iVar6);
        }
    }
    if (s_mapInit) s_mapInit();
    if (s_initMapMainBefore) s_initMapMainBefore();
    if (s_mapRead) s_mapRead();
    if (s_chgMapTrain) s_chgMapTrain();
    if (s_mapSet) s_mapSet();
    if (s_initMapMainAfter) s_initMapMainAfter();
    if (s_startDemo) s_startDemo(2);
}

// gameTaskStep (ONE iteration of the do-while). The EXACT control flow is
// preserved (the 12 goto labels + the branch conditions, byte-for-byte the
// original's). All locals are declared at the top so the gotos don't cross
// initializations.
inline void gameTaskStep() {
    int iVar4 = 0, iVar5 = 0, iVar6 = 0, local_48 = 0;
    uint32_t uVar3 = 0;
    int *piVar1 = nullptr;

    // LAB_001e7256: (the do-while top)
    if (s_gameCondition && s_gameConditionBk) *s_gameCondition = *s_gameConditionBk;
    iVar6 = s_getGameMode ? s_getGameMode() : 0;
    iVar4 = s_setMainMapMode ? s_setMainMapMode(-1) : 0;
    if (iVar6 == 4) {
        iVar5 = s_checkReplayBuff ? s_checkReplayBuff() : 0;
        if (s_gameCondition && (int)(*s_gameCondition << 0x16) < 0) goto LAB_001e727c;
        if (iVar5 != 1) goto LAB_001e730e;
        local_48 = 1;
    LAB_001e7280:
        if (s_gmOverFlg) {
            if (*s_gmOverFlg == 0) {
                if ((iVar6 != 1) && s_getOptionData) {
                    int *opt = s_getOptionData();
                    if (opt && *(int *)(opt + 0x20) == 1) {
                        if (s_pcmChangeVolume) s_pcmChangeVolume(0, 0, 0x5a);
                    }
                }
                if (s_gmOverFlg) *s_gmOverFlg = 1;
            } else if (*s_gmOverFlg != 1) {
                goto LAB_001e7312;
            }
            if (iVar6 == 4) {
                if (local_48 == 2) {
                    if (s_runMove && *s_runMove == 0.0f) {
                        int *st = s_getStationStatus ? s_getStationStatus() : nullptr;
                        iVar6 = 0;
                        if (st && *(int *)(st + 0x28) != 0) iVar6 = 2;
                        if (s_setEndMapMode) s_setEndMapMode(iVar6);
                        if (s_setMainMapMode) s_setMainMapMode(8);
                        if (s_gmOverFlg) *s_gmOverFlg = 2;
                    }
                } else {
                    if (s_setEndMapMode) s_setEndMapMode(0);
                    if (s_setMainMapMode) s_setMainMapMode(8);
                    if (s_gmOverFlg) *s_gmOverFlg = 2;
                }
            } else {
                if (s_setMainMapMode) s_setMainMapMode(6);
                if (s_gmOverFlg) *s_gmOverFlg = 2;
            }
            goto LAB_001e72c2;
        }
    }
    if (s_gameCondition && (int)(*s_gameCondition << 0x16) < 0) {
    LAB_001e727c:
        local_48 = 2;
        goto LAB_001e7280;
    }
    LAB_001e730e:
        if (s_gmOverFlg) *s_gmOverFlg = 0;
    LAB_001e7312:
        if ((iVar4 != 2) || (s_gameCondition && (*s_gameCondition & 1U) != 0)) {
            goto LAB_001e72c2;
        }
        if ((iVar6 != 1) && s_getOptionData) {
            int *opt = s_getOptionData();
            if (opt && *(int *)(opt + 0x20) == 1) {
                if (s_pcmChangeVolume) s_pcmChangeVolume(0, 0, 0x5a);
            }
        }
        if (s_saveStationStopTime) s_saveStationStopTime();
        switch (iVar6) {
        case 1:
            if (s_endRunLecture) s_endRunLecture(1);
            break;
        case 2:
        case 3:
            if (s_setMainMapMode) s_setMainMapMode(10);
            break;
        case 4:
            if (s_setEndMapMode) s_setEndMapMode(0);
            if (s_setMainMapMode) s_setMainMapMode(9);
            if (s_setNochBrake) s_setNochBrake();
            iVar6 = s_getGameMode ? s_getGameMode() : 0;
            goto joined_r0x001e7358;
        default:
            if (s_setMainMapMode) s_setMainMapMode(3);
        }
    LAB_001e72c2:
        if (s_setNochBrake) s_setNochBrake();
        iVar6 = s_getGameMode ? s_getGameMode() : 0;
    joined_r0x001e7358:
        if (iVar6 != 4) {
            if (s_checkPause) s_checkPause();
        LAB_001e72d2:
            iVar6 = s_setMainMapMode ? s_setMainMapMode(-1) : 0;
            if (iVar6 != 2) goto LAB_001e72de;
        LAB_001e73bc:
            piVar1 = s_getGameStatus ? s_getGameStatus() : nullptr;
            if (((piVar1 && *piVar1 == 1) ||
                 ((iVar6 = s_checkLectureMode ? s_checkLectureMode() : 0), iVar6 != 0)) ||
                ((s_gameCondition && (int)(*s_gameCondition << 0x1e) < 0) ||
                 ((piVar1 = s_getGameStatus ? s_getGameStatus() : nullptr,
                   piVar1 && *(int *)(piVar1 + 8) < 1) ||
                  ((iVar6 = s_getAtsCheckTimming ? s_getAtsCheckTimming() : 0), iVar6 == 1))) ||
                ((iVar6 = s_getPlayKey ? s_getPlayKey() : 0),
                 (int)((uint32_t)(iVar6 << 0x17)) > -1)) {
                goto LAB_001e72de;
            }
            iVar6 = s_checkOnGameSp ? s_checkOnGameSp() : 0;
            if (iVar6 == 1) {
                if (s_offGameSp) s_offGameSp();
                goto LAB_001e72de;
            }
            if (s_onGameSp) s_onGameSp();
            if (s_replayProc) s_replayProc();
            iVar6 = s_mainMap ? s_mainMap() : 0;
            if (iVar6 == 0) goto LAB_001e72ec;
        LAB_001e7410:
            activeFrameBlock();
            if (s_ttDelayTask) s_ttDelayTask(1);
            return; // goto LAB_001e7256 (the do-while top - the next frame)
        }
        iVar6 = s_setMainMapMode ? s_setMainMapMode(-1) : 0;
        if ((((iVar6 != 2) ||
              ((iVar6 = s_checkCarLight ? s_checkCarLight() : 0), iVar6 == 1)) ||
             ((iVar6 = s_checkStartStation ? s_checkStartStation() : 0), iVar6 == 1)) ||
            ((uVar3 = s_getMenuKey ? (uint32_t)s_getMenuKey(0) : 0), (uVar3 & 0x820) == 0)) {
            goto LAB_001e72d2;
        }
        iVar6 = s_getIsDencon ? s_getIsDencon() : 0;
        if (iVar6 == 4) {
            if (s_denkeyF && (int)(*(int *)(s_denkeyF + 0x2c) << 0x19) < 0) {
                iVar6 = s_denkeyP ? (int)(*(int *)(s_denkeyP + 0x2c) << 0x19) : 0;
                goto joined_r0x001e7502;
            }
        } else if (s_denkeyF && (int)(*(int *)(s_denkeyF + 0x2c) << 0x1a) < 0) {
            iVar6 = s_denkeyP ? (int)(*(int *)(s_denkeyP + 0x2c) << 0x1a) : 0;
        joined_r0x001e7502:
            if (-1 < iVar6) goto LAB_001e72d2;
        }
        if (s_offGameSp) s_offGameSp();
        if (s_setEndMapMode) s_setEndMapMode(4);
        if (s_setMainMapMode) s_setMainMapMode(8);
        iVar6 = s_setMainMapMode ? s_setMainMapMode(-1) : 0;
        if (iVar6 == 2) goto LAB_001e73bc;
    LAB_001e72de:
        if (s_replayProc) s_replayProc();
        iVar6 = s_mainMap ? s_mainMap() : 0;
        if (iVar6 != 0) goto LAB_001e7410;
    LAB_001e72ec:
        if (s_ttDelayTask) s_ttDelayTask(1);
}

// Full GameTask (never returns in the original; the host runs the step once
// per frame - impl_gameTask is the byte-exact forever-driver for the tests).
inline void impl_gameTask() {
    gameTaskInit();
    for (;;) gameTaskStep();
}

} // namespace engine

// -- The core integration (the host's one-time boot + per-frame tick) -------
namespace core {

// One-time: run the ps_main init (the tt* setup: WinInitDispMode + ttInitTask +
// ttStartTask(0, motherTask) + ttInitPad + InitDencon + initMCard). The host
// binds the seams (engine::bindSeams / bindMotherSeams / bindGameSeams) BEFORE
// calling this.
inline void boot() { engine::bindMyUpdater(); engine::ps_mainInit(); }

// Per-frame: run the task tick (the motherTask frame boundary + the GameTask
// per-frame body). The host calls this once per frame (INSTEAD of / alongside
// the direct loop.frame() call) so the ORIGINAL's task scheduler drives the
// per-frame pipeline.
inline void frameTick() {
    engine::motherTaskStep();
    engine::gameTaskStep();
}

} // namespace core
} // namespace dgf
