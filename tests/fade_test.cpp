// fade_test.cpp — locks drawStartDemoFade (0x1e44e5) against the decompile.
//
// Fade in/out on the start-demo fade poly (the alpha word at fadePm+0x1c):
//   fadeMode 1 = fade in  (fadeCol += 2; if it passes 0x80, clamp to 0x80 and
//                             write 0x80000000 into the alpha word)
//   fadeMode 2 = fade out (fadeCol -= 2; if it goes below 0, clamp to 0 and do
//                             NOT write the poly; otherwise write the alpha)
//   otherwise    = static   (write the current fadeCol alpha, no fadeCol change)
// Every poly write: (word & 0xffffff) | (fadeCol << 0x18).
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

static GameState gs;
static uint8_t fadePoly[0x20];   // fake fade poly; the alpha word lives at +0x1c

static void resetGs(int mode, int col, uint32_t polyWord) {
  std::memset(&gs, 0, sizeof(gs));
  std::memset(fadePoly, 0, sizeof(fadePoly));
  nativeGameSession() = &gs;
  gs.fadePm = fadePoly;
  gs.fadeMode = mode;
  gs.fadeCol = col;
  *reinterpret_cast<uint32_t*>(fadePoly + 0x1c) = polyWord;
}

static uint32_t polyWord() { return *reinterpret_cast<uint32_t*>(fadePoly + 0x1c); }

int main() {
  // ── 1. null fadePm: total no-op (poly and fadeCol untouched) ─────────────
  resetGs(1, 10, 0x123456);
  gs.fadePm = nullptr;
  drawStartDemoFade();
  CHECK(polyWord() == 0x123456, "null fadePm: poly unchanged");
  CHECK(gs.fadeCol == 10, "null fadePm: fadeCol unchanged");

  // ── 2. fade in (mode 1), below clamp: fadeCol += 2, alpha written ────────
  resetGs(1, 10, 0x00aabb);
  drawStartDemoFade();
  CHECK(gs.fadeCol == 12, "fade in: fadeCol += 2");
  CHECK(polyWord() == ((0x00aabbu & 0xffffffu) | (12u << 0x18)), "fade in: alpha word");

  // ── 3. fade in at clamp: 0x80+2 > 0x80 -> clamp 0x80, write 0x80000000 ───
  resetGs(1, 0x80, 0x00ccdd);
  drawStartDemoFade();
  CHECK(gs.fadeCol == 0x80, "fade in clamp: fadeCol = 0x80");
  CHECK(polyWord() == (0xccddu | 0x80000000u), "fade in clamp: alpha 0x80");

  // ── 4. fade out (mode 2), above 0: fadeCol -= 2, alpha written ───────────
  resetGs(2, 10, 0x00aabb);
  drawStartDemoFade();
  CHECK(gs.fadeCol == 8, "fade out: fadeCol -= 2");
  CHECK(polyWord() == ((0x00aabbu & 0xffffffu) | (8u << 0x18)), "fade out: alpha word");

  // ── 5. fade out at 0: 1-2 < 0 -> clamp 0, poly NOT written ───────────────
  resetGs(2, 1, 0x00aabb);
  drawStartDemoFade();
  CHECK(gs.fadeCol == 0, "fade out clamp: fadeCol = 0");
  CHECK(polyWord() == 0x00aabb, "fade out clamp: poly NOT written");

  // ── 6. static (mode 0): write current alpha, no fadeCol change ───────────
  resetGs(0, 5, 0x00aabb);
  drawStartDemoFade();
  CHECK(gs.fadeCol == 5, "static: fadeCol unchanged");
  CHECK(polyWord() == ((0x00aabbu & 0xffffffu) | (5u << 0x18)), "static: alpha word");

  // ── 7. null session guard: no crash ──────────────────────────────────────
  nativeGameSession() = nullptr;
  drawStartDemoFade();
  nativeGameSession() = &gs;

  if (failures == 0) {
    std::printf("fade_test: OK\n");
    return 0;
  }
  std::printf("fade_test: FAIL (%d mismatches)\n", failures);
  return 1;
}
