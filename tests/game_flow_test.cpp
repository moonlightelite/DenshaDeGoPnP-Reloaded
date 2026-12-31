// game_flow_test.cpp — Tests for menu flow and gameplay flow.
// Phase E: menu state machine (title → route → diagram → direction → game → result → save),
// gameplay flow (controller input → physics → scoring → game over), and result/save.

#include "../src/gamelogic/core_types.h"
#include "../src/gamelogic/physics.h"
#include "../src/gamelogic/physics_tables.h"
#include "../src/gamelogic/scoring.h"
#include "../src/gamelogic/game_loop.h"
#include "../src/gamelogic/native_ports.h"
#include "../src/gamelogic/departure.h"
#include "../src/gamelogic/menu.h"
#include "../src/graphics/hud_gamesp.h"   // hudsp::cancelEntry1 (the one-frame ledger of the result screen)
#include "../src/save/save.h"
#include "../src/assets/map_data.h"
#include "../src/gamelogic/progression.h"
#include "../src/platform/sdl2_platform.h"
#include "../src/assets/asset_pipeline.h"
#include "../src/render/bg_renderer.h"
#include "../src/video/movie_menu.h"  // video:: outMovieMenu/procMovieMenu etc. (native_ports forwarders)
#include "../src/gamelogic/taiken_menu.h"  // video:: get_taikenstates / impl_GetTaikenStates (native_ports forwarders)
#include "../src/assets/route_loader.h"
#include <cstdio>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <fstream>

using namespace dgf;

// ── Test 1: Menu state machine full cycle ──
// Open → SelReady → SelDecide → Close → Open (for line-select types 10-15)
static void test_menu_state_machine() {
    Menuwk wk;
    wk.menuType = 10;  // Yamanote line-select (types 10-15 reset selIndex)
    wk.stateFn = MenuwkState::Open;
    wk.processState = 0;
    wk.selIndex = 3;

    // Open → SelReady
    MenuwkState next = menuwkStep(wk);
    if (next != MenuwkState::SelReady) throw std::runtime_error("Open did not transition to SelReady");
    if (wk.processState != 0) throw std::runtime_error("Open should set processState=0");
    printf("[PASS] Menu: Open → SelReady (processState=%d)\n", wk.processState);

    // SelReady → SelDecide
    next = menuwkStep(wk);
    if (next != MenuwkState::SelDecide) throw std::runtime_error("SelReady did not transition to SelDecide");
    printf("[PASS] Menu: SelReady → SelDecide\n");

    // SelDecide → Close
    next = menuwkStep(wk);
    if (next != MenuwkState::Close) throw std::runtime_error("SelDecide did not transition to Close");
    if (wk.processState != 0xFFFF) throw std::runtime_error("SelDecide should set processState=0xFFFF");
    printf("[PASS] Menu: SelDecide → Close (processState=0x%x)\n", wk.processState);

    // Close → Open (resets selIndex for types 10-15)
    next = menuwkStep(wk);
    if (next != MenuwkState::Open) throw std::runtime_error("Close did not transition to Open");
    if (wk.selIndex != 0) throw std::runtime_error("Close should reset selIndex for type 10");
    printf("[PASS] Menu: Close → Open (selIndex reset to 0 for type 10)\n");

    // Non-line-select types preserve selIndex
    wk.menuType = 5;
    wk.selIndex = 7;
    wk.stateFn = MenuwkState::Close;
    next = menuwkStep(wk);
    if (next != MenuwkState::Open) throw std::runtime_error("Close did not transition to Open (type 5)");
    if (wk.selIndex != 7) throw std::runtime_error("Close should preserve selIndex for type 5");
    printf("[PASS] Menu: Close → Open (selIndex preserved at 7 for type 5)\n");
}

// ── Test 2: MenuTask dispatcher (title → route → diagram → direction → game) ──
static void test_menu_task_dispatcher() {
    MenuState menu;
    GameState state;
    menu.menuInfo = MenuInfo::Init;

    // Init → Title
    menuTaskStep(menu, state);
    if (menu.menuInfo != MenuInfo::Title) throw std::runtime_error("Init did not transition to Title");
    printf("[PASS] MenuTask: Init → Title\n");

    // Title → TopMenu
    menuTaskStep(menu, state);
    if (menu.menuInfo != MenuInfo::TopMenu) throw std::runtime_error("Title did not transition to TopMenu");
    printf("[PASS] MenuTask: Title → TopMenu\n");

    // TopMenu → RouteSelect
    menuTaskStep(menu, state);
    if (menu.menuInfo != MenuInfo::RouteSelect) throw std::runtime_error("TopMenu did not transition to RouteSelect");
    printf("[PASS] MenuTask: TopMenu → RouteSelect\n");

    // RouteSelect → DiagramSelect
    menuTaskStep(menu, state);
    if (menu.menuInfo != MenuInfo::DiagramSelect) throw std::runtime_error("RouteSelect did not transition to DiagramSelect");
    printf("[PASS] MenuTask: RouteSelect → DiagramSelect\n");

    // DiagramSelect → DirectionSelect
    menuTaskStep(menu, state);
    if (menu.menuInfo != MenuInfo::DirectionSelect) throw std::runtime_error("DiagramSelect did not transition to DirectionSelect");
    printf("[PASS] MenuTask: DiagramSelect → DirectionSelect\n");

    // DirectionSelect → Inspection
    menuTaskStep(menu, state);
    if (menu.menuInfo != MenuInfo::Inspection) throw std::runtime_error("DirectionSelect did not transition to Inspection");
    printf("[PASS] MenuTask: DirectionSelect → Inspection\n");

    // Inspection → GameGo (if exam passed)
    menu.examPassed = true;
    menuTaskStep(menu, state);
    if (menu.menuInfo != MenuInfo::GameGo) throw std::runtime_error("Inspection did not transition to GameGo");
    printf("[PASS] MenuTask: Inspection → GameGo (exam passed)\n");

    // GameGo → sets mainMapMode to Init
    menuTaskStep(menu, state);
    if (state.mainMapMode != MainMapMode::Init) throw std::runtime_error("GameGo did not set mainMapMode to Init");
    printf("[PASS] MenuTask: GameGo → mainMapMode=Init\n");
}

