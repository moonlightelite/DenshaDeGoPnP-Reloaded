// lecture_native.h — the ORIG lecture engine, byte-exact over the extracted
// lectdat table (lect_dat.h). Ported from the Ghidra decompilation of the dgf
// binary (2026-11-03):
//   __sub_entrymlecture  0x1c6e90  (entryLecture 0x1c7040 is a 1-byte thunk)
//   procLecture          0x1c70ec  (the per-frame 3-state display driver)
//   cancelLecture        0x1c7080  (the cancel/chain-advance)
//   checkLecturePcmPlay  0x1c70c0  (the departure poll: PCM state + PcmCheck)
//   checkLectureMode     0x1c70b5  (DAT_006d42bc getter)
// The ORIG globals map onto the GameState fields 1:1 (game_loop.h):
//   0x6d42b8 lectMinDisp   0x6d42bc lectState     0x6d42c0 lectDispCnt
//   0x6d42c4 lectBitIdx    0x6d42cc lectPcmState  0x6d42d0 lectPcmFrm
//   0x6d42d8 lectman       0x6d42dc lecTxmState   0x6d42e0 lectRec
// Wired consumers (this round): the FIRST-DEPARTURE door-close lecture —
// startMapFunc mode 8 (departure.h StationStartMode::ConductorDoor) arms
// entryLecture(0x70) and polls lectman == 0x87 && checkLecturePcmPlay; the
// chain 0x70..0x87 (18 records, each +0x48 chained to the next, voices
// 0x835..0x84c, record 0x87 ends the chain with +0x48 == -1) advances in the
// GameTask tail (game_loop.h drives nativeProcLecture every mainMap()-active
// frame, exactly the ORIG's single procLecture call at 0x1e7410). The other
// lecture families (the run-start 0x15 / the approach hints / the stop
// lectures) stay on the clean-room engine (lecture.h) until their record
// chains are wired — documented follow-up in UNRESOLVED_ITEMS.md.
//
// Record field map (kLectDat words; BLOCK_I_TUTORIAL.md §3, decompile-confirmed):
//   w0 id | w1 min_display_count | w2 cond_flags2 (vs 1 << game_status+0x338)
//   w3 cond_flags (vs the game-mode mask) | w4/w5 word_x/word_y
//   w6/w7 text_pos_x/y | w10 window_style | w11 text_ptr (.rodata 0x42xxxx)
//   w12 word_menu_cb | w14 pcm_voice_id (VoicePlay; -1 = none)
//   w15 pcm_timeout | w16 freeze_type (1 = GameConditionBk |= 2)
//   w17 min_count (-1 = always display) | w18 chained_lecture_id (-1 = end)
//   w19 display counter (the ORIG increments it in the record RAM)
#pragma once
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "lect_dat.h"
#include "lect_text.h"  // kLectTexts (the extracted .rodata record texts)

