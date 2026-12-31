// Locks the setTrainJoinGameStopTrigger (0x1c01f5) port against the
// disassembly.
//
// setTrainJoinGameStopTrigger is the game-stop tag installer (206
// instructions, 0x1c01f4-0x1c046a): stationId = *(int*)(getStationStatus()
// +0x18); bail if the TaikouJoinTrig table (0x6d2eb0) is null; scan records
// i = 0..min(num-1, 95) (0x2c8 stride, tag = (int16)(rec+0xcc)) for
// target1 = stationId + (mainDir1 < 0); on a hit FIRE A: name = IDtoName(ln,
// stationId). On a miss: target2 = stationId + mainDir1 + (mainDir2 < 0)
// (mainDir RE-READ after the 2nd getTaikouList_num call), scan again for
// target2, on a hit FIRE B: name = IDtoName(ln, stationId + mainDir2).
//
// Both fires copy FIVE 0x20-byte blocks from the matched record (offsets
// 0x210/0x234/0x258/0x27c/0x2a0, NO r12 base offset — identical for both
// phases) into ev[0..4] (an int[5] of destination pointers), with the five
// trailing words at 0x230/0x254/0x278/0x29c/0x2c0 stored at [ev[i]+0x20].
// The shared tail then: rp2 = *(ev[1]+0x20); (route_id, dist) =
// (*(int*)(rp2+8), *(float*)(rp2+0xc)) -> _NextRoutePos (route_id first) and
// _StopRoutePos (dist FIRST); id = trStStationNameToID(ln, mainDir3 +
// stationId); rp = trStGetStationRoutePos(id, *0x6ec138, getStationStop(
// mainDir4 + stationId), setStationTrainMax(-1)); _SerchDirStop = mainDir5;
// _RunRoutePos = {rp[0], rp[1] (f32 bits)}; _SerchDirNext = mainDir5.
//
// mainDir (0x6d2eac) is read FIVE times at fixed program points: after the
// 1st num call (target1 + target2 BASE), after the 2nd num call (target2
// correction + fire-B name arg), and 3x in the tail (NameToID arg,
// getStationStop arg, the two SerchDir stores). Scenario 3 locks the read
// positions by mutating the global inside the num seam.
//
// Phases locked: 1 FIRE A. 2 FIRE B (phase-1 miss). 3 mainDir 5-read
// positions (seam-mutated global). 4 both miss (no fire, dests + tail
// intact). 5 null table (only getStationStatus). 6 num=0 (phase 1 skipped,
// phase 2 hit). 7 num2=0 (return). 8 96-record cap (FIRE A at rec95,
// num=96). 9 num=1 boundary (record 1 not checked). 10 unbound seams (no
// calls, dests intact).
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <sys/mman.h>
#include "map_32bit_compat.h"

#include "graphics/set_train_join_game_stop_trigger.h"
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
    OP_ST = 1,   // getStationStatus
    OP_NUM,      // getTaikouList_num: a0 = the returned value
    OP_IDNAME,   // trStStationIDToName: a0 = stationId arg, a1 = lineName
    OP_EV,       // trStGetMainStationEvent: a0 = the name argument
    OP_N2ID,     // trStStationNameToID: a0 = name arg, a1 = lineName
    OP_GSTOP,    // getStationStop: a0 = stationId arg
    OP_TMAX,     // setStationTrainMax: a0 = the argument
    OP_RP,       // trStGetStationRoutePos: a0=id a1=stationList a2=stop
                 // a3=trainMax
};

struct Op {
    int kind;
    intptr_t a0, a1, a2, a3;
};

static Op g_ops[32];
static int g_opsN = 0;
static void logOp(int kind, intptr_t a0, intptr_t a1, intptr_t a2,
                  intptr_t a3) {
    if (g_opsN < 32)
        g_ops[g_opsN] = {kind, a0, a1, a2, a3};
    ++g_opsN;
}
static void clearOps() { g_opsN = 0; }

