// Locks the procChainScore (0x1cd070) port — the chain-score presentation,
// the largest procGameSp leaf (899 instructions).
// State: the chainscore members in game_loop.h (mode/phase/cell[48]/pending/
// idx/lastIdx/pMode/count/seCode/angStep/pAngle[5]/pVel[5]/cfg/chainRec[5]/
// chainSprite[6]/chainRecPtr[24]/chainAlphaTbl[25]).
//   - case 1 -> case 4: pending == 0 -> phase-0 cfg reset (380/160/-20/0xa0/0)
//     + sprite hide; the fade walks ALL 25 chainAlphaTbl words -= 8 clamp 0;
//     phase > 0x14 -> cell[0..23] memset + mode 1 + idx/phase 0.
//   - case 2 phase 0: chainAlphaTbl memset; sprite hide; 0x3000 scales on
//     recPtr[4..8]; the digit layout (ones always cell 0x18 with score%10;
//     tens/hundreds hide when the quotient is 0); the bonus width selector
//     0x44/0x50 by score==1 on recPtr[3]; the arrival digits (cell 0x28) off
//     cell[idx+0x18]; the cfg (580/160/0x17c/0xa0/0: movt r4,#0x4411 at 0x1cd764).
//   - phase 0x10 carry: idx < 0x17 && cell[idx+1] != 0 -> lastIdx = idx,
//     phase = -1, idx++, cell[idx+0x19] += cell[idx+0x18]; else the SePlay
//     tier path (idx advance, clamp 0x17).
//   - milestones (phase > 0x10) read cell[lastIdx+0x18]: 0x1e/0x28/0x32/0x3c/
//     0x46 -> se 0xb1/0xdb/0x105/0x12f/0x159 per >9999/>=1000/>99/>9/always.
//   - mode 3: pending == 0 -> phase++ (> 0x3c -> mode 4); else mode 2.
//   - epilogue: per record alpha = round128(chainAlphaTbl[i]*gameSpAnim)<<24
//     (RGB preserved); records 4..8 shade their 8-words-back partner.
//   - particle tail: pMode 0 -> spawn (se/angleStep into rec+0x18/+0x1c,
//     chainAlphaTbl[9+k] = 0x80, scripted vel/angle/scale, negation),
//     pMode 1; the live loop drifts position (floatToInt of getTransPosXZ),
//     scales by 95/100, advances the angle +0x96 & 0xfff, decays
//     chainAlphaTbl[9+k] by 10; pMode 1 && live == 0 -> pMode 2.
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>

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

struct Rec {
  uint8_t b[0x78];          // the __sortsprite record is 0x78 bytes (the digits' and particles' scale lands at +0x60)
  int  g32(size_t o) const { return *(const int32_t*)(b + o); }
  void s32(size_t o, int32_t v) { *(int32_t*)(b + o) = v; }
  void zero() { std::memset(b, 0, sizeof(b)); }
};

// A shade-group host buffer (the port Group on 64-bit: head +0x78,
// rec[24] +0x80, count +0x140, sizeof 0x148) with one clone record.
struct Grp {
  uint8_t b[0x150];
  int  g32(size_t o) const { return *(const int32_t*)(b + o); }
  void s32(size_t o, int32_t v) { *(int32_t*)(b + o) = v; }
  void sPtr(size_t o, void* p) { std::memcpy(b + o, &p, sizeof(p)); }
  void zero() { std::memset(b, 0, sizeof(b)); }
};

