// Locks the setTrainJoinStopTrigger (0x1c0471) port against the disassembly.
//
// setTrainJoinStopTrigger is the join-stop tag installer (117 instructions,
// 0x1c0470-0x1c05c0): stationId = *(int*)(getStationStatus()+0x18); bail if
// the TaikouJoinTrig table (0x6d2eb0) is null; scan records i =
// 0..min(num-1, 95) (0x2c8 stride, tag = (int16)(rec+0xcc)) for target1 =
// stationId + (mainDir1 < 0); on a hit FIRE A: name = IDtoName(ln,
// stationId), ev = GetMainStationEvent(name), recbase = rec+0xb4, copy
// recbase+0xa8 (0x20) -> ev[0], [ev[0]+0x20] = *(recbase+0xc8), recbase+0xcc
// (0x20) -> ev[1], [ev[1]+0x20] = *(recbase+0xec). On a miss: target2 =
// stationId + mainDir1 + (mainDir2 < 0) (mainDir RE-READ after the 2nd
// getTaikouList_num call), scan again for target2, and on a hit FIRE B:
// name = IDtoName(ln, stationId + mainDir2), recbase = rec+0x00.
//
// The two trailing pointer reads are at rec+0x17c (A) / rec+0x1a0 (A) /
// rec+0xc8 (B) / rec+0xec (B) (recbase = rec + 0xb4 in A, rec in B; both
// +0xc8 and +0xec from recbase land word-aligned).
// 6 the num=1 boundary (record 1 not checked). 7 num=0 both phases. 8
// null table (only the getStationStatus call). 9 unbound seams (no calls,
// dests intact).
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <sys/mman.h>
#include "map_32bit_compat.h"

#include "graphics/set_train_join_stop_trigger.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// ── Operation log ────────────────────────────────────────────────────────────
enum {
    OP_ST = 1,  // getStationStatus
    OP_NUM,     // getTaikouList_num: arg = the returned value
    OP_IDNAME,  // trStStationIDToName: arg = the stationId argument
    OP_EV,      // trStGetMainStationEvent: arg = the name argument
};

struct Op {
    int kind;
    intptr_t arg;
};

static Op g_ops[32];
static int g_opsN = 0;
static void logOp(int kind, intptr_t arg) {
    if (g_opsN < 32)
        g_ops[g_opsN] = {kind, arg};
    ++g_opsN;
}
static void clearOps() { g_opsN = 0; }

// ── Fixtures (MAP_32BIT: the table pointer and the dest pointers round-trip
//    through 32-bit stores — see the cursor2_move_test idiom) ────────────────
// Layout in the low region (0x50000 bytes):
//   0x00000  small table, 5 records x 0x2c8 (0x1640)
//   0x20000  dest0 (0x30), dest1 (0x30)
//   0x20060  station record (0x20)
//   0x20080  ev slots (int[2])
//   0x30000  large table, 96 records x 0x2c8 (0x16400)
static uint8_t* g_lo = nullptr;
static uint8_t* smallTjt() { return g_lo + 0x00000; }
static uint8_t* largeTjt() { return g_lo + 0x30000; }
static uint8_t* dest0() { return g_lo + 0x20000; }
static uint8_t* dest1() { return g_lo + 0x20040; }
static uint8_t* station() { return g_lo + 0x20060; }
static int32_t* evSlots() { return reinterpret_cast<int32_t*>(g_lo + 0x20080); }

static int32_t g_mainDir = 1;
static int32_t g_tjtPtr = 0;  // low address of the table
static int32_t g_lineName = 0xabc00001;
static int32_t g_num1 = 0, g_num2 = 0, g_numCall = 0;

// Seamed callees.
static int32_t* f_st() {
    logOp(OP_ST, 0);
    return reinterpret_cast<int32_t*>(station());
}
static int32_t f_num() {
    g_numCall = ++g_numCall;
    const int32_t v = (g_numCall == 1) ? g_num1 : g_num2;
    logOp(OP_NUM, v);
    return v;
}
static int32_t f_idname(int32_t ln, int32_t sid) {
    (void)ln;
    logOp(OP_IDNAME, sid);
    return 0x11110000 + sid;
}
static int32_t* f_ev(int32_t name) {
    logOp(OP_EV, name);
    evSlots()[0] = static_cast<int32_t>(reinterpret_cast<uintptr_t>(dest0()) &
                                         0xffffffffu);
    evSlots()[1] = static_cast<int32_t>(reinterpret_cast<uintptr_t>(dest1()) &
                                         0xffffffffu);
    return evSlots();
}

