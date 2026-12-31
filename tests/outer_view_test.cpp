// Locks the exterior (ViewType 3) camera macro system (src/graphics/outer_view.h) against the decompile:
//   ViewComSetStation 0x1dddb4 (the macro cursor at the run start), setOuterView 0x1dd89c (cursor advance / rewind by AreaPos),
//   ViewComSet 0x1dd0f0 / ViewComSetMacro 0x1dd330 (the staged camera), GameViewProc 0x1dc376 (the command-index-0 macro resolves
//   ViewType 3 to ViewType 2), and the DAT container of the vcamera files (cddata/view/vmac_*.vma).
// The expected numbers are hand-derived from the decompiled formulas and from the shipped vmac_a_a_0.vma first records.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

#include "graphics/outer_view.h"
using namespace dgf;
using namespace dgf::outerview;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)
static bool near(float a, float b, float eps = 1e-4f) { return std::fabs(a - b) <= eps; }

// A DAT container: "DAT\0", count 2, (offset, size) pairs at +8.
static std::vector<uint8_t> makeDat(const std::vector<Macro>& m, const std::vector<Cmd>& c) {
  const uint32_t mOff = 0x20, mSize = static_cast<uint32_t>(m.size()) * kMacroBytes;
  const uint32_t cOff = mOff + mSize, cSize = static_cast<uint32_t>(c.size()) * kCmdBytes;
  std::vector<uint8_t> d(cOff + cSize, 0);
  const char tag[8] = {'D', 'A', 'T', 0, 2, 0, 0, 0};
  std::memcpy(d.data(), tag, 8);
  const uint32_t w[4] = {mOff, mSize, cOff, cSize};
  std::memcpy(d.data() + 8, w, sizeof w);
  for (size_t i = 0; i < m.size(); ++i) {
    uint8_t* p = d.data() + mOff + i * kMacroBytes;
    std::memcpy(p, &m[i].station, 2);
    std::memcpy(p + 2, &m[i].cmd, 2);
    std::memcpy(p + 4, &m[i].len, 4);
  }
  for (size_t i = 0; i < c.size(); ++i) std::memcpy(d.data() + cOff + i * kCmdBytes, c[i].f, kCmdBytes);
  return d;
}

