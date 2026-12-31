// perf_probe.h — lane profiling probes and the cached-environment helper.
//
// This is NEW code (no original counterpart): measurement only, default off.
//
//   DGF_PERF=1            wall-clock phase timers of the main loop (sim / packet build / submit+replay)
//                         plus VmRSS/VmHWM, printed every 30 loop iterations as "[perf] ..." lines
//   DGF_UPLOAD_STATS=1    one "[up] ..." line per swap: draws, glBufferData and glTexImage2D calls/bytes and how
//                         many of them re-upload bytes identical to the previous upload into the same object
//   DGF_PERF_LEGACY=1     restore the pre-optimisation behaviour of ALL changes made for the perf lane (A/B in one
//                         binary); DGF_PERF_OFF=getenv,lect,... switches single features off;
//                         DGF_PERF_ON=owned,planes,quads switches the opt-in features on (default: the copy path and no
//                         coalescing)
//                         (getenv: cached environment tests in the replay hot paths; quads: flat-quad run coalescing;
//                         lect: resident lect-plane textures)
//
// The replay handlers of GLRenderer (the DrawCommandSink) used to call std::getenv() ~20 times per draw; getenv walks
// the whole environment on every call. DGF_ENV_FLAG(name) caches the presence test in a function-local static.
#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <unordered_map>
#include <vector>

