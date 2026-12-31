// Locks the initRandomRand (0x1b1c8d) port against the disassembly.
//
// GROUND TRUTH: the original body is a SINGLE instruction —
//   001b1c8c: bx lr
// — a do-nothing stub. Confirmed by four independent sources:
//   * decompiler:    void initRandomRand(void) { return; }
//   * disassembly:   entry 0x1b1c8c, body = one `bx lr`, total instructions: 1
//   * byte signature: "70" (first byte of `bx lr` = 0x4770, little-endian)
//   * raw hexdump:   1b1c8c: 70 47 | 1b1c8e: 00 bf (a `nop`, the start of the
//                    NEXT function — initRand @ 0x1b1c90)
// The project's own native_ports.h:68-70 already records it as a no-op
// placeholder ("2-byte Thumb bx lr; body absent").
//
// There is NO PRNG state initialization in this function: no seed constant, no
// state-array fill, no arithmetic, no sub-calls, and it touches no memory. So
// there is no state array to bind as a seam and no disassembly-derived value to
// CHECK against. For a no-op, the lock contract is exactly:
//   * the signature is `void (void)` (0 params, void return) — the contract the
//     native_ports.h forwarder maps 1:1 onto, and
//   * calling it performs no observable operation and completes cleanly.
#include <cstdint>
#include <cstdio>
#include <type_traits>

#include "graphics/init_random_rand.h"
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
  // Lock the signature: the ported impl must be exactly `void (void)` — 0
  // params, void return — matching the original `void initRandomRand(void)`
  // and the 0-param native_ports.h stub the forwarder will call. The original
  // never reads the session, so no GameState* argument is part of the contract.
  static_assert(std::is_same_v<decltype(&impl_InitRandomRand), void (*)()>,
                "impl_InitRandomRand must be void(void): the original is a "
                "0-param no-op (bx lr) that reads no session");

  // Drive the port. The original body is a bare `bx lr`; the port must do
  // nothing and return. There is no state array / seed / arithmetic to fill
  // (the original touches no memory), so the observable contract is simply
  // "callable, no side effects, completes."
  bool completed = false;
  impl_InitRandomRand();
  completed = true;  // survived the no-op call
  CHECK(completed, "impl_InitRandomRand completes (no-op bx lr)");

  std::printf(failures ? "init_random_rand_test: %d FAIL\n"
                       : "init_random_rand_test: all PASS\n",
              failures);
  return failures ? 1 : 0;
}
