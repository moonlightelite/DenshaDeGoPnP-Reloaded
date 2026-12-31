// conductor_test.cpp — Conductor / Conductor2 judge-mode contracts.
// Covers the ConductDoorFunc station window (BLOCK_F_SCORE.md): door-side
// judging (CheckConductorRunDoor, Cat 0xE + bonus 0x22), the 300-frame
// timeout, the station-name quiz (MakeAnnouceQuestion, Cat 0xD + the
// CorrectGrade 0x1F/0x1E/0x1D bonus ladder) and the run judges' conductor
// bypasses (BLOCK_H H3: judgeStopLine mode 2 returns/does nothing;
// BLOCK_I §5.3: judgeLateTime skipped for modes 2/3).
#include <cmath>
#include <cstdio>
#include <memory>
#include "gamelogic/conductor.h"
#include "gamelogic/scoring.h"
#include "gamelogic/game_loop.h"
#include "gamelogic/departure.h"
#include "graphics/entry_word_menu.h"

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

static ScoreStatus makeScore() { return ScoreStatus{}; }

static void testConductorLoop();
static void testDepartureKanko();
static void testStationStartKanko();
static void testDepartureLecture();
static void testDepartureCabViewType();
int main() {
    testDepartureLecture();
    testDepartureCabViewType();
    // ── Door judging: correct side ──
    {
        ConductorStationState st;
        ScoreStatus score = makeScore();
        const int life0 = score.life;
        beginConductorStation(st, 1);           // doors required this stop
        conductDoorPress(st, score, 2, 0, true, false);  // left (platform side)
        CHECK(st.doorChk == 2, "correct door switch → DoorChk 2");
        CHECK(st.doorClosed, "correct door closes the window");
        CHECK(score.life == life0, "correct door: no life penalty");
        CHECK(score.totalBonus > 0, "correct door: bonus 0x22 awarded");
        // A later press is inert once the window is closed.
        conductDoorPress(st, score, 2, 0, false, true);
        CHECK(st.doorChk == 2 && score.life == life0, "post-close press ignored");
    }
    // ── Door judging: wrong side ──
    {
        ConductorStationState st;
        ScoreStatus score = makeScore();
        const int life0 = score.life;
        beginConductorStation(st, 1);
        conductDoorPress(st, score, 2, 0, false, true);  // wrong (right) switch
        CHECK(st.doorChk == 1, "wrong door switch → DoorChk 1");
        CHECK(st.doorClosed, "wrong door closes the window (CheckDoorClose mode 1)");
        CHECK(score.life < life0, "wrong door: life penalty (Cat 0xE)");
        // A later press is inert once the window is closed — the ORIG has no
        // correction path (LAB_001e6292 moves to mode 1 on any press).
        const int life1 = score.life;
        const int bonus1 = score.totalBonus;
        conductDoorPress(st, score, 2, 0, true, false);
        CHECK(st.doorChk == 1 && score.life == life1 && score.totalBonus == bonus1,
              "post-close press ignored (no correction bonus)");
    }
    // ── Door judging: 300-frame timeout ──
    {
        ConductorStationState st;
        ScoreStatus score = makeScore();
        const int life0 = score.life;
        beginConductorStation(st, 1);
        bool done = false;
        for (int f = 0; f < 299; ++f) done = tickConductorStation(st, score, 2, 0);
        CHECK(!done, "window still open at frame 299");
        CHECK(st.doorFrameCnt == 299, "frame counter tracks the window");
        done = tickConductorStation(st, score, 2, 0);
        CHECK(done, "window closes at frame 300");
        CHECK(st.doorChk == 0, "timeout → DoorChk 0");
        CHECK(score.life < life0, "timeout: life penalty (Cat 0xE)");
    }
    // ── No-door stops skip the window entirely ──
    {
        ConductorStationState st;
        ScoreStatus score = makeScore();
        const int life0 = score.life;
        beginConductorStation(st, 0);           // pass-through stop
        CHECK(st.doorClosed, "no door flag → window skipped");
        CHECK(tickConductorStation(st, score, 2, 0), "skipped window ticks closed");
        CHECK(score.life == life0, "no-door stop: no timeout penalty");
    }
    // ── Station quiz: CorrectGrade ladder (0x1F 10, 0x1E 25, 0x1D 25) ──
    {
        // First-attempt correct → 0x1F (10 pts).
        ConductorStationState st;
        ScoreStatus score = makeScore();
        const int bonus0 = score.totalBonus;
        beginConductorStation(st, 1);
        CHECK(answerConductorQuiz(st, score, 2, 0, true),
              "correct answer settles the quiz");
        CHECK(score.totalBonus >= bonus0 + 10, "first attempt correct → 10 pts");
    }
    {
        // Second-attempt correct → 0x1E (25 pts, after one wrong).
        ConductorStationState st;
        ScoreStatus score = makeScore();
        beginConductorStation(st, 1);
        CHECK(!answerConductorQuiz(st, score, 2, 0, false),
              "wrong answer keeps the quiz open");
        CHECK(st.quizAttempts == 1, "wrong answer advances the attempt counter");
        answerConductorQuiz(st, score, 2, 0, true);
        CHECK(score.totalBonus >= 25, "second attempt correct → 25 pts");
    }
    {
        // Third-attempt correct → 0x1D (25 pts).
        ConductorStationState st;
        ScoreStatus score = makeScore();
        beginConductorStation(st, 1);
        answerConductorQuiz(st, score, 2, 0, false);
        answerConductorQuiz(st, score, 2, 0, false);
        answerConductorQuiz(st, score, 2, 0, true);
        CHECK(score.totalBonus >= 25, "third attempt correct → 25 pts");
    }
    // ── Station quiz: the window expiry fires Cat 0xD once ──
    {
        ConductorStationState st;
        ScoreStatus score = makeScore();
        const int life0 = score.life;
        beginConductorStation(st, 1);
        for (int f = 0; f < 300; ++f) tickConductorStation(st, score, 2, 0);
        CHECK(st.quizDone, "timeout settles an unanswered quiz");
        CHECK(score.life < life0, "timeout: quiz failure penalty (Cat 0xD)");
        // Wrong answers themselves NEVER penalize (MakeAnnouceQuestion only
        // deducts on CondDist < 0); they just re-display the question.
        const int life1 = score.life;
        answerConductorQuiz(st, score, 2, 0, false);
        answerConductorQuiz(st, score, 2, 0, false);
        answerConductorQuiz(st, score, 2, 0, false);
        CHECK(score.life == life1, "wrong answers: no penalty (the ORIG re-displays)");
        CHECK(score.totalBonus == 0, "failed quiz: no bonus");
    }
    // ── Station quiz: window timeout fails an unanswered quiz ──
    {
        ConductorStationState st;
        ScoreStatus score = makeScore();
        const int life0 = score.life;
        beginConductorStation(st, 1);
        for (int f = 0; f < 300; ++f) tickConductorStation(st, score, 2, 0);
        CHECK(st.quizDone, "timeout settles an unanswered quiz");
        CHECK(score.life < life0, "timeout: quiz failure penalty (Cat 0xD)");
    }
    // ── Conductor2 judges identically ──
    {
        ConductorStationState st;
        ScoreStatus score = makeScore();
        beginConductorStation(st, 1);
        conductDoorPress(st, score, 3, 0, true, false);
        CHECK(st.doorChk == 2, "Conductor2 (mode 3): door judging identical");
    }
    // ── Run judges bypass conductor modes ──
    {
        ScoreStatus score = makeScore();
        const int life0 = score.life;
        judgeStopLine(score, -25.0f, 2, 0, 0, 0);     // mode 2: bypass
        CHECK(score.life == life0, "judgeStopLine bypasses conductor mode (2)");
        CHECK(score.stopGrade == 0, "no stop grade in conductor bypass");
        judgeLateTime(score, 15, 2, 0);                // mode 2: skipped (the only gate of judgeLateTime 0x1c6498: getGameMode() != 2)
        CHECK(score.life == life0, "judgeLateTime skips conductor mode (2)");
        judgeLateTime(score, 15, 3, 0);                // Conductor2 (3): NOT skipped - Ghidra and Binary Ninja 0x1c6498 have no mode-3 gate
        CHECK(score.life < life0, "judgeLateTime does not skip Conductor2 (3): the 15 s onset is charged");
    }
    // ── judgeStopLine severe override (GameCondition bit 18) ──
    {
        ScoreStatus score = makeScore();
        const int life0 = score.life;
        judgeStopLine(score, -1.0f, 0, 0, 0, 0x40000);
        CHECK(score.life < life0, "severe override: immediate stop penalty");
        CHECK(score.stopGrade == 2, "severe override grades the stop 2");
    }
    // ── stageInfoResult-lite bookkeeping ──
    {
        ConductorStationState st;
        beginConductorStation(st, 1);
        st.bonusSubtotal = 300;
        recordConductorStationResult(st, 3);
        CHECK(st.chainTotal == 300 && st.bonusRaw == 300,
              "station result accrues the bonus subtotal");
        CHECK(st.bonusSubtotal == 0, "station result consumes the slot");
    }


    // ── Loop-level smoke (real mode wiring) ──

    testConductorLoop();
    testDepartureKanko();
    testStationStartKanko();

    if (g_failures == 0) {
        std::printf("\nALL PASS (%d checks)\n", 80);
        return 0;
    }
    std::printf("\n%d FAILURES\n", g_failures);
    return 1;
}

