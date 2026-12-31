// Locks the native distance-box update (graphics/hud_dist.h distUpdate, the
// 0x1ce2d0 __update_distmeter port) against the sprite-handle contract:
//   1. The sprite-head writes (rec+0x50) go through spRegisterHandle, so the
//      renderer can resolve them back via spResolveHandle (a raw truncated
//      pointer would not be registered and would resolve to null).
//   2. The digit/unit widths are written to rec+0x20 from each head's +2 short.
//   3. The x positions are written into the attach group's sub entries
//      (SprAttachSub.dx). They come from the plain sub_ptr, not from a handle,
//      so there is no position handle left to lock.
// The head width is 10 and the digit advance is the num_width table (27), so
// the position checks tell the two apart. The expected positions are literals.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "graphics/hud_dist.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                   \
  do {                                                                     \
    if (!(cond)) {                                                         \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);           \
      ++failures;                                                          \
    }                                                                      \
  } while (0)

// A mode-0 TXM package: getTxmDatHead(pkg, i) == pkg + 4 + i*0x14. Each head
// is 0x14 bytes; the glyph width is the +2 short.
struct TxmPkg {
  int mode;
  char heads[0x22 * 0x14];
  void* head(int i) { return heads + i * 0x14; }
  void setWidth(int i, short w) { *(short*)((char*)head(i) + 2) = w; }
};

static uint32_t rdU(const void* rec, int off) {
  uint32_t v = 0;
  std::memcpy(&v, static_cast<const unsigned char*>(rec) + off, sizeof(v));
  return v;
}
static int rdI(const void* rec, int off) { return static_cast<int>(rdU(rec, off)); }

int main() {
  GameState gs;
  std::memset(&gs, 0, sizeof(gs));
  nativeGameSession() = &gs;

  static TxmPkg txmBig;  // spManTxmBig: digits 0x15-0x1d, unit 0x20/0x21, "!" 0x14
  static TxmPkg spMan;   // gameSpMan: approaching 10
  txmBig.mode = 0;
  spMan.mode = 0;
  for (int i = 0; i < 0x22; i++) {
    txmBig.setWidth(i, 10);  // digit/unit width
    spMan.setWidth(i, 20);   // station/approach width
  }
  gs.spManTxmBig = &txmBig;
  gs.gameSpMan = &spMan;

  // Seven sprite records (0x60 bytes each: room for the +0x50 head handle).
  static unsigned char recs[7][0x60];
  std::memset(recs, 0, sizeof(recs));

  // The attach group: seven sub entries (the x offsets) behind a plain sub_ptr.
  static gfx::SprAttachSub subs[7];
  std::memset(subs, 0, sizeof(subs));
  gfx::SprAttachGroup grp{};
  grp.count = 7;
  grp.sub_ptr = subs;

  // Live distance 42.0 m: 4200 cm, past 999, so the unit is the 0x21 head and
  // the readout is whole metres (42). Mode 4 is approaching + "!"
  // (mode & ~4 == 0, mode != 0).
  static float live = 42.0f;
  hudsp::DistHud m{};
  m.attach = &grp;
  for (int i = 0; i < 7; i++) m.sp[i] = recs[i];
  m.live = &live;
  m.mode = 4;
  m.thr = 0.1f;

  hudsp::distUpdate(m);

  // --- the head stores are registered (resolvable via spResolveHandle) -----
  void* expectOnes = txmBig.head(0x15 + 2);    // ones = 2
  void* expectTens = txmBig.head(0x15 + 4);    // tens = 4
  void* expectUnit = txmBig.head(0x21);        // unit head 0x21 (the km flag)
  void* expectApproach = spMan.head(10);       // approaching
  void* expectBang = txmBig.head(0x14);        // "!"
  CHECK(spResolveHandle(rdU(recs[2], 0x50)) == expectOnes,
        "rec2 (ones) head registered");
  CHECK(spResolveHandle(rdU(recs[3], 0x50)) == expectTens,
        "rec3 (tens) head registered");
  CHECK(spResolveHandle(rdU(recs[6], 0x50)) == expectUnit,
        "rec6 (unit) head registered");
  CHECK(spResolveHandle(rdU(recs[0], 0x50)) == expectApproach,
        "rec0 (approaching) head registered");
  CHECK(spResolveHandle(rdU(recs[1], 0x50)) == expectBang,
        "rec1 (\"!\") head registered");

  // --- the widths (head +2 short, written to rec+0x20) ---------------------
  CHECK(rdI(recs[2], 0x20) == 10, "rec2 (ones) width");
  CHECK(rdI(recs[3], 0x20) == 10, "rec3 (tens) width");
  CHECK(rdI(recs[4], 0x20) == 0, "rec4 (hundreds) width 0 (not rendered)");
  CHECK(rdI(recs[5], 0x20) == 0, "rec5 (thousands) width 0 (not rendered)");
  CHECK(rdI(recs[6], 0x20) == 10, "rec6 (unit) width");

  // --- the x positions (the attach group's sub entries) --------------------
  // ones x = 0x75 - 27 (num_width); tens x = ones x - 27.
  CHECK(subs[2].dx == 90, "sub2 (ones) x = 0x75 - 27");
  CHECK(subs[3].dx == 63, "sub3 (tens) x = 90 - 27");
  // mode 4 (approaching + "!"): icon x = -34, "!" x = 0x58.
  CHECK(subs[0].dx == -34, "sub0 (icon) x, mode 4");
  CHECK(subs[1].dx == 0x58, "sub1 (\"!\") x, mode 4");

  if (failures) {
    std::printf("dist_meter_update: %d FAIL\n", failures);
    return 1;
  }
  std::printf("dist_meter_update: all PASS\n");
  return 0;
}
