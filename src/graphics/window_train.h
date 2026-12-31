// window_train.h — the byte-exact port of the original's windowSetTrain (0x1b4520),
// the train-window (UV-scroll) updater.
//
// The original's windowSetTrain(index, speed) updates the UV offset (the ST offset)
// of each car's objctl based on the train's speed (the "train window scroll" effect —
// the train windows scroll as the train moves). For the given train slot (the _trainsys
// array, 0x6d0ce8, 0x2ac stride), it:
//   - reads the objctl list base (+0x298; non-null to proceed) and the car count
//     (+0x8; >0 to proceed);
//   - for each car (the car array, 0x60 stride), reads the 2 objctl pointers
//     (+0x2c/+0x30) and, per objctl:
//       - uv = objctl->uvOffset[0] (+0x110);
//       - f = speed + uv (or uv - speed when the flag at (+0x134 + car*4) < 1);
//       - wraps f into [0,1): if f <= 0.0, f += 1.0; if f >= 1.0, f -= 1.0;
//       - objSTOffsetSet(objctl, f, 0.0) — sets uvOffset[0] = f (+0x110) and
//         uvOffset[1] = 0.0 (+0x114).
//
// The wrap constants are confirmed from the literal pool (0x1b45b0 = 0x00000000 = 0.0f;
// the 1.0f is the s16 = 0x3f800000 immediate). The pc base for the vldr is addr+4
// (the Thumb-convention quirk, same as procRilTrain), so the first comparison is
// against 0.0f (not the 273.94f at 0x1b45b4 that an addr+8 base would read).
//
// Only the mapped offsets are pinned (+0x8 carCount, +0x134 flags, +0x298 objctlListBase
// for the slot; +0x2c/+0x30 objctl pointers for the car; +0x110 uvOffset for the objctl);
// the rest is reserved. The port takes an explicit TrainsysSlot* (the trainsys slot) so
// the production wiring (native_ports.h) passes the live GameState::trainsys[index] —
// NOT a private global. The call recording stays in the riltrain.h dispatcher seam
// (windowSetTrainLog); this port does NOT log (avoiding the name conflict).
#pragma once

#include <cstddef>
#include <cstdint>

#include "train_objctl.h"  // TrainObjCtl (uvOffset[2] @ +0x110)

