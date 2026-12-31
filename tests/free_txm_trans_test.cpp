// Locks the freeTxmTrans (0x214251) port against the disassembly.
//
// freeTxmTrans is the texture-transfer buffer teardown (22 instructions,
// 0x214250-0x214288; no parameter):
//   1. r2 = ttrmax (0x6f2af8)   0x21425a   (read at ENTRY)
//   2. r4 = ttrBuff (0x6f2af4)  0x21425c   (read at ENTRY)
//   3. if ttrmax > 0 (STRICTLY — cmp #0, ble):  0x21425e-64
//        do (i = 0, then i++ before the compare):
//          w = &entry[8]        0x214266/68  (read + argument, BEFORE the
//          i++; entry += 0xc    0x21426c/6e  advance)
//          if *w != 0:
//            XfreeN(w)          0x214272     (the +8 word ADDRESS)
//            r2 = ttrmax        0x214276     (RELOAD — only on a live free;
//                                            the 0x214270 cbz jumps past it)
//        while i < r2          0x214278/7a
//   4. XfreeN(&ttrBuff)        0x21427c-88  (UNCONDITIONAL — the ADDRESS of
//                                       the ttrBuff global, i.e. the seam
//                                       slot itself; tail call)
//
// The entry +8 words are not written by freeTxmTrans itself — nulling them
// is a side-effect of the XfreeN callee, carried by the seam. The recording
// fixture never nulls them, so the post-run values below assert the port
// performed no stores of its own.
//
// Phase 1 (happy path): ttrmax = 3, entries [live, dead, live] — exactly
// the 2 entry frees (entry0 +8, entry2 +8, in index order) then the array
// free (the ttrBuff SLOT, not the buffer value): 3 calls total, and no
// entry word or the ttrBuff word touched by the port itself.
// Phase 2 (the gate): ttrmax = 0 and ttrmax = -7 — the walk is skipped
// (zero/negative both), only the array free runs.
// Phase 3 (the bound reload): ttrmax = 4, entry0 live; the fixture shrinks
// ttrmax to 1 during the first XfreeN. The reload (0x214276) must cut the
// walk short at i = 1 — entries 1..3 (live or not) are never visited.
// A port that kept the entry-time bound would free all 4 entries.
// Phase 4 (null buffer): ttrmax = 5, *ttrBuff = null — the walk is skipped
// (hardening; the original would fault), the array free still runs.
// Phase 5 (unbound seam): everything skipped, but the ttrmax/ttrBuff slots
// themselves are read-only to the port (never written).
#include <cstdint>
#include <cstdio>

#include "graphics/free_txm_trans.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// ── Fixtures ─────────────────────────────────────────────────────────────────
// The ttrBuff array: 0x12-byte entries (stride 0xc); the +8 word is the
// per-entry pointer the port gates on and frees by address. The host
// fixture keeps the exact 12-byte stride of the original (a padded struct
// would not), as a raw byte buffer.
static uint8_t g_buf[8 * 0xc];
static void* entryPtr(int i) {
  return reinterpret_cast<void*>(g_buf + i * 0xc + 8);
}
static void* g_entryValues[8];  // the +8 word VALUES (fixture heap sentinels)

// The ttrBuff / ttrmax global mirrors (0x6f2af4 / 0x6f2af8).
static void* g_ttrBuff = nullptr;
static int32_t g_ttrmax = 0;

// ── Operation log (the XfreeN calls) ────────────────────────────────────────
enum { W_NONE = -1, W_ENTRY0 = 0, W_ENTRY1, W_ENTRY2, W_ENTRY3, W_ENTRY4,
       W_ENTRY5, W_ENTRY6, W_ENTRY7, W_ARRAY };

static int g_frees[16];
static int g_freesN = 0;

// Shrink ttrmax to this value on the Nth XfreeN (0 = never; phase 3 uses 1).
static int g_shrinkAtCall = 0;
static int32_t g_shrinkTo = 0;

// XfreeN(void**) @ 0x1ad340 — RECORD ONLY. The real one does q = *p; if (q)
// { free(q); *p = 0; }. This fixture records WHICH slot pointer was passed
// (the call argument) and leaves the slot untouched (see the header note).
static void f_xfreeN(void** p) {
  int w = W_NONE;
  for (int i = 0; i < 8; ++i)
    if (p == entryPtr(i)) w = W_ENTRY0 + i;
  if (p == &g_ttrBuff) w = W_ARRAY;
  if (g_freesN < 16) {
    g_frees[g_freesN++] = w;
  }
  if (g_shrinkAtCall > 0 && g_freesN == g_shrinkAtCall)
    g_ttrmax = g_shrinkTo;
}

static void reset() {
  g_freesN = 0;
  g_shrinkAtCall = 0;
  g_shrinkTo = 0;
  for (size_t i = 0; i < sizeof(g_buf); ++i) g_buf[i] = 0;
  for (int i = 0; i < 8; ++i) g_entryValues[i] = nullptr;
  g_ttrBuff = nullptr;
  g_ttrmax = 0;
}

static void setEntry(int i, void* v) {
  g_entryValues[i] = v;
  *reinterpret_cast<void**>(entryPtr(i)) = v;
}
static void* entryValue(int i) {
  return *reinterpret_cast<void**>(entryPtr(i));
}

