// Locks the freePdbCtl (0x204e15) port against the disassembly.
//
// freePdbCtl is the whole-pool teardown (29 instructions, 0x204e14-0x204e6c;
// no parameter): the 128-slot pool walk (r4 = 0, 0x30, ..., 0x17d0 against
// base 0x6e2584; the `pld [0x6e26a4 + r4]` is an unobservable prefetch,
// omitted) followed by the Htex teardown. Per slot i, the exact sequence:
//   1. slot = pool[i]                      0x204e2a (the FIRST word)
//   2. if slot != 0:                        0x204e32 (cbz)
//        a. CdCancel(*(slot+0x14), slot+4)  0x204e30/34/36  (fileID1 BY VALUE,
//                                                          +0x4 slot ADDRESS)
//        b. CdCancel(*(slot+0x18), slot+8)  0x204e3a/3c/40  (fileID2 BY VALUE,
//                                                          +0x8 slot ADDRESS)
//        c. RE-READ the slot word from the  0x204e44 (ldr.w r3, r4, r9)
//           pool; store 0 at +0x28 of the
//           RE-READ block                  0x204e48 (str.w r8, [r3,#0x28])
//   3. next slot (i += 1, up to 128)
// then:
//   4. h = Htex (0x6e3d84)                  0x204e5c
//   5. if h != 0: WinClose(h) BY VALUE      0x204e60/62
//      Htex = 0 (same non-null path only)   0x204e66/68
//
// The cancels run in ASCENDING slot-index order, fileID1 before fileID2.
// The +0x4/+0x8 out-slots are not written by freePdbCtl itself — the
// recording fixture never nulls them, so any write would be the port's own
// (wrong) store; the final values below are the assertion.
//
// Phase 1: 3 live slots (0, 3, 127) with distinct blocks A/B/C and distinct
// fileIDs — the exact 6-call log in (fileID, block) order, the +0x28 clears
// on all three blocks, the untouched out-slot/fileID words, and the
// WinClose-by-value + Htex nulling.
// Phase 2 (the reload lock): slot 0 -> block A; the fixture re-points
// g_pool[0] at block B after the FIRST cancel. The second cancel must still
// run on block A (r5 was loaded once at 0x204e2a), and the +0x28 store must
// land on block B (the RELOADED word, 0x204e44) — a port that cached r5
// instead of reloading would clear A+0x28 and leave B+0x28 set.
// Phase 3: Htex null — no WinClose call, the Htex slot left untouched.
// Phase 4: unbound CdCancel seam — zero cancels, but the +0x28 store and
// the whole Htex teardown still run (they are not part of the seam).
// Phase 5: null pool seam — no walk at all, the Htex teardown still runs.
#include <cstdint>
#include <cstdio>

#include "graphics/free_pdb_ctl.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// ── The _pdbctl block fixtures (the 0x30-byte layout, u32[12]) ───────────────
//   word 1 (+0x04) dataPtr1  — out-slot 1 (ADDRESS passed)
//   word 2 (+0x08) texDirPtr — out-slot 2 (ADDRESS passed)
//   word 5 (+0x14) fileID1   — BY VALUE
//   word 6 (+0x18) fileID2   — BY VALUE
//   word 10 (+0x28) inUseFlg  — STORED 0 by freePdbCtl
static uint32_t g_blockA[12];
static uint32_t g_blockB[12];
static uint32_t g_blockC[12];

// ── The pool fixture: 128 slots (slot i = the word at 0x6e2584 + i*0x30) ────
static void* g_pool[0x1800 / 0x30];

// ── Htex fixture (0x6e3d84) ─────────────────────────────────────────────────
static void* g_hTex = nullptr;
static void* g_winClosed = nullptr;

// ── Operation log (the CdCancelQueueFileByID calls) ─────────────────────────
enum { BLK_NONE = -1, BLK_A = 0, BLK_B = 1, BLK_C = 2 };

struct CancelRec {
  uint32_t fileID;
  int blk;
};
static CancelRec g_cancels[32];
static int g_cancelsN = 0;

// The fixture that re-points g_pool[0] at block B after its Nth cancel (0 =
// never; the phase-2 reload lock uses 1).
static int g_repointAfter = 0;

static int outSlotToBlock(void** out) {
  if (out == reinterpret_cast<void**>(&g_blockA[1]) ||
      out == reinterpret_cast<void**>(&g_blockA[2]))
    return BLK_A;
  if (out == reinterpret_cast<void**>(&g_blockB[1]) ||
      out == reinterpret_cast<void**>(&g_blockB[2]))
    return BLK_B;
  if (out == reinterpret_cast<void**>(&g_blockC[1]) ||
      out == reinterpret_cast<void**>(&g_blockC[2]))
    return BLK_C;
  return BLK_NONE;
}

