// menu_subproc.h — menu_subProc_real / menu_subprocF dispatch table (BLOCK_C_MENU.md C1).
// Spec: BLOCK_C_MENU.md "menu_subProc_real (0x1f0754)" and the 20-entry menu_subprocF
// table it drives. This is NEW code written against the spec, not decompiled C.
//
// menu_subProc_real(param1, param2):
//   param1 == 0: call the current handler (menu_subprocF[SubProc]()); returns 0/1.
//   param1 == 1: SubProc = param2; call menu_subprocF[param2](1) to initialize it.
//
// 2026-08-09 (UNRESOLVED item 4): the previously pass-through SubProc handlers
// (1, 6, 7, 8, 9, 10, 11, 12, 15) were decompiled and ported for real. Two
// corrections from the binary:
//   - SubProc 14/15 were SWAPPED: the menu_subprocF dispatch table at 0x42c588
//     holds {.., 14 = 0x1f00c4 (movie_play), 15 = 0x1f05dc (getcredit_play), ..}
//     (verified: readelf symbols + decompiles match the addresses). The old
//     enum and BLOCK_C table had them reversed.
//   - item_choice and player_choice are real state machines with game-state
//     side effects (item slots via setItem, save-slot continue flow), not
//     single-frame display screens.
// Handlers with concrete, spec-documented business logic (trainbuyq_choice's
// credit/cost economy, trainbuy_choice, saveload_choice, replay_choice,
// item_choice2, exam_play, loot_play, and now the item/player/gallery flows
// below) are implemented for real against the existing save/progression/exam
// state.

#pragma once
#include "core_types.h"
#include "menu.h"
#include "progression.h"
#include "../save/save.h"
#include "../sound/sound.h"  // menuSe (2 = decide, 3 = cancel)
#include "../graphics/game_result.h"  // getcredit_play (0x1f05dc): the Get Credit result screen
#include <cstdint>

namespace dgf {

// ── SubProc IDs (BLOCK_C_MENU.md menu_subprocF table, 20 entries) ──
enum class SubProcId : int {
    None               = 0,   // null entry, never directly requested
    DispPlay           = 1,   // disp_play — display/sound options screen
    DefaultChoice      = 2,   // default_choice — reset options to default
    TrainBuyQChoice    = 3,   // trainbuyq_choice — purchase-confirmation dialog
    TrainBuyChoice     = 4,   // trainbuy_choice — start-unlocked-route confirmation
    LootPlay           = 5,   // loot_play — main route-start handler
    TitlePlay          = 6,   // title_play — title/attract entry
    ToTitleFadeout     = 7,   // totitle_fadeout — fade back to title
    IntroductionTrain  = 8,   // introduction_train — museum/introduction mode
    PhotoTrain         = 9,   // photo_train — photo mode
    ModelTrain         = 10,  // model_train — model viewer mode
    ItemChoice         = 11,  // item_choice — item/loot selection sub-screen
    PlayerChoice       = 12,  // player_choice — continue/save-slot selection menu
    ExamPlay           = 13,  // exam_play — controller inspection
    // Binary dispatch table (0x42c588): entry 14 = 0x1f00c4 = movie_play,
    // entry 15 = 0x1f05dc = getcredit_play — corrected 2026-08-09 (the old
    // enum and BLOCK_C table had these two swapped).
    MoviePlay          = 14,  // movie_play — movie/cutscene playback sub-process
    GetCreditPlay      = 15,  // getcredit_play — post-mission result/credit UI
    GMenuOpenPlay      = 16,  // gmenuopen_play — post-load-completion handler
    SaveLoadChoice     = 17,  // saveload_choice — save/load subprocess
    ItemChoice2        = 18,  // item_choice2 — sub-route/direction selection
    ReplayChoice       = 19,  // replay_choice — continue-menu replay submenu
};
constexpr int kSubProcCount = 20;

// ── Sub-process runtime state (menu_subProc_real's associated globals) ──
struct MenuSubProcState {
    SubProcId current = SubProcId::None;  // SubProc (DAT_006dca70)
    int result = 0;                       // DAT_006dca6c: 0=stay,<0=switch(-value),>0=fade-out-to
    int frameCount = 0;                   // per-handler frame counter, reset on init
    int purchaseSelection = 0;            // 0=No, 1=Yes (circle-menu confirm state)
    int replaySelection = 0;              // 0=replay, 1=back to menu 10
    int itemChoice2Selection = 0;         // 3=back, 4=confirm (per spec)

