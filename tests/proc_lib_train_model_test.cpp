// Locks the procLibTrainModel (0x1f77cc) port against the disassembly.
//
// procLibTrainModel is the library train-model turntable frame driver (44
// bytes, 0x1f77cc-0x1f77f6; no parameters). It:
//   1. p = getTrainSys(1)  (the trainsys row 1)
//   2. __debugtraindispmove(0, <undef>)  (a debug function)
//   3. count = p[+0x8]  (the frame count)
//   4. if (count <= 0) return
//   5. for (i = 0; i < count; ++i) changeBriTrain1Frm(p[+0x28], i, 1)
//
// Phase 1 drives the happy path (count = 3): the exact call sequence
// (__debugtraindispmove once, then changeBriTrain1Frm 3 times with i=0,1,2
// and britrain = p[+0x28]). Phase 2 is the count=0 negative control (no
// changeBriTrain1Frm calls). Phase 3 is the count=-1 (signed) negative
// control (the ble branch). Phase 4 is the null-pool negative control
// (getTrainSys returns nullptr: no calls). Phase 5 is the unbound-seam
// negative control (seams nulled: no calls).
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "graphics/proc_lib_train_model.h"
using namespace dgf::plm;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// ── The trainsys row 1 fixture (0x2ac bytes; the port reads +0x8 and +0x28) ─
static uint32_t g_trainsys1[0x2ac / 4];

// ── Call log ───────────────────────────────────────────────────────────────
static int g_dbgCalls = 0;
static int g_dbgArg0 = -1, g_dbgArg1 = -1;
static struct { void* britrain; int carIdx; int step; } g_briLog[16];
static int g_briN = 0;

static void* f_getTrainSys(int index) {
  return (index == 1) ? static_cast<void*>(g_trainsys1) : nullptr;
}
static void f_dbg(int a, int b) { ++g_dbgCalls; g_dbgArg0 = a; g_dbgArg1 = b; }
static void f_bri(void* britrain, int carIdx, int step) {
  if (g_briN < 16) {
    g_briLog[g_briN].britrain = britrain;
    g_briLog[g_briN].carIdx = carIdx;
    g_briLog[g_briN].step = step;
  }
  ++g_briN;
}

static void reset() {
  std::memset(g_trainsys1, 0, sizeof(g_trainsys1));
  g_dbgCalls = 0; g_dbgArg0 = -1; g_dbgArg1 = -1;
  g_briN = 0;
  bindGetTrainSys(f_getTrainSys);
  bindDebugTrainDispMove(f_dbg);
  bindChangeBriTrain1Frm(f_bri);
}

int main() {
  // ── Phase 1: the happy path — count = 3 ──────────────────────────────────
  reset();
  g_trainsys1[0x8 / 4] = 3;          // count = 3
  g_trainsys1[0x28 / 4] = 0xDEADBEEF;  // britrain
  impl_procLibTrainModel();
  CHECK(g_dbgCalls == 1, "phase1: __debugtraindispmove called once");
  CHECK(g_dbgArg0 == 0, "phase1: __debugtraindispmove arg0 = 0");
  CHECK(g_briN == 3, "phase1: changeBriTrain1Frm called 3 times (count = 3)");
  CHECK(g_briLog[0].carIdx == 0 && g_briLog[0].step == 1, "phase1: call 0 (carIdx=0, step=1)");
  CHECK(g_briLog[1].carIdx == 1 && g_briLog[1].step == 1, "phase1: call 1 (carIdx=1, step=1)");
  CHECK(g_briLog[2].carIdx == 2 && g_briLog[2].step == 1, "phase1: call 2 (carIdx=2, step=1)");
  CHECK(g_briLog[0].britrain == (void*)0xDEADBEEF, "phase1: britrain = p[+0x28]");

  // ── Phase 2: count = 0 — no changeBriTrain1Frm calls ─────────────────────
  reset();
  g_trainsys1[0x8 / 4] = 0;  // count = 0
  impl_procLibTrainModel();
  CHECK(g_dbgCalls == 1, "phase2: __debugtraindispmove still called");
  CHECK(g_briN == 0, "phase2: count=0 -> no changeBriTrain1Frm calls");

  // ── Phase 3: count = -1 (signed) — no changeBriTrain1Frm calls (ble) ─────
  reset();
  g_trainsys1[0x8 / 4] = 0xFFFFFFFF;  // count = -1 (signed)
  impl_procLibTrainModel();
  CHECK(g_briN == 0, "phase3: count=-1 -> no changeBriTrain1Frm calls (ble)");

  // ── Phase 4: null pool — no calls (hardening) ────────────────────────────
  reset();
  bindGetTrainSys([](int) -> void* { return nullptr; });  // getTrainSys -> null
  impl_procLibTrainModel();
  CHECK(g_dbgCalls == 0, "phase4: null pool -> no __debugtraindispmove");
  CHECK(g_briN == 0, "phase4: null pool -> no changeBriTrain1Frm");

  // ── Phase 5: unbound seams — no calls (the port's wiring) ────────────────
  bindGetTrainSys(nullptr);
  impl_procLibTrainModel();
  CHECK(g_dbgCalls == 0, "phase5: unbound getTrainSys -> no calls");

  if (failures == 0) std::printf("proc_lib_train_model_test: all checks passed\n");
  return failures;
}
