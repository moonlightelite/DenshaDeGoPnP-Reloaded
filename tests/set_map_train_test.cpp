// Locks the setMapTrain (0x1ece65) port against the disassembly.
// Covers the per-frame map-train driver:
// - null mTrainAddr: early return (0x1ece7e cbz), no state touched.
// - speed latch: checkSReplay()==0 -> speed = absf(_RunMove) into +0x10
//   (0x1ecf2c-0x1ecf3e); non-replay does NOT touch speed.
// - route latch: route0RouteID = _RunRoutePos[0], route0Dist = raw word
//   _RunRoutePos[1] (0x1ece8a-0x1ece90).
// - onoffFlg latch + onRilTrain via the ViewType=4 path (0x1ecf10-0x1ecf28).
// - the per-car walk: forward (runDir>0) fires setBriTrainRgbA when
//   pos < (runPos - f12); reverse (runDir<0) when (f12 + runPos) < pos;
//   f12 = (type==0xb7)?carPos:0; the event slot advances by runDir*36 only
//   when the bri condition holds; runPos += / -= 2*carPos (actual carPos).
//
// The deref'd fixtures (ts via rt->trainSysPtr, carArray via ts->+0x298, the
// car structs via carArray[+0x40], the events via the ev_exec tokens) are
// 32-bit pointer tokens in the original; on a 64-bit PIE host their
// lower-32-bit values are only valid addresses when the objects live below
// 4GB, so the data block lives in a MAP_32BIT region (the landed
// cursor2_move_test / disptrain_test idiom).
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <sys/mman.h>
#include "map_32bit_compat.h"

#include "graphics/set_map_train.h"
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

// -- seam recorders ----------------------------------------------------------
static int mainMapModeRet = 5;
static int mainMapModeCalls = 0;
static int recMainMapMode(int mode) {
  (void)mode;
  mainMapModeCalls++;
  return mainMapModeRet;
}
static int checkSReplayRet = 0;
static int recCheckSReplay() { return checkSReplayRet; }
static int gameModeRet = 0;
static int recGetGameMode() { return gameModeRet; }
static int onCalls = 0;
static int offCalls = 0;
static void recOn(gfx::RilTrain* rt) {
  (void)rt;
  onCalls++;
}
static void recOff(gfx::RilTrain* rt) {
  (void)rt;
  offCalls++;
}
static bool recCheckUse(int grp, const void* tag) { return grp == 2 && tag != nullptr; }
static int briCalls = 0;
static uint32_t briBritrain[4] = {};
static int briCarIdx[4] = {};
static int briVal[4] = {};
static void recBri(void* britrain, int carIdx, int bri) {
  const int i = briCalls;
  if (i < 4) {
    briBritrain[i] = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(britrain));
    briCarIdx[i] = carIdx;
    briVal[i] = bri;
  }
  briCalls++;
}

// -- MAP_32BIT fixtures ------------------------------------------------------
static constexpr uintptr_t REGION   = 0x1000;
static constexpr uintptr_t OFF_TS   = 0x0000; // 256 words
static constexpr uintptr_t OFF_CARRAY = 0x0400; //  64 words
static constexpr uintptr_t OFF_CAR0 = 0x0500; //  32 words
static constexpr uintptr_t OFF_CAR1 = 0x0580; //  32 words
static constexpr uintptr_t OFF_E0   = 0x0600; //  32 words
static constexpr uintptr_t OFF_E1   = 0x0680; //  32 words
static constexpr uintptr_t OFF_EVEXEC = 0x0700; //  32 words

static int32_t* ts;
static int32_t* carArray;
static int32_t* car0;
static int32_t* car1;
static int32_t* E0;
static int32_t* E1;
static int32_t* evExec;
static uint8_t* g_lo = nullptr;

// -- plain-value fixtures (real pointers, no token round-trip) --------------
static gfx::RilTrain rt; // the _riltrain (accessed via p_mTrainAddr)
static int32_t cswtch[4] = {1, 7, 2, 9};
static float runMove = 3.5f;
static int32_t runRoutePos[2] = {123, static_cast<int32_t>(floatBits(4.5f))};
static int32_t onoffFlg = 0;
static int32_t viewType = 4;
static float runPos = 10.0f;
static int32_t runDir = 1;
static gfx::RilTrain* mTrainAddrPtr = &rt;

static void layout(uint8_t* lo) {
  ts = reinterpret_cast<int32_t*>(lo + OFF_TS);
  carArray = reinterpret_cast<int32_t*>(lo + OFF_CARRAY);
  car0 = reinterpret_cast<int32_t*>(lo + OFF_CAR0);
  car1 = reinterpret_cast<int32_t*>(lo + OFF_CAR1);
  E0 = reinterpret_cast<int32_t*>(lo + OFF_E0);
  E1 = reinterpret_cast<int32_t*>(lo + OFF_E1);
  evExec = reinterpret_cast<int32_t*>(lo + OFF_EVEXEC);
}

