// run_se.h - the running-noise sound control of the original: the per-frame controlGameSe 0x1e0464 and everything it drives (rail taps,
// the rail-run loop and its crossfade, the side-wind pair, the level-crossing bell, the notch / brake clicks, the curve squeal, the
// speed-driven run loops, the coupling clunks, the engine / motor sound table) plus the run start and stop (startRunSe 0x1df554,
// stopRunSe 0x1df8f4, initGameSe 0x1df494).
//
// Every function was read in Ghidra (`dgf`) and Binary Ninja (`dgf.bndb`); where the two decompilers disagree on a float expression
// (Binary Ninja prints every float->int conversion as roundf, Ghidra associates `a * b * c` left to right) the Thumb disassembly decides:
// every conversion is `vcvt.s32.f32` (truncation) and the interpolations multiply `diff * (speed * k)`. The constants are the literal-pool
// words of the function they are used in, quoted by address.
//
// Like se_voice.h this is included at the END of gamelogic/native_ports.h (top level), after kankyo.h / se_voice.h, so the voice helpers
// are defined first. The sound tables are in gamese_tbl.h (tools/extract_gamese_tbl.py).
#pragma once
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "gamese_needs.h"
#include "gamese_tbl.h"
#include "seman.h"
#include "kankyo.h"
#include "se_voice.h"
#include "../gamelogic/game_loop.h"