namespace dgf {

// The native_ports seams (fwd decls break the include cycle — the same
// pattern lecture.h uses; the inline definitions land later in every TU
// chain that includes native_ports.h).
inline void VoicePlay(int);
inline bool PcmCheck();
inline void cancelWordMenu();
inline bool checkCloseWordMenu();
inline void entryWM_drawF(void*, void*, void*, void*, void*, void*, void*);
inline void entryWM_XYZ(int, int, int);
inline void entryWM_wordPos(int, int);
inline void entryWM_wordSize(int, int, int, int);
inline void entryWM_linkWkSet(int, int);
inline void entryWordMenuOnce(char*);

// The record stride in words (kLectRecStride is bytes; the table is int32).
inline constexpr int kLectRecWords = kLectRecStride / 4;

// The ORIG's state-1 text copy: strcpy(local_118, *(char**)(rec+0x2c)). The
// port resolves the record's .rodata text pointer (kLectDat[rec*20+11])
// through the extracted table (lect_text.h — the raw Shift-JIS bytes with
// the engine's escape markup). Returns nullptr when the record has no text
// pointer or the pointer is not in the table; the caller's
// local_118[0] == '\0' law then drops the slot0 base-window arm (the ORIG's
// law, now live with the real texts).
inline const char* lectRecordText(int recIdx) {
    if (recIdx < 0 || recIdx >= kLectRecCount) return nullptr;
    const uint32_t addr =
        static_cast<uint32_t>(kLectDat[recIdx * kLectRecWords + 11]);
    if (addr == 0) return nullptr;
    return lectTextForAddr(addr);
}

// __sub_entrymlecture(int) 0x1c6e90. Starts (or chain-advances to) a lecture:
// finds the record with lecture_id == id, applies the entry filter, stamps the
// lecture globals, and plays the record's PCM voice.
inline void nativeEntryLecture(GameState& s, int lectureId) {
    // The entry mask (0x1c6ea4): game_status[0] == 1 (lecture game mode)
    // pins the cond_flags mask at 4; otherwise it is 1 << game_status+0x34c.
    const int modeMask = (static_cast<int>(s.gameMode) == 1)
        ? 4 : (1 << (s.gameStatusModeBit & 0xff));
    const int lectBit = s.gameStatusLectBit & 0xff;   // game_status+0x338
    // The record walk (0x1c6ee6): the lectdat ids are unique (lect_dat.h:
    // records 0..150 sequential), so the ORIG's same-id-run advance reduces
    // to: first record with the id, filter it, a filtered-out record ends
    // the walk with NO lecture started.
    int idx = -1;
    for (int i = 0; i < kLectRecCount; ++i) {
        if (kLectDat[i * kLectRecWords] == lectureId) { idx = i; break; }
    }
    if (idx < 0) return;
    const int32_t* rec = &kLectDat[idx * kLectRecWords];
    static const bool lectDbg = std::getenv("DGF_LECT_DBG") != nullptr;
    if (lectDbg) {
        std::fprintf(stderr,
                     "[lect] entry id=0x%02x modeMask=%d recCf=%d recCf2=%d "
                     "lectBit=%d minDisp=%d lectMinDisp=%d lecTxmState=%d "
                     "pcmState=%d -> ", lectureId, modeMask, rec[3], rec[2],
                     lectBit, rec[1], s.lectMinDisp, s.lecTxmState,
                     s.lectPcmState);
    }
    if ((modeMask & rec[3]) == 0) { if (lectDbg) std::fprintf(stderr, "REJECT cf\n"); return; }
    if (rec[1] < s.lectMinDisp) { if (lectDbg) std::fprintf(stderr, "REJECT mindisp\n"); return; }
    if ((rec[2] & (1 << lectBit)) == 0) { if (lectDbg) std::fprintf(stderr, "REJECT cf2\n"); return; }
    // The loaded gate (0x1c6f0c): DAT_006d42dc == 2 (the lecture TXM
    // resident; queueLecture 0x1c6f80 queues it at the route select and the
    // 0x1c6e71 callback stamps 2) or the 0x88..0x96 special ids. The port's
    // lectdat is compiled in and the lecture pages decode at boot
    // (main.cpp stamps lecTxmState = 2 there), so the gate reads the mirror.
    if (!(s.lecTxmState == 2 ||
          static_cast<unsigned>(lectureId - 0x88) < 0xf)) {
        if (lectDbg) std::fprintf(stderr, "REJECT txm\n");
        return;
    }
    if (lectDbg) std::fprintf(stderr, "OK voice=%d\n", rec[14]);
    if (s.lectPcmState != 0) { s.lectPcmState = 0; s.lectPcmFrm = 0; }
    s.lectMinDisp = rec[1];
    s.lectState = 1;
    s.lectDispCnt = 0;
    s.lectman = lectureId;
    s.lectBitIdx = lectBit;
    s.lectRec = const_cast<int32_t*>(rec);   // 0x6d42e0 (read-only in the engine)
    s.lectRecDisp = 0;               // the record's +0x4c table value (0)
    // The voice drive (0x1c6f8c): min_count < 0 (or max < min) arms the PCM.
    if (rec[17] < 0 || rec[19] < rec[17]) {
        s.lectPcmState = 0;
        if (rec[14] >= 0) {
            VoicePlay(rec[14]);              // 0x2018e8 VoicePlay
            s.lectPcmState = 1;              // DAT_006d42cc = 1
        }
    }
}

// cancelLecture() 0x1c7080. Ends the current lecture; a chained record
// (+0x48 != -1) starts the next one instead (the chain-advance mechanism the
// PCM path uses), otherwise the word menu closes and the state lands in 3
// (closing) for the word-menu teardown.
inline void nativeCancelLecture(GameState& s) {
    if (s.lectRec == nullptr) return;
    const int32_t* rec = static_cast<const int32_t*>(s.lectRec);
    const int next = rec[18];
    if (s.lectPcmState != 0) s.lectPcmFrm = 0;
    s.lectPcmState = 0;
    if (next != -1) { nativeEntryLecture(s, next); return; }
    cancelWordMenu();
    s.lectMinDisp = 0;
    if ((s.gameConditionBk & GameCond::PAUSE) != 0 && rec[16] == 1) {
        s.gameConditionBk &= ~GameCond::PAUSE;   // & 0xfffffffd
    }
    s.lectState = 3;
    s.lectDispCnt = 0;
}

// The shared close tail of procLecture state 2 (0x1c713c/0x1c715c): chain
// advance, else close the word menu and land in the closing state.
inline void nativeLectAdvanceOrClose(GameState& s) {
    if (s.lectPcmState != 0) { s.lectPcmState = 0; s.lectPcmFrm = 0; }
    const int32_t* rec = static_cast<const int32_t*>(s.lectRec);
    const int next = rec[18];
    if (next != -1) { nativeEntryLecture(s, next); return; }
    cancelWordMenu();
    // (-1 < GameCondition.GameCondition << 0x1e): the PAUSE bit CLEAR takes
    // the early path (no freeze clear); set falls through and clears the
    // freeze for freeze_type == 1 records.
    if ((s.gameConditionBk & GameCond::PAUSE) == 0) {
        s.lectMinDisp = 0; s.lectState = 3; s.lectDispCnt = 0; return;
    }
    if (rec[16] == 1) s.gameConditionBk &= ~GameCond::PAUSE;
    s.lectMinDisp = 0; s.lectState = 3; s.lectDispCnt = 0;
}

// procLecture() 0x1c70ec. One frame of the lecture display driver; the ORIG
// calls it once per GameTask frame (0x1e7410, both dispatch paths).
inline void nativeProcLecture(GameState& s) {
    if (s.lectState == 0) return;
    if (s.lectState == 3) {
        if (checkCloseWordMenu()) { s.lectState = 0; s.lectDispCnt = 0; }
        return;
    }
    const int32_t* rec = static_cast<const int32_t*>(s.lectRec);
    if (s.lectState == 1) {
        char text[260];
        text[0] = '\0';
        bool hasText = false;
        // The display gate (0x1c7114): min_count < 0 (or counter < min_count)
        // rebuilds the message; the ORIG increments the record's +0x4c counter
        // in the record RAM — the port keeps the shadow cell (lectRecDisp;
        // unobservable for the wired chain whose min_count is -1).
        if (rec[17] < 0 || s.lectRecDisp < rec[17]) {
            s.lectRecDisp += 1;
            if (const char* src = lectRecordText(
                    static_cast<int>(rec - kLectDat) / kLectRecWords)) {
                std::strncpy(text, src, sizeof(text) - 1);
                text[sizeof(text) - 1] = '\0';
            }
            hasText = text[0] != '\0';
            if (rec[16] == 1) s.gameConditionBk |= GameCond::PAUSE;  // |= 2
        }
        // The word-menu arm (0x1c7178): slot0 = _lect_basewindow (0x1c9cf5)
        // iff the message is non-empty (the ORIG's local_118[0] law; the
        // text now resolves through lect_text.h); slot3 = the record's
        // word_menu_cb. entryWM_linkWkSet carries the lecture ID (the
        // port's slot consumers resolve through kLectDat[id * 20]).
        const int id = s.lectman;
        entryWM_drawF(
            hasText ? reinterpret_cast<void*>(static_cast<uintptr_t>(0x1c9cf5))
                    : nullptr,
            nullptr, nullptr,
            reinterpret_cast<void*>(static_cast<uintptr_t>(
                static_cast<intptr_t>(rec[12]))),
            nullptr, nullptr, nullptr);
        entryWM_XYZ(rec[4], rec[5], 0x1e);
        entryWM_wordPos(rec[6], rec[7]);
        entryWM_wordSize(0x1000, 0x1000, 0x16, 0x1a);
        entryWM_linkWkSet(0, id);
        entryWordMenuOnce(text);
        s.lectDispCnt = 0;
        s.lectState = 2;
        return;
    }
    // State 2: the PCM wait (0x1c70ec state-2 block).
    s.lectDispCnt += 1;
    if (s.lectDispCnt > 3000) s.lectDispCnt = 3000;
    if (rec[15] == -1) return;
    // The X/Z skip (0x1c7032..0x1c7058): freeze_type == 1 records accept a
    // page advance after 30 frames while denkeyF[sel]+0x34 carries 0x60. That
    // word is df_just[sel] (DenCopyPadData 0x1b6048 / DenTouchJustState
    // 0x1b5f7c: `bufF+0x2c & ~copy_bufF+0x2c`), a ONE-TICK RISING EDGE of the
    // pad's X (0x20) / Z (0x40) buttons, not a level: a key held across the
    // whole chain gives one edge at its press and never skips a later page
    // (the cond6 capture held `space` from the first record: no skip), and a
    // page needs a fresh press after its 30-frame gate (latchLectSkipKey).
    // The ORIG's sel is game_status[0] == 3 ? (game_status[1] == 1) : 0; the
    // port's single-input model folds both variants onto one key word — the
    // lectSkipKey edge the sim loop latches from the X/Z keys, the same
    // mask-0x60 mapping the lecture-intro pages use.
    if (rec[16] == 1 && s.lectDispCnt > 0x1d && s.lectSkipKey) {
        if (s.lectRec == nullptr) return;
        nativeLectAdvanceOrClose(s);
        return;
    }
    if (s.lectPcmState == 1) {
        if (!PcmCheck()) return;             // 0x1a8e14: the voice still runs
        s.lectPcmFrm += 1;
        if (rec[15] <= s.lectPcmFrm) { nativeCancelLecture(s); }
        return;
    }
    // No PCM on this record: the fixed display wait, pcm_timeout + 299 frames.
    if (s.lectDispCnt <= rec[15] + 299) return;
    nativeLectAdvanceOrClose(s);
}

// The per-sim-frame latch of the page-skip word: df_just[sel] is the rising edge of the X / Z pad bits (one tick; the level of the previous sim frame is the detector).
// local/research/pcm_list_lag_2026-11-14.md section 5 (decompile of DenTouchJustState / ReadControl / ALPadImpUnix::ProcessDeviceImpl, Ghidra and Binary Ninja).
inline void latchLectSkipKey(GameState& s, bool down) {
    s.lectSkipKey = down && !s.lectSkipDown;
    s.lectSkipDown = down;
}

// checkLecturePcmPlay() 0x1c70c0. The departure poll (startMapFunc cases 5/7/8).
inline bool nativeCheckLecturePcmPlay(const GameState& s) {
    if (s.lectPcmState == 0) return true;
    if (s.lectPcmState != 1) return false;
    return PcmCheck();
}

// checkLectureMode() 0x1c70b5 — DAT_006d42bc.
inline int nativeCheckLectureMode(const GameState& s) { return s.lectState; }

}  // namespace dgf

// (native_ports.h's 0x1c6e91 __sub_entrymlecture seam stub stays a no-op: the
// byte-exact engine lives HERE and its one wired caller is departure.h's
// ConductorDoor case, which calls nativeEntryLecture directly.)
