// Locks the setSpeedEventPointTop (0x1bdfd9) port against the disassembly.
//
// setSpeedEventPointTop is a 120-instruction routine (0x1bdfd8-0x1be100). The
// key locked behaviour is the STOP predicate, which the decompiler
// MISRENDERS. Ground truth (an ARM flag simulation of `cmp r1,sel-0x35,#0x19;
// bls` / `it hi; cmp.hi; bls`):
//     stopSel(sel)  =  sel == 0x22  OR  sel in [0x35, 0x4d]
// so sel == 0x23 AND sel == 0x4e both ADVANCE (the decompiler wrongly stops
// them). The first loop additionally:
//     setSpeedLimitEvent  when sel in [0x35,0x4d];
//     sel in [0,0x23]     -> 0x19 (sel==0x22) or 0x1a (else) handler.
// The lock is the exact b_Frm / SpeedLimitCtrl / spdEventTop for each path
// (setSpeedLimitEvent, 0x19 ctrl-cleared, 0x19 ctrl-set, 0x1a ctrl-cleared
// advance loop), the setSpeedLimit/setSpeedLimitEvent call arguments, and the
// exact checkEventListUse count (pinning the stride and stop points).
#include <cstdint>
#include <cstdio>
#include <cstring>

#include <sys/mman.h>
#include "map_32bit_compat.h"

#include "graphics/set_speed_event_point_top.h"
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
// MAP_32BIT region: events[10] (36B each) @0x00, rail_trig[10] (8B each)
// @0x160. grp is events[2]; a forward runDir reverse-scans events[1],
// events[0] and advances events[3..9]. All addresses < 4GB.
static uint8_t* g_lo = nullptr;
static uint8_t* g_ev = nullptr;    // +0x00
static uint8_t* g_rt = nullptr;    // +0x160
static const int kNumEv = 10;
static const int kEvStride = 36;
static const int kGrpIdx = 2;

static int g_used[kNumEv] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
static int g_checkCount = 0;
static int g_sleCount = 0;
static uint32_t g_sleArg = 0;
static int g_slCount = 0;
static int g_slArg = 0;
static int g_clearCtrl = 1;  // setSpeedLimit fixture: clear SpeedLimitCtrl?
static int32_t g_runDir = 1;
static uint32_t g_grp32 = 0;
// Forward-declared for fx_setSpeedLimit below (defined with the base helpers).
static uint8_t g_base[0x40];

static uint32_t low32(const void* p) {
    return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p));
}
static uint32_t ev32(int idx) { return low32(g_ev + idx * kEvStride); }

static void setSel(int idx, uint16_t sel) {
    uint8_t* e = g_ev + idx * kEvStride;
    std::memset(e, 0, kEvStride);
    *reinterpret_cast<uint32_t*>(e + 0x20) = low32(g_rt + idx * 8);
    *reinterpret_cast<uint16_t*>(g_rt + idx * 8 + 4) = sel;
}

// ── Seam fixtures ────────────────────────────────────────────────────────────
static uint32_t fx_getEventGrpPointAddr(int) { return g_grp32; }

static int fx_checkEventListUse(int, uint32_t p) {
    ++g_checkCount;
    const uint32_t base = low32(g_ev);
    if (p >= base && p < base + static_cast<uint32_t>(kNumEv) * kEvStride)
        return g_used[(p - base) / kEvStride];
    return 0;
}

static void fx_setSpeedLimitEvent(uint32_t e) {
    ++g_sleCount;
    g_sleArg = e;
}

// The base is in g_base (below); the fixture may clear SpeedLimitCtrl @+0x00.
static void fx_setSpeedLimit(int v) {
    ++g_slCount;
    g_slArg = v;
    if (g_clearCtrl)
        *reinterpret_cast<int32_t*>(g_base + 0x00) = 0;
}

// ── The 0x6d2e18 base (SpeedLimitCtrl @+0x00, b_Frm @+0x2c, spdEventTop
//    @+0x34) ──────────────────────────────────────────────────────────────────

static int32_t speedCtrl() { return *reinterpret_cast<int32_t*>(g_base + 0x00); }
static int32_t bFrm() { return *reinterpret_cast<int32_t*>(g_base + 0x2c); }
static uint32_t spdTop() { return *reinterpret_cast<uint32_t*>(g_base + 0x34); }

