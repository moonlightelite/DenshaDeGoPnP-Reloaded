// proc_object_all.h lock test - __procobjectall (0x20174c, 43 instr, ARM).
// The original is a never-returning do-while (the back-edge `b 0x20175a`);
// per the prockanji.h / test_process.h convention the port splits it:
// impl_procObjectAll() is `for(;;) one_pass()`, so this test drives
// proc_object_all_detail::one_pass() (the exact loop body impl_procObjectAll
// repeats) directly, one pass per scenario.
//
// Exact contract locked here:
//   Bounds (0x20175a/0x20175c): objctl (0x6e17c8) + obj_end (0x6e17cc),
//     re-read at every frame; empty / inverted pool -> both passes skipped,
//     ttDelayTask(1) still runs (unconditional tail).
//   Gate (both passes): flags (p[0]) bit 31 set (signed < 0) AND bit 30
//     clear. 0x80000001/0x80000000 pass; 0, 0x40000000 (>=0), 0xC0000000
//     (bit 30) all skip.
//   Pass 1 (0x20176c..0x201784): __rendobj(p) in pool order, r0 = p set
//     BEFORE the p += 0x130 advance; obj_end RE-READ after every rendobj
//     call (0x201780) — a mid-pass pool grow/shrink is honored, the skip
//     path compares against the last read value.
//   Pass 2 (0x201786..0x2017b0): objctl RE-READ (0x201786), end CARRIED
//     from pass 1 (NOT re-read); the flags word is RE-READ (0x201796) so an
//     object deactivated by __rendobj in pass 1 is NOT reset; gated objects
//     get +0xc4 = 0 and +0xdc = 0xfffffffe; nothing else is written
//     (flags are never cleared by the walk itself).
//   Tail (0x2017b2/0x2017b4): ttDelayTask(1) every pass, unconditional.
//   Ordering: every rendobj precedes every pass-2 reset (verified with a
//     mid-pass snapshot from the rendobj fake), and the whole walk precedes
//     ttDelayTask.
// Self-contained: header-only port, no SDL/GL/dgf_gamelogic.
#include "graphics/proc_object_all.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

using namespace dgf;

static int g_checks = 0;
static int g_fails = 0;
static int Check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) { ++g_fails; std::printf("FAIL %s\n", what); }
    return ok;
}

namespace poa = dgf::proc_object_all_detail;

// ── The fixture pool: 6 objects x 0x130 bytes ───────────────────────────────
static constexpr int kObj = 6;
static std::byte g_pool[kObj * 0x130];
// The objctl/obj_end word mirrors (the 0x6e17c8/0x6e17cc words).
static std::byte* g_w_objctl = nullptr;
static std::byte* g_w_obj_end = nullptr;

// ── The event log (call sequence + args) ───────────────────────────────────
enum Kind : uint32_t { EV_REND = 0, EV_DELAY = 1 };
struct Ev { uint32_t kind; int idx; uint32_t data; };
static std::vector<Ev> g_log;
static void (*g_hook)(int idx) = nullptr;  // per-scenario rendobj side effect
static uint32_t g_snapshot = 0;            // value captured by a hook
static int g_snapshots = 0;

static int objIdx(const void* p) {
    return static_cast<int>(
        (static_cast<const std::byte*>(p) - g_pool) / 0x130);
}
static void fakeRendobj(void* p) {
    const int idx = objIdx(p);
    g_log.push_back(Ev{EV_REND, idx, 0});
    if (g_hook) g_hook(idx);
}
static void fakeDelay(int n) {
    g_log.push_back(Ev{EV_DELAY, -1, static_cast<uint32_t>(n)});
}

static uint32_t rd(std::byte* p, std::size_t o) {
    uint32_t v; std::memcpy(&v, p + o, 4); return v;
}
static void wr(std::byte* p, std::size_t o, uint32_t v) {
    std::memcpy(p + o, &v, 4);
}
static std::byte* obj(int i) { return g_pool + i * 0x130; }

static void resetAll() {
    std::memset(g_pool, 0, sizeof(g_pool));
    g_log.clear();
    g_hook = nullptr;
    g_snapshot = 0;
    g_snapshots = 0;
    poa::s_rendobj = fakeRendobj;
    poa::s_ttDelayTask = fakeDelay;
    poa::p_objctl = reinterpret_cast<void**>(&g_w_objctl);
    poa::p_obj_end = reinterpret_cast<void**>(&g_w_obj_end);
}

// The expected sequence helper: kinds + rend indices in order.
static bool expectSeq(const std::vector<std::array<uint32_t, 2>>& exp,
                      const char* what) {
    if (g_log.size() != exp.size()) {
        Check(false, what);
        std::printf("  (got %zu events, want %zu)\n", g_log.size(), exp.size());
        return false;
    }
    bool ok = true;
    for (size_t i = 0; i < exp.size(); ++i) {
        if (g_log[i].kind != exp[i][0] ||
            (exp[i][0] == EV_REND && g_log[i].idx != static_cast<int>(exp[i][1])))
            ok = false;
    }
    Check(ok, what);
    return ok;
}