int main() {
  // ── 1. DAT container ────────────────────────────────────────────────────────
  std::vector<Macro> macros = {{0, 5, 145.0f}, {0, 6, 200.0f}, {1, 0, 200.0f}, {2, 7, 200.0f}};
  std::vector<Cmd> cmds(8);
  // cmd 5: run points 10.5/10.0 -> 10.5/10.0 (static), eye offset (-1, 5, -5) -> (-2, 5, -5), look offset (3, 1, 0) -> (3, 1, 0),
  // scale 1.2 -> 1.2, roll 0 -> 0.1.
  float* c5 = cmds[5].f;
  c5[0] = 10.5f; c5[1] = 10.0f; c5[2] = 10.5f; c5[3] = 10.0f;
  c5[4] = -1.0f; c5[5] = 5.0f; c5[6] = -5.0f;
  c5[8] = 3.0f; c5[9] = 1.0f; c5[10] = 0.0f;
  c5[0xc] = -2.0f; c5[0xd] = 5.0f; c5[0xe] = -5.0f;
  c5[0x10] = 3.0f; c5[0x11] = 1.0f; c5[0x12] = 0.0f;
  c5[0x14] = 1.2f; c5[0x15] = 1.2f; c5[0x16] = 0.0f; c5[0x17] = 0.1f;
  // cmd 6: run point A moves 0 -> 50 (percent of the macro length), B static 10.
  float* c6 = cmds[6].f;
  c6[0] = 0.0f; c6[1] = 10.0f; c6[2] = 50.0f; c6[3] = 10.0f;
  {
    std::vector<Macro> pm;
    std::vector<Cmd> pc;
    CHECK(parseVma(makeDat(macros, cmds), &pm, &pc), "parseVma: container parses");
    CHECK(pm.size() == 4 && pc.size() == 8, "parseVma: counts from the (offset,size) pairs");
    CHECK(pm[0].cmd == 5 && near(pm[0].len, 145.0f) && pm[2].station == 1 && pm[2].cmd == 0, "parseVma: macro fields +0/+2/+4");
    CHECK(near(pc[5].f[4], -1.0f) && near(pc[5].f[0x17], 0.1f), "parseVma: command floats");
    std::vector<uint8_t> bad = {'X', 'Y', 'Z'};
    CHECK(!parseVma(bad, &pm, &pc), "parseVma: rejects a non-DAT buffer");
    // The shipped vmac_a_a_0.vma: the command pair says 0x9000 bytes but the container ends 8 bytes short of 0xbba0 + 0x9000; the
    // last record reads zero past the end (the original's buffer is zero padded), the whole records are intact.
    std::vector<uint8_t> trunc = makeDat(macros, cmds);
    trunc.resize(trunc.size() - 8);
    const uint32_t cOffT = 0x20 + 4 * kMacroBytes, cSizeT = 8 * kCmdBytes;
    std::memcpy(trunc.data() + 8 + 8, &cOffT, 4);
    std::memcpy(trunc.data() + 8 + 12, &cSizeT, 4);
    CHECK(parseVma(trunc, &pm, &pc) && pc.size() == 8, "parseVma: a command list that overruns the container by 8 bytes still parses");
    CHECK(near(pc[5].f[4], -1.0f) && pc[7].f[23] == 0.0f, "parseVma: whole records intact, the truncated tail reads zero");
  }

  // ── 2. ViewComSetStation: the cursor at the run start ───────────────────────
  {
    OuterView v;
    v.initData(macros, cmds, +1, 0, 0.0f);
    CHECK(v.macroId() == 0, "station 0 (<= macro[0].station): cursor 0");
    v.initData(macros, cmds, +1, 1, 0.0f);   // first macro with station >= 1 is index 2 -> cursor 2 - 1 = 1
    CHECK(v.macroId() == 1, "station 1: the macro before the first one with station >= 1");
    v.initData(macros, cmds, +1, 2, 0.0f);   // first macro with station >= 2 is index 3 -> 2
    CHECK(v.macroId() == 2, "station 2: cursor 2");
  }

  // ── 3. ViewComSetMacro / ViewComSet staging at AreaPos 0 ────────────────────
  {
    OuterView v;
    v.initData(macros, cmds, +1, 0, 0.0f);
    const Staged& s = v.staged();
    CHECK(near(s.mul, 1.45f), "ViewMacroMul = len * 0.01");
    CHECK(near(s.deltaA, 10.5f * 1.45f) && near(s.deltaB, 10.0f * 1.45f), "run points = c[0]/c[1] * mul at AreaPos 0");
    CHECK(near(s.ofsA[0], -1.0f) && near(s.ofsA[1], 5.0f) && near(s.ofsA[2], -5.0f), "eye offset = c[4..6] at AreaPos 0");
    CHECK(near(s.ofsB[0], 3.0f) && near(s.ofsB[1], 1.0f), "look offset = c[8..a] at AreaPos 0");
    CHECK(near(s.scale, 1.2f) && near(s.roll, 0.0f), "scale = c[0x14], roll = c[0x16] at AreaPos 0");
    CHECK(v.currentCmd() == 5, "currentCmd = the macro's +2");
    // 29 m into the macro (the train moved 29 m): AreaPos = 29, eye offset x = -1 + 29 * (-2 - -1) / 145 = -1.2.
    v.step(29.0f, -1.0f);
    CHECK(v.macroId() == 0 && near(v.staged().areaPos, 29.0f), "step: still macro 0, AreaPos 29");
    CHECK(near(v.staged().ofsA[0], -1.2f), "eye offset interpolates over the macro length");
    CHECK(near(v.staged().roll, 0.1f * 29.0f / 145.0f), "roll interpolates over the macro length");
    // The run point A is a route offset from the TRAIN: dA = c[0]*mul + AreaPos * (runMoveA - 1) with runMoveA = 0 here.
    CHECK(near(v.staged().deltaA, 10.5f * 1.45f - 29.0f), "run point A static on the track: offset from the train = c0*mul - AreaPos");
  }

  // ── 4. cursor advance / rewind (setOuterView) ───────────────────────────────
  {
    OuterView v;
    v.initData(macros, cmds, +1, 0, 0.0f);
    v.step(150.0f, -1.0f);                    // past macro 0 (len 145): AreaPos 5 in macro 1
    CHECK(v.macroId() == 1 && near(v.staged().areaPos, 5.0f), "advance to macro 1, AreaPos = T - C_1");
    // cmd 6: A moves 0 -> 50% of 200 m = 100 m over the macro: runMoveA = (50-0)*2.0/200 = 0.5 per metre.
    CHECK(near(v.staged().deltaA, 0.0f + 5.0f * (0.5f - 1.0f)), "run point A = c0*mul + AreaPos*(runMoveA - 1)");
    v.step(200.0f, -1.0f);                    // T = 350 -> macro 2 (cmd 0)
    CHECK(v.macroId() == 2 && v.currentCmd() == 0, "macro 2 has command index 0 (ViewType 3 resolves to 2)");
    // The walked distance from the route positions overrides the accumulated one (the original recomputes it every frame).
    OuterView w;
    w.initData(macros, cmds, +1, 0, 0.0f);
    w.step(5.0f, 160.0f);                   // accumulated 5, route positions say 160 -> 15 m into macro 1
    CHECK(w.macroId() == 1 && near(w.staged().areaPos, 15.0f) && near(w.progress(), 160.0f), "step: walkedNow wins over the accumulated distance");
  }

  if (failures == 0) std::printf("outer_view_test: all passed\n");
  return failures == 0 ? 0 : 1;
}