int main() {
  GameState gs;
  static Rec rec[25];       // chainRecPtr[0..24] (the pointer array 0x6d47c4..0x6d4824 has 25 entries)
  // Grp (0x150) not Rec (0x60): every chainSprite target is read as a
  // Group (count @ +0x140 on 64-bit) — a Rec buffer would make the
  // shadeAlpha's count read a 0xe0-byte OOB (the CI runner's static
  // layout surfaced non-zero garbage -> a garbage clone walk -> SEGV;
  // the dev host's zero BSS masked it).
  static Grp spr[6];        // chainSprite[0..5] (masters/chain sprites)
  static SprMoveEntry crec[5];   // chainRec[0..4]: the digits' slowdown moves (0x6d4798..)
  static Grp grp[6];        // valid shade groups (one clone each)
  static Rec clone[6];      // the clone records the shade walks write
  static SprMoveEntry cfg;  // chainCfg: the attach group A's slowdown move (0x6d4794)

  auto resetC = [&]() {
    std::memset(&gs, 0, sizeof(gs));
    nativeGameSession() = &gs;
    for (int i = 0; i < 25; i++) { rec[i].zero(); gs.chainRecPtr[i] = rec[i].b; }
    for (int i = 0; i < 6; i++) { spr[i].zero(); gs.chainSprite[i] = spr[i].b; }
    for (int i = 0; i < 5; i++) { std::memset(&crec[i], 0, sizeof(crec[i])); gs.chainRec[i] = &crec[i]; }
    std::memset(&cfg, 0, sizeof(cfg));
    gs.chainCfg = &cfg;
    gs.gameSpAnim = 0x80;
    gs.chainscoreMode = 0;
    gs.chainscorePhase = 0;
    gs.chainIdx = 0;
    gs.chainLastIdx = 0;
    gs.chainPending = 0;
    gs.chainPMMode = 0;
    gs.chainCount = 0;
  };

  // ── 1. mode 2 phase 0: alpha memset + digit layout for score 5 ───────────
  {
    resetC();
    gs.chainscoreMode = 2;
    gs.chainscorePhase = 0;
    gs.chainCell[0] = 5;  // score cell (chain 0: &chainscore[0+2])
    procChainScore();
    CHECK(gs.chainAlphaTbl[0] == 8, "phase 0 alpha memset, then the tail's fade +8");
    CHECK(rec[0].g32(0x20) == 0x18, "ones cell 0x18");
    CHECK(rec[0].g32(0x28) == 5 * 0x18, "ones digit 5");
    CHECK(rec[1].g32(0x20) == 0, "tens hidden (d == 0)");
    CHECK(rec[2].g32(0x20) == 0, "hundreds hidden");
    CHECK(rec[3].g32(0x20) == 0x50, "bonus width 0x50 (score != 1)");
    for (int k = 0; k < 5; k++)
      CHECK(rec[4 + k].g32(0x5c) == 0x3000 && rec[4 + k].g32(0x60) == 0x3000,
            "phase 0 chain rec 0x3000 scale");
    CHECK(cfg.curX == 580.0f && cfg.curY == 160.0f && cfg.tgtX == 0x17c && cfg.tgtY == 0xa0 && cfg.done == 0,
          "the attach group A's move: from (580, 160) to (0x17c, 0xa0) (0x44110000 at 0x1cd764)");
    CHECK(gs.chainscorePhase == 1, "phase 0 init, then the common tail: phase++ (Ghidra case 2 falls through to LAB_001cd772)");
  }

  // ── 2. mode 2 phase 0, score 234: tens shown, hundreds hidden ────────────
  {
    resetC();
    gs.chainscoreMode = 2;
    gs.chainCell[0] = 234;
    procChainScore();
    CHECK(rec[2].g32(0x20) == 0x18 && rec[2].g32(0x28) == 2 * 0x18,
          "hundreds shown (h = 2)");
  }

  // ── 2b. the points digits (cell idx+0x18): a zero quotient hides that digit and every digit above it ──
  {
    const struct { int a; int shown; } cases[] = {{5, 1}, {10, 2}, {100, 3}, {1234, 4}, {12345, 5}};
    for (const auto& c : cases) {
      resetC();
      gs.chainscoreMode = 2;
      gs.chainCell[0] = 3;
      gs.chainCell[0x18] = c.a;
      for (int k = 0; k < 5; k++) rec[4 + k].s32(0x20, 0x28);
      procChainScore();
      int shown = 0;
      for (int k = 0; k < 5; k++) if (rec[4 + k].g32(0x20) == 0x28) ++shown;
      char msg[64];
      std::snprintf(msg, sizeof(msg), "points %d shows %d digit(s)", c.a, c.shown);
      CHECK(shown == c.shown, msg);
      CHECK(rec[4].g32(0x28) == (c.a % 10) * 0x28, "the ones digit");
    }
    resetC();
    gs.chainscoreMode = 2;
    gs.chainCell[0] = 3;
    gs.chainCell[0x18] = 10;
    for (int k = 0; k < 5; k++) rec[4 + k].s32(0x20, 0x28);
    procChainScore();
    CHECK(rec[5].g32(0x28) == 1 * 0x28 && rec[6].g32(0x20) == 0, "10: the tens digit is 1, the hundreds digit is hidden");
  }

  // ── 3. mode 2 phase 0, score 1: bonus width 0x44 ─────────────────────────
  {
    resetC();
    gs.chainscoreMode = 2;
    gs.chainCell[0] = 1;
    procChainScore();
    CHECK(rec[3].g32(0x20) == 0x44, "bonus width 0x44 (score == 1)");
  }

  // ── 4. phase 0x10 carry: next chain armed ────────────────────────────────
  {
    resetC();
    gs.chainscoreMode = 2;
    gs.chainscorePhase = 0x10;
    gs.chainIdx = 2;
    gs.chainCell[2] = 100;   // score of chain 2  (cell[word idx+2] = cell[2])
    gs.chainCell[3] = 7;     // (&chainscore)[2+3] = the next chain's arm
    gs.chainCell[2 + 0x18] = 30;  // (&chainscore)[2+0x1a] arrival count
    procChainScore();
    CHECK(gs.chainLastIdx == 2, "carry: lastIdx = 2");
    CHECK(gs.chainIdx == 3, "carry: idx = 3");
    CHECK(gs.chainCell[2 + 0x19] == 30, "carry: [i+0x1b] += [i+0x1a]");
    CHECK(gs.chainscorePhase == 0, "carry: phase -1 then +1 in-frame");
  }

  // ── 5. phase 0x10 carry-fail: SePlay tier + idx advance ──────────────────
  {
    resetC();
    gs.chainscoreMode = 2;
    gs.chainscorePhase = 0x10;
    gs.chainIdx = 2;
    gs.chainCell[2] = 100;
    gs.chainCell[3] = 0;  // next chain disarmed
    procChainScore();
    CHECK(gs.chainLastIdx == 2, "carry-fail: lastIdx = 2");
    CHECK(gs.chainIdx == 3, "carry-fail: idx advanced");
    CHECK(gs.chainscorePhase == 0x11, "carry-fail: phase 0x10 then +1");
  }

  {
    resetC();
    gs.chainscoreMode = 2;
    gs.chainscorePhase = 0x10;
    gs.chainIdx = 0x17;
    gs.chainCell[0x17 + 1] = 0;
    procChainScore();
    CHECK(gs.chainIdx == 0x17, "idx clamped 0x17");
  }

  // ── 7. milestones: se codes per threshold on cell[lastIdx+0x18] ──────────
  {
    const struct { int phase; int count; int se; } tbl[] = {
        {0x1e, 10000, 0xb1}, {0x28, 1000, 0xdb}, {0x32, 100, 0x105},
        {0x3c, 10, 0x12f}, {0x46, 0, 0x159}};
    for (const auto& m : tbl) {
      resetC();
      gs.chainscoreMode = 2;
      gs.chainscorePhase = m.phase;
      gs.chainLastIdx = 1;
      gs.chainCell[1 + 0x18] = m.count;  // cell[lastIdx+0x18]
      procChainScore();
      char msg[64];
      std::snprintf(msg, sizeof(msg), "milestone 0x%x -> se 0x%x", m.phase, m.se);
      CHECK(gs.chainSeCode == m.se, msg);
      CHECK(gs.chainPMMode == 2, "milestone then tail pMode 2 (count 0)");
    }
  }

  // ── 8. phase > 0x5a: finish (pMode 1, mode 3, phase 0) ───────────────────
  {
    resetC();
    gs.chainscoreMode = 2;
    gs.chainscorePhase = 0x5b;
    procChainScore();
    CHECK(gs.chainPMMode == 2, "finish then tail pMode 2 (count 0)");
    CHECK(gs.chainscorePhase == 0, "finish phase 0");
  }

  // ── 9. mode 4: fade decay + exit to mode 1 ───────────────────────────────
  {
    resetC();
    gs.chainscoreMode = 4;
    for (int i = 0; i < 25; i++) gs.chainAlphaTbl[i] = 0x14;
    procChainScore();
    CHECK(gs.chainAlphaTbl[0] == 0xc, "mode 4 fade -= 8");
    CHECK(gs.chainAlphaTbl[24] == 0xc, "mode 4 fades all 25 cells");
    for (int f = 0; f < 0x14; f++) procChainScore();
    // 0x15 frames to exceed 0x14
    // 0x15 calls total: the phase-0x15 frame exceeds 0x14 and resets
    CHECK(gs.chainCell[0] == 0 && gs.chainCell[23] == 0, "cells memset");
    CHECK(gs.chainIdx == 0 && gs.chainscorePhase == 0, "idx/phase reset");
  }

  // ── 10. mode 3: phase++ > 0x3c -> mode 4; pending -> mode 2 ──────────────
  {
    resetC();
    gs.chainscoreMode = 3;
    gs.chainscorePhase = 0x3c;
    procChainScore();
    CHECK(gs.chainscoreMode == 4, "mode 3 -> 4 after 0x3c");
    resetC();
    gs.chainscoreMode = 3;
    gs.chainscorePhase = 0x10;
    gs.chainPending = 1;
    procChainScore();
    CHECK(gs.chainscoreMode == 2 && gs.chainscorePhase == 0, "pending -> mode 2");
  }

  // ── 11. epilogue: alpha writes + the 4..8 shade partners ─────────────────
  {
    resetC();
    gs.chainscoreMode = 2;
    gs.chainscorePhase = 0x11;  // fade-only phase (no milestone)
    for (int i = 0; i < 25; i++) gs.chainAlphaTbl[i] = 0x80;
    procChainScore();
    // alpha = round128(0x80 * 0x80) = 0x80 (fade +8 then clamp 0x80)
    for (int i = 0; i < 24; i++) {
      const int want = 0x80 << 24;
      CHECK(rec[i].g32(0x30) == want, "ep even word alpha|rgb");
    }
  }

  // ── 11b. the epilogue partner mapping (distinct alphas, valid groups) ──
  // The ORIG (Ghidra 0x1cd070) shades chainSprite[i-3] for records i in
  // [4,8] (piVar9[-8] = *(0x6d47a0 + 4i); chainSprite[0] = master
  // @0x6d47ac, chainRecPtr[0] @0x6d47c4) plus the master fade
  // (shadeAlpha(chainSprite[0], tbl[3] after the +8 bump, 1)). A zeroed
  // group can't observe the shade (count=0 early-out), so each sprite gets
  // a valid group (count=1, rec[0]=clone); ramp=1 with n=1 halves the
  // alpha (exact for even values). Phase 2 = fade-only with NO k-loop
  // (k = phase-0x1e+4n is negative for every n, unsigned >= 0x10), so the
  // only shadeAlpha calls are the master fade + the 5 epilogue partners.
  {
    resetC();
    gs.chainscoreMode = 2;
    gs.chainscorePhase = 2;
    for (int i = 0; i < 6; i++) {
      grp[i].zero();
      clone[i].zero();
      grp[i].s32(offsetof(shade_detail::Group, count), 1);    // Group::count = 1 (+0x140 on 64-bit, +0xdc on the 32-bit original)
      grp[i].sPtr(offsetof(shade_detail::Group, rec), clone[i].b);    // Group::rec[0] -> the clone (+0x80 / +0x7c)
      gs.chainSprite[i] = grp[i].b;
    }
    for (int i = 0; i < 25; i++) gs.chainAlphaTbl[i] = 0x10;
    gs.chainAlphaTbl[3] = 0x40;  // master: +8 bump -> 0x48
    gs.chainAlphaTbl[4] = 0x50;  // rec 4  -> partner chainSprite[1]
    gs.chainAlphaTbl[5] = 0x58;  // rec 5  -> partner chainSprite[2]
    gs.chainAlphaTbl[6] = 0x60;  // rec 6  -> partner chainSprite[3]
    gs.chainAlphaTbl[7] = 0x68;  // rec 7  -> partner chainSprite[4]
    gs.chainAlphaTbl[8] = 0x70;  // rec 8  -> partner chainSprite[5]
    procChainScore();
    // master fade: alpha = (0x48*0x80)>>7 = 0x48, ramp n=1 -> 0x24
    CHECK(clone[0].g32(0x30) == 0x24 << 24, "master chainSprite[0] fade shade");
    CHECK(clone[1].g32(0x30) == 0x28 << 24, "rec 4 partner chainSprite[1]");
    CHECK(clone[2].g32(0x30) == 0x2c << 24, "rec 5 partner chainSprite[2]");
    CHECK(clone[3].g32(0x30) == 0x30 << 24, "rec 6 partner chainSprite[3]");
    CHECK(clone[4].g32(0x30) == 0x34 << 24, "rec 7 partner chainSprite[4]");
    CHECK(clone[5].g32(0x30) == 0x38 << 24, "rec 8 partner chainSprite[5]");
    // the record even words: alpha_i << 24 (RGB preserved from zero)
    CHECK(rec[0].g32(0x30) == 0x18 << 24, "rec 0 alpha (0x10 fade-bumped)");
    CHECK(rec[3].g32(0x30) == 0x48 << 24, "rec 3 alpha (0x40 fade-bumped)");
    CHECK(rec[4].g32(0x30) == 0x50 << 24, "rec 4 alpha");
    CHECK(rec[8].g32(0x30) == 0x70 << 24, "rec 8 alpha");
    CHECK(rec[9].g32(0x30) == 0x10 << 24, "rec 9 alpha (no bump)");
    // the odd words are identity round-trips in the ORIG (never written)
    CHECK(rec[1].g32(0x34) == 0, "rec 1 odd word untouched");
    CHECK(rec[1].g32(0x4c) == 0, "rec 1 has no shade partner");
  }

  // ── 12. particle spawn + live decay ──────────────────────────────────────
  {
    resetC();
    gs.chainscoreMode = 2;
    gs.chainscorePhase = 0x11;  // fade-only (no milestone side effects)
    gs.chainPMMode = 0;
    gs.chainCount = 2;
    gs.chainSeCode = 0x12f;
    gs.chainAngStep = 0xdc;
    std::srand(7);
    procChainScore();
    CHECK(gs.chainPMMode == 1, "spawn -> pMode 1");
    for (int k = 0; k < 2; k++) {
      int* prec = static_cast<int*>(gs.chainRecPtr[9 + k]);
      CHECK(prec[0x18 / 4] != 0, "spawn rec +0x18 se code landed");
      // The ORIG's spawn block falls through to the live loop in the SAME
      // call (pMode 1 + count >= 1), and the live loop's first step adds
      // floatToInt(sin(angle)*vel) to rec+0x18/+0x1c — the fields the spawn
      // just wrote are position-shifted immediately. The shift = the libm
      // sin/cos = platform-dependent (the x86/armhf agree; the macOS libm
      // drifts a few units). Tolerate the small shift on __APPLE__.
#ifdef __APPLE__
      const bool angOk = prec[0x1c / 4] >= 0xdc - 64 &&
                         prec[0x1c / 4] <= 0xdc + 64;
#else
      const bool angOk = prec[0x1c / 4] == 0xdc;
#endif
      CHECK(angOk, "spawn rec +0x1c angle step (the live-loop shifted)");
      CHECK(gs.chainAlphaTbl[9 + k] == 0x76, "spawn 0x80 then live -10");
    }
    // live: alpha 0x80 - 10 = 0x76 per frame; 13 frames to floor at 0
    // (0x80 = 128; 128/10 = 12 full decrements + the 8 remainder)
    for (int f = 0; f < 20; f++) procChainScore();
    CHECK(gs.chainAlphaTbl[9] == 0 && gs.chainAlphaTbl[10] == 0, "live decay floor");
    CHECK(gs.chainPMMode == 2, "all dead -> pMode 2");
  }

  // ── 12b. the digits' spawn (Ghidra 0x1cd7a0): at k == 0 digit n starts at move_x[n] + tbl_x[n] and eases to tbl_x[n]; the scale lands on the digit's SPRITE
  //    record (chainRecPtr[4 + n]), not on the move ──
  {
    resetC();
    gs.chainscoreMode = 2;
    gs.chainscorePhase = 0x1a;     // n = 1: k = 0x1a - 0x1e + 4 = 0
    gs.chainPMMode = 2;
    std::srand(5);
    procChainScore();
    CHECK(crec[1].curX == -200.0f + 0x40 && crec[1].tgtX == 0x40 && crec[1].tgtY == 0 && crec[1].done == 0,
          "digit 1 spawns at move_x[1] + tbl_x[1] and eases to tbl_x[1]");
    // getRandom (0x1b1ca9) is sign-weighted: curY = getRandom(200) + tbl_y[1] (0) is in (-200, 200)
    CHECK(crec[1].curY > -200.0f && crec[1].curY < 200.0f, "digit 1 starts at getRandom(200) + tbl_y");
    CHECK(rec[5].g32(0x5c) == 0x18 * 0x200 && rec[5].g32(0x60) == 0x18 * 0x200, "the digit's sprite scale (0x18 - k) * 0x200 at k == 0");
    CHECK(rec[6].g32(0x5c) == (0x18 - 4) * 0x200, "digit 2 at k == 4");
    CHECK(crec[0].curX == 0.0f && crec[2].curX == 0.0f, "the other digits are not spawned yet (k != 0)");
    gs.chainscorePhase = 0x1e;     // n = 0: k = 0
    procChainScore();
    CHECK(crec[0].curX == -300.0f + 0x69 && crec[0].tgtX == 0x69, "digit 0 spawns at move_x[0] + tbl_x[0]");
    gs.chainscorePhase = 0x12;     // n = 3: k = 0x12 - 0x1e + 12 = 0
    procChainScore();
    CHECK(crec[3].curX == 600.0f - 0x12 && crec[3].tgtX == -0x12, "digit 3 spawns at move_x[3] + tbl_x[3]");
  }

  // ── 12c. setChainScore's sprite half (Ghidra 0x1cc998): the five tier colours over the caption / digit records, 0xeaeaea over the particles ──
  {
    const struct { int rank; uint32_t col; } tiers[] = {{3, 0x4d616b}, {10, 0x397561}, {25, 0x6b614d}, {35, 0x9a9a9a}, {40, 0x70ecbb}};
    for (const auto& t : tiers) {
      resetC();
      for (int i = 0; i < 25; i++) { rec[i].s32(0x30, 0x80808080); rec[i].s32(0x34, 0x1234); rec[i].s32(0x48, 0x40404040); }
      setChainScore(t.rank, 50);
      char msg[64];
      std::snprintf(msg, sizeof(msg), "rank %d tints the caption with 0x%06x", t.rank, t.col);
      CHECK(static_cast<uint32_t>(rec[0].g32(0x30)) == (0x80000000u | t.col) && static_cast<uint32_t>(rec[8].g32(0x48)) == (0x40000000u | t.col), msg);
      CHECK(rec[0].g32(0x34) == 0, "the odd colour word is cleared");
      CHECK(static_cast<uint32_t>(rec[9].g32(0x30)) == (0x80000000u | 0xeaeaea) && static_cast<uint32_t>(rec[24].g32(0x48)) == (0x40000000u | 0xeaeaea),
            "the particles take 0xeaeaea");
    }
  }

  // ── 13. the full burst: a rank of 10 or more spawns 16 particles (0x6d4700 = 0x10), the last one on record pointer 24 and on pAngle / pVel 15 ──
  {
    resetC();
    gs.chainscoreMode = 2;
    gs.chainscorePhase = 0x11;
    gs.chainPMMode = 0;
    gs.chainCount = 0x10;
    gs.chainSeCode = 0x159;
    gs.chainAngStep = 0xdc;
    std::srand(11);
    procChainScore();
    CHECK(gs.chainPMMode == 1, "burst: spawn -> pMode 1");
    int* last = static_cast<int*>(gs.chainRecPtr[9 + 15]);
    CHECK(last == reinterpret_cast<int*>(rec[24].b), "burst: the 16th particle record is pointer 24");
    CHECK(last[0x60 / 4] != 0, "burst: the 16th particle got its scale");
    CHECK(gs.chainAlphaTbl[9 + 15] == 0x76, "burst: the 16th particle alpha");
    CHECK(gs.chainCfg == &cfg, "burst: the cfg pointer behind the velocity array is intact");
    for (int f = 0; f < 20; f++) procChainScore();
    CHECK(gs.chainPMMode == 2, "burst: all dead -> pMode 2");
    CHECK(gs.chainCfg == &cfg, "burst: the cfg pointer survives the decay");
  }

  std::printf(failures ? "chainscore_test: %d FAIL\n" : "chainscore_test: all PASS\n",
              failures);
  return failures ? 1 : 0;
}
