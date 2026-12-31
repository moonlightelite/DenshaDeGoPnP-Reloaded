// tests/proc_train_model_test.cpp - lock test for the byte-exact port of
// procTrainModel (0x1b4a8c) in src/graphics/proc_train_model.h.
// procTrainModel iterates the 3 trains of _trainsys (base 0x6d0ce8, stride
// 0x2ac; loop i = 0,4,8, i = 12 exits -> P[i/4]/S[i/4] of the globals
// hmCnt @ 0x6d15f8 / hmPat @ 0x6d1608). Per train: countdown/teardown, then
// the gate (carCount != 0 && loadState == 2), then the model dispatch
// (A/B/C/tail) and the shared tail (diststatus, lightscale, briTrain,
// car-chain walk).
//
// Strategy: bind every seam to a recording fake, build fixtures covering
// every dispatch arm (teardown x3, A-cntNZ, A-cntNZ-advance, A-cnt0,
// B-cntNZ, B-cnt0, C-cntNZ, C-cnt0, unknown model, loadState gate, negative
// carCount, bri, multi-train), call impl_procTrainModel, CHECK the global
// reads/writes and the callee sequence against the disassembly.
//
// Build: g++ -std=c++17 -O1 -Isrc tests/proc_train_model_test.cpp -o /tmp/t && /tmp/t

#include "../src/graphics/proc_train_model.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <sys/mman.h>
#include "map_32bit_compat.h"
#include <cstdlib>
#include <vector>

using namespace dgf;
using namespace dgf::proc_train_model_detail;

static int g_failures = 0;
static uint32_t p32(const void* q) {
    return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(q));
}
static void CHECK(bool cond, const char* what) {
    if (!cond) {
        g_failures++;
        std::printf("FAIL: %s\n", what);
    }
}

// ---------------------------------------------------------------- fakes
struct Call {
    const char* fn;
    uint32_t a[4];
};
static std::vector<Call> g_calls;

static void rec(const char* fn, uint32_t a0, uint32_t a1, uint32_t a2,
                uint32_t a3) {
    g_calls.push_back(Call{fn, {a0, a1, a2, a3}});
}

static void fDistStatus(void* t) { rec("diststatus", p32(t), 0, 0, 0); }
static void fLightScale(void* t) { rec("lightscale", p32(t), 0, 0, 0); }
static void fBriTrain(void* p) { rec("briTrain", p32(p), 0, 0, 0); }
static void fInitLvlTxm(const void* q) { rec("initLvlTxm", p32(q), 0, 0, 0); }
static void fXfreeN(uint32_t* addr) { rec("XfreeN", p32(addr), 0, 0, 0); }
static int32_t fCdCancel(int32_t a0, uint32_t* a1) {
    rec("CdCancel", (uint32_t)a0, p32(a1), 0, 0);
    return 0;
}
static void fObjLink(void* t, void* car, int32_t j, uint32_t a3) {
    rec("objlink", p32(t), p32(car), (uint32_t)j, a3);
}
static void fAttr(void* t, int32_t* t8, void* car, int32_t j) {
    rec("attr", p32(t), p32(t8), p32(car), (uint32_t)j);
}

// ---------------------------------------------------------------- fixture
// The port stores the car array, the teardown slot pointers and the p
// object as u32 tokens and reinterprets them as host pointers (as the
// 32-bit original does). On a 64-bit host those tokens are only valid if
// the blocks live below 2GB, so the whole fixture is laid out in one
// contiguous MAP_32BIT buffer (project convention, see
// set_train_obj_link_test.cpp).
constexpr size_t kTrainBytes = 4 * 0x2ac;  // 4 trains, stride 0x2ac
constexpr size_t kCarBytes = 16 * 0x60;    // car pool, stride 0x60
constexpr size_t kObjBytes = 12 * 12 * 4;  // teardown slot objects
constexpr size_t kBufBytes =
    kTrainBytes + 16 * 4 + 16 * 4 + 64 * 4 + kCarBytes + 8 * 4 + kObjBytes;