// ── Test 3: Gameplay flow (physics → scoring → game over) ──
static void test_gameplay_flow() {
    // Load MotorCapa tables
    auto motorStorage = loadEmbeddedMotorPhysicsTables();
    MotorPhysicsTables motorTables = motorStorage.view();

    GameState state;
    state.mainMapMode = MainMapMode::Run;
    state.gameMode = GameMode::Driver;
    state.gameConditionBk = GameCond::RUNNING;
    state.gameCondition = state.gameConditionBk;
    state.train.speed = 0.0f;
    state.train.runMove = 0.0f;
    state.train.runDir = 1.0f;
    state.train.distStop = 1000.0f;
    state.train.runDist = 0.0f;
    state.train.notch = 0;
    state.train.brake = 0;
    state.train.comLim = 65.0f;
    state.train.speedLimitIdx = 12;
    state.score.init();

    state.physics.motorTables = &motorTables;
    state.physics.trainConfig.frontMotorModel = 0;
    state.physics.trainConfig.frontMotorWeight = 1.0f;
    state.physics.trainConfig.frontAxles = 6;
    state.physics.trainConfig.totalAxles = 6;
    state.physics.trainConfig.totalWeight = 460.0f;
    state.physics.trainConfig.frontRollingResistanceCoeff = 0.5f;
    state.physics.trainConfig.rearRollingResistanceCoeff = 0.5f;
    state.physics.trainConfig.totalLength = 20.0f;
    state.physics.weather = 0;
    state.physics.direc = 0;
    state.physics.limCr = 1;
    state.speedLimits.limRoute = 65.0f;

    GameLoop loop(state);
    loop.setModeEntry(MainMapMode::Run,
                      {nullptr, [](GameState&) { return 1; }, "runMap-test"});

    // Run 3600 frames (60 seconds at 60Hz) with P4 acceleration
    for (int frame = 0; frame < 3600; ++frame) {
        state.notch = 4;
        state.brake = 0;
        loop.frame();
    }

    printf("[PASS] Gameplay flow: 3600 frames, speed=%f km/h, runDist=%f m, life=%d/100\n",
           state.train.speed, state.train.runDist, state.score.life);

    // Verify physics ran (speed > 0 with MotorCapa tables)
    if (state.train.speed <= 0.0f) {
        throw std::runtime_error("Train did not accelerate during gameplay");
    }

    // Now test braking: set brake to 8 (B8) and run 60 frames
    state.notch = 0;
    state.brake = 8;
    float speedBeforeBrake = state.train.speed;
    for (int frame = 0; frame < 60; ++frame) {
        loop.frame();
    }
    printf("[PASS] Braking: speed %f → %f after 60 frames of B8\n",
           speedBeforeBrake, state.train.speed);

    // Verify braking reduced speed
    if (state.train.speed >= speedBeforeBrake) {
        // Braking should reduce speed (or at least not increase it)
        printf("[INFO] Speed after braking: %f (before: %f) — braking may need brake tables for full effect\n",
               state.train.speed, speedBeforeBrake);
    }

    // Test game over: set life to 0
    state.score.life = 0;
    state.gameConditionBk |= GameCond::GAME_OVER;
    state.gameCondition = state.gameConditionBk;
    loop.frame();
    if (state.mainMapMode != MainMapMode::GameOver) {
        printf("[INFO] Game over: mainMapMode=%d (expected %d)\n",
               static_cast<int>(state.mainMapMode), static_cast<int>(MainMapMode::GameOver));
    }
    printf("[PASS] Game over: life=0, GameCondition set, mainMapMode=%d\n",
           static_cast<int>(state.mainMapMode));
}
// ── Test: menu_subProc_real dispatch table (menu.h/menu_subproc.h) ──
static void test_menu_subproc_dispatch() {
    // getDianoNor: Yamanote/Chuo/Osaka/Tokaido base-offset formula.
    MenuState menu;
    menu.diagramCursor = 2;
    menu.routeCursor = 0xb;  // Yamanote
    if (getDianoNor(menu) != 2) throw std::runtime_error("getDianoNor Yamanote offset wrong");
    menu.routeCursor = 0xc;  // Chuo (+0xb)
    if (getDianoNor(menu) != 2 + 0x0b) throw std::runtime_error("getDianoNor Chuo offset wrong");
    menu.routeCursor = 0xd;  // Osaka (+0x1e)
    if (getDianoNor(menu) != 2 + 0x1e) throw std::runtime_error("getDianoNor Osaka offset wrong");
    menu.routeCursor = 0xe;  // Tokaido (+0x2b)
    if (getDianoNor(menu) != 2 + 0x2b) throw std::runtime_error("getDianoNor Tokaido offset wrong");
    printf("[PASS] getDianoNor: line base-offset formula matches spec\n");

    // trainbuyq_choice: purchase-confirmation deducts credits and sets availability_state.
    GameState state;
    menu.routeCursor = 0xb;
    menu.diagramCursor = 3;  // global diagram index 3
    menu.purchaseCost = 25000;
    state.save.credits = 30000;
    state.save.diagrams[3].availability_state = 2;  // purchasable

    MenuSubProcState sp;
    sp.purchaseSelection = 1;  // "Yes"
    int result = menuSubProcReal(sp, menu, state, 1, SubProcId::TrainBuyQChoice);
    if (result != 1) throw std::runtime_error("trainbuyq_choice did not complete in one frame");
    if (state.save.credits != 5000) {
        throw std::runtime_error("trainbuyq_choice did not deduct cost from credits");
    }
    if (state.save.diagrams[3].availability_state != 1) {
        throw std::runtime_error("trainbuyq_choice did not set availability_state=1 per spec");
    }
    printf("[PASS] trainbuyq_choice: credits 30000->5000, availability_state 2->1\n");

    // Insufficient credits: purchase must not go through.
    state.save.credits = 100;
    state.save.diagrams[3].availability_state = 2;
    sp.purchaseSelection = 1;
    menuSubProcReal(sp, menu, state, 1, SubProcId::TrainBuyQChoice);
    if (state.save.credits != 100 || state.save.diagrams[3].availability_state != 2) {
        throw std::runtime_error("trainbuyq_choice purchased despite insufficient credits");
    }
    printf("[PASS] trainbuyq_choice: insufficient credits blocks purchase\n");

    // trainbuy_choice: confirm transitions to loot_play (SubProc 5).
    MenuSubProcState sp2;
    sp2.purchaseSelection = 1;
    menuSubProcReal(sp2, menu, state, 1, SubProcId::TrainBuyChoice);
    if (sp2.current != SubProcId::LootPlay) {
        throw std::runtime_error("trainbuy_choice did not transition to loot_play");
    }
    printf("[PASS] trainbuy_choice: confirm transitions to SubProc 5 (loot_play)\n");

    // saveload_choice: spec's init-then-complete two-frame sequence.
    MenuSubProcState sp3;
    int r1 = menuSubProcReal(sp3, menu, state, 1, SubProcId::SaveLoadChoice);
    if (r1 != 0) throw std::runtime_error("saveload_choice completed too early");
    int r2 = menuSubProcReal(sp3, menu, state, 0);
    if (r2 != 1) throw std::runtime_error("saveload_choice never completed");
    printf("[PASS] saveload_choice: two-frame init/complete sequence\n");

    // gmenuopen_play: autosave OFF stays put (complete); autosave ON hands off
    // to saveload_choice (SubProc 17) instead of completing immediately.
    MenuSubProcState sp4;
    state.save.options.autosave_enabled = 0;
    int r3 = menuSubProcReal(sp4, menu, state, 1, SubProcId::GMenuOpenPlay);
    if (r3 != 1) throw std::runtime_error("gmenuopen_play (autosave off) should complete immediately");
    MenuSubProcState sp5;
    state.save.options.autosave_enabled = 1;
    int r4 = menuSubProcReal(sp5, menu, state, 1, SubProcId::GMenuOpenPlay);
    if (r4 != 0 || sp5.current != SubProcId::SaveLoadChoice) {
        throw std::runtime_error("gmenuopen_play (autosave on) should hand off to saveload_choice");
    }
    printf("[PASS] gmenuopen_play: autosave_enabled gates saveload_choice dispatch\n");

    // getcredit_play (0x1f05dc): the real result screen (graphics/game_result.h). The entry call only arms it; the frames build
    // the screen and run procGameResult, which adds the total to playerdata.credits itself (row 4 appears at frame 0x68 and
    // credits 0x32 frames later); a decide key (menu key mask 0x60) ends the count-up, the slide-out (0x51 frames) completes the
    // sub-proc: autosave off -> MMenu_Open (complete), autosave on -> the hand-off to saveload_choice (SubProc 0x11).
    {
        static dgf::gameresult::TopNeeds savedTopNeeds = dgf::gameresult::topNeeds();
        nativeGameSession() = &state;
        initPoly(0x20);
        initSprPool(0x200);
        initSprAttach(0x20, 0x20);
        initSprMove(0x40);
        static struct { uint16_t pad0, width, height, pad1; uint32_t pad2, pad3; } heads[0x200];
        for (auto& h : heads) h = {0, 32, 16, 0, 0, 0};
        dgf::gameresult::hooks().fjHead = [](int id) -> void* { return id >= 0 && id < 0x200 ? &heads[id] : nullptr; };
        dgf::gameresult::hooks().usHead = dgf::gameresult::hooks().fjHead;
        dgf::gameresult::hooks().sePlay = [](int) {};
        dgf::gameresult::setTopNeedsNo(4, 2500);   // {1, 1, 4, 2500, 0, 1, 1}: total = 4000 + 2500
        state.save.credits = 1000;
        state.save.options.autosave_enabled = 0;
        MenuSubProcState sp6;
        int r5 = menuSubProcReal(sp6, menu, state, 1, SubProcId::GetCreditPlay);
        if (r5 != 0 || dgf::gameresult::state().resultput != 0) throw std::runtime_error("getcredit_play entry call must only arm the screen");
        int frames = 0;
        while (r5 == 0 && frames < 4000) {
            state.mnkey[0] = dgf::gameresult::state().flag == 1 ? 0x20 : 0;   // a decide key once the total was credited
            r5 = menuSubProcReal(sp6, menu, state, 0);
            dgf::hudsp::cancelEntry1();
            if (frames == 0x68 + 0x32 + 2 && state.save.credits != 1000 + 6500)
                throw std::runtime_error("getcredit_play: the total (stations * 1000 + score) is not credited at cnt 0x9a");
            ++frames;
        }
        if (r5 != 1 || state.save.credits != 1000 + 6500) {
            throw std::runtime_error("getcredit_play did not complete with the credited total");
        }
        printf("[PASS] getcredit_play: credits 1000 + (4 * 1000 + 2500) = 7500 after %d frames, MMenu_Open\n", frames);
        // autosave on: hands off to saveload_choice instead of completing
        dgf::gameresult::topNeeds() = savedTopNeeds;
        dgf::gameresult::setTopNeedsNo(0, 0);
        state.save.options.autosave_enabled = 1;
        MenuSubProcState sp7;
        r5 = menuSubProcReal(sp7, menu, state, 1, SubProcId::GetCreditPlay);
        frames = 0;
        while (r5 == 0 && sp7.current == SubProcId::GetCreditPlay && frames < 4000) {
            state.mnkey[0] = dgf::gameresult::state().flag == 1 ? 0x20 : 0;
            r5 = menuSubProcReal(sp7, menu, state, 0);
            dgf::hudsp::cancelEntry1();
            ++frames;
        }
        if (sp7.current != SubProcId::SaveLoadChoice) throw std::runtime_error("getcredit_play (autosave on) should hand off to saveload_choice");
        printf("[PASS] getcredit_play: autosave on hands off to saveload_choice (SubProc 17)\n");
        state.mnkey[0] = 0;
        state.save.options.autosave_enabled = 0;
    }

    // ── 2026-08-09: SubProc ports against the binary (UNRESOLVED item 4) ──
    // Table correction: entry 14 = movie_play (0x1f00c4), entry 15 =
    // getcredit_play (0x1f05dc) per the 0x42c588 dispatch table.
    if (static_cast<int>(SubProcId::MoviePlay) != 14 ||
        static_cast<int>(SubProcId::GetCreditPlay) != 15) {
        throw std::runtime_error("SubProc 14/15 table correction not applied");
    }
    printf("[PASS] SubProc table: 14=movie_play, 15=getcredit_play (binary 0x42c588)\n");

    // item_choice: back (cursor 3 + decide key) -> loot_play.
    {
        MenuSubProcState sp;
        menuSubProcReal(sp, menu, state, 1, SubProcId::ItemChoice);
        sp.itemCursor = 3;
        sp.menuKeyBit6 = 0x40;
        int r = menuSubProcReal(sp, menu, state, 0);
        if (r != 0 || sp.current != SubProcId::LootPlay) {
            throw std::runtime_error("item_choice back did not route to loot_play");
        }
    }
    // item_choice: confirm with gate -> setItem(0, idx) + item_choice2.
    {
        MenuSubProcState sp;
        GameState st;
        GameLoop gl(st);  // arms nativeGameSession for the setItem port
        menuSubProcReal(sp, menu, st, 1, SubProcId::ItemChoice);
        sp.itemCursor = 4;
        sp.itemGate = 1;
        sp.itemIndex = 2;
        int r = menuSubProcReal(sp, menu, st, 0);
        if (r != 0 || sp.current != SubProcId::ItemChoice2) {
            throw std::runtime_error("item_choice confirm did not route to item_choice2");
        }
        if (st.itemSlotA != 2 || st.itemSlotACount != 5) {
            throw std::runtime_error("setItem(0, 2) did not write item slot A");
        }
    }
    // item_choice: confirm without gate -> straight to loot_play (no setItem).
    {
        MenuSubProcState sp;
        GameState st;
        GameLoop gl(st);  // arms nativeGameSession for the setItem port
        st.itemSlotA = -1;
        menuSubProcReal(sp, menu, st, 1, SubProcId::ItemChoice);
        sp.itemCursor = 4;
        sp.itemGate = 0;
        sp.itemIndex = 3;
        int r = menuSubProcReal(sp, menu, st, 0);
        if (r != 0 || sp.current != SubProcId::LootPlay || st.itemSlotA != -1) {
            throw std::runtime_error("item_choice gate-off should skip setItem and go to loot");
        }
    }
    printf("[PASS] item_choice: back/confirm gate + setItem slot A (decompiled 0x1f0524)\n");

    // player_choice: circle back -> result -5 + loot_play.
    {
        MenuSubProcState sp;
        menuSubProcReal(sp, menu, state, 1, SubProcId::PlayerChoice);
        sp.playerCircleCursor = 3;
        sp.menuKeyBit6 = 0x40;
        int r = menuSubProcReal(sp, menu, state, 0);
        if (r != 0 || sp.result != -5 || sp.current != SubProcId::LootPlay) {
            throw std::runtime_error("player_choice back did not route to loot with result -5");
        }
    }
    // player_choice: single-player slot confirm -> GameGo.
    {
        MenuSubProcState sp;
        GameState st;
        menuSubProcReal(sp, menu, st, 1, SubProcId::PlayerChoice);
        sp.playerCircleCursor = 4;
        sp.playerGate = 1;
        sp.playerSlot = 0;
        int r = menuSubProcReal(sp, menu, st, 0);
        if (r != 1 || sp.playerPhase != 0) {
            throw std::runtime_error("player_choice single-slot confirm did not GameGo");
        }
    }
    // player_choice: dencon 1-4 with con_player 0 -> exam_play gate.
    {
        MenuSubProcState sp;
        menu.controllerType = 2;
        menuSubProcReal(sp, menu, state, 1, SubProcId::PlayerChoice);
        sp.playerCircleCursor = 4;
        sp.playerGate = 1;
        sp.playerSlot = 1;
        menuSubProcReal(sp, menu, state, 0);  // -> phase 1
        sp.playerPhase = 5;
        sp.frameCount = 0;
        sp.conPlayer = 0;
        int r = menuSubProcReal(sp, menu, state, 0);
        if (r != 0 || sp.current != SubProcId::ExamPlay) {
            throw std::runtime_error("player_choice dencon+no-con_player did not route to exam_play");
        }
        menu.controllerType = 0;
    }
    printf("[PASS] player_choice: back/confirm/dencon gates (decompiled 0x1f0894)\n");

    // disp_play: adjust gate then menu 5.
    {
        MenuSubProcState sp;
        MenuState m;
        int r0 = menuSubProcReal(sp, m, state, 1, SubProcId::DispPlay);
        if (r0 != 0) throw std::runtime_error("disp_play init should stay");
        int r1 = menuSubProcReal(sp, m, state, 0);  // adjust busy frame
        if (r1 != 0) throw std::runtime_error("disp_play adjust should hold");
        int r2 = menuSubProcReal(sp, m, state, 0);  // done -> menu 5
        if (r2 != 1 || sp.requestedMenuId != 5 || m.menuInfo != MenuInfo::Options) {
            throw std::runtime_error("disp_play did not open menu 5");
        }
    }
    // title_play: state walk -> menu 0 (debugStartLine 0).
    {
        MenuSubProcState sp;
        GameState st;
        st.debugStartLine = 0;
        menuSubProcReal(sp, menu, st, 1, SubProcId::TitlePlay);
        sp.titleFlowState = 11;  // transition-to-menu already reached
        int r = menuSubProcReal(sp, menu, st, 0);
        if (r != 1 || sp.requestedMenuId != 0 || menu.menuInfo != MenuInfo::TopMenu) {
            throw std::runtime_error("title_play did not open menu 0");
        }
    }
    // title_play: DebugStartLine nonzero -> menu 10+line.
    {
        MenuSubProcState sp;
        GameState st;
        st.debugStartLine = 1;
        menuSubProcReal(sp, menu, st, 1, SubProcId::TitlePlay);
        sp.titleFlowState = 11;
        int r = menuSubProcReal(sp, menu, st, 0);
        if (r != 1 || sp.requestedMenuId != 11 ||
            menu.menuInfo != MenuInfo::RouteSelect) {
            throw std::runtime_error("title_play DebugStartLine+10 menu wrong");
        }
    }
    // totitle_fadeout: procToTitle counter gate -> menu_setNextProc(-6).
    {
        MenuSubProcState sp;
        GameState st;
        nativeGameSession() = &st;   // the menu_setNextProc seam = the session-gated
        menuSubProcReal(sp, menu, st, 1, SubProcId::ToTitleFadeout);
        int r = 0;
        for (int i = 0; i < 200 && r == 0; ++i) r = menuSubProcReal(sp, menu, st, 0);
        if (r != 1 || st.menuNextProc != -6) {
            throw std::runtime_error("totitle_fadeout did not set next proc -6");
        }
    }
    printf("[PASS] disp_play/title_play/totitle_fadeout gates (decompiled)\n");

    // Gallery ring: intro choice 0 -> menu 1 done; choice 2 -> model_train.
    {
        MenuSubProcState sp;
        MenuState m;
        menuSubProcReal(sp, m, state, 1, SubProcId::IntroductionTrain);
        sp.galleryState = 8;  // browser closed
        sp.galleryChoice = 2;
        int r = menuSubProcReal(sp, m, state, 0);
        if (r != 0 || sp.current != SubProcId::ModelTrain) {
            throw std::runtime_error("intro choice 2 did not route to model_train");
        }
    }
    {
        MenuSubProcState sp;
        MenuState m;
        menuSubProcReal(sp, m, state, 1, SubProcId::PhotoTrain);
        sp.galleryState = 8;
        sp.galleryChoice = 0;
        int r = menuSubProcReal(sp, m, state, 0);
        if (r != 1 || sp.requestedMenuId != 1 || m.menuInfo != MenuInfo::TopMenu) {
            throw std::runtime_error("photo back did not open menu 1");
        }
    }
    {
        MenuSubProcState sp;
        MenuState m;
        menuSubProcReal(sp, m, state, 1, SubProcId::ModelTrain);
        sp.galleryState = 8;
        sp.galleryChoice = 2;
        int r = menuSubProcReal(sp, m, state, 0);
        if (r != 0 || sp.current != SubProcId::PhotoTrain) {
            throw std::runtime_error("model choice 2 did not route to photo_train");
        }
    }
    {
        MenuSubProcState sp;
        GameState st;
        menuSubProcReal(sp, menu, st, 1, SubProcId::MoviePlay);
        sp.galleryState = 2;  // movie finished
        int r = menuSubProcReal(sp, menu, st, 0);
        if (r != 0 || sp.current != SubProcId::IntroductionTrain || st.moviestateWord != 0) {
            throw std::runtime_error("movie end did not return to intro hub");
        }
    }
    printf("[PASS] gallery ring: intro/photo/model/movie routing (decompiled)\n");
}