    // ── 2026-08-09 ports (decompiled against the binary; UNRESOLVED item 4) ──
    // disp_play: gate on the display-adjust screen completing.
    int dispAdjustDone = 0;               // 1 = dispAdjust(0,0) reported done
    // title_play: documented title-state walk (table 0x42c5d8):
    // 1 init .. 7 title, 8 push-start wait, 9 decide, 11 transition-to-menu.
    int titleFlowState = 0;               // current title state (0 = not entered)
    int titleFlowTimer = 0;               // per-state frame counter
    // Gallery browser routing (introduction_train/photo_train/model_train/
    // movie_play share the browse -> view -> back ring via the state/choice
    // words: intro states [0]==8 && choice [0xf]; photo/model [0]==8 &&
    // choice [3]; movie [0]==2.)
    int galleryState = 0;                 // browser state word (8 = closed, 2 = movie done)
    int galleryChoice = 0;                // routed choice (0 = back to menu, 1 = view,
                                          //  2 = next sibling)
    int galleryWkA = 0;                   // menuwk+0xa short: intro choice-1 pick
                                          //  (0 = PhotoMenu, 1 = MovieMenu)
    // item_choice: item_choice()::cm (0x6dcb78) is the square menu's _choicemenu*: [0] = its state word (3 = active: the cancel key
    // goes back to the route-select page; 4 = closing after the decide), [1] = the cursor (the item), [3] = latched (1 = the decide
    // was pressed -> setItem + item_choice2, else back to the page). (The names below keep the older clean-room spelling; the faithful
    // screens and the square menu are graphics/item_choice.h, Ghidra and Binary Ninja.)
    int itemCursor = 0;
    int itemIndex = 0;
    int itemGate = 0;
    int itemInitFlg = 0;                  // 0x6dcb74 item_init_flg
    // Dencon decide-key latch for subproc key gates: mirrors denkeyP+0x34
    // bit 6 (decompiled `x << 0x19 < 0`). Tests drive it like the other
    // selection fields.
    int menuKeyBit6 = 0;
    // player_choice: the cnt_flg state machine (0x6dcb80) + circle/square
    // menu locals (cm_fast 0x6dcb84, cm 0x6dcb88, cm_state 0x6dcb90,
    // timer 0x6dcb98, con_player 0x6dcb9c).
    int playerPhase = 0;                  // cnt_flg 0..5
    int playerCircleCursor = 0;           // cm_fast[0]: 3 = back, 4 = confirm
    int playerSlot = 0;                   // cm_fast[1]: save slot
    int playerGate = 0;                   // cm_fast[3]: 1 = slot picked
    int playerCmA = 0;                    // square menu A (+0xc == 1 => pick)
    int playerCmB = 0;                    // square menu B
    int playerCmState[2] = {};            // cm_state words
    int conPlayer = 0;                    // chosen controller id (0 = none)
    int playerTimer = 0;
    int requestedMenuId = 0;              // MMenu_Open target recorded for the
                                          //  host menu flow (ids per BLOCK_C)
};

// Each handler: init(state, menu, game) on entry (param1==1), step(state, menu, game)
// called every frame while active (param1==0). Returns true when the sub-process is
// complete (menu_subProc_real's handler returning 1).

// ── SubProc 2: default_choice — reset options to default ──
inline bool subProcDefaultChoice(MenuSubProcState&, MenuState&, GameState& state) {
    // default_choice (0x1eff08), the Yes branch: initOptionData (0x2017bc, save.h initOptionDataFields: flags 1 including flag_14, the volumes, the
    // brake curve) and Set_Autoflg (autosave flag off).
    initOptionDataFields(state.save.options);
    state.autoSaveFlg = 0;
    return true;  // single-frame confirmation
}

// ── SubProc 3: trainbuyq_choice — purchase-confirmation for a locked-but-
// purchasable diagram (availability_state == 2, cost from DGF_DiagramMetadata+0x38). ──
// Per spec: on confirm with sufficient credits, sets availability_state = 1 and
// subtracts the cost. (Transcribed verbatim from BLOCK_C_MENU.md; note this is the
// documented "locked" numeric value, not "available" — presumably a real-game
// quirk where the purchased-but-not-yet-fully-unlocked diagram uses the same
// state value as "locked" until the next unlock-graph pass promotes it, mirroring
// setClearData's own 1->0 transition pattern in BLOCK_G_PROGRESSION.md.)
inline bool subProcTrainBuyQChoice(MenuSubProcState& sp, MenuState& menu, GameState& state) {
    if (sp.purchaseSelection == 0) return true;  // "No" — close immediately

    const int diagramIdx = getDianoNor(menu);
    if (diagramIdx < 0 || diagramIdx >= 78) return true;
    auto& rec = state.save.diagrams[diagramIdx];
    const int cost = menu.purchaseCost;
    if (rec.availability_state == 2 && state.save.credits >= cost) {
        state.save.credits -= cost;
        rec.availability_state = 1;
    }
    return true;
}

// ── SubProc 4: trainbuy_choice — "start this already-unlocked route?" ──
// No cost/deduction logic; confirm transitions to SubProc 5 (loot_play).
inline bool subProcTrainBuyChoice(MenuSubProcState& sp, MenuState&, GameState&) {
    if (sp.purchaseSelection != 0) {
        sp.current = SubProcId::LootPlay;
        sp.frameCount = 0;
    }
    return true;
}

// ── SubProc 5: loot_play — main route-start handler ──
// Gates on diagram availability before allowing GameGo.
inline bool subProcLootPlay(MenuSubProcState&, MenuState& menu, GameState& state) {
    const int diagramIdx = getDianoNor(menu);
    if (diagramIdx < 0 || !isDiagramAvailable(state.save, diagramIdx)) {
        return true;  // not available — close back out (caller re-shows selection)
    }
    // isdencon/exam_play branch: controller-inspection gate before actual start.
    if (!checkExamState(menu)) {
        return true;  // caller should route to Inspection/ExamPlay next
    }
    gameGo(menu, state);
    return true;
}

// ── SubProc 13: exam_play — controller inspection gate ──
inline bool subProcExamPlay(MenuSubProcState&, MenuState& menu, GameState&) {
    return checkExamState(menu);
}

// ── SubProc 17: saveload_choice — save/load subprocess ──
// Initializes the save/load UI, waits for completion, reopens the return menu.
inline bool subProcSaveLoadChoice(MenuSubProcState& sp, MenuState&, GameState& state) {
    // Real save/load I/O already exists in save.h; this just sequences the two
    // frames spec describes (init UI, then complete) around it.
    (void)state;
    sp.frameCount++;
    return sp.frameCount >= 2;
}

// ── SubProc 18: item_choice2 — sub-route/direction selection ──
// Selection 3 = back (cancel to SubProc 0xb), selection 4 = confirm.
inline bool subProcItemChoice2(MenuSubProcState& sp, MenuState&, GameState&) {
    if (sp.itemChoice2Selection == 3) {
        sp.current = static_cast<SubProcId>(0xb);
        sp.frameCount = 0;
        return true;
    }
    if (sp.itemChoice2Selection == 4) {
        return true;  // confirm — caller proceeds to isdencon/exam_play branch
    }
    return false;  // still choosing
}

// ── SubProc 19: replay_choice — continue-menu replay submenu ──
// Choice 1: Get_CopyGameStatesReplay(4) + GameGo(2). Choice 2: reopen menu 10.
inline bool subProcReplayChoice(MenuSubProcState& sp, MenuState& menu, GameState& state) {
    if (sp.replaySelection == 1) {
        state.gameMode = GameMode::Replay;
        gameGo(menu, state);
        return true;
    }
    if (sp.replaySelection == 2) {
        menu.menuInfo = static_cast<MenuInfo>(10);
        return true;
    }
    return false;  // still choosing
}

// ── SubProc 16: gmenuopen_play — post-load-completion handler ──
// Reads optiondata+0x48 (autosave_enabled): OFF shows a credit display and
// reopens the current menu (single-frame complete); ON dispatches straight to
// SubProc 0x11/saveload_choice(1).
inline bool subProcGMenuOpenPlay(MenuSubProcState& sp, MenuState&, GameState& state) {
    if (state.save.options.autosave_enabled != 0) {
        sp.current = SubProcId::SaveLoadChoice;
        sp.frameCount = 0;
        return false;  // handed off to saveload_choice, not complete this frame
    }
    // outCredit()/inCredit(): credit-display UI has no state this header owns —
    // the branch itself (autosave off -> stay on this menu) is the real effect.
    return true;
}

// Forward: MMenu_Open target helper (defined below the handlers).
inline void menuMenuOpenTarget(MenuState& menu, int menuId);
// ── SubProc 15: getcredit_play (0x1f05dc) - the "Get Credit" result screen ──
// getcredit_play(1), the entry call, only clears initchk. getcredit_play(0) runs the screen every frame (graphics/game_result.h:
// getCreditPlay): when the menu pack is ready it builds the screen once (endLoadPut, inCredit, inTitPut(0xb), entryExplainMsg(5),
// entryMenuPadPut(0xb), initGameResult, inGameResult) and runs procGameResult, which adds the total to playerdata.credits itself
// (row 4, 0x32 frames after it appears). When procGameResult returns 1: cancelExplainMsg, freeGameResult, then optiondata+0x48
// (autosave) != 1 -> MMenu_Open(menuwk[0]) and the sub-proc is complete, else subprocess 0x11 / saveload_choice(1).
inline bool subProcGetCreditPlay(MenuSubProcState& sp, MenuState& menu, GameState& state) {
    if (sp.frameCount == 0) {            // the entry call (param_1 != 0)
        gameresult::getCreditPlayEnter();
        return false;
    }
    switch (gameresult::getCreditPlay(true, state.save.options.autosave_enabled)) {
        case gameresult::PlayResult::Running:
            return false;
        case gameresult::PlayResult::SaveLoad:
            sp.current = SubProcId::SaveLoadChoice;
            sp.frameCount = 0;
            return false;
        case gameresult::PlayResult::OpenMenu:
            break;
    }
    menuMenuOpenTarget(menu, sp.requestedMenuId);   // MMenu_Open(menuwk[0]): the menu the run started from
    return true;
}

// ── SubProc 1: disp_play — display/sound options screen (decompiled 0x1eff88) ──
// init: soundDispAdjust(callbacks); dispAdjust(1,0); entryMenuPadPut(0xf).
// step: while dispAdjust(0,0) != 0 (screen still adjusting) stay; when it
// reports done, cancel the pad prompt and open menu 5 (Display).
inline bool subProcDispPlay(MenuSubProcState& sp, MenuState& menu, GameState&) {
    if (!sp.frameCount) {
        // init frame: soundDispAdjust(0x1efde5, 0x1efddd) — display-adjust
        // callbacks; dispAdjust(1,0) starts the adjust screen; the pad prompt
        // entry (entryMenuPadPut(0xf)) is a UI-only hint (ps2-sdk class).
        sp.dispAdjustDone = 0;
        return false;
    }
    if (!sp.dispAdjustDone) {
        // dispAdjust(0,0) != 0 while the screen runs; the clean-room has no
        // durable adjust state, so a single posted frame stands in for it.
        sp.dispAdjustDone = 1;
        return false;
    }
    sp.requestedMenuId = 5;  // MMenu_Open(5) — Display menu
    menuMenuOpenTarget(menu, 5);
    return true;
}

// ── SubProc 6: title_play — title/attract entry (decompiled 0x1efed0) ──
// init: initTitle(); step: procTitle() until the title-manager reports done
// (state 11 = transition to menu), then open menu 0 (or DebugStartLine+10).
inline bool subProcTitlePlay(MenuSubProcState& sp, MenuState& menu, GameState& state) {
    if (!sp.frameCount) {
        initTitle();           // 0x1f1661
        sp.titleFlowState = 1;  // state 1 = init
        sp.titleFlowTimer = 0;
        return false;
    }
    // Title states (table 0x42c5d8): 1 init, 6 attract, 7 title, 8 push-start
    // wait (3000-frame timeout -> 10 attract), 9 decide (60 frames), 11
    // transition-to-menu. procTitle() returns 1 only at state 11.
    ++sp.titleFlowTimer;
    if (sp.titleFlowState < 7) {
        sp.titleFlowState = 7;  // fast-path to the title screen (no movie data)
        sp.titleFlowTimer = 0;
        return false;
    }
    if (sp.titleFlowState == 7) {
        if ((getMenuKey(0) & 0x800u) != 0) {  // push-start decision
            sp.titleFlowState = 9;
            sp.titleFlowTimer = 0;
        } else if (sp.titleFlowTimer >= 3000) {  // wait timeout -> attract
            sp.titleFlowState = 10;
            sp.titleFlowTimer = 0;
        }
        return false;
    }
    if (sp.titleFlowState == 9) {
        if (sp.titleFlowTimer >= 60) sp.titleFlowState = 11;  // decide done
        return false;
    }
    if (sp.titleFlowState == 10) {  // returned to attract -> back to title
        sp.titleFlowState = 7;
        sp.titleFlowTimer = 0;
        return false;
    }
    // state 11: procTitle() == 1
    const int menuId = state.debugStartLine ? state.debugStartLine + 10 : 0;
    sp.requestedMenuId = menuId;
    menuMenuOpenTarget(menu, menuId);
    return true;
}

// ── SubProc 7: totitle_fadeout — fade back to title (decompiled 0x1efea8) ──
// init: initToTitle() (toTitleFlag = 0); step: procToTitle() until the
// 0x78-frame counter elapses, then menu_setNextProc(-6) and finish.
inline bool subProcToTitleFadeout(MenuSubProcState& sp, MenuState&, GameState&) {
    if (!sp.frameCount) {
        initToTitle();  // 0x1f15c1 — toTitleFlag = 0
        return false;
    }
    if (!procToTitle()) return false;  // 0x1f15d1 — titlemanS2 > 0x78 gate
    menu_setNextProc(-6);              // 0x1ef5d9
    return true;
}

// ── SubProc 8/9/10/15: train-gallery browser ring (decompiled) ──
// introduction_train (0x1f06a4): the museum hub. When the intro browser
// closes (state 8), the choice field ([0xf]) routes: 1 -> PhotoMenu (SubProc
// 9) or MovieMenu (0xe) chosen by menuwk+0xa; 2 -> ModelMenu (SubProc 10);
// 0 -> MMenu_Open(1) (cancel to main menu).
inline bool subProcIntroductionTrain(MenuSubProcState& sp, MenuState& menu, GameState&) {
    if (!sp.frameCount) {
        inIntroMenu();  // browser opens (introStates low word 1)
        sp.galleryState = 0;
        return false;
    }
    if (sp.galleryState != 8) return false;  // browser still open
    outIntroMenu();
    if (sp.galleryChoice == 1) {
        // SubProc = (menuwk+0xa == 0) ? 9 : 0xe — photo vs movie
        sp.current = sp.galleryWkA == 0 ? SubProcId::PhotoTrain : SubProcId::MoviePlay;
        sp.frameCount = 0;
        onBgWord();
        _com_autobgpic_menu();
        return false;
    }
    if (sp.galleryChoice == 2) {
        sp.current = SubProcId::ModelTrain;
        sp.frameCount = 0;
        return false;
    }
    sp.requestedMenuId = 1;  // MMenu_Open(1)
    menuMenuOpenTarget(menu, 1);
    return true;
}

// photo_train (0x1f0490): when the photo browser closes (state 8): choice
// [3] = 1 -> intro (SubProc 8); 2 -> model (SubProc 10); 0 -> MMenu_Open(1).
inline bool subProcPhotoTrain(MenuSubProcState& sp, MenuState& menu, GameState&) {
    if (!sp.frameCount) {
        inPhotoMenu();
        sp.galleryState = 0;
        return false;
    }
    if (sp.galleryState != 8) return false;
    outPhotoMenu();
    if (sp.galleryChoice == 1) {
        sp.current = SubProcId::IntroductionTrain;
        sp.frameCount = 0;
        onBgWord();
        _com_autobgpic_menu();
        return false;
    }
    if (sp.galleryChoice == 2) {
        sp.current = SubProcId::ModelTrain;
        sp.frameCount = 0;
        return false;
    }
    sp.requestedMenuId = 1;
    menuMenuOpenTarget(menu, 1);
    return true;
}

// model_train (0x1f03fc): mirror of photo_train — choice 1 -> intro,
// 2 -> photo.
inline bool subProcModelTrain(MenuSubProcState& sp, MenuState& menu, GameState&) {
    if (!sp.frameCount) {
        inModelMenu();
        sp.galleryState = 0;
        return false;
    }
    if (sp.galleryState != 8) return false;
    outModelMenu();
    if (sp.galleryChoice == 1) {
        sp.current = SubProcId::IntroductionTrain;
        sp.frameCount = 0;
        onBgWord();
        _com_autobgpic_menu();
        return false;
    }
    if (sp.galleryChoice == 2) {
        sp.current = SubProcId::PhotoTrain;
        sp.frameCount = 0;
        return false;
    }
    sp.requestedMenuId = 1;
    menuMenuOpenTarget(menu, 1);
    return true;
}

// movie_play (0x1f00c4, table entry 14): when the movie plays to its end
// state (movieStates[0] == 2), return to the intro hub (SubProc 8).
inline bool subProcMoviePlay(MenuSubProcState& sp, MenuState& menu, GameState& state) {
    if (!sp.frameCount) {
        inMovieMenu();
        sp.galleryState = 0;
        return false;
    }
    if (sp.galleryState != 2) return false;  // movie still running
    outMovieMenu();
    onBgWord();
    _com_autobgpic_menu();
    state.moviestateWord = 0;  // reset per decompile (*movie_states = 0)
    (void)menu;
    sp.current = SubProcId::IntroductionTrain;
    sp.frameCount = 0;
    return false;
}

// ── SubProc 11: item_choice — item/loot selection (decompiled 0x1f0524) ──
// cm (0x6dcb78) = the square menu's _choicemenu*: [0] = its state (3 active,
// 4 closing after the decide), [1] = cursor (the item), [3] = latched. State 3
// + the cancel key -> loot_play(1); state 4 latched -> setItem(0, item) then
// item_choice2(1); state 4 not latched -> loot_play(1) (no item).
inline bool subProcItemChoice(MenuSubProcState& sp, MenuState&, GameState&) {
    if (!sp.frameCount) {
        if (sp.itemInitFlg == 0) {
            entryExplainMsg(6);  // entryExplainMsg(6) per decompile init
            sp.itemInitFlg = 1;
        }
        sp.itemCursor = 0;
        return false;
    }
    if (sp.itemCursor == 3) {  // back option
        if ((sp.menuKeyBit6 & 0x40) == 0) return false;  // decide key latched
        menuSe(3);
        // mn_outSquareMenu(0); SubProc = 5; loot_play(1)
        sp.current = SubProcId::LootPlay;
        sp.frameCount = 0;
        return false;
    }
    if (sp.itemCursor == 4) {  // confirm option
        if (sp.itemGate != 1) {  // diagram gate not usable -> straight to loot
            sp.current = SubProcId::LootPlay;
            sp.frameCount = 0;
            return false;
        }
        setItem(0, sp.itemIndex);  // setItem(0, cm[1]) — slot A
        sp.current = SubProcId::ItemChoice2;
        sp.frameCount = 0;
        return false;
    }
    return false;  // still choosing
}

// ── SubProc 12: player_choice — continue/save-slot flow (decompiled
// 0x1f0894). The cnt_flg state machine (0x6dcb80) walks: 0 circle menu (3 =
// back -> loot_play with result -5; 4 = confirm -> slot copy + GameGo or
// two-player square menus), 1..4 = player/slot picker, 5 = final
// Get_CopyGameStates(3) + isdencon gate (GameGo or exam_play). ──
inline bool subProcPlayerChoice(MenuSubProcState& sp, MenuState& menu, GameState& state) {
    if (sp.playerPhase == 0) {
        if (!sp.frameCount) {
            entryExplainMsg(0xc);
            return false;
        }
        if (sp.playerCircleCursor == 3) {  // back
            if ((sp.menuKeyBit6 & 0x40) == 0) return false;
            menuSe(3);
            sp.result = -5;  // DAT_006dca6c = 0xfffffffb
            sp.current = SubProcId::LootPlay;
            sp.frameCount = 0;
            return false;
        }
        if (sp.playerCircleCursor == 4) {  // confirm
            if (sp.playerGate != 1) return false;  // cm_fast[3] == 1 gate
            if (sp.playerSlot == 0) {  // single player slot
                Get_CopyGameStates(2);
                sp.playerPhase = 0;
                gameGo(menu, state);
                return true;
            }
            Get_CopyGameStates(sp.playerSlot + 2);
            sp.playerPhase = 1;  // two-player square-menu stage
            sp.frameCount = 0;
            return false;
        }
        return false;
    }
    if (sp.playerPhase == 1) {
        if (!sp.frameCount) {
            entryExplainMsg(0xc);
        }
        if (++sp.playerTimer > 2) {  // timer gate per decompile state 2/3
            sp.playerPhase = 3;
            sp.playerTimer = 0;
        }
        return false;
    }
    if (sp.playerPhase == 3) {
        // Choice stage: confirm A selects con_player; both A and B set -> 5.
        if (sp.playerCmA == 1) {
            sp.conPlayer = sp.playerCmB;  // con_player = cm[+4]
            if (sp.playerCmState[1] == 1) {
                sp.playerPhase = 5;
                sp.playerTimer = 0;
            } else {
                sp.playerCmState[0] = 1;
                sp.playerCmA = 0;
            }
        } else if (sp.playerCmB != 0 && sp.playerCmState[1] == 1) {
            sp.playerCmState[1] = 1;
            sp.playerCmB = 0;
            if (sp.playerCmState[0] == 1) {
                sp.playerPhase = 5;
                sp.playerTimer = 0;
            }
        }
        if (++sp.playerTimer > 100) {  // state-3 timeout -> circle again
            sp.playerPhase = 0;
            sp.playerTimer = 0;
        }
        return false;
    }
    // phase 5: final slot copy + isdencon gate
    if (!sp.frameCount) {
        Get_CopyGameStates(3);
        // gameStatus[4] = !con_player (1 when no controller picked)
    }
    const int isdencon = menu.controllerType;
    if (isdencon == 0) {
        sp.playerPhase = 0;
        gameGo(menu, state);
        return true;
    }
    if (isdencon >= 1 && isdencon < 5) {
        if (sp.conPlayer != 0) {
            sp.playerPhase = 0;
            gameGo(menu, state);
            return true;
        }
        sp.current = SubProcId::ExamPlay;  // exam_play(1)
        sp.frameCount = 0;
        return false;
    }
    return false;
}

// ── MMenu_Open target helper ──
// Records the requested menu id (1 = main menu, 5 = display, 0/10+ =
// title/line-select) onto the clean-room MenuState per BLOCK_C's menuinfo
// table; the playable menu flow consumes it.
inline void menuMenuOpenTarget(MenuState& menu, int menuId) {
    switch (menuId) {
        case 0:   menu.menuInfo = MenuInfo::TopMenu; break;        // TOP
        case 1:   menu.menuInfo = MenuInfo::TopMenu; break;        // main menu
        case 5:   menu.menuInfo = MenuInfo::Options; break;        // Display
        case 10:  menu.menuInfo = MenuInfo::Replay; break;         // Continue
        default:  menu.menuInfo = MenuInfo::RouteSelect; break;    // lines 11-14
    }
}

// ── menu_subProc_real dispatch (BLOCK_C_MENU.md) ──
// callMode == 1: set SubProc = target, run its init/first frame.
// callMode == 0: run the current SubProc's handler for this frame.
// Returns the handler's result (0 = still running, 1 = complete).
inline int menuSubProcReal(MenuSubProcState& sp, MenuState& menu, GameState& state,
                            int callMode, SubProcId target = SubProcId::None) {
    if (callMode == 1) {
        sp.current = target;
        sp.frameCount = 0;
    }

    bool done;
    switch (sp.current) {
        case SubProcId::DispPlay:         done = subProcDispPlay(sp, menu, state); break;
        case SubProcId::DefaultChoice:    done = subProcDefaultChoice(sp, menu, state); break;
        case SubProcId::TrainBuyQChoice:  done = subProcTrainBuyQChoice(sp, menu, state); break;
        case SubProcId::TrainBuyChoice:   done = subProcTrainBuyChoice(sp, menu, state); break;
        case SubProcId::LootPlay:         done = subProcLootPlay(sp, menu, state); break;
        case SubProcId::TitlePlay:        done = subProcTitlePlay(sp, menu, state); break;
        case SubProcId::ToTitleFadeout:   done = subProcToTitleFadeout(sp, menu, state); break;
        case SubProcId::IntroductionTrain: done = subProcIntroductionTrain(sp, menu, state); break;
        case SubProcId::PhotoTrain:       done = subProcPhotoTrain(sp, menu, state); break;
        case SubProcId::ModelTrain:       done = subProcModelTrain(sp, menu, state); break;
        case SubProcId::ItemChoice:       done = subProcItemChoice(sp, menu, state); break;
        case SubProcId::PlayerChoice:     done = subProcPlayerChoice(sp, menu, state); break;
        case SubProcId::ExamPlay:         done = subProcExamPlay(sp, menu, state); break;
        case SubProcId::MoviePlay:        done = subProcMoviePlay(sp, menu, state); break;
        case SubProcId::SaveLoadChoice:   done = subProcSaveLoadChoice(sp, menu, state); break;
        case SubProcId::ItemChoice2:      done = subProcItemChoice2(sp, menu, state); break;
        case SubProcId::ReplayChoice:     done = subProcReplayChoice(sp, menu, state); break;
        case SubProcId::GMenuOpenPlay:    done = subProcGMenuOpenPlay(sp, menu, state); break;
        case SubProcId::GetCreditPlay:    done = subProcGetCreditPlay(sp, menu, state); break;
        case SubProcId::None:             done = true; break;
        default:                          done = true; break;  // unreachable; table is closed
    }
    sp.frameCount++;
    return done ? 1 : 0;
}

}  // namespace dgf
