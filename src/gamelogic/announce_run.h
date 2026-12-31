// announce_run.h - the in-run station announcements of the original: SetAnnounce 0x1e4538 arms them at every leg start, PlayAnnounce 0x1e46e4
// (commonMapFunc, once per game frame) plays them. Both decompilers agree on every branch (Ghidra `dgf`, Binary Ninja `dgf.bndb`).
//
// The authored table is anntbl (0x42c1d0, announce_trig.h): per line a chain of records {diagram, alt diagram, departure key, arrival key, class,
// distance, PCM playlist}. SetAnnounce picks, for the leg the train is about to run (schedule rows stationStatus+8 and +9), the first record of class
// 0 ("syupatu", the departure announcement) and the first of class 1 ("tochaku", the arrival announcement) whose diagram and station keys match
// (-1 = any key, diagram 100 = any, 99 = unused). PlayAnnounce plays the syupatu playlist when the train has run `distance` metres into the leg,
// and the tochaku playlist when the next station is closer than `distance` metres (but farther than 10 m), through VoicePlay2 (gamelogic/
// pcm_playlist.h); the announcement voice option (optiondata +0x20 == 1: off) silences both, except the departure announcement in a lecture.
// The conductor modes (2, 3) drive these announcements from their own challenge machine (ConductModeCheck, SetFastAnnounce / SetEndAnnouce,
// gamelogic/conductor.h): this port's PlayAnnounce does nothing there.
#pragma once
#include "announce_trig.h"
#include "pcm_playlist.h"

namespace dgf {

struct AnnounceArm {
    bool active = false;                // syupatu._0_4_ / tochaku._0_4_
    float threshold = 0.0f;             // syupatu._4_4_ / tochaku._4_4_ (metres)
    const AnnTrig* rec = nullptr;       // syupatu._8_4_ / tochaku._8_4_
};
struct AnnounceState {
    AnnounceArm syupatu, tochaku;
    float startDist = 0.0f;             // ann_startdist 0x6d6804: RunDist at the leg start
};
inline AnnounceState& announceState() { static AnnounceState a; return a; }

// 0x1e4538 SetAnnounce()
inline void SetAnnounce() {
    auto* s = nativeGameSession();
    if (!s) return;
    AnnounceState& A = announceState();
    A.syupatu = AnnounceArm{};
    A.tochaku = AnnounceArm{};
    A.startDist = s->train.runDist;                                   // ann_startdist = RunDist
    const int line = s->timeZonePolicy04;
    if (line < 0 || line > 3) return;
    const bool conductor = static_cast<unsigned>(getGameMode() - 2) < 2u;   // getGameMode() - 2 < 2
    const int diagram = s->menuFlow.diagramId;                        // diagram_global_index_00
    const int row = s->stationIndex;                                  // stationStatus +8
    const int rows = static_cast<int>(s->runStopKeys.size());
    const auto keyAt = [&](int i) { return (i >= 0 && i < rows) ? s->runStopKeys[static_cast<size_t>(i)] : -0x10000; };   // schedule[i].station_lookup_key_00
    bool tochakuFound = false;
    const AnnTrig* tab = kAnnTrig[line];
    for (int i = 0; i < kAnnTrigCount[line]; ++i) {
        const AnnTrig& r = tab[i];
        if (r.diagram == 99) continue;
        if (!(r.diagram == 100 || r.diagram == diagram || (r.alt != -1 && r.alt == diagram))) continue;
        if (!(r.depKey == -1 || r.depKey == keyAt(row))) continue;
        if (!(r.arrKey == -1 || r.arrKey == keyAt(row + 1))) continue;
        if (r.cls == 0) {
            if (!A.syupatu.active) {
                A.syupatu.active = true;
                A.syupatu.threshold = r.dist;
                A.syupatu.rec = &r;
                if (conductor) A.syupatu.threshold -= 50.0f;          // 0x42480000
            }
        } else {
            if (r.cls == 1 && !tochakuFound && row + 1 < rows) {      // schedule[stationStatus+9].schedule_mode_02 != -1: the row exists
                A.tochaku.active = true;
                A.tochaku.threshold = r.dist;
                A.tochaku.rec = &r;
                tochakuFound = true;
                if (conductor) {
                    A.tochaku.threshold += 100.0f;                    // 0x42c80000
                    if (!A.syupatu.active) continue;
                    break;
                }
            }
            if (!A.syupatu.active) continue;
        }
        if (tochakuFound) break;
    }
}

// 0x1e46e4 PlayAnnounce()
inline void PlayAnnounce() {
    auto* s = nativeGameSession();
    if (!s) return;
    if (static_cast<unsigned>(getGameMode() - 2) < 2u) return;        // the conductor modes: the challenge machine plays them
    AnnounceState& A = announceState();
    const bool voiceOff = s->save.options.voiceAnnounceDisabled == 1; // optiondata +0x20 == 1
    if (A.syupatu.active && A.syupatu.threshold < s->train.runDist - A.startDist) {
        if (!voiceOff || getGameMode() == 1) pcm::voicePlay2(AnnPlaylist{A.syupatu.rec->e, A.syupatu.rec->n});
        A.syupatu.active = false;
    }
    if (A.tochaku.active && 10.0f < s->distNext && s->distNext < A.tochaku.threshold) {
        if (!voiceOff) pcm::voicePlay2(AnnPlaylist{A.tochaku.rec->e, A.tochaku.rec->n});
        A.tochaku.active = false;
    }
}

}  // namespace dgf
