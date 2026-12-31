// tests/gfx_train_objctl_test.cpp
//
// Byte-exact layout check for the _objctl per-object render-control struct
// (src/graphics/train_objctl.h). The struct is the unit the L4 train-object
// producer chain (procTrainModel -> __settrainobjlink -> objLinkPdb ->
// __procobjectall -> __rendobj) operates on; __procobjectall (0x20174c) steps
// the global objctl..obj_end array by 0x130, so the size MUST be exactly 0x130
// (288 B) and every mapped field MUST sit at its source offset. The header's
// static_asserts lock this at compile time; this test re-asserts it at runtime
// (an explicit ctest entry) and checks a default object is all-zero (the
// cull-command state __rendobj emits when an object is culled).

#include "../src/graphics/train_objctl.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>

using dgf::gfx::TrainObjCtl;

static int g_fails = 0;
static int g_checks = 0;

static int Check(bool ok, const char* what) {
  ++g_checks;
  if (!ok) {
    std::printf("FAIL: %s\n", what);
    ++g_fails;
  }
  return ok ? 1 : 0;
}

int main() {
  // The stride is the critical invariant.
  Check(sizeof(TrainObjCtl) == 0x130, "TrainObjCtl is 0x130 (288) bytes");

  // Every mapped field at its source offset.
  Check(offsetof(TrainObjCtl, flags) == 0x00, "flags @ +0x00");
  Check(offsetof(TrainObjCtl, hWinGroup) == 0x04, "hWinGroup @ +0x04");
  Check(offsetof(TrainObjCtl, v) == 0x10, "v @ +0x10");
  Check(offsetof(TrainObjCtl, scale) == 0x20, "scale @ +0x20");
  Check(offsetof(TrainObjCtl, trans) == 0x30, "trans @ +0x30");
  Check(offsetof(TrainObjCtl, localMatrix) == 0x50, "localMatrix @ +0x50");
  Check(offsetof(TrainObjCtl, worldMatrix) == 0x80, "worldMatrix @ +0x80");
  Check(offsetof(TrainObjCtl, bboxX) == 0xb0, "bboxX @ +0xb0");
  Check(offsetof(TrainObjCtl, bboxY) == 0xb4, "bboxY @ +0xb4");
  Check(offsetof(TrainObjCtl, bboxDepth) == 0xb8, "bboxDepth @ +0xb8");
  Check(offsetof(TrainObjCtl, outOfBounds) == 0xbc, "outOfBounds @ +0xbc");
  Check(offsetof(TrainObjCtl, vtableFn) == 0xc0, "vtableFn @ +0xc0");
  Check(offsetof(TrainObjCtl, computedFlag) == 0xc4, "computedFlag @ +0xc4");
  Check(offsetof(TrainObjCtl, dataIdx) == 0xd0, "dataIdx @ +0xd0");
  Check(offsetof(TrainObjCtl, modelPtr) == 0xd4, "modelPtr @ +0xd4");
  Check(offsetof(TrainObjCtl, datPtr) == 0xd8, "datPtr @ +0xd8");
  Check(offsetof(TrainObjCtl, bound) == 0xdc, "bound @ +0xdc");
  Check(offsetof(TrainObjCtl, parent) == 0xe0, "parent @ +0xe0");
  Check(offsetof(TrainObjCtl, subObjArray) == 0xe4, "subObjArray @ +0xe4");
  Check(offsetof(TrainObjCtl, color) == 0xe8, "color @ +0xe8");
  Check(offsetof(TrainObjCtl, uvOffset) == 0x110, "uvOffset @ +0x110");
  Check(offsetof(TrainObjCtl, subHandle) == 0x118, "subHandle @ +0x118");
  Check(offsetof(TrainObjCtl, objectId) == 0x11c, "objectId @ +0x11c");
  Check(offsetof(TrainObjCtl, light) == 0x120, "light @ +0x120");
  Check(offsetof(TrainObjCtl, modeIndex) == 0x124, "modeIndex @ +0x124");

  // A default-constructed _objctl is all-zero (the cull-command state: objectId
  // 0, subObjPtr 0, visible 0, modeIndex 3 is set by the producer, not the
  // default). The all-zero default is what a freshly-allocated array slot holds
  // before the driver chain fills it.
  TrainObjCtl o;
  const uint8_t* p = reinterpret_cast<const uint8_t*>(&o);
  bool allZero = true;
  for (size_t i = 0; i < sizeof(TrainObjCtl); ++i)
    if (p[i] != 0) allZero = false;
  Check(allZero, "default TrainObjCtl is all-zero");

  if (g_fails == 0)
    std::printf("ALL OK (train_objctl: %d layout + default checks)\n", g_checks);
  return g_fails == 0 ? 0 : 1;
}