int main() {
  free_txm_trans_detail::bindXfreeN(f_xfreeN);
  free_txm_trans_detail::bindTtrBuff(&g_ttrBuff);
  free_txm_trans_detail::bindTtrmax(&g_ttrmax);

  // ── Phase 1: happy path — [live, dead, live], ttrmax = 3 ──────────────────
  reset();
  setEntry(0, reinterpret_cast<void*>(0x1001));
  setEntry(1, nullptr);
  setEntry(2, reinterpret_cast<void*>(0x1003));
  g_ttrBuff = g_buf;
  g_ttrmax = 3;

  impl_freeTxmTrans();

  CHECK(g_freesN == 3, "phase1: exactly 3 XfreeN calls (2 entries + array)");
  if (g_freesN == 3) {
    CHECK(g_frees[0] == W_ENTRY0, "phase1: call 1 = entry0 +8 word");
    CHECK(g_frees[1] == W_ENTRY2, "phase1: call 2 = entry2 +8 word (skips 1)");
    CHECK(g_frees[2] == W_ARRAY,
          "phase1: call 3 = the ttrBuff word itself (&ttrBuff)");
  }
  // The port wrote nothing: entry +8 words and the ttrBuff word untouched
  // (the fixture never nulls; the real XfreeN's nulling is a seam effect).
  CHECK(entryValue(0) == g_entryValues[0], "phase1: entry0 +8 word untouched");
  CHECK(entryValue(1) == nullptr, "phase1: entry1 +8 word untouched (null)");
  CHECK(entryValue(2) == g_entryValues[2], "phase1: entry2 +8 word untouched");
  CHECK(g_ttrBuff == g_buf, "phase1: ttrBuff word untouched by the port");
  CHECK(g_ttrmax == 3, "phase1: ttrmax untouched by the port");

  // ── Phase 2: the gate — ttrmax <= 0 skips the walk ─────────────────────────
  reset();
  setEntry(0, reinterpret_cast<void*>(0x2001));
  g_ttrBuff = g_buf;
  g_ttrmax = 0;
  impl_freeTxmTrans();
  CHECK(g_freesN == 1 && g_frees[0] == W_ARRAY,
        "phase2: ttrmax = 0 -> only the array free");

  reset();
  setEntry(0, reinterpret_cast<void*>(0x2001));
  g_ttrBuff = g_buf;
  g_ttrmax = -7;
  impl_freeTxmTrans();
  CHECK(g_freesN == 1 && g_frees[0] == W_ARRAY,
        "phase2: ttrmax = -7 -> only the array free (strictly-positive gate)");
  CHECK(entryValue(0) == g_entryValues[0],
        "phase2: no entry visited (negative bound)");

  // ── Phase 3: the bound reload cuts the walk short ─────────────────────────
  reset();
  for (int i = 0; i < 4; ++i)
    setEntry(i, reinterpret_cast<void*>(0x3001 + i));
  g_ttrBuff = g_buf;
  g_ttrmax = 4;
  g_shrinkAtCall = 1;  // on the FIRST XfreeN (entry0): ttrmax = 1
  g_shrinkTo = 1;

  impl_freeTxmTrans();

  // entry0 freed (i becomes 1); the reload re-reads ttrmax = 1; the compare
  // 1 < 1 fails -> entries 1..3 are never visited.
  CHECK(g_freesN == 2,
        "phase3: reload -> entry0 free + array free only (walk cut at i=1)");
  if (g_freesN == 2) {
    CHECK(g_frees[0] == W_ENTRY0, "phase3: call 1 = entry0 +8 word");
    CHECK(g_frees[1] == W_ARRAY, "phase3: call 2 = the ttrBuff word");
  }
  for (int i = 1; i < 4; ++i)
    CHECK(entryValue(i) == g_entryValues[i], "phase3: entry 1..3 NOT freed");
  CHECK(g_ttrmax == 1,
        "phase3: ttrmax slot holds the fixture's 1 (port never writes)");

  // Contrast: without the reload the bound stays 4 and all 4 entries are
  // freed. Re-run the SAME fixture state with the shrink disabled — the
  // walk must then reach all 4 entries (proving the phase-3 short-circuit
  // was the reload, not the gate).
  reset();
  for (int i = 0; i < 4; ++i)
    setEntry(i, reinterpret_cast<void*>(0x3001 + i));
  g_ttrBuff = g_buf;
  g_ttrmax = 4;
  g_shrinkAtCall = 0;
  impl_freeTxmTrans();
  CHECK(g_freesN == 5,
        "phase3c: no reload -> all 4 entry frees + the array free");

  // ── Phase 4: null buffer — the walk is skipped, the array free still runs ─
  reset();
  g_ttrBuff = nullptr;  // hardening: the original would fault in the walk
  g_ttrmax = 5;
  impl_freeTxmTrans();
  CHECK(g_freesN == 1 && g_frees[0] == W_ARRAY,
        "phase4: null ttrBuff -> only the array free");
  CHECK(g_ttrBuff == nullptr, "phase4: ttrBuff word untouched");

  // ── Phase 5: unbound seam — nothing runs; slots are read-only ─────────────
  reset();
  setEntry(0, reinterpret_cast<void*>(0x5001));
  setEntry(1, reinterpret_cast<void*>(0x5002));
  g_ttrBuff = g_buf;
  g_ttrmax = 2;
  free_txm_trans_detail::bindXfreeN(nullptr);
  impl_freeTxmTrans();
  CHECK(g_freesN == 0, "phase5: unbound XfreeN seam -> no frees");
  CHECK(g_ttrBuff == g_buf, "phase5: ttrBuff slot never written by the port");
  CHECK(g_ttrmax == 2, "phase5: ttrmax slot never written by the port");

  if (failures == 0) std::printf("free_txm_trans_test: all checks passed\n");
  return failures;
}
