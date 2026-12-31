// menu_flows_test.cpp — MenuFlows: pause menu (BLOCK_H H5), options screen
// incl. dispAdjust (BLOCK_C C1 subproc 1 / BLOCK_A field map), memory-card
// save/load wizard (BLOCK_A A5), replay menu station-range picker
// (BLOCK_C C7), and the lecture end-of-run chain (BLOCK_I §5.5/§8).
// All pure logic — no GL/audio device involved.

#include "../src/gamelogic/game_loop.h"
#include "../src/gamelogic/winlose.h"
#include "../src/gamelogic/lecture.h"
#include "../src/gamelogic/menu.h"
#include "../src/gamelogic/options.h"
#include "../src/save/mcard.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>
#include <string>

using namespace dgf;

static int g_checks = 0;
static void check(bool cond, const char* what) {
    g_checks++;
    if (!cond) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        std::exit(1);
    }
    std::printf("[PASS] %s\n", what);
}

int main() {
    // ── 1. Pause entry bookkeeping (BLOCK_H H5) ──
    {
        GameState gs;
        GameLoop loop(gs);
        gs.mainMapMode = MainMapMode::Run;
        gs.gameMode = GameMode::Driver;
        // checkPause gates.
        check(!checkPause(gs, false), "no pause without the pause key");
        check(checkPause(gs, true), "pause accepted in Run mode with key");
        gs.gameMode = GameMode::Lecture;
        check(!checkPause(gs, true), "pause suppressed in lecture mode");
        gs.gameMode = GameMode::Replay;
        check(!checkPause(gs, true), "pause suppressed in replay mode");
        gs.gameMode = GameMode::Driver;
        gs.mainMapMode = MainMapMode::Pause;
        check(!checkPause(gs, true), "pause suppressed while already paused");

        // initPause → PAUSE freeze + Pause mode + menu seeds.
        gs.mainMapMode = MainMapMode::Run;
        initPause(gs);
        check((gs.gameConditionBk & GameCond::PAUSE) != 0,
              "initPause sets the PAUSE freeze bit");
        check(gs.mainMapMode == MainMapMode::Pause, "initPause enters mode 7");
        // (the pause menu itself - the fades, the cursor, the pages, the exits - is graphics/pause_menu.h, tests/pause_menu_test.cpp)
        // checkPause 0x1eb3fc: the station-stop / doors bit (GameCondition bit 8) keeps the pause key off.
        gs.mainMapMode = MainMapMode::Run;
        gs.gameCondition = GameCond::DOORS;
        check(!checkPause(gs, true), "pause suppressed while the doors bit is set");
        gs.gameCondition = 0;
        // unpause restores the pre-pause mode and clears PAUSE (the headless bookkeeping).
        initPause(gs);
        gs.mainMapModeBk = MainMapMode::Run;
        unpause(gs);
        check(gs.mainMapMode == MainMapMode::Run &&
              (gs.gameConditionBk & GameCond::PAUSE) == 0,
              "unpause restores the pre-pause mode and clears PAUSE");
    }

    // ── 2. Options screen incl. dispAdjust (C1 subproc 1) ──
    {
        OptionData opt;
        initOptionDataDefaults(opt);
        check(opt.bgmVolume == 0x3000 && opt.dispOffsetX == 0 &&
              opt.autosave_enabled == 0 && opt.voiceAnnounceDisabled == 0,
              "initOptionData defaults: volumes 0x3000, offsets 0, autosave off");
        // Slider scale: 0..20 steps → full scale 16380 (20*819, one tick
        // shy of 0x3FFF — the documented 0-20-step UI constant).
        check(sliderToVolume(20) == 16380, "slider 20 hits the 16380 full scale");
        check(sliderToVolume(15) == 12285, "slider 15 ≈ 0x3000 (75%)");
        check(volumeToSlider(0) == 0 && volumeToSlider(0x3FFF) == 20,
              "volumeToSlider round-trips the bounds");
        check(volumeToSlider(sliderToVolume(7)) == 7,
              "slider→volume→slider round-trips");

        OptionsState s;
        opt.dispOffsetX = 24;
        opt.dispOffsetY = -12;
        opt.bgmVolume = 0x1FFF;
        entryOptionsScreen(s, opt);
        check(s.dispX == 24 && s.dispXBk == 24 && s.dispY == -12 && s.dispYBk == -12,
              "disp_play entry snapshots offsets into live + backup");
        check(s.sliderBgm == volumeToSlider(0x1FFF) && s.row == 0,
              "entry reads the volume cluster into sliders, cursor at row 0");
        // Move rows: down to row 1 (DispY), adjust, confirm.
        stepOptionsScreen(s, opt, false, true, false, false, false, false);
        stepOptionsScreen(s, opt, false, false, false, true, false, false);
        check(s.dispY == -11, "right on DispY row adjusts the live copy");
        check(opt.dispOffsetY == -12, "optiondata untouched until confirm");
        // Cancel reverts the live copy to the backup.
        stepOptionsScreen(s, opt, false, false, false, false, false, true);
        check(s.dispY == -12, "cancel reverts the display offset (dispadjman)");
        // Re-adjust + confirm commits everything into optiondata.
        stepOptionsScreen(s, opt, false, false, false, true, false, false);
        stepOptionsScreen(s, opt, false, false, false, true, false, false);
        stepOptionsScreen(s, opt, false, false, false, false, true, false);
        check(s.active == false, "confirm closes the options screen");
        check(opt.dispOffsetY == -10, "confirm writes the display offset");
        check(opt.autosave_enabled == 0, "untouched rows keep their values");
        // Toggle voice + autosave rows and commit.
        entryOptionsScreen(s, opt);
        for (int r = 0; r < static_cast<int>(OptionRow::Voice); ++r)
            stepOptionsScreen(s, opt, false, true, false, false, false, false);
        stepOptionsScreen(s, opt, false, false, false, false, false, false);  // toggle
        stepOptionsScreen(s, opt, false, false, true, false, false, false);
        check(s.voiceDisabled == true, "voice row toggles the +0x20 flag");
        for (int r = static_cast<int>(OptionRow::Voice);
             r < static_cast<int>(OptionRow::Autosave); ++r)
            stepOptionsScreen(s, opt, false, true, false, false, false, false);
        stepOptionsScreen(s, opt, false, false, true, false, false, false);
        stepOptionsScreen(s, opt, false, false, false, false, true, false);
        check(opt.voiceAnnounceDisabled == 1 && opt.autosave_enabled == 1,
              "voice + autosave rows commit");
        resetOptionsToDefault(opt);
        check(opt.voiceAnnounceDisabled == 0 && opt.autosave_enabled == 0 &&
              opt.bgmVolume == 0x3000,
              "default_choice resets every option field");
    }

    // ── 3. Memory-card save/load wizard (BLOCK_A A5) ──
    {
        SaveCardState sc;
        sc.savePath = "/tmp/dgf_menu_flows_save_test/SaveReg.xml";
        check(getMCardStatus(sc) == MCardStatus::None, "card status starts None");
        // checkMCardExist: one-frame fake delay then commit.
        check(!stepCardCheck(sc.checkExist), "card check first frame: pending");
        check(stepCardCheck(sc.checkExist), "card check second frame: commits");
        // Wizard: decline → Removed.
        entryMcmSaveAsk(sc);
        stepSaveWizard(sc, false);
        check(sc.status == MCardStatus::Removed, "declined save → card removed");
        // Wizard: accept → Dir → Icon → Save → Done, status Ok.
        entryMcmSaveAsk(sc);
        stepSaveWizard(sc, true);
        check(sc.wiz == SaveCardState::WizStep::Dir, "ask-yes advances to Dir");
        stepSaveWizard(sc, true);
        stepSaveWizard(sc, true);
        stepSaveWizard(sc, true);
        check(sc.status == MCardStatus::Ok && sc.wiz == SaveCardState::WizStep::Done,
              "wizard completes: save step runs and status = Ok(3)");
        // Roundtrip through a real file.
        SavePayload payload;
        payload = SavePayload{};
        payload.options.bgmVolume = 0x1234;
        payload.credits = 7;
        payload.diagrams[3].clear_rank = 2;
        {
            std::string dir = "/tmp/dgf_menu_flows_save_test";
            if (mkdir(dir.c_str(), 0755) != 0) { /* dir exists */ }
        }
        check(saveGameDataTo(sc, payload), "saveGameData writes SaveReg.xml");
        check(sc.status == MCardStatus::Ok, "post-save card status = Ok(3)");
        SavePayload loaded;
        loaded = SavePayload{};
        check(loadGameDataFrom(sc, loaded), "loadGameData reads the file back");
        check(checkSaveData(payload, loaded), "save→load round-trips byte-exact");
        check(loaded.options.bgmVolume == 0x1234 && loaded.credits == 7 &&
              loaded.diagrams[3].clear_rank == 2,
              "round-tripped content matches (options/credits/diagram)");
    }

    // ── 4. Replay menu station-range picker (BLOCK_C C7) ──
    {
        ReplayMenuState r;
        entryReplayMenu(r, 3, 4);   // 4 stations: direct clamp path
        check(r.active && r.stationCount == 4 && r.startSta == 0 && r.endSta == 1,
              "replay entry seeds the 0..1 range for a 4-stop diagram");
        moveReplayHandle(r, 0, -1);
        check(r.startSta == 0, "start handle clamps at aro_point_min");
        moveReplayHandle(r, 1, 5);
        check(r.endSta == 3, "end handle clamps at aro_point_max (≤5 path)");
        moveReplayHandle(r, 0, 2);
        check(r.startSta == 2 && r.endSta == 3,
              "start past end drags end along (range stays ordered)");
        // >5 stations: windowed cursor pages at the visible edge.
        ReplayMenuState w;
        entryReplayMenu(w, 3, 29);
        check(w.windowCursor == 0, "29-stop diagram: window opens at row 0");
        for (int i = 0; i < 3; ++i) moveReplayHandle(w, 1, 1);   // end → 4
        check(w.endSta == 4 && w.windowCursor == 0,
              "end handle inside the 5-row window: no page shift");
        moveReplayHandle(w, 1, 1);   // end → 5, past the window edge
        check(w.windowCursor == 1, "window paged forward at the edge");
        moveReplayHandle(w, 1, 1);   // end → 6
        check(w.endSta == 6 && w.windowCursor == 2,
              "end handle lands at the paged position");
        // Confirm commits the range; cancel records the exit reason.
        bool closed = stepReplayMenu(w, false, 0, true, false);
        check(closed && w.exitReason == 1 && !w.active,
              "confirm closes the picker (exit reason 1)");
        int s = -1, e = -1;
        commitReplayRange(w, s, e);
        check(s == w.startSta && e == w.endSta, "committed range = handles");
        ReplayMenuState c2;
        entryReplayMenu(c2, 3, 6);
        stepReplayMenu(c2, false, 0, false, true);
        check(c2.exitReason == 2, "cancel records exit reason 2");
    }

    // ── 5. Lecture flow: entry + ProcLecture + EndRunLecture chain ──
    {
        GameState gs;
        GameLoop loop(gs);
        gs.gameMode = GameMode::Lecture;
        gs.train.speed = 5.0f;
        // EntryRunStartLect: fires once at speed>0, freezes PAUSE.
        entryRunStartLect(gs.lecture, gs, gs.gameMode, gs.train.speed);
        check(gs.lecture.mode == LectureMode::Displaying &&
              gs.lecture.lectureId == 0x15,
              "lecture 0x15 fires on run start (speed > 0)");
        check((gs.gameConditionBk & GameCond::PAUSE) != 0,
              "modal lecture freezes gameplay (PAUSE bit)");
        entryRunStartLect(gs.lecture, gs, gs.gameMode, gs.train.speed);
        check(gs.lecture.dispCount == 0, "entryRunStartLect only fires once");
        // procLecture: Displaying → WaitingPcm → Closing (pcmDone) → Inactive.
        // The display phase holds up to dispMaxCount (the PCM timeout —
        // pagination is input-driven in the real game), then advances.
        for (int f = 0; f < kLecturePcmTimeoutFrames; ++f)
            procLecture(gs.lecture, gs, false, false);
        check(gs.lecture.mode == LectureMode::WaitingPcm,
              "display timer advances to WaitingPcm");
        procLecture(gs.lecture, gs, true, false);
        check(gs.lecture.mode == LectureMode::Closing,
              "PCM done closes the lecture");
        procLecture(gs.lecture, gs, true, true);
        check(gs.lecture.mode == LectureMode::Inactive &&
              (gs.gameConditionBk & GameCond::PAUSE) == 0,
              "word-menu close ends the lecture and unfreezes");
        // EndRunLecture chain: StopCtl → RunEnd → WaitEnter → EndLect2 → FadeOut.
        gs.lecture.stoplectType = 2;
        entryEndRunLecture(gs.endRunLect);
        check(gs.endRunLect.step == EndRunLectStep::StopCtl,
              "end-of-run chain starts at StopCtl");
        stepEndRunLecture(gs.endRunLect, gs.lecture, gs, gs.lecture.stoplectType, false);
        check(gs.endRunLect.step == EndRunLectStep::RunEnd,
              "StopCtl advances to the run-end lecture");
        stepEndRunLecture(gs.endRunLect, gs.lecture, gs, gs.lecture.stoplectType, false);
        check(gs.endRunLect.step == EndRunLectStep::WaitEnter,
              "RunEnd advances to the Enter wait");
        check(gs.endRunLect.frame == 0, "Enter-wait starts at frame 0");
        stepEndRunLecture(gs.endRunLect, gs.lecture, gs, gs.lecture.stoplectType, false);
        check(gs.endRunLect.frame == 1, "Enter-wait frame counter runs");
        stepEndRunLecture(gs.endRunLect, gs.lecture, gs, gs.lecture.stoplectType, true);
        check(gs.endRunLect.step == EndRunLectStep::EndLect2,
              "Enter key advances past the wait");
        stepEndRunLecture(gs.endRunLect, gs.lecture, gs, gs.lecture.stoplectType, false);
        check(gs.endRunLect.step == EndRunLectStep::FadeOut,
              "end-run lecture 2 leads to FadeOut");
        const bool chainAlive = stepEndRunLecture(
            gs.endRunLect, gs.lecture, gs, gs.lecture.stoplectType, false);
        check(!chainAlive && gs.endRunLect.step == EndRunLectStep::Inactive &&
              (gs.gameConditionBk & GameCond::PAUSE) == 0,
              "chain completes: fade-out clears PAUSE, chain inactive");
        // Timeout path: the Enter wait also advances after 60 frames.
        entryEndRunLecture(gs.endRunLect);
        stepEndRunLecture(gs.endRunLect, gs.lecture, gs, 1, false);
        stepEndRunLecture(gs.endRunLect, gs.lecture, gs, 1, false);
        bool advanced = false;
        for (int f = 0; f < 70 && gs.endRunLect.step == EndRunLectStep::WaitEnter; ++f)
            advanced = stepEndRunLecture(gs.endRunLect, gs.lecture, gs, 1, false);
        check(gs.endRunLect.step != EndRunLectStep::WaitEnter || !advanced,
              "Enter wait times out after 60 frames");
    }

    std::printf("menu flows: %d checks passed\n", g_checks);
    return 0;
}
