// kanko.h - the conductor announcement ("kanko") queue and the PlayKanko_* wrappers of the original (gm_kanko.cpp / gm_kankosub.cpp).
//
// Ports (Ghidra and Binary Ninja pseudo-C read side by side for every function; the dual reads are in
// local/research/audio_inventory_2026-10-21.md):
//   InitKankoPlayLst 0x1df010, InitKankoFlg 0x1de878, stopKanko 0x1df22c, EntryKankoList 0x1df054, KankoMan 0x1df120,
//   PlayKanko 0x1de88c, PlayKanko_Etc 0x1deffc, PlayKanko_StationStart 0x1de8a0, PlayKanko_StartSignal 0x1de984, PlayKanko_HeisokuSignal 0x1de9a0,
//   PlayKanko_JonaiSignal 0x1de9f4, PlayKanko_Station 0x1deafc, PlayKanko_StationMini 0x1deca8, PlayKanko_Atc 0x1ded1c, PlayKanko_SpeedLimit 0x1ded30,
//   PlayKanko_LongStop 0x1def98, PlayKanko_LongStopNoPro 0x1defb8, PlayKanko_LateStation 0x1defdc.
//
// The queue (5 slots of 10 PCM_PLAYLIST entries {int32 code, int16 gap, int16 type} at kanko_lst 0x6d5ec0, 400 bytes): EntryKankoList copies a playlist
// (up to 9 entries, terminator -1) into the first free slot; slot 0 is the active one. KankoMan (once per frame, commonMapFunc) plays the entry
// kanko_playlst points at with DriverPlay(code) (the SE path with the driver volume, optiondata +0x28), waits for the voice to end (SeManTask sets
// kanko_endflag through the voice's owner pointer), waits the entry's gap, and moves on; at the terminator the slots rotate down by one.
// The codes are SE codes of bank 2 (the line's kanko bank): DALPlaySound plays Se2<driver letter><code - 0..182> / <code + 100 * line for code >= 0xb7>
// ("Se2A179.asn" on the Yamanote line), NOT Voice%04d.asn. Code -2 = no sound for the entry (only its gap), -1 ends the list.
//
// The wrappers fill function-local static playlists (initial contents from the ELF: sound/kanko_tbl.h) and enqueue them. Included at the end of
// native_ports.h (after seman.h / kankyo.h / se_voice.h's helpers).
#pragma once
#include <cstdint>
#include <cstring>
#include "kanko_tbl.h"
#include "seman.h"