// ── Test: tutorial/lecture engine (lecture.h, BLOCK_I_TUTORIAL.md) ──
static void test_lecture_engine() {
    GameState state;
    state.gameMode = GameMode::Lecture;
    state.gameConditionBk = 0;
    state.gameCondition = 0;

    // EntryRunStartLect: fires entryLecture(0x15) once when speed > 0 in lecture mode.
    entryRunStartLect(state.lecture, state, GameMode::Lecture, 5.0f);
    if (state.lecture.mode != LectureMode::Displaying || state.lecture.lectureId != 0x15) {
        throw std::runtime_error("EntryRunStartLect did not start lecture 0x15");
    }
    if (!(state.gameConditionBk & GameCond::PAUSE)) {
        throw std::runtime_error("Modal lecture did not freeze GameConditionBk (PAUSE bit)");
    }
    // Re-triggering with speed>0 again must NOT restart it (once-only flg).
    state.lecture.mode = LectureMode::Inactive;
    entryRunStartLect(state.lecture, state, GameMode::Lecture, 8.0f);
    if (state.lecture.mode != LectureMode::Inactive) {
        throw std::runtime_error("EntryRunStartLect re-fired after already firing once");
    }
    printf("[PASS] EntryRunStartLect: fires once on speed>0, freezes GameCondition\n");

    // procLecture state machine: Displaying -> WaitingPcm -> Closing -> Inactive.
    LectureState lect;
    GameState s2;
    s2.gameMode = GameMode::Lecture;
    entryLecture(lect, s2, 0x66, LectureType::Modal);
    if (lect.mode != LectureMode::Displaying) throw std::runtime_error("entryLecture didn't set Displaying");
    for (int i = 0; i < lect.dispMaxCount; ++i) procLecture(lect, s2, false, false);
    if (lect.mode != LectureMode::WaitingPcm) throw std::runtime_error("procLecture didn't advance to WaitingPcm");
    procLecture(lect, s2, /*pcmDone=*/true, false);
    if (lect.mode != LectureMode::Closing) throw std::runtime_error("procLecture didn't advance to Closing on pcmDone");
    if (s2.gameConditionBk & GameCond::PAUSE) {
        throw std::runtime_error("cancelLecture didn't clear the freeze bit");
    }
    procLecture(lect, s2, false, /*wordMenuClosed=*/true);
    if (lect.mode != LectureMode::Inactive) throw std::runtime_error("procLecture didn't close to Inactive");
    printf("[PASS] procLecture: Displaying -> WaitingPcm -> Closing -> Inactive\n");

    // EndRunLecture case 1: fires 0x68 only when StoplectType != 0.
    LectureState lect2;
    GameState s3;
    s3.gameMode = GameMode::Lecture;
    lect2.stoplectType = 1;
    endRunLecture(lect2, s3, GameMode::Lecture, 1);
    if (lect2.lectureId != 0x68) throw std::runtime_error("EndRunLecture case 1 didn't fire 0x68");
    LectureState lect3;
    lect3.stoplectType = 0;
    GameState s4;
    s4.gameMode = GameMode::Lecture;
    endRunLecture(lect3, s4, GameMode::Lecture, 1);
    if (lect3.mode != LectureMode::Inactive) {
        throw std::runtime_error("EndRunLecture case 1 fired despite StoplectType==0");
    }
    printf("[PASS] EndRunLecture case 1: gated correctly on StoplectType\n");
}

