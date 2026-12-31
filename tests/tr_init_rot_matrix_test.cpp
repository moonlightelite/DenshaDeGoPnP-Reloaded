// Locks the trInitRotMatrix (0x2091e9) port against the disassembly.
//
// trInitRotMatrix is the render/view-init cluster's rotation-matrix
// initializer — but in the ARM original the symbol is a bare 2-byte stub
// (1 instruction, 0x2091e8: `bx lr`, body absent — the same "2-byte Thumb
// bx lr" shape as the no-op placeholders around it in native_ports.h).
// Verified in Ghidra: zero bl targets (no callees), zero memory accesses
// (no globals), no VFP ops — the function never touches the sine table or
// any rotation state, so there is no matrix initialization to lock.
//
// The byte-exact behavior of `bx lr` is "return, touching nothing." This
// test locks that contract: the impl is callable with the original
// signature (void, no args) and performs no observable side effect.
#include <cstdint>
#include <cstdio>

#include "graphics/tr_init_rot_matrix.h"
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
    // The no-op contract: callable, void, no side effects. Run it a few
    // times against a canary region to prove nothing is written anywhere
    // near the (nonexistent) rotation state.
    static uint8_t canary[64];
    for (int i = 0; i < 64; ++i) canary[i] = static_cast<uint8_t>(0xA5 ^ i);

    impl_trInitRotMatrix();
    impl_trInitRotMatrix();
    impl_trInitRotMatrix();

    for (int i = 0; i < 64; ++i)
        CHECK(canary[i] == static_cast<uint8_t>(0xA5 ^ i),
              "trInitRotMatrix must not touch memory (bx lr)");

    if (failures == 0) std::printf("tr_init_rot_matrix_test: all checks passed\n");
    return failures;
}
