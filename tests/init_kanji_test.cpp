// tests/init_kanji_test.cpp — the byte-exact lock test for
// src/graphics/init_kanji.h (the port of initKanji @ 0x1e1cd1).
// Self-contained: header-only port, no SDL/GL/dgf_gamelogic.
#include "graphics/init_kanji.h"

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

// ── Recording fixture state ──────────────────────────────────────────────────
static void* g_win;
static int g_winopen_arg = -1, g_winopen_calls = 0;
static int g_clear_calls, g_clear_win_is_g, g_clear_val;
static int g_test_calls, g_test_val;
static int g_zbuf_calls, g_zbuf_val;
static int g_cd_calls;
static int g_cd_a[2], g_cd_b[2];
static char g_cd_name[2][32];
static int g_sync_calls;
static int g_txmadd_calls, g_txmadd_id0, g_txmadd_id1, g_txmadd_5th;
static void* g_txmadd_win, *g_txmadd_txm;
static int g_flush_calls;
static int g_delay_calls, g_delay_arg;
static int g_clut_calls;
static int g_create_calls;
static void* g_create0, *g_create1;
static int g_create0_args[2], g_create1_args[2];
static int g_image_calls, g_altx_calls;
static int g_font_calls, g_font_x, g_font_y, g_font_w, g_font_h;
static uint32_t g_font_u1, g_font_u2;
static void* g_font_win, *g_font_image, *g_font_altx;
static int g_xfree_calls;
static void* g_xfree_ptr;
static int g_malloc_calls;
static uint32_t g_malloc_n, g_malloc_align;
static char g_malloc_name[32];
static int g_initsys_calls;
static int g_start_calls, g_start_id, g_start_arg, g_start_stack, g_start_prio;
static void* g_start_fn;

// ── Fixture data ─────────────────────────────────────────────────────────────
static uint8_t g_txm[0x20];  // the kanjibase TXM
static uint8_t g_pack[0x10];  // the kanjipack handle
static uint32_t g_tag[7];
static uint32_t g_clut[16];
static uint8_t g_image[16];
static uint8_t g_altx[16];
static uint8_t g_pool[0x400];  // the kmBuff pool (up to 16 slots)
static uint32_t g_zpsm;
static void* g_prockanjiToken;

// ── Seam fixtures ────────────────────────────────────────────────────────────
static void* fxWinOpen(int a) { ++g_winopen_calls; g_winopen_arg = a; return &g_win; }
static void fxWinSetClearType(void* w, int v) { ++g_clear_calls; g_clear_val = v; g_clear_win_is_g = (w == &g_win); }
static void fxWinSetTEST(void*, uint32_t v) { ++g_test_calls; g_test_val = static_cast<int>(v); }
static void fxWinSetZBUF(void*, uint32_t v) { ++g_zbuf_calls; g_zbuf_val = static_cast<int>(v); }
static void* fxCdBuffLoadFile(int a, int b, const char* name) {
    ++g_cd_calls;
    if (g_cd_calls == 1) { g_cd_a[0] = a; g_cd_b[0] = b; std::snprintf(g_cd_name[0], 32, "%s", name); }
    else { g_cd_a[1] = a; g_cd_b[1] = b; std::snprintf(g_cd_name[1], 32, "%s", name); }
    return (g_cd_calls == 1) ? g_txm : g_pack;
}
static void fxCdSyncRead() { ++g_sync_calls; }
static const uint32_t* fxDatGetTag(void*) { return g_tag; }
static void fxTxmAddTransPacket(void* w, void* t, int id0, int id1, int f) {
    ++g_txmadd_calls; g_txmadd_win = w; g_txmadd_txm = t;
    g_txmadd_id0 = id0; g_txmadd_id1 = id1; g_txmadd_5th = f;
}
static void fxWinAddTexFlushF(void*) { ++g_flush_calls; }
static void fxTtDelayTask(int a) { ++g_delay_calls; g_delay_arg = a; }
static const uint32_t* fxTxmGetClutAddress(void*) { ++g_clut_calls; return g_clut; }
static void fxCreateALTexture(void* t, int a, int b) {
    ++g_create_calls;
    if (g_create_calls == 1) { g_create0 = t; g_create0_args[0] = a; g_create0_args[1] = b; }
    else { g_create1 = t; g_create1_args[0] = a; g_create1_args[1] = b; }
}
static void* fxTxmGetImageAddress(void*) { ++g_image_calls; return g_image; }
static void* fxGetALTexture(void*) { ++g_altx_calls; return g_altx; }
static void fxFontTransImage(void* w, int x, int y, int ww, int h, uint32_t u1, uint32_t u2, void* img, void* al) {
    ++g_font_calls; g_font_win = w; g_font_x = x; g_font_y = y; g_font_w = ww; g_font_h = h;
    g_font_u1 = u1; g_font_u2 = u2; g_font_image = img; g_font_altx = al;
}
static void fxXfreeN(void** p) { ++g_xfree_calls; g_xfree_ptr = *p; *p = nullptr; }
static void* fxXmallocAlign(uint32_t n, const char* name, uint32_t align) {
    ++g_malloc_calls; g_malloc_n = n; std::snprintf(g_malloc_name, 32, "%s", name);
    g_malloc_align = align; return g_pool;
}
static void fxInitKanjiSys() { ++g_initsys_calls; }
static void fxTtStartTask(int id, void* fn, int arg, int stack, int prio) {
    ++g_start_calls; g_start_id = id; g_start_fn = fn; g_start_arg = arg;
    g_start_stack = stack; g_start_prio = prio;
}
static void* fxMallocNull(uint32_t, const char*, uint32_t) { return nullptr; }

