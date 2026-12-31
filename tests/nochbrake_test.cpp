// Locks the procNochBrake (0x1d5959) + __update_drawparts (0x1d505d) port
// against the disassembly / decompilation. Covers:
//   - __update_drawparts skin-0 (non-brakeMax): the rec/aux needle + colour
//     writes, and the alphatbl[0..1] = 0x50 stores (0x5bddc8/0x5bddcc).
//   - __update_drawparts skin-2: the record loop, the aux texture writes,
//     and the alphatbl[0..1] = 0x60 stores.
//   - procNochBrake state machine (cases 1/2/4: fade ramp + transitions).
//   - procNochBrake case-3 skin-change block (tblPtr stride 0xb0, +0x50 tex).
//   - the common epilogue (final-fade alpha; the +0x7f round applies only to
//     negative products, matching the ldr.pl/ldr.mi conditional stores).
//
// The render records are heap-allocated 64-bit structs in the port (vs the
// original's contiguous 32-bit block at 0x6d4cf0), so FakeRec models the
// record byte layout. Every offset / constant cited below matches the
// addresses in src/gamelogic/native_ports.h.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// A render record: the gauge writes needle angles to +0x24/+0x2c, quad colours
// to +0x30..+0x48 (top byte = alpha, kept), and a texture pointer to +0x50.
struct FakeRec {
  uint8_t b[0x60];
  int  g32(size_t o) const { return *(const int32_t*)(b + o); }
  void s32(size_t o, int32_t v) { *(int32_t*)(b + o) = v; }
  void zero() { std::memset(b, 0, sizeof(b)); }
};

// The gauge base (base1): the original reads a sub-pointer at +0xc.
struct FakeGaugeBase {
  uint8_t b[0x20];
  void* sub() const { return const_cast<void*>(*(const void**)(b + 0xc)); }
  void setSub(void* v) { *(void**)(b + 0xc) = v; }
  void zero() { std::memset(b, 0, sizeof(b)); }
};

// The gate pointer: the original reads +0x34 (1 => advance state).
// (the HUD's _sprmove entry: SprMoveEntry; the original's +0x34 latch is its done word, at +0x34 on a
// 32-bit build and at +0x3c on a 64-bit host)
struct FakeGate {
  SprMoveEntry mv;
  FakeGate() { std::memset(&mv, 0, sizeof(mv)); }
};

// getTxmDatHead pkg: mode 0 => returns p + 0x4 + i*0x14 (deterministic, non-null).
struct FakePkg {
  int mode;      // +0x00
  int pad;       // +0x04
  uint8_t data[0x100];
};

