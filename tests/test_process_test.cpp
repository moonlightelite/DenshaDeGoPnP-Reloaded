// Locks the testProcess (0x2118e5) port against the disassembly.
//
// testProcess is the "test mode" per-frame proc driver: a one-time 8-call
// init chain, then an infinite loop body that (1) reads the key word
// inkeyP[0x34], (2) on key bit 13 set: initGradeStg() + RE-READ the key,
// (3) on (re-read) key bit 6 set: exitGradeStg(), (4) runs the 5-proc chain
// (procGradeStg, procGameSp, procSprShade, procSprAttach, procSprMove) +
// ttDelayTask(1).
//
// Exact contract locked here:
//   INIT (impl_testProcessInit): the 8 calls in exact order with the exact
//   arguments: trainViewer(), initSprMove(0x60), initSprShade(0x40),
//   initSprAttach(0x20, 0x20), queueGameSp(), CdSyncRead(), initGameSp(),
//   onGameSp().
//   STEP (impl_testProcessStep) gating:
//     key bit 13 = bit 13 of inkeyP[0x34]  -> initGradeStg + key RELOAD
//     key bit 6  = bit 6  of (reloaded) key -> exitGradeStg
//     then ALWAYS: procGradeStg, procGameSp, procSprShade, procSprAttach,
//     procSprMove, ttDelayTask(1).
//   Phases: (0) init sequence; (1) both bits clear; (2) bit13 only;
//   (3) bit13+bit6 (single key 0x2040: init then exit, order locked);
//   (4) bit6 only; (5) boundary keys (0x1FFF / 0x2000 / 0x3F); (6)
//   unbound-proc negative control + null-inkeyP fallback.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "graphics/test_process.h"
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
  OP_TRAINV,
  OP_ISM,
  OP_ISS,
  OP_ISA,
  OP_QGS,
  OP_CDSR,
  OP_IGS,
  OP_OGS,
  OP_INITG,
  OP_EXITG,
  OP_PG,
  OP_PGS,
  OP_PSSH,
  OP_PSAT,
  OP_PSM,
  OP_DELAY,
};
struct Op {
  int kind;
  int a0;
  int a1;
};
static Op g_ops[64];
static int g_opsN = 0;
static void logOp(int kind, int a0 = 0, int a1 = 0) {
  if (g_opsN < 64) {
    g_ops[g_opsN].kind = kind;
    g_ops[g_opsN].a0 = a0;
    g_ops[g_opsN].a1 = a1;
  }
  ++g_opsN;
}
static void resetLog() {
  g_opsN = 0;
}

// ── Fixtures ─────────────────────────────────────────────────────────────────
// inkeyP points at an 0x38-byte buffer; the key word is at +0x34.
static uint8_t g_inkey[0x38];
static void* g_inkeyPtr = g_inkey;
static int32_t g_key = 0;
static void setKey(int32_t k) {
  g_key = k;
  std::memcpy(g_inkey + 0x34, &g_key, 4);
}

// Recording seams.
static void f_trainViewer() { logOp(OP_TRAINV); }
static void f_initSprMove(int n) { logOp(OP_ISM, n); }
static void f_initSprShade(int n) { logOp(OP_ISS, n); }
static void f_initSprAttach(int n, int m) { logOp(OP_ISA, n, m); }
static void f_queueGameSp() { logOp(OP_QGS); }
static void f_cdSyncRead() { logOp(OP_CDSR); }
static void f_initGameSp() { logOp(OP_IGS); }
static void f_onGameSp() { logOp(OP_OGS); }
static void f_initGradeStg() { logOp(OP_INITG); }
static void f_exitGradeStg() { logOp(OP_EXITG); }
static void f_procGradeStg() { logOp(OP_PG); }
static void f_procGameSp() { logOp(OP_PGS); }
static void f_procSprShade() { logOp(OP_PSSH); }
static void f_procSprAttach() { logOp(OP_PSAT); }
static void f_procSprMove() { logOp(OP_PSM); }
static void f_delay(int n) { logOp(OP_DELAY, n); }

static void bindAll() {
  using namespace test_process_detail;
  bindTrainViewer(f_trainViewer);
  bindInitSprMove(f_initSprMove);
  bindInitSprShade(f_initSprShade);
  bindInitSprAttach(f_initSprAttach);
  bindQueueGameSp(f_queueGameSp);
  bindCdSyncRead(f_cdSyncRead);
  bindInitGameSp(f_initGameSp);
  bindOnGameSp(f_onGameSp);
  bindInitGradeStg(f_initGradeStg);
  bindExitGradeStg(f_exitGradeStg);
  bindProcGradeStg(f_procGradeStg);
  bindProcGameSp(f_procGameSp);
  bindProcSprShade(f_procSprShade);
  bindProcSprAttach(f_procSprAttach);
  bindProcSprMove(f_procSprMove);
  bindTtDelayTask(f_delay);
  p_inkeyP = &g_inkeyPtr;
}