// CdCancelQueueFileByID(uint, void**) @ 0x1acca8 — RECORD ONLY. The real
// callee walks the file queue and may free/null *out; this fixture records
// the (file_id, block) pair and leaves *out untouched.
static uint32_t f_cdCancel(uint32_t file_id, void** out) {
  if (g_cancelsN < 32) {
    g_cancels[g_cancelsN].fileID = file_id;
    g_cancels[g_cancelsN].blk = outSlotToBlock(out);
    ++g_cancelsN;
  }
  if (g_repointAfter > 0 && g_cancelsN == g_repointAfter)
    g_pool[0] = g_blockB;
  return 0;
}

// WinClose(H_WIN*) @ 0x195b80 — RECORD ONLY.
static void f_winClose(void* h) { g_winClosed = h; }

static void armBlock(uint32_t* b, uint32_t id1, uint32_t id2, uint32_t inUse) {
  for (int i = 0; i < 12; ++i) b[i] = 0;
  b[1] = 0xAAAAAAAA;  // dataPtr1 sentinel
  b[2] = 0xBBBBBBBB;  // texDirPtr sentinel
  b[5] = id1;
  b[6] = id2;
  b[10] = inUse;
}

static void resetPool() {
  for (int i = 0; i < 128; ++i) g_pool[i] = nullptr;
}

