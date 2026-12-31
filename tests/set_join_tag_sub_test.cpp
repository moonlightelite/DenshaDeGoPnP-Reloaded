// Locks the setJoinTag_sub (0x1c13fd) port against the disassembly.
//
// setJoinTag_sub is the join-stop RAIL_TRIG slot allocator + EVENT_TAG stamp
// (116 instructions, 0x1c13fc-0x1c1534): args r0 = param_1 (int), r1 =
// evtag (EVENT_TAG*), r2 = rail (RAIL_TRIG*), s0 = f4, s1 = f5. It finds the
// FIRST of the 9 join-stop slots (0x6d2ed8, 0x38 stride) whose (int16) flag
// at slot+4 is -1 (checked in slot order 0..8) and returns if none. On a
// hit: (1) copy the 3×0x10 RAIL_TRIG records + the two tail words from rail
// into the slot ([slot+0x30] is later OVERWRITTEN by param_1); (2) move the
// slot's route position by sign * (f4 + f5) — f4+f5 in ONE RN add, the sign
// multiply in a SECOND RN step (no FMA; sign = -1.0f iff the source rail's
// line_direction (s16 @ rail+6) is nonzero), via RilMoveRoute(pos, delta)
// with pos = {slot.routeID, slot.dist} read AFTER the copy; (3) slot stores
// in disasm order: [slot+0xc] = newDist, [slot+0x30] = param_1, [slot+8] =
// newRid, [slot+4] = 0x16 (strh); (4) stamp the EVENT_TAG in disasm store
// order: +8 s16 0x16, +0x18 f32 = RilGetRoutePosDistForword({*(0x6f0428),
// 0.0f}, {newRid, newDist}), +0x20 s32 = (int)slot, +0xc s32 = param_1,
// +0 s16 0, +2 s16 0, +4 s32 0, +0x10 s32 -1, +0x14 s32 -1.
//
// Exact float constants locked (f4 = 0.1f, f5 = 0.2f, dist = 10.5f):
//   f4 + f5 = 0.30000001192092896f = 0x3e99999a
//   -(f4+f5) = 0xbe99999a
//   10.5f + (f4+f5) = 10.800000190734863f = 0x412ccccd
//   10.5f - (f4+f5) = 10.199999809265137f = 0x41233333
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <sys/mman.h>
#include "map_32bit_compat.h"

#include "graphics/set_join_tag_sub.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// ── Fixtures (MAP_32BIT: the slot-table pointer round-trips through the
//    32-bit store at evtag+0x20 — see the cursor2_move_test idiom) ──────────
// Layout in the low region (0x50000 bytes):
//   0x00000  slot table, 9 records x 0x38 (0x1e0)
//   0x10000  rail source (0x40)
//   0x10100  evtag (0x30)
//   0x10200  StartRoute (0x4)
static uint8_t* g_lo = nullptr;
static char* slotTable() { return reinterpret_cast<char*>(g_lo + 0x00000); }
static uint8_t* rail() { return g_lo + 0x10000; }
static uint8_t* evtag() { return g_lo + 0x10100; }
static int32_t* startRoute() {
    return reinterpret_cast<int32_t*>(g_lo + 0x10200);
}

// ── Seam call recorders ─────────────────────────────────────────────────────
static int32_t g_moveCalls = 0;
static float g_delta = 0.0f;  // the delta RilMoveRoute received
static int32_t g_pos0 = 0;    // pos[0] (routeID) as seen by the seam
static float g_pos1 = 0.0f;   // pos[1] (dist) as seen by the seam
static void f_move(int32_t* pos, float delta) {
    ++g_moveCalls;
    g_delta = delta;
    g_pos0 = pos[0];
    g_pos1 = *reinterpret_cast<float*>(&pos[1]);
    // deterministic simulation: dist += delta, route unchanged
    *reinterpret_cast<float*>(&pos[1]) = g_pos1 + delta;
}

static int32_t g_rpdCalls = 0;
static int32_t g_rpdA0 = 0, g_rpdB0 = 0;
static float g_rpdA1 = 0.0f, g_rpdB1 = 0.0f;
static float f_rpd(const int32_t* a, const int32_t* b) {
    ++g_rpdCalls;
    g_rpdA0 = a[0];
    g_rpdB0 = b[0];
    g_rpdA1 = *reinterpret_cast<const float*>(&a[1]);
    g_rpdB1 = *reinterpret_cast<const float*>(&b[1]);
    return 7.25f;
}

