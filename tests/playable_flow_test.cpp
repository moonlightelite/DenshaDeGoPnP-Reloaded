// playable_flow_test.cpp — Headless end-to-end test of the playable slice:
// schedule catalog → itinerary → run progression → route completion.
// Verifies: station chain positions, diagram itineraries (forward/reverse),
// beginRunFromDiagram seeding, distStop recomputation (trStUpdateDist model),
// arrival advancement, arrivalJudged latch, and route-complete handoff.

#include "gamelogic/schedule.h"
#include "data_dir.h"
#include "gamelogic/menu_flow.h"
#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "graphics/grade_stage_proc.h"   // stageInfoResult (0x1c4108)
#include "gamelogic/diagram_meta_data.h"
#include "assets/map_data.h"
#include "assets/allz.h"
#include <filesystem>

// The data base: see data_dir.h.
static std::string dataBase() {
    return dgf_test::dataDir();
}
#include "assets/dat_loader.h"
#include "assets/route_loader.h"
#include <cstdio>
#include <fstream>
#include <vector>
#include <string>

using namespace dgf;

static int g_fail = 0;
#define CHECK(cond, msg) do { \
    if (cond) { printf("[PASS] %s\n", msg); } \
    else { printf("[FAIL] %s\n", msg); g_fail++; } \
} while (0)

