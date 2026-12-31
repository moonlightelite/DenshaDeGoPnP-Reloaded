#pragma once
// ── MenuTask (0x1ef81c) — the top-level menu dispatcher (procman=3) ─────────
//
// Byte-exact from the 264-line decompile (brief MenuTask-dispatch.md). The
// original's infinite do-while becomes a per-frame step: menuTaskStep() runs
// ONE iteration (one switch dispatch + the 16-proc chain + the resolve tail).
//
// Structure per frame:
//   menuinfo==4: menu_subProc_real(0,0); result!=1 -> chain; ==1 dispatch:
//     ca6c==0 -> menuinfo=3 | ca6c<0 -> ca70=-ca6c, subProc(1,ca70) | >0 -> 5
//   menuinfo==5: the 0x78-frame fullscreen fade (entryFastBox1, alpha =
//     (ca64*0x80/0x78)<<24); at ca64>=0x79 the teardown
//     (IntStop->MenuFree->freeBgWord->com_freeBgPicAll->freeSe(0)->
//      initJoinGameData->menuinfo=0->setNextProc(ca6c)) then JUMPS STRAIGHT to
//     the resolve tail — the 16-proc chain is SKIPPED on the exit frame
//     (the decompile's `goto LAB_001ef8d6`).
//   menuinfo==3: the menuwk state machine (Title_Retflg short-circuit, the
//     field_24 phase dispatch {0,1,2,3,0xffff}, the field_24==0 type table
//     {1,2,5,8,10,0xb-0xe,0xf}).
//   default: chain only.
//
// The dispatcher-family callees are bindable seams (unported at landing);
// the 16 draw procs are bound slots with per-slot frame counters (the brief's
// lock test 5: the call ORDER is observable).

#include "../gamelogic/game_loop.h"   // GameState
#include "../gamelogic/native_ports.h"
#include <cstring>
#include <cstdint>