namespace dgf {
namespace perf {

// DGF_PERF_LEGACY=1: the pre-perf-lane behaviour (read once).
inline bool legacy() {
    static const bool v = std::getenv("DGF_PERF_LEGACY") != nullptr;
    return v;
}

// A perf-lane feature is on unless DGF_PERF_LEGACY is set or its name appears in DGF_PERF_OFF (comma list).
// Call once per site (cache the result in a function-local static).
inline bool featureOn(const char* name) {
    if (legacy()) return false;
    const char* off = std::getenv("DGF_PERF_OFF");
    if (!off) return true;
    const size_t n = std::strlen(name);
    for (const char* p = off; (p = std::strstr(p, name)) != nullptr; p += n) {
        const bool startOk = (p == off) || p[-1] == ',';
        const bool endOk = p[n] == '\0' || p[n] == ',';
        if (startOk && endOk) return false;
    }
    return true;
}

// An OPT-IN perf-lane feature is on only when its name appears in DGF_PERF_ON (comma list) and DGF_PERF_LEGACY is not set.
// The texture handovers (owned, planes) are opt-in: the forced-miss gate showed that a dropped completion leaves no re-emit
// source on the handover path (see local/research/area_perf_2026-10-17.md).
inline bool featureOptIn(const char* name) {
    if (legacy()) return false;
    const char* on = std::getenv("DGF_PERF_ON");
    if (!on) return false;
    const size_t n = std::strlen(name);
    for (const char* p = on; (p = std::strstr(p, name)) != nullptr; p += n) {
        const bool startOk = (p == on) || p[-1] == ',';
        const bool endOk = p[n] == '\0' || p[n] == ',';
        if (startOk && endOk) return true;
    }
    return false;
}

inline bool enabled() {
    static const bool v = std::getenv("DGF_PERF") != nullptr;
    return v;
}

inline double nowSec() {
    using clock = std::chrono::steady_clock;
    static const clock::time_point t0 = clock::now();
    return std::chrono::duration<double>(clock::now() - t0).count();
}

// /proc/self/status field in kB (VmRSS, VmHWM), 0 when unavailable.
inline long procStatusKB(const char* key) {
    std::FILE* f = std::fopen("/proc/self/status", "r");
    if (!f) return 0;
    char line[256];
    long v = 0;
    const size_t n = std::strlen(key);
    while (std::fgets(line, sizeof line, f)) {
        if (std::strncmp(line, key, n) == 0 && line[n] == ':') {
            v = std::atol(line + n + 1);
            break;
        }
    }
    std::fclose(f);
    return v;
}

// Process CPU time (user + system, all threads) in clock ticks of 10 ms, from /proc/self/stat (fields 14, 15).
inline long procCpuTicks() {
    std::FILE* f = std::fopen("/proc/self/stat", "r");
    if (!f) return 0;
    char buf[1024];
    long ut = 0, st = 0;
    if (std::fgets(buf, sizeof buf, f)) {
        const char* p = std::strrchr(buf, ')');  // the comm field may contain spaces: parse after its closing ')'
        if (p)
            std::sscanf(p + 2, "%*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %ld %ld", &ut, &st);
    }
    std::fclose(f);
    return ut + st;
}

// One-shot load-phase laps (the run start: map load, run init, scene atlas, ...). DGF_PERF=1: "[lap] +<ms since the previous lap>
// (t=<s since the first probe call>) <label>". NEW code, measurement only, no original counterpart.
inline void lap(const char* label) {
    if (!enabled()) return;
    static double prev = nowSec();
    const double t = nowSec();
    std::printf("[lap] +%8.1f ms (t=%.3fs) %s\n", 1000.0 * (t - prev), t, label);
    std::fflush(stdout);
    prev = nowSec();
}

// Scoped duration of one call (DGF_PERF=1): "[span] <label> <ms> ms" when it took 5 ms or more. NEW code, measurement only.
struct Span {
    const char* label;
    double t0;
    explicit Span(const char* l) : label(l), t0(enabled() ? nowSec() : 0.0) {}
    ~Span() {
        if (!enabled()) return;
        const double ms = 1000.0 * (nowSec() - t0);
        if (ms >= 5.0) {
            std::printf("[span] %s %.1f ms\n", label, ms);
            std::fflush(stdout);
        }
    }
};

// A one-line milestone with the time since the first call and the memory high-water marks.
inline void mark(const char* what) {
    if (!enabled()) return;
    std::printf("[perf] t=%.2fs rss=%ldMB hwm=%ldMB cpu=%ldticks %s\n", nowSec(),
                procStatusKB("VmRSS") / 1024, procStatusKB("VmHWM") / 1024, procCpuTicks(), what);
    std::fflush(stdout);
}

// Per-job producer timers (the draw jobs run on the pool workers, one after the other, under the frame writer lock).
enum JobKind { kJobScene, kJobHud, kJobOverlay, kJobSprites, kJobMenu, kJobMenuOverlay, kJobCount };
inline std::atomic<uint64_t>& jobNs(int k) {
    static std::atomic<uint64_t> a[kJobCount];
    return a[k];
}
struct JobScope {
    int kind;
    double t0;
    explicit JobScope(int k) : kind(k), t0(enabled() ? nowSec() : 0.0) {}
    ~JobScope() {
        if (enabled())
            jobNs(kind).fetch_add(static_cast<uint64_t>((nowSec() - t0) * 1e9), std::memory_order_relaxed);
    }
};

// Main-loop phase timer: begin() at the top of the loop body, afterSim() just before the deferred render block,
// afterBuild() right before submitFrame (the producer side is done), afterSubmit() when the render thread has
// replayed the frame. Prints averages every 30 iterations that reached the submit.
class LoopTimer {
public:
    void begin() {
        if (!enabled()) return;
        t0_ = nowSec();
        tSim_ = tBuild_ = tSub_ = 0.0;
    }
    void afterSim() { if (enabled()) tSim_ = nowSec(); }
    void afterBuild() { if (enabled()) tBuild_ = nowSec(); }
    void afterSubmit(int swapIndex) {
        if (!enabled() || tBuild_ <= 0.0) return;
        tSub_ = nowSec();
        // One line per hitch: a loop iteration slower than DGF_HITCH_MS (default 100 ms) with its phase split, so the
        // stall count and durations of a run can be counted off the log.
        {
            static const double kHitchMs = [] {
                const char* e = std::getenv("DGF_HITCH_MS");
                return e ? std::atof(e) : 100.0;
            }();
            const double tot = 1000.0 * (tSub_ - t0_);
            if (tot >= kHitchMs) {
                std::printf("[hitch] t=%.2fs swap=%d total=%.0f ms (sim=%.0f build=%.0f submit=%.0f)\n", tSub_, swapIndex, tot,
                            1000.0 * (tSim_ - t0_), 1000.0 * (tBuild_ - tSim_), 1000.0 * (tSub_ - tBuild_));
                std::fflush(stdout);
            }
        }
        sim_ += tSim_ - t0_;
        build_ += tBuild_ - tSim_;
        sub_ += tSub_ - tBuild_;
        if (++n_ >= 30) {
            double job[kJobCount];
            for (int k = 0; k < kJobCount; ++k)
                job[k] = 1e-6 * static_cast<double>(jobNs(k).exchange(0, std::memory_order_relaxed)) / n_;
            std::printf("[perf] t=%.2fs swap=%d n=%d avg ms: sim=%.1f build=%.1f (scene=%.1f hud=%.1f overlay=%.1f "
                        "sprites=%.1f menu=%.1f menuov=%.1f) submit(replay)=%.1f total=%.1f rss=%ldMB hwm=%ldMB cpu=%ldticks\n",
                        tSub_, swapIndex, n_, 1000.0 * sim_ / n_, 1000.0 * build_ / n_, job[kJobScene], job[kJobHud],
                        job[kJobOverlay], job[kJobSprites], job[kJobMenu], job[kJobMenuOverlay],
                        1000.0 * sub_ / n_, 1000.0 * (sim_ + build_ + sub_) / n_,
                        procStatusKB("VmRSS") / 1024, procStatusKB("VmHWM") / 1024, procCpuTicks());
            std::fflush(stdout);
            sim_ = build_ = sub_ = 0.0;
            n_ = 0;
        }
        tBuild_ = 0.0;
    }

private:
    double t0_ = 0.0, tSim_ = 0.0, tBuild_ = 0.0, tSub_ = 0.0;
    double sim_ = 0.0, build_ = 0.0, sub_ = 0.0;
    int n_ = 0;
};

// Fast content fingerprint (64-bit multiply/xorshift over 8-byte words). Only used by the stats below.
inline uint64_t hashBytes(const void* data, size_t n) {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    uint64_t h = 0x9E3779B97F4A7C15ull ^ (uint64_t)n;
    size_t i = 0;
    for (; i + 8 <= n; i += 8) {
        uint64_t w;
        std::memcpy(&w, p + i, 8);
        h ^= w;
        h *= 0xFF51AFD7ED558CCDull;
        h ^= h >> 32;
    }
    uint64_t tail = 0;
    if (i < n) std::memcpy(&tail, p + i, n - i);
    h ^= tail;
    h *= 0xC4CEB9FE1A85EC53ull;
    h ^= h >> 29;
    return h;
}

// Replay-side upload census (render thread only; no locking needed).
class UploadStats {
public:
    static bool on() {
        static const bool v = std::getenv("DGF_UPLOAD_STATS") != nullptr;
        return v;
    }
    void noteDraw() { ++draws_; }
    void noteGen(uint32_t n) { gens_ += n; }
    void noteBuffer(uint32_t vbo, size_t size, const void* data) {
        ++bufCalls_;
        bufBytes_ += size;
        bufBy_[vbo] += size;
        if (data && size) {
            const uint64_t h = hashBytes(data, size);
            auto it = lastBuf_.find(vbo);
            if (it != lastBuf_.end() && it->second == h) { ++bufSame_; bufSameBytes_ += size; }
            lastBuf_[vbo] = h;
        }
    }
    void noteTex(uint32_t name, int w, int h, uint32_t ifmt, uint32_t fmt, uint32_t type, size_t bytes,
                 const void* data) {
        ++texCalls_;
        texBytes_ += bytes;
        bool same = false;
        if (data && bytes) {
            const uint64_t hh = hashBytes(data, bytes);
            auto it = lastTex_.find(name);
            if (it != lastTex_.end() && it->second == hh) same = true;
            lastTex_[name] = hh;
        }
        if (same) { ++texSame_; texSameBytes_ += bytes; }
        if (texRecs_.size() < 24) texRecs_.push_back({name, w, h, ifmt, fmt, type, bytes, same});
    }
    // Called from onSwapBuffers: one line per frame that did anything, plus the texture list.
    void endFrame(int frame) {
        if (draws_ || bufCalls_ || texCalls_) {
            std::printf("[up] f=%d draws=%u buf=%u/%.1fKB(same %u/%.1fKB) tex=%u/%.1fKB(same %u/%.1fKB) gens=%u vbo:",
                        frame, draws_, bufCalls_, bufBytes_ / 1024.0, bufSame_, bufSameBytes_ / 1024.0, texCalls_,
                        texBytes_ / 1024.0, texSame_, texSameBytes_ / 1024.0, gens_);
            int shown = 0;
            for (const auto& kv : bufBy_) {
                if (kv.second >= 1024 && shown++ < 6) std::printf(" %u=%.0fKB", kv.first, kv.second / 1024.0);
            }
            std::printf("\n");
            for (const auto& r : texRecs_) {
                std::printf("[up-tex] f=%d tex=%u %dx%d ifmt=0x%x fmt=0x%x type=0x%x %zuB same=%d\n", frame, r.name,
                            r.w, r.h, r.ifmt, r.fmt, r.type, r.bytes, (int)r.same);
            }
            std::fflush(stdout);
        }
        draws_ = bufCalls_ = bufSame_ = texCalls_ = texSame_ = gens_ = 0;
        bufBytes_ = bufSameBytes_ = texBytes_ = texSameBytes_ = 0;
        bufBy_.clear();
        texRecs_.clear();
    }

private:
    struct TexRec {
        uint32_t name;
        int w, h;
        uint32_t ifmt, fmt, type;
        size_t bytes;
        bool same;
    };
    uint32_t draws_ = 0, bufCalls_ = 0, bufSame_ = 0, texCalls_ = 0, texSame_ = 0, gens_ = 0;
    uint64_t bufBytes_ = 0, bufSameBytes_ = 0, texBytes_ = 0, texSameBytes_ = 0;
    std::map<uint32_t, uint64_t> bufBy_;
    std::unordered_map<uint32_t, uint64_t> lastBuf_, lastTex_;
    std::vector<TexRec> texRecs_;
};

}  // namespace perf
}  // namespace dgf