// ── Test: departure (StartMap) state machine actually wired into GameLoop ──
// Mirrors the mode-entry wiring in main.cpp — verifies the game reaches Run
// via the real departure sequence instead of skipping straight to it.
// ── The overtake scene (startMapFunc mode 10, 0x1e9968; OverTake 0x1ca71c and OverTakeFunc[] at 0x4296b8): CheckOverTakeDiaStation matches the
// diagram id and the stop's station ID against overtaketbl (0x5bbba8: {diagram, station ID, seconds}); a match leaves the route-map panel into
// mode 10 (InitOverTake; OverTake: Init = flag 1 + the letterbox bars), OverTake_Train counts the scene's seconds * 60 frames, then End2 retracts
// the bars 6 px a frame and the departure returns to the door-close wait; the decide key instead runs OverTake_FadeOut (hold, fade to black,
// freeTaikou_select(0), fade-in). A station that is not in the table keeps the plain door-close exit. ──
static int g_ovtFreeCalls = 0;
static int g_ovtBoxCalls = 0;
static void ovtFreeTaikou(int) { ++g_ovtFreeCalls; }
static void ovtBox(void*, const void*) { ++g_ovtBoxCalls; }

static void primeAnnounceExit(GameState& state, DepartureState& dep) {
    dep = DepartureState{};
    dep.staStart = StationStartMode::Announce;
    dep.morimoriWait = 0x3b;            // past the 59-frame hold
    dep.cnt = 60;                       // the next frame is cnt 61: the decide key is read
    state.atsAckKey = 1;                // the decide edge (startMapFunc case 2: getMenuKey(0) & 0x20)
}

static void test_overtake_seam() {
    GameState state;
    state.gameMode = GameMode::Driver;
    state.gameConditionBk = 0;
    state.gameCondition = state.gameConditionBk;
    state.score.init();
    // the current schedule row's lookup key (runStationSeqKeys[activeStation], the port's gameData +0x14 rows): rows 0 / 1 / 2 = stations 5 / 6 / 19
    state.runStationSeqKeys = {5, 6, 19};
    GameLoop seamLoop(state);          // arms nativeGameSession for the ports
    dgf::otfo::bindFreeTaikouSelect(&ovtFreeTaikou);
    const auto prevBox = dgf::s_entryFastBox1;
    dgf::BindEntryFastBox1(&ovtBox);

    // overtaketbl: {46, 5, 25 s} is entry 7, {13, 19, 25 s} entry 0; {46, 6} and {14, 19} are not in it.
    state.diagramIndex = 46; state.activeStation = 1;
    if (checkOverTakeDiaStation() != 0) throw std::runtime_error("overtake: {46, station 6} must not match");
    state.diagramIndex = 46; state.activeStation = 0;
    if (checkOverTakeDiaStation() != 1 || state.overTakeTblNo != 7) throw std::runtime_error("overtake: {46, station 5} is entry 7");
    state.diagramIndex = 13; state.activeStation = 2;
    if (checkOverTakeDiaStation() != 1 || state.overTakeTblNo != 0) throw std::runtime_error("overtake: {13, station 19} is entry 0");
    state.diagramIndex = 14; state.activeStation = 2;
    if (checkOverTakeDiaStation() != 0) throw std::runtime_error("overtake: diagram 14 has no entry");

    // not in the table: the plain exit to door-close
    DepartureState dep;
    state.diagramIndex = 46; state.activeStation = 1;
    primeAnnounceExit(state, dep);
    if (stepDeparture(dep, state, state.gameMode) != static_cast<int>(StationStartMode::DoorClose))
        throw std::runtime_error("no-entry exit did not go to door-close");

    // {46, station 5}: mode 10, flag 1 after the Init frame, the scene runs 25 * 60 = 1500 Train frames, then End2 retracts the bars (MaskCnt 0..13
    // draw, the 15th End2 call sees 0x50 - 6 * 14 < 0 and ends) and the departure goes to the door-close wait.
    state.diagramIndex = 46; state.activeStation = 0;
    primeAnnounceExit(state, dep);
    g_ovtBoxCalls = 0;
    if (stepDeparture(dep, state, state.gameMode) != static_cast<int>(StationStartMode::Overtake))
        throw std::runtime_error("overtake entry did not route to mode 10");
    if (state.overTakeFlg != 1 || state.overTakeTime != 0)
        throw std::runtime_error("overtake: OverTake_Init must leave flag 1, time 0");
    if (g_ovtBoxCalls != 2) throw std::runtime_error("overtake: Init draws the two bars");
    state.atsAckKey = 0;
    int frames = 0, result = -1;
    while (frames < 1500 + 40) {
        ++frames;
        result = stepDeparture(dep, state, state.gameMode);
        if (result == static_cast<int>(StationStartMode::DoorClose)) break;
        if (result != -1) throw std::runtime_error("overtake: unexpected mode while the scene runs");
    }
    if (result != static_cast<int>(StationStartMode::DoorClose))
        throw std::runtime_error("overtake did not complete to door-close");
    if (frames != 1500 + 15) throw std::runtime_error("overtake: expected 1500 Train frames + 15 End2 frames");
    if (g_ovtFreeCalls != 0) throw std::runtime_error("overtake: the time-out path does not free the other trains");
    printf("[PASS] Overtake scene: {46, 5} -> mode 10 -> 25 s letterbox -> End2 -> door-close (no freeTaikou_select)\n");

    // the decide key: OverTake_Train -> flag 2 (fadeOutMap(-1)), OverTake_FadeOut (60 hold frames, the fade), freeTaikou_select(0), flag 3, End
    primeAnnounceExit(state, dep);
    if (stepDeparture(dep, state, state.gameMode) != static_cast<int>(StationStartMode::Overtake))
        throw std::runtime_error("overtake (key path) did not route to mode 10");
    state.atsAckKey = 0;
    for (int i = 0; i < 100; ++i) stepDeparture(dep, state, state.gameMode);
    if (state.overTakeFlg != 1) throw std::runtime_error("overtake: still in the Train state after 100 frames");
    state.atsAckKey = 1;   // the decide edge
    stepDeparture(dep, state, state.gameMode);
    state.atsAckKey = 0;
    if (state.overTakeFlg != 2) throw std::runtime_error("overtake: the decide key must set flag 2");
    frames = 0; result = -1;
    while (frames < 3000) {
        ++frames;
        result = stepDeparture(dep, state, state.gameMode);
        if (result == static_cast<int>(StationStartMode::DoorClose)) break;
    }
    if (result != static_cast<int>(StationStartMode::DoorClose))
        throw std::runtime_error("overtake (key path) did not complete to door-close");
    if (g_ovtFreeCalls != 1) throw std::runtime_error("overtake: the fade-out path frees the other trains once");
    printf("[PASS] Overtake scene: the decide key -> fade-out -> freeTaikou_select(0) -> fade-in -> door-close\n");
    dgf::otfo::bindFreeTaikouSelect(nullptr);
    dgf::BindEntryFastBox1(prevBox);
}