// ── Fixtures (MAP_32BIT: the table pointer and the dest pointers round-trip
//    through 32-bit stores — see the cursor2_move_test idiom) ────────────────
// Layout in the low region (0x50000 bytes):
//   0x00000  small table, 5 records x 0x2c8 (0x1640)
//   0x20000  dest0..dest4 (5 x 0x30)
//   0x20100  station record (0x20)
//   0x20120  ev slots (int[5])
//   0x20200  rp2 record (0x10): +8 route_id, +0xc dist (f32)
//   0x20220  rp record (0x8): +0 route_id, +4 dist (f32 bits)
//   0x20300  tail globals: nextRoutePos (+0, 0x8), stopRoutePos (+8, 0x8),
//            serchDirNext (+0x10), serchDirStop (+0x14), runRoutePos (+0x18,
//            0x8)
//   0x30000  large table, 96 records x 0x2c8 (0x16400)
static uint8_t* g_lo = nullptr;
static uint8_t* smallTjt() { return g_lo + 0x00000; }
static uint8_t* largeTjt() { return g_lo + 0x30000; }
static uint8_t* dest(int i) { return g_lo + 0x20000 + i * 0x30; }
static uint8_t* station() { return g_lo + 0x20100; }
static int32_t* evSlots() { return reinterpret_cast<int32_t*>(g_lo + 0x20120); }
static uint8_t* rp2Rec() { return g_lo + 0x20200; }
static uint8_t* rpRec() { return g_lo + 0x20220; }
static int32_t* nextRoutePos() {
    return reinterpret_cast<int32_t*>(g_lo + 0x20300);
}
static int32_t* stopRoutePos() {
    return reinterpret_cast<int32_t*>(g_lo + 0x20308);
}
static int32_t* serchDirNext() {
    return reinterpret_cast<int32_t*>(g_lo + 0x20310);
}
static int32_t* serchDirStop() {
    return reinterpret_cast<int32_t*>(g_lo + 0x20314);
}
static int32_t* runRoutePos() {
    return reinterpret_cast<int32_t*>(g_lo + 0x20318);
}

static int32_t g_mainDir = 1;
static int32_t g_tjtPtr = 0;  // low address of the table
static int32_t g_lineName = 0xabc00001;
static int32_t g_stationList = 0x778899aa;
static int32_t g_num1 = 0, g_num2 = 0, g_numCall = 0;
static int32_t g_dirSet1 = 0, g_dirSet2 = 0;  // seam-mutated mainDir values

// Seamed callees.
static int32_t* f_st() {
    logOp(OP_ST, 0, 0, 0, 0);
    return reinterpret_cast<int32_t*>(station());
}
static int32_t f_num() {
    ++g_numCall;
    if (g_numCall == 1 && g_dirSet1)
        g_mainDir = g_dirSet1;
    else if (g_numCall == 2 && g_dirSet2)
        g_mainDir = g_dirSet2;
    const int32_t v = (g_numCall == 1) ? g_num1 : g_num2;
    logOp(OP_NUM, v, 0, 0, 0);
    return v;
}
static int32_t f_idname(int32_t ln, int32_t sid) {
    logOp(OP_IDNAME, sid, ln, 0, 0);
    return 0x11110000 + sid;
}
static int32_t* f_ev(int32_t name) {
    logOp(OP_EV, name, 0, 0, 0);
    for (int i = 0; i < 5; ++i)
        evSlots()[i] = static_cast<int32_t>(
            reinterpret_cast<uintptr_t>(dest(i)) & 0xffffffffu);
    return evSlots();
}
static int32_t f_n2id(int32_t ln, int32_t name) {
    logOp(OP_N2ID, name, ln, 0, 0);
    return 0x1234;
}
static int32_t f_gstop(int32_t sid) {
    logOp(OP_GSTOP, sid, 0, 0, 0);
    return 0x0badf00d;
}
static int32_t f_tmax(int32_t v) {
    logOp(OP_TMAX, v, 0, 0, 0);
    return 0x42;
}
static int32_t* f_rp(int32_t id, int32_t sl, int32_t stop, int32_t tmax) {
    logOp(OP_RP, id, sl, stop, tmax);
    return reinterpret_cast<int32_t*>(rpRec());
}

