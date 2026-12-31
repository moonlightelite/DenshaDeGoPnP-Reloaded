// Locks the two per-car train native ports against the disassembly:
//   _lightscale     (0x1b4868)  - per-car distance-based light-glow scaling
//   __settrainattr  (0x1b259c)  - per-car sub-object attribute setup
// Every offset / bit / constant asserted here cites the address it was read
// from; see src/gamelogic/native_ports.h for the transcriptions.
//
// The visibility expectations below were derived two ways and agree:
//   (a) branch-by-branch from the 170-instruction Thumb-2 disassembly, and
//   (b) the render-side transcription trainCarAmsPartIsVisible (train_model.h).
// In particular the first/last-car hide tests are bit 2 (0x4) and bit 1 (0x2)
// of the record flags word (NOT the high bits), matching the flag table where
// "lf"/front-only carries 0x2 (hidden on last car) and "lb"/rear-only carries
// 0x4 (hidden on first car).
//
// The ports store cross-object pointers as uint32_t (32-bit ARM addresses), so
// the fixture is allocated below 4 GB (tests/low4gb_fixture.h lowAlloc) to round-trip
// through uint32_t on a 64-bit host.
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <cstdio>

#include "low4gb_fixture.h"

// Include game_loop.h BEFORE native_ports.h: game_loop.h self-includes
// native_ports.h (via event_system.h) before the setAtcStop/setAtsStop calls,
// so those free functions are declared in scope; including native_ports.h
// first would pull game_loop.h too early and fail to compile.
#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "assets/train_model.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

static bool bitexact(float a, float b) {
  uint32_t ua, ub;
  std::memcpy(&ua, &a, 4);
  std::memcpy(&ub, &b, 4);
  if (ua == 0x80000000u) ua = 0;  // -0.0 == 0.0
  if (ub == 0x80000000u) ub = 0;
  return ua == ub;
}

// ── low-address fixture ────────────────────────────────────────────────────
// The native ports dereference the uint32_t pointers they read, so every
// fixture object must live in the lower 2GB. A single aligned region is carved
// out with a cursor; u32() is safe because the region sits in the low 2GB.
static constexpr size_t REGION = 0x40000;  // 256 KB, well beyond the ~15 KB used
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

// ── _objctl accessors ───────────────────────────────────────────────────────
// Each _objctl is the 0x130-byte train-object control struct (GFX port). The
// native ports treat it as a raw pointer and touch: attr @+0x00 (32-bit OR via
// objAttrSet/Reset), scale @+0x20..0x28 (objScaleAbs), translation
// @+0x30..0x38 (objTransAbs), the +0xc4 flag word, and (read-only) the car-body
// projected Z @+0xb8 that _lightscale scales from.
static constexpr size_t OBJ = 0x130;
static void* newObj() {
  void* p = carve(16, OBJ);
  std::memset(p, 0, OBJ);
  return p;
}
static uint32_t& objAttr(void* p) { return *reinterpret_cast<uint32_t*>(p); }
static uint32_t& objFlag(void* p) {
  return *reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(p) + 0xc4);
}
static float& objScale(void* p, int k) {
  return *reinterpret_cast<float*>(static_cast<uint8_t*>(p) + 0x20 + 4 * k);
}
static float& objTrans(void* p, int k) {
  return *reinterpret_cast<float*>(static_cast<uint8_t*>(p) + 0x30 + 4 * k);
}
static void resetObj(void* p) { std::memset(p, 0, OBJ); }