namespace dgf {
// getenv() with a per-thread cache, for the renderer's DGF_* switches that are read inside per-vertex and
// per-object loops. On Windows getenv() is a locked linear scan of the environment block, and ~10^5 calls
// per frame cost ~300 ms (the Windows build crawled at ~3 fps with the scene build dominated by getenv).
// Every call site passes a string literal, so the literal's address is the cache key. The program only
// changes DGF_SHOT* at run time (main.cpp), so those names are never cached.
inline const char* envFast(const char* name) {
    struct Slot { const char* name; const char* value; };
    static thread_local std::unordered_map<const char*, Slot> cache;
    // "DGF_SHOT*" names are set at run time and are never cached. The two-character pre-test keeps the strncmp call
    // off the common path (it ran on every lookup, several per vertex in the scene build).
    if (name[0] == 'D' && name[1] == 'G' && name[2] == 'F' && name[3] == '_' && name[4] == 'S' && name[5] == 'H' &&
        std::strncmp(name, "DGF_SHOT", 8) == 0)
        return std::getenv(name);
    // DGF_MENU_SPRITE_PATH is set/unset at run time by the lifecycle tests
    // (the fallback-switch checks) — like DGF_SHOT*, it must never cache.
    // The lookup happens once per maybeBuildMenuSprites call (not per
    // vertex), so the uncached getenv is free.
    if (std::strcmp(name, "DGF_MENU_SPRITE_PATH") == 0)
        return std::getenv(name);
    auto it = cache.find(name);
    if (it == cache.end()) it = cache.emplace(name, Slot{name, std::getenv(name)}).first;
    return it->second.value;
}
}  // namespace dgf

// Cached "is this environment variable set" test for hot paths: the answer is computed once per call site.
// DGF_PERF_LEGACY=1 / DGF_PERF_OFF=getenv restores the uncached getenv() on every call (A/B timing in one binary).
#define DGF_ENV_FLAG(name)                                                              \
    ([]() -> bool {                                                                     \
        static const bool cached_ = std::getenv(name) != nullptr;                       \
        static const bool useCache_ = ::dgf::perf::featureOn("getenv");                 \
        return useCache_ ? cached_ : (std::getenv(name) != nullptr);                    \
    }())