static void resetRecorders() {
    g_moveCalls = 0;
    g_delta = 0.0f;
    g_pos0 = 0;
    g_pos1 = 0.0f;
    g_rpdCalls = 0;
    g_rpdA0 = 0;
    g_rpdB0 = 0;
    g_rpdA1 = 0.0f;
    g_rpdB1 = 0.0f;
}

// ── Shared fixture setup ────────────────────────────────────────────────────
static const int32_t kParam1 = 0x00c0ffee;
static const int32_t kStartRoute = 0x00d00001;
static const int32_t kTail0 = 0x51ee0000;
static const int32_t kTail1 = 0x51ee0001;
static const int32_t kRid = 0xab000002;  // rail+8
static const float kDist = 10.5f;        // rail+0xc
static const int32_t kDistBits = 0x41280000;

static int32_t railWord(int i) { return 0xab000000 + i; }

static void patternSlots(char* tab) {
    // slot i: sentinel word at +0, 0x5a fill elsewhere
    for (int i = 0; i < 9; ++i) {
        char* s = tab + i * 0x38;
        std::memset(s, 0x5a, 0x38);
        *reinterpret_cast<int32_t*>(s + 0) = 0x11110000 + i;
    }
}

// flag at slot+4: -1 free, 0x16 in use
static void setFlag(char* tab, int slot, int16_t flag) {
    *reinterpret_cast<int16_t*>(tab + slot * 0x38 + 4) = flag;
}

static void setupRail(int16_t lineDir) {
    int32_t* r = reinterpret_cast<int32_t*>(rail());
    for (int i = 0; i < 12; ++i) r[i] = railWord(i);
     // s16 @ rail+6 = the UPPER 16 bits of r[1] (r[1] covers offsets 4..7)
     r[1] = 0x0001 | (static_cast<int32_t>(lineDir) << 16);
    r[2] = kRid;
    r[3] = kDistBits;
    *reinterpret_cast<int32_t*>(rail() + 0x30) = kTail0;
    *reinterpret_cast<int32_t*>(rail() + 0x34) = kTail1;
}

static void setupEvtag() { std::memset(evtag(), 0xee, 0x30); }

static void resetPhase(int16_t lineDir, int freeSlotA, int freeSlotB) {
    resetRecorders();
    patternSlots(slotTable());
    for (int i = 0; i < 9; ++i) setFlag(slotTable(), i, 0x16);
    if (freeSlotA >= 0) setFlag(slotTable(), freeSlotA, -1);
    if (freeSlotB >= 0) setFlag(slotTable(), freeSlotB, -1);
    setupRail(lineDir);
    setupEvtag();
    *startRoute() = kStartRoute;
}

static int32_t w32(const char* p, int off) {
    return *reinterpret_cast<const int32_t*>(p + off);
}

static uint32_t bitsOf(float f) {
    return *reinterpret_cast<const uint32_t*>(&f);
}

// Verify one fully-used slot (the fired one) holds the exact final content.
static void checkUsedSlot(const char* tab, int slot, uint32_t wantNewDistBits) {
    const char* s = tab + slot * 0x38;
    CHECK(w32(s, 0) == 0xab000000, "slot record0 word0");
    CHECK(*reinterpret_cast<const int16_t*>(s + 4) == 0x16, "slot flag 0x16");
    CHECK(w32(s, 8) == kRid, "slot routeID");
    CHECK(w32(s, 0xc) == static_cast<int32_t>(wantNewDistBits), "slot dist");
    for (int i = 4; i <= 11; ++i)
        CHECK(w32(s, i * 4) == railWord(i), "slot record word copy");
    CHECK(w32(s, 0x30) == kParam1, "slot+0x30 = param1 (tail overwritten)");
    CHECK(w32(s, 0x34) == kTail1, "slot+0x34 = rail tail1");
}

 static void checkUnusedSlot(const char* tab, int slot) {
     const char* s = tab + slot * 0x38;
     CHECK(w32(s, 0) == 0x11110000 + slot, "unused slot sentinel");
 }

