// pcm_playlist.h - the PCM playlist machine of the original (the station announcements), ported from the decompile of
// PcmPlayList 0x1a8f90, PcmMan 0x1a8e20, PcmStop 0x1a8db0, PcmCheckPlayList 0x1a913c and VoicePlay2 0x201928 (Ghidra and Binary Ninja read
// side by side). The data is src/gamelogic/announce_playlists.h (annsttbl 0x42c1e0, tools/extract_announce_playlists.py).
//
//   PcmPlayList(list):  _PcmPlayFileList = list; _PcmPlayFileListFlag = 1; _GapTime = list[0].gap; _PcmPlayFileListCallback = 0;
//                       start list[0] (code >= 0: _BgmEndFlag = 0, BgmRpcSt(0x50, file info), PlayPcmVoice(code): a code without a
//                       playable file returns 0 and sets _BgmEndFlag = 1 at once)
//   PcmMan() (once per game frame, PcmManTask 0x1ac148): if (!_PcmPlayFileList) return; if (!_BgmEndFlag) return;
//                       if (_GapTime > 0 && --_GapTime != 0) return;
//                       _GapTime = next entry's gap; advance; if that gap is negative (the terminator): _PcmPlayFileList = 0;
//                       _PcmPlayFileListFlag = 0 (+ the callback) else start the next entry
//   PcmStop(): BgmStop; ALVoice::Stop(PcmVoice); _PcmPlayFileList = 0; _PcmPlayFileListFlag = 0; _PcmPlayFileListCallback = 0;
//                       _GapTime = 0; _LastPcmCode = 0xffff; _BgmEndFlag = 1
//   PcmCheckPlayList(): return _PcmPlayFileListFlag
//
// _BgmEndFlag is set by the sound server when the voice has played to its end, in real time. The port drives the same machine in
// SIMULATION frames: the end flag falls when the voice's length in 60 Hz frames (decoded length of Voice%04d.asn, the `voiceFrames` seam)
// has elapsed, so the gate of the departure intro (CheckStartStationInt: PcmCheckPlayList() == 0) is deterministic whatever the lane's
// wall-clock speed or audio device is. The real audio of a voice is started through the `voiceStart` seam.
#pragma once
#include "announce_playlists.h"
#include <cstdint>
#include <cstdlib>