namespace dgf {

// ── The state (the menuinfo coordination globals) ───────────────────────────
struct MenuTaskState {
    int menuinfo   = 0;   // the mode selector (0=TOP..15=Conductor)
    int fadeCnt    = 0;   // DAT_006dca64 (the exit-fade counter)
    int subResult  = 0;   // DAT_006dca6c (the subproc result / next-proc)
    int subId      = 0;   // DAT_006dca70 (the subproc id)
};

// ── Dispatcher-family seams (unported at landing; the production binds the
//    real ones as they land, the tests bind recorders) ──────────────────────
struct MenuWk {              // _menuwk (the fields the dispatch reads)
    int16_t type = 0;        // +0x00 (the menu type id; the decompile's psVar7[0])
    int16_t field_02 = 0;
    int16_t field_04 = 0;
    int16_t field_06 = 0;
    int16_t sel_index = 0;   // (the decompile's named sel_index field)
    int16_t field_0a = 0;    // +0x0a — the decompile's psVar7[5] read (case 10)
    int16_t state_b = 0;     // (the decompile's named state_b field)
    int32_t field_24 = 0;    // the phase: 0/1/2/3/0xffff (the 0xffff case needs
                             //   the wider field; int16 would promote to -1)
    int16_t field_26 = 0;    // the enable gate (Ghidra field_26)
    const void* item_ptr = nullptr;
};
using GetCurMenuWorkFn = MenuWk* (*)();
using SubProcRealFn = int (*)(int, int);
using MenuWkProcFn = void (*)(MenuWk*);
using VoidFn = void (*)();
using IntFn = int (*)();
using IntIntFn = int (*)(int);
using SetTrainNoFn = void (*)(int);

struct MenuTaskSeams {
    GetCurMenuWorkFn getMenuWork   = nullptr;  // MMenu_GetCurMenuWork
    SubProcRealFn    subProcReal   = nullptr;  // menu_subProc_real
    IntFn            titleRetflg   = nullptr;  // Title_Retflg
    VoidFn           titleSetflg   = nullptr;  // Title_Setflg
    MenuWkProcFn     openProcess   = nullptr;  // _openprocess
    MenuWkProcFn     selReadyProcess = nullptr;
    MenuWkProcFn     selDecideProcess = nullptr;
    MenuWkProcFn     closeProcess  = nullptr;
    IntIntFn         setSaveloadretrun = nullptr;  // Set_Saveloadretrun
    SetTrainNoFn     setTrainNo    = nullptr;  // Set_TrainNo
    IntFn            getIsDenconFn = nullptr;  // getIsDencon(0) — NOTE: the landed
                                               // native_ports getIsDencon has
                                               // different semantics [REVISIT] (reviewed 2026-09-12)
    IntFn            getLootstates = nullptr;  // get_lootstates
    IntIntFn         clearClearStation = nullptr;
    VoidFn           lootStenflgZero = nullptr;
    IntIntFn         initTimeFlg   = nullptr;
    IntFn            getGloDiaNo   = nullptr;  // Get_Glo_Dia_No
    IntIntFn         getNewDiaListNo = nullptr;
    IntIntFn         setMenuDiano  = nullptr;
    VoidFn           setGameStatusContinueFn = nullptr;
    const void* (*getGameStatusContinueFn)() = nullptr;  // returns the status ptr
    void (*lootWrite)(int sel, int zero) = nullptr;      // loot_states+0x24/+0x28
    int (*conductNoAt)(int idx) = nullptr;               // conduct_no[idx*0xc]
    IntIntFn         setIntrostepNo = nullptr;
    IntIntFn         setIntroinitFlg = nullptr;
    VoidFn           intStop       = nullptr;
    VoidFn           menuFree      = nullptr;
    VoidFn           freeBgWord    = nullptr;
    VoidFn           comFreeBgPicAll = nullptr;
    IntIntFn         freeSe        = nullptr;
    VoidFn           initJoinGameDataFn = nullptr;
    IntIntFn         setNextProc   = nullptr;
    VoidFn           outTitPutFn   = nullptr;
    // entryFastBox1(win, regpoly) — the fade primitive; the port hands the
    // raw 0x4c-byte regpoly words (byte-exact layout).
    void (*entryFastBox1)(void*, const uint32_t*) = nullptr;
    // Intro_Medel_Check / procMenuTrainModel / procTrainModel /
    // ___muriyari_headmark_equal / ttDelayTask.
    IntFn            introMedelCheck = nullptr;
    VoidFn           procMenuTrainModelFn = nullptr;
    VoidFn           procTrainModelFn = nullptr;
    VoidFn           muriyariHeadmarkEqual = nullptr;
    IntIntFn         ttDelayTask   = nullptr;
    // MMenu_Main + procWordMenu + the bg/word compositor family.
    VoidFn           mmenuMain     = nullptr;
    VoidFn           procSaveloadMenuFn = nullptr;
    VoidFn           procBgPicFn   = nullptr;
    VoidFn           procExplainMsgFn = nullptr;
    VoidFn           procTitPutFn  = nullptr;
    VoidFn           procTitCircleFn = nullptr;
    VoidFn           procChoiceMenuFn = nullptr;
    VoidFn           procLootMenuFn = nullptr;
    VoidFn           procConCheckFn = nullptr;
    VoidFn           procExamMenuFn = nullptr;
    VoidFn           procMovieMenuFn = nullptr;
    VoidFn           procTaikenMenuFn = nullptr;
    VoidFn           procSprMoveFn = nullptr;
    VoidFn           procSprAttachFn = nullptr;
    VoidFn           procSprShadeFn = nullptr;
    VoidFn           procWordMenuFn = nullptr;
};
// The seam table (one process-wide instance; the host installs it).
inline MenuTaskSeams mtSeams{};

// ── The 16-proc draw chain: bound slots + per-slot frame counters ───────────
// (brief lock test 5: the call ORDER is observable via the counters).
struct MenuProcSlot {
    void (*fn)(GameState&) = nullptr;
    int calls = 0;
};
// The chain order (the decompile's fixed call sequence, 17 calls:
// procSaveloadMenu..procTaikenMenu).
enum MenuProcOrder : int {
    MP_Saveload = 0, MP_BgPic, MP_ExplainMsg, MP_TitPut, MP_TitCircle,
    MP_Choice, MP_Loot, MP_Credit, MP_LoadPut, MP_Replay, MP_Intro,
    MP_Photo, MP_Model, MP_ConCheck, MP_Exam, MP_Movie, MP_Taiken
};
constexpr int kMenuProcSlots = 17;
inline MenuProcSlot (&menuProcSlots())[kMenuProcSlots] {
    static MenuProcSlot slots[kMenuProcSlots] = {};
    return slots;
}

// The chain, in the decompile's exact order.
inline void menuProcChain(GameState& s, int* orderOut, int& orderLen) {
    auto& slots = menuProcSlots();
    static const int kOrder[kMenuProcSlots] = {
        MP_Saveload, MP_BgPic, MP_ExplainMsg, MP_TitPut, MP_TitCircle,
        MP_Choice, MP_Loot, MP_Credit, MP_LoadPut, MP_Replay, MP_Intro,
        MP_Photo, MP_Model, MP_ConCheck, MP_Exam, MP_Movie, MP_Taiken};
    for (int i = 0; i < kMenuProcSlots; ++i) {
        auto& slot = slots[kOrder[i]];
        if (slot.fn) { slot.fn(s); ++slot.calls; }
        if (orderOut) orderOut[orderLen++] = kOrder[i];
    }
}

// ── The per-frame step ──────────────────────────────────────────────────────
// Returns: 0 = keep running, 1 = exited (the teardown ran, menuinfo 0).
inline int menuTaskStep(GameState& s, MenuTaskState& st) {
    // The 16-proc chain + resolve tail. `skipChain` models the exit frame's
    // goto LAB_001ef8d6 (teardown jumps straight to the resolve section).
    bool skipChain = false;

    if (st.menuinfo == 4) {
        const int r = mtSeams.subProcReal ? mtSeams.subProcReal(0, 0) : 0;
        if (r == 1) {
            st.fadeCnt = st.subResult;
            if (st.subResult == 0) {
                st.menuinfo = 3;
            } else if (st.subResult < 0) {
                st.subId = -st.subResult;
                st.fadeCnt = 0;
                st.subResult = 0;
                st.menuinfo = 4;                     // unchanged (iVar2 = 4)
                if (mtSeams.subProcReal) mtSeams.subProcReal(1, st.subId);
            } else {
                st.menuinfo = 5;                     // LAB_001efa88
                st.fadeCnt = 0;
            }
        }
    } else if (st.menuinfo == 5) {
        // The fullscreen fade: the 0x4c-byte _regpoly (memset 0, then the
        // decompile's writes; alpha = (cnt*0x80/0x78)*0x1000000 into words
        // +0x1c/+0x28/+0x34, 0x1000 at +0x00, 0x259 at +0x14/+0x2c, 0x1a5 at
        // +0x24/+0x30).
        uint32_t rp[0x4c / 4] = {};
        rp[0] = 0x1000;
        if (st.fadeCnt == 0 && mtSeams.outTitPutFn) mtSeams.outTitPutFn();
        rp[5] = 0x259;                               // +0x14
        rp[11] = 0x259;                              // +0x2c
        const uint32_t alpha =
            static_cast<uint32_t>(((st.fadeCnt * 0x80) / 0x78) * 0x1000000);
        rp[6] = 0;                                   // +0x18
        rp[9] = 0x1a5;                               // +0x24
        rp[4] = alpha;                               // +0x10 (local_68)
        rp[12] = 0x1a5;                              // +0x30
        rp[7] = alpha;                               // +0x1c (local_5c)
        rp[10] = alpha;                              // +0x28 (local_50)
        rp[13] = alpha;                              // +0x34 (local_44)
        if (mtSeams.entryFastBox1) mtSeams.entryFastBox1(nullptr, rp);
        st.fadeCnt = st.fadeCnt + 1;
        if (st.fadeCnt >= 0x79) {
            if (mtSeams.intStop) mtSeams.intStop();
            if (mtSeams.menuFree) mtSeams.menuFree();
            if (mtSeams.freeBgWord) mtSeams.freeBgWord();
            if (mtSeams.comFreeBgPicAll) mtSeams.comFreeBgPicAll();
            if (mtSeams.freeSe) mtSeams.freeSe(0);
            if (mtSeams.initJoinGameDataFn) mtSeams.initJoinGameDataFn();
            st.menuinfo = 0;
            st.fadeCnt = 0;
            if (mtSeams.setNextProc) mtSeams.setNextProc(st.subResult);
            skipChain = true;   // goto LAB_001ef8d6 — the chain is SKIPPED
        }
    } else if (st.menuinfo == 3) {
        MenuWk* mw = mtSeams.getMenuWork ? mtSeams.getMenuWork() : nullptr;
        const int titleFlg = mtSeams.titleRetflg ? mtSeams.titleRetflg() : 0;
        if (titleFlg == 1) {
            st.subResult = -7;
            // *(u16*)(mdgroup+0x22) = 0 — the mdgroup word clear [seam: the
            // host owns mdgroup; the test observes via the Title_Setflg call].
            if (mtSeams.titleSetflg) mtSeams.titleSetflg();
            // Falls into the shared tail (switchD_001efa08_caseD_3):
            if (st.subResult < 0) {
                const int id = -st.subResult;
                st.fadeCnt = 0;
                st.subResult = 0;
                st.menuinfo = 4;
                st.subId = id;
                if (mtSeams.subProcReal) mtSeams.subProcReal(1, id);
            } else {
                st.menuinfo = 5;
                st.fadeCnt = 0;
            }
        }
        if (mw != nullptr && mw->field_26 != 0) {
            switch (mw->field_24) {
            case 0: {
                bool dispatchSub = false;
                int subArg = 0;
                switch (mw->type) {
                case 1:
                    if (mw->sel_index == 0) {
                        st.subResult = -8;
                        if (mtSeams.setIntrostepNo) mtSeams.setIntrostepNo(0);
                        if (mtSeams.setIntroinitFlg) mtSeams.setIntroinitFlg(0);
                    } else if (mw->sel_index == 1) {
                        st.subResult = -8;
                        if (mtSeams.setIntrostepNo) mtSeams.setIntrostepNo(1);
                        if (mtSeams.setIntroinitFlg) mtSeams.setIntroinitFlg(0);
                    }
                    break;
                case 2:
                    if (mw->state_b != 2) { subArg = 2; dispatchSub = true; break; }
                    st.subResult = -0x11;
                    if (mtSeams.setSaveloadretrun) mtSeams.setSaveloadretrun(0);
                    if (st.subResult < 0) {
                        subArg = -st.subResult; dispatchSub = true;
                    } else {
                        st.menuinfo = 5; st.fadeCnt = 0;
                    }
                    break;
                case 5:
                    subArg = 1; dispatchSub = true;
                    break;
                case 8:
                    st.subResult = -0x11;
                    if (mtSeams.setSaveloadretrun) mtSeams.setSaveloadretrun(8);
                    break;
                case 10:
                    if (mw->state_b == 2) {
                        st.subResult = -0x11;
                        if (mtSeams.setSaveloadretrun) mtSeams.setSaveloadretrun(0);
                        if (mtSeams.setTrainNo) mtSeams.setTrainNo(0);
                    } else if (mw->sel_index == 0) {
                        st.subResult = -0x13;
                        if (mtSeams.setIntrostepNo) mtSeams.setIntrostepNo(0);
                        if (mtSeams.setIntroinitFlg) mtSeams.setIntroinitFlg(0);
                    } else if (mw->sel_index == 1) {
                        const int den = mtSeams.getIsDenconFn ? mtSeams.getIsDenconFn() : 0;
                        st.fadeCnt = den;
                        if (den == 0) {
                            MenuWk* ps = mtSeams.getMenuWork ? mtSeams.getMenuWork() : nullptr;
                            if (ps == nullptr || ps->type != 10 || ps->field_0a != 1) {
                                if (mtSeams.getGloDiaNo) {
                                    const int dia = mtSeams.getGloDiaNo();
                                    if (mtSeams.clearClearStation) mtSeams.clearClearStation(dia);
                                }
                            }
                            if (mtSeams.lootStenflgZero) mtSeams.lootStenflgZero();
                            if (mtSeams.initTimeFlg) mtSeams.initTimeFlg(3);
                            st.subResult = 2;
                            const void* cont = mtSeams.getGameStatusContinueFn
                                ? mtSeams.getGameStatusContinueFn() : nullptr;
                            const int contWord = cont
                                ? *reinterpret_cast<const int*>(
                                      static_cast<const char*>(cont) + 0x33c) : 0;
                            const int nd = mtSeams.getNewDiaListNo
                                ? mtSeams.getNewDiaListNo(contWord) : 0;
                            if (mtSeams.setMenuDiano) mtSeams.setMenuDiano(nd);
                            if (mtSeams.setGameStatusContinueFn) mtSeams.setGameStatusContinueFn();
                        } else if (den > -1 && den < 5) {
                            subArg = 0xd; dispatchSub = true;
                        }
                    }
                    break;
                case 0xb: case 0xc: case 0xd: case 0xe: {
                    if (mw->state_b == 2) {
                        st.subResult = -0x11;
                        if (mtSeams.setSaveloadretrun) mtSeams.setSaveloadretrun(0);
                        subArg = -st.subResult; dispatchSub = true;
                        break;
                    }
                    // item_ptr[sel_index] (short) != -2 -> the loot write + sub 5.
                    int16_t item = 0;
                    if (mw->item_ptr != nullptr) {
                        item = *reinterpret_cast<const int16_t*>(
                            static_cast<const char*>(mw->item_ptr) +
                            static_cast<int>(mw->sel_index));
                    }
                    if (item != -2) {
                        // *(int*)(loot+0x24) = sel_index; *(int*)(loot+0x28) = 0.
                        if (mtSeams.lootWrite) mtSeams.lootWrite(mw->sel_index, 0);
                        subArg = 5;
                    } else {
                        subArg = 3;
                    }
                    dispatchSub = true;   // goto LAB_001efa28
                    break;
                }
                case 0xf: {
                    if (mw->state_b == 2) {
                        st.subResult = -0x11;
                        if (mtSeams.setSaveloadretrun) mtSeams.setSaveloadretrun(0);
                        subArg = -st.subResult; dispatchSub = true;
                        break;
                    }
                    int16_t item = 0;
                    if (mw->item_ptr != nullptr) {
                        item = *reinterpret_cast<const int16_t*>(
                            static_cast<const char*>(mw->item_ptr) +
                            static_cast<int>(mw->sel_index));
                    }
                    if (item == -2) {
                        st.subResult = -3;
                        // Set_TrainNo(*(short*)(menuwk+10)) — the +0x0a shorts.
                        const int16_t v = *reinterpret_cast<const int16_t*>(
                            reinterpret_cast<const char*>(mw) + 10);
                        if (mtSeams.setTrainNo) mtSeams.setTrainNo(v);
                    } else {
                        // Set_TrainNo(conduct_no[sel*0xc]) [seam: the conduct_no
                        // table is host-owned; the test observes the arg].
                        if (mtSeams.setTrainNo) {
                            mtSeams.setTrainNo(mtSeams.conductNoAt
                                ? mtSeams.conductNoAt(mw->sel_index) : 0);
                        }
                        subArg = 5; dispatchSub = true;
                    }
                    break;
                }
                default:
                    break;
                }
                if (dispatchSub) {
                    st.fadeCnt = 0;
                    st.subResult = 0;
                    st.menuinfo = 4;
                    st.subId = subArg;
                    if (mtSeams.subProcReal) mtSeams.subProcReal(1, subArg);
                    break;
                }
                // The shared tail: subResult < 0 -> menuinfo 4 + subProc(1, -r);
                // else menuinfo 5.
                if (st.subResult < 0) {
                    const int id = -st.subResult;
                    st.fadeCnt = 0;
                    st.subResult = 0;
                    st.menuinfo = 4;
                    st.subId = id;
                    if (mtSeams.subProcReal) mtSeams.subProcReal(1, id);
                } else {
                    st.menuinfo = 5;
                    st.fadeCnt = 0;
                }
                break;
            }
            case 1:
                if (mtSeams.openProcess) mtSeams.openProcess(mw);
                break;
            case 2:
                if (mtSeams.selReadyProcess) mtSeams.selReadyProcess(mw);
                break;
            case 3:
                if (mtSeams.selDecideProcess) mtSeams.selDecideProcess(mw);
                break;
            case 0xffff:
                if (mtSeams.closeProcess) mtSeams.closeProcess(mw);
                break;
            default:
                break;
            }
        }
    }

chain:
    // The 16+1-proc draw chain (skipped on the exit frame).
    if (!skipChain) {
        static int orderBuf[32];
        int orderLen = 0;
        menuProcChain(s, orderBuf, orderLen);
        if (mtSeams.introMedelCheck && mtSeams.introMedelCheck() == 0) {
            if (mtSeams.procMenuTrainModelFn) mtSeams.procMenuTrainModelFn();
        }
    }
    // The resolve tail (LAB_001ef8d6) — every frame including the exit frame.
    if (mtSeams.mmenuMain) mtSeams.mmenuMain();
    if (mtSeams.procSprMoveFn) mtSeams.procSprMoveFn();
    if (mtSeams.procSprAttachFn) mtSeams.procSprAttachFn();
    if (mtSeams.procSprShadeFn) mtSeams.procSprShadeFn();
    if (mtSeams.procWordMenuFn) mtSeams.procWordMenuFn();
    if (mtSeams.procTrainModelFn) mtSeams.procTrainModelFn();
    if (mtSeams.muriyariHeadmarkEqual) mtSeams.muriyariHeadmarkEqual();
    if (mtSeams.ttDelayTask) mtSeams.ttDelayTask(1);
    return skipChain ? 1 : 0;
}

}  // namespace dgf
