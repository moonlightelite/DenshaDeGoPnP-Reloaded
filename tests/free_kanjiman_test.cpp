// tests/free_kanjiman_test.cpp — the byte-exact lock test for
// src/graphics/free_kanjiman.h (the port of freeKanjiman @ 0x1e209d).
// Self-contained: header-only port, no SDL/GL/dgf_gamelogic.
#include "graphics/free_kanjiman.h"

#include <cstdint>
#include <cstdio>
#include <cstring>

using namespace dgf;

static int failures = 0;
#define CHECK(cond)                                                        \
  do {                                                                     \
    if (!(cond)) {                                                         \
      ++failures;                                                          \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);          \
    }                                                                      \
  } while (0)

int main() {
  // Fixture: the kanjiSys base (0x6d6548). tempwordChk[idx] is at
  // base + idx + 0x90. A 0x200-byte fixture covers the small indices used
  // here (the test only frees low indices to stay in-bounds).
  static uint8_t kanjiSys[0x200];
  free_kanjiman_detail::p_kanjiSys = kanjiSys;

  // A 0x50-byte glyph slot (the _kanjiman pool entry) + the caller's handle
  // slot (freeKanjiman takes the address of the stored slot pointer).
  static uint8_t node[0x50];
  static uint8_t* handle = nullptr;

  // ── Case 1: a temp-word slot (code < 0x8000) → the temp slot is freed ──
  std::memset(kanjiSys, 0xcc, sizeof(kanjiSys));
  std::memset(node, 0xab, sizeof(node));
  *reinterpret_cast<uint16_t*>(node + 0x06) = 0x0042;  // non-empty sentinel
  *reinterpret_cast<uint16_t*>(node + 0x0a) = 0x4123;  // packed code
  *reinterpret_cast<uint32_t*>(node + 0x0c) = 0x11223344;
  kanjiSys[0x90 + 0x0123] = 0xff;  // tempwordChk[idx=0x123] marked in use
  handle = node;
  impl_freeKanjiman(&handle);
  CHECK(handle == nullptr);                                       // *p = 0
  CHECK(*reinterpret_cast<uint16_t*>(node + 0x06) == 0xffff);    // sentinel reset
  CHECK(*reinterpret_cast<uint32_t*>(node + 0x0c) == 0);         // +0xc zeroed
  CHECK(*reinterpret_cast<uint16_t*>(node + 0x0a) == 0x0123);    // code -> idx
  CHECK(kanjiSys[0x90 + 0x0123] == 0);                           // tempwordChk freed
  // neighbouring tempwordChk bytes untouched
  CHECK(kanjiSys[0x90 + 0x0122] == 0xcc);
  CHECK(kanjiSys[0x90 + 0x0124] == 0xcc);

  // ── Case 2: a permanent/kana slot (code >= 0x8000) → no temp free ───────
  std::memset(node, 0xab, sizeof(node));
  *reinterpret_cast<uint16_t*>(node + 0x06) = 0x0042;
  *reinterpret_cast<uint16_t*>(node + 0x0a) = 0x8012;  // 0x8000 bit set
  *reinterpret_cast<uint32_t*>(node + 0x0c) = 0x55667788;
  kanjiSys[0x90 + 0x0012] = 0xff;
  handle = node;
  impl_freeKanjiman(&handle);
  CHECK(handle == nullptr);                                       // *p = 0
  CHECK(*reinterpret_cast<uint16_t*>(node + 0x06) == 0xffff);    // sentinel reset
  CHECK(*reinterpret_cast<uint32_t*>(node + 0x0c) == 0);         // +0xc zeroed
  CHECK(*reinterpret_cast<uint16_t*>(node + 0x0a) == 0x8012);    // code UNCHANGED
  CHECK(kanjiSys[0x90 + 0x0012] == 0xff);                        // NOT freed

  // ── Case 3: null p → no-op ─────────────────────────────────────────────
  handle = node;
  *reinterpret_cast<uint16_t*>(node + 0x06) = 0x0042;
  impl_freeKanjiman(nullptr);
  CHECK(handle == node);  // unchanged
  CHECK(*reinterpret_cast<uint16_t*>(node + 0x06) == 0x0042);  // node untouched

  // ── Case 4: p points at a null node → no-op ────────────────────────────
  static uint8_t* nullHandle = nullptr;
  impl_freeKanjiman(&nullHandle);
  CHECK(nullHandle == nullptr);

  // ── Case 5: unbound kanjiSys seam (p_kanjiSys == null) → no crash, slot
  //   still updated, but no tempwordChk write ─────────────────────────────
  free_kanjiman_detail::p_kanjiSys = nullptr;
  std::memset(node, 0xab, sizeof(node));
  *reinterpret_cast<uint16_t*>(node + 0x06) = 0x0042;
  *reinterpret_cast<uint16_t*>(node + 0x0a) = 0x4001;
  *reinterpret_cast<uint32_t*>(node + 0x0c) = 0xdeadbeef;
  handle = node;
  impl_freeKanjiman(&handle);
  CHECK(handle == nullptr);
  CHECK(*reinterpret_cast<uint16_t*>(node + 0x0a) == 0x0001);  // idx re-stored
  free_kanjiman_detail::p_kanjiSys = kanjiSys;  // restore

  if (failures == 0) {
    std::printf("free_kanjiman_test: all checks passed\n");
  } else {
    std::printf("free_kanjiman_test: %d FAILURES\n", failures);
  }
  return failures;
}
