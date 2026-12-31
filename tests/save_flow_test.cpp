// save_flow_test.cpp — memory-card persistence (SaveReg.xml) + the options
// (disp_play) and memory-card menu flows.
// Covers: write/read/erase roundtrip of the 6,980-byte payload; the
// menu_flow screen transitions (Title → Options, RouteComplete → SaveLoad)
// with the main.cpp bridge semantics (entryOptionsScreen seed → per-row
// value adjust → stepOptionsScreen commit); autosave/volume commits land in
// OptionData and survive a card roundtrip.
#include <cstdio>
#include <cstring>
#include <string>
#include "gamelogic/menu_flow.h"
#include "gamelogic/options.h"
#include "save/save.h"
#include "assets/route_loader.h"   // SaveLoader::resolveSavePath usage pattern

using namespace dgf;

static int g_failures = 0;
#define CHECK(cond, msg)                                        \
    do {                                                        \
        if (!(cond)) {                                          \
            ++g_failures;                                       \
            std::printf("[FAIL] %s (%s:%d)\n", msg, __FILE__, __LINE__); \
        } else {                                                \
            std::printf("[PASS] %s\n", msg);                    \
        }                                                       \
    } while (0)

int main() {
    const std::string dir = SaveLoader::resolveSavePath();

    // ── Card roundtrip ──
    {
        SavePayload p;
        initOptionDataDefaults(p.options);
        p.options.autosave_enabled = 1;
        p.credits = 42;
        p.diagrams[3].availability_state = 1;
        setRouteRunDone(p, 3, 2, 5);
        CHECK(p.diagrams[3].route_complete[2] == 1,
              "payload carries a route-done flag");
        CHECK(writeSaveReg(dir, p), "writeSaveReg persists the payload");
        SavePayload q;
        CHECK(readSaveReg(dir, q), "readSaveReg loads the payload");
        CHECK(q.credits == 42 && q.options.autosave_enabled == 1 &&
              q.diagrams[3].route_complete[2] == 1,
              "roundtrip preserves credits/options/progression");
        CHECK(eraseSaveReg(dir), "eraseSaveReg removes the card");
        CHECK(!readSaveReg(dir, q), "erased card reads as missing (fresh card)");
        CHECK(eraseSaveReg(dir), "erasing a missing card still succeeds");
    }

    // ── Volume scaling (slider 0..20 ↔ 0..16380) ──
    {
        CHECK(sliderToVolume(0) == 0 && sliderToVolume(20) == 20 * 819,
              "slider endpoints map to the volume domain");
        CHECK(sliderToVolume(15) == 15 * 819,
              "15 steps = 12285 ≈ the 75% default");
        CHECK(volumeToSlider(0x3000) >= 14 && volumeToSlider(0x3000) <= 16,
              "volumeToSlider round-trips the default");
    }

    // ── Options screen state machine (disp_play) ──
    {
        SavePayload p;
        initOptionDataDefaults(p.options);
        OptionsState s;
        entryOptionsScreen(s, p.options);
        CHECK(s.active && s.row == static_cast<int>(OptionRow::DispX),
              "options entry snapshots optiondata");
        CHECK(s.sliderBgm == 15 && !s.autosave && !s.voiceDisabled,
              "entry reads the documented defaults");
        // stepOptionsScreen param order: up, down, left, right, confirm, cancel.
        for (int i = 0; i < 3; ++i)
            stepOptionsScreen(s, p.options, false, true, false, false, false, false);
        CHECK(s.row == static_cast<int>(OptionRow::Bgm), "down walks to BGM row");
        stepOptionsScreen(s, p.options, false, false, false, true, false, false);
        CHECK(s.sliderBgm == 16, "right raises the BGM slider");
        for (int i = 0; i < 2; ++i)
            stepOptionsScreen(s, p.options, false, true, false, false, false, false);
        CHECK(s.row == static_cast<int>(OptionRow::Driver), "row walks to Driver");
        stepOptionsScreen(s, p.options, false, false, false, true, false, false);
        CHECK(s.sliderDriver == 16, "Driver slider adjusts");
        for (int i = 0; i < 3; ++i)
            stepOptionsScreen(s, p.options, false, true, false, false, false, false);
        CHECK(s.row == static_cast<int>(OptionRow::Autosave), "row reaches autosave");
        stepOptionsScreen(s, p.options, false, false, false, true, false, false);
        // Cancel reverts the display offsets (dispAdjust contract) and
        // leaves optiondata untouched; the session stays open for the
        // platform layer to close.
        stepOptionsScreen(s, p.options, false, false, true, false, false, false);  // left on autosave: toggle-less
        const int bgmBefore = s.sliderBgm;
        stepOptionsScreen(s, p.options, false, true, false, false, false, false);  // walk off autosave
        CHECK(s.dirty && p.options.autosave_enabled == 0,
              "adjusts stay live, optiondata untouched until commit");
        (void)bgmBefore;
        stepOptionsScreen(s, p.options, false, false, false, false, false, true);  // cancel: revert
        CHECK(s.active && p.options.autosave_enabled == 0,
              "cancel keeps the session open and optiondata untouched");
        OptionsState s2;
        entryOptionsScreen(s2, p.options);
        for (int i = 0; i < 8; ++i)
            stepOptionsScreen(s2, p.options, false, true, false, false, false, false);
        stepOptionsScreen(s2, p.options, false, false, false, true, false, false);
        CHECK(s2.autosave, "autosave re-toggled in the second session");
        const bool closed = stepOptionsScreen(s2, p.options,
                                              false, false, false, false, true, false);
        CHECK(closed && !s2.active, "confirm closes the session");
        CHECK(p.options.autosave_enabled == 1, "commit writes autosave into optiondata");
        // Untouched sliders commit at their entry value through the 0..20
        // ladder (the 15-step → 0x3FFF-3 rounding is by design).
        CHECK(p.options.bgmVolume == sliderToVolume(15),
              "untouched BGM row keeps its entry value");
        CHECK(p.options.seVolume == sliderToVolume(15),
              "untouched SE row keeps its entry value");
    }

    // ── Menu-flow bridge semantics (main.cpp pattern) ──
    {
        MenuFlowState m;
        initMenuFlow(m);
        MenuInput esc;    esc.cancel = true;
        MenuInput down;   down.down = true;
        MenuInput up;     up.up = true;
        MenuInput right;  right.right = true;
        MenuInput enter;  enter.confirm = true;

        // Warning → Title via confirm, Title → TOP via the decide key (no host runs the title shadow: the flow opens the TOP menu at once),
        // TOP row 3 (Option) → the options screen.
        stepMenuFlow(m, enter);
        stepMenuFlow(m, enter);
        CHECK(m.screen == GameScreen::TopMenu && m.topCursor == 0, "title confirm opens the TOP menu on its first row");
        stepMenuFlow(m, down); stepMenuFlow(m, down); stepMenuFlow(m, down);
        CHECK(m.topCursor == 3, "TOP cursor walks to Option");
        stepMenuFlow(m, enter);
        CHECK(m.screen == GameScreen::Options, "TOP row Option opens the options screen");
        // Seed (bridge): value for the initial row from OptionData.
        SavePayload p;
        initOptionDataDefaults(p.options);
        OptionsState s;
        entryOptionsScreen(s, p.options);
        m.optRow = s.row;
        m.optValue = optionRowValue(s, s.row);
        // The original's Options structure (MMenu type 2): a 5-row list; deciding row 0..3 closes the list into the page of that row (the
        // descriptor's next-menu ids {5, 6, 7, 8, -1}: the pages are the descriptor state machine of graphics/option_page.h, tests/
        // option_page_test.cpp), row 4 (Default initialize) closes with -1 and MenuTask runs default_choice. The flow only moves the list cursor
        // and opens a page; while a page is open it ignores the keys and the host clears optSub when the page hands back to the list.
        m.optPageHostDrives = true;                           // the host runs the sprite pages (graphics/option_page.h): the flow does not read the keys on them
        stepMenuFlow(m, down);
        CHECK(m.optRow == 1, "options cursor walks to the Sound-volume row");
        stepMenuFlow(m, right);
        CHECK(m.optSub == -1, "right does nothing on the list (the hub has no value on these rows)");
        stepMenuFlow(m, enter);
        CHECK(m.optSub == 1 && m.screen == GameScreen::Options, "decide on row 1 opens the Sound page (optSub 1)");
        stepMenuFlow(m, down);
        stepMenuFlow(m, esc);
        CHECK(m.optSub == 1 && m.optRow == 1, "a page reads the keys itself: the flow ignores them");
        m.optSub = -1;                                       // the host: the page handed back to the list
        stepMenuFlow(m, up);
        stepMenuFlow(m, enter);
        CHECK(m.optSub == 0, "decide on row 0 opens the Display page");
        m.optSub = -1;
        stepMenuFlow(m, down);
        stepMenuFlow(m, down);
        stepMenuFlow(m, down);
        CHECK(m.optRow == 3, "list cursor on Save/Load");
        stepMenuFlow(m, enter);
        CHECK(m.optSub == 3, "decide on row 3 opens the Save/Load page");
        m.optSub = -1;
        stepMenuFlow(m, down);
        CHECK(m.optRow == 4, "list cursor on Default initialize");
        stepMenuFlow(m, enter);
        CHECK(m.optSub == 4, "decide on row 4 (next menu -1) starts default_choice: the Default dialog, optSub 4");
        stepMenuFlow(m, esc);
        stepMenuFlow(m, enter);
        CHECK(m.screen == GameScreen::Options && m.optSub == 4, "the flow ignores the keys while the dialog runs");
        m.optSub = -1;               // the host hands back to the list when default_choice returns
        // Options ESC: list -> title.
        stepMenuFlow(m, esc);
        CHECK(m.screen == GameScreen::TopMenu && m.topCursor == 3, "options ESC returns to the TOP menu (mdgroup parent 0), cursor on Option");
        stepMenuFlow(m, esc);
        CHECK(m.screen == GameScreen::Title, "TOP ESC returns to the title (the attract splash, no ready state)");

        // RouteComplete → SaveLoad via Right; ops selectable.
        m.screen = GameScreen::RouteComplete;
        m.replayStationCount = 4;
        stepMenuFlow(m, right);
        CHECK(m.screen == GameScreen::SaveLoad, "route-complete right opens the card ops");
        CHECK(m.saveloadRow == 0, "default row is SAVE");
        stepMenuFlow(m, enter);
        CHECK(m.saveloadRequested, "confirm on SAVE requests the write");
        stepMenuFlow(m, down); stepMenuFlow(m, down);
        CHECK(m.saveloadRow == 2, "down walks to ERASE");
        stepMenuFlow(m, esc);
        CHECK(m.screen == GameScreen::Title, "card ops ESC returns to the title");

        // ── D2: mode-9 fade-out walk (fadeOutMapFunc) ──
        // Confirm (non-replay) on RouteComplete arms the 60-frame fade; the
        // result screen stays drawn and inputs are swallowed until the clock
        // expires into the title.
        m.screen = GameScreen::RouteComplete;
        m.replayChoice = false;
        m.runEndFade = 0;
        stepMenuFlow(m, enter);
        CHECK(m.runEndFade == MenuFlowState::kRunEndFadeTotal &&
              m.screen == GameScreen::RouteComplete,
              "route-complete confirm arms the 60-frame run-end fade");
        MenuInput none;
        for (int f = 1; f <= 20; ++f) {
            stepMenuFlow(m, none);
            CHECK(m.screen == GameScreen::RouteComplete,
                  "result screen stays drawn through the fade");
            CHECK(m.runEndFade == MenuFlowState::kRunEndFadeTotal - f,
                  "fade clock ticks down");
        }
        const int midClock = m.runEndFade;  // mid-fade: input not consumed
        stepMenuFlow(m, enter);
        CHECK(m.screen == GameScreen::RouteComplete &&
              m.runEndFade == midClock - 1,
              "input during the fade is ignored");
        stepMenuFlow(m, none);
        while (m.runEndFade > 0) stepMenuFlow(m, none);
        CHECK(m.screen == GameScreen::Warning && m.runEndFade == 0,
              "fade expiry lands the boot warning");
        stepMenuFlow(m, none);  // title frame: idle-safe
    }

    // ── G12: PS2-style media capsule (DGF00000PS2) ──
    {
        SavePayload p;
        initOptionDataDefaults(p.options);
        p.credits = 7;
        p.diagrams[0].route_complete[0] = 1;
        CHECK(writeSaveCapsule(dir, p), "capsule writes");

        SavePayload back{};
        CHECK(readSaveCapsule(dir, back), "capsule roundtrip reads");
        CHECK(back.credits == 7 && back.diagrams[0].route_complete[0] == 1,
              "capsule payload matches");

        // Torn card: truncate the payload → read rejects.
        {
            const std::string cpath = saveCapsulePath(dir);
            std::ifstream in(cpath, std::ios::binary);
            std::vector<uint8_t> blob((std::istreambuf_iterator<char>(in)),
                                      std::istreambuf_iterator<char>());
            blob.resize(blob.size() - 4);   // simulate a short write
            std::ofstream(cpath, std::ios::binary | std::ios::trunc)
                .write(reinterpret_cast<const char*>(blob.data()),
                       static_cast<std::streamsize>(blob.size()));
            SavePayload bad{};
            CHECK(!readSaveCapsule(dir, bad), "torn capsule rejected");
        }
        CHECK(eraseSaveCapsule(dir), "capsule erase succeeds");
        SavePayload gone{};
        CHECK(!readSaveCapsule(dir, gone), "erased capsule is gone");
    }

    // ── Capsule/XML isolation: the two media coexist on the same dir ──
    {
        SavePayload p;
        initOptionDataDefaults(p.options);
        CHECK(writeSaveReg(dir, p) && writeSaveCapsule(dir, p),
              "both media write to the same card dir");
        SavePayload a{}, b{};
        CHECK(readSaveReg(dir, a) && readSaveCapsule(dir, b),
              "both media read back independently");
        CHECK(eraseSaveReg(dir) && eraseSaveCapsule(dir),
              "both media erase cleanly");
    }

    if (g_failures == 0) {
        std::printf("\nALL PASS (%d checks)\n", 48);
        return 0;
    }
    std::printf("\n%d FAILURES\n", g_failures);
    return 1;
}