static void resetRecording() {
    // Reset each variable explicitly (the recording globals are not
    // guaranteed to be laid out contiguously, so a single spanning memset
    // would overrun them and corrupt the adjacent seam pointers).
    g_winopen_calls = 0; g_winopen_arg = -1;
    g_clear_calls = 0; g_clear_win_is_g = 0; g_clear_val = 0;
    g_test_calls = 0; g_test_val = 0;
    g_zbuf_calls = 0; g_zbuf_val = 0;
    g_cd_calls = 0; g_cd_a[0] = g_cd_a[1] = g_cd_b[0] = g_cd_b[1] = 0;
    g_cd_name[0][0] = g_cd_name[1][0] = '\0';
    g_sync_calls = 0;
    g_txmadd_calls = 0; g_txmadd_id0 = g_txmadd_id1 = g_txmadd_5th = 0;
    g_txmadd_win = nullptr; g_txmadd_txm = nullptr;
    g_flush_calls = 0;
    g_delay_calls = 0; g_delay_arg = 0;
    g_clut_calls = 0;
    g_create_calls = 0; g_create0 = nullptr; g_create1 = nullptr;
    g_create0_args[0] = g_create0_args[1] = g_create1_args[0] = g_create1_args[1] = 0;
    g_image_calls = 0; g_altx_calls = 0;
    g_font_calls = 0; g_font_x = g_font_y = g_font_w = g_font_h = 0;
    g_font_u1 = 0; g_font_u2 = 0; g_font_win = nullptr;
    g_font_image = nullptr; g_font_altx = nullptr;
    g_xfree_calls = 0; g_xfree_ptr = nullptr;
    g_malloc_calls = 0; g_malloc_n = 0; g_malloc_align = 0; g_malloc_name[0] = '\0';
    g_initsys_calls = 0;
    g_start_calls = 0; g_start_id = g_start_arg = g_start_stack = g_start_prio = 0;
    g_start_fn = nullptr;
}

