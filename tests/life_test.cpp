// Locks the procLife (0x1d1254) port against the disassembly.
// State block 0x6d4b18: mode `Points` (+0x00), val (+0x04), hold (+0x0c),
// livePtr (+0x14), disp (+0x18), thresh (+0x1c), barDataPtr (+0x20, -> +0xc
// texture array stride 0x10, +8 crop), flagPtr (+0x24, +0x34 latch == 1),
// 10 segment records (+0x28..+0x4c), overlay records (+0x50.., max 10 slots),
// overlay count (+0x78, gate > 10). Alpha multipliers come from the shared
// table 0x5bd990 (words [0..10) = segments, [10..20) = overlays at +0x28+4i;
// static image: 0x6c x10 then 0x30 x10). The round/128 is the original's
// TRUNCATING (prod<0 ? prod+0x7f : prod)>>7 — locked below against the
// round-up (x+0x7f)>>7 form.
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

// A render record: fill width at +0x24, quad colour words +0x30..+0x48,
// tex-struct pointer at +0x50.
struct RecRow {
  uint8_t b[0x58];
  int32_t g32(size_t o) const { return *(const int32_t*)(b + o); }
  uint32_t g32u(size_t o) const { return *(const uint32_t*)(b + o); }
  void s32(size_t o, int32_t v) { *(int32_t*)(b + o) = v; }
  void stex(void* p) { *(void**)(b + 0x50) = p; }
  void zero() { std::memset(b, 0, sizeof(b)); }
};
// flagPtr struct: the latch flag is at +0x34.
// (the HUD's _sprmove entry: SprMoveEntry; the original's +0x34 latch is its done word, which is at +0x34 on
// a 32-bit build and at +0x3c on a 64-bit host)
struct FlagStruct {
  alignas(8) uint8_t b[0x40];
  void setFlag(int f) { reinterpret_cast<SprMoveEntry*>(b)->done = f; }
  void zero() { std::memset(b, 0, sizeof(b)); }
};
// *(rec+0x50) -> struct whose +4 is the int16 segment texture width.
struct SegTex {
  uint8_t pad[4];
  int16_t width;
};
// barDataPtr struct: +0xc points at the stride-0x10 texture array (raw
// offsets — a void* member would get 8-byte alignment and land at +0x10).
struct BarData {
  uint8_t b[0x14];
  void setTex(void* p) { *(void**)(b + 0xc) = p; }
};
struct TexEntry {
  uint8_t b[0x10];
  int32_t crop() const { return *(const int32_t*)(b + 8); }
  void setCrop(int32_t v) { *(int32_t*)(b + 8) = v; }
};

// the original's truncating round/128, mirrored
static int r128e(int p) { int r = p; if (r < 0) r += 0x7f; r >>= 7; return r; }