// ── Loop-level smoke: a full conductor station cycle through the real
// mode wiring (Start departure 8→9 → ConductDoor window → Run), mirroring
// main.cpp's setModeEntry calls. ──

namespace {

struct ConductorRig {
    GameState st;
    DepartureState dep;
    std::unique_ptr<GameLoop> loop;

    ConductorRig(GameMode mode, int doorSide) {
        st.gameMode = mode;
        st.runDoorSides = {doorSide};   // one stop, doors per the schedule
        st.stationIndex = 0;
        // The door-window loop tests model the REPEAT departure (the ORIG's
        // CondLectureFlg already set: startMapFunc case 0's else branch); the
        // first-departure lecture chain itself is testDepartureLecture below.
        dep.condLectureFlg = true;
        loop = std::make_unique<GameLoop>(st);
        loop->setModeEntry(MainMapMode::Run,
                           {nullptr, [](GameState&) { return 1; }, "run"});
        loop->setModeEntry(MainMapMode::Start, {
            [this](GameState& s) {
                initStartMap(dep, s.gameMode);
                s.staStart = static_cast<int>(dep.staStart);
            },
            [this](GameState& s) -> int {
                const StationStartMode before = dep.staStart;
                const int result = stepDeparture(dep, s, s.gameMode);
                if (result < 0) {
                    s.staStart = static_cast<int>(dep.staStart);
                    return 1;
                }
                // (The ORIG's mode 9 completes into StationStart 4; the NEXT
                // frame's Depart branch leaves Start — no ConductDoor detour
                // at the departure.)
                if (before == StationStartMode::Depart ||
                    before == StationStartMode::TutorialBrake) {
                    s.staStart = 4;  // running permission
                    s.departureDone = true;
                    loop->setMainMapMode(result);
                    return 0;
                }
                dep.staStart = static_cast<StationStartMode>(result);
                s.staStart = static_cast<int>(dep.staStart);
                return 1;
            },
            "start"
        });
        loop->setModeEntry(MainMapMode::ConductDoor, {
            [this](GameState& s) {
                dep.cnt = 0;
                dep.doorchan = 0;
                s.doorLeftPressed = false;
                s.doorRightPressed = false;
                s.quizAnswer = -1;
                s.conductorSequenceDone = false;
                if (s.gameMode == GameMode::Conductor ||
                    s.gameMode == GameMode::Conductor2) {
                    int side = 1;
                    if (s.stationIndex >= 0 &&
                        s.stationIndex < static_cast<int>(s.runDoorSides.size())) {
                        side = s.runDoorSides[s.stationIndex];
                    }
                    beginConductorStation(s.conductor, side);
                }
            },
            [this](GameState& s) -> int {
                if (s.gameMode == GameMode::Conductor ||
                    s.gameMode == GameMode::Conductor2) {
                    const int profile = 0;
                    conductDoorPress(s.conductor, s.score,
                                     static_cast<int>(s.gameMode), profile,
                                     s.doorLeftPressed, s.doorRightPressed);
                    if (s.quizAnswer >= 1 && s.quizAnswer <= 8) {
                        answerConductorQuiz(s.conductor, s.score,
                                            static_cast<int>(s.gameMode),
                                            profile, s.quizAnswer ==
                                                s.conductor.quizCorrectIndex);
                    }
                    s.doorLeftPressed = false;
                    s.doorRightPressed = false;
                    s.quizAnswer = -1;
                    if (!tickConductorStation(s.conductor, s.score,
                                              static_cast<int>(s.gameMode),
                                              profile)) {
                        return 1;
                    }
                    if (!s.conductorSequenceDone) {
                        s.conductorSequenceDone = true;
                        recordConductorStationResult(s.conductor, s.score.life);
                    }
                    s.gameConditionBk |= GameCond::RUNNING;
                    loop->setMainMapMode(static_cast<int>(MainMapMode::Run));
                    return 0;
                }
                const int result = checkDoorClose(dep, s.sysCount);
                if (result == 0) return 1;
                if (result < 0) {
                    subLifePoint(s.score, static_cast<int>(PenaltyCat::WrongDoorSide),
                                 0, static_cast<int>(s.gameMode), 0);
                }
                s.gameConditionBk |= GameCond::RUNNING;
                loop->setMainMapMode(static_cast<int>(MainMapMode::Run));
                return 0;
            },
            "conductDoor"
        });
        loop->setMainMapMode(static_cast<int>(MainMapMode::Start));
    }

