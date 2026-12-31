// tests/prockanji_test.cpp — the byte-exact lock test for
// src/graphics/prockanji.h (the port of __prockanji @ 0x1e1b11). The
// infinite loop is split: impl_prockanji() is `for(;;) one_pass()`; this test
// drives one_pass() (the loop body) directly for a single pass per scenario.
// Self-contained: header-only port, no SDL/GL/dgf_gamelogic.
#include "graphics/prockanji.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include "low4gb_fixture.h"

using namespace dgf;

static int failures = 0;
#define CHECK(cond)                                                        \
  do {                                                                     \
    if (!(cond)) {                                                         \
      ++failures;                                                          \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);          \
    }                                                                      \
  } while (0)

// ── Fixture data ─────────────────────────────────────────────────────────────
// Allocated in the low 4GB (tests/low4gb_fixture.h lowAlloc) so the port's
// 32-bit pointer stores round-trip on this 64-bit host: the original is 32-bit
// ARM and stores/re-reads the kanjiSys + slot pointers as 32-bit values; a
// 64-bit host only round-trips them when the fixtures sit below 2^32 (never a
// static array: statics are above 4 GB on Windows x64 and on the MAC_LDX lane).
static uint8_t* g_kanjiSys = nullptr;  // 0x6d6548 base (0x200 B)
static uint8_t* g_table = nullptr;     // 0x42aa60 draw table (48 B)
static uint8_t* g_pool = nullptr;      // up to 4 slots (0x140 B)
static uint8_t* g_win = nullptr;       // (0x10 B)
static uint8_t* g_obj = nullptr;       // (0x10 B)
static uint8_t* g_target = nullptr;    // (0x10 B)
static uint8_t* g_altx = nullptr;      // (0x10 B)
static uint8_t* g_retObj = nullptr;    // (0x100 B)
static int g_searchResult;         // the searchKanjiOffset fixture's return

// ── Recording state ──────────────────────────────────────────────────────────
static int g_search_calls, g_search_a, g_search_b;
static int g_altx_calls;
static void* g_altx_arg;
static int g_font_calls, g_font_x, g_font_y, g_font_w, g_font_h;
static uint32_t g_font_u1, g_font_u2;
static void* g_font_win, *g_font_image, *g_font_altx;
static int g_flush_calls;
static int g_delay_calls, g_delay_arg;
static int g_cb_calls;
static void* g_cb_obj, *g_cb_target;
static uint32_t g_cb_local[12];

// ── Seam fixtures ────────────────────────────────────────────────────────────
static int fxSearchKanjiOffset(uint16_t a, int32_t b) {
    ++g_search_calls; g_search_a = a; g_search_b = static_cast<int>(b);
    return g_searchResult;
}
static void* fxGetALTexture(void* a) { ++g_altx_calls; g_altx_arg = a; return g_altx; }
static void fxFontTransImage(void* w, int x, int y, int ww, int h, uint32_t u1, uint32_t u2, void* img, void* al) {
    ++g_font_calls; g_font_win = w; g_font_x = x; g_font_y = y; g_font_w = ww; g_font_h = h;
    g_font_u1 = u1; g_font_u2 = u2; g_font_image = img; g_font_altx = al;
}
static void fxWinAddTexFlushF(void*) { ++g_flush_calls; }
static void fxTtDelayTask(int a) { ++g_delay_calls; g_delay_arg = a; }
// The slot's draw callback (slot+0x48): records the args, returns the ret obj.
static void* fxKanjiProc(void* obj, void* target, uint32_t* local) {
    ++g_cb_calls; g_cb_obj = obj; g_cb_target = target;
    std::memcpy(g_cb_local, local, 48);
    return g_retObj;
}

// The port's callback field (slot+0x48) is a 32-bit function pointer (the
// original's 32-bit ARM). A 64-bit host function pointer does not fit in 32
// bits, so the slot holds the address of a low-4GB trampoline instead
// (lowfx::lowTrampoline, tests/low4gb_fixture.h: a jump stub that round-trips
// through the 32-bit field).

