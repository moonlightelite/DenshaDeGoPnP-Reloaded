// Locks the initMapTrain (0x1ecbcd) port against the disassembly.
// Covers the map-load-time per-car brightness prescan:
// - null group-2 stream: evNullPath(ev_exec, 0, 0x80) tail call (0x1ecdee).
// - null mTrainAddr: early return, no evNullPath / no brightness pulse.
// - the per-car walk (32 cars): for each car it runs a FIRST scan (find the
//   last in-use event on the train's side of runPos) and stores that event
//   token into ev_exec; then a BRI scan (find the first CSWTCH switch the
//   train is at/past); writes initBright; accumulates runPos by +/- 2*carPos
//   (signed by the stage direction); pulses changeBriTrain1Frm(britrain,
//   carIdx, bri). Cars beyond carCount have their ev_exec slot cleared to 0.
// Float-comparison flag semantics (bgt/bmi/blt/bhi, NaN-safe) verified:
//   first-scan dir>0  : continue while pos <= f16+runPos ; dir<=0 : pos >= runPos-f16
//   bri-scan   dir>0  : fire when (f16+runPos) <= pos    ; dir<=0 : pos <= runPos-f16
// where f16 = (type == 0xb7) ? carPos : 0.0f and the runPos update uses the
// ACTUAL carPos (*(car + 0x20)).
//
// The event stream is a bounded array of 8 nine-word records (36 bytes each);
// record k lives at word 9k. eventGrp is record 4 (the "current" sentinel, in
// use with type 0 / pos 0.0). The forward scan walks records 5,6,7 and the
// reverse scan walks 3,2,1,0; an out-of-range or not-in-use record makes
// checkEventListUse return false, which is the scan terminator (matching the
// original's bounded stream, so a reached-but-non-switch event like type 0xb8
// advances to the next record and then stops instead of running away).
//
// The deref'd fixtures (ts via mTrain->+0x54, carArray via ts->+0x298, the car
// structs via carArray[+0x40]) are 32-bit pointer tokens in the original; on a
// 64-bit PIE host their lower-32-bit values are only valid addresses when the
// objects live below 4GB, so the whole data block lives in a MAP_32BIT region
// (the landed cursor2_move_test / disptrain_test idiom).
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <sys/mman.h>
#include "map_32bit_compat.h"

#include "graphics/init_map_train.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

static uint32_t floatBits(float f) {
  uint32_t b;
  std::memcpy(&b, &f, 4);
  return b;
}
static int32_t tok(const void* p) {
  return static_cast<int32_t>(reinterpret_cast<uintptr_t>(p));
}

// -- MAP_32BIT fixtures ------------------------------------------------------
static constexpr uintptr_t REGION       = 0x1000;
static constexpr uintptr_t OFF_EVSTREAM = 0x0000; // 80 words (320 bytes)
static constexpr uintptr_t OFF_MTRAIN   = 0x0200; // 96 words
static constexpr uintptr_t OFF_TS       = 0x0400; // 256 words
static constexpr uintptr_t OFF_CARRAY   = 0x0800; //  64 words
static constexpr uintptr_t OFF_CAR0     = 0x0900; //  32 words
static constexpr uintptr_t OFF_CAR1     = 0x0980; //  32 words
static constexpr uintptr_t OFF_EVEXEC   = 0x0A00; //  32 words
static constexpr uintptr_t OFF_BRIGHT   = 0x0A80; //  32 words

// Nine-word event records; record k at word 9k. eventGrp = record 4 (the base).
// forward: records 5,6,7 ; reverse: records 3,2,1,0.
static constexpr int KNUMEV = 8;
static constexpr int BASE_REC = 4;

static int32_t* evStream;
static int32_t* mTrain;
static int32_t* ts;
static int32_t* carArray;
static int32_t* car0;
static int32_t* car1;
static int32_t* evExec;
static int32_t* initBright;
static uint8_t* g_lo = nullptr;

static int32_t* evRec(int k) { return evStream + 9 * k; }

static int32_t cswtch[4] = {1, 7, 2, 9}; // plain values (real pointer, no token)
static float runPos = 10.0f;
static const int32_t* mTrainAddrVal = nullptr;

// -- seam recorders ----------------------------------------------------------
static const int32_t* eventGrp = nullptr;
static bool g_used[KNUMEV] = {}; // per-event in-use flags (the scan terminator)

