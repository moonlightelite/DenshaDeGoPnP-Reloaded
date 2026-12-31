// render_thread.h — Single render-thread consumer (clean-room implementation
// of ALDrawPacketGLES::DrawThreadFunc / ExecPacketMain recovered in
// BLOCK_J_RENDERING.md J17/J18).
// Spec: BLOCK_J_RENDERING.md J17 (DrawThreadFunc loop 0x3942f0),
//       J18 (single consumer, job-pool producers, order tags).
//
// This is NEW code written against the spec, not decompiled C.
//
// Recovered render-thread loop (J17, confirmed live — Thread 13):
//   1. init GL context on this thread (the ONLY thread that touches GL)
//   2. loop:
//      a. check thread termination
//      b. lock DrawThreadMutex
//      c. scan packet queues for one matching CurrentOrder
//      d. when found: CurrentOrder = CurrentOrder + 1, mark the queue's order slot
//      e. ExecPacketMain until opcode 0x3B (end-of-frame marker) — replay draw
//      f. unlock, signal DrawThreadSema
//
// The clean-room RenderThread hardens the lock/scan/execute into a condition
// variable: producers submit a completed frame (packet writer + order tag), the
// render thread wakes, replays the frame through DrawPacketExecutor into the
// GL sink (the only GL touch), then signals completion. Order tags (0x3D from
// the job pool, 0x3C queue advance) are preserved in the recorded stream, so a
// replaying executor sees them in submit order exactly as in the original.
// The frame-end present (0x3A in the recovered stream) is the loop's own step
// after ExecPacketMain stops at the 0x3B marker; the sink's onSwapBuffers is
// called once per consumed frame.
//
// Threading contract (PORTING_SPEC §4.4): the render thread OWNS the GL
// context. Producers never call GL — they only append packets. This header is
// GL-agnostic: the sink is injected, which keeps it testable headless (tests
// use a recording sink; the game passes the GLRenderer sink).

#pragma once
#include "draw_packet.h"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>

namespace dgf {

// A completed, order-tagged frame batch produced by game logic / job pool.
struct RenderFrame {
    uint32_t order = 0;
    std::shared_ptr<DrawPacketWriter> packets;
};

class RenderThread {
public:
    explicit RenderThread(DrawCommandSink* sink) : sink_(sink) {}
    ~RenderThread() { stop(); }

    RenderThread(const RenderThread&) = delete;
    RenderThread& operator=(const RenderThread&) = delete;

    // Optional per-frame hook run on the render thread right before the packet
    // replay (e.g. SDL_GL_MakeCurrent or viewport query on the GL thread).
    using FrameStartFn = std::function<void()>;
    void setFrameStartHook(FrameStartFn fn) { frameStart_ = std::move(fn); }

    // Optional hook run on the render thread after the replay and right before the present (onSwapBuffers): the 60 Hz frame pacer
    // (platform/frame_pacer.h). The submitting thread is blocked until the present is done, so the hook paces the whole loop.
    using PrePresentFn = std::function<void()>;
    void setPrePresentHook(PrePresentFn fn) { prePresent_ = std::move(fn); }

    void start() {
        std::lock_guard<std::mutex> lock(startMtx_);
        if (started_) return;
        stopped_ = false;
        started_ = true;
        thread_ = std::thread([this] { runLoop(); });
    }

    // Producer side: hand a completed frame to the render thread. Blocks until
    // the render thread consumed (replayed) it — the "signal DrawThreadSema"
    // completion handshake from the original loop. If the render thread is not
    // running (headless / init failed) the frame is replayed synchronously so
    // producers never stall.
    void submitFrame(RenderFrame frame) {
        std::unique_lock<std::mutex> lock(producerMtx_);
        if (!started_) {
            // Headless drain: replay immediately through the sink.
            if (frame.packets && sink_) {
                DrawPacketExecutor executor;
                executor.execFrame(*frame.packets, *sink_);
                sink_->onSwapBuffers();
            }
            return;
        }
        pending_ = std::move(frame);
        hasPending_ = true;
        inFlight_ = true;   // cleared only AFTER the replay + present completes
        frameCv_.notify_all();
        // Wait for the replay to FINISH, not merely to be dequeued. The
        // previous version waited on `hasPending_` under a second, unrelated
        // mutex: the render thread clears `hasPending_` the instant it pops
        // the frame, before executing a single packet, so submitFrame returned
        // while the replay was still in flight. The producer then went on to
        // build the next frame — running writeScenePackets/writeHudPackets on
        // the job-pool workers, mutating GLRenderer state — concurrently with
        // the render thread replaying into that same GLRenderer. Whether that
        // corrupted a frame was pure scheduling luck, which is exactly the
        // "three environments, three different broken pictures" signature.
        // Using two mutexes also made a lost wakeup possible (render thread
        // notifies doneCv_ before the producer starts waiting on it) — a
        // latent permanent hang. One mutex, one flag, cleared after the work.
        doneCv_.wait(lock, [this] { return stopped_ || !inFlight_; });
    }

