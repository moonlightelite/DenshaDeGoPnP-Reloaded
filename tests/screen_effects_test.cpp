// screen_effects_test.cpp — lock tests for the screen-effect draw entry
// points (src/graphics/screen_effects.h), ported byte-exact from the
// Ghidra program `dgf`.
//
// All three symbols are bare 2-byte Thumb stubs in the ARM original —
// ONE instruction each, `bx lr`, body absent (verified byte-for-byte: the
// region is a table of alternating `bx lr` / `nop` stub words):
//
//   ScreenEffectDrawDispBufferFeather  @ 0x20a254: bx lr
//   ScreenEffectDrawDispBufferFeather2 @ 0x20a25c: bx lr
//   ScreenEffectDrawFocusDepth         @ 0x20a264: bx lr
//
// Zero bl targets (no callees), zero memory accesses (no globals), no VFP
// ops, no live callers (symbol-table xrefs only) — the screen effects are
// unimplemented in this ARM port. The byte-exact behavior of `bx lr` is
// "return, touching nothing." This test locks that contract: each port is
// callable with the original (H_WIN*, int) signature, returns (no-op),
// performs no observable side effect (the canary region stays untouched),
// and EMITS NOTHING — the dead emission structure, i.e. the L4 sink queues
// in tdb_render.h that a live screen effect would feed (the Db2Command /
// WinAddDB2 queue and the TxmTrans queue), stays empty before and after.
#include <cstdint>
#include <cstdio>

#include "../src/graphics/screen_effects.h"
#include "../src/graphics/tdb_render.h"

using namespace dgf::gfx;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

int main() {
    // ── The dead emission structure starts empty (no live emitter) ──
    CHECK(db2CommandCount() == 0, "Db2 (WinAddDB2) queue starts empty");
    CHECK(txmTransCount() == 0, "TxmTrans queue starts empty");

    // A canary region to prove nothing is written anywhere nearby.
    static uint8_t canary[64];
    for (int i = 0; i < 64; ++i) canary[i] = static_cast<uint8_t>(0xA5 ^ i);

    // ── The no-op contract: each port is callable with the original
    //    (H_WIN*, int) signature and returns (void), no side effects.
    //    Run each a few times with representative window tokens. ──
    const uint32_t win = 0xdeadbeef;  // an H_WIN* token; never dereferenced
    screenEffectDrawDispBufferFeather(win, 0);
    screenEffectDrawDispBufferFeather(win, 1);
    screenEffectDrawDispBufferFeather2(win, 0);
    screenEffectDrawDispBufferFeather2(win, 1);
    screenEffectDrawFocusDepth(win, 0);
    screenEffectDrawFocusDepth(win, 1);

    // `bx lr` touches nothing.
    for (int i = 0; i < 64; ++i)
        CHECK(canary[i] == static_cast<uint8_t>(0xA5 ^ i),
              "screen effects must not touch memory (bx lr)");

    // ── And emit nothing: the dead emission structure stays empty ──
    CHECK(db2CommandCount() == 0,
          "Db2 queue must stay empty (no WinAddDB2 emit)");
    CHECK(txmTransCount() == 0, "TxmTrans queue must stay empty (no TXM emit)");

    if (failures == 0) std::printf("screen_effects_test: all checks passed\n");
    return failures;
}