int main() {
    // ── 1. Mixed-state walk: gate predicate + ordering + resets ────────────
    {
        resetAll();
        g_w_objctl = g_pool;
        g_w_obj_end = g_pool + 5 * 0x130;  // obj0..obj4 in the pool
        wr(obj(0), 0, 0x80000001u);        // gate PASS (bit31, bit30 clear)
        wr(obj(1), 0, 5u);                 // skip (>= 0)
        wr(obj(2), 0, 0xC0000000u);        // skip (bit 30 set)
        wr(obj(3), 0, 0x80000000u);        // gate PASS (exactly 0x80000000)
        wr(obj(4), 0, 0x40000000u);        // skip (>= 0, bit 30 only)
        // Sentinels: the reset is observable against non-default values.
        wr(obj(0), 0xc4, 0xDEADBEEFu);
        wr(obj(0), 0xdc, 0x12345678u);
        // The hook (rendobj of obj3 = the LAST gated object) snapshots
        // obj0's +0xc4: it must still hold the sentinel (pass 2 not run).
        g_hook = [](int idx) {
            if (idx == 3) { g_snapshot = rd(obj(0), 0xc4); ++g_snapshots; }
        };
        poa::one_pass();
        static const std::vector<std::array<uint32_t, 2>> exp = {
            {EV_REND, 0}, {EV_REND, 3}, {EV_DELAY, 0},
        };
        expectSeq(exp, "mixed: rendobj(obj0), rendobj(obj3), ttDelayTask(1)");
        Check(g_log.back().data == 1, "mixed: ttDelayTask arg = 1");
        Check(g_snapshots == 1 && g_snapshot == 0xDEADBEEFu,
              "mixed: obj0 not yet reset when obj3 renders (pass 1 before pass 2)");
        Check(rd(obj(0), 0xc4) == 0, "mixed: obj0 computedFlag = 0");
        Check(rd(obj(0), 0xdc) == 0xFFFFFFFEu, "mixed: obj0 bound = 0xfffffffe");
        Check(rd(obj(3), 0xc4) == 0, "mixed: obj3 computedFlag = 0");
        Check(rd(obj(3), 0xdc) == 0xFFFFFFFEu, "mixed: obj3 bound = 0xfffffffe");
        // Skipped objects are untouched (sentinel-free: all-zero pre-state).
        Check(rd(obj(1), 0) == 5u && rd(obj(2), 0) == 0xC0000000u &&
              rd(obj(4), 0) == 0x40000000u, "mixed: flags never cleared by the walk");
        Check(rd(obj(1), 0xdc) == 0 && rd(obj(2), 0xdc) == 0 && rd(obj(4), 0xdc) == 0,
              "mixed: skipped objects not reset");
    }

    // ── 2. __rendobj deactivates an object mid-pass: pass 2 skips it ───────
    {
        resetAll();
        g_w_objctl = g_pool;
        g_w_obj_end = g_pool + 2 * 0x130;
        wr(obj(0), 0, 0x80000001u);
        wr(obj(1), 0, 0x80000001u);
        wr(obj(0), 0xc4, 0xA5A5A5A5u);
        wr(obj(0), 0xdc, 0x5A5A5A5Au);
        g_hook = [](int idx) {
            if (idx == 0) wr(obj(0), 0, 0u);  // deactivate (bit 31 cleared)
        };
        poa::one_pass();
        static const std::vector<std::array<uint32_t, 2>> exp = {
            {EV_REND, 0}, {EV_REND, 1}, {EV_DELAY, 0},
        };
        expectSeq(exp, "deactivate: rendobj both, then delay");
        Check(rd(obj(0), 0xc4) == 0xA5A5A5A5u && rd(obj(0), 0xdc) == 0x5A5A5A5Au,
              "deactivate: obj0 NOT reset (flags re-read as 0 in pass 2)");
        Check(rd(obj(1), 0xc4) == 0 && rd(obj(1), 0xdc) == 0xFFFFFFFEu,
              "deactivate: obj1 reset");
    }

    // ── 3. Pool GROWTH mid-pass: the 0x201780 obj_end re-read ──────────────
    {
        resetAll();
        g_w_objctl = g_pool;
        g_w_obj_end = g_pool + 5 * 0x130;  // obj0..obj4 initially
        wr(obj(0), 0, 0x80000001u);
        wr(obj(5), 0, 0x80000001u);        // obj5: outside the initial pool
        wr(obj(5), 0xdc, 0x11111111u);
        g_hook = [](int idx) {
            if (idx == 0) g_w_obj_end = g_pool + 6 * 0x130;  // grow
        };
        poa::one_pass();
        static const std::vector<std::array<uint32_t, 2>> exp = {
            {EV_REND, 0}, {EV_REND, 5}, {EV_DELAY, 0},
        };
        expectSeq(exp, "grow: obj5 (appended mid-pass) rendered via end re-read");
        Check(rd(obj(5), 0xc4) == 0 && rd(obj(5), 0xdc) == 0xFFFFFFFEu,
              "grow: obj5 reset in pass 2 (carried end covers it)");
        Check(rd(obj(0), 0xc4) == 0 && rd(obj(0), 0xdc) == 0xFFFFFFFEu,
              "grow: obj0 reset");
    }

    // ── 4. Pool SHRINK + objctl move mid-pass: carried end + 0x201786 ──────
    {
        resetAll();
        g_w_objctl = g_pool;
        g_w_obj_end = g_pool + 6 * 0x130;  // all 6 initially
        wr(obj(0), 0, 0x80000001u);
        wr(obj(2), 0, 0x80000001u);
        wr(obj(3), 0, 0x80000001u);
        wr(obj(4), 0, 0x80000001u);        // gated, but dropped by the shrink
        wr(obj(0), 0xdc, 0x77777777u);     // sentinel: obj0 left of new start
        wr(obj(4), 0xdc, 0x33333333u);     // sentinel: obj4 beyond new end
        g_hook = [](int idx) {
            if (idx == 0) {
                g_w_obj_end = g_pool + 4 * 0x130;   // shrink (drop obj4/obj5)
                g_w_objctl = g_pool + 1 * 0x130;    // move start to obj1
            }
        };
        poa::one_pass();
        static const std::vector<std::array<uint32_t, 2>> exp = {
            {EV_REND, 0}, {EV_REND, 2}, {EV_REND, 3}, {EV_DELAY, 0},
        };
        expectSeq(exp, "shrink: obj4 dropped (end re-read after rendobj(0))");
        Check(rd(obj(0), 0xdc) == 0x77777777u,
              "shrink: obj0 not reset (pass 2 starts at re-read objctl = obj1)");
        Check(rd(obj(2), 0xc4) == 0 && rd(obj(2), 0xdc) == 0xFFFFFFFEu,
              "shrink: obj2 reset");
        Check(rd(obj(3), 0xc4) == 0 && rd(obj(3), 0xdc) == 0xFFFFFFFEu,
              "shrink: obj3 reset");
        Check(rd(obj(4), 0xdc) == 0x33333333u,
              "shrink: obj4 not reset (beyond carried end)");
    }

    // ── 5. Empty pool (objctl == obj_end): passes skipped, tail runs ───────
    {
        resetAll();
        g_w_objctl = g_pool;
        g_w_obj_end = g_pool;
        poa::one_pass();
        static const std::vector<std::array<uint32_t, 2>> exp = {
            {EV_DELAY, 0},
        };
        expectSeq(exp, "empty: only ttDelayTask(1)");
        Check(g_log.back().data == 1, "empty: delay arg = 1");
    }

    // ── 6. Inverted pool (objctl > obj_end, unsigned compare) ──────────────
    {
        resetAll();
        g_w_objctl = g_pool + 2 * 0x130;
        g_w_obj_end = g_pool + 0x130;
        wr(obj(0), 0, 0x80000001u);
        poa::one_pass();
        static const std::vector<std::array<uint32_t, 2>> exp = {
            {EV_DELAY, 0},
        };
        expectSeq(exp, "inverted: only ttDelayTask(1)");
        Check(rd(obj(0), 0xdc) == 0, "inverted: nothing reset");
    }

    // ── 7. Unbound globals: no walks, the unconditional tail still runs ────
    {
        resetAll();
        poa::p_objctl = nullptr;
        poa::p_obj_end = nullptr;
        wr(obj(0), 0, 0x80000001u);
        poa::one_pass();
        static const std::vector<std::array<uint32_t, 2>> exp = {
            {EV_DELAY, 0},
        };
        expectSeq(exp, "unbound: no rendobj, ttDelayTask(1) still runs");
        Check(rd(obj(0), 0xdc) == 0, "unbound: nothing reset");
    }

    // ── 8. Unbound rendobj seam: gate + resets still run, no fault ─────────
    {
        resetAll();
        poa::s_rendobj = nullptr;
        g_w_objctl = g_pool;
        g_w_obj_end = g_pool + 0x130;
        wr(obj(0), 0, 0x80000001u);
        wr(obj(0), 0xdc, 0x22222222u);
        poa::one_pass();
        static const std::vector<std::array<uint32_t, 2>> exp = {
            {EV_DELAY, 0},
        };
        expectSeq(exp, "unbound-rendobj: no rendobj call, delay runs");
        Check(rd(obj(0), 0xc4) == 0 && rd(obj(0), 0xdc) == 0xFFFFFFFEu,
              "unbound-rendobj: pass 2 reset still applied");
    }

    std::printf("\nproc_object_all: %d checks, %d failures\n", g_checks, g_fails);
    return g_fails;
}
