// Locks the _sortPoly* family + the SetPOLY_* emitters port against the
// verified disassembly.
//
// In this ARM port:
//  * The SetPOLY_* emitters (0x194afc-0x194b24) are all single-instruction
//    `bx lr` stubs (they do nothing and return immediately).
//  * WinGetCommonPacket (0x195c94) is a stub that always returns 0 (its body
//    is `movs r0, #0; str r0, [r4]; bx lr`), so the packet-emission part of
//    the _sortPoly* functions is DEAD.
//  * WinAddCommonPacketDirect (0x195cac) is a no-op stub.
//
// The _sortPoly* functions are the per-type record emitters: they compute the
// poly record fields (the LIVE part), call WinGetCommonPacket (the DEAD gate),
// and return 0. The port preserves the full control flow (the LIVE computation
// + the WinGetCommonPacket gate + the DEAD packet emission + the return), so
// the test can bind WinGetCommonPacket to a non-zero-returning fixture and
// verify the DEAD packet emission (the record field writes + the SetPOLY
// emitter call + the WinAddCommonPacketDirect call).
//
// The test drives:
//  * one2pi (the 12-bit angle to radians conversion, 0x1b1ba4).
//  * roundHalfAway (the F4 rounding).
//  * The SetPOLY emitters (no-ops).
//  * The sort family with WinGetCommonPacket returning 0 (return 0, no
//    packet emission).
//  * The sort family with WinGetCommonPacket returning a valid packet
//    pointer (the full DEAD packet emission: the record field writes + the
//    SetPOLY emitter call + the WinAddCommonPacketDirect call).
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <sys/mman.h>
#include "map_32bit_compat.h"
#include "graphics/poly_sort.h"
using namespace dgf;
using namespace dgf::gfx;
namespace ps = dgf::gfx::polysort_detail;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// ── seam recording fixtures ───────────────────────────────────────────────
// WinGetCommonPacket fixture: records the count, returns g_wgc_return.
static uint32_t g_wgc_count = 0;
static int g_wgc_n = 0;
static uint32_t g_wgc_return = 0;
static uint32_t f_wgc(uint32_t count) {
  if (g_wgc_n < 32) g_wgc_count = count;
  ++g_wgc_n;
  return g_wgc_return;
}

// WinAddCommonPacketDirect fixture: records (win, count, a3).
struct AddCall {
  void* win;
  uint32_t count;
  uint32_t a3;
};
static AddCall g_add_calls[32];
static int g_add_n = 0;
static void f_add(void* win, uint32_t count, uint32_t a3) {
  if (g_add_n < 32) g_add_calls[g_add_n] = {win, count, a3};
  ++g_add_n;
}

// SetPOLY emitter fixture: records the packet pointer.
static uint32_t g_setpkt = 0;
static int g_set_n = 0;
static void f_setpkt(uint32_t pkt) {
  if (g_set_n < 32) g_setpkt = pkt;
  ++g_set_n;
}

// ── global fixtures ───────────────────────────────────────────────────────
// The packet buffer (0x7c bytes), mmap'd into the lower 2GB (MAP_32BIT) so
// the 32-bit packet pointer round-trips on a 64-bit host.
static uint32_t* g_pkt = nullptr;
static uint32_t pktAddr() {
  const uintptr_t a = reinterpret_cast<uintptr_t>(g_pkt);
#ifdef __LP64__
  CHECK(a < 0x80000000u, "pkt fixture must fit in 32 bits");
#endif
  return (uint32_t)a;
}
// The window fixture (a dummy pointer in the lower 2GB).
static uint32_t* g_winObj = nullptr;
static uint32_t winAddr() {
  const uintptr_t a = reinterpret_cast<uintptr_t>(g_winObj);
#ifdef __LP64__
  CHECK(a < 0x80000000u, "win fixture must fit in 32 bits");
#endif
  return (uint32_t)a;
}
// Screen dimensions (the FastF4 / FastG4 / F4 / G4 XOFF / Ybase_screen).
static int g_sw = 512;
static int g_sh = 240;