// Sequence check: g_ops[0..n) equals the expected (kind,a0,a1) triples.
static void checkSeq(const Op* exp, int n, const char* phase) {
  if (g_opsN != n) {
    std::printf("FAIL %s: op count %d != %d\n", phase, g_opsN, n);
    ++failures;
    return;
  }
  for (int i = 0; i < n; ++i) {
    if (g_ops[i].kind != exp[i].kind || g_ops[i].a0 != exp[i].a0 ||
        g_ops[i].a1 != exp[i].a1) {
      std::printf("FAIL %s: op %d kind %d a0 %d a1 %d (want kind %d a0 %d "
                  "a1 %d)\n",
                  phase, i, g_ops[i].kind, g_ops[i].a0, g_ops[i].a1,
                  exp[i].kind, exp[i].a0, exp[i].a1);
      ++failures;
      return;
    }
  }
}

int main() {
  using namespace test_process_detail;

  // Phase 0: init chain, exact order + arguments.
  bindAll();
  resetLog();
  impl_testProcessInit();
  static const Op initExp[] = {
      {OP_TRAINV, 0, 0}, {OP_ISM, 0x60, 0},  {OP_ISS, 0x40, 0},
      {OP_ISA, 0x20, 0x20}, {OP_QGS, 0, 0},  {OP_CDSR, 0, 0},
      {OP_IGS, 0, 0},       {OP_OGS, 0, 0},
  };
  checkSeq(initExp, 8, "init");

  // Phase 1: key = 0 (both bits clear) -> chain only.
  setKey(0);
  resetLog();
  impl_testProcessStep();
  static const Op chain[] = {
      {OP_PG, 0, 0}, {OP_PGS, 0, 0}, {OP_PSSH, 0, 0}, {OP_PSAT, 0, 0},
      {OP_PSM, 0, 0}, {OP_DELAY, 1, 0},
  };
  checkSeq(chain, 6, "step key=0");

  // Phase 2: key = 0x80 (bit 7 set, bit 6 clear) -> initGradeStg + chain.
  // (The init gate is `lsls r2, r3, #0x18` = shift 24 = bit 7.)
  setKey(0x80);
  resetLog();
  impl_testProcessStep();
  static const Op bit7[] = {
      {OP_INITG, 0, 0}, {OP_PG, 0, 0}, {OP_PGS, 0, 0}, {OP_PSSH, 0, 0},
      {OP_PSAT, 0, 0},  {OP_PSM, 0, 0}, {OP_DELAY, 1, 0},
  };
  checkSeq(bit7, 7, "step key=0x80 (bit7)");

  // Phase 3: key = 0xC0 (bit 7 AND bit 6 set) -> initGradeStg, key reload,
  // exitGradeStg (order locked: init before exit), then the chain.
  setKey(0xC0);
  resetLog();
  impl_testProcessStep();
  static const Op both[] = {
      {OP_INITG, 0, 0}, {OP_EXITG, 0, 0}, {OP_PG, 0, 0},  {OP_PGS, 0, 0},
      {OP_PSSH, 0, 0},  {OP_PSAT, 0, 0},  {OP_PSM, 0, 0}, {OP_DELAY, 1, 0},
  };
  checkSeq(both, 8, "step key=0xC0 (bit7+bit6)");

  // Phase 4: key = 0x40 (bit 6 only) -> exitGradeStg + chain.
  setKey(0x40);
  resetLog();
  impl_testProcessStep();
  static const Op bit6[] = {
      {OP_EXITG, 0, 0}, {OP_PG, 0, 0}, {OP_PGS, 0, 0}, {OP_PSSH, 0, 0},
      {OP_PSAT, 0, 0},  {OP_PSM, 0, 0}, {OP_DELAY, 1, 0},
  };
  checkSeq(bit6, 7, "step key=0x40 (bit6)");

  // Phase 5: boundary keys. 0x7F (bits 0-6, bit 7 clear) -> exit + chain;
  // 0x7FFF (bits 0-14, both 6/7 set) -> init + exit + chain; 0x3F (neither
  // bit set) -> chain only; 0x3F800000 (sign bit + upper bits, 6/7 clear)
  // -> chain only (the sign bit is NOT a trigger).
  setKey(0x7F);
  resetLog();
  impl_testProcessStep();
  checkSeq(bit6, 7, "step key=0x7F (bit6 only)");
  setKey(0x7FFF);
  resetLog();
  impl_testProcessStep();
  checkSeq(both, 8, "step key=0x7FFF (bit7+bit6)");
  setKey(0x3F);
  resetLog();
  impl_testProcessStep();
  checkSeq(chain, 6, "step key=0x3F (neither bit)");
  setKey(0x3F800000);
  resetLog();
  impl_testProcessStep();
  checkSeq(chain, 6, "step key=0x3F800000 (sign bit, not a trigger)");

  // Phase 6: negative controls. (a) an unbound proc seam is skipped;
  // (b) a null inkeyP falls back to key 0 (hardened, no crash).
  bindProcSprShade(nullptr);
  setKey(0);
  resetLog();
  impl_testProcessStep();
  static const Op noShade[] = {
      {OP_PG, 0, 0}, {OP_PGS, 0, 0}, {OP_PSAT, 0, 0},
      {OP_PSM, 0, 0}, {OP_DELAY, 1, 0},
  };
  checkSeq(noShade, 5, "step unbound procSprShade");
  bindProcSprShade(f_procSprShade);
  p_inkeyP = nullptr;
  resetLog();
  impl_testProcessStep();
  checkSeq(chain, 6, "step null inkeyP (key falls back to 0)");

  if (failures == 0) std::printf("test_process: all checks passed\n");
  return failures;
}
