// Locks the setDeadLineEventPointTop (0x1be9cd) port against the
// disassembly.
//
// setDeadLineEventPointTop is a 48-instruction walk (0x1be9cc-0x1bea52):
// it refreshes the station status, reads the group 0 pointer, zeros
// deadLineFlg (+0x10) and deadLineEvent (+0x0c) of the 0x6d2e50 base, and
// if the group is in use (checkEventListUse(0, grp) != 0) reads A =
// (int16)grp+0, fetches the end-station main-station event list
// (trStGetMainStationEvent(trStGetEndStation()), first event = *(msv+4)),
// and walks that list by _RunDir*36 bytes per step. Each step: if the event
// is not in use -> return; B = (int16)event+0; forward (_RunDir > 0) stops
// when B > A + 2, backward (_RunDir <= 0) stops when B < A - 2 (both SIGNED);
// a type word (int16 at event+8) of 0x17 stores the event into
// deadLineEvent and returns. Every other stop leaves deadLineEvent at 0.
//
// The walk advances by _RunDir*36, so a BACKWARD walk (_RunDir = -1) visits
// DECREASING addresses: the first event (from msv+4) is the HIGHEST and the
// next event is 36 bytes lower. The fixture lays the event array out at
// fixed addresses (array[i] @ g_ev + i*36) and picks the starting index so
// the walk order matches the scenario (forward: start 0, next 1; backward:
// start 1, next 0).
//
// The lock is the exact final deadLineEvent/deadLineFlg for each walk
// outcome (forward hit, forward station-stop, backward hit, backward
// station-stop, the not-in-use group gate, the list-end stop, the forward
// boundary B == A+2) plus the exact number of checkEventListUse calls
// (pinning the loop stride and stop points).
#include <cstdint>
#include <cstdio>
#include <cstring>

#include <sys/mman.h>
#include "map_32bit_compat.h"

#include "graphics/set_dead_line_event_point_top.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// ── Fixtures (bound to the seams) ────────────────────────────────────────────
// The MAP_32BIT region: grp (36B) @0x00, msv (8B: pad4 + firstEv) @0x24,
// events[8] (36B each) @0x30. All addresses sit below 4GB so the port's
// 32-bit event-pointer reads stay valid.
static uint8_t* g_lo = nullptr;
static uint8_t* g_grp = nullptr;   // +0x00
static uint8_t* g_msv = nullptr;   // +0x24
static uint8_t* g_ev = nullptr;    // +0x30
static const int kNumEv = 8;
static const int kEvStride = 36;

// checkEventListUse fixture state.
static int g_grpUsed = 0;
static int g_used[kNumEv] = {0, 0, 0, 0, 0, 0, 0, 0};
static int g_checkCount = 0;

static int32_t g_runDir = 1;
static int g_endSt = 0;

static uint32_t low32(const void* p) {
    return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p));
}

static void setEvent(int idx, int16_t station, int16_t type) {
    uint8_t* e = g_ev + idx * kEvStride;
    std::memset(e, 0, kEvStride);
    *reinterpret_cast<int16_t*>(e + 0x00) = station;
    *reinterpret_cast<int16_t*>(e + 0x08) = type;
    *reinterpret_cast<uint32_t*>(e + 0x20) = 0;  // source_rail_trig (unused)
}

// ── Seam fixtures ────────────────────────────────────────────────────────────
static void fx_getStationStatus() {}

static uint32_t fx_getEventGrpPointAddr(int) { return low32(g_grp); }

static int fx_checkEventListUse(int, uint32_t p) {
    ++g_checkCount;
    if (p == low32(g_grp)) return g_grpUsed;
    const uint32_t base = low32(g_ev);
    if (p >= base && p < base + static_cast<uint32_t>(kNumEv) * kEvStride) {
        const int idx = static_cast<int>((p - base) / kEvStride);
        return g_used[idx];
    }
    return 0;
}

static int fx_trStGetEndStation() { return g_endSt; }

static uint32_t fx_trStGetMainStationEvent(int) { return low32(g_msv); }

// ── The 0x6d2e50 base buffer (deadLineEvent @+0xc, deadLineFlg @+0x10) ──────
static uint8_t g_base[0x20];

