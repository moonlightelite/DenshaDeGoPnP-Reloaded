// Locks the clearFrameBufferRGB24 (0x1c2121) port against the disassembly.
//
// The original (Ghidra program `dgf`, Thumb, entry 0x1c2120, 78 instructions,
// body to 0x1c2234) is a three-step RGB24 fill with a local allocation:
//   1. XmallocAlign(0xa000, (char*)0, 0x10)   0x1c212a..0x1c2132  (r0=0xa000,
//                                                          r1=0, r2=0x10)
//   2. fill [0, 0x7800) with the repeating (R,G,B) pattern       0x1c2216..
//      = 640 iterations x a 48-byte (16-pixel) NEON block, where byte i of the
//        block = {A,B,C}[i mod 3], A=R=param_1, B=G=param_2, C=B=param_3.
//        The 48-byte block is tiled as 6 consecutive qwords (P-code-verified);
//        a byte fill over the same range is behaviour-identical.
//        Bytes [0x7800, 0xa000) are NEVER written (the loop bound is 0x7800).
//   3. Xfree(buffer)  tail call (b.w 0x1ad35c)                    0x1c2234
//   return void  (the buffer is freed, NOT returned to the caller)
//
// The two heap calls are SEAMS: the host binds the real native_ports.h
// XmallocAlign / Xfree, the test binds recording fixtures. The contract locked
// here is: the allocation args (0xa000 / 0 / 0x10), the exact fill pattern over
// [0, 0x7800) (and the untouched sentinel tail [0x7800, 0xa000)), and the free
// of the same pointer — in that order, returning void.
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "graphics/clear_framebuffer.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// ── Fixtures (bound to the seams) ────────────────────────────────────────────
// The fake aligned buffer: 0xa000 bytes, pre-filled with a sentinel so the
// test can distinguish the filled region [0,0x7800) from the untouched tail.
static uint8_t g_buf[0xa000];

// Recorded XmallocAlign arguments + call count.
static unsigned int g_allocSize = 0;
static char*        g_allocTag = nullptr;
static int          g_allocAlign = 0;
static int          g_allocCount = 0;

// Recorded Xfree pointer + call count.
static void* g_freed = nullptr;
static int   g_freeCount = 0;

// XmallocAlign @ 0x1ad2d9: record the (size, tag, align) args, return the fake
// aligned buffer.
static void* f_xmallocAlign(unsigned int n, char* tag, int align) {
    ++g_allocCount;
    g_allocSize = n;
    g_allocTag = tag;
    g_allocAlign = align;
    return g_buf;
}

// Xfree @ 0x1ad35c: record the freed pointer.
static void f_xfree(void* p) {
    ++g_freeCount;
    g_freed = p;
}

// Returns true iff buf[i] == {b0,b1,b2}[i mod 3] for every i in [0, 0x7800).
// This is the byte-exact fill contract the original locks.
static bool checkPattern(const uint8_t* buf, uint8_t b0, uint8_t b1, uint8_t b2) {
    for (std::size_t i = 0; i < 0x7800; ++i) {
        const uint8_t e = (i % 3 == 0) ? b0 : (i % 3 == 1) ? b1 : b2;
        if (buf[i] != e) return false;
    }
    return true;
}

// True iff the whole allocation is the sentinel byte (nothing touched).
static bool allSentinel(const uint8_t* buf, uint8_t s) {
    for (std::size_t i = 0; i < 0xa000; ++i)
        if (buf[i] != s) return false;
    return true;
}

int main() {
    namespace cfb = clearframebuffer_detail;

    // Bind both seams to the recording fixtures.
    cfb::bindXmallocAlign(f_xmallocAlign);
    cfb::bindXfree(f_xfree);

    // ── Phase 1: the full contract ─────────────────────────────────────────
    // Pre-fill the allocation with a sentinel so the untouched tail is detectable.
    std::memset(g_buf, 0xEE, sizeof(g_buf));
    g_allocCount = g_freeCount = 0;

    impl_clearFrameBufferRGB24(0x11, 0x22, 0x33);

    // The allocation: exactly XmallocAlign(0xa000, (char*)0, 0x10), once.
    CHECK(g_allocCount == 1, "alloc called exactly once");
    CHECK(g_allocSize == 0xa000, "alloc size == 0xa000");
    CHECK(g_allocTag == nullptr, "alloc tag == (char*)0");
    CHECK(g_allocAlign == 0x10, "alloc align == 0x10");

    // The fill: byte i = {0x11,0x22,0x33}[i mod 3] over the whole [0, 0x7800).
    CHECK(checkPattern(g_buf, 0x11, 0x22, 0x33), "fill pattern exact over [0,0x7800)");

    // Spot-check the first pixel and the pixel straddling the 0x7800 boundary
    // (0x7800 is a multiple of 3, so the pattern is aligned at the boundary).
    CHECK(g_buf[0] == 0x11 && g_buf[1] == 0x22 && g_buf[2] == 0x33,
          "first pixel == (R,G,B)");
    CHECK(g_buf[0x77ff] == 0x33, "last filled byte (0x77ff) == B");
    // The tail [0x7800, 0xa000) must be UNTOUCHED (still the sentinel).
    CHECK(g_buf[0x7800] == 0xEE, "byte 0x7800 untouched (sentinel)");
    CHECK(g_buf[0x9fff] == 0xEE, "last allocated byte (0x9fff) untouched");

    // The free: Xfree(buffer) exactly once, on the SAME pointer we allocated.
    CHECK(g_freeCount == 1, "free called exactly once");
    CHECK(g_freed == static_cast<void*>(g_buf), "free received the buffer pointer");

    // ── Phase 2: a second color, proving the pattern tracks the params ─────
    std::memset(g_buf, 0x5A, sizeof(g_buf));
    g_allocCount = g_freeCount = 0;
    impl_clearFrameBufferRGB24(0xAB, 0xCD, 0xEF);
    CHECK(checkPattern(g_buf, 0xAB, 0xCD, 0xEF), "fill tracks the params");
    CHECK(g_allocSize == 0xa000 && g_allocAlign == 0x10 && g_allocTag == nullptr,
          "alloc args stable across calls");
    CHECK(g_freed == static_cast<void*>(g_buf) && g_freeCount == 1, "free again");

    // ── Negative control: the pattern check must discriminate ───────────────
    // A corrupted (R/G-swapped) expectation MUST be rejected. If checkPattern
    // were degenerate (e.g. always true), this CHECK would fail and the test
    // would be worthless. (A real R/G-swap bug in the impl would ALSO trip the
    // Phase-1 exact-pattern check.)
    CHECK(!checkPattern(g_buf, 0xCD, 0xAB, 0xEF),
          "neg-ctl: R/G-swapped expectation is rejected");

    // ── Phase 3: unbound seams — the null-guards skip cleanly ───────────────
    cfb::bindXmallocAlign(nullptr);
    cfb::bindXfree(nullptr);
    std::memset(g_buf, 0x77, sizeof(g_buf));
    g_allocCount = g_freeCount = 0;
    impl_clearFrameBufferRGB24(0x11, 0x22, 0x33);   // must not fault
    CHECK(g_allocCount == 0 && g_freeCount == 0, "unbound seams: no alloc/free");
    CHECK(allSentinel(g_buf, 0x77), "unbound seams: buffer untouched");

    if (failures == 0)
        std::printf("clear_framebuffer: all checks passed\n");
    return failures ? 1 : 0;
}