static const int32_t* recGetEventGrp(int grp) {
  return grp == 2 ? eventGrp : nullptr;
}
static int stageDirRet = 1;
static int recGetStageDir() { return stageDirRet; }
static int lineDirRet = 1;
static int recGetLineDir(const void* line, int flag) {
  (void)line;
  (void)flag;
  return lineDirRet;
}
// Bounded: only an in-range record that is marked in-use counts as "in use".
static bool recCheckUse(int grp, const void* tag) {
  if (grp != 2 || tag == nullptr) return false;
  const long idx = (reinterpret_cast<uintptr_t>(tag) -
                    reinterpret_cast<uintptr_t>(evStream)) /
                   (9 * 4); // 9 words = 36 bytes per record
  if (idx < 0 || idx >= KNUMEV) return false;
  return g_used[idx];
}
static int changeBriCalls = 0;
static uint32_t changeBriBritrain[4] = {};
static int changeBriCarIdx[4] = {};
static int changeBriVal[4] = {};
static void recChangeBri(void* britrain, int carIdx, int bri) {
  if (changeBriCalls < 4) {
    changeBriBritrain[changeBriCalls] =
        static_cast<uint32_t>(reinterpret_cast<uintptr_t>(britrain));
    changeBriCarIdx[changeBriCalls] = carIdx;
    changeBriVal[changeBriCalls] = bri;
  }
  ++changeBriCalls;
}
static int nullPathCalls = 0;
static void* nullPathEvExec = nullptr;
static int nullPathValue = -1, nullPathSize = -1;
static void recNullPath(void* evExec, int value, int size) {
  ++nullPathCalls;
  nullPathEvExec = evExec;
  nullPathValue = value;
  nullPathSize = size;
}

static void layout(uint8_t* lo) {
  evStream = reinterpret_cast<int32_t*>(lo + OFF_EVSTREAM);
  mTrain = reinterpret_cast<int32_t*>(lo + OFF_MTRAIN);
  ts = reinterpret_cast<int32_t*>(lo + OFF_TS);
  carArray = reinterpret_cast<int32_t*>(lo + OFF_CARRAY);
  car0 = reinterpret_cast<int32_t*>(lo + OFF_CAR0);
  car1 = reinterpret_cast<int32_t*>(lo + OFF_CAR1);
  evExec = reinterpret_cast<int32_t*>(lo + OFF_EVEXEC);
  initBright = reinterpret_cast<int32_t*>(lo + OFF_BRIGHT);
}

// type -> (int16)(record + 0x08); pos -> (float)(record + 0x18).
static void setEv(int k, int16_t type, float pos) {
  int32_t* r = evRec(k);
  std::memset(r, 0, 9 * 4);
  *reinterpret_cast<int16_t*>(r + 2) = type;
  *reinterpret_cast<float*>(r + 6) = pos;
}

static void resetScenario() {
  std::memset(g_lo, 0, REGION);
  std::memset(g_used, 0, sizeof(g_used));
  eventGrp = evRec(BASE_REC); // record 4 = the base sentinel
  stageDirRet = 1;
  lineDirRet = 1;
  changeBriCalls = 0;
  nullPathCalls = 0;
  runPos = 10.0f;

  namespace st = initmaptrain_detail;
  st::s_getEventGrpPointAddr = recGetEventGrp;
  st::s_getStageDir = recGetStageDir;
  st::s_getLineDir = recGetLineDir;
  st::s_checkEventListUse = recCheckUse;
  st::s_changeBriTrain1Frm = recChangeBri;
  st::s_evNullPath = recNullPath;
  st::p_mTrainAddr = &mTrainAddrVal;
  st::p_evExec = evExec;
  st::p_initBright = initBright;
  st::p_runPos = &runPos;
  st::s_lineName = (const char*)"line"; // (unused by recGetLineDir)
  st::p_cswtch = cswtch;

  // base sentinel: in use, type 0 (not a switch), pos 0.0 (never reached).
  g_used[BASE_REC] = true;
  setEv(BASE_REC, 0, 0.0f);

  // default trainsys: 1 car, britrain 0xBEEF, carArray -> car0 (carPos 1.0).
  ts[2] = 1;
  ts[10] = 0xBEEF;
  ts[166] = tok(carArray);
  carArray[16] = tok(car0);
  carArray[26] = tok(car1);
  car0[8] = static_cast<int32_t>(floatBits(1.0f));
  car1[8] = static_cast<int32_t>(floatBits(2.0f));
  mTrain[21] = tok(ts);
  mTrainAddrVal = mTrain;
}