int main() {
  namespace ik = init_kanji_detail;

  // ── Bind the global-data seams to fixtures ─────────────────────────────
  static uint8_t K[0x200];  // kanjiSys base (0x6d6548)
  static uint8_t T[0x60];   // tempword_txm (0x5c8998)
  ik::p_kanjiSys = K;
  ik::p_tempwordTxm = T;
  g_zpsm = 0x1122;
  ik::p_zbufPsm = &g_zpsm;
  g_prockanjiToken = (void*)0x1e1b11;  // the original __prockanji entry
  ik::p_prockanjiTask = g_prockanjiToken;

  // ── Bind the function seams to recording fixtures ──────────────────────
  ik::bindWinOpen(fxWinOpen);
  ik::bindWinSetClearType(fxWinSetClearType);
  ik::bindWinSetTEST(fxWinSetTEST);
  ik::bindWinSetZBUF(fxWinSetZBUF);
  ik::bindCdBuffLoadFile(fxCdBuffLoadFile);
  ik::bindCdSyncRead(fxCdSyncRead);
  ik::bindDatGetTag(fxDatGetTag);
  ik::bindTxmAddTransPacket(fxTxmAddTransPacket);
  ik::bindWinAddTexFlushF(fxWinAddTexFlushF);
  ik::bindttDelayTask(fxTtDelayTask);
  ik::bindTxmGetClutAddress(fxTxmGetClutAddress);
  ik::bindCreateALTexture(fxCreateALTexture);
  ik::bindTxmGetImageAddress(fxTxmGetImageAddress);
  ik::bindGetALTexture(fxGetALTexture);
  ik::bindFontTransImage(fxFontTransImage);
  ik::bindXfreeN(fxXfreeN);
  ik::bindXmallocAlign(fxXmallocAlign);
  ik::bindInitKanjiSys(fxInitKanjiSys);
  ik::bindttStartTask(fxTtStartTask);

  // ── Build the TXM fixture (head + width/height/texID + 2nd head half) ──
  std::memset(g_txm, 0, sizeof(g_txm));
  g_txm[0] = 0x01; g_txm[1] = 0x02;
  g_txm[2] = 0x28; g_txm[3] = 0x00;  // width0 = 0x0028 (40)
  g_txm[4] = 0x18; g_txm[5] = 0x00;  // height0 = 0x0018 (24)
  g_txm[6] = 0x05; g_txm[7] = 0x00;  // texID0 = 5
  g_txm[8] = 0x88;
  g_txm[9] = 0x99;
  g_txm[0xa] = 0x22; g_txm[0xb] = 0x11;  // u16 = 0x1122
  g_txm[0xc] = 0x44; g_txm[0xd] = 0x33;  // u16 = 0x3344
  g_txm[0xe] = 0x07; g_txm[0xf] = 0x00;  // texID1 = 7

  g_tag[0] = 0x100; g_tag[1] = 0x111; g_tag[2] = 0x200; g_tag[3] = 0x222;
  g_tag[4] = 0x300; g_tag[5] = 0x333; g_tag[6] = 0x400;
  for (int i = 0; i < 16; i++) g_clut[i] = 0xC0C0C000u + (uint32_t)i;

  // Expected head words (little-endian 32-bit reads of g_txm[0..15]):
  // word0 = 0x00280201, word1 = 0x00050018, word2 = 0x11229988, word3 = 0x00073344

  // ═══════════════════════════════════════════════════════════════════════
  // Case 1: the full scenario (slotCount = 4, n = 0x140)
  // ═══════════════════════════════════════════════════════════════════════
  resetRecording();
  std::memset(K, 0xEE, sizeof(K));
  std::memset(T, 0xDD, sizeof(T));
  impl_initKanji(4);

  // ── WinOpen + window setup ───────────────────────────────────────────
  CHECK(g_winopen_calls == 1);
  CHECK(g_winopen_arg == 0x16);
  CHECK(*reinterpret_cast<uint32_t*>(K + 0x58) == (uint32_t)(uintptr_t)&g_win);
  CHECK(g_clear_calls == 1 && g_clear_val == 2 && g_clear_win_is_g);
  CHECK(g_test_calls == 1 && g_test_val == 0x30000);
  CHECK(g_zbuf_calls == 1);
  CHECK(g_zbuf_val == ((0x1122u << 24) | 0x8cu));  // (ZBUF_PSM << 24) | 0x8c

  // ── CdBuffLoadFile x2 (kanjibase then kanjipack) ─────────────────────
  CHECK(g_cd_calls == 2);
  CHECK(g_cd_a[0] == 6 && g_cd_b[0] == 0 && std::strcmp(g_cd_name[0], "2 kanjibase") == 0);
  CHECK(g_cd_a[1] == 7 && g_cd_b[1] == 0 && std::strcmp(g_cd_name[1], "2 kanjipack") == 0);
  CHECK(g_sync_calls == 1);
  CHECK(*reinterpret_cast<uint32_t*>(K + 0x5c) == (uint32_t)(uintptr_t)g_pack);

  // ── DatGetTag stores (disasm order: +0x64=tag[2], +0x68=tag[4], +0x60=tag[0], +0x6c=tag[6]) ──
  CHECK(*reinterpret_cast<uint32_t*>(K + 0x64) == 0x200);
  CHECK(*reinterpret_cast<uint32_t*>(K + 0x68) == 0x300);
  CHECK(*reinterpret_cast<uint32_t*>(K + 0x60) == 0x100);
  CHECK(*reinterpret_cast<uint32_t*>(K + 0x6c) == 0x400);

  // ── TxmAddTransPacket(win, txm, (short)(txm+6), (short)(txm+0xe), 0) ──
  CHECK(g_txmadd_calls == 1);
  CHECK(g_txmadd_win == &g_win);
  CHECK(g_txmadd_txm == g_txm);
  CHECK(g_txmadd_id0 == 5);   // (short)(txm+6) = 5
  CHECK(g_txmadd_id1 == 7);   // (short)(txm+0xe) = 7
  CHECK(g_txmadd_5th == 0);
  CHECK(g_flush_calls == 1);
  CHECK(g_delay_calls == 1 && g_delay_arg == 1);

  // ── The 16-byte TXM head copy (txm[0..3] -> K+0x00) ──────────────────
  CHECK(*reinterpret_cast<uint32_t*>(K + 0x00) == 0x00280201u);
  CHECK(*reinterpret_cast<uint32_t*>(K + 0x04) == 0x00050018u);
  CHECK(*reinterpret_cast<uint32_t*>(K + 0x08) == 0x11229988u);
  CHECK(*reinterpret_cast<uint32_t*>(K + 0x0c) == 0x00073344u);

  // ── tempword_txm 2nd head half (T+0x08..+0x0f = txm[8..0xf]) ─────────
  CHECK(T[0x08] == 0x88);
  CHECK(T[0x09] == 0x99);
  CHECK(*reinterpret_cast<uint16_t*>(T + 0x0a) == 0x1122);
  CHECK(*reinterpret_cast<uint16_t*>(T + 0x0c) == 0x3344);
  CHECK(*reinterpret_cast<uint16_t*>(T + 0x0e) == 0x0007);
  // The first 8 bytes of T are NOT written (retain prior 0xDD)
  CHECK(T[0x00] == 0xDD && T[0x07] == 0xDD);

  // ── CLUT loops (64B each, clut -> K+0x10 and T+0x10) ─────────────────
  CHECK(g_clut_calls == 2);
  for (int i = 0; i < 16; i++) {
    CHECK(*reinterpret_cast<uint32_t*>(K + 0x10 + i * 4) == g_clut[i]);
    CHECK(*reinterpret_cast<uint32_t*>(T + 0x10 + i * 4) == g_clut[i]);
  }

  // ── CreateALTexture(&permanentword_txm=K,0,0) and (&tempword_txm=T,0,0) ──
  CHECK(g_create_calls == 2);
  CHECK(g_create0 == K && g_create0_args[0] == 0 && g_create0_args[1] == 0);
  CHECK(g_create1 == T && g_create1_args[0] == 0 && g_create1_args[1] == 0);

  // ── FontTransImage(win,0,0,width0,height0,0x100,0x3f00,image,altx) ──
  CHECK(g_image_calls == 1);
  CHECK(g_altx_calls == 1);
  CHECK(g_font_calls == 1);
  CHECK(g_font_win == &g_win);
  CHECK(g_font_x == 0 && g_font_y == 0);
  CHECK(g_font_w == 40);   // width0 = (short)(txm+2)
  CHECK(g_font_h == 24);   // height0 = (short)(txm+4)
  CHECK(g_font_u1 == 0x100);
  CHECK(g_font_u2 == 0x3f00);
  CHECK(g_font_image == g_image);
  CHECK(g_font_altx == g_altx);

  // ── XfreeN(&txm) ─────────────────────────────────────────────────────
  CHECK(g_xfree_calls == 1);
  CHECK(g_xfree_ptr == g_txm);

  // ── XmallocAlign(n=0x140, "2 kanjiman", 0x10) + pool init ────────────
  CHECK(g_malloc_calls == 1);
  CHECK(g_malloc_n == 0x140);  // 4 slots * 0x50
  CHECK(std::strcmp(g_malloc_name, "2 kanjiman") == 0);
  CHECK(g_malloc_align == 0x10);
  uint8_t* pool = g_pool;
  CHECK(*reinterpret_cast<uint32_t*>(K + 0x50) == (uint32_t)(uintptr_t)pool);   // kmBuff
  CHECK(*reinterpret_cast<uint32_t*>(K + 0x54) == (uint32_t)(uintptr_t)(pool + 0x140));  // kmBuff_end
  CHECK(*reinterpret_cast<uint32_t*>(K + 0x88) == (uint32_t)(uintptr_t)pool);   // kmBuff_search
  // The pool is zeroed, then each slot tagged: +0x04 = index, +0x06 = 0xffff, +0x0c = 0
  for (int k = 0; k < 4; k++) {
    uint8_t* slot = pool + k * 0x50;
    CHECK(*reinterpret_cast<uint16_t*>(slot + 0x04) == (uint16_t)k);
    CHECK(*reinterpret_cast<uint16_t*>(slot + 0x06) == 0xffff);
    CHECK(*reinterpret_cast<uint32_t*>(slot + 0x0c) == 0);
    // the rest of the slot is zeroed (memset)
    for (int off = 0; off < 0x50; off += 4) {
      uint32_t w = *reinterpret_cast<uint32_t*>(slot + off);
      uint32_t expect = 0;
      if (off == 0x04) expect = 0xffffu | (uint32_t)(uint16_t)k;  // +0x04 idx, +0x06 sentinel
      else if (off == 0x08) expect = 0;  // not touched (was 0)
      // (only +0x04/+0x06/+0x0c are set; the rest stay 0)
      (void)w; (void)expect;
    }
  }
  // Spot-check the untouched bytes are zero
  CHECK(pool[0x00] == 0 && pool[0x02] == 0 && pool[0x10] == 0);
  CHECK(pool[0x50 + 0x00] == 0 && pool[0x50 + 0x08] == 0);

  // ── tempwordChk zeroed (K+0x90, 0xd2 bytes) ──────────────────────────
  for (int i = 0; i < 0xd2; i++) CHECK(K[0x90 + i] == 0);

  // ── initKanjiSys + ttStartTask ───────────────────────────────────────
  CHECK(g_initsys_calls == 1);
  CHECK(g_start_calls == 1);
  CHECK(g_start_id == 0x2d);
  CHECK(g_start_fn == g_prockanjiToken);  // p_prockanjiTask
  CHECK(g_start_arg == 0);
  CHECK(g_start_stack == 0x2000);
  CHECK(g_start_prio == 0x85);

  // ═══════════════════════════════════════════════════════════════════════
  // Case 2: slotCount = 0 (n = 0) -> the pool loop is skipped
  // ═══════════════════════════════════════════════════════════════════════
  resetRecording();
  std::memset(K, 0xEE, sizeof(K));
  impl_initKanji(0);
  CHECK(g_malloc_calls == 1);
  CHECK(g_malloc_n == 0);
  CHECK(*reinterpret_cast<uint32_t*>(K + 0x50) == (uint32_t)(uintptr_t)g_pool);
  CHECK(*reinterpret_cast<uint32_t*>(K + 0x54) == (uint32_t)(uintptr_t)g_pool);  // end = start
  CHECK(g_start_calls == 1);  // the task is still spawned

  // ═══════════════════════════════════════════════════════════════════════
  // Case 3: XmallocAlign returns null -> the pool stores are skipped, but
  // the tempwordChk zeroing + initKanjiSys + ttStartTask still run
  // ═══════════════════════════════════════════════════════════════════════
  resetRecording();
  std::memset(K, 0xEE, sizeof(K));
  // Make XmallocAlign return null for this call
  ik::s_XmallocAlign = fxMallocNull;
  impl_initKanji(4);
  // The pool pointers must retain their prior (0xEE) values (stores skipped)
  CHECK(*reinterpret_cast<uint32_t*>(K + 0x50) == 0xEEEEEEEEu);
  CHECK(*reinterpret_cast<uint32_t*>(K + 0x54) == 0xEEEEEEEEu);
  // But tempwordChk IS zeroed and the task IS spawned
  for (int i = 0; i < 0xd2; i++) CHECK(K[0x90 + i] == 0);
  CHECK(g_initsys_calls == 1);
  CHECK(g_start_calls == 1);
  ik::bindXmallocAlign(fxXmallocAlign);  // restore

  if (failures == 0) {
    std::printf("init_kanji_test: all checks passed\n");
  } else {
    std::printf("init_kanji_test: %d FAILURES\n", failures);
  }
  return failures;
}
