// seman.h - the SE voice layer of the original (SeMan) on the OpenAL mixer.
//
// Ports (Ghidra `dgf` and Binary Ninja `dgf.bndb` pseudo-C read for every function; the dual reads are quoted in
// local/research/audio_inventory_2026-10-21.md):
//   playSeG 0x20d5a0 / playSeLoopG 0x20d620 / playSe 0x20d69c / playSeLoop 0x20d70c   code -> (bank, slot), bank gate, channel claim
//   SeManKeyOnVP 0x20ca78 / SeManKeyOnVPloop 0x20cb34                                   the 24-voice pool (_VoiceStatus flags: bit 0 playing, bit 1 lock)
//   DALPlaySound 0x20ab60                                                              asset-name cascade, gain (L+R)/32768, pan (R-L)/(L+R)
//   SeManVoiceSetVolume 0x20cce8 / SeManVoiceSetPitch 0x20cd68 / SeManVoiceKeyOff 0x20ccb8 / SetVoiceStatusLock 0x20ce24 / stopSe 0x20d774
//   SeManTask 0x20bfa8 (the reaping part: a finished, unlocked voice is released and its owner flag is set)
//   queueSe 0x20d10c / queueSeB 0x20d058 / queueSeMemB 0x20d1c0 / setSeMem 0x20d2f0 / __mapse_sub 0x20ce80  the sound banks (sesys[8])
//   ReadDiaDecisionGameData 0x1eb860 (banks of a run) / MenuInit 0x1ef710 (bank 0 = se_com.dat in the menus)
//
// What a bank is here: the original loads a cddata/se/*.dat (a PS2-era VP_HEAD table + SPU wave bodies) as sesys[bank]; the Linux sound
// path never plays the .dat's waves (it plays the .asn named by DALPlaySound) and uses the table for two things only: the number of
// sounds (a code >= count is refused by playSeG) and the base pitch field (+8) that playEngineSe divides by. Both are read from the
// shipped .dat (DAT container: word 2 = head offset, word 3 = head size; a node is 16 bytes, the list ends at a node with size < 0;
// pitch = u16 at node +8, type = u16 at +0xa which the loader sets to 1/3).
//
// Host differences: the 64-bit port keeps no pointers in the voice table (the owner of a voice is a host pointer to an int, as in the
// original); the OpenAL calls are made through sdl2_audio.h's OpenALMixer (one source per pool voice), bound by audioMount().
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "../assets/allz.h"
#include "../assets/cd_file_table.h"
#include "../platform/sdl2_audio.h"
#include "se_train_tbl.h"