static void bindAll() {
    namespace d = set_train_join_game_stop_trigger_detail;
    d::s_getStationStatus = f_st;
    d::s_getTaikouListNum = f_num;
    d::s_trStStationIDToName = f_idname;
    d::s_trStGetMainStationEvent = f_ev;
    d::s_trStStationNameToID = f_n2id;
    d::s_getStationStop = f_gstop;
    d::s_setStationTrainMax = f_tmax;
    d::s_trStGetStationRoutePos = f_rp;
    d::p_mainDir = &g_mainDir;
    d::p_taikouJoinTrig = &g_tjtPtr;
    d::p_lineName = &g_lineName;
    d::p_stationList = &g_stationList;
    d::p_nextRoutePos = nextRoutePos();
    d::p_stopRoutePos = stopRoutePos();
    d::p_serchDirNext = serchDirNext();
    d::p_serchDirStop = serchDirStop();
    d::p_runRoutePos = runRoutePos();
}

// Byte-pattern the table: byte j = (j*31 + 7) & 0xff (period 256, so any
// 4-byte window at a wrong offset differs).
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
// Generic 4-byte LE reader for the byte-pattern checks.
static uint32_t le32At(const uint8_t* p, int off) {
    return static_cast<uint32_t>(p[off]) |
           (static_cast<uint32_t>(p[off + 1]) << 8) |
           (static_cast<uint32_t>(p[off + 2]) << 16) |
           (static_cast<uint32_t>(p[off + 3]) << 24);
}
// The byte-pattern value currently sitting at a record offset (for trail
// words the scenario did not override).
static uint32_t trailOf(uint8_t* t, int rec, int off) {
    return le32At(t + rec * 0x2c8, off);
}

static void resetPhase(int stationId, int mainDir) {
    clearOps();
    g_numCall = 0;
    g_dirSet1 = 0;
    g_dirSet2 = 0;
    g_mainDir = mainDir;
    g_lineName = 0xabc00001;
    g_stationList = 0x778899aa;
    *reinterpret_cast<int32_t*>(station() + 0x18) = stationId;
    for (int i = 0; i < 5; ++i) std::memset(dest(i), 0xaa, 0x30);
    *reinterpret_cast<float*>(rp2Rec() + 0xc) = 10.5f;
    *reinterpret_cast<int32_t*>(rp2Rec() + 8) = 0x11223344;
    *reinterpret_cast<int32_t*>(rpRec() + 0) = 0x55667788;
    *reinterpret_cast<float*>(rpRec() + 4) = 3.14159f;
    std::memset(nextRoutePos(), 0x5a, 0x8);
    std::memset(stopRoutePos(), 0x5a, 0x8);
    *serchDirNext() = 0x5a5a5a5a;
    *serchDirStop() = 0x5a5a5a5a;
    std::memset(runRoutePos(), 0x5a, 0x8);
}

// Verify dest0..dest4 hold the 0x20 copy + trailing word from the record.
// trail[i] = the controlled word at kTrail[i] (dest i's [ev[i]+0x20]).
static void checkFire(uint8_t* t, int rec, uint32_t trail0, uint32_t trail1,
                      uint32_t trail2, uint32_t trail3, uint32_t trail4) {
    static const int kSrc[5] = {0x210, 0x234, 0x258, 0x27c, 0x2a0};
    uint32_t trails[5] = {trail0, trail1, trail2, trail3, trail4};
    const uint8_t* rb = t + rec * 0x2c8;
    for (int i = 0; i < 5; ++i) {
        for (int k = 0; k < 8; ++k)
            CHECK(le32At(dest(i), k * 4) == le32At(rb, kSrc[i] + k * 4),
                  "fire dest copy word");
        CHECK(le32At(dest(i), 0x20) == trails[i], "fire dest trailing word");
        // Untouched tail (past +0x24).
        CHECK(dest(i)[0x24] == 0xaa, "fire dest tail intact");
    }
}

// Verify the shared tail's global stores. finalDir = mainDir at read 3/4/5.
static void checkTail(int32_t finalDir, int32_t nameArg) {
    const int32_t wantRid = 0x11223344;  // *(rp2+8)
    const int32_t wantDist = 0x41280000;  // bits of 10.5f = *(rp2+0xc)
    CHECK(nextRoutePos()[0] == wantRid, "tail nextRoutePos route_id");
    CHECK(reinterpret_cast<int32_t*>(nextRoutePos())[1] == wantDist,
          "tail nextRoutePos dist");
    // Layout is {route_id @+0, dist @+4} in BOTH structs (001c03e4/06/03e8/03ea:
    // for Stop the DIST store is issued first, but lands at +4).
    CHECK(stopRoutePos()[0] == wantRid, "tail stopRoutePos route_id @+0");
    CHECK(stopRoutePos()[1] == wantDist, "tail stopRoutePos dist @+4");
    CHECK(serchDirStop()[0] == finalDir, "tail serchDirStop");
    CHECK(runRoutePos()[0] == 0x55667788, "tail runRoutePos route_id");
    CHECK(reinterpret_cast<float*>(runRoutePos())[1] == 3.14159f,
          "tail runRoutePos dist");
    CHECK(serchDirNext()[0] == finalDir, "tail serchDirNext");
    (void)nameArg;  // locked in the op sequence
}

