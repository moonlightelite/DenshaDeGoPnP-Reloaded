// pcm_playlist_test.cpp - the PCM playlist machine (PcmPlayList 0x1a8f90 / PcmMan 0x1a8e20 / PcmStop 0x1a8db0 / VoicePlay2 0x201928) and
// StationAnnounce (0x1e47e8) over the annsttbl playlists (announce_playlists.h), locked against the decompile:
//   * the flag falls on the PcmMan call after the last voice ended (+ the gap frames of the last entry); PcmMan reads the end flag one tick after PcmWaitFunc set it (DGF_PCM_LIST_LAG, default on:
//     the next entry starts 1 tick after the flag rose and the list flag falls 1 tick after the last one, measured per tick on the original: shim audit hold r1 52 of 52 transitions, cond4 / cond6)
//   * a code without a playable file ends at once (PlayPcmVoice returns 0: _BgmEndFlag = 1)
//   * the Announce gate (CheckStartStationInt) counts from the tick after the list flag fell: end flag +130, fall +131, first count +132 of the original's leg-3 panel (hold r1)
//   * StationAnnounce(1) at the Osaki start of Yamanote diagram 1 plays the single code 1048 (Voice1048.asn, 303 frames at 60 Hz)
#include <cstdint>
#include <cstdio>

#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "gamelogic/pcm_playlist.h"
#include "sound/pcm_voice.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);       \
            ++failures;                                                      \
        }                                                                    \
    } while (0)

static int started[16];
static int nStarted = 0;
static int stops = 0;

static int framesOf(int code) {
    if (code == 1048) return 303;   // Voice1048.asn: 111341 samples at 22050 Hz = 5.049 s -> 303 frames
    if (code == 10) return 5;
    if (code == 11) return 2;
    if (code == 12) return 131;      // the leg-3 panel's playlist window of the original capture (130 rows with the end flag clear + 1)
    return 0;                        // not shipped
}