// Verify the EVENT_TAG stamp (disasm store set) and the untouched tail bytes.
static void checkEvtag(int32_t wantSlotPtr, float wantDist) {
    const char* e = reinterpret_cast<const char*>(evtag());
    CHECK(w32(e, 0) == 0, "evtag +0/+2 s16 pair = 0");
    CHECK(w32(e, 4) == 0, "evtag +4 s32 = 0");
    CHECK(*reinterpret_cast<const int16_t*>(e + 8) == 0x16, "evtag +8 s16");
    CHECK(w32(e, 0xc) == kParam1, "evtag +0xc = param1");
    CHECK(w32(e, 0x10) == -1, "evtag +0x10 = -1");
    CHECK(w32(e, 0x14) == -1, "evtag +0x14 = -1");
    CHECK(*reinterpret_cast<const float*>(e + 0x18) == wantDist,
          "evtag +0x18 f32 dist");
    CHECK(w32(e, 0x20) == wantSlotPtr, "evtag +0x20 = (int)slot");
    for (int j = 0x24; j < 0x30; ++j)
        CHECK(evtag()[j] == 0xee, "evtag tail untouched");
}

static int32_t slotPtrOf(const char* tab, int slot) {
    return static_cast<int32_t>(
        reinterpret_cast<uintptr_t>(tab + slot * 0x38) & 0xffffffffu);
}