static void checkTailUntouched() {
    CHECK(reinterpret_cast<uint8_t*>(nextRoutePos())[0] == 0x5a,
          "tail untouched next");
    CHECK(reinterpret_cast<uint8_t*>(stopRoutePos())[0] == 0x5a,
          "tail untouched stop");
    CHECK(serchDirNext()[0] == 0x5a5a5a5a, "tail untouched serchNext");
    CHECK(serchDirStop()[0] == 0x5a5a5a5a, "tail untouched serchStop");
    CHECK(reinterpret_cast<uint8_t*>(runRoutePos())[0] == 0x5a,
          "tail untouched run");
}

static void checkSeq(const char* phase, const Op* exp, int n) {
    if (g_opsN != n) {
        std::printf("FAIL %s op count %d != %d\n", phase, g_opsN, n);
        ++failures;
        return;
    }
    for (int i = 0; i < n; ++i) {
        const Op* g = &g_ops[i];
        if (g->kind != exp[i].kind || g->a0 != exp[i].a0 ||
            g->a1 != exp[i].a1 || g->a2 != exp[i].a2 || g->a3 != exp[i].a3) {
            std::printf("FAIL %s op %d: got (%d,%llx,%llx) want (%d,%llx,%llx)\n",
                        phase, i, g->kind, (unsigned long long)g->a0,
                        (unsigned long long)g->a1, exp[i].kind,
                        (unsigned long long)exp[i].a0,
                        (unsigned long long)exp[i].a1);
            ++failures;
            return;
        }
    }
}