int main() {
  GameState gs;
  static RecRow recs[12];       // 10 bar segments + 2 overlay recs
  static FlagStruct flagSt;
  static SegTex segTex[10];
  static BarData barData;
  static TexEntry texArr[10];
  static int liveVal;
  // The 0x5bd990 static image (get_data_at dump): 10x 0x6c segments,
  // 10x 0x30 overlay entries at +0x28.
  static int lifeTbl[20] = {0x6c, 0x6c, 0x6c, 0x6c, 0x6c, 0x6c, 0x6c, 0x6c,
                            0x6c, 0x6c, 0x30, 0x30, 0x30, 0x30, 0x30, 0x30,
                            0x30, 0x30, 0x30, 0x30};
  static const uint32_t seedCol[4] = {0x11223344, 0x22334455, 0x33445566,
                                      0x44556677};
  auto resetL = [&]() {
    std::memset(&gs, 0, sizeof(gs));
    nativeGameSession() = &gs;
    flagSt.zero();
    flagSt.setFlag(0);
    liveVal = 100;
    for (int i = 0; i < 12; i++) {
      recs[i].zero();
      for (int k = 0; k < 4; k++) recs[i].s32(0x30 + k * 8, (int32_t)seedCol[k] + i);
    }
    for (int i = 0; i < 10; i++) {
      segTex[i].width = 16;
      recs[i].stex(&segTex[i]);
      texArr[i].setCrop(-1);
      gs.lifeRec[i] = recs[i].b;
      gs.lifeOverlayRec[i] = recs[i].b;  // overlay recs reuse 2..11 below
    }
    // overlay recs 0..1 map onto recs[10], recs[11] to keep bar/overlay separate
    gs.lifeOverlayRec[0] = recs[10].b;
    gs.lifeOverlayRec[1] = recs[11].b;
    barData.setTex(texArr);
    gs.lifeBarDataPtr = &barData;
    gs.lifeFlagPtr = flagSt.b;
    gs.lifeLivePtr = &liveVal;
    gs.lifeAlphaTbl = lifeTbl;
    gs.lifeThresh = 100;
    gs.gameSpAnim = 0x80;
    lifeTbl[10] = 0x30;  // tests mutate the overlay multiplier; restore it
  };

  // ── 1. states 1/4 fade: val -= 8; fade = round128(master*val) ────────────
  {
    resetL();
    gs.Points = 4;
    gs.lifeVal = 0x80;
    gs.lifeOverlayCnt = 11;  // one overlay record (recs[10])
    procLife();
    CHECK(gs.lifeVal == 0x78, "s4 val -= 8");
    // fade = round128(0x80*0x78) = 0x78; overlay a = round128(0x30*0x78)<<24
    const uint32_t exp = (uint32_t)(r128e(0x30 * r128e(0x80 * 0x78)) << 24);
    CHECK(recs[10].g32u(0x30) == ((recs[10].g32u(0x30) & 0xffffff) | exp),
          "s4 overlay alpha word");
    CHECK((recs[10].g32u(0x30) >> 24) == r128e(0x30 * r128e(0x80 * 0x78)),
          "s4 overlay alpha");
    CHECK((recs[10].g32u(0x30) & 0xffffff) == ((seedCol[0] + 10) & 0xffffff),
          "s4 overlay RGB preserved");
  }

  // ── 2. state 1 + latch: mode -> 4, same-frame fade (fallthrough) ─────────
  {
    resetL();
    gs.Points = 1;
    gs.lifeVal = 0x10;
    flagSt.setFlag(1);
    procLife();
    CHECK(gs.Points == 4, "s1 latch -> mode 4");
    CHECK(gs.lifeVal == 0x08, "s1 fallthrough fades same frame");
  }
  // ── 3. state 1 without latch: mode stays 1 ───────────────────────────────
  {
    resetL();
    gs.Points = 1;
    gs.lifeVal = 0x10;
    procLife();
    CHECK(gs.Points == 1, "s1 no latch stays 1");
    CHECK(gs.lifeVal == 0x08, "s1 val -= 8");
  }
  // ── 4. val floor at 0: fade 0, overlay alpha 0 ───────────────────────────
  {
    resetL();
    gs.Points = 4;
    gs.lifeVal = 4;
    gs.lifeOverlayCnt = 11;
    lifeTbl[10] = 0xff;  // would give alpha 0xff if fade were wrong-signed
    procLife();
    CHECK(gs.lifeVal == 0, "s4 val clamps 0");
    CHECK((recs[10].g32u(0x30) >> 24) == 0, "s4 val<0 -> overlay alpha 0");
  }
  // ── 5. round128 exactness: prod 32 -> 0 (round-up would give 1) ──────────
  {
    resetL();
    gs.Points = 4;
    gs.gameSpAnim = 1;
    gs.lifeVal = 0x28;  // state 4: val 0x28->0x20; fade = round128(1*32) = 0
    gs.lifeOverlayCnt = 11;
    lifeTbl[10] = 0x80;
    procLife();
    CHECK((recs[10].g32u(0x30) >> 24) == 0, "round128 prod=32 -> alpha 0");
    // prod = 128 -> 1
    resetL();
    gs.Points = 4;
    gs.gameSpAnim = 4;
    gs.lifeVal = 0x28;  // state 4: val 0x28->0x20; fade = round128(4*32) = 1
    gs.lifeOverlayCnt = 11;
    lifeTbl[10] = 0x80;
    procLife();
    CHECK((recs[10].g32u(0x30) >> 24) == 1, "round128 prod=128 -> alpha 1");
  }
  // ── 6. state 2 + latch: -> 3, bar path runs the same frame, val rises ────
  {
    resetL();
    gs.Points = 2;
    gs.lifeDispVal = 60;
    liveVal = 60;
    gs.lifeHold = 3;
    gs.lifeVal = 0x10;
    flagSt.setFlag(1);
    procLife();
    CHECK(gs.Points == 3, "s2 latch -> 3");
    CHECK(gs.lifeVal == 0x18, "s2 val += 8 same frame");
    CHECK(gs.lifeDispVal == 60, "s2 disp tracked (equal -> hold--)");
    CHECK(gs.lifeHold == 2, "s2 hold-- on equal");
  }
  // ── 7. state 3: no flag exit ─────────────────────────────────────────────
  {
    resetL();
    gs.Points = 3;
    flagSt.setFlag(1);
    procLife();
    CHECK(gs.Points == 3, "s3 no flag exit");
  }
  // ── 8. damped tracking: disp 60 -> 50 over 10 frames, hold 0x14->19 ──────
  {
    resetL();
    gs.Points = 3;
    gs.lifeDispVal = 60;
    liveVal = 50;
    gs.lifeHold = 0;
    for (int f = 0; f < 10; f++) procLife();
    CHECK(gs.lifeDispVal == 50, "damping reaches live in 10 frames");
    CHECK(gs.lifeHold == 0x14, "hold armed 0x14, untouched while differing");
    procLife();  // disp == live now: hold--
    CHECK(gs.lifeHold == 0x14 - 1, "hold-- on the equal frame");
    // live change while hold != 0: no re-arm, damps toward the new live
    liveVal = 55;
    procLife();
    CHECK(gs.lifeDispVal == 51, "damp +1 toward new live");
    CHECK(gs.lifeHold == 0x14 - 1, "hold NOT re-armed while nonzero");
  }
  // ── 9. hold re-arms 0x14 only from 0 ─────────────────────────────────────
  {
    resetL();
    gs.Points = 3;
    gs.lifeDispVal = 50;
    liveVal = 50;
    gs.lifeHold = 0;
    procLife();  // equal: hold stays 0
    CHECK(gs.lifeHold == 0, "equal + hold 0 -> stays 0");
    liveVal = 40;
    procLife();
    CHECK(gs.lifeHold == 0x14, "diff + hold 0 -> re-arm 0x14");
  }
  // ── 10. bar rebuild: disp 35 -> 4 segments, widths and crops ─────────────
  {
    resetL();
    gs.Points = 3;
    gs.lifeDispVal = 35;
    liveVal = 35;
    gs.lifeHold = 1;  // equal frame: no damping
    procLife();
    CHECK(recs[0].g32(0x24) == 16, "seg0 fill = 10*16/10");
    CHECK(recs[1].g32(0x24) == 16, "seg1 fill");
    CHECK(recs[2].g32(0x24) == 16, "seg2 fill");
    CHECK(recs[3].g32(0x24) == 8, "seg3 fill = 5*16/10");
    for (int i = 4; i < 10; i++) CHECK(recs[i].g32(0x24) == 0, "seg4+ reset 0");
    CHECK(texArr[0].crop() == 0, "seg0 crop = 16-16/10 (part==10)");
    CHECK(texArr[3].crop() == 7, "seg3 crop = 16-8/10-1 (part<10)");
    CHECK(texArr[4].crop() == -1, "seg4 tex untouched");
  }
  // ── 11. bar rebuild: disp 0 -> 1 iteration, everything zeroed ────────────
  {
    resetL();
    gs.Points = 3;
    gs.lifeDispVal = 0;
    liveVal = 0;
    gs.lifeHold = 5;
    procLife();
    CHECK(recs[0].g32(0x24) == 0, "disp 0: seg0 fill 0");
    for (int i = 1; i < 10; i++) CHECK(recs[i].g32(0x24) == 0, "disp 0 reset");
    CHECK(texArr[0].crop() == 15, "disp 0: crop = 16-0-1");
    CHECK(texArr[1].crop() == -1, "disp 0: seg1 untouched");
  }
  // ── 12. bar rebuild: disp 100 -> 10 iterations ───────────────────────────
  {
    resetL();
    gs.Points = 3;
    gs.lifeDispVal = 100;
    liveVal = 100;
    gs.lifeHold = 1;
    procLife();
    for (int i = 0; i < 10; i++) CHECK(recs[i].g32(0x24) == 16, "disp 100 fill");
    CHECK(texArr[9].crop() == 0, "disp 100 seg9 crop (part==10)");
  }
  // ── 13. colour ramp low branch (target < thresh/2) ───────────────────────
  {
    resetL();
    gs.lifeThresh = 101;  // half = 50 (truncating)
    gs.Points = 3;
    gs.lifeDispVal = 35;
    liveVal = 35;
    gs.lifeHold = 1;
    gs.lifeVal = 0x80;  // fadeBar = round128(0x80*0x80) = 0x80
    procLife();
    // blue = (35*-8)/50 + 0x80 = -5 + 128 = 0x7b
    // green = (35*0x60)/50 + 0x20 = 67 + 32 = 0x63
    // word = 0x637b; alpha = round128(0x6c * round128(0x80*0x80)) = 0x6c
    const uint32_t exp = 0x6c000000u | 0x637bu;
    CHECK(recs[0].g32u(0x30) == exp, "low-branch rec+0x30 gets ramp colour");
    CHECK((recs[0].g32u(0x38) & 0xffffff) == (seedCol[1] & 0xffffff),
          "low-branch +0x38 RGB kept");
    CHECK((recs[0].g32u(0x38) >> 24) == 0x6c, "low-branch +0x38 alpha");
    // target 30: blue = (30*-8)/50+0x80 = -4+128 = 0x7c; green = 2880/50+0x20
    resetL();
    gs.lifeThresh = 101;
    gs.Points = 3;
    gs.lifeDispVal = 30;
    liveVal = 30;
    gs.lifeHold = 1;
    gs.lifeVal = 0x80;
    procLife();
    CHECK((recs[0].g32u(0x30) & 0xffffff) == 0x597cu, "low branch target 30");
  }
  // ── 14. colour ramp high branch ──────────────────────────────────────────
  {
    resetL();
    gs.lifeThresh = 101;  // half = 50
    gs.Points = 3;
    gs.lifeDispVal = 50;
    liveVal = 50;
    gs.lifeHold = 1;
    gs.lifeVal = 0x80;
    procLife();
    // blue = 0 + 0x78; red = 0; word = 0x8000 | 0 | 0x78 = 0x8078
    CHECK((recs[0].g32u(0x30) & 0xffffff) == 0x8078u, "high branch target 50");
    // target 100: blue = (50*-88)/50 + 0x78 = -88+120 = 0x20
    //             red = (50*128)/50 = 0x80; word = 0x808020
    resetL();
    gs.lifeThresh = 101;
    gs.Points = 3;
    gs.lifeDispVal = 100;
    liveVal = 100;
    gs.lifeHold = 1;
    gs.lifeVal = 0x80;
    procLife();
    CHECK((recs[0].g32u(0x30) & 0xffffff) == 0x808020u, "high branch target 100");
  }
  // ── 15. negative target clamps to 0 ──────────────────────────────────────
  {
    resetL();
    gs.Points = 3;
    gs.lifeDispVal = -5;
    liveVal = -5;
    gs.lifeHold = 1;
    procLife();
    CHECK(gs.lifeDispVal == 0, "negative target bic-asr clamp to 0");
  }
  // ── 16. bar-level round128: fadeBar 0 -> segment alphas 0 ────────────────
  {
    resetL();
    gs.gameSpAnim = 1;
    gs.lifeVal = 0x20;  // prod1 = 32 -> fadeBar 0 (round-up would give 1)
    gs.Points = 3;
    gs.lifeDispVal = 35;
    liveVal = 35;
    gs.lifeHold = 1;
    procLife();
    CHECK((recs[0].g32u(0x38) >> 24) == 0, "bar alpha 0 when fadeBar = 0");
    CHECK((recs[3].g32u(0x40) >> 24) == 0, "bar alpha 0 seg3");
  }
  // ── 17. bar-level round128 non-multiple: tbl 0x60 * base 3 = 288 -> 2 ────
  {
    resetL();
    static int custom[11] = {0x60};
    gs.lifeAlphaTbl = custom;
    gs.gameSpAnim = 3;
    gs.lifeVal = 0x80;  // prod1 = 384 -> base 3
    gs.Points = 3;
    gs.lifeDispVal = 35;
    liveVal = 35;
    gs.lifeHold = 1;
    procLife();
    CHECK((recs[0].g32u(0x30) >> 24) == 2, "alpha round128(288) = 2 not 3");
  }
  // ── 18. states 2/3 tail: val rises, overlay fade uses valEntry+8 ─────────
  {
    resetL();
    gs.Points = 3;
    gs.lifeVal = 0x10;
    gs.lifeOverlayCnt = 11;
    lifeTbl[10] = 0x80;
    gs.lifeDispVal = 35;
    liveVal = 35;
    gs.lifeHold = 1;
    procLife();
    CHECK(gs.lifeVal == 0x18, "s3 tail val += 8");
    // fade = round128(master*(valEntry+8)) = round128(0x80*0x18) = 0x18
    // overlay a = round128(0x80 * 0x18) = 0x18
    CHECK((recs[10].g32u(0x30) >> 24) == 0x18, "tail overlay alpha 0x18");
  }
  // ── 19. tail clamp: valEntry+8 > 0x80 -> fade = round128(master<<7) ──────
  {
    resetL();
    gs.Points = 3;
    gs.lifeVal = 0x80;
    gs.lifeOverlayCnt = 11;
    lifeTbl[10] = 0x40;
    gs.lifeDispVal = 35;
    liveVal = 35;
    gs.lifeHold = 1;
    procLife();
    CHECK(gs.lifeVal == 0x80, "tail val clamps 0x80");
    CHECK((recs[10].g32u(0x30) >> 24) == 0x40, "tail fade = master<<7 path");
  }
  // ── 20. overlay gating: 10 -> none, 11 -> 1, 15 -> 5 ─────────────────────
  {
    resetL();
    gs.Points = 4;
    gs.lifeVal = 0x80;
    gs.lifeOverlayCnt = 10;
    procLife();
    CHECK((recs[10].g32u(0x30) >> 24) == 0x11, "cnt 10: no overlay writes");
    CHECK((recs[10].g32u(0x30) & 0xffffff) == ((seedCol[0] + 10) & 0xffffff),
          "cnt 10: RGB untouched");
    resetL();
    gs.Points = 4;
    gs.lifeVal = 0x80;
    gs.lifeOverlayCnt = 15;
    procLife();
    const int a15 = r128e(0x30 * r128e(0x80 * 0x78));  // state 4: 0x80->0x78
    CHECK((recs[10].g32u(0x30) >> 24) == a15, "cnt 15 rec0 (tbl word 10)");
    CHECK((recs[11].g32u(0x30) >> 24) == a15, "cnt 15 rec1 (tbl word 11)");
    CHECK((recs[2].g32u(0x30) >> 24) == a15, "cnt 15 rec2 (tbl word 12)");
    CHECK((recs[3].g32u(0x30) >> 24) == a15, "cnt 15 rec3");
    CHECK((recs[4].g32u(0x30) >> 24) == a15, "cnt 15 rec4");
    CHECK((recs[5].g32u(0x30) >> 24) == 0x11, "cnt 15: exactly 5 records");
  }
  // ── 21. odd colour words round-trip untouched ────────────────────────────
  {
    resetL();
    for (int i = 0; i < 12; i++)
      for (int k = 0; k < 4; k++)
        recs[i].s32(0x34 + k * 8, (int32_t)(0x5a5a0000 + i * 7 + k));
    gs.Points = 3;
    gs.lifeDispVal = 35;
    liveVal = 35;
    gs.lifeHold = 1;
    gs.lifeOverlayCnt = 11;
    procLife();
    for (int i = 0; i < 12; i++)
      for (int k = 0; k < 4; k++)
        CHECK(recs[i].g32(0x34 + k * 8) == (int32_t)(0x5a5a0000 + i * 7 + k),
              "odd words +0x34/3c/44/4c untouched");
  }
  // ── 22. default mode (0): fade only, val unchanged ───────────────────────
  {
    resetL();
    gs.Points = 0;
    gs.lifeVal = 0x40;
    gs.lifeOverlayCnt = 11;
    procLife();
    CHECK(gs.lifeVal == 0x40, "default val unchanged");
    CHECK((recs[10].g32u(0x30) >> 24) == r128e(0x30 * r128e(0x80 * 0x40)),
          "default overlay alpha");
  }
  // ── 23. livePtr null -> target 100 ───────────────────────────────────────
  {
    resetL();
    gs.lifeLivePtr = nullptr;
    gs.Points = 3;
    gs.lifeDispVal = 90;
    gs.lifeHold = 1;
    procLife();
    CHECK(gs.lifeDispVal == 91, "null livePtr -> target default 100");
  }

  if (failures == 0) std::printf("procLife_test: all checks passed\n");
  return failures == 0 ? 0 : 1;
}