static void bindAll() {
    namespace d = set_train_join_stop_trigger_detail;
    d::s_getStationStatus = f_st;
    d::s_getTaikouListNum = f_num;
    d::s_trStStationIDToName = f_idname;
    d::s_trStGetMainStationEvent = f_ev;
    d::p_mainDir = &g_mainDir;
    d::p_taikouJoinTrig = &g_tjtPtr;
    d::p_lineName = &g_lineName;
}

// Byte-pattern the table: byte j = (j*31 + 7) & 0xff (period 256, so any
// 4-byte window at a wrong offset differs). Then override the tags and the
// controlled pointer words.
static void patternTable(uint8_t* t, int records) {
    for (int j = 0; j < records * 0x2c8; ++j)
        t[j] = static_cast<uint8_t>((j * 31 + 7) & 0xff);
}
static void setTag(uint8_t* t, int rec, int16_t tag) {
    *reinterpret_cast<int16_t*>(t + rec * 0x2c8 + 0xcc) = tag;
}
static void setPtrWord(uint8_t* t, int rec, int off, uint32_t v) {
    *reinterpret_cast<uint32_t*>(t + rec * 0x2c8 + off) = v;
}
// Generic 4-byte LE reader/writer for the byte-pattern checks.
static uint32_t unalignedAt(const uint8_t* p, int off) {
    return static_cast<uint32_t>(p[off]) |
           (static_cast<uint32_t>(p[off + 1]) << 8) |
           (static_cast<uint32_t>(p[off + 2]) << 16) |
           (static_cast<uint32_t>(p[off + 3]) << 24);
}

static void resetPhase(int stationId, int mainDir) {
    clearOps();
    g_numCall = 0;
    g_mainDir = mainDir;
    g_lineName = 0xabc00001;
    *reinterpret_cast<int32_t*>(station() + 0x18) = stationId;
    std::memset(dest0(), 0xaa, 0x30);
    std::memset(dest1(), 0xaa, 0x30);
}

// Verify dest0/dest1 hold the 0x20 copy + trailing pointer from recbase.
static void checkFire(uint8_t* t, int rec, int recbaseOff, uint32_t ptr0,
                      uint32_t ptr1) {
    const uint8_t* rb = t + rec * 0x2c8 + recbaseOff;
    for (int k = 0; k < 8; ++k) {
        CHECK(unalignedAt(dest0(), k * 4) == unalignedAt(rb, 0xa8 + k * 4),
              "fire dest0 copy word");
        CHECK(unalignedAt(dest1(), k * 4) == unalignedAt(rb, 0xcc + k * 4),
              "fire dest1 copy word");
    }
    CHECK(unalignedAt(dest0(), 0x20) == ptr0, "fire dest0 trailing ptr");
    CHECK(unalignedAt(dest1(), 0x20) == ptr1, "fire dest1 trailing ptr");
    // Untouched tail (past +0x24).
    CHECK(dest0()[0x24] == 0xaa, "fire dest0 tail intact");
    CHECK(dest1()[0x24] == 0xaa, "fire dest1 tail intact");
}

