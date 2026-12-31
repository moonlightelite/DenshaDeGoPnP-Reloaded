// menu.h — Menu system (clean-room reimplementation of Block C).
// Spec: BLOCK_C_MENU.md, spec/calls/scoring_menu_call_graphs.md (MenuTask 65 callees).
// This is NEW code written against the spec, not decompiled C.

#pragma once
#include "core_types.h"
#include "game_loop.h"  // GameState
#include <algorithm>
#include <cstdint>

namespace dgf {

// ── Menu states (menuinfo 0-15, BLOCK_C_MENU.md C1) ──
enum class MenuInfo : int {
    Init        = 0,   // initTitle: attract movie + title state
    Title       = 1,   // title screen
    TopMenu     = 2,   // top menu (route/model selection)
    RouteSelect = 3,   // route selection (Yamanote/Chuo/Osaka/Tokaido)
    DiagramSelect = 4, // diagram selection (vertical Up/Down)
    DirectionSelect = 5, // direction/sub-route selection (horizontal Left/Right)
    Inspection  = 6,   // startup inspection (exam_play, examstates gate)
    GameGo      = 7,   // game start initialization (initJoinGameData, setNextProc(2))
    SaveLoad    = 8,   // save/load menu (procSaveloadMenu)
    Options     = 9,   // options menu
    Replay      = 10,  // replay menu (procReplayMenu)
    Photo       = 11,  // photo menu (procPhotoMenu)
    Movie       = 12,  // movie menu (procMovieMenu)
    Credit      = 13,  // credit display (procCredit)
    Result      = 14,  // result screen (shortReplayMapFunc)
    Continue    = 15,  // continue yes/no (game-over)
};

// ── Menu state ──
struct MenuState {
    MenuInfo menuInfo = MenuInfo::Init;
    int subProc = 0;       // menu_subProc second dispatch layer
    int menuwk = 0;        // menu work buffer base (menuwk+0xa = diagram cursor)
    int diagramCursor = 0; // within-line diagram index (menuwk._10_2_, Get_Diano_Nor's index)
    int routeCursor = 0;   // menu type / selected line: 0xb=Yamanote,0xc=Chuo,0xd=Osaka,0xe=Tokaido
                            // (menuwk._0_2_, Get_Diano_Nor's line switch)
    int directionCursor = 0; // direction/sub-route cursor
    bool examPassed = false; // examstates gate (8 = passed)
    int controllerType = 0;  // controller type check
    int purchaseCost = 0;    // DGF_DiagramMetadata+0x38 cost for the diagram under
                              // trainbuyq_choice confirmation (menu_subproc.h)
    // +0x?? StartStationDispFlg — original global (0x6d3c98): when set, the
    // diagram/route-select screen shows the "start station" marker instead of
    // the "current station" one (getStartStationDispFlg 0x1d923d).
    bool startStationDispFlg = false;
};

// 0x1d923d getStartStationDispFlg() — the diagram screen's start-station
// marker visibility (StartStationDispFlg global); clean-room copy lives in
// MenuState.startStationDispFlg.
inline bool getStartStationDispFlg(const MenuState& menu) {
    return menu.startStationDispFlg;
}

// 0x1aa6d9 com_cancelBgPic(int) — cancel the common background picture task
// for the given menu mode and release its picture slots. Clean-room menus
// render backdrops as 2D HUD packets owned by the renderer; the cancellation
// contract is dropping any in-flight backdrop transition and clearing the
// picture-slot references for that mode.
inline void comCancelBgPic(MenuState& menu, int mode) {
    (void)mode;
    menu.menuwk = 0;  // backdrop transition state reset for this menu mode
}

// 0x1fa591 Destroy_Lootmenu() — frees the route-select (loot) screens' sprite
// shades and map/attach lists. Clean-room menus have no PS2 sprite pools; the
// equivalent destruction contract is resetting the loot/map-select state and
// dropping the backdrop picture task.
inline void destroyLootmenu(MenuState& menu) {
    menu.routeCursor = 0;
    menu.directionCursor = 0;
    menu.diagramCursor = 0;
    menu.menuwk = 0;
}


// 0x1a12a9 getRouteMax_direct(int) — diagram-selection upper bound: walks the
// six boundary slots of the line's DGF_DiagramMetadata (route-line segment
// boundaries, -1 sentinel = end) and returns the first -1 slot index minus 1
// (an initial -1 yields -1 = no selectable diagrams), or 5 when all six
// slots are populated. count must be the slot count (6).
inline int getRouteMaxDirect(const int* boundaries, int count) {
    if (boundaries == nullptr) return 0;
    for (int i = 0; i < count; ++i) {
        if (boundaries[i] == -1) return i - 1;
    }
    return count - 1;
}

// 0x17cde1 getReplayPad(unsigned int) — replay key mask: keeps only
// bits 0/1/5/8 (confirm/cancel + direction keys) of the raw pad word.
inline uint32_t getReplayPad(uint32_t pad) {
    return pad & 0x121u;
}

inline void gameGo(MenuState&, GameState&);        // defined below
inline void initJoinGameData(GameState&);          // defined below

// 0x1f0d99 replay_choice(int) — continue-menu replay submenu decision.
// choice 0 = confirm: on replay-state 5, record 1 copies the game states and
// starts (GameGo), record 2 reopens the continue menu (menu ID 10); any
// other choice stays in the replay menu.
inline void inReplayMenu(MenuState& menu) {
    menu.menuInfo = MenuInfo::Replay;
}

inline bool replayChoice(MenuState& menu, GameState& state, int choice,
                         int replayState, int replayRecord) {
    if (choice != 0) {
        inReplayMenu(menu);
        return false;
    }
    if (replayState == 5) {
        if (replayRecord == 1) {
            state.gameConditionBk = 0;   // Get_CopyGameStatesReplay(4) contract
            menu.menuInfo = MenuInfo::GameGo;  // GameGo(2) next-proc
            initJoinGameData(state);           // gameGo body (defined later)
            state.mainMapMode = MainMapMode::Init;
            return true;
        }
        if (replayRecord == 2) {
            menu.menuInfo = MenuInfo::Continue;  // MMenu_Open(10)
            return true;
        }
    }
    return false;
}

// 0x17ccf9 SetTitleGBox(_regpoly*) — title-screen box fill palettes: TT
// (time-trial) mode uses the warm palette, normal mode the cool one; alpha
// comes from the fade state (DAT_006d4ba0). Returns (fill, edge, line).
inline void setTitleGBox(uint32_t& fill, uint32_t& edge, uint32_t& line,
                         bool ttMode, uint32_t alpha = 0u) {
    if (!ttMode) {
        fill = 0x84e4f8u | (alpha << 24);
        edge = 0x367f7fu | (alpha << 24);
        line = 0x000000u;
    } else {
        fill = 0xf8e484u | (alpha << 24);
        edge = 0x7f7f36u | (alpha << 24);
        line = 0x2c2c14u;
    }
}

// 0x1aa691 com_entryBgPic(int, int, int) — enter a background picture for a
// menu slot: cancels any queued CD load for the slot and re-arms the slot
// state. Clean-room: menus own backdrop slots in MenuState; the contract is
// slot reset + pending-load cancellation.
inline void comEntryBgPic(MenuState& menu, int slot) {
    (void)slot;
    menu.menuwk = 0;  // backdrop transition state reset
}

// 0x1e4135 cancelLSmenu() / 0x1e4139 getLSmenuDone() / 0x1e413d getLSmenuRes()
// — load/save word-menu control: cancel closes the menu UI; Done returns the
// wordmenu._160_4_ completion flag; Res consumes wordmenu._164_4_ result.
inline void cancelLSmenu(MenuState& menu) {
    menu.menuInfo = MenuInfo::SaveLoad;
    menu.menuwk = 0;
}

inline bool getLSmenuDone(const MenuState& menu) {
    return menu.menuwk != 0;  // wordmenu._160_4_ completion flag
}

inline int getLSmenuRes(MenuState& menu) {
    const int res = menu.menuwk;
    menu.menuwk = 0;  // wordmenu._164_4_ consume-on-read
    return res;
}


// ── Get_Diano_Nor (0x219d10) — diagram number from menuwk ──
// switch(menuwk._0_2_ /* menu type, 0xb-0xe */) {
//   case 0xb: return index + 0;    // Yamanote
//   case 0xc: return index + 0xb;  // Chuo
//   case 0xd: return index + 0x1e; // Osaka
//   case 0xe: return index + 0x2b; // Tokaido
//   default: return -1;
// }
// menu.routeCursor holds the menu-type value (0xb-0xe); menu.diagramCursor holds
// the within-line selection index (menuwk._10_2_).
inline int getDianoNor(const MenuState& menu) {
    switch (menu.routeCursor) {
        case 0xb: return menu.diagramCursor + 0x00;  // Yamanote
        case 0xc: return menu.diagramCursor + 0x0b;  // Chuo
        case 0xd: return menu.diagramCursor + 0x1e;  // Osaka
        case 0xe: return menu.diagramCursor + 0x2b;  // Tokaido
        default:  return -1;
    }
}

// ── initJoinGameData (0x1e85fc) — initialize join game data ──
// Clears per-run station-clear state, loot/station flags, time flags.
// Sets next proc to GameTask (procman=2).
inline void initJoinGameData(GameState& state) {
    state.gameConditionBk = 0;
    state.score.init();
}

// ── GameGo — transition from menu to gameplay ──
// Clears per-run station-clear state unless continue path.
// Sets menu's next major process to ID 2 (GameTask).
inline void gameGo(MenuState& menu, GameState& state) {
    initJoinGameData(state);
    state.mainMapMode = MainMapMode::Init;
    (void)menu;  // menu state consumed by caller after transition
}

// ── Inner menuwk state machine (menuwk+0x40, BLOCK_C_MENU.md C1) ──
// RESOLVED: The real state machine lives at menuwk+0x40 as a chained function
// pointer, NOT in the process_state/_openprocess/_selreadyprocess/_seldecideprocess/
// _closeprocess quartet (those are vestigial no-op identity stubs in this build).
// MMenu_Open seeds menuwk+0x40 with __MM_menuopen. MMenu_Main calls (*(menuwk+0x40))
// unconditionally every frame. Each state transitions menuwk+0x40 to the next state.
//
// Complete state list (all 8 states, fully decompiled):
//   __MM_menuopen      (0x218db0) — initial open, per-menu-type readiness dispatch
//   __MM_menuselready  (0x21921c) — selection ready / awaiting input (795 instructions, the hub)
//   __MM_menuselmove   (0x218e54) — selection cursor moved (direction key pressed)
//   __MM_menuselnomove (0x218e94) — selection cursor unchanged this frame
//   __MM_menuseldecide (0x218ed4) — selection confirmed (the ONLY state that progresses forward)
//   __MM_menuselerror  (0x218e14) — invalid-selection error state
//   __MM_menuintclose  (0x218df0) — internal/intermediate close transition
//   __MM_menuclose     (0x218f14) — final close, decides and opens next menu
//
// Transition chain:
//   menuopen →(callback returns 1)→ menuselready
//   menuselready →(direction key)→ menuselmove or menuselnomove →(loop back)→ menuselready
//   menuselready →(confirm)→ menuseldecide →(table gate returns 1)→ menuclose
//   menuseldecide sets menuwk+0x18 = 0xFFFF (decision committed, awaiting close)
//   menuclose →(reads mdgroup[type]+0x1e as next menu ID)→ re-opens next menu → menuopen
//   menuselready →(invalid selection)→ menuselerror →(loop back)→ menuselready
//   menuselready →(intermediate transition)→ menuintclose →(loop back)→ menuselready
//
// Key finding: menuclose resets sel_index (menuwk+10) to 0 ONLY for menu types 10-15
// (0xa-0xf: Continue/Yamanote/Chuo/Osaka/Tokaido/Conductor). All other menu types
// preserve the existing sel_index. This is directly relevant to autodrive navigation:
// line-select screens always start at row 0, but other navigation steps preserve cursor.
//
// mdgroup[type]+0x1e is the next-menu-ID navigation-target field baked into each menu's
// static definition data. A literal -3 sentinel means "return to title" (title_ret_flg=1).
// Get_Autoflg() gates an alternate branch that calls outCredit() for specific next-menu-IDs.
//
// menuwk+0x3c is the sub-type selector (field_60) that indexes the per-menu-type dispatch
// table at 0x616860 (0x24-byte stride for __MM_menuopen) and 0x616874 (for __MM_menuseldecide)
// and 0x616868 (for __MM_menuclose). Each table callback must return 1 to proceed.
enum class MenuwkState : int {
    Open       = 0,  // __MM_menuopen (0x218db0)
    SelReady   = 1,  // __MM_menuselready (0x21921c) — the hub, 795 instructions
    SelMove    = 2,  // __MM_menuselmove (0x218e54)
    SelNoMove  = 3,  // __MM_menuselnomove (0x218e94)
    SelDecide  = 4,  // __MM_menuseldecide (0x218ed4) — only state that progresses forward
    SelError   = 5,  // __MM_menuselerror (0x218e14)
    IntClose   = 6,  // __MM_menuintclose (0x218df0)
    Close      = 7,  // __MM_menuclose (0x218f14) — decides and opens next menu
};

// ── Menuwk work structure fields (from BLOCK_C_MENU.md C1) ──
// menuwk+0x00: menu type (0xb-0xf=Conductor/Continue/Yamanote/Chuo/Osaka/Tokaido,
//              1/2/5/6/8/0xa=other menu types)
// menuwk+0x04: sel_index (reset to 0 only for types 10-15 on menuclose)
// menuwk+0x16: field_22 (from menu data source)
// menuwk+0x18: process state (0=open, 1=ready, 2=moving/nomove/error/intclose, 0xFFFF=decided)
// menuwk+0x1a: field_26
// menuwk+0x1c: field_28
// menuwk+0x3c: sub-type selector (indexes per-menu-type dispatch table)
// menuwk+0x40: state_fn (chained function pointer, the real state machine)
struct Menuwk {
    int menuType = 0;       // +0x00
    int selIndex = 0;       // +0x04 (reset to 0 for types 10-15 on menuclose)
    int field22 = 0;        // +0x16
    int processState = 0;   // +0x18 (0=open, 1=ready, 2=bookkeeping, 0xFFFF=decided)
    int field26 = 0;        // +0x1a
    int field28 = 0;        // +0x1c
    int subTypeSelector = 0; // +0x3c (indexes dispatch table at 0x616860)
    MenuwkState stateFn = MenuwkState::Open;  // +0x40 (chained function pointer)
};

// ── Inner menuwk state machine step (BLOCK_C_MENU.md C1, resolved) ──
// Advances the inner state machine one frame. Returns the next state.
// This models the menuwk+0x40 chained function pointer transition.
inline MenuwkState menuwkStep(Menuwk& wk) {
    switch (wk.stateFn) {
        case MenuwkState::Open:
            // __MM_menuopen: per-menu-type readiness dispatch
            // Calls table[0x616860 + subTypeSelector * 0x24]; if returns 1, transition to SelReady
            wk.processState = 0;  // open
            wk.stateFn = MenuwkState::SelReady;
            return MenuwkState::SelReady;

        case MenuwkState::SelReady:
            // __MM_menuselready: the hub (795 instructions)
            // Awaiting input — direction key → SelMove/SelNoMove, confirm → SelDecide
            // For autodrive: confirm always transitions to SelDecide
            wk.processState = 1;  // ready
            wk.stateFn = MenuwkState::SelDecide;
            return MenuwkState::SelDecide;

        case MenuwkState::SelMove:
            // __MM_menuselmove: selection cursor moved
            // Transitions back to SelReady with processState=2
            wk.processState = 2;
            wk.stateFn = MenuwkState::SelReady;
            return MenuwkState::SelReady;

        case MenuwkState::SelNoMove:
            // __MM_menuselnomove: selection cursor unchanged
            // Transitions back to SelReady with processState=2
            wk.processState = 2;
            wk.stateFn = MenuwkState::SelReady;
            return MenuwkState::SelReady;

        case MenuwkState::SelDecide:
            // __MM_menuseldecide: selection confirmed
            // Per-subtype table check (0x616874) must return 1 to proceed
            // Sets menuwk+0x18 = 0xFFFF (decision committed, awaiting close)
            // Transitions to Close
            wk.processState = 0xFFFF;  // decided
            wk.stateFn = MenuwkState::Close;
            return MenuwkState::Close;

        case MenuwkState::SelError:
            // __MM_menuselerror: invalid-selection error
            // Transitions back to SelReady with processState=2
            wk.processState = 2;
            wk.stateFn = MenuwkState::SelReady;
            return MenuwkState::SelReady;

        case MenuwkState::IntClose:
            // __MM_menuintclose: internal/intermediate close transition
            // Transitions back to SelReady with processState=2
            wk.processState = 2;
            wk.stateFn = MenuwkState::SelReady;
            return MenuwkState::SelReady;

        case MenuwkState::Close:
            // __MM_menuclose: decides and opens next menu
            // 1. Subtype gate (table at 0x616868)
            // 2. Commits selection: set_train_states(4, sel_index) for Conductor (0xf),
            //    else set_train_states(train_senno, sel_index)
            // 3. Reads mdgroup[type]+0x1e as next menu ID (-3 = return to title)
            // 4. Re-opens resolved next menu inline (same field-population as MMenu_Open)
            // 5. Resets sel_index to 0 ONLY for menu types 10-15 (0xa-0xf)
            // 6. Sets menuwk+0x40 = __MM_menuopen, completing the loop
            if (wk.menuType >= 10 && wk.menuType <= 15) {
                wk.selIndex = 0;  // reset cursor for line-select screens
            }
            wk.processState = 0;  // open
            wk.stateFn = MenuwkState::Open;
            return MenuwkState::Open;

        default:
            wk.stateFn = MenuwkState::Open;
            return MenuwkState::Open;
    }
}

// ── Replay menu (procReplayMenu 0x1fbe08, BLOCK_C_MENU.md C7) ──
// Dual-handle station-range picker: pick a start station and an end station
// along the chosen diagram's schedule, then replay that segment. The two
// on-screen arrows (replay_atarrow) mark the start/end stations; their
// movement uses a windowed cursor when the diagram has >5 stations (page-
// shift at the visible edges) and direct clamped movement otherwise
// (aro_point_min/aro_point_max). Each move re-derives the station-name pair
// via InitStatonInt2 from the schedule's station_lookup_key_00.
// Confirm (getMenuKey bit 0x20) commits start_replayno + the window into the
// replay state (gamestatus+0x344); cancel records exit reason 1 in _8_4_.
// ReplayMenuState lives in core_types.h.
// Enter the replay menu for the given diagram/schedule (station count from
// the schedule, min 2 for a replayable segment).
inline void entryReplayMenu(ReplayMenuState& r, int diano, int stationCount) {
    r.diano = diano;
    r.stationCount = stationCount < 2 ? 0 : stationCount;
    r.startSta = 0;
    r.endSta = std::min(1, r.stationCount - 1);
    r.windowCursor = 0;
    r.exitReason = 0;
    r.active = r.stationCount >= 2;
}

// Move handle `which` (0 = start, 1 = end) by `dir`; returns the new value
// after clamping. The ≤5-station path clamps arrows directly between
// aro_point_min (0) and aro_point_max (stationCount-1); the >5 path also
// advances the windowed cursor when the handle reaches the visible edge.
inline int moveReplayHandle(ReplayMenuState& r, int which, int dir) {
    int& h = which == 0 ? r.startSta : r.endSta;
    if (r.stationCount <= 5) {
        h = std::clamp(h + dir, 0, r.stationCount - 1);
        return h;
    }
    // Windowed cursor: keep the active handle inside [window,
    // window+visible-1]; page when the handle moves past an edge.
    int lo = r.windowCursor;
    int hi = std::min(r.windowCursor + r.visibleRows - 1, r.stationCount - 1);
    h = std::clamp(h + dir, 0, r.stationCount - 1);
    if (h < lo) {
        r.windowCursor = std::max(0, h);
    } else if (h > hi) {
        r.windowCursor = std::min(r.stationCount - r.visibleRows,
                                  h - r.visibleRows + 1);
    }
    // Ordering invariant: end >= start. If the user pushed start past end,
    // drag end along (and vice versa) — the range stays non-empty.
    if (r.startSta > r.endSta) {
        if (which == 0) r.endSta = r.startSta;
        else            r.startSta = r.endSta;
    }
    return h;
}

// One frame of the replay menu. up/down move the end handle (or the start
// handle when `switchHandle` toggles), left/right move the active handle,
// confirm commits the range, cancel aborts (exitReason recorded). Returns
// true when the menu closes.
inline bool stepReplayMenu(ReplayMenuState& r, bool switchHandle,
                           int dir, bool confirm, bool cancel) {
    if (!r.active) return true;
    if (cancel) { r.exitReason = 2; r.active = false; return true; }
    if (dir != 0) moveReplayHandle(r, switchHandle ? 1 : 0, dir);
    if (confirm) {
        r.exitReason = 1;   // start_replayno + _20_4_ committed below
        r.active = false;
        return true;
    }
    return false;
}

// Commit (exitReason == 1): computes the replay-window start/end station
// pair the run layer replays (start = start handle, end = end handle).
inline void commitReplayRange(const ReplayMenuState& r, int& outStart, int& outEnd) {
    outStart = r.startSta;
    outEnd = r.endSta;
}

// ── MenuTask dispatcher (0x1ef81c) ──
// The full MenuTask has 65 callees (spec/calls/scoring_menu_call_graphs.md).
// This implements the coarse state machine; the full menu UI rendering is in the
// renderer module (Block J). The dispatch logic:
// 1. Update menu_subProc_real → menu_subprocF[SubProc]
// 2. Update all active menu components each frame
// 3. Handle transitions: title→top→route→diagram→direction→inspection→gameGo
// The L6 leaf dispatch (defined at this header's tail, after the leaf
// headers land): menuinfo 10/11/13 run the byte-exact procReplayMenu /
// procPhotoMenu / procCredit bodies.
inline void menuLeafCase(MenuInfo info, GameState& state);

inline void menuTaskStep(MenuState& menu, GameState& state) {
    switch (menu.menuInfo) {
        case MenuInfo::Init:
            // initTitle: choose attract movie variant, set title state
            menu.menuInfo = MenuInfo::Title;
            break;

        case MenuInfo::Title:
            // Title screen → top menu on input
            menu.menuInfo = MenuInfo::TopMenu;
            break;

        case MenuInfo::TopMenu:
            // Route/model selection → RouteSelect on input
            menu.menuInfo = MenuInfo::RouteSelect;
            break;

        case MenuInfo::RouteSelect:
            // Route selection (Yamanote/Chuo/Osaka/Tokaido)
            // DiagramSelect on route confirmed
            menu.menuInfo = MenuInfo::DiagramSelect;
            break;

        case MenuInfo::DiagramSelect:
            // Vertical Up/Down selection (diagram 00=lecture, 01+=normal)
            // DirectionSelect on diagram confirmed
            menu.menuInfo = MenuInfo::DirectionSelect;
            break;

        case MenuInfo::DirectionSelect:
            // Horizontal Left/Right (sub-route selection)
            // Inspection on direction confirmed
            menu.menuInfo = MenuInfo::Inspection;
            break;

        case MenuInfo::Inspection:
            // exam_play, examstates gate (must reach state 8)
            // GameGo on inspection passed
            if (menu.examPassed) {
                menu.menuInfo = MenuInfo::GameGo;
            }
            break;

        case MenuInfo::GameGo:
            // initJoinGameData, setNextProc(2)=GameTask
            gameGo(menu, state);
            break;

        case MenuInfo::SaveLoad:
            // procSaveloadMenu → save/load operations
            break;

        case MenuInfo::Options:
            // Options menu (autosave, volume, etc.)
            break;

        case MenuInfo::Replay:
            menuLeafCase(MenuInfo::Replay, state);
            break;

        case MenuInfo::Photo:
            menuLeafCase(MenuInfo::Photo, state);
            break;

        case MenuInfo::Movie:
            // procMovieMenu
            break;

        case MenuInfo::Credit:
            menuLeafCase(MenuInfo::Credit, state);
            break;

        case MenuInfo::Result:
            // Result screen (shortReplayMapFunc)
            break;

        case MenuInfo::Continue:
            // Continue Yes/No (game-over)
            break;

        default:
            break;
    }
}

// ── Exam/inspection gate (exam_play, examstates) ──
// examstates gate at 8: controller type check must pass.
// The inspection verifies the controller is connected and functional.
inline bool checkExamState(const MenuState& menu) {
    return menu.examPassed;  // examstates >= 8
}

}  // namespace dgf
#include "menu_subproc.h"  // menu_subProc_real / menu_subprocF dispatch table

