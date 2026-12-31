// station_result_test.cpp — per-station result walk + the 600-slot
// instant-replay ring (shortReplayMapFunc 0x1e9520 / procSReplay):
// ring wrap semantics, playback order + fast-forward, ghost speed
// derivative, catch-up stop; the srFlow grade→replay→key/timeout walk;
// and the arrival seam (Driver intermediate stop → ShortReplay → Start;
// final stop → ShortReplay parks at Done for the route-complete watcher).
#include <cstdio>
#include "gamelogic/game_loop.h"
#include "gamelogic/station_result.h"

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

static void walkOne(StationResultState& f, StationReplayClip& clip,
                    bool skipPressed = false, bool skipHeld = false) {
    int gr = -1; float gd = 0.0f, gk = 0.0f;
    int gn = 0, gb = 0;
    (void)stepStationResult(f, clip, skipPressed, skipHeld,
                            gr, gd, gk, gn, gb);
}

int main() {
    // ── Ring recording + wrap ──
    {
        StationReplayClip c;
        for (int i = 1; i <= StationReplayClip::kSlots; ++i) c.record(3, i * 4.0f);
        CHECK(c.size() == StationReplayClip::kSlots - 1,
              "ring holds 599 valid slots of its 600 cells (procSReplay drops the next write cell: replayStartNo = replayEndNo + 1)");
        c.record(3, 9999.0f);  // wraps: drops the oldest
        CHECK(c.size() == StationReplayClip::kSlots - 1, "wrapped ring still 599 valid slots");
        CHECK(c.dist[(c.head - 1 + StationReplayClip::kSlots) %
                     StationReplayClip::kSlots] == 9999.0f,
              "newest slot lives where the wrap wrote it");
        CHECK(c.record(-1, 0.0f) == 0, "unbound route (-1) rejected as a hazard");
        CHECK(c.size() == StationReplayClip::kSlots - 1, "rejected write leaves the ring intact");
    }

    // ── Playback order + ghost speed + fast-forward + catch-up ──
    {
        StationReplayClip c;
        // 5 m per frame → 5 * 60 * 3.6 = 1080 km/h (unrealistic but exact).
        for (int i = 1; i <= 10; ++i) c.record(7, i * 5.0f);
        c.beginPlayback();
        CHECK(c.playing, "beginPlayback activates playback");
        int route = -1; float gd = 0.0f, gk = 0.0f;
        int gn = 0, gb = 0; uint16_t gk2 = 0, gkj = 0;
        CHECK(c.stepPlayback(route, gd, gk, gn, gb, gk2, gkj, false), "first playback step");
        CHECK(route == 7 && gd == 5.0f, "playback starts at the oldest slot");
        CHECK(gk > 1079.9f && gk < 1080.1f, "ghost speed = forward-distance derivative");
        float d0 = 0.0f;
        for (int s = 0; s < 3; ++s) {
            if (!c.stepPlayback(route, gd, gk, gn, gb, gk2, gkj, true)) break;
            d0 = gd;
        }
        // From slot 2, three fast-forward reads hit slots 2,5,8 (rule: the
        // FIRST read n + 3*n), stopping at the head after the third.
        CHECK(d0 == 5.0f * 8, "fast-forward reads slots 2,5,8 (3 slots/frame)");
        CHECK(gd == 40.0f && !c.playing &&
              c.stepPlayback(route, gd, gk, gn, gb, gk2, gkj, false) == false,
              "playback stops (replayPlayFlg=0) once the cursor catches up");
        CHECK(c.stepPlayback(route, gd, gk, gn, gb, gk2, gkj, false) == false,
              "no reads past the recording head");
        c.record(7, 99.0f);  // new recording resumes
        CHECK(c.playing == false, "recording does not restart playback");
    }

    // ── A full ring (procSReplay, the original's timeline: replayStartNoWk 1 -> 598 over ev 291..888, replayPlayFlg at 889) ──
    {
        StationReplayClip c;
        for (int i = 1; i <= 700; ++i) c.record(5, i * 0.5f);   // wraps: the window holds the records 102..700 (599 valid slots)
        CHECK(c.size() == StationReplayClip::kSlots - 1, "the wrapped ring holds 599 valid slots");
        c.beginPlayback();
        int route = -1; float gd = 0.0f, gk = 0.0f;
        int gn = 0, gb = 0; uint16_t gk2 = 0, gkj = 0;
        int frames = 0; float first = 0.0f, last = 0.0f;
        while (c.playing && frames < 1000) {
            c.stepPlayback(route, gd, gk, gn, gb, gk2, gkj, false);
            if (frames == 0) first = gd;
            last = gd;
            ++frames;
        }
        CHECK(frames == 0x256 + 1, "a full ring plays 599 frames (replayStartNoWk 0 .. 0x256), not 0 and not 600");
        CHECK(first == 102 * 0.5f && last == 700 * 0.5f, "from the oldest valid slot (record 102) to the newest (record 700): the clip ends on the last Run frame's slot (swf_y01_s1: the original's replay ends on the judged position)");
        StationReplayClip d;
        for (int i = 1; i <= 700; ++i) d.record(5, i * 0.5f);
        d.beginPlayback();
        frames = 0;
        while (d.playing && frames < 1000) {
            d.stepPlayback(route, gd, gk, gn, gb, gk2, gkj, true);
            last = gd;
            ++frames;
        }
        CHECK(frames == 200 && last == 699 * 0.5f, "key held: 3 slots a frame (0, 3 .. 597), the next target 600 is past 0x256");
    }

    // ── D1: slot-recorded speed wins; derivative is the fallback ──
    {
        StationReplayClip c;
        for (int i = 1; i <= 10; ++i) c.record(9, i * 5.0f, 12.0f + i);
        c.beginPlayback();
        int route = -1; float gd = 0.0f, gk = 0.0f;
        int gn = 0, gb = 0; uint16_t gk2 = 0, gkj = 0;
        CHECK(c.stepPlayback(route, gd, gk, gn, gb, gk2, gkj, false), "recorded-speed playback step");
        CHECK(gk == 13.0f, "playback publishes the slot-recorded speed");
        for (int s = 0; s < 9; ++s) {
            if (!c.stepPlayback(route, gd, gk, gn, gb, gk2, gkj, false)) break;
        }
        CHECK(gk == 22.0f && !c.playing,
              "recorded speeds survive to the end of the clip");
        CHECK(c.speedKmh[(c.head - 1 + StationReplayClip::kSlots) %
                         StationReplayClip::kSlots] == 22.0f,
              "the newest slot carries its recorded speed");
    }

    // ── D6: per-slot play-key capture (notch/brake) round-trips ──
    {
        StationReplayClip c;
        for (int i = 1; i <= 10; ++i) c.record(5, i * 2.0f,
                                               /*kmh=*/50.0f,
                                               /*notch=*/i % 3,
                                               /*brake=*/(i % 4) * 2);
        c.beginPlayback();
        int route = -1; float gd = 0.0f, gk = 0.0f;
        int gn = -99, gb = -99; uint16_t gk2 = 0, gkj = 0;
        CHECK(c.stepPlayback(route, gd, gk, gn, gb, gk2, gkj, false),
              "play-key playback step");
        CHECK(gn == 1 % 3 && gb == (1 % 4) * 2 && gk2 == 0,
              "playback publishes the recorded notch/brake + zero key bits");
        for (int s = 0; s < 9; ++s) {
            if (!c.stepPlayback(route, gd, gk, gn, gb, gk2, gkj, false)) break;
        }
        CHECK(gn == 10 % 3 && gb == (10 % 4) * 2 && !c.playing,
              "last slot's notch/brake publish at clip end");
        CHECK(c.notch[(c.head - 1 + StationReplayClip::kSlots) %
                      StationReplayClip::kSlots] == 10 % 3,
              "newest slot carries its notch capture");
    }
    // Legacy slots (default record path) publish neutral controls.
    {
        StationReplayClip c;
        for (int i = 1; i <= 4; ++i) c.record(1, i * 1.0f);
        c.beginPlayback();
        int route = -1; float gd = 0.0f, gk = 0.0f;
        int gn = 7, gb = 7; uint16_t gk2 = 0, gkj = 0;
        CHECK(c.stepPlayback(route, gd, gk, gn, gb, gk2, gkj, false),
              "legacy slot playback step");
        CHECK(gn == 0 && gb == 0, "unrecorded controls publish neutral zeros");
    }

    // ── D6: the packed play-key bits round-trip (binary layout) ──
    // replayRecProc 0x1eb90c: held = getPlayKey() & 0x123, just =
    // getPlayKey_just() & 0x123 — identity bits {0,1,5,8} → positions
    // {0x01,0x02,0x20,0x100} (horn = bit 5, ATS-ack = bit 8, per
    // controlHorn 0x1bb80d's lsls #0x1a → on_seHorn test).
    {
        StationReplayClip c;
        for (int i = 1; i <= 4; ++i)
            c.record(6, i * 1.0f, 30.0f, 1, 3,
                     (uint16_t)(0x20 | ((i == 2) ? 0x100 : 0)),
                     (uint16_t)(0x20 | ((i == 3) ? 0x100 : 0)));
        c.beginPlayback();
        int route = -1; float gd = 0.0f, gk = 0.0f;
        int gn = 0, gb = 0; uint16_t gk2 = 0, gkj = 0;
        CHECK(c.stepPlayback(route, gd, gk, gn, gb, gk2, gkj, false) &&
              gk2 == 0x20,
              "slot 1 publishes the held-horn play-key bit (0x20)");
        CHECK(gkj == 0x20, "slot 1 just-word carries the horn edge (0x20)");
        CHECK(c.stepPlayback(route, gd, gk, gn, gb, gk2, gkj, false) &&
              gk2 == (0x20 | 0x100),
              "slot 2 held adds the ATS-ack bit (0x100)");
        CHECK(gkj == 0x20, "slot 2 just-word stays horn-edge");
        CHECK(c.stepPlayback(route, gd, gk, gn, gb, gk2, gkj, false) &&
              gkj == (0x20 | 0x100),
              "slot 3 just-word adds the ack edge (0x100)");
        CHECK(c.stepPlayback(route, gd, gk, gn, gb, gk2, gkj, false) &&
              gk2 == 0x20 && gkj == 0x20 && !c.playing,
              "slot 4 ends the clip with horn held, ack edges cleared");
    }

    // ── srFlow walk (shortReplayMapFunc + fadeOutMap_wait, the frame law) ──
    {
        StationReplayClip clip;
        for (int i = 1; i <= 60; ++i) clip.record(1, i * 1.0f);

        StationResultState f;
        f.reset(/*finalStop=*/false);
        CHECK(f.step == StationResultStep::FadeHold && f.fowFrame == 1 &&
              f.fowMode == 0,
              "reset lands on the fade-out standstill (fow mode 0, frame 1)");

        for (int k = 0; k < 178; ++k) walkOne(f, clip);
        CHECK(f.step == StationResultStep::FadeHold,
              "the standstill holds through 178 steps (0xb3 law)");
        walkOne(f, clip);                                // the 179th step
        CHECK(f.step == StationResultStep::HudOut && f.fowFrame == 0,
              "179 steps elapse into the HUD-out frame (fow mode 1)");

        walkOne(f, clip);                                // outGameSp
        CHECK(f.step == StationResultStep::FadeHold2,
              "the HUD-out frame enters the 60-step hold (fow mode 2)");
        for (int k = 0; k < 59; ++k) walkOne(f, clip);
        CHECK(f.step == StationResultStep::FadeHold2,
              "the hold keeps sub-60 frames");
        walkOne(f, clip);                                // the 60th step
        CHECK(f.step == StationResultStep::FadeToBlack && f.fowMode == 3,
              "60 steps elapse into the fade to black (fow mode 3)");

        walkOne(f, clip);   // null mapFade: the black frame (fow mode 4)
        CHECK(f.step == StationResultStep::FadeToBlack && f.fowMode == 4,
              "the fade-done frame parks in fow mode 4 (one-frame seam)");
        walkOne(f, clip);   // fow mode 4 returns 0: endMapStation
        CHECK(f.step == StationResultStep::ReplaySetup,
              "the black seam hands over to the replay setup (sr mode 3)");
        walkOne(f, clip);                                // the setup
        CHECK(f.step == StationResultStep::ReplayFadeIn && clip.playing,
              "the setup starts the clip and enters the fade-in (sr mode 4)");
        walkOne(f, clip);   // null mapFade: the fade-in done at once
        CHECK(f.step == StationResultStep::PanelAndClip,
              "the fade-in completes into the panel+clip phase (sr mode 5)");

        // The clip (60 slots recorded above; procSReplay plays the first
        // slot on the setup frame already, the second on the fade-in
        // frame) rolls to its NATURAL end — 58 panel steps; the null
        // gradeStay hook reports the panel finished.
        for (int k = 0; k < 57; ++k) {
            walkOne(f, clip);
            CHECK(f.step == StationResultStep::PanelAndClip,
                  "the clip keeps rolling to its natural end");
        }
        walkOne(f, clip);   // the last slot ends -> the clip is over
        CHECK(f.step == StationResultStep::KeyOr300,
              "clip exhaustion -> the key/300 wait (sr mode 6)");

        for (int k = 0; k < 299; ++k) walkOne(f, clip);
        CHECK(f.step == StationResultStep::KeyOr300 && f.frame == 299,
              "the key wait requires the full 300 steps without a key");
        walkOne(f, clip);                                // the 300th step
        CHECK(f.step == StationResultStep::ExecCheck,
              "the 300-step timeout exits into the exec check (sr mode 7)");
        walkOne(f, clip);   // null gradeExec + life alive -> the branch
        CHECK(f.step == StationResultStep::FadeOut,
              "the exec check routes an intermediate stop to the fade-out");
        walkOne(f, clip);   // null mapFade: done at once
        CHECK(f.step == StationResultStep::Done && !f.stepFinalized,
              "the fade-out completes into the cleanup (sr mode 10)");

        int gr = -1; float gd = 0.0f, gk = 0.0f;
        int gn = 0, gb = 0;
        // The cleanup frame (the original's ev 1390), then endMapFunc's 3 frames and the init's 1 (mmm 4, 4, 4, 0): the departure's init comes with
        // the 5th call.
        int calls = 0;
        bool released = false;
        bool activeAt[6] = {};   // GameTask's active frame (mainMap() != 0) per call, calls 1 .. 5 = the original's frames B .. F (see walkFrameIsActive)
        while (!released && calls < 10) {
            released = stepStationResult(f, clip, false, false, gr, gd, gk, gn, gb) == StationResultAdvance::Release;
            ++calls;
            if (calls <= 5) activeAt[calls] = walkFrameIsActive(f, released);
            if (calls == 1) CHECK(f.stepFinalized && !released, "the mode-10 cleanup frame itself does not release");
        }
        CHECK(released && calls == 5,
              "the cleanup releases the intermediate stop 4 frames later (mmm 4 x3 + mmm 0, the original's timeline)");
        // The original's _addviewcant draws (rand.log of the holds y01_s1 / swf_y02_s1) fall on B, E and F only: endMapFunc's two waiting frames (C, D) are no active frame.
        CHECK(activeAt[1] && !activeAt[2] && !activeAt[3] && activeAt[4] && activeAt[5],
              "the hand-over frames: B active, C and D (endMapFunc waiting) no active frame, E and F (mmm 0 / mmm 1) active");

        // ── The final-stop path: the exec check routes to the BGM wait ──
        StationResultState ff;
        ff.reset(/*finalStop=*/true);
        ff.step = StationResultStep::ExecCheck;   // jump to the branch
        CHECK(walkFrameIsActive(ff, false), "a final stop's frames stay active (its hand-over is the run-end phases)");
        walkOne(ff, clip);
        CHECK(ff.step == StationResultStep::FinalBgm,
              "the final stop routes into the BGM wait (sr mode 8)");
        // The 0x2a8 cap: 0x2a8 steps of the BGM wait then the fade-out.
        int bgmSteps = 0;
        while (ff.step == StationResultStep::FinalBgm && bgmSteps < 0x2aa) {
            walkOne(ff, clip);
            ++bgmSteps;
        }
        CHECK(ff.step == StationResultStep::FadeOut && bgmSteps == 0x2a9,
              "the BGM wait exits on its 0x2a9th step (the frame < 0x2a9 law)");
        // The key exit after frame 0x3d hurries the same handover.
        StationResultState fk;
        fk.reset(true);
        fk.step = StationResultStep::FinalBgm;
        fk.frame = 0x3d;                       // past the unskippable window
        walkOne(fk, clip, /*skipPressed=*/true);
        CHECK(fk.step == StationResultStep::FadeOut,
              "an acknowledge key after frame 0x3d ends the BGM wait");

        // ── The life < 1 branch parks at Done (the game-over handoff) ──
        auto& hk = srHooks();
        hk.lifeLeft = [] { return 0; };
        bool gameOverFired = false;
        hk.gameOver = [&gameOverFired] { gameOverFired = true; };
        StationResultState fl;
        fl.reset(false);
        fl.step = StationResultStep::ExecCheck;
        walkOne(fl, clip);
        CHECK(gameOverFired && fl.step == StationResultStep::Done &&
              fl.finalStop,
              "life < 1 at the exec check fires the game-over hook and parks");
        hk.lifeLeft = nullptr;
        hk.gameOver = nullptr;

        // ── The grade panel timing: initGradeStg fires at frame 0x14 ──
        int gradeInits = 0;
        hk.gradeInit = [&gradeInits] { ++gradeInits; };
        // A fade-in that holds for 30 steps then completes.
        int fadeHold = 0;
        hk.mapFade = [&fadeHold](int mode) -> int {
            if (mode == 0) {
                if (fadeHold > 0) { --fadeHold; return 1; }
                return 0;
            }
            return (mode == -1) ? 1 : 0;
        };
        fadeHold = 30;
        StationResultState fg;
        fg.reset(false);
        fg.step = StationResultStep::ReplayFadeIn;
        clip.beginPlayback();
        int fadeInSteps = 0;
        while (fg.step == StationResultStep::ReplayFadeIn && fadeInSteps < 99) {
            walkOne(fg, clip);
            ++fadeInSteps;
        }
        CHECK(fadeInSteps == 31 && gradeInits == 1,
              "initGradeStg fires exactly once, at the frame-0x14 boundary "
              "of the fade-in (sr mode 4)");
        CHECK(fg.step == StationResultStep::PanelAndClip,
              "the fade-in completes into the panel phase after the hold");
        hk.gradeInit = nullptr;
        hk.mapFade = nullptr;
    }

    // ── The deadline-event path (sr modes 0-1) keeps its own constants ──
    {
        StationReplayClip clip;
        for (int i = 1; i <= 8; ++i) clip.record(1, i * 1.0f);
        StationResultState f;
        f.reset(/*finalStop=*/false, /*deadlineEvent=*/true);
        CHECK(f.step == StationResultStep::DeadlineHide,
              "the deadline event enters the hidden wait (sr mode 0)");
        for (int k = 0; k < 209; ++k) walkOne(f, clip);
        CHECK(f.step == StationResultStep::DeadlineHide && f.frame == 209,
              "the hidden wait holds sub-210 steps (0xd1 law)");
        walkOne(f, clip);                                // the 210th step
        CHECK(f.step == StationResultStep::DeadlineHold && f.frame == 0,
              "210 steps elapse into the 60-step hold (sr mode 1)");
        for (int k = 0; k < 59; ++k) walkOne(f, clip);
        walkOne(f, clip);                                // the 60th step
        CHECK(f.step == StationResultStep::ReplaySetup,
              "the deadline hold goes straight to the replay setup (sr 3)");
        walkOne(f, clip);                                // the setup runs
        CHECK(f.step == StationResultStep::ReplayFadeIn && clip.playing,
              "the deadline path's setup starts the clip (sr mode 4 next)");
    }

    // ── Ghost publication during the replay ──
    {
        StationReplayClip clip;
        for (int i = 1; i <= 30; ++i) clip.record(2, i * 3.0f);
        StationResultState f;
        f.reset(false);
        f.step = StationResultStep::PanelAndClip;   // jump straight to the clip
        clip.beginPlayback();
        int gr = -1; float gd = 0.0f, gk = 0.0f;
        int gn = 0, gb = 0;
        (void)stepStationResult(f, clip, false, false, gr, gd, gk, gn, gb);
        CHECK(gr == 2 && gd == 3.0f && gk > 647.9f && gk < 648.1f,
              "ghost route/dist/kmh published for the render pass");
    }
    // ── Arrival seam: Driver intermediate stop routes through ShortReplay ──
    {
        GameState s;
        s.gameMode = GameMode::Driver;
        s.mainMapMode = MainMapMode::Run;
        s.route.position.routeId = 1;
        s.route.position.dist = 500.0f;
        s.runStopDist.push_back(400.0f);         // one stop; intermediate leg
        GameLoop loop(s);
        // Register the run layer's ShortReplay step (the walk lives in
        // station_result.h so tests exercise the exact same code path).
        loop.setModeEntry(MainMapMode::ShortReplay, {
            [](GameState&) {},   // entry: state was reset at the arrival seam
            [&loop](GameState& st) -> int {
                int gr = -1; float gd = 0.0f, gk = 0.0f;
                int gn = 0, gb = 0;
                if (stepStationResult(st.srFlow, st.srClip,
                                      st.resultSkipPressed, st.resultSkipHeld,
                                      gr, gd, gk, gn, gb) ==
                    StationResultAdvance::Release) {
                    loop.setMainMapMode(static_cast<int>(MainMapMode::Start));
                }
                st.srGhostRoute = gr;
                st.srGhostDist = gd;
                st.srGhostKmh = gk;
                return 0;   // yields: the result screen renders this frame
            },
            "shortReplayMapFunc"
        });
        s.gameConditionBk = GameCond::RUNNING;
        for (int i = 0; i < 40; ++i) {
            s.route.position.dist += 1.0f;
            loop.frame();
        }
        CHECK(s.srClip.size() > 0, "Run frames feed the instant-replay ring");
        CHECK(s.mainMapMode == MainMapMode::Run,
              "running frames stay in Run mode");

        s.gameConditionBk = 0;   // train stops: arrival seam fires
        s.route.position.dist += 1.0f;
        loop.frame();
        CHECK(s.mainMapMode == MainMapMode::ShortReplay &&
              s.srFlow.step == StationResultStep::FadeHold,
              "arrival enters the station-result walk (fade-out standstill)");
        CHECK(s.srFlow.finalStop == false, "itinerary not exhausted: intermediate");

        // Step the full walk; a key at the key wait hurries the release.
        int guard = 0;
        while (s.mainMapMode == MainMapMode::ShortReplay && guard++ < 400) {
            s.resultSkipPressed = (s.srFlow.step == StationResultStep::KeyOr300);
            loop.frame();
            s.resultSkipPressed = false;
        }
        CHECK(guard < 400 && s.mainMapMode == MainMapMode::Start,
              "result walk releases the intermediate stop to the departure");
    }

    // ── G7: two-train join walk (joinMapFunc) ──
    {
        // Judgment alone: 4 km/h approach + 3.0 m stop → both bonuses.
        ScoreStatus sc{};
        judgeCoupling(4.0f, 3.0f, sc);
        CHECK(sc.bonusAccum[39] > 0 && sc.bonusAccum[41] > 0,
              "coupling + stop-accuracy bonuses both award");
        ScoreStatus sc2{};
        judgeCoupling(9.0f, 1.0f, sc2);  // too fast, overshot
        CHECK(sc2.bonusAccum[39] == 0 && sc2.bonusAccum[41] == 0 &&
              sc2.life < 100, "bad join penalizes life, awards nothing");
    }
    {
        // Final-stop arrival on a join diagram routes into JoinMap; the
        // step machine runs 60-frame cue → judgment → 30-frame fuse →
        // endmode 6 completion.
        GameState s;
        s.runStopDist = {0.0f, 500.0f};
        s.itineraryIndex = 1;
        s.stationIndex = 1;
        s.runProgress = 497.1f;   // 2.9 m short of the final stop
        s.train.speed = 0.0f;
        s.joinOnNextStop = true;
        s.join.arrivalSpeed = 4.0f;
        s.mainMapMode = MainMapMode::Run;
        GameLoop loop(s);
        loop.setModeEntry(MainMapMode::JoinMap, {
            [](GameState& st) {
                st.join.active = true;
                st.join.step = 0;
                st.join.frame = 0;
            },
            [](GameState& st) -> int {
                if (!st.join.active) { st.endmode = 6; return 1; }
                switch (st.join.step) {
                    case 0:
                        if (++st.join.frame >= 60) {
                            st.join.step = 1;
                            st.join.frame = 0;
                            judgeCoupling(st.join.arrivalSpeed,
                                          st.train.distStop, st.score);
                        }
                        return 0;
                    case 1:
                        if (++st.join.frame >= 30) {
                            st.join.step = 2;
                            st.endmode = 6;
                            st.menuFlow.saveWritten = true;
                        }
                        return 0;
                    default:
                        return 0;
                }
            },
            "joinMapFunc"
        });
        loop.setModeEntry(MainMapMode::Run, {
            [](GameState&) {},            // entry: no-op for this walk
            [](GameState&) -> int { return 1; },   // active: yield frame
            "runMapFunc"
        });
        s.gameConditionBk = GameCond::RUNNING;   // departure sets RUNNING
        loop.frame();                            // arrival seam: final stop
        CHECK(s.itineraryIndex == 2 && s.menuFlow.saveWritten,
              "arrival seam advances past the last stop and persists");
        s.gameConditionBk = 0;   // train stops: block-6 transition fires
        s.route.position.dist += 1.0f;
        loop.frame();
        CHECK(s.mainMapMode == MainMapMode::JoinMap &&
              s.join.step == 0 && s.join.frame == 1,
              "join diagram enters JoinMap; the cue holds (1/60)");
        for (int k = 0; k < 58; ++k) loop.frame();
        CHECK(s.join.step == 0 && s.join.frame == 59,
              "approach cue holds 60 frames before judgment");
        loop.frame();                                        // judgment frame
        CHECK(s.join.step == 1 && s.score.bonusAccum[39] > 0 &&
              s.score.bonusAccum[41] > 0, "judgment awards both bonuses");
        for (int k = 0; k < 30; ++k) loop.frame();
        CHECK(s.join.step == 2 && s.endmode == 6 && s.menuFlow.saveWritten,
              "fuse hold completes the route (endmode 6)");
    }

    std::printf("\nRESULT: %s\n", g_failures == 0 ? "ALL PASS" : "FAILURES");
    return g_failures == 0 ? 0 : 1;
}