static void resetRecording() {
    // Reset each variable explicitly (the recording globals are not
    // guaranteed to be laid out contiguously, so a single spanning memset
    // would overrun them and corrupt the adjacent seam pointers).
    g_search_calls = 0; g_search_a = 0; g_search_b = 0;
    g_altx_calls = 0; g_altx_arg = nullptr;
    g_font_calls = 0; g_font_x = g_font_y = g_font_w = g_font_h = 0;
    g_font_u1 = 0; g_font_u2 = 0; g_font_win = nullptr;
    g_font_image = nullptr; g_font_altx = nullptr;
    g_flush_calls = 0;
    g_delay_calls = 0; g_delay_arg = 0;
    g_cb_calls = 0; g_cb_obj = nullptr; g_cb_target = nullptr;
    std::memset(g_cb_local, 0, sizeof(g_cb_local));
}

// Set a 0x50-byte slot: sentinel / index / code + the NEON A/B/C/D words.
static void setSlot(uint8_t* s, uint16_t sentinel, uint16_t idx, uint16_t code,
                    uint32_t A, uint32_t B, uint32_t C, uint32_t D) {
    std::memset(s, 0, 0x50);
    *reinterpret_cast<uint16_t*>(s + 0x06) = sentinel;
    *reinterpret_cast<uint16_t*>(s + 0x08) = idx;
    *reinterpret_cast<uint16_t*>(s + 0x0a) = code;
    *reinterpret_cast<uint32_t*>(s + 0x3c) = A;
    *reinterpret_cast<uint32_t*>(s + 0x40) = B;
    *reinterpret_cast<uint32_t*>(s + 0x44) = C;
    *reinterpret_cast<uint32_t*>(s + 0x38) = D;
}

