// Locks the setOuterView (0x1dd89d) port against the disassembly.
//
// setOuterView is the per-frame outer-view (scripted camera macro) driver
// (145 instructions, 0x1dd89c-0x1dda95, literal pool 0x1dda96+). It advances
// the current macro segment (ViewMacroID) across route-position segment
// boundaries and applies the current segment's camera keyframe via ViewComSet
// (the sibling port) + SetRendPowDist(250.0f). The camera keyframe applier is
// a SEAM here (s_viewComSet), so this test locks setOuterView's control flow,
// the exact ViewComSet arguments it produces per path, the SetRendPowDist
// calls, and the block field updates (ViewMacroID, ViewMacroMul, AreaPos).
//
// Paths locked:
//   1.  guard: ViewMacroList (block+0xc4) == 0 -> return, no calls
//   2.  increment: ViewMacroID += 1, SetRendPowDist(250.0f),
//         ViewComSet(cmds[ci], m.routeID, &m.routeID, &m.dist, m.dist,
//         m.distEnd)  [e = RAW distEnd, in s1]; loop back
//   3.  apply_current (tail): ViewComSet(cmds[ci], m.routeID, arg, &arg.dist,
//         m.dist, m.distEnd)  [e = RAW distEnd]; return
//   4.  decrement: ViewMacroID = max(ViewMacroID-1,0), ViewComSet (RAW
//         distEnd), SetRendPowDist(250.0f); then re-read block+0x30 and go to
//         macro_advance
//   5.  no-change: staged (routeID,dist) == arg -> fVar1 = 0.0f, no RilGet
//   6.  increment cmdIndex<0 -> fall back to macro[0]'s cmdIndex
//
// The ViewComSet/SetRendPowDist/RilGet seams are spies that record the exact
// args; expected values are hand-derived from the disassembly's register flow.
//
// The block's pointer words (w48 ViewCommandList, w49 ViewMacroList) are
// 32-bit in the original; on x86-64 PIE statics land above 4GB, so the
// macro + command fixtures are allocated in a MAP_32BIT region (below 4GB)
// and stored as their truncated 32-bit values (see tests/cursor2_move_test).
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/mman.h>
#include "map_32bit_compat.h"

#include "graphics/set_outer_view.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// ── VIEW_CTR_MACRO record (48 bytes) ─────────────────────────────────────────
struct Macro {
  int16_t pad;       // +0x00
  int16_t cmdIndex;  // +0x02
  float distEnd;     // +0x04
  int32_t routeID;   // +0x08
  float dist;        // +0x0c
  char rest[0x20];   // +0x10..0x2f (0x30 total)
};
static_assert(sizeof(Macro) == 0x30, "Macro must be 48 bytes");

// ── ROUTE_POS arg (int32 routeID + float dist, adjacent) ─────────────────────
struct RoutePos {
  int32_t routeID;  // +0x00
  float dist;       // +0x04
};
#if defined(__x86_64__) || defined(__aarch64__)
static_assert(sizeof(RoutePos) == 8, "ROUTE_POS is 8 bytes");
#endif

// ── Spies ────────────────────────────────────────────────────────────────────
struct VCS {
  void* cmd;
  int32_t a;
  int32_t bInt;  // *b
  float cFloat;  // *c
  float d;
  float e;
};
static VCS g_vcs[16];
static int g_vcsN = 0;
static float g_rpdVal = 0;
static int g_rpdN = 0;
static float g_rilVal = 0;
static int g_rilN = 0;

static void f_vcs(void* cmd, int32_t a, const int32_t* b, const float* c,
                  float d, float e) {
  if (g_vcsN < 16) g_vcs[g_vcsN] = {cmd, a, *b, *c, d, e};
  ++g_vcsN;
}
static void f_rpd(float v) {
  ++g_rpdN;
  g_rpdVal = v;
}
static float f_ril(const void*, const void*) {
  ++g_rilN;
  return g_rilVal;
}
static float f_abs(float x) { return x < 0 ? -x : x; }

// ── Fixtures ─────────────────────────────────────────────────────────────────
static uint32_t g_blk[51];  // 0x6d5748 (words 0..50)
static int32_t g_runDir = 1;
static Macro* g_macros = nullptr;  // MAP_32BIT
static float* g_cmdBuf = nullptr;  // MAP_32BIT
static RoutePos g_arg;

static void bindAll() {
  namespace d = set_outer_view_detail;
  namespace v = viewcom_set_detail;
  v::bindBlock(g_blk);
  v::bindRunDir(&g_runDir);
  v::bindAbsf(f_abs);
  v::bindRilGetRoutePosDistForword(f_ril);
  d::bindViewComSet(f_vcs);
  d::bindSetRendPowDist(f_rpd);
}