static void resetScenario() {
  std::memset(&rt, 0, sizeof(rt));
  std::memset(g_lo, 0, REGION);
  mainMapModeRet = 6;
  mainMapModeCalls = 0;
  checkSReplayRet = 0;
  gameModeRet = 0;
  onCalls = 0;
  offCalls = 0;
  briCalls = 0;
  onoffFlg = 0;
  viewType = 4;
  runPos = 10.0f;
  runDir = 1;
  runMove = 3.5f;
  runRoutePos[0] = 123;
  runRoutePos[1] = static_cast<int32_t>(floatBits(4.5f));

  namespace st = setmaptrain_detail;
  st::s_setMainMapMode = recMainMapMode;
  st::s_checkSReplay = recCheckSReplay;
  st::s_getGameMode = recGetGameMode;
  st::s_onRilTrain = recOn;
  st::s_offRilTrain = recOff;
  st::s_checkEventListUse = recCheckUse;
  st::s_setBriTrainRgbA = recBri;
  st::p_mTrainAddr = &mTrainAddrPtr;
  st::p_onoffFlg = &onoffFlg;
  st::p_runRoutePos = runRoutePos;
  st::p_runMove = &runMove;
  st::p_gameCondition = nullptr;
  st::p_viewType = &viewType;
  st::p_runPos = &runPos;
  st::p_runDir = &runDir;
  st::p_evExec = evExec;
  st::p_cswtch = cswtch;

  // default trainsys: 2 cars, britrain 0xBEEF, carArray -> car0/car1.
  ts[2] = 2;
  ts[10] = 0xBEEF;
  ts[166] = tok(carArray);
  carArray[16] = tok(car0);
  carArray[26] = tok(car1);
  car0[8] = static_cast<int32_t>(floatBits(1.0f));
  car1[8] = static_cast<int32_t>(floatBits(2.0f));
  evExec[0] = tok(E0);
  evExec[1] = tok(E1);
  rt.trainSysPtr = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(ts));
  mTrainAddrPtr = &rt; // restore (a scenario may have nulled it)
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

  // -- 1. null mTrainAddr: early return ------------------------------------
  {
    resetScenario();
    mTrainAddrPtr = nullptr;
    const float speedBefore = rt.speed;
    impl_setMapTrain();
    CHECK(rt.speed == speedBefore, "null mTrain: speed untouched");
    CHECK(briCalls == 0, "null mTrain: no bri");
    CHECK(onoffFlg == 0, "null mTrain: onoffFlg untouched");
    CHECK(mainMapModeCalls == 1, "null mTrain: setMainMapMode called once");
  }

  // -- 2. forward scenario -------------------------------------------------
  {
    resetScenario();
    // car 0: E0 type 0xb5 (idx 1), pos 9.0 < runPos 10.0 - 0 -> bri CSWTCH[1]=7.
    E0[2] = 0xb5;
    E0[6] = static_cast<int32_t>(floatBits(9.0f));
    // car 1: E1 type 0xb7 (f12=carPos=2.0), pos 5.0 < (8.0 - 2.0)=6.0 -> bri CSWTCH[3]=9.
    E1[2] = 0xb7;
    E1[6] = static_cast<int32_t>(floatBits(5.0f));

    impl_setMapTrain();
    CHECK(mainMapModeCalls == 2, "fwd: setMainMapMode twice");
    CHECK(rt.speed == 3.5f, "fwd: speed = fabs(3.5)");
    CHECK(rt.route0RouteID == 123, "fwd: route0RouteID latched");
    CHECK(rt.route0Dist == 4.5f, "fwd: route0Dist latched");
    CHECK(onCalls == 1, "fwd: onRilTrain once (ViewType 4)");
    CHECK(offCalls == 0, "fwd: no offRilTrain");
    CHECK(onoffFlg == 1, "fwd: onoffFlg latched to 1");
    CHECK(briCalls == 2, "fwd: two bri pulses");
    CHECK(briBritrain[0] == 0xBEEF && briCarIdx[0] == 0 && briVal[0] == 7,
          "fwd: bri(britrain,0,7)");
    CHECK(briBritrain[1] == 0xBEEF && briCarIdx[1] == 1 && briVal[1] == 9,
          "fwd: bri(britrain,1,9)");
    CHECK(evExec[0] == tok(E0) + 36, "fwd: evExec[0] advanced by +36");
    CHECK(evExec[1] == tok(E1) + 36, "fwd: evExec[1] advanced by +36");
  }

  // -- 3. reverse scenario -------------------------------------------------
  {
    resetScenario();
    runDir = -1;
    runPos = 10.0f;
    // car 0: E0 type 0xb5 (f12=0), (0 + 10.0)=10.0 < pos 11.0 -> bri CSWTCH[1]=7.
    E0[2] = 0xb5;
    E0[6] = static_cast<int32_t>(floatBits(11.0f));
    // car 1: E1 type 0xb7 (f12=2.0), (2.0 + 12.0)=14.0 < pos 15.0 -> bri CSWTCH[3]=9.
    E1[2] = 0xb7;
    E1[6] = static_cast<int32_t>(floatBits(15.0f));

    impl_setMapTrain();

    CHECK(briCalls == 2, "rev: two bri pulses");
    CHECK(briCarIdx[0] == 0 && briVal[0] == 7, "rev: bri(britrain,0,7)");
    CHECK(briCarIdx[1] == 1 && briVal[1] == 9, "rev: bri(britrain,1,9)");
    CHECK(evExec[0] == tok(E0) - 36, "rev: evExec[0] advanced by -36");
    CHECK(evExec[1] == tok(E1) - 36, "rev: evExec[1] advanced by -36");
  }

  // -- 4. no-bri (idx out of range: type 0xb8 -> idx 4) --------------------
  {
    resetScenario();
    // E0 type 0xb8 (idx 4 > 3): pos 9.0 < 10.0 so the advance fires but no bri.
    E0[2] = 0xb8;
    E0[6] = static_cast<int32_t>(floatBits(9.0f));
    // E1 type 0xb4 (idx 0), pos 5.0 < 8.0 - 0 -> bri CSWTCH[0]=1.
    E1[2] = 0xb4;
    E1[6] = static_cast<int32_t>(floatBits(5.0f));

    impl_setMapTrain();

    CHECK(briCalls == 1, "nobri: only one bri pulse (car 1)");
    CHECK(briCarIdx[0] == 1 && briVal[0] == 1, "nobri: bri(britrain,1,1)");
    CHECK(evExec[0] == tok(E0) + 36, "nobri: evExec[0] still advanced (no bri)");
    CHECK(evExec[1] == tok(E1) + 36, "nobri: evExec[1] advanced");
  }

  // -- 5. checkSReplay != 0: speed NOT latched -----------------------------
  {
    resetScenario();
    checkSReplayRet = 1;
    const float speedInit = 42.0f;
    rt.speed = speedInit;
    // make both events NOT fire so only the speed latch is under test.
    E0[2] = 0xb4;
    E0[6] = static_cast<int32_t>(floatBits(100.0f)); // 100 > 10 -> no bri
    E1[2] = 0xb4;
    E1[6] = static_cast<int32_t>(floatBits(100.0f)); // no bri
    impl_setMapTrain();
    CHECK(rt.speed == speedInit, "sreplay: speed NOT latched (replay)");
    CHECK(briCalls == 0, "sreplay: no bri");
  }

  // -- 6. iVar4 == 8: early return (route+speed latched, no walk) ---------
  {
    resetScenario();
    mainMapModeRet = 8;
    rt.speed = 77.0f;
    impl_setMapTrain();
    // 0x1ece8a-0x1ece90 + 0x1ecf2c-0x1ecf3e run BEFORE the iVar4==8 check
    // (0x1ece9a-0x1ece9c), so route and speed are latched, then it returns
    // before the second setMainMapMode / ViewType / walk.
    CHECK(rt.speed == 3.5f, "mapmode8: speed latched (before early return)");
    CHECK(rt.route0RouteID == 123, "mapmode8: route0RouteID latched");
    CHECK(rt.route0Dist == 4.5f, "mapmode8: route0Dist latched");
    CHECK(mainMapModeCalls == 1, "mapmode8: setMainMapMode once (early return)");
    CHECK(briCalls == 0, "mapmode8: no bri");
    CHECK(onoffFlg == 0, "mapmode8: onoffFlg untouched (ViewType skipped)");
  }

  // -- 7. map-mode reset (uVar6=5 in mask 0x31, onoffFlg 0 -> 0) -----------
  {
    resetScenario();
    mainMapModeRet = 5; // (1 << 5) & 0x31 = 0x20 != 0 -> reset branch
    onoffFlg = 0;
    impl_setMapTrain();
    // 0x1ecec0-0x1ecee0: uVar6<=5 && ((1<<uVar6)&0x31)!=0 -> onoff!=1,
    // onoffFlg = 0, return (no offRilTrain, no onRilTrain, no walk).
    CHECK(mainMapModeCalls == 2, "mapreset: setMainMapMode twice");
    CHECK(rt.speed == 3.5f, "mapreset: speed latched (before reset)");
    CHECK(rt.route0RouteID == 123, "mapreset: route latched");
    CHECK(onoffFlg == 0, "mapreset: onoffFlg held to 0");
    CHECK(onCalls == 0, "mapreset: no onRilTrain");
    CHECK(offCalls == 0, "mapreset: no offRilTrain");
    CHECK(briCalls == 0, "mapreset: no bri");
  }

  // -- 8. map-mode reset (uVar6=5, onoffFlg 1 -> offRilTrain, 0) -----------
  {
    resetScenario();
    mainMapModeRet = 5;
    onoffFlg = 1;
    impl_setMapTrain();
    // 0x1eceda beq 0x1ed078: onoff==1 -> offRilTrain(rt), onoffFlg = 0,
    // return (no onRilTrain, no walk).
    CHECK(mainMapModeCalls == 2, "mapresetoff: setMainMapMode twice");
    CHECK(onoffFlg == 0, "mapresetoff: onoffFlg cleared to 0");
    CHECK(offCalls == 1, "mapresetoff: offRilTrain once");
    CHECK(onCalls == 0, "mapresetoff: no onRilTrain");
    CHECK(briCalls == 0, "mapresetoff: no bri");
  }

  return failures;
}