int main() {
  GameState gs;
  std::memset(&gs, 0, sizeof(gs));
  nativeGameSession() = &gs;

  static FakeRec recs[8];
  static FakeGaugeBase gaugeBase;
  static FakeGate gate;
  static FakePkg pkg;
  static int alphatbl[16];
  static int skinTbl[2 * (0xb0 / 4)];
  static int partTbl[0x40];

  pkg.mode = 0;
  gate.mv.done = 0;

  auto& nb = gs.nochBrake;
  gs.spAlphaTbl = alphatbl;
  gs.gameSpMan = &pkg;
  gs.nochBrakeTbl = nullptr;

  // ── 1. __update_drawparts, skin 0, non-brakeMax ──────────────────────────
  // tbl[0]=0 (skin 0); base1=null (skip the sub-pointer writes); brake=0,
  // notch=0; dbrakeMax=7 (so brake != brakeMax => the 0x808080 colour path).
  //   skin 0 => iVar2=2 iVar4=4 iVar8=3 iVar7c=0x30 iVar20=0x20 iVar15=15
  //   iVar5=recAux[4]=aux[0] iVar21=recAux[3]=rec[3]
  //   iVar22=recAux[2]=rec[2] iVar20p=recAux[5]=aux[1]
  {
    for (auto& r : recs) r.zero();
    std::memset(partTbl, 0, sizeof(partTbl));
    partTbl[0] = 0;        // skin
    partTbl[2] = 0x11;     // tbl[notch+2]
    partTbl[8] = 0x22;     // tbl[notch+8]
    partTbl[0xe] = 0x33;   // tbl[brake+0xe]
    partTbl[0x1d] = 0x44;  // tbl[brake+0x1d]
    std::memset(alphatbl, 0, sizeof(alphatbl));

    nb.tblPtr = partTbl;
    nb.brake = 0; nb.notch = 0; nb.color = 0; nb.fade = 0;
    nb.base1 = nullptr; nb.gatePtr = nullptr; nb.recCount = 0;
    nb.rec[0] = recs[0].b; nb.rec[1] = recs[1].b; nb.rec[2] = recs[2].b; nb.rec[3] = recs[3].b;
    nb.aux[0] = recs[4].b; nb.aux[1] = recs[5].b; nb.r30 = nullptr; nb.r34 = nullptr;
    nb.notchPtr = nullptr; nb.brakePtr = nullptr;
    gs.nochMax.dbrakeMax = 7; gs.nochMax.nochMax = 6;
    gs.gameCondition = 0;
    // preset the quad colours so we can verify the top byte is kept.
    recs[2].s32(0x30, 0x11000000); recs[2].s32(0x38, 0x22000000);
    recs[2].s32(0x40, 0x33000000); recs[2].s32(0x48, 0x44000000);
    recs[3].s32(0x30, 0x55000000); recs[3].s32(0x38, 0x66000000);
    recs[3].s32(0x40, 0x77000000); recs[3].s32(0x48, 0x88000000);

    __update_drawparts();

    CHECK(recs[2].g32(0x2c) == 0x11, "skin0 rec[2]+0x2c = tbl[notch+2]");
    CHECK(recs[2].g32(0x24) == 0x22, "skin0 rec[2]+0x24 = tbl[notch+8]");
    CHECK(recs[3].g32(0x24) == 0x44, "skin0 rec[3]+0x24 = tbl[brake+0x1d]");
    CHECK(recs[3].g32(0x2c) == 0x33, "skin0 rec[3]+0x2c = tbl[brake+0xe]");
    CHECK(recs[4].g32(0x2c) == 0,    "skin0 aux[0]+0x2c = notch*0x1a");
    CHECK(recs[4].g32(0x24) == 0x1a, "skin0 aux[0]+0x24 = 0x1a");
    CHECK(recs[5].g32(0x24) == 0x1a, "skin0 aux[1]+0x24 = 0x1a");
    CHECK(recs[5].g32(0x2c) == 0,    "skin0 aux[1]+0x2c = brake*0x1a (non-max)");
    CHECK(nb.color == 0x80, "skin0 non-brakeMax colour reset to 0x80");
    // rec[2] coloured 0x808080 (top byte kept); rec[3] coloured local48=0x808080.
    CHECK(recs[2].g32(0x30) == 0x11808080, "skin0 rec[2]+0x30 top byte kept");
    CHECK(recs[2].g32(0x38) == 0x22808080, "skin0 rec[2]+0x38");
    CHECK(recs[2].g32(0x40) == 0x33808080, "skin0 rec[2]+0x40");
    CHECK(recs[2].g32(0x48) == 0x44808080, "skin0 rec[2]+0x48");
    CHECK(recs[3].g32(0x30) == 0x55808080, "skin0 rec[3]+0x30 local48");
    CHECK(recs[3].g32(0x48) == 0x88808080, "skin0 rec[3]+0x48 local48");
    CHECK(alphatbl[0] == 0x50 && alphatbl[1] == 0x50, "skin0 alphatbl[0..1]=0x50");
  }

  // ── 2. __update_drawparts, skin 2 ────────────────────────────────────────
  // tbl[0]=2; notch=3 (=> iVar7i=notch+8=11, >=8 => the 0xc texture arm);
  // brake=2, dbrakeMax=2 (=> brake==brakeMax => colour -=4 path).
  {
    for (auto& r : recs) r.zero();
    std::memset(partTbl, 0, sizeof(partTbl));
    partTbl[0] = 2;         // skin 2
    partTbl[0x19] = 0xab;   // tbl[iVar7i+0xe]  (0xb+0xe=0x19)
    partTbl[0x28] = 0xcd;   // tbl[iVar7i+0x1d] (0xb+0x1d=0x28)
    std::memset(alphatbl, 0, sizeof(alphatbl));

    nb.tblPtr = partTbl;
    nb.brake = 2; nb.notch = 3; nb.color = 0x80; nb.fade = 0;
    nb.base1 = nullptr; nb.gatePtr = nullptr; nb.recCount = 0;
    nb.rec[0] = recs[0].b; nb.rec[1] = recs[1].b; nb.rec[2] = recs[2].b; nb.rec[3] = recs[3].b;
    nb.aux[0] = recs[4].b; nb.aux[1] = recs[5].b; nb.r30 = nullptr; nb.r34 = nullptr;
    gs.nochMax.dbrakeMax = 2; gs.nochMax.nochMax = 6;
    gs.gameCondition = 0;
    recs[2].s32(0x30, 0x55000000); recs[3].s32(0x30, 0x66000000);

    __update_drawparts();

    // brake==brakeMax, gameCondition&2==0 => colour 0x80 -> 0x7c (>=0x40, kept).
    CHECK(nb.color == 0x7c, "skin2 brake==brakeMax colour 0x80-4=0x7c");
    // uVar19 = 0x7c<<16|0x7c<<8|0x80 = 0x7c7c80.
    CHECK(recs[2].g32(0x30) == (0x55000000 | 0x7c7c80), "skin2 rec[2]+0x30 colour");
    CHECK(recs[3].g32(0x30) == (0x66000000 | 0x7c7c80), "skin2 rec[3]+0x30 colour");
    CHECK(recs[2].g32(0x2c) == 0xab, "skin2 rec[2]+0x2c = tbl[iVar7i+0xe]");
    CHECK(recs[2].g32(0x24) == 0xcd, "skin2 rec[2]+0x24 = tbl[iVar7i+0x1d]");
    CHECK(recs[3].g32(0x2c) == 0xab, "skin2 rec[3]+0x2c");
    CHECK(recs[3].g32(0x24) == 0xcd, "skin2 rec[3]+0x24");
    // iVar7i=11 >= 8 => aux texture 0xc, +0x2c = (11-8)*0x1a = 0x4e.
    CHECK(recs[4].g32(0x2c) == 0x4e, "skin2 aux[0]+0x2c = (iVar7i-8)*0x1a");
    CHECK(recs[5].g32(0x2c) == 0x4e, "skin2 aux[1]+0x2c");
    // aux +0x50 = getTxmDatHead(pkg,0xc) = pkg+0x4+0xc*0x14 (mode 0).
    int32_t expectTex = (int32_t)(uintptr_t)((char*)&pkg + 0x4 + 0xc * 0x14);
    CHECK(recs[4].g32(0x50) == expectTex, "skin2 aux[0]+0x50 tex(0xc)");
    CHECK(recs[5].g32(0x50) == expectTex, "skin2 aux[1]+0x50 tex(0xc)");
    CHECK(alphatbl[0] == 0x60 && alphatbl[1] == 0x60, "skin2 alphatbl[0..1]=0x60");
  }

  // ── 3. procNochBrake state machine: case 4 (fade ramp down) ──────────────
  {
    nb.state = 4; nb.fade = 100;
    nb.recCount = 0;
    procNochBrake();
    CHECK(nb.state == 4, "case4 state stays 4");
    CHECK(nb.fade == 98, "case4 fade -= 2");
  }

  // ── 4. procNochBrake state machine: case 4 clamps to 0 ───────────────────
  {
    nb.state = 4; nb.fade = 1;
    nb.recCount = 0;
    procNochBrake();
    CHECK(nb.fade == 0, "case4 fade clamps to 0");
  }

  // ── 5. procNochBrake state machine: case 1 -> 4 (gate) + fall-through ────
  {
    nb.state = 1; nb.fade = 100;
    nb.gatePtr = &gate; gate.mv.done = 1;
    nb.recCount = 0;
    procNochBrake();
    CHECK(nb.state == 4, "case1 gate=>state 4");
    CHECK(nb.fade == 98, "case1 fall-through fade -= 2");
  }

  // ── 6. procNochBrake state machine: case 2 -> 3 (gate) + fade ramp up ────
  {
    for (auto& r : recs) r.zero();
    std::memset(partTbl, 0, sizeof(partTbl));
    partTbl[0] = 0;  // skin 0 (so __update_drawparts takes the non-skin2 path)
    nb.tblPtr = partTbl;
    nb.base1 = nullptr;
    nb.rec[0] = recs[0].b; nb.rec[1] = recs[1].b; nb.rec[2] = recs[2].b; nb.rec[3] = recs[3].b;
    nb.aux[0] = recs[4].b; nb.aux[1] = recs[5].b; nb.r30 = nullptr; nb.r34 = nullptr;
    nb.notchPtr = nullptr; nb.brakePtr = nullptr;
    nb.brake = 0; nb.notch = 0; nb.color = 0;
    gs.nochMax.dbrakeMax = 7; gs.nochMax.nochMax = 6;

    nb.state = 2; nb.fade = 126;  // 126 + 8 = 134 > 0x80 => clamp to 0x80
    nb.gatePtr = &gate; gate.mv.done = 1;
    nb.recCount = 0;
    procNochBrake();
    CHECK(nb.state == 3, "case2 gate=>state 3");
    CHECK(nb.fade == 0x80, "case2 fade += 8 clamps to 0x80");
  }

  // ── 7. procNochBrake case 3: skin-change block ───────────────────────────
  // controllerType=0, gameStatus=(3,0), optiondata+0x44=1 => skin=1.
  // nochBrakeSkin=0 (!=1) => the skin-change block runs.
  {
    for (auto& r : recs) r.zero();
    std::memset(skinTbl, 0, sizeof(skinTbl));
    skinTbl[0xb0 / 4 + 0] = 0;  // skin type of entry 1
    skinTbl[0xb0 / 4 + 1] = 5;  // texture index of entry 1
    nb.state = 3;
    nb.gatePtr = nullptr;
    nb.rec[0] = recs[0].b; nb.rec[1] = recs[1].b; nb.rec[2] = recs[2].b; nb.rec[3] = recs[3].b;
    nb.aux[0] = recs[4].b; nb.aux[1] = recs[5].b; nb.r30 = nullptr; nb.r34 = nullptr;
    nb.base1 = nullptr; nb.notchPtr = nullptr; nb.brakePtr = nullptr;
    nb.brake = 0; nb.notch = 0; nb.color = 0; nb.fade = 0; nb.recCount = 0;
    nb.tblPtr = skinTbl;  // a valid table so the skin-change block runs
    gs.nochBrakeSkin = 0;
    gs.nochBrakeTbl = skinTbl;
    gs.controllerType = 0;
    gs.gameStatus0 = 3; gs.gameStatus1 = 0;
    gs.save.options.unk_44 = 1;
    gs.nochMax.dbrakeMax = 7; gs.nochMax.nochMax = 6;

    procNochBrake();

    CHECK(gs.nochBrakeSkin == 1, "case3 skin selected = 1");
    CHECK(nb.tblPtr == (char*)skinTbl + 0xb0, "case3 tblPtr = nochbraketbl + skin*0xb0");
    CHECK(nb.color == 0x80, "case3 colour reset 0x80");
    CHECK(nb.brake == 0 && nb.notch == 0, "case3 needles reset 0");
    // rec[0..3]+0x50 = getTxmDatHead(pkg, tbl[1]=5) = pkg+0x4+5*0x14.
    int32_t tex = (int32_t)(uintptr_t)((char*)&pkg + 0x4 + 5 * 0x14);
    CHECK(recs[0].g32(0x50) == tex, "case3 rec[0]+0x50 tex");
    CHECK(recs[3].g32(0x50) == tex, "case3 rec[3]+0x50 tex");
    // skinType=0 => aux[0]=tex(0xc), aux[1]=tex(9).
    int32_t texC = (int32_t)(uintptr_t)((char*)&pkg + 0x4 + 0xc * 0x14);
    int32_t tex9 = (int32_t)(uintptr_t)((char*)&pkg + 0x4 + 9 * 0x14);
    CHECK(recs[4].g32(0x50) == texC, "case3 aux[0]+0x50 tex(0xc)");
    CHECK(recs[5].g32(0x50) == tex9, "case3 aux[1]+0x50 tex(9)");
  }

  // ── 8. procNochBrake case 3: needle damping (+-1/frame) ──────────────────
  // live notch=5 > current 3 => +1; live brake=9, dbrakeMax=9 => jump to max.
  {
    static int liveNotch = 5, liveBrake = 9;
    nb.state = 3;
    nb.gatePtr = nullptr;
    nb.rec[0] = recs[0].b; nb.rec[1] = recs[1].b; nb.rec[2] = recs[2].b; nb.rec[3] = recs[3].b;
    nb.aux[0] = recs[4].b; nb.aux[1] = recs[5].b; nb.r30 = nullptr; nb.r34 = nullptr;
    nb.base1 = nullptr; nb.recCount = 0; nb.fade = 0; nb.color = 0;
    nb.notch = 3; nb.brake = 7;
    nb.notchPtr = &liveNotch; nb.brakePtr = &liveBrake;
    nb.tblPtr = nullptr;  // no skin-change (nochBrakeSkin already 1, tbl null)
    gs.nochBrakeSkin = 1; gs.nochBrakeTbl = nullptr;
    gs.controllerType = 0; gs.gameStatus0 = 0; gs.gameStatus1 = 0;
    gs.save.options.unk_44 = 0;
    gs.nochMax.dbrakeMax = 9; gs.nochMax.nochMax = 8;

    procNochBrake();
    CHECK(nb.notch == 4, "case3 notch damped +1 toward live 5");
    CHECK(nb.brake == 9, "case3 brake jumps to live==brakeMax 9");
  }

  // ── 9. common epilogue: final-fade alpha (state 0 isolates it) ───────────
  // gameSpAnim=128, fade=64 => lr = (128*64)>>7 = 64 (non-neg, no +0x7f).
  // alphatbl[0]=255 => inner=(255*64)>>7=127 => top=0x7f000000.
  // alphatbl[1]=128 => inner=(128*64)>>7=64  => top=0x40000000.
  {
    for (auto& r : recs) r.zero();
    nb.state = 0;  // default => only the epilogue runs
    nb.gatePtr = nullptr; nb.base1 = nullptr; nb.tblPtr = nullptr;
    nb.rec[0] = recs[0].b; nb.rec[1] = recs[1].b;
    nb.aux[0] = nullptr; nb.aux[1] = nullptr; nb.r30 = nullptr; nb.r34 = nullptr;
    nb.notchPtr = nullptr; nb.brakePtr = nullptr;
    nb.recCount = 2; nb.fade = 64;
    gs.gameSpAnim = 128;
    std::memset(alphatbl, 0, sizeof(alphatbl));
    alphatbl[0] = 255; alphatbl[1] = 128;
    recs[0].s32(0x30, 0x00123456); recs[1].s32(0x30, 0x00654321);

    procNochBrake();

    CHECK(recs[0].g32(0x30) == 0x7f123456, "epilogue rec[0] top byte = 0x7f");
    CHECK(recs[1].g32(0x30) == 0x40654321, "epilogue rec[1] top byte = 0x40");
  }

  // ── 10. epilogue: negative product takes the +0x7f round ─────────────────
  // gameSpAnim=-9000, fade=1 => product=-9000 (<0) => +0x7f => -8873.
  // lr = -8873 >> 7 = -70 (arithmetic); the naive shift (-9000>>7) is -71, so
  // this case distinguishes the conditional +0x7f round (ldr.pl).
  // alphatbl[0]=3 => inner=3*-70=-210 (<0) => +0x7f => -83. inner>>7 = -1
  // (the naive inner shift -210>>7 = -2 - also distinguished). top=0xff000000.
  {
    for (auto& r : recs) r.zero();
    nb.state = 0;
    nb.rec[0] = recs[0].b; nb.rec[1] = nullptr;
    nb.aux[0] = nullptr; nb.aux[1] = nullptr; nb.r30 = nullptr; nb.r34 = nullptr;
    nb.recCount = 1; nb.fade = 1;
    gs.gameSpAnim = -9000;
    std::memset(alphatbl, 0, sizeof(alphatbl));
    alphatbl[0] = 3;
    recs[0].s32(0x30, 0x00111111);

    procNochBrake();

    int32_t lr = (-9000 + 0x7f) >> 7;               // -70
    int32_t inner = (3 * lr + 0x7f) >> 7;           // -1
    int32_t top = (int32_t)((uint32_t)inner << 24); // 0xff000000
    CHECK(lr == -70 && inner == -1, "epilogue negative shift values");
    CHECK((-9000 >> 7) != lr, "self-check: +0x7f round is distinguishable (lr)");
    CHECK((3 * (-9000 >> 7)) >> 7 != inner, "self-check: +0x7f distinguishable (inner)");
    CHECK(recs[0].g32(0x30) == ((0x00111111 & 0xffffff) | top),
          "epilogue negative product uses +0x7f round");
  }

  nativeGameSession() = nullptr;

  if (failures == 0) std::printf("nochbrake_test: PASS\n");
  return failures ? 1 : 0;
}
