// Locks the setTrainJoinTrigger (0x1bfb9d) port against the disassembly.
//
// setTrainJoinTrigger is the train-join trigger builder (181 instructions,
// 0x1bfb9c-0x1bfdc0): copies 3×0x10 RAIL_TRIG + 2 tail words railSrc ->
// base+idx*0x38, moves that element's route position by (float)angle*mult
// (RilMoveRoute), rewrites +0x18/+0x20/+0x28 as doubles via
// trRilRoutePosToVector, stamps the tag element at E = base+idx*0xb4
// (setEventTag, *ev fields at E+0xcc..+0xe0, 2×0x10 copy E+0xcc -> E+0xa8,
// [E+0xc8] = *(E+0xec)), publishes 5 words into stArr (strides idx*0x14 /
// idx*0x04 / idx*0x18), then resolves stationId ± 1 (mainDir > 0 -> +1,
// <= 0 -> -1, plus the up-front +1 when mainDir < 0) through
// IDtoName/NameToID/IDtoName/GetStationStop/SetStationTrainMax/
// GetStationRoutePos and stores RilGetRoutePosDistForword's distance
// ((local_40, rp) in the HIGH branch, (rp, local_40) in the LOW branch)
// into [E+0xe8].
//
// Phases: 1 happy HIGH (mainDir=+1, idx=1): full buffer + 10-call sequence
// locked. 2 LOW mainDir=-1 (sid=8 -> s=7; RilGet args SWAPPED). 3 LOW
// mainDir=0 (s=6). 4 idx=0, negative angle (stride math + float sign).
// 5 null-base negative controls (no calls). 6 unbound seams (skipped,
// [E+0xe8] = 0.0f).
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <sys/mman.h>
#include "map_32bit_compat.h"

#include "graphics/set_train_join_trigger.h"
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
    OP_MOVE = 1,   // RilMoveRoute: arg = delta float bits
    OP_VEC,        // trRilRoutePosToVector: arg = (routeID << 32) | distbits
    OP_TAG,        // setEventTag
    OP_IDNAME,     // trStStationIDToName: arg = stationId
    OP_NAMETOID,   // trStStationNameToID: arg = name
    OP_STOP,       // getStationStop: arg = stationId
    OP_TMAX,       // setStationTrainMax: arg = the -1
    OP_RP,         // trStGetStationRoutePos: arg = (id << 32) | (stop & 0xffff)
    OP_RILGET,     // RilGetRoutePosDistForword: slot = which arg is the rp
                   //   record (1 = arg0, 2 = arg1); arg = l40 (id, distbits)
};

struct Op {
    int kind;
    int slot;
    intptr_t arg;
};

static Op g_ops[64];
static int g_opsN = 0;
static void logOp(int kind, int slot, intptr_t arg) {
    if (g_opsN < 64)
        g_ops[g_opsN] = {kind, slot, arg};
    ++g_opsN;
}
static void clearOps() { g_opsN = 0; }
static intptr_t fbits(float f) {
    int32_t b;
    std::memcpy(&b, &f, 4);
    return (intptr_t)(uint32_t)b;
}

// ── Fixtures ────────────────────────────────────────────────────────────────
// The buffers whose ADDRESS round-trips through a 32-bit store (the evec
// pointer at elem+0xec, the rp record, the rail/stArr element bases) must
// sit below 4GB: PIE statics land above 4GB on x86-64, so main() allocates
// a MAP_32BIT region and points these at it (the cursor2_move_test idiom).
static uint32_t g_src[0x10];  // railSrc (0x40 bytes) - data only
static uint8_t* g_base = nullptr;  // base84 (two 0xb4 elements + margin)
static uint8_t* g_stArr = nullptr;
static int32_t* g_ev = nullptr;  // the *ev record (0x18 bytes used)
static void* g_evPtr = nullptr;
static int32_t* g_evec = nullptr;  // the +0xec target record
static int32_t* g_rpRec = nullptr;  // trStGetStationRoutePos result
static int32_t g_tagMark = 0;  // setEventTag call mark

