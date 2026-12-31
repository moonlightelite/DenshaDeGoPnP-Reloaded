// gfx_window_train_test.cpp — the byte-exact routing test for the windowSetTrain
// (0x1b4520) port.
//
// The ports store cross-object pointers as uint32_t (32-bit ARM addresses), so
// the fixture is allocated below 4 GB (tests/low4gb_fixture.h lowAlloc) to round-trip
// through uint32_t on a 64-bit host.
//
// Verifies:
//   - The objctlListBase null gate (no update).
//   - The carCount gate (no update).
//   - The UV offset update (the common case: f = speed + uv, no wrap).
//   - The wrap (f <= 0.0 -> f += 1.0).
//   - The reverse (flag < 1 -> f = uv - speed).
//   - The wrap (f >= 1.0 -> f -= 1.0).
//   - The multi-car fan-out (the carArray[car] indexing).
//   - The 2 objctl pointers (objctlA + objctlB).
//   - The NULL objctl skip.
//
// The objctl UV offset is the observable state (the uvOffset[0] is set by the
// objSTOffsetSet).
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <cstdio>

#include "low4gb_fixture.h"
#include "../src/graphics/window_train.h"

using namespace dgf::gfx;

static int g_failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++g_failures;                                                          \
    }                                                                        \
  } while (0)

// The float equality (a small tolerance for the IEEE 754 rounding between the
// literal expected value and the port's computed value).
static bool floatClose(float a, float b) {
  float d = a - b;
  return d < 1e-5f && d > -1e-5f;
}

// ── low-address fixture ────────────────────────────────────────────────────
static constexpr size_t REGION = 0x40000;  // 256 KB
static uint8_t* g_region = nullptr;
static size_t g_off = 0;
static void* carve(size_t align, size_t n) {
  size_t a = (g_off + align - 1) & ~(align - 1);
  if (a + n > REGION) {
    std::printf("FAIL fixture overflow (%zu > %zu)\n", a + n, REGION);
    std::exit(2);
  }
  g_off = a + n;
  return g_region + a;
}
// The 32-bit pointer value of p; aborts when the address does not fit 32 bits.
using lowfx::u32;

// The _objctl size (0x130).
static constexpr size_t OBJ = 0x130;
static void* newObj() {
  void* p = carve(16, OBJ);
  std::memset(p, 0, OBJ);
  return p;
}
// The uvOffset[0] accessor (the +0x110 float).
static float& objUVX(void* p) {
  return *reinterpret_cast<float*>(static_cast<uint8_t*>(p) + 0x110);
}
// The uvOffset[1] accessor (the +0x114 float).
static float& objUVY(void* p) {
  return *reinterpret_cast<float*>(static_cast<uint8_t*>(p) + 0x114);
}

