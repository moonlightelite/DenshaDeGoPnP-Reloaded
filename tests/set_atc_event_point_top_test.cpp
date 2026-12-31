// Locks the setAtcEventPointTop (0x1baf29) port against the disassembly.
//
// setAtcEventPointTop is a 90-instruction routine (0x1baf28-0x1bb01c) with
// three passes, all stepping the 36-byte EVENT_TAG list by _RunDir*36:
//   (1) reverse scan from (group - _RunDir*36): the FIRST in-use event whose
//       (u16)(selector - 0x4f) <= 6 (selector in [0x4f,0x55]) is passed to
//       setAtcEvent; the scan stops early at a not-in-use event.
//   (2) forward advance of atcEventTop (stored each step) while in use, until
//       an in-range event or a not-in-use event.
//   (3) buffer fill from the landing event: every in-range event is stored into
//       atcSigBuf (8-byte {u32 ptr, int32 val} entries) with val 7, up to 64;
//       selector 0x15 is counted (not stored) and on the 3rd a null is stored
//       and the function returns.
// Every path ends at the shared tail (b_Frm = 0).
//
// The "in range" predicate is (u16)(sel - 0x4f) <= 6 — selector in [0x4f,0x55].
// The lock is the exact atcSigBuf contents (ptr + val per entry), atcEventTop,
// frontChk, b_Frm, the setAtcEvent call argument, and the exact
// checkEventListUse call count for each pass combination:
//   A: buffer fill (3 in-range + one 0x15 counted + list end), no reverse hit.
//   B: 0x15 counting — the third 0x15 stores a null and returns.
//   C: reverse-scan hit (setAtcEvent) + one forward advance + 1-entry fill.
//   D: null group gate (b_Frm = 0, no checks).
//   E: unbound base (negative control: no crash, first pass only).
#include <cstdint>
#include <cstdio>
#include <cstring>

#include <sys/mman.h>
#include "map_32bit_compat.h"

#include "graphics/set_atc_event_point_top.h"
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
static int g_setAtcCount = 0;
static uint32_t g_setAtcArg = 0;
static int32_t g_runDir = 1;
static uint32_t g_grp32 = 0;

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

static void fx_setAtcEvent(uint32_t e) {
    ++g_setAtcCount;
    g_setAtcArg = e;
}

// ── The 0x6d2494 base (atcSigBuf @+0x0, frontChk @+0x208, b_Frm @+0x20c,
//    atcEventTop @+0x210) ─────────────────────────────────────────────────────
static uint8_t g_base[0x220];

static uint32_t bufPtr(int idx) {
    return *reinterpret_cast<uint32_t*>(g_base + idx * 8);
}
static int32_t bufVal(int idx) {
    return *reinterpret_cast<int32_t*>(g_base + idx * 8 + 4);
}
static uint32_t atcEventTop() {
    return *reinterpret_cast<uint32_t*>(g_base + 0x210);
}
static int frontChk() { return *reinterpret_cast<int32_t*>(g_base + 0x208); }
static int bFrm() { return *reinterpret_cast<int32_t*>(g_base + 0x20c); }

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
    g_setAtcCount = 0;
    g_setAtcArg = 0;
}

