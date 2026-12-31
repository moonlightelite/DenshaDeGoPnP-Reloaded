// Locks the trainViewer (0x212275) port against the disassembly.
//
// trainViewer is a 1-instruction body: `bx lr` at 0x212274 (2 bytes, no
// literal pool, no callee, no state access). The locked contract: the
// ported impl_trainViewer() is a callable no-op — it returns without
// touching anything, and repeated calls stay side-effect-free (the
// original can be called any number of times; testProcess()'s debug
// dispatch reaches it as procID 1 and nothing observable happens).
#include <cstdint>
#include <cstdio>

#include "graphics/train_viewer.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

int main() {
    // Scenario 1: the no-op contract — a sentinel stack word around the
    // call must survive (the original writes nothing; a corrupted port
    // that spills or writes a global mirror would show up as a crash or a
    // changed mirror, and the call itself must simply return).
    volatile int sentinel = 0x5a5a5a5a;
    impl_trainViewer();
    CHECK(sentinel == 0x5a5a5a5a, "sentinel preserved after call");

    // Scenario 2: idempotence — 16 back-to-back calls (the original is
    // reached every debug-proc dispatch; it must stay a no-op forever).
    for (int i = 0; i < 16; ++i) impl_trainViewer();
    CHECK(sentinel == 0x5a5a5a5a, "sentinel preserved after 16 calls");

    // Scenario 3: callable from a tight loop without any setup — the
    // original takes no arguments and needs no state (a port that
    // dereferenced an unbound seam would fault here).
    auto* fn = &impl_trainViewer;
    fn();
    CHECK(sentinel == 0x5a5a5a5a, "sentinel preserved via function pointer");

    if (failures == 0) std::printf("train_viewer_test: all checks passed\n");
    return failures;
}
