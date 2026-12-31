// se_voice.h — byte-exact port of the SE voice control family (the non-kankyo
// half of BLOCK_K_SOUND.md).
//
// This header owns:
//   - the mono playback primitives  se_playSe (0x20a8d4) / se_playSeVol (0x20a920)
//     — the original SE-engine semantics behind the port's clean-room SePlay/
//     MytrainPlay/DriverPlay forwarders;
//   - the per-voice 36-byte SeVoiceCtlBlocks (fumikiri @0x6d628c, horn @0x6d62b0,
//     ats @0x6d62d4, coupling @0x6d63ac — gamese_lowerctl slots 5/6/7/13; the
//     kankyo block @0x6d6340, slot 10, is already ported in kankyo.h);
//   - the voice triggers  on_seFumikiri0 (0x1dfca1) / on_seFumikiri1 (0x1dfd51) /
//     on_seFumikiri (0x1dfe01) / on_seHorn (0x1dffe5) / change_seAts (0x1e0221) /
//     on_seAts (0x1e0165) / s_replayRunSe (0x1df839);
//   - the brake-squeal control  controlBrakeSquealSe (0x1e0344);
//   - the announce table resolver  SetAnnounce (0x1e4538).
//
// Every function is dual-verified against Ghidra (`dgf`) + BinaryNinja
// (`dgf.bndb`) before porting (the standing rule); the dual pseudo-C is on
// file in local/research/audio_port_report.md and the AudioPorter-2 salvage.
//
// Like kankyo.h this is included at the END of gamelogic/native_ports.h
// (top-level, outside any namespace) so the helpers it calls into
// (nativeGameSession, _getVPheadG, SetVoiceStatusLock, stopSe, playSeG /
// playSeLoopG, _getSeStatus, se_entryIntervalChg / se_cancelIntervalChg,
// MytrainPlayVol, on_seEngine, setJoinGame, CheckConductorMode, SetConductTbl)
// are always defined first, regardless of include order.
//
// 64-bit host: the original is 32-bit ARM (4-byte pointers). The control blocks
// mirror the original 36-byte layout on 32-bit; the single pointer field
// (intervalChg) is stored at host width (VoicePtr, 4 on 32-bit / 8 on 64-bit,
// the kankyo.h KankyoPtr pattern) so the source also builds for a 64-bit
// syntax check.
#pragma once
#include <cstdint>
#include <type_traits>
#include "../graphics/ptr_width.h"   // dgf::kPtr (host pointer width)
#include "../gamelogic/game_loop.h"  // nativeGameSession, GameState
#include "../gamelogic/native_ports.h" // helpers (see header note)
#include "kankyo.h"             // dgf::_getSeStatus / playSeG / playSeLoopG / KankyoPtr

