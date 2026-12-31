// replay.h — run recording/playback (the entryReplay/replayProc VCR
// pipeline, BLOCK_B_GAMELOOP.md). Every fresh driver run records a
// 6000-frame buffer of the per-frame control state; replay mode re-injects
// the recorded controls so the normal gameplay code (physics, judges,
// departures) re-runs frame-for-frame as it did live. The doc's packed
// play-key bit layout is untraced, so the clean-room records notch/brake
// verbatim — the same values the input layer would have produced.
// (BLOCK_H's shortReplayMapFunc instant-replay clip — a 600-slot route
// position ring — lives in station_result.h: it's a ghost-position ring for
// the per-stop result, NOT this VCR.)
//
// Recording is armed at departure for fresh non-continued driver runs
// (mapstart_DoorClose, BLOCK_D) and finalized at route end (endMapStation
// calling entryReplay(0)). Playback re-arms at each station when gameMode
// is Replay (4); checkPause already excludes replay mode.
//
// G9: the original's replayGrpData is a per-station GROUP table with
// 0x70-byte headers (diagramNo/routeNo + packed play-key slots). The packed
// bit layout is untraced; the clean-room groups carry frame ranges + the
// seal station so station-range playback seeks by leg.

#pragma once
#include <array>
#include <cstdint>

namespace dgf {

struct ReplayRun {
    // entryReplay per-group buffer: 6000 per-frame records.
    static constexpr int kMaxFrames = 6000;
    static constexpr int kMaxStations = 32;

    bool recording = false;       // mode 1: capturing this run
    bool playing = false;         // mode 2/3: injecting recorded controls
    int  diagramId = -1;          // useDiaNo from the group header
    int  routeNo = 0;             // useRouteNo from the group header
    int  notch0 = 0;              // initial notch (group header)
    int  brake0 = 0;              // initial brake (group header)
    int  frameCount = 0;          // frames recorded (replayDataNow)
    int  playFrame = 0;           // playback cursor
    // Station-seek (entryReplay mode 3: changeStation then resume): the
    // recorded frame counter stamped at each stop-line judgment, so a
    // procReplayMenu range picks the matching playback cursor.
    int  arrivalFrames[kMaxStations] = {};

    // The Enjoy-mode words of the run (setReplayEnjoyData 0x1ebbbc stores game_status+0x358 .. +0x368 -- the Enjoy flag and the two item slots'
    // index / remaining count -- into the replay record at 0x6d7b40 + group * 0x70 (+0x00 .. +0x10), and initMapMainBefore 0x1e77a8 puts them back
    // when a replay starts): a replay of an Enjoy run is an Enjoy run.
    int  enjoy = 0;               // dia_status+0x20
    int  itemA = 0, itemACount = 0, itemB = 0, itemBCount = 0;   // dia_status+0x24 / +0x28 / +0x2c / +0x30

    std::array<uint8_t, kMaxFrames> notchRec{};
    std::array<uint8_t, kMaxFrames> brakeRec{};

    // G9: multi-group table (replayGrpData-lite). Every stop seals a group
    // (start frame = the previous seal, end = this stop's arrival stamp) so
    // station-range playback seeks by leg; the original's packed play-key
    // bits in the 0x70-byte headers are untraced, so groups carry frame
    // ranges + station numbers.
    struct ReplayGroup {
        int startFrame = 0;
        int endFrame = 0;
        int fromStation = 0;
    };
    std::array<ReplayGroup, kMaxStations> groups{};
    int groupCount = 0;
    int playEnd = 0;              // playback frame limit (group end or buffer end)

    void reset() {
        *this = ReplayRun{};
    }
};

// Seal the group that ends at this stop's arrival (called from the arrival
// block right after the arrivalFrames stamp).
inline void replaySealGroup(ReplayRun& r, int fromStation) {
    if (!r.recording) return;
    if (r.groupCount >= ReplayRun::kMaxStations) return;
    ReplayRun::ReplayGroup& g = r.groups[r.groupCount];
    g.startFrame = r.groupCount > 0
                       ? r.groups[r.groupCount - 1].endFrame
                       : 0;
    g.endFrame = (fromStation > 0 && fromStation < ReplayRun::kMaxStations &&
                  r.arrivalFrames[fromStation] > 0)
                     ? r.arrivalFrames[fromStation]
                     : r.frameCount;
    g.fromStation = fromStation;
    if (g.endFrame > g.startFrame) ++r.groupCount;
}

// ── Recording ──
inline void replayBeginRecording(ReplayRun& r, int diagramId, int notch0,
                                 int brake0) {
    r.reset();
    r.recording = true;
    r.diagramId = diagramId;
    r.notch0 = notch0;
    r.brake0 = brake0;
}

inline void replayRecordFrame(ReplayRun& r, int notch, int brake) {
    if (!r.recording) return;
    if (r.frameCount >= ReplayRun::kMaxFrames) {
        r.recording = false;      // buffer full: recording stops (6000-frame cap)
        return;
    }
    r.notchRec[static_cast<size_t>(r.frameCount)] =
        static_cast<uint8_t>(notch < 0 ? 0 : (notch > 255 ? 255 : notch));
    r.brakeRec[static_cast<size_t>(r.frameCount)] =
        static_cast<uint8_t>(brake < 0 ? 0 : (brake > 255 ? 255 : brake));
    ++r.frameCount;
}

inline void replayStopRecording(ReplayRun& r) {  // entryReplay(0): finalize
    r.recording = false;
}

inline bool replayHasRecording(const ReplayRun& r) {
    return r.diagramId >= 0 && r.frameCount > 0;
}

// ── Playback ──
// fromStation: resume at the recorded control state from that stop (G9:
// the exact group matching the seal; falls back to the arrivalFrames stamp,
// then the run start).
inline void replayBeginPlayback(ReplayRun& r, int fromStation) {
    r.playing = true;
    r.playFrame = 0;
    r.playEnd = 0;
    for (int g = 0; g < r.groupCount; ++g) {
        if (r.groups[g].fromStation == fromStation) {
            r.playFrame = r.groups[g].startFrame;
            r.playEnd = r.groups[g].endFrame;
            return;
        }
    }
    if (fromStation > 0 && fromStation < ReplayRun::kMaxStations &&
        r.arrivalFrames[fromStation] > 0 &&
        r.arrivalFrames[fromStation] < r.frameCount) {
        r.playFrame = r.arrivalFrames[fromStation];
    }
}

// Injects one recorded frame into the live control state. Returns false
// when the buffer (or the selected group) is exhausted — the run's own
// arrival logic completes the journey (the recording ends parked at the
// final platform).
inline bool replayInjectFrame(ReplayRun& r, int& notch, int& brake) {
    if (!r.playing) return true;
    const int end = r.playEnd > 0 ? r.playEnd : r.frameCount;
    if (r.playFrame >= end) {
        r.playing = false;
        return false;
    }
    notch = r.notchRec[static_cast<size_t>(r.playFrame)];
    brake = r.brakeRec[static_cast<size_t>(r.playFrame)];
    ++r.playFrame;
    return true;
}

}  // namespace dgf