static uint8_t* g_buf = nullptr;
static uint32_t* g_trainBuf = nullptr;  // 4 trains x 171 words
static int32_t*  g_pBuf = nullptr;      // hmCnt (0x6d15f8)
static int32_t*  g_sBuf = nullptr;      // hmPat (0x6d1608)
static int32_t*  g_tblBuf = nullptr;    // pattern table (0x4235b0)
static uint32_t* g_carBuf = nullptr;    // car pool (stride 0x60)
static uint32_t* g_carP = nullptr;      // p-object for the car chain
static uint32_t* g_objBuf = nullptr;    // teardown slot objects [12][12]

static void setupFixture() {
    g_buf = static_cast<uint8_t*>(mmap(
        nullptr, kBufBytes, PROT_READ | PROT_WRITE,
        MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0));
    if (g_buf == MAP_FAILED) {
        std::printf("proc_train_model_test: mmap(MAP_32BIT) failed\n");
        std::exit(1);
    }
    size_t off = 0;
    g_trainBuf = reinterpret_cast<uint32_t*>(g_buf + off);
    off += kTrainBytes;
    g_pBuf = reinterpret_cast<int32_t*>(g_buf + off);
    off += 16 * 4;
    g_sBuf = reinterpret_cast<int32_t*>(g_buf + off);
    off += 16 * 4;
    g_tblBuf = reinterpret_cast<int32_t*>(g_buf + off);
    off += 64 * 4;
    g_carBuf = reinterpret_cast<uint32_t*>(g_buf + off);
    off += kCarBytes;
    g_carP = reinterpret_cast<uint32_t*>(g_buf + off);
    off += 8 * 4;
    g_objBuf = reinterpret_cast<uint32_t*>(g_buf + off);
    off += kObjBytes;
}

static uint32_t* tr(int k) { return g_trainBuf + k * (0x2ac / 4); }
static uint32_t* fbase(int k) { return tr(k) + 0x1b8 / 4; }
static uint32_t* car(int k) { return g_carBuf + k * (0x60 / 4); }
static uint32_t* obj(int j) { return g_objBuf + j * 12; }

// pattern-table field word offsets (table + pat + F/4)
enum TblF {
    T_AVAL = 0x48 / 4,  // kHmAInit
    T_ALIM = 0x80 / 4,  // kHmADur
    T_CVAL = 0xb8 / 4,  // kHmCBInit
    T_BCLIM = 0xc8 / 4, // kHmBDur
    T_BVAL = 0xd8 / 4,  // kHmBInit
};

static void reset() {
    g_calls.clear();
    std::memset(g_trainBuf, 0, kTrainBytes);
    std::memset(g_pBuf, 0, 16 * 4);
    std::memset(g_sBuf, 0, 16 * 4);
    std::memset(g_tblBuf, 0, 64 * 4);
    std::memset(g_carBuf, 0, kCarBytes);
    std::memset(g_carP, 0, 8 * 4);
    std::memset(g_objBuf, 0, kObjBytes);
}

static void bindAll() {
    s_setdiststatus = fDistStatus;
    s_lightscale = fLightScale;
    s_procBriTrain = fBriTrain;
    s_initLvlTxmTexture = fInitLvlTxm;
    s_XfreeN = fXfreeN;
    s_cdCancelQueueFileByID = fCdCancel;
    s_settrainobjlink = fObjLink;
    s_settrainattr = fAttr;
}

static int countCalls(const char* fn) {
    int n = 0;
    for (auto& c : g_calls)
        if (std::strcmp(c.fn, fn) == 0) n++;
    return n;
}
static const Call* callAt(const char* fn, int k) {
    int n = 0;
    for (auto& c : g_calls)
        if (std::strcmp(c.fn, fn) == 0) {
            if (n == k) return &c;
            n++;
        }
    return nullptr;
}