namespace dgf {
namespace gfx {

// ---------------------------------------------------------------------------
// The _trainsys slot (0x2ac stride). The 3 mapped offsets (the car count, the
// flags array, the objctl list base) + the rest reserved.
// ---------------------------------------------------------------------------

struct TrainsysSlot {
  uint32_t pad0[2] = {0, 0};    // +0x00..0x07 reserved
  int32_t carCount = 0;         // +0x08 (the car count; >0 to proceed)
  uint32_t res0c = 0;           // +0x0c reserved
  float slotScale = 0.0f;       // +0x10 (the per-slot scale float, 0x1b4f78)
  int32_t flags = 0;            // +0x14 (flags & ~2 selects the E257 pattern)
  int32_t patternIndex = 0;     // +0x18 (headmark tables; __settrainobjlink B1)
  uint32_t res1c[2] = {0};      // +0x1c..0x23 reserved
  int32_t unloadCountdown = 0;  // +0x24 (dec per frame; <= 0 -> teardown)
  uint32_t briTrain = 0;        // +0x28 (_britrain* u32 token; != 0 -> procBriTrain)
  int32_t animState = 0;        // +0x2c (the headmark/animation switch key)
  uint32_t res30[65] = {0};     // +0x30..0x133 reserved (260 bytes)
  int32_t flags0 = 0;           // +0x134 (the first flag; the flags are at +0x134 + car*4)
  uint32_t res138[32] = {0};    // +0x138..0x1b7 reserved (128 bytes)
  uint32_t wgpGroup = 0;        // +0x1b8 (the WgpGetWin window-group ptr, u32 token)
  uint32_t fileQueueBase = 0;   // +0x1bc (the file-queue array base, u32 token)
  uint32_t res1c0[3] = {0};     // +0x1c0..0x1cb reserved
  uint32_t fileHandles[12] = {0};  // +0x1cc..0x1fb (teardown: (*h)->+0x28 = 0; h = 0)
  uint32_t res1fc[36] = {0};    // +0x1fc..0x28b reserved (144 bytes)
  int32_t handleCount = 0;      // +0x28c (teardown unroll bound, <= 12)
  int32_t fileQueueID = 0;      // +0x290 (CdCancelQueueFileByID arg in teardown)
  int32_t loadState = 0;        // +0x294 (gate: == 2 = ready)
  uint32_t objctlListBase = 0;  // +0x298 (carArray — the objctl list base)
  uint32_t res29c[3] = {0};     // +0x29c..0x2a7 reserved
  uint32_t objectIdBase = 0;    // +0x2a8 (every objctl +0x11c objectId write is
                                //   base + (idx + carSlot*0x20)*2 — __settrainobjlink)
};

static_assert(sizeof(TrainsysSlot) == 0x2ac, "the _trainsys stride is 0x2ac");
static_assert(offsetof(TrainsysSlot, carCount) == 0x08, "carCount @ +0x08");
static_assert(offsetof(TrainsysSlot, flags0) == 0x134, "flags @ +0x134");
static_assert(offsetof(TrainsysSlot, objctlListBase) == 0x298, "objctlListBase @ +0x298");
static_assert(offsetof(TrainsysSlot, flags) == 0x14, "flags @ +0x14");
static_assert(offsetof(TrainsysSlot, patternIndex) == 0x18, "patternIndex @ +0x18");
static_assert(offsetof(TrainsysSlot, unloadCountdown) == 0x24, "unloadCountdown @ +0x24");
static_assert(offsetof(TrainsysSlot, briTrain) == 0x28, "briTrain @ +0x28");
static_assert(offsetof(TrainsysSlot, animState) == 0x2c, "animState @ +0x2c");
static_assert(offsetof(TrainsysSlot, fileQueueBase) == 0x1bc, "fileQueueBase @ +0x1bc");
static_assert(offsetof(TrainsysSlot, fileHandles) == 0x1cc, "fileHandles @ +0x1cc");
static_assert(offsetof(TrainsysSlot, handleCount) == 0x28c, "handleCount @ +0x28c");
static_assert(offsetof(TrainsysSlot, fileQueueID) == 0x290, "fileQueueID @ +0x290");
static_assert(offsetof(TrainsysSlot, loadState) == 0x294, "loadState @ +0x294");
static_assert(offsetof(TrainsysSlot, objectIdBase) == 0x2a8, "objectIdBase @ +0x2a8");
static_assert(offsetof(TrainsysSlot, slotScale) == 0x10, "slotScale @ +0x10");
static_assert(offsetof(TrainsysSlot, wgpGroup) == 0x1b8, "wgpGroup @ +0x1b8");

// The car record (0x60 stride). The objctl handles __disptrain (0x1b4ee8)
// consumes (the disptrain_cararray.md brief): the partObjects list +0x00, the
// body pair +0x04/+0x08 (objMatrix + the 0x800000 flag OR; objRotAbsI), the
// window pair +0x2c/+0x30 (windowSetTrain's UV scroll), the ST-offset pair
// +0x34/+0x38 (objSTOffsetSet), the carTypeDef +0x3c (->+0x24 length,
// ->+0x28/+0x2c coupling), the objctl count +0x40, and the cant sign +0x48.
// All cross-record pointers are u32 tokens (a 32-bit byte-layout mirror).
struct TrainCar {
  uint32_t objctlList = 0;  // +0x00 (the partObjects _objctl* array, u32 token)
  uint32_t objctlBody1 = 0; // +0x04 (objctl* token: the 0x800000 flag OR + objMatrix)
  uint32_t objctlBody2 = 0; // +0x08 (objctl* token: the objRotAbsI target)
  uint32_t pad0c[8] = {0};  // +0x0c..0x2b reserved (32 bytes)
  uint32_t objctlA = 0;     // +0x2c (objctl* token 1; windowSetTrain UV scroll)
  uint32_t objctlB = 0;     // +0x30 (objctl* token 2)
  uint32_t stPair0 = 0;     // +0x34 (objctl* token: the objSTOffsetSet pair [0])
  uint32_t stPair1 = 0;     // +0x38 (objctl* token: the objSTOffsetSet pair [1])
  uint32_t pad3c = 0;       // +0x3c reserved
  uint32_t carTypeDef = 0;  // +0x40 (carTypeDef* token; ->+0x24 length,
                            //   ->+0x28/+0x2c coupling)
  int32_t objctlCount = 0;  // +0x44 (the objCalcCoord walk count)
  int32_t cantSign = 0;     // +0x48 (the objRotAbsI sign flag)
  uint32_t pad4c[5] = {0};  // +0x4c..0x5f reserved (20 bytes)
};

static_assert(sizeof(TrainCar) == 0x60, "the car stride is 0x60");
static_assert(offsetof(TrainCar, objctlList) == 0x00, "objctlList @ +0x00");
static_assert(offsetof(TrainCar, objctlBody1) == 0x04, "objctlBody1 @ +0x04");
static_assert(offsetof(TrainCar, objctlBody2) == 0x08, "objctlBody2 @ +0x08");
static_assert(offsetof(TrainCar, objctlA) == 0x2c, "objctlA @ +0x2c");
static_assert(offsetof(TrainCar, objctlB) == 0x30, "objctlB @ +0x30");
static_assert(offsetof(TrainCar, stPair0) == 0x34, "stPair0 @ +0x34");
static_assert(offsetof(TrainCar, stPair1) == 0x38, "stPair1 @ +0x38");
static_assert(offsetof(TrainCar, carTypeDef) == 0x40, "carTypeDef @ +0x40");
static_assert(offsetof(TrainCar, objctlCount) == 0x44, "objctlCount @ +0x44");
static_assert(offsetof(TrainCar, cantSign) == 0x48, "cantSign @ +0x48");

// ---------------------------------------------------------------------------
// The objSTOffsetSet (0x200cc4) — the byte-exact UV-offset setter.
// Sets objctl->uvOffset[0] = stX (+0x110) and objctl->uvOffset[1] = stY (+0x114).
// ---------------------------------------------------------------------------

inline void objSTOffsetSet(TrainObjCtl* objctl, float stX, float stY) {
  objctl->uvOffset[0] = stX;
  objctl->uvOffset[1] = stY;
}

// ---------------------------------------------------------------------------
// The windowSetTrain (0x1b4520) — the byte-exact train-window (UV-scroll)
// updater. Takes an explicit TrainsysSlot* (the trainsys slot) + the speed.
// The production wiring (native_ports.h) passes the live GameState::trainsys[index].
//
// The 0x1b4538 cbz r5 (objctlListBase) + the 0x1b4542 cmp r3 (carCount) gates;
// the 0x1b454a vmov s17 (speed) + the 0x1b454e vmov s16 (1.0f); the outer car
// loop (0x1b4554 movs r4, #0; 0x1b45a0 adds r5, #0x60; 0x1b45a4 cmp r3, r7;
// 0x1b45a6 bgt); the inner objctl loop (0x1b4594 adds r4, #0x4; 0x1b4596 cmp r4,
// #0x8; 0x1b4598 bne); the 0x1b455c ldr r3, [r6,#0x134] (the flag); the 0x1b4560
// vldr s15, [r0,#0x110] (the uvOffsetX); the 0x1b456a vadd.f32 s0, s17, s15
// (speed + uv); the 0x1b456e it le + 0x1b4570 vsub.le.f32 s0, s15, s17 (uv -
// speed when the flag < 1); the 0x1b4574 vcmpe + 0x1b457e vadd.ls.f32 (if f <=
// 0.0, f += 1.0); the 0x1b4582 vcmpe + 0x1b458c vsub.ge.f32 (if f >= 1.0, f -=
// 1.0); the 0x1b4590 bl 0x200cc4 (objSTOffsetSet).
// ---------------------------------------------------------------------------

inline void windowSetTrain(TrainsysSlot* slot, float speed) {
  if (slot->objctlListBase == 0) return;  // 0x1b4538 cbz r5
  int carCount = slot->carCount;          // 0x1b453e ldr r3, [r8,#0x8]
  if (carCount <= 0) return;              // 0x1b4542 cmp r3, #0; 0x1b4552 ble
  const int32_t* flags =
      reinterpret_cast<const int32_t*>(reinterpret_cast<uint8_t*>(slot) + 0x134);
  const TrainCar* carArray =
      reinterpret_cast<const TrainCar*>(slot->objctlListBase);
  for (int car = 0; car < carCount; car++) {
    const TrainCar& c = carArray[car];
    for (int k = 0; k < 2; k++) {
      uint32_t objctlPtr = (k == 0) ? c.objctlA : c.objctlB;
      if (objctlPtr == 0) continue;  // 0x1b455a cbz r0
      TrainObjCtl* objctl = reinterpret_cast<TrainObjCtl*>(objctlPtr);
      float uv = objctl->uvOffset[0];  // 0x1b4560 vldr s15, [r0,#0x110]
      float f = speed + uv;            // 0x1b456a vadd.f32 s0, s17, s15
      if (flags[car] < 1) {            // 0x1b455c ldr r3, [r6,#0x134]; 0x1b4568 cmp
        f = uv - speed;                // 0x1b4570 vsub.le.f32 s0, s15, s17
      }
      if (f <= 0.0f) f += 1.0f;        // 0x1b4574 vcmpe; 0x1b457e vadd.ls.f32
      if (f >= 1.0f) f -= 1.0f;        // 0x1b4582 vcmpe; 0x1b458c vsub.ge.f32
      objSTOffsetSet(objctl, f, 0.0f);  // 0x1b4590 bl 0x200cc4
    }
  }
}

}  // namespace gfx
}  // namespace dgf