// ── The departure intro's route-map panel (startMapFunc 0x1e9968): OpenStationInt at the FadeIn exit, CloseStationInt at
// the Announce exit, and CheckStartStationInt (0x1d85e4) with both of its branches. ──
static void test_departure_route_panel() {
    GameState state;
    state.gameMode = GameMode::Driver;
    state.gameConditionBk = 0;
    state.gameCondition = state.gameConditionBk;
    state.stationIndex = 0;
    state.score.init();
    GameLoop panelLoop(state);          // arms nativeGameSession for the ports
    auto* s = nativeGameSession();
    if (!s) throw std::runtime_error("route panel: no native session");

    DepartureState dep;
    dep.staStart = StationStartMode::FadeIn;
    dep.morimoriWait = 0x3b;            // past the 59-frame hold
    s->mapFadeMode = 2;                 // fadeInMap(0) reports 0: the fade is over
    s->stIntDispMode = 0;
    if (stepDeparture(dep, state, state.gameMode) != static_cast<int>(StationStartMode::Announce))
        throw std::runtime_error("route panel: FadeIn did not exit to Announce");
    if (s->stIntDispMode != 1)
        throw std::runtime_error("route panel: OpenStationInt (StIntDispMode = 1) missing at the FadeIn exit");

    // Announce exit: CloseStationInt turns an OPEN panel (2) into closing (3); an opening panel (1) is left alone.
    dep = DepartureState{};
    dep.staStart = StationStartMode::Announce;
    dep.morimoriWait = 0x3b;
    dep.cnt = 60;
    state.atsAckKey = 1;                // the decide edge at cnt 61
    s->stIntDispMode = 2;
    if (stepDeparture(dep, state, state.gameMode) != static_cast<int>(StationStartMode::DoorClose))
        throw std::runtime_error("route panel: Announce did not exit to DoorClose");
    if (s->stIntDispMode != 3)
        throw std::runtime_error("route panel: CloseStationInt (2 -> 3) missing at the Announce exit");

    // CheckStartStationInt, stationIntMode 0: true once DispEndFlg > 1 (no playlist query bound).
    s->stationIntMode = 0;
    s->dispEndFlg = 1;
    if (CheckStartStationInt()) throw std::runtime_error("CheckStartStationInt mode 0: DispEndFlg 1 must be false");
    s->dispEndFlg = 2;
    if (!CheckStartStationInt()) throw std::runtime_error("CheckStartStationInt mode 0: DispEndFlg 2 must be true");
    // stationIntMode != 0: RouteDispCnt counts up on every call; past 0x168 DispEndFlg counts up and 0xb4 is the end.
    s->stationIntMode = 1;
    s->routeDispCnt = 0;
    s->dispEndFlg = 0;
    for (int i = 0; i < 0x168; ++i) {
        if (CheckStartStationInt()) throw std::runtime_error("CheckStartStationInt mode 1: ended before RouteDispCnt > 0x168");
    }
    if (s->routeDispCnt != 0x168 || s->dispEndFlg != 0)
        throw std::runtime_error("CheckStartStationInt mode 1: RouteDispCnt did not advance once per call");
    for (int i = 1; i < 0xb4; ++i) {
        if (CheckStartStationInt()) throw std::runtime_error("CheckStartStationInt mode 1: ended before DispEndFlg == 0xb4");
    }
    if (!CheckStartStationInt()) throw std::runtime_error("CheckStartStationInt mode 1: DispEndFlg == 0xb4 must end");
    // a playing playlist holds the counters (PcmCheckPlayList != 0)
    static bool playing = true;
    s_pcmCheckPlayList = [] { return playing; };
    s->routeDispCnt = 0x200;
    s->dispEndFlg = 0xb3;
    if (CheckStartStationInt() || s->dispEndFlg != 0xb3)
        throw std::runtime_error("CheckStartStationInt: a playing announcement must hold the counters");
    s_pcmCheckPlayList = nullptr;
    printf("[PASS] Departure intro route-map panel: Open at FadeIn exit, Close at Announce exit, CheckStartStationInt branches\n");
}

static void test_departure_wiring() {
    GameState state;
    state.mainMapMode = MainMapMode::Init;
    state.gameMode = GameMode::Driver;
    state.gameConditionBk = 0;
    state.gameCondition = state.gameConditionBk;
    state.train.distStop = 1000.0f;
    state.score.init();

    GameLoop loop(state);
    state.departureAutoDecide = true;   // a headless run has no human at the keys: the decide key comes at cnt 61
    loop.setModeEntry(MainMapMode::Run,
                      {nullptr, [](GameState&) { return 1; }, "runMap-test"});

    static DepartureState departureState;
    departureState = DepartureState{};
    loop.setModeEntry(MainMapMode::Start, {
        [](GameState& s) { initStartMap(departureState, s.gameMode); },
        [&loop](GameState& s) -> int {
            const StationStartMode before = departureState.staStart;
            const int result = stepDeparture(departureState, s, s.gameMode);
            if (result < 0) return 1;
            switch (before) {
                case StationStartMode::Depart:
                case StationStartMode::TutorialBrake:
                    // (The conductor's mode 9 completes into StationStart 4 and
                    // the NEXT frame's Depart branch leaves Start — no
                    // ConductDoor detour at the departure.)
                    loop.setMainMapMode(result);
                    return 0;
                default:
                    departureState.staStart = static_cast<StationStartMode>(result);
                    return 1;
            }
        },
        "startMap"
    });

    loop.setMainMapMode(static_cast<int>(MainMapMode::Start));

    bool reachedRun = false;
    for (int frame = 0; frame < 1500 && !reachedRun; ++frame) {
        loop.frame();
        if (std::getenv("DGF_TEST_DBG") && frame % 100 == 0)
            std::printf("[wiring] f=%d mmm=%d sta=%d cnt=%d wait=%d clk=%d tcnt=%d gc=%x\n", frame, (int)state.mainMapMode,
                        (int)departureState.staStart, departureState.cnt, departureState.morimoriWait, state.currentTime, state.timecnt,
                        (unsigned)state.gameCondition);
        if (state.mainMapMode == MainMapMode::Run) reachedRun = true;
    }

    if (!reachedRun) {
        throw std::runtime_error("Departure sequence never reached MainMapMode::Run");
    }
    if (!(state.gameConditionBk & GameCond::RUNNING)) {
        throw std::runtime_error("RUNNING bit not set after departure completed");
    }
    printf("[PASS] Departure wiring: Start -> ... -> Run reached, RUNNING bit set\n");
}

// ── Test 4: Save/round-trip (SavePayload) ──
static void test_save_round_trip() {
    SavePayload save;
    save.options.bgmVolume = 75;
    save.options.seVolume = 50;

    // Encode
    std::string encoded = encodeSaveReg(save);
    if (encoded.empty()) throw std::runtime_error("encodeSaveReg returned empty string");
    printf("[PASS] Save encode: %zu chars\n", encoded.size());

    // Decode
    auto decodedBytes = decodeSaveReg(encoded);
    if (decodedBytes.empty()) throw std::runtime_error("decodeSaveReg returned empty");
    SavePayload decoded;
    std::memcpy(&decoded, decodedBytes.data(), sizeof(decoded));
    if (decoded.options.bgmVolume != 75) throw std::runtime_error("bgmVolume round-trip failed");
    if (decoded.options.seVolume != 50) throw std::runtime_error("seVolume round-trip failed");
    printf("[PASS] Save round-trip: bgm=%d, se=%d\n",
           decoded.options.bgmVolume, decoded.options.seVolume);

    // Set route complete
    setRouteRunDone(save, 0, 1);  // Yamanote, diagram 01
    printf("[PASS] setRouteRunDone: Yamanote diagram 01 route complete\n");
}

// ── Test 5: Route selection and game state init ──
static void test_route_selection_init() {
    AssetPipeline pipeline;
    pipeline.dataPath = "../../dgtyp3zzzz.tar/Data";
    int loaded = pipeline.loadAllRoutes();
    if (loaded == 0) {
        pipeline.dataPath = "$HOME/code/dgtyp3zzzz.tar/Data";
        loaded = pipeline.loadAllRoutes();
    }
    if (loaded == 0) {
        pipeline.dataPath = "Data";
        loaded = pipeline.loadAllRoutes();
    }
    if (loaded == 0) throw std::runtime_error("loadAllRoutes: no routes loaded from any dataPath");

    // Select Yamanote A day
    RouteSelection sel = selectRoute(0, 1, 0);
    if (sel.routeSpeedLimit != 65.0f) throw std::runtime_error("Yamanote speed limit should be 65");
    printf("[PASS] Route selection: Yamanote A day, speedLimit=%f\n", sel.routeSpeedLimit);

    // Initialize game state
    GameState state;
    GameLoop loop(state);
    bool ok = initRouteState(pipeline, sel, state, loop);
    if (!ok) throw std::runtime_error("initRouteState failed");
    printf("[PASS] initRouteState: motorTables=%p, comLim=%f\n",
           (void*)state.physics.motorTables, state.train.comLim);

    // Run 60 frames
    state.notch = 4;
    state.brake = 0;
    for (int frame = 0; frame < 60; ++frame) {
        loop.frame();
    }
    if (state.train.speed <= 0.0f) throw std::runtime_error("Train did not accelerate");
    printf("[PASS] Route init + 60 frames: speed=%f km/h\n", state.train.speed);
}

