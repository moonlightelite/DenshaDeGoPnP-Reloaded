// Locks the SetRendPowDist (0x209e0d) port against the disassembly.
//
// SetRendPowDist (43 body instructions, 0x209e0c-0x209e93, pool
// 0x209e94-0x209ea4) in the ARM original is, byte-exactly:
//   c  = (d >= 250.0f ? d : 250.0f);  if (c > 500.0f) c = 500.0f;
//   t  = c * 0.002f;                  // ONE rounding (vmul), never stored
//   if (guard >= 0) {                 // sign-bit precheck (0x209e40/4a)
//       if (__cxa_guard_acquire(&guard) != 0)
//           __cxa_guard_release(&guard);      // empty init (0x209e7e-92)
//   }
//   if (t >= 0.75f) return;           // 0x209e4c-58 (vmov 0x3F400000 = 0.75f)
//   // the t < 0.75f path (0x209e5a-7a):
//   if (guard >= 0) {
//       if (__cxa_guard_acquire(&guard) == 0) return;   // beq 0x209e60
//       __cxa_guard_release(&guard);                    // tail call
//   }
//   return;
// where guard = the cxa guard word @ 0x6e6d20 of the zero-initialized
// 16-byte static @ 0x6e6d10 shared with getRendPow(int, float) @ 0x209d2c
// (neither function ever reads/writes the 16 object bytes in the ARM port).
//
// The 0.75 gate is NOT always taken: the clamps force c into [250, 500], so
// t = c * 0.002f ∈ [0.5f, 1.0f] (250 * 0.002f rounds to exactly 0.5f;
// 500 * 0.002f rounds to exactly 1.0f; NaN clamps to 250). The gate is
// taken iff c >= 375: c = 374 -> t = 0.74800002592754364f < 0.75f;
// c = 375 -> t = 0.7500000596046448f >= 0.75f. So for d < 375 (including
// d < 250 clamped and NaN) the second guard dance runs: its acquire sees
// the already-initialized guard (1) and returns 0, so the function returns
// via the beq — no double release, but the extra acquire IS observable.
//
// The lock here: the exact pool/inline constant bits, the full (op,
// guardBefore) call sequence + final guard value for fresh/initialized/
// re-entrant guard states on both gate outcomes (the d = 374/375 boundary
// pair), the d-dependence of the sequence (low-d runs the second dance),
// and the unbound/half-bound seam no-op (no calls, no fault, guard
// untouched).
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>

#include "graphics/set_rend_pow_dist.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// ── Recording newlib-faithful cxa-guard fixtures ────────────────────────────
namespace {

struct OpLog {
    enum Op : int { kAcquire = 1, kRelease = 2 };
    Op op[8];
    int32_t guardBefore[8];  // the guard word as seen by the callee
    int n = 0;
};

OpLog g_log;
int32_t g_guard = 0;

void resetLog() { g_log.n = 0; }

int32_t fixtureAcquire(int32_t* g) {
    CHECK(g_log.n < 8, "op log overflow");
    g_log.op[g_log.n] = OpLog::kAcquire;
    g_log.guardBefore[g_log.n] = *g;
    ++g_log.n;
    if (*g != 0) return 0;  // already initialized / re-entrant
    *g = -1;                // mark in progress
    return 1;               // initialization needed
}

void fixtureRelease(int32_t* g) {
    CHECK(g_log.n < 8, "op log overflow");
    g_log.op[g_log.n] = OpLog::kRelease;
    g_log.guardBefore[g_log.n] = *g;
    ++g_log.n;
    *g = 1;                 // mark initialized
}

uint32_t floatBits(float f) {
    uint32_t b;
    std::memcpy(&b, &f, sizeof(b));
    return b;
}

void bindFixtures() {
    rendpowdist_detail::bindCxaGuardAcquire(&fixtureAcquire);
    rendpowdist_detail::bindCxaGuardRelease(&fixtureRelease);
    rendpowdist_detail::bindRendPowGuard(&g_guard);
}

void unbindAll() {
    rendpowdist_detail::bindCxaGuardAcquire(nullptr);
    rendpowdist_detail::bindCxaGuardRelease(nullptr);
    rendpowdist_detail::bindRendPowGuard(nullptr);
}

// Assert the exact (op, guardBefore) sequence + the final guard.
void expectSeq(const char* what, OpLog::Op ops[], int32_t before[], int n,
               int32_t finalGuard) {
    char msg[160];
    std::snprintf(msg, sizeof(msg), "%s: op count == %d", what, n);
    CHECK(g_log.n == n, msg);
    if (g_log.n != n) return;
    for (int i = 0; i < n; ++i) {
        std::snprintf(msg, sizeof(msg), "%s: op[%d] == %d", what, i, (int)ops[i]);
        CHECK(g_log.op[i] == ops[i], msg);
        std::snprintf(msg, sizeof(msg), "%s: guardBefore[%d] == %d", what, i,
                      (int)before[i]);
        CHECK(g_log.guardBefore[i] == before[i], msg);
    }
    std::snprintf(msg, sizeof(msg), "%s: final guard == %d", what,
                  (int)finalGuard);
    CHECK(g_guard == finalGuard, msg);
}

}  // namespace