int main() {
    void* lo = mmap(nullptr, 0x50000, PROT_READ | PROT_WRITE,
                    MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
    if (lo == MAP_FAILED) {
        std::printf("FAIL cannot map 32-bit region\n");
        return 1;
    }
#ifdef __LP64__
    if (reinterpret_cast<uintptr_t>(lo) >= 0x80000000u) {
        std::printf("FAIL cannot map 32-bit region\n");
        return 1;
    }
#endif
    g_lo = static_cast<uint8_t*>(lo);

    namespace d = set_join_tag_sub_detail;
    d::s_rilMoveRoute = f_move;
    d::s_rilGetRoutePosDistForword = f_rpd;
    d::p_joinSlotTable = slotTable();
    d::p_startRoute = startRoute();

    const int32_t wantSlot3 = slotPtrOf(slotTable(), 3);

    // -- Scenario 1: free slot at 3, lineDir = 0 (sign +1.0f) ──────────────
    resetPhase(0, 3, -1);
    impl_setJoinTag_sub(kParam1, evtag(), rail(), 0.1f, 0.2f);
    {
        CHECK(g_moveCalls == 1, "s1 move called once");
        CHECK(g_delta == 0.30000001192092896f, "s1 delta = f4+f5");
        CHECK(bitsOf(g_delta) == 0x3e99999a, "s1 delta bits");
        CHECK(g_pos0 == kRid, "s1 pre-move pos routeID");
        CHECK(g_pos1 == kDist, "s1 pre-move pos dist");
        const float wantNewDist = kDist + g_delta;  // second RN step
        CHECK(bitsOf(wantNewDist) == 0x412ccccd,
              "s1 newDist bits (10.5f + (f4+f5))");
        checkUsedSlot(slotTable(), 3, bitsOf(wantNewDist));
        checkUnusedSlot(slotTable(), 2);
        checkUnusedSlot(slotTable(), 4);
        CHECK(g_rpdCalls == 1, "s1 rpd called once");
        CHECK(g_rpdA0 == kStartRoute, "s1 rpd a[0] = StartRoute");
        CHECK(g_rpdA1 == 0.0f, "s1 rpd a[1] = 0.0f");
        CHECK(g_rpdB0 == kRid, "s1 rpd b[0] = newRid");
        CHECK(g_rpdB1 == wantNewDist, "s1 rpd b[1] = newDist");
        checkEvtag(wantSlot3, 7.25f);
    }

    // -- Scenario 2: free slot at 0, lineDir != 0 (sign -1.0f) ─────────────
    resetPhase(-2, 0, -1);
    impl_setJoinTag_sub(kParam1, evtag(), rail(), 0.1f, 0.2f);
    {
        CHECK(g_moveCalls == 1, "s2 move called once");
        CHECK(bitsOf(g_delta) == 0xbe99999a, "s2 delta = -(f4+f5) bits");
        const float wantNewDist = kDist + g_delta;
        CHECK(bitsOf(wantNewDist) == 0x41233333,
              "s2 newDist bits (10.5f - (f4+f5))");
        checkUsedSlot(slotTable(), 0, bitsOf(wantNewDist));
        checkUnusedSlot(slotTable(), 1);
        CHECK(g_rpdCalls == 1, "s2 rpd called once");
        CHECK(g_rpdB1 == wantNewDist, "s2 rpd b[1] = newDist");
        checkEvtag(slotPtrOf(slotTable(), 0), 7.25f);
    }

    // -- Scenario 3: first free slot wins (2 and 5 free -> slot 2) ─────────
    resetPhase(0, 2, 5);
    impl_setJoinTag_sub(kParam1, evtag(), rail(), 0.1f, 0.2f);
    {
        CHECK(g_moveCalls == 1, "s3 move called once");
        checkUsedSlot(slotTable(), 2, 0x412ccccd);
        checkUnusedSlot(slotTable(), 5);  // 5 never touched
        CHECK(w32(slotTable() + 5 * 0x38, 0) == 0x11110005, "s3 slot5 word0");
        CHECK(*reinterpret_cast<const int16_t*>(slotTable() + 5 * 0x38 +
                                          4) == -1,
              "s3 slot5 still free (-1)");
        checkEvtag(slotPtrOf(slotTable(), 2), 7.25f);
    }

    // -- Scenario 4: no free slot -> no side effects at all ────────────────
    resetPhase(0, -1, -1);
    impl_setJoinTag_sub(kParam1, evtag(), rail(), 0.1f, 0.2f);
    {
        CHECK(g_moveCalls == 0, "s4 no move call");
        CHECK(g_rpdCalls == 0, "s4 no rpd call");
        for (int i = 0; i < 9; ++i)
            CHECK(*reinterpret_cast<const int16_t*>(slotTable() + i * 0x38 +
                                                    4) == 0x16,
                  "s4 slot flags intact");
        CHECK(w32(slotTable(), 0) == 0x11110000, "s4 slot0 word0 intact");
        for (int j = 0; j < 0x30; ++j)
            CHECK(evtag()[j] == 0xee, "s4 evtag untouched");
    }

    // -- Scenario 5: unbound seams -> move skipped, dist = 0.0f ────────────
    resetPhase(0, 3, -1);
    d::s_rilMoveRoute = nullptr;
    d::s_rilGetRoutePosDistForword = nullptr;
    impl_setJoinTag_sub(kParam1, evtag(), rail(), 0.1f, 0.2f);
    {
        CHECK(g_moveCalls == 0, "s5 no move call");
        CHECK(g_rpdCalls == 0, "s5 no rpd call");
        checkUsedSlot(slotTable(), 3,
                      static_cast<uint32_t>(kDistBits));  // dist as copied
        checkEvtag(wantSlot3, 0.0f);  // unbound distance = 0.0f
    }
    d::s_rilMoveRoute = f_move;
    d::s_rilGetRoutePosDistForword = f_rpd;

    // -- Scenario 6: null pointers -> no side effects ──────────────────────
    resetPhase(0, 3, -1);
    impl_setJoinTag_sub(kParam1, evtag(), nullptr, 0.1f, 0.2f);
    CHECK(g_moveCalls == 0 && g_rpdCalls == 0, "s6 null rail: no calls");
    for (int j = 0; j < 0x30; ++j)
        CHECK(evtag()[j] == 0xee, "s6 null rail: evtag untouched");

    resetPhase(0, 3, -1);
    impl_setJoinTag_sub(kParam1, nullptr, rail(), 0.1f, 0.2f);
    CHECK(g_moveCalls == 0 && g_rpdCalls == 0, "s6 null evtag: no calls");
    checkUnusedSlot(slotTable(), 3);

    resetPhase(0, 3, -1);
    d::p_joinSlotTable = nullptr;
    impl_setJoinTag_sub(kParam1, evtag(), rail(), 0.1f, 0.2f);
    CHECK(g_moveCalls == 0 && g_rpdCalls == 0, "s6 null table: no calls");
    for (int j = 0; j < 0x30; ++j)
        CHECK(evtag()[j] == 0xee, "s6 null table: evtag untouched");
    d::p_joinSlotTable = slotTable();

    if (failures == 0) std::printf("set_join_tag_sub: all checks passed\n");
    return failures;
}
