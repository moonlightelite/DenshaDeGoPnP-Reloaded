// frame_pacer.h - a 60 Hz presentation pacer (host pacing, no counterpart in the binary's logic).
//
// What the original does (Ghidra + Binary Ninja, read 2026-10-27): GameTask (0x1e718c) ends every game frame with ttDelayTask(1)
// (0x198e1c = one ALYield_() per count, a cooperative fiber yield). The draw thread replays the frame's packets and calls eglSwapBuffers
// (EGL's swap interval defaults to 1) before it signals DrawThreadSema, which the game fiber waits on. So the original is lock-stepped to
// its display: one game step per presented frame, one present per vblank (60 Hz), and no interpolation anywhere (the camera and the poses
// are computed once per game step and drawn as they are).
//
// This port's main loop steps the sim from the wall clock (FrameTimer::frameNs: exactly 60 steps per second, 1 step per iteration when
// the loop runs at 60 Hz) and presents once per iteration. Two host things stand between that and the original's lock-step on a PC:
//   * the display may not block the swap (the vsync request used to be made before any GL context existed and failed; some drivers
//     queue several frames in windowed mode and return from the swap at once);
//   * a loop that is not locked runs its iterations at an uneven pace (a long and a short one in a row), and the wall-clock step then
//     runs 0 or 2 sim steps in an iteration: a frame that repeats the last state or skips one (a visible hitch on a curve).
// The pacer is the second guard: it delays each present to an absolute 1/60 s grid, so the iterations (which start right after the
// previous present) are 1/60 s apart whatever the frame costs (while it costs less than 1/60 s). The grid is absolute (a slot every
// 1e9/60 ns from the first present, computed without accumulating rounding), so one late frame is caught up by the next one instead of
// shifting the grid; a frame more than a whole slot late (a hitch, a load, a debugger) re-anchors the grid on that frame.
//
// schedule() is the pure logic on an injected clock (the unit test drives it with synthetic times); wait() is the steady-clock wait:
// a coarse sleep, then a short spin on the clock (the OS sleep alone overshoots by up to a millisecond or two).
#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>
#include <thread>

namespace dgf {

// Diagnostic (DGF_CAMLOG's I lines): how late the last paced present was against its slot, in ns (>= 0; a frame that missed its slot
// shows how much), and how many presents re-anchored the grid so far.
inline std::atomic<int64_t> g_pacerLastLateNs{0};
inline std::atomic<int64_t> g_pacerReanchors{0};

class FramePacer {
public:
    static constexpr int64_t kNsPerSecond = 1000000000;
    // fps: the grid rate (60 = the original's frame rate, GameTask's one game frame per ttDelayTask(1)). spinNs: the part of the wait done by spinning on
    // the clock; 2 ms is a host constant with no counterpart in the binary (the OS sleep alone overshoots by up to a millisecond or two on Windows).
    explicit FramePacer(int fps = 60, int64_t spinNs = 2000000) : fps_(fps > 0 ? fps : 60), spinNs_(spinNs) {}

    // The time (same clock as readyNs, in ns) the frame whose rendering finished at readyNs is to be presented at; advances the grid.
    int64_t schedule(int64_t readyNs) {
        if (!anchored_) {   // the first frame goes out at once and defines the grid
            anchored_ = true;
            anchorNs_ = readyNs;
            slot_ = 1;
            return readyNs;
        }
        int64_t target = slotNs(slot_);
        if (target - readyNs > kNsPerSecond / fps_) {   // the clock jumped back or the grid ran far ahead: never wait more than a slot
            anchorNs_ = readyNs;
            slot_ = 1;
            return readyNs;
        }
        if (readyNs <= target) {   // on time: wait for the slot
            ++slot_;
            return target;
        }
        if (readyNs - target < kNsPerSecond / fps_) {   // late by less than a slot: present now, the grid stays (the next frame catches up)
            ++slot_;
            return readyNs;
        }
        anchorNs_ = readyNs;   // a whole slot or more late: re-anchor on this frame
        slot_ = 1;
        g_pacerReanchors.fetch_add(1, std::memory_order_relaxed);
        return readyNs;
    }

    // Blocks until the present time of a frame that is ready now (steady clock). Returns the nanoseconds waited.
    int64_t wait() {
        const int64_t ready = nowNs();
        const int64_t target = schedule(ready);
        if (target <= ready) { g_pacerLastLateNs.store(0, std::memory_order_relaxed); return 0; }
        const int64_t coarse = target - spinNs_;
        if (coarse > ready) std::this_thread::sleep_for(std::chrono::nanoseconds(coarse - ready));
        while (nowNs() < target) std::this_thread::yield();
        const int64_t done = nowNs();
        g_pacerLastLateNs.store(done - target, std::memory_order_relaxed);
        return done - ready;
    }

    static int64_t nowNs() {
        return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }

private:
    // slot k of the grid, k * 1e9 / fps ns after the anchor (one division per slot: no rounding drift)
    int64_t slotNs(int64_t k) const { return anchorNs_ + (k * kNsPerSecond) / fps_; }

    int fps_;
    int64_t spinNs_;
    bool anchored_ = false;
    int64_t anchorNs_ = 0;
    int64_t slot_ = 1;
};

}  // namespace dgf