int main() {
  namespace pk = prockanji_detail;
  // Allocate the fixtures in the low 4GB so the port's 32-bit pointer
  // stores round-trip (see the fixture-data note above).
  uint8_t* buf = static_cast<uint8_t*>(lowfx::lowAlloc(0x1000));
  std::memset(buf, 0, 0x1000);
  g_kanjiSys = buf + 0x000;
  g_table    = buf + 0x200;
  g_pool     = buf + 0x230;
  g_win      = buf + 0x370;
  g_obj      = buf + 0x380;
  g_target   = buf + 0x390;
  g_altx     = buf + 0x3a0;
  g_retObj   = buf + 0x3b0;
  pk::p_kanjiSys = g_kanjiSys;
  pk::p_kanjiTable = g_table;
  pk::bindSearchKanjiOffset(fxSearchKanjiOffset);
  pk::bindGetALTexture(fxGetALTexture);
  pk::bindFontTransImage(fxFontTransImage);
  pk::bindWinAddTexFlushF(fxWinAddTexFlushF);
  pk::bindttDelayTask(fxTtDelayTask);

  // The draw table: all 0x77777777 words (local[0..11] start as these; the
  // per-slot update overwrites local[1..5]).
  for (int i = 0; i < 12; i++) reinterpret_cast<uint32_t*>(g_table)[i] = 0x77777777u;

  // kanjiSys setup shared by the processing scenarios:
  // +0x58 = win; +0x64 = tag table base (imagebase for slotIdx 0).
  *reinterpret_cast<uint32_t*>(g_kanjiSys + 0x58) = lowfx::u32(g_win);
  *reinterpret_cast<uint32_t*>(g_kanjiSys + 0x64) = 0x0A000000u;

  // ═══════════════════════════════════════════════════════════════════════
  // Scenario A: 2 slots. Slot 0 empty (skipped); slot 1 non-empty,
  // code < 0x4000 (target = slot+0x4c).
  // ═══════════════════════════════════════════════════════════════════════
  resetRecording();
  uint8_t* pool = g_pool;
  *reinterpret_cast<uint32_t*>(g_kanjiSys + 0x50) = lowfx::u32(pool);
  *reinterpret_cast<uint32_t*>(g_kanjiSys + 0x54) = lowfx::u32(pool + 0xa0);
  // Slot 0: empty
  setSlot(pool + 0, 0xffff, 0, 0, 0, 0, 0, 0);
  // Slot 1: non-empty, code < 0x4000, A=1 B=2 C=4 D=1
  uint8_t* s1 = pool + 0x50;
  setSlot(s1, 0x0042, 0x0007, 0x0005, 1, 2, 4, 1);
  *reinterpret_cast<uint32_t*>(s1 + 0x00) = lowfx::u32(g_obj);
  *reinterpret_cast<uint32_t*>(s1 + 0x48) = lowfx::u32(lowfx::lowTrampoline(reinterpret_cast<void*>(fxKanjiProc)));
  *reinterpret_cast<uint32_t*>(s1 + 0x4c) = lowfx::u32(g_target);
  *reinterpret_cast<uint32_t*>(s1 + 0x1c) = 0xC1;  // not modified (code < 0x4000)
  *reinterpret_cast<uint32_t*>(s1 + 0x20) = 0xC2;
  *reinterpret_cast<uint32_t*>(s1 + 0x24) = 0xA1;
  *reinterpret_cast<uint32_t*>(s1 + 0x28) = 0xA2;
  *reinterpret_cast<uint32_t*>(s1 + 0x2c) = 0xA3;
  // The draw-struct words the ORIG's NEON block copies (001e1bb0..0x1bc4):
  // r11 = slot+0x50 (001e1b54 add.w r11, r3, #0x50), so [r11,#-0x40/-0x3c/
  // -0x38] = slot+0x10 (the fade) / +0x14 (x) / +0x18 (y). The old fixture
  // wrote only +0x30/+0x34 — a mis-annotation that dropped the 0x50 base.
  *reinterpret_cast<uint32_t*>(s1 + 0x10) = 0xA4;
  *reinterpret_cast<uint32_t*>(s1 + 0x14) = 0xA5;
  *reinterpret_cast<uint32_t*>(s1 + 0x18) = 1;
  // The copy-back path (001e1bea/0x1bf6) reads slot+0x30 separately:
  // [ret+0x60] = slot+0x30 — the old 0xA4 write stays meaningful.
  *reinterpret_cast<uint32_t*>(s1 + 0x30) = 0xA4;
  *reinterpret_cast<uint32_t*>(s1 + 0x34) = 0xA5;
  std::memset(g_retObj, 0x33, sizeof(g_retObj));

  pk::one_pass();

  CHECK(g_delay_calls == 1 && g_delay_arg == 1);
  CHECK(g_cb_calls == 1);            // only slot 1 processed (slot 0 empty)
  CHECK(g_cb_obj == g_obj);
  CHECK(g_cb_target == g_target);    // target = slot+0x4c (code < 0x4000)
  CHECK(g_search_calls == 0);        // no lookup (code < 0x4000)
  CHECK(g_altx_calls == 0);
  CHECK(g_font_calls == 0);
  // NEON block: local[4] = (A<<8)|(B<<16)|D|(C<<24), local[5] = (A>>24)|(B>>16)|sign(D)|(C>>8)
  CHECK(g_cb_local[0] == 0x77777777u);            // table word 0 (untouched)
  CHECK(g_cb_local[1] == 0xA4);                   // slot+0x30
  CHECK(g_cb_local[2] == 0xA5);                   // slot+0x34
  CHECK(g_cb_local[3] == 1);                      // slot+0x38 (D)
  CHECK(g_cb_local[4] == (0x04020101u));          // (1<<8)|(2<<16)|1|(4<<24) = 0x100|0x20000|1|0x4000000
  CHECK(g_cb_local[5] == 0u);                     // (1>>24)|(2>>16)|sign(1)|(4>>8) = 0
  CHECK(g_cb_local[6] == 0x77777777u);            // table word 6 (untouched)
  CHECK(g_cb_local[11] == 0x77777777u);
  // The returned object's six words:
  CHECK(*reinterpret_cast<uint32_t*>(g_retObj + 0x20) == 0xA1);  // slot+0x24
  CHECK(*reinterpret_cast<uint32_t*>(g_retObj + 0x24) == 0xA2);  // slot+0x28
  CHECK(*reinterpret_cast<uint32_t*>(g_retObj + 0x28) == 0xC1);  // slot+0x1c
  CHECK(*reinterpret_cast<uint32_t*>(g_retObj + 0x2c) == 0xC2);  // slot+0x20
  CHECK(*reinterpret_cast<uint32_t*>(g_retObj + 0x5c) == 0xA3);  // slot+0x2c
  CHECK(*reinterpret_cast<uint32_t*>(g_retObj + 0x60) == 0xA4);  // slot+0x30
  // Slot 0 untouched (still empty sentinel)
  CHECK(*reinterpret_cast<uint16_t*>(pool + 0x06) == 0xffff);
  CHECK(*reinterpret_cast<uint32_t*>(pool + 0x48) == 0);

  // ═══════════════════════════════════════════════════════════════════════
  // Scenario B: 1 slot, non-empty, code >= 0x4000 (idx = 5), off = 3 >= 0
  // (the render path).
  // ═══════════════════════════════════════════════════════════════════════
  resetRecording();
  pool = g_pool;
  *reinterpret_cast<uint32_t*>(g_kanjiSys + 0x50) = lowfx::u32(pool);
  *reinterpret_cast<uint32_t*>(g_kanjiSys + 0x54) = lowfx::u32(pool + 0x50);
  g_searchResult = 3;
  uint8_t* sb = pool;
  setSlot(sb, 0x0042, 0x0000, 0x4005, 1, 2, 4, 1);
  *reinterpret_cast<uint32_t*>(sb + 0x00) = lowfx::u32(g_obj);
  *reinterpret_cast<uint32_t*>(sb + 0x48) = lowfx::u32(lowfx::lowTrampoline(reinterpret_cast<void*>(fxKanjiProc)));
  *reinterpret_cast<uint32_t*>(sb + 0x4c) = lowfx::u32(g_target);
  *reinterpret_cast<uint32_t*>(sb + 0x24) = 0x51;
  *reinterpret_cast<uint32_t*>(sb + 0x28) = 0x52;
  *reinterpret_cast<uint32_t*>(sb + 0x2c) = 0x53;
  *reinterpret_cast<uint32_t*>(sb + 0x30) = 0x54;
  std::memset(g_retObj, 0x44, sizeof(g_retObj));

  pk::one_pass();

  CHECK(g_delay_calls == 1 && g_delay_arg == 1);
  CHECK(g_cb_calls == 1);
  // The lookup path:
  CHECK(g_search_calls == 1);
  CHECK(g_search_a == 0x0042);   // the sentinel (1st arg)
  CHECK(g_search_b == 0x0000);   // (u16)(slot+0x08) (2nd arg)
  CHECK(g_altx_calls == 1);
  CHECK(g_altx_arg == g_target); // GetALTexture(slot+0x4c)
  // The code is masked to the raw index:
  CHECK(*reinterpret_cast<uint16_t*>(sb + 0x0a) == 0x0005);
  // FontTransImage: M = (0xcccccccd*5)>>35 = 0; x = (u16)(5-0)*24 = 120; y = 0
  CHECK(g_font_calls == 1);
  CHECK(g_font_win == g_win);
  CHECK(g_font_x == 120);
  CHECK(g_font_y == 0);
  CHECK(g_font_w == 0x18);
  CHECK(g_font_h == 0x16);
  CHECK(g_font_u1 == 0x100);
  CHECK(g_font_u2 == 0x3f00);
  CHECK(g_font_altx == g_altx);
  CHECK(g_font_image == (void*)(uintptr_t)(0x0A000000u + 3u * 0x110u));  // imagebase + off*0x110
  CHECK(g_flush_calls == 1);
  // slot+0x1c = x, slot+0x20 = (short)y
  CHECK(*reinterpret_cast<uint32_t*>(sb + 0x1c) == 120u);
  CHECK(*reinterpret_cast<uint32_t*>(sb + 0x20) == 0u);
  // target = slot+0x4c (unchanged)
  CHECK(g_cb_target == g_target);
  CHECK(*reinterpret_cast<uint32_t*>(sb + 0x4c) == lowfx::u32(g_target));
  // ret object updated
  CHECK(*reinterpret_cast<uint32_t*>(g_retObj + 0x20) == 0x51);
  CHECK(*reinterpret_cast<uint32_t*>(g_retObj + 0x28) == 120u);  // slot+0x1c
  CHECK(*reinterpret_cast<uint32_t*>(g_retObj + 0x2c) == 0u);    // slot+0x20

  // ═══════════════════════════════════════════════════════════════════════
  // Scenario C: 1 slot, non-empty, code >= 0x4000 (idx = 5), off = -1 < 0
  // (the fallback path: permanent/kana mark).
  // ═══════════════════════════════════════════════════════════════════════
  resetRecording();
  pool = g_pool;
  *reinterpret_cast<uint32_t*>(g_kanjiSys + 0x50) = lowfx::u32(pool);
  *reinterpret_cast<uint32_t*>(g_kanjiSys + 0x54) = lowfx::u32(pool + 0x50);
  g_searchResult = -1;
  uint8_t* sc = pool;
  setSlot(sc, 0x0042, 0x0000, 0x4005, 1, 2, 4, 1);
  *reinterpret_cast<uint32_t*>(sc + 0x00) = lowfx::u32(g_obj);
  *reinterpret_cast<uint32_t*>(sc + 0x48) = lowfx::u32(lowfx::lowTrampoline(reinterpret_cast<void*>(fxKanjiProc)));
  *reinterpret_cast<uint32_t*>(sc + 0x4c) = lowfx::u32(g_target);
  *reinterpret_cast<uint32_t*>(sc + 0x24) = 0x61;
  *reinterpret_cast<uint32_t*>(sc + 0x28) = 0x62;
  *reinterpret_cast<uint32_t*>(sc + 0x2c) = 0x63;
  *reinterpret_cast<uint32_t*>(sc + 0x30) = 0x64;
  std::memset(g_retObj, 0x55, sizeof(g_retObj));

  pk::one_pass();

  CHECK(g_delay_calls == 1 && g_delay_arg == 1);
  CHECK(g_cb_calls == 1);
  CHECK(g_search_calls == 1);
  CHECK(g_altx_calls == 1);
  // The fallback: code -> 0x8000, target -> K, coords 0x1e0/0x140
  CHECK(*reinterpret_cast<uint16_t*>(sc + 0x0a) == 0x8000);
  CHECK(*reinterpret_cast<uint32_t*>(sc + 0x4c) == lowfx::u32(g_kanjiSys));
  CHECK(*reinterpret_cast<uint32_t*>(sc + 0x1c) == 0x1e0u);
  CHECK(*reinterpret_cast<uint32_t*>(sc + 0x20) == 0x140u);
  CHECK(g_font_calls == 0);        // NO render (off < 0)
  CHECK(g_flush_calls == 0);
  CHECK(g_cb_target == g_kanjiSys);  // target = K
  // ret object updated (slot+0x1c = 0x1e0, slot+0x20 = 0x140)
  CHECK(*reinterpret_cast<uint32_t*>(g_retObj + 0x20) == 0x61);
  CHECK(*reinterpret_cast<uint32_t*>(g_retObj + 0x28) == 0x1e0u);
  CHECK(*reinterpret_cast<uint32_t*>(g_retObj + 0x2c) == 0x140u);

  // ═══════════════════════════════════════════════════════════════════════
  // Scenario D: empty pool (kmBuff == kmBuff_end) -> only ttDelayTask(1).
  // ═══════════════════════════════════════════════════════════════════════
  resetRecording();
  pool = g_pool;
  *reinterpret_cast<uint32_t*>(g_kanjiSys + 0x50) = lowfx::u32(pool);
  *reinterpret_cast<uint32_t*>(g_kanjiSys + 0x54) = lowfx::u32(pool);  // end == start
  pk::one_pass();
  CHECK(g_delay_calls == 1 && g_delay_arg == 1);
  CHECK(g_cb_calls == 0);
  CHECK(g_search_calls == 0);
  CHECK(g_font_calls == 0);

  if (failures == 0) {
    std::printf("prockanji_test: all checks passed\n");
  } else {
    std::printf("prockanji_test: %d FAILURES\n", failures);
  }
  return failures;
}