    void stop() {
        {
            std::lock_guard<std::mutex> lock(producerMtx_);
            if (!started_ || stopped_) return;
            stopped_ = true;
        }
        frameCv_.notify_all();
        doneCv_.notify_all();
        if (thread_.joinable()) thread_.join();
        started_ = false;
    }

    bool running() const { return started_ && !stopped_; }
    uint64_t framesConsumed() const { return framesConsumed_.load(); }

private:
    void runLoop() {
        std::unique_lock<std::mutex> lock(producerMtx_);
        for (;;) {
            frameCv_.wait(lock, [this] { return stopped_ || hasPending_; });
            if (stopped_) return;

            RenderFrame frame = std::move(pending_);
            hasPending_ = false;
            lock.unlock();

            if (frameStart_) frameStart_();
            if (frame.packets && sink_) {
                // Diagnostic (DGF_FRAMETIME=<ms>): report replay wall time and
                // packet-stream size for frames slower than the threshold.
                static const long kSlowMs = [] {
                    const char* e = std::getenv("DGF_FRAMETIME");
                    return e ? std::atol(e) : 0L;
                }();
                const auto t0 = std::chrono::steady_clock::now();
                DrawPacketExecutor executor;
                executor.execFrame(*frame.packets, *sink_);
                if (prePresent_) prePresent_();
                // J17 frame-end: ExecPacketMain stopped at the 0x3B marker;
                // the loop's own present step (0x3A in the recovered stream).
                sink_->onSwapBuffers();
                if (kSlowMs > 0) {
                    const long ms = static_cast<long>(
                        std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::steady_clock::now() - t0).count());
                    if (ms >= kSlowMs) {
                        int top[3] = {-1, -1, -1};
                        for (int o = 0; o < 256; ++o) {
                            for (int k = 0; k < 3; ++k) {
                                if (top[k] < 0 ||
                                    executor.totalMs_[o] > executor.totalMs_[top[k]]) {
                                    for (int j = 2; j > k; --j) top[j] = top[j - 1];
                                    top[k] = o;
                                    break;
                                }
                            }
                        }
                        std::printf("[frametime] %ld ms, packet bytes %zu, "
                                    "worst op 0x%02x idx %zu %.1f ms | "
                                    "top 0x%02x %.0f 0x%02x %.0f 0x%02x %.0f\n",
                                    ms, frame.packets->data().size(),
                                    executor.worstOp_, executor.worstIdx_,
                                    executor.worstMs_,
                                    top[0], executor.totalMs_[top[0]],
                                    top[1], executor.totalMs_[top[1]],
                                    top[2], executor.totalMs_[top[2]]);
                        std::fflush(stdout);
                    }
                }
            }
            framesConsumed_.fetch_add(1, std::memory_order_relaxed);

            lock.lock();
            inFlight_ = false;
            doneCv_.notify_all();  // signal DrawThreadSema — under the lock,
                                   // so the producer cannot miss the wakeup.
        }
    }

    DrawCommandSink* sink_;
    std::thread thread_;
    std::mutex producerMtx_;
    std::condition_variable frameCv_;
    std::condition_variable doneCv_;
    std::mutex startMtx_;
    RenderFrame pending_;
    std::atomic<uint64_t> framesConsumed_{0};
    bool started_ = false;
    bool stopped_ = false;
    bool hasPending_ = false;
    bool inFlight_ = false;   // set at submit, cleared after replay+present
    FrameStartFn frameStart_;
    PrePresentFn prePresent_;
};

}  // namespace dgf
