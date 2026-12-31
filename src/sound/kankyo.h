// kankyo.h — byte-exact port of the station ambient ("kankyo") SE control.
//
// Original ARM (dgf): on_seKankyo @0x1e122c drives a positional platform-ambience
// sound. It operates on the 36-byte SeVoiceCtlBlock `gamese_ctlKankyo` @0x6d6340
// and resolves the per-station {code, volume} from the static kankyouTbl /
// segstatus tables. Both decompilers (Ghidra `dgf` + BinaryNinja `dgf.bndb`)
// agree on every call, argument, global, and branch; see
// local/research/audio_port_report.md for the full dual pseudo-C and the data
// table provenance.
//
// The data tables (segstatus + kankyou rows) live in kankyo_tbl.h (byte-exact,
// extracted from the ELF .data/.rodata). This header owns the control block,
// the interval-change pool, and the control functions. It is included at the
// END of gamelogic/native_ports.h (top-level, outside any namespace) so the
// helpers it calls into (getGameStatus, _getVPheadG, getHomeDir,
// earlyLatelyCheck, SetVoiceStatusLock, stopSe, playSeG/playSeLoopG) are always
// defined first, regardless of include order.
//
// 64-bit host: the original is 32-bit ARM (4-byte pointers). The control block
// mirrors the original's 36-byte layout on 32-bit; the single pointer field
// (intervalChg) is stored at host width (KankyoPtr, 4 on 32-bit / 8 on 64-bit,
// from graphics/ptr_width.h) so the source also builds for a 64-bit syntax
// check. The exact-size assert is therefore 32-bit-only (the MENU _choicemenu
// pattern).
#pragma once
#include <cstdint>
#include <type_traits>
#include "../graphics/ptr_width.h"   // dgf::kPtr (host pointer width)
#include "../gamelogic/game_loop.h"  // nativeGameSession, GameState
#include "../gamelogic/native_ports.h" // helpers (see header note)
#include "kankyo_tbl.h"             // dgf::tbl::kSegStatusRows / kKankyouRows