static uint32_t deadLineEvent() {
    return *reinterpret_cast<uint32_t*>(g_base + 0x0c);
}
static int deadLineFlg() {
    return *reinterpret_cast<int32_t*>(g_base + 0x10);
}

// Reset per-scenario state and point the main-station list's first event
// (msv+4) at array[startIdx]. group station A. runDir is set by the caller.
static void begin(int A, int startIdx) {
    std::memset(g_base, 0, sizeof(g_base));
    std::memset(g_used, 0, sizeof(g_used));
    for (int i = 0; i < kNumEv; ++i)
        *reinterpret_cast<int16_t*>(g_ev + i * kEvStride + 0) = 0;
    *reinterpret_cast<int16_t*>(g_grp + 0x00) = static_cast<int16_t>(A);
    *reinterpret_cast<uint32_t*>(g_msv + 4) = low32(g_ev + startIdx * kEvStride);
    g_grpUsed = 1;
    g_checkCount = 0;
}

int main() {
    namespace d = set_dead_line_detail;

    g_lo = static_cast<uint8_t*>(mmap(
        nullptr, 0x200, PROT_READ | PROT_WRITE,
        MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0));
    if (g_lo == MAP_FAILED) {
        std::printf("FAIL: MAP_32BIT mapping unavailable\n");
        return 1;
    }
    g_grp = g_lo + 0x00;
    g_msv = g_lo + 0x24;
    g_ev = g_lo + 0x30;

    d::p_deadLineGrp = g_base;
    d::p_runDir = &g_runDir;
    d::s_getStationStatus = fx_getStationStatus;
    d::s_getEventGrpPointAddr = fx_getEventGrpPointAddr;
    d::s_checkEventListUse = fx_checkEventListUse;
    d::s_trStGetEndStation = fx_trStGetEndStation;
    d::s_trStGetMainStationEvent = fx_trStGetMainStationEvent;

    const uint32_t ev0 = low32(g_ev + 0 * kEvStride);
    const uint32_t ev1 = low32(g_ev + 1 * kEvStride);

    // ── Phase 1: forward hit ─────────────────────────────────────────────────
    // A = 10, runDir = +1, start ev[0]. ev[0] (st 10, type 5) advances;
    // ev[1] (st 11, type 0x17): B = 11, A + 2 = 12, 11 > 12 false -> type
    // 0x17 stores ev[1] and returns. Checks: grp(1) + ev0(1) + ev1(1) = 3.
    g_runDir = 1;
    begin(10, 0);
    setEvent(0, 10, 5);
    setEvent(1, 11, 0x17);
    g_used[0] = 1;
    g_used[1] = 1;
    impl_setDeadLineEventPointTop();
    CHECK(deadLineEvent() == ev1, "phase1 deadLineEvent = ev[1] (fwd hit)");
    CHECK(deadLineFlg() == 0, "phase1 deadLineFlg = 0");
    CHECK(g_checkCount == 3, "phase1 checkEventListUse count = 3");

    // ── Phase 2: forward station-stop (no hit) ───────────────────────────────
    // A = 10, runDir = +1, start ev[0]. ev[0] (st 10, type 5) advances;
    // ev[1] (st 13, type 0x17): B = 13 > A + 2 = 12 -> return BEFORE the
    // type check. deadLineEvent stays 0.
    g_runDir = 1;
    begin(10, 0);
    setEvent(0, 10, 5);
    setEvent(1, 13, 0x17);
    g_used[0] = 1;
    g_used[1] = 1;
    impl_setDeadLineEventPointTop();
    CHECK(deadLineEvent() == 0, "phase2 deadLineEvent = 0 (fwd station stop)");
    CHECK(g_checkCount == 3, "phase2 checkEventListUse count = 3");

    // ── Phase 3: backward hit ────────────────────────────────────────────────
    // A = 10, runDir = -1, start ev[1] (the HIGHER address). Walk ev[1] ->
    // ev[0]. ev[1] (st 10, type 5): B = 10, A - 2 = 8, 10 < 8 false -> type
    // 5 -> advance (-36) to ev[0]. ev[0] (st 9, type 0x17): B = 9, 9 < 8
    // false -> type 0x17 stores ev[0]. Checks = 3.
    g_runDir = -1;
    begin(10, 1);
    setEvent(1, 10, 5);
    setEvent(0, 9, 0x17);
    g_used[0] = 1;
    g_used[1] = 1;
    impl_setDeadLineEventPointTop();
    CHECK(deadLineEvent() == ev0, "phase3 deadLineEvent = ev[0] (bwd hit)");
    CHECK(g_checkCount == 3, "phase3 checkEventListUse count = 3");

    // ── Phase 4: backward station-stop (no hit) ──────────────────────────────
    // A = 10, runDir = -1, start ev[1]. ev[1] (st 10, type 5) advances;
    // ev[0] (st 7, type 0x17): B = 7 < A - 2 = 8 -> return BEFORE the type
    // check. deadLineEvent stays 0.
    g_runDir = -1;
    begin(10, 1);
    setEvent(1, 10, 5);
    setEvent(0, 7, 0x17);
    g_used[0] = 1;
    g_used[1] = 1;
    impl_setDeadLineEventPointTop();
    CHECK(deadLineEvent() == 0, "phase4 deadLineEvent = 0 (bwd station stop)");
    CHECK(g_checkCount == 3, "phase4 checkEventListUse count = 3");

    // ── Phase 5: the not-in-use group gate ───────────────────────────────────
    // checkEventListUse(0, grp) == 0 -> return immediately; deadLineEvent and
    // deadLineFlg both 0; only ONE check (the group) runs.
    g_runDir = 1;
    begin(10, 0);
    setEvent(0, 10, 0x17);
    g_used[0] = 1;
    g_grpUsed = 0;  // the group is not in use
    impl_setDeadLineEventPointTop();
    CHECK(deadLineEvent() == 0, "phase5 deadLineEvent = 0 (grp gate)");
    CHECK(deadLineFlg() == 0, "phase5 deadLineFlg = 0");
    CHECK(g_checkCount == 1, "phase5 checkEventListUse count = 1");

    // ── Phase 6: list-end stop ───────────────────────────────────────────────
    // A = 10, runDir = +1, start ev[0]. ev[0] (st 10, type 5, in use)
    // advances; ev[1] NOT in use -> checkEventListUse(0, ev[1]) == 0 ->
    // return. deadLineEvent stays 0. Checks = 3.
    g_runDir = 1;
    begin(10, 0);
    setEvent(0, 10, 5);
    setEvent(1, 11, 0x17);
    g_used[0] = 1;
    g_used[1] = 0;  // ev[1] not in use
    impl_setDeadLineEventPointTop();
    CHECK(deadLineEvent() == 0, "phase6 deadLineEvent = 0 (list end)");
    CHECK(g_checkCount == 3, "phase6 checkEventListUse count = 3");

    // ── Phase 7: boundary — forward B == A + 2 is NOT a stop ────────────────
    // A = 10, runDir = +1, start ev[0]. ev[0] (st 10, type 5) advances;
    // ev[1] (st 12, type 0x17): B = 12, A + 2 = 12, 12 > 12 is false (bgt is
    // strict) -> type 0x17 hits. Locks the strict inequality at the boundary.
    g_runDir = 1;
    begin(10, 0);
    setEvent(0, 10, 5);
    setEvent(1, 12, 0x17);
    g_used[0] = 1;
    g_used[1] = 1;
    impl_setDeadLineEventPointTop();
    CHECK(deadLineEvent() == ev1,
          "phase7 boundary B == A+2 is not a stop (bgt strict)");

    // ── Phase 8: unbound base (negative control) ─────────────────────────────
    // Hardening: an unbound base skips the stores (no crash); the walk still
    // runs (3 checks) but cannot store deadLineEvent.
    g_runDir = 1;
    begin(10, 0);
    setEvent(0, 10, 5);
    setEvent(1, 11, 0x17);
    g_used[0] = 1;
    g_used[1] = 1;
    d::p_deadLineGrp = nullptr;
    impl_setDeadLineEventPointTop();  // must not fault
    CHECK(g_checkCount == 3, "phase8 walk still runs with null base");
    d::p_deadLineGrp = g_base;

    if (failures == 0)
        std::printf("set_dead_line_event_point_top: all checks passed\n");
    return failures ? 1 : 0;
}
