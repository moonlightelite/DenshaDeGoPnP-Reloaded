// Locks the ViewComReadData (0x1ddd29) port against the disassembly.
//
// ViewComReadData is the outer-view (vcamera) data loader (31 instructions,
// 0x1ddd28-0x1ddd88). It indexes viewFileTable @ 0x42a420 by
// (param_2 + param_1*3) and, iff the index is in the valid range
// ((param_2 <= 2) && (param_1 <= 0x4d), both signed, no lower bound) AND the
// entry is not the -1 sentinel, loads via CdBuffLoadFileB(fileId, 0x1ddc81,
// "4 vcamera"); otherwise it falls back to CdBuffLoadFileB(0xa6, 0x1ddcb1,
// "4 vcamera"). The result is written to ViewOuterAddr @ 0x6d58ac.
//
// The exact behaviour locked here:
//   1.  valid + fileId != -1 -> CdBuffLoadFileB(fileId, 0x1ddc81, "4 vcamera")
//   2.  valid + fileId == -1 -> CdBuffLoadFileB(0xa6, 0x1ddcb1, "4 vcamera")
//   3.  param_2 > 2          -> fallback
//   4.  param_1 > 0x4d       -> fallback
//   5.  boundary (0x4d, 2)   -> valid, index 233
//   6.  CdBuffLoadFileB seam unbound -> ViewOuterAddr = null, no call, no crash
//   7.  viewFileTable unbound        -> fallback, no crash
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "graphics/viewcom_read_data.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// ── CdBuffLoadFileB spy ──────────────────────────────────────────────────────
static int32_t g_lastFileId = -999;
static uintptr_t g_lastCallback = 0;
static const uint8_t* g_lastTag = nullptr;
static int g_cdCalls = 0;
static char g_loadedBuf[16];
static void* f_cd(int32_t fileId, void* callback, const uint8_t* tag) {
  ++g_cdCalls;
  g_lastFileId = fileId;
  g_lastCallback = (uintptr_t)callback;
  g_lastTag = tag;
  return g_loadedBuf;
}

// ── Fixtures (bound to the seams) ────────────────────────────────────────────
static int32_t g_table[240];  // viewFileTable
static void* g_viewOuter = (void*)0xDEAD;

static void reset() {
  g_lastFileId = -999;
  g_lastCallback = 0;
  g_lastTag = nullptr;
  g_cdCalls = 0;
  g_viewOuter = (void*)0xDEAD;
}

int main() {
  namespace d = viewcom_read_detail;
  d::bindViewFileTable(g_table);
  d::bindViewOuterAddr(&g_viewOuter);
  d::bindCdBuffLoadFileB(f_cd);

  // Even file IDs with every 5th entry a -1 sentinel.
  for (int i = 0; i < 240; ++i)
    g_table[i] = (i % 5 == 0) ? -1 : (int32_t)(0x90 + i);

  // Phase 1: valid index, fileId != -1 (index = 0 + 1*3 = 3).
  reset();
  impl_ViewComReadData(1, 0);
  CHECK(g_cdCalls == 1, "P1: one CdBuffLoadFileB call");
  CHECK(g_lastFileId == (int32_t)(0x90 + 3), "P1: fileId = table[3]");
  CHECK(g_lastCallback == 0x1ddc81, "P1: valid-path callback");
  CHECK(g_lastTag && std::strcmp((const char*)g_lastTag, "4 vcamera") == 0,
        "P1: tag = \"4 vcamera\"");
  CHECK(g_viewOuter == (void*)g_loadedBuf, "P1: ViewOuterAddr = result");

  // Phase 2: valid index, fileId == -1 (index = 0, table[0] = -1).
  reset();
  impl_ViewComReadData(0, 0);
  CHECK(g_cdCalls == 1, "P2: one call");
  CHECK(g_lastFileId == 0xa6, "P2: fallback fileId 0xa6");
  CHECK(g_lastCallback == 0x1ddcb1, "P2: fallback callback");
  CHECK(g_viewOuter == (void*)g_loadedBuf, "P2: ViewOuterAddr = result");

  // Phase 3: invalid (param_2 > 2).
  reset();
  impl_ViewComReadData(1, 3);
  CHECK(g_cdCalls == 1, "P3: one call");
  CHECK(g_lastFileId == 0xa6, "P3: fallback fileId");
  CHECK(g_lastCallback == 0x1ddcb1, "P3: fallback callback");

  // Phase 4: invalid (param_1 > 0x4d).
  reset();
  impl_ViewComReadData(0x4e, 0);
  CHECK(g_cdCalls == 1, "P4: one call");
  CHECK(g_lastFileId == 0xa6, "P4: fallback fileId");
  CHECK(g_lastCallback == 0x1ddcb1, "P4: fallback callback");

  // Phase 5: boundary max (param_1 = 0x4d, param_2 = 2) -> valid, index 233.
  reset();
  impl_ViewComReadData(0x4d, 2);
  CHECK(g_cdCalls == 1, "P5: one call");
  CHECK(g_lastFileId == (int32_t)(0x90 + 233), "P5: fileId = table[233]");
  CHECK(g_lastCallback == 0x1ddc81, "P5: valid-path callback");

  // Phase 6: CdBuffLoadFileB seam unbound -> no call, ViewOuterAddr = null.
  reset();
  d::s_cdBuffLoadFileB = nullptr;
  impl_ViewComReadData(1, 0);
  CHECK(g_cdCalls == 0, "P6: no CdBuffLoadFileB call");
  CHECK(g_viewOuter == nullptr, "P6: ViewOuterAddr = null");
  d::bindCdBuffLoadFileB(f_cd);  // restore

  // Phase 7: viewFileTable unbound -> fallback, no crash.
  reset();
  d::p_viewFileTable = nullptr;
  impl_ViewComReadData(1, 0);
  CHECK(g_cdCalls == 1, "P7: fallback call");
  CHECK(g_lastFileId == 0xa6, "P7: fallback fileId");
  d::bindViewFileTable(g_table);  // restore

  if (failures == 0) std::printf("viewcom_read_data: all checks passed\n");
  return failures;
}