    // Steps frames until the departure's mode-9 door window is open
    // (CheckDoorClose mode 0). Returns false if the departure sequence never
    // reached it (700-frame cap: the 60-frame hold + the fade + the announcement).
    bool reachDoorWindow(int maxFrames = 700) {
        for (int f = 0; f < maxFrames; ++f) {
            loop->frame();
            if (dep.staStart == StationStartMode::ConductorWait &&
                dep.condDoorWinMode == 0)
                return true;
        }
        return false;
    }
    // Steps the CheckDoorClose mode-1 close wait out (181 frames) and reports
    // whether the run went live.
    bool drainCloseWait(int maxFrames = 220) {
        for (int f = 0; f < maxFrames; ++f) {
            loop->frame();
            if (st.mainMapMode == MainMapMode::Run) return true;
        }
        return false;
    }
};

}  // namespace

// ── The first-departure door-close lecture (startMapFunc mode 8, 0x1e9c1c):
// entryLecture(0x70) arms record 0x70; the +0x48 chain 0x70..0x87 (18
// records, voices 0x835..0x84c — records 0x73/0x85 carry no voice) advances
// in the GameTask tail (nativeProcLecture); the departure exits on
// lectman == 0x87 && checkLecturePcmPlay into the door-close mode. ──
// The cab is native ViewType 0 (the original's probe: vt = 0 for the whole cab run; changeGameViewType stores its argument). The departure used
// to write the clean room's old cab-is-1 mapping at both of its ViewType sites, which silently switched the CANT02 roll rocking off
// (ENGINE_DIVERGENCE V32): (1) startMapFunc case 0's else branch tail (0x1e9a9e) sets ViewType = 0 and ends the demo's exterior view;
// (2) mode 9's exit (ConductorWait after the 181-frame close wait) restores ViewType = getUserGameViewType().
static void testDepartureCabViewType() {
    {   // (1) the repeat departure of a conductor run: case 0's else branch
        GameState st;
        st.gameMode = GameMode::Conductor;
        GameLoop loop(st);
        DepartureState dep;
        initStartMap(dep, st.gameMode);
        dep.condLectureFlg = true;                 // CondLectureFlg already set: the else branch
        dep.staStart = StationStartMode::Init;
        dep.morimoriWait = 0x3b;
        st.viewType = 3; st.userViewType = 0; st.viewTypeNative = 3;   // the demo's exterior view
        stepDeparture(dep, st, st.gameMode);
        CHECK(dep.staStart == StationStartMode::DoorClose, "cab view: case 0's else branch went to the door-close mode");
        CHECK(st.viewType == 0 && st.userViewType == 0, "cab view: the branch tail ends the exterior view (ViewType 0)");
        CHECK(st.viewTypeNative == 0, "cab view: ... and the native ViewType is 0, not the old cab-is-1 mapping");
    }
    {   // (2) mode 9's exit restores the user's view preference, native = the same number
        for (int user : {0, 1}) {
            GameState st;
            st.gameMode = GameMode::Conductor;
            GameLoop loop(st);
            DepartureState dep;
            initStartMap(dep, st.gameMode);
            dep.staStart = StationStartMode::ConductorWait;
            dep.condDoorWinMode = 1;
            dep.condDoorFrame = 0xb4;              // the next frame is the 181st: the exit
            dep.morimoriWait = 0x3b;
            st.userViewType = user; st.viewType = 3; st.viewTypeNative = 3;
            stepDeparture(dep, st, st.gameMode);
            CHECK(dep.staStart == StationStartMode::Depart, "cab view: mode 9's exit went to the depart mode");
            CHECK(st.viewType == user && st.viewTypeNative == user,
                  "cab view: mode 9's exit stores getUserGameViewType() as ViewType and as the native ViewType");
        }
    }
}