int main() {
    namespace d = set_train_join_game_stop_trigger_detail;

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

    const int32_t kLn = 0xabc00001;

    // ── Phase 1: FIRE A (rec2, mainDir=+1, target1 = 7) ────────────────────
    {
        resetPhase(7, 1);
        patternTable(smallTjt(), 5);
        setTag(smallTjt(), 0, 5);
        setTag(smallTjt(), 1, 9);
        setTag(smallTjt(), 2, 7);  // target1 = 7 + 0 -> match at i=2
        setTag(smallTjt(), 3, 9);
        setTag(smallTjt(), 4, 10);
        setPtrWord(smallTjt(), 2, 0x230, 0xCAFE0000);
        setPtrWord(smallTjt(), 2, 0x254,
                   static_cast<int32_t>(
                       reinterpret_cast<uintptr_t>(rp2Rec()) & 0xffffffffu));
        setPtrWord(smallTjt(), 2, 0x278, 0xCAFE0001);
        setPtrWord(smallTjt(), 2, 0x29c, 0xCAFE0002);
        setPtrWord(smallTjt(), 2, 0x2c0, 0xCAFE0003);
        g_num1 = 5;
        g_num2 = 0;
        impl_setTrainJoinGameStopTrigger();
        checkFire(smallTjt(), 2, 0xCAFE0000,
                  static_cast<int32_t>(
                      reinterpret_cast<uintptr_t>(rp2Rec()) & 0xffffffffu),
                  0xCAFE0001, 0xCAFE0002, 0xCAFE0003);
        const Op exp[8] = {{OP_ST, 0, 0, 0, 0},
                           {OP_NUM, 5, 0, 0, 0},
                           {OP_IDNAME, 7, kLn, 0, 0},
                           {OP_EV, 0x11110007, 0, 0, 0},
                           {OP_N2ID, 8, kLn, 0, 0},
                           {OP_GSTOP, 8, 0, 0, 0},
                           {OP_TMAX, -1, 0, 0, 0},
                           {OP_RP, 0x1234, 0x778899aa, 0x0badf00d, 0x42}};
        checkSeq("p1", exp, 8);
        checkTail(1, 8);
    }

    // ── Phase 2: FIRE B (phase-1 miss, rec3, target2 = 8) ──────────────────
    {
        resetPhase(7, 1);
        patternTable(smallTjt(), 5);
        setTag(smallTjt(), 0, 99);
        setTag(smallTjt(), 1, 88);
        setTag(smallTjt(), 2, 98);  // phase 1 (num1=3) scans 0..2: no 7
        setTag(smallTjt(), 3, 8);   // target2 = 7 + 1 + 0 -> match at i=3
        setTag(smallTjt(), 4, 9);
        setPtrWord(smallTjt(), 3, 0x230, 0xBEEF0000);
        setPtrWord(smallTjt(), 3, 0x254,
                   static_cast<int32_t>(
                       reinterpret_cast<uintptr_t>(rp2Rec()) & 0xffffffffu));
        setPtrWord(smallTjt(), 3, 0x278, 0xBEEF0001);
        setPtrWord(smallTjt(), 3, 0x29c, 0xBEEF0002);
        setPtrWord(smallTjt(), 3, 0x2c0, 0xBEEF0003);
        g_num1 = 3;
        g_num2 = 5;
        impl_setTrainJoinGameStopTrigger();
        checkFire(smallTjt(), 3, 0xBEEF0000,
                  static_cast<int32_t>(
                      reinterpret_cast<uintptr_t>(rp2Rec()) & 0xffffffffu),
                  0xBEEF0001, 0xBEEF0002, 0xBEEF0003);
        const Op exp[9] = {{OP_ST, 0, 0, 0, 0},
                           {OP_NUM, 3, 0, 0, 0},
                           {OP_NUM, 5, 0, 0, 0},
                           {OP_IDNAME, 8, kLn, 0, 0},
                           {OP_EV, 0x11110008, 0, 0, 0},
                           {OP_N2ID, 8, kLn, 0, 0},
                           {OP_GSTOP, 8, 0, 0, 0},
                           {OP_TMAX, -1, 0, 0, 0},
                           {OP_RP, 0x1234, 0x778899aa, 0x0badf00d, 0x42}};
        checkSeq("p2", exp, 9);
        checkTail(1, 8);
    }

    // ── Phase 3: mainDir 5-read positions (seam-mutated global) ────────────
    // mainDir1 (after num call 1) = 101 -> target1 = 7, target2 BASE = 7+101.
    // mainDir2 (after num call 2) = 102 -> target2 = 108 (102 >= 0), fire-B
    // name arg = 7 + 102 = 109, tail reads 3/4/5 = 102.
    {
        resetPhase(7, 5);
        patternTable(smallTjt(), 5);
        setTag(smallTjt(), 0, 1000);
        setTag(smallTjt(), 1, 108);  // target2 -> match at i=1
        setTag(smallTjt(), 2, 1002);
        setTag(smallTjt(), 3, 1003);
        setTag(smallTjt(), 4, 1004);
        setPtrWord(smallTjt(), 1, 0x254,
                   static_cast<int32_t>(
                       reinterpret_cast<uintptr_t>(rp2Rec()) & 0xffffffffu));
        g_num1 = 5;
        g_num2 = 5;
        g_dirSet1 = 101;
        g_dirSet2 = 102;
        impl_setTrainJoinGameStopTrigger();
        checkFire(smallTjt(), 1, trailOf(smallTjt(), 1, 0x230),
                  static_cast<int32_t>(
                      reinterpret_cast<uintptr_t>(rp2Rec()) & 0xffffffffu),
                  trailOf(smallTjt(), 1, 0x278), trailOf(smallTjt(), 1, 0x29c),
                  trailOf(smallTjt(), 1, 0x2c0));
        const Op exp[9] = {{OP_ST, 0, 0, 0, 0},
                           {OP_NUM, 5, 0, 0, 0},
                           {OP_NUM, 5, 0, 0, 0},
                           {OP_IDNAME, 109, kLn, 0, 0},
                           {OP_EV, 0x1111006d, 0, 0, 0},
                           {OP_N2ID, 109, kLn, 0, 0},
                           {OP_GSTOP, 109, 0, 0, 0},
                           {OP_TMAX, -1, 0, 0, 0},
                           {OP_RP, 0x1234, 0x778899aa, 0x0badf00d, 0x42}};
        checkSeq("p3", exp, 9);
        checkTail(102, 109);
    }

    // ── Phase 4: both miss (no fire, dests + tail intact) ──────────────────
    {
        resetPhase(7, 1);
        patternTable(smallTjt(), 5);
        setTag(smallTjt(), 0, 1);
        setTag(smallTjt(), 1, 2);
        setTag(smallTjt(), 2, 3);
        setTag(smallTjt(), 3, 4);
        setTag(smallTjt(), 4, 5);
        g_num1 = 5;  // target1 = 7: no match
        g_num2 = 5;  // target2 = 8: no match
        impl_setTrainJoinGameStopTrigger();
        const Op exp[3] = {{OP_ST, 0, 0, 0, 0},
                           {OP_NUM, 5, 0, 0, 0},
                           {OP_NUM, 5, 0, 0, 0}};
        checkSeq("p4", exp, 3);
        for (int i = 0; i < 5; ++i)
            CHECK(dest(i)[0] == 0xaa, "p4 dest intact");
        checkTailUntouched();
    }

    // ── Phase 5: null table (only the getStationStatus call) ───────────────
    {
        resetPhase(7, 1);
        const int32_t saved = g_tjtPtr;
        g_tjtPtr = 0;
        impl_setTrainJoinGameStopTrigger();
        const Op exp[1] = {{OP_ST, 0, 0, 0, 0}};
        checkSeq("p5", exp, 1);
        g_tjtPtr = saved;
    }

    // ── Phase 6: num=0 (phase 1 skipped, phase 2 hit at rec2) ──────────────
    {
        resetPhase(7, 1);
        patternTable(smallTjt(), 5);
        setTag(smallTjt(), 0, 1);
        setTag(smallTjt(), 1, 2);
        setTag(smallTjt(), 2, 8);  // target2 = 7 + 1 + 0 -> match at i=2
        setTag(smallTjt(), 3, 4);
        setTag(smallTjt(), 4, 5);
        setPtrWord(smallTjt(), 2, 0x254,
                   static_cast<int32_t>(
                       reinterpret_cast<uintptr_t>(rp2Rec()) & 0xffffffffu));
        g_num1 = 0;
        g_num2 = 5;
        impl_setTrainJoinGameStopTrigger();
        checkFire(smallTjt(), 2, trailOf(smallTjt(), 2, 0x230),
                  static_cast<int32_t>(
                      reinterpret_cast<uintptr_t>(rp2Rec()) & 0xffffffffu),
                  trailOf(smallTjt(), 2, 0x278), trailOf(smallTjt(), 2, 0x29c),
                  trailOf(smallTjt(), 2, 0x2c0));
        const Op exp[9] = {{OP_ST, 0, 0, 0, 0},
                           {OP_NUM, 0, 0, 0, 0},
                           {OP_NUM, 5, 0, 0, 0},
                           {OP_IDNAME, 8, kLn, 0, 0},
                           {OP_EV, 0x11110008, 0, 0, 0},
                           {OP_N2ID, 8, kLn, 0, 0},
                           {OP_GSTOP, 8, 0, 0, 0},
                           {OP_TMAX, -1, 0, 0, 0},
                           {OP_RP, 0x1234, 0x778899aa, 0x0badf00d, 0x42}};
        checkSeq("p6", exp, 9);
        checkTail(1, 8);
    }

    // ── Phase 7: num2=0 (phase-1 miss, return before fire) ─────────────────
    {
        resetPhase(7, 1);
        patternTable(smallTjt(), 5);
        setTag(smallTjt(), 0, 1);
        setTag(smallTjt(), 1, 2);
        setTag(smallTjt(), 2, 3);
        setTag(smallTjt(), 3, 4);
        setTag(smallTjt(), 4, 5);
        g_num1 = 5;
        g_num2 = 0;
        impl_setTrainJoinGameStopTrigger();
        const Op exp[3] = {{OP_ST, 0, 0, 0, 0},
                           {OP_NUM, 5, 0, 0, 0},
                           {OP_NUM, 0, 0, 0, 0}};
        checkSeq("p7", exp, 3);
        for (int i = 0; i < 5; ++i)
            CHECK(dest(i)[0] == 0xaa, "p7 dest intact");
        checkTailUntouched();
    }

    // ── Phase 8: 96-record cap (FIRE A at rec95, num=96) ───────────────────
    {
        resetPhase(7, 1);
        patternTable(largeTjt(), 96);
        for (int i = 0; i < 96; ++i) setTag(largeTjt(), i, 100 + i);
        setTag(largeTjt(), 95, 7);  // target1 -> match at the last record
        g_tjtPtr = static_cast<int32_t>(reinterpret_cast<uintptr_t>(
            largeTjt()) & 0xffffffffu);
        setPtrWord(largeTjt(), 95, 0x254,
                   static_cast<int32_t>(
                       reinterpret_cast<uintptr_t>(rp2Rec()) & 0xffffffffu));
        g_num1 = 96;  // scans 0..95
        g_num2 = 0;
        impl_setTrainJoinGameStopTrigger();
        checkFire(largeTjt(), 95, trailOf(largeTjt(), 95, 0x230),
                  static_cast<int32_t>(
                      reinterpret_cast<uintptr_t>(rp2Rec()) & 0xffffffffu),
                  trailOf(largeTjt(), 95, 0x278),
                  trailOf(largeTjt(), 95, 0x29c),
                  trailOf(largeTjt(), 95, 0x2c0));
        const Op exp[8] = {{OP_ST, 0, 0, 0, 0},
                           {OP_NUM, 96, 0, 0, 0},
                           {OP_IDNAME, 7, kLn, 0, 0},
                           {OP_EV, 0x11110007, 0, 0, 0},
                           {OP_N2ID, 8, kLn, 0, 0},
                           {OP_GSTOP, 8, 0, 0, 0},
                           {OP_TMAX, -1, 0, 0, 0},
                           {OP_RP, 0x1234, 0x778899aa, 0x0badf00d, 0x42}};
        checkSeq("p8", exp, 8);
        checkTail(1, 8);
        g_tjtPtr = static_cast<int32_t>(reinterpret_cast<uintptr_t>(
            smallTjt()) & 0xffffffffu);
    }

    // ── Phase 9: num=1 boundary (record 1 NOT checked, both phases) ────────
    {
        resetPhase(7, 1);
        patternTable(smallTjt(), 5);
        setTag(smallTjt(), 0, 5);
        setTag(smallTjt(), 1, 7);  // target1, but num1=1 scans only rec0
        setTag(smallTjt(), 2, 8);  // target2, but num2=1 scans only rec0
        setTag(smallTjt(), 3, 9);
        setTag(smallTjt(), 4, 10);
        g_num1 = 1;
        g_num2 = 1;
        impl_setTrainJoinGameStopTrigger();
        const Op exp[3] = {{OP_ST, 0, 0, 0, 0},
                           {OP_NUM, 1, 0, 0, 0},
                           {OP_NUM, 1, 0, 0, 0}};
        checkSeq("p9", exp, 3);
        for (int i = 0; i < 5; ++i)
            CHECK(dest(i)[0] == 0xaa, "p9 dest intact");
        checkTailUntouched();
    }

    // ── Phase 10: unbound seams (no calls, dests intact) ───────────────────
    {
        resetPhase(7, 1);
        d::s_getStationStatus = nullptr;
        d::s_getTaikouListNum = nullptr;
        d::s_trStStationIDToName = nullptr;
        d::s_trStGetMainStationEvent = nullptr;
        d::s_trStStationNameToID = nullptr;
        d::s_getStationStop = nullptr;
        d::s_setStationTrainMax = nullptr;
        d::s_trStGetStationRoutePos = nullptr;
        d::p_mainDir = nullptr;
        d::p_taikouJoinTrig = nullptr;
        d::p_lineName = nullptr;
        d::p_stationList = nullptr;
        d::p_nextRoutePos = nullptr;
        d::p_stopRoutePos = nullptr;
        d::p_serchDirNext = nullptr;
        d::p_serchDirStop = nullptr;
        d::p_runRoutePos = nullptr;
        impl_setTrainJoinGameStopTrigger();
        CHECK(g_opsN == 0, "p10 no seam calls");
        for (int i = 0; i < 5; ++i)
            CHECK(dest(i)[0] == 0xaa, "p10 dest intact");
    }

    if (failures == 0) std::printf("set_train_join_game_stop_trigger: all "
                                   "checks passed\n");
    return failures;
}