int main() {
    pcm::hooks().voiceFrames = framesOf;
    pcm::hooks().voiceStart = [](int code) { if (nStarted < 16) started[nStarted++] = code; };
    pcm::hooks().stopAudio = [] { ++stops; };

    // the machine: two voices with a gap of 30 frames after the first
    static const AnnPlayEntry e1[] = {{10, 30}, {11, 0}};
    pcm::voicePlay2({e1, 2});
    CHECK(pcm::check(), "a started playlist raises the flag");
    CHECK(nStarted == 1 && started[0] == 10, "the first voice starts at once");
    int calls = 0;
    while (pcm::check() && calls < 1000) { pcm::man(); ++calls; }
    // voice 10: 5 frames (the end flag on call 5); PcmMan sees it on call 6, which takes the first of the 30 gap counts, the gap proceeds on call 35 (voice 11 starts and counts its first frame),
    // voice 11: 2 frames (calls 35, 36: the end flag on call 36), PcmMan ends the list on call 37 (the old same-tick order: 36)
    const int kEndCall = pcm::listLag() ? 37 : 36;
    CHECK(calls == kEndCall, "a 5-frame voice, a 30-frame gap and a 2-frame voice end the list on call 37 (36 without the tick lag)");
    CHECK(nStarted == 2 && started[1] == 11, "the second voice starts after the gap");

    // the per-tick series of the original (the conductor departure announcement, cond6: the chime's end flag at sys 4666, the next entry's start at 4667; the last end flag at 4670, the list flag
    // fall at 4671): a 5-frame voice and a 2-frame voice without a gap
    if (pcm::listLag()) {
        static const AnnPlayEntry e3[] = {{10, 0}, {11, 0}};
        pcm::stop();
        pcm::voicePlay2({e3, 2});
        for (int i = 0; i < 5; ++i) pcm::man();
        CHECK(pcm::endFlag() && pcm::st().lastCode == 10, "tick 5: the first voice's end flag is up");
        pcm::man();
        CHECK(!pcm::endFlag() && pcm::st().lastCode == 11 && pcm::check(), "tick 6: PcmMan starts the next entry (the flag was visible for one tick)");
        pcm::man();
        CHECK(pcm::endFlag() && pcm::check(), "tick 7: the last voice's end flag is up, the list flag still set");
        pcm::man();
        CHECK(pcm::endFlag() && !pcm::check(), "tick 8: the list flag falls one tick after the last end flag");
    }

    // The Announce gate in the original's order inside a tick (startMapFunc 0x1e9968 case 2 -> CheckStartStationInt 0x1d85e4 inside loop.frame(), then PcmMan after it: src/main.cpp), against the
    // per-tick rows of the unpatched original's leg-3 panel (shim audit hold r1, sys 23718 = the panel's first tick, the playlist = Voice1682, a 131-tick window in the capture):
    //     tick (from the first panel tick)     end flag rises    list flag falls    RouteDispCnt first counts
    //     original (stationIntMode 1)               +130               +131               +132
    // and, with the counter running to its end (legs 2 / 4 of the same hold, no playlist: the counter starts on the first tick and the panel exits at +539): exit = first count + 539.
    {
        static GameState g2;
        nativeGameSession() = &g2;
        g2.stationIntMode = 1;
        g2.routeDispCnt = 0;
        g2.dispEndFlg = 0;
        pcm::stop();
        static const AnnPlayEntry e4[] = {{12, 0}};
        pcm::voicePlay2({e4, 1});   // StationAnnounce(1) of case 1, the same tick as the first CheckStartStationInt
        int endRise = -1, fall = -1, firstCount = -1, exitTick = -1;
        for (int t = 0; t < 1000 && exitTick < 0; ++t) {
            const bool done = CheckStartStationInt();
            if (g2.routeDispCnt > 0 && firstCount < 0) firstCount = t;
            if (done) exitTick = t;
            pcm::man();
            if (pcm::endFlag() && endRise < 0) endRise = t;
            if (!pcm::check() && fall < 0) fall = t;
        }
        std::printf("announce gate: end flag +%d, list flag falls +%d, first RouteDispCnt count +%d, exit +%d\n", endRise, fall, firstCount, exitTick);
        CHECK(endRise == 130, "the 131-frame voice's end flag rises at +130");
        CHECK(fall == (pcm::listLag() ? 131 : 130), "the list flag falls one tick after the end flag (the original's +131; +130 without the lag)");
        CHECK(firstCount == (pcm::listLag() ? 132 : 131), "RouteDispCnt first counts on the tick after the fall (the original's +132; +131 without the lag)");
        CHECK(exitTick == firstCount + 539, "the panel's exit is the 540th count (0x168 + 0xb4): the original's legs 2 / 4 exit at +539 from the first count");
        nativeGameSession() = nullptr;
    }

    // A BellCountFunc-cut chime in the port's machine (pcmvoice::chimeBusyFrames): rows with _BgmEndFlag clear = frames + 1 like the original's r1 chimes (0x719: 541 rows for 540 frames), + the list flag
    // falling one tick after the end flag (the lag)
    {
        static const AnnPlayEntry e5[] = {{13, 0}};
        // the real new_bell.wav is 204 frames long, the count of 0x719 is 540
        pcm::hooks().voiceFrames = [](int code) { return code == 13 ? dgf::pcmvoice::chimeBusyFrames(204, 540) : framesOf(code); };
        pcm::stop();
        pcm::voicePlay2({e5, 1});
        int rowsClear = 0, fallRow = -1;
        for (int t = 0; t < 2000 && fallRow < 0; ++t) {
            pcm::man();
            if (!pcm::endFlag()) ++rowsClear;
            if (!pcm::check() && fallRow < 0) fallRow = t;
        }
        std::printf("chime 540 frames: %d rows with the end flag clear, list flag falls at row %d\n", rowsClear, fallRow);
        CHECK(rowsClear == (dgf::pcmvoice::chimePad() == 2 ? 541 : 203), "a 540-frame chime (0x719, the 204-frame file) keeps _BgmEndFlag clear for 541 rows (the original's r1 windows; 203 = the old file-length model with DGF_PCM_CHIME_PAD=0)");
        pcm::hooks().voiceFrames = framesOf;
    }

    // a code without a file ends at once
    static const AnnPlayEntry e2[] = {{999, 0}};
    pcm::voicePlay2({e2, 1});
    CHECK(pcm::check(), "an unplayable code still raises the flag until PcmMan runs");
    pcm::man();
    CHECK(!pcm::check(), "PcmMan ends a list whose voice did not start");
    pcm::stop();
    CHECK(!pcm::check() && stops >= 1, "PcmStop clears the flag and stops the audio");

    // StationAnnounce: Yamanote diagram 1, the Osaki start (station key 0)
    static GameState gs;
    nativeGameSession() = &gs;
    gs.timeZonePolicy04 = 0;
    gs.menuFlow.diagramId = 1;
    gs.runStopKeys = {0, 1, 2};
    gs.stationIndex = 0;
    nStarted = 0;
    StationAnnounce(1);
    CHECK(pcm::check(), "StationAnnounce(1) at the Osaki start plays a playlist");
    CHECK(nStarted == 1 && started[0] == 1048, "the intro announcement is the single code 1048");
    calls = 0;
    while (pcm::check() && calls < 1000) { pcm::man(); ++calls; }
    CHECK(calls == (pcm::listLag() ? 304 : 303), "Voice1048 holds the list flag for its 303 frames + the PcmMan tick (303 without the lag)");
    // variant 2 (the door close) of the same record: 678, 1186, 1085 (none ships: the whole list ends within three PcmMan calls)
    nStarted = 0;
    StationAnnounce(2);
    CHECK(pcm::check(), "StationAnnounce(2) plays the door-close playlist");
    calls = 0;
    while (pcm::check() && calls < 1000) { pcm::man(); ++calls; }
    CHECK(calls == 3, "three unshipped voices end after one PcmMan call each");
    // variant 0, the walk's announcement of the ARRIVED stop: the original's row is stationStatus+8 + 1 with +8 not yet advanced; the port has
    // advanced stationIndex at the arrival, so stationIndex is that row. Yamanote 01, keys {Osaki 7, Shinagawa 8, Tamachi 9}: the first stop's
    // walk announces Shinagawa (Voice1016 + Voice1078, the original's calls at ev 339), the second stop's walk Tamachi (1018 + 1045).
    // (the voice files are not shipped to the test: the machine's last started code tells which playlist ran)
    gs.runStopKeys = {7, 8, 9};
    gs.menuFlow.diagramId = 1;
    gs.stationIndex = 1;
    pcm::stop();
    StationAnnounce(0);
    CHECK(pcm::check() && pcm::st().lastCode == 1016, "the first stop's walk announces Shinagawa (Voice1016), not the next stop");
    calls = 0;
    while (pcm::check() && calls < 1000) { pcm::man(); ++calls; }
    CHECK(pcm::st().lastCode == 1078, "... followed by Voice1078");
    gs.stationIndex = 2;
    StationAnnounce(0);
    CHECK(pcm::check() && pcm::st().lastCode == 1018, "the second stop's walk announces Tamachi (Voice1018)");
    pcm::stop();
    // a station without the variant plays nothing
    gs.runStopKeys = {0, 1, 2};
    gs.stationIndex = 1;
    StationAnnounce(1);
    CHECK(!pcm::check(), "a record without the variant plays nothing");
    // another diagram of the line: no record for a diagram that is not authored
    gs.stationIndex = 0;
    gs.menuFlow.diagramId = 20;
    StationAnnounce(1);
    CHECK(!pcm::check(), "a diagram of another line has no record in this line's table");

    if (failures == 0) {
        std::printf("[PASS] pcm_playlist_test\n");
        return 0;
    }
    std::printf("%d FAILURES\n", failures);
    return 1;
}
