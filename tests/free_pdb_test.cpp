// Locks the freePdb (0x2055d5) port against the disassembly.
//
// freePdb is the single-_pdbctl teardown (9 instructions, 0x2055d4-0x2055ea;
// one parameter, the _pdbctl block): exactly two operations, in this order:
//   1. CdCancelQueueFileByID(*(block+0x14), block+4)  — 0x2055d8/da/dc
//      (fileID1 BY VALUE, the +0x4 dataPtr1 slot ADDRESS)
//   2. CdCancelQueueFileByID(*(block+0x18), block+8)  — 0x2055e0/e2/ea
//      (fileID2 BY VALUE, the +0x8 texDirPtr slot ADDRESS) [TAIL call]
//
// The return values are ignored (no use of r0 between the bl and the tail
// b.w). The +0x4/+0x8 words are NOT written by freePdb itself — nulling them
// is a side-effect of the CdCancelQueueFileByID callee (its XfreeN path),
// carried by the seam; the recording fixture below does NOT null them, so
// any write of the run would be the port's own (wrong) store.
//
// Phase 1 drives the happy path with distinct fileIDs and distinct slot
// sentinels: the exact 2-call log (ids + slot addresses, in order). Phase 2
// is the null-parameter negative control (the original would fault; the port
// hardens to a skip — zero calls). Phase 3 is the unbound-seam negative
// control (seam nulled: zero calls). The negative controls also prove the
// checker discriminates: a swapped order is rejected by the sequence check.
#include <cstdint>
#include <cstdio>

#include "graphics/free_pdb.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// ── The _pdbctl block fixture (the 0x30-byte layout) ─────────────────────────
// u32[12]; the fields freePdb touches:
//   word 1 (+0x04) dataPtr1  — out-slot 1 (ADDRESS passed)
//   word 2 (+0x08) texDirPtr — out-slot 2 (ADDRESS passed)
//   word 5 (+0x14) fileID1   — BY VALUE
//   word 6 (+0x18) fileID2   — BY VALUE
static uint32_t g_block[12];

// ── Operation log (the CdCancelQueueFileByID calls) ─────────────────────────
// The out-slot is identified by pointer: &g_block[1] = the +0x4 dataPtr1
// slot, &g_block[2] = the +0x8 texDirPtr slot.
enum { SLOT_NONE = -1, SLOT_DATA = 0, SLOT_TEXDIR = 1 };

struct CancelRec {
  uint32_t fileID;
  int slot;
};
static CancelRec g_log[8];
static int g_logN = 0;

// CdCancelQueueFileByID(uint, void**) @ 0x1acca8 — RECORD ONLY. The real
// callee walks the file queue and may free/null *out; this fixture records
// the (file_id, out) pair and leaves *out untouched (see the header note).
static uint32_t f_cdCancel(uint32_t file_id, void** out) {
  int slot = SLOT_NONE;
  if (out == reinterpret_cast<void**>(&g_block[1])) slot = SLOT_DATA;
  if (out == reinterpret_cast<void**>(&g_block[2])) slot = SLOT_TEXDIR;
  if (g_logN < 8) {
    g_log[g_logN].fileID = file_id;
    g_log[g_logN].slot = slot;
    ++g_logN;
  }
  return 0;  // the return is discarded by freePdb
}

static void reset() {
  g_logN = 0;
  for (int i = 0; i < 12; ++i) g_block[i] = 0;
  g_block[1] = 0xAAAAAAAA;  // dataPtr1 sentinel (the ADDRESS is what matters)
  g_block[2] = 0xBBBBBBBB;  // texDirPtr sentinel
  g_block[5] = 0x11;        // fileID1
  g_block[6] = 0x22;        // fileID2
}

int main() {
  // ── Phase 1: the happy path — the exact 2-call sequence ───────────────────
  reset();
  free_pdb_detail::bindCdCancelQueueFileByID(f_cdCancel);
  impl_freePdb(g_block);

  CHECK(g_logN == 2, "phase1: exactly 2 CdCancelQueueFileByID calls");
  CHECK(g_log[0].fileID == 0x11, "phase1: call 1 fileID = *(+0x14) = 0x11");
  CHECK(g_log[0].slot == SLOT_DATA, "phase1: call 1 out-slot = +0x4 (dataPtr1)");
  CHECK(g_log[1].fileID == 0x22, "phase1: call 2 fileID = *(+0x18) = 0x22");
  CHECK(g_log[1].slot == SLOT_TEXDIR, "phase1: call 2 out-slot = +0x8 (texDirPtr)");
  // The +0x4/+0x8 words are untouched by freePdb itself (the fixture never
  // writes them; the callee's nulling is a seam side-effect).
  CHECK(g_block[1] == 0xAAAAAAAA, "phase1: +0x4 word not written by freePdb");
  CHECK(g_block[2] == 0xBBBBBBBB, "phase1: +0x8 word not written by freePdb");
  CHECK(g_block[5] == 0x11, "phase1: +0x14 word not written by freePdb");
  CHECK(g_block[6] == 0x22, "phase1: +0x18 word not written by freePdb");

  // Negative control: a swapped order must NOT match the expected log.
  {
    const CancelRec expect[2] = {{0x11, SLOT_DATA}, {0x22, SLOT_TEXDIR}};
    bool swappedMatches = true;
    for (int i = 0; i < 2; ++i) {
      const CancelRec got = (i == 0) ? g_log[1] : g_log[0];  // swapped view
      if (got.fileID != expect[i].fileID || got.slot != expect[i].slot)
        swappedMatches = false;
    }
    CHECK(!swappedMatches, "phase1: swapped order is rejected by the checker");
  }

  // ── Phase 2: null parameter — zero calls (hardening; original would fault) ─
  reset();
  impl_freePdb(nullptr);
  CHECK(g_logN == 0, "phase2: null parameter -> no CdCancel calls");

  // ── Phase 3: unbound seam — zero calls (the port's wiring, not the logic) ─
  reset();
  free_pdb_detail::bindCdCancelQueueFileByID(nullptr);
  impl_freePdb(g_block);
  CHECK(g_logN == 0, "phase3: unbound seam -> no CdCancel calls");

  if (failures == 0) std::printf("free_pdb_test: all checks passed\n");
  return failures;
}