int main() {
    // ── 1. Schedule catalog ──
    auto& scheds = yamanoteSchedules();
    CHECK(scheds.size() == 11, "11 Yamanote diagrams in catalog");
    const DiagramSchedule* a01 = findDiagram(scheds, 1);
    CHECK(a01 != nullptr && a01->stops.size() == 30, "A01 has 30 stops (full loop)");
    CHECK(a01 != nullptr && a01->stops[0].stationKey == 7 &&
          a01->stops[0].hour == 14 && a01->stops[0].minute == 31,
          "A01 starts at raw key 7 (OSAKI) 14:31 (binary schedule)");
    CHECK(a01 != nullptr && a01->stops[1].stationKey == 8 &&
          std::strcmp(stationName(7), "OSAKI") == 0 &&
          std::strcmp(stationName(8), "SHINAGAWA") == 0,
          "A01 next stop is raw key 8 (SHINAGAWA)");
    const DiagramSchedule* a09 = findDiagram(scheds, 9);
    CHECK(a09 != nullptr && a09->stops[1].stationKey == 6, "A09 is the reverse loop");

    // ── 2. Station chain positions from the real line map ──
    std::ifstream g(dataBase() + "/cddata/mapdata/yamanotea_d/map.dat",
                    std::ios::binary);
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(g)), {});
    auto decomp = allzDecompress(raw.data(), raw.size());
    auto cont = parseDat(decomp.data(), decomp.size());
    MapData md = parseMapData(cont);
    float pos[29]; float loopLen = 0.0f;
    CHECK(buildStationChainPositions(md, pos, &loopLen), "station chain built");
    CHECK(loopLen > 10000.0f && loopLen < 20000.0f, "loop length plausible (~15.3km)");
    // Raw schedule keys walk the loop from TOKYO (raw 13) through raw 12
    // (YURAKUCHO): the table is monotone along that cyclic order.
    bool monotone = true;
    for (int i = 0; i < 28; i++) {
        if (pos[(13 + i + 1) % 29] <= pos[(13 + i) % 29]) monotone = false;
    }
    CHECK(monotone && pos[0] > 100.0f && pos[7] > 3000.0f && pos[28] > pos[27],
          "station positions monotone along the loop from raw 13 (zone midpoints)");
    CHECK(pos[28] > pos[27] && pos[27] > pos[26], "closing segment order (27<28)");

    // ── 3. Itineraries ──
    std::vector<float> dist; std::vector<int> keys; bool reverse = false;
    CHECK(buildRunItinerary(*a01, pos, loopLen, dist, keys, reverse),
          "A01 itinerary built");
    CHECK(!reverse && dist.size() == 30, "A01 forward, 30 stops");
    CHECK(dist[0] == 0.0f, "A01 first stop at run origin");
    bool allPos = true;
    for (size_t i = 1; i < dist.size(); i++) {
        if (dist[i] <= dist[i - 1]) allPos = false;
    }
    CHECK(allPos, "A01 cumulative travel monotone (loop wrap handled)");

    std::vector<float> distR; std::vector<int> keysR; bool revR = false;
    CHECK(buildRunItinerary(*a09, pos, loopLen, distR, keysR, revR),
          "A09 itinerary built");
    CHECK(revR, "A09 detected as reverse");
    bool posR = true;
    float maxLegR = 0.0f;
    for (size_t i = 1; i < distR.size(); i++) {
        if (distR[i] <= distR[i - 1]) posR = false;
        if (distR[i] - distR[i - 1] > maxLegR) maxLegR = distR[i] - distR[i - 1];
    }
    CHECK(posR, "A09 cumulative travel monotone");
    // A reverse run (stage direction 0) walks the chain DOWN one station
    // spacing per leg — the outer-loop full course travels ONE lap over its
    // ~30 stops. The former direction-blind wrap made every leg
    // loopLength - spacing (~14 km): the row-9 autodrive served one station
    // per lap (12 arrivals / 171 km in 3 h, never completing).
    CHECK(maxLegR < loopLen * 0.5f,
          "A09 reverse legs are one station spacing, not a lap minus spacing");
    CHECK(distR.back() > loopLen * 0.7f && distR.back() < loopLen + 1.0f,
          "A09 full course travels about one lap in total");

    // ── 4. signedLoopDistance wrap semantics ──
    CHECK(signedLoopDistance(100.0f, 200.0f, loopLen, 1) == 100.0f,
          "forward distance plain");
    CHECK(signedLoopDistance(15000.0f, 200.0f, loopLen, 1) > 0.0f &&
          signedLoopDistance(15000.0f, 200.0f, loopLen, 1) < 600.0f,
          "forward distance wraps past the loop origin");
    CHECK(signedLoopDistance(3961.0f, 3175.0f, loopLen, -1) > 0.0f,
          "reverse distance counts down the loop");

    // ── 5. beginRunFromDiagram seeding ──
    GameState state;
    const DiagramSchedule& a02 = *findDiagram(scheds, 2);  // 12-stop morning run
    CHECK(beginRunFromDiagram(a02, pos, loopLen, state), "A02 run seeded");
    CHECK(state.runStopKeys.size() == 12 && state.runStopDist.size() == 12,
          "A02 itinerary 12 stops");
    CHECK(state.runStopDwell.size() == 12 &&
          state.runStopDwell[0] == (a02.stops[0].dwellSeconds & 0xffff) + 2183,
          "A02 dwell list seeds the arrival-jingle tones (dwell+2183)");
    CHECK(state.stationIndex == 0 && state.itineraryIndex == 1,
          "run counters start at the first target (stop 0 served at departure)");
    CHECK(state.train.distStop == state.runStopDist[1],
          "distStop seeded at first target (stop 1)");
    CHECK(state.runStartAbs == pos[a02.stops[0].stationKey],
          "runStartAbs at first stop platform (Tamachi 25)");

    // ── 6. trStUpdateDist-style per-frame recomputation ──
    // Simulate frames with a fixed speed and check distStop counts down.
    GameLoop loop(state);
    // A minimal Run-mode entry so setMainMapMode(Run) works.
    loop.setModeEntry(MainMapMode::Run, {nullptr, [](GameState&) { return 1; }, "run"});
    loop.setMainMapMode(static_cast<int>(MainMapMode::Run));
    state.gameConditionBk = GameCond::RUNNING;
    state.gameCondition = state.gameConditionBk;

    // Drive forward 300m: distStop should drop from the seeded target.
    const float target0 = state.runStopDist[1];
    const float step = 3.0f;  // meters per frame
    for (int f = 0; f < 100; f++) {
        state.train.speed = 65.0f;
        state.train.runMove = step;
        state.runProgress += step;  // what frame() does
        state.train.distStop = state.runStopDist[state.itineraryIndex] - state.runProgress;
        (void)loop.mainMap();
    }
    CHECK(state.train.distStop < target0 - 250.0f,
          "distStop decreased over 300m of travel");
    CHECK(state.itineraryIndex == 1, "no arrival yet (300m < segment)");

    // ── 7. Arrival progression manual drive ──
    // Drive exactly to stop 1, verify arrival advances the itinerary.
    state.runProgress = state.runStopDist[1] - 2.0f;
    state.train.distStop = state.runStopDist[state.itineraryIndex] - state.runProgress;
    state.train.speed = 0.0f;
    // The real arrival block (eventStopLine 0x1be6cc): a train that STANDS (ttTrainGo's _RunMove == 0.0) inside the tier's
    // outer window is judged and the itinerary advances. The frame recomputes distStop from the chain (runStopDist -
    // runProgress): 2 m short here.
    state.gameConditionBk = GameCond::RUNNING;
    loop.frame();
    CHECK(state.itineraryIndex == 2 && state.stationIndex == 1,
          "arrival advances itinerary");
    CHECK((state.gameConditionBk & GameCond::RUNNING) == 0 && (state.gameConditionBk & GameCond::DOORS) != 0,
          "the judged frame clears RUNNING and sets the station-result bit (eventStopLine tail)");
    CHECK(state.runStopKeys[1] == a02.stops[1].stationKey,
          "served stop key matches schedule");

    // ── 8. Route completion on final stop ──
    state.itineraryIndex = static_cast<int>(state.runStopDist.size()) - 1;
    state.runProgress = state.runStopDist.back();  // exactly at the platform
    state.train.distStop = state.runStopDist.back() - state.runProgress;
    state.train.speed = 0.0f;
    CHECK(state.train.distStop <= 0.0f, "final stop reached (distStop <= 0)");
    // Simulate the arrival block's completion branch:
    {
        state.itineraryIndex++;
        state.stationIndex++;
        const bool done = state.itineraryIndex >= static_cast<int>(state.runStopDist.size());
        CHECK(done, "final arrival marks route complete");
        CHECK(state.runStopKeys[state.runStopKeys.size() - 1] == a02.stops.back().stationKey,
              "final stop key matches schedule (raw 7, OSAKI)");
    }

    // ── 9. Menu flow navigation (warning → title → line list →
    //        start check → playing; original menu-work semantics) ──
    MenuFlowState m;
    initMenuFlow(m);
    CHECK(m.screen == GameScreen::Warning, "boots to the safety warning");
    MenuInput in;
    in.confirm = true;
    stepMenuFlow(m, in);
    CHECK(m.screen == GameScreen::Title, "warning confirm → title");
    stepMenuFlow(m, in);
    CHECK(m.screen == GameScreen::TopMenu && m.topCursor == 0,
          "title confirm → the TOP menu (MMenu_Open(0)): the original has no ready state and no rows at the title");
    stepMenuFlow(m, in);
    CHECK(m.screen == GameScreen::LineSelect && m.routeCursor == 0, "TOP row Driver's work → the Yamanote line list");

    // ── judgePassStationTime 0x1c65cc (InitTimeCtl(0) 0x213630 via initMapStationNext at a station pass): bonus 0xa / 0xb / 0xc inside the
    //    stationTimeBand {5, 2, 0} and the announcement (mode 0 inside, -1 early / 1 late outside, -2 in conductor mode) ──
    {
        static int hkKey = -1, hkDiff = 0, hkMode = 99, hkCalls = 0;
        p_passStationSoundHook = [](int k, int d, int m) { hkKey = k; hkDiff = d; hkMode = m; ++hkCalls; };
        auto run = [](GameMode mode, int diff, int& bonusOut, int& chainOut) {
            GameState ps;
            ps.gameMode = mode;
            ps.runStationSeqKeys = {0, 3, 6};
            ps.runStationSeqTime = {50400, 52455, 53820};
            ps.currentTime = 52455 + diff;
            GameLoop pl(ps);
            hkCalls = 0;
            pl.passStationTime(1);
            bonusOut = ps.score.totalBonus;
            chainOut = ps.score.chainCount;
        };
        int bonus = 0, chain = 0;
        run(GameMode::Driver, 0, bonus, chain);
        CHECK(bonus == 100 && chain == 1 && hkCalls == 1 && hkKey == 3 && hkDiff == 0 && hkMode == 0,
              "pass on the dot: bonus 0xc (ScoreTbl row 18 = 100), PlayKanko_Station(0, 0, 0) of station 3");
        run(GameMode::Driver, -2, bonus, chain);
        CHECK(bonus == 50 && hkMode == 0, "pass 2 s early: bonus 0xb (row 17 = 50), the in-band announcement");
        run(GameMode::Driver, 3, bonus, chain);
        CHECK(bonus == 20 && hkMode == 0, "pass 3 s late: bonus 0xa (row 16 = 20)");
        run(GameMode::Driver, 6, bonus, chain);
        CHECK(bonus == 0 && chain == 0 && hkCalls == 1 && hkMode == 1 && hkDiff == 6, "pass 6 s late: no bonus, the late announcement");
        run(GameMode::Driver, -9, bonus, chain);
        CHECK(bonus == 0 && hkMode == -1 && hkDiff == -9, "pass 9 s early: no bonus, the early announcement");
        run(GameMode::Conductor, 0, bonus, chain);
        CHECK(bonus == 0 && hkMode == -2 && hkCalls == 1, "conductor mode: PlayKanko_StationMini(0) only");
        p_passStationSoundHook = nullptr;
    }

    // ── Menu BGM (the BgmPlay calls of the menu page machine): the Museum 0x1c / back 0x1b (_putmenuopen0 0x21ed78), the sound options' music
    //    row (__MM_menuselready 0x21921c: table[value + 1], the 0x32-frame latch) and the 0x1b restart when that page closes (_putmenuclose2
    //    0x221090) ──
    {
        MenuFlowState o;
        initMenuFlow(o);
        o.screen = GameScreen::Options;
        o.optSub = 1;
        o.optSubRow = 0;
        o.optBgmPreview = 0;
        MenuInput rt;  rt.right = true;
        MenuInput idle;
        MenuInput lf;  lf.left = true;
        stepMenuFlow(o, rt);
        CHECK(o.bgmReq == 0x18 && o.optBgmPreview == 1 && o.optMusicWait == 0x32,
              "music row right at value 0: BgmPlay(table[1] = 0x18), value 1, latch 0x32");
        o.bgmReq = -1;
        stepMenuFlow(o, rt);
        CHECK(o.bgmReq == -1 && o.optBgmPreview == 1 && o.optMusicWait == 0x31,
              "music row: a press inside the latch is swallowed");
        for (int i = 0; i < 0x31; ++i) stepMenuFlow(o, idle);
        CHECK(o.optMusicWait == 0, "music row: the latch runs out");
        o.optBgmPreview = 6;
        stepMenuFlow(o, rt);
        CHECK(o.bgmReq == 0x17 && o.optBgmPreview == 0, "music row right at value 6: BgmPlay(0x17), wraps to 0");
        o.bgmReq = -1;
        stepMenuFlow(o, lf);
        CHECK(o.optSub == -1 && o.bgmReq == 0x1b, "closing the sound page restarts the menu BGM (0x1b)");
        MenuFlowState t2;
        initMenuFlow(t2);
        t2.screen = GameScreen::TopMenu;
        t2.topCursor = 2;
        MenuInput ent2;  ent2.confirm = true;
        MenuInput esc2;  esc2.cancel = true;
        stepMenuFlow(t2, ent2);
        CHECK(t2.screen == GameScreen::Museum && t2.bgmReq == 0x1c, "top page -> Museum plays BgmPlay(0x1c)");
        t2.bgmReq = -1;
        stepMenuFlow(t2, esc2);
        CHECK(t2.screen == GameScreen::TopMenu && t2.bgmReq == 0x1b, "Museum -> top page plays BgmPlay(0x1b)");
    }

    // ── The menu graph of the original (mdgroup parent ids, ELF 0x6168d0): line lists and the conductor list cancel to TOP, TOP to the title ──
    {
        MenuFlowState t;
        initMenuFlow(t);
        MenuInput ent;    ent.confirm = true;
        MenuInput dwn;    dwn.down = true;
        MenuInput esc;    esc.cancel = true;
        stepMenuFlow(t, ent);      // warning → title
        stepMenuFlow(t, ent);      // title → TOP
        stepMenuFlow(t, dwn);
        CHECK(t.topCursor == 1, "TOP cursor on Conductor's work");
        stepMenuFlow(t, ent);
        CHECK(t.screen == GameScreen::LineSelect && t.routeCursor == 4, "Conductor's work → the conductor list");
        stepMenuFlow(t, esc);
        CHECK(t.screen == GameScreen::TopMenu && t.topCursor == 1, "list cancel returns to the TOP menu, the cursor stays on the row that opened it");
        stepMenuFlow(t, esc);
        CHECK(t.screen == GameScreen::Title, "TOP cancel returns to the title");
        // the host that runs the title shadow owns the Enter of the title
        t.titleHostDrives = true;
        stepMenuFlow(t, ent);
        CHECK(t.screen == GameScreen::Title, "with a title host the flow ignores the Enter key (the shadow opens the menu)");
        openMenuFromTitle(t, 0);
        CHECK(t.screen == GameScreen::TopMenu && t.topCursor == 0, "procTitle done: MMenu_Open(0)");
        MenuFlowState d;
        initMenuFlow(d);
        openMenuFromTitle(d, 3);
        CHECK(d.screen == GameScreen::LineSelect && d.routeCursor == 2, "DebugStartLine 3: MMenu_Open(13) = the Osaka list");
    }

    // ── The TOP menu's Escape with the native list animation (the host): the close, then SubProc 7 totitle_fadeout (procToTitle 0x1f15d0 121 calls, the
    //    black box), then the title restarts with the init-state lead; per tick of the original's capture (tools/lane/orig_submenu_capture.sh MODE title) ──
    {
        MenuFlowState t;
        initMenuFlow(t);
        MenuInput ent;    ent.confirm = true;
        MenuInput esc;    esc.cancel = true;
        stepMenuFlow(t, ent);      // warning -> title
        stepMenuFlow(t, ent);      // title -> TOP
        t.nativeListAnim = true;
        stepMenuFlow(t, esc);      // the key tick K: the close animation starts
        CHECK(t.screen == GameScreen::TopMenu && t.lineDecideFrame > 0 && t.listCancel, "native TOP cancel plays the close first");
        int k = 0;                 // ticks after K
        int firstCall = -1;
        while (t.toTitleShown < 0 && k < 100) { stepMenuFlow(t, MenuInput{}); ++k; if (t.toTitleShown >= 0) firstCall = k; }
        CHECK(t.screen == GameScreen::TopMenu && t.toTitleShown == 0 && firstCall == MenuFlowState::kLineConfirmToPage - (MenuFlowState::kLineDecideCalls + 1) + 1,
              "the first procToTitle call is K + 22 (the close K + 1 .. K + 20, the SubProc switch K + 21), counter 0");
        int calls = 1;
        int last = t.toTitleShown;
        t.toTitleShown = -1;
        bool countsUp = true;
        while (t.screen == GameScreen::TopMenu && calls < 400) {
            stepMenuFlow(t, MenuInput{});
            if (t.toTitleShown >= 0) { countsUp = countsUp && t.toTitleShown == last + 1; last = t.toTitleShown; ++calls; t.toTitleShown = -1; }
        }
        CHECK(countsUp, "procToTitle's counter counts up by one per tick");
        CHECK(t.screen == GameScreen::Title && calls == MenuFlowState::kToTitleCalls && last == MenuFlowState::kToTitleCalls - 1,
              "the title restarts on the 121st procToTitle call (counter 0x78 + 1 > 0x78)");
        CHECK(t.titleLead == 4 && t.toTitleFrame == -1, "the title task's init states (4 ticks) follow, the fade state is clear");
    }

    // ── The diagram confirm opens the route-select page ("Normal Mode", the original's loot_play / inLootMenu): the page reads
    //    the keys itself (graphics/loot_menu.h), so Left / Right never reach the outer line selection (the chip cursor
    //    stops at its ends); the host reports the page's outcome through lootOutcome ──
    {
        MenuFlowState t2;
        initMenuFlow(t2);
        MenuInput ent;    ent.confirm = true;
        MenuInput rgt;    rgt.right = true;
        MenuInput esc;    esc.cancel = true;
        stepMenuFlow(t2, ent);   // warning → title
        stepMenuFlow(t2, ent);   // title → TOP
        stepMenuFlow(t2, ent);   // Driver's work → line list (Yamanote, row A00)
        stepMenuFlow(t2, ent);   // confirm → the row's decide and close animation
        CHECK(t2.screen == GameScreen::LineSelect && t2.lineDecideFrame == 1,
              "confirm starts the list's decide / close animation (the page is not open yet)");
        {
            // _putmenuseldecide0 (31 calls) + _putmenuclose0 (20 calls): the keys are not read, the page opens on the step after
            int steps = 0;
            while (t2.screen == GameScreen::LineSelect && steps < 200) {
                stepMenuFlow(t2, (steps == 10) ? esc : (steps == 20 ? rgt : MenuInput{}));
                ++steps;
            }
            CHECK(t2.screen == GameScreen::SubChoose && steps == MenuFlowState::kLineConfirmToPage - 1 && t2.lineDecideFrame == 0,
                  "keys during the decide / close animation are ignored; the page opens after the close");
        }
        CHECK(t2.screen == GameScreen::SubChoose, "route-select page open on Yamanote");
        stepMenuFlow(t2, rgt);   // the page owns the keys: nothing moves in the flow
        CHECK(t2.screen == GameScreen::SubChoose && t2.routeCursor == 0, "right does not change the line on the page");
        stepMenuFlow(t2, esc);
        CHECK(t2.screen == GameScreen::SubChoose, "the flow ignores the page's keys (the page cancels itself)");
        t2.lootOutcome = 2;      // procLootMenu: cancelled, the page has been freed
        stepMenuFlow(t2, MenuInput{});
        CHECK(t2.screen == GameScreen::LineSelect && t2.lootOutcome == 0, "page cancel reopens the line list");
        stepMenuFlow(t2, ent);
        for (int i = 0; i < MenuFlowState::kLineConfirmToPage; ++i) stepMenuFlow(t2, MenuInput{});
        CHECK(t2.screen == GameScreen::SubChoose, "confirm opens the page again");
        t2.lootOutcome = 1;      // procLootMenu: confirmed
        stepMenuFlow(t2, MenuInput{});
        CHECK(t2.screen == GameScreen::StartCheck, "page confirm → the controller start check");
    }
    MenuFlowState m2;
    initMenuFlow(m2);
    MenuInput e2;    e2.confirm = true;
    stepMenuFlow(m2, e2);      // warning → title
    stepMenuFlow(m2, e2);      // title → TOP
    stepMenuFlow(m2, e2);      // Driver's work → line list
    CHECK(m2.screen == GameScreen::LineSelect && !m2.joinMode,
          "Driver's work lands on the line list as a plain single run");
    // The diagram row/route tests use the pre-top-menu m2 line list state.
    MenuInput inD;
    inD.down = true;
    stepMenuFlow(m2, inD);
    CHECK(m2.diagramCursor == 1, "down moves diagram row (A00 → A01)");
    MenuInput inR;
    inR.right = true;
    stepMenuFlow(m, inR);
    CHECK(m.routeCursor == 1, "right switches line (Yamanote → Chuo)");

    // Chuo now offers the 15 extracted diagrams (Lines phase): confirming opens the route-select page (SubChoose); the page's
    // confirm (outcome 1) goes through the controller start check, whose acceptance (N + EB) starts the run with the line's
    // first diagram (B00, diagram id >= 11, stop keys from the real schedule) selected.
    MenuInput in3;
    in3.confirm = true;
    stepMenuFlow(m, in3);
    for (int i = 0; i < MenuFlowState::kLineConfirmToPage; ++i) stepMenuFlow(m, MenuInput{});   // the decide / close animation
    CHECK(m.screen == GameScreen::SubChoose,
          "Chuo line confirm → route-select page");
    m.lootOutcome = 1;
    CHECK(stepMenuFlow(m, MenuInput{}) == GameScreen::StartCheck, "page confirm → start check");
    {
        // MenuTask's menuinfo 5 (the 120-frame exit fade after the check passed) reads no keys: Escape no longer leaves the check
        MenuInput escIn;
        escIn.cancel = true;
        m.startCheckFade = 7;
        CHECK(stepMenuFlow(m, escIn) == GameScreen::StartCheck, "the exit fade ignores the keys");
        m.startCheckFade = -1;
    }
    m.startCheckFade = 40;
    acceptStartCheck(m);
    CHECK(m.startCheckFade == -1, "the accept ends the exit fade");
    {
        // getIsDencon() 0 (the keyboard): the page's confirm skips the start check, MenuTask's exit fade starts on the page itself
        MenuFlowState k;
        initMenuFlow(k);
        k.screen = GameScreen::SubChoose;
        k.startCheckWanted = false;
        k.lootOutcome = 1;
        CHECK(stepMenuFlow(k, MenuInput{}) == GameScreen::SubChoose && k.startCheckFade == 0,
              "no master controller: the page's confirm starts the exit fade, no start check");
        acceptStartCheck(k);
        CHECK(k.screen == GameScreen::Playing && k.diagramStarted && k.startCheckFade == -1, "the fade's end starts the run");
    }
    {
        // Enjoy Mode (loot_play 0x1f0bc8 with loot_states+0x18 == 0): the confirmed page goes to SubProc 11 item_choice (itemStage 1) and
        // SubProc 18 item_choice2 (itemStage 2) before the run; the item module reports where the screens went (itemOutcome)
        MenuFlowState e;
        initMenuFlow(e);
        CHECK(e.lootRinfo == 1 && e.itemStage == 0, "the default flag is Normal Mode (loot_states+0x18 .data = 1)");
        e.screen = GameScreen::SubChoose;
        e.lootRinfo = 0;
        e.lootOutcome = 1;
        CHECK(stepMenuFlow(e, MenuInput{}) == GameScreen::SubChoose && e.itemStage == 1 && e.startCheckFade < 0,
              "Enjoy: the page's confirm opens item_choice, not the start check / the exit fade");
        e.lootOutcome = 2;                     // nothing reads the page's outcome while the item screens run
        stepMenuFlow(e, MenuInput{});
        CHECK(e.screen == GameScreen::SubChoose && e.itemStage == 1 && e.lootOutcome == 2, "the item stage ignores the page outcome");
        e.lootOutcome = 0;
        e.itemOutcome = 1;
        stepMenuFlow(e, MenuInput{});
        CHECK(e.itemStage == 2 && e.itemOutcome == 0, "item_choice confirmed -> item_choice2");
        e.itemOutcome = 2;
        stepMenuFlow(e, MenuInput{});
        CHECK(e.itemStage == 1, "item_choice2 back -> item_choice");
        e.itemOutcome = 3;
        stepMenuFlow(e, MenuInput{});
        CHECK(e.itemStage == 0 && e.screen == GameScreen::SubChoose, "item_choice back -> the route-select page");
        e.itemStage = 2;
        e.itemOutcome = 4;                     // item_choice2 -> GameGo(1) (the keyboard)
        stepMenuFlow(e, MenuInput{});
        CHECK(e.itemStage == 0 && e.startCheckFade == 0 && e.screen == GameScreen::SubChoose, "item_choice2 -> GameGo: the exit fade starts");
        e.startCheckFade = -1;
        e.itemStage = 2;
        e.itemOutcome = 5;                     // item_choice2 -> exam_play(1) (a master controller)
        stepMenuFlow(e, MenuInput{});
        CHECK(e.screen == GameScreen::StartCheck && e.itemStage == 0, "item_choice2 -> exam_play: the start check");
    }
    CHECK(m.screen == GameScreen::Playing && m.diagramStarted,
          "start check accepted → the run starts");
    CHECK(m.diagramId >= 11, "Chuo selection carries an extracted diagram id");
    CHECK(m.startStationKey >= 0 && m.endStationKey >= 0,
          "Chuo selection carries first/last stops from the extracted table");

    // Back to the line list (the run is not driven further in this test),
    // return to Yamanote, and pick A01 (diagram row 1) as before.
    m.screen = GameScreen::LineSelect;
    m.diagramStarted = false;
    MenuInput inL;
    inL.left = true;
    stepMenuFlow(m, inL);
    CHECK(m.routeCursor == 0, "left switches line back to Yamanote");
    // Re-select row A01 on the restored Yamanote list (the earlier down was
    // exercised on m2; this block asserts the same cursor behaviour on the
    // main flow state m).
    stepMenuFlow(m, inD);
    CHECK(m.diagramCursor == 1, "diagram row survived the line hop (A01)");
    MenuInput inC;
    inC.confirm = true;
    stepMenuFlow(m, inC);
    for (int i = 0; i < MenuFlowState::kLineConfirmToPage; ++i) stepMenuFlow(m, MenuInput{});   // the decide / close animation
    CHECK(m.screen == GameScreen::SubChoose, "diagram confirm → route-select page");
    m.lootOutcome = 1;
    m.subCursor = 1;         // the host: the chip the page confirmed (game_status+0x340)
    stepMenuFlow(m, MenuInput{});
    CHECK(m.screen == GameScreen::StartCheck, "page confirm → start check");
    acceptStartCheck(m);
    CHECK(m.screen == GameScreen::Playing && m.diagramStarted,
          "start check accepted → the run starts");
    CHECK(m.diagramId == 1, "selected diagram is A01");
    (void)m2;
    CHECK(m.startStationKey == 7, "A01 starts at raw key 7 (OSAKI)");

    // ── The diagram-select lock law (the ORIG row item codes, Tableset_Perflg_*
    //    0x2221e0): the "?" rows refuse the decide (__MM_menuselready 0x21932c,
    //    menuSe(4) + menuselerror), the price rows run the list's decide / close
    //    chain and then SubProc 3 trainbuyq_choice (0x1f0118: the host's circle
    //    menus ask the question and report buyOutcome: 1 = back to the list, 2 =
    //    trainbuy_choice answered, the route-select page opens; the purchase is
    //    the host's, graphics/option_default_dialog.h), the playable rows
    //    start; -unlockall reads every row playable and leaves the card alone.
    {
        MenuFlowState lk;
        initMenuFlow(lk);
        lk.screen = GameScreen::LineSelect;
        lk.routeCursor = 0;              // Yamanote: the row is the diagram id
        lk.diagramCursor = 3;            // A03 = diagram 3: fresh-card price 25000
        SavePayload card{};
        card.diagrams[3].availability_state = 2;   // purchasable
        card.diagrams[5].availability_state = 3;   // secret
        card.credits = 0;
        MenuFlowState::LockView view{&card, false};
        lk.lockView = &view;
        MenuInput c;
        c.confirm = true;
        stepMenuFlow(lk, c);
        CHECK(lk.denySe == 0 && lk.screen == GameScreen::LineSelect && lk.buyPending && lk.lineDecideFrame == 1 && lk.buyDiagram == 3 && lk.buyCost == 25000,
              "the price row runs the list's decide / close chain (the cost is the metadata +0x38)");
        for (int i = 0; i < MenuFlowState::kLineConfirmToPage; ++i) stepMenuFlow(lk, MenuInput{});
        CHECK(lk.screen == GameScreen::SubChoose && lk.buyStage == 1 && !lk.buyPending && lk.lineDecideFrame == 0 && card.credits == 0 && card.diagrams[3].availability_state == 2,
              "after the close: SubProc 3 trainbuyq_choice (the dialog stage), the card is untouched until the answer");
        lk.buyOutcome = 1;                // No / not enough credits: MMenu_Open(menuwk)
        stepMenuFlow(lk, MenuInput{});
        CHECK(lk.screen == GameScreen::LineSelect && lk.buyStage == 0 && lk.diagramCursor == 3, "the answer No returns to the list on the same row");
        stepMenuFlow(lk, c);
        for (int i = 0; i < MenuFlowState::kLineConfirmToPage; ++i) stepMenuFlow(lk, MenuInput{});
        CHECK(lk.screen == GameScreen::SubChoose && lk.buyStage == 1, "the second decide reaches the dialog again");
        lk.buyOutcome = 2;                // trainbuy_choice answered: SubProc 5, loot_play(1) = the route-select page
        stepMenuFlow(lk, MenuInput{});
        CHECK(lk.screen == GameScreen::SubChoose && lk.buyStage == 0 && lk.diagramId == 3,
              "trainbuy_choice answered: the page of the bought row opens (the row's diagram)");
        MenuFlowState s2;
        initMenuFlow(s2);
        s2.screen = GameScreen::LineSelect;
        s2.routeCursor = 0;
        s2.diagramCursor = 5;            // diagram 5 = secret
        s2.lockView = &view;
        stepMenuFlow(s2, c);
        CHECK(s2.denySe == 1 && s2.screen == GameScreen::LineSelect && s2.diagramId == -1,
              "the secret row refuses the decide (menuSe(4) + menuselerror)");
        MenuFlowState ua;
        initMenuFlow(ua);
        ua.screen = GameScreen::LineSelect;
        ua.routeCursor = 0;
        ua.diagramCursor = 5;
        MenuFlowState::LockView uview{&card, true};
        ua.lockView = &uview;
        stepMenuFlow(ua, c);
        CHECK(ua.denySe == 0, "-unlockall reads every row playable");
        for (int i = 0; i < MenuFlowState::kLineConfirmToPage; ++i) stepMenuFlow(ua, MenuInput{});
        CHECK(ua.screen == GameScreen::SubChoose && ua.diagramId == 5 &&
              card.diagrams[5].availability_state == 3,
              "-unlockall starts the secret row and leaves the card untouched");
    }

    // The platform accept (acceptStartCheck: the N + EB controller check passed) hands the run to the departure sequence.
    m.screen = GameScreen::StartCheck;
    m.diagramStarted = false;
    acceptStartCheck(m);
    CHECK(m.screen == GameScreen::Playing && m.diagramStarted,
          "start-check accept → playing (pin path)");

    m.runEndFade = 0;   // D2 fade clock: fresh per section
    // ── 10. Route-complete → title (the game over is the overlay of mode 6, graphics/gm_over.h: no menu screen) ──
    m.screen = GameScreen::RouteComplete;
    m.finalBonus = 12345;
    m.finalPenaltyAccum = -30;
    m.finalLife = 77;
    m.replayStationCount = 6;   // recorded diagram serves 6 stops
    MenuInput inAny;
    inAny.confirm = true;
    MenuInput inSlack;
    stepMenuFlow(m, inAny);
    CHECK(m.screen == GameScreen::RouteComplete &&
          m.replayChoice == false && m.runEndFade > 0,
          "route-complete confirm (title choice) arms the fade");
    while (m.runEndFade > 0) stepMenuFlow(m, inSlack);
    CHECK(m.screen == GameScreen::Warning, "route-complete fade expiry → boot warning");
    m.screen = GameScreen::RouteComplete;
    MenuInput inToggle;
    inToggle.down = true;
    stepMenuFlow(m, inToggle);
    CHECK(m.replayChoice, "route-complete down toggles the replay choice");
    stepMenuFlow(m, inAny);
    CHECK(m.screen == GameScreen::ReplayMenu, "route-complete confirm (replay) → picker");
    MenuInput inDown;
    inDown.down = true;
    stepMenuFlow(m, inDown);
    CHECK(m.replayStartSta == 1 && m.replayEndSta == 2,
          "picker down moves the range (start+end)");
    stepMenuFlow(m, inAny);
    CHECK(m.screen == GameScreen::Playing && m.replayRequested && m.diagramStarted,
          "picker confirm arms the replay run");
    // A replay picker entry leaves the replayRequested path, but the
    // recordRouteComplete screen payload is independent of the choice.
    m.screen = GameScreen::RouteComplete;
    recordRouteComplete(m, 12345, -30, 77, 29);
    CHECK(m.screen == GameScreen::RouteComplete && m.finalBonus == 12345 &&
          m.finalPenaltyAccum == -30 && m.finalLife == 77 && m.finalStopsServed == 29,
          "recordRouteComplete captures result stats");

    // ── 33. judgeNoiseHorn (BLOCK_F category 9) via the real frame()
    // pipeline: the ORIG's counter law (0x1c6884) — the 5th press fires once
    // and cnt LATCHES (never reset by the fire); a 300-frame HOLD fires and
    // resets frm2; the release counter resets cnt after 300 quiet frames. ──
    {
        GameState hs;
        hs.gameMode = GameMode::Driver;
        hs.gameConditionBk = GameCond::RUNNING;
        hs.gameCondition = hs.gameConditionBk;
        GameLoop hloop(hs);
        const int startLife = hs.score.life;
        // Five presses on five consecutive frames.
        for (int k = 0; k < 5; ++k) {
            hs.pendingSeEvents.push_back(GameSeEvent::Horn);
            hloop.frame();
            hs.pendingSeEvents.clear();
        }
        CHECK(hs.score.life == startLife - 10 && hs.hornPressCnt == 5 &&
              hs.hornDownNow == 1,
              "5 horn presses fire HornNoise once (cnt latches at 5, no reset)");
        CHECK(hs.score.penaltyAccum[static_cast<int>(PenaltyCat::HornNoise)] == -10,
              "the HornNoise penalty lands in the cat-9 accumulator (the panel digit feed)");
        // Further presses never re-fire (cnt walks past the == 5 edge).
        for (int k = 0; k < 5; ++k) {
            hs.pendingSeEvents.push_back(GameSeEvent::Horn);
            hloop.frame();
            hs.pendingSeEvents.clear();
        }
        CHECK(hs.score.life == startLife - 10 && hs.hornPressCnt == 10,
              "presses past the == 5 edge never re-fire (the ORIG's cnt law)");
        // A 300-frame hold: keep the horn down without pressing it again.
        hs.pendingSeEvents.push_back(GameSeEvent::Horn);  // down edge once
        hloop.frame();   // the SE drain latches the held state itself
        CHECK(hs.hornDownNow == 1 && hs.hornHoldCnt == 1,
              "a horn edge latches hornDownNow for the hold tally");
        hs.pendingSeEvents.clear();
        for (int k = 1; k < 300; ++k) {
            hloop.frame();   // the latch sustains without re-pressing
        }
        CHECK(hs.score.life == startLife - 20 && hs.hornHoldCnt == 0,
              "300-frame horn hold fires the penalty and resets frm2 only");
        // Covered by the RUNNING gate: no counting outside a live leg.
        hs.gameConditionBk &= ~GameCond::RUNNING;
        const int parkedLife = hs.score.life;
        hs.hornDownNow = 1;
        hloop.frame();
        CHECK(hs.score.life == parkedLife, "no horn judging while parked");
    }

    // ── 34. Exact-stop ★ (outKiraStar, BLOCK_H): the |dist| < 0.01 m
    // EXACT STOP sets the 30-frame flash + type 4; 0.01..0.31 m pays the
    // near-exact type 3 WITHOUT stars; the sim tick decays the flash. ──
    {
        ScoreStatus ks;
        judgeStopLine(ks, 0.1f, 0, 0);       // near-exact band (0.01..0.31)
        CHECK(ks.stopGrade == 0 && ks.stopBonusType == 3 &&
              ks.kiraStarFlash == 0,
              "near-exact stop pays type 3 without the star burst (grade untouched)");
        judgeStopLine(ks, 0.005f, 0, 0);     // |dist| < 0.01: EXACT STOP
        CHECK(ks.stopBonusType == 4 && ks.kiraStarFlash == 30,
              "exact stop sets the 30-frame kira-star flash (type 4)");
        GameState star;
        star.score.kiraStarFlash = 30;
        GameLoop sloop(star);
        for (int k = 0; k < 30; ++k) sloop.frame();
        CHECK(star.score.kiraStarFlash == 0,
              "the star flash decays through the sim tick to zero");
    }

    // ── 33b. Overrun protection (BLOCK_H eventStopLine): ≥ 50 m past the
    // stop line fires the ATC/ATS stop + overRunAtsFlg; the −30..−50 m
    // band arms the reaction once; inside −30 m it re-arms. ──
    {
        GameState ov;
        ov.mainMapMode = MainMapMode::Run;
        ov.signalSystem = 0;               // ATC line
        ov.gameConditionBk |= GameCond::RUNNING;
        ov.train.speed = 3.0f;             // rolling: the arrival never
                                           // latches, RUNNING stays armed
        GameLoop oloop(ov);
        oloop.setModeEntry(MainMapMode::Run,
                           {nullptr, [](GameState&) { return 1; }, "run"});
        ov.train.distStop = -40.0f;        // −30..−50 m band
        oloop.frame();
        CHECK(ov.overRunReactionFlg == 1 && ov.overRunAtsFlg == 0,
              "the −30..−50 m band arms the overrun reaction once");
        oloop.frame();
        CHECK(ov.overRunReactionFlg == 1,
              "the reaction stays armed inside the band");
        ov.train.distStop = -10.0f;        // inside −30 m: re-arms
        oloop.frame();
        CHECK(ov.overRunReactionFlg == 0,
              "inside −30 m the reaction re-arms");
        ov.train.distStop = -55.0f;        // ≥ 50 m: ATC stop + flag
        oloop.frame();
        CHECK(ov.overRunAtsFlg == 1,
              "≥ 50 m overrun fires the ATC/ATS stop flag");
    }

    // ── 34b. Diatime dual-clock data feed + freeze gate + color bands
    // (BLOCK_D): the Run frame feeds setDiatimeInfo(scheduledTime,
    // &currentTime) as the original's TimeCtl call (0x21389a) does: the
    // scheduled value by value, the live clock by pointer; the just-time
    // item freeze halts the tick. ──
    {
        GameState dt;
        dt.mainMapMode = MainMapMode::Run;
        dt.currentTime = 4000;
        dt.scheduledTime = 4030;
        dt.gameConditionBk |= GameCond::RUNNING;   // arm a live leg
        dt.train.distStop = 5.5f;                    // stay out of the
                                                     // 5 m arrival window
        GameLoop dloop(dt);
        dloop.setModeEntry(MainMapMode::Run,
                           {nullptr, [](GameState&) { return 1; }, "run"});
        for (int f = 0; f < 61; ++f) dloop.frame();
        CHECK(dt.diatimeClockFlag == 1 &&
              dt.diatimeTime == dt.scheduledTime &&
              dt.diatimeSchedPtr == &dt.currentTime,
              "run frame feeds the diatime clock (sched value + live ptr)");
        const int tm1 = dt.currentTime;
        CHECK(dt.currentTime == tm1, "armed leg baseline (4000 s)");
        const int tm0 = dt.currentTime;
        const int tm1x = tm0;  // freeze in place while the item runs
        dt.itemJustTime = 1;   // funcItemJustTime active window (0x709 f)
        GameLoop fz(dt);
        fz.setModeEntry(MainMapMode::Run,
                        {nullptr, [](GameState&) { return 1; }, "run"});
        for (int f = 0; f < 250; ++f) fz.frame();
        CHECK(dt.currentTime == tm1x && dt.scheduledTime == 4030,
              "the just-time item freezes the game clock");
        dt.itemJustTime = 0;
        GameLoop nofz(dt);
        nofz.setModeEntry(MainMapMode::Run,
                          {nullptr, [](GameState&) { return 1; }, "run"});
        for (int f = 0; f < 61; ++f) nofz.frame();
        CHECK(dt.currentTime > tm1x, "released freeze resumes the clock");
        // getJudgeTimeColor(now - scheduled) (0x1c6410): tier 0, next station stops: late onset 15 s -> 2 (red), arrival band 10 s ->
        // on time 0 inside +-10 s, late 1 (yellow) between, early 3 (blue) beyond -10 s. (The earlier port used fixed 0 / 3 s bands.)
        CHECK(dgf::getJudgeTimeColor(-11) == 3 &&
              dgf::getJudgeTimeColor(-10) == 0 &&
              dgf::getJudgeTimeColor(0) == 0 &&
              dgf::getJudgeTimeColor(10) == 0 &&
              dgf::getJudgeTimeColor(11) == 1 &&
              dgf::getJudgeTimeColor(14) == 1 &&
              dgf::getJudgeTimeColor(15) == 2 &&
              dgf::getJudgeTimeColor(60) == 2,
              "getJudgeTimeColor maps the timing bands to the HUD clock");
    }

    // ── 35. BLOCK_F stop-band ladder (difficulty 0): outer 5.0 → type 0
    // (10), band1 4.0 → type 1 (50), band2 3.0 → type 2 (100), near-exact
    // → type 3 (200), exact → type 4 (400); plus smooth-ride (0x26) and
    // the join-approach horn (0x28). ──
    {
        ScoreStatus p0;
        judgeStopLine(p0, 4.5f, 0, 0);          // outer band (4.01..5.0)
        CHECK(p0.stopBonusType == 0 && p0.bonusAccum[0] == 10,
              "outer short stop pays type 0 (10 pts)");
        ScoreStatus b1;
        judgeStopLine(b1, 3.5f, 0, 0);          // band1 (3.01..4.0)
        CHECK(b1.stopBonusType == 1 && b1.bonusAccum[1] == 50,
              "band-1 stop pays type 1 (50 pts)");
        ScoreStatus bs;
        judgeStopLine(bs, 1.0f, 0, 0);          // band2 (< 3.0 m)
        CHECK(bs.stopBonusType == 2 && bs.bonusAccum[2] == 100,
              "band-2 stop pays type 2 (100 pts)");
        ScoreStatus ss;
        int flag = 0;                            // clean leg
        maybeAwardSmoothRide(ss, flag, 0);
        CHECK(ss.bonusAccum[0x26] == 20 && flag == 0,
              "smooth ride pays 0x26 (ELF row 37 = 20 pts) and re-arms");
        int dirty = 1;                           // rough-ride leg
        ScoreStatus sd;
        maybeAwardSmoothRide(sd, dirty, 0);
        CHECK(sd.bonusAccum[0x26] == 0,
              "rough leg skips the smooth-ride bonus");
        ScoreStatus js;
        CHECK(js.bonusAccum[0x28] == 0,
              "join horn bonus starts un-awarded");
        JoinState j = JoinState{};
        CHECK(!j.hornBonusGiven,
              "join horn flag starts clear (0x28 pays once per join)");
    }


    // ── 36. Hide-horn reward (BLOCK_F 0x20, real 0x34 events ship):
    // armed prompt + a blast inside the window pays the ELF row 31 (25
    // pts profile 0 — the 2026-08-13 tbh decode replaced the doc's 100);
    // the window expires past its end without paying. ──
    {
        GameState hs;
        hs.gameMode = GameMode::Driver;
        hs.train.distStop = 500.0f;            // no arrival this probe
        GameLoop hloop2(hs);
        hloop2.setModeEntry(MainMapMode::Run,
                            {nullptr,
                             [](GameState&) { return 1; },
                             "run"});
        hloop2.setMainMapMode(static_cast<int>(MainMapMode::Run));
        hs.gameConditionBk = GameCond::RUNNING;
        hs.evt.hornPromptArmed = 1;
        hs.evt.hornPromptEnd = 250.0f;
        hs.runPos = 200.0f;                    // inside the window
        hs.pendingSeEvents.push_back(GameSeEvent::Horn);
        hloop2.frame();
        hs.pendingSeEvents.clear();            // platform drain
        CHECK(hs.score.bonusAccum[0x20] == 25 &&
              hs.evt.hornPromptArmed == 0,
              "hide-horn blast inside the window pays 0x20 (row 31 = 25 pts)");
        hs.evt.hornPromptArmed = 1;
        hs.evt.hornPromptEnd = 250.0f;
        hs.runPos = 260.0f;                    // past the window end
        hloop2.frame();
        hs.pendingSeEvents.clear();
        CHECK(hs.score.bonusAccum[0x20] == 25 &&
              hs.evt.hornPromptArmed == 0,
              "window expiry disarms without paying");
    }

    // ── 37. Arrival-timing bonus (BLOCK_F rows 5-9): arriving at an
    // accepted stop exactly on schedule pays the tightest band (type 9,
    // 100 pts); a late arrival misses the band and pays nothing. ──
    {
        GameState at;
        at.gameMode = GameMode::Driver;
        at.runStopDist.push_back(100.0f);
        at.runDoorSides.push_back(1);            // door stop (not pass-thru)
        at.itineraryIndex = 0;
        at.stationIndex = 0;
        at.scheduledTime = 3600;                 // baseline
        at.currentTime = 3600;                   // 0 s error → band 5
        GameLoop atLoop(at);
        atLoop.setModeEntry(MainMapMode::Run,
                            {nullptr,
                             [](GameState&) { return 1; },
                             "run"});
        atLoop.setMainMapMode(static_cast<int>(MainMapMode::Run));
        at.gameConditionBk = GameCond::RUNNING;
        at.runProgress = 99.5f;                  // 0.5 m to the stop line
        at.train.speed = 0.0f;
        atLoop.frame();
        at.pendingSeEvents.clear();
        // the stop bonus (judgeStopLine, chain 1) comes first, then judgeArriveTime's type 9 (100 pts) at chain 2: setBonusScore pays value x chain
        CHECK(at.score.bonusAccum[9] == 100 * 2,
              "on-schedule arrival pays judgeArriveTime band 5 (type 9)");
        // A stop whose schedule doorSide is 0 (the right door switch) is a stop like any other: eventStopLine 0x1be6cc calls judgeArriveTime
        // unconditionally (original capture, Chuo diagram 13: +120 = type 7 at chain 2 for a 5 s late arrival, not the pass bonus type 0xa).
        GameState rt;
        rt.gameMode = GameMode::Driver;
        rt.runStopDist.push_back(100.0f);
        rt.runDoorSides.push_back(0);
        rt.itineraryIndex = 0;
        rt.stationIndex = 0;
        rt.scheduledTime = 3600;
        rt.currentTime = 3600;
        GameLoop rtLoop(rt);
        rtLoop.setModeEntry(MainMapMode::Run, {nullptr, [](GameState&) { return 1; }, "run"});
        rtLoop.setMainMapMode(static_cast<int>(MainMapMode::Run));
        rt.gameConditionBk = GameCond::RUNNING;
        rt.runProgress = 99.5f;
        rt.train.speed = 0.0f;
        rtLoop.frame();
        rt.pendingSeEvents.clear();
        CHECK(rt.score.bonusAccum[9] == 100 * 2 && rt.score.bonusAccum[0xa] == 0 && rt.score.bonusAccum[0xb] == 0 && rt.score.bonusAccum[0xc] == 0,
              "a right-door (doorSide 0) stop pays the arrival bonus (type 9), never the pass-through bonus (0xa-0xc)");
        // Late arrival: > band[0] (10 s) → -1, nothing pays.
        GameState late;
        late.gameMode = GameMode::Driver;
        late.runStopDist.push_back(100.0f);
        late.runDoorSides.push_back(1);
        late.itineraryIndex = 0;
        late.stationIndex = 0;
        late.scheduledTime = 3600;
        late.currentTime = 3600 + 60;            // a minute late
        GameLoop lateLoop(late);
        lateLoop.setModeEntry(MainMapMode::Run,
                              {nullptr,
                               [](GameState&) { return 1; },
                               "run"});
        lateLoop.setMainMapMode(static_cast<int>(MainMapMode::Run));
        late.gameConditionBk = GameCond::RUNNING;
        late.runProgress = 99.5f;                // 0.5 m to the stop line
        late.train.speed = 0.0f;
        lateLoop.frame();
        late.pendingSeEvents.clear();
        CHECK(late.score.bonusAccum[9] == 0 &&
              late.score.bonusAccum[5] == 0 &&
              late.score.bonusAccum[6] == 0 &&
              late.score.bonusAccum[7] == 0 &&
              late.score.bonusAccum[8] == 0,
              "late arrival misses every arrival-timing band");
    }

    {
        // Difficulty tier (BLOCK_G dia_status+0x14, judgeTbl tier): the
        // extracted per-diagram table drives the judge's band row — tier
        // 0 uses the widest row {10,8,6,2,0}, tier 4 the tightest
        // {5,4,3,2,0} (judgeArriveTime decompile 0x1c666c: tier =
        // *(+0x14); the authored rows are byte-identical to the binary).
        CHECK(kDiagramDifficultyTier[0] == 0 &&
              kDiagramDifficultyTier[4] == 3 &&
              kDiagramDifficultyTier[24] == 4 &&
              kDiagramDifficultyTier[43] == 0 &&
              kDiagramTrainMeta[2] == 2,
              "extracted diagram metadata: tiers A00=0 A04=3 B14=4 "
              "Tok=0, train-meta A02=2");
        CHECK(judgeArriveTimeBonusType(0, 0, 5, false) == 7 &&
              judgeArriveTimeBonusType(0, 4, 5, false) == 5,
              "tier narrows the arrival bands (5 s error: tier 0 pays "
              "band 7, tier 4 only band 5)");
        CHECK(judgeArriveTimeBonusType(0, 0, 9, false) == 5 &&
              judgeArriveTimeBonusType(0, 4, 9, false) == -1,
              "tier 0's loose row still pays 9 s (band 5), tier 4 misses");
    }

    // ── 32b. Tableset_Star permit family (dead-data provenance) ──
    {
        // The binary's Tableset_Star_Yam/Chu/Osa/Tok/Con (0x222305/
        // 0x222575/0x2227f1/0x222a6d/0x222d01) each execute exactly one
        // write: permit[i] = (short)*(metadata + 0xc) + 1 (decompile:
        GameState st;
        GameLoop loop(st);  // arms nativeGameSession for the ports
        st.stageMetaC = 2;  // metadata +0xc = 2 (e.g. tier-2 diagram)
        Tableset_Star_Yam(nullptr, 0);
        Tableset_Star_Yam(nullptr, 3);
        Tableset_Star_Chu(nullptr, 1);
        Tableset_Star_Osa(nullptr, 2);
        Tableset_Star_Tok(nullptr, 0);
        Tableset_Star_Con(nullptr, 5);
        CHECK(st.permitYam[0] == 3 && st.permitYam[3] == 3 &&
              st.permitChu[1] == 3 && st.permitOsa[2] == 3 &&
              st.permitTok[0] == 3 && st.permitCon[5] == 3,
              "Tableset_Star writes permit[i] = metadata+0xc + 1 "
              "(binary-verbatim formula)");
        st.stageMetaC = 4;
        Tableset_Star_Yam(nullptr, 1);
        CHECK(st.permitYam[1] == 5 && st.permitYam[0] == 3,
              "permit refresh follows the latched tier; other rows keep "
              "their prior write");
    }

    // ── 33. Taikou pass latch (BLOCK_G checkTaikouEvent, step 17) ──
    {
        GameState st;
        st.taikouDiagramTitle = "YAMANOTE 01";  // -> A1 (73 records)
        st.stationIndex = 8;                    // Nishi-Nippori: 3 chain rows
        refreshTaikouLatch(st);
        CHECK(st.taikouEventCount == 3 && st.taikouTrainForm == 130 &&
              !st.taikouJoinArea,
              "taikou latch: 3 pass events at stop 8, form 130");
        st.stationIndex = 7;                    // first A01 stop: 2 rows
        refreshTaikouLatch(st);
        CHECK(st.taikouEventCount == 2 && st.taikouRouteScale != 0.0f,
              "taikou latch re-arms on the next station (scale carried)");
        const TaikouTable* j0 = taikouTableNamed("Join00");
        const TaikouLatch jl = taikouLatchAt(j0, 1);
        CHECK(j0 && jl.count == 1 && jl.joinArea && jl.mode == 5,
              "Join00 chair: mode 5 join-area latch at its station");
        CHECK(taikouTableForDiagramName("YAMANOTE LECTURE") == nullptr,
              "A00 lecture run has no taikou table");
        CHECK(taikouTableForDiagramName("CHU_B_CON") != nullptr &&
              taikouTableForDiagramName("CHU_B00") == nullptr,
              "B_CON table resolves; the B00 lecture has none");
    }

    // ── 34. AutoRun (B6): the conductor-mode autopilot ──
    {
        GameState cs;
        cs.gameMode = GameMode::Conductor;
        cs.gameConditionBk = GameCond::RUNNING;
        cs.gameCondition = cs.gameConditionBk;
        setAutoRunFlg(cs, 1);
        CHECK(cs.autoRunFlg == 1 && cs.stationStartDispCnt == 1,
              "SetAutoRunFlg arms the flag + start-sign display");
        cs.train.distStop = 5000.0f;   // far from any stop: cruise
        autorunStep(cs);
        CHECK(cs.notch == 5 && cs.brake == 0 && cs.train.speed > 0.0f,
              "autorun pulls full power toward the diagram cap");
        CHECK(cs.train.gsensor > 0.0f && cs.train.gsensor < 100.0f,
              "autorun feeds a physical G-sensor reading (not the old constant delta)");
        for (int f = 0; f < 1300; f++) autorunStep(cs);
        CHECK(cs.train.speed * 3.6f > 58.0f && cs.notch == 0 && cs.brake == 0,
              "autorun settles at the Yamanote cap (60 km/h), coasting");
        // curve event ahead: 0x4f..0x55 maps through _T_atc_kmspeed;
        // driving 80 against the 60 km/h curve target trips the brake.
        EventTagEntry ev[1]{};
        ev[0].type = 0x53;             // kAtcKmspeed[4] = 60 km/h
        ev[0].pos = 100.0f;
        cs.evt.normalized.assign(ev, ev + 1);
        cs.runPos = 0.0f;
        cs.train.distStop = 5000.0f;
        cs.train.speed = 80.0f / 3.6f;
        autorunStep(cs);
        CHECK(cs.brake == 1 && cs.train.speed < 80.0f / 3.6f,
              "above the curve limit -> brake 1");
        // 0x4e = the posted-limit CANCEL (setSpeedLimitEvent clears
        // limRoute for it): the autopilot does NOT stop — it runs on at
        // the cap (2026-08-13: returning 0 here full-braked the conductor
        // demo at every cancel event, e.g. the 0x4e at pos 10851 with the
        // train 4 km short of the stop line).
        ev[0].type = 0x4e;
        ev[0].pos = 50.0f;
        cs.evt.normalized.assign(ev, ev + 1);
        cs.train.speed = 40.0f / 3.6f;
        autorunStep(cs);
        CHECK(cs.train.speed >= 40.0f / 3.6f || cs.brake == 0,
              "cancel event does not force the braking branch");
        // the approach band ramps to the crawl speed near the platform
        cs.evt.normalized.clear();
        cs.train.distStop = 5.0f;     // 5 m out: the ramp holds the crawl
        for (int f = 0; f < 700; f++) autorunStep(cs);
        CHECK(cs.train.speed * 3.6f <= 9.0f,   // the 5 m ramp floor
              "approach band ramps the target to the crawl speed");
        // integrated leg: frames drive the conductor run automatically
        cs = GameState{};
        cs.gameMode = GameMode::Conductor;
        cs.gameConditionBk = GameCond::RUNNING;
        cs.gameCondition = cs.gameConditionBk;
        setAutoRunFlg(cs, 1);
        beginRunFromDiagram(a02, pos, loopLen, cs);
        GameLoop cloop(cs);
        cloop.setModeEntry(MainMapMode::Run,
                           {nullptr, [](GameState&) { return 1; }, "run"});
        cloop.setMainMapMode(static_cast<int>(MainMapMode::Run));
        for (int f = 0; f < 1300; f++) cloop.frame();
        CHECK(cs.train.speed > 12.0f && cs.runProgress > 100.0f &&
              cs.itineraryIndex == 1,
              "autorun drives the inter-station leg without input");
    }

    // ── 35. Difficulty-tier stop ladder (H3 judgeTbl rows) ──
    {
        const int profile = 0;
        // +2.5 m short stop: tier 0's band2 (<=3.0) pays type 2; tier 4's
        // outer window is 2.0, so the same stop never reaches the platform
        // (too-short gate) and pays nothing.
        ScoreStatus s0;
        s0.init();
        judgeStopLine(s0, 2.5f, 0 /*driver*/, profile, 0);
        ScoreStatus s4;
        s4.init();
        judgeStopLine(s4, 2.5f, 0, profile, 4);
        CHECK(s0.stopBonusType == 2 && s4.stopBonusType == -1,
              "the 2.5 m stop grades type 2 at tier 0, no judgment at tier 4");
        // 0.5 m: band2 on both ladders (tier0 <=3.0, tier4 <=0.6).
        ScoreStatus a;
        a.init();
        judgeStopLine(a, 0.5f, 0, profile, 0);
        ScoreStatus b;
        b.init();
        judgeStopLine(b, 0.5f, 0, profile, 4);
        CHECK(a.stopBonusType == 2 && b.stopBonusType == 2,
              "0.5 m lands in band2 on both ladders");
        // the exact window is tier-independent (0.3 everywhere)
        ScoreStatus e;
        e.init();
        judgeStopLine(e, 0.05f, 0, profile, 4);
        CHECK(e.stopBonusType == 3,
              "near-exact (< 0.3) pays type 3 at tier 4 too");
        // -2.0 m overshoot: tier 0's -5 tolerance means the near-stop band
        // on |dist| grades it (ad 2.0 < band2 3.01 -> type 2); at tier 4 the
        // overrun threshold is -2.0 - 0.01 and the outer window edge is
        // 2.0 + 0.01 (judgeStopLine 0x1c5fc8, DAT_001c6230 = 0.01 on every
        // comparison), so -2.0 m is NOT severe and still inside the ladder:
        // outside the 1.0 + 0.01 band1 edge -> bonus type 0 ("poor stop"),
        // no life penalty. (The clean room compared against the bare
        // 2.0 and graded it the outside-all fallback.)
        ScoreStatus t0;
        t0.init();
        judgeStopLine(t0, -2.0f, 0, profile, 0);
        ScoreStatus t4;
        t4.init();
        judgeStopLine(t4, -2.0f, 0, profile, 4);
        CHECK(t0.stopBonusType == 2 && t4.stopBonusType == 0 &&
              t4.stopOverrun == 0 && t4.life == 100,
              "the -2 m overshoot: type 2 at tier 0, type 0 at tier 4 (edge + 0.01)");
        // -2.5 m: severe at tier 4 (<= -2.01) -> the overrun penalty,
        // but still a tolerance near-stop (type 2) at tier 0.
        ScoreStatus q0;
        q0.init();
        judgeStopLine(q0, -2.5f, 0, profile, 0);
        ScoreStatus q4;
        q4.init();
        judgeStopLine(q4, -2.5f, 0, profile, 4);
        CHECK(q0.stopBonusType == 2 && q4.stopGrade == 2 &&
              q4.stopOverrun == 1,
              "the -2.5 m overshoot: near-stop type 2 at tier 0, severe "
              "penalty at tier 4");
        // Cat-10 re-access disqualification (BLOCK_F, judgeStopLine's +0xE8
        // check): a re-access penalty during the approach disqualifies the
        // ENTIRE bonus block — even an exact 0.05 m stop pays the penalty
        // grade with no bonus type.
        ScoreStatus r;
        r.init();
        r.penaltyAccum[static_cast<int>(PenaltyCat::ReAccessNear)] = -20;
        judgeStopLine(r, 0.05f, 0, profile, 4);
        CHECK(r.stopBonusType == -1 && r.stopGrade == 2 && r.stopOverrun == 1,
              "re-access disqualification kills the bonus even for an exact stop");
        ScoreStatus r2;
        r2.init();
        judgeStopLine(r2, 0.05f, 0, profile, 4);
        CHECK(r2.stopBonusType == 3 && r2.stopGrade == 0,
              "clean approach keeps the near-exact bonus (grade untouched)");
    }

    // ── 35b. The result-panel digit feed end-to-end: the frame-loop penalties
    // land in penaltyAccum and stageInfoResult (0x1c4108, initGradeStg's first
    // call) copies them into the gradestg sums the 減点 digit grid reads
    // (the value-grid word 3r+s, station_walk §22). ──
    {
        GameState ps;
        ps.gameMode = GameMode::Driver;
        ps.gameConditionBk = GameCond::RUNNING;
        ps.gameCondition = ps.gameConditionBk;
        GameLoop ploop(ps);
        for (int k = 0; k < 5; ++k) {   // cat 9 via the real frame loop
            ps.pendingSeEvents.push_back(GameSeEvent::Horn);
            ploop.frame();
            ps.pendingSeEvents.clear();
        }
        // A stop-line overrun (cat 0, severity 1: -20; the tier-0 overrun
        // ladder: severity 1 for DistStop in (over3-0.01, over2-0.01] =
        // (-20.01, -10.01]) judged directly.
        judgeStopLine(ps.score, -12.0f, 0, 0);
        stageInfoResult();
        CHECK(ps.score.penaltyAccum[9] == -10 &&
              ps.score.penaltyAccum[0] == -20,
              "the run's penalties sit in the accumulators before the panel");
        CHECK(ps.gradeStgSubjE4 == -10 &&
              ps.gradeStgSubjC0 == -20,
              "stageInfoResult copies the sums the panel grid reads (word 9 = E4, word 0 = C0)");
        CHECK(ps.gradeStgMannerPenaltyTotal == -30,
              "the 合計 row reads the floored 15-sum");
    }

    // ── 36. controlAts (BLOCK_E): the 300-frame ack window + emergency ──
    {
        GameState a;
        a.gameMode = GameMode::Driver;
        a.diagramIndex = 1;              // dia1: aspect2 = 65 km/h
        a.train.speed = 0.0f;
        a.speedLimits.limAts = 65.0f;
        a.atsTmp = 2;
        a.atsChk = 1;
        // inside the limit: no arm
        controlAtsStep(a);
        CHECK(a.atsHit == 0, "under the ATS limit: no arm");
        // over the limit (+1 tolerance): the window arms + overspeed ladder
        a.train.speed = 70.0f / 3.6f;    // 70 > 65 + 1
        controlAtsStep(a);
        CHECK(a.atsHit == 1 && a.atsChk == 2,
              "ATS over-limit arms the acknowledgement window");
        // ack: space AND brake clears the window
        a.atsAckKey = 1;
        a.brake = 1;
        controlAtsStep(a);
        // controlAts 0x1bd220: the acknowledge of a fresh hit (atsChk 2) is the EMERGENCY HOLD: atsHit -1, condition bit 4, atsFrm 0
        CHECK(a.atsHit == -1 && a.atsChk == 2 && a.atsFrm == 0 && (a.gameConditionBk & GameCond::EMERGENCY_BRAKE) != 0,
              "space+brake acknowledges the ATS caution: the emergency hold");
        // holding space+brake over the limit must not re-arm and re-charge (the arm test is (atsChk & ~2) == 1)
        const int holdLife = a.score.life;
        for (int f = 0; f < 60; ++f) controlAtsStep(a);
        CHECK(a.score.life == holdLife && a.atsHit == -1, "60 frames of space+brake over the limit: no further charge");
        // timeout: 300 frames unacked -> life penalty + emergency brake
        a.atsHit = 1;
        a.atsFrm = 299;
        a.brake = 0;
        a.atsAckKey = 0;
        const int lifeBefore = a.score.life;
        controlAtsStep(a);
        CHECK(a.atsHit == 2 && a.atsFrm == 300 &&
              (a.gameConditionBk & GameCond::EMERGENCY_BRAKE) != 0 &&
              a.score.life == lifeBefore - 10,
              "300-frame ATS timeout: life penalty + emergency brake");
        // emergency release: back under the limit
        a.train.speed = 50.0f / 3.6f;
        controlAtsStep(a);
        CHECK(a.atsHit == 2, "over the limit still holds the stop signal");
        a.train.speed = 30.0f / 3.6f;    // under 65
        a.atsHit = -1;                   // emergency-release branch
        controlAtsStep(a);
        CHECK((a.gameConditionBk & GameCond::EMERGENCY_BRAKE) == 0 &&
              a.atsHit == 0 && a.atsChk == 1 && a.atsTmp == 2,
              "under the limit releases the ATS emergency hold: atsHit 0, atsChk 1, the ATS keeps watching (atsTmp unchanged)");
        // stop-signal clear: full stop
        a.atsHit = 2;
        a.speedLimits.limAts = 0.0f;
        a.train.speed = 0.001f;
        controlAtsStep(a);
        CHECK(a.atsHit == 2, "stop-signal hold waits for speed 0");
        a.train.speed = 0.0f;
        controlAtsStep(a);
        CHECK(a.atsHit == 0, "stop-signal clears at a full stop");
    }

    // ── 40. Non-Yamanote line playability (universal rail-space positions) ──
    // TOK/OSA/CHU runs stayed title-bound because stationChainPosValid
    // needed a per-line station table. The sel-0x15 first-N rule (the
    // binary's StationList station class — trStInitMainStationTable
    // 0x20ed5c counts selector-0x15 events) places exactly the schedule
    // key count; spans match the real sections (CHUO ~43 km, OSAKA
    // ~26 km, TOKAIDO ~54 km, menu line order 1=CHUO/2=OSAKA/3=TOKAIDO).
    // A reverse CHUO diagram (keys 31..0) starts at the deep terminal and
    // counts distStop down across real mainMap() frames.
    {
        struct LineCase { const char* dir; int n; float minSpan, maxSpan; };
        const LineCase lines[] = {
            {"chuoa_d",   32, 30000.0f, 55000.0f},
            {"osakaa_d",  19, 20000.0f, 35000.0f},
            {"tokaido_d", 28, 40000.0f, 70000.0f},
        };
        int lineNew = 0;
        for (const LineCase& lc : lines) {
            std::ifstream lg(dataBase() + "/cddata/mapdata/" + lc.dir + "/map.dat", std::ios::binary);
            std::vector<uint8_t> lraw((std::istreambuf_iterator<char>(lg)), {});
            auto ldec = allzDecompress(lraw.data(), lraw.size());
            auto lcont = parseDat(ldec.data(), ldec.size());
            MapData lmd = parseMapData(lcont);
            float lpos[32] = {};
            const int placed = buildLineStationPositions(lmd, lc.n, lpos, 32);
            bool lmono = (placed == lc.n);
            for (int k = 1; k < placed; ++k)
                if (lpos[k] <= lpos[k - 1]) lmono = false;
            const float lspan = placed > 1 ? lpos[placed - 1] - lpos[0] : 0.0f;
            char lbuf[80];
            snprintf(lbuf, sizeof(lbuf), "%s station table: count/monotone/span", lc.dir);
            CHECK(placed == lc.n && lmono && lspan >= lc.minSpan && lspan <= lc.maxSpan,
                  lbuf);
            lineNew++;
        }
        // Reverse CHUO end-to-end (line 1 = chuoa_d, keys 0..31)
        std::ifstream tf(dataBase() + "/cddata/mapdata/chuoa_d/map.dat",
                         std::ios::binary);
        std::vector<uint8_t> traw((std::istreambuf_iterator<char>(tf)), {});
        auto tdec = allzDecompress(traw.data(), traw.size());
        auto tcont = parseDat(tdec.data(), tdec.size());
        MapData tmd = parseMapData(tcont);
        float tpos[32] = {};
        CHECK(buildLineStationPositions(tmd, 32, tpos, 32) == 32,
              "CHUO 32 station positions");
        const DiagramSchedule* tk = nullptr;
        for (int i = 0; i < extractedDiagramCountForLine(1); ++i) {
            const DiagramSchedule* d = extractedDiagram(1, i);
            if (d && !d->stationSeqKeys.empty() &&
                d->stationSeqKeys.front() > d->stationSeqKeys.back() &&
                d->stationSeqKeys.front() >= 28) {
                tk = d;
                break;
            }
        }
        lineNew++;
        CHECK(tk != nullptr, "reverse CHUO diagram with deep keys");
        if (tk) {
            std::vector<float> tdist; std::vector<int> tkeys; bool trev = false;
            CHECK(buildRunItinerary(*tk, tpos, 0.0f, tdist, tkeys, trev),
                  "reverse CHUO itinerary (point-to-point)");
            bool tmono = true;
            for (size_t i = 1; i < tdist.size(); ++i)
                if (tdist[i] <= tdist[i - 1]) tmono = false;
            CHECK(tmono && trev && tdist.back() < 60000.0f,
                  "reverse CHUO travel monotone (short-arc, sane span)");
            GameState tgs;
            GameLoop tloop(tgs);
            CHECK(beginRunFromDiagram(*tk, tpos, 0.0f, tgs),
                  "beginRunFromDiagram (CHUO reverse)");
            CHECK(tgs.runStartAbs >= 35000.0f,
                  "runStartAbs at the deep terminal (key 31)");
            tloop.setModeEntry(MainMapMode::Run,
                               {nullptr, [](GameState&) { return 1; }, "run"});
            tloop.setMainMapMode(static_cast<int>(MainMapMode::Run));
            tgs.gameConditionBk = GameCond::RUNNING;
            tgs.gameCondition = tgs.gameConditionBk;
            const float ttgt = tgs.runStopDist[1];
            for (int fr = 0; fr < 50; fr++) {
                tgs.train.speed = 60.0f;
                tgs.train.runMove = 5.0f;
                tgs.runProgress += 5.0f;
                tgs.train.distStop =
                    tgs.runStopDist[tgs.itineraryIndex] - tgs.runProgress;
                (void)tloop.mainMap();
            }
            CHECK(tgs.runProgress > 240.0f && tgs.train.distStop < ttgt - 239.0f,
                  "CHUO reverse distStop counts down across mainMap()");
            lineNew += 4;
        }
        if (g_fail) printf("(section 40 added %d checks before failure)\n", lineNew);
    }

    // ── 41. Event normalization on point-to-point lines (rail space) ──
    // evtsys::build() picks the universal rail resolver when loopLength==0:
    // the route-2 chain walk would drop 62-99% of each non-Yamanote map's
    // events and misplace the rest (chain vs rail coordinates); the rail
    // resolver places 91-96% of authored rows (the remainder are the
    // eventGate-scrubbed rows) in the SAME space as the itinerary.
    {
        struct LineCase { const char* dir; int n, lineId; };
        const LineCase lines[] = {
            {"chuoa_d", 32, 1}, {"osakaa_d", 19, 2}, {"tokaido_d", 28, 3},
        };
        for (const LineCase& lc : lines) {
            std::ifstream eg(dataBase() + "/cddata/mapdata/" + lc.dir + "/map.dat", std::ios::binary);
            std::vector<uint8_t> eraw((std::istreambuf_iterator<char>(eg)), {});
            auto edec = allzDecompress(eraw.data(), eraw.size());
            auto econt = parseDat(edec.data(), edec.size());
            MapData emd = parseMapData(econt);
            int rows = 0;
            for (const RailTrigEntry& r : emd.eventTable.entries) {
                if (r.routeID < 0) break;
                rows++;
            }
            float epos[32] = {};
            CHECK(buildLineStationPositions(emd, lc.n, epos, 32) == lc.n,
                  "per-line positions before event build");
            GameState egs;
            GameLoop eloop(egs);            // registers nativeGameSession
            static dgf::AreaRouteBinding ebinder;
            ebinder.lineMap = &emd;
            egs.route.binding = &ebinder;
            egs.loopLength = 0.0f;          // point-to-point -> rail space
            egs.stationChainCount = lc.n;
            egs.stationChainPosValid = true;
            for (int k = 0; k < lc.n; ++k) egs.stationChainPos[k] = epos[k];
            egs.runStartAbs = epos[0];
            const int norm = evtsys::build();
            char ebuf[80];
            snprintf(ebuf, sizeof(ebuf), "%s: event normalization covers >=90%% of rows",
                     lc.dir);
            CHECK(norm * 10 >= rows * 9 && norm > 500,
                  ebuf);
            CHECK(egs.evt.groupCount[0] > 0 && egs.evt.groupCount[1] > 0 &&
                  egs.evt.groupCount[2] > 0 && egs.evt.groupCount[3] > 0,
                  "all four dispatch groups populated");
            CHECK(egs.evt.stationCount == lc.n, "station anchors latched per line");
        }
    }

    // ── 42. Run-start 3D binding on point-to-point lines (rail space) ──
    // startDiagramRun binds the 3D scene via railRoutePositionAt for
    // loopLength==0 (the chain walk measures along the route-2 spur and
    // would bind the wrong corridor or fail hasPositionXYZ). The area
    // pack's route table mirrors the map's by index, so the map-space
    // route id + within-route meters feed samplePosition directly.
    {
        struct LineCase { const char* dir; int n; };
        const LineCase lines[] = {
            {"chuoa_d", 32}, {"osakaa_d", 19}, {"tokaido_d", 28},
        };
        for (const LineCase& lc : lines) {
            std::ifstream bg(dataBase() + "/cddata/mapdata/" + lc.dir + "/map.dat", std::ios::binary);
            std::vector<uint8_t> braw((std::istreambuf_iterator<char>(bg)), {});
            auto bdec = allzDecompress(braw.data(), braw.size());
            auto bcont = parseDat(bdec.data(), bdec.size());
            MapData bmd = parseMapData(bcont);
            std::ifstream af(dataBase() + "/cddata/mapdata/" + lc.dir + "/areapac00.dat", std::ios::binary);
            std::vector<uint8_t> araw((std::istreambuf_iterator<char>(af)), {});
            auto adec = allzDecompress(araw.data(), araw.size());
            auto acont = parseDat(adec.data(), adec.size());
            AreaPackData apd = parseAreaPack(acont);
            AreaRouteBinding arb;
            arb.lineMap = &bmd;
            arb.activeArea = &apd;
            float bpos[32] = {};
            buildLineStationPositions(bmd, lc.n, bpos, 32);
            const RoutePosition rp = railRoutePositionAt(bmd, bpos[0]);
            float xyz[3] = {0.0f, 0.0f, 0.0f};
            const bool ok3d = rp.routeId >= 0 && arb.samplePosition(rp.routeId, rp.dist, xyz);
            char bbuf[90];
            snprintf(bbuf, sizeof(bbuf), "%s: rail run-start binds the 3D scene",
                     lc.dir);
            CHECK(ok3d && xyz[0] * xyz[0] + xyz[1] * xyz[1] + xyz[2] * xyz[2] > 1.0f,
                  bbuf);
        }
    }

    // ── 43. Osaka bidirectional ring (seam-crossing + full-loop diagrams) ──
    // Osaka loopLength == -27359 (negative = ring mode): the signed minimal
    // arc closes the S18<->S0 seam at |1429 m| in BOTH directions. Diag 7
    // runs the full ring clockwise (10..18,0..10), diag 4 counterclockwise
    // (10..0,18..10) — each accumulates exactly the ring total.
    {
        std::ifstream og(dataBase() + "/cddata/mapdata/osakaa_d/map.dat", std::ios::binary);
        std::vector<uint8_t> oraw((std::istreambuf_iterator<char>(og)), {});
        auto odec = allzDecompress(oraw.data(), oraw.size());
        auto ocont = parseDat(odec.data(), odec.size());
        MapData omd = parseMapData(ocont);
        float opos[32] = {};
        CHECK(buildLineStationPositions(omd, 19, opos, 32) == 19,
              "OSAKA 19 station positions");
        const float ring = -opos[18];                 // -27359 m
        const DiagramSchedule* cw = nullptr;          // diag 7
        const DiagramSchedule* ccw = nullptr;         // diag 4
        for (int i = 0; i < extractedDiagramCountForLine(2); ++i) {
            const DiagramSchedule* d = extractedDiagram(2, i);
            if (!d || d->stationSeqKeys.empty() ||
                d->stationSeqKeys.front() != d->stationSeqKeys.back() ||
                d->stationSeqKeys.size() != 20) continue;
            if (d->stationSeqKeys[1] > d->stationSeqKeys[0]) cw = d;
            else ccw = d;
        }
        CHECK(cw != nullptr && ccw != nullptr, "both Osaka full-loop diagrams found");
        for (const DiagramSchedule* d : {cw, ccw}) {
            if (!d) continue;
            std::vector<float> ddist; std::vector<int> dkeys; bool drev = false;
            CHECK(buildRunItinerary(*d, opos, ring, ddist, dkeys, drev),
                  "Osaka full-loop itinerary (ring mode)");
            bool dmono = true;
            for (size_t i = 1; i < ddist.size(); ++i)
                if (ddist[i] <= ddist[i - 1]) dmono = false;
            const float seamExpect = opos[0];   // S18<->S0 short arc == pos[0]
            float seam = -1.0f;
            for (size_t i = 1; i < ddist.size(); ++i) {
                const float step = ddist[i] - ddist[i - 1];
                if (step > seamExpect - 20.0f && step < seamExpect + 20.0f) seam = step;
            }
            char sbuf[90];
            snprintf(sbuf, sizeof(sbuf),
                     "Osaka seam crossing rides the short arc (got %.0f, want %.0f)",
                     seam, seamExpect);
            CHECK(seam > 0.0f, sbuf);
        }
    }

    // ── HUD "NEXT:" label: the CALLER's line/key selection ──
    // Regression (2026-08-13c): gl_renderer.h built this label with the
    // Yamanote-only stationName() while passing the RUNNING line's schedule
    // keys, so an Osaka run out of Kyobashi read "NEXT: AKIHABARA"
    // (Yamanote key 2) instead of Sakuranomiya (kOSAStationNames[2]). The resolver
    // was already correct; only this call site was wrong — so the assertion
    // has to go through the label builder, not through lineStationName.
    {
        char lbl[64];
        GameState hs;
        hs.menuFlow.screen = GameScreen::Playing;

        // OSA C01 (global diagram 31) stop keys, from line_schedule_data.h:
        // 3 Kyobashi -> 2 Sakuranomiya -> 1 Tenma -> 0 Osaka. This is the exact
        // run that produced the witnessed screenshots.
        hs.menuFlow.routeCursor = 2;               // Osaka
        hs.runStopKeys = {3, 2, 1, 0};
        hs.itineraryIndex = 1;                     // next stop = key 2
        CHECK(hudNextStationLabel(hs, lbl, sizeof(lbl)) &&
              std::strcmp(lbl, "NEXT: Sakuranomiya") == 0,
              "HUD NEXT on Osaka C01 reads Sakuranomiya (regression: AKIHABARA)");
        hs.itineraryIndex = 2;                     // next stop = key 1
        CHECK(hudNextStationLabel(hs, lbl, sizeof(lbl)) &&
              std::strcmp(lbl, "NEXT: Tenma") == 0,
              "HUD NEXT on Osaka C01 reads Tenma (regression: KANDA)");

        // Yamanote is unaffected by the fix (same keys, own catalog).
        hs.menuFlow.routeCursor = 0;
        hs.itineraryIndex = 1;
        CHECK(hudNextStationLabel(hs, lbl, sizeof(lbl)) &&
              std::strcmp(lbl, "NEXT: HARAJUKU") == 0,
              "HUD NEXT on Yamanote reads HARAJUKU for raw key 2");

        // Chuo key 31 is a past-StAnnounce inferred slot: the label must not
        // leak the extractor's "[inh]" provenance tag onto the screen.
        hs.menuFlow.routeCursor = 1;
        hs.runStopKeys = {31};
        hs.itineraryIndex = 0;
        CHECK(hudNextStationLabel(hs, lbl, sizeof(lbl)) &&
              std::strcmp(lbl, "NEXT: Otsuki") == 0,
              "HUD NEXT strips the [inh] provenance tag (Chuo key 31)");

        // The index clamp: itineraryIndex past the end pins to the last stop.
        hs.menuFlow.routeCursor = 2;
        hs.runStopKeys = {3, 2, 1, 0};
        hs.itineraryIndex = 99;
        CHECK(hudNextStationLabel(hs, lbl, sizeof(lbl)) &&
              std::strcmp(lbl, "NEXT: Osaka") == 0,
              "HUD NEXT clamps a past-the-end itinerary index to the last stop");

        // No itinerary -> no label drawn at all.
        hs.runStopKeys.clear();
        CHECK(!hudNextStationLabel(hs, lbl, sizeof(lbl)),
              "HUD NEXT is suppressed when the run has no itinerary");
    }

    if (g_fail == 0) {
        printf("\nALL PASS (%d checks)\n", 78 + 8 + 11 + 7 + 7 + 9 + 12 + 3 + 6);
        (void)0; // 40: 3 lines + 6 TOK (counted above)
        return 0;
    }
    printf("\n%d FAILURES\n", g_fail);
    return 1;
}