int main(int argc, char** argv) {
  (void)argc;
  (void)argv;
  g_region = static_cast<uint8_t*>(lowfx::lowAlloc(REGION));  // below 4 GB on every host
  std::memset(g_region, 0, REGION);

  // ════════════════════════════════════════════════════════════════════════
  // objAttrSet (0x200ced): the +0x00 write is 32-bit (the flag word only).
  // The original is 32-bit ARM (unsigned long = 4 B); an 8-B x86-64 write
  // would clobber +0x04 (hWinGroup), which __rendobj consumes. Locks that
  // only +0x00 (and the +0xc4 computed flag) are touched.
  // ════════════════════════════════════════════════════════════════════════
  {
    void* o = newObj();
    uint32_t* raw = static_cast<uint32_t*>(o);
    raw[0] = 0;              // +0x00 flags
    raw[1] = 0x12345678u;    // +0x04 hWinGroup (nonzero sentinel)
    raw[2] = 0xdeadbeefu;    // +0x08 reserved
    objAttrSet(o, 0x80000000u);
    CHECK(objAttr(o) == 0x80000000u, "objAttrSet: flag bit31 set at +0x00");
    CHECK(raw[1] == 0x12345678u, "objAttrSet: +0x04 hWinGroup preserved");
    CHECK(raw[2] == 0xdeadbeefu, "objAttrSet: +0x08 preserved");
    CHECK(objFlag(o) == 3u, "objAttrSet: +0xc4 |= 3");
  }

  // ════════════════════════════════════════════════════════════════════════
  // _lightscale (0x1b4868): d < 15000 -> 4.0/2.0; d < 100000 -> ramp; else 1.0
  // ════════════════════════════════════════════════════════════════════════
  {
    const int nCars = 3;
    uint32_t* cars =
        static_cast<uint32_t*>(carve(16, nCars * (0x60 / 4) * 4));
    std::memset(cars, 0, nCars * (0x60 / 4) * 4);
    uint32_t* ts = static_cast<uint32_t*>(carve(16, (0x298 / 4 + 4) * 4));
    std::memset(ts, 0, (0x298 / 4 + 4) * 4);
    ts[0x8 / 4] = nCars;                            // _trainsys +0x08 = carCount
    ts[0x298 / 4] = u32(cars);                      // +0x298 = carArray

    const int32_t dz[3] = {10000, 50000, 120000};  // near / mid / far
    void* carbody[3];
    void* dim[2][3];
    void* bright[6][3];
    for (int i = 0; i < nCars; ++i) {
      uint32_t* car = cars + i * (0x60 / 4);
      carbody[i] = newObj();
      uint32_t* parts = static_cast<uint32_t*>(carve(4, 4));
      parts[0] = u32(carbody[i]);                   // partObjects[0]
      car[0] = u32(parts);                          // +0x00
      *reinterpret_cast<int32_t*>(static_cast<uint8_t*>(carbody[i]) + 0xb8) =
          dz[i];  // car body projected Z
      for (int k = 0; k < 2; ++k) {
        dim[k][i] = newObj();
        car[0xc / 4 + k] = u32(dim[k][i]);          // +0x0c, +0x10
      }
      for (int k = 0; k < 6; ++k) {
        bright[k][i] = newObj();
        car[0x14 / 4 + k] = u32(bright[k][i]);      // +0x14..
      }
      if (i == 2) {
        // car 2 (far): null the car's pointer to one bright light to test the
        // skip; bright[0][2] stays allocated so we can assert it is untouched.
        car[0x14 / 4] = 0;
      }
    }

    _lightscale(ts);

    // near (d=10000 < 15000): bright 4.0, dim 2.0 (0x1b48f4/0x1b48f8 curve).
    for (int k = 0; k < 6; ++k)
      CHECK(bitexact(objScale(bright[k][0], 0), 4.0f) &&
                bitexact(objScale(bright[k][0], 1), 4.0f) &&
                bitexact(objScale(bright[k][0], 2), 4.0f),
            "near: bright scale = 4.0 (all axes, car0)");
    CHECK(bitexact(objScale(dim[0][0], 0), 2.0f), "near: dim1 scale = 2.0");
    CHECK(bitexact(objScale(dim[1][0], 0), 2.0f), "near: dim2 scale = 2.0");
    CHECK((objFlag(bright[0][0]) & 1u) != 0, "objScaleAbs sets +0xc4 bit 0");

    // mid (d=50000): the vmls ramp  near - (d-15000)*slope  (single rounding).
    const float bmid = 4.0f - static_cast<float>(50000 - 15000) * (3.0f / 85000.0f);
    const float dmid = 2.0f - static_cast<float>(50000 - 15000) * (1.0f / 85000.0f);
    CHECK(bitexact(objScale(bright[1][1], 0), bmid), "mid: bright ramp (car1)");
    CHECK(bitexact(objScale(dim[0][1], 0), dmid), "mid: dim ramp (car1)");
    CHECK(objScale(bright[1][1], 0) < 4.0f && objScale(bright[1][1], 0) > 1.0f,
          "mid: bright ramp in (1,4)");
    CHECK(objScale(dim[0][1], 0) < 2.0f && objScale(dim[0][1], 0) > 1.0f,
          "mid: dim ramp in (1,2)");

    // far (d=120000 >= 100000): 1.0 on both curves.
    for (int k = 1; k < 6; ++k)
      CHECK(bitexact(objScale(bright[k][2], 0), 1.0f), "far: bright scale = 1.0");
    CHECK(bitexact(objScale(dim[0][2], 0), 1.0f), "far: dim1 scale = 1.0");
    CHECK(objFlag(bright[0][2]) == 0u, "null bright light is skipped");
  }

  // ════════════════════════════════════════════════════════════════════════
  // __settrainattr (0x1b259c)
  // ════════════════════════════════════════════════════════════════════════
  {
    const int carCount = 3;      // first=0, middle=1, last=2
    const unsigned carFlags = 5;  // base[0..4]; main loop u=2..4

    void* base[5];
    for (int u = 0; u < 5; ++u) base[u] = newObj();
    uint32_t* baseArr = static_cast<uint32_t*>(carve(4, 5 * 4));
    for (int u = 0; u < 5; ++u)
      baseArr[u] = u32(base[u]);

    void* light[8];  // car[3..10]: dim1, dim2, bright[0..5]
    for (int k = 0; k < 8; ++k) light[k] = newObj();

    // carTypeDef (cTD): +0xb0 = recBase ptr; translation slot t at cTD+t*0x10
    // with x@+0x30, y@+0x38, z@+0x3c (a {x, unused, y, z} 16-byte slot).
    uint32_t* cTD = static_cast<uint32_t*>(carve(16, 64 * 4));
    std::memset(cTD, 0, 64 * 4);
    uint8_t* recBase = static_cast<uint8_t*>(carve(16, 64));
    std::memset(recBase, 0, 64);
    cTD[0xb0 / 4] = u32(recBase);

    uint32_t* car = static_cast<uint32_t*>(carve(16, 32 * 4));
    std::memset(car, 0, 32 * 4);
    car[0] = u32(baseArr);                        // partObjects
    car[0x40 / 4] = u32(cTD);                     // carTypeDef
    car[0x44 / 4] = carFlags;                     // linkCount
    for (int k = 0; k < 8; ++k)
      car[0xc / 4 + k] = u32(light[k]);

    uint32_t* slot = static_cast<uint32_t*>(carve(4, 4));
    int carCountVal = carCount;

    // Translation seeds + 99.0 sentinels in the UNUSED slot word, to prove the
    // port reads {x,unused,y,z} (cTD[12,14,15] / [16,18,19]) not contiguous.
    float* ctdf = reinterpret_cast<float*>(cTD);
    ctdf[12] = -1.0f; ctdf[14] = -2.0f; ctdf[15] = -3.0f;  // type 0 (dim1)
    ctdf[13] = 99.0f;                                     // unused (type 0)
    ctdf[16] = 1.5f;  ctdf[18] = 2.5f;  ctdf[19] = 3.5f;   // type 1 (dim2)
    ctdf[17] = 99.0f;                                     // unused (type 1)

    auto setFlags = [&](int f2, int f3, int f4) {
      *reinterpret_cast<int32_t*>(recBase + 2 * 16 - 0x1c) = f2;
      *reinterpret_cast<int32_t*>(recBase + 3 * 16 - 0x1c) = f3;
      *reinterpret_cast<int32_t*>(recBase + 4 * 16 - 0x1c) = f4;
    };
    auto resetAll = [&]() {
      for (int u = 0; u < 5; ++u) resetObj(base[u]);
      for (int k = 0; k < 8; ++k) resetObj(light[k]);
    };

    // ── A: middle car (idx=1). body / lf / lb ──────────────────────────────
    resetAll();
    setFlags(0x1, 0x2, 0x4);  // b / lf(front-only) / lb(rear-only)
    *slot = 0;
    __settrainattr(slot, &carCountVal, car, 1);
    CHECK(objAttr(base[0]) == 0x10400000u, "A: reset base[0] |= 0x10000000");
    CHECK(objAttr(base[1]) == 0x400000u, "A: reset base[1] = 0x400000");
    CHECK(objAttr(base[2]) == 0x400000u, "A: body 0x1 visible on middle");
    CHECK(objAttr(base[3]) == (0x400000u | 0x40000000u),
          "A: lf 0x2 hidden on middle (LAST !last)");
    CHECK(objAttr(base[4]) == (0x400000u | 0x40000000u),
          "A: lb 0x4 hidden on middle (LAST !last)");
    CHECK((objFlag(base[0]) & 3u) == 3u, "A: reset sets +0xc4 bits 0,1");
    // u=2,3,4 all decode to type 1 -> dimLight2 (light[1]).
    CHECK((objAttr(light[1]) & 0x8000000u) != 0, "A: dim2 gets 0x8000000");
    CHECK(bitexact(objTrans(light[1], 0), 1.5f), "A: dim2 trans.x = cTD[16]");
    CHECK(bitexact(objTrans(light[1], 1), 2.5f),
          "A: dim2 trans.y = cTD[18] (NOT [17]=99)");
    CHECK(bitexact(objTrans(light[1], 2), 3.5f),
          "A: dim2 trans.z = cTD[19] (NOT [18])");
    CHECK(objAttr(light[0]) == 0u, "A: dim1 untouched (no type-0 sub-obj)");

    // ── B: first car (idx=0) ───────────────────────────────────────────────
    resetAll();
    setFlags(0x1, 0x2, 0x4);
    *slot = 0;
    __settrainattr(slot, &carCountVal, car, 0);
    CHECK(objAttr(base[2]) == 0x400000u, "B: body 0x1 visible on first");
    CHECK(objAttr(base[3]) == 0x400000u, "B: lf 0x2 visible on first");
    CHECK(objAttr(base[4]) == (0x400000u | 0x40000000u),
          "B: lb 0x4 hidden on first (BEND first && bit2)");

    // ── C: last car (idx=2) ────────────────────────────────────────────────
    resetAll();
    setFlags(0x1, 0x2, 0x4);
    *slot = 0;
    __settrainattr(slot, &carCountVal, car, 2);
    CHECK(objAttr(base[2]) == 0x400000u, "C: body 0x1 visible on last");
    CHECK(objAttr(base[3]) == (0x400000u | 0x40000000u),
          "C: lf 0x2 hidden on last (LAST last && bit1)");
    CHECK(objAttr(base[4]) == 0x400000u, "C: lb 0x4 visible on last");

    // ── D: type-0 (bit11) translation stride on dimLight1 ─────────────────
    resetAll();
    setFlags(0x800, 0x1, 0x1);  // 0x800 -> type 0 (dim1); 0x1,0x1 -> type 1
    *slot = 0;
    __settrainattr(slot, &carCountVal, car, 1);
    CHECK((objAttr(light[0]) & 0x8000000u) != 0, "D: dim1 gets 0x8000000");
    CHECK(bitexact(objTrans(light[0], 0), -1.0f), "D: dim1 trans.x = cTD[12]");
    CHECK(bitexact(objTrans(light[0], 1), -2.0f),
          "D: dim1 trans.y = cTD[14] (NOT [13]=99)");
    CHECK(bitexact(objTrans(light[0], 2), -3.0f),
          "D: dim1 trans.z = cTD[15] (NOT [14])");

    // ── E: a HIDE still runs the bit-16 SET (the HIDE->T8 fall-through) ───
    // sf = 0x2 | 0x10000 = front-only + bit16, on the middle car: hidden AND
    // 0x20000 set. (The old port went HIDE->TAIL and dropped the 0x20000.)
    resetAll();
    setFlags(0x1, 0x10002, 0x1);
    *slot = 0;
    __settrainattr(slot, &carCountVal, car, 1);
    CHECK(objAttr(base[3]) == (0x400000u | 0x40000000u | 0x20000u),
          "E: hidden mid sub-obj also gets bit16 0x20000");
  }

  // ════════════════════════════════════════════════════════════════════════
  // __setdiststatus (0x1b2d58) — per-car LOD priority + sub-object show/hide
  // + fade-alpha.  First half dispatches on lodAssetFlags; second half shows/
  // hides sub-objects (0x20000000 attr bit via objAttrSet/Reset) and writes
  // the per-car fade.  viewType comes from nativeGameSession() (null => 0).
  // Category->LOD (kSetdistLod, 0x4235b0): cat 0->1, 2->2, 6->3, 14->4, 8->5,
  // 4->6, 20->invalid.  "shown" = the 0x20000000 bit set on the sub-object.
  // ════════════════════════════════════════════════════════════════════════
  {
    // recBase[j] is sub-object (j+2)'s category (the port reads
    // recBase + k*0x10 - 0x20 = record (k-2)): rec0->sub2, rec1->sub3, ...
    const int32_t kCatFull[9] = { 0, 2, 6, 14, 8, 4, 20, 20, 20 };
    const int32_t kCatNone[4] = { 20, 20, 20, 20 };

    // One _trainobj (0x60): carbody(dist@+0xb8) + parts array (subCount
    // _objctls; [0]=body, [3]=flag-word+sub-obj) + carTypeDef(+0xb0->recBase,
    // 16-byte per-sub category records).  Returns the parts array.
    auto buildCar = [&](uint32_t* cars, int idx, int32_t dist, int32_t prev,
                        int32_t subCount, const int32_t* cat) -> void* {
      uint32_t* car = cars + idx * (0x60 / 4);
      std::memset(car, 0, 0x60);
      void* body = newObj();
      *reinterpret_cast<int32_t*>(static_cast<uint8_t*>(body) + 0xb8) = dist;
      void* parts = carve(4, subCount * 4);
      std::memset(parts, 0, subCount * 4);
      *static_cast<uint32_t*>(parts) = u32(body);
      for (int k = 1; k < subCount; ++k)
        *reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(parts) + k * 4) =
            u32(newObj());
      uint32_t* cTD = static_cast<uint32_t*>(carve(16, 64 * 4));
      std::memset(cTD, 0, 64 * 4);
      uint32_t* recBase = static_cast<uint32_t*>(carve(16, subCount * 16));
      std::memset(recBase, 0, subCount * 16);
      for (int k = 0; k < subCount; ++k) recBase[k * 4] = (uint32_t)cat[k];
      cTD[0xb0 / 4] = u32(recBase);
      car[0] = u32(parts);
      car[0x40 / 4] = u32(cTD);
      car[0x44 / 4] = subCount;
      car[0x4c / 4] = prev;
      return parts;
    };
    auto subObj = [](void* parts, int k) -> void* {
      return reinterpret_cast<void*>(
          *reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(parts) + k * 4));
    };
    auto shown = [](void* p) {
      return (*reinterpret_cast<uint32_t*>(p) & 0x20000000u) != 0;
    };
    auto newTrain = [&](int nCars) -> uint32_t* {
      uint32_t* slot = static_cast<uint32_t*>(carve(16, 0x2b0));
      std::memset(slot, 0, 0x2b0);
      uint32_t* cars =
          static_cast<uint32_t*>(carve(16, nCars * (0x60 / 4) * 4));
      std::memset(cars, 0, nCars * (0x60 / 4) * 4);
      slot[0x8 / 4] = nCars;
      slot[0x298 / 4] = u32(cars);
      return slot;
    };
    auto setFade = [&](uint32_t* slot) -> uint8_t* {
      uint8_t* fb = static_cast<uint8_t*>(carve(16, 0x740));
      std::memset(fb, 0, 0x740);
      slot[0x28 / 4] = u32(fb);
      return fb;
    };
    auto carsOf = [](uint32_t* slot) -> uint32_t* {
      return reinterpret_cast<uint32_t*>(slot[0x298 / 4]);
    };
    auto distStatusOf = [&](uint32_t* slot, int i) -> int32_t {
      return (int32_t)carsOf(slot)[i * (0x60 / 4) + 0x50 / 4];
    };
    auto fadeA = [](uint8_t* fb, int i) -> int32_t {
      return *reinterpret_cast<int32_t*>(fb + i * 4 + 0x704);
    };
    auto fadeB = [](uint8_t* fb, int i) -> int32_t {
      return *reinterpret_cast<int32_t*>(fb + i * 4 + 0x684);
    };

    // ── 1: sign-bit (lodFlags<0) -> full detail; all valid subs shown; fade 0
    {
      uint32_t* slot = newTrain(1);
      uint8_t* fb = setFade(slot);
      void* parts = buildCar(carsOf(slot), 0, 10000, 0, 9, kCatFull);
      slot[0] = 0x80000000u;
      __setdiststatus(slot);
      CHECK(distStatusOf(slot, 0) == 0, "1: sign-bit -> distStatus 0");
      CHECK(shown(subObj(parts, 2)) && shown(subObj(parts, 3)) &&
                shown(subObj(parts, 4)) && shown(subObj(parts, 5)) &&
                shown(subObj(parts, 6)) && shown(subObj(parts, 7)),
            "1: full detail shows LOD 1-6 subs");
      CHECK(!shown(subObj(parts, 8)), "1: invalid-category sub untouched");
      CHECK(fadeA(fb, 0) == 0 && fadeB(fb, 0) == 0, "1: full detail fade 0");
    }

    // ── 2: no 0x20000000/0x10000000 -> all low (2); distStatus-2 visibility
    {
      uint32_t* slot = newTrain(2);
      uint8_t* fb = setFade(slot);
      uint32_t* cars = carsOf(slot);
      void* p[2];
      for (int i = 0; i < 2; ++i) p[i] = buildCar(cars, i, 50000, 0, 9, kCatFull);
      slot[0] = 0;
      __setdiststatus(slot);
      for (int i = 0; i < 2; ++i) {
        void* q = p[i];
        CHECK(distStatusOf(slot, i) == 2, "2: no-flags -> distStatus 2");
        CHECK(!shown(subObj(q, 2)), "2: LOD1 hidden (resetLod 1)");
        CHECK(shown(subObj(q, 3)), "2: LOD2 shown (setLod 2)");
        CHECK(!shown(subObj(q, 4)), "2: LOD3 hidden (resetLod 3)");
        CHECK(!shown(subObj(q, 5)), "2: LOD4 hidden (gate bit31 clear)");
        CHECK(!shown(subObj(q, 6)), "2: LOD5 hidden (gate bit30 clear)");
        CHECK(!shown(subObj(q, 7)), "2: LOD6 hidden (resetLod 6)");
        CHECK(!shown(subObj(q, 8)), "2: invalid sub hidden");
        CHECK(fadeA(fb, i) == 0x80 && fadeB(fb, i) == 0x80, "2: fade 0x80");
      }
    }

    // ── 3: 0x10000000 -> (prev==1?2:1); prev=0 -> medium (1); gates off/on
    {
      // 3a: gates off (bit31=bit30=0)
      {
        uint32_t* slot = newTrain(1);
        setFade(slot);
        void* parts = buildCar(carsOf(slot), 0, 50000, 0, 9, kCatFull);
        slot[0] = 0x10000000u;
        __setdiststatus(slot);
        CHECK(distStatusOf(slot, 0) == 1, "3a: prev=0 -> distStatus 1");
        CHECK(shown(subObj(parts, 2)), "3a: LOD1 shown (setLod 1)");
        CHECK(!shown(subObj(parts, 3)), "3a: LOD2 hidden (resetLod 2)");
        CHECK(!shown(subObj(parts, 4)), "3a: LOD3 hidden (resetLod 3)");
        CHECK(!shown(subObj(parts, 5)), "3a: LOD4 hidden (gate off)");
        CHECK(!shown(subObj(parts, 6)), "3a: LOD5 hidden (gate off)");
        CHECK(shown(subObj(parts, 7)), "3a: LOD6 shown (setLod 6)");
        CHECK(!shown(subObj(parts, 8)), "3a: invalid sub hidden");
      }
      // 3b: gates on (bit31=bit30=1)
      {
        uint32_t* slot = newTrain(1);
        setFade(slot);
        void* parts = buildCar(carsOf(slot), 0, 50000, 0, 9, kCatFull);
        slot[0] = 0x10000000u | 0x8000000u | 0x4000000u;
        __setdiststatus(slot);
        CHECK(distStatusOf(slot, 0) == 1, "3b: prev=0 -> distStatus 1");
        CHECK(shown(subObj(parts, 5)), "3b: LOD4 shown (gate bit31 set)");
        CHECK(shown(subObj(parts, 6)), "3b: LOD5 shown (gate bit30 set)");
      }
    }

    // ── 4: 0x20000000 sort path -> per-rank distStatus (0/2/2)
    {
      uint32_t* slot = newTrain(3);
      setFade(slot);
      uint32_t* cars = carsOf(slot);
      buildCar(cars, 0, 10000, 0, 4, kCatNone);   // d<hideDist -> 0
      buildCar(cars, 1, 50000, 0, 4, kCatNone);   // rank1 -> 2 (budget)
      buildCar(cars, 2, 200000, 0, 4, kCatNone);  // rank0 -> 2 (budget)
      slot[0] = 0x20000000u;
      slot[0x1c / 4] = 30000;     // hideDist
      slot[0x20 / 4] = 150000;    // threshold
      __setdiststatus(slot);
      CHECK(distStatusOf(slot, 0) == 0, "4: d<hideDist -> 0");
      CHECK(distStatusOf(slot, 1) == 2, "4: rank1 -> 2");
      CHECK(distStatusOf(slot, 2) == 2, "4: rank0 -> 2");
    }

    // ── 5: sort path + always-full-detail flag (parts[3]&1) -> 0
    {
      uint32_t* slot = newTrain(2);
      setFade(slot);
      uint32_t* cars = carsOf(slot);
      void* pf = buildCar(cars, 0, 50000, 0, 4, kCatNone);
      buildCar(cars, 1, 60000, 0, 4, kCatNone);
      *reinterpret_cast<uint32_t*>(subObj(pf, 3)) = 1;  // flag bit 0
      slot[0] = 0x20000000u;
      slot[0x1c / 4] = 0;
      slot[0x20 / 4] = 999999;
      __setdiststatus(slot);
      CHECK(distStatusOf(slot, 0) == 0, "5: flagged car -> 0");
      CHECK(distStatusOf(slot, 1) == 2, "5: unflagged -> 2");
    }

    // ── 6: main fade = (d-hideDist)*128/3000 (intdiv) in the bit-29 window
    {
      uint32_t* slot = newTrain(4);
      uint8_t* fb = setFade(slot);
      uint32_t* cars = carsOf(slot);
      buildCar(cars, 0, 90000, 0, 4, kCatNone);
      buildCar(cars, 1, 85000, 0, 4, kCatNone);
      buildCar(cars, 2, 80000, 0, 4, kCatNone);
      buildCar(cars, 3, 68000, 0, 4, kCatNone);   // in [67000, 69999]
      slot[0] = 0x20000000u;
      slot[0x1c / 4] = 67000;     // hideDist
      slot[0x20 / 4] = 95000;     // threshold
      __setdiststatus(slot);
      CHECK(distStatusOf(slot, 3) == 1, "6: rank3 prev=0 -> 1");
      CHECK(fadeA(fb, 3) == 42, "6: fade (68000-67000)*128/3000 = 42");
      CHECK(fadeB(fb, 3) == 42, "6: fade B matches A");
      for (int i = 0; i < 3; ++i)
        CHECK(fadeA(fb, i) == 0x80, "6: out-of-window fade 0x80");
    }

    // ── 7: distStatus-2 cab-view (viewType<2) sub-branch: d<60000 shows
    //    LOD6, d>70000 leaves it hidden (resetLod 6)
    {
      uint32_t* slot = newTrain(2);
      setFade(slot);
      uint32_t* cars = carsOf(slot);
      void* p[2];
      p[0] = buildCar(cars, 0, 50000, 0, 9, kCatFull);   // d<60000
      p[1] = buildCar(cars, 1, 75000, 0, 9, kCatFull);   // d>70000
      slot[0] = 0x20000000u;
      slot[0x1c / 4] = 0;
      slot[0x20 / 4] = 999999;
      __setdiststatus(slot);
      CHECK(distStatusOf(slot, 0) == 2 && distStatusOf(slot, 1) == 2,
            "7: both -> distStatus 2");
      CHECK(shown(subObj(p[0], 7)), "7: d<60000 shows LOD6");
      CHECK(!shown(subObj(p[1], 7)), "7: d>70000 leaves LOD6 hidden");
    }

    // ── 8: fadeA override (d in [60000,70000)) = FCVTZS trunc, A only
    {
      uint32_t* slot = newTrain(1);
      uint8_t* fb = setFade(slot);
      buildCar(carsOf(slot), 0, 60200, 0, 4, kCatNone);   // 200*0.0128f~2.56
      slot[0] = 0x20000000u;
      slot[0x1c / 4] = 0;
      slot[0x20 / 4] = 999999;
      __setdiststatus(slot);
      CHECK(distStatusOf(slot, 0) == 2, "8: distStatus 2");
      CHECK(fadeA(fb, 0) == 2, "8: fadeA trunc(200*0.0128f)=2 (FCVTZS)");
      CHECK(fadeB(fb, 0) == 0x80, "8: override writes A only (B stays 0x80)");
    }

    // ── 9: wide view (viewType>=2) divergent LOD6: d in (18001,60000)
    {
      static GameState state;
      const int32_t viewTypes[2] = { 2, 0 };  // wide, then cab
      for (int t = 0; t < 2; ++t) {
        nativeGameSession() = &state;
        state.viewType = viewTypes[t];
        uint32_t* slot = newTrain(1);
        setFade(slot);
        void* parts = buildCar(carsOf(slot), 0, 30000, 0, 9, kCatFull);
        slot[0] = 0x20000000u;
        slot[0x1c / 4] = 0;
        slot[0x20 / 4] = 999999;
        __setdiststatus(slot);
        CHECK(distStatusOf(slot, 0) == 2, "9: distStatus 2");
        if (t == 0)
          CHECK(!shown(subObj(parts, 7)),
                "9: wide view hides LOD6 for d in (18001,60000)");
        else
          CHECK(shown(subObj(parts, 7)), "9: cab view shows LOD6 for d<60000");
      }
      nativeGameSession() = nullptr;
    }
  }

  // ════════════════════════════════════════════════════════════════════════
  // procBriTrain (0x1b2250) — coupled/linked-train per-car window damping +
  // light-color state machine.  Per car: damp the 11 window values toward the
  // template frame row (templatePtr + frame*0x30) by ±2/call (clamped), then,
  // gated on loadState==2 && carFlags>2, set each window _objctl
  // (partObjects[2..carFlags-1]) RGB+alpha via the +0x00 flag-word state
  // machine.  Offsets/bits/constants cite the disassembly (see native_ports.h).
  // ════════════════════════════════════════════════════════════════════════
  {
    // _britrain (0x788 B): +0x00 index, +0x04 windowData[car0][12], +0x604 frame[0],
    //   +0x684 fadeA[0], +0x704 fadeB[0], +0x784 templatePtr.
    auto newBri = [&](int index, uint32_t* tpl, int frame, int fadeA, int fadeB,
                      const int* wd0) -> uint32_t* {
      uint32_t* bri = static_cast<uint32_t*>(carve(16, 0x788));
      std::memset(bri, 0, 0x788);
      bri[0x0 / 4] = (uint32_t)index;
      for (int e = 0; e < 12; ++e) bri[(0x04 / 4) + e] = (uint32_t)wd0[e];
      bri[0x604 / 4] = (uint32_t)frame;  // car0 frame counter
      bri[0x684 / 4] = (uint32_t)fadeA;  // car0 fadeAlphaA (ViewType>=2)
      bri[0x704 / 4] = (uint32_t)fadeB;  // car0 fadeAlphaB (ViewType<2)
      bri[0x784 / 4] = u32(tpl);         // templatePtr
      return bri;
    };
    // _trainsys (0x2ac B): +0x00 flags (bit30), +0x8 carCount, +0x294 loadState,
    //   +0x298 carArray.
    auto newTrainsys = [&](uint32_t flags, int carCount, int loadState,
                           uint32_t* cars) -> uint32_t* {
      uint32_t* ts = static_cast<uint32_t*>(carve(16, 0x2ac));
      std::memset(ts, 0, 0x2ac);
      ts[0x0 / 4] = flags;
      ts[0x8 / 4] = (uint32_t)carCount;
      ts[0x294 / 4] = (uint32_t)loadState;
      ts[0x298 / 4] = u32(cars);
      return ts;
    };
    // _trainobj (0x60 B): +0x0 partObjects (arena 32-bit ptr array), +0x40 recTable,
    //   +0x44 carFlags.
    auto newCar = [&](uint32_t* cars, int idx, int carFlags, uint32_t* partsArr,
                      uint32_t* recTbl) {
      uint32_t* car = cars + idx * (0x60 / 4);
      std::memset(car, 0, 0x60);
      car[0x0 / 4] = u32(partsArr);
      car[0x40 / 4] = u32(recTbl);
      car[0x44 / 4] = (uint32_t)carFlags;
    };
    // Allocate n _objctls in the arena.  parr = the arena-allocated 32-bit pointer
    // array (for _trainobj.partObjects); host[w] = the w-th _objctl's host pointer
    // (a valid 64-bit pointer into the arena, used only for assertions).  The port
    // loads partObjects as a 32-bit address, so the array itself must live in the
    // low-2GB arena (a stack array would truncate to a dangling 32-bit address).
    auto mkParts = [&](int n, uint32_t** parr, void** host) {
      *parr = static_cast<uint32_t*>(carve(4, n * 4));
      std::memset(*parr, 0, n * 4);
      for (int w = 0; w < n; ++w) {
        host[w] = newObj();
        (*parr)[w] = u32(host[w]);
      }
    };
    auto oRgb = [](void* p, int k) -> int32_t {
      return *reinterpret_cast<int32_t*>(static_cast<uint8_t*>(p) + 0xe8 + 4 * k);
    };
    auto oAlpha = [](void* p) -> float {
      return *reinterpret_cast<float*>(static_cast<uint8_t*>(p) + 0xf4);
    };

    static GameState state;
    nativeGameSession() = &state;
    state.viewType = 2;

    // ── 1: direct-RGB (flag bit16) + ViewType>=2 -> fadeA; damping ─────────
    // wd0 = 0, template row = 100 -> one step: wd[0..10] = 2 (0+2, no clamp).
    // fadeA=200, wd[7]=2 -> alpha=(200*2+0x7f)>>7=4; RGB=wd[4..6]=(2,2,2).
    {
      uint32_t* tpl = static_cast<uint32_t*>(carve(16, 12 * 4));
      std::memset(tpl, 0, 12 * 4);
      for (int e = 0; e < 12; ++e) tpl[e] = 100;
      int wd0[12] = {0,0,0,0,0,0,0,0,0,0,0,0};
      uint32_t* bri = newBri(0, tpl, 0, 200, 100, wd0);
      uint32_t* parr;
      void* host[4];
      mkParts(4, &parr, host);
      objAttr(host[2]) = 0x00010000u;  // bit16: direct RGB
      objAttr(host[3]) = 0x00010000u;
      uint32_t* cars = static_cast<uint32_t*>(carve(16, 0x60));
      newCar(cars, 0, 4, parr, nullptr);
      state.trainsys = newTrainsys(0, 1, 2, cars);
      state.viewType = 2;
      procBriTrain(bri);
      for (int e = 0; e < 11; ++e)
        CHECK(bri[(0x04 / 4) + e] == 2, "1: damping wd[0..10] -> 2");
      for (int w = 2; w < 4; ++w) {
        CHECK(oRgb(host[w], 0) == 2 && oRgb(host[w], 1) == 2 && oRgb(host[w], 2) == 2,
              "1: direct-RGB = wd[4..6]");
        CHECK(oAlpha(host[w]) == 4.0f, "1: alpha (fadeA*wd7+0x7f)>>7 = 4");
      }
    }

    // ── 2: direct-RGB + ViewType<2 -> fadeB (0x1b237a cmp/bls 0x1b2416) ───
    // fadeB=100, wd[7]=2 -> alpha=(100*2+0x7f)>>7=2.
    {
      uint32_t* tpl = static_cast<uint32_t*>(carve(16, 12 * 4));
      std::memset(tpl, 0, 12 * 4);
      for (int e = 0; e < 12; ++e) tpl[e] = 100;
      int wd0[12] = {0,0,0,0,0,0,0,0,0,0,0,0};
      uint32_t* bri = newBri(0, tpl, 0, 200, 100, wd0);
      uint32_t* parr;
      void* host[4];
      mkParts(4, &parr, host);
      objAttr(host[2]) = 0x00010000u;
      objAttr(host[3]) = 0x00010000u;
      uint32_t* cars = static_cast<uint32_t*>(carve(16, 0x60));
      newCar(cars, 0, 4, parr, nullptr);
      state.trainsys = newTrainsys(0, 1, 2, cars);
      state.viewType = 0;
      procBriTrain(bri);
      for (int w = 2; w < 4; ++w)
        CHECK(oAlpha(host[w]) == 2.0f, "2: ViewType<2 uses fadeB -> alpha 2");
    }

    // ── 3: flat-gray (flag bit27, 0x1b232e) -> alpha only, NO objRGB ──────
    // alpha=(fadeA*wd[8]+0x7f)>>7=(200*2+0x7f)>>7=4; RGB stays 0.
    {
      uint32_t* tpl = static_cast<uint32_t*>(carve(16, 12 * 4));
      std::memset(tpl, 0, 12 * 4);
      for (int e = 0; e < 12; ++e) tpl[e] = 100;
      int wd0[12] = {0,0,0,0,0,0,0,0,0,0,0,0};
      uint32_t* bri = newBri(0, tpl, 0, 200, 100, wd0);
      uint32_t* parr;
      void* host[4];
      mkParts(4, &parr, host);
      objAttr(host[2]) = 0x08000000u;  // bit27: flat-gray
      objAttr(host[3]) = 0x08000000u;
      uint32_t* cars = static_cast<uint32_t*>(carve(16, 0x60));
      newCar(cars, 0, 4, parr, nullptr);
      state.trainsys = newTrainsys(0, 1, 2, cars);
      state.viewType = 2;
      procBriTrain(bri);
      for (int w = 2; w < 4; ++w) {
        CHECK(oAlpha(host[w]) == 4.0f, "3: flat-gray alpha 4");
        CHECK(oRgb(host[w], 0) == 0 && oRgb(host[w], 1) == 0 && oRgb(host[w], 2) == 0,
              "3: flat-gray leaves RGB untouched");
      }
    }

    // ── 4: recTable (no flag bits, 0x1b241c): base=*(recTbl+0xb0),
    //    r2=*(base+w*16-0x1c).  w=2 r2=0 -> direct RGB wd[0..2]; w=3 r2=0x8000
    //    -> gray wd[10] (alpha=fadeA); w=4 r2=0x4000 + trainsys bit30 -> gray 0xc0.
    {
      uint32_t* tpl = static_cast<uint32_t*>(carve(16, 12 * 4));
      std::memset(tpl, 0, 12 * 4);
      for (int e = 0; e < 12; ++e) tpl[e] = 100;
      int wd0[12] = {0,0,0,0,0,0,0,0,0,0,0,0};
      uint32_t* bri = newBri(0, tpl, 0, 200, 100, wd0);
      // recTable (0xb0 -> base) + base (per-window 16-B records, r2 @ +w*16-28)
      uint32_t* base = static_cast<uint32_t*>(carve(16, 64));
      std::memset(base, 0, 64);
      base[4 / 4] = 0;        // w=2: r2=0 (direct RGB)
      base[20 / 4] = 0x8000;  // w=3: r2 bit15 (gray wd[10])
      base[36 / 4] = 0x4000;  // w=4: r2 bit14 (gray 0xc0 with bit30 set)
      uint32_t* recTbl = static_cast<uint32_t*>(carve(16, 0xc0));
      std::memset(recTbl, 0, 0xc0);
      recTbl[0xb0 / 4] = u32(base);
      uint32_t* parr;
      void* host[5];
      mkParts(5, &parr, host);
      // no flag bits -> recTable path for w=2,3,4
      uint32_t* cars = static_cast<uint32_t*>(carve(16, 0x60));
      newCar(cars, 0, 5, parr, recTbl);
      state.trainsys = newTrainsys(0x40000000u, 1, 2, cars);  // bit30 set
      state.viewType = 2;
      procBriTrain(bri);
      // w=2: direct RGB wd[0..2]=(2,2,2); alpha=(fadeA*wd[3]+0x7f)>>7=4
      CHECK(oRgb(host[2], 0) == 2 && oRgb(host[2], 1) == 2 && oRgb(host[2], 2) == 2,
            "4: recTable r2=0 -> direct RGB wd[0..2]");
      CHECK(oAlpha(host[2]) == 4.0f, "4: recTable direct-RGB alpha 4");
      // w=3: gray wd[10]=(2,2,2); alpha=fadeA=200 (unmultiplied)
      CHECK(oRgb(host[3], 0) == 2 && oRgb(host[3], 1) == 2 && oRgb(host[3], 2) == 2,
            "4: recTable bit15 -> gray wd[10]");
      CHECK(oAlpha(host[3]) == 200.0f, "4: gray wd[10] alpha=fadeA");
      // w=4: gray 0xc0=(192,192,192); alpha=fadeA=200
      CHECK(oRgb(host[4], 0) == 0xc0 && oRgb(host[4], 1) == 0xc0 && oRgb(host[4], 2) == 0xc0,
            "4: recTable bit14+bit30 -> gray 0xc0");
      CHECK(oAlpha(host[4]) == 200.0f, "4: gray 0xc0 alpha=fadeA");
    }

    // ── 5: getLightInfo (flag bit17, 0x1b239c): R=200,G=0,B=0 -> max=200,
    //    R'=int(200*128/(200*4/3))=96, G'=B'=0; alpha=(fadeB*wd[9]+0x7f)>>7=2.
    {
      uint32_t* tpl = static_cast<uint32_t*>(carve(16, 12 * 4));
      std::memset(tpl, 0, 12 * 4);
      for (int e = 0; e < 12; ++e) tpl[e] = 100;
      int wd0[12] = {0,0,0,0,0,0,0,0,0,0,0,0};
      uint32_t* bri = newBri(0, tpl, 0, 200, 100, wd0);
      uint32_t* parr;
      void* host[4];
      mkParts(4, &parr, host);
      objAttr(host[2]) = 0x00020000u;  // bit17: getLightInfo
      objAttr(host[3]) = 0x00020000u;
      uint32_t* cars = static_cast<uint32_t*>(carve(16, 0x60));
      newCar(cars, 0, 4, parr, nullptr);
      state.trainsys = newTrainsys(0, 1, 2, cars);
      state.viewType = 2;
      std::memset(state.lightinfoData, 0, sizeof(state.lightinfoData));
      float R = 200.0f, G = 0.0f, B = 0.0f;
      std::memcpy(state.lightinfoData + 0x30, &R, 4);
      std::memcpy(state.lightinfoData + 0x34, &G, 4);
      std::memcpy(state.lightinfoData + 0x38, &B, 4);
      procBriTrain(bri);
      for (int w = 2; w < 4; ++w) {
        CHECK(oRgb(host[w], 0) == 96 && oRgb(host[w], 1) == 0 && oRgb(host[w], 2) == 0,
              "5: getLightInfo RGB = (96,0,0)");
        CHECK(oAlpha(host[w]) == 2.0f, "5: getLightInfo alpha (fadeB*wd9+0x7f)>>7 = 2");
      }
    }

    // ── 6: loadState != 2 (0x1b22ee beq) -> damping only, no window setup ─
    {
      uint32_t* tpl = static_cast<uint32_t*>(carve(16, 12 * 4));
      std::memset(tpl, 0, 12 * 4);
      for (int e = 0; e < 12; ++e) tpl[e] = 100;
      int wd0[12] = {0,0,0,0,0,0,0,0,0,0,0,0};
      uint32_t* bri = newBri(0, tpl, 0, 200, 100, wd0);
      uint32_t* parr;
      void* host[4];
      mkParts(4, &parr, host);
      objAttr(host[2]) = 0x00010000u;
      uint32_t* cars = static_cast<uint32_t*>(carve(16, 0x60));
      newCar(cars, 0, 4, parr, nullptr);
      state.trainsys = newTrainsys(0, 1, 0, cars);  // loadState 0 (not 2)
      state.viewType = 2;
      procBriTrain(bri);
      CHECK(bri[(0x04 / 4) + 0] == 2, "6: loadState!=2 still damps");
      CHECK(oRgb(host[2], 0) == 0 && oAlpha(host[2]) == 0.0f,
            "6: loadState!=2 skips window setup");
    }

    // ── 7: carFlags <= 2 (0x1b2314 bls) -> damping only, no window setup ──
    {
      uint32_t* tpl = static_cast<uint32_t*>(carve(16, 12 * 4));
      std::memset(tpl, 0, 12 * 4);
      for (int e = 0; e < 12; ++e) tpl[e] = 100;
      int wd0[12] = {0,0,0,0,0,0,0,0,0,0,0,0};
      uint32_t* bri = newBri(0, tpl, 0, 200, 100, wd0);
      uint32_t* parr;
      void* host[4];
      mkParts(4, &parr, host);
      objAttr(host[2]) = 0x00010000u;
      uint32_t* cars = static_cast<uint32_t*>(carve(16, 0x60));
      newCar(cars, 0, 2, parr, nullptr);  // carFlags 2 (<= 2)
      state.trainsys = newTrainsys(0, 1, 2, cars);
      state.viewType = 2;
      procBriTrain(bri);
      CHECK(bri[(0x04 / 4) + 0] == 2, "7: carFlags<=2 still damps");
      CHECK(oRgb(host[2], 0) == 0 && oAlpha(host[2]) == 0.0f,
            "7: carFlags<=2 skips window setup");
    }

    nativeGameSession() = nullptr;
  }

  // ════════════════════════════════════════════════════════════════════════
  // procTrainModel (0x1b4a8c): the train-model render driver. 3 _trainsys
  // slots; per slot: unloadCountdown decrement (teardown at 0), gate
  // (carCount!=0 && loadState==2), animState dispatch (PATH_A headmark
  // @0x3e/0x9c, PATH_B @0x43-0x45/0xa1-0xa3 gated by pathGate&~2), shared
  // tail. The headmark state machine (hm_cnt/hm_pat/pathValue) is the new
  // logic; the tail calls the already-locked __setdiststatus/_lightscale/
  // procBriTrain/initLvlTxmTexture.
  // ════════════════════════════════════════════════════════════════════════
  {
    // 3-slot _trainsys base; slot 0 is the test slot, slots 1-2 inactive
    // (zeroed: carCount 0, countdown 0 -> skipped by the gate).
    uint32_t* tsBase = static_cast<uint32_t*>(carve(16, 3 * 0x2ac));
    std::memset(tsBase, 0, 3 * 0x2ac);
    uint32_t* slot0 = tsBase;
    // A valid car (0x60 B) satisfying the tail's callees with minimal data:
    //  parts[0]/[1] valid _objctl (__settrainattr pass 1, carFlags=2), car
    //  body Z @+0xb8 for _lightscale/__setdiststatus, +0x40 recTable (recBase
    //  @+0xb0 = 0), +0x44 carFlags=2 (sub loop empty; __settrainobjlink
    //  early-returns), +0x3c p=0 (initLvlTxmTexture skipped), null bright/dim
    //  lights (_lightscale skips).
    auto mkCar = [&]() -> uint32_t* {
      uint32_t* parts = static_cast<uint32_t*>(carve(4, 2 * 4));
      parts[0] = u32(newObj());
      *reinterpret_cast<int32_t*>(
          static_cast<uint8_t*>(reinterpret_cast<void*>(parts[0])) + 0xb8) = 10000;
      parts[1] = u32(newObj());
      uint32_t* ctd = static_cast<uint32_t*>(carve(16, (0xb0 / 4 + 2) * 4));
      std::memset(ctd, 0, (0xb0 / 4 + 2) * 4);
      uint32_t* cars = static_cast<uint32_t*>(carve(16, (0x60 / 4) * 4));
      std::memset(cars, 0, (0x60 / 4) * 4);
      cars[0x0 / 4] = u32(parts);
      cars[0x3c / 4] = 0;                 // p -> initLvlTxmTexture skip
      cars[0x40 / 4] = u32(ctd);          // recTable (recBase @+0xb0 = 0)
      cars[0x44 / 4] = 2;                 // carFlags / subCount
      return cars;
    };
    // A _britrain buffer: bri[0]=0 (index -> slot 0), templatePtr=0 so
    // procBriTrain's per-car loop is a no-op; large enough for __setdiststatus
    // to write fA/fB (+0x704/+0x684).
    auto mkBri = [&]() -> uint32_t* {
      uint32_t* bri = static_cast<uint32_t*>(carve(16, 0x788));
      std::memset(bri, 0, 0x788);
      bri[0] = 0;
      bri[0x784 / 4] = 0;
      return bri;
    };
    // configure slot 0 for a dispatch/steady/init test.
    auto cfg = [&](int carCount, int loadState, int animState, int pathGate) {
      std::memset(slot0, 0, 0x2ac);
      uint32_t* cars = mkCar();
      uint32_t* bri = mkBri();
      slot0[0x0 / 4] = 0;                     // lodFlags
      slot0[0x8 / 4] = (uint32_t)carCount;
      slot0[0x14 / 4] = (uint32_t)pathGate;
      slot0[0x28 / 4] = u32(bri);             // bri / fadeBase
      slot0[0x294 / 4] = (uint32_t)loadState;
      slot0[0x298 / 4] = u32(cars);
      slot0[0x2c / 4] = (uint32_t)animState;
    };

    static GameState state;
    state.trainsys = tsBase;
    state.trainFileTbl = nullptr;
    nativeGameSession() = &state;
    state.viewType = 0;
    // Bind proc_train_model_detail fixture globals (the impl reads these,
    // not state.trainsys directly). Build the pattern table at 0x4235b0
    // layout: table[pat + F/4] for field offset F.
    {
      using namespace dgf::proc_train_model_detail;
      static int32_t patTable[14 * 56];
      std::memset(patTable, 0, sizeof(patTable));
      for (int p = 0; p < 14; ++p) {
        patTable[p + 0x48 / 4] = kHmAInit[p];
        patTable[p + 0x80 / 4] = kHmADur[p];
        if (p < 4) {
          patTable[p + 0xb8 / 4] = kHmCBInit[p];
          patTable[p + 0xc8 / 4] = kHmBDur[p];
          patTable[p + 0xd8 / 4] = kHmBInit[p];
        }
      }
      g_trainBase = tsBase;
      g_hmCnt = state.hm_cnt;
      g_hmPat = state.hm_pat;
      g_patTable = patTable;
      s_XfreeN = [](uint32_t* ptr) { if (ptr) *ptr = 0; };
    }

    // ── gate: carCount 0 -> slot skipped, headmark state untouched ──
    {
      state.hm_cnt[0] = 7; state.hm_pat[0] = 3;
      std::memset(slot0, 0, 0x2ac);
      slot0[0x2c / 4] = 0x3e;                 // PATH_A animState
      procTrainModel();
      CHECK(state.hm_cnt[0] == 7, "gate carCount=0: hm_cnt untouched");
      CHECK(state.hm_pat[0] == 3, "gate carCount=0: hm_pat untouched");
    }
    // ── gate: loadState != 2 -> slot skipped ──
    {
      state.hm_cnt[0] = 5; state.hm_pat[0] = 1;
      cfg(1, 0, 0x3e, 0);                     // carCount 1, loadState 0
      procTrainModel();
      CHECK(state.hm_cnt[0] == 5, "gate loadState!=2: hm_cnt untouched");
      CHECK(state.hm_pat[0] == 1, "gate loadState!=2: hm_pat untouched");
    }
    // ── countdown decrement (2 -> 1), no teardown, gate skips (carCount 0) ──
    {
      state.hm_cnt[0] = 2; state.hm_pat[0] = 0;
      std::memset(slot0, 0, 0x2ac);
      slot0[0x24 / 4] = 2;                    // unloadCountdown
      slot0[0x2c / 4] = 0x3e;
      procTrainModel();
      CHECK(slot0[0x24 / 4] == 1, "countdown 2 -> 1");
      CHECK(state.hm_cnt[0] == 2, "countdown path: hm_cnt untouched (gate skip)");
    }
    // ── teardown (countdown 1 -> 0): carArray nulled, countdown 0 ──
    {
      std::memset(slot0, 0, 0x2ac);
      slot0[0x24 / 4] = 1;
      slot0[0x8 / 4] = 1;
      slot0[0x298 / 4] = 0x12345678u;         // carArray (nulled by teardown)
      procTrainModel();
      CHECK(slot0[0x24 / 4] == 0, "teardown: countdown -> 0");
      CHECK(slot0[0x298 / 4] == 0, "teardown: carArray freed");
    }
    // ── PATH_A steady: hm_cnt++ (below kHmADur[0]=480) ──
    {
      state.hm_cnt[0] = 5; state.hm_pat[0] = 0;
      cfg(1, 2, 0x3e, 0);
      procTrainModel();
      CHECK(state.hm_cnt[0] == 6, "PATH_A steady: hm_cnt 5 -> 6");
      CHECK(state.hm_pat[0] == 0, "PATH_A steady: hm_pat stays 0");
    }
    // ── PATH_A wrap: hm_cnt reaches kHmADur[0]=480 -> advance pat, reset cnt ──
    {
      state.hm_cnt[0] = 479; state.hm_pat[0] = 0;
      cfg(1, 2, 0x3e, 0);
      procTrainModel();
      CHECK(state.hm_cnt[0] == 0, "PATH_A wrap: hm_cnt reset 0");
      CHECK(state.hm_pat[0] == 1, "PATH_A wrap: hm_pat 0 -> 1");
    }
    // ── PATH_A end wrap: kHmADur[hm_pat+1]<0 -> pat=0, cnt=0 ──
    // kHmADur[11]=30, kHmADur[12]=-1: hm_pat=11 -> 12, kHmADur[12]<0 -> wrap.
    {
      state.hm_cnt[0] = 29; state.hm_pat[0] = 11;
      cfg(1, 2, 0x3e, 0);
      procTrainModel();
      CHECK(state.hm_cnt[0] == 0, "PATH_A end wrap: hm_cnt reset 0");
      CHECK(state.hm_pat[0] == 0, "PATH_A end wrap: hm_pat -> 0");
    }
    // ── PATH_A init (hm_cnt 0): pathValue=kHmAInit[hm_pat], then steady ──
    {
      state.hm_cnt[0] = 0; state.hm_pat[0] = 5;   // kHmAInit[5]=5
      cfg(1, 2, 0x3e, 0);
      procTrainModel();
      CHECK(slot0[0x18 / 4] == (uint32_t)kHmAInit[5], "PATH_A init: pathValue=kHmAInit[5]");
      CHECK(state.hm_cnt[0] == 1, "PATH_A init: hm_cnt 0 -> 1");
      CHECK(state.hm_pat[0] == 5, "PATH_A init: hm_pat stays 5");
    }
    // ── PATH_B steady (animState 0x43): hm_cnt++ (below kHmBDur[0]=300) ──
    {
      state.hm_cnt[0] = 5; state.hm_pat[0] = 0;
      cfg(1, 2, 0x43, 0);
      procTrainModel();
      CHECK(state.hm_cnt[0] == 6, "PATH_B steady: hm_cnt 5 -> 6");
      CHECK(state.hm_pat[0] == 0, "PATH_B steady: hm_pat stays 0");
    }
    // ── PATH_B wrap: kHmBDur[hm_pat+1]>=0 -> cnt=0 (pat advanced) ──
    {
      state.hm_cnt[0] = 299; state.hm_pat[0] = 0;   // kHmBDur[0]=300
      cfg(1, 2, 0x43, 0);
      procTrainModel();
      CHECK(state.hm_cnt[0] == 0, "PATH_B wrap: hm_cnt reset 0");
      CHECK(state.hm_pat[0] == 1, "PATH_B wrap: hm_pat 0 -> 1");
    }
    // ── PATH_B end wrap: kHmBDur[hm_pat+1]<0 -> pat=0, cnt=0 ──
    // kHmBDur[1]=300, kHmBDur[2]=-1: hm_pat=1 -> 2, kHmBDur[2]<0 -> wrap.
    {
      state.hm_cnt[0] = 299; state.hm_pat[0] = 1;
      cfg(1, 2, 0x43, 0);
      procTrainModel();
      CHECK(state.hm_cnt[0] == 0, "PATH_B end wrap: hm_cnt reset 0");
      CHECK(state.hm_pat[0] == 0, "PATH_B end wrap: hm_pat -> 0");
    }
    // ── dispatch: animState 0x9c is PATH_A (via the >0x45 branch) ──
    {
      state.hm_cnt[0] = 5; state.hm_pat[0] = 0;
      cfg(1, 2, 0x9c, 0);
      procTrainModel();
      CHECK(state.hm_cnt[0] == 6, "dispatch 0x9c: PATH_A steady hm_cnt 5 -> 6");
    }
    // ── dispatch: animState 0xa1 is PATH_B (via the >0x45 branch) ──
    {
      state.hm_cnt[0] = 5; state.hm_pat[0] = 0;
      cfg(1, 2, 0xa1, 3);                  // pathGate 3, &~2 = 1 != 0 -> PATH_B
      procTrainModel();
      CHECK(state.hm_cnt[0] == 6, "dispatch 0xa1: PATH_B steady hm_cnt 5 -> 6");
    }
    // ── dispatch: animState 0x50 (not A, not B) -> tail only, headmark
    //    untouched ──
    {
      state.hm_cnt[0] = 9; state.hm_pat[0] = 2;
      cfg(1, 2, 0x50, 0);
      procTrainModel();
      CHECK(state.hm_cnt[0] == 9, "dispatch 0x50: hm_cnt untouched");
      CHECK(state.hm_pat[0] == 2, "dispatch 0x50: hm_pat untouched");
    }
    // ── PATH_B init pathGate: &~2!=0 -> kHmBInit; ==0 -> kHmCBInit ──
    {
      state.hm_cnt[0] = 0; state.hm_pat[0] = 0;   // kHmBInit[0]=2
      cfg(1, 2, 0x43, 3);                  // pathGate 3, &~2 = 1 -> kHmBInit
      procTrainModel();
      CHECK(slot0[0x18 / 4] == (uint32_t)kHmBInit[0], "PATH_B init gate!=0: pathValue=kHmBInit[0]");
    }
    {
      state.hm_cnt[0] = 0; state.hm_pat[0] = 1;   // kHmCBInit[1]=1
      cfg(1, 2, 0x43, 2);                  // pathGate 2, &~2 = 0 -> kHmCBInit
      procTrainModel();
      CHECK(slot0[0x18 / 4] == (uint32_t)kHmCBInit[1], "PATH_B init gate==0: pathValue=kHmCBInit[1]");
    }
    {
      state.hm_cnt[0] = 0; state.hm_pat[0] = 2;   // kHmBInit[2]=-1 (< 0)
      cfg(1, 2, 0x43, 3);                  // pathGate 3, &~2 = 1 -> kHmBInit
      procTrainModel();
      CHECK(slot0[0x18 / 4] == 0, "PATH_B init gate!=0: kHmBInit[2]<0, pathValue stays 0");
    }

    nativeGameSession() = nullptr;
  }

  // ════════════════════════════════════════════════════════════════════════
  // procGameSp (0x1d1be1): the game-sprite HUD driver. Gated on
  // queueGameSpState (0x6d4b9c != 0); animates the speed-meter/title fade
  // (gameSpAnim, 0x6d4ba0) by +4 (gameSpFlg==1) or -4 (else) per frame,
  // clamped 0..0x80, then runs the 20 sub-proc HUD chain (stubs here).
  // ════════════════════════════════════════════════════════════════════════
  {
    static GameState state;
    std::memset(&state, 0, sizeof(state));
    nativeGameSession() = &state;

    // ── gate: queueGameSpState == 0 -> no-op (gameSpAnim untouched) ──
    {
      state.queueGameSpState = 0;
      state.gameSpFlg = 1;
      state.gameSpAnim = 50;
      procGameSp();
      CHECK(state.gameSpAnim == 50, "gate off: gameSpAnim untouched");
    }
    // ── animate up: gameSpFlg==1 -> +4 ──
    {
      state.queueGameSpState = 1;
      state.gameSpFlg = 1;
      state.gameSpAnim = 100;
      procGameSp();
      CHECK(state.gameSpAnim == 104, "animate up: 100 -> 104");
    }
    // ── animate up clamp: 126 + 4 = 130 > 0x80 -> 128 ──
    {
      state.queueGameSpState = 1;
      state.gameSpFlg = 1;
      state.gameSpAnim = 126;
      procGameSp();
      CHECK(state.gameSpAnim == 128, "animate up clamp: 126 -> 128");
    }
    // ── animate up at clamp: 128 + 4 = 132 -> 128 ──
    {
      state.queueGameSpState = 1;
      state.gameSpFlg = 1;
      state.gameSpAnim = 128;
      procGameSp();
      CHECK(state.gameSpAnim == 128, "animate up at clamp: 128 stays");
    }
    // ── animate down: gameSpFlg!=1 -> -4 ──
    {
      state.queueGameSpState = 1;
      state.gameSpFlg = 0;
      state.gameSpAnim = 10;
      procGameSp();
      CHECK(state.gameSpAnim == 6, "animate down: 10 -> 6");
    }
    // ── animate down clamp: 2 - 4 = -2 < 0 -> 0 ──
    {
      state.queueGameSpState = 1;
      state.gameSpFlg = 0;
      state.gameSpAnim = 2;
      procGameSp();
      CHECK(state.gameSpAnim == 0, "animate down clamp: 2 -> 0");
    }
    // ── animate down at 0: 0 - 4 = -4 -> 0 ──
    {
      state.queueGameSpState = 1;
      state.gameSpFlg = 0;
      state.gameSpAnim = 0;
      procGameSp();
      CHECK(state.gameSpAnim == 0, "animate down at 0: stays 0");
    }

    nativeGameSession() = nullptr;
  }

  // ════════════════════════════════════════════════════════════════════════
  // procTeitsuTeisoku (0x1dafb4) + ProcStationStart (0x1d9258): the two
  // table-dispatch HUD drivers. Gated on the mode != -1; dispatch
  // TeitsuTeisokuFunc[ttMode](1) / StStartFunc[stStartMode](1). The leaves are
  // the leaf-trace stubs (hudLeafTrace).
  // ════════════════════════════════════════════════════════════════════════
  {
    static GameState state;
    std::memset(&state, 0, sizeof(state));
    nativeGameSession() = &state;

    // ── procTeitsuTeisoku: ttMode == -1 -> no dispatch (trace untouched) ──
    {
      hudLeafTrace() = 0;
      state.ttMode = -1;
      procTeitsuTeisoku();
      CHECK(hudLeafTrace() == 0, "TT gate: ttMode -1 -> no dispatch");
    }
    // ── procTeitsuTeisoku: ttMode 0/1/2 -> InProc/PassPoint/OutProc ──
    {
      state.ttMode = 0;
      procTeitsuTeisoku();
      CHECK(hudLeafTrace() == 0x1da220, "TT mode 0 -> InProc_TeitsuTeisoku");
      state.ttMode = 1;
      procTeitsuTeisoku();
      CHECK(hudLeafTrace() == 0x1da734,
            "TT mode 1 -> PassPointProc_TeitsuTeisoku");
      state.ttMode = 2;
      procTeitsuTeisoku();
      CHECK(hudLeafTrace() == 0x1db1c5, "TT mode 2 -> OutProc_TeitsuTeisoku");
    }
    // ── procTeitsuTeisoku: ttMode 3 -> nullptr table entry (no dispatch) ──
    {
      hudLeafTrace() = 0;
      state.ttMode = 3;
      procTeitsuTeisoku();
      CHECK(hudLeafTrace() == 0, "TT mode 3 -> nullptr entry, no dispatch");
    }

    // ── ProcStationStart: stStartMode == -1 -> no dispatch ──
    {
      hudLeafTrace() = 0;
      state.stStartMode = -1;
      ProcStationStart();
      CHECK(hudLeafTrace() == 0, "StStart gate: -1 -> no dispatch");
    }
    // ── ProcStationStart: stStartMode 0/1 -> InProc/OutProc_StationStart ──
    {
      state.stStartMode = 0;
      ProcStationStart();
      CHECK(hudLeafTrace() == 0x1d8918, "StStart mode 0 -> InProc_StationStart");
      state.stStartMode = 1;
      ProcStationStart();
      CHECK(hudLeafTrace() == 0x1d8cf8, "StStart mode 1 -> OutProc_StationStart");
    }

    nativeGameSession() = nullptr;
  }

  if (failures == 0) std::printf("train_native_ports_test: PASS\n");
  return failures == 0 ? 0 : 1;
}