int main() {
    namespace d = set_train_join_stop_trigger_detail;

    void* lo = mmap(nullptr, 0x50000, PROT_READ | PROT_WRITE,
                    MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
    if (lo == MAP_FAILED) {
        std::printf("FAIL: MAP_32BIT mapping unavailable\n");
        return 1;
    }
    g_lo = static_cast<uint8_t*>(lo);
    g_tjtPtr = static_cast<int32_t>(reinterpret_cast<uintptr_t>(smallTjt()) &
                                    0xffffffffu);
    bindAll();

    // ── Phase 1: FIRE A (rec1, mainDir=+1) ─────────────────────────────────
    resetPhase(7, 1);
    patternTable(smallTjt(), 5);
    setTag(smallTjt(), 0, 5);
    setTag(smallTjt(), 1, 7);  // target1 = 7 + 0 -> match at i=1
    setTag(smallTjt(), 2, 8);
    setTag(smallTjt(), 3, 9);
    setTag(smallTjt(), 4, 10);
    setPtrWord(smallTjt(), 1, 0x17c, 0xCAFEBABE);
    setPtrWord(smallTjt(), 1, 0x1a0, 0xDEADBEEF);
    g_num1 = 3;  // scan 0..2 (rec2 = 8 != 7)
    g_num2 = 0;
    impl_setTrainJoinStopTrigger();
    checkFire(smallTjt(), 1, 0xb4, 0xCAFEBABE, 0xDEADBEEF);
    {
        const Op exp[4] = {{OP_ST, 0}, {OP_NUM, 3}, {OP_IDNAME, 7},
                           {OP_EV, 0x11110007}};
        if (g_opsN != 4) {
            std::printf("FAIL p1 op count %d != 4\n", g_opsN);
            ++failures;
        } else {
            for (int i = 0; i < 4; ++i)
                if (g_ops[i].kind != exp[i].kind ||
                    g_ops[i].arg != exp[i].arg) {
                    std::printf("FAIL p1 op %d: got (%d,%llx) want (%d,%llx)\n",
                                i, g_ops[i].kind,
                                (unsigned long long)g_ops[i].arg, exp[i].kind,
                                (unsigned long long)exp[i].arg);
                    ++failures;
                    break;
                }
        }
    }

    // ── Phase 2: FIRE B (phase-1 miss, rec3, num2=5, target2 = 8) ──────────
    resetPhase(7, 1);
    patternTable(smallTjt(), 5);
    setTag(smallTjt(), 0, 99);
    setTag(smallTjt(), 1, 88);
    setTag(smallTjt(), 2, 98);  // phase 1 (num1=3) scans 0..2: no 7
    setTag(smallTjt(), 3, 8);   // target2 = 7 + 1 + 0 -> match at i=3
    setTag(smallTjt(), 4, 9);
    setPtrWord(smallTjt(), 3, 0xc8, 0xCAFE0001);
    setPtrWord(smallTjt(), 3, 0xec, 0xDEAD0001);
    g_num1 = 3;
    g_num2 = 5;
    impl_setTrainJoinStopTrigger();
    checkFire(smallTjt(), 3, 0x00, 0xCAFE0001, 0xDEAD0001);
    {
        const Op exp[5] = {{OP_ST, 0},
                           {OP_NUM, 3},
                           {OP_NUM, 5},
                           {OP_IDNAME, 8},
                           {OP_EV, 0x11110008}};
        if (g_opsN != 5) {
            std::printf("FAIL p2 op count %d != 5\n", g_opsN);
            ++failures;
        } else {
            for (int i = 0; i < 5; ++i)
                if (g_ops[i].kind != exp[i].kind ||
                    g_ops[i].arg != exp[i].arg) {
                    std::printf("FAIL p2 op %d: got (%d,%llx) want (%d,%llx)\n",
                                i, g_ops[i].kind,
                                (unsigned long long)g_ops[i].arg, exp[i].kind,
                                (unsigned long long)exp[i].arg);
                    ++failures;
                    break;
                }
        }
    }

    // ── Phase 3: FIRE A, mainDir < 0 (target1 = 5 + 1 = 6, name = 5) ───────
    resetPhase(5, -1);
    patternTable(smallTjt(), 5);
    setTag(smallTjt(), 0, 6);  // match at i=0
    setPtrWord(smallTjt(), 0, 0x17c, 0x12345678);
    setPtrWord(smallTjt(), 0, 0x1a0, 0x87654321);
    g_num1 = 5;
    g_num2 = 0;
    impl_setTrainJoinStopTrigger();
    checkFire(smallTjt(), 0, 0xb4, 0x12345678, 0x87654321);
    CHECK(g_opsN == 4, "p3 op count");
    CHECK(g_ops[2].kind == OP_IDNAME && g_ops[2].arg == 5, "p3 name = 5");
    CHECK(g_ops[3].kind == OP_EV && g_ops[3].arg == 0x11110005, "p3 ev");

    // ── Phase 4: the 96-record cap (num=200, no match either phase) ────────
    resetPhase(7, 1);
    g_tjtPtr = static_cast<int32_t>(reinterpret_cast<uintptr_t>(largeTjt()) &
                                    0xffffffffu);
    patternTable(largeTjt(), 96);
    for (int r = 0; r < 96; ++r)
        setTag(largeTjt(), r, -1);
    g_num1 = 200;
    g_num2 = 200;
    impl_setTrainJoinStopTrigger();
    CHECK(g_opsN == 3, "p4 no fire: ST NUM NUM");
    CHECK(g_ops[1].kind == OP_NUM && g_ops[1].arg == 200, "p4 num1");
    CHECK(g_ops[2].kind == OP_NUM && g_ops[2].arg == 200, "p4 num2");
    CHECK(dest0()[0] == 0xaa && dest1()[0] == 0xaa, "p4 dests untouched");

    // ── Phase 5: cap edge (num=96 checks rec95; num=97 skips rec96) ────────
    // 5a: num=96, rec95 tag = 7 -> match (record 95 IS examined).
    resetPhase(7, 1);
    patternTable(largeTjt(), 96);
    for (int r = 0; r < 96; ++r)
        setTag(largeTjt(), r, -1);
    setTag(largeTjt(), 95, 7);
    setPtrWord(largeTjt(), 95, 0x17c, 0x5A5A5A5A);
    setPtrWord(largeTjt(), 95, 0x1a0, 0x5B5B5B5B);
    g_num1 = 96;
    g_num2 = 0;
    impl_setTrainJoinStopTrigger();
    checkFire(largeTjt(), 95, 0xb4, 0x5A5A5A5A, 0x5B5B5B5B);
    CHECK(g_opsN == 4, "p5a op count");
    // 5b: num=97, rec96 tag = 7 -> NOT examined (cap at 96); no fire.
    resetPhase(7, 1);
    patternTable(largeTjt(), 96);
    for (int r = 0; r < 96; ++r)
        setTag(largeTjt(), r, -1);
    // Record 96 lives just past the 96-record table; the cap means the scan
    // never reads it (0x30000 + 96*0x2c8 = 0x46400, inside the mapping).
    setTag(largeTjt() + 96 * 0x2c8, 0, 7);
    g_num1 = 97;
    g_num2 = 97;  // target2 = 8, rec96 tag 7 != 8 either way
    impl_setTrainJoinStopTrigger();
    CHECK(g_opsN == 3, "p5b no fire: ST NUM NUM");
    CHECK(dest0()[0] == 0xaa && dest1()[0] == 0xaa, "p5b dests untouched");

    // ── Phase 6: num=1 boundary (record 1 is NOT checked) ──────────────────
    resetPhase(7, 1);
    g_tjtPtr = static_cast<int32_t>(reinterpret_cast<uintptr_t>(smallTjt()) &
                                    0xffffffffu);
    patternTable(smallTjt(), 5);
    setTag(smallTjt(), 0, 99);
    setTag(smallTjt(), 1, 7);  // would match, but num=1 scans only rec0
    g_num1 = 1;
    g_num2 = 1;  // target2 = 8, rec0 tag 99 != 8
    impl_setTrainJoinStopTrigger();
    CHECK(g_opsN == 3, "p6 no fire: ST NUM NUM");
    CHECK(dest0()[0] == 0xaa && dest1()[0] == 0xaa, "p6 dests untouched");

    // ── Phase 7: num=0 both phases (phase 1 skipped, phase 2 returns) ──────
    resetPhase(7, 1);
    g_num1 = 0;
    g_num2 = 0;
    impl_setTrainJoinStopTrigger();
    CHECK(g_opsN == 3, "p7 no fire: ST NUM NUM");
    CHECK(dest0()[0] == 0xaa && dest1()[0] == 0xaa, "p7 dests untouched");

    // ── Phase 8: null table (only getStationStatus runs) ───────────────────
    resetPhase(7, 1);
    g_tjtPtr = 0;
    g_num1 = 5;
    g_num2 = 5;
    impl_setTrainJoinStopTrigger();
    CHECK(g_opsN == 1 && g_ops[0].kind == OP_ST, "p8 only getStationStatus");

    // ── Phase 9: unbound seams (no calls, dests intact) ────────────────────
    resetPhase(7, 1);
    d::s_getStationStatus = nullptr;
    d::s_getTaikouListNum = nullptr;
    d::s_trStStationIDToName = nullptr;
    d::s_trStGetMainStationEvent = nullptr;
    impl_setTrainJoinStopTrigger();
    CHECK(g_opsN == 0, "p9 no calls (all unbound)");
    CHECK(dest0()[0] == 0xaa && dest1()[0] == 0xaa, "p9 dests untouched");

    if (failures == 0)
        std::printf("set_train_join_stop_trigger: all checks passed\n");
    return failures ? 1 : 0;
}