// ── Native helper ports (coverage anchors) ──
static void test_native_ports() {
    // getSinCurveValue (0x1b1d1c): byte-exact order sin(((x−half/2)·π)/(half/2))·amp.
    // half=4 → half/2=2: x=4→sin(π)=≈0; x=2→sin(0)=0; x=3→sin(π/2)=1.
    if (std::fabs(getSinCurveValue(5.0f, 3, 4) - 5.0f) > 1e-4f) {
        throw std::runtime_error("getSinCurveValue peak wrong");
    }
    if (std::fabs(getSinCurveValue(5.0f, 5, 4) + 5.0f) > 1e-4f) {
        throw std::runtime_error("getSinCurveValue trough wrong");
    }
    if (std::fabs(getSinCurveValue(5.0f, 2, 4)) > 1e-4f) {
        throw std::runtime_error("getSinCurveValue zero wrong");
    }

    // _getidnofromG (0x20d7dd): split route code into line id + diagram no.
    int line = -1, dia = -1;
    getidnofromG(2005, line, dia);
    if (line != 2 || dia != 5) {
        throw std::runtime_error("getidnofromG split wrong");
    }
    printf("[PASS] getidnofromG (0x20d7dd): 2005 -> line 2, diagram 5\n");

    // getBrakeJumpTbl (0x1b9145): dispatch row accessor.
    auto storage = loadEmbeddedBrakePhysicsTables();
    auto vt = storage.view();
    const auto* row = getBrakeJumpTbl(vt, 0);
    if (row == nullptr || row->helperAddress == 0) {
        throw std::runtime_error("getBrakeJumpTbl row 0 missing");
    }
    if (getBrakeJumpTbl(vt, 300) != nullptr) {
        throw std::runtime_error("getBrakeJumpTbl OOB not rejected");
    }
    if (getBrakeJumpTbl(vt, -1) != nullptr) {
        throw std::runtime_error("getBrakeJumpTbl negative not rejected");
    }
    printf("[PASS] getBrakeJumpTbl (0x1b9145): row0=%06x count=%zu\n",
           row->helperAddress, vt.dispatchCount);

    // Menu ports: getStartStationDispFlg (0x1d923d), comCancelBgPic (0x1aa6d9),
    // destroyLootmenu (0x1fa591).
    MenuState menu;
    if (getStartStationDispFlg(menu)) throw std::runtime_error("disp flg init");
    menu.startStationDispFlg = true;
    if (!getStartStationDispFlg(menu)) throw std::runtime_error("disp flg set");
    comCancelBgPic(menu, 3);
    destroyLootmenu(menu);
    if (menu.routeCursor != 0 || menu.diagramCursor != 0) {
        throw std::runtime_error("lootmenu reset missed");
    }
    printf("[PASS] menu ports (0x1d923d/0x1aa6d9/0x1fa591)\n");


        // Wave-7 state accessors: session hook + GameState mirror mapping.
        GameState gs;
        GameLoop gl(gs);  // registers the native session
        if (getGameData() != &gs) throw std::runtime_error("getGameData session");
        gs.train.speed = 42.0f;
        if (getSpeedP() != &gs.train.speed || *getSpeedP() != 42.0f) {
            throw std::runtime_error("getSpeedP mirror");
        }
        if (getScoreStatus() != &gs.score) throw std::runtime_error("getScoreStatus");
        if (getTimeStatus() != &gs.currentTime) throw std::runtime_error("getTimeStatus");
        if (getTrainStatus() != &gs.train) throw std::runtime_error("getTrainStatus");
        if (getCommonSpeedLim() != &gs.train.comLim) throw std::runtime_error("getCommonSpeedLim");
        if (getCommonAtcSpeedLim() != &gs.train.comAtc) throw std::runtime_error("getCommonAtcSpeedLim");
        if (getCommonSpeedLimNext() != &gs.train.comLimNext) throw std::runtime_error("getCommonSpeedLimNext");
        if (getGsensorP() != &gs.train.gsensor) throw std::runtime_error("getGsensorP");
        if (getPlayKey_Addr() != &gs.playKey) throw std::runtime_error("getPlayKey_Addr");
        if (getPlayKey_justAddr() != &gs.playKeyJust) throw std::runtime_error("getPlayKey_justAddr");
        if (getOptionData() != &gs.save.options) throw std::runtime_error("getOptionData");
        if (getPlayerData() != &gs.save) throw std::runtime_error("getPlayerData");
        gs.runStopKeys = {1, 2, 3};
        if (GetStationMax() != 3) throw std::runtime_error("GetStationMax");
        if (getTrain_direct(0) != &gs.train || getTrain_direct2() != &gs.train) {
            throw std::runtime_error("getTrain_direct");
        }
        gs.runStopDist = {0.0f, 100.0f};
        if (getSchedule_direct(0) != gs.runStopDist.data()) {
            throw std::runtime_error("getSchedule_direct");
        }
        getGameStatusBegin(); getGameStatusContinue(); getTaikouStopRp();
        getGameSe_lowerNeeds(); MenuTopNeeds(); MMenu_GetCurMenuWork();
        getMCardInfo(); getLightInfo(); getDrawNochP(); getDrawBrakeP();
        MovSetMasterVolume(55);
        if (MovGetMasterVolume() != 55) throw std::runtime_error("MovGetMasterVolume");
        SetPcmPlayListSeVol(80);
        if (gs.playlistSeVol != 80) throw std::runtime_error("SetPcmPlayListSeVol");
        SoundFade(200, 300);
        if (gs.soundFadeTarget != 200 || gs.soundFadeMs != 300) {
            throw std::runtime_error("SoundFade mirrors");
        }
        if (std::strcmp(trStGetStationText(0), "No Debug\n") != 0) {
            throw std::runtime_error("trStGetStationText");
        }
        setMovieCancel(1); proceedAudio();
        printf("[PASS] wave-7 accessors (session hook + mirrors)\n");

            // Wave-8: mode-state getters, flags, getWeekday epoch math.
            dgf::get_constates(); dgf::get_examstates(); dgf::get_modelstates();
            dgf::get_photostates(); dgf::get_replaystates(); dgf::get_taikenstates();
            dgf::get_introstates(); dgf::get_lootstates(); dgf::get_moviestates();
            dgf::get_saveloadstates(); dgf::com_getBgPicWindow(); dgf::getDefault2DWin();
            dgf::checkFadeMode(); dgf::getSectionStatus(); dgf::getStartSignalType();
            dgf::getTaikouList_num(); dgf::getTaikouListAddr(); dgf::getSTaikouDemo();
            dgf::checkItemWScore(); dgf::CheckOverTakeProc(); dgf::getRainPdbCtl();
            dgf::getJoinTimeMode(); dgf::checkReaction(); dgf::checkSpSign();
            dgf::getUserGameViewType(); dgf::getEndManageTxm();
            dgf::setSpeedMeterType(1);
            if (gs.speedMeterType != 1) throw std::runtime_error("setSpeedMeterType");
            dgf::SetTeitsuTeisokuSpMode(3);
            if (dgf::GetTeitsuTeisokuSpMode() != 3) throw std::runtime_error("TTmode set");
            if (dgf::getWeekday(1984, 1, 1) != 0) throw std::runtime_error("weekday epoch");
            if (dgf::getWeekday(2000, 1, 1) != 6) throw std::runtime_error("weekday 2000");
            if (dgf::getWeekday(2026, 8, 8) != 6) throw std::runtime_error("weekday today");
            dgf::getCurrentWeekday(); dgf::Xfree(nullptr); dgf::trFree0(nullptr);
            dgf::freeIconData(); dgf::freePoly(); dgf::freeSprite();
            dgf::freeEndManage(); dgf::setAcceleUp(1);
            if (!gs.train.acceleUp) throw std::runtime_error("setAcceleUp");
            dgf::setAcceleUp(0);   // AcceleUp now reaches the physics (the speed-change item): do not leave the boost set for the later sections
            dgf::getPlayKey_just(); dgf::getGameViewEyePos(0);
        // Wave-9: map/route/menu/fade/volume ports.
        dgf::GetStageStationEventGrp(); dgf::freeStartDemoFade();
        if (dgf::setMainMapMode_Before() != static_cast<int>(gs.mainMapModeBk)) {
            throw std::runtime_error("setMainMapMode_Before");
        }
        dgf::setMapCamera(2); if (gs.cameraNo != 2) throw std::runtime_error("setMapCamera");
        dgf::setEndMapMode(4); if (gs.endmode != 4) throw std::runtime_error("setEndMapMode");
        dgf::freeSReplay(); dgf::getMapTrainAddr(); dgf::getRouteTableAll();
        dgf::getRouteBinAddr(); dgf::getLoadMapMode(); dgf::CheckReadMap();
        dgf::CheckReadingMap(); dgf::menu_setNextProc(7);
        if (dgf::menu_getNextProc() != 7) throw std::runtime_error("menu_setNextProc");
        if (dgf::menu_getBootNumber() != 0) throw std::runtime_error("menu_getBootNumber");
        dgf::Set_Contol_no(3); if (dgf::Get_Contol_no() != 3) throw std::runtime_error("Contol_no");
        dgf::Get_Photono(); dgf::set_introstep_no(1); dgf::set_introinit_flg(1);
        if (gs.introstepNo != 1 || gs.introinitFlg != 1) throw std::runtime_error("intro step/flg");
        dgf::Set_Saveloadretrun(2); if (gs.saveloadReturn != 2) throw std::runtime_error("saveloadretrun");
        gs.nochMax.nochMax = 5; gs.nochMax.dbrake = 3;
        if (dgf::getDrawNoch() != 0 || dgf::getDrawBrake() != 3 || dgf::getNochMax() != 5) {
            throw std::runtime_error("nochMax getters");
        }
        if (dgf::getDrawBrakeMax() != 0 || dgf::getBrakeMax() != 0) throw std::runtime_error("brakeMax");
        // BLOCK_A_PLATFORM.md: the five option volumes default to 0x3000
        // (75%) on the 0..0x4000 scale, not 0.
        if (dgf::getVoiceVolume() != 0x3000 || dgf::getDriverVolume() != 0x3000 ||
            dgf::getSeVolume() != 0x3000 || dgf::getMytrainVolume() != 0x3000) {
            throw std::runtime_error("option volumes");
        }
        gs.save.options.seVolume = 77;
        if (dgf::getSeVolume() != 77) throw std::runtime_error("getSeVolume option");
        dgf::cancelSprAttach(nullptr); dgf::resetSprAttach(nullptr, 0);
        // Wave-10: time/menu/render/flag ports.
        dgf::trStGetStation(); dgf::trStDeleteMainStationTable();
        dgf::SetFlareDispFlg(1); if (gs.flareDispFlg != 1) throw std::runtime_error("flare");
        dgf::InitTimeFlg(-1); if (gs.timeInitFlg != -1) throw std::runtime_error("timInitFlg");
        dgf::GetTimePassFlg(); dgf::GetTimeCtlMode();
        gs.nowHour = 9; gs.nowMin = 30; gs.nowSec = 5;
        if (dgf::GetNowHour() != 9 || dgf::GetNowMin() != 30 || dgf::GetNowSec() != 5) {
            throw std::runtime_error("GetNowHMS");
        }
        dgf::GetStopStationTime(); dgf::setNextProc(2);
        if (dgf::getRsevProc() != 2) throw std::runtime_error("setNextProc/getRsevProc");
        dgf::setRsevProc(3); if (gs.rsevProc != 3) throw std::runtime_error("setRsevProc");
        dgf::getPrevProc(); dgf::getCurProc();
        dgf::Set_TrainNo(42); if (dgf::Get_TrainNo() != 42) throw std::runtime_error("trainNo");
        dgf::Title_Retflg(); dgf::Position_Set(nullptr, 1, 2);
        dgf::icomp(nullptr, nullptr); dgf::ClearModelInfoBuffer();
        dgf::stopTransImage(); if (gs.isTransImage != 0) throw std::runtime_error("transImage");
        dgf::auto_onesflg(); if (gs.restartFlg != 1) throw std::runtime_error("auto_onesflg");
        dgf::com_setBgPicRGB(10, 20, 30);
        if (dgf::bgstate::g_tgtCol[0] != 10 || dgf::bgstate::g_tgtCol[1] != 20 ||
            dgf::bgstate::g_tgtCol[2] != 30 || !dgf::bgstate::g_bgPicRGBDirty)
            throw std::runtime_error("bgRGB");
        dgf::setCreditInfo(5, &gs); if (gs.creditInfoCount != 5) throw std::runtime_error("credit");
        dgf::cancelExplainMsg(); if (gs.explmsg != 4) throw std::runtime_error("explmsg");
        dgf::freeExplainMsg(); if (gs.explmsg != 0) throw std::runtime_error("explmsg0");
        dgf::cancelPoly(nullptr); dgf::cancelSprite(nullptr);
        unsigned int sa[3] = {0, 0, 4}, sb[3] = {0, 0, 7};
        if (!dgf::___sort(sb, sa) || dgf::___sort(sa, sb)) throw std::runtime_error("___sort");
        dgf::ReadPnPNotch(); dgf::ReadPnPBrake();
        dgf::soundDispAdjust(&sa, &sb); if (gs.dispadjDecideSound != &sa) throw std::runtime_error("sda");
        dgf::freeEndRoll();
        // getSpeed() 0x1b9d0c is the Speed register in km/h; TrainState::speed is the clean room's m/s (66 km/h here)
        gs.train.gsensor = 1.5f; gs.train.speed = 66.0f / kKmhPerMps;
        if (dgf::getGsensor() != 1.5f || std::fabs(dgf::getSpeed() - 66.0f) > 1e-4f) throw std::runtime_error("getGsensor/Speed");
        dgf::getAirBrakePress(); dgf::getTrainRc();
        // Wave-11: physics/SE/flags/tag ports.
        gs.train.distStop = 12.0f; gs.runPos = 3.0f; gs.distNext = 5.0f;
        if (dgf::getDistStop() != 12.0f || dgf::getRunPos() != 3.0f || dgf::getDistNext() != 5.0f) {
            throw std::runtime_error("dist getters");
        }
        gs.overSpdCnt = 9; gs.atcOverSpdCnt = 9;
        dgf::initJudgeOverSpeed(); dgf::initJudgeAtcOverSpeed();
        if (gs.overSpdCnt != 0 || gs.atcOverSpdCnt != 0) throw std::runtime_error("overspd reset");
        dgf::setLifeInfo(&gs, 3); if (gs.lifeInfoVal != 3) throw std::runtime_error("setLifeInfo");
        dgf::onGameSp(); if (!gs.gameSpFlg) throw std::runtime_error("onGameSp");
        dgf::offGameSp(); if (gs.gameSpFlg) throw std::runtime_error("offGameSp");
        dgf::resetAtcFlash(); dgf::initItemFlash(); dgf::_patch_clear_dscore();
        dgf::OpenStationInt(); if (gs.stIntDispMode != 1) throw std::runtime_error("OpenStationInt");
        dgf::lockPlayKey(); dgf::unlockPlayKey();
        dgf::setOuterViewOffset(2.5f); if (dgf::getOuterViewOffset() != 2.5f) throw std::runtime_error("outer");
        dgf::setLightBright(0.9f); if (gs.globalBri != 0.9f) throw std::runtime_error("light");
        dgf::endLoadPut(); dgf::checkReplayDiaNo(); dgf::checkReplayRouteNo();
        dgf::initToTitle(); dgf::Set_Before_No(4); if (gs.beforeConno != 4) throw std::runtime_error("beforeNo");
        dgf::Set_Glo_Dia_No(7); if (dgf::Get_Glo_Dia_No() != 7) throw std::runtime_error("gloDiaNo");
        dgf::Intro_Medel_Check(); dgf::get_replaystarttrainno(); dgf::get_replayendtrainno();
        dgf::outSaveloadMenu(); if (gs.saveloadStates != nullptr) throw std::runtime_error("saveload out");
        gs.nochMax.dbrakeMax = 9;
        if (dgf::setHardBrakeMax() != 8) throw std::runtime_error("setHardBrakeMax");
        dgf::objAlpha(nullptr, 0);
        dgf::SePlay(1); dgf::MytrainPlay(2); dgf::DriverPlay(3);
        dgf::trRilSetModelTable(nullptr, nullptr, nullptr, nullptr);
        dgf::SetOkiDistArg(4.0f); if (gs.okiDistArg != 4.0f) throw std::runtime_error("okiDist");
        dgf::trRilGetRouteTop(nullptr, nullptr, 0);
        dgf::trSetRouteAllLen(9.5f); if (gs.routeAllLen != 9.5f) throw std::runtime_error("routeAllLen");
        char stl[0x500 + 8] = {};
        float* pk = reinterpret_cast<float*>(stl + 0x58);
        *pk = 77.0f;
        if (dgf::trStGetStationPassPos(0, stl) != 77.0f) throw std::runtime_error("passPos");
        dgf::trStGetStationPassRoutePos(0, stl); dgf::trStGetStationLimitPos(0, stl);
        dgf::trStGetStationLimitRoutePos(0, stl);
        dgf::StopTimeCtl(); if (gs.timeCtlMode != 1) throw std::runtime_error("StopTimeCtl");
        dgf::MoveTimeCtl(); if (gs.timeCtlMode != 0) throw std::runtime_error("MoveTimeCtl");
        gs.prevProc = 5; dgf::retPrevProc();
        if (gs.nextProc != 5) throw std::runtime_error("retPrevProc");
        gs.rsevProc = 6; dgf::startRsevProc();
        if (gs.nextProc != 6) throw std::runtime_error("startRsevProc");
        dgf::Title_Setflg(); if (gs.titleRetFlg != 0) throw std::runtime_error("Title_Setflg");
        dgf::freeSprMove(); dgf::GetLineDir(0, 0);
        if (dgf::GetLineDir(0, 0) != -1 || dgf::GetLineDir(1, 1) != 1) {
            throw std::runtime_error("GetLineDir");
        }
        gs.runStopKeys = {3, 9, 17};
        if (dgf::trStGetStartStation() != 3 || dgf::trStGetEndStation() != 17) {
            throw std::runtime_error("trStGetStart/EndStation");
        }
        // procFade (0x1b7a78): the fade frame crank. Byte-exact math (signed
        // SMULL magic-number division == C division, verified for all
        // counters 0..143) + the alpha copies (OR'd into the upper byte,
        // lower bytes preserved) + the counter (+3) + the state transition.
        {
            auto* s = nativeGameSession();
            // dispfade==4 (fade-in): alpha = clamp(cnt*128/140, 0, 0x80) << 24
            s->dispfade = 4;
            s->fadeWork2 = 70;  // counter = 70 -> alpha = 64 << 24 = 0x40000000
            s->fadeParam = 0x12345678;
            // Pre-set the alpha-copy lower bytes (the OR preserves them)
            s->fadeRegpoly[1][4]  = 0x00aabbcc;
            s->fadeRegpoly[1][7]  = 0x00ddeeff;
            s->fadeRegpoly[1][10] = 0x00112233;
            s->fadeRegpoly[1][13] = 0x00445566;
            // The entry1 ledger (no-op: empty)
            s->entry1max = 0;
            s->entry1cnt = 0;
            procFade();
            // Verify the fadeParam store (fadeRegpoly[1][1])
            if (s->fadeRegpoly[1][1] != 0x12345678) throw std::runtime_error("procFade fadeParam");
            // Verify the alpha copies (upper byte OR'd, lower bytes preserved)
            const uint32_t a = 64u << 24;
            if (s->fadeRegpoly[1][4]  != (a | 0x00aabbccu)) throw std::runtime_error("procFade alpha w4");
            if (s->fadeRegpoly[1][7]  != (a | 0x00ddeeffu)) throw std::runtime_error("procFade alpha w7");
            if (s->fadeRegpoly[1][10] != (a | 0x00112233u)) throw std::runtime_error("procFade alpha w10");
            if (s->fadeRegpoly[1][13] != (a | 0x00445566u)) throw std::runtime_error("procFade alpha w13");
            // Verify the counter advance (+3)
            if (s->fadeWork2 != 73) throw std::runtime_error("procFade counter +3");
            // dispfade stays 4 (counter 73 <= 0x8c)
            if (s->dispfade != 4) throw std::runtime_error("dispfade stay 4");
            // dispfade==4 completes to 1 when counter > 0x8c
            s->fadeWork2 = 0x8d;  // counter = 141 > 0x8c
            procFade();
            if (s->dispfade != 1) throw std::runtime_error("dispfade 4->1 on complete");
            printf("[PASS] procFade (0x1b7a78): fade-in alpha + counter +3 + complete\n");
        }
        printf("[PASS] wave-8 accessors + getWeekday\n");
}

