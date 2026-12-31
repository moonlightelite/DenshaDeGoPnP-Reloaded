// replay_test.cpp — replay VCR contracts (entryReplay/replayProc,
// BLOCK_B_GAMELOOP.md): recording, playback injection, the 6000-frame
// buffer cap, the -1-exhausted end state, and station-seek cursors.
#include <cstdio>
#include "gamelogic/replay.h"
#include "gamelogic/game_loop.h"
#include "assets/route_loader.h"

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
    // ── Fresh recording ──
    {
        ReplayRun r;
        replayBeginRecording(r, 3, 1, 5);
        CHECK(r.recording && r.diagramId == 3 && r.notch0 == 1 && r.brake0 == 5,
              "begin recording snapshots the group header");
        CHECK(!replayHasRecording(r), "no recording before any frame");
        replayRecordFrame(r, 2, 4);
        replayRecordFrame(r, 3, 4);
        replayRecordFrame(r, 4, 3);
        CHECK(r.frameCount == 3 && replayHasRecording(r), "frames accumulate");
        CHECK(r.notchRec[0] == 2 && r.notchRec[2] == 4 && r.brakeRec[1] == 4,
              "recorded control values stored verbatim");
        replayStopRecording(r);
        CHECK(!r.recording, "stop recording finalizes (entryReplay(0))");
        CHECK(replayHasRecording(r), "finalized recording stays available");
    }

    // ── Playback injection ──
    {
        ReplayRun r;
        replayBeginRecording(r, 1, 0, 0);
        replayRecordFrame(r, 1, 8);
        replayRecordFrame(r, 2, 7);
        replayRecordFrame(r, 3, 6);
        replayBeginPlayback(r, 0);
        CHECK(r.playing && r.playFrame == 0, "playback starts at frame 0");
        int notch = 99, brake = 99;
        CHECK(replayInjectFrame(r, notch, brake), "inject first frame");
        CHECK(notch == 1 && brake == 8, "first injected control matches record");
        replayInjectFrame(r, notch, brake);
        replayInjectFrame(r, notch, brake);
        CHECK(notch == 3 && brake == 6, "last injected control matches record");
        CHECK(!replayInjectFrame(r, notch, brake), "exhausted buffer ends playback");
        CHECK(!r.playing, "playback stops at the end");
    }

    // ── Station-seek cursor (entryReplay mode 3) ──
    {
        ReplayRun r;
        replayBeginRecording(r, 5, 0, 8);
        for (int f = 0; f < 100; ++f) replayRecordFrame(r, 2, 4);
        r.arrivalFrames[2] = 60;   // second stop judged at recorded frame 60
        replayBeginPlayback(r, 2);
        CHECK(r.playFrame == 60, "station seek resumes at the arrival stamp");
        int notch = 0, brake = 0;
        replayInjectFrame(r, notch, brake);
        CHECK(notch == 2 && brake == 4, "seeked playback injects recorded data");
        replayBeginPlayback(r, 4);  // unstamped station → run start
        CHECK(r.playFrame == 0, "unstamped station falls back to the start");
    }

    // ── Station-seek repositions the run (entryReplay mode 3) ──
    {
        GameState gs;
        gs.runStopDist = {0.0f, 500.0f, 1200.0f, 2000.0f};  // 4 stops
        // beginRunFromDiagram-logged state pointed at the first hop.
        gs.itineraryIndex = 1;
        gs.stationIndex = 0;
        gs.runProgress = 0.0f;
        gs.train.distStop = 500.0f;
        CHECK(applyReplaySeek(gs, 2) == 2, "seek accepts a mid-route station");
        CHECK(gs.runProgress == 1200.0f && gs.itineraryIndex == 3 &&
              gs.stationIndex == 2, "seek parks the run at the station platform");
        CHECK(gs.train.distStop == 800.0f, "seek points at the next hop");
        CHECK(applyReplaySeek(gs, -1) == -1, "negative station rejected");
        CHECK(applyReplaySeek(gs, 7) == -1, "out-of-range station rejected");
        CHECK(gs.stationIndex == 2, "rejected seek leaves the run untouched");
        CHECK(applyReplaySeek(gs, 1) == 1 &&
              gs.runProgress == 500.0f && gs.train.distStop == 700.0f,
              "seek can move backwards along the recorded run");
    }

    // ── G9: multi-group table (replayGrpData-lite) ──
    {
        ReplayRun r;
        replayBeginRecording(r, 4, 0, 0);
        for (int f = 0; f < 30; ++f) replayRecordFrame(r, 1, 0);
        r.arrivalFrames[1] = r.frameCount;      // stop 1 judged
        replaySealGroup(r, 1);
        for (int f = 0; f < 40; ++f) replayRecordFrame(r, 3, 2);
        r.arrivalFrames[2] = r.frameCount;      // stop 2 judged
        replaySealGroup(r, 2);
        for (int f = 0; f < 20; ++f) replayRecordFrame(r, 0, 9);
        CHECK(r.groupCount == 2, "two stops seal two groups");
        CHECK(r.groups[0].startFrame == 0 && r.groups[0].endFrame == 30,
              "group 0 spans the first leg");
        CHECK(r.groups[1].startFrame == 30 && r.groups[1].endFrame == 70,
              "group 1 begins where group 0 ended");

        replayBeginPlayback(r, 2);
        CHECK(r.playFrame == 30 && r.playEnd == 70,
              "group seek lands on leg 2's frames");
        int notch = -1, brake = -1;
        CHECK(replayInjectFrame(r, notch, brake) && notch == 3,
              "group 2 starts with its own first frame (notch 3)");
        r.playFrame = 69;
        CHECK(replayInjectFrame(r, notch, brake), "frame 69 injects");
        CHECK(!replayInjectFrame(r, notch, brake) && !r.playing,
              "playback stops exactly at the group end");

        replayBeginPlayback(r, 0);
        CHECK(r.playEnd == 0 && r.playFrame == 0, "fromSt 0 = full run");
    }

    // ── 6000-frame buffer cap ──
    {
        ReplayRun r;
        replayBeginRecording(r, 9, 0, 0);
        for (int f = 0; f < ReplayRun::kMaxFrames + 10; ++f) {
            replayRecordFrame(r, f % 6, 4);
        }
        CHECK(r.frameCount == ReplayRun::kMaxFrames, "recording caps at 6000 frames");
        CHECK(!r.recording, "buffer full stops recording");
        CHECK(r.notchRec[ReplayRun::kMaxFrames - 1] ==
                  static_cast<uint8_t>((ReplayRun::kMaxFrames - 1) % 6),
              "last stored frame is the 6000th");
    }

    // ── Reset ──
    {
        ReplayRun r;
        replayBeginRecording(r, 2, 1, 1);
        replayRecordFrame(r, 2, 2);
        r.reset();
        CHECK(!r.recording && !r.playing && r.frameCount == 0 && !replayHasRecording(r),
              "reset clears the group");
    }

    if (g_failures == 0) {
        std::printf("\nALL PASS (%d checks)\n", 36);
        return 0;
    }
    std::printf("\n%d FAILURES\n", g_failures);
    return 1;
}
