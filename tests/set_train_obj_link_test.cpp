// Locks the __settrainobjlink (0x1b2478) port against the disassembly.
//
// __settrainobjlink is the per-car train object linker (106 instructions,
// Thumb-2, 0x1b2478..0x1b2599, 17 basic blocks, 1 call to objLinkPdb @
// 0x200fc4). For each car (loop bound carFlags = B[0x44], running while
// count < carFlags - 2 unsigned) it walks the per-car record table (recTable
// = B[0x40]; each record rec = recTable[0xb0] + u*4 words, rec[0]=typeTag,
// rec[1]=flags, rec[3]=idx) and links the car's objctl (obj = B[0][u+2]) to
// its PDB (pdb = B[0x3c]) via objLinkPdb, then stamps the objctl's three
// render fields (0x11c objId, 0x120 mode/seed, 0x124 type tag). Three paths,
// chosen by rec[1] (the flags word):
//
//   Path A  (flags & 0x20000, bit 17): the MAIN bank. r7 is REFRESHED from
//           rec[3] (idx); X = A[0x14] + r7; mode = 0xba83126f; type = 2.
//           Guarded by recTable[0x10] (bank0) != 0 (else skip the link).
//   Path B  (flags & 0xe0000, bit 17 clear): the VARIANT banks. r7 is the
//           caller's AMBIENT (stale) value. The exact ARM test
//           `lsls r2, flags, #13; bpl` picks the sub-bank:
//             (flags << 13) > 0  (block 13): X = recTable[0x10] + r7 +
//               recTable[0x14] + A_word[C + 0x2d]; guard recTable[0x18] != 0.
//             (flags << 13) <= 0 (block 14): X = recTable[0x10] + r7 + A[0x18];
//               guard recTable[0x14] != 0.
//           mode = 0xba83126f; type = 2.
//   Path C  (flags & 0xe0000 == 0): the NORMAL link. objLinkPdb(obj, pdb, idx);
//           if typeTag (rec[0]) == 4 -> "skip" (no store); else the full store:
//           objId = A[0x2a8] + (idx + carSlot*32)*2, mode = 0, type = 3.
//
// The objId store on paths A/B is A[0x2a8] + (X + recTable[2]*32)*2 (carSlot =
// recTable[2]). After each record the count advances by 1; the loop returns
// when count >= (carFlags - 2) unsigned. The original returns carFlags; the
// port is void (the caller ignores the return value).
//
// Phases:
//   1. carFlags == 2 -> early return (no seam calls, no writes).
//   2. Path A (bank0 != 0) -> the link + the 3 stores + r7 REFRESH (X uses
//      rec[3], not the passed r7).
//   3. Path A (bank0 == 0) -> skip (no seam call, no writes).
//   4. Path B block 13 (guard13 != 0) -> the link + stores + STALE r7;
//      verifies the A_word[C + 0x2d] read offset.
//   6. Path B block 14 (guard14 != 0) -> the link + stores + STALE r7.
//   7. Path B block 14 (guard14 == 0) -> skip.
//   8. Path C (typeTag != 4) -> the link + the full store (type 3, mode 0).
//   9. Path C (typeTag == 4) -> the link happens, no store (the skip).
//   10. Hardening (not in the original): null A / null B / null recTable.

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <sys/mman.h>
#include "map_32bit_compat.h"
#include <cstdlib>

#include "graphics/set_train_obj_link.h"

using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// ── The host-mirror fixture ─────────────────────────────────────────────────
// The port reads B[0] (base), B[0x3c] (pdb), B[0x40] (recTable) and
// base[u+2] (obj) as u32 tokens and reinterprets them as host pointers. On a
// 64-bit host those tokens are only valid if the blocks live below 4GB, so the
// whole fixture is laid out in one contiguous MAP_32BIT buffer (guaranteed in
// the first 2GB). All the u32 tokens are the addresses of blocks in g_buf.

constexpr size_t kBufBytes = 4096;
constexpr size_t kObjWords = 0x130 / 4;  // 76 words (the _objctl mirror)

static uint8_t* g_buf = nullptr;
static uint32_t* A = nullptr;       // _trainsys mirror, 256 words
static uint32_t* B = nullptr;       // _trainobj mirror, 32 words
static uint32_t* g_base = nullptr;  // the objctl base array (base), 16 words
static uint32_t* g_recTable = nullptr;  // 64 words
static uint32_t* g_recBase = nullptr;   // per-car records, 16 records * 4 words
static uint32_t* g_pdb = nullptr;       // _pdbctl mirror, 16 words
static uint32_t* g_obj[4];              // 4 objctl blocks (76 words each)