int main() {
    setupFixture();
    g_trainBase = g_trainBuf;   // 0x6d0ce8
    g_hmCnt = g_pBuf;           // 0x6d15f8
    g_hmPat = g_sBuf;           // 0x6d1608
    g_patTable = g_tblBuf;      // 0x4235b0
    bindAll();

    // =====================================================================
    // case0: all trains zero -> countdown == 0 (no teardown), carCount == 0
    //   (gate cbz) -> pure next-train increments, NO calls.
    // =====================================================================
    reset();
    impl_procTrainModel();
    CHECK(g_calls.empty(), "case0: no calls for all-zero trains");

    // =====================================================================
    // case1: train0 TEARDOWN (countdown 1 -> cd-1 = 0 -> ble), cnt = 5,
    //   qf = 3. XfreeN(train0 + 0x298); slots 0..4 cleared (each:
    //   obj[0x28/4] = 0, slot = 0; no null check); slots 5..11 untouched;
    //   CdCancel(train0[0x290/4], train0 + 0x1bc); countdown = 0; gate:
    //   carCount == 0 -> next train.
    // =====================================================================
    reset();
    for (int j = 0; j < 12; j++) {
        obj(j)[0x28 / 4] = 0xAB;
        fbase(0)[0x14 / 4 + j] = p32(obj(j));
    }
    tr(0)[0x24 / 4] = 1;                 // countdown -> teardown
    fbase(0)[0xd4 / 4] = 5;              // cnt
    fbase(0)[0x10 / 4] = 3;              // qf > 0
    tr(0)[0x290 / 4] = 0x1111;           // CdCancel arg1 (value)
    impl_procTrainModel();

    CHECK(countCalls("XfreeN") == 1, "case1: one XfreeN");
    const Call* cf = callAt("XfreeN", 0);
    CHECK(cf && cf->a[0] == p32(tr(0) + 0x298 / 4),
          "case1: XfreeN arg = train0 + 0x298 (address)");
    CHECK(countCalls("CdCancel") == 1, "case1: one CdCancel (qf=3 > 0)");
    cf = callAt("CdCancel", 0);
    CHECK(cf && cf->a[0] == 0x1111 && cf->a[1] == p32(tr(0) + 0x1bc / 4),
          "case1: CdCancel args (value, train0 + 0x1bc)");
    for (int j = 0; j < 5; j++) {
        CHECK(fbase(0)[0x14 / 4 + j] == 0, "case1: slot cleared");
        CHECK(obj(j)[0x28 / 4] == 0, "case1: obj[0x28/4] zeroed");
    }
    for (int j = 5; j < 12; j++) {
        CHECK(fbase(0)[0x14 / 4 + j] == p32(obj(j)),
              "case1: slot untouched");
        CHECK(obj(j)[0x28 / 4] == 0xAB, "case1: obj untouched");
    }
    CHECK(tr(0)[0x24 / 4] == 0, "case1: countdown zeroed");
    CHECK(countCalls("diststatus") == 0, "case1: gate stops (carCount == 0)");

    // =====================================================================
    // case1b: TEARDOWN cnt = 11 -> slots 0..10 cleared (beq after slot10),
    //   slot11 skipped by beq (ittt ne gate also fails, cnt == 11).
    //   qf = 0 -> no CdCancel.
    // =====================================================================
    reset();
    for (int j = 0; j < 12; j++) {
        obj(j)[0x28 / 4] = 0xAB;
        fbase(0)[0x14 / 4 + j] = p32(obj(j));
    }
    tr(0)[0x24 / 4] = 1;
    fbase(0)[0xd4 / 4] = 11;
    fbase(0)[0x10 / 4] = 0;
    impl_procTrainModel();
    CHECK(countCalls("CdCancel") == 0, "case1b: no CdCancel (qf = 0)");
    for (int j = 0; j < 11; j++) {
        CHECK(fbase(0)[0x14 / 4 + j] == 0, "case1b: slot cleared");
        CHECK(obj(j)[0x28 / 4] == 0, "case1b: obj zeroed");
    }
    CHECK(fbase(0)[0x14 / 4 + 11] == p32(obj(11)),
          "case1b: slot11 kept");
    CHECK(obj(11)[0x28 / 4] == 0xAB, "case1b: slot11 obj kept");

    // =====================================================================
    // case1c: TEARDOWN cnt = 20 -> beq never fires -> ALL 12 slots cleared
    //   (slot11: cnt != 11 -> ittt ne fires).
    // =====================================================================
    reset();
    for (int j = 0; j < 12; j++) {
        obj(j)[0x28 / 4] = 0xAB;
        fbase(0)[0x14 / 4 + j] = p32(obj(j));
    }
    tr(0)[0x24 / 4] = 1;
    fbase(0)[0xd4 / 4] = 20;
    impl_procTrainModel();
    for (int j = 0; j < 12; j++) {
        CHECK(fbase(0)[0x14 / 4 + j] == 0, "case1c: slot cleared");
        CHECK(obj(j)[0x28 / 4] == 0, "case1c: obj zeroed");
    }

    // =====================================================================
    // case2: A branch cntNZ (model == 0x3e, gate: carCount = 2, loadState 2).
    //   The cntNZ path goes STRAIGHT to aAdvance (no value write, no
    //   objloop - the objloop exists only in the cnt0 sub-branches).
    //   aAdvance: newcnt = 3, P[0] = 3; 3 < limit 5 -> TAIL.
    //   Tail: diststatus, lightscale, bri == 0 skip, car-chain (2 iters):
    //   car0: p = car0[0x3c/4], q = p[8/4] -> initLvlTxm(q); car1 zero skip.
    //   countdown 5 -> 4.
    // =====================================================================
    reset();
    tr(0)[0x24 / 4] = 5;
    tr(0)[8 / 4] = 2;             // carCount
    tr(0)[0x294 / 4] = 2;         // loadState
    tr(0)[0x2c / 4] = 0x3e;       // model
    g_pBuf[0] = 2;
    g_sBuf[0] = 0;
    tr(0)[0x298 / 4] = p32(car(0));
    g_tblBuf[0 + T_ALIM] = 5;
    car(0)[0x3c / 4] = p32(g_carP);   // p
    g_carP[0x8 / 4] = 0x77;           // q
    impl_procTrainModel();

    CHECK(g_pBuf[0] == 3, "case2: P[0] = 3");
    CHECK(g_sBuf[0] == 0, "case2: S[0] unchanged (3 < limit)");
    CHECK(countCalls("objlink") == 0, "case2: no objloop (A-cntNZ)");
    CHECK(countCalls("attr") == 0, "case2: no attr (A-cntNZ)");
    CHECK(countCalls("diststatus") == 1, "case2: tail diststatus only");
    CHECK(countCalls("lightscale") == 1, "case2: tail lightscale only");
    CHECK(countCalls("initLvlTxm") == 1, "case2: initLvlTxm once (car0)");
    cf = callAt("initLvlTxm", 0);
    CHECK(cf && cf->a[0] == 0x77, "case2: initLvlTxm(q value = 0x77)");
    CHECK(tr(0)[0x24 / 4] == 4, "case2: countdown 5 -> 4");

    // =====================================================================
    // case3: A cntNZ, pattern advance (model 0x9c gate): P[0] = 4, limit = 5
    //   -> newcnt = 5, 5 < 5 false (signed) -> pat+1 = 1, S[0] = 1,
    //   next = table[1*4 + 0x80] = -1 (< 0) -> S[0] = 0, P[0] = 0. No
    //   objloop (that exists only in the cnt0 sub-branches); tail only.
    // =====================================================================
    reset();
    tr(0)[0x24 / 4] = 5;
    tr(0)[8 / 4] = 1;
    tr(0)[0x294 / 4] = 2;
    tr(0)[0x2c / 4] = 0x9c;       // A branch also via model 0x9c
    g_pBuf[0] = 4;
    g_sBuf[0] = 0;
    tr(0)[0x298 / 4] = p32(car(0));
    g_tblBuf[0 + T_ALIM] = 5;
    g_tblBuf[1 + T_ALIM] = -1;
    impl_procTrainModel();
    CHECK(g_pBuf[0] == 0, "case3: P[0] reset to 0");
    CHECK(g_sBuf[0] == 0, "case3: S[0] reset to 0 (next < 0)");
    CHECK(countCalls("objlink") == 0, "case3: no objloop (A-cntNZ)");
    CHECK(countCalls("attr") == 0, "case3: no attr (A-cntNZ)");
    CHECK(countCalls("diststatus") == 1, "case3: tail diststatus only");
    CHECK(countCalls("lightscale") == 1, "case3: tail lightscale only");
    CHECK(tr(0)[0x24 / 4] == 4, "case3: countdown 5 -> 4");

    // =====================================================================
    // case3b: same but next = 7 (>= 0) -> S[0] = 1 kept, P[0] = 0.
    // =====================================================================
    reset();
    tr(0)[0x24 / 4] = 5;
    tr(0)[8 / 4] = 1;
    tr(0)[0x294 / 4] = 2;
    tr(0)[0x2c / 4] = 0x3e;
    g_pBuf[0] = 4;
    g_sBuf[0] = 0;
    tr(0)[0x298 / 4] = p32(car(0));
    g_tblBuf[0 + T_ALIM] = 5;
    g_tblBuf[1 + T_ALIM] = 7;
    impl_procTrainModel();
    CHECK(g_pBuf[0] == 0, "case3b: P[0] = 0");
    CHECK(g_sBuf[0] == 1, "case3b: S[0] = 1 (next >= 0)");

    // =====================================================================
    // case3c: A cntNZ, SIGNED-limit discriminator: limit = -5. Signed:
    //   newcnt = 5, 5 < -5 FALSE -> advance: S[0] = 1, next =
    //   table[1*4 + 0x80] = 7 (>= 0) -> P[0] = 0. (An unsigned port would
    //   take 5u < 0xfffffffb as true and early-return with P[0] = 5,
    //   S[0] = 0 - the 0x1b4b12 blt is signed.)
    // =====================================================================
    reset();
    tr(0)[0x24 / 4] = 5;
    tr(0)[8 / 4] = 1;
    tr(0)[0x294 / 4] = 2;
    tr(0)[0x2c / 4] = 0x3e;
    g_pBuf[0] = 4;
    g_sBuf[0] = 0;
    tr(0)[0x298 / 4] = p32(car(0));
    g_tblBuf[0 + T_ALIM] = -5;
    g_tblBuf[1 + T_ALIM] = 7;
    impl_procTrainModel();
    CHECK(g_pBuf[0] == 0, "case3c: P[0] = 0 (signed limit: 5 < -5 false)");
    CHECK(g_sBuf[0] == 1, "case3c: S[0] = 1 (advance taken, not early return)");
    CHECK(countCalls("objlink") == 0, "case3c: no objloop (A-cntNZ)");
    // =====================================================================
    // case4: A-cnt0 (model 0x3e, P[0] == 0): value = table[2*4 + 0x48] = 0x55
    //   (>= 0) -> train[0x18/4] = 0x55. carCount > 0 -> objLoop(1), then
    //   P/S re-read -> aAdvance: P[0] = 1 (1 < limit 3 -> tail).
    // =====================================================================
    reset();
    tr(0)[0x24 / 4] = 5;
    tr(0)[8 / 4] = 1;
    tr(0)[0x294 / 4] = 2;
    tr(0)[0x2c / 4] = 0x3e;
    g_pBuf[0] = 0;
    g_sBuf[0] = 2;
    tr(0)[0x298 / 4] = p32(car(0));
    g_tblBuf[2 + T_AVAL] = 0x55;
    g_tblBuf[2 + T_ALIM] = 3;
    impl_procTrainModel();
    CHECK(tr(0)[0x18 / 4] == 0x55, "case4: train[0x18/4] = kHmAInit");
    CHECK(g_pBuf[0] == 1, "case4: P[0] = 1 (post-obj advance)");
    CHECK(g_sBuf[0] == 2, "case4: S[0] unchanged");

    // =====================================================================
    // case4b: A-cnt0, value = -2 (< 0) -> train[0x18/4] NOT written.
    // =====================================================================
    reset();
    tr(0)[0x24 / 4] = 5;
    tr(0)[8 / 4] = 1;
    tr(0)[0x294 / 4] = 2;
    tr(0)[0x2c / 4] = 0x3e;
    g_pBuf[0] = 0;
    g_sBuf[0] = 0;
    tr(0)[0x298 / 4] = p32(car(0));
    tr(0)[0x18 / 4] = 0xEE;
    g_tblBuf[0 + T_AVAL] = -2;
    g_tblBuf[0 + T_ALIM] = 3;
    impl_procTrainModel();
    CHECK(tr(0)[0x18 / 4] == 0xEE, "case4b: value < 0 -> field untouched");
    CHECK(g_pBuf[0] == 1, "case4b: P[0] = 1");

    // =====================================================================
    // case5: B-cntNZ (model 0x44, flag = 1 -> (flag & ~2) = 1 -> bne B).
    //   P[0] = 2 != 0 -> shared advance entry: pat = S[0], bAdvance:
    //   P[0] = 3; 3 < limit 5 -> TAIL. No objloop, no value write.
    // =====================================================================
    reset();
    tr(0)[0x24 / 4] = 5;
    tr(0)[8 / 4] = 1;
    tr(0)[0x294 / 4] = 2;
    tr(0)[0x2c / 4] = 0x44;
    tr(0)[0x14 / 4] = 1;          // flag
    g_pBuf[0] = 2;
    g_sBuf[0] = 1;
    tr(0)[0x298 / 4] = p32(car(0));
    g_tblBuf[1 + T_BCLIM] = 5;
    impl_procTrainModel();
    CHECK(g_pBuf[0] == 3, "case5: P[0] = 3 (B/C advance)");
    CHECK(g_sBuf[0] == 1, "case5: S[0] unchanged");
    CHECK(countCalls("objlink") == 0, "case5: no objloop (B-cntNZ)");
    CHECK(countCalls("diststatus") == 1, "case5: tail diststatus only");
    CHECK(countCalls("lightscale") == 1, "case5: tail lightscale only");

    // =====================================================================
    // case6: B-cnt0 (model 0x44, flag = 1, P[0] == 0): value =
    //   table[0*4 + 0xd8] = 0x42 (>= 0) -> train[0x18/4] = 0x42. carCount 1
    //   -> objLoop with firstR3 = train + 8 (the 32-bit ADDRESS). Post-obj
    //   re-read -> bAdvance: P[0] = 1 (1 < 3 -> tail).
    // =====================================================================
    reset();
    tr(0)[0x24 / 4] = 5;
    tr(0)[8 / 4] = 1;
    tr(0)[0x294 / 4] = 2;
    tr(0)[0x2c / 4] = 0x44;
    tr(0)[0x14 / 4] = 1;
    g_pBuf[0] = 0;
    g_sBuf[0] = 0;
    tr(0)[0x298 / 4] = p32(car(0));
    g_tblBuf[0 + T_BVAL] = 0x42;
    g_tblBuf[0 + T_BCLIM] = 3;
    impl_procTrainModel();
    CHECK(tr(0)[0x18 / 4] == 0x42, "case6: train[0x18/4] = kHmBInit");
    CHECK(countCalls("objlink") == 1, "case6: objloop once");
    cf = callAt("objlink", 0);
    CHECK(cf && cf->a[3] == p32(tr(0)) + 8,
          "case6: B objlink 4th arg = train + 8 (byte address, 0x1b4d0a)");
    CHECK(g_pBuf[0] == 1, "case6: P[0] = 1 after post-obj advance");

    // =====================================================================
    // case7: C-cnt0 (model 0x44, flag = 0 -> (0 & ~2) = 0 -> C).
    //   value = table[0*4 + 0xb8] = 0x77 -> train[0x18/4] = 0x77.
    //   objLoop firstR3 = carCount = 1. Post-obj: P[0] = 1 (1 < 3).
    // =====================================================================
    reset();
    tr(0)[0x24 / 4] = 5;
    tr(0)[8 / 4] = 1;
    tr(0)[0x294 / 4] = 2;
    tr(0)[0x2c / 4] = 0x44;
    tr(0)[0x14 / 4] = 0;          // flag
    g_pBuf[0] = 0;
    g_sBuf[0] = 0;
    tr(0)[0x298 / 4] = p32(car(0));
    g_tblBuf[0 + T_CVAL] = 0x77;
    g_tblBuf[0 + T_BCLIM] = 3;
    impl_procTrainModel();
    CHECK(tr(0)[0x18 / 4] == 0x77, "case7: train[0x18/4] = kHmCBInit");
    cf = callAt("objlink", 0);
    CHECK(cf && cf->a[3] == 1, "case7: C objlink 4th arg = carCount");
    CHECK(g_pBuf[0] == 1, "case7: P[0] = 1 (shared bAdvance)");

    // =====================================================================
    // case7b: C-cntNZ (flag = 0, P[0] = 1, limit = 2): newcnt = 2,
    //   2 < 2 false -> S[0] = 1, next = table[1*4 + 0xc8] = 0 (>= 0)
    //   -> P[0] = 0 (S kept).
    // =====================================================================
    reset();
    tr(0)[0x24 / 4] = 5;
    tr(0)[8 / 4] = 1;
    tr(0)[0x294 / 4] = 2;
    tr(0)[0x2c / 4] = 0x44;
    tr(0)[0x14 / 4] = 0;
    g_pBuf[0] = 1;
    g_sBuf[0] = 0;
    tr(0)[0x298 / 4] = p32(car(0));
    g_tblBuf[0 + T_BCLIM] = 2;
    impl_procTrainModel();
    CHECK(g_sBuf[0] == 1, "case7b: S[0] = 1");
    CHECK(g_pBuf[0] == 0, "case7b: P[0] = 0 (next >= 0)");

    // =====================================================================
    // case8: unknown model (0x50) -> straight to TAIL. No P/S writes, no
    //   objloop. carCount = 1 -> car-chain 1 iter (car0 zero -> no call).
    // =====================================================================
    reset();
    tr(0)[0x24 / 4] = 5;
    tr(0)[8 / 4] = 1;
    tr(0)[0x294 / 4] = 2;
    tr(0)[0x2c / 4] = 0x50;
    g_pBuf[0] = 5;
    g_sBuf[0] = 0;
    tr(0)[0x298 / 4] = p32(car(0));
    impl_procTrainModel();
    CHECK(countCalls("diststatus") == 1, "case8: tail diststatus");
    CHECK(countCalls("lightscale") == 1, "case8: tail lightscale");
    CHECK(countCalls("objlink") == 0, "case8: no objloop");
    CHECK(countCalls("initLvlTxm") == 0, "case8: car0 zero -> no call");
    CHECK(g_pBuf[0] == 5, "case8: P unchanged");
    CHECK(tr(0)[0x24 / 4] == 4, "case8: countdown 5 -> 4");

    // =====================================================================
    // case9: model 0xa2 (in [0xa1, 0xa3]), flag = 0 -> C-cnt0.
    // =====================================================================
    reset();
    tr(0)[0x24 / 4] = 5;
    tr(0)[8 / 4] = 1;
    tr(0)[0x294 / 4] = 2;
    tr(0)[0x2c / 4] = 0xa2;
    tr(0)[0x14 / 4] = 0;
    g_pBuf[0] = 0;
    g_sBuf[0] = 0;
    tr(0)[0x298 / 4] = p32(car(0));
    g_tblBuf[0 + T_CVAL] = 0x11;
    g_tblBuf[0 + T_BCLIM] = 3;
    impl_procTrainModel();
    CHECK(tr(0)[0x18 / 4] == 0x11, "case9: model 0xa2 -> C-cnt0 value");

    // =====================================================================
    // case9b: model 0xa4 (outside [0xa1, 0xa3]: (0xa4-0xa1) = 3 > 2 bhi)
    //   -> TAIL. P untouched.
    // =====================================================================
    reset();
    tr(0)[0x24 / 4] = 5;
    tr(0)[8 / 4] = 1;
    tr(0)[0x294 / 4] = 2;
    tr(0)[0x2c / 4] = 0xa4;
    tr(0)[0x14 / 4] = 0;
    g_pBuf[0] = 5;
    tr(0)[0x298 / 4] = p32(car(0));
    impl_procTrainModel();
    CHECK(g_pBuf[0] == 5, "case9b: P unchanged (tail only)");
    CHECK(countCalls("diststatus") == 1, "case9b: tail only");

    // =====================================================================
    // case10: bri = train[0x28/4] != 0 -> procBriTrain(bri VALUE).
    // =====================================================================
    reset();
    tr(0)[0x24 / 4] = 5;
    tr(0)[8 / 4] = 1;
    tr(0)[0x294 / 4] = 2;
    tr(0)[0x2c / 4] = 0x50;
    tr(0)[0x28 / 4] = 0x99;
    tr(0)[0x298 / 4] = p32(car(0));
    impl_procTrainModel();
    CHECK(countCalls("briTrain") == 1, "case10: procBriTrain called");
    cf = callAt("briTrain", 0);
    CHECK(cf && cf->a[0] == 0x99, "case10: arg = bri value (0x99)");

    // =====================================================================
    // case11: two trains active (train0 and train2) -> verifies the 3-train
    //   iteration (i = 0,4,8; train3 is never visited), the 0x2ac stride,
    //   and the per-train P/S index (P[0], P[2]).
    // =====================================================================
    reset();
    tr(0)[0x24 / 4] = 5;
    tr(0)[8 / 4] = 1;
    tr(0)[0x294 / 4] = 2;
    tr(0)[0x2c / 4] = 0x50;
    g_pBuf[0] = 5;
    tr(0)[0x298 / 4] = p32(car(0));
    tr(2)[0x24 / 4] = 5;
    tr(2)[8 / 4] = 1;
    tr(2)[0x294 / 4] = 2;
    tr(2)[0x2c / 4] = 0x50;
    g_pBuf[2] = 6;
    tr(2)[0x298 / 4] = p32(car(2));
    impl_procTrainModel();
    CHECK(countCalls("diststatus") == 2, "case11: two trains processed");
    CHECK(countCalls("lightscale") == 2, "case11: two lightscale");
    CHECK(g_pBuf[0] == 5 && g_pBuf[2] == 6, "case11: P[0]/P[2] untouched");
    CHECK(tr(0)[0x24 / 4] == 4 && tr(2)[0x24 / 4] == 4,
          "case11: both countdowns 5 -> 4");
    // train1/train3 were zero -> not touched:
    CHECK(tr(1)[0x24 / 4] == 0 && tr(3)[0x24 / 4] == 0,
          "case11: trains 1/3 untouched");

    // =====================================================================
    // case12: loadState gate: carCount = 2, loadState = 1 (!= 2) -> whole
    //   train skipped (no dispatch, no tail). Countdown still decrements.
    // =====================================================================
    reset();
    tr(0)[0x24 / 4] = 5;
    tr(0)[8 / 4] = 2;
    tr(0)[0x294 / 4] = 1;
    tr(0)[0x2c / 4] = 0x3e;
    g_pBuf[0] = 2;
    impl_procTrainModel();
    CHECK(g_calls.empty(), "case12: loadState != 2 -> skipped, no calls");
    CHECK(g_pBuf[0] == 2, "case12: P unchanged");
    CHECK(tr(0)[0x24 / 4] == 4, "case12: countdown still decremented");

    // =====================================================================
    // case13: negative carCount (-1): gate passes (cbz), A-cnt0 reached,
    //   value = 0 (>= 0) written; carCount > 0 false (signed) -> no objloop
    //   (cnt stays 0) -> aAdvance: P[0] = 1; 1 < limit 0 (signed) false
    //   -> S[0] = 1, next = 0 (>= 0) -> P[0] = 0. Tail: cc = -1 <= 0
    //   (signed) -> no car-chain.
    // =====================================================================
    reset();
    tr(0)[0x24 / 4] = 5;
    tr(0)[8 / 4] = (uint32_t)(int32_t)(-1);
    tr(0)[0x294 / 4] = 2;
    tr(0)[0x2c / 4] = 0x3e;
    g_pBuf[0] = 0;
    g_sBuf[0] = 0;
    tr(0)[0x298 / 4] = p32(car(0));
    tr(0)[0x18 / 4] = 0xEE;
    g_tblBuf[0 + T_AVAL] = 0;
    impl_procTrainModel();
    CHECK(tr(0)[0x18 / 4] == 0, "case13: value 0 written (0 >= 0)");
    CHECK(countCalls("objlink") == 0, "case13: no objloop (carCount < 0)");
    CHECK(g_pBuf[0] == 0, "case13: P[0] = 0 (advance)");
    CHECK(g_sBuf[0] == 1, "case13: S[0] = 1");
    CHECK(countCalls("diststatus") == 1, "case13: tail diststatus");
    CHECK(countCalls("lightscale") == 1, "case13: tail lightscale");
    CHECK(countCalls("initLvlTxm") == 0, "case13: no car-chain (cc <= 0)");

    if (g_failures == 0) {
        std::printf("PASS: proc_train_model lock test (all cases)\n");
        return 0;
    }
    std::printf("FAILED: %d check(s)\n", g_failures);
    return 1;
}