// Global mirrors.
static int32_t g_mainDir = 1;
static int32_t g_lineName = 0xabc00001;
static int32_t g_stationList = 0xdef00002;

// Seamed callees.
static void f_move(int32_t* pos, float delta) {
    logOp(OP_MOVE, 0, fbits(delta));
    pos[0] += 100;
    *reinterpret_cast<float*>(&pos[1]) += 5.5f;
}
static void f_vec(int32_t rid, float dist, float* v) {
    logOp(OP_VEC, 0, (intptr_t)(((uint64_t)(uint32_t)rid << 32) |
                                (uint32_t)fbits(dist)));
    v[0] = 1.5f;
    v[1] = -2.5f;
    v[2] = 3.25f;
}
static void f_tag(void* tag, void* rail) {
    logOp(OP_TAG, 0, (intptr_t)rail);
    // Emulate the real setEventTag territory beyond the *ev stores:
    //   tag+0x18 (E+0xe4), tag+0x1c (E+0xe8), tag+0x20 (E+0xec)
    char* t = static_cast<char*>(tag);
    *reinterpret_cast<int32_t*>(t + 0x18) = 0xdead0001;
    *reinterpret_cast<int32_t*>(t + 0x1c) = 0xdead0002;
    *reinterpret_cast<int32_t*>(t + 0x20) =
        static_cast<int32_t>(reinterpret_cast<uintptr_t>(g_evec) &
                             0xffffffffu);
    g_tagMark = 1;
}
static int32_t f_idname(int32_t ln, int32_t sid) {
    (void)ln;
    logOp(OP_IDNAME, 0, sid);
    return 0x11110000 + sid;
}
static int32_t f_nametoid(int32_t ln, int32_t name) {
    (void)ln;
    logOp(OP_NAMETOID, 0, name);
    return 0x22220000 + name;
}
static int32_t f_stop(int32_t sid) {
    logOp(OP_STOP, 0, sid);
    return 0x33330000 + sid;
}
static int32_t f_tmax(int32_t v) {
    logOp(OP_TMAX, 0, v);
    return 0x4444;
}
static int32_t* f_rp(int32_t id, int32_t sl, int32_t stop, int32_t tmax) {
    logOp(OP_RP, 0, (intptr_t)(((uint64_t)(uint32_t)id << 32) |
                               ((uint32_t)(stop & 0xffff) << 16) |
                               ((uint32_t)(sl & 0xffff))));
    (void)tmax;
    return g_rpRec;
}
static float f_rilget(const int32_t* a, const int32_t* b) {
    const int slot = (a == (const int32_t*)g_rpRec)
                         ? 1
                         : (b == (const int32_t*)g_rpRec ? 2 : 3);
    logOp(OP_RILGET, slot,
          (intptr_t)(((uint64_t)(uint32_t)a[0] << 32) | (uint32_t)a[1]));
    return 99.75f;
}

static void bindAll() {
    namespace d = set_train_join_trigger_detail;
    d::s_rilMoveRoute = f_move;
    d::s_trRilRoutePosToVector = f_vec;
    d::s_setEventTag = f_tag;
    d::s_trStStationIDToName = f_idname;
    d::s_trStStationNameToID = f_nametoid;
    d::s_getStationStop = f_stop;
    d::s_setStationTrainMax = f_tmax;
    d::s_trStGetStationRoutePos = f_rp;
    d::s_rilGetRoutePosDistForword = f_rilget;
    d::p_mainDir = &g_mainDir;
    d::p_lineName = &g_lineName;
    d::p_stationList = &g_stationList;
}

