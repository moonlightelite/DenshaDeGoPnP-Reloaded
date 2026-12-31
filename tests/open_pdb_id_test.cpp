// Locks the openPdbID (0x204e70) port against the disassembly.
//
// openPdbID is the PDB slot allocator (76 bytes, 0x204e70-0x204eba; two
// parameters: the slot id and the load variant). It claims a slot in the
// fixed 128-entry pdbctl pool (base 0x6e2584, 0x30-byte stride):
//   * explicit id in [0, 0x7f]: claim that slot directly;
//   * negative id: scan slots 0..0x7f for the first slot whose in-use flag
//     (+0x28) is clear, and claim it;
//   * id > 0x7f: no slot (returns 0).
// On claim it stores the load-variant word at +0x2c (FIRST) and sets the
// in-use flag at +0x28 to 1 (SECOND), then returns the slot address.
//
// Phase 1 drives the direct path (id in [0, 0x7f], including the 0x7f bound):
// the returned slot address is pool + id*0x30, and the +0x2c/+0x28 writes are
// byte-exact. Phase 2 is the scan path (negative id): the first free slot is
// claimed. Phase 3 is the out-of-range path (id > 0x7f): no slot. Phase 4 is
// the no-free-slot path (all 128 slots in-use): no slot. Phase 5 is the
// unbound-pool negative control (hardening; the original would fault).
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "graphics/open_pdb_id.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// ── The pdbctl pool fixture (128 slots of 0x30 bytes) ───────────────────────
static gfx::PdbCtl g_pool[0x80];

static void reset() {
  std::memset(g_pool, 0, sizeof(g_pool));
  bindOpenPdbPool(g_pool);
}

int main() {
  // ── Phase 1: the direct path — id in [0, 0x7f] ────────────────────────────
  reset();
  void* slot = impl_openPdbID(5, 0x11223344);
  CHECK(slot == &g_pool[5], "phase1: id=5 -> slot address = pool + 5*0x30");
  CHECK(g_pool[5].inUseFlg == 1, "phase1: +0x28 in-use flag set to 1");
  CHECK(g_pool[5].loadVariant == 0x11223344, "phase1: +0x2c load variant stored");
  // The neighbouring slots are untouched.
  CHECK(g_pool[4].inUseFlg == 0, "phase1: slot 4 untouched");
  CHECK(g_pool[6].inUseFlg == 0, "phase1: slot 6 untouched");
  // The upper boundary: id = 0x7f is valid.
  void* slotHi = impl_openPdbID(0x7f, 7);
  CHECK(slotHi == &g_pool[0x7f], "phase1: id=0x7f -> slot address = pool + 0x7f*0x30");
  CHECK(g_pool[0x7f].inUseFlg == 1, "phase1: slot 0x7f in-use flag set");
  CHECK(g_pool[0x7f].loadVariant == 7, "phase1: slot 0x7f load variant stored");

  // ── Phase 2: the scan path — negative id ───────────────────────────────────
  reset();
  // Mark slots 0, 1, 2 as in-use; the scan should find slot 3.
  g_pool[0].inUseFlg = 1;
  g_pool[1].inUseFlg = 1;
  g_pool[2].inUseFlg = 1;
  void* slotScan = impl_openPdbID(-1, 42);
  CHECK(slotScan == &g_pool[3], "phase2: scan finds the first free slot (3)");
  CHECK(g_pool[3].inUseFlg == 1, "phase2: slot 3 in-use flag set");
  CHECK(g_pool[3].loadVariant == 42, "phase2: slot 3 load variant stored");
  // The earlier in-use slots are untouched; the next slot is untouched.
  CHECK(g_pool[0].inUseFlg == 1, "phase2: slot 0 still in-use");
  CHECK(g_pool[2].inUseFlg == 1, "phase2: slot 2 still in-use");
  CHECK(g_pool[4].inUseFlg == 0, "phase2: slot 4 untouched");

  // ── Phase 3: the out-of-range path — id > 0x7f ─────────────────────────────
  reset();
  CHECK(impl_openPdbID(0x80, 0) == nullptr, "phase3: id=0x80 -> no slot (out of range)");
  CHECK(impl_openPdbID(0x100, 0) == nullptr, "phase3: id=0x100 -> no slot (out of range)");
  bool anyClaimed = false;
  for (int i = 0; i < 0x80; ++i)
    if (g_pool[i].inUseFlg != 0) anyClaimed = true;
  CHECK(!anyClaimed, "phase3: no slot claimed for out-of-range id");

  // ── Phase 4: the no-free-slot path — all 128 slots in-use ──────────────────
  reset();
  for (int i = 0; i < 0x80; ++i) g_pool[i].inUseFlg = 1;
  CHECK(impl_openPdbID(-1, 0) == nullptr, "phase4: all slots in-use -> scan finds none");

  // ── Phase 5: the unbound-pool negative control (hardening) ─────────────────
  unbindOpenPdbPool();
  CHECK(impl_openPdbID(5, 0) == nullptr, "phase5: unbound pool -> no slot (hardening)");

  if (failures == 0) std::printf("open_pdb_id_test: all checks passed\n");
  return failures;
}