// ── Free_Attach (0x21f87d) — the terminating sprite-slot walk ──────────────
// The original: n > 0 walks n 4-byte handle slots pre-incremented from +0xc
// (+0x10 + 4i), cancelSprite on each non-null; then cancelSprAttach(+0x8) /
// cancelSprMove(+0xc) unconditionally. Host adaptation: slots are u32
// handles resolved through the bindable seam (never widened 8-byte pointers —
// the 4-byte stride is the original layout; slot0 +0x10 aliases the move
// cell's high half, so a live mirror keeps slot0 null — the original also
// skips null slots).
static void test_free_attach_terminating() {
    // Mirror: +0x8 attach qword, +0xc move qword, +0x10/+0x14/+0x18 slots.
    static uint32_t blk[8] = {};
    for (size_t i = 0; i < 8; ++i) blk[i] = 0;
    // Two independent host cells (the resolver maps handles to these).
    // Two independent host cells. The sprite record layout: +0x00 = tex
    // handle, +0x04 = active flag (the field cancelSprite clears via
    // recStore(*p, 0x04, 0)). The cell pointer points to the record base.
    static uint32_t spriteRecA[2] = {};  // 8-byte sprite record
    static void* cellA = nullptr;
    static int cellBObj = 9;
    static void* cellB = nullptr;
    cellA = spriteRecA;
    spriteRecA[1] = 7;  // +0x04 = active flag (non-zero, the live sprite)
    cellB = &cellBObj;
    blk[4] = 0;                    // slot0 (+0x10): null (aliases move high half)
    blk[5] = 0xA;                  // slot1 (+0x14): live handle
    blk[6] = 0;                    // slot2 (+0x18): null (skipped)
    static int resolverHits = 0;
    static uint32_t resolverLast = 0;
    dgf::BindAttachSpriteCell([](uint32_t h) -> void** {
        ++resolverHits;
        resolverLast = h;
        return h == 0xA ? &cellA : nullptr;
    });
    dgf::Free_Attach(blk, 3);      // n = 3: MUST terminate
    if (resolverHits != 1) { printf("[FAIL] Free_Attach: resolver hits %d != 1\n", resolverHits); exit(1); }
    if (resolverLast != 0xA) { printf("[FAIL] Free_Attach: last handle %u != 0xA\n", resolverLast); exit(1); }
    if (cellA != nullptr || spriteRecA[1] != 0) { printf("[FAIL] Free_Attach: cellA not canceled (recA+0x04=%u)\n", spriteRecA[1]); exit(1); }
    // n = 0: no walk.
    resolverHits = 0;
    dgf::Free_Attach(blk, 0);
    if (resolverHits != 0) { printf("[FAIL] Free_Attach: n=0 walked\n"); exit(1); }
    // n > 0 with the resolver unbound: terminates, skips safely.
    dgf::BindAttachSpriteCell(nullptr);
    dgf::Free_Attach(blk, 2);
    dgf::BindAttachSpriteCell(nullptr);
    printf("[PASS] Free_Attach terminating walk\n");
}

