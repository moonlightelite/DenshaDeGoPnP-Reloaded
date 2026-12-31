// taikou_read_wait.h - when the other trains' model read ends, in sim frames.
//
// The original loads a train's model asynchronously (queueTrainModelTime 0x1b3a64 posts the file reads, CdFileDevelopTask works them on its own
// thread; __readwait 0x1b5524 polls checkTrainReady 0x1b3918 once per game tick) and startMapFunc's prologue (0x1e9968)
// `checkTaikouRead() == 1 || ++morimori_wait < 0x3c` holds the departure intro, with the game clock frozen, until every taikou train is ready. How many
// ticks that takes in the original depends on the read speed of the device, which is fine for a player and fatal for a captured frame: the port decodes
// the formation on a worker thread, and in the fixed-step lanes (DGF_FIXED_DT_MS, one loop = a fixed number of sim frames whatever the wall time) a cold,
// loaded run (first swap after 50 s) entered the departure 65 sim frames later than a warm one, so the intro unfroze the clock 65 frames later and every HUD
// value derived from it (the clock digits, the navi strip's fade phase) differed at the same swap (draw_stream_diff_2026-11-10.md section 10); the HUD updaters
// themselves are all once-per-sim-frame (hudsp::hudFrame), none reads the wall clock or the swap count.
//
// The rule: in a fixed-step run the read lands exactly `fixedTicks` sim frames after the request (blocking on the decode thread when it has not
// finished by then), so the number of sim frames the hold lasts no longer depends on the machine. Real-time play (fixedTicks < 0) keeps the
// asynchronous landing, like the original's. The tick count is a lane convention, not a measurement of the original (whose read time is the device's I/O
// time): the default 0 is what the warm RPi5 lane did within 6 sim frames (natural landing 6 frames after the request, Osaki gate frame md5 unchanged).
#pragma once

#include <cstdlib>

namespace dgf::tkrun {

enum class ReadStep { Wait, Land, BlockThenLand };

// fixedTicks < 0: the wall-time landing (decodeDone decides). Otherwise: wait until `tick - launchTick >= fixedTicks`, then land (waiting for the decode
// thread first when it is not done).
inline ReadStep readWaitStep(int fixedTicks, int tick, int launchTick, bool decodeDone) {
    if (fixedTicks < 0) return decodeDone ? ReadStep::Land : ReadStep::Wait;
    if (tick - launchTick < fixedTicks) return ReadStep::Wait;
    return decodeDone ? ReadStep::Land : ReadStep::BlockThenLand;
}

// The lane's choice from the environment: DGF_FIXED_DT_MS > 0 (fixed-step run) selects the deterministic landing; DGF_TAIKOU_READ_FRAMES overrides its
// tick count (-1 = the natural wall-time landing even in a fixed-step run, an A/B aid). Default tick count: kDefaultFixedReadTicks.
inline constexpr int kDefaultFixedReadTicks = 0;
inline int readTicksFromEnv(const char* fixedDtMs, const char* readFrames) {
    if (!(fixedDtMs != nullptr && std::atoi(fixedDtMs) > 0)) return -1;
    return readFrames != nullptr ? std::atoi(readFrames) : kDefaultFixedReadTicks;
}

}  // namespace dgf::tkrun
