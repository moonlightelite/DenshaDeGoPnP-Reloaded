// gfx_dal_model_test.cpp — Tests for DALModelGetLast
// (src/graphics/dal_model_getlast.h): the byte-exact return of the last
// appended model. The original is a 4-byte `return s_lastModel;` (a static).
// This test proves set + get round-trip the last-model token exactly, including
// the all-zero initial value (the "no model yet" state).

#include "../src/graphics/dal_model_getlast.h"
#include <cstdint>
#include <cstdio>
#include <stdexcept>

using namespace dgf::gfx;

// ── DALModelGetLast: initial value is the original's all-zero ──
static void test_initial_zero() {
    setLastModel(0);  // the original's initial static value
    if (DALModelGetLast() != 0)
        throw std::runtime_error("DALModelGetLast() should be 0 initially");
    printf("[PASS] initial_zero\n");
}

// ── DALModelGetLast: the last-set token is returned exactly ──
static void test_set_get_roundtrip() {
    const uint32_t a = 0x11111111;
    const uint32_t b = 0x22222222;
    const uint32_t c = 0xDEADBEEF;
    setLastModel(a);
    if (DALModelGetLast() != a) throw std::runtime_error("round-trip a");
    setLastModel(b);
    if (DALModelGetLast() != b) throw std::runtime_error("round-trip b");
    setLastModel(c);
    if (DALModelGetLast() != c) throw std::runtime_error("round-trip c");
    printf("[PASS] set_get_roundtrip\n");
}

// ── DALModelGetLast: returns the LAST set token (not an earlier one) ──
static void test_returns_last() {
    setLastModel(0x1);
    setLastModel(0x2);
    setLastModel(0x3);
    if (DALModelGetLast() != 0x3)
        throw std::runtime_error("should return the most recent token");
    printf("[PASS] returns_last\n");
}

int main() {
    test_initial_zero();
    test_set_get_roundtrip();
    test_returns_last();
    printf("\nAll gfx_dal_model tests passed.\n");
    return 0;
}