static void resetCounters() {
  for (int i = 0; i < 16; ++i) g_vcs[i] = {nullptr, 0, 0, 0, 0, 0};
  g_vcsN = 0;
  g_rpdN = 0;
  g_rpdVal = 0;
  g_rilN = 0;
}

static void setBlock(int w0, float w1, float tto, int viewMacroID) {
  namespace v = viewcom_set_detail;
  for (int i = 0; i < 51; ++i) g_blk[i] = 0;
  v::blkI(g_blk, 0) = w0;  // staged routeID
  v::blkF(g_blk, 1) = w1;  // staged dist
  v::blkF(g_blk, 13) = tto;   // TrainTopOffset
  v::blkF(g_blk, 14) = 0.0f;  // ViewMacroMul
  // 32-bit pointer words (truncated; fixtures are below 4GB).
  v::blkI(g_blk, 48) =
      static_cast<int32_t>(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(
          g_cmdBuf)));   // ViewCommandList
  v::blkI(g_blk, 49) =
      static_cast<int32_t>(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(
          g_macros)));   // ViewMacroList
  v::blkI(g_blk, 50) = viewMacroID;  // ViewMacroID
}

int main() {
  namespace v = viewcom_set_detail;
  bindAll();

  // Allocate the macro + command fixtures in the low 4GB (the block's pointer
  // words are 32-bit; PIE statics land above 4GB on x86-64).
  void* lo = mmap(nullptr, 0x2000, PROT_READ | PROT_WRITE,
                  MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
  if (lo == MAP_FAILED) {
    std::printf("FAIL: MAP_32BIT mapping unavailable\n");
    return 1;
  }
  g_macros = reinterpret_cast<Macro*>(lo);
  g_cmdBuf = reinterpret_cast<float*>(static_cast<char*>(lo) + 0x1000);
  for (int i = 0; i < 4; ++i) g_macros[i] = {0, 0, 0.0f, 0, 0.0f, {0}};

  auto cmd = [&](int k) -> void* { return g_cmdBuf + k * 24; };

  // Phase 1: increment then apply_current (the main happy path).
  //   arg=(5,150), staged=(0,0), TTO=0, ViewMacroID=0, ril=150.
  //   iter1: areaPos=150, macros[0].distEnd=100 (100>150? no) -> increment
  //          (w50=1, rpd 250, VCS(cmds[1],5,&5,&100,100,200 [raw])), loop.
  //   iter2: areaPos=150, macros[1].distEnd=200 (200>150? yes) -> apply_current
  //          (VCS(cmds[1],5,&argRt,&argDist,100,200 [RAW distEnd])) return.
  {
    resetCounters();
    g_rilVal = 150.0f;
    g_arg.routeID = 5;
    g_arg.dist = 150.0f;
    g_runDir = 1;
    g_macros[0] = {0, 0, 100.0f, 5, 10.0f, {0}};
    g_macros[1] = {0, 1, 200.0f, 5, 100.0f, {0}};
    setBlock(0, 0.0f, 0.0f, 0);
    impl_setOuterView(&g_arg);
    CHECK(g_rilN == 2, "P1: RilGet each iteration");
    CHECK(g_rpdN == 1 && g_rpdVal == 250.0f, "P1: one SetRendPowDist(250)");
    CHECK(g_vcsN == 2, "P1: two ViewComSet calls");
    CHECK(g_vcs[0].cmd == cmd(1), "P1: inc cmd = cmds[1]");
    CHECK(g_vcs[0].a == 5 && g_vcs[0].bInt == 5, "P1: inc a/b = 5");
    CHECK(g_vcs[0].cFloat == 100.0f && g_vcs[0].d == 100.0f, "P1: inc c/d");
    CHECK(g_vcs[0].e == 200.0f, "P1: inc e = RAW distEnd");
    CHECK(g_vcs[1].cmd == cmd(1), "P1: apply cmd = cmds[1]");
    CHECK(g_vcs[1].a == 5 && g_vcs[1].bInt == 5, "P1: apply a/b");
    CHECK(g_vcs[1].cFloat == 150.0f, "P1: apply c = &arg.dist");
    CHECK(g_vcs[1].d == 100.0f, "P1: apply d = m.dist");
    CHECK(g_vcs[1].e == 200.0f, "P1: apply e = RAW distEnd");
    CHECK(v::blkI(g_blk, 50) == 1, "P1: ViewMacroID = 1");
    CHECK(v::blkF(g_blk, 14) == 200.0f * 0.01f, "P1: ViewMacroMul");
    CHECK(v::blkF(g_blk, 12) == 150.0f, "P1: AreaPos");
  }

  // Phase 2: decrement then apply_current.
  //   arg=(5,100), staged=(0,0), TTO=200, ViewMacroID=2, ril=100.
  //   iter1: areaPos=100-200=-100 -> decrement (w50=1, VCS(cmds[1],5,&5,&50,
  //          50,100 [raw]), rpd 250). macro_advance: re-read w12=-100,
  //          macros[1].distEnd=100 (100>-100? yes) -> apply_current
  //          (VCS(cmds[1],5,&argRt,&argDist,50,100 [RAW])) return.
  {
    resetCounters();
    g_rilVal = 100.0f;
    g_arg.routeID = 5;
    g_arg.dist = 100.0f;
    g_runDir = 1;
    g_macros[0] = {0, 0, 50.0f, 5, 5.0f, {0}};
    g_macros[1] = {0, 1, 100.0f, 5, 50.0f, {0}};
    g_macros[2] = {0, 2, 200.0f, 5, 100.0f, {0}};
    setBlock(0, 0.0f, 200.0f, 2);
    impl_setOuterView(&g_arg);
    CHECK(g_rpdN == 1 && g_rpdVal == 250.0f, "P2: one SetRendPowDist");
    CHECK(g_vcsN == 2, "P2: two ViewComSet calls");
    CHECK(g_vcs[0].cmd == cmd(1), "P2: dec cmd = cmds[1]");
    CHECK(g_vcs[0].cFloat == 50.0f && g_vcs[0].d == 50.0f, "P2: dec c/d");
    CHECK(g_vcs[0].e == 100.0f, "P2: dec e = RAW distEnd");
    CHECK(g_vcs[1].cFloat == 100.0f, "P2: apply c = &arg.dist");
    CHECK(g_vcs[1].d == 50.0f, "P2: apply d = m.dist");
    CHECK(g_vcs[1].e == 100.0f, "P2: apply e = RAW distEnd");
    CHECK(v::blkI(g_blk, 50) == 1, "P2: ViewMacroID = 1 (clamped from 2)");
    CHECK(v::blkF(g_blk, 14) == 100.0f * 0.01f, "P2: ViewMacroMul");
  }

  // Phase 3: guard (ViewMacroList == 0) -> early return, no calls.
  {
    resetCounters();
    g_arg.routeID = 5;
    g_arg.dist = 100.0f;
    setBlock(0, 0.0f, 0.0f, 0);
    v::blkI(g_blk, 49) = 0;  // ViewMacroList = 0
    impl_setOuterView(&g_arg);
    CHECK(g_vcsN == 0, "P3: no ViewComSet");
    CHECK(g_rpdN == 0, "P3: no SetRendPowDist");
    CHECK(g_rilN == 0, "P3: no RilGet");
  }

  // Phase 4: no-change path (staged == arg) -> fVar1 = 0.0f, no RilGet.
  //   arg=(5,100), staged=(5,100), TTO=0, ViewMacroID=1, macros[1].distEnd=50.
  //   areaPos=0-0=0. macro_advance: macros[1].distEnd=50 (50>0? yes) ->
  //   apply_current (VCS(cmds[1],5,&argRt,&argDist,50,50 [RAW])) return.
  {
    resetCounters();
    g_rilVal = 999.0f;  // must NOT be called
    g_arg.routeID = 5;
    g_arg.dist = 100.0f;
    g_runDir = 1;
    g_macros[1] = {0, 1, 50.0f, 5, 50.0f, {0}};
    setBlock(5, 100.0f, 0.0f, 1);
    impl_setOuterView(&g_arg);
    CHECK(g_rilN == 0, "P4: no RilGet on no-change path");
    CHECK(g_rpdN == 0, "P4: no SetRendPowDist");
    CHECK(g_vcsN == 1, "P4: one ViewComSet (apply_current)");
    CHECK(g_vcs[0].cFloat == 100.0f, "P4: c = &arg.dist");
    CHECK(g_vcs[0].d == 50.0f, "P4: d = m.dist");
    CHECK(g_vcs[0].e == 50.0f, "P4: e = RAW distEnd");
    CHECK(v::blkI(g_blk, 50) == 1, "P4: ViewMacroID unchanged");
  }

  // Phase 5: decrement with ViewMacroID = 0 -> useID = 0 (no underflow).
  //   arg=(5,100), staged=(0,0), TTO=500, ViewMacroID=0, ril=100.
  //   areaPos=100-500=-400 -> decrement (w50=max(0-1,0)=0, VCS(cmds[0],5,&5,
  //   &8,8,80 [raw]), rpd 250). macro_advance: re-read w12=-400,
  //   macros[0].distEnd=80 (80>-400? yes) -> apply_current
  //   (VCS(cmds[0],5,&argRt,&argDist,8,80 [RAW])) return.
  {
    resetCounters();
    g_rilVal = 100.0f;
    g_arg.routeID = 5;
    g_arg.dist = 100.0f;
    g_runDir = 1;
    g_macros[0] = {0, 0, 80.0f, 5, 8.0f, {0}};
    setBlock(0, 0.0f, 500.0f, 0);
    impl_setOuterView(&g_arg);
    CHECK(g_vcsN == 2, "P5: two ViewComSet calls");
    CHECK(g_vcs[0].cmd == cmd(0), "P5: dec cmd = cmds[0]");
    CHECK(g_vcs[0].d == 8.0f && g_vcs[0].e == 80.0f, "P5: dec d/e");
    CHECK(g_vcs[1].cmd == cmd(0), "P5: apply cmd = cmds[0]");
    CHECK(g_vcs[1].e == 80.0f, "P5: apply e = RAW distEnd");
    CHECK(v::blkI(g_blk, 50) == 0, "P5: ViewMacroID clamped to 0");
  }

  // Phase 6: increment cmdIndex < 0 -> fall back to macro[0]'s cmdIndex.
  //   arg=(5,150), staged=(0,0), TTO=0, ViewMacroID=0, ril=150.
  //   macros[0]=(ci0,de100), macros[1]=(ci-2,de150), macros[2]=(ci2,de400).
  //   iter1: areaPos=150, macros[0].distEnd=100 (no) -> increment: w50=1,
  //          rpd 250, newID=1, macros[1].ci=-2<0 -> useID=0, ci=macros[0].ci=0,
  //          VCS(cmds[0],5,&5,&10,10,100 [raw]).
  //   iter2: areaPos=150, macros[1].distEnd=150 (150>150? no) -> increment:
  //          w50=2, rpd 250, newID=2, macros[2].ci=2, VCS(cmds[2],5,&5,
  //          &100,100,400 [raw]).
  //   iter3: areaPos=150, macros[2].distEnd=400 (yes) -> apply_current
  //          (VCS(cmds[2],5,&argRt,&argDist,100,400 [RAW])) return.
  {
    resetCounters();
    g_rilVal = 150.0f;
    g_arg.routeID = 5;
    g_arg.dist = 150.0f;
    g_runDir = 1;
    g_macros[0] = {0, 0, 100.0f, 5, 10.0f, {0}};
    g_macros[1] = {0, -2, 150.0f, 5, 100.0f, {0}};  // cmdIndex < 0
    g_macros[2] = {0, 2, 400.0f, 5, 100.0f, {0}};
    setBlock(0, 0.0f, 0.0f, 0);
    impl_setOuterView(&g_arg);
    CHECK(g_rpdN == 2, "P6: two SetRendPowDist");
    CHECK(g_vcsN == 3, "P6: three ViewComSet calls");
    CHECK(g_vcs[0].cmd == cmd(0), "P6: inc1 cmd = cmds[0] (fallback)");
    CHECK(g_vcs[0].d == 10.0f && g_vcs[0].e == 100.0f, "P6: inc1 d/e");
    CHECK(g_vcs[1].cmd == cmd(2), "P6: inc2 cmd = cmds[2]");
    CHECK(g_vcs[1].d == 100.0f && g_vcs[1].e == 400.0f, "P6: inc2 d/e");
    CHECK(g_vcs[2].cmd == cmd(2), "P6: apply cmd = cmds[2]");
    CHECK(g_vcs[2].e == 400.0f, "P6: apply e = RAW distEnd");
    CHECK(v::blkI(g_blk, 50) == 2, "P6: ViewMacroID = 2");
  }

  // Phase 7: null ViewComSet seam -> no crash, block updates still happen.
  {
    resetCounters();
    g_rilVal = 150.0f;
    g_arg.routeID = 5;
    g_arg.dist = 150.0f;
    g_runDir = 1;
    g_macros[0] = {0, 0, 100.0f, 5, 10.0f, {0}};
    g_macros[1] = {0, 1, 200.0f, 5, 100.0f, {0}};
    setBlock(0, 0.0f, 0.0f, 0);
    set_outer_view_detail::s_viewComSet = nullptr;
    impl_setOuterView(&g_arg);
    set_outer_view_detail::bindViewComSet(f_vcs);  // restore
    CHECK(g_vcsN == 0, "P7: no ViewComSet recorded");
    CHECK(g_rpdN == 1, "P7: SetRendPowDist still called");
    CHECK(v::blkI(g_blk, 50) == 1, "P7: ViewMacroID still advanced");
  }

  if (failures == 0) std::printf("set_outer_view: all checks passed\n");
  return failures;
}