namespace dgf {

constexpr int kSlotRailTap = 0, kSlotRailRun = 1, kSlotRailRun2 = 2, kSlotSideL = 3, kSlotSideR = 4, kSlotBrakeSq = 8, kSlotPassTrain = 9,
              kSlotRunVec = 11, kSlotRunRc = 12, kSlotRain = 14;

// GameCondition (0x6d74cc): the bits the sound control tests.
inline int soundGameCond() { auto* s = nativeGameSession(); return s ? s->gameConditionBk : 0; }
inline bool soundPaused() { return (soundGameCond() & GameCond::PAUSE) != 0; }   // GameCondition & 2

// getGameData()->train_data_ptr_08->train_se_data_ptr_18->train_sound_profile_index_04 (= GetEngineType 0x1e1590); -1 outside a run.
inline int soundProfileIndex() { return seman::st().engine; }
// CSWTCH_2215[profile] (0x42a9c0), 0x3fff for a profile beyond the table (every volume of the run noise is scaled by it).
inline int soundProfileVolume() {
    const unsigned idx = static_cast<unsigned>(soundProfileIndex());
    return idx < 0x16u ? tbl::kProfileVolume[idx] : 0x3fff;
}
// viberation(kind, intensity, volume): the original's Android haptic call (the rail taps and the crossing); no device on a PC.
inline void viberation(int, int, int) {}

// getRand(3) of the rail tap variant. The original draws from the shared getRand sequence; the port keeps its own generator for the
// sound so that the audio never advances the sequence the camera sway (_addviewcant) draws from (audio must not change frames).
inline int soundRand(int bound);
inline int soundRandOwn(int bound) {
    static uint32_t x = 0x1b1c95u;   // the original's getRand address, as a fixed seed: the same taps every run
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    return bound > 0 ? static_cast<int>(x % static_cast<uint32_t>(bound)) : 0;
}
// DGF_RAND_SHARED (audit pin, default off, native_ports.h randShared): the rail tap variant draws from the SHARED getRand sequence like the original's getRand(3) (the natural-drive census,
// local/research/natural_drive_census_2026-11-12.md: the original's rand.log has these draws between the camera sway's, so a port that keeps them apart drifts the roll rocking's phase).
inline int soundRand(int bound) { return randShared() ? getRand(bound) : soundRandOwn(bound); }

// ── the engine / motor sound table (initEngineSe 0x1e1524 .. controlEngineSe 0x1e162c) ────────────────────────────────────
// Eight slots, each its own voice (sech) with an interval record (seint), the volume / pitch last sent (volBk / pitBk) and the
// ramp counter of the type-4 slots (f_vol). Play = 0x6d6488, trType = 0x6d64b0.
struct EngineSe {
    int play = 0;
    int trType = 0;
    int pitBk[8], volBk[8], sech[8], fVol[8];
    KankyoPtr seint[8];
    EngineSe() { init(); }
    void init() {   // initEngineSe: Play = 0; pitBk / volBk / sech := -1; f_vol / seint := 0
        play = 0;
        for (int i = 0; i < 8; ++i) { pitBk[i] = volBk[i] = sech[i] = -1; fVol[i] = 0; seint[i] = 0; }
    }
};
inline EngineSe& engineSe() { static EngineSe e; return e; }
inline void initEngineSe() { engineSe().init(); }
// 0x1e15ac on_seEngine(): Play = 1, trType = the train's sound profile.
inline void on_seEngine() { engineSe().play = 1; engineSe().trType = soundProfileIndex(); }
// 0x1e15cc off_seEngine(): stop every engine voice, Play = 0.
inline void off_seEngine() {
    EngineSe& E = engineSe();
    for (int i = 0; i < 8; ++i) {
        if (E.sech[i] == -1) continue;
        se_cancelIntervalChg(E.seint[i]);
        stopSe(E.sech[i]);
        E.sech[i] = -1;
        E.seint[i] = 0;
        E.pitBk[i] = -1;
        E.volBk[i] = -1;
        E.fVol[i] = 0;
    }
    E.play = 0;
}
// 0x1e13e8 playEngineSe(slot, type, code, volume %, pitch): claim the slot's voice on first use (SE code `code` + 0x79 of the train's set),
// afterwards move its volume / pitch: type 3 slides over 0xf0 frames; types 2 and 4 slide a fade to zero over 0xf0 frames, every other
// change is applied at once to the interval record.
inline void playEngineSe(int slot, int type, int code, int volume, int pitch) {
    EngineSe& E = engineSe();
    const int vol = (volume * 0x3fff) / 100;
    if (E.sech[slot] == -1) {
        const int sc = code + 0x79;
        E.sech[slot] = MytrainPlayVol(sc, vol);
        if (E.sech[slot] == -1) return;
        const int prio = seman::vpPitch(sc);
        E.seint[slot] = static_cast<KankyoPtr>(reinterpret_cast<uintptr_t>(se_entryIntervalChg(E.sech[slot], sc, prio, pitch, vol, vol, -1)));
        seman::voiceSetPitch(E.sech[slot], prio + pitch, prio);
        SetVoiceStatusLock(E.sech[slot], true);
        E.volBk[slot] = vol;
        E.pitBk[slot] = pitch;
        return;
    }
    const int v = (vol * static_cast<int>(getMytrainVolume())) / 0x3fff;
    SeIntervalChg* ic = reinterpret_cast<SeIntervalChg*>(static_cast<uintptr_t>(E.seint[slot]));
    if (!ic) return;   // the pool was full when the voice was claimed (the original would write through the null record)
    if (type == 3) {
        if (E.volBk[slot] != v) { se_setChangeVolumeIC(ic, v, v, 0xf0); E.volBk[slot] = v; }
        if (E.pitBk[slot] != pitch) { se_setChangePitchIC(ic, pitch, 0xf0); E.pitBk[slot] = pitch; }
        return;
    }
    if (E.volBk[slot] != v) {
        if ((type == 2 || type == 4) && v == 0) {
            se_setChangeVolumeIC(ic, 0, 0, 0xf0);
        } else {
            ic->currentVolR = v;     // +0x18
            ic->currentVolL = v;     // +0x14
            ic->volDuration = 0;     // +0x40
        }
        E.volBk[slot] = v;
    }
    if (E.pitBk[slot] != pitch) {
        E.pitBk[slot] = pitch;
        ic->currentPitch = pitch;    // +0x10
    }
}
// 0x1e162c controlEngineSe(): per frame, each of the profile's 8 slots (engSeTbl, 200 bytes per slot: type, SE code, 16 breakpoints
// {speed, volume, pitch}) picks its volume and pitch from the speed and the controller.
//   type 1  speed table, volume as read
//   type 2  speed table, volume * notch / 5 while the brake is off, 0 on the brake (the motor drone)
//   type 3  the 15 triples {notch, volume, pitch}: the one whose notch is the lever notch (the notch click set)
//   type 4  speed table, rising to the full volume over 0xf0 frames on the brake, 0 off it (the brake hiss)
inline void controlEngineSe() {
    EngineSe& E = engineSe();
    if (!E.play) return;
    if (E.trType < 0 || E.trType >= tbl::kEngSeProfiles) return;
    GameseNeeds& N = gameseNeeds();
    const float speedF = N.f(ln::kSpeed);
    const int speed = static_cast<int>(speedF);          // 0x1e1674 vcvt.s32.f32
    const int notch = N.i(ln::kNotch), brake = N.i(ln::kBrake);
    const bool paused = (soundGameCond() & GameCond::PAUSE) != 0;
    for (int slot = 0; slot < 8; ++slot) {
        const int32_t* e = &tbl::kEngSeTbl[(E.trType * 8 + slot) * 50];
        const int type = e[0];
        if (type == 0) continue;
        if (type == 3) {
            for (int k = 0; k < 15; ++k) {
                const int key = e[3 * k + 2];
                if (key == -1) break;
                if (key != notch) continue;
                playEngineSe(slot, type, e[1], paused ? 1 : e[3 * k + 3], e[3 * k + 4]);
            }
            continue;
        }
        if (e[2] == -1) continue;
        int vol, pitch;
        if (speed < e[2]) {
            vol = e[3];
            pitch = e[4];
        } else {
            int i = 1, lo = e[2];
            for (;;) {
                const int next = e[2 + 3 * i];
                if (next == -1) { vol = e[3 + 3 * (i - 1)]; pitch = e[4 + 3 * (i - 1)]; break; }
                if (speed < next) {
                    const int span = next - lo;
                    const int t = span != 0 ? static_cast<int>((speedF - static_cast<float>(lo)) * 1000.0f) / span : 0;
                    const int v0 = e[3 + 3 * (i - 1)], p0 = e[4 + 3 * (i - 1)];
                    vol = v0 + (e[3 + 3 * i] - v0) * t / 1000;
                    pitch = p0 + (e[4 + 3 * i] - p0) * t / 1000;
                    break;
                }
                if (i == 15) { vol = e[48]; pitch = e[49]; break; }
                lo = next;
                ++i;
            }
        }
        if (type == 2) {
            vol = brake != 0 ? 0 : vol * notch / 5;
        } else if (type == 4) {
            if (brake != 0) {
                int f = E.fVol[slot];
                if (f != 0xf0) { ++f; E.fVol[slot] = f; }
                vol = f * vol / 0xf0;
            } else {
                E.fVol[slot] = 0;
                vol = 0;
            }
        }
        if (paused) vol = 1;
        playEngineSe(slot, type, e[1], vol, pitch);
    }
}

// ── the rail taps ─────────────────────────────────────────────────────────────────────────────────────────────────────
// controlRailTapSe::metervol_nao (0x6d6068): the train's copy of metervol_std / metervol_ef with the volumes scaled by the profile
// (startRunSe). Entries {distance into the rail interval, volume, rumble}; a negative distance ends the list.
inline tbl::MeterVol* meterVolNao() { static tbl::MeterVol m[9]; return m; }

// 0x1df280 controlRailTapSe(): the click of a rail joint. The distance run since the reference position is cut into intervals of
// railinterval[type] metres (25 / 250 / 20: ordinary / long rails / tunnel by the rail type and the tap category); every list entry whose
// distance the train crossed during the last frame plays a tap. The tap sound is picked at the first entry of an interval from tapno[]
// by the rail type and the tap category; at a branch point every tap is repeated 3 m later (the points).
inline void controlRailTapSe() {
    if ((soundGameCond() & GameCond::DOORS) != 0) return;          // GameCondition & 0x100
    GameseNeeds& N = gameseNeeds();
    GameseCtl* ctl = gameseLowerctl();
    const int railType = N.i(ln::kRailType), tapCat = N.i(ln::kTapCat);
    const int interval = tbl::kRailInterval[railType == 4 ? 2 : (tapCat < 3 ? 0 : 1)];
    const float cur = static_cast<float>((static_cast<int>(N.f(ln::kDist)) / interval) * interval);
    const float prv = static_cast<float>((static_cast<int>(N.preF(ln::kDist)) / interval) * interval);
    const float a = N.f(ln::kDist) - cur;          // the distance into this frame's interval
    const float b = N.preF(ln::kDist) - prv;       // and into the previous frame's
    if (N.i(ln::kBranch) == 1 && static_cast<int>(N.f(ln::kBranchStop) - getDistStop()) > 0x18) N.i(ln::kBranch) = 0;
    tbl::MeterVol* m = meterVolNao();
    for (int i = 0; i < 9 && m[i].dist >= 0.0f; ++i) {
        const float d = m[i].dist;
        if (d <= a && b < d) {
            if (i == 0 || ctl[kSlotRailTap].code == 0) {
                int base, mid, top;
                if (railType == 3 || railType == 1) { top = 5; mid = 4; base = 3; }
                else if (railType == 4) { top = 8; mid = 7; base = 6; }
                else { top = 2; mid = 1; base = 0; }
                switch (tapCat) {
                    case 0: case 3: base = top; break;
                    case 1: case 4: base = mid; break;
                    default: break;
                }
                const int tapRand = soundRand(3);
                {
                    static const bool tapTrace = std::getenv("DGF_TAP_TRACE") != nullptr;   // diagnostic, default off: every rail-tap variant draw with the distance base (hl3 2026-11-14)
                    if (tapTrace) std::fprintf(stderr, "[tap] runPos=%.4f ref=%.4f dist=%.4f prevDist=%.4f i=%d rail=%d cat=%d rand=%d\n", static_cast<double>(nativeGameSession() ? nativeGameSession()->runPos : 0.0f),
                                               static_cast<double>(N.f(ln::kRefPos)), static_cast<double>(N.f(ln::kDist)), static_cast<double>(N.preF(ln::kDist)), i, railType, tapCat, tapRand);
                }
                ctl[kSlotRailTap].code = tbl::kTapNo[tapRand + base * 3];
            }
            (void)MytrainPlayVol(ctl[kSlotRailTap].code, m[i].vol);
            viberation(10, m[i].vib, m[i].vol * 100 / 0x3fff);
        }
        if (N.i(ln::kBranch) == 1 && d + 3.0f <= a && b < d + 3.0f) {
            (void)MytrainPlayVol(ctl[kSlotRailTap].code, m[i].vol);
            viberation(10, m[i].vib, m[i].vol * 100 / 0x3fff);
        }
    }
}

// ── the level-crossing bell ──────────────────────────────────────────────────────────────────────────────────────────
// 0x1dfca0 / 0x1dfd50 / 0x1dfe00 on_seFumikiri0 / on_seFumikiri1 / on_seFumikiri(n): the bell SE (code 0x37 / 0x38 / n + 0x37), starting
// silent with the pitch target 0x30 (the interval record starts at 0x2f); the distance word starts at -100 (far away).
inline void on_seFumikiriCode(int code) {
    GameseCtl& f = gameseLowerctl()[kSlotFumikiri];
    if (f.channel != -1) seCtlRelease(f);
    f.code = code;
    f.priority = seman::vpPitch(code);
    f.volB = 0;
    f.volA = 0;
    f.unk_0c = 0x30;
    seCtlClaim(f, 0x2f);
    gameseNeeds().i(ln::kFumiDist) = -100;   // 0xffffff9c
}
inline void on_seFumikiri0() { on_seFumikiriCode(0x37); }
inline void on_seFumikiri1() { on_seFumikiriCode(0x38); }
inline void on_seFumikiri(int n) { on_seFumikiriCode(n + 0x37); }
// 0x1dfeb4 off_seFumikiri()
inline void off_seFumikiri() {
    GameseCtl& f = gameseLowerctl()[kSlotFumikiri];
    if (f.channel != -1) seCtlRelease(f);
}
// 0x1dfeec controlFumikiriSe(): the bell's volume follows the signed distance to the crossing (gamese_lowerneeds+0x14, written by
// controlFumikiriEvent): silent 20 m before it, full at the crossing, falling off again over the next 20 m with the pitch dropping.
inline void controlFumikiriSe() {
    GameseCtl& f = gameseLowerctl()[kSlotFumikiri];
    if (f.channel == -1) return;
    int v = -gameseNeeds().i(ln::kFumiDist);
    if (v < -0x14) {
        v = 0;
    } else {
        if (0x13 < v) v = 0x14;
        if (0 < v) {
            const int vol = ((0x14 - v) * 0x3fff) / 0x14;
            f.unk_0c = ((0x14 - v) * 0x30) / 0x14;
            f.volA = (soundProfileVolume() * vol) / 0x3fff;
            return;
        }
        v = ((v + 0x14) * 0x3fff) / 0x14;
    }
    f.volA = (soundProfileVolume() * v) / 0x3fff;
}
// The crossing events the lookahead tracks (controlFumikiriEvent 0x1bc0cc, setFrontSectionSE 0x1bbe60): two cursors into the sound event
// list (fumikiriTop[0] = the crossing in front or being passed, [1] = the next one) and the "bell is on" flag (onFumikiri 0x6d26d0).
struct FumikiriTop { int top[2] = {-1, -1}; int on = 0; };
inline FumikiriTop& fumikiriTop() { static FumikiriTop f; return f; }

// ── brake squeal and the notch clicks ───────────────────────────────────────────────────────────────────────────────────
// 0x1e0308 on_seBrakeSqueal() is `bx lr` in the original (native_ports.h keeps the no-op): nothing ever claims the brake-squeal block, so
// the control below only ever takes its idle path.
// 0x1e030c off_seBrakeSqueal()
inline void off_seBrakeSqueal() {
    GameseCtl& b = gameseLowerctl()[kSlotBrakeSq];
    if (b.channel != -1) seCtlRelease(b);
}
inline void off_seBrakeSq() { off_seBrakeSqueal(); }
// 0x1e0344 controlBrakeSquealSe(): (idle while the block has no voice: it only reads the G sensor) with a voice: the volume follows the
// speed (273.05 per km/h, full from 60 km/h) while the G sensor reads 10 or more, for at most 300 frames.
inline void controlBrakeSquealSe() {
    GameseNeeds& N = gameseNeeds();
    GameseCtl& b = gameseLowerctl()[kSlotBrakeSq];
    if (b.channel == -1) { (void)getGsensor(); return; }
    b.unk_20 += 1;
    int vol = 0;
    const float speed = N.f(ln::kSpeed);
    if (b.unk_20 < 0x12d && speed != 0.0f) {
        if (getGsensor() < 10.0f) vol = 0;
        else if (speed > 60.0f) vol = 0x3fff;                    // 0x1e045c
        else vol = static_cast<int>(speed * 273.05002f);          // 0x1e0460
    }
    b.volA = (soundProfileVolume() * vol) / 0x3fff;
    if (b.volA == 0 && b.volB == 0 && b.channel != -1) seCtlRelease(b);
}
// controlNotchSe::masBk (0x6d6400): the notch and the brake level the clicks were last played for.
inline int* notchBk() { static int v[2] = {0, 0}; return v; }
// 0x1e0f40 controlNotchSe(arg): -1 re-reads the controller; otherwise the click SE 0x62 on a notch change and 0x63 on a brake change
// (with 0x85, the air release, whose volume follows the brake pressure, when the brake lever returns to 0).
inline void controlNotchSe(int arg) {
    GameseNeeds& N = gameseNeeds();
    int* bk = notchBk();
    if (arg == -1) {
        bk[0] = getEngineNoch();
        bk[1] = static_cast<int>(getEngineBrake());
        return;
    }
    if ((soundGameCond() & GameCond::DOORS) != 0) return;
    if (bk[0] != N.i(ln::kNotch)) {
        (void)MytrainPlayVol(0x62, 0x3fff);
        bk[0] = N.i(ln::kNotch);
    }
    if (bk[1] != N.i(ln::kBrake)) {
        (void)MytrainPlayVol(0x63, 0x3fff);
        if (N.i(ln::kBrake) == 0) {
            const float pr = getPressResist(getBrakeMax());
            auto* be = nativeGameSession() ? nativeGameSession()->physics.brakeEnvironment : nullptr;
            const float now = be ? getNowPressResist(be->runtime) : 0.0f;   // 0x1b9168 getNowPressResist
            float v = pr * 0.39999998f;                  // 0x1e0f34 area: 0x3ecccccc
            if (v < now) v = now;
            (void)MytrainPlayVol(0x85, pr != 0.0f ? static_cast<int>((v * 16383.0f) / pr) : 0);   // 0x467ffc00
        }
        bk[1] = N.i(ln::kBrake);
    }
}

// ── the oncoming train's pass sound (checkPassTrainSe 0x1e1014 / clrPassTrainData 0x1e11c4 / clrPassTrainSeData 0x1e11fc) ────────────────
// ttlBk (0x6d63f8): the (up to) two oncoming trains the pass sound tracks, as opaque tokens of the train system; the two numbers the
// control reads from a train (its speed word +0x10 and its distance word +0x20) come through the bound accessors.
struct PassTrain {
    const void* ttl[2] = {nullptr, nullptr};
    float (*speedOf)(const void*) = nullptr;   // *(*(ttlBk + 0xc) + 0x10): the train's speed, in m per frame
    float (*distOf)(const void*) = nullptr;    // *(*(ttlBk + 0xc) + 0x20): its distance to the player, in metres
};
inline PassTrain& passTrain() { static PassTrain p; return p; }
// 0x1e11c4 clrPassTrainData(train)
inline void clrPassTrainData(const void* train) {
    PassTrain& P = passTrain();
    GameseCtl& c = gameseLowerctl()[kSlotPassTrain];
    if (P.ttl[0] == train) { P.ttl[0] = nullptr; c.unk_20 = 0; c.volA = 0; }
    if (P.ttl[1] == train) P.ttl[1] = nullptr;
}
// ── checkPassTrainSe (0x1e1014): TaikouControl hands every live other train to it with the squared distance to the player. A train that
// comes within 20 m (400 on the squared scale) on the opposite line starts the pass sound (SE 0xa7 = SeTrain06167, gamese block 9); it is
// tracked until the player is a train length away; ttlBk keeps the two nearest. The tokens are list indices + 1 of one tkrun::Sys generation.
namespace passtrain {
inline tkrun::Sys*& sysp() { static tkrun::Sys* s = nullptr; return s; }
inline uint32_t& gen() { static uint32_t g = 0; return g; }
inline const void* tok(int idx) { return reinterpret_cast<const void*>(static_cast<uintptr_t>(idx) + 1u); }
inline int idxOf(const void* t) { return static_cast<int>(reinterpret_cast<uintptr_t>(t)) - 1; }
inline const tkrun::Train* trainOf(const void* t) {   // *(entry + 0xc): the _riltrain the entry owns
    tkrun::Sys* S = sysp();
    const int i = idxOf(t);
    if (!S || i < 0 || i >= static_cast<int>(S->list.size())) return nullptr;
    const int slot = S->list[static_cast<size_t>(i)].slot;
    return slot >= 0 && slot < 3 ? &S->tr[slot] : nullptr;
}
inline float speedOf(const void* t) { const tkrun::Train* r = trainOf(t); return r ? r->speed : 0.0f; }   // riltrain +0x10
inline float distOf(const void* t) { const tkrun::Train* r = trainOf(t); return r ? r->gap20 : 0.0f; }    // riltrain +0x20
// a rebuilt list (a new run) names nothing: forget the tokens of the old generation
inline void sync(tkrun::Sys& S) {
    if (sysp() != &S || gen() != S.gen) {
        passTrain().ttl[0] = passTrain().ttl[1] = nullptr;
        sysp() = &S;
        gen() = S.gen;
    }
}
// 0x1c06b8 getTrainLen_direct(form, 0, 0): twice the half length (trainmdl +0x20) of every car of the formation
inline float trainLenDirect(int form) {
    if (form <= 0) return 0.0f;
    const TrainFormRow* row = originalTrainFormRow(form);
    if (!row) return 0.0f;
    float len = 0.0f;
    for (int i = 0; i < row->carCount; ++i) {
        const TrainMdlRow* m = originalTrainMdlRow(row->cars[i]);
        if (!m) break;
        len = len + m->length + m->length;
    }
    return len;
}
inline void onDist(tkrun::Sys& S, int idx, float d2) {
    sync(S);
    PassTrain& P = passTrain();
    const tkrun::Entry& e = S.list[static_cast<size_t>(idx)];
    const void* self = tok(idx);
    GameseCtl& c = gameseLowerctl()[kSlotPassTrain];
    if (e.ext->kind == 0 || (e.row->mode - 5u) < 8u) return;   // stationDataPtr +0x20 == 0 || +0x24 - 5 < 8 (modes 5..12)
    if (P.ttl[0] == self) {   // the tracked train: released once the player is a train length (squared) away
        const float len = trainLenDirect(static_cast<int>(e.row->trainForm));
        if (d2 < len * len) return;
        if (P.ttl[1] == nullptr) { c.volA = 0; c.unk_20 = 0; P.ttl[0] = P.ttl[1]; return; }
        P.ttl[0] = P.ttl[1];
        P.ttl[1] = nullptr;
        return;
    }
    if (P.ttl[1] == self) return;
    GameState* gs = nativeGameSession();
    const int dir = e.trigDir;   // trigPtr2->line_direction: the opposite line only
    if (gs && gs->train.runDir <= 0.0f) { if (dir != 1) return; }
    else if (dir != 0) return;
    if (d2 > 400.0f) return;
    const tkrun::Train* mine = trainOf(self);
    const float myd = mine ? mine->gap20 : 0.0f;                // *(unk0c + 0x20)
    if (myd > 400.0f) return;
    if (P.ttl[0] != nullptr) {   // another train is tracked: keep the nearer first, the next nearer second (the original's 0x1e105e..0x1e109c)
        const float first = distOf(P.ttl[0]);
        if (first < myd) {
            if (P.ttl[1] == nullptr) { P.ttl[1] = self; return; }
        } else {
            P.ttl[1] = P.ttl[0];
            P.ttl[0] = self;
        }
        if (myd <= distOf(P.ttl[1])) P.ttl[1] = self;
        return;
    }
    P.ttl[0] = self;
    if ((soundGameCond() & 0x200) == 0) {   // GameCondition << 0x16 >= 0
        if (c.channel != -1) seCtlRelease(c);
        c.code = 0xa7;
        c.priority = seman::vpPitch(0xa7);
        c.volB = 0x3ffe;
        c.unk_0c = 0;
        c.volA = 0x3fff;
        c.unk_20 = 1;
        seCtlClaim(c, 0);
    }
}
inline void onDespawn(tkrun::Sys& S, int idx) { sync(S); clrPassTrainData(tok(idx)); }
}  // namespace passtrain
inline const bool g_passTrainBound = [] {
    passTrain().speedOf = &passtrain::speedOf;
    passTrain().distOf = &passtrain::distOf;
    tkrun::g_onDist = &passtrain::onDist;
    tkrun::g_onDespawn = &passtrain::onDespawn;
    return true;
}();

// 0x1e11fc clrPassTrainSeData()
inline void clrPassTrainSeData() {
    PassTrain& P = passTrain();
    GameseCtl& c = gameseLowerctl()[kSlotPassTrain];
    if (P.ttl[1] != nullptr) {
        P.ttl[0] = P.ttl[1];
        P.ttl[1] = nullptr;
        return;
    }
    c.unk_20 = 0;
    c.volA = 0;
    P.ttl[0] = nullptr;
    P.ttl[1] = nullptr;
}

// ── the rain voice (block 14) ────────────────────────────────────────────────────────────────────────────────────────────
// 0x1e1385 changeRainVol(arg): retunes an already playing rain voice; the original never starts one (no caller claims block 14).
inline void changeRainVol(int arg) {
    GameseCtl& r = gameseLowerctl()[kSlotRain];
    if (r.channel == -1) return;
    if (arg == 0) {
        const unsigned idx = static_cast<unsigned>(soundProfileIndex());
        r.volA = idx < 0x16u ? (tbl::kProfileVolume[idx] * 0x1fff) / 0x3fff : 0x1fff;
        r.unk_18 = 0x5b;
        return;
    }
    r.volA = 0x3fff;
}

// ── run start and stop ───────────────────────────────────────────────────────────────────────────────────────────────────
// 0x1df494 initGameSe(): the needs block and the 15 voice blocks start clean, the engine table is reset, the pass trains are forgotten.
inline void initGameSe() {
    gameseNeeds().clearCur();
    gameseResetBlocks();
    initEngineSe();
    passTrain().ttl[0] = passTrain().ttl[1] = nullptr;
    fumikiriTop() = FumikiriTop{};
    // viberation(-1, 0, 0): the haptics reset - nothing to reset on a PC.
}

// The coupling clunk claim of startRunSe / s_replayRunSe (code 0x8c, 0x3ffe, flag 900 frames).
inline void couplingStart() {
    GameseNeeds& N = gameseNeeds();
    GameseCtl& c = gameseLowerctl()[kSlotCoupling];
    if (N.i(ln::kCoupling) != 0 && c.channel == -1 && setJoinGame(-1) != 1 && c.code != -1) {
        c.code = 0x8c;
        c.priority = seman::vpPitch(0x8c);
        c.unk_0c = 0;
        c.volA = 0x3fff;
        c.volB = 0x3ffe;
        if (c.unk_20 == 0) c.unk_20 = 900;
        seCtlClaim(c, 0);
    }
}
// A silent looping run voice (RunVecSnd 0x1f, RunRcSnd 0x2e): started at volume 0, controlGameSe raises it with the speed.
inline void runLoopStart(GameseCtl& c, int code) {
    if (c.channel != -1) return;
    c.code = code;
    c.priority = seman::vpPitch(code);
    c.unk_20 = 0;
    c.volB = 0;
    c.volA = 0;
    c.unk_0c = 0;
    seCtlClaim(c, 0);
}
// 0x1df554 startRunSe(): the run-start sound set of a leg (initMapStationStop 0x1e75c0): the train's coupling / sound-state words, the tap
// table of its profile, the rail-run and side-wind blocks armed (their "previous" rail type forced to -1 so the first frame starts the
// loops), the engine table, the speed and curve loops and the coupling clunk.
inline void startRunSe() {
    seman::State& S = seman::st();
    GameseNeeds& N = gameseNeeds();
    GameseCtl* c = gameseLowerctl();
    N.i(ln::kBranch) = 0;
    N.i(ln::kSoundState) = S.soundState;
    N.i(ln::kCoupling) = S.coupling;
    N.i(ln::kEfFlag) = (static_cast<unsigned>(S.engine) - 0x13u < 2u) ? 1 : 0;
    tbl::MeterVol* m = meterVolNao();
    if (N.i(ln::kEfFlag) == 0) std::memcpy(m, tbl::kMeterVolStd, sizeof tbl::kMeterVolStd);   // 0x54 bytes
    else std::memcpy(m, tbl::kMeterVolEf, sizeof tbl::kMeterVolEf);                           // 0x6c bytes
    const int scale = soundProfileVolume();
    for (int i = 0; i < 9 && m[i].dist >= 0.0f; ++i) m[i].vol = (m[i].vol * scale) / 0x3fff;
    c[kSlotRailTap].unk_20 = 1;
    if (c[kSlotRailRun].channel == -1) {
        c[kSlotRailRun].unk_20 = 1; c[kSlotRailRun].volB = 0; c[kSlotRailRun].volA = 0; c[kSlotRailRun].unk_0c = 0;
        N.preI(ln::kRailType) = c[kSlotRailRun].channel;
    }
    if (c[kSlotSideL].channel == -1) {
        c[kSlotSideL].unk_20 = 1; c[kSlotSideL].volB = 0; c[kSlotSideL].volA = 0; c[kSlotSideL].unk_0c = 0;
        N.preI(ln::kSideWindL) = c[kSlotSideL].channel;
    }
    if (c[kSlotSideR].channel == -1) {
        c[kSlotSideR].unk_20 = 1; c[kSlotSideR].volB = 0; c[kSlotSideR].volA = 0; c[kSlotSideR].unk_0c = 0;
        N.preI(ln::kSideWindR) = c[kSlotSideR].channel;
    }
    on_seEngine();
    runLoopStart(c[kSlotRunVec], 0x1f);
    runLoopStart(c[kSlotRunRc], 0x2e);
    couplingStart();
}
// 0x1df838 s_replayRunSe(): the replay's run start (the engine table and the coupling clunk only).
inline void s_replayRunSe() {
    on_seEngine();
    couplingStart();
}
// 0x1dfba0 s_replayRunSeStop(): the replay's stop (the engine table, the coupling and rain blocks).
inline void s_replayRunSeStop() {
    off_seEngine();
    GameseCtl* c = gameseLowerctl();
    if (c[kSlotCoupling].channel != -1) seCtlRelease(c[kSlotCoupling]);
    if (c[kSlotRain].channel != -1) seCtlRelease(c[kSlotRain]);
}
// 0x1df8f4 stopRunSe(): silence the whole run noise (rail tap and rail-run flags cleared, every voice block released, the engine table off).
inline void stopRunSe() {
    GameseCtl* c = gameseLowerctl();
    c[kSlotRailTap].unk_20 = 0;
    c[kSlotRailRun].unk_20 = 0;
    if (c[kSlotRailRun].channel != -1) seCtlRelease(c[kSlotRailRun]);
    if (c[kSlotRailRun2].channel != -1) seCtlRelease(c[kSlotRailRun2]);
    for (int i = kSlotSideL; i <= kSlotSideR; ++i) {
        const bool had = c[i].channel != -1;
        c[i].unk_20 = 0;
        if (had) seCtlRelease(c[i]);
    }
    off_seEngine();
    for (int i = kSlotFumikiri; i <= kSlotRain; ++i)
        if (c[i].channel != -1) seCtlRelease(c[i]);
}

// ── 0x1e0464 controlGameSe(): the per-frame game sound control (commonMapFunc, once per game frame) ────────────────────────────────────────
// [not paused: the needs block, the rail taps, the rail-run loop with its crossfade, the side-wind pair, the crossing bell, the horn
// release, the brake squeal, the notch clicks, the pass sound, the kankyo release, the speed and curve loops, the coupling clunks],
// then (always) the engine table, the ramp of every block toward its target, the copy of the needs block into its "previous" image
// and the interval-record poller.
inline void controlGameSe() {
    auto* s = nativeGameSession();
    if (!s) return;
    GameseNeeds& N = gameseNeeds();
    GameseCtl* ctl = gameseLowerctl();
    const bool paused = soundPaused();
    if (!paused) {
        const float ref = N.f(ln::kRefPos);
        N.setF(ln::kDist, s->train.runDir > 0.0f ? s->runPos - ref : ref - s->runPos);   // _RunDir <= 0: ref - _RunPos
        N.setF(ln::kSpeed, getSpeed());
        N.i(ln::kBrake) = static_cast<int>(getEngineBrake());
        N.i(ln::kNotch) = getEngineNoch();
        PassTrain& P = passTrain();
        if (P.ttl[0] && P.speedOf) N.setF(ln::kPassSpeed, P.speedOf(P.ttl[0]) * 216.0f);   // 0x1e07fc
        const float speed = N.f(ln::kSpeed);
        const int prof = soundProfileVolume();

        if (ctl[kSlotRailTap].unk_20 == 1) controlRailTapSe();

        // the rail-run loop (slot 1) and its crossfade partner (slot 2)
        GameseCtl& rr = ctl[kSlotRailRun];
        GameseCtl& rx = ctl[kSlotRailRun2];
        if (rr.unk_20 == 1) {
            if (rx.channel != -1 && rx.volA == 0 && rx.volB == 0) seCtlRelease(rx);
            if (N.preI(ln::kRailType) != N.i(ln::kRailType)) {
                if (rr.channel != -1) {   // the running loop becomes the fading one
                    if (rx.channel != -1) {
                        se_cancelIntervalChg(rx.intervalChg);
                        SetVoiceStatusLock(rx.channel, false);
                        stopSe(rx.channel);
                    }
                    rx.channel = rr.channel;
                    rx.code = rr.code;
                    rx.priority = rr.priority;
                    rx.unk_0c = rr.unk_0c;
                    rx.volB = rr.volB;
                    rx.unk_18 = rr.unk_18;
                    rx.intervalChg = rr.intervalChg;
                    rx.volA = 0;
                    rx.unk_20 = rr.unk_20;
                }
                rr.code = tbl::kRailRunSeno[N.i(ln::kRailType)];
                rr.priority = seman::vpPitch(rr.code);
                rr.volB = 0;
                seCtlClaim(rr, 0);
            }
            const int row = N.i(ln::kRailType) * 4;
            int vol;
            if (speed > 80.0f) {                                   // 0x1e0f28
                rr.unk_0c = tbl::kRailRunLimit[row + 1];
                vol = tbl::kRailRunLimit[row + 3];
            } else {
                const float k = speed * 0.0125f;                   // 0x1e0f2c = 0x3c4ccccd
                rr.unk_0c = static_cast<int>(static_cast<float>(tbl::kRailRunLimit[row + 1] - tbl::kRailRunLimit[row]) * k) + tbl::kRailRunLimit[row];
                vol = tbl::kRailRunLimit[row + 2] + static_cast<int>(static_cast<float>(tbl::kRailRunLimit[row + 3] - tbl::kRailRunLimit[row + 2]) * k);
            }
            rr.volA = (vol * prof) / 0x3fff;
        }

        // the side-wind pair (slot 3 = left, slot 4 = right)
        for (int i = 0; i < 2; ++i) {
            GameseCtl& w = ctl[kSlotSideL + i];
            if (w.unk_20 != 1) continue;
            const int lvl = N.i(ln::kSideWindL + 4 * i);
            if (lvl != N.preI(ln::kSideWindL + 4 * i)) {
                if (w.channel != -1) {
                    se_cancelIntervalChg(w.intervalChg);
                    SetVoiceStatusLock(w.channel, false);
                    stopSe(w.channel);
                    w.channel = -1;
                }
                w.code = tbl::kSideWindSeno[lvl];
                w.priority = seman::vpPitch(w.code);
                if (i == 0) {
                    w.channel = MytrainPlayVolLR(w.code, w.volB, 0);
                    if (w.channel != -1)
                        w.intervalChg = static_cast<KankyoPtr>(reinterpret_cast<uintptr_t>(se_entryIntervalChg(w.channel, w.code, w.priority, 0, w.volB, 0, -1)));
                } else {
                    w.channel = MytrainPlayVolLR(w.code, 0, w.volB);
                    if (w.channel != -1)
                        w.intervalChg = static_cast<KankyoPtr>(reinterpret_cast<uintptr_t>(se_entryIntervalChg(w.channel, w.code, w.priority, 0, 0, w.volB, -1)));
                }
                SetVoiceStatusLock(w.channel, true);
            }
            const int row = lvl * 4;
            int vol;
            if (speed > 120.0f) {                                  // 0x1e0b60 area: 0x42f00000
                w.unk_0c = tbl::kSideWindLimit[row + 1];
                vol = tbl::kSideWindLimit[row + 3];
            } else if (speed <= 30.0f) {
                w.unk_0c = 0;
                vol = 0;
            } else {
                const float k = speed * 0.008333334f;              // 0x3c088889
                w.unk_0c = tbl::kSideWindLimit[row] + static_cast<int>(static_cast<float>(tbl::kSideWindLimit[row + 1] - tbl::kSideWindLimit[row]) * k);
                vol = tbl::kSideWindLimit[row + 2] + static_cast<int>(static_cast<float>(tbl::kSideWindLimit[row + 3] - tbl::kSideWindLimit[row + 2]) * k);
            }
            w.volA = (vol * prof) / 0x3fff;
        }

        controlFumikiriSe();

        // the horn: a voice that is no longer busy is forgotten; at volA 0 and volB 0 the voice is released
        GameseCtl& h = ctl[kSlotHorn];
        if (h.channel != -1) {
            if (!seman::voiceCheck(h.channel)) h.channel = -1;      // SeManVoiceCheck(ch) == 0
            if (h.volA == 0 && h.volB == 0 && h.channel != -1) seCtlRelease(h);
        }

        controlBrakeSquealSe();
        controlNotchSe(0);

        // the oncoming train's pass sound
        GameseCtl& pt = ctl[kSlotPassTrain];
        if (pt.channel != -1) {
            if (pt.unk_20 == 0) {
                if (pt.volA == 0 && pt.volB == 0) seCtlRelease(pt);
            } else if (P.ttl[0] && P.distOf) {
                const float sum = N.f(ln::kPassSpeed) + speed;
                const float d = P.distOf(P.ttl[0]);
                int vol;
                if (sum > 80.0f) {
                    pt.unk_0c = 100;
                    vol = d <= 400.0f ? static_cast<int>((400.0f - d) * 40.9575f) : 0;                       // 0x4223d47b
                } else {
                    pt.unk_0c = static_cast<int>(sum * 2.5f) - 200;
                    if (d > 400.0f) vol = 0;
                    else vol = static_cast<int>((400.0f - d) * (static_cast<float>(static_cast<int>(sum * 204.7875f)) * 0.0025f));   // 0x434cc99a, 0x3b23d70a
                }
                pt.volA = (vol * prof) / 0x3fff;
            }
        }

        // the kankyo ambient: released once its fade-out has run (volA 0 and volB 0)
        GameseCtl& k = ctl[kSlotKankyo];
        if (k.channel != -1 && k.volA == 0 && k.volB == 0) seCtlRelease(k);

        // the speed loop (slot 11): silent to 40 km/h, rising to 60 km/h, pitch following
        GameseCtl& rv = ctl[kSlotRunVec];
        if (rv.channel != -1) {
            int vol;
            if (speed <= 60.0f) {                                  // 0x1e0808
                if (speed <= 40.0f) {                              // 0x1e0b68
                    vol = 0;
                } else {
                    rv.unk_0c = static_cast<int>((speed - 40.0f) * 7.0f);
                    vol = static_cast<int>((speed - 40.0f) * 204.8f);                                       // 0x1e0b6c
                }
            } else {
                vol = 0x1000;
                rv.unk_0c = 0x8c;
            }
            rv.volA = (vol * prof) / 0x3fff;
        }

        // the curve squeal (slot 12): from the curve resistance Rc, above 10 km/h
        GameseCtl& rc = ctl[kSlotRunRc];
        if (rc.channel != -1) {
            float r = getTrainRc();
            if (r > 0.3f) r = 0.3f;                                // 0x1e080c = 0x3e99999a
            if (r < 0.25f || speed < 10.0f) {
                rc.volA = 0;
            } else {
                const float mult = speed < 25.0f ? (speed + -10.0f) * 21843.994f : 327659.94f;               // 0x46aaa7fd, 0x489ffd7e
                const int vol = static_cast<int>((r + -0.25f) * mult);
                rc.volA = (vol * prof) / 0x3fff;
            }
        }

        // the coupling clunks (slot 13): a periodic pair at low speed
        GameseCtl& cp = ctl[kSlotCoupling];
        if (N.i(ln::kCoupling) != 0 && (soundGameCond() & 0x300) == 0 && setJoinGame(-1) != 1) {
            if (cp.unk_20 > 0) --cp.unk_20;
            if (cp.channel == -1) {
                if (cp.code == -1 && cp.unk_20 == 0 && speed <= 20.0f) {
                    cp.code = 0x8b;
                    cp.priority = seman::vpPitch(0x8b);
                    cp.volB = 0x3ffe;
                    cp.unk_20 = 0x708;
                    cp.volA = 0x3fff;
                    cp.unk_0c = 0;
                    seCtlClaim(cp, 0);
                }
            } else if (cp.unk_20 == 0) {
                seCtlRelease(cp);
                (void)MytrainPlayVol(0x8e, 0x3fff);
                cp.code = -1;
                cp.unk_20 = 0x1c20;
            }
        }
    }

    controlEngineSe();

    // the ramp: each block with a voice and an interval record steps its pitch (+-0x100 per frame) and volume (+-unk_18 per frame) toward the
    // targets; the volume target is 1 while the game is paused. Slot 3 drives the left side only, slot 4 the right side only.
    for (int i = 0; i < kGameseSlots; ++i) {
        GameseCtl& c = ctl[i];
        if (c.channel == -1) continue;
        SeIntervalChg* ic = reinterpret_cast<SeIntervalChg*>(static_cast<uintptr_t>(c.intervalChg));
        if (!ic) continue;
        if (c.unk_0c != ic->currentPitch) {
            if (c.unk_0c <= ic->currentPitch) {
                int v = ic->currentPitch - 0x100;
                if (v < c.unk_0c) v = c.unk_0c;
                ic->currentPitch = v;
            } else {
                int v = ic->currentPitch + 0x100;
                if (v >= c.unk_0c) v = c.unk_0c;
                ic->currentPitch = v;
            }
        }
        const int target = paused ? 1 : c.volA;
        if (target == c.volB) continue;
        if (target > c.volB) {
            const int next = c.volB + c.unk_18;
            c.volB = next < target ? next : target;
        } else {
            const int next = c.volB - c.unk_18;
            c.volB = next > target ? next : target;
        }
        const int out = c.volB * static_cast<int>(getMytrainVolume()) / 0x3fff;
        if (i == kSlotSideL) {
            ic->currentVolL = out;
        } else {
            ic->currentVolR = out;
            if (i != kSlotSideR) ic->currentVolL = out;
        }
    }
    N.copyToPre();
    se_procIntervalChg();
}

}  // namespace dgf