int main() {
  free_pdb_ctl_detail::bindWinClose(f_winClose);

  // ── Phase 1: 3 live slots (0, 3, 127) — the exact 6-call sequence ─────────
  resetPool();
  armBlock(g_blockA, 0x011, 0x012, 0xFF);
  armBlock(g_blockB, 0x033, 0x034, 0xEE);
  armBlock(g_blockC, 0x127, 0x128, 0x99);
  g_pool[0] = g_blockA;
  g_pool[3] = g_blockB;
  g_pool[127] = g_blockC;
  g_cancelsN = 0;
  g_repointAfter = 0;
  g_winClosed = nullptr;
  g_hTex = reinterpret_cast<void*>(0x6E3D84);  // sentinel handle value

  free_pdb_ctl_detail::bindCdCancelQueueFileByID(f_cdCancel);
  free_pdb_ctl_detail::bindPdbPool(g_pool);
  free_pdb_ctl_detail::bindHTex(&g_hTex);

  impl_freePdbCtl();

  // The 6 cancels in (slot ascending, fileID1 then fileID2) order.
  CHECK(g_cancelsN == 6, "phase1: exactly 6 CdCancel calls (3 live slots)");
  if (g_cancelsN == 6) {
    CHECK(g_cancels[0].fileID == 0x011 && g_cancels[0].blk == BLK_A,
          "phase1: call 1 = slot0 fileID1 (0x011, block A +4 slot)");
    CHECK(g_cancels[1].fileID == 0x012 && g_cancels[1].blk == BLK_A,
          "phase1: call 2 = slot0 fileID2 (0x012, block A +8 slot)");
    CHECK(g_cancels[2].fileID == 0x033 && g_cancels[2].blk == BLK_B,
          "phase1: call 3 = slot3 fileID1 (0x033, block B +4 slot)");
    CHECK(g_cancels[3].fileID == 0x034 && g_cancels[3].blk == BLK_B,
          "phase1: call 4 = slot3 fileID2 (0x034, block B +8 slot)");
    CHECK(g_cancels[4].fileID == 0x127 && g_cancels[4].blk == BLK_C,
          "phase1: call 5 = slot127 fileID1 (0x127, block C +4 slot)");
    CHECK(g_cancels[5].fileID == 0x128 && g_cancels[5].blk == BLK_C,
          "phase1: call 6 = slot127 fileID2 (0x128, block C +8 slot)");
  }
  // The +0x28 clears landed on all three blocks.
  CHECK(g_blockA[10] == 0, "phase1: block A +0x28 cleared");
  CHECK(g_blockB[10] == 0, "phase1: block B +0x28 cleared");
  CHECK(g_blockC[10] == 0, "phase1: block C +0x28 cleared");
  // The out-slots and fileID words are untouched by freePdbCtl itself.
  CHECK(g_blockA[1] == 0xAAAAAAAA, "phase1: A +0x4 untouched");
  CHECK(g_blockA[2] == 0xBBBBBBBB, "phase1: A +0x8 untouched");
  CHECK(g_blockB[1] == 0xAAAAAAAA, "phase1: B +0x4 untouched");
  CHECK(g_blockB[2] == 0xBBBBBBBB, "phase1: B +0x8 untouched");
  CHECK(g_blockC[1] == 0xAAAAAAAA, "phase1: C +0x4 untouched");
  CHECK(g_blockC[2] == 0xBBBBBBBB, "phase1: C +0x8 untouched");
  CHECK(g_blockA[5] == 0x011, "phase1: A +0x14 untouched");
  CHECK(g_blockA[6] == 0x012, "phase1: A +0x18 untouched");
  CHECK(g_blockB[5] == 0x033, "phase1: B +0x14 untouched");
  CHECK(g_blockB[6] == 0x034, "phase1: B +0x18 untouched");
  // Htex: WinClose by value (the handle, not &handle), then nulled.
  CHECK(g_winClosed == reinterpret_cast<void*>(0x6E3D84),
        "phase1: WinClose called BY VALUE with the Htex handle");
  CHECK(g_hTex == nullptr, "phase1: Htex nulled after close");

  // ── Phase 2: the +0x28 store goes through the RE-READ slot word ───────────
  resetPool();
  armBlock(g_blockA, 0x011, 0x012, 0xFF);
  armBlock(g_blockB, 0x033, 0x034, 0xEE);
  g_pool[0] = g_blockA;
  g_cancelsN = 0;
  g_repointAfter = 1;  // re-point g_pool[0] -> block B after the 1st cancel
  g_winClosed = nullptr;
  g_hTex = nullptr;

  impl_freePdbCtl();

  // Slot 0's iteration: both cancels run on block A (r5 loaded once at
  // 0x204e2a — the repoint at call 1 does not change r5).
  CHECK(g_cancelsN == 2, "phase2: exactly 2 cancels (slot 0 only)");
  if (g_cancelsN == 2) {
    CHECK(g_cancels[0].fileID == 0x011 && g_cancels[0].blk == BLK_A,
          "phase2: call 1 = A fileID1");
    CHECK(g_cancels[1].fileID == 0x012 && g_cancels[1].blk == BLK_A,
          "phase2: call 2 = A fileID2 (r5 not affected by the repoint)");
  }
  // The reload (0x204e44) re-read g_pool[0] = block B at store time: the
  // +0x28 clear landed on B, and A's flag is STILL SET — a port that cached
  // r5 for the store would clear A and leave B set.
  CHECK(g_blockA[10] == 0xFF,
        "phase2: A +0x28 NOT cleared (the store used the RELOADED word)");
  CHECK(g_blockB[10] == 0,
        "phase2: B +0x28 cleared (the reload target)");
  // Htex null: no WinClose, slot left untouched (phase 3's assertion).
  CHECK(g_winClosed == nullptr, "phase2/3: Htex null -> no WinClose call");
  CHECK(g_hTex == nullptr, "phase2/3: Htex slot untouched (stays null)");

  // ── Phase 4: unbound CdCancel seam — cancels skipped, stores still run ────
  resetPool();
  armBlock(g_blockA, 0x011, 0x012, 0xFF);
  g_pool[5] = g_blockA;
  g_cancelsN = 0;
  g_repointAfter = 0;
  g_winClosed = nullptr;
  g_hTex = reinterpret_cast<void*>(0x1234);
  free_pdb_ctl_detail::bindCdCancelQueueFileByID(nullptr);
  impl_freePdbCtl();
  CHECK(g_cancelsN == 0, "phase4: unbound CdCancel seam -> no cancels");
  CHECK(g_blockA[10] == 0, "phase4: +0x28 store still runs (not seam-gated)");
  CHECK(g_winClosed == reinterpret_cast<void*>(0x1234),
        "phase4: WinClose seam still called by value");
  CHECK(g_hTex == nullptr, "phase4: Htex still nulled");

  // ── Phase 5: null pool seam — no walk, Htex teardown still runs ───────────
  g_cancelsN = 0;
  g_winClosed = nullptr;
  g_hTex = reinterpret_cast<void*>(0x5678);
  free_pdb_ctl_detail::bindPdbPool(nullptr);
  impl_freePdbCtl();
  CHECK(g_cancelsN == 0, "phase5: null pool seam -> no cancels");
  CHECK(g_winClosed == reinterpret_cast<void*>(0x5678),
        "phase5: Htex close still runs without the pool");
  CHECK(g_hTex == nullptr, "phase5: Htex nulled");

  if (failures == 0) std::printf("free_pdb_ctl_test: all checks passed\n");
  return failures;
}
