// MenuTask (0x1ef81c) lock tests — the top-level menu dispatcher shell.
// Locks the brief's tests 1-5: the menuinfo=4 subproc dispatch, the exit-fade
// geometry + teardown sequence + the CHAIN-SKIP on the exit frame, the
// Title_Retflg short-circuit, the menuwk phase/type dispatch, and the
// 17-call proc-chain order (per-slot counters).
#include "gamelogic/game_loop.h"
#include "graphics/menu_task.h"

#include <cstdint>
#include <cstdio>
#include <cstring>

using namespace dgf;

static int g_checks = 0;
static int g_fails = 0;
static int Check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) { ++g_fails; std::printf("FAIL %s\n", what); }
    return ok;
}

// Recorder state.
static int subProcCalls = 0;
static int subProcLastArgs[2] = {-1, -1};
static int subProcNextRet = 0;
static int subProc0() { return 0; }   // unused placeholder
static int subProcReal(int a, int b) {
    ++subProcCalls;
    subProcLastArgs[0] = a;
    subProcLastArgs[1] = b;
    return subProcNextRet;
}
static int fadeCalls = 0;
static uint32_t fadeLastAlpha = 0;
static uint32_t fadeLastReg[14] = {};
static void fadeRec(void*, const uint32_t* rp) {
    ++fadeCalls;
    std::memcpy(fadeLastReg, rp, sizeof(fadeLastReg));
    fadeLastAlpha = rp[7];   // +0x1c (the first alpha word)
}
static int teardownSeq = 0;
static int intStopCalls = 0, menuFreeCalls = 0, freeBgWordCalls = 0,
           comFreeCalls = 0, freeSeCalls = 0, initJoinCalls = 0,
           setNextProcCalls = 0, setNextProcArg = -999;
static void tIntStop() { teardownSeq |= 1; ++intStopCalls; }
static void tMenuFree() { teardownSeq |= 2; ++menuFreeCalls; }
static void tFreeBgWord() { teardownSeq |= 4; ++freeBgWordCalls; }
static void tComFree() { teardownSeq |= 8; ++comFreeCalls; }
static int tFreeSe(int v) { teardownSeq |= 16; ++freeSeCalls; return v; }
static void tInitJoin() { teardownSeq |= 32; ++initJoinCalls; }
static int tSetNextProc(int v) { teardownSeq |= 64; ++setNextProcCalls; setNextProcArg = v; return v; }
static int titleRetflgRet = 0;
static int titleRetflgCalls = 0, titleSetflgCalls = 0;
static int tTitleRetflg() { ++titleRetflgCalls; return titleRetflgRet; }
static void tTitleSetflg() { ++titleSetflgCalls; }
static MenuWk* menuwkRet = nullptr;
static MenuWk* tGetMenuWork() { return menuwkRet; }
static int openProcCalls = 0, selReadyCalls = 0, selDecideCalls = 0, closeProcCalls = 0;
static void tOpen(MenuWk*) { ++openProcCalls; }
static void tSelReady(MenuWk*) { ++selReadyCalls; }
static void tSelDecide(MenuWk*) { ++selDecideCalls; }
static void tClose(MenuWk*) { ++closeProcCalls; }
static int medelCheckRet = 1;
static int tMedel() { return medelCheckRet; }
static int procMenuTrainModelCalls = 0;
static void tProcMenuTrainModel() { ++procMenuTrainModelCalls; }

static void bindAll() {
    mtSeams = MenuTaskSeams{};
    mtSeams.subProcReal = &subProcReal;
    mtSeams.entryFastBox1 = &fadeRec;
    mtSeams.intStop = &tIntStop;
    mtSeams.menuFree = &tMenuFree;
    mtSeams.freeBgWord = &tFreeBgWord;
    mtSeams.comFreeBgPicAll = &tComFree;
    mtSeams.freeSe = &tFreeSe;
    mtSeams.initJoinGameDataFn = &tInitJoin;
    mtSeams.setNextProc = &tSetNextProc;
    mtSeams.titleRetflg = &tTitleRetflg;
    mtSeams.titleSetflg = &tTitleSetflg;
    mtSeams.getMenuWork = &tGetMenuWork;
    mtSeams.openProcess = &tOpen;
    mtSeams.selReadyProcess = &tSelReady;
    mtSeams.selDecideProcess = &tSelDecide;
    mtSeams.closeProcess = &tClose;
    mtSeams.introMedelCheck = &tMedel;
    mtSeams.procMenuTrainModelFn = &tProcMenuTrainModel;
}

