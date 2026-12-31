// Locks the testKanProcess (0x2131f9) port against the disassembly.
//
// testKanProcess is the development train-texture (kanji/conversion) test
// entry: a 3-instruction tail-call wrapper around conv_traintex (0x212cdc):
//   push {r3,lr}; bl conv_traintex; nop.
// In the original conv_traintex never returns (infinite dev loop), so the
// only observable effect of testKanProcess is the conv_traintex call.
//
// Exact contract locked here:
//   1. UNBOUND: s_convTraintex == nullptr -> impl_testKanProcess() performs
//      no observable effect (the "no-op in release" stub behavior).
//   2. BOUND: impl_testKanProcess() calls conv_traintex EXACTLY ONCE.
//   3. REBIND: binding a second recorder replaces the first; only the new
//      recorder is called.
#include <cstdint>
#include <cstdio>

#include "graphics/test_kan_process.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

static int g_calls1 = 0;
static int g_calls2 = 0;

static void rec1() { ++g_calls1; }
static void rec2() { ++g_calls2; }

int main() {
  // Phase 1: unbound -> no observable effect.
  test_kan_process_detail::bindConvTraintex(nullptr);
  g_calls1 = 0;
  impl_testKanProcess();
  CHECK(g_calls1 == 0, "unbound: conv_traintex must not be called");

  // Phase 2: bound -> exactly one call.
  test_kan_process_detail::bindConvTraintex(rec1);
  g_calls1 = 0;
  impl_testKanProcess();
  CHECK(g_calls1 == 1, "bound: conv_traintex called exactly once");

  // Phase 3: rebind -> only the new recorder fires.
  test_kan_process_detail::bindConvTraintex(rec2);
  g_calls1 = 0;
  g_calls2 = 0;
  impl_testKanProcess();
  CHECK(g_calls2 == 1, "rebound: new recorder called exactly once");
  CHECK(g_calls1 == 0, "rebound: old recorder NOT called");

  if (failures == 0) std::printf("test_kan_process: all checks passed\n");
  return failures;
}
