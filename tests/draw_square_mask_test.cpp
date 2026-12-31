// draw_square_mask_test.cpp - locks the impl_DrawSquareMask (0x20e515)
// port against the disassembly: the param_1 <= 0 guard, the per-iteration
// 0x4c-byte rpsrc template copy, the -param_2 store to record word 15
// (+0x3c, [sp,#0x40]), the pre-increment param_3 & 0xfff store to word 18
// (+0x48, [sp,#0x4c]), the 0x1000/param_1 step (signed, truncating), and
// the entryBox1(nullptr, poly) call count/order.
//
// The seams (dsm_detail::rpsrc template pointer, dsm_detail::s_entryBox1)
// are bound to recording fixtures: a 19-word marker template and an
// entryBox1 that captures the (hWin, record) pair per call.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstddef>
#include <vector>

#include "graphics/draw_square_mask.h"  // the port (impl_DrawSquareMask) +
                                        // the drawSquareMask host binding
                                        // (the forwarder under test:
                                        // materialize rpsrc from the template
                                        // + call the port)
using namespace dgf;
using dsm_detail::RegPoly;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// ── Fixture seams ───────────────────────────────────────────────────────────
// The rpsrc template: 19 distinct marker words (word i = 0xC0DE0000 + i).
static uint32_t g_rpsrc[19];

// The recording entryBox1: captures (hWin, record) per call.
struct CallRec {
  void* hWin;
  RegPoly poly;
};
static std::vector<CallRec> g_calls;
static void recEntryBox1(void* hWin, void* regpoly) {
  CallRec c;
  c.hWin = hWin;
  std::memcpy(&c.poly, regpoly, sizeof(c.poly));
  g_calls.push_back(c);
}

static void reset() {
  for (int i = 0; i < 19; i++) g_rpsrc[i] = 0xC0DE0000u + static_cast<uint32_t>(i);
  dsm_detail::rpsrc = g_rpsrc;
  dsm_detail::bindEntryBox1(recEntryBox1);
  g_calls.clear();
}

// Every word of rec must equal the template, except w[15] (the -param_2
// store) and w[18] (the masked param_3 store).
static void checkTemplateWords(const CallRec& c) {
  for (int i = 0; i < 19; i++) {
    if (i == 15 || i == 18) continue;
    char what[64];
    std::snprintf(what, sizeof what, "template word w[%d] copied verbatim", i);
    CHECK(c.poly.w[i] == g_rpsrc[i], what);
  }
}