static void resetFixtures() {
    clearOps();
    g_tagMark = 0;
    std::memset(g_base, 0, 0x200);
    std::memset(g_stArr, 0, 0x800);
    for (int i = 0; i < 0x10; ++i)
        g_src[i] = 0xa0000000u + (uint32_t)i;
    g_src[3] = (uint32_t)fbits(2.5f);  // pre-move dist
    for (int i = 0; i < 8; ++i)
        g_ev[i] = 0;
    g_ev[0] = 0x00220011;  // (s16)+0 = 0x11, (s16)+2 = 0x22
    g_ev[1] = 0x33445566;  // +4
    g_ev[2] = 0x00000055;  // (s16)+8 = 0x55
    g_ev[3] = 0x778899aa;  // +0xc
    g_ev[4] = 0xbbcceeff;  // +0x10
    g_ev[5] = 0x11223344;  // +0x14
    g_evPtr = g_ev;
    std::memset(g_evec, 0, sizeof(int32_t[8]));
    g_evec[2] = 0x5001;  // l40.routeID
    g_evec[3] = (int32_t)fbits(7.5f);  // l40.dist
    g_rpRec[0] = 0x6001;
    g_rpRec[1] = (int32_t)fbits(12.5f);
    g_mainDir = 1;
    g_lineName = 0xabc00001;
    g_stationList = 0xdef00002;
}

static uint32_t w32(const void* p) {
    return *reinterpret_cast<const uint32_t*>(p);
}

static void run(int32_t idx, int32_t stationId, int32_t angle, float mult) {
    impl_setTrainJoinTrigger(idx, stationId, g_stArr, &g_evPtr, g_base,
                             g_src, mult, 777.75f /*unused s1*/, angle);
}

