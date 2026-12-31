// menu_flow.h — Playable title/route/diagram/result flow for the vertical slice.
// Boots the game into Title, walks the player through route + diagram selection,
// hands off to the departure sequence, and hosts the game-over/route-complete
// screens. Pure state machine — no rendering (render/menu_overlay.h paints it),
// no input backend (the platform layer converts keys to MenuInput), and NO
// dependency on GameState (the run layer reads .diagramId/.startStationKey and
// resets score on continue itself). Spec: BLOCK_C_MENU.md C1 (MenuInfo
// sequence), schedule.h (diagram tables). NEW code written against the spec.

#pragma once
#include "schedule.h"
#include "route_menu_data.h"  // kMetadata (the DGF_DiagramMetadata rows, +0x38 = the price)
#include "../save/save.h"
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace dgf {

// The cursor of every menu list wraps: __MM_menuselready (0x21921c, Ghidra and Binary Ninja) takes Up on row 0 to sel_index = field_8 - 1 and Down on the last row to 0 (state_a 2 / 1) for every
// menu type whose window holds two or more rows (the TOP, the line lists, the Museum, the Options list), measured on the original (hold mlw, scenario w: the TOP's pointer arrows swing to the last row
// on Up at row 0). DGF_MENU_CURSOR_WRAP=0 restores the clamp at the ends.
inline bool menuCursorWrap() {
    static const bool on = [] { const char* e = std::getenv("DGF_MENU_CURSOR_WRAP"); return !(e && e[0] == '0' && e[1] == '\0'); }();
    return on;
}
// One Up (up == true) or Down step of a list cursor over `count` rows: wraps (menuCursorWrap) or clamps.
inline int menuCursorStep(int cur, int count, bool up) {
    if (count <= 0) return cur;
    if (up) return cur > 0 ? cur - 1 : (menuCursorWrap() && count > 1 ? count - 1 : cur);
    return cur < count - 1 ? cur + 1 : (menuCursorWrap() && count > 1 ? 0 : cur);
}

// End-screen min-show duration (BLOCK_F_SCORE.md, shortReplayMapFunc mode
// 8): the last-station result screen waits for input or 0x2A9 (681) frames;
// the attract auto-confirm uses this as the RouteComplete hold target.
static constexpr int kEndScreenMinFrames = 681;



// G8 sky-animation frame count: the shipped galleries carry 3 animation
// frames per sky (bg_morning/noon/evening/cloudy_1..3) and 2 for night
// (bg_night_1..2 — the _3 entry is absent); the backdrop picker cycles
// them on an idle timer instead of showing a static frame.
inline int skyVariantCount(const char* backdropName) {
    if (backdropName != nullptr &&
        std::strncmp(backdropName, "bg_night", 8) == 0) {
        return 2;
    }
    return 3;
}
// ── The line-list row item code (the ORIG's perflg law) ──
// Tableset_Perflg_Yam 0x2221e0 (and the Chuo/Osaka/Tokaido/Conductor twins):
// availability_state 0/1 → 0 (playable row), 2 → -2 (the price row),
// 3 → -1 (the "?" locked row). __MM_menuselready 0x21932c refuses the decide on
// a -1 row (menuSe(4) + the menuselerror jiggle); MenuTask 0x1ef81c cases
// 0xb-0xe dispatch item != -2 → loot_play, -2 → trainbuyq_choice. -unlockall
// (the diagnostic) reads every row as 0 without touching the card.
inline int diagramRowItem(const SavePayload& save, int diagram, bool unlockAll) {
    if (diagram < 0 || diagram >= 78) return -1;
    if (unlockAll) return 0;
    switch (save.diagrams[diagram].availability_state) {
        case 2:  return -2;
        case 3:  return -1;
        default: return 0;
    }
}

// ── Screens in the playable shell ──
// The flow mirrors the original arcade menu structure (BLOCK_C_MENU.md):
// title → line list (menu types 0 / 11-14) → the route-select page "Normal
// Mode" (loot_play: train model, route map, one chip per route section) →
// the controller start check (exam_play: the type-2 controller at N + EB) →
// the loading display and the departure demo → playing. The line list uses
// LEFT/RIGHT to switch lines and UP/DOWN to pick the diagram row, matching
// the original's menu work semantics (type at +0, selection at +0x0A).
enum class GameScreen : int {
    Title = 0,        // title / press start (menu type 0)
    LineSelect = 1,   // line list: Left/Right switch line, Up/Down rows
    SubChoose = 2,    // the route-select page "Normal Mode" (the original's loot_play / inLootMenu, graphics/loot_menu.h): the train model,
                      // the route map and one chip per route section (sub-track); driven by the host, which reports lootOutcome
    GameOver = 3,     // unused: the game over is the overlay of mainMapMode 6 (graphics/gm_over.h); the value keeps the numbering
    RouteComplete = 4,// final station reached — result
    Playing = 5,      // in the departure sequence or out on the line
    StartCheck = 6,   // controller inspection (exam_play): the route-select page's confirm opens it; N + EB passes it
    Lock = 7,         // route-lock/start-confirm staging screen
    ReplayMenu = 8,   // replay station-range picker (procReplayMenu, C7)
    Options = 9,      // options screen (disp_play, BLOCK_C C1 subproc 1)
    SaveLoad = 10,    // memory-card save/load/erase (procSaveloadMenu, C8)
    Warning = 11,     // boot safety notice (the original's first screen:
                      // 「プレイされる前に」 bright-room / TV-distance warning)
    TopMenu = 12,     // the original's 4-row top menu (運転乗務/車掌乗務/
                      // ミュージアム/オプション) — §24b
    Museum = 13,      // the museum gallery branch (photo screens)
    Result = 14,      // "Get Credit": the menu task's sub-proc 15 (getcredit_play 0x1f05dc, graphics/game_result.h), shown after
                      // a run ends through the game-over "No" or a completed diagram; it then reopens the line menu it came
                      // from (MMenu_Open(menuwk[0])). Driven by the host, not by stepMenuFlow.
};

// ── Platform-provided menu input (edge-triggered per frame) ──
struct MenuInput {
    bool up = false;
    bool down = false;
    bool left = false;
    bool right = false;
    bool confirm = false;  // Enter / A
    bool cancel = false;   // Esc / B
};

// ── Menu flow state (lives in GameState; see game_loop.h) ──
struct MenuFlowState {
    GameScreen screen = GameScreen::Title;
    int routeCursor = 0;        // 0..3 line index (0 = Yamanote, playable)
    int diagramCursor = 0;      // index into the line's diagram list
    int subCursor = 0;          // the chip the route-select page confirmed (game_status+0x340: -1 = the whole route)
    // MenuTask menuinfo 5 after the start check passed (menu_subProc_real returned 1, next process 2): the 120-frame black fade
    // (DAT_006dca64 counts 0 .. 0x78) before the menu is freed and GameTask runs. The host counts it; -1 = not running. The flow
    // ignores the keys while it runs.
    int startCheckFade = -1;
    static constexpr int kStartCheckFadeFrames = 0x78;
    // loot_play(0) 0x1f0bc8, conf == 1: `getIsDencon()` 0 -> GameGo(1) at once (the exit fade, then the run); 1..4 -> exam_play(1), the start
    // check of the master controller. The keyboard is controller type 0 (digital), so only a real master controller (or DGF_START_CHECK=1)
    // sees the start check; the host sets this each frame from getIsDencon(). Default true (the headless flow tests).
    bool startCheckWanted = true;
    bool routeChosen = false;   // the route-select page confirmed (subCursor is dia_status+0x08); false = a start that skipped the page
                                // (the harness paths: the whole diagram, the legacy default route of the intro panel)
    int lootOutcome = 0;        // the route-select page's result, written by the host: 1 = confirmed, 2 = cancelled
    int lootRinfo = 1;          // loot_states+0x18 as of the last confirm of the page (Get_CopyGameStates 0x1f0790 reads it): 1 = "Normal Mode" (the
                                // .data value 0x60b598 and the default of a start that skipped the page), 0 = "Enjoy Mode" (the KEY_S toggle); a
                                // run's Enjoy flag (dia_status+0x20) is (lootRinfo != 1)
    int denySe = 0;             // 1 = the last line-list confirm was refused (the ORIG's menuSe(4) + __MM_menuselerror);
                                // the host plays the deny SE and clears the flag
    // The diagram-select law's inputs (the ORIG reads playerdata + the metadata
    // costs inside the menu task). The host binds the card + the -unlockall
    // diagnostic before the loop; nullptr = the legacy always-selectable flow.
    struct LockView {
        SavePayload* save = nullptr;
        bool unlockAll = false;     // -unlockall: every diagram selectable, the card untouched
    };
    const LockView* lockView = nullptr;
    // Enjoy Mode (loot_play 0x1f0bc8 with the flag 0): the confirmed page goes to SubProc 11 item_choice (0x1f0524, itemStage 1) and SubProc 18
    // item_choice2 (0x1f02f8, itemStage 2) before the run; the screen stays SubChoose (the same menu task state, the BgPic photograph and the
    // title stay). The host (the renderer's item module, graphics/item_choice.h) reports itemOutcome.
    // The priced rows (MenuTask 0x1ef81c cases 0xb .. 0xf, row item -2): the list's decide and close run as for a playable row, then SubProc 3 trainbuyq_choice (0x1f0118: inCredit,
    // mn_inCircleMenu(0 / 2, cost, credits) = the buy question / the not-enough-credits message) and, once it is bought, SubProc 4 trainbuy_choice (0x1f0064: mn_inCircleMenu(1, 0, 0), the
    // start question), loot_play(1) = the route-select page. The host (the renderer's circle menu, graphics/option_default_dialog.h) runs the dialogs and reports buyOutcome.
    // DGF_BUY_FLOW_LEGACY=1: the earlier instant purchase on the list.
    int buyStage = 0;           // 0 = none; 1 = SubProc 3 trainbuyq_choice, 2 = SubProc 4 trainbuy_choice (the SubChoose screen shows the dialog)
    int buyOutcome = 0;         // written by the host: 1 = back to the list (No / not enough credits: MMenu_Open(menuwk)), 2 = trainbuy_choice answered (loot_play(1): the page opens)
    bool buyPending = false;    // the confirm of a priced row is running its decide / close chain: buyStage 1 follows instead of the page
    int buyDiagram = -1;        // the row's diagram id (the cost is its metadata +0x38)
    int buyCost = 0;
    int itemStage = 0;          // 0 = the route-select page, 1 = item_choice (slot A), 2 = item_choice2 (slot B)
    int itemOutcome = 0;        // 1 = item_choice -> item_choice2, 2 = item_choice2 -> item_choice (back), 3 = item_choice -> the page (back),
                                // 4 = item_choice2 -> GameGo(1) (the exit fade), 5 = item_choice2 -> exam_play(1) (the start check)
    bool listCancel = false;      // the list's cancel key plays only the close animation (state_b == 2: no decide flicker), then the parent opens
    bool optPageHostDrives = false; // the host runs the Options sub pages as sprite pages (graphics/option_page.h) and the Default dialog: the flow ignores the keys on them
    bool titleHostDrives = false; // the host runs the title shadow (title_shadow.h) and opens the TOP menu when it is done: the Title case ignores Enter
    bool nativeListAnim = false; // the host's native TOP / Museum / Options list is up: its confirm plays the decide and close animation (lineDecideFrame) first
    // The TOP menu's Escape (parent -3, MenuTask Title_Retflg): after the close animation SubProc 7 totitle_fadeout (0x1efea8) runs procToTitle (0x1f15d0) 121 times
    // (counter 0 .. 0x78: com_cancelBgPic(0), outTitPut and offBgWord at counter 0, a black full-screen box with alpha (counter * 0x80) / 0x78 every call; MenuFree and
    // the title restart in the 121st), per tick of the original's capture (MODE title, cTop_n). Only the host with the native lists plays it (the headless flow goes
    // straight to the title). toTitleFrame = the counter of the call of this tick (-1 = off, -2 = the SubProc switch tick, the first call follows), toTitleShown = the same value for the
    // host to draw it (reset by the host). Ticks after the consuming tick K_p: the close K_p + 1 .. K_p + 20, the SubProc switch K_p + 21, procToTitle K_p + 22 .. K_p + 142.
    static constexpr int kToTitleCalls = 121;
    int toTitleFrame = -1;
    int toTitleShown = -1;
    int titleLead = 0;           // ticks the title task needs for its init states after a return (title_shadow.h kTitleReturnLead), read by the host when the title starts
    int lineDecideFrame = 0;    // the line list's confirm -> page transition: 0 = idle, n >= 1 = the flow steps since the confirm key
                                // (kLineDecideCalls calls of _putmenuseldecide0, then kLineCloseCalls of _putmenuclose0)
    // The original's MMenu_Main chain after the confirm key of a line list (__MM_menuselready sets state_b = 1 and the decide state):
    // __MM_menuseldecide (0x218ed4) calls the gate _putmenuseldecide0 (0x21caac) until it returns 1 at field_28 >= 0x1f (31 calls),
    // __MM_menuclose (0x218f14) calls _putmenuclose0 (0x21e738) until field_28 == 0x14 (20 calls); only then the menu is closed and
    // MenuTask goes on to loot_play (the route-select page). Neither state reads the keys.
    static constexpr int kLineDecideCalls = 31;
    static constexpr int kLineCloseCalls = 20;
    // The page opens the update right after the last close call (measured 2026-10-27, tools/lane/orig_submenu_capture.sh with the per-logic-frame
    // gate, Osaka diagram 36: the frame holding close call 19 (field_28) also holds the page's first update, loot_states+4 = 1): MenuTask's
    // next iteration sees the finished close (field_24 == 0), sets menuinfo 4 and calls menu_subProc_real(1, 5) = inLootMenu, and procLootMenu
    // runs in that same iteration. The 0.7 .. 1.1 s stall seen at the page's counter 3 .. 5 on the RPi5 is the 3D model's creation inside one
    // frame (CPU time, not a wait: the logic does not catch up after it), so there is no wall-clock behaviour to port.
    static constexpr int kLineConfirmToPage = 1 + kLineDecideCalls + kLineCloseCalls + 1;
    // (The Museum list -> gallery page uses the same count: viewers0's timeline rows are the state at the START of tick L, so the state-set row L=1478 is the
    // consuming tick M0 = 1477, the close is done after tick M0 + 51 (row 1529: mgid -1) and the page's first update, intro_states 1 -> 2, is in tick M0 + 52 (row 1530):
    // the port's flow tick K_p is M0, and the gallery's state 2 is reached after tick K_p + 52. An earlier version of this note counted the rows as end-of-tick states
    // and shortened the Museum count by one tick; the per-tick pool dumps of mg_tt (plates, list rows) show the chain is exact with kLineConfirmToPage.)
    int frameCount = 0;       // frames on the current screen (blink/timer)
    bool joinMode = false;      // G7: arming latch read by the host alongside
                                // DiagramSchedule::joinDiagram (the title's
                                // 2P JOIN row of 電車でGO! FINAL is gone —
                                // the Plug&Play original opens the TOP menu
                                // on title accept and has no such row)
    bool diagramStarted = false;// start-check accepted: transitioning to Playing
    int gameOverOutcome = 0;      // endMapFunc (0x1e7adc) request left by the game-over overlay (graphics/gm_over.h):
                                  // 2 = yes (retry from the stage start), 3 = no (result path); the host consumes it
    bool replayRequested = false; // RouteComplete → replay picker → Playing
    bool replayChoice = false;    // RouteComplete: false = title, true = replay
    int runEndFade = 0;       // D2 mode-9 map fade-out clock: 0 = idle,
                              // >0 = frames until the map-mode-4 title.
                              // The end screen stays drawn while it runs.
    static constexpr int kRunEndFadeTotal = 60;  // fadeOutMapFunc: outGameSp
                                                 // → wait 60 → mapFade(1)

    // Replay picker (mirrors ReplayMenuState / procReplayMenu C7): select a
    int replayStartSta = 0;       // replay_atarrow[0]
    int replayEndSta = 1;         // replay_atarrow[1]
    int replayStationCount = 0;   // stops the recorded diagram serves

    // Options (disp_play): row + live value of the current row. Ranges per
    // row: DispX/DispY 0..32 (offset = value - 16), Voice/Autosave 0..1,
    // Bgm/Pcm/Driver/Se/Mytrain 0..20.
    int topCursor = 0;            // TopMenu row (0..3: 運転乗務/車掌乗務/
                                  // ミュージアム/オプション)
    int topDesc = 0;              // 0 = closed; 1..4 = cursor row's open desc
    int museumPage = 0;           // Museum gallery page (0..20 bg screens)
    int museumRow = 0;            // 0 電車紹介 / 1 ムービー閲覧 (§44r)
    bool topConfirmed = false;    // the TOP row's decide / close animation ran out: the branch opens
    bool museumConfirmed = false; // the same for the Museum list
    bool introPageLive = false;   // the host's native gallery page (graphics/intro_menu.h) is up: it reads the keys, the flow does not
    int museumResume = 0;         // 1 = the gallery page opens with the cursor of the last visit (set_introinit_flg stays 1 after a viewer)
    int museumSub = -1;           // -1 = the two-button menu; 0 = intro
                                  // gallery; 1 = movie show
    int optRow = 0;               // OptionRow index (0..4 main branches)
    int optSub = -1;              // -1 = main branch list; 0..4 = sub pages
                                  // (0 Display, 1 Sound, 2 Controller,
                                  //  3 Save/Load, 4 Default initialize)
    int optSubRow = 0;            // row within the sub page
    int optValue = 0;             // live value of the selected row
    bool optionsDirty = false;    // set when a row left/adjust changed a value
    bool optConfirmed = false;           // the decide and close animation of the Options list ran out: open the page (row 4: the Default dialog)
    bool saveloadFromOptions = false;   // the Save/Load page's data rows opened the memory-card screen: it returns to that page
    // Reference-verified sub-page state (live captures 2026-08-17, §44o):
    // the original's Options pages per the RPi original:
    //   Display  = 速度メーター表示 通常/デジタル/なし (0..2),
    //              距離メーター表示 あり/なし (0..1),
    //              Gセンサー表示 あり/なし (0..1)
    //   Sound    = BGMを聴く< (♪BGMnn preview cycle 0..23),
    //              音声設定 tabs 車内アナウンス|BGM (0..1),
    //              BGMボリューム slider (0..20, backs OptionRow::Bgm)
    //   Controller = 振動の強さ 無/弱/中/強 (0..3)
    //   Save/Load  = データロード / データセーブ / オートセーブ あり|なし
    //                (the toggle backs OptionRow::Autosave)
    //   Default    = デフォルトに戻しますか？ はい|いいえ (modal, いいえ default)
    int optSpeedMeter = 0;        // 0 通常, 1 デジタル, 2 なし
    int optDistMeter = 1;         // 0 なし, 1 あり
    int optGSensor = 1;           // 0 なし, 1 あり
    int optBgmPreview = 0;        // ♪BGMnn index (0..6: the type-6 page's music row has 7 values, maxtbl 0x617f18)
    int optMusicWait = 0;         // __MM_menuselready's music_waitcnt: the 0x32-frame latch of the music row's preview
    int bgmReq = -1;              // a menu BGM change the flow asks the host for: BgmPlay(bgmReq, 1); -1 = none (the host clears it)
    int optSoundTab = 0;          // 0 車内アナウンス, 1 BGM
    int optVibrate = 1;           // 0 無, 1 弱, 2 中, 3 強
    int optDefModal = 1;          // 0 はい, 1 いいえ (default = safe)
    int optionsAutosaveToggle = 0; // オートセーブ 0 なし, 1 あり (backs Autosave)

    // Memory-card ops (procSaveloadMenu): row selection is local; the
    // platform layer executes the request and reports the result.
    int saveloadRow = 0;          // 0 save, 1 load, 2 erase, 3 back
    bool saveloadRequested = false;
    int saveloadResult = 0;       // 1 = success, -1 = failure, 0 = pending
    int startStationKey = -1;   // first stop
    int endStationKey = -1;     // final stop
    // Diagram run profile (read by the run layer at departure)
    int diagramId = -1;         // selected A0n id

    // Result screen payload (route complete)
    int finalBonus = 0;
    int finalPenaltyAccum = 0;
    int finalLife = 0;
    int finalStopsServed = 0;
    bool saveWritten = false;   // clear data persisted this run
};

// Line names for the route-select screen (title case, matching the
// original's captured header: "Yamanote Line" + the JP name below).
inline const char* lineDisplayName(int routeCursor) {
    switch (routeCursor) {
        case 0: return "Yamanote Line";
        case 1: return "Chuo Line";
        case 2: return "Osaka Loop Line";
        case 3: return "Tokaido Line";
        case 4: return "Conductor";
        default: return "?";
    }
}

// The same lines in Japanese (the original's LineSelect shows 山手線
// under the EN header; the port's JP naming: 中央線/大阪環状線/
// 東海道線/車掌).
inline const char* lineDisplayNameJp(int routeCursor) {
    switch (routeCursor) {
        case 0: return "山手線";
        case 1: return "中央線";
        case 2: return "大阪環状線";
        case 3: return "東海道線";
        case 4: return "車掌";
        default: return "?";
    }
}


// Diagrams offered for the selected line. Yamanote: the 11 recovered
// schedules; Chuo/Osaka/Tokaido: the diagrams extracted from the arcade ELF
// (tools/extract_schedules.py — B/C/D catalogs; generated data in
// line_schedule_data.h). Per-line station→rail-space geometry is recovered
// by the universal sel-0x15 station resolver; Yamanote retains its separate
inline int diagramCountForLine(int routeCursor) {
    if (routeCursor == 0) return 11;
    if (routeCursor == 4) return static_cast<int>(conductorSchedules().size());
    return extractedDiagramCountForLine(routeCursor);
}

inline const DiagramSchedule* diagramForCursor(int routeCursor, int diagramCursor) {
    if (routeCursor == 0) {
        auto& scheds = yamanoteSchedules();
        if (diagramCursor < 0 || diagramCursor >= static_cast<int>(scheds.size())) {
            return nullptr;
        }
        return &scheds[static_cast<size_t>(diagramCursor)];
    }
    if (routeCursor == 4) {
        auto& conds = conductorSchedules();
        if (diagramCursor < 0 || diagramCursor >= static_cast<int>(conds.size())) {
            return nullptr;
        }
        return &conds[static_cast<size_t>(diagramCursor)];
    }
    return extractedDiagram(routeCursor, diagramCursor);
}

// ── Boot: enter the title screen. ──
inline void initMenuFlow(MenuFlowState& m) {
    // Boot lands on the safety WARNING screen first (the original shows
    // 「プレイされる前に」 before the title); any key advances to Title.
    m.screen = std::getenv("DGF_SKIP_WARNING") ? GameScreen::Title : GameScreen::Warning;
    m.routeCursor = 0;
    m.diagramCursor = 0;
    m.subCursor = 0;
    m.frameCount = 0;
    m.diagramStarted = false;
    m.diagramId = -1;
    m.saveWritten = false;
}

// title_play (0x1efed2) once procTitle returned 1: MMenu_Open(DebugStartLine + 10) with a debug start line (1 = Yamanote .. 4 = Tokaido), else
// MMenu_Open(0), the TOP menu with the cursor on its first row.
inline void openMenuFromTitle(MenuFlowState& m, int debugStartLine) {
    m.frameCount = 0;
    if (debugStartLine >= 1 && debugStartLine <= 5) {
        m.screen = GameScreen::LineSelect;
        m.routeCursor = debugStartLine - 1;
        m.diagramCursor = 0;
    } else {
        m.screen = GameScreen::TopMenu;
        m.topCursor = 0;
        m.topDesc = 0;
    }
}

// The controller inspection passed (ExamState 8): the run starts (the host calls this).
inline void acceptStartCheck(MenuFlowState& m);

// ── Per-frame step. Returns the GameScreen to show next frame. ──
inline GameScreen stepMenuFlowImpl(MenuFlowState& m, const MenuInput& input);

// _T_music_table (0x432920, Ghidra and Binary Ninja read the same words): the BGM ids the sound options' music row previews (Bgm0023, 0024, 0027,
// 0028, 2301, 3271, 3413). The row has 7 values (the type-6 page's maxtbl 0x617f18 = {7, 2, 0x15 x5}).
inline constexpr int kOptMusicTable[7] = {0x17, 0x18, 0x1b, 0x1c, 0x8fd, 0xcc7, 0xd55};

// The menu BGM around the step (the BgmPlay calls of the original's menu page machine; the host plays m.bgmReq):
//   _putmenuopen0 0x21ed78: page type 1 (the Museum) opened from the top page plays BgmPlay(0x1c, 1); the top page opened from type 1 plays
//   BgmPlay(0x1b, 1) (its gap_12 latch); _putmenuclose2 0x221090: closing the sound options page (type 6) plays BgmPlay(0x1b, 1) again after it
//   stored the volumes; __MM_menuselready 0x21921c: music_waitcnt counts down once per hub call.
inline GameScreen stepMenuFlow(MenuFlowState& m, const MenuInput& input) {
    const GameScreen before = m.screen;
    const int subBefore = m.optSub;
    if (m.optMusicWait > 0) --m.optMusicWait;
    const GameScreen after = stepMenuFlowImpl(m, input);
    if (before == GameScreen::Options && subBefore == 1 && (after != GameScreen::Options || m.optSub != 1)) m.bgmReq = 0x1b;
    if (before == GameScreen::TopMenu && after == GameScreen::Museum) m.bgmReq = 0x1c;
    if (before == GameScreen::Museum && after == GameScreen::TopMenu) m.bgmReq = 0x1b;
    return after;
}

// The Options sub pages as the flow-level state machine (the pages before the sprite pages: the headless flow tests and DGF_OPTION_PAGE_LEGACY=1; the host
// that runs graphics/option_page.h sets optPageHostDrives and the flow does not read the keys there). The music row follows __MM_menuselready 0x21921c.
inline GameScreen stepOptionsLegacyPage(MenuFlowState& m, const MenuInput& input) {
    // Sub pages (live-reference layouts, §44o): Display = 3 meter
    // toggles; Sound = BGM preview / 音声設定 tabs / BGM slider;
    // Controller = vibration; Save/Load = load/save/autosave rows;
    // Default = the はい/いいえ reset modal.
    const int subRows = (m.optSub == 0) ? 3
                     : (m.optSub == 1) ? 3
                     : (m.optSub == 2) ? 1
                     : (m.optSub == 3) ? 3 : 1;
    if (input.up && m.optSubRow > 0) { m.optSubRow--; m.optValue = 0; }
    if (input.down && m.optSubRow < subRows - 1) { m.optSubRow++; m.optValue = 0; }
    if (input.left) {                // back to the branch list
        m.optSub = -1;
        m.optRow = m.optSub;         // restore the cursor on the entered branch
        m.optValue = 0;
        return m.screen;
    }
    if (input.right) {
        int* fld = nullptr;
        int lo = 0, hi = 0;
        if (m.optSub == 0) {
            if (m.optSubRow == 0) { fld = &m.optSpeedMeter; lo = 0; hi = 2; }
            else if (m.optSubRow == 1) { fld = &m.optDistMeter; lo = 0; hi = 1; }
            else { fld = &m.optGSensor; lo = 0; hi = 1; }
        } else if (m.optSub == 1) {
            if (m.optSubRow == 0) {
                // The music row (type 6, row 0), __MM_menuselready 0x21921c R1 branch: with the latch at 0 the press plays the BGM of the
                // value it selects (value < 6: table[value + 1], else 0x17, the wrap to 0) and sets music_waitcnt = 0x32; inside the latch
                // it is swallowed.
                if (m.optMusicWait != 0) return m.screen;
                const int v = m.optBgmPreview;
                m.bgmReq = v < 6 ? kOptMusicTable[v + 1] : kOptMusicTable[0];
                m.optMusicWait = 0x32;
                fld = &m.optBgmPreview; lo = 0; hi = 6;
            }
            else if (m.optSubRow == 1) { fld = &m.optSoundTab; lo = 0; hi = 1; }
            else { lo = 0; hi = 20; }   // BGM volume slider (doc row)
        } else if (m.optSub == 2) {
            fld = &m.optVibrate; lo = 0; hi = 3;
        } else if (m.optSub == 3 && m.optSubRow == 2) {
            fld = &m.optionsAutosaveToggle; lo = 0; hi = 1;
        } else if (m.optSub == 4) {
            fld = &m.optDefModal; lo = 0; hi = 1;
        }
        if (fld) {
            // Choice rows cycle (the original's selection arrows
            // wrap: 通常→デジタル→なし→通常, あり→なし→あり,
            // 無→弱→中→強→無, はい→いいえ→はい).
            const int next = (*fld + 1) % (hi + 1);
            *fld = next;
            m.optValue = *fld;
            m.optionsDirty = true;
        } else {
            const int next = m.optValue + 1;
            if (next >= lo && next <= hi) {
                m.optValue = next;
                m.optionsDirty = true;
            }
        }
        return m.screen;
    }
    if (m.optSub == 3 && input.confirm &&
        m.optSubRow < 2) {
        m.screen = GameScreen::SaveLoad;   // Data load (row 0) /
                                             // Data save (row 1)
        m.saveloadRow = m.optSubRow == 1 ? 0 : 1;  // 0 save, 1 load
        return m.screen;
    }
    if (m.optSub == 3 && input.right && m.optSubRow < 2) {
        // the live page's LOAD/SAVE rows are actions; the toggle
        // lives on the オートセーブ row (handled above)
        m.screen = GameScreen::SaveLoad;
        m.saveloadRow = m.optSubRow == 1 ? 0 : 1;
        return m.screen;
    }
    if (m.optSub == 4 && input.confirm) {
        if (m.optDefModal == 0) {
            m.optionsDirty = true;         // はい: reset request
            m.optValue = 1;
            m.optSub = -1;
        } else {
            m.optRow = m.optSub;           // いいえ: back
            m.optSub = -1;
        }
        return m.screen;
    }
    if (input.cancel) {
        m.optRow = m.optSub;         // back to the branch list
        m.optSub = -1;
    }
    return m.screen;
}

inline GameScreen stepMenuFlowImpl(MenuFlowState& m, const MenuInput& input) {
    m.frameCount++;
    if (m.runEndFade > 0) {
        // D2 mode-9 fade-out walk: uninterruptible — the end screen stays
        // drawn for the full 60-frame fade (fadeOutMapFunc), then the
        // map-mode-4 title replaces it. Inputs are swallowed while it runs.
        if (--m.runEndFade == 0) initMenuFlow(m);
        return m.screen;
    }
    switch (m.screen) {
        case GameScreen::Warning:
            // Boot safety notice: any confirm/cancel advances to the title
            // (the original requires an input; no timeout auto-advance).
            if (input.confirm || input.cancel) {
                m.screen = GameScreen::Title;
                m.frameCount = 0;
            }
            return m.screen;

        case GameScreen::Title:
            // The original's title (__tm_pushstart_wait 0x1f0f90): the Enter key starts the decide blink (60 frames) and the menu load
            // (__tm_tomenu 0x1f14a8); procTitle then returns 1 and title_play opens MMenu_Open(0) = the TOP menu (with DebugStartLine
            // != 0, MMenu_Open(DebugStartLine + 10) = a line list). The host that runs the title shadow (titleHostDrives) opens the TOP
            // menu when the shadow is done; without a host (the headless flow tests) the Enter key opens it at once. There is no ready
            // state, no row list and no Escape handler at the title.
            if (input.confirm && !m.titleHostDrives) {
                m.screen = GameScreen::TopMenu;
                m.topCursor = 0;
                m.topDesc = 0;
                m.frameCount = 0;
            }
            return m.screen;

        case GameScreen::Options: {
            // The original's Options: MMenu type 2, a 5-row list (Display option / Sound volume / Controller / Save/Load / Default initialize).
            // Deciding row 0..3 plays the decide and close animation of the list and opens the page of that row (the descriptor's next-menu ids
            // {5, 6, 7, 8, -1}: MMenu types 5 Display, 6 Sound, 7 Controller, 8 Save/Load); row 4 closes with -1, i.e. MenuTask runs the sub
            // process 2 (default_choice: the yes/no circle dialog). A sub page (optSub >= 0) is the descriptor state machine of
            // graphics/option_page.h: it reads the keys itself and the host clears optSub when the page hands back to the list (cancel, or
            // decide on a row whose next menu is 2). The list's parent is the TOP menu (mdgroup descriptor +0x1e), the cursor stays on Option.
            const int kRowCount = 5;  // main branches
            if (m.optSub >= 0) return m.optPageHostDrives ? m.screen : stepOptionsLegacyPage(m, input);
            if (m.nativeListAnim && m.lineDecideFrame > 0) {
                // the decide and close animation of the confirmed row (MMenu_Main: __MM_menuseldecide, __MM_menuclose): the keys are not read
                if (++m.lineDecideFrame >= MenuFlowState::kLineConfirmToPage) {
                    m.lineDecideFrame = 0;
                    if (m.listCancel) {          // the close of the cancel key: the parent (TOP) opens, the cursor on Option
                        m.listCancel = false;
                        m.screen = GameScreen::TopMenu;
                        m.topCursor = 3;
                        m.frameCount = 0;
                        return m.screen;
                    }
                    m.optConfirmed = true;
                } else {
                    return m.screen;
                }
            }
            if (input.up && !m.optConfirmed) { m.optRow = menuCursorStep(m.optRow, kRowCount, true); m.optValue = 0; }
            if (input.down && !m.optConfirmed) { m.optRow = menuCursorStep(m.optRow, kRowCount, false); m.optValue = 0; }
            if (input.confirm && m.nativeListAnim && !m.optConfirmed) {
                m.lineDecideFrame = 1;
                return m.screen;
            }
            if (input.confirm || m.optConfirmed) {
                m.optConfirmed = false;
                // the page of the row (optSub 0 .. 3), or the Default initialize dialog (optSub 4: the list finishes with -1, MenuTask runs
                // default_choice, the host's circle menu of graphics/option_default_dialog.h); the host clears optSub when it hands back to the list
                m.optSub = m.optRow;
                m.optSubRow = 0;
                m.optValue = 0;
                return m.screen;
            }
            if (input.cancel && !m.optConfirmed) {
                if (m.nativeListAnim) {          // the close animation first (no decide flicker)
                    m.listCancel = true;
                    m.lineDecideFrame = MenuFlowState::kLineDecideCalls + 1;
                    return m.screen;
                }
                m.screen = GameScreen::TopMenu;
                m.topCursor = 3;
                m.frameCount = 0;
            }
            return m.screen;
        }

        case GameScreen::SaveLoad: {
            // Memory-card ops (procSaveloadMenu, C8): Up/Down pick the
            // operation, Enter executes, Esc backs out. The platform layer
            // runs the op on saveloadRequested and reports saveloadResult.
            if (input.up && m.saveloadRow > 0) m.saveloadRow--;
            if (input.down && m.saveloadRow < 3) m.saveloadRow++;
            if (input.confirm && m.saveloadRow < 3) {
                m.saveloadRequested = true;
                m.saveloadResult = 0;
            }
            if ((input.confirm && m.saveloadRow == 3) || input.cancel) {
                if (m.saveloadFromOptions) {          // saveload_choice (0x1efdec) reopens the menu it came from: the Save/Load page (MMenu type 8)
                    m.saveloadFromOptions = false;
                    m.screen = GameScreen::Options;
                    m.optSub = 3;
                } else {
                    m.screen = GameScreen::Title;
                }
            }
            m.saveloadResult = 0;  // stale results clear next frame
            return m.screen;
        }

        case GameScreen::LineSelect: {
            if (m.lineDecideFrame > 0) {
                // The decide and close animation of the confirmed row: the keys are not read (see kLineDecideCalls).
                if (++m.lineDecideFrame >= MenuFlowState::kLineConfirmToPage) {
                    m.lineDecideFrame = 0;
                    if (m.listCancel) {          // the close of the cancel key: the parent (TOP) opens
                        m.listCancel = false;
                        m.screen = GameScreen::TopMenu;
                    } else if (m.buyPending) {   // MenuTask: SubProc 3 trainbuyq_choice(1) instead of loot_play(1)
                        m.buyPending = false;
                        m.buyStage = 1;
                        m.buyOutcome = 0;
                        m.subCursor = 0;
                        m.screen = GameScreen::SubChoose;
                    } else {
                        m.subCursor = 0;
                        m.screen = GameScreen::SubChoose;
                    }
                    m.frameCount = 0;
                }
                return m.screen;
            }
            // Left/Right switch the line (11..14, no wrap — the original does
            // not wrap from Tokaido back to Yamanote); Up/Down pick the row.
            if (input.up) m.diagramCursor = menuCursorStep(m.diagramCursor, diagramCountForLine(m.routeCursor), true);
            if (input.down) m.diagramCursor = menuCursorStep(m.diagramCursor, diagramCountForLine(m.routeCursor), false);
            if (input.left && m.routeCursor > 0) m.routeCursor--;
            if (input.right && m.routeCursor < 4) m.routeCursor++;
            if (input.cancel) {   // mdgroup parent of the line lists and the conductor list = menu 0 (TOP): the cursor row is the one that opened it
                if (m.nativeListAnim) {       // __MM_menuclose straight away (no decide): _putmenuclose0's 20 calls, then TOP opens
                    m.listCancel = true;
                    m.lineDecideFrame = MenuFlowState::kLineDecideCalls + 1;   // the cancel key skips the decide: the first close call (n = 33) is the tick after the key tick, as the decide chain (capture cTop_n / cMus_n: the plates are at x 505 / 475 two ticks after the consuming tick)
                    return m.screen;
                }
                m.screen = GameScreen::TopMenu;
                m.frameCount = 0;
                return m.screen;
            }
            if (input.confirm) {
                if (diagramCountForLine(m.routeCursor) > 0) {
                    const DiagramSchedule* d = diagramForCursor(m.routeCursor, m.diagramCursor);
                    if (d) {
                        // The ORIG row law (see diagramRowItem): the "?" rows
                        // refuse (menuSe(4) + __MM_menuselerror), the price rows
                        // go through trainbuyq_choice, the playable rows start.
                        const int item = m.lockView
                            ? diagramRowItem(*m.lockView->save, d->diagramId, m.lockView->unlockAll)
                            : 0;
                        if (item == -1) {
                            m.denySe = 1;   // the host plays the deny SE
                            return m.screen;
                        }
                        static const bool buyFlowLegacy = std::getenv("DGF_BUY_FLOW_LEGACY") != nullptr;
                        if (item == -2 && !buyFlowLegacy) {
                            // MenuTask 0x1ef81c: the priced row goes through the same decide / close chain as a playable one; SubProc 3 trainbuyq_choice follows instead of the page
                            m.diagramId = d->diagramId;
                            m.startStationKey = d->startStationKey;
                            m.endStationKey = d->endStationKey;
                            m.buyDiagram = d->diagramId;
                            m.buyCost = route_menu_data::kMetadata[d->diagramId][0x38 / 4];
                            m.buyPending = true;
                            m.lineDecideFrame = 1;
                            m.routeChosen = false;
                            return m.screen;
                        }
                        if (item == -2) {
                            // trainbuyq_choice (0x1f0118) without the circle
                            // dialogs (mn_inCircleMenu rows 0/2 are not ported):
                            // affordable = the purchase applies (availability 2→1,
                            // credits -= metadata+0x38, the row's price becomes the
                            // normal glyph at once) and the flow STAYS on the list —
                            // the ORIG follows the purchase with its "start?" dialog
                            // (trainbuy_choice), so the run starts on the next
                            // confirm of the now-playable row. Insufficient credits
                            // refuses exactly like the ORIG's dialog return.
                            const int cost = route_menu_data::kMetadata[d->diagramId][0x38 / 4];
                            auto& rec = m.lockView->save->diagrams[d->diagramId];
                            if (m.lockView->save->credits < cost) {
                                m.denySe = 1;
                                return m.screen;
                            }
                            m.lockView->save->credits -= cost;
                            rec.availability_state = 1;
                            // stay on the list (no decide animation): the row is
                            // playable now, the run starts on the next confirm.
                            return m.screen;
                        }
                        m.diagramId = d->diagramId;
                        m.startStationKey = d->startStationKey;
                        m.endStationKey = d->endStationKey;
                    }
                    // The diagram confirm (the row decided, __MM_menuclose, then loot_play(1) -> inLootMenu): the route-select page
                    // "Normal Mode" opens (SubChoose) once the list has played its decide and close animation (lineDecideFrame).
                    // The original shows a distinct page here, not the list with changed arrows: the train model, the route map
                    // and one chip per route section.
                    m.lineDecideFrame = 1;
                    m.routeChosen = false;
                }
                // Non-playable line: stay (overlay shows NOT AVAILABLE).
            }
            return m.screen;
        }

        case GameScreen::SubChoose: {
            if (m.buyStage != 0) {
                // SubProc 3 / 4 (trainbuyq_choice / trainbuy_choice): the host's dialogs read the keys and report where they went
                const int bo = m.buyOutcome;
                m.buyOutcome = 0;
                if (bo == 1) {                  // No / not enough credits: the list opens again (MMenu_Open(menuwk))
                    m.buyStage = 0;
                    m.screen = GameScreen::LineSelect;
                    m.frameCount = 0;
                } else if (bo == 2) {           // trainbuy_choice answered: SubProc 5, loot_play(1) = the route-select page
                    m.buyStage = 0;
                    m.subCursor = 0;
                    m.routeChosen = false;
                }
                return m.screen;
            }
            if (m.itemStage != 0) {
                // Enjoy Mode: the item screens (graphics/item_choice.h) read the keys themselves and report where they went
                const int io = m.itemOutcome;
                m.itemOutcome = 0;
                if (io == 1) m.itemStage = 2;                       // item_choice: the choice made -> item_choice2
                else if (io == 2) m.itemStage = 1;                  // item_choice2: back
                else if (io == 3) m.itemStage = 0;                  // item_choice: back to the route-select page (loot_play(1))
                else if (io == 4) {                                 // item_choice2: GameGo(1) (the keyboard): the exit fade, then the run
                    m.itemStage = 0;
                    m.startCheckFade = 0;
                } else if (io == 5) {                               // item_choice2: exam_play(1) (a master controller): the start check
                    m.itemStage = 0;
                    m.screen = GameScreen::StartCheck;
                    m.frameCount = 0;
                }
                return m.screen;
            }
            // The route-select page reads the keys itself (loot_menu.h: procLootMenu, getMenuKey(0)); the host reports the outcome once
            // the closing animation has freed it: loot_play(0) with loot_states+0x10 == 2 reopens the list (MMenu_Open(menuwk[0])),
            // == 1 goes on to the controller check (exam_play) -- the start check of the type-2 controller -- and then the run.
            const int outcome = m.lootOutcome;
            m.lootOutcome = 0;
            if (outcome == 2) {
                m.screen = GameScreen::LineSelect;
                m.frameCount = 0;
            } else if (outcome == 1 && m.lootRinfo != 1) {
                m.itemStage = 1;                                    // Enjoy Mode: loot_play(0) -> item_choice(1)
            } else if (outcome == 1) {
                if (m.startCheckWanted) {
                    m.screen = GameScreen::StartCheck;
                    m.frameCount = 0;
                } else {
                    m.startCheckFade = 0;    // GameGo(1): MenuTask's menuinfo 5 fades the menu out (the host counts it), then the run
                }
            }
            return m.screen;
        }

        case GameScreen::StartCheck:
            // The controller inspection (exam_play): the platform layer
            // passes it when the master controller is at N + EB
            // (acceptStartCheck). The original has no way back from here
            // (procExamMenu reads only the controller); Escape leaves to the
            // line list as the safety valve of a keyboard run.
            if (m.startCheckFade >= 0) return m.screen;        // the exit fade (menuinfo 5) reads no keys
            if (input.cancel) { m.screen = GameScreen::LineSelect; m.frameCount = 0; }
            return m.screen;
        case GameScreen::TopMenu: {
            // The original's 4-row top menu: Up/Down rows (desc swaps),
            // Return opens the branch (運転乗務 = line select, 車掌乗務 =
            // the conductor route, ミュージアム = the gallery, オプション =
            // options). Esc returns to the title.
            if (input.cancel && std::getenv("DGF_MENU_TRACE"))   // diagnostic (default off): the TOP's Escape against the flow words (the msb3 `cm` series: the port stayed on the TOP)
                std::fprintf(stderr, "[topcancel] toTitle=%d decide=%d listCancel=%d topConfirmed=%d nativeListAnim=%d cursor=%d\n", m.toTitleFrame, m.lineDecideFrame, m.listCancel ? 1 : 0,
                             m.topConfirmed ? 1 : 0, m.nativeListAnim ? 1 : 0, m.topCursor);
            if (m.toTitleFrame != -1) {      // SubProc 7 totitle_fadeout: procToTitle's calls (the keys are not read)
                if (m.toTitleFrame == -2) {  // the tick after the SubProc switch: the first call, counter 0
                    m.toTitleFrame = 0;
                    m.toTitleShown = 0;
                    return m.screen;
                }
                ++m.toTitleFrame;
                m.toTitleShown = m.toTitleFrame;
                if (m.toTitleFrame >= MenuFlowState::kToTitleCalls - 1) {   // the 121st call: MenuFree, the title restarts (initTitle) in the same tick
                    m.toTitleFrame = -1;
                    m.screen = GameScreen::Title;
                    m.titleLead = 4;     // title_shadow.h kTitleReturnLead
                    m.frameCount = 0;
                }
                return m.screen;
            }
            if (m.nativeListAnim && m.lineDecideFrame > 0) {
                // The decide and close animation of the confirmed row (MMenu_Main: __MM_menuseldecide, __MM_menuclose): the keys are not read.
                if (++m.lineDecideFrame >= MenuFlowState::kLineConfirmToPage) {
                    m.lineDecideFrame = 0;
                    if (m.listCancel) {          // the close of the cancel key: SubProc 7 is selected and initToTitle runs in this tick, the first procToTitle call follows
                        m.listCancel = false;
                        m.toTitleFrame = -2;
                        return m.screen;
                    }
                    m.topConfirmed = true;
                } else {
                    return m.screen;
                }
            }
            if (input.up && !m.topConfirmed) { m.topCursor = menuCursorStep(m.topCursor, 4, true); m.topDesc = 0; }
            if (input.down && !m.topConfirmed) { m.topCursor = menuCursorStep(m.topCursor, 4, false); m.topDesc = 0; }
            if (input.confirm && m.nativeListAnim && !m.topConfirmed) {
                m.lineDecideFrame = 1;
                return m.screen;
            }
            if (input.confirm || m.topConfirmed) {
                m.topConfirmed = false;
                switch (m.topCursor) {
                    case 0:  // 運転乗務 → the Yamanote line list
                        m.screen = GameScreen::LineSelect;
                        m.routeCursor = 0;
                        m.diagramCursor = 0;
                        m.frameCount = 0;
                        break;
                    case 1:  // 車掌乗務 → the conductor route
                        m.screen = GameScreen::LineSelect;
                        m.routeCursor = 4;
                        m.diagramCursor = 0;
                        m.frameCount = 0;
                        break;
                    case 2:  // ミュージアム → the gallery
                        m.screen = GameScreen::Museum;
                        m.museumPage = 0;
                        m.frameCount = 0;
                        break;
                    case 3:  // オプション → the options
                        m.screen = GameScreen::Options;
                        m.optRow = 0;
                        m.optSub = -1;
                        m.optValue = 0;
                        m.optionsDirty = false;
                        m.frameCount = 0;
                        break;
                }
            }
            if (input.cancel && !m.topConfirmed) {
                if (m.nativeListAnim) {              // the close animation first (no decide flicker)
                    m.listCancel = true;
                    m.lineDecideFrame = MenuFlowState::kLineDecideCalls + 1;   // the cancel key skips the decide: the first close call (n = 33) is the tick after the key tick, as the decide chain (capture cTop_n / cMus_n: the plates are at x 505 / 475 two ticks after the consuming tick)
                    return m.screen;
                }
                m.screen = GameScreen::Title;       // the TOP menu's parent is -3: title_ret_flg (MenuTask: Title_Retflg)
                m.frameCount = 0;
            }
            return m.screen;
        }

        case GameScreen::Museum: {
            // The original's Museum (live capture 2026-08-17, §44r): a
            // two-button sub menu — 電車紹介 / Train introduction and
            // ムービー閲覧 / Movie show — with the train-introduction
            // entry showing the photo gallery pages.
            if (m.museumSub < 0) {
                if (m.nativeListAnim && m.lineDecideFrame > 0) {
                    if (++m.lineDecideFrame >= MenuFlowState::kLineConfirmToPage) {
                        m.lineDecideFrame = 0;
                        if (m.listCancel) {          // the close of the cancel key: TOP opens (the cursor on Museum)
                            m.listCancel = false;
                            m.screen = GameScreen::TopMenu;
                            m.topCursor = 2;
                            m.frameCount = 0;
                            return m.screen;
                        }
                        m.museumConfirmed = true;
                    } else {
                        return m.screen;
                    }
                }
                // (the original's list moves on Up / Down only: Left / Right are the paging keys of the value rows, nothing here)
                if (input.up && !m.museumConfirmed) m.museumRow = menuCursorStep(m.museumRow, 2, true);
                if (input.down && !m.museumConfirmed) m.museumRow = menuCursorStep(m.museumRow, 2, false);
                if (input.confirm && m.nativeListAnim && !m.museumConfirmed) {
                    m.lineDecideFrame = 1;
                    return m.screen;
                }
                if (input.confirm || m.museumConfirmed) {
                    m.museumConfirmed = false;
                    m.museumSub = m.museumRow;
                    m.museumPage = 0;
                    m.museumResume = 0;   // MenuTask case 1: set_introstep_no(row); set_introinit_flg(0)
                }
                if (input.cancel && !m.museumConfirmed) {
                    if (m.nativeListAnim) {          // the close animation first (no decide flicker)
                        m.listCancel = true;
                        m.lineDecideFrame = MenuFlowState::kLineDecideCalls + 1;   // the cancel key skips the decide: the first close call (n = 33) is the tick after the key tick, as the decide chain (capture cTop_n / cMus_n: the plates are at x 505 / 475 two ticks after the consuming tick)
                        return m.screen;
                    }
                    m.screen = GameScreen::TopMenu;
                    m.topCursor = 2;
                    m.frameCount = 0;
                }
                return m.screen;
            }
            // The gallery pages (graphics/intro_menu.h) read the keys themselves: the host (main.cpp) feeds them and routes their exit.
            if (m.museumSub <= 1 && m.introPageLive) return m.screen;
            if (m.museumSub == 0) {
                // Train introduction: the gallery photo pages.
                if ((input.right || input.down) && m.museumPage < 20) m.museumPage++;
                if ((input.left || input.up) && m.museumPage > 0) m.museumPage--;
            } else {
                // Movie show: the media player stand-in.
                if (input.down || input.up) { /* single page */ }
            }
            if (input.cancel || (input.confirm && m.museumSub == 1)) {
                m.museumSub = -1;
                m.museumRow = m.museumSub == 1 ? 1 : m.museumRow;
            }
            return m.screen;
        }

        case GameScreen::RouteComplete: {
            // Result screen: Up/Down toggle between returning to the title
            // and reviewing the just-recorded run (procReplayMenu entry);
            // Right opens the memory-card ops (save/load/erase).
            if (input.up || input.down) m.replayChoice = !m.replayChoice;
            if (input.right) {
                m.screen = GameScreen::SaveLoad;
                m.saveloadRow = 0;
                m.frameCount = 0;
                return m.screen;
            }
            if (input.cancel || (input.confirm && !m.replayChoice)) {
                // To the title through the mode-9 fade (mode 8: "timeout or
                // key → mode 9"): the result screen holds 60 frames, then the
                // map-mode-4 title (fadeOutMapFunc: outGameSp → wait 60 →
                // mapFade(1) → endMapStation → setMainMapMode(4)).
                m.runEndFade = MenuFlowState::kRunEndFadeTotal;
            } else if (input.confirm) {
                m.screen = GameScreen::ReplayMenu;
                m.frameCount = 0;
            }
            return m.screen;
        }

        case GameScreen::ReplayMenu: {
            // Station-range picker (procReplayMenu C7): Up/Down move the
            // range start, Left/Right narrow/widen the range end. The range
            // bounds the replayed leg of the recorded run.
            if (m.replayStationCount > 1) {
                if (input.up && m.replayStartSta > 0) {
                    m.replayStartSta--;
                    if (m.replayEndSta > m.replayStartSta + 1) m.replayEndSta--;
                }
                if (input.down && m.replayStartSta < m.replayStationCount - 2) {
                    m.replayStartSta++;
                    if (m.replayEndSta < m.replayStartSta + 1) m.replayEndSta = m.replayStartSta + 1;
                }
                if (input.left && m.replayEndSta > m.replayStartSta + 1) m.replayEndSta--;
                if (input.right && m.replayEndSta < m.replayStationCount - 1) m.replayEndSta++;
            }
            if (input.cancel) {
                m.screen = GameScreen::RouteComplete;
                m.frameCount = 0;
                return m.screen;
            }
            if (input.confirm) {
                m.screen = GameScreen::Playing;
                m.frameCount = 0;
                m.diagramStarted = true;   // run-init path sees replayRequested
                m.replayRequested = true;
            }
            return m.screen;
        }

        case GameScreen::Result:
            return m.screen;   // the result module (graphics/game_result.h) owns the screen; the host moves it on

        case GameScreen::Playing:
        default:
            return m.screen;
    }
}

// ── Start-check accept (controller inspection passed: N + EB + confirm).
// Called by the platform layer; hands the run to the departure sequence. ──
inline void acceptStartCheck(MenuFlowState& m) {
    m.startCheckFade = -1;
    m.diagramStarted = true;
    m.screen = GameScreen::Playing;
    m.frameCount = 0;
}


// ── Run-outcome capture (called by the run layer at the final stop) ──
inline void recordRouteComplete(MenuFlowState& m, int bonus, int penaltyAccum,
                                int life, int stopsServed) {
    m.finalBonus = bonus;
    m.finalPenaltyAccum = penaltyAccum;
    m.finalLife = life;
    m.finalStopsServed = stopsServed;
    m.screen = GameScreen::RouteComplete;
    m.frameCount = 0;
    m.diagramStarted = false;
}

// ── G8: menu-backdrop sky picker ──
// The real BGTexture.aar gallery is TIME/WEATHER art (bg_morning_1..3,
// bg_noon_1..3, bg_evening_1..3, bg_night_1..2, bg_cloudy_1..3), not one
// image per menu screen — the original streams the time-of-day sky behind
// the menus (BgPic family, BLOCK_C_MENU.md) and shows a cloudy sky while
// weather is active. Returns the gallery entry name for the hour band;
// the _1 variant stands in for the crossfaded animation frames.
inline const char* menuSkyBackdropName(int hour, bool cloudy) {
    if (cloudy) return "bg_cloudy_1.atx";
    if (hour < 5 || hour >= 19) return "bg_night_1.atx";
    if (hour < 11) return "bg_morning_1.atx";
    if (hour < 16) return "bg_noon_1.atx";
    return "bg_evening_1.atx";
}

}  // namespace dgf
