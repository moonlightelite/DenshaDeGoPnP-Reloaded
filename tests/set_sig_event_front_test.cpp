// Locks the setSigEventFront (0x1bcc69) port against the disassembly.
//
// setSigEventFront is a 114-instruction routine (0x1bcc68-0x1bcd94). The key
// locked behaviour is the bit-test on (1 << d) where d = (u16)(selector - 0x24)
// (selector in [0x24,0x2d] => d in [0,9]):
//     0x1c7 = bits {0,1,2,6,7,8}  -> setHeisokuEventFront(-1);
//     0x38  = bits {3,4,5}        -> setJyounaiEventFront(-1);
//     bit 9 (d == 9)              -> no event, straight to ADVANCE.
// and the ADVANCE (SigEventTop += _RunDir*36 each step until an in-range event
// or a not-in-use event). The `(int)(bit << 16) < 0` atsTop branch is DEAD
// (d in [0,9] => bit 15 never set); the test locks that inGuide/flushoffGuide
// are NEVER called and sigChk/atsTop stay 0.
//
// The lock is, for every d in [0,9], exactly which of heisoku/jyounai fires;
// plus the ADVANCE outcome (exact SigEventTop + checkEventListUse count) and
// the not-in-use / null-SigEventTop gates.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include <sys/mman.h>
#include "map_32bit_compat.h"

#include "graphics/set_sig_event_front.h"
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
// @0x160. All addresses < 4GB.
static uint8_t* g_lo = nullptr;
static uint8_t* g_ev = nullptr;    // +0x00
static uint8_t* g_rt = nullptr;    // +0x160
static const int kNumEv = 10;
static const int kEvStride = 36;

static int g_used[kNumEv] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
static int g_checkCount = 0;
static int g_heisokuCount = 0;
static int g_heisokuArg = 0;
static int g_jyounaiCount = 0;
static int g_jyounaiArg = 0;
static int g_inGuideCount = 0;
static int g_flushoffCount = 0;
static int32_t g_runDir = 1;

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
static int fx_checkEventListUse(int, uint32_t p) {
    ++g_checkCount;
    const uint32_t base = low32(g_ev);
    if (p >= base && p < base + static_cast<uint32_t>(kNumEv) * kEvStride)
        return g_used[(p - base) / kEvStride];
    return 0;
}

static void fx_setHeisokuEventFront(int a) {
    ++g_heisokuCount;
    g_heisokuArg = a;
}
static void fx_setJyounaiEventFront(int a) {
    ++g_jyounaiCount;
    g_jyounaiArg = a;
}
static void fx_inGuide(int, int) { ++g_inGuideCount; }
static void fx_flushoffGuide(int) { ++g_flushoffCount; }

// ── The 0x6d26d8 base (sigChk @+0x00, atsTop @+0x04, atsSig @+0x08,
//    SigEventTop @+0x71c); >= 0x720 bytes ─────────────────────────────────────
static uint8_t g_base[0x740];

static int32_t sigChk() { return *reinterpret_cast<int32_t*>(g_base + 0x00); }
static int32_t atsTop() { return *reinterpret_cast<int32_t*>(g_base + 0x04); }
static uint32_t sigEventTop() { return *reinterpret_cast<uint32_t*>(g_base + 0x71c); }

static void resetEv(int ev0sel, int used0, int ev1sel, int used1, int used2) {
    std::memset(g_base, 0, sizeof(g_base));
    std::memset(g_used, 0, sizeof(g_used));
    for (int i = 0; i < kNumEv; ++i) setSel(i, 0x60);  // out of range default
    setSel(0, static_cast<uint16_t>(ev0sel));
    setSel(1, static_cast<uint16_t>(ev1sel));
    setSel(2, 0x60);
    g_used[0] = used0;
    g_used[1] = used1;
    g_used[2] = used2;
    *reinterpret_cast<uint32_t*>(g_base + 0x71c) = ev32(0);  // SigEventTop
    g_checkCount = 0;
    g_heisokuCount = 0;
    g_jyounaiCount = 0;
    g_heisokuArg = 0;
    g_jyounaiArg = 0;
    g_inGuideCount = 0;
    g_flushoffCount = 0;
}