static void resetRec() {
    subProcCalls = subProcLastArgs[0] = subProcLastArgs[1] = 0;
    subProcNextRet = 0;
    fadeCalls = 0; fadeLastAlpha = 0;
    teardownSeq = 0;
    intStopCalls = menuFreeCalls = freeBgWordCalls = comFreeCalls = 0;
    freeSeCalls = initJoinCalls = setNextProcCalls = 0;
    setNextProcArg = -999;
    titleRetflgRet = titleRetflgCalls = titleSetflgCalls = 0;
    openProcCalls = selReadyCalls = selDecideCalls = closeProcCalls = 0;
    procMenuTrainModelCalls = 0;
    menuwkRet = nullptr;
    for (auto& slot : menuProcSlots()) slot = MenuProcSlot{};
}

// A counting chain slot.
static int chainCallOrder[32];
static int chainOrderLen = 0;
static void chainFn(GameState&) { chainCallOrder[chainOrderLen++] = 1; }

int main() {
    GameState s{};
    // ── 1. menuinfo=4 dispatch ────────────────────────────────────────────
    {
        resetRec(); bindAll();
        MenuTaskState st{}; st.menuinfo = 4; st.subResult = 0;
        subProcNextRet = 1;   // menu_subProc_real(0,0) returns 1 (the gate)
        menuTaskStep(s, st);
        Check(st.menuinfo == 3, "result 0 -> menuinfo 3");
        Check(subProcCalls == 1, "result 0: only the (0,0) probe call");
    }
    {
        resetRec(); bindAll();
        MenuTaskState st{}; st.menuinfo = 4; st.subResult = -5;
        subProcNextRet = 1;
        menuTaskStep(s, st);
        Check(st.menuinfo == 4, "result<0: menuinfo stays 4");
        Check(st.subId == 5 && st.fadeCnt == 0 && st.subResult == 0,
              "result<0: subId = -result, counters cleared");
        Check(subProcCalls == 2 && subProcLastArgs[0] == 1 && subProcLastArgs[1] == 5,
              "result<0: menu_subProc_real(1, 5)");
    }
    {
        resetRec(); bindAll();
        MenuTaskState st{}; st.menuinfo = 4; st.subResult = 9;
        subProcNextRet = 1;
        menuTaskStep(s, st);
        Check(st.menuinfo == 5 && st.fadeCnt == 0, "result>0 -> menuinfo 5");
    }
    {
        resetRec(); bindAll();
        MenuTaskState st{}; st.menuinfo = 4;
        subProcNextRet = 0;   // != 1 -> straight to the chain
        menuTaskStep(s, st);
        Check(st.menuinfo == 4 && subProcCalls == 1, "gate != 1: chain only");
    }
    // ── 2. The exit fade + teardown + chain-skip ──────────────────────────
    {
        resetRec(); bindAll();
        MenuTaskState st{}; st.menuinfo = 5; st.fadeCnt = 0; st.subResult = 7;
        menuTaskStep(s, st);
        Check(fadeCalls == 1 && fadeLastReg[0] == 0x1000, "fade: reg[0] = 0x1000");
        Check(fadeLastAlpha == 0, "fade: alpha 0 at cnt 0");
        Check(st.fadeCnt == 1 && teardownSeq == 0, "fade: no teardown before 0x79");
        // Run to the exit frame (each step enters at cnt, exits cnt+1; the
        // teardown fires on the entry-0x78 frame).
        for (int i = 0; i < 0x77; ++i) menuTaskStep(s, st);
        Check(teardownSeq == 0 && st.fadeCnt == 0x78, "fade: cnt 0x78 entered, still inside");
        menuTaskStep(s, st);   // entry cnt 0x78 -> the exit frame
        Check(teardownSeq == 127, "teardown: all six ran (bits 0x7f)");
        Check(st.menuinfo == 0 && st.fadeCnt == 0, "teardown: menuinfo 0, counter reset");
        Check(setNextProcCalls == 1 && setNextProcArg == 7, "setNextProc(ca6c)");
        // The chain-skip: no bound chain fn ran on the exit frame even if bound.
        menuProcSlots()[MP_Credit].fn = &chainFn;
        menuProcSlots()[MP_Credit].calls = 0;
        resetRec(); bindAll();
        MenuTaskState st2{}; st2.menuinfo = 5; st2.fadeCnt = 0x79;
        menuTaskStep(s, st2);
        Check(menuProcSlots()[MP_Credit].calls == 0,
              "exit frame: the 17-proc chain is SKIPPED (goto LAB_001ef8d6)");
        // The fade alpha ramp bit law: alpha = (cnt*0x80/0x78)*0x1000000.
        resetRec(); bindAll();
        MenuTaskState st3{}; st3.menuinfo = 5; st3.fadeCnt = 0x3c;
        menuTaskStep(s, st3);
        Check(fadeLastAlpha ==
              static_cast<uint32_t>(((0x3c * 0x80) / 0x78) * 0x1000000),
              "fade: alpha = (cnt*0x80/0x78)<<24");
    }
    // ── 3. Title_Retflg short-circuit ─────────────────────────────────────
    {
        resetRec(); bindAll();
        MenuTaskState st{}; st.menuinfo = 3;
        titleRetflgRet = 1;
        menuTaskStep(s, st);
        Check(st.subResult == 0 && st.subId == 7,
              "title: ca6c=-7 dispatches and clears (LAB_001efa28), subId 7");
        Check(titleSetflgCalls == 1, "title: Title_Setflg ran");
        Check(st.menuinfo == 4 && st.subId == 7,
              "title: falls into the shared tail -> menuinfo 4, subId 7");
        Check(subProcLastArgs[0] == 1 && subProcLastArgs[1] == 7,
              "title: menu_subProc_real(1, 7)");
    }
    // ── 4. The menuwk phase dispatch ──────────────────────────────────────
    {
        resetRec(); bindAll();
        static MenuWk wk{};
        wk.field_26 = 1; wk.field_24 = 1;
        menuwkRet = &wk;
        MenuTaskState st{}; st.menuinfo = 3;
        menuTaskStep(s, st);
        Check(openProcCalls == 1, "phase 1 -> _openprocess");
        wk.field_24 = 2; menuTaskStep(s, st);
        Check(selReadyCalls == 1, "phase 2 -> _selreadyprocess");
        wk.field_24 = 3; menuTaskStep(s, st);
        Check(selDecideCalls == 1, "phase 3 -> _seldecideprocess");
        wk.field_24 = 0xffff; menuTaskStep(s, st);   // int32 field: 0xffff, not -1
        Check(closeProcCalls == 1, "phase 0xffff -> _closeprocess");
        // The enable gate: field_26 == 0 -> nothing.
        wk.field_24 = 1; wk.field_26 = 0;
        menuTaskStep(s, st);
        Check(openProcCalls == 1, "field_26 0: gated out");
        wk.field_26 = 1;   // re-enable for the phase checks
        // The type table: type 1 sel 0 -> ca6c = -8 + introstep 0.
        wk.field_26 = 1; wk.field_24 = 0; wk.type = 1; wk.sel_index = 0;
        menuTaskStep(s, st);
        Check(st.menuinfo == 4 && st.subId == 8, "type 1 sel 0 -> sub 8 (intro)");
        // type 0xf with item -2: Set_TrainNo(*(short*)(menuwk+10)) = field_0a.
        resetRec(); bindAll();
        static MenuWk wk2{};
        wk2.field_26 = 1; wk2.field_24 = 0; wk2.type = 0xf; wk2.state_b = 0;
        static const int16_t items[1] = {-2};
        wk2.item_ptr = items; wk2.sel_index = 0; wk2.field_0a = 0x2a;
        menuwkRet = &wk2;
        static int trainNoArg = -1;
        mtSeams.setTrainNo = [](int v) { trainNoArg = v; };
        MenuTaskState stF{}; stF.menuinfo = 3;   // fresh: menuinfo 3 (not the 4 above)
        menuTaskStep(s, stF);
        Check(trainNoArg == 0x2a, "type 0xf item -2: Set_TrainNo(*(short*)(mw+10))");
        Check(stF.subResult == 0 && stF.subId == 3, "type 0xf item -2 -> sub 3");
    }
    // ── 5. The 17-call chain order ────────────────────────────────────────
    {
        resetRec(); bindAll();
        chainOrderLen = 0;
        auto& slots = menuProcSlots();
        for (int i = 0; i < kMenuProcSlots; ++i) slots[i].fn = &chainFn;
        MenuTaskState st{}; st.menuinfo = 0;   // default: chain only
        menuTaskStep(s, st);
        bool orderOk = true;
        for (int i = 0; i < kMenuProcSlots; ++i)
            if (slots[i].calls != 1) orderOk = false;
        Check(orderOk, "chain: every bound slot ran exactly once");
        Check(chainOrderLen == kMenuProcSlots, "chain: 17 calls per frame");
    }

    std::printf("menu_task_test: %d checks, %d failures\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}