int main() {
  void* lo = mmap(nullptr, REGION, PROT_READ | PROT_WRITE,
                  MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
  if (lo == MAP_FAILED) {
    std::printf("FAIL: MAP_32BIT mapping unavailable\n");
    return 1;
  }
#ifdef __LP64__
  if (reinterpret_cast<uintptr_t>(lo) >= 0x80000000u) {
    std::printf("FAIL: MAP_32BIT mapping unavailable\n");
    return 1;
  }
#endif
  g_lo = static_cast<uint8_t*>(lo);
  layout(g_lo);

  // -- 1. null group-2 stream: evNullPath(ev_exec, 0, 0x80) ---------------
  {
    resetScenario();
    eventGrp = nullptr;
    impl_initMapTrain();
    CHECK(nullPathCalls == 1, "null grp: evNullPath called");
    CHECK(nullPathEvExec == (void*)evExec, "null grp: evNullPath ev_exec");
    CHECK(nullPathValue == 0 && nullPathSize == 0x80, "null grp: evNullPath (0,0x80)");
    CHECK(changeBriCalls == 0, "null grp: no brightness pulse");
  }

  // -- 2. null mTrainAddr: early return ------------------------------------
  {
    resetScenario();
    mTrainAddrVal = nullptr;
    impl_initMapTrain();
    CHECK(nullPathCalls == 0, "null mTrain: no evNullPath");
    CHECK(changeBriCalls == 0, "null mTrain: no brightness pulse");
  }

  // -- 3. forward single-car: first-scan + bri-scan ------------------------
  {
    resetScenario();
    stageDirRet = 1; // uVar8 = 0 -> runPos -= 2*carPos
    lineDirRet = 1;  // dir = +1, stride = +9
    runPos = 10.0f;
    // forward event A (rec 5): type 0xb5 (f16=0), pos 9.0 (<= 10.0 -> continue)
    g_used[5] = true;
    setEv(5, 0xb5, 9.0f);
    // forward event B (rec 6): type 0xb4, pos 11.0 (> 10.0 -> first-scan break)
    g_used[6] = true;
    setEv(6, 0xb4, 11.0f);
    // rec 7 stays out of use (terminator).

    impl_initMapTrain();

    // first-scan: lastUsed = rec 5 (event A); ev_exec[0] = its token.
    CHECK(evExec[0] == tok(evRec(5)), "fwd: evExec[0] = lastUsed event A (rec5)");
    // bri-scan from rec 5: rec 5 not reached (9.0 < 10.0), rec 6 reached
    // (11.0 >= 10.0) idx 0 -> bri = cswtch[0] = 1.
    CHECK(initBright[0] == 1, "fwd: initBright[0] = 1");
    CHECK(changeBriCalls == 1, "fwd: one brightness pulse");
    CHECK(changeBriBritrain[0] == 0xBEEF && changeBriCarIdx[0] == 0 &&
              changeBriVal[0] == 1,
          "fwd: changeBriTrain1Frm(britrain,0,1)");
    // carCount = 1 -> cars 1..31 take the "no more cars" path: ev_exec cleared.
    bool allCleared = true;
    for (int i = 1; i < 32; ++i) allCleared = allCleared && (evExec[i] == 0);
    CHECK(allCleared, "fwd: evExec[1..31] cleared");
    // runPos is a LOCAL accumulation (s16, not written back to 0x6ec1f0);
    // observed via the 2-car scenario below instead.
  }

  // -- 4. reverse single-car ------------------------------------------------
  {
    resetScenario();
    stageDirRet = 0; // uVar8 = 1 -> runPos += 2*carPos
    lineDirRet = -1; // dir = -1, stride = -9
    runPos = 10.0f;
    // reverse event A (rec 3): type 0xb5 (f16=0), pos 11.0 (>= 10.0 -> continue)
    g_used[3] = true;
    setEv(3, 0xb5, 11.0f);
    // reverse event B (rec 2): type 0xb4, pos 13.0 (>= 10.0 -> continue)
    g_used[2] = true;
    setEv(2, 0xb4, 13.0f);
    // reverse event C (rec 1): type 0xb4, pos 8.0 (< 10.0 -> first-scan break)
    g_used[1] = true;
    setEv(1, 0xb4, 8.0f);
    // rec 0 stays out of use (terminator).

    impl_initMapTrain();

    // first-scan (dir -1): lastUsed = rec 2 (event B).
    CHECK(evExec[0] == tok(evRec(2)), "rev: evExec[0] = lastUsed event B (rec2)");
    // bri-scan from rec 2 (dir -1): rec 2 not reached (13.0 > 10.0), rec 1
    // reached (8.0 <= 10.0) idx 0 -> bri = cswtch[0] = 1.
    CHECK(initBright[0] == 1, "rev: initBright[0] = 1");
    CHECK(changeBriCalls == 1, "rev: one brightness pulse");
    CHECK(changeBriCarIdx[0] == 0 && changeBriVal[0] == 1, "rev: changeBriTrain1Frm(britrain,0,1)");
    // runPos is a local accumulation (not written back to the global).
  }

  // -- 5. no bri (idx out of range: type 0xb8 -> idx 4) --------------------
  {
    resetScenario();
    stageDirRet = 1;
    lineDirRet = 1;
    runPos = 10.0f;
    // forward event A (rec 5): type 0xb5, pos 9.0 (continue) -> lastUsed = A.
    g_used[5] = true;
    setEv(5, 0xb5, 9.0f);
    // forward event B (rec 6): type 0xb8 (idx 4 > 3), pos 11.0 (reached but no
    // bri): the scan advances past it to the out-of-use rec 7 and stops.
    g_used[6] = true;
    setEv(6, 0xb8, 11.0f);
    // rec 7 out of use (terminator): no runaway.

    impl_initMapTrain();

    CHECK(evExec[0] == tok(evRec(5)), "nobri: evExec[0] = event A (rec5)");
    CHECK(initBright[0] == 0, "nobri: initBright[0] = 0 (no bri)");
    CHECK(changeBriCalls == 1, "nobri: pulse still fires with bri 0");
    CHECK(changeBriVal[0] == 0, "nobri: changeBriTrain1Frm(britrain,0,0)");
  }

  // -- 6. two cars: runPos accumulation (car 1 scans at car 0's runPos) ---
  {
    resetScenario();
    stageDirRet = 1;  // uVar8 = 0 -> runPos -= 2*carPos
    lineDirRet = 1;   // dir = +1
    runPos = 10.0f;
    ts[2] = 2; // carCount = 2 (car0 carPos 1.0, car1 carPos 2.0 from reset)
    // forward events: rec5 pos 9.0, rec6 pos 11.0, rec7 pos 100.0.
    g_used[5] = true;
    setEv(5, 0xb5, 9.0f);
    g_used[6] = true;
    setEv(6, 0xb4, 11.0f);
    g_used[7] = true;
    setEv(7, 0xb4, 100.0f);

    impl_initMapTrain();

    // car 0 (runPos 10.0): first-scan lastUsed = rec5 (9.0 <= 10.0, then
    // rec6 11.0 > 10.0 breaks); bri-scan rec6 reached (11.0 >= 10.0) idx 0
    // -> bri 1. runPos then 10.0 - 2*1.0 = 8.0.
    CHECK(evExec[0] == tok(evRec(5)), "2car: evExec[0] = rec5 (car0)");
    CHECK(initBright[0] == 1, "2car: initBright[0] = 1");
    CHECK(changeBriCalls == 2, "2car: two brightness pulses");
    CHECK(changeBriBritrain[0] == 0xBEEF && changeBriCarIdx[0] == 0 &&
              changeBriVal[0] == 1,
          "2car: changeBri(britrain,0,1)");
    // car 1 (runPos 8.0, carPos 2.0): first-scan rec5 9.0 > 8.0 breaks
    // immediately -> lastUsed = base (rec4); bri-scan base (type 0, not
    // reached) then rec5 9.0 >= 8.0 reached idx 1 -> bri cswtch[1] = 7.
    // If the runPos were NOT accumulated (still 10.0) car1 would get
    // lastUsed = rec5 / bri 1, so this locks the accumulation.
    CHECK(evExec[1] == tok(evRec(4)), "2car: evExec[1] = base rec4 (car1)");
    CHECK(initBright[1] == 7, "2car: initBright[1] = 7 (car1 at runPos 8.0)");
    CHECK(changeBriBritrain[1] == 0xBEEF && changeBriCarIdx[1] == 1 &&
              changeBriVal[1] == 7,
          "2car: changeBri(britrain,1,7)");
    bool allCleared = true;
    for (int i = 2; i < 32; ++i) allCleared = allCleared && (evExec[i] == 0);
    CHECK(allCleared, "2car: evExec[2..31] cleared");
  }

  return failures;
}
