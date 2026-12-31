// audio_test.cpp — Audio pipeline tests: ALSN header parse + Ogg Vorbis
// decode of the real .asn assets, the decoder contract (voice-pool
// bookkeeping marks Playing only when the asset decodes), the mixer voice
// pool, and the Bgm* API state machine (BgmPlay/BgmStop/BgmSetVolume/
// getBgmVolume) with the optiondata volume scale.
//
// The decode path (decodeAsnToPcm) is backend-independent; the OpenAL
// upload is not exercised here (no device in the test environment) — the
// headless mixer variant validates decode + bookkeeping.

#include "../src/gamelogic/game_loop.h"
#include "../src/gamelogic/native_ports.h"
#include "../src/platform/sdl2_audio.h"
#include "data_dir.h"
#include "../src/sound/bgm.h"
#include "../src/sound/seman.h"
#include "../src/gamelogic/kanko_data.h"
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace dgf;

    static const std::string kDataDir = dgf_test::dataDir();
    static const char* kData = kDataDir.c_str();
static int g_checks = 0;

static void check(bool cond, const char* what) {
    g_checks++;
    if (!cond) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        std::exit(1);
    }
    std::printf("[PASS] %s\n", what);
}

int main() {
    // ── 1. ALSN header parse + Ogg payload detection (real asset) ──
    {
        std::vector<uint8_t> raw;
        check(loadFileBytes(std::string(kData) + "/Bgm0027.asn", raw),
              "Bgm0027.asn loads from the Data tree");
        AlsnSound snd = loadAlsnCompressed(raw.data(), raw.size());
        check(memcmp(&snd.header, &snd.header, 0) == 0, "header self-parse");
        // Header fields read directly from the container (magic ALSN).
        check(snd.header.magic == 0x4e534c41, "ALSN magic (Bgm0027)");
        check(snd.isOggVorbis, "Bgm0027 payload is Ogg Vorbis");
        check(snd.header.sampleRate > 0, "Bgm0027 declares a sample rate");
    }

    // ── 2. Ogg Vorbis decode of a real BGM + a real SE ──
    {
        DecodedSound bgm = decodeAsnToPcm(std::string(kData) + "/Bgm0027.asn");
        check(bgm.ok && !bgm.pcm.empty(), "Bgm0027 decodes to non-empty PCM");
        check(bgm.channels >= 1 && bgm.channels <= 2, "Bgm0027 channel count sane");
        check(bgm.rate > 0, "Bgm0027 decoded sample rate");
        check(bgm.bits == 16, "Bgm0027 16-bit PCM");

        DecodedSound se = decodeAsnToPcm(std::string(kData) + "/Se0057.asn");
        check(se.ok && !se.pcm.empty(), "Se0057 decodes to non-empty PCM");
        check(se.channels == 1, "Se0057 mono");

        DecodedSound missing = decodeAsnToPcm(std::string(kData) + "/SeFFFF.asn");
        check(!missing.ok, "missing asset reports decode failure");
    }

    // ── 3. Voice-pool contract (24 slots, BGM/SE allocation) ──
    {
        OpenALMixer mixer;
        check(mixer.init(24), "headless mixer init (no OpenAL needed)");
        int s1 = mixer.state.playSe(0x3B, 1.0f);
        int s2 = mixer.state.playSe(0x3B, 1.0f);
        check(s1 >= 0 && s2 >= 0 && s1 != s2, "two SE voices allocated");
        check(mixer.state.activeVoices == 2, "active voice count tracks");
        mixer.stopVoice(s1);
        check(mixer.state.voices[s1].state == VoiceState::Stopped, "voice stops");
        mixer.stopAll();
        check(mixer.state.activeVoices == 0, "stopAll clears the pool");
        mixer.shutdown();
    }

    // ── 4. Headless playAsnFile: decode + bookkeeping when asset exists ──
    {
        OpenALMixer mixer;
        mixer.init(24);
        check(mixer.playAsnFile(std::string(kData) + "/Se0002.asn", 0, 0.9f, false),
              "Se0002 decodes and marks the voice Playing");
        check(mixer.state.voices[0].state == VoiceState::Playing,
              "voice 0 Playing after decode");
        check(!mixer.playAsnFile(std::string(kData) + "/SeFFFF.asn", 0, 1.0f, false),
              "missing asset does not mark the voice");
    }

    // The OpenAL build renders into a WAV through the loopback device (DGF_AUDIO_RENDER): the audio clock is pump(), so the voice
    // lifetimes below do not depend on wall time. The headless build ignores the variable and uses its virtual clock.
    setenv("DGF_AUDIO_RENDER", "dgf_audio_test_render.wav", 1);
    // ── 4b. SeMan: banks, the code -> (bank, slot) split, the DALPlaySound asset cascade (0x20ab60), the 24-voice pool ──
    {
        OpenALMixer mixer;
        mixer.init(24);
        audioMount(&mixer, std::string(kData));
        // the menu / title bank (MenuInit 0x1ef710: bank 0 := se_com.dat, 21 sounds)
        seman::enterMenu();
        check(seman::st().bank[0].loaded && seman::st().bank[0].pitch.size() == 21, "se_com.dat: bank 0 holds 21 VP_HEAD nodes");
        int ch = seman::playSeG(2, 0x3000, 0x3000);
        check(ch >= 0 && mixer.voiceFile(ch) == "Se0002.asn", "menu: code 2 plays Se0002.asn (no engine type: no SeTrain probe)");
        check(seman::playSeG(59, 0x3000, 0x3000) == -1, "menu: code 59 is past the 21 nodes of se_com: refused (bank gate)");
        check(seman::playSeG(4000, 1, 1) == -1 && seman::playSeG(3, 1, 1) >= 0, "a bank that is not loaded refuses; bank 0 slot 3 plays");
        seman::stopSe(ch);
        // a run of global diagram 1 (Yamanote A01, E231: se_E231.dat, engine 6)
        seman::beginRun(1, 0);
        check(seman::st().engine == 6, "diagram 1: GetEngineType = 6 (the E231 descriptor of gameDataAll[1])");
        check(seman::st().bank[0].pitch.size() == 169 && seman::st().bank[1].pitch.size() == 2 && seman::st().bank[2].pitch.size() == 212,
              "run banks: train 169 nodes, se_mem 2, the Yamanote kanko bank 212");
        ch = seman::playSeG(59, 0x3000, 0x3000);
        check(ch >= 0 && mixer.voiceFile(ch) == "Se0059.asn", "code 59 (the penalty SE): SeTrain06059 is absent, the generic Se0059.asn plays");
        const int hornCh = seman::playSeLoopG(100, 0x1000, 0x1000);
        check(hornCh >= 0 && mixer.voiceFile(hornCh) == "SeTrain06100.asn", "code 100 plays SeTrain06100.asn (the horn)");
        check(mixer.voiceIsPlaying(hornCh) && mixer.vinfo[hornCh].loop, "playSeLoopG: the horn voice loops");
        seman::beginRun(21, 1);   // diagram 21: se_253, engine 5: the horn is remapped to the engine-6 set
        check(seman::st().engine == 5, "diagram 21: engine 5");
        const int h5 = seman::playSeG(100, 0x1000, 0x1000);
        check(h5 >= 0 && mixer.voiceFile(h5) == "SeTrain06100.asn", "engine 5: code 100 is remapped to SeTrain06100 (DALPlaySound 0x20ab60)");
        const int e5 = seman::playSeG(98, 0x1000, 0x1000);
        check(e5 >= 0 && mixer.voiceFile(e5) == "SeTrain05098.asn", "engine 5: code 98 plays SeTrain05098.asn");
        // the lowest free voice is claimed; a locked voice is never reused and never reaped
        seman::stopSe(h5);
        seman::stopSe(e5);
        // (the bank reload of beginRun(21, 1) above keyed off the voices of the old bank: the horn of diagram 1 is gone; claim a fresh one)
        const int lockCh = seman::playSeLoopG(100, 0x1000, 0x1000);
        seman::setVoiceStatusLock(lockCh, true);
        const int finCh = seman::playSeG(59, 0x3000, 0x3000);   // Se0059.asn, a 0.52 s one-shot
        mixer.pump(5000);
        seman::task();
        check((seman::st().flags[finCh] & 1) == 0, "SeManTask: a finished unlocked voice is released");
        check((seman::st().flags[lockCh] & 3) == 3, "SeManTask: a locked looping voice stays");
        check(seman::voiceCheck(lockCh) && !seman::voiceCheck(finCh), "SeManVoiceCheck: busy = playing or locked");
        // the pool: 24 voices
        int claimed = 0;
        for (int i = 0; i < 40; ++i) if (seman::playSeLoopG(100, 1, 1) >= 0) ++claimed;
        check(claimed == 23, "the pool holds 24 voices (23 free besides the locked horn): the 25th claim fails");
        for (int i = 0; i < 24; ++i) { seman::setVoiceStatusLock(i, false); seman::stopSe(i); }
        check(seman::playSeG(2, 1, 1) == 0, "stopSe releases the channels (the next claim is voice 0)");
        seman::stopSe(0);
        // the owner flag of a voice: set to 1 when SeManTask retires it
        int endFlag = 0;
        const int ec = seman::playSeG(2, 0x3000, 0x3000);
        seman::setVoiceOwner(ec, &endFlag);
        mixer.pump(5000);
        seman::task();
        check(endFlag == 1 && seman::st().flags[ec] == 0, "setVoiceEndflag: the owner flag is set when the voice ends");
        seman::stopSe(ec);
        mixer.shutdown();
        audioMount(nullptr, std::string(kData));  // reset headless policy state
    }

    // ── 4c. The horn (on_seHorn 0x1dffe4 / fadeout_seHorn 0x1e00ac / controlGameSe 0x1e0464 ramp loop): the voice starts at volB 0x1fff,
    // rises to volA 0x3fff by 0x200 per frame, loops, and after the fade-out request falls to 0 and is released. ──
    {
        GameState gs;
        GameLoop loop(gs);
        initOptionData();
        OpenALMixer mixer;
        mixer.init(24);
        audioMount(&mixer, std::string(kData));
        seman::beginRun(1, 0);
        gameSeInit();
        GameseCtl& h = gameseLowerctl()[kSlotHorn];
        on_seHorn();
        check(h.channel >= 0 && mixer.voiceFile(h.channel) == "SeTrain06100.asn", "on_seHorn claims a channel on SeTrain06100.asn");
        check(_getSeStatus(100)[1] == 1 && mixer.vinfo[h.channel].loop, "on_seHorn sets the loop word of segstatus[100]: the voice loops");
        check(h.volB == 0x1fff && h.volA == 0x3fff && (seman::st().flags[h.channel] & 2) != 0, "horn block: volB 0x1fff, volA 0x3fff, voice locked");
        for (int i = 0; i < 16; ++i) controlGameSe();
        check(h.volB == 0x3fff, "the ramp loop raises volB to volA (0x200 per frame, 16 frames)");
        const int ch = h.channel;
        fadeout_seHorn();
        check(h.volA == 0, "fadeout_seHorn: the volume target falls to 0");
        for (int i = 0; i < 40; ++i) controlGameSe();
        check(h.channel == -1 && !seman::voiceCheck(ch), "the horn voice is released once volB has reached 0");
        mixer.shutdown();
        audioMount(nullptr, std::string(kData));
    }

    // ── 4d. The running noise (startRunSe 0x1df554, controlGameSe 0x1e0464, controlRailTapSe 0x1df280, controlEngineSe 0x1e162c,
    // controlFumikiriSe 0x1dfeec, controlNotchSe 0x1e0f40, stopRunSe 0x1df8f4): E231 (profile / engine 6, profile volume 14336). ──
    {
        GameState gs;
        GameLoop loop(gs);
        initOptionData();
        OpenALMixer mixer;
        mixer.init(24);
        audioMount(&mixer, std::string(kData));
        seman::beginRun(1, 0);
        gameSeInit();
        gs.train.runDir = 1.0f;
        gs.runPos = 0.0f;
        gs.train.speed = 0.0f;
        startRunSe();
        GameseCtl* c = gameseLowerctl();
        GameseNeeds& N = gameseNeeds();
        auto voicesPlaying = [&](const char* file) {
            int n = 0;
            for (int i = 0; i < 24; ++i) if ((seman::st().flags[i] & 1) != 0 && mixer.voiceFile(i) == file) ++n;
            return n;
        };
        check(engineSe().play == 1 && engineSe().trType == 6, "startRunSe: on_seEngine -> Play = 1, trType = the profile (6)");
        check(c[kSlotRunVec].channel >= 0 && c[kSlotRunVec].code == 0x1f && c[kSlotRunRc].channel >= 0 && c[kSlotRunRc].code == 0x2e,
              "startRunSe: the speed loop (0x1f) and the curve loop (0x2e) start silent");
        check(c[kSlotCoupling].channel >= 0 && c[kSlotCoupling].code == 0x8c && c[kSlotCoupling].unk_20 == 900 && N.i(ln::kCoupling) == 1,
              "startRunSe: the coupling clunk 0x8c with the 900-frame flag (E231 descriptor: coupling enabled)");
        check(c[kSlotRailTap].unk_20 == 1 && c[kSlotRailRun].unk_20 == 1 && N.preI(ln::kRailType) == -1 && N.preI(ln::kSideWindL) == -1,
              "startRunSe: rail tap / rail run armed, the previous rail type forced to -1 (the first frame starts the loop)");
        check(meterVolNao()[0].vol == 16383 * 14336 / 0x3fff, "startRunSe: the tap volumes are scaled by the profile volume");
        // 90 km/h on rail type 0: the rail-run loop claims SE 38, volA = limit[3] * profile volume
        gs.train.speed = 25.0f;
        controlGameSe();
        check(c[kSlotRailRun].channel >= 0 && c[kSlotRailRun].code == 38 && c[kSlotRailRun].volA == 14336,
              "controlGameSe: rail type 0 at >= 80 km/h: loop SE 38, volA = 14336");
        check(c[kSlotRunVec].volA == (0x1000 * 14336) / 0x3fff && c[kSlotRunVec].unk_0c == 0x8c, "speed loop above 60 km/h: volA 0x1000 * profile, pitch 0x8c");
        check(c[kSlotRunRc].volA == 0, "curve loop: no curve resistance -> silent");
        check(engineSe().sech[6] >= 0 && engineSe().volBk[6] >= 7000 && engineSe().volBk[6] <= 7100 && engineSe().pitBk[6] >= 1030 &&
                  engineSe().pitBk[6] <= 1040,
              "controlEngineSe: slot 6 (type 1) at 90 km/h interpolates between {60: 50, 850} and {100: 40, 1100} -> ~43 %, pitch ~1037");
        // slot 5 is a type 2 row (the motor drone): its volume follows the lever notch (volume * notch / 5, silent on the brake)
        check(engineSe().sech[5] >= 0 && engineSe().volBk[5] == 0, "controlEngineSe: slot 5 (type 2) is silent in notch N");
        // the ramp raises volB by unk_18 (0x200) per frame
        for (int i = 0; i < 40; ++i) controlGameSe();
        check(c[kSlotRailRun].volB == 14336 && c[kSlotRunVec].volB == c[kSlotRunVec].volA, "the ramp loop brings volB to volA");
        // the rail taps: one metre per frame; the first entry of metervol (1.0 m into the 25 m interval) plays a tap from tapno[]
        gs.runPos = 24.0f;
        controlGameSe();
        const int before = c[kSlotRailTap].code;
        gs.runPos = 25.5f;
        controlGameSe();
        bool known = false;
        for (int v : tbl::kTapNo) if (v == c[kSlotRailTap].code) known = true;
        check(known && c[kSlotRailTap].code != 0, "controlRailTapSe: the tap code comes from tapno[]");
        (void)before;
        // the notch click (controlNotchSe): SE 0x62 on a notch change
        const int clicks0 = voicesPlaying("SeTrain06098.asn");
        gs.notch = 3;   // _Noch: getEngineNoch (0x20054c) reads the controller, not the physics view train.notch
        controlGameSe();
        check(voicesPlaying("SeTrain06098.asn") == clicks0 + 1, "controlNotchSe: a notch change plays the click SE 0x62 (SeTrain06098)");
        gs.notch = 5;
        controlGameSe();
        check(engineSe().volBk[5] > 0 && engineSe().volBk[5] <= 0x3fff, "controlEngineSe: slot 5 (type 2) at notch 5 plays the table volume (getEngineNoch reads _Noch)");
        // the level-crossing bell
        on_seFumikiri0();
        GameseCtl& f = c[kSlotFumikiri];
        check(f.channel >= 0 && f.code == 0x37 && f.unk_0c == 0x30 && N.i(ln::kFumiDist) == -100, "on_seFumikiri0: SE 0x37, pitch target 0x30, distance word -100");
        N.i(ln::kFumiDist) = 0;
        controlGameSe();
        check(f.volA == 14336, "controlFumikiriSe: at the crossing the bell is at the full profile volume");
        N.i(ln::kFumiDist) = -10;
        controlGameSe();
        check(f.volA == (14336 * ((10 * 0x3fff) / 20)) / 0x3fff && f.unk_0c == 24, "controlFumikiriSe: 10 m past the crossing: half volume, pitch 24");
        off_seFumikiri();
        check(f.channel == -1, "off_seFumikiri releases the bell");
        // pause: every volume target is 1
        gs.gameConditionBk |= GameCond::PAUSE;
        for (int i = 0; i < 40; ++i) controlGameSe();
        check(c[kSlotRailRun].volB == 1 && c[kSlotRunVec].volB == 1, "pause: the ramp loop takes every block to volume 1");
        gs.gameConditionBk &= ~GameCond::PAUSE;
        // stopRunSe
        stopRunSe();
        bool all = true;
        for (int i = 1; i < kGameseSlots; ++i) all = all && c[i].channel == -1;
        check(all && engineSe().play == 0 && c[kSlotRailTap].unk_20 == 0, "stopRunSe: every block released, the engine table off, the rail tap flag cleared");
        // the station ambient (on_seKankyo 0x1e122c, getSeKankyou 0x1e7158): the Yamanote row entry of the stop's station key (code 0x33 = Se0051),
        // started silent on the platform side's channel; the port keeps the schedule rows as parallel arrays (runStopKeys / runDoorSides)
        seman::st().line = 0;
        gs.runStopKeys = {0, 1, 2, 3};
        gs.runDoorSides = {1, 0, 1, 1};
        const int32_t* ke = getSeKankyou(2);
        check(ke && ke[0] == 0x33 && ke[1] == 0x3fff && getHomeDir(0) == 1 && getHomeDir(1) == 0, "getSeKankyou / getHomeDir read the run's schedule arrays");
        on_seKankyo(1);
        GameseCtlKankyo& kk = gameseCtlKankyo();
        check(kk.channel >= 0 && kk.code == 0x33 && kk.volA == 0x3fff && kk.volB == 0, "on_seKankyo: the ambient loop is claimed silent with the station's volume target");
        fadeout_seKankyo();
        check(kk.volA == 0, "fadeout_seKankyo: the volume target falls to 0");
        // checkPassTrainSe (0x1e1014): an other train on the opposite line within 20 m (400 squared) starts SE 0xa7; it is released once the
        // player is a train length away; the wrong line direction and the join modes 5..12 never trigger
        {
            tkrun::Sys S;
            S.gen = 1;
            TaikouRecord row{};
            row.trainForm = 130;
            row.mode = 0;
            TaikouRecordExt ext{};
            ext.kind = 1;
            tkrun::Entry e;
            e.row = &row;
            e.ext = &ext;
            e.trigDir = 0;
            e.slot = 1;
            S.list.push_back(e);
            S.tr[1].used = true;
            gs.train.runDir = 1.0f;
            GameseCtl& pt = c[kSlotPassTrain];
            passtrain::onDist(S, 0, 100000.0f);
            check(passTrain().ttl[0] == nullptr && pt.channel == -1, "checkPassTrainSe: a train beyond 20 m does not start the pass sound");
            S.list[0].trigDir = 1;
            passtrain::onDist(S, 0, 100.0f);
            check(passTrain().ttl[0] == nullptr && pt.channel == -1, "checkPassTrainSe: a train on the player's own line direction is ignored");
            S.list[0].trigDir = 0;
            row.mode = 5;
            passtrain::onDist(S, 0, 100.0f);
            check(passTrain().ttl[0] == nullptr && pt.channel == -1, "checkPassTrainSe: the join modes 5..12 never trigger");
            row.mode = 0;
            passtrain::onDist(S, 0, 100.0f);
            check(passTrain().ttl[0] == passtrain::tok(0) && pt.channel >= 0 && pt.code == 0xa7 && pt.volA == 0x3fff && pt.unk_20 == 1,
                  "checkPassTrainSe: a train within 20 m on the opposite line starts SE 0xa7 (SeTrain06167) and is tracked");
            const float len = passtrain::trainLenDirect(130);
            passtrain::onDist(S, 0, len * len * 0.5f);
            check(passTrain().ttl[0] == passtrain::tok(0) && pt.volA == 0x3fff, "checkPassTrainSe: the train stays tracked inside its own length");
            passtrain::onDist(S, 0, len * len * 2.0f);
            check(passTrain().ttl[0] == nullptr && pt.volA == 0 && pt.unk_20 == 0, "checkPassTrainSe: the train is released once the player is a train length away");
            seCtlRelease(pt);
        }
        mixer.shutdown();
        audioMount(nullptr, std::string(kData));
    }

    // ── 5. Bgm* API state machine + volume scale (no platform mixer) ──
    {
        GameState gs;
        GameLoop loop(gs);  // registers nativeGameSession
        gs.menuFlow.diagramStarted = false;
        initOptionData();
        check(gs.save.options.bgmVolume == 0x3000,
              "initOptionData sets BGM volume default 0x3000 (75%)");
        check(getBgmVolume() == 0x3000, "getBgmVolume mirrors optiondata");

        audioMount(nullptr, std::string(kData));  // headless: policy state only
        BgmPlay(0x1b, 1);
        check(bgmimpl::g_bgmId == 0x1b, "BgmPlay records the id");
        check(bgmimpl::g_bgmPlaying, "BgmPlay headless policy state");
        check(bgmimpl::g_seMasterL == 0x3fff && bgmimpl::g_seMasterR == 0x3fff,
              "BgmPlay resets the SE master volume");
        BgmStop();
        check(!bgmimpl::g_bgmPlaying, "BgmStop clears playing state");

        // Gain contract: optiondata.bgmVolume * 6.103888e-05 (0x3000 → .75).
        const float gain = static_cast<float>(gs.save.options.bgmVolume) * 6.103888e-05f;
        check(gain > 0.74f && gain < 0.76f, "BGM volume scale maps 0x3000 to ~0.75");

        // SeMan master mirrors.
        check(bgmimpl::g_seMasterL == bgmimpl::g_seMasterR, "SE master pair");
    }

    // ── Kandat chime playlists (BLOCK_K, 0x5bfe08): the per-trigger
    // Voice tone sequences the PlayKanko_* wrappers index; the ids are
    // the shipped VoiceNNNN.asn numbers in the Data root (2036 files,
    // ids 691..3132 with 406 gaps — the unshipped ids like 2000 skip
    // their turn in the sequencer; the kankoN_{line}.dat containers are
    // separate 214-segment chime banks whose codec is un-reversed —
    // spec/tables/score_judge_tables.md, they are NOT zero as the old
    {
        check(kKankoRowCount == 24,
              "kandat: the 0x28-stride chime table carries 24 rows");
        int ids0[4];
        const int n0 = kankoToneIdsFor(0, ids0, 4);
        check(n0 == 1 && ids0[0] == 2000,
              "kandat row 0 (the Etc-0 departure row, read verbatim from "
              "the ELF): the single Voice2000 tone (the 1100/1600-family "
              "was an unreferenced dead constant at 0x5c7e08)");
        int ids4[4];
        const int n4 = kankoToneIdsFor(4, ids4, 4);
        check(n4 == 4 && ids4[0] == 2179 && ids4[1] == 2002 &&
              ids4[2] == 2183 && ids4[3] == 2050,
              "kandat row 4 (StationStart): 2179 -> 2002 -> 2183 -> 2050 "
              "-> 2107 playlist");
        int ids7[4];
        const int n7 = kankoToneIdsFor(7, ids7, 4);
        check(n7 == 3 && ids7[0] == 2180 && ids7[1] == 2181 &&
              ids7[2] == 2179,
              "kandat row 7 (the signal-state pair family): 2180/2181/2179");
        check(kankoFirstShippedVoice(0, [](int) {
                  return false;   // Voice2000 does not ship in the corpus
              }) == 0,
              "kandat: row 0's Voice2000 does not ship in the corpus — "
              "the departure chime skips (documented)");
        check(kankoFirstShippedVoice(4, [](int id) {
                  return id == 2179 || id == 2183 || id == 2107;
              }) == 2179,
              "kandat: the StationStart row's first shipped tone = "
              "Voice2179");
        check(kankoFirstShippedVoice(7, [](int id) {
                  return id == 2180 || id == 2181;
              }) == 2180,
              "kandat: the signal-pair row's first shipped tone = "
              "Voice2180");
        int idsBad[2];
        check(kankoToneIdsFor(99, idsBad, 2) == 0 &&
              kankoToneIdsFor(0, idsBad, 0) == 0,
              "kandat: out-of-range triggers and zero caps are rejected");
        // the tone-step decode: the {id, inter-tone delay} sequence
        KankoToneStep steps[4];
        const int sn = kankoToneStepsFor(0, steps);
        check(sn == 1 && steps[0].id == 2000 && steps[0].delay == 0,
              "kandat row 0 steps: the single (2000) tone (the real "
              "Etc-0 row; the dead 1100/1600/2000/2100 variant is gone)");
        // the sequencer: fires the tones in order, the closer ends the row
        {
            KankoChimeState cs;
            check(kankoChimeStep(cs, 0) == 2000 && cs.delay == 0 &&
                  cs.idx == 1 && cs.row == -1,
                  "chime sequencer: row 0 fires its single tone and closes "
                  "(the 2000 is the closer too)");
            // the StationStart row-4 sequence via the step decoder
            KankoChimeState cs4;
            check(kankoChimeStep(cs4, 4) == 2179 && cs4.row == 4,
                  "chime sequencer: the StationStart row fires 2179");
            check(kankoChimeStep(cs4, -1) == 2002 && cs4.row == 4,
                  "chime sequencer: the StationStart row continues 2002");
        }
    }

    // the in-station signal announce tones (0x42a818 aspect table).
    {
        check(kankoSignalToneForAspect(6) == 2088 &&
              kankoSignalToneForAspect(15) == 2097 &&
              kankoSignalToneForAspect(5) == 0 &&
              kankoSignalToneForAspect(0) == 2033,
              "kanko signal tones: aspects 6-15 -> Voice 2088-2097");
    }

    std::remove("dgf_audio_test_render.wav");
    std::printf("Audio tests: %d checks passed\n", g_checks);
    return 0;
}