namespace dgf {
namespace kanko {

using tbl::KankoEntry;
constexpr int kSlots = 5;        // kanko_lst + 4 secondary slots (0x6d5f10, 0x6d5f60, 0x6d5fb0, 0x6d6000)
constexpr int kSlotEntries = 10; // 0x50 bytes per slot

struct State {
    KankoEntry lst[kSlots][kSlotEntries];   // kanko_lst @0x6d5ec0 (400 bytes; zero until InitKankoPlayLst)
    int playIdx = -1;                       // kanko_playlst: the entry index inside slot 0 (-1 = null)
    int gapTime = 0;                        // GapTime
    int playSE = 0;                         // KankoPlaySE
    int seChannel = -1;                     // KankoSE_Channel
    int endflag = 0;                        // kanko_endflag
    int stopFlg = 0;                        // KankoStopFlg 0x6d5e30
    int lateFlg = 0;                        // KankoLateFlg 0x6d5e34
    // the function-local static playlists (gm_kanko.cpp), initial contents as in the ELF
    KankoEntry kandat[20], stationStart[7], startSignal[2], heisoku[3], atc[2], speedLimit[2], longStop[3], longStopNoPro[2], lateStation[3],
        jonai[6], station[8], stationMini[3];
    State() {
        std::memset(lst, 0, sizeof lst);
        std::memcpy(kandat, tbl::kKandatInit, sizeof kandat);
        std::memcpy(stationStart, tbl::kStationStartInit, sizeof stationStart);
        std::memcpy(startSignal, tbl::kStartSignalInit, sizeof startSignal);
        std::memcpy(heisoku, tbl::kHeisokuSignalInit, sizeof heisoku);
        std::memcpy(atc, tbl::kAtcInit, sizeof atc);
        std::memcpy(speedLimit, tbl::kSpeedLimitInit, sizeof speedLimit);
        std::memcpy(longStop, tbl::kLongStopInit, sizeof longStop);
        std::memcpy(longStopNoPro, tbl::kLongStopNoProInit, sizeof longStopNoPro);
        std::memcpy(lateStation, tbl::kLateStationInit, sizeof lateStation);
        std::memcpy(jonai, tbl::kJonaiSignalInit, sizeof jonai);
        std::memcpy(station, tbl::kStationInit, sizeof station);
        std::memcpy(stationMini, tbl::kStationMiniInit, sizeof stationMini);
    }
};
inline State& st() { static State s; return s; }

// DriverPlay 0x2018d8: se_playSeVol(code, optiondata driverSfxVolume) = the claimed channel (-1 = none). Bound by native_ports.h.
inline int driverPlay(int code);

// InitKankoPlayLst 0x1df010 (and stopKanko 0x1df22c after its key-off): the queue is cleared, slot codes -1.
inline void initPlayLst() {
    State& k = st();
    std::memset(k.lst, 0, sizeof k.lst);
    for (int i = 0; i < kSlots; ++i) k.lst[i][0].code = -1;
    k.seChannel = -1;
    k.playIdx = -1;
    k.playSE = 0;
    k.gapTime = 0;
    k.endflag = 0;
}
// InitKankoFlg 0x1de878 (called by initMapStationStop 0x1e7630)
inline void initFlg() {
    st().stopFlg = 0;
    st().lateFlg = 0;
    initPlayLst();
}
// stopKanko 0x1df22c (goFuncIn, endMapStation, initPause)
inline void stop() {
    if (st().seChannel != -1) seman::voiceKeyOff(st().seChannel);
    initPlayLst();
}

// EntryKankoList 0x1df054
inline void entry(const KankoEntry* list) {
    State& k = st();
    if (list[0].code == -1) return;
    int n = 0;                                  // entries before the terminator
    while (list[n].code != -1) ++n;
    int copy = n + 1;                           // the terminator is copied too
    if (copy > 9) copy = 9;
    if (k.lst[0][0].code == -1) {               // slot 0 free: start playing at once
        std::memcpy(k.lst[0], list, static_cast<size_t>(copy) * sizeof(KankoEntry));
        k.playIdx = 0;
        k.gapTime = *reinterpret_cast<const uint32_t*>(&k.lst[0][0].gap);   // GapTime = *(u32*)(kanko_lst + 4): gap | type << 16
        if (list[0].code != -2) {
            k.playSE = 1;
            k.seChannel = driverPlay(k.lst[0][0].code);
        }
        if (k.seChannel == -1) return;
        k.endflag = 0;
        seman::setVoiceOwner(k.seChannel, &k.endflag);
        return;
    }
    for (int i = 1; i < kSlots; ++i) {          // first free secondary slot (code == -1), else the list is dropped
        if (k.lst[i][0].code == -1) {
            std::memcpy(k.lst[i], list, static_cast<size_t>(copy) * sizeof(KankoEntry));
            return;
        }
    }
}

// KankoMan 0x1df120: once per frame
inline void man() {
    State& k = st();
    if (k.lst[0][0].code == -1) return;
    if (k.playSE == 1) {
        if (k.seChannel == -1) {                // the claim failed earlier: try again
            k.seChannel = driverPlay(k.lst[0][k.playIdx].code);
            if (k.seChannel == -1) return;
            k.endflag = 0;
            seman::setVoiceOwner(k.seChannel, &k.endflag);
            return;
        }
        if (k.endflag == 0) return;             // the voice is still playing
        k.playSE = 0;
        k.seChannel = -1;
    }
    // the gap after the entry: GapTime counts down, 0 or less (or reaching 0) moves on
    if (k.gapTime >= 1) {
        --k.gapTime;
        if (k.gapTime != 0) return;
    }
    ++k.playIdx;
    int code = k.lst[0][k.playIdx].code;
    if (code == -1) {                           // end of the active list: the queue rotates down by one slot
        for (int i = 0; i + 1 < kSlots; ++i) std::memcpy(k.lst[i], k.lst[i + 1], sizeof k.lst[i]);
        std::memset(k.lst[kSlots - 1], 0, sizeof k.lst[kSlots - 1]);
        k.lst[kSlots - 1][0].code = -1;
        if (k.lst[0][0].code == -1) {
            k.playIdx = -1;
            k.playSE = 0;
            return;
        }
        k.playIdx = 0;
        code = k.lst[0][0].code;
    }
    k.playSE = 1;
    k.seChannel = driverPlay(code);
    k.gapTime = k.lst[0][k.playIdx].gap;
    if (k.seChannel != -1) {
        k.endflag = 0;
        seman::setVoiceOwner(k.seChannel, &k.endflag);
    }
}

// ── the wrappers ─────────────────────────────────────────────────────────────────────────────────────────────

// PlayKanko 0x1de88c (dead in the original: no callers) / PlayKanko_Etc 0x1deffc: EntryKankoList(&kandat[i * 0x28]).
inline void playEtc(int i) {
    if (i >= 0 && i < 4) entry(st().kandat + i * 5);
}

// PlayKanko_StartSignal 0x1de984: kanko = arg + 0x7d2 (the start signal aspect), none for aspect 4.
inline void startSignal(int aspect) {
    if (aspect == 4) return;
    st().startSignal[0].code = aspect + 0x7d2;
    entry(st().startSignal);
}

// PlayKanko_Atc 0x1ded1c
inline void atc(int code) {
    st().atc[0].code = code;
    entry(st().atc);
}

// PlayKanko_SpeedLimit 0x1ded30: the announcement of a speed limit sign (arg 0x22/0x23, 0x35..0x4e; 0x4e skips 0x81c)
inline void speedLimit(int sign) {
    int code;
    if (sign == 0x22) code = 0x81e;
    else if (sign == 0x23) code = 0x81f;
    else if (sign >= 0x35 && sign <= 0x4d) code = 0x803 + (sign - 0x35);
    else if (sign == 0x4e) code = 0x81d;
    else return;
    st().speedLimit[0].code = code;
    entry(st().speedLimit);
}

// PlayKanko_LongStop 0x1def98 / LongStopNoPro 0x1defb8 / LateStation 0x1defdc
inline void longStop() {
    State& k = st();
    if (!k.stopFlg) {
        entry(k.longStop);
        k.stopFlg = 1;
    }
}
inline void longStopNoPro() {
    State& k = st();
    if (k.stopFlg != 1) return;
    entry(k.longStopNoPro);
    k.stopFlg = 0;
}
inline void lateStation() {
    State& k = st();
    if (!k.lateFlg) {
        entry(k.lateStation);
        k.lateFlg = 1;
    }
}

// PlayKanko_HeisokuSignal 0x1de9a0 (Ghidra's form): arg1 < 0x14: [0] = arg1 + 0x7d9, [1] = sigSeNo[arg2], terminator at 2; otherwise [0] = sigSeNo[arg2],
// terminator at 1 (entry 0's previous code is kept as the "else" operand and then overwritten).
inline void heisokuSignal(int a, int b) {
    State& k = st();
    int term;
    if (a < 0x14) {
        k.heisoku[0].code = a + 0x7d9;
        k.heisoku[1].code = tbl::kSigSeNo[b];
        term = 2;
    } else {
        k.heisoku[0].code = tbl::kSigSeNo[b];
        term = 1;
    }
    k.heisoku[term].code = -1;
    entry(k.heisoku);
}

// The code of the announcement of a station name: schedule[stationIndex + rowOffset] station lookup key + 0x887 (the key is the word at +0 of the
// 0x28-byte schedule row; the port keeps the keys per stop in runStopKeys). -1 (the list is dropped) when the row does not exist.
inline int stationNameCode(int rowOffset);
inline int driverPlayImpl(int code);
inline int startTimeSec(int row);      // GetStartTime 0x2135d5 of a schedule row
inline int currentTimeSec();           // getTimeStatus()[0]
inline int lineIndex();                // getDiaStatus()[0] (data_6d3630): 0 = the ATC line
inline int atcLimitKanko();            // getAtcLimitKanko 0x1bb020: kanko_no[atcSign]
inline int startSignalColor();         // getStartSignalColor 0x1bcf94
inline int startSignalType();          // getStartSignalType 0x1bcfbc
inline int stationStopSelector();      // the event selector of trStGetMainStationStopEvent(stationStatus +0x20), -1 when unavailable
inline int stationStopFlag();          // getStationStop(stationStatus +0x1c)
inline int gameModeNow();              // getGameMode()

// PlayKanko_Station 0x1deafc (isNext, timeOffsetSeconds, mode): "<station> <now|next> <N minutes M seconds> <early|late>"
inline void stationCode(int nameCode, int isNext, int offset, int mode) {
    State& k = st();
    KankoEntry* e = k.station;
    int term;
    e[0].code = nameCode;                // schedule row (current station + isNext)
    e[1].code = isNext ? 0x801 : 0x800;
    if (mode == 0) {
        term = 3;
        e[2].code = isNext ? 0x880 : 0x87d;
    } else {
        if (offset < 0) offset = -offset;
        int idxWord;   // entry that receives the early / late word
        if (offset >= 0x168) {
            idxWord = 2;
            term = 3;
        } else {
            int minutes;
            if (offset < 0x3c) {
                idxWord = 2;
                term = 3;
            } else {
                idxWord = 3;
                term = 4;
                e[2].code = offset / 0x3c + 0x875;   // N minutes
            }
            minutes = offset % 0x3c;
            if (minutes != 0) {                        // M seconds before the early / late word
                // the seconds word goes where the early/late word would have gone; the early/late word moves one entry on
                const int secIdx = idxWord;
                e[secIdx].code = minutes + 0x83a;
                idxWord = term;
                term = term + 1;
            }
        }
        if (isNext) e[idxWord].code = mode == 1 ? 0x882 : 0x881;
        else e[idxWord].code = mode == 1 ? 0x87f : 0x87e;
    }
    e[term].code = -1;
    entry(e);
}
inline void station(int isNext, int offset, int mode) { stationCode(stationNameCode(isNext ? 1 : 0), isNext, offset, mode); }

// PlayKanko_StationMini 0x1deca8: "<station> <now|next>"
inline void stationMiniCode(int nameCode, int isNext) {
    State& k = st();
    k.stationMini[0].code = nameCode;
    k.stationMini[1].code = isNext ? 0x801 : 0x800;
    k.stationMini[2].code = -1;
    entry(k.stationMini);
}
inline void stationMini(int isNext) { stationMiniCode(stationNameCode(isNext ? 1 : 0), isNext); }
// judgePassStationTime 0x1c65cc: the announcement of the station just passed. The original reads the schedule row of the current station
// (stationStatus +8), which InitTimeCtl(0) sees AFTER trStThroughMainStation stepped it onto the passed station; the port's `stops` list holds
// the stopping stations only, so the passed station's key comes from the authored sequence.
//   mode -2: the conductor form PlayKanko_StationMini(0); otherwise PlayKanko_Station(0, diff, mode) (mode 0 inside the band, -1 early / 1 late outside).
inline void passStation(int stationKey, int diff, int mode) {
    if (mode == -2) stationMiniCode(stationKey + 0x887, 0);
    else stationCode(stationKey + 0x887, 0, diff, mode);
}


// PlayKanko_JonaiSignal 0x1de9f4 (kind, aspect): "<in-station signal tone> <aspect> [<next station> <next> [<stop-type word>]]"
inline void jonaiSignal(int kind, int aspect) {
    State& k = st();
    KankoEntry* e = k.jonai;
    const int stop = stationStopFlag();
    e[0].code = kind == 1 ? 0x7d7 : kind == 2 ? 0x7d8 : 0x7d6;
    e[1].code = tbl::kSigSeNo[aspect];
    if (kind == 2) {                       // the two-entry form: tone + aspect
        gameModeNow();
        e[2].code = -1;
        entry(e);
        return;
    }
    const int mode = gameModeNow();
    if (stop != 0 && kind != 3 && static_cast<unsigned>(mode - 2) > 1u) {
        const int sel = stationStopSelector() - 3;
        e[2].code = stationNameCode(1);
        e[3].code = 0x801;
        if (static_cast<unsigned>(sel) < 0x14u) {
            const int word = tbl::kCswtch1064[sel];
            if (word != -1) {
                e[5].code = -1;
                e[4].code = word;
                entry(e);
                return;
            }
        }
        e[4].code = -1;
    } else {
        e[2].code = -1;
    }
    entry(e);
}

// PlayKanko_StationStart 0x1de8a0: "[long-stop prefix] <start signal / ATC limit> <station> <on time | late>"
inline void stationStart() {
    State& k = st();
    const int row = 0;
    if (lineIndex() == 0) {
        k.stationStart[1].code = atcLimitKanko();
    } else {
        const int color = startSignalColor();
        if (color == 4) {
            k.stationStart[1].code = 0x7ed;
        } else {
            const int type = startSignalType();
            if (type == -1 || type != 1) k.stationStart[1].code = color + 0x7d2;
            else k.stationStart[1].code = tbl::kSigSeNo[color];
        }
    }
    k.stationStart[2].code = stationNameCode(row);
    const int start = startTimeSec(-1);    // the current row's GetStartTime
    k.stationStart[4].code = -1;
    k.stationStart[3].code = static_cast<unsigned>((currentTimeSec() - start) + 5) < 0xbu ? 0x87b : 0x802;
    if (k.stopFlg != 0) {
        entry(k.stationStart);
        k.stopFlg = 0;
        return;
    }
    entry(k.stationStart + 1);
}

}  // namespace kanko

// ── bindings to the port's session data ───────────────────────────────────────────────────────────────────────

inline int kanko::driverPlayImpl(int code) {
    auto* s = nativeGameSession();
    return s ? se_playSeVol(code, static_cast<int>(s->save.options.driverSfxVolume)) : -1;   // DriverPlay 0x2018d8
}
inline int kanko::driverPlay(int code) { return driverPlayImpl(code); }
inline int kanko::stationNameCode(int rowOffset) {
    auto* s = nativeGameSession();
    if (!s) return -1;
    const int idx = s->stationIndex + rowOffset;
    if (idx < 0 || idx >= static_cast<int>(s->runStopKeys.size())) return -1;
    return s->runStopKeys[static_cast<size_t>(idx)] + 0x887;
}
inline int kanko::startTimeSec(int row) {
    auto* s = nativeGameSession();
    if (!s) return 0;
    const int idx = row < 0 ? s->stationIndex : row;
    return (idx >= 0 && idx < static_cast<int>(s->runStopDepart.size())) ? s->runStopDepart[static_cast<size_t>(idx)] : 0;
}
inline int kanko::currentTimeSec() { auto* s = nativeGameSession(); return s ? s->currentTime : 0; }
inline int kanko::lineIndex() { return seman::st().line; }
inline int kanko::atcLimitKanko() {
    auto* s = nativeGameSession();
    const int i = s ? s->atcSign : 0;
    return (i >= 0 && i < 9) ? tbl::kKankoNo[i] : 0;
}
inline int kanko::startSignalColor() { return getStartSignalColor(); }
inline int kanko::startSignalType() { return getStartSignalType(); }
inline int kanko::stationStopSelector() { return -1; }   // trStGetMainStationStopEvent's rail trigger selector: not bound in the port
inline int kanko::stationStopFlag() { return getStationStop(0); }
inline int kanko::gameModeNow() { return getGameMode(); }

// judgeArriveTime 0x1c6260, the announcement half (the score half is scoring.h's judgeArriveTimeBonusType): in conductor mode (2) the short form "<station>
// <now>"; otherwise, unless a stop-line penalty was taken (score_status +0xc0), "<station> <now> <on time | N minutes M seconds early / late>": the mode is 0
// inside the widest arrival-time band of the tier (judgeTbl +0xb4), -1 early / 1 late outside it. `timeDiff` = Time[0] - Time[1] (seconds, late positive).
inline void judgeArriveTimeSound(int timeDiff) {
    auto* s = nativeGameSession();
    if (!s) return;
    if (getGameMode() == 2) { kanko::stationMini(1); return; }
    if (s->score.stopOverrun != 0) return;
    const int profile = judgeProfile(s->diaStatus20);
    const JudgeTimingProfile* t = judgeTimingProfile(profile);
    if (!t || s->diaDiffTier < 0 || s->diaDiffTier >= 5) return;
    const int band = t->arrivalTimeBand[s->diaDiffTier][0];
    if (timeDiff > band || timeDiff < -band) kanko::station(1, timeDiff, timeDiff < 0 ? -1 : 1);
    else kanko::station(1, timeDiff, 0);
}

// The names native_ports.h forward-declares.
inline int getAtcLimitKanko() { return kanko::atcLimitKanko(); }
inline void InitKankoFlg() { kanko::initFlg(); }
inline void stopKanko() { kanko::stop(); }
inline void EntryKankoList(const void* list) { if (list) kanko::entry(static_cast<const kanko::KankoEntry*>(list)); }
inline void KankoMan() { kanko::man(); }
inline void PlayKanko(int i) { kanko::playEtc(i); }
inline void PlayKanko_Etc(int i) { kanko::playEtc(i); }
inline void PlayKanko_Atc(int code) { kanko::atc(code); }
inline void PlayKanko_StartSignal(int aspect) { kanko::startSignal(aspect); }
inline void PlayKanko_HeisokuSignal(int a, int b) { kanko::heisokuSignal(a, b); }
inline void PlayKanko_JonaiSignal(int kind, int aspect) { kanko::jonaiSignal(kind, aspect); }
inline void PlayKanko_Station(int isNext, int offset, int mode) { kanko::station(isNext, offset, mode); }
inline void PlayKanko_StationMini(int isNext) { kanko::stationMini(isNext); }
inline void PlayKanko_StationStart() { kanko::stationStart(); }
inline void PlayKanko_SpeedLimit(int sign) { kanko::speedLimit(sign); }
inline void PlayKanko_LongStop() { kanko::longStop(); }
inline void PlayKanko_LongStopNoPro() { kanko::longStopNoPro(); }
inline void PlayKanko_LateStation() { kanko::lateStation(); }
}  // namespace dgf