int main(int argc, char** argv) {
  (void)argc;
  (void)argv;
  g_region = static_cast<uint8_t*>(lowfx::lowAlloc(REGION));  // below 4 GB on every host
  std::memset(g_region, 0, REGION);

  // ── The test fixture: the TrainsysSlot + the cars + the objctls ──
  TrainsysSlot* slot =
      static_cast<TrainsysSlot*>(carve(16, sizeof(TrainsysSlot)));
  std::memset(slot, 0, sizeof(TrainsysSlot));
  TrainCar* cars = static_cast<TrainCar*>(carve(16, 2 * sizeof(TrainCar)));
  std::memset(cars, 0, 2 * sizeof(TrainCar));
  void* objA = newObj();
  void* objB = newObj();

  // The reset (resets the slot + the cars + the objctls; wires car 0 -> objA).
  auto reset = [&]() {
    std::memset(slot, 0, sizeof(TrainsysSlot));
    std::memset(cars, 0, 2 * sizeof(TrainCar));
    std::memset(objA, 0, OBJ);
    std::memset(objB, 0, OBJ);
    cars[0].objctlA = u32(objA);
  };

  // ── Case 1: the objctlListBase null gate ──
  reset();
  slot->carCount = 1;
  slot->objctlListBase = 0;  // null
  objUVX(objA) = 0.5f;
  windowSetTrain(slot, 0.1f);
  CHECK(floatClose(objUVX(objA), 0.5f),
        "case 1: the objctlListBase null gate (no update)");

  // ── Case 2: the carCount gate ──
  reset();
  slot->carCount = 0;  // the carCount gate
  slot->objctlListBase = u32(cars);
  objUVX(objA) = 0.5f;
  windowSetTrain(slot, 0.1f);
  CHECK(floatClose(objUVX(objA), 0.5f), "case 2: the carCount gate (no update)");

  // ── Case 3: the UV offset update (the common case) ──
  reset();
  slot->carCount = 1;
  slot->objctlListBase = u32(cars);
  slot->flags0 = 1;  // the flag >= 1, so f = speed + uv
  objUVX(objA) = 0.5f;
  windowSetTrain(slot, 0.1f);
  // f = 0.1 + 0.5 = 0.6 (no wrap)
  CHECK(floatClose(objUVX(objA), 0.6f),
        "case 3: the UV offset update (f = speed + uv)");
  CHECK(floatClose(objUVY(objA), 0.0f), "case 3: the stY = 0.0");

  // ── Case 4: the wrap (f <= 0.0 -> f += 1.0) ──
  reset();
  slot->carCount = 1;
  slot->objctlListBase = u32(cars);
  slot->flags0 = 1;
  objUVX(objA) = 0.1f;
  windowSetTrain(slot, -0.3f);
  // f = -0.3 + 0.1 = -0.2 (<= 0.0) -> f += 1.0 -> 0.8
  CHECK(floatClose(objUVX(objA), 0.8f),
        "case 4: the wrap (f <= 0.0 -> f += 1.0)");

  // ── Case 5: the reverse (flag < 1 -> f = uv - speed) ──
  reset();
  slot->carCount = 1;
  slot->objctlListBase = u32(cars);
  slot->flags0 = 0;  // the flag < 1, so f = uv - speed
  objUVX(objA) = 0.5f;
  windowSetTrain(slot, 0.1f);
  // f = 0.5 - 0.1 = 0.4 (no wrap)
  CHECK(floatClose(objUVX(objA), 0.4f),
        "case 5: the reverse (flag < 1 -> f = uv - speed)");

  // ── Case 6: the wrap (f >= 1.0 -> f -= 1.0) ──
  reset();
  slot->carCount = 1;
  slot->objctlListBase = u32(cars);
  slot->flags0 = 1;
  objUVX(objA) = 0.9f;
  windowSetTrain(slot, 0.2f);
  // f = 0.2 + 0.9 = 1.1 (>= 1.0) -> f -= 1.0 -> ~0.1
  CHECK(floatClose(objUVX(objA), 0.1f),
        "case 6: the wrap (f >= 1.0 -> f -= 1.0)");

  // ── Case 7: the multi-car fan-out (2 cars) ──
  reset();
  cars[0].objctlA = u32(objA);
  cars[1].objctlA = u32(objB);
  slot->carCount = 2;
  slot->objctlListBase = u32(cars);
  slot->flags0 = 1;
  *reinterpret_cast<int32_t*>(reinterpret_cast<uint8_t*>(slot) + 0x138) = 1;  // car 1's flag (@+0x138)
  objUVX(objA) = 0.5f;
  objUVX(objB) = 0.3f;
  windowSetTrain(slot, 0.1f);
  // car 0: f = 0.1 + 0.5 = 0.6
  CHECK(floatClose(objUVX(objA), 0.6f), "case 7: car 0 (f = speed + uv)");
  // car 1: f = 0.1 + 0.3 = 0.4
  CHECK(floatClose(objUVX(objB), 0.4f), "case 7: car 1 (f = speed + uv)");

  // ── Case 8: the 2 objctl pointers (objctlA + objctlB) ──
  reset();
  cars[0].objctlA = u32(objA);
  cars[0].objctlB = u32(objB);
  slot->carCount = 1;
  slot->objctlListBase = u32(cars);
  slot->flags0 = 1;
  objUVX(objA) = 0.5f;
  objUVX(objB) = 0.3f;
  windowSetTrain(slot, 0.1f);
  // objctlA: f = 0.1 + 0.5 = 0.6
  CHECK(floatClose(objUVX(objA), 0.6f), "case 8: objctlA (f = speed + uv)");
  // objctlB: f = 0.1 + 0.3 = 0.4
  CHECK(floatClose(objUVX(objB), 0.4f), "case 8: objctlB (f = speed + uv)");

  // ── Case 9: the NULL objctl skip ──
  reset();
  cars[0].objctlA = 0;  // null
  slot->carCount = 1;
  slot->objctlListBase = u32(cars);
  slot->flags0 = 1;
  objUVX(objA) = 0.5f;
  windowSetTrain(slot, 0.1f);
  CHECK(floatClose(objUVX(objA), 0.5f),
        "case 9: the NULL objctl skip (no update)");

  if (g_failures == 0) {
    std::printf("gfx_window_train_test: all checks passed\n");
    return 0;
  }
  std::printf("%d gfx_window_train_test failures\n", g_failures);
  return 1;
}
