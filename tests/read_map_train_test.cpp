// Locks the readMapTrain (0x1eca95) port against the disassembly.
//
// The original is a ONE-INSTRUCTION function — `0x1eca94: bx lr` (2 bytes,
// 1 instruction, "Total instructions: 1") — and the decompiler agrees
// (`void readMapTrain(void) { return; }`). It touches no globals, makes no
// calls, and has no literal pool; the body is simply absent (the ARM-port
// stub in native_ports.h is documented as "no-op placeholder on the ARM port
// (2-byte Thumb bx lr; body absent)").
//
// A no-op port therefore has no seams to bind and no output to match, so the
// lock pins the two facts the disassembly establishes:
//
//   1. the exact callable signature — `void impl_readMapTrain()` (the pointer
//      assignment below fails to compile on any drift: an added parameter,
//      a changed return type, or a changed address-space all break it);
//   2. the no-side-effect behaviour — executing it returns cleanly (the
//      `bx lr` return) and leaves every observable byte of this translation
//      unit untouched, on every call.
//
// If readMapTrain ever grows a body upstream, this lock (plus the header's
// disassembly citation) is the record that the current port deliberately
// matches the one-instruction original.
#include <cstdint>
#include <cstdio>

#include "graphics/read_map_train.h"

using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                       \
  do {                                                                         \
    if (!(cond)) {                                                             \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);               \
      ++failures;                                                              \
    }                                                                          \
  } while (0)

// ── The observable-state probe ────────────────────────────────────────────────
// The port references no global this TU can see; the sentinels below are the
// test's full view of "the world". A byte-exact port of `bx lr` changes none
// of it. The stack sentinel is frame-local; the static sentinel persists
// across calls.
static uint32_t g_staticSentinel = 0;

int main() {
    // Compile-time signature lock (drift = compile error):
    void (*fp)() = impl_readMapTrain;
    (void)fp;

    const uint32_t kMarker = 0x5EEDBADAu;

    // ── Phase 1: single call — clean return, no side effect ───────────────
    uint32_t stackSentinel = kMarker;
    g_staticSentinel = kMarker;
    impl_readMapTrain();  // must return (the bx lr)
    CHECK(stackSentinel == kMarker, "phase1 stack sentinel untouched");
    CHECK(g_staticSentinel == kMarker, "phase1 static sentinel untouched");
    CHECK(true, "phase1 call completed (clean return)");

    // ── Phase 2: repeated calls — the no-op is stable ─────────────────────
    uint32_t stackSentinel2 = kMarker;
    for (int i = 0; i < 1000; ++i) impl_readMapTrain();
    CHECK(stackSentinel2 == kMarker, "phase2 stack sentinel untouched");
    CHECK(g_staticSentinel == kMarker, "phase2 static sentinel untouched");

    std::printf(failures == 0 ? "ALL PASS\n" : "%d FAILURES\n", failures);
    return failures;
}