namespace dgf {

// Host-width pointer token for the control block's single pointer field (the
// original's 4-byte pointer slot). 4 on 32-bit, 8 on 64-bit (kPtr). Mirrors the
// MENU _choicemenu MenuPtr pattern.
using KankyoPtr = std::conditional<(kPtr == 4), uint32_t, uint64_t>::type;

// ── gamese_ctlKankyo (original global @0x6d6340, 36-byte SeVoiceCtlBlock) ──────
// Offsets verified against BN (data_6d6340..data_6d6360):
//   +0x00 channel (init -1) | +0x04 code | +0x08 priority (sx.d of vp+8)
//   +0x0c unk_0c            | +0x10 volA (target) | +0x14 volB (always 0 here)
//   +0x18 unk_18            | +0x1c intervalChg (SeIntervalChg*)
//   +0x20 unk_20
struct GameseCtlKankyo {
    int       channel     = -1;    // +0x00   SE channel (-1 = none)
    int       code        = 0;     // +0x04   getSeKankyou()[0]
    int       priority    = 0;     // +0x08   sx.d(_getVPheadG(code)+8): the VP_HEAD base pitch
    int       unk_0c      = 0;     // +0x0c   pitch target: controlGameSe steps the interval record's pitch toward it by 0x100 per frame
    int       volA        = 0;     // +0x10   volume target (getSeKankyou()[1], /10 if earlyLatelyCheck)
    int       volB        = 0;     // +0x14   current volume: controlGameSe steps it toward volA by unk_18 per frame
    int       unk_18      = 0;     // +0x18   volume step per frame
    KankyoPtr intervalChg = 0;     // +0x1c   SeIntervalChg* pool slot (host-width token)
    int       unk_20      = 0;     // +0x20   flag_0x20: 1 = the block's volume is not driven by volA (on_seHorn clears it)
};
// 36 bytes on 32-bit (the original layout). On 64-bit the kPtr-wide intervalChg
// grows the block; the exact-size assert is 32-bit-only (MENU _choicemenu pattern).
static_assert(kPtr == 4 ? (sizeof(GameseCtlKankyo) == 36) : true,
              "gamese_ctlKankyo must be 36 bytes on 32-bit (kPtr intervalChg grows it on 64-bit)");
using GameseCtl = GameseCtlKankyo;   // every gamese_lowerctl slot is the same 36-byte SeVoiceCtlBlock
// gamese_lowerctl @0x6d61d8: 15 blocks (controlGameSe's last loop walks them; r7_5 counts 1..0xf). Slot 5 fumikiri (0x6d628c), 6 horn
// (0x6d62b0), 7 ats (0x6d62d4), 10 kankyo (0x6d6340), 13 coupling (0x6d63ac); slots 3 / 4 are the left / right side-wind voices.
constexpr int kGameseSlots = 15;
constexpr int kSlotFumikiri = 5, kSlotHorn = 6, kSlotAts = 7, kSlotKankyo = 10, kSlotCoupling = 13;
inline GameseCtl* gameseLowerctl() { static GameseCtl g[kGameseSlots]; return g; }
inline GameseCtlKankyo& gameseCtlKankyo() { return gameseLowerctl()[kSlotKankyo]; }
// Reset the ambient control block (the original re-inits it on run reset; the
// port's session reset previously only cleared the scattered channel field).
inline void kankyoReset() { gameseCtlKankyo() = GameseCtlKankyo{}; gameseCtlKankyo().unk_18 = 0x200; }
// 0x1df494 initGameSe: memset(gamese_lowerctl, 0, 0x21c), then channel = -1 and unk_18 (the volume step per frame) = 0x200 in all 15 blocks.
inline void gameseResetBlocks() {
    for (int i = 0; i < kGameseSlots; ++i) {
        gameseLowerctl()[i] = GameseCtl{};
        gameseLowerctl()[i].unk_18 = 0x200;
    }
}

// ── SeIntervalChg pool (original se_intervalchg @0x6eaeb8, 20 slots x 0x54) ────
// Layout mirrors spec/structs/dgf_state_structs.h DGF_SeIntervalChg (84 bytes,
// all 32-bit words — identical size on 32- and 64-bit hosts).
struct SeIntervalChg {
    int channel;        // +0x00
    int code;           // +0x04
    int group;          // +0x08
    int baseGain;       // +0x0c
    int currentPitch;   // +0x10
    int currentVolL;    // +0x14
    int currentVolR;    // +0x18
    int pitchStart;     // +0x1c
    int volLStart;      // +0x20
    int volRStart;      // +0x24
    int pitchTarget;    // +0x28
    int volLTarget;     // +0x2c
    int volRTarget;     // +0x30
    int pitchElapsed;   // +0x34
    int pitchDuration;  // +0x38
    int volElapsed;     // +0x3c
    int volDuration;    // +0x40
    int appliedPitch;   // +0x44
    int appliedVolL;    // +0x48
    int appliedVolR;    // +0x4c
    int active;         // +0x50
};
static_assert(sizeof(SeIntervalChg) == 0x54, "interval-chg record must be 84 bytes");
inline SeIntervalChg* seIntervalChgPool() { static SeIntervalChg g[20]; return g; }

// 0x20a61c se_entryIntervalChg(channel, code, baseGain, curPitch, curVolL,
// curVolR, group) — claim a free pool slot; group>=0 is stored directly,
// group==-1 picks the least-populated bucket among 0..3. Returns the slot or
// nullptr when the pool is full.
inline SeIntervalChg* se_entryIntervalChg(int ch, int code, int baseGain, int curPitch,
                                          int curVolL, int curVolR, int group) {
    SeIntervalChg* p = seIntervalChgPool();
    while (p->active) {
        ++p;
        if (p == seIntervalChgPool() + 20) return nullptr;
    }
    p->channel      = ch;
    p->code         = code;
    p->currentPitch = curPitch;
    p->currentVolR  = curVolR;
    p->baseGain     = baseGain;
    p->currentVolL  = curVolL;
    p->active       = 1;
    if (group > -1) {
        p->group = group;
        return p;
    }
    int counts[4] = {0, 0, 0, 0};
    for (SeIntervalChg* q = seIntervalChgPool(); q != p; ++q)
        if (q->active) ++counts[q->group];
    int best = 0;
    for (int i = 1; i < 4; ++i)
        if (counts[i] < counts[best]) best = i;
    p->group = best;
    return p;
}
// 0x20a6d8 se_cancelIntervalChg — clear active + null the caller's slot handle.
// Port adaptation: the caller's handle is the KankyoPtr token field (not the
// original's SeIntervalChg**), so it takes the token by reference.
inline void se_cancelIntervalChg(KankyoPtr& tok) {
    SeIntervalChg* p = reinterpret_cast<SeIntervalChg*>(static_cast<uintptr_t>(tok));
    if (p) { p->active = 0; tok = 0; }
}

// 0x20ab2d _getSeStatus(code) — the segstatus {vol, loop} entry for a sound code.
// The original indexes the pointer array segstatus[code/1000] then (code%1000)*8.
// The table is writable in the original (.data): on_seHorn 0x1dffe4 stores 1 into the loop word of code 100. The port keeps a
// writable copy of the byte-exact rows; a code outside the table reads a zero entry (the original reads adjacent memory).
inline int32_t* _getSeStatus(int code) {
    static std::vector<int32_t> rows[6];
    static int32_t zero[2] = {0, 0};
    if (rows[0].empty())
        for (int b = 0; b < 6; ++b) rows[b].assign(tbl::kSegStatusRows[b], tbl::kSegStatusRows[b] + tbl::kSegStatusRowLen[b] * 2);
    const int bank = code / 1000, slot = code % 1000;
    if (code < 0 || bank >= 6 || slot >= tbl::kSegStatusRowLen[bank]) { zero[0] = zero[1] = 0; return zero; }
    return rows[bank].data() + slot * 2;   // 8 bytes = 2 ints
}

// 0x1e7158 getSeKankyou(station) — the {code, volA} ambient entry. BN (authoritative
// for the stride): row = kankyouTbl[*(int*)(gameStatus+0x338)]; idx = sx.d(*(int32*)
// (schedule_ptr_14 + station*0x28)); entry = row + idx*8. (Ghidra's "stride 5" is a
// decompiler artifact; getHomeDir's 0x28 stride confirms 40-byte records.)
inline const int32_t* getSeKankyou(int station) {
    auto* s = nativeGameSession();
    if (!s) return nullptr;
    // gameStatus + 0x338 is the line index (seman::State::line, set by ReadDiaDecisionGameData); the port's gameStatus0 is one int, so the
    // original's `*(int*)(getGameStatus() + 0x338)` has no counterpart in it.
    const int jt = seman::st().line;
    if (jt < 0 || jt > 3) return nullptr;
    int idx = -1;   // the schedule row's int16 at +0 = the station key; the port keeps the rows as parallel arrays (route_loader.h)
    if (station >= 0 && station < static_cast<int>(s->runStopKeys.size())) idx = s->runStopKeys[static_cast<size_t>(station)];
    else if (s->schedPtr14) idx = (int16_t)(*reinterpret_cast<int32_t*>(static_cast<char*>(s->schedPtr14) + station * 0x28));
    if (idx < 0 || idx >= tbl::kKankyouRowLen[jt]) return nullptr;  // original: unguarded
    return tbl::kKankyouRows[jt] + idx * 2;
}

// 0x20a9e8 se_playSeVolLR(code, volL, volR) — stereo segstatus-preserving playback.
// segvol = segstatus[code].vol (clamp 0x3fff); L = segvol*volL/0x3fff, R likewise;
// loop if segstatus[code].loop else one-shot. Returns the claimed channel.
inline int se_playSeVolLR(int code, int volL, int volR) {
    const int32_t* e = _getSeStatus(code);
    int segvol = e[0];
    if (segvol > 0x3ffe) segvol = 0x3fff;
    const int L = (segvol * volL) / 0x3fff;
    const int R = (segvol * volR) / 0x3fff;
    return e[1] != 0 ? playSeLoopG(code, L, R) : playSeG(code, L, R);
}

// 0x2018a1 MytrainPlayVolLR(code, volL, volR) — scales L/R by mytrainSfxVolume/0x3fff
// and delegates to se_playSeVolLR. (Ghidra mislabels it void; on_seKankyo uses its
// return as the channel.)
inline int MytrainPlayVolLR(int code, int volL, int volR) {
    const unsigned v =
        nativeGameSession() ? nativeGameSession()->save.options.mytrainSfxVolume : 0;
    return se_playSeVolLR(code, (int)((int)volL * (int)v) / 0x3fff,
                          (int)((int)volR * (int)v) / 0x3fff);
}

// 0x1e122c on_seKankyo(station) — start the positional ambient. Byte-exact against
// both decompilers (see report). volB is 0 here, so the channel claims at the
// segstatus-scaled 0 and the interval-change poller drives the level; SetVoice-
// StatusLock is called unconditionally (even for channel==-1), as in the original.
inline void on_seKankyo(int station) {
    auto& k = gameseCtlKankyo();
    if (k.channel != -1) return;
    const int32_t* e = getSeKankyou(station);
    if (!e) { audioLog().line("kankyo station=%d none (no schedule row)", station); return; }  // port guard: the original assumes a valid schedule/row
    audioLog().line("kankyo station=%d code=%d vol=%d", station, e[0], e[1]);
    k.code     = e[0];
    k.volA     = e[1];
    k.priority = seman::vpPitch(k.code);   // sx.d(*(_getVPheadG(code) + 8)): the VP_HEAD node's pitch field (sound/seman.h)
    k.unk_0c   = 0;
    k.volB     = 0;
    if (earlyLatelyCheck() == 1) k.volA /= 10;
    if (getHomeDir(station) == 1) {
        k.channel = MytrainPlayVolLR(k.code, k.volB, 0);
        if (k.channel != -1)
            k.intervalChg = static_cast<KankyoPtr>(
                reinterpret_cast<uintptr_t>(se_entryIntervalChg(k.channel, k.code, k.priority, 0, k.volB, 0, -1)));
    } else {
        k.channel = MytrainPlayVolLR(k.code, 0, k.volB);
        if (k.channel != -1)
            k.intervalChg = static_cast<KankyoPtr>(
                reinterpret_cast<uintptr_t>(se_entryIntervalChg(k.channel, k.code, k.priority, 0, 0, k.volB, -1)));
    }
    SetVoiceStatusLock(k.channel, true);
}

// 0x1e1334 fadeout_seKankyo() — request a mute (the per-frame tick consumes it).
inline void fadeout_seKankyo() {
    auto& k = gameseCtlKankyo();
    if (k.channel != -1) k.volA = 0;
}

// 0x1e134c off_seKankyo() — immediate teardown (zero callers in the original; the
// unwired counterpart of on_seKankyo/fadeout).
inline void off_seKankyo() {
    auto& k = gameseCtlKankyo();
    if (k.channel != -1) {
        se_cancelIntervalChg(k.intervalChg);
        SetVoiceStatusLock(k.channel, false);
        stopSe(k.channel);
        k.channel = -1;
    }
}

// ── the interval-change machinery (se_procIntervalChg 0x20a6e8 and its setters) ───────────────────────────────────
// Each pool slot (SeIntervalChg) mirrors one SE channel: controlGameSe's last loop writes the target pitch / volume into the slot,
// se_setChangeVolumeIC / se_setChangePitchIC start a timed ramp, and se_procIntervalChg (once per frame) advances the ramps and
// applies the slot's current values to the voice on the frames whose `group` equals `intcnt` (a counter 0..3: every slot is applied
// every fourth frame, the four groups spread the OpenAL calls). Both decompilers agree (Ghidra, Binary Ninja).
inline int& seIntcnt() { static int v = 0; return v; }

// 0x20a98c se_setVolume(code, vol, ch): out = min(segvol, 0x3fff) * vol / 0x3fff on both sides.
inline void se_setVolume(int code, int vol, int ch) {
    int segvol = _getSeStatus(code)[0];
    if (segvol > 0x3ffe) segvol = 0x3fff;
    const int out = (segvol * vol) / 0x3fff;
    seman::voiceSetVolume(ch, out, out);
}
// 0x20aa60 se_setVolumeLR(code, volL, volR, ch)
inline void se_setVolumeLR(int code, int volL, int volR, int ch) {
    int segvol = _getSeStatus(code)[0];
    if (segvol > 0x3ffe) segvol = 0x3fff;
    seman::voiceSetVolume(ch, (segvol * volL) / 0x3fff, (segvol * volR) / 0x3fff);
}
// 0x20a864 se_setChangeVolumeIC(ic, volL, volR, frames): a ramp from the current volumes to (volL, volR).
inline void se_setChangeVolumeIC(SeIntervalChg* ic, int volL, int volR, int frames) {
    ic->volLStart = ic->currentVolL;
    ic->volElapsed = 0;
    ic->volRStart = ic->currentVolR;
    ic->volLTarget = volL;
    ic->volRTarget = volR;
    ic->volDuration = frames;
}
// 0x20a87c se_setChangePitchIC(ic, pitch, frames)
inline void se_setChangePitchIC(SeIntervalChg* ic, int pitch, int frames) {
    ic->pitchElapsed = 0;
    ic->pitchTarget = pitch;
    ic->pitchDuration = frames;
    ic->pitchStart = ic->currentPitch;
}
// 0x20a6e8 se_procIntervalChg()
inline void se_procIntervalChg() {
    const int cnt = seIntcnt();
    SeIntervalChg* pool = seIntervalChgPool();
    for (int i = 0; i < 20; ++i) {
        SeIntervalChg& p = pool[i];
        if (!p.active) continue;
        if (p.pitchDuration) {                         // the pitch ramp: linear from pitchStart to pitchTarget
            const int el = p.pitchElapsed;
            p.currentPitch = (el * (p.pitchTarget - p.pitchStart)) / p.pitchDuration + p.pitchStart;
            p.pitchElapsed = el + 1;
            if (p.pitchDuration <= el + 1) { p.pitchElapsed = 0; p.pitchDuration = 0; }
        }
        if (p.volDuration) {                           // the volume ramp (L and R); it ends one step later than the pitch ramp
            const int el = p.volElapsed;
            p.currentVolL = (el * (p.volLTarget - p.volLStart)) / p.volDuration + p.volLStart;
            p.currentVolR = ((p.volRTarget - p.volRStart) * el) / p.volDuration + p.volRStart;
            p.volElapsed = el + 1;
            if (p.volDuration < el + 1) { p.volElapsed = 0; p.volDuration = 0; }
        }
        if (p.group != cnt) continue;                  // applied on this slot's frame only
        if (p.appliedPitch != p.currentPitch) {
            seman::voiceSetPitch(p.channel, p.currentPitch + p.baseGain, p.baseGain);
            p.appliedPitch = p.currentPitch;
        }
        const int l = p.currentVolL, r = p.currentVolR;
        if (p.appliedVolL == l) {
            if (p.appliedVolR == r) continue;
            p.appliedVolR = r;                          // only R changed
            se_setVolumeLR(p.code, 0, r, p.channel);
        } else {
            p.appliedVolL = l;
            if (p.appliedVolR != r) {                   // both changed: one level on both sides (the L value)
                p.appliedVolR = r;
                se_setVolume(p.code, l, p.channel);
            } else {
                se_setVolumeLR(p.code, l, 0, p.channel);   // only L changed
            }
        }
    }
    seIntcnt() = cnt + 1 <= 3 ? cnt + 1 : 0;
}

}  // namespace dgf