int main() {
    namespace g = set_sig_detail;

    g_lo = static_cast<uint8_t*>(mmap(
        nullptr, 0x200, PROT_READ | PROT_WRITE,
        MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0));
    if (g_lo == MAP_FAILED) {
        std::printf("FAIL: MAP_32BIT mapping unavailable\n");
        return 1;
    }
    g_ev = g_lo + 0x00;
    g_rt = g_lo + 0x160;

    g::p_sigGrp = g_base;
    g::p_runDir = &g_runDir;
    g::p_guideId = nullptr;  // dead branch only; unbound
    g::s_checkEventListUse = fx_checkEventListUse;
    g::s_setHeisokuEventFront = fx_setHeisokuEventFront;
    g::s_setJyounaiEventFront = fx_setJyounaiEventFront;
    g::s_inGuide = fx_inGuide;
    g::s_flushoffGuide = fx_flushoffGuide;
    g_runDir = 1;

    // ── T1: full bit-mask sweep over d in [0,9] ──────────────────────────────
    // ev[0].sel = 0x24 + d (in use); ev[1] in use sel 0x40 (not in range);
    // ev[2] not in use. The ADVANCE goes ev[1] (not in range) -> ev[2] (not
    // in use) -> return; SigEventTop = ev[2]. Expected event per d:
    //   d in {0,1,2,6,7,8} -> heisoku; d in {3,4,5} -> jyounai; d == 9 -> none.
    for (int d = 0; d <= 9; ++d) {
        resetEv(0x24 + d, 1, 0x40, 1, 0);
        impl_setSigEventFront();
        const bool expectHeisoku =
            (d == 0 || d == 1 || d == 2 || d == 6 || d == 7 || d == 8);
        const bool expectJyounai = (d == 3 || d == 4 || d == 5);
        char msg[64];
        std::snprintf(msg, sizeof(msg), "T1 d=%d heisoku count", d);
        CHECK(g_heisokuCount == (expectHeisoku ? 1 : 0), msg);
        std::snprintf(msg, sizeof(msg), "T1 d=%d jyounai count", d);
        CHECK(g_jyounaiCount == (expectJyounai ? 1 : 0), msg);
        if (expectHeisoku)
            CHECK(g_heisokuArg == -1, "T1 heisoku arg = -1");
        if (expectJyounai)
            CHECK(g_jyounaiArg == -1, "T1 jyounai arg = -1");
        // ADVANCE outcome + dead-branch never fires.
        CHECK(sigEventTop() == ev32(2), "T1 SigEventTop = ev[2] (advanced)");
        CHECK(sigChk() == 0, "T1 sigChk untouched (dead branch never fires)");
        CHECK(atsTop() == 0, "T1 atsTop untouched (dead branch never fires)");
        CHECK(g_inGuideCount == 0, "T1 inGuide never called");
        CHECK(g_flushoffCount == 0, "T1 flushoffGuide never called");
        CHECK(g_checkCount == 3, "T1 checkEventListUse count = 3");
    }

    // ── T2: heisoku -> next event in range stops the ADVANCE ────────────────
    // ev[0] sel 0x24 (d=0, heisoku); ev[1] in use sel 0x24 (in range) ->
    // ADVANCE stops at ev[1]. SigEventTop = ev[1].
    {
        resetEv(0x24, 1, 0x24, 1, 1);
        impl_setSigEventFront();
        CHECK(g_heisokuCount == 1, "T2 heisoku called");
        CHECK(g_jyounaiCount == 0, "T2 jyounai not called");
        CHECK(sigEventTop() == ev32(1), "T2 SigEventTop = ev[1] (in range)");
        CHECK(g_checkCount == 2, "T2 checkEventListUse count = 2");
    }

    // ── T3: not-in-use at entry -> immediate return ─────────────────────────
    // ev[0] not in use: checkEventListUse(0, ev[0]) == 0 -> return. No event,
    // SigEventTop unchanged.
    {
        resetEv(0x24, 0, 0x40, 1, 0);  // ev[0] NOT in use
        impl_setSigEventFront();
        CHECK(g_heisokuCount == 0 && g_jyounaiCount == 0, "T3 no event");
        CHECK(sigEventTop() == ev32(0), "T3 SigEventTop unchanged");
        CHECK(g_checkCount == 1, "T3 checkEventListUse count = 1");
    }

    // ── T4: SigEventTop == 0 -> immediate return ─────────────────────────────
    {
        resetEv(0x24, 1, 0x40, 1, 0);
        *reinterpret_cast<uint32_t*>(g_base + 0x71c) = 0;  // SigEventTop = 0
        g_checkCount = 0;
        impl_setSigEventFront();
        CHECK(g_heisokuCount == 0 && g_jyounaiCount == 0, "T4 no event");
        CHECK(sigEventTop() == 0, "T4 SigEventTop = 0");
        CHECK(g_checkCount == 1, "T4 checkEventListUse count = 1");
    }

    // ── T5: unbound base (negative control: no crash) ────────────────────────
    {
        resetEv(0x24, 1, 0x40, 1, 0);
        g::p_sigGrp = nullptr;
        impl_setSigEventFront();  // must not fault
        g::p_sigGrp = g_base;
        CHECK(g_heisokuCount == 0, "T5 no event with null base");
    }

    if (failures == 0)
        std::printf("set_sig_event_front: all checks passed\n");
    return failures ? 1 : 0;
}
