// start_demo_test.cpp - GameTask's startDemo loops (graphics/start_demo.h): the loading display (play2DDemo0 0x1e4148 / play2DDemo1 0x1e42d0: 300 frames of
// waitMax, the banner of inIntroduction 0x1cff4c, the black startdemo fade box) and the pre-departure demo (playDemo 0x1e41a0: mode 0/1 270 frames or a
// key after 0x4f, mode 2 the fade-in check, mode 3 the fade to black, mode 5 the end), Ghidra and Binary Ninja agree.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "graphics/start_demo.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); ++failures; } } while (0)

static GameState gs;

static void fresh() {
    std::memset(static_cast<void*>(&gs), 0, sizeof(gs));
    new (&gs) GameState();
    nativeGameSession() = &gs;
    initPoly(16);
    initSprPool(16);
}

// one host sim frame: the demo's frame, then (what the host's sim body does) the fade is already drawn by frame(); the HUD procs run unless skipped
static void hostFrame(int& procs) {
    startdemo::frame(gs);
    if (!hudsp::introProcSkip()) { ++procs; procIntroduction(); }
}

int main() {
    fresh();
    hudsp::introInit(gs);
    CHECK(gs.intro.mode == 1, "initIntroduction: hidden state 1");
    startdemo::begin(gs, 0, 1);
    CHECK(startdemo::active() && gs.fadeMode == 0 && gs.fadeCol == 0x80 && gs.fadeDist == 0x1a, "initStartDemoFade: mode 0, alpha 0x80, depth 0x1a");
    CHECK(gs.fadePm != nullptr, "the fade box exists");

    int procs = 0;
    // frame 1: the blank frame after play2DDemo0's empty loop (no procGameSp); frame 2: inIntroduction, the first procIntroduction
    hostFrame(procs);
    CHECK(procs == 0 && gs.intro.mode == 1, "frame 1 is blank");
    hostFrame(procs);
    CHECK(gs.intro.mode == 2 && gs.intro.frame == -44 && procs == 1, "frame 2: inIntroduction (-45), the first proc counts to -44");
    // the banner: 45 delay frames, then 1 per proc up to 0x80
    for (int f = 3; f <= 299; ++f) hostFrame(procs);
    CHECK(startdemo::st().phase == 1 && startdemo::active(), "still loading at frame 299");
    CHECK(gs.intro.frame == 0x80 && gs.intro.mode == 3, "the banner is fully in (0x80, held) by frame 299");
    CHECK(procs == 298, "298 procGameSp calls in the loading loop (frames 2..299)");
    hostFrame(procs);   // frame 300: waitMax reaches 300, the loop ends, a blank frame
    CHECK(procs == 298 && startdemo::st().phase == 2, "frame 300 is blank and ends the loading display");
    CHECK(gs.fadeMode == 0 && gs.fadeCol == 0x80, "the box is still black");

    // the demo: mode 0 + mode 1 up to cnt 270 (frames 301..570)
    hostFrame(procs);   // frame 301
    CHECK(gs.viewType == 3 && gs.userViewType == 3 && gs.viewTypeNative == 3, "playDemo mode 0: changeGameViewType(3)");
    CHECK(gs.fadeMode == 2 && gs.fadeDist == 0x1a, "setStartDemoFadeMode(2): the box fades away behind the banner");
    CHECK(gs.fadeCol == 0x7e, "the first drawStartDemoFade: 0x80 - 2");
    for (int f = 302; f <= 570; ++f) hostFrame(procs);
    CHECK(startdemo::st().mode == 2, "cnt 270 (0x10e) at frame 570: mode 2");
    CHECK(gs.fadeCol == 0, "the fade-in ended long before (64 frames)");
    hostFrame(procs);   // 571: mode 2 -> setStartDemoFadeMode(1), mode 3
    CHECK(startdemo::st().mode == 3 && gs.fadeMode == 1 && gs.fadeDist == 0x18, "mode 2: fade to black, depth 0x18 (in front of the banner)");
    CHECK(gs.fadeCol == 2, "its first draw");
    for (int f = 572; f <= 634; ++f) hostFrame(procs);
    CHECK(gs.fadeCol == 0x80 && startdemo::st().mode == 3, "frame 634: the box is black again (2 per frame, 64 frames)");
    hostFrame(procs);   // 635: mode 3 -> outIntroduction, mode 5
    CHECK(startdemo::st().mode == 5 && gs.intro.mode == 1, "outIntroduction: the banner is hidden");
    CHECK(startdemo::active(), "still active at frame 635");
    hostFrame(procs);   // 636: mode 5: the end
    CHECK(!startdemo::active(), "the demo ends with frame 636");
    CHECK(gs.viewType == 0 && gs.userViewType == 0 && gs.viewTypeNative == 0, "initMapCamera: the cab view (native ViewType 0)");
    CHECK(gs.fadePm == nullptr, "freeStartDemoFade");

    // the key: playDemo mode 1 accepts the decide bits after cnt 0x4f
    fresh();
    hudsp::introInit(gs);
    startdemo::begin(gs, 0, 1);
    for (int f = 1; f <= 300; ++f) hostFrame(procs);
    for (int f = 301; f <= 380; ++f) { gs.atsAckKey = 1; hostFrame(procs); }   // cnt 80 at frame 380: 0x4f < cnt only from cnt 80 on
    CHECK(startdemo::st().mode == 2, "a held decide key ends mode 1 once cnt > 0x4f (frame 380 = cnt 80)");
    fresh();
    startdemo::begin(gs, 0, 1);
    for (int f = 1; f <= 300; ++f) hostFrame(procs);
    for (int f = 301; f <= 379; ++f) { gs.atsAckKey = 1; hostFrame(procs); }
    CHECK(startdemo::st().mode == 1, "not before: cnt 79 at frame 379");

    // the DGF_START_DEMO rules (2026-11-02: the demo plays for every normal run start; -autostart included —
    // the original's GameTask runs the startDemo loops before the frame loop on every run start, and the
    // -autostart harness shortcut is a menu start. DGF_START_DEMO=0 is the old fast A/B timeline.)
    unsetenv("DGF_START_DEMO");
    CHECK(startdemo::wanted(), "default: the demo plays for every normal run start (-autostart included)");
    setenv("DGF_START_DEMO", "1", 1);
    CHECK(startdemo::wanted(), "DGF_START_DEMO=1: plays");
    setenv("DGF_START_DEMO", "0", 1);
    CHECK(!startdemo::wanted(), "DGF_START_DEMO=0: never");

    std::printf("%s (%d failures)\n", failures ? "FAILED" : "all passed", failures);
    return failures ? 1 : 0;
}
