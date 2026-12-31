// job_pool.h — Parallel draw-job pool (clean-room implementation of the
// ALJobPool architecture recovered in BLOCK_J_RENDERING.md J17/J18).
// Spec: BLOCK_J_RENDERING.md J17 ("NEW: Sprite/2D drawing runs on a parallel
//       job pool"), J18 (job-pool 3D model draws, live-confirmed stacks).
//
// This is NEW code written against the spec, not decompiled C.
//
// Live-recovered worker path (gdb, all sprite AND model draws):
//
//   ALJobPoolThread::DoRun (0x359810)                  worker threads
//     └─ ALScreenImpGLES::JobFuncScreenDraw (0x3873dc)
//          ├─ write opcode 0x3D LastPacketOrder = job order   (submission tag)
//          ├─ call the job's screen-draw virtual               (draw producer)
//          └─ ALDrawPacketGLES::SetReady                       (signal consumer)
//
// JobFuncScreenDraw semantics from the decompile: the job carries a draw
// callback; before running it the worker stamps the shared packet buffer with
// the job's submission order (opcode 0x3D), so the single render thread can
// replay producer batches in submit order regardless of which worker ran them.
//
// The clean-room JobPool gives producers the same contract:
//   pool.runScreenDraw(writer, mutex, fn) → a worker locks the per-frame
//   writer, stamps the current submission order (0x3D), runs fn (the draw
//   producer, which appends packet records), and signals the job's completion
//   (SetReady-equivalent). Callers block until the job is done, matching the
//   original's job-with-completion handshake. Workers park on the queue when
//   idle and wake on enqueue; shutdown joins all workers.

#pragma once
#include "draw_packet.h"
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>

namespace dgf {

// A draw job: the producer function that appends packet records into the
// per-frame packet writer. Called on a pool worker thread.
using ScreenDrawFn = std::function<void(DrawPacketWriter&)>;

class JobPool {
public:
    explicit JobPool(int workerCount = 3)
        : workerCount_(workerCount > 0 ? workerCount : 1) {}

    ~JobPool() { shutdown(); }

    JobPool(const JobPool&) = delete;
    JobPool& operator=(const JobPool&) = delete;

    // Start the worker threads. Safe to call once; no-op if already started.
    void start() {
        std::lock_guard<std::mutex> lock(startMtx_);
        if (started_) return;
        started_ = true;
        for (int i = 0; i < workerCount_; ++i) {
            workers_.emplace_back([this] { workerRun(); });
        }
    }

    // Submit a screen-draw job. A worker locks [writerMutex], stamps the
    // submission order (opcode 0x3D) into [writer], runs fn (which appends
    // packet records), then signals completion (SetReady). Blocks until the
    // job finished — the pooled job-with-completion handshake of the original.
    void runScreenDraw(DrawPacketWriter& writer, std::mutex& writerMutex,
                       ScreenDrawFn fn) {
        // 2026-10-05 (366g): the Mesa-on-Xvfb 32-bit wedge bypass — under
        // DGF_INLINE the job runs synchronously on the caller thread (the
        // same packet output, the same 0x3D tag), skipping the queue+wait
        // handshake that deadlocks when the worker pool shares the wedged
        // GL context. The render thread's own submitFrame already has the
        // DGF_INLINE headless drain on the main path.
        static const bool inlineBypass = [] {
            const char* e = std::getenv("DGF_INLINE");
            return e && e[0] == '1';
        }();
        const uint32_t order = nextOrder_.fetch_add(1, std::memory_order_relaxed);
        if (inlineBypass) {
            std::lock_guard<std::mutex> wl(writerMutex);
            writer.addLastPacketOrder(order);
            fn(writer);
            return;
        }
        Job job;
        job.order = order;
        job.fn = [&writer, &writerMutex, order, fn = std::move(fn)]() {
            std::lock_guard<std::mutex> wl(writerMutex);
            writer.addLastPacketOrder(order);  // opcode 0x3D submission tag
            fn(writer);
        };
        job.ready = std::make_shared<std::atomic<bool>>(false);
        job.cv = std::make_shared<std::condition_variable>();
        job.mtx = std::make_shared<std::mutex>();

        // Local aliases: the Job is moved into the queue below (the move
        // nulls the caller's shared_ptrs), and the caller still needs the
        // completion handshake objects after the move.
        auto ready = job.ready;
        auto cv = job.cv;
        auto mtx = job.mtx;

        {
            std::lock_guard<std::mutex> lock(queueMtx_);
            queue_.push_back(std::move(job));
        }
        queueCv_.notify_one();

        std::unique_lock<std::mutex> jl(*mtx);
        cv->wait(jl, [&] { return ready->load(std::memory_order_acquire); });
    }

    void shutdown() {
        {
            std::lock_guard<std::mutex> lock(queueMtx_);
            if (stopped_) return;
            stopped_ = true;
        }
        queueCv_.notify_all();
        for (auto& t : workers_) {
            if (t.joinable()) t.join();
        }
        workers_.clear();
        started_ = false;
    }

    size_t workerCount() const { return workers_.size(); }
    uint32_t orderCounter() const { return nextOrder_.load(std::memory_order_relaxed); }

private:
    struct Job {
        uint32_t order = 0;
        std::function<void()> fn;
        std::shared_ptr<std::atomic<bool>> ready;
        std::shared_ptr<std::condition_variable> cv;
        std::shared_ptr<std::mutex> mtx;
    };

    void workerRun() {
        for (;;) {
            Job job;
            {
                std::unique_lock<std::mutex> lock(queueMtx_);
                queueCv_.wait(lock, [this] {
                    return stopped_ || !queue_.empty();
                });
                if (stopped_ && queue_.empty()) return;
                if (queue_.empty()) continue;
                job = std::move(queue_.front());
                queue_.pop_front();
            }

            if (job.fn) job.fn();

            if (job.ready) {
                // Publish the completion under the job's mutex. runScreenDraw tests `ready` and then blocks in
                // cv->wait while holding that mutex; a store + notify without it can land between the predicate
                // check and the block and be lost, which hangs the main loop forever (every thread parked in a
                // futex: seen on the loaded RPi5 lane, f=85 of a capture run). The shared_ptr copies keep the
                // cv/mutex alive for the notify after the waiter returned.
                {
                    std::lock_guard<std::mutex> done(*job.mtx);
                    job.ready->store(true, std::memory_order_release);
                }
                job.cv->notify_one();
            }
        }
    }

    int workerCount_;
    std::atomic<uint32_t> nextOrder_{0};
    std::vector<std::thread> workers_;
    std::mutex queueMtx_;
    std::condition_variable queueCv_;
    std::deque<Job> queue_;
    bool stopped_ = false;
    bool started_ = false;
    std::mutex startMtx_;
};

}  // namespace dgf