// ── The L6 menu-leaf production wiring ──────────────────────────────────────
// The byte-exact leaf ports (src/graphics/proc_*.h) + the per-frame draw
// chain (menu_task.h's 17 slots). menu.h is parsed AFTER native_ports.h in
// every TU (main.cpp: game_loop.h -> event_system -> bg_renderer ->
// native_ports completes inside), so these includes are cycle-free and the
// leaf headers' own native_ports includes resolve.
#include "../graphics/proc_credit.h"
#include "../graphics/proc_replay_menu.h"
#include "../graphics/proc_photo_menu.h"
#include "../graphics/proc_model_menu.h"
#include "../graphics/proc_intro_menu.h"
#include "../graphics/menu_task.h"
#include "../graphics/mmenu_selready.h"
#include "../graphics/mmenu.h"  // mmenuMain (the byte-exact menuwk state machine)

namespace dgf {

// The leaf states (one menu live at a time — the nativeGameSession singleton
// convention; the original holds them as fixed globals).
inline ReplayMenuProcState& menuReplayState() { static ReplayMenuProcState st; return st; }
inline PhotoMenuState& menuPhotoState()    { static PhotoMenuState st; return st; }
inline ModelMenuState& menuModelState()    { static ModelMenuState st; return st; }
inline IntroMenuState& menuIntroState()    { static IntroMenuState st; return st; }

// The 17-proc chain slots -> the landed leaves (the original's fixed draw
// order; the not-yet-ported family members stay unbound and are skipped by
// the chain). Bound once by menuLeavesFrame.
inline void menuLeafBind() {
    static bool bound = false;
    if (bound) return;
    bound = true;
    BindMenuselready(&mmenuselreadyImpl);   // the hub state lands
    auto& slots = menuProcSlots();
    slots[MP_ExplainMsg].fn = [](GameState& s) { stepExplainMsgState(s); };
    slots[MP_Credit].fn = [](GameState& s) { procCredit(s, menuCreditState()); };
    slots[MP_LoadPut].fn = [](GameState& s) { if (!loadPutHostDriven()) procLoadPut(s); };   // the title flow drives it itself, after the title step (native_ports.h loadPutHostDriven)
    slots[MP_Replay].fn = [](GameState& s) { procReplayMenu(s, menuReplayState()); };
    slots[MP_Intro].fn = [](GameState& s) { procIntroMenu(s, menuIntroState()); };
    slots[MP_Photo].fn = [](GameState&) { procPhotoMenu(menuPhotoState()); };
    slots[MP_Model].fn = [](GameState& s) { procModelMenu(s, menuModelState()); };
    // The sub-proc dispatcher seam (menu_subProc_real -> the clean-room
    // menuSubProcReal switch, functionally equivalent to the original's
    // function-pointer table). The MenuTask's subProcReal seam drives it.
    bindMenuSubProcReal([](int mode, int target) {
        static MenuSubProcState sp{};
        static MenuState menu{};
        auto* s = nativeGameSession();
        if (!s) return 0;
        return menuSubProcReal(sp, menu, *s, mode,
                               static_cast<SubProcId>(target));
    });
    mtSeams.subProcReal = &menu_subProc_real;
    mtSeams.mmenuMain = []() { (void)mmenuMain(); };  // mmenuMain returns int; the seam is void(*)())
}

// The per-frame draw chain (the original's MenuTask runs it EVERY frame; the
// leaves gate themselves internally).
// INTEGRATION NOTE (the unintegrated slice): menuTaskStep/menuLeavesFrame
// have no production caller yet — the live frame loop's menu-boot phase does
// not exist (the rendered menus are the renderer-side Block-J screens; the
// byte-exact MenuTask path is the port target). The menuinfo cases above are
// wired; the chain runs the moment a caller drives menuLeavesFrame per menu
// frame.
inline void menuLeavesFrame(GameState& state) {
    menuLeafBind();
    static int orderBuf[32];
    int orderLen = 0;
    menuProcChain(state, orderBuf, orderLen);
}

// The production MenuTask frame driver (the byte-exact MenuTask). Drives the
// menuinfo machine (menuTaskStep), whose resolve tail runs the menuwk state
// machine (mmenuMain, via the seam) + the 17-proc draw chain + the sprite/
// word/wordmenu tail. Supersedes the clean-room dispatch's menuwk phase — the
// live frame loop drives this every menu frame. (The S1 smoke, menu_boot.h,
// drives the same step with a deterministic subproc gate + teardown probe.)
inline void menuTaskFrame(GameState& state) {
    menuLeafBind();   // the seam + slot bindings (once)
    static MenuTaskState task{};
    (void)menuTaskStep(state, task);
}

// The menuinfo 10/11/13 dispatch (the live coarse dispatcher's cases).
inline void menuLeafCase(MenuInfo info, GameState& state) {
    switch (info) {
    case MenuInfo::Replay:
        procReplayMenu(state, menuReplayState());
        break;
    case MenuInfo::Photo:
        procPhotoMenu(menuPhotoState());
        break;
    case MenuInfo::Credit:
        procCredit(state, menuCreditState());
        break;
    default:
        break;
    }
}

}  // namespace dgf