int main() {
    // ── 0. The pool / inline constant bits (0x209e94/98/9c, 0x209e4c) ────
    {
        namespace sp = rendpowdist_detail;
        CHECK(floatBits(sp::kPowDistMin) == 0x437A0000u, "250.0f bits (pool 0x209e94)");
        CHECK(floatBits(sp::kPowDistMax) == 0x43FA0000u, "500.0f bits (pool 0x209e98)");
        CHECK(floatBits(sp::kPowDistScale) == 0x3B03126Fu, "0.002f bits (pool 0x209e9c)");
        CHECK(floatBits(sp::kPowDistGate) == 0x3F400000u, "0.75f bits (0x209e4c vmov)");
    }

    bindFixtures();

    // ── 1. Fresh guard (0), d = 500 (t = 1.0 >= 0.75): ────────────────────
    // dance 1 only: acquire(0) -> 1, release; the gate returns.
    resetLog();
    g_guard = 0;
    impl_SetRendPowDist(500.0f);
    {
        OpLog::Op ops[2] = {OpLog::kAcquire, OpLog::kRelease};
        int32_t before[2] = {0, -1};
        expectSeq("fresh d=500 (gate pass)", ops, before, 2, 1);
    }

    // ── 2. Fresh guard (0), d = 300 (t = 0.6 < 0.75): dance 1 + the ───────
    // second dance's acquire (which returns 0 -> beq return).
    resetLog();
    g_guard = 0;
    impl_SetRendPowDist(300.0f);
    {
        OpLog::Op ops[3] = {OpLog::kAcquire, OpLog::kRelease, OpLog::kAcquire};
        int32_t before[3] = {0, -1, 1};
        expectSeq("fresh d=300 (gate fail)", ops, before, 3, 1);
    }

    // ── 3. Fresh guard, d clamped to 250 (t = 0.5 < 0.75): d = 100. ───────
    resetLog();
    g_guard = 0;
    impl_SetRendPowDist(100.0f);
    {
        OpLog::Op ops[3] = {OpLog::kAcquire, OpLog::kRelease, OpLog::kAcquire};
        int32_t before[3] = {0, -1, 1};
        expectSeq("fresh d=100 (clamped, gate fail)", ops, before, 3, 1);
    }

    // ── 4. Fresh guard, d = NaN: both comparisons fail -> c = 250, t = 0.5.
    resetLog();
    g_guard = 0;
    impl_SetRendPowDist(std::numeric_limits<float>::quiet_NaN());
    {
        OpLog::Op ops[3] = {OpLog::kAcquire, OpLog::kRelease, OpLog::kAcquire};
        int32_t before[3] = {0, -1, 1};
        expectSeq("fresh d=NaN (clamped, gate fail)", ops, before, 3, 1);
    }

    // ── 5. Fresh guard, d = +inf (c = 500, t = 1.0): gate pass. ───────────
    resetLog();
    g_guard = 0;
    impl_SetRendPowDist(std::numeric_limits<float>::infinity());
    {
        OpLog::Op ops[2] = {OpLog::kAcquire, OpLog::kRelease};
        int32_t before[2] = {0, -1};
        expectSeq("fresh d=+inf (clamped, gate pass)", ops, before, 2, 1);
    }

    // ── 6. Fresh guard, d = -inf (c = 250, t = 0.5): gate fail. ───────────
    resetLog();
    g_guard = 0;
    impl_SetRendPowDist(-std::numeric_limits<float>::infinity());
    {
        OpLog::Op ops[3] = {OpLog::kAcquire, OpLog::kRelease, OpLog::kAcquire};
        int32_t before[3] = {0, -1, 1};
        expectSeq("fresh d=-inf (clamped, gate fail)", ops, before, 3, 1);
    }

    // ── 7. The gate boundary: d = 374 (t = 0.74800002592754364f < 0.75) vs ─
    // d = 375 (t = 0.7500000596046448 >= 0.75).
    resetLog();
    g_guard = 0;
    impl_SetRendPowDist(374.0f);
    {
        OpLog::Op ops[3] = {OpLog::kAcquire, OpLog::kRelease, OpLog::kAcquire};
        int32_t before[3] = {0, -1, 1};
        expectSeq("fresh d=374 (t < 0.75)", ops, before, 3, 1);
    }
    resetLog();
    g_guard = 0;
    impl_SetRendPowDist(375.0f);
    {
        OpLog::Op ops[2] = {OpLog::kAcquire, OpLog::kRelease};
        int32_t before[2] = {0, -1};
        expectSeq("fresh d=375 (t >= 0.75)", ops, before, 2, 1);
    }

    // ── 8. Initialized guard (1), d = 500: dance 1 acquire -> 0, gate pass.
    resetLog();
    g_guard = 1;
    impl_SetRendPowDist(500.0f);
    {
        OpLog::Op ops[1] = {OpLog::kAcquire};
        int32_t before[1] = {1};
        expectSeq("init guard d=500 (gate pass)", ops, before, 1, 1);
    }

    // ── 9. Initialized guard (1), d = 300: dance 1 + dance 2 acquires. ────
    resetLog();
    g_guard = 1;
    impl_SetRendPowDist(300.0f);
    {
        OpLog::Op ops[2] = {OpLog::kAcquire, OpLog::kAcquire};
        int32_t before[2] = {1, 1};
        expectSeq("init guard d=300 (gate fail)", ops, before, 2, 1);
    }

    // ── 10. Re-entrant guard (-1): the precheck SKIPS dance 1 entirely; ───
    //     no libc calls on either gate outcome; guard untouched.
    resetLog();
    g_guard = -1;
    impl_SetRendPowDist(500.0f);
    expectSeq("re-entrant d=500", nullptr, nullptr, 0, -1);
    resetLog();
    g_guard = -1;
    impl_SetRendPowDist(300.0f);
    expectSeq("re-entrant d=300", nullptr, nullptr, 0, -1);

    // ── 11. Unbound seams: null guard slot + null libc seams -> no calls, ─
    // no fault, nothing observable (the documented host default = the
    // no-op stub in native_ports.h).
    unbindAll();
    resetLog();
    g_guard = 0;
    impl_SetRendPowDist(300.0f);
    CHECK(g_log.n == 0, "unbound: no libc calls");
    CHECK(g_guard == 0, "unbound: guard untouched");

    // ── 12. Half-bound: guard slot bound, libc seams unbound -> the dance ─
    // calls are skipped (need = 0), the guard is untouched, no fault —
    // including the second-dance path (d = 300).
    rendpowdist_detail::bindRendPowGuard(&g_guard);
    resetLog();
    g_guard = 0;
    impl_SetRendPowDist(300.0f);
    CHECK(g_log.n == 0, "half-bound: unbound acquires skipped");
    CHECK(g_guard == 0, "half-bound: guard untouched");
    unbindAll();

    if (failures == 0) std::printf("set_rend_pow_dist_test: all checks passed\n");
    return failures;
}