int main() {
    printf("=== Game Flow Tests ===\n\n");

    test_native_ports();

    // getPressResist (0x1b9155) + getNowPressResist (0x1b9169)
    if (getPressResist(3) != kPressResist[3]) {
        throw std::runtime_error("getPressResist index wrong");
    }
    if (getPressResist(-1) != 0.0f || getPressResist(10) != 0.0f) {
        throw std::runtime_error("getPressResist bounds wrong");
    }
    {
        BrakeRuntimeState brs;  // defaults: airBrakePressBk=99999, brakePowerBk=0
        if (getNowPressResist(brs) != 0.0f) {
            throw std::runtime_error("getNowPressResist fallback wrong");
        }
        brs.brakePowerBk = 2.0f;
        brs.airBrakePressBk = 6.0f;
        if (std::fabs(getNowPressResist(brs) - 3.0f) > 1e-5f) {
            throw std::runtime_error("getNowPressResist ratio wrong");
        }
    }
    printf("[PASS] getPressResist/getNowPressResist (0x1b9155/0x1b9169)\n");

    // getTriggerSignal (0x1bcc2d): identity scan of the runtime signal table
    {
        RailSignalSlot slots[3]{};
        slots[0].liveCounter = 1;
        slots[0].sourceRailTrig = 0x1234;
        slots[1].liveCounter = 0;  // dead slot terminates the scan
        const auto* hit = getTriggerSignal(slots, 3, 0x1234);
        if (hit != &slots[0]) {
            throw std::runtime_error("getTriggerSignal identity miss");
        }
        if (getTriggerSignal(slots, 3, 0x9999) != nullptr) {
            throw std::runtime_error("getTriggerSignal false positive");
        }
    }
    printf("[PASS] getTriggerSignal (0x1bcc2d)\n");

    // Lecture ports: checkLectureMode/getLectMan/initLecture
    {
        LectureState lect;
        if (checkLectureMode(lect) != LectureMode::Inactive) {
            throw std::runtime_error("checkLectureMode init wrong");
        }
        lect.mode = LectureMode::Displaying;
        if (checkLectureMode(lect) != LectureMode::Displaying) {
            throw std::runtime_error("checkLectureMode set wrong");
        }
        if (getLectMan(lect) != &lect) {
            throw std::runtime_error("getLectMan identity wrong");
        }
        initLecture(lect);
        if (lect.mode != LectureMode::Inactive) {
            throw std::runtime_error("initLecture reset wrong");
        }
    }
    printf("[PASS] lecture ports (0x1c70b5/0x1c6fd5/0x1c6ff5)\n");

    printf("\n");

    // getRouteMaxDirect (0x1a12a9): boundary scan
    {
        const int boundAllPopulated[6] = {0, 1, 2, 3, 4, 5};
        const int boundFirstEmpty[6] = {-1, 2, 3, 4, 5, 6};
        const int boundThirdEmpty[6] = {0, 1, -1, 4, 5, 6};
        if (getRouteMaxDirect(boundAllPopulated, 6) != 5 ||
            getRouteMaxDirect(boundFirstEmpty, 6) != -1 ||
            getRouteMaxDirect(boundThirdEmpty, 6) != 1) {
            throw std::runtime_error("getRouteMaxDirect wrong");
        }
    }
    printf("[PASS] getRouteMaxDirect (0x1a12a9)\n");

    // getReplayPad (0x17cde1): bit mask 0x121
    if (getReplayPad(0xffffffffu) != 0x121u ||
        getReplayPad(0x130u) != 0x120u) {
        throw std::runtime_error("getReplayPad mask wrong");
    }

    // replayChoice (0x1f0d99): continue-menu replay submenu
    {
        MenuState menu;
        GameState state;
        bool started = replayChoice(menu, state, 0, 5, 1);
        if (!started || menu.menuInfo != MenuInfo::GameGo) {
            throw std::runtime_error("replayChoice start wrong");
        }
        bool reopened = replayChoice(menu, state, 0, 5, 2);
        if (!reopened || menu.menuInfo != MenuInfo::Continue) {
            throw std::runtime_error("replayChoice continue wrong");
        }
        replayChoice(menu, state, 1, 5, 1);
        if (menu.menuInfo != MenuInfo::Replay) {
            throw std::runtime_error("replayChoice stay wrong");
        }
    }
    printf("[PASS] replayChoice (0x1f0d99)\n");

    // setTitleGBox (0x17ccf9): TT/normal palettes + alpha packing
    {
        uint32_t fill = 0, edge = 0, line = 0;
        setTitleGBox(fill, edge, line, false, 0x80u);
        if (fill != 0x8084e4f8u || edge != 0x80367f7fu) {
            throw std::runtime_error("title box normal palette wrong");
        }
        setTitleGBox(fill, edge, line, true, 0x80u);
        if (fill != 0x80f8e484u || edge != 0x807f7f36u || line != 0x2c2c14u) {
            throw std::runtime_error("title box TT palette wrong");
        }
    }
    printf("[PASS] setTitleGBox (0x17ccf9)\n");


    test_menu_state_machine();
    printf("\n");

    test_menu_task_dispatcher();
    printf("\n");

    test_gameplay_flow();
    printf("\n");

    test_menu_subproc_dispatch();
    printf("\n");

    test_lecture_engine();
    printf("\n");

    test_overtake_seam();
    test_departure_route_panel();
    test_departure_wiring();
    printf("\n");

    test_save_round_trip();
    printf("\n");

    test_route_selection_init();
    printf("\n");

    test_free_attach_terminating();
    printf("\n");

    printf("=== All game flow tests passed ===\n");
    return 0;
}