static void testDepartureLecture() {
    printf("\n=== Conductor: the first-departure door-close lecture ===\n");
    // The word-menu host seams (entry_word_menu.h's Host): the lecture arm
    // path (entryWordMenuOnce → impl_entryWordMenu) dereferences commonCb
    // when the arena's K_COMMON is non-zero (the ORIG's reload gate), and
    // the put-engine may call drawFPartsInit/cancelKanji. Unbound = the
    // ORIG's law (it always has the real fns) — the test binds no-ops.
    {
        auto& h = dgf::gfx::wordmenu::host();
        h.commonCb = [](uint32_t, int32_t, int32_t) -> int32_t { return 0; };
        h.drawFPartsInit = [](uint32_t) {};
        h.cancelKanji = [](void*) {};
        // The lecture's defmenu template arms the ORIG's drawF ids across
        // both instances — the ORIG always has the real functions bound;
        // the test binds no-ops for every slot so the open pass can't hit
        // an unbound entry.
        static int32_t (*noopDf)(uint32_t, int32_t, int32_t) =
            [](uint32_t, int32_t, int32_t) -> int32_t { return 0; };
        for (int i = 0; i < 7; ++i) {
            h.slotCb[0][i] = noopDf;
            h.slotCb[1][i] = noopDf;
            h.defCb[i] = noopDf;
        }
    }
    GameState st;
    st.gameMode = GameMode::Conductor;
    GameLoop loop(st);   // arms nativeGameSession for the ports
    DepartureState dep;
    initStartMap(dep, st.gameMode);
    st.lecTxmState = 2;                    // the lecture corpus resident (main.cpp's boot stamp)
    nativeGameSession()->mapFadeMode = 2;  // fadeInMap(0) reports 0: the fade is over
    dep.staStart = StationStartMode::ConductorDoor;
    dep.morimoriWait = 0x3b;               // past the 59-frame hold
    // The entry frame: the mode arms 0x70 once and the poll waits; the
    // GameTask tail (nativeProcLecture) then runs the state-1 arm on the
    // same frame — the state-2 move, the voice, the PAUSE freeze.
    st.gameConditionBk = GameCond::EMERGENCY_BRAKE | GameCond::DOORS;   // initMapFunc(-1): GameConditionBk = 0x104
    int r = stepDeparture(dep, st, st.gameMode);
    CHECK(r < 0, "lecture: the mode-8 poll waits on the entry frame");
    CHECK(st.lectman == 0x70, "lecture: entryLecture(0x70) armed record 0x70");
    nativeProcLecture(st);
    CHECK(st.lectState == 2, "lecture: the record moved to the PCM wait");
    CHECK(st.lectPcmState == 1, "lecture: the record voice armed the PCM");
    CHECK(pcm::st().lastCode == 0x835, "lecture: record 0x70 plays voice 0x835");
    CHECK((st.gameConditionBk & GameCond::PAUSE) != 0,
          "lecture: freeze_type 1 sets the PAUSE bit");
    // The chain advance: the unbound PCM hooks end each voice at once, so a
    // record with a voice closes pcm_timeout (0x64) frames after its entry;
    // the voiceless records (0x73/0x85) wait pcm_timeout + 299 display
    // frames. 22 of the 24 records play a voice.
    int lastVoice = 0x835;
    int voiceCount = 1;
    for (int f = 0; f < 9000; ++f) {
        nativeProcLecture(st);
        // The voice fires at the record's ENTRY (the same call that stamps
        // lectman = 0x87 and leaves the state-1 arm pending), so detect on
        // the PCM state alone — the state-2 move is the NEXT tail frame.
        if (st.lectPcmState == 1 && pcm::st().lastCode != lastVoice) {
            lastVoice = pcm::st().lastCode;
            ++voiceCount;
        }
        if (st.lectman == 0x87) break;
    }
    CHECK(st.lectman == 0x87, "lecture: the +0x48 chain walked 0x70..0x87");
    CHECK(voiceCount == 22, "lecture: the 22 voiced chain records each played a voice");
    // The exit: 0x87's PCM done → cancelLecture (the word menu closes, the
    // freeze lifts) + CheckDoorClose(-1) + the door-close setup into mode 3.
    for (int f = 0; f < 300 && dep.staStart != StationStartMode::DoorClose; ++f) {
        nativeProcLecture(st);
        r = stepDeparture(dep, st, st.gameMode);
        if (r >= 0) dep.staStart = static_cast<StationStartMode>(r);
    }
    CHECK(dep.staStart == StationStartMode::DoorClose,
          "lecture: the exit lands in the door-close mode");
    CHECK(dep.doorchan == -1, "lecture: CheckDoorClose(-1) ran at the exit");
    CHECK((st.gameConditionBk & GameCond::PAUSE) == 0,
          "lecture: cancelLecture lifted the freeze");
    // GameConditionBk across the exit (the departure state 0x104 = DOORS | the ATS / emergency bit): the ORIG's inline exit sequence stores nothing (startMapFunc 0x1e9968 case 8), so BOTH bits
    // are still set when the mode becomes 3; case 3's conductor branch clears 0x100 and (gameMode 3 only) 0x4: in gameMode 2 the 0x4 stays (cond6 per tick: gc / gcbk 0x004 through the departure
    // announcement and the door window).
    CHECK((st.gameConditionBk & GameCond::EMERGENCY_BRAKE) != 0, "lecture exit: gameMode 2 keeps the ATS / emergency bit 0x4 (the original's inline entry clears nothing)");
    CHECK((st.gameConditionBk & GameCond::DOORS) != 0, "lecture exit: the door bit 0x100 survives to startMapFunc case 3");
    for (int f = 0; f < 5 && dep.staStart == StationStartMode::DoorClose; ++f) {
        r = stepDeparture(dep, st, st.gameMode);
        if (r >= 0) dep.staStart = static_cast<StationStartMode>(r);
    }
    CHECK(dep.staStart != StationStartMode::DoorClose, "lecture exit: case 3 ran (the conductor wait follows)");
    CHECK((st.gameConditionBk & GameCond::DOORS) == 0, "case 3's conductor branch clears 0x100");
    CHECK((st.gameConditionBk & GameCond::EMERGENCY_BRAKE) != 0, "case 3 keeps 0x4 in gameMode 2 (only gameMode 3 clears it)");
    dep.staStart = StationStartMode::DoorClose;   // the held-skip checks below start from here again
    // The held X/Z skip: a freeze_type-1 page advances after the 30-frame
    // gate (the ORIG's denkeyF+0x34 & 0x60 level read).
    GameState st2;
    st2.gameMode = GameMode::Conductor;
    GameLoop loop2(st2);
    DepartureState dep2;
    initStartMap(dep2, st2.gameMode);
    st2.lecTxmState = 2;
    nativeGameSession()->mapFadeMode = 2;
    dep2.staStart = StationStartMode::ConductorDoor;
    dep2.morimoriWait = 0x3b;              // past the hold (as the entry above)
    stepDeparture(dep2, st2, st2.gameMode);
    st2.lectSkipKey = true;
    for (int f = 0; f < 40 && st2.lectman == 0x70; ++f) nativeProcLecture(st2);
    CHECK(st2.lectman == 0x71,
          "lecture: the held X/Z skip advances the page after the gate");
    // The page-skip word is df_just, a one-tick rising edge (latchLectSkipKey): a key held for 10 sim frames gives ONE frame with the edge,
    // a released-and-pressed key a second one (the cond6 capture held `space` from the first record on the original and never skipped).
    {
        GameState st3;
        int edges = 0;
        for (int f = 0; f < 10; ++f) { latchLectSkipKey(st3, true); edges += st3.lectSkipKey ? 1 : 0; }
        CHECK(edges == 1, "lecture: a held X/Z is one edge, not a level (denkeyF+0x34 = df_just)");
        latchLectSkipKey(st3, false);
        CHECK(!st3.lectSkipKey, "lecture: the released key has no edge");
        latchLectSkipKey(st3, true);
        CHECK(st3.lectSkipKey, "lecture: a new press is a new edge");
        // a held key from before the page does not skip it: the page's 30-frame gate sees no edge afterwards
        GameState st4;
        st4.gameMode = GameMode::Conductor;
        GameLoop loop4(st4);
        DepartureState dep4;
        initStartMap(dep4, st4.gameMode);
        st4.lecTxmState = 2;
        nativeGameSession()->mapFadeMode = 2;
        dep4.staStart = StationStartMode::ConductorDoor;
        dep4.morimoriWait = 0x3b;
        stepDeparture(dep4, st4, st4.gameMode);
        for (int f = 0; f < 40 && st4.lectman == 0x70; ++f) { latchLectSkipKey(st4, true); nativeProcLecture(st4); }
        CHECK(st4.lectman == 0x70, "lecture: a key held from the first tick (one edge inside the 30-frame gate) skips nothing");
        latchLectSkipKey(st4, false);
        latchLectSkipKey(st4, true);   // a fresh press after the gate
        for (int f = 0; f < 3 && st4.lectman == 0x70; ++f) { nativeProcLecture(st4); latchLectSkipKey(st4, true); }
        CHECK(st4.lectman == 0x71, "lecture: a fresh press after the 30-frame gate advances the page");
    }
}