namespace dgf {
namespace pcm {

struct Hooks {
    int (*voiceFrames)(int code) = nullptr;    // length of Voice%04d.asn in frames at 60 Hz; <= 0 = no playable file
    void (*voiceStart)(int code) = nullptr;    // start the real audio of the voice
    void (*stopAudio)() = nullptr;             // ALVoice::Stop(PcmVoice) (PcmStop)
};
inline Hooks& hooks() {
    static Hooks h;
    return h;
}

struct State {
    const AnnPlayEntry* list = nullptr;   // _PcmPlayFileList (the entries; the terminator is implicit)
    int idx = 0;                          // the current entry
    int n = 0;                            // the number of entries
    int gap = 0;                          // _GapTime
    bool flag = false;                    // _PcmPlayFileListFlag
    bool endFlag = true;                  // _BgmEndFlag
    int remain = 0;                       // frames left of the playing voice
    int lastCode = 0xffff;                // _LastPcmCode
};
inline State& st() {
    static State s;
    return s;
}

inline void startEntry() {
    State& m = st();
    const int code = m.list[m.idx].code;
    m.lastCode = code;
    m.endFlag = false;
    const int frames = hooks().voiceFrames ? hooks().voiceFrames(code) : 0;
    if (frames <= 0) {   // PlayPcmVoice returned 0: _BgmEndFlag = 1
        m.endFlag = true;
        m.remain = 0;
        return;
    }
    m.remain = frames;
    if (hooks().voiceStart) hooks().voiceStart(code);
}

// PcmPlay 0x1a8ce8 (code): _LastPcmCode = code; _PcmPlayFileList = 0; _BgmEndFlag = 0; PlayPcmVoice(code) (0 = no playable file: _BgmEndFlag = 1);
// PcmWaitFunc (an updater) sets _BgmEndFlag when the voice has ended. VoicePlay 0x2018e8 and judgeStopLine 0x1c61ee reach it.
inline void playOne(int code) {
    State& m = st();
    m.list = nullptr;
    m.n = 0;
    m.idx = 0;
    m.lastCode = code;
    m.endFlag = false;
    const int frames = hooks().voiceFrames ? hooks().voiceFrames(code) : 0;
    if (frames <= 0) {
        m.endFlag = true;
        m.remain = 0;
        return;
    }
    m.remain = frames;
    if (hooks().voiceStart) hooks().voiceStart(code);
}

// PcmCheck 0x1a8e14: _BgmEndFlag
inline bool endFlag() { return st().endFlag; }

// PcmStop 0x1a8db0
inline void stop() {
    State& m = st();
    if (hooks().stopAudio) hooks().stopAudio();
    m.list = nullptr;
    m.n = 0;
    m.idx = 0;
    m.flag = false;
    m.gap = 0;
    m.lastCode = 0xffff;
    m.endFlag = true;
    m.remain = 0;
}

// VoicePlay2 0x201928 (PcmStop, then PcmPlayList 0x1a8f90)
inline void voicePlay2(const AnnPlaylist& pl) {
    stop();
    State& m = st();
    if (pl.n <= 0) return;
    m.list = pl.e;
    m.n = pl.n;
    m.idx = 0;
    m.flag = true;
    m.gap = pl.e[0].gap;
    startEntry();
}

// PcmCheckPlayList 0x1a913c
inline bool check() { return st().flag; }

// PcmMan 0x1a8e20: once per game frame
// The order inside one tick: PcmMan reads _BgmEndFlag as the PREVIOUS tick's PcmWaitFunc left it (an ALUpdater, run after PcmMan: the voice's end is detected by the updater, the list advance by PcmMan
// one tick later). Measured on the unpatched original, per tick (the frame gate with one update step per frame; the Chuo 13 hold r1 of the shim audit, 67 059 rows, and the conductor capture cond4 /
// cond6): the next entry of a playlist starts exactly 1 tick after the end flag rose (39 of 39 transitions; the chime 0x719 -> Voice1240 of the conductor departure: flag 1 at sys 4666, the new play at
// 4667), and _PcmPlayFileListFlag falls exactly 1 tick after the end flag of the last entry (13 of 13; Voice1240: flag 1 at sys 4670, list flag 0 at 4671). The port ran both in the same call (the
// next entry started on the tick the flag rose, the list flag fell with it). DEFAULT ON (2026-11-14), DGF_PCM_LIST_LAG=0 restores the old same-tick order. It was default off only because it moves the landing
// gate's autonomous Osaki sentinel frame (swap 150: 9cdab44d -> a320f71c; the HUD slide-in of the departure intro, x 43..243 / y 446..644, starts one tick later because the unattended Announce exit follows the list
// flag): that frame is not phase-matched to the original, so it cannot decide. The decision evidence (local/research/pcm_list_lag_2026-11-14.md): the Announce gate CheckStartStationInt 0x1d85e4 counts
// RouteDispCnt from the tick after the list flag fell (startMapFunc runs before PcmMan in the tick); the unpatched original's leg-3 panel (hold r1, a playlist during the panel, per tick) has the end flag at
// sMode-2 tick +130, the list flag fall +131 and the first RouteDispCnt count +132; the port replaying the same hold with the captured voice windows pinned (DGF_PCM_PLAYS) gives 130 / 131 / 132 with the lag
// and 130 / 130 / 131 without; the list flag falls of the departure chimes 0x719 / 0x709 (legs 1, 2) are on the original's tick with the lag and one tick early without (tests/pcm_playlist_test.cpp).
inline bool listLag() {
    static const bool on = [] { const char* e = std::getenv("DGF_PCM_LIST_LAG"); return e == nullptr || e[0] != '0'; }();
    return on;
}
inline void manList() {
    State& m = st();
    if (!m.list) return;
    if (!m.endFlag) return;
    if (m.gap > 0) {
        --m.gap;
        if (m.gap != 0) return;
    }
    ++m.idx;
    if (m.idx >= m.n) {   // the next entry's gap is the terminator's (negative): the list is over
        m.list = nullptr;
        m.flag = false;
        return;
    }
    m.gap = m.list[m.idx].gap;
    startEntry();
}
inline void man() {
    State& m = st();
    if (listLag()) manList();   // PcmMan first (the flag of the previous tick) ...
    if (!m.endFlag) {
        if (m.remain > 0 && --m.remain == 0) m.endFlag = true;   // ... then the sound server ends the voice (PcmWaitFunc)
    }
    if (!listLag()) manList();
}

}  // namespace pcm
}  // namespace dgf