static void resetCounters() {
  g_wgc_count = 0;
  g_wgc_n = 0;
  g_add_n = 0;
  g_set_n = 0;
  g_setpkt = 0;
  std::memset(g_pkt, 0, 0x7c);
}
static void bindAll() {
  ps::bindWinGetCommonPacket(f_wgc);
  ps::bindWinAddCommonPacketDirect(f_add);
  ps::bindSetPOLY_F3(f_setpkt);
  ps::bindSetPOLY_F4(f_setpkt);
  ps::bindSetPOLY_FT3(f_setpkt);
  ps::bindSetPOLY_G2(f_setpkt);
  ps::bindSetPOLY_G3(f_setpkt);
  ps::bindSetPOLY_G4(f_setpkt);
  ps::bindSetPOLY_GT3(f_setpkt);
  ps::bindSetPOLY_GT4(f_setpkt);
  ps::bindSetDB_POLY_FT3(f_setpkt);
  ps::bindScreenWidth(&g_sw);
  ps::bindScreenHeight(&g_sh);
}

int main() {
  // mmap the fixtures into the lower 2GB (the MAP_32BIT arena pattern).
  g_pkt = (uint32_t*)mmap(nullptr, sizeof(uint32_t) * (0x7c / 4),
                          PROT_READ | PROT_WRITE,
                          MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
  g_winObj = (uint32_t*)mmap(nullptr, sizeof(uint32_t),
                             PROT_READ | PROT_WRITE,
                             MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
  if (g_pkt == MAP_FAILED || g_winObj == MAP_FAILED) {
    std::printf("FAIL mmap fixtures\n");
    return 1;
  }
  bindAll();

  // ── one2pi (the 12-bit angle to radians conversion) ──────────────────
  {
    // one2pi(0) = 0
    CHECK(ps::one2pi(0) == 0.0f, "one2pi(0) == 0");
    // one2pi(4096) = 0 (4096 & 0xfff = 0)
    CHECK(ps::one2pi(4096) == 0.0f, "one2pi(4096) == 0 (normalization)");
    // one2pi(-4096) = 0 (-4096 + 4096 = 0)
    CHECK(ps::one2pi(-4096) == 0.0f, "one2pi(-4096) == 0 (normalization)");
    // one2pi(-1) == one2pi(4095) (normalization: -1 + 4096 = 4095)
    CHECK(ps::one2pi(-1) == ps::one2pi(4095), "one2pi(-1) == one2pi(4095)");
    // one2pi(1024) > 0 (1024 * 2*pi/4096 = pi/2, no wrap)
    CHECK(ps::one2pi(1024) > 0.0f, "one2pi(1024) > 0 (pi/2)");
    // one2pi(2048) < 0 (2048 * 2*pi/4096 = pi, wrap: pi - 2*pi = -pi)
    CHECK(ps::one2pi(2048) < 0.0f, "one2pi(2048) < 0 (wrap to -pi)");
    // one2pi(3072) < 0 (3072 * 2*pi/4096 = 3*pi/2, wrap: -pi/2)
    CHECK(ps::one2pi(3072) < 0.0f, "one2pi(3072) < 0 (wrap to -pi/2)");
    // one2pi(1024) approx pi/2 (1.5708)
    CHECK(ps::one2pi(1024) > 1.5f && ps::one2pi(1024) < 1.6f,
          "one2pi(1024) approx pi/2");
  }

  // ── roundHalfAway (the F4 rounding) ───────────────────────────────────
  {
    CHECK(ps::roundHalfAway(0.5f) == 1, "roundHalfAway(0.5) == 1");
    CHECK(ps::roundHalfAway(-0.5f) == -1, "roundHalfAway(-0.5) == -1");
    CHECK(ps::roundHalfAway(1.5f) == 2, "roundHalfAway(1.5) == 2");
    CHECK(ps::roundHalfAway(-1.5f) == -2, "roundHalfAway(-1.5) == -2");
    CHECK(ps::roundHalfAway(0.4f) == 0, "roundHalfAway(0.4) == 0");
    CHECK(ps::roundHalfAway(-0.4f) == 0, "roundHalfAway(-0.4) == 0");
    CHECK(ps::roundHalfAway(2.0f) == 2, "roundHalfAway(2.0) == 2");
    CHECK(ps::roundHalfAway(-2.0f) == -2, "roundHalfAway(-2.0) == -2");
    CHECK(ps::roundHalfAway(0.0f) == 0, "roundHalfAway(0.0) == 0");
    CHECK(ps::roundHalfAway(3.2f) == 3, "roundHalfAway(3.2) == 3");
    CHECK(ps::roundHalfAway(-3.2f) == -3, "roundHalfAway(-3.2) == -3");
  }

  // ── SetPOLY emitters (no-ops) ─────────────────────────────────────────
  {
    // The emitters are `bx lr` stubs: they do nothing and return immediately.
    // Just call them to verify no crash (the port's inline no-op bodies).
    SetPOLY_F3(0x1234);
    SetPOLY_F4(0x1234);
    SetPOLY_FT3(0x1234);
    SetPOLY_G2(0x1234);
    SetPOLY_G3(0x1234);
    SetPOLY_G4(0x1234);
    SetPOLY_GT3(0x1234);
    SetPOLY_GT4(0x1234);
    SetDB_POLY_FT3(0x1234);
    CHECK(true, "SetPOLY emitters are no-ops (no crash)");
  }

  // ── Sort family: WinGetCommonPacket returns 0 (return 0, no emission) ─
  {
    // F3
    resetCounters();
    g_wgc_return = 0;
    int r = _sortPolyF3(reinterpret_cast<void*>(winAddr()), 1, 2, 3, 4, 5, 6,
                        7, 0x12345678);
    CHECK(r == 0, "F3 returns 0");
    CHECK(g_wgc_n == 1 && g_wgc_count == 1, "F3 WinGetCommonPacket(1)");
    CHECK(g_set_n == 0, "F3 no SetPOLY (dead gate)");
    CHECK(g_add_n == 0, "F3 no WinAddCommonPacketDirect (dead gate)");

    // G3
    resetCounters();
    g_wgc_return = 0;
    r = _sortPolyG3(reinterpret_cast<void*>(winAddr()), 1, 2, 3, 4, 5, 6, 7,
                    8, 0x12345678);
    CHECK(r == 0, "G3 returns 0");
    CHECK(g_wgc_n == 1 && g_wgc_count == 2, "G3 WinGetCommonPacket(2)");
    CHECK(g_set_n == 0, "G3 no SetPOLY (dead gate)");
    CHECK(g_add_n == 0, "G3 no WinAddCommonPacketDirect (dead gate)");

    // FastF4
    resetCounters();
    g_wgc_return = 0;
    r = _sortFastPolyF4(reinterpret_cast<void*>(winAddr()), 10, 20, 30, 40, 50,
                        60, 70, 80, 0x12345678, 90, 0, 0, 0, 0, 0);
    CHECK(r == 0, "FastF4 returns 0");
    CHECK(g_wgc_n == 1 && g_wgc_count == 1, "FastF4 WinGetCommonPacket(1)");
    CHECK(g_set_n == 0, "FastF4 no SetPOLY (dead gate)");
    CHECK(g_add_n == 0, "FastF4 no WinAddCommonPacketDirect (dead gate)");

    // F4
    resetCounters();
    g_wgc_return = 0;
    r = _sortPolyF4(reinterpret_cast<void*>(winAddr()), 10, 20, 30, 40, 50,
                    60, 70, 80, 0x12345678, 90, 0, 0, 0, 0, 0);
    CHECK(r == 0, "F4 returns 0");
    CHECK(g_wgc_n == 1 && g_wgc_count == 1, "F4 WinGetCommonPacket(1)");
    CHECK(g_set_n == 0, "F4 no SetPOLY (dead gate)");
    CHECK(g_add_n == 0, "F4 no WinAddCommonPacketDirect (dead gate)");

    // FastG4
    resetCounters();
    g_wgc_return = 0;
    r = _sortFastPolyG4(reinterpret_cast<void*>(winAddr()), 10, 0x12345678,
                        30, 40, 0x56781234, 60, 70, 80, 0x9ABCDEF0, 90, 91,
                        92, 93, 94, 95);
    CHECK(r == 0, "FastG4 returns 0");
    CHECK(g_wgc_n == 1 && g_wgc_count == 2, "FastG4 WinGetCommonPacket(2)");
    CHECK(g_set_n == 0, "FastG4 no SetPOLY (dead gate)");
    CHECK(g_add_n == 0, "FastG4 no WinAddCommonPacketDirect (dead gate)");

    // G4 (19 params, void return; RESOLVED scale mapping p16/p17/p18)
    resetCounters();
    g_wgc_return = 0;
    _sortPolyG4(reinterpret_cast<void*>(winAddr()), 100, 101, 102, 103, 104,
                105, 106, 107, 108, 109, 110, 111, 112, 113, 4096, 8192,
                0, 119);
    CHECK(g_wgc_n == 1 && g_wgc_count == 2, "G4 WinGetCommonPacket(2)");
    CHECK(g_set_n == 0, "G4 no SetPOLY (dead gate)");
    CHECK(g_add_n == 0, "G4 no WinAddCommonPacketDirect (dead gate)");
  }

  // ── Sort family: WinGetCommonPacket returns a valid packet (DEAD
  //     emission verified) ───────────────────────────────────────────────
  {
    // F3: W1 = a6 | (a7 << 16), W2 = a2 | (a3 << 16), W3 = a4 | (a5 << 16)
    // pkt[+8] = W2, pkt[+4] = a8, pkt[+0xc] = W3, pkt[+0x10] = W1
    // WinAddCommonPacketDirect(win, 1, a8)
    resetCounters();
    g_wgc_return = pktAddr();
    _sortPolyF3(reinterpret_cast<void*>(winAddr()), 1, 2, 3, 4, 5, 6, 7,
                0x12345678);
    CHECK(g_set_n == 1 && g_setpkt == pktAddr(), "F3 SetPOLY_F3(pkt)");
    CHECK(g_add_n == 1, "F3 WinAddCommonPacketDirect called");
    if (g_add_n >= 1) {
      CHECK(g_add_calls[0].win == reinterpret_cast<void*>(winAddr()),
            "F3 WinAddCommonPacketDirect win");
      CHECK(g_add_calls[0].count == 1, "F3 WinAddCommonPacketDirect count=1");
      CHECK(g_add_calls[0].a3 == 7, "F3 WinAddCommonPacketDirect a3=a8=7");
    }
    CHECK(g_pkt[2] == (1u | (2u << 16)), "F3 pkt[+8] = W2");
    CHECK(g_pkt[1] == 7, "F3 pkt[+4] = a8");
    CHECK(g_pkt[3] == (3u | (4u << 16)), "F3 pkt[+0xc] = W3");
    CHECK(g_pkt[4] == (5u | (6u << 16)), "F3 pkt[+0x10] = W1");

    // G3: W1 = a6 | (a7 << 16), W2 = a4 | (a5 << 16), W3 = a2 | (a3 << 16)
    // pkt[+0x10] = W2, pkt[+8] = W3, pkt[+4] = a4, pkt[+0xc] = a5,
    // pkt[+0x18] = W1, pkt[+0x14] = a7
    // WinAddCommonPacketDirect(win, 2, a7)
    resetCounters();
    g_wgc_return = pktAddr();
    _sortPolyG3(reinterpret_cast<void*>(winAddr()), 1, 2, 3, 4, 5, 6, 7, 8,
                0x12345678);
    CHECK(g_set_n == 1 && g_setpkt == pktAddr(), "G3 SetPOLY_G3(pkt)");
    CHECK(g_add_n == 1, "G3 WinAddCommonPacketDirect called");
    if (g_add_n >= 1) {
      CHECK(g_add_calls[0].win == reinterpret_cast<void*>(winAddr()),
            "G3 WinAddCommonPacketDirect win");
      CHECK(g_add_calls[0].count == 2, "G3 WinAddCommonPacketDirect count=2");
      CHECK(g_add_calls[0].a3 == 6, "G3 WinAddCommonPacketDirect a3=a7=6");
    }
    CHECK(g_pkt[4] == (3u | (4u << 16)), "G3 pkt[+0x10] = W2");
    CHECK(g_pkt[2] == (1u | (2u << 16)), "G3 pkt[+8] = W3");
    CHECK(g_pkt[1] == 3, "G3 pkt[+4] = a4");
    CHECK(g_pkt[3] == 4, "G3 pkt[+0xc] = a5");
    CHECK(g_pkt[6] == (5u | (6u << 16)), "G3 pkt[+0x18] = W1");
    CHECK(g_pkt[5] == 6, "G3 pkt[+0x14] = a7");

    // FastF4: word_i = x_out_i | (y_out_i << 19)
    // x_out_i = (Vx_i + XOFF) << 4, y_out_i = Vy_i + YOFF
    // pkt[+4] = a10.lo, pkt[+8] = word0, pkt[+0xc] = word1, pkt[+0x10] =
    // word2, pkt[+0x14] = word3
    // WinAddCommonPacketDirect(win, 1, a10.lo)
    resetCounters();
    g_wgc_return = pktAddr();
    _sortFastPolyF4(reinterpret_cast<void*>(winAddr()), 10, 20, 30, 40, 50,
                    60, 70, 80, 0x12345678, 90, 0, 0, 0, 0, 0);
    CHECK(g_set_n == 1 && g_setpkt == pktAddr(), "FastF4 SetPOLY_F4(pkt)");
    CHECK(g_add_n == 1, "FastF4 WinAddCommonPacketDirect called");
    if (g_add_n >= 1) {
      CHECK(g_add_calls[0].win == reinterpret_cast<void*>(winAddr()),
            "FastF4 WinAddCommonPacketDirect win");
      CHECK(g_add_calls[0].count == 1, "FastF4 WinAddCommonPacketDirect count=1");
      CHECK(g_add_calls[0].a3 == 0x12345678,
            "FastF4 WinAddCommonPacketDirect a3=a10.lo");
    }
    // Verify the word computation (the same byte-exact computation as the
    // port): XOFF = 0x800 - SW/2, YOFF = 2*(0x800 - SH/2).
    {
      int a2 = 10, a3 = 20, a4 = 30, a5 = 40, a6 = 50, a7 = 60, a8 = 70,
          a9 = 80;
      int XOFF = 0x800 - g_sw / 2;
      int YOFF = 2 * (0x800 - g_sh / 2);
      int Vx[4] = {a2, a4, a6, a8};
      int Vy[4] = {a3, a5, a7, a9};
      for (int i = 0; i < 4; i++) {
        int x_out = (Vx[i] + XOFF) << 4;
        int y_out = Vy[i] + YOFF;
        uint32_t word = (uint32_t)(uint32_t)x_out |
                        ((uint32_t)(uint32_t)y_out << 19);
        CHECK(g_pkt[2 + i] == word, "FastF4 word");
      }
      CHECK(g_pkt[1] == 0x12345678, "FastF4 pkt[+4] = a10.lo");
    }

    // F4: word_i = x_out_i | (y_out_i << 19)
    // x_out_i = (X_i + XOFF) << 4, y_out_i = Y_i + YOFF
    // X_i = (int)(Xbase + rx_i * scaleX), Y_i = (int)(Ybase + ry_i * scaleY)
    // (rx_i, ry_i) = roundHalfAway(M2 * V_i), M2 = RotZ(angle)
    // Xbase = a2 + a10.high, Ybase = a3
    // pkt[+4] = a10.lo, pkt[+8] = word0, pkt[+0xc] = word1, pkt[+0x10] =
    // word2, pkt[+0x14] = word3
    // WinAddCommonPacketDirect(win, 1, a10.lo)
    resetCounters();
    g_wgc_return = pktAddr();
    {
      int a2 = 10, a3 = 20, a4 = 30, a5 = 40, a7 = 60, a8 = 70, a9 = 80;
      uint64_t a10 = 0x12345678;  // a10.lo = 0x12345678, a10.hi = 0
      int a11 = 90, a12 = 0x1000, a13 = 0x1000, a14 = 1024;
      _sortPolyF4(reinterpret_cast<void*>(winAddr()), a2, a3, a4, a5, 50, a7,
                  a8, a9, a10, a11, a12, a13, a14, 0, 0);
      CHECK(g_set_n == 1 && g_setpkt == pktAddr(), "F4 SetPOLY_F4(pkt)");
      CHECK(g_add_n == 1, "F4 WinAddCommonPacketDirect called");
      if (g_add_n >= 1) {
        CHECK(g_add_calls[0].win == reinterpret_cast<void*>(winAddr()),
              "F4 WinAddCommonPacketDirect win");
        CHECK(g_add_calls[0].count == 1, "F4 WinAddCommonPacketDirect count=1");
        CHECK(g_add_calls[0].a3 == 0x12345678,
              "F4 WinAddCommonPacketDirect a3=a10.lo");
      }
      // Verify the word computation (the same byte-exact computation as the
      // port): scaleX = a12/4096, scaleY = a13/4096, angle = one2pi(a14),
      // M2 = RotZ(angle), Xbase = a2 + a10.hi, Ybase = a3.
      float scaleX = (float)a12 * (1.0f / 4096.0f);
      float scaleY = (float)a13 * (1.0f / 4096.0f);
      float angle = ps::one2pi(a14);
      float cos_a = cosf(angle);
      float sin_a = sinf(angle);
      int Xbase = a2 + 0;  // a10.hi = 0
      int Ybase = a3;
      int XOFF = 0x800 - g_sw / 2;
      int YOFF = 2 * (0x800 - g_sh / 2);
      int Vx[4] = {0, Xbase - a4, Xbase - a9, Xbase - a8};  // -a10.hi = 0
      int Vy[4] = {-a11, a5 - a11 - a3, a7 - a11 - a3, a9 - a11 - a3};
      for (int i = 0; i < 4; i++) {
        float dx = cos_a * (float)Vx[i] - sin_a * (float)Vy[i];
        float dy = sin_a * (float)Vx[i] + cos_a * (float)Vy[i];
        int rx = ps::roundHalfAway(dx);
        int ry = ps::roundHalfAway(dy);
        int X = (int)(Xbase + rx * scaleX);
        int Y = (int)(Ybase + ry * scaleY);
        int x_out = (X + XOFF) << 4;
        int y_out = Y + YOFF;
        uint32_t word = (uint32_t)(uint32_t)x_out |
                        ((uint32_t)(uint32_t)y_out << 19);
        CHECK(g_pkt[2 + i] == word, "F4 word");
      }
      CHECK(g_pkt[1] == 0x12345678, "F4 pkt[+4] = a10.lo");
    }

    // FastG4: word_i = x_out_i | (y_out_i << 20)
    // x_out_i = (Vy_i + XOFF) << 4, y_out_i = Ybase_screen + Vx_i/2
    // pkt[+8] = word3, pkt[+0x20] = word0, pkt[+0x18] = word1,
    // pkt[+0x10] = word2, pkt[+0xc] = a6.lo, pkt[+4] = a4,
    // pkt[+0x1c] = a10.hi, pkt[+0x14] = a8
    // WinAddCommonPacketDirect(win, 2, a8)
    resetCounters();
    g_wgc_return = pktAddr();
    {
      int a2 = 10, a4 = 30, a5 = 40, a7 = 60, a8 = 70, a9 = 80;
      int a11 = 90, a12 = 91;
      uint64_t a3 = 0x12345678, a6 = 0x56781234, a10 = 0x9ABCDEF0;
      int a3_lo = 0x12345678, a6_lo = 0x56781234, a10_lo = 0x9ABCDEF0;
      int a10_hi = 0;
      _sortFastPolyG4(reinterpret_cast<void*>(winAddr()), a2, a3, a4, a5,
                      a6, a7, a8, a9, a10, a11, a12, 0, 0, 0, 0);
      CHECK(g_set_n == 1 && g_setpkt == pktAddr(), "FastG4 SetPOLY_G4(pkt)");
      CHECK(g_add_n == 1, "FastG4 WinAddCommonPacketDirect called");
      if (g_add_n >= 1) {
        CHECK(g_add_calls[0].win == reinterpret_cast<void*>(winAddr()),
              "FastG4 WinAddCommonPacketDirect win");
        CHECK(g_add_calls[0].count == 2,
              "FastG4 WinAddCommonPacketDirect count=2");
        CHECK(g_add_calls[0].a3 == 70,
              "FastG4 WinAddCommonPacketDirect a3=a8=70");
      }
      // Verify the word computation (the same byte-exact computation as the
      // port): XOFF = 0x800 - SW/2, Ybase_screen = 0x800 - SH/2.
      int XOFF = 0x800 - g_sw / 2;
      int Ybase_screen = 0x800 - g_sh / 2;
      int Vx[4] = {-a11, a4 - a2, a6_lo - a2, a9 - a2};
      int Vy[4] = {-a12, a5 - a3_lo, a7 - a3_lo, a10_lo - a3_lo};
      for (int i = 0; i < 4; i++) {
        int x_out = (Vy[i] + XOFF) << 4;
        int y_out = Ybase_screen + Vx[i] / 2;
        uint32_t word = (uint32_t)(uint32_t)x_out |
                        ((uint32_t)(uint32_t)y_out << 20);
        // pkt[+8] = word3 (i=3), pkt[+0x20] = word0 (i=0),
        // pkt[+0x18] = word1 (i=1), pkt[+0x10] = word2 (i=2)
        int slot;
        switch (i) {
          case 0: slot = 8;  break;  // pkt[+0x20]
          case 1: slot = 6;  break;  // pkt[+0x18]
          case 2: slot = 4;  break;  // pkt[+0x10]
          default: slot = 2; break;  // pkt[+8]
        }
        CHECK(g_pkt[slot] == word, "FastG4 word");
      }
      CHECK(g_pkt[1] == (uint32_t)(uint32_t)a4, "FastG4 pkt[+4] = a4");
      CHECK(g_pkt[3] == (uint32_t)(uint32_t)a6_lo, "FastG4 pkt[+0xc] = a6.lo");
      CHECK(g_pkt[7] == (uint32_t)(uint32_t)a10_hi,
            "FastG4 pkt[+0x1c] = a10.hi");
      CHECK(g_pkt[5] == (uint32_t)(uint32_t)a8, "FastG4 pkt[+0x14] = a8");
    }

    // Xbase = p14 + p2, Ybase = p15 + p3 (RESOLVED 2026-09-04 from the Ghidra
    // decompiler: 19 params, void return; scaleX = p16/4096, scaleY =
    // p17/4096, angle = one2pi(p18); V1=(-p14,-p15), V2=(p5-Xbase,p6-Ybase),
    // V3=(p8-Xbase,p9-Ybase), V4=(p11-Xbase,p12-Ybase); word_i = low_i |
    // (high_i<<20), low_i = ((int)((float)p2 + x_rot_i*scaleX) + XOFF)<<4,
    // high_i = YOFF + ((int)((float)p3 + y_rot_i*scaleY)/2);
    // pkt[+8/+0x10/+0x18/+0x20] = word(V1..V4), pkt[+4]=p4, pkt[+0xc]=p7,
    // pkt[+0x14]=p10, pkt[+0x1c]=p13; WinAddCommonPacketDirect(win, 2, p13))
    resetCounters();
    g_wgc_return = pktAddr();
    {
      // distinct scaleX (p16=4096 -> 1.0) + scaleY (p17=8192 -> 2.0) + angle 0
      int p2 = 100, p3 = 101, p5 = 103, p6 = 104, p8 = 106, p9 = 107,
          p11 = 109, p12 = 110, p13 = 111, p14 = 112, p15 = 113, p18 = 0,
          p19 = 119;
      uint32_t p4 = 102, p7 = 105, p10 = 108, p16 = 4096, p17 = 8192;
      _sortPolyG4(reinterpret_cast<void*>(winAddr()), p2, p3, p4, p5, p6,
                  p7, p8, p9, p10, p11, p12, p13, p14, p15, p16, p17, p18,
                  p19);
      CHECK(g_set_n == 1 && g_setpkt == pktAddr(), "G4 SetPOLY_G4(pkt)");
      CHECK(g_add_n == 1, "G4 WinAddCommonPacketDirect called");
      if (g_add_n >= 1) {
        CHECK(g_add_calls[0].win == reinterpret_cast<void*>(winAddr()),
              "G4 WinAddCommonPacketDirect win");
        CHECK(g_add_calls[0].count == 2, "G4 WinAddCommonPacketDirect count=2");
        CHECK(g_add_calls[0].a3 == (uint32_t)p13, "G4 WinAddCommonPacketDirect a3=p13");
      }
      float scaleX = (float)p16 * (1.0f / 4096.0f);
      float scaleY = (float)p17 * (1.0f / 4096.0f);
      float angle = ps::one2pi(p18);
      float cos_a = cosf(angle);
      float sin_a = sinf(angle);
      int Xbase = p14 + p2;
      int Ybase = p15 + p3;
      int XOFF = 0x800 - g_sw / 2;
      int YOFF = 0x800 - g_sh / 2;
      int Vx[4] = {-p14, p5 - Xbase, p8 - Xbase, p11 - Xbase};
      int Vy[4] = {-p15, p6 - Ybase, p9 - Ybase, p12 - Ybase};
      for (int i = 0; i < 4; i++) {
        float dx = cos_a * (float)Vx[i] - sin_a * (float)Vy[i];
        float dy = sin_a * (float)Vx[i] + cos_a * (float)Vy[i];
        int rx = ps::roundHalfAway(dx);
        int ry = ps::roundHalfAway(dy);
        uint32_t low = (uint32_t)(
            ((int)((float)p2 + (float)rx * scaleX) + XOFF) << 4);
        uint32_t high = (uint32_t)(
            YOFF + ((int)((float)p3 + (float)ry * scaleY) / 2));
        uint32_t word = low | (high << 20);
        int slot;
        switch (i) {
          case 0: slot = 2;  break;  // pkt[+8]
          case 1: slot = 4;  break;  // pkt[+0x10]
          case 2: slot = 6;  break;  // pkt[+0x18]
          default: slot = 8; break;  // pkt[+0x20]
        }
        CHECK(g_pkt[slot] == word, "G4 word");
      }
      CHECK(g_pkt[1] == p4, "G4 pkt[+4] = p4");
      CHECK(g_pkt[3] == p7, "G4 pkt[+0xc] = p7");
      CHECK(g_pkt[5] == p10, "G4 pkt[+0x14] = p10");
      CHECK(g_pkt[7] == (uint32_t)p13, "G4 pkt[+0x1c] = p13");
    }
  }

  if (failures == 0) std::printf("PASS poly_sort_test\n");
  return failures ? 1 : 0;
}