static void reset(const uint16_t* sels, const int* used, int n, int runDir) {
    std::memset(g_base, 0, sizeof(g_base));
    std::memset(g_used, 0, sizeof(g_used));
    for (int i = 0; i < kNumEv; ++i) setSel(i, 0x60);  // out of range default
    for (int i = 0; i < n; ++i) {
        setSel(i, sels[i]);
        g_used[i] = used[i];
    }
    g_grp32 = ev32(kGrpIdx);
    g_runDir = runDir;
    g_checkCount = 0;
    g_sleCount = 0;
    g_sleArg = 0;
    g_slCount = 0;
    g_slArg = 0;
    g_clearCtrl = 1;
}

int main() {
    namespace s = set_speed_detail;

    g_lo = static_cast<uint8_t*>(mmap(
        nullptr, 0x200, PROT_READ | PROT_WRITE,
        MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0));
    if (g_lo == MAP_FAILED) {
        std::printf("FAIL: MAP_32BIT mapping unavailable\n");
        return 1;
    }
    g_ev = g_lo + 0x00;
    g_rt = g_lo + 0x160;

    s::p_speedGrp = g_base;
    s::p_runDir = &g_runDir;
    s::s_getEventGrpPointAddr = fx_getEventGrpPointAddr;
    s::s_checkEventListUse = fx_checkEventListUse;
    s::s_setSpeedLimitEvent = fx_setSpeedLimitEvent;
    s::s_setSpeedLimit = fx_setSpeedLimit;

    // ── S1: setSpeedLimitEvent path (reverse hit sel in [0x35,0x4d]) ────────
    // ev[1](0x35, in use) -> setSpeedLimitEvent(ev[1]). Second loop from
    // ev[2](0x60, no stop) -> advance ev[3](not in use) -> return.
    {
        const uint16_t sels[] = {0, 0x35, 0x60};
        const int used[] = {0, 1, 1};  // ev[3] (idx3) not in use
        reset(sels, used, 3, +1);
        impl_setSpeedEventPointTop();
        CHECK(g_sleCount == 1, "S1 setSpeedLimitEvent called once");
        CHECK(g_sleArg == ev32(1), "S1 setSpeedLimitEvent(ev[1])");
        CHECK(g_slCount == 0, "S1 setSpeedLimit not called");
        CHECK(bFrm() == 0, "S1 b_Frm = 0");
        CHECK(speedCtrl() == 0, "S1 SpeedLimitCtrl = 0 (second loop)");
        CHECK(spdTop() == ev32(3), "S1 spdEventTop = ev[3] (advanced)");
        CHECK(g_checkCount == 3, "S1 checkEventListUse count = 3");
    }

    // ── S2: 0x19 path (sel==0x22, ctrl cleared -> b_Frm = 0x1e) ─────────────
    // ev[1](0x22, in use) -> setSpeedLimit(0x19) [clears ctrl]. Re-read ctrl =
    // 0 -> b_Frm = 0x1e. Second loop from ev[2](0x22, stop) -> return.
    {
        const uint16_t sels[] = {0, 0x22, 0x22};
        const int used[] = {0, 1, 1};
        reset(sels, used, 3, +1);
        impl_setSpeedEventPointTop();
        CHECK(g_slCount == 1 && g_slArg == 0x19, "S2 setSpeedLimit(0x19)");
        CHECK(g_sleCount == 0, "S2 setSpeedLimitEvent not called");
        CHECK(bFrm() == 0x1e, "S2 b_Frm = 0x1e (ctrl cleared)");
        CHECK(speedCtrl() == 0, "S2 SpeedLimitCtrl = 0");
        CHECK(spdTop() == ev32(2), "S2 spdEventTop = ev[2] (stopped)");
        CHECK(g_checkCount == 2, "S2 checkEventListUse count = 2");
    }

    // ── S3: 0x19 path (sel==0x22, ctrl SET -> b_Frm stays 0) ────────────────
    // setSpeedLimit leaves ctrl = 1; re-read ctrl = 1 -> no b_Frm change.
    {
        const uint16_t sels[] = {0, 0x22, 0x22};
        const int used[] = {0, 1, 1};
        reset(sels, used, 3, +1);
        g_clearCtrl = 0;  // setSpeedLimit does NOT clear SpeedLimitCtrl
        impl_setSpeedEventPointTop();
        CHECK(g_slCount == 1 && g_slArg == 0x19, "S3 setSpeedLimit(0x19)");
        CHECK(bFrm() == 0, "S3 b_Frm = 0 (ctrl stayed set)");
        CHECK(speedCtrl() == 0, "S3 SpeedLimitCtrl = 0 (second loop reset)");
        CHECK(g_checkCount == 2, "S3 checkEventListUse count = 2");
    }

    // ── S4: 0x1a path (sel==0x23, ctrl cleared -> advance loop + b_Frm 0x1e) ─
    // ev[1](0x23, in use) -> setSpeedLimit(0x1a) [clears ctrl]. ctrl = 0 ->
    // advance loop from ev[2]: ev[3](0x60, no stop) -> advance ev[4](0x22,
    // stop) -> b_Frm = 0x1e. Second loop from ev[4](0x22, stop) -> return.
    {
        const uint16_t sels[] = {0, 0x23, 0x60, 0x60, 0x22};
        const int used[] = {0, 1, 1, 1, 1};
        reset(sels, used, 5, +1);
        impl_setSpeedEventPointTop();
        CHECK(g_slCount == 1 && g_slArg == 0x1a, "S4 setSpeedLimit(0x1a)");
        CHECK(g_sleCount == 0, "S4 setSpeedLimitEvent not called");
        CHECK(bFrm() == 0x1e, "S4 b_Frm = 0x1e (0x1a advance loop)");
        CHECK(speedCtrl() == 0, "S4 SpeedLimitCtrl = 0");
        CHECK(spdTop() == ev32(4), "S4 spdEventTop = ev[4] (advanced to stop)");
        CHECK(g_checkCount == 4, "S4 checkEventListUse count = 4");
    }

    // ── S5: stopSel boundary — 0x4e ADVANCES, 0x4d STOPS (2nd loop) ─────────
    // First loop: ev[1] not in use -> break. Second loop from ev[2](0x4e, no
    // stop) -> advance ev[3](0x4d, stop) -> return. Locks the decompiler
    // discrepancy at 0x4e (disasm advances, decompiler stops).
    {
        const uint16_t sels[] = {0, 0, 0x4e, 0x4d};
        const int used[] = {0, 0, 1, 1};
        reset(sels, used, 4, +1);
        impl_setSpeedEventPointTop();
        CHECK(g_slCount == 0 && g_sleCount == 0, "S5 no set* called");
        CHECK(bFrm() == 0, "S5 b_Frm = 0");
        CHECK(spdTop() == ev32(3), "S5 spdEventTop = ev[3] (0x4d stopped)");
        CHECK(g_checkCount == 3, "S5 checkEventListUse count = 3");
    }

    // ── S6: stopSel — 0x23 ADVANCES in the second loop ───────────────────────
    // First loop: ev[1] not in use. Second loop from ev[2](0x23, no stop) ->
    // advance ev[3](0x22, stop) -> return. Locks the decompiler discrepancy at
    // 0x23 (disasm advances, decompiler stops).
    {
        const uint16_t sels[] = {0, 0, 0x23, 0x22};
        const int used[] = {0, 0, 1, 1};
        reset(sels, used, 4, +1);
        impl_setSpeedEventPointTop();
        CHECK(g_slCount == 0 && g_sleCount == 0, "S6 no set* called");
        CHECK(bFrm() == 0, "S6 b_Frm = 0");
        CHECK(spdTop() == ev32(3), "S6 spdEventTop = ev[3] (0x22 stopped)");
        CHECK(g_checkCount == 3, "S6 checkEventListUse count = 3");
    }

    // ── S7: null group gate ──────────────────────────────────────────────────
    // getEventGrpPointAddr returns 0: b_Frm = 0, spdEventTop = 0, no checks.
    {
        const uint16_t sels[] = {0x4f};
        const int used[] = {1};
        reset(sels, used, 1, +1);
        g_grp32 = 0;  // null group
        impl_setSpeedEventPointTop();
        CHECK(spdTop() == 0, "S7 spdEventTop = 0 (null grp)");
        CHECK(bFrm() == 0, "S7 b_Frm = 0");
        CHECK(speedCtrl() == 0, "S7 SpeedLimitCtrl = 0 (untouched)");
        CHECK(g_checkCount == 0, "S7 checkEventListUse count = 0");
        CHECK(g_slCount == 0 && g_sleCount == 0, "S7 no set* called");
    }

    // ── S8: unbound base (negative control) ──────────────────────────────────
    // Hardening: a null base skips the stores; the walk returns (no crash).
    {
        const uint16_t sels[] = {0, 0x4f};
        const int used[] = {0, 1};
        reset(sels, used, 2, +1);
        s::p_speedGrp = nullptr;
        impl_setSpeedEventPointTop();  // must not fault
        s::p_speedGrp = g_base;
        CHECK(g_checkCount >= 0, "S8 no crash with null base");
    }

    if (failures == 0)
        std::printf("set_speed_event_point_top: all checks passed\n");
    return failures ? 1 : 0;
}