// The objctl field words this port writes (0x11c / 0x120 / 0x124).
constexpr uint32_t kWObjId = 0x11c / 4;  // 71
constexpr uint32_t kWMode = 0x120 / 4;   // 72
constexpr uint32_t kWType = 0x124 / 4;   // 73

constexpr uint32_t kConstTag = 0xba83126f;  // -0.001f, stored raw
constexpr uint32_t kR7 = 0xDEAD;            // the passed (stale) r7

static void setupFixture() {
  g_buf = static_cast<uint8_t*>(
      mmap(nullptr, kBufBytes, PROT_READ | PROT_WRITE,
           MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0));
  if (g_buf == MAP_FAILED) {
    std::printf("set_train_obj_link_test: mmap(MAP_32BIT) failed\n");
    std::exit(1);
  }
  size_t off = 0;
  A = reinterpret_cast<uint32_t*>(g_buf + off); off += 256 * 4;
  B = reinterpret_cast<uint32_t*>(g_buf + off); off += 32 * 4;
  g_base = reinterpret_cast<uint32_t*>(g_buf + off); off += 16 * 4;
  g_recTable = reinterpret_cast<uint32_t*>(g_buf + off); off += 64 * 4;
  g_recBase = reinterpret_cast<uint32_t*>(g_buf + off); off += 64 * 4;
  g_pdb = reinterpret_cast<uint32_t*>(g_buf + off); off += 16 * 4;
  for (int i = 0; i < 4; ++i) {
    g_obj[i] = reinterpret_cast<uint32_t*>(g_buf + off); off += kObjWords * 4;
  }
}

// ── Seam recorder (objLinkPdb) ──────────────────────────────────────────────
struct LinkRec {
  const void* obj;
  const void* pdb;
  int32_t subIdx;
};
static LinkRec g_log[16];
static int g_logN = 0;

static void f_objLinkPdb(void* obj, void* pdb, int32_t subIdx) {
  if (g_logN < 16) g_log[g_logN] = {obj, pdb, subIdx};
  ++g_logN;
}

// ── Fixture reset ───────────────────────────────────────────────────────────
// carFlags = 3 -> loop bound = carFlags - 2 = 1 -> exactly ONE iteration
// (u = 0, obj = base[2], rec = g_recBase[0..3]).
static void reset() {
  g_logN = 0;
  for (size_t i = 0; i < 256; ++i) A[i] = 0xA0000000u + i;
  for (size_t i = 0; i < 32; ++i) B[i] = 0xB0000000u + i;
  for (size_t i = 0; i < 16; ++i) g_base[i] = 0;
  for (size_t i = 0; i < 64; ++i) g_recTable[i] = 0xC0000000u + i;
  for (size_t i = 0; i < 64; ++i) g_recBase[i] = 0xD0000000u + i;
  for (size_t i = 0; i < 16; ++i) g_pdb[i] = 0xE0000000u + i;
  for (int b = 0; b < 4; ++b)
    for (size_t i = 0; i < kObjWords; ++i)
      g_obj[b][i] = 0xF0000000u + static_cast<uint32_t>(b * kObjWords + i);

  // Pointer wiring: the u32 tokens ARE the block addresses (valid: MAP_32BIT).
  B[0] = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(g_base));   // base
  B[15] = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(g_pdb));   // pdb
  B[16] = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(g_recTable));
  B[17] = 3;  // carFlags = 3 -> 1 iteration
  g_recTable[0x2c] = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(g_recBase));
  g_base[2] = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(g_obj[0]));

  // Defaults (overridden per phase):
  A[0x14 / 4] = 100;    // A[5]  (path A offset)
  A[0x18 / 4] = 200;    // A[6]  (block 14 offset)
  A[0x2a8 / 4] = 1000;  // A[0x6d] (objectIdBase)
  A[0x2d] = 300;        // A_word[C + 0x2d] for C = 0 (block 13 offset)
  g_recTable[2] = 5;        // carSlot
  g_recTable[0x10 / 4] = 50;  // bank0 (path A guard / X term)
  g_recTable[0x14 / 4] = 60;  // t14 (block 14 guard / X term)
  g_recTable[0x18 / 4] = 70;  // t18 (block 13 guard)
  // record 0 (g_recBase[0..3]):
  g_recBase[0] = 1;   // typeTag
  g_recBase[1] = 0;   // flags (path C by default)
  g_recBase[2] = 0;
  g_recBase[3] = 10;  // idx (also the path-A r7 refresh source)

  set_train_obj_link_detail::bindObjLinkPdb(f_objLinkPdb);
}