namespace dgf {

// ── mono playback primitives (the original SE-engine claim path) ─────────────
//
// 0x20a8d4 se_playSe(code) — full-volume mono playback. Two-level segstatus
// lookup (bank = code/1000, slot = (code%1000)*8 bytes): entry[0] = base gain,
// entry[1] = loop flag. The base gain is SIGNED-clamped to 0x3fff (negative
// entries pass through — both decompilers agree on the signed compare), then
// playSeG / playSeLoopG is tail-called with the SAME value for both channels
// (always mono/centered — no positional audio anywhere in this game). Returns
// the claimed channel (the tail call propagates playSeG's return).
inline int se_playSe(int code) {
    const int32_t* e = _getSeStatus(code);
    int segvol = e[0];
    if (segvol >= 0x3fff) segvol = 0x3fff;
    return e[1] != 0 ? playSeLoopG(code, segvol, segvol) : playSeG(code, segvol, segvol);
}

// 0x20a920 se_playSeVol(code, vol) — same lookup, user-volume scaled:
// out = segvol * vol / 0x3fff (SIGNED divide — both decompilers agree), then
// the same mono playSeG / playSeLoopG tail call. This is the workhorse every
// voice trigger reaches through MytrainPlay / MytrainPlayVol / SePlay.
inline int se_playSeVol(int code, int vol) {
    const int32_t* e = _getSeStatus(code);
    int segvol = e[0];
    if (segvol >= 0x3fff) segvol = 0x3fff;
    const int out = (segvol * vol) / 0x3fff;
    return e[1] != 0 ? playSeLoopG(code, out, out) : playSeG(code, out, out);
}

// ── the gamese voice blocks (gamese_lowerctl, kankyo.h) ──────────────────────────────────────────────────────────
//
// Every on_se* below follows one pattern (Ghidra and Binary Ninja agree on all of them): release the block's channel when it holds
// one (se_cancelIntervalChg + SetVoiceStatusLock(ch, false) + stopSe(ch) + channel = -1), fill the block (code, priority = the
// VP_HEAD base pitch of the code, the volume pair, the pitch target), claim the channel with MytrainPlayVol(code, volB), register an
// interval record for it and lock the voice. controlGameSe (below) ramps volB toward volA each frame.

// The shared teardown of a block's channel.
inline void seCtlRelease(GameseCtl& c) {
    se_cancelIntervalChg(c.intervalChg);
    SetVoiceStatusLock(c.channel, false);
    stopSe(c.channel);
    c.channel = -1;
}
// The shared claim: MytrainPlayVol(code, volB), an interval record from the claimed channel and (unconditionally) the voice lock.
// `pitch` is the record's current-pitch argument (0 for most blocks, 0x2f for the crossing bell).
inline void seCtlClaim(GameseCtl& c, int pitch) {
    c.channel = MytrainPlayVol(c.code, c.volB);
    if (c.channel != -1)
        c.intervalChg = static_cast<KankyoPtr>(reinterpret_cast<uintptr_t>(
            se_entryIntervalChg(c.channel, c.code, c.priority, pitch, c.volB, c.volB, -1)));
    SetVoiceStatusLock(c.channel, true);
}

// 0x1dffe4 on_seHorn(): code 100 (the horn; SeTrain%02d100.asn, engine 6 for the shared set), volB 0x1fff rising to volA 0x3fff. It
// stores 1 into the loop word of segstatus[100] first, so se_playSeVol claims the voice with playSeLoopG (the sustain loop).
inline void on_seHorn() {
    GameseCtl& h = gameseLowerctl()[kSlotHorn];
    if (h.channel != -1) seCtlRelease(h);
    h.code = 100;
    h.priority = seman::vpPitch(100);          // sx.d(*(_getVPheadG(100) + 8))
    h.volB = 0x1fff;
    h.unk_0c = 0;
    h.unk_20 = 0;
    h.volA = 0x3fff;
    _getSeStatus(h.code)[1] = 1;               // *(_getSeStatus(code) + 4) = 1
    h.channel = MytrainPlayVol(h.code, h.volB);
    if (h.channel != -1 && h.unk_20 == 0)
        h.intervalChg = static_cast<KankyoPtr>(reinterpret_cast<uintptr_t>(
            se_entryIntervalChg(h.channel, h.code, h.priority, 0, h.volB, h.volB, -1)));
    SetVoiceStatusLock(h.channel, true);
}
// 0x1e00ac fadeout_seHorn(): the volume target falls to 0 (controlGameSe ramps volB down, then stops the voice).
inline void fadeout_seHorn() {
    GameseCtl& h = gameseLowerctl()[kSlotHorn];
    if (h.channel != -1 && h.unk_20 != 1) h.volA = 0;
}
// 0x1e00cc off_seHorn()
inline void off_seHorn() {
    GameseCtl& h = gameseLowerctl()[kSlotHorn];
    if (h.channel != -1) seCtlRelease(h);
}

// 0x1e0164 on_seAts(): the ATS alarm tone, code 0x16 (the block keeps playing while it holds code 0x16: no re-claim).
inline void on_seAts() {
    GameseCtl& a = gameseLowerctl()[kSlotAts];
    if (a.channel != -1) {
        if (a.code == 0x16) return;
        seCtlRelease(a);
    }
    a.code = 0x16;
    a.priority = seman::vpPitch(0x16);
    a.volB = 0x1fff;
    a.volA = 0x3fff;
    a.unk_0c = 0;
    seCtlClaim(a, 0);
}
// 0x1e0220 change_seAts(): the "player responded" tone, code 0x1e (always re-claims).
inline void change_seAts() {
    GameseCtl& a = gameseLowerctl()[kSlotAts];
    if (a.channel != -1) seCtlRelease(a);
    a.code = 0x1e;
    a.priority = seman::vpPitch(0x1e);
    a.volB = 0x1fff;
    a.volA = 0x3fff;
    a.unk_0c = 0;
    seCtlClaim(a, 0);
}
// 0x1e02d0 off_seAts()
inline void off_seAts() {
    GameseCtl& a = gameseLowerctl()[kSlotAts];
    if (a.channel != -1) seCtlRelease(a);
}

// 0x1dfc0c stopNoiseSe(): (not paused) mute the horn, release the brake-squeal block (slot 8, 0x6d62f8) and the ATS block.
inline void stopNoiseSe() {
    auto* s = nativeGameSession();
    GameseCtl& h = gameseLowerctl()[kSlotHorn];
    if (s && (s->gameConditionBk & GameCond::PAUSE) == 0 && h.channel != -1 && h.unk_20 != 1) h.volA = 0;
    GameseCtl& b = gameseLowerctl()[8];
    if (b.channel != -1) seCtlRelease(b);
    off_seAts();
}

// controlGameSe 0x1e0464 (the per-frame game sound control) is in run_se.h.

}  // namespace dgf