namespace dgf {
namespace seman {

constexpr int kPool = 24;    // _DALVoice[24] / _VoiceStatus[24] (SeManKeyOnVP scans 0..0x17)
constexpr int kBanks = 8;    // sesys[8] (initSe 0x20cf54 clears 8 banks)

// One sound bank (sesys[bank]): the VP_HEAD node table of a cddata/se/*.dat.
struct Bank {
    bool loaded = false;               // data_6ebf08[bank * 7] (the head pointer) != 0
    int fileId = -1;                   // FileNameData id the bank came from
    std::vector<int16_t> pitch;        // node +8 of every node before the size < 0 terminator; pitch.size() = sesys count (0x6ebf04)
};

struct State {
    OpenALMixer* mixer = nullptr;      // the ALVoice backend (null: headless, the pool bookkeeping still runs)
    std::string dataRoot;              // the Data root of the .asn files
    Bank bank[kBanks];
    uint8_t flags[kPool] = {};         // _VoiceStatus[ch].flags: bit 0 playing, bit 1 lock/hold
    int* owner[kPool] = {};            // _VoiceStatus[ch].owner: *owner = 1 when the voice ends (0x20bfa8)
    bool dal[kPool] = {};              // _DALVoice[ch] != 0: DALPlaySound found an asset
    int sechanBank[kPool];             // sechan[ch] = {bank, slot} (playSeG), -1 when free (stopSe)
    int sechanSlot[kPool];
    int engine = -1;                   // GetEngineType 0x1e1590: descriptor.engineType of the run's train (-1: outside a run)
    int soundState = 0;                // train_se_data_ptr_18 +0x08 (sound_state_word_08): startRunSe 0x1df554 copies it to gamese_lowerneeds+0x34
    int coupling = 0;                  // train_se_data_ptr_18 +0x0c (coupling_sound_enable_0c): startRunSe copies it to gamese_lowerneeds+0x30
    int line = 0;                      // gameStatus +0x338: the line index that selects driver[] ('A','B','D','E')
    State() { for (int i = 0; i < kPool; ++i) sechanBank[i] = sechanSlot[i] = -1; }
};
inline State& st() { static State s; return s; }

// The letters of DALPlaySound::driver (0x4307a8): the line's variant of the conductor / kanko sound set (Se2A000.. Yamanote,
// Se2B.. Chuo, Se2D.. Osaka, Se2E.. Tokaido). Entries 4..7 are NUL.
inline const char kDriverLetters[8] = {'A', 'B', 'D', 'E', 0, 0, 0, 0};

inline void bind(OpenALMixer* mixer, const std::string& dataRoot) {
    st().mixer = mixer;
    st().dataRoot = dataRoot;
}

inline void voiceKeyOff(int ch);

// ── sound banks ────────────────────────────────────────────────────────────────────────────────────────────
// Reads the VP_HEAD node table of the bank file (the loader __mapse_sub 0x20ce80 + the node count loop at its end). A missing or
// unreadable file leaves the bank unloaded: playSeG then returns -1 for the whole bank, as for an unloaded sesys row.
inline bool loadBank(int bankIdx, int fileId) {
    if (bankIdx < 0 || bankIdx >= kBanks) return false;
    // setSeMem 0x20d2f0: replacing a loaded bank first keys off every voice that was started from it
    if (st().bank[bankIdx].loaded)
        for (int ch = 0; ch < kPool; ++ch)
            if (st().sechanBank[ch] == bankIdx) voiceKeyOff(ch);
    Bank& b = st().bank[bankIdx];
    b.loaded = false;
    b.fileId = fileId;
    b.pitch.clear();
    const char* name = cdFileNameForId(fileId);
    if (!name) return false;
    // the table name verbatim, then lower-case (the extracted Data/cddata tree is lower-case), under the audio Data root
    const std::string root = st().dataRoot.empty() ? cdDataRoot() : st().dataRoot;
    std::string path = root + "/" + name;
    if (!cd_resolve_detail::fileExists(path)) path = root + "/" + cd_resolve_detail::toLower(name);
    if (!cd_resolve_detail::fileExists(path)) return false;
    std::vector<uint8_t> raw = cd_load_detail::readFile(path);
    if (raw.empty()) return false;
    std::vector<uint8_t> dat;
    try {
        dat = allzHeaderCheck(raw.data(), raw.size()) >= 0 ? allzDecompress(raw.data(), raw.size()) : raw;
    } catch (...) {
        return false;
    }
    if (dat.size() < 0x20 || std::memcmp(dat.data(), "DAT", 3) != 0) return false;
    uint32_t w[6];
    std::memcpy(w, dat.data(), sizeof w);                // magic, version, [2] head offset, [3] head size, [4] body offset, [5] body size
    const uint32_t headOff = w[2], headSize = w[3];
    for (uint32_t o = headOff; o + 16 <= dat.size() && o < headOff + headSize + 16; o += 16) {
        int32_t size;
        uint16_t pitch;
        std::memcpy(&size, &dat[o + 4], 4);
        if (size < 0) break;                              // the terminator node (size = -1)
        std::memcpy(&pitch, &dat[o + 8], 2);
        b.pitch.push_back(static_cast<int16_t>(pitch));
    }
    b.loaded = !b.pitch.empty();
    return b.loaded;
}

// MenuInit 0x1ef710: queueSeB(0, 0xb) = bank 0 := cddata/se/se_com.dat (the menu / title SE set, 21 sounds).
inline void enterMenu() {
    st().bank[0] = Bank{};
    loadBank(0, 0xb);
}

// A run of global diagram `diagram` (ReadDiaDecisionGameData 0x1eb860 + setSeMem 0x20d2f0 in chgMapTrain 0x1eca98 /
// SetDiaDecisionGameData 0x1eb8ac): bank 0 := the train's se_*.dat (descriptor.fileId, 0x6c when the record has none), bank 1 :=
// se_mem.dat (0x5b), bank 2 := the line's kanko bank (CSWTCH.4410[line]); GetEngineType := descriptor.engineType.
inline void beginRun(int diagram, int line) {
    int fileId = 0x6c;
    int engine = -1, soundState = 0, coupling = 0;
    if (diagram >= 0 && diagram < 78 && tbl::kDiagramSeTrain[diagram].fileId >= 0) {
        fileId = tbl::kDiagramSeTrain[diagram].fileId;
        engine = tbl::kDiagramSeTrain[diagram].engine;
        soundState = tbl::kDiagramSeTrain[diagram].soundState;
        coupling = tbl::kDiagramSeTrain[diagram].coupling;
    }
    loadBank(0, fileId);
    loadBank(1, 0x5b);
    if (line >= 0 && line < 4) loadBank(2, tbl::kKankoBankFile[line]);
    st().engine = engine;
    st().soundState = soundState;
    st().coupling = coupling;
    st().line = (line >= 0 && line < 4) ? line : 0;
}

// _getVPheadG(code)->+8 (sx.d): the base pitch field of the sound's VP_HEAD node; 0 when the bank / slot does not exist.
inline int vpPitch(int code) {
    const int bank = code / 1000, slot = code % 1000;
    if (code < 0 || bank >= kBanks) return 0;
    const Bank& b = st().bank[bank];
    return (b.loaded && slot < static_cast<int>(b.pitch.size())) ? b.pitch[static_cast<size_t>(slot)] : 0;
}

// ── DALPlaySound 0x20ab60 ─────────────────────────────────────────────────────────────────────────────────────
// The asset-name cascade (the first file that loads wins):
//   1. bank 0 and an engine type: "SeTrain%02d%03d.asn" (engine, code); code 100 (the horn) is remapped to engine 6 for the engine
//      types {5,7,8,0xb,0xd,0xe,0x11,0x12}
//   2. "Se%d%03d.asn" (bank, code)
//   3. "Se%d%c%03d.asn" (bank, driver[line], code + (code >= 0xb7 ? 100 * line : 0))
// then gain = (volL + volR) * 3.0519441e-5 and pan = (volR - volL) / (volL + volR) (0 when equal). `loop` is DALPlaySound's third
// argument (playSeLoopG passes true). Returns true when a sound was started on voice `ch`.
inline bool dalPlaySound(int ch, uint32_t bank, uint32_t code, bool loop, uint32_t volL, uint32_t volR) {
    State& s = st();
    if (!s.mixer) return false;
    char name[64];
    int engine = s.engine;
    const float gain = static_cast<float>(volL + volR) * 3.05194408e-05f;   // the float 0x38000200 (Ghidra prints 3.051944e-05)
    auto tryFile = [&](const char* n) { return s.mixer->voicePlayFile(ch, s.dataRoot + "/" + n, gain, loop); };
    bool ok = false;
    if (bank == 0 && engine != -1) {
        if (code == 100 && (engine == 5 || engine == 7 || engine == 8 || engine == 0xb || engine == 0xd || engine == 0xe || engine == 0x11 ||
                            engine == 0x12))
            engine = 6;
        std::snprintf(name, sizeof name, "SeTrain%02d%03u.asn", engine, code);
        ok = tryFile(name);
    }
    if (!ok) {
        std::snprintf(name, sizeof name, "Se%u%03u.asn", bank, code);
        ok = tryFile(name);
    }
    if (!ok) {
        const int line = s.line;
        const uint32_t add = code < 0xb7 ? 0u : static_cast<uint32_t>(100 * line);
        const char letter = (line >= 0 && line < 8) ? kDriverLetters[line] : 0;
        if (letter) {   // a NUL driver letter ends the name at "Se%d": no such file
            std::snprintf(name, sizeof name, "Se%u%c%03u.asn", bank, letter, code + add);
            ok = tryFile(name);
        }
    }
    if (!ok) return false;
    s.mixer->voiceSetPan(ch, volL == volR ? 0.0f : static_cast<float>(static_cast<int>(volR - volL)) / static_cast<float>(volL + volR));
    return true;
}

// ── the voice pool ─────────────────────────────────────────────────────────────────────────────────────────────
// SeManKeyOnVP / SeManKeyOnVPloop: the first voice with (flags & 3) == 0; DALPlaySound; _DALVoice[ch] = result; flags |= 1.
// A missing asset still claims the voice (DALPlaySound returns 0, the flag is set): SeManTask releases it on its next pass.
inline int keyOnVP(int bank, int slot, int volL, int volR, bool loop) {
    State& s = st();
    for (int ch = 0; ch < kPool; ++ch) {
        if ((s.flags[ch] & 3) != 0) continue;
        s.dal[ch] = dalPlaySound(ch, static_cast<uint32_t>(bank), static_cast<uint32_t>(slot), loop, static_cast<uint32_t>(volL),
                                 static_cast<uint32_t>(volR));
        s.flags[ch] |= 1;
        return ch;
    }
    return -1;
}

// playSeG 0x20d5a0 / playSeLoopG 0x20d620: code = bank * 1000 + slot. The bank must be loaded and the slot inside its node count.
inline int playSeBankSlot(int bank, int slot, int volL, int volR, bool loop) {
    State& s = st();
    if (bank < 0 || bank >= kBanks || slot < 0) return -1;
    const Bank& b = s.bank[bank];
    if (!b.loaded || slot >= static_cast<int>(b.pitch.size())) return -1;
    const int ch = keyOnVP(bank, slot, volL, volR, loop);
    if (ch < 0) return -1;
    // SeManVoiceSetPitch(ch, head[slot].pitch, -1): a base pitch with no divisor = AL_PITCH 1.0 (the voice starts at 1.0 already)
    s.sechanBank[ch] = bank;
    s.sechanSlot[ch] = slot;
    return ch;
}
inline int playSeG(int code, int volL, int volR) { return playSeBankSlot(code / 1000, code % 1000, volL, volR, false); }
inline int playSeLoopG(int code, int volL, int volR) { return playSeBankSlot(code / 1000, code % 1000, volL, volR, true); }
// playSe 0x20d69c / playSeLoop 0x20d70c: the (bank, slot) form (the fourth argument is unused by the original's callees).
inline int playSe(int bank, int slot, int volL, int volR) { return playSeBankSlot(bank, slot, volL, volR, false); }
inline int playSeLoop(int bank, int slot, int volL, int volR) { return playSeBankSlot(bank, slot, volL, volR, true); }

// SeManVoiceKeyOff 0x20ccb8: stop the voice, clear _DALVoice[ch], the whole flags byte and the owner.
inline void voiceKeyOff(int ch) {
    State& s = st();
    if (ch < 0 || ch >= kPool) return;   // the original's bound is `ch > 0x17` (unsigned) = return
    if (s.mixer) s.mixer->voiceStop(ch);
    s.dal[ch] = false;
    s.flags[ch] = 0;
    s.owner[ch] = nullptr;
}
// stopSe 0x20d774: sechan[ch] := -1, then SeManVoiceKeyOff.
inline void stopSe(int ch) {
    if (ch >= 0 && ch < kPool) st().sechanBank[ch] = st().sechanSlot[ch] = -1;
    voiceKeyOff(ch);
}
// SetVoiceStatusLock 0x20ce24: bit 1 of _VoiceStatus[ch].flags (the original prints an error for ch > 0x17 and returns).
inline void setVoiceStatusLock(int ch, bool lock) {
    if (ch < 0 || ch >= kPool) return;
    if (lock) st().flags[ch] |= 2; else st().flags[ch] &= 0xfd;
}
// setVoiceEndflag 0x20ce01: the owner flag a finished voice sets (SeManTask: `if (owner) *owner = 1`).
inline void setVoiceOwner(int ch, int* flag) {
    if (ch >= 0 && ch < kPool) st().owner[ch] = flag;
}

// SeManVoiceSetVolume 0x20cce8: gain = (L + R) * 3.0519441e-05 (2L when L == R), pan = (R - L) / (L + R) (0 when equal).
inline void voiceSetVolume(int ch, int volL, int volR) {
    State& s = st();
    if (ch < 0 || ch >= kPool || !s.mixer) return;
    float pan = 0.0f;
    float sum = static_cast<float>(volL << 1);
    if (volL != volR) {
        sum = static_cast<float>(volL + volR);
        pan = static_cast<float>(volR - volL) / sum;
    }
    s.mixer->voiceSetGain(ch, sum * 3.05194408e-05f);
    s.mixer->voiceSetPan(ch, pan);
}
// SeManVoiceSetPitch 0x20cd68: pitch = (base == -1) ? 1.0 : pitch / base  (arg3 is the divisor, -1 = none).
inline void voiceSetPitch(int ch, int pitch, int base) {
    State& s = st();
    if (ch < 0 || ch >= kPool || !s.mixer) return;
    s.mixer->voiceSetPitch(ch, base == -1 ? 1.0f : static_cast<float>(pitch) / static_cast<float>(base));
}
// SeManVoiceCheck 0x20b2d4: 1 when the channel is busy = not (neither playing nor locked): (flags & 3) != 0. It reads the flags only, not
// the ALVoice; a locked voice stays busy until stopSe. A channel past 0x17 prints an error and reports 0.
inline bool voiceCheck(int ch) {
    if (ch < 0 || ch >= kPool) return false;
    return (st().flags[ch] & 3) != 0;
}

// SeManTask 0x20bfa8, the reaping loop at its end: a voice that is playing (bit 0), not locked (bit 1 clear) and whose ALVoice is no
// longer playing is stopped, its owner flag set to 1, and its state cleared. Run once per simulation frame (the task's ttDelayTask(1)).
inline void task() {
    State& s = st();
    for (int ch = 0; ch < kPool; ++ch) {
        const bool playing = (s.flags[ch] & 1) != 0 && (s.flags[ch] & 2) == 0;
        if (!playing) continue;
        const bool alive = s.dal[ch] && (s.mixer ? s.mixer->voiceIsPlaying(ch) : true);
        if (alive) continue;
        if (s.owner[ch]) *s.owner[ch] = 1;
        if (s.mixer) s.mixer->voiceStop(ch);
        s.dal[ch] = false;
        s.flags[ch] = 0;
        s.owner[ch] = nullptr;
    }
}

// freeSeAll 0x20d505: for each of the 8 banks key off the voices started from it and free the bank (the run's teardown).
inline void freeAll() {
    for (int b = 0; b < kBanks; ++b) {
        for (int ch = 0; ch < kPool; ++ch)
            if (st().sechanBank[ch] == b) voiceKeyOff(ch);
        st().bank[b] = Bank{};
    }
}

}  // namespace seman

inline void semanFreeAll() { seman::freeAll(); }

// The names native_ports.h forward-declares (they are the original's global functions).
inline int playSeG(int code, int volL, int volR) { return seman::playSeG(code, volL, volR); }
inline int playSeLoopG(int code, int volL, int volR) { return seman::playSeLoopG(code, volL, volR); }
inline int playSe(int bank, int slot, int volL, int volR) { return seman::playSe(bank, slot, volL, volR); }
inline int playSeLoop(int bank, int slot, int volL, int volR) { return seman::playSeLoop(bank, slot, volL, volR); }
inline void stopSe(int ch) { seman::stopSe(ch); }
inline void SetVoiceStatusLock(int ch, bool lock) { seman::setVoiceStatusLock(ch, lock); }
inline void setVoiceEndflag(int ch, void* p) { seman::setVoiceOwner(ch, static_cast<int*>(p)); }
}  // namespace dgf