int main() {
  reset();

  // ── 1. param_1 == 0: the ble guard skips the loop entirely ──────────────
  {
    reset();
    impl_DrawSquareMask(0, 7, 0x123);
    CHECK(g_calls.empty(), "param_1 0: no entryBox1 call");
  }

  // ── 2. param_1 < 0: also skipped (signed compare) ───────────────────────
  {
    reset();
    impl_DrawSquareMask(-7, 7, 0x123);
    CHECK(g_calls.empty(), "param_1 negative: no entryBox1 call");
  }

  // ── 3. param_1 = 1: one call; step 4096; w[15] = -5; w[18] = 0x234 ──────
  {
    reset();
    impl_DrawSquareMask(1, 5, 0x1234);
    CHECK(g_calls.size() == 1, "param_1 1: one call");
    if (g_calls.size() == 1) {
      const CallRec& c = g_calls[0];
      CHECK(c.hWin == nullptr, "hWin is NULL");
      CHECK(c.poly.w[15] == static_cast<uint32_t>(-5), "w[15] = -param_2");
      CHECK(c.poly.w[18] == 0x234u, "w[18] = param_3 & 0xfff");
      checkTemplateWords(c);
    }
  }

  // ── 4. param_1 = 4: step 1024; the masked cursor walks the 0x1000 span in
  //     quarters: 0xfff / 0x3ff / 0x7ff / 0xbff; w[15] = 10 (-(-10)) ──────
  {
    reset();
    impl_DrawSquareMask(4, -10, 0x0fff);
    CHECK(g_calls.size() == 4, "param_1 4: four calls");
    if (g_calls.size() == 4) {
      const uint32_t exp18[4] = {0x0fffu, 0x03ffu, 0x07ffu, 0x0bffu};
      for (int k = 0; k < 4; k++) {
        char what[64];
        std::snprintf(what, sizeof what, "call %d w[18] stepped mask", k);
        CHECK(g_calls[k].poly.w[18] == exp18[k], what);
        std::snprintf(what, sizeof what, "call %d w[15] = 10", k);
        CHECK(g_calls[k].poly.w[15] == 10u, what);
        std::snprintf(what, sizeof what, "call %d hWin NULL", k);
        CHECK(g_calls[k].hWin == nullptr, what);
        checkTemplateWords(g_calls[k]);
      }
    }
  }

  // ── 5. param_1 = 3: step = 4096/3 = 1365 (truncated); w[15] is the
  //     full-width negate of 0x12345678; w[18] proves PRE-increment masking
  //     (a post-increment store would read 0x56a in call 0, not 0x15) ─────
  {
    reset();
    impl_DrawSquareMask(3, 0x12345678, 0x15);
    CHECK(g_calls.size() == 3, "param_1 3: three calls");
    if (g_calls.size() == 3) {
      const uint32_t exp18[3] = {0x15u, 0x56au, 0xabfu};
      for (int k = 0; k < 3; k++) {
        char what[64];
        std::snprintf(what, sizeof what, "call %d w[18] pre-increment mask", k);
        CHECK(g_calls[k].poly.w[18] == exp18[k], what);
        std::snprintf(what, sizeof what, "call %d w[15] = -0x12345678", k);
        CHECK(g_calls[k].poly.w[15] == 0xedcba988u, what);
        checkTemplateWords(g_calls[k]);
      }
    }
  }

  // ── 6. param_1 = 13: step = 4096/13 = 315; 13 calls; the LAST call's
  //     mask is (0x8000 + 12*315) & 0xfff = 0xec4 (wraps the 12-bit field)
  {
    reset();
    impl_DrawSquareMask(13, 1, 0x8000);
    CHECK(g_calls.size() == 13, "param_1 13: thirteen calls");
    if (g_calls.size() == 13) {
      for (int k = 0; k < 13; k++) {
        char what[64];
        const uint32_t exp = static_cast<uint32_t>(0x8000 + k * 315) & 0xfffu;
        std::snprintf(what, sizeof what, "call %d w[18] 13-way step", k);
        CHECK(g_calls[k].poly.w[18] == exp, what);
        std::snprintf(what, sizeof what, "call %d w[15] = -1", k);
        CHECK(g_calls[k].poly.w[15] == 0xffffffffu, what);
      }
      checkTemplateWords(g_calls[12]);
    }
  }
  // ── 7. Host-binding integration: unbound rpsrc → materialize from the
  //     verified 19-word template (k_rpsrc_template) → a positive-count
  //     emission whose words match the VERIFIED template (not the marker
  //     fixture). This is exactly what the drawSquareMask host binding does
  //     (native_ports.h): `if (rpsrc==nullptr) bindRpsrcFromTemplate();
  //     impl_DrawSquareMask(...)` — so the port is exercised with the real
  //     production template, positive count. ───────────────────────────────
  {
    reset();
    dsm_detail::rpsrc = nullptr;            // unbound (the production initial
                                            // state before the host binding
                                            // materializes it)
    dsm_detail::bindEntryBox1(recEntryBox1); // the recording fixture
    g_calls.clear();

    // Call the ACTUAL host binding (native_ports.h drawSquareMask). It
    // materializes rpsrc from the verified template when unbound, then calls
    // the port — exactly the production path. A broken forwarder (no
    // materialization, or no port call) would fail the checks below.
    drawSquareMask(4, -10, 0x0fff);
    CHECK(dsm_detail::rpsrc == dsm_detail::k_rpsrc_template,
          "host binding: rpsrc materialized to the verified template");
    CHECK(g_calls.size() == 4, "host binding: positive count emits 4 boxes");
    if (g_calls.size() == 4) {
      // Every word (except the per-call stores w[15]/w[18]) must match the
      // VERIFIED template, not the marker fixture.
      for (int k = 0; k < 4; k++) {
        for (int i = 0; i < 19; i++) {
          if (i == 15 || i == 18) continue;
          char what[64];
          std::snprintf(what, sizeof what, "host binding call %d word w[%d] == verified template", k, i);
          CHECK(g_calls[k].poly.w[i] == dsm_detail::k_rpsrc_template[i], what);
        }
        char what15[64], what18[64];
        std::snprintf(what15, sizeof what15, "host binding call %d w[15] = 10", k);
        CHECK(g_calls[k].poly.w[15] == 10u, what15);
        const uint32_t exp18[4] = {0x0fffu, 0x03ffu, 0x07ffu, 0x0bffu};
        std::snprintf(what18, sizeof what18, "host binding call %d w[18] stepped", k);
        CHECK(g_calls[k].poly.w[18] == exp18[k], what18);
        std::snprintf(what15, sizeof what15, "host binding call %d hWin NULL", k);
        CHECK(g_calls[k].hWin == nullptr, what15);
      }
    }
  }
  std::printf(failures ? "draw_square_mask_test: %d FAIL\n"
                       : "draw_square_mask_test: all PASS\n",
              failures);
  return failures ? 1 : 0;
}