int main() {
    namespace d = set_train_join_trigger_detail;
    // The pointer round-trip buffers must sit below 4GB (the evec word at
    // elem+0xec and the rp record are stored/read as 32-bit values):
    // PIE statics land above 4GB on x86-64, so MAP_32BIT (cursor2_move_test
    // idiom).
    void* lo = mmap(nullptr, 0x1000, PROT_READ | PROT_WRITE,
                    MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
    if (lo == MAP_FAILED) {
        std::printf("FAIL: MAP_32BIT mapping unavailable\n");
        return 1;
    }
    g_base = static_cast<uint8_t*>(lo);
    g_stArr = static_cast<uint8_t*>(lo) + 0x200;
    g_ev = reinterpret_cast<int32_t*>(static_cast<uint8_t*>(lo) + 0xa00);
    g_evec = reinterpret_cast<int32_t*>(static_cast<uint8_t*>(lo) + 0xa20);
    g_rpRec = reinterpret_cast<int32_t*>(static_cast<uint8_t*>(lo) + 0xa40);
    g_evPtr = g_ev;
    bindAll();

    // ── Phase 1: happy HIGH (mainDir=+1, idx=1, stationId=7) ────────────────
    resetFixtures();
    run(1, 7, 4, 2.5f);
    {
        uint8_t* R = g_base + 1 * 0x38;  // rail element
        uint8_t* E = g_base + 1 * 0xb4;  // tag element
        // Rail copy: 3×0x10 from g_src - words 0,1,4,5 are untouched by the
        // subsequent move/vector writes; 2,3 (routeID/dist) and 6..11
        // (the double region) are rewritten below.
        CHECK(w32(R + 0) == g_src[0], "p1 rail copy word0");
        CHECK(w32(R + 4) == g_src[1], "p1 rail copy word1");
        CHECK(w32(R + 0x10) == g_src[4], "p1 rail copy word4");
        CHECK(w32(R + 0x14) == g_src[5], "p1 rail copy word5");
        CHECK(w32(R + 0x30) == g_src[12], "p1 rail tail 0x30");
        CHECK(w32(R + 0x34) == g_src[13], "p1 rail tail 0x34");
        // Moved position: 0xA0000002 + 100, 2.5f + 5.5f = 8.0f
        CHECK(w32(R + 8) == 0xa0000002u + 100, "p1 moved routeID");
        CHECK(w32(R + 0xc) == (uint32_t)fbits(8.0f), "p1 moved dist");
        // Doubles (exact widening)
        CHECK(*reinterpret_cast<double*>(R + 0x18) == 1.5, "p1 double x");
        CHECK(*reinterpret_cast<double*>(R + 0x20) == -2.5, "p1 double y");
        CHECK(*reinterpret_cast<double*>(R + 0x28) == 3.25, "p1 double z");
        // *ev fields
        CHECK(*reinterpret_cast<int16_t*>(E + 0xcc) == 0x11, "p1 ev s16 +0");
        CHECK(*reinterpret_cast<int16_t*>(E + 0xce) == 0x22, "p1 ev s16 +2");
        CHECK(w32(E + 0xd0) == 0x33445566, "p1 ev s32 +4");
        CHECK(*reinterpret_cast<int16_t*>(E + 0xd4) == 0x55, "p1 ev s16 +8");
        CHECK(w32(E + 0xd8) == 0x778899aa, "p1 ev s32 +0xc");
        CHECK(w32(E + 0xdc) == 0xbbcceeff, "p1 ev s32 +0x10");
        CHECK(w32(E + 0xe0) == 0x11223344, "p1 ev s32 +0x14");
        // 2×0x10 copy E+0xcc..E+0xeb -> E+0xa8..E+0xc7
        // i=7's source (E+0xe8) is overwritten by the final distance store
        // AFTER the copy — its copied value is locked at 0xc4 below.
        for (int i = 0; i < 7; ++i)
            CHECK(w32(E + 0xa8 + i * 4) == w32(E + 0xcc + i * 4),
                  "p1 tag copy word");
        CHECK(w32(E + 0xa8) == 0x00220011, "p1 copy word0");
        CHECK(w32(E + 0xc0) == 0xdead0001, "p1 copy e4 (setEventTag)");
        CHECK(w32(E + 0xc4) == 0xdead0002, "p1 copy e8 (setEventTag)");
        // [E+0xc8] = evec pointer (NOT E+0xd8)
        CHECK(w32(E + 0xc8) ==
                  (uint32_t)(reinterpret_cast<uintptr_t>(g_evec) & 0xffffffffu),
              "p1 evec ptr at E+0xc8");
        CHECK(w32(E + 0xec) ==
                  (uint32_t)(reinterpret_cast<uintptr_t>(g_evec) & 0xffffffffu),
              "p1 evec source intact");
        CHECK(w32(E + 0xe4) == 0xdead0001, "p1 E+0xe4 intact");
        // Final distance store
        CHECK(w32(E + 0xe8) == (uint32_t)fbits(99.75f), "p1 [E+0xe8] = 99.75f");
        // stArr publishes (idx=1)
        CHECK(w32(g_stArr + 1 * 0x14 + 0x4c4) ==
                  (uint32_t)(reinterpret_cast<uintptr_t>(E + 0xa8) &
                             0xffffffffu),
              "p1 stArr +0x4c4");
        CHECK(w32(g_stArr + 1 * 0x14 + 0x4c8) ==
                  (uint32_t)(reinterpret_cast<uintptr_t>(E + 0xcc) &
                             0xffffffffu),
              "p1 stArr +0x4c8");
        CHECK(w32(g_stArr + 1 * 0x04 + 0x60) == 0xdead0001, "p1 stArr +0x60");
        CHECK(w32(g_stArr + 1 * 0x18 + 0x2ac) == 0xa0000002u + 100,
              "p1 stArr +0x2ac");
        CHECK(w32(g_stArr + 1 * 0x18 + 0x2b0) == (uint32_t)fbits(8.0f),
              "p1 stArr +0x2b0");
        // 10-call sequence, HIGH branch (RilGet: local_40 first, slot 2)
        const Op exp[10] = {
            {OP_MOVE, 0, fbits(10.0f)},
            {OP_VEC, 0, (intptr_t)(((uint64_t)(0xa0000002u + 100) << 32) |
                                   (uint32_t)fbits(8.0f))},
            {OP_TAG, 0, (intptr_t)(g_base + 0x38)},
            {OP_IDNAME, 0, 8},
            {OP_NAMETOID, 0, 0x11110008},
            {OP_IDNAME, 0, 8},
            {OP_STOP, 0, 0x11110008},
            {OP_TMAX, 0, -1},
            {OP_RP, 0, (intptr_t)(((uint64_t)(uint32_t)(0x22220000 + 0x11110008) << 32) |
                                  ((uint32_t)((0x33330000 + 0x11110008) &
                                              0xffff)
                                       << 16) |
                                  ((uint32_t)(0xdef00002u & 0xffff)))},
            {OP_RILGET, 2,
             (intptr_t)(((uint64_t)0x5001u << 32) | (uint32_t)fbits(7.5f))},
        };
        if (g_opsN != 10) {
            std::printf("FAIL p1 op count %d != 10\n", g_opsN);
            ++failures;
        } else {
            for (int i = 0; i < 10; ++i) {
                if (g_ops[i].kind != exp[i].kind ||
                    g_ops[i].slot != exp[i].slot ||
                    g_ops[i].arg != exp[i].arg) {
                    std::printf("FAIL p1 op %d: got (%d,%d,%llx) want (%d,%d,%llx)\n",
                                i, g_ops[i].kind, g_ops[i].slot,
                                (unsigned long long)g_ops[i].arg, exp[i].kind,
                                exp[i].slot, (unsigned long long)exp[i].arg);
                    ++failures;
                    break;
                }
            }
        }
        CHECK(g_tagMark == 1, "p1 setEventTag called");
    }

    // ── Phase 2: LOW mainDir=-1 (sid = 7+1 = 8, s = 8-1 = 7; SWAPPED) ───────
    resetFixtures();
    g_mainDir = -1;
    run(1, 7, 4, 2.5f);
    {
        uint8_t* E = g_base + 0xb4;
        CHECK(w32(E + 0xe8) == (uint32_t)fbits(99.75f), "p2 [E+0xe8]");
        const Op exp[10] = {
            {OP_MOVE, 0, fbits(10.0f)},
            {OP_VEC, 0, (intptr_t)(((uint64_t)(0xa0000002u + 100) << 32) |
                                   (uint32_t)fbits(8.0f))},
            {OP_TAG, 0, (intptr_t)(g_base + 0x38)},
            {OP_IDNAME, 0, 7},
            {OP_NAMETOID, 0, 0x11110007},
            {OP_IDNAME, 0, 7},
            {OP_STOP, 0, 0x11110007},
            {OP_TMAX, 0, -1},
            {OP_RP, 0, (intptr_t)(((uint64_t)(uint32_t)(0x22220000 + 0x11110007) << 32) |
                                  ((uint32_t)((0x33330000 + 0x11110007) &
                                              0xffff)
                                       << 16) |
                                  ((uint32_t)(0xdef00002u & 0xffff)))},
            {OP_RILGET, 1,  // SWAPPED: rp is arg0 (the fixture logs arg A)
             (intptr_t)(((uint64_t)0x6001u << 32) | (uint32_t)fbits(12.5f))},
        };
        if (g_opsN != 10) {
            std::printf("FAIL p2 op count %d != 10\n", g_opsN);
            ++failures;
        } else {
            for (int i = 0; i < 10; ++i) {
                if (g_ops[i].kind != exp[i].kind ||
                    g_ops[i].slot != exp[i].slot ||
                    g_ops[i].arg != exp[i].arg) {
                    std::printf("FAIL p2 op %d: got (%d,%d,%llx) want (%d,%d,%llx)\n",
                                i, g_ops[i].kind, g_ops[i].slot,
                                (unsigned long long)g_ops[i].arg, exp[i].kind,
                                exp[i].slot, (unsigned long long)exp[i].arg);
                    ++failures;
                    break;
                }
            }
        }
    }

    // ── Phase 3: LOW mainDir=0 (sid = 7, s = 6) ─────────────────────────────
    resetFixtures();
    g_mainDir = 0;
    run(1, 7, 4, 2.5f);
    CHECK(g_opsN == 10, "p3 op count");
    CHECK(g_ops[3].kind == OP_IDNAME && g_ops[3].arg == 6, "p3 s = 6");
    CHECK(g_ops[5].kind == OP_IDNAME && g_ops[5].arg == 6, "p3 s = 6 (2nd)");
    CHECK(g_ops[6].kind == OP_STOP && g_ops[6].arg == 0x11110006, "p3 stop");
    CHECK(g_ops[9].slot == 1, "p3 RilGet swapped");

    // ── Phase 4: idx=0, negative angle ──────────────────────────────────────
    resetFixtures();
    g_mainDir = 1;
    run(0, 7, -3, 2.0f);
    {
        uint8_t* R = g_base + 0;
        uint8_t* E = g_base + 0;
        CHECK(g_ops[0].kind == OP_MOVE && g_ops[0].arg == fbits(-6.0f),
              "p4 delta = -6.0f");
        CHECK(w32(R + 0x30) == g_src[12], "p4 idx0 rail tail");
        // stArr: zero strides
        CHECK(w32(g_stArr + 0x4c4) ==
                  (uint32_t)(reinterpret_cast<uintptr_t>(E + 0xa8) &
                             0xffffffffu),
              "p4 stArr +0x4c4 (idx0)");
        CHECK(w32(g_stArr + 0x2ac) == 0xa0000002u + 100, "p4 stArr +0x2ac");
        // E and R alias at idx=0: the tag region is at +0xa8.. of the same
        // 0xb4 span; verify the final store landed at +0xe8.
        CHECK(w32(E + 0xe8) == (uint32_t)fbits(99.75f), "p4 [E+0xe8]");
    }

    // ── Phase 5: null-base negative controls ────────────────────────────────
    resetFixtures();
    impl_setTrainJoinTrigger(1, 7, g_stArr, &g_evPtr, nullptr, g_src, 2.5f, 0,
                             4);
    CHECK(g_opsN == 0, "p5 null base84: no calls");
    CHECK(g_base[0] == 0, "p5 null base84: no write");
    resetFixtures();
    impl_setTrainJoinTrigger(1, 7, g_stArr, &g_evPtr, g_base, nullptr, 2.5f, 0,
                             4);
    CHECK(g_opsN == 0, "p5 null railSrc: no calls");
    resetFixtures();
    impl_setTrainJoinTrigger(1, 7, nullptr, &g_evPtr, g_base, g_src, 2.5f, 0,
                             4);
    CHECK(g_opsN == 0, "p5 null stArr: no calls");
    resetFixtures();
    impl_setTrainJoinTrigger(1, 7, g_stArr, nullptr, g_base, g_src, 2.5f, 0,
                             4);
    CHECK(g_opsN == 0, "p5 null evPtr: no calls");

    // ── Phase 6: unbound seams ──────────────────────────────────────────────
    resetFixtures();
    d::s_rilMoveRoute = nullptr;
    d::s_trRilRoutePosToVector = nullptr;
    d::s_setEventTag = nullptr;
    d::s_trStStationIDToName = nullptr;
    d::s_trStStationNameToID = nullptr;
    d::s_getStationStop = nullptr;
    d::s_setStationTrainMax = nullptr;
    d::s_trStGetStationRoutePos = nullptr;
    d::s_rilGetRoutePosDistForword = nullptr;
    run(1, 7, 4, 2.5f);
    {
        uint8_t* R = g_base + 0x38;
        uint8_t* E = g_base + 0xb4;
        CHECK(g_opsN == 0, "p6 no calls (all unbound)");
        // Rail copy still ran; the position is untouched (no move)
        CHECK(w32(R + 8) == 0xa0000002, "p6 rail routeID unmoved");
        CHECK(w32(R + 0xc) == (uint32_t)fbits(2.5f), "p6 rail dist unmoved");
        CHECK(w32(R + 0x18) == 0 && w32(R + 0x1c) == 0, "p6 double x = 0");
        // No setEventTag -> E+0xec stays 0 -> evec = 0 -> l40 = {0, 0}
        CHECK(w32(E + 0xc8) == 0, "p6 evec = 0");
        CHECK(w32(E + 0xe8) == 0, "p6 [E+0xe8] = 0.0f (unbound RilGet)");
        CHECK(w32(g_stArr + 0x14 + 0x4c4) != 0, "p6 stArr pointer still set");
    }

    if (failures == 0)
        std::printf("set_train_join_trigger: all checks passed\n");
    return failures ? 1 : 0;
}