int main() {
    namespace a = set_atc_detail;

    g_lo = static_cast<uint8_t*>(mmap(
        nullptr, 0x200, PROT_READ | PROT_WRITE,
        MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0));
    if (g_lo == MAP_FAILED) {
        std::printf("FAIL: MAP_32BIT mapping unavailable\n");
        return 1;
    }
    g_ev = g_lo + 0x00;
    g_rt = g_lo + 0x160;

    a::p_atcGrp = g_base;
    a::p_runDir = &g_runDir;
    a::s_getEventGrpPointAddr = fx_getEventGrpPointAddr;
    a::s_checkEventListUse = fx_checkEventListUse;
    a::s_setAtcEvent = fx_setAtcEvent;

    // ── Phase A: buffer fill (no reverse hit) ────────────────────────────────
    // runDir = +1, grp = ev[2]. ev[1] not in use (reverse scan stops). ev[2]
    // (0x4f, in range) -> second loop breaks. Fill from ev[2]: ev[2](0x4f)
    // store, ev[3](0x50) store, ev[4](0x15) count, ev[5](0x51) store, ev[6]
    // not in use -> tail. atcSigBuf[0..2] = {ev2,ev3,ev5} val 7.
    {
        const uint16_t sels[] = {0, 0, 0x4f, 0x50, 0x15, 0x51};
        const int used[] = {0, 0, 1, 1, 1, 1};  // ev6 (idx6) stays 0 (unused)
        reset(sels, used, 6, +1);
        impl_setAtcEventPointTop();
        CHECK(g_setAtcCount == 0, "phaseA setAtcEvent not called");
        CHECK(bufPtr(0) == ev32(2) && bufVal(0) == 7, "phaseA buf[0] = ev2/7");
        CHECK(bufPtr(1) == ev32(3) && bufVal(1) == 7, "phaseA buf[1] = ev3/7");
        CHECK(bufPtr(2) == ev32(5) && bufVal(2) == 7, "phaseA buf[2] = ev5/7");
        for (int i = 3; i < 64; ++i)
            CHECK(bufPtr(i) == 0 && bufVal(i) == 0, "phaseA buf[3..63] zero");
        CHECK(atcEventTop() == ev32(2), "phaseA atcEventTop = grp (no advance)");
        CHECK(frontChk() == 0, "phaseA frontChk = 0");
        CHECK(bFrm() == 0, "phaseA b_Frm = 0");
        CHECK(g_checkCount == 7, "phaseA checkEventListUse count = 7");
    }

    // ── Phase B: 0x15 counting (third 0x15 -> null + return) ────────────────
    // Fill from ev[2]: ev[2](0x4f) store (idx=1); ev[3](0x15) c15=1;
    // ev[4](0x15) c15=2; ev[5](0x15) c15=3 -> buf[1].ptr = 0, return.
    {
        const uint16_t sels[] = {0, 0, 0x4f, 0x15, 0x15, 0x15};
        const int used[] = {0, 0, 1, 1, 1, 1};
        reset(sels, used, 6, +1);
        impl_setAtcEventPointTop();
        CHECK(bufPtr(0) == ev32(2) && bufVal(0) == 7, "phaseB buf[0] = ev2/7");
        CHECK(bufPtr(1) == 0, "phaseB buf[1].ptr = 0 (3rd 0x15 null)");
        CHECK(bufVal(1) == 0, "phaseB buf[1].val untouched (0)");
        for (int i = 2; i < 64; ++i)
            CHECK(bufPtr(i) == 0, "phaseB buf[2..63] zero");
        CHECK(g_checkCount == 6, "phaseB checkEventListUse count = 6");
        CHECK(g_setAtcCount == 0, "phaseB setAtcEvent not called");
    }

    // ── Phase C: reverse-scan hit + forward advance + 1-entry fill ──────────
    // runDir = +1, grp = ev[2]. ev[1](0x4f, in use) -> reverse scan hits:
    // setAtcEvent(ev[1]). ev[2](0x60, not in range) -> advance to ev[3](0x4f,
    // in range) -> atcEventTop = ev[3], break. Fill from ev[3]: ev[3] store,
    // ev[4] not in use -> tail. atcSigBuf[0] = ev[3]/7.
    {
        const uint16_t sels[] = {0, 0x4f, 0x60, 0x4f};
        const int used[] = {0, 1, 1, 1};  // ev[4] (idx4) stays 0 (unused)
        reset(sels, used, 4, +1);
        impl_setAtcEventPointTop();
        CHECK(g_setAtcCount == 1, "phaseC setAtcEvent called once");
        CHECK(g_setAtcArg == ev32(1), "phaseC setAtcEvent(ev[1])");
        CHECK(bufPtr(0) == ev32(3) && bufVal(0) == 7, "phaseC buf[0] = ev3/7");
        for (int i = 1; i < 64; ++i)
            CHECK(bufPtr(i) == 0, "phaseC buf[1..63] zero");
        CHECK(atcEventTop() == ev32(3), "phaseC atcEventTop = ev[3] (advanced)");
        CHECK(frontChk() == 0, "phaseC frontChk = 0");
        CHECK(bFrm() == 0, "phaseC b_Frm = 0");
        CHECK(g_checkCount == 5, "phaseC checkEventListUse count = 5");
    }

    // ── Phase D: null group gate ─────────────────────────────────────────────
    // getEventGrpPointAddr returns 0: atcEventTop = 0, b_Frm = 0, no
    // checkEventListUse calls, setAtcEvent not called.
    {
        const uint16_t sels[] = {0x4f};
        const int used[] = {1};
        reset(sels, used, 1, +1);
        g_grp32 = 0;  // null group
        impl_setAtcEventPointTop();
        CHECK(atcEventTop() == 0, "phaseD atcEventTop = 0 (null grp)");
        CHECK(bFrm() == 0, "phaseD b_Frm = 0");
        CHECK(frontChk() == 0, "phaseD frontChk untouched (0)");
        CHECK(g_checkCount == 0, "phaseD checkEventListUse count = 0");
        CHECK(g_setAtcCount == 0, "phaseD setAtcEvent not called");
    }

    // ── Phase E: unbound base (negative control) ─────────────────────────────
    // Hardening: a null base skips the stores; atcEventTop reload reads 0 so
    // the walk returns after the first pass (no crash). Phase-A setup: the
    // reverse scan does 1 check (ev[1] not in use) then returns.
    {
        const uint16_t sels[] = {0, 0, 0x4f, 0x50};
        const int used[] = {0, 0, 1, 1};
        reset(sels, used, 4, +1);
        a::p_atcGrp = nullptr;
        impl_setAtcEventPointTop();  // must not fault
        CHECK(g_checkCount == 1, "phaseE first pass only with null base");
        a::p_atcGrp = g_base;
    }

    if (failures == 0)
        std::printf("set_atc_event_point_top: all checks passed\n");
    return failures ? 1 : 0;
}
