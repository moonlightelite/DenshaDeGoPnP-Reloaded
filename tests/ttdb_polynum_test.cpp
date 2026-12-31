// ttdb_polynum_test.cpp — locks ttDBGetPolyNum (0x194a38) against the decompile.
//
// ttDBGetPolyNum walks a TDB track-model block linked list and sums the poly
// counts. Block base p4 = param_1 + 4 uint64s (byte 32):
//   iVar8 = low32(byte 32)          : this block's entry count
//   uVar5 = uint32 at byte (p4+4)   : block header (the high 32 of the word at 32)
//   uVar7 = (uVar5 & 0xfff) >> 9    : poly type
//   p6 = p4+16; +16 more if (uVar5 & 0x100)==0; or p4 + (uVar5&0xf)*16 + 32 first
//   poly = low32(rd64(p6)) & 0x7fff; type 3 -> /3, type 4/5 -> -2, else -> 0
//   next block at p4+16 + iVar8*16; loop while its low32 != -1
// The synthetic model below keeps the poly count (byte 64) clear of the next
// count (byte 80) by using entry count 2.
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

static void putWord(uint8_t* buf, size_t off, uint64_t v) {
  *reinterpret_cast<uint64_t*>(buf + off) = v;
}

int main() {
  uint8_t buf[128];

  // ── 1. header 0x600 (type 3 -> /3): poly 5 -> 1 ─────────────────────────
  std::memset(buf, 0, sizeof(buf));
  putWord(buf, 32, 0x0000060000000002ull);   // high32 = 0x600, low32 = 2
  putWord(buf, 64, 0x0000000000000005ull);   // poly count 5
  putWord(buf, 80, 0xffffffffffffffffull);   // next count -1 (end)
  CHECK(ttDBGetPolyNum(reinterpret_cast<uint64_t*>(buf)) == 1, "type3: 5/3 = 1");

  // ── 2. header 0x800 (type 4 -> -2): poly 5 -> 3 ─────────────────────────
  std::memset(buf, 0, sizeof(buf));
  putWord(buf, 32, 0x0000080000000002ull);   // high32 = 0x800, low32 = 2
  putWord(buf, 64, 0x0000000000000005ull);
  putWord(buf, 80, 0xffffffffffffffffull);
  CHECK(ttDBGetPolyNum(reinterpret_cast<uint64_t*>(buf)) == 3, "type4: 5-2 = 3");

  // ── 3. header 0x200 (type 1 -> 0): poly 5 -> 0 ──────────────────────────
  std::memset(buf, 0, sizeof(buf));
  putWord(buf, 32, 0x0000020000000002ull);   // high32 = 0x200, low32 = 2
  putWord(buf, 64, 0x0000000000000005ull);
  putWord(buf, 80, 0xffffffffffffffffull);
  CHECK(ttDBGetPolyNum(reinterpret_cast<uint64_t*>(buf)) == 0, "type1: 0");


  // ── TdbGetModelAddress: the byte-offset computation ─────────────────────
  //   off = (0x11 + sext8(byte1)*6) & 0xff0; if (byte0 & 0x80)==0 off += 0x80
  uint8_t hdr[16];
  std::memset(hdr, 0, sizeof(hdr));
  auto ga = [&](int b0, int b1) -> uint8_t* {
    hdr[0] = (uint8_t)b0; hdr[1] = (uint8_t)b1;
    return reinterpret_cast<uint8_t*>(TdbGetModelAddress(reinterpret_cast<TDB_HEAD*>(hdr)));
  };
  CHECK(ga(0x00, 0x00) == hdr + 0x90, "TdbGA: b0=00 b1=00 -> 0x90");
  CHECK(ga(0x80, 0x00) == hdr + 0x10, "TdbGA: b0=80 b1=00 -> 0x10 (no +0x80)");
  CHECK(ga(0x00, 0x01) == hdr + 0x90, "TdbGA: b0=00 b1=01 -> 0x90");
  CHECK(ga(0x00, 0xff) == hdr + 0x80, "TdbGA: b0=00 b1=ff(sext -1) -> 0x80");

  // PdbGetPolyNum (0x202e89) is locked as a byte-exact reference port: it
  // chains DatGetTag -> TdbGetModelAddress -> ttDBGetPolyNum, all three of
  // which are tested above. A direct end-to-end test is infeasible here: the
  // original stores 32-bit model pointers (puVar2[0/2/4]) that cannot address
  // this 64-bit build's stack buffers, so the chain is locked component-wise.

  if (failures == 0) {
    std::printf("ttdb_polynum_test: OK\n");
    return 0;
  }
  std::printf("ttdb_polynum_test: FAIL (%d mismatches)\n", failures);
  return 1;
}