static bool objAllSentinel(int b) {
  return g_obj[b][kWObjId] == 0xF0000000u + static_cast<uint32_t>(b * kObjWords + kWObjId) &&
         g_obj[b][kWMode] == 0xF0000000u + static_cast<uint32_t>(b * kObjWords + kWMode) &&
         g_obj[b][kWType] == 0xF0000000u + static_cast<uint32_t>(b * kObjWords + kWType);
}

int main() {
  setupFixture();

  // ── Phase 1: carFlags == 2 -> early return ────────────────────────────────
  reset();
  B[17] = 2;  // carFlags = 2
  impl_setTrainObjLink(A, B, 0, kR7);
  CHECK(g_logN == 0, "p1: carFlags=2 -> no seam calls");
  CHECK(objAllSentinel(0), "p1: carFlags=2 -> obj0 untouched");

  // ── Phase 2: path A (bank0 != 0) -> link + stores + r7 REFRESH ────────────
  reset();
  g_recBase[1] = 0x20000;  // bit 17 -> path A
  // X = A[0x14] + r7_refreshed = 100 + rec[3](10) = 110 (r7 NOT the passed
  // 0xDEAD, proving the refresh).
  impl_setTrainObjLink(A, B, 0, kR7);
  CHECK(g_logN == 1, "p2: path A -> 1 objLinkPdb call");
  CHECK(g_log[0].obj == g_obj[0], "p2: path A -> obj = base[2]");
  CHECK(g_log[0].pdb == g_pdb, "p2: path A -> pdb = B[0x3c]");
  CHECK(g_log[0].subIdx == 110, "p2: path A -> X = A[0x14] + rec[3] (r7 refreshed)");
  CHECK(g_obj[0][kWType] == 2, "p2: path A -> obj[0x124] = 2");
  CHECK(g_obj[0][kWMode] == kConstTag, "p2: path A -> obj[0x120] = 0xba83126f");
  // objId = A[0x2a8] + (X + carSlot*32)*2 = 1000 + (110 + 5*32)*2 = 1000 + 540.
  CHECK(g_obj[0][kWObjId] == 1000 + (110 + 160) * 2, "p2: path A -> obj[0x11c] = objId");

  // ── Phase 3: path A (bank0 == 0) -> skip ──────────────────────────────────
  reset();
  g_recBase[1] = 0x20000;  // bit 17 -> path A
  g_recTable[0x10 / 4] = 0;  // bank0 = 0 -> skip the link
  impl_setTrainObjLink(A, B, 0, kR7);
  CHECK(g_logN == 0, "p3: path A bank0=0 -> no seam calls");
  CHECK(objAllSentinel(0), "p3: path A bank0=0 -> obj0 untouched");

  // ── Phase 4: path B block 13 (guard13 != 0) -> link + stores + STALE r7 ──
  reset();
  g_recBase[1] = 0x80000u | 1u;  // bit 19 + bit 0: path B, (flags<<13) > 0
  // X = recTable[0x10] + r7_stale + recTable[0x14] + A_word[C + 0x2d]
  //   = 50 + 0xDEAD + 60 + A[0x2d](300) = 57415.
  impl_setTrainObjLink(A, B, 0, kR7);
  CHECK(g_logN == 1, "p4: path B block13 -> 1 objLinkPdb call");
  CHECK(g_log[0].obj == g_obj[0], "p4: path B block13 -> obj = base[2]");
  CHECK(g_log[0].pdb == g_pdb, "p4: path B block13 -> pdb");
  CHECK(g_log[0].subIdx == static_cast<int32_t>(50 + kR7 + 60 + 300),
        "p4: path B block13 -> X = recTable[0x10] + r7(stale) + recTable[0x14] + A_word[C+0x2d]");
  CHECK(g_obj[0][kWType] == 2, "p4: path B block13 -> obj[0x124] = 2");
  CHECK(g_obj[0][kWMode] == kConstTag, "p4: path B block13 -> obj[0x120] = 0xba83126f");
  const int32_t x4 = static_cast<int32_t>(50 + kR7 + 60 + 300);
  CHECK(g_obj[0][kWObjId] == 1000 + (static_cast<uint32_t>(x4) + 160) * 2,
        "p4: path B block13 -> obj[0x11c] = objId");

  // ── Phase 5: path B block 13 (guard13 == 0) -> skip ───────────────────────
  reset();
  g_recBase[1] = 0x80000u | 1u;  // path B block 13
  g_recTable[0x18 / 4] = 0;  // guard13 = 0 -> skip
  impl_setTrainObjLink(A, B, 0, kR7);
  CHECK(g_logN == 0, "p5: path B block13 guard13=0 -> no seam calls");
  CHECK(objAllSentinel(0), "p5: path B block13 guard13=0 -> obj0 untouched");

  // ── Phase 6: path B block 14 (guard14 != 0) -> link + stores + STALE r7 ──
  reset();
  g_recBase[1] = 0x40000u;  // bit 18: path B, (flags<<13) <= 0 (sign bit set)
  // X = recTable[0x10] + r7_stale + A[0x18] = 50 + 0xDEAD + 200 = 57255.
  impl_setTrainObjLink(A, B, 0, kR7);
  CHECK(g_logN == 1, "p6: path B block14 -> 1 objLinkPdb call");
  CHECK(g_log[0].obj == g_obj[0], "p6: path B block14 -> obj = base[2]");
  CHECK(g_log[0].pdb == g_pdb, "p6: path B block14 -> pdb");
  CHECK(g_log[0].subIdx == static_cast<int32_t>(50 + kR7 + 200),
        "p6: path B block14 -> X = recTable[0x10] + r7(stale) + A[0x18]");
  CHECK(g_obj[0][kWType] == 2, "p6: path B block14 -> obj[0x124] = 2");
  CHECK(g_obj[0][kWMode] == kConstTag, "p6: path B block14 -> obj[0x120] = 0xba83126f");
  const int32_t x6 = static_cast<int32_t>(50 + kR7 + 200);
  CHECK(g_obj[0][kWObjId] == 1000 + (static_cast<uint32_t>(x6) + 160) * 2,
        "p6: path B block14 -> obj[0x11c] = objId");

  // ── Phase 7: path B block 14 (guard14 == 0) -> skip ───────────────────────
  reset();
  g_recBase[1] = 0x40000u;  // path B block 14
  g_recTable[0x14 / 4] = 0;  // guard14 = 0 -> skip
  impl_setTrainObjLink(A, B, 0, kR7);
  CHECK(g_logN == 0, "p7: path B block14 guard14=0 -> no seam calls");
  CHECK(objAllSentinel(0), "p7: path B block14 guard14=0 -> obj0 untouched");

  // ── Phase 8: path C (typeTag != 4) -> link + full store ───────────────────
  reset();
  g_recBase[1] = 0;      // flags = 0 -> path C
  g_recBase[0] = 1;      // typeTag = 1 (not 4) -> full store
  // objLinkPdb(obj, pdb, idx=10); objId = A[0x2a8] + (idx + carSlot*32)*2
  //   = 1000 + (10 + 160)*2 = 1000 + 340 = 1340.
  impl_setTrainObjLink(A, B, 0, kR7);
  CHECK(g_logN == 1, "p8: path C -> 1 objLinkPdb call");
  CHECK(g_log[0].obj == g_obj[0], "p8: path C -> obj = base[2]");
  CHECK(g_log[0].pdb == g_pdb, "p8: path C -> pdb");
  CHECK(g_log[0].subIdx == 10, "p8: path C -> subIdx = idx (rec[3])");
  CHECK(g_obj[0][kWType] == 3, "p8: path C -> obj[0x124] = 3");
  CHECK(g_obj[0][kWMode] == 0, "p8: path C -> obj[0x120] = 0");
  CHECK(g_obj[0][kWObjId] == 1000 + (10 + 160) * 2, "p8: path C -> obj[0x11c] = objId");

  // ── Phase 9: path C (typeTag == 4) -> link + NO store (skip) ──────────────
  reset();
  g_recBase[1] = 0;  // flags = 0 -> path C
  g_recBase[0] = 4;  // typeTag = 4 -> skip the full store
  impl_setTrainObjLink(A, B, 0, kR7);
  CHECK(g_logN == 1, "p9: path C typeTag=4 -> objLinkPdb STILL called");
  CHECK(g_log[0].subIdx == 10, "p9: path C typeTag=4 -> subIdx = idx");
  CHECK(objAllSentinel(0), "p9: path C typeTag=4 -> obj0 NOT stored");

  // ── Phase 10: hardening (not in the original) ─────────────────────────────
  // 10a: null A -> the original faults at the first load; the port skips.
  reset();
  impl_setTrainObjLink(nullptr, B, 0, kR7);
  CHECK(g_logN == 0, "p10a: A=null -> no seam calls (hardened skip)");

  // 10b: null B -> no seam calls.
  reset();
  impl_setTrainObjLink(A, nullptr, 0, kR7);
  CHECK(g_logN == 0, "p10b: B=null -> no seam calls (hardened skip)");

  // 10c: null recTable (B[0x40] = 0) -> no seam calls.
  reset();
  B[16] = 0;
  impl_setTrainObjLink(A, B, 0, kR7);
  CHECK(g_logN == 0, "p10c: recTable=null -> no seam calls (hardened skip)");

  if (failures == 0) std::printf("set_train_obj_link_test: all checks passed\n");
  return failures;
}