static void testConductorLoop() {
    // Correct door switch: departure 8→9 → CheckDoorClose window (mode 9's
    // own poll, 0x1e619c) → press → the 181-frame close wait → Run, bonus only.
    {
        ConductorRig rig(GameMode::Conductor, 1);
        CHECK(rig.reachDoorWindow(), "conductor departure reaches the mode-9 door window");
        CHECK(rig.dep.condDoorFrame == -1, "CheckDoorClose(-1) seeded the frame at -1");
        rig.st.doorLeftPressed = true;
        rig.loop->frame();
        CHECK(rig.dep.doorChk == 2, "correct door: DoorChk = 2 (window closed into the close wait)");
        CHECK(rig.dep.condDoorWinMode == 1, "the resolution moved to the 181-frame close wait");
        CHECK(rig.st.mainMapMode != MainMapMode::Run, "the run holds through the close wait");
        CHECK(rig.drainCloseWait(), "the close wait completes → Run");
        CHECK(rig.st.score.totalBonus > 0, "door bonus 0x22 awarded");
        CHECK(rig.st.score.life == 100, "no life penalty for the correct door");
        CHECK(rig.st.autoRunFlg == 1, "AutoRunFlg = 1 at the completion");
        CHECK(rig.st.stationStartDispCnt == 1, "InStationStatrt(0) armed the departure sign");
    }
    // Wrong door: penalized (0xE), the window CLOSES in the same frame
    // (CheckDoorClose moves to mode 1 on any press).
    {
        ConductorRig rig(GameMode::Conductor, 1);
        CHECK(rig.reachDoorWindow(), "conductor departure reaches the window");
        rig.st.doorRightPressed = true;
        rig.loop->frame();
        CHECK(rig.st.score.life == 85, "wrong door: -15 (Cat 0xE)");
        CHECK(rig.dep.doorChk == 1, "DoorChk = 1 recorded");
        CHECK(rig.dep.condDoorWinMode == 1, "the wrong press closed the window (mode 1)");
        CHECK(rig.drainCloseWait(), "the close wait completes → Run");
        // The window is over: no correction path, no bonus.
        CHECK(rig.st.score.totalBonus == 0, "wrong door: no 0x22 bonus");
    }
    // Timeout: the 300-frame window (counted once the announcement voice has
    // ended) fires 0xE and moves on — the departure window has NO quiz (the
    // announcement quiz opens in the run, not here).
    {
        ConductorRig rig(GameMode::Conductor2, 1);   // Conductor2, same judges
        CHECK(rig.reachDoorWindow(), "conductor2 departure reaches the window");
        // 300 waiting polls (the counter seeds -1, so the 301st poll sees
        // frame+1 == 300) + a margin for the announcement voice.
        for (int f = 0; f < 340 && rig.dep.condDoorWinMode == 0; ++f) rig.loop->frame();
        CHECK(rig.dep.condDoorWinMode == 1, "the window timed out into the close wait");
        CHECK(rig.dep.doorChk == 0, "timeout → DoorChk 0");
        CHECK(rig.st.score.life == 85, "timeout: -15 door (0xE), no quiz penalty at the departure");
        CHECK(rig.st.score.penaltyAccum[0xE] == -15,
              "the timeout penalty lands in category 0xE");
        CHECK(rig.drainCloseWait(), "the close wait completes → Run");
    }
    // Quiz answer inside the STOP window (ConductDoorFunc — the stop judge's
    // setMainMapMode(10); the DEPARTURE window has no quiz — the announcement
    // quiz opens in the run, not here): correct on the first try → bonus 0x1F,
    // then the door press closes the window → Run.
    {
        ConductorRig rig(GameMode::Conductor, 1);
        CHECK(rig.reachDoorWindow(), "departure reaches the mode-9 window (quiz)");
        rig.st.doorLeftPressed = true;       // resolve the departure window (no quiz here)
        rig.loop->frame();
        CHECK(rig.drainCloseWait(), "the departure completes → Run (no quiz at the departure)");
        rig.loop->setMainMapMode(static_cast<int>(MainMapMode::ConductDoor));  // the stop judge's entry
        rig.loop->frame();
        CHECK(rig.st.conductor.quizOptionCount == 8, "the stop window armed the 8-option quiz");
        rig.st.quizAnswer = rig.st.conductor.quizCorrectIndex;   // correct option
        rig.loop->frame();
        CHECK(rig.st.score.totalBonus >= 10, "quiz first-try correct → 10 pts");
        rig.st.doorLeftPressed = true;
        rig.loop->frame();
        CHECK(rig.st.mainMapMode == MainMapMode::Run &&
              rig.st.conductor.quizDone, "quiz answered, window completes");
    }
    // ── MakeAnnouceQuestion builder (G13): 8 real names, correct one
    // rotation-hidden at quizCorrectIndex, press by name not position ──
    {
        ConductorStationState st;
        static const char* const cat[] = {
            "TOKYO", "KANDA", "AKIHABARA", "OKACHIMACHI", "UENO", "UGUISUDANI",
            "NIPPORI", "NISHI-NIPPORI", "TABATA", "KOMAGOME", "SUGAMO", "OTSUKA",
        };
        buildAnnounceQuiz(st, cat, 12, /*next=*/4);   // UENO
        CHECK(st.quizOptionCount == 8, "quiz always presents 8 options");
        CHECK(st.quizCorrectIndex >= 1 && st.quizCorrectIndex <= 8,
              "hidden correct slot is a valid option");
        CHECK(std::strcmp(st.quizOptions[st.quizCorrectIndex - 1], "UENO") == 0,
              "correct name sits at quizCorrectIndex (shuffled, not option 1)");
        bool distinct = true;
        for (int i = 0; i < 8 && distinct; ++i)
            for (int j = i + 1; j < 8; ++j)
                if (std::strcmp(st.quizOptions[i], st.quizOptions[j]) == 0) {
                    distinct = false;
                    break;
                }
        CHECK(distinct, "all eight options are distinct");
        CHECK(st.quizSelected == 0, "no selection before the player presses");

        // Pressing the hidden correct row awards the first-try bonus; a
        // wrong row fails (the judged contract is the NAME, not the slot).
        ScoreStatus score = makeScore();
        const int life0 = score.life;
        st.quizSelected = st.quizCorrectIndex;
        answerConductorQuiz(st, score, 2, 0, true);
        CHECK(score.totalBonus >= 10 && score.life == life0,
              "correct row → first-try quiz bonus");
        ConductorStationState st2;
        buildAnnounceQuiz(st2, cat, 12, /*next=*/4);
        int wrong = (st2.quizCorrectIndex == 1) ? 2 : 1;
        ScoreStatus score2 = makeScore();
        answerConductorQuiz(st2, score2, 2, 0, wrong == st2.quizCorrectIndex);
        answerConductorQuiz(st2, score2, 2, 0, wrong == st2.quizCorrectIndex);
        answerConductorQuiz(st2, score2, 2, 0, wrong == st2.quizCorrectIndex);
        // MakeAnnouceQuestion NEVER penalizes a wrong answer (the only cat 0xD
        // deduction is the CondDist < 0 expiry); the attempts cap at 2 and the
        // question keeps re-displaying.
        CHECK(!st2.quizDone && score2.life == 100,
              "three wrong rows re-display the question, no penalty");
        ConductorStationState st3;
        buildAnnounceQuiz(st3, cat, 12, /*next=*/4);
        bool same = true;
        for (int i = 0; i < 8; ++i)
            if (std::strcmp(st.quizOptions[i], st3.quizOptions[i]) != 0)
                same = false;
        CHECK(same && st.quizCorrectIndex == st3.quizCorrectIndex,
              "rotation is deterministic for the same stop");
        CHECK(st.quizCorrectIndex != 1,
              "correct answer is NOT pinned at option 1 (shuffle active)");
        CHECK(st.quizCorrectIndex ==
                  ((/*next=*/4 % 8) + 1),
              "salt 0 keeps the historical rotation (tests stay pinned)");
        ConductorStationState stR1, stR2;
        buildAnnounceQuiz(stR1, cat, 12, /*next=*/4, /*salt=*/1);
        buildAnnounceQuiz(stR2, cat, 12, /*next=*/4, /*salt=*/2);
        CHECK(stR1.quizCorrectIndex != stR2.quizCorrectIndex ||
              stR1.quizCorrectIndex != st.quizCorrectIndex,
              "the same stop yields different correct buttons across salts");
        CHECK(stR1.quizCorrectIndex != 1 && stR2.quizCorrectIndex != 1,
              "salted rotations never pin the answer at option 1");
    }
    {
        // Small catalog (Osaka, 19 entries) must still yield 8 distinct
        // names with the rotation applied.
        int ocnt = 0;
        const char* const* ocat = dgf::lineStationCatalog(2, ocnt);
        CHECK(ocnt == 19 && ocat != nullptr, "Osaka catalog resolves");
        ConductorStationState st3;
        buildAnnounceQuiz(st3, ocat, ocnt, 5);
        bool distinct2 = true;
        for (int i = 0; i < 8 && distinct2; ++i)
            for (int j = i + 1; j < 8; ++j)
                if (std::strcmp(st3.quizOptions[i], st3.quizOptions[j]) == 0) {
                    distinct2 = false;
                    break;
                }
        CHECK(distinct2, "small catalogs still give 8 distinct decoys");
        CHECK(std::strcmp(st3.quizOptions[st3.quizCorrectIndex - 1], ocat[5]) == 0,
              "Osaka correct name found at its shuffled slot");

        // Malformed inputs degrade safely.
        ConductorStationState st4;
        buildAnnounceQuiz(st4, nullptr, 0, 5);
        CHECK(st4.quizOptions[0][0] == 'S' && st4.quizOptions[0][1] == 'T',
              "null catalog degrades to ST-name placeholders");
    }
    // (main() owns the RESULT accounting; this walk is exercised here so the
    // option-list checks ride the same suite.)
}
// Cycle 19: the departure door-close transition arms the kanko jingle
// exactly at BLOCK_D's trigger point (currentTime reaches saveStartNowTime
// -> PlayKanko_Etc(0); arg 0 is the row-0 departure chime, so the arm is 0
// and the sequencer gate must be >= 0, not > 0). startMapFunc case 3 first plays the door chime
// (doorchan -1 -> 0), then the clock reaching SaveStartNowTime starts mode 4, whose next frame leaves for the run map.
static void testDepartureKanko() {
    GameState st;
    st.gameMode = GameMode::Driver;
    GameLoop loop(st);   // arms nativeGameSession for the ports
    DepartureState dep;
    initStartMap(dep, st.gameMode);
    nativeGameSession()->mapFadeMode = 2;   // fadeInMap(0) reports 0: the fade is over (initStartMap's fadeInMap(-1) restarted it)
    dep.staStart = StationStartMode::DoorClose;
    dep.morimoriWait = 0x3b;   // past the 59-frame hold
    dep.saveStartNowTime = 0;
    st.currentTime = 1;
    int r = -1;
    for (int i = 0; i < 6 && r != static_cast<int>(MainMapMode::Run); ++i) r = stepDeparture(dep, st, st.gameMode);
    CHECK(st.kankoAnnounce == 0,
          "departure arms the Etc(0) kanko row");
    CHECK(r == static_cast<int>(MainMapMode::Run),
          "departure transitions to the run map");
    CHECK(dep.doorchan == 0, "the door chime played before the departure");
    CHECK(dep.cnt >= 0, "departure counter advanced");
}

// Cycle 40 (rewritten for startMapFunc 0x1e9968): the station-intro opens the route-map panel and leaves the fade phase
// for the announce phase (the original has no PlayKanko call there: EntryDispStartStation plays the StationStart jingle when the train starts to move).
static void testStationStartKanko() {
    GameState st;
    st.gameMode = GameMode::Driver;
    GameLoop loop(st);   // arms nativeGameSession for the ports
    DepartureState dep;
    initStartMap(dep, st.gameMode);
    dep.staStart = StationStartMode::FadeIn;
    dep.morimoriWait = 0x3b;   // past the hold
    nativeGameSession()->mapFadeMode = 2;   // fadeInMap(0) reports 0: the fade is over (after initStartMap's fadeInMap(-1))
    const int r = stepDeparture(dep, st, st.gameMode);
    CHECK(r == static_cast<int>(StationStartMode::Announce) && dep.staStart == StationStartMode::Announce,
          "the fade completion advances to the announce phase");
    CHECK(nativeGameSession()->stIntDispMode == 1, "the fade completion opens the route-map panel");
    CHECK(st.kankoAnnounce != 4, "no StationStart jingle during the intro (EntryDispStartStation plays it when the train moves)");
}
