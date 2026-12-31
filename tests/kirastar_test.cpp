// Locks the procKiraStar (0x1d7c08) port against the disassembly.
// The exact-stop ★ sparkle particle driver: 2 struct-of-arrays instances
// (B0 = 0x6d508c, B1 = 0x6d5290, stride 0x204, end literal *(0x1d7dd8) =
// 0x6d54f4 → exactly 2 iterations). Per instance:
//   - modes 2/3: unless GameCondition PAUSE (0x2 — the 001d7d08 lsls #0x1e
//     bmi sign test lands bit 1) is set, per slot
//     i < 24 with sprite non-null and spawned == 0:
//     range = (spawnGate < maxno[kind]/2) ? 8 : 0x20 (C truncating /2);
//     getRand(range) == 0 → sp+0x18 = getRandom(spreadX) + originX (X first),
//     sp+0x1c = getRandom(spreadY) + originY, fx/fy = (float)int (exact
//     vcvt), sp+0x5c = sp+0x60 = size[kind], alpha = 0x80, spawned = 1.
//     Then __drawstar(B) (result ignored), then: only when durationLimit
//     >= 0 is durationCnt incremented; limit <= cnt → mode 4.
//   - mode 4: __drawstar(B) == 0 → mode 1.
//   - modes 0/1/>4: epilogue only.
//   - Epilogue (ALL modes, both instances, 24 slots): null sprites skipped;
//     alpha byte = round128A(alpha[i] * gameSpAnim) with the TRUNCATING form
//     (prod<0 ? prod+0x7f : prod)>>7 ≡ prod/128 — single-level, no second
//     multiplier, no table; a<<24 onto +0x30/+0x38/+0x40/+0x48, odd words
//     +0x34/+0x3c/+0x44/+0x4c verbatim.
// The shared tables are the ELF's (graphics/kira_star.h: size[6] 0x429ee8 = 6000 6000 4096 4096 4096 8000, maxno[6] 0x429fa8 = 16 16 8 8 8 24); __drawstar
// (0x1d7748) is real, so the frame a star spawns in it is also aged once: spawned 1 -> 2, alpha[i] = (15 - 1) * 8 = 112, its position moves 5 % of the
// way to the origin (x += (x - originX) * 0.05f in float, truncated back), scale = size - size * 2 / 16.
// RNG contract (repo stubs): getRand(n) consumes ONE rand(); getRandom(n)
// consumes TWO (q = rand()%n, then negated iff rand()%0x14 > 10), X before Y.
// The tests script std::rand() sequences via seeds and predict the spawn
// independently — the expected values below are computed from raw rand()
// calls, not from the port's helpers.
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

// A star sprite record: position fields +0x18/+0x1c, scale +0x5c/+0x60, the
// 4 quad-vertex colour words +0x30..+0x4c.
struct StarRec {
  uint8_t b[0x70];
  int  g32(size_t o) const { return *(const int32_t*)(b + o); }
  void s32(size_t o, int32_t v) { *(int32_t*)(b + o) = v; }
  void zero() { std::memset(b, 0, sizeof(b)); }
};

static int expCol(int32_t orig, int alphaByte) {
  return (orig & 0xffffff) | ((alphaByte & 0xff) << 24);
}
static int r128(int p) { int r = p; if (r < 0) r += 0x7f; return r >> 7; }

// ── RNG scripting ───────────────────────────────────────────────────────────
// First find a seed whose 5-rand spawn sequence (getRand(8)==0, then two
// getRandom calls) spawns slot 0 with BOTH coordinates negated — locking the
// getRandom sign path — and remember the expected values.
struct SpawnScript { unsigned seed; int x, y; int next6; };
static SpawnScript findNegSpawnSeed() {
  for (unsigned s = 1; ; s++) {
    std::srand(s);
    if (std::rand() % 8 != 0) continue;          // getRand(8) must be 0
    (void)(std::rand() % 20);
    if (std::rand() % 20 <= 10) continue;        // want negation
    (void)(std::rand() % 30);
    if (std::rand() % 20 <= 10) continue;        // want negation
    return {s, 0, 0, std::rand()};               // x/y filled by caller
  }
}

static GameState* gs;

// The ELF's maxno / size tables (kira_star.h), for the expectations.
static const int kMaxno[6] = {16, 16, 8, 8, 8, 24};
static const int kSize[6] = {6000, 6000, 4096, 4096, 4096, 8000};
// __drawstar's first step of a star spawned at integer position v around origin: (int)((float)v + (float)(v - origin) * 0.05f)
static int creep(int v, int origin) {
  const float step = static_cast<float>(v - origin) * 0.05f;
  const float f = static_cast<float>(v) + step;
  return static_cast<int>(f);
}
static float creepF(int v, int origin) {
  const float step = static_cast<float>(v - origin) * 0.05f;
  return static_cast<float>(v) + step;
}

int main() {
  static StarRec recs[2][24];
  static GameState st;

  auto resetG = [&]() {
    std::memset(&st, 0, sizeof(st));
    nativeGameSession() = &st;
    gs = &st;
    for (int inst = 0; inst < 2; inst++)
      for (int i = 0; i < 24; i++) {
        recs[inst][i].zero();
        st.kiraStarInst[inst].sprite[i] = nullptr;
      }
    st.gameSpAnim = 0x80;
    st.gameCondition = 0;
  };
  auto bind = [&](int inst, int i, StarRec* r) {
    st.kiraStarInst[inst].sprite[i] = r ? r->b : nullptr;
    if (r) r->s32(0x30, 0x11223344 + i);
    if (r) r->s32(0x38, 0x22334455 + i);
    if (r) r->s32(0x40, 0x33445566 + i);
    if (r) r->s32(0x48, 0x44556677 + i);
    if (r) { r->s32(0x34, 0x11223345 + i); r->s32(0x3c, 0x22334456 + i);
             r->s32(0x44, 0x33445567 + i); r->s32(0x4c, 0x44556678 + i); }
  };

  // ── 1. modes 0/1: epilogue only; no RNG consumed ─────────────────────────
  {
    resetG();
    st.kiraStarInst[0].mode = 0;
    st.kiraStarInst[0].alpha[0] = 0x40;
    bind(0, 0, &recs[0][0]);
    std::srand(12345);
    int first = std::rand();
    std::srand(12345);
    procKiraStar();
    CHECK(std::rand() == first, "mode 0 consumes no rand");
    CHECK(recs[0][0].g32(0x30) == expCol(0x11223344, r128(0x40 * 0x80)),
          "mode 0 epilogue alpha applied");
    CHECK(st.kiraStarInst[0].spawned[0] == 0, "mode 0 no spawn");
  }
  {
    resetG();
    st.kiraStarInst[0].mode = 1;
    st.kiraStarInst[0].alpha[0] = 0x40;
    bind(0, 0, &recs[0][0]);
    std::srand(12345);
    int first = std::rand();
    std::srand(12345);
    procKiraStar();
    CHECK(std::rand() == first, "mode 1 consumes no rand");
    CHECK(recs[0][0].g32(0x30) == expCol(0x11223344, r128(0x40 * 0x80)),
          "mode 1 epilogue alpha applied");
  }
  // ── 2. mode 4: __drawstar()==0 → mode 1; epilogue still runs ─────────────
  // (No sprites bound → no live particles, so this holds for the real
  // __drawstar port too, not just the current 0-returning stub.)
  {
    resetG();
    st.kiraStarInst[0].mode = 4;
    st.kiraStarInst[0].alpha[0] = 0x40;
    bind(0, 0, &recs[0][0]);
    procKiraStar();
    CHECK(st.kiraStarInst[0].mode == 1, "mode 4 + drawstar 0 -> mode 1");
    CHECK(recs[0][0].g32(0x30) == expCol(0x11223344, r128(0x40 * 0x80)),
          "mode 4 frame still runs the epilogue");
  }
  // ── 3. spawn gate: spawnGate < maxno[kind]/2 -> getRand(8), else getRand(0x20) ──
  // kind 2: maxno 8 -> 4. Seed with first rand r where r%32 == 8:
  // r%8 == 0 (spawns under range 8) but r%0x20 != 0 (no spawn under 0x20).
  {
    unsigned seed = 1;
    for (;; seed++) { std::srand(seed); int r = std::rand();
      if (r % 32 == 8) break; }                 // 8 % 8 == 0, 8 % 32 == 8
    // gate 3 < 4 → getRand(8) → spawn (and __drawstar ages the new star once: 1 -> 2)
    resetG();
    st.kiraStarInst[0].mode = 3;
    st.kiraStarInst[0].spawnGate = 3;
    st.kiraStarInst[0].kind = 2;                // maxno 8 → /2 = 4
    st.kiraStarInst[0].durationLimit = -1;
    bind(0, 0, &recs[0][0]);
    std::srand(seed);
    procKiraStar();
    CHECK(st.kiraStarInst[0].spawned[0] == 2,
          "gate 3 < maxno 8/2=4 -> getRand(8) -> spawn (aged once by __drawstar)");
    // gate 4, 4 < 4 false → getRand(0x20) → no spawn (same rand value)
    resetG();
    st.kiraStarInst[0].mode = 3;
    st.kiraStarInst[0].spawnGate = 4;
    st.kiraStarInst[0].kind = 2;
    bind(0, 0, &recs[0][0]);
    std::srand(seed);
    procKiraStar();
    CHECK(st.kiraStarInst[0].spawned[0] == 0,
          "gate 4 not < 4 -> getRand(0x20) -> no spawn");
    CHECK(recs[0][0].g32(0x18) == 0 && recs[0][0].g32(0x1c) == 0,
          "no spawn: position/scale fields untouched");
    CHECK(recs[0][0].g32(0x30) == expCol(0x11223344, 0),
          "no spawn: epilogue still ran with alpha[i]=0 (alpha byte → 0)");
  }
  // ── 4. spawn side effects, full RNG script, negation path ────────────────
  {
    SpawnScript sc = findNegSpawnSeed();
    resetG();
    KiraStar& B = st.kiraStarInst[0];
    B.mode = 3; B.kind = 1; B.spawnGate = 0;    // 0 < 16/2 → range 8
    B.durationLimit = -1;
    B.originX = 100; B.originY = 200;
    B.spreadX = 20; B.spreadY = 30;
    bind(0, 0, &recs[0][0]);
    std::srand(sc.seed);
    procKiraStar();
    // Independent replay of the expected sequence:
    std::srand(sc.seed);
    (void)std::rand();                           // getRand(8) == 0
    int q1 = std::rand() % 20; bool n1 = (std::rand() % 20) > 10;
    int ex = (n1 ? -q1 : q1) + 100;
    int q2 = std::rand() % 30; bool n2 = (std::rand() % 20) > 10;
    int ey = (n2 ? -q2 : q2) + 200;
    CHECK(n1 && n2, "script: both getRandom calls negated");
    // The spawn frame is also __drawstar's first aged frame (spawned 1 -> 2): the position creeps 5 % toward the origin.
    CHECK(recs[0][0].g32(0x18) == creep(ex, 100), "sp+0x18 = (int)(spawn x + (x - originX) * 0.05f)");
    CHECK(recs[0][0].g32(0x1c) == creep(ey, 200), "sp+0x1c = (int)(spawn y + (y - originY) * 0.05f)");
    float fx = creepF(ex, 100), fy = creepF(ey, 200);
    CHECK(std::memcmp(&B.fx[0], &fx, 4) == 0, "fx[0] = (float)spawn x + creep, exact");
    CHECK(std::memcmp(&B.fy[0], &fy, 4) == 0, "fy[0] = (float)spawn y + creep, exact");
    CHECK(recs[0][0].g32(0x5c) == kSize[1] - (kSize[1] * 2) / 16, "sp+0x5c = size[kind] - size * 2 / 16 after the first age");
    CHECK(recs[0][0].g32(0x60) == recs[0][0].g32(0x5c), "sp+0x60 = sp+0x5c");
    CHECK(B.alpha[0] == (15 - 1) * 8, "alpha[i] = 0x80 on spawn, then (15 - 1) * 8 by __drawstar");
    CHECK(B.spawned[0] == 2, "spawned[i] = 1 on spawn, 2 after __drawstar");
    CHECK(std::rand() == sc.next6,
          "exactly 5 rands consumed (1 + 2 + 2); slots 1..23 skipped "
          "without RNG");
  }
  // ── 5. duration: ++counter BEFORE compare; limit < 0 never increments ────
  {
    resetG();
    KiraStar& B = st.kiraStarInst[0];
    B.mode = 3; B.durationLimit = 2; B.durationCnt = 0;
    procKiraStar();
    CHECK(B.durationCnt == 1 && B.mode == 3, "limit 2, cnt 0->1: stays 3");
    procKiraStar();
    CHECK(B.durationCnt == 2 && B.mode == 4, "limit 2 <= ++cnt: mode 4");
    procKiraStar();
    CHECK(B.mode == 1, "mode 4 drains to 1 (no live particles)");
  }
  {
    resetG();
    KiraStar& B = st.kiraStarInst[0];
    B.mode = 3; B.durationLimit = -3; B.durationCnt = 0;
    procKiraStar();
    CHECK(B.mode == 3 && B.durationCnt == 0,
          "limit < 0: no transition AND counter not incremented "
          "(short-circuit 001d7dae)");
  }
  // ── 6. pause (GameCondition bit30): skip spawn loop + drawstar + duration,
  //      epilogue still runs ────────────────────────────────────────────────
  {
    resetG();
    KiraStar& B = st.kiraStarInst[0];
    B.mode = 3; B.durationLimit = 0; B.durationCnt = 0;
    B.spawnGate = 0; B.kind = 0;                 // would spawn if active
    bind(0, 0, &recs[0][0]);
    B.alpha[0] = 0x40;
    st.gameCondition = GameCond::PAUSE;  // 0x2 (lsls #0x1e bmi = bit 1)
    std::srand(777);
    int first = std::rand();
    std::srand(777);
    procKiraStar();
    CHECK(std::rand() == first, "paused: spawn loop skipped (no rand)");
    CHECK(B.mode == 3 && B.durationCnt == 0,
          "paused: __drawstar + duration skipped");
    CHECK(B.spawned[0] == 0, "paused: no spawn");
    CHECK(recs[0][0].g32(0x30) == expCol(0x11223344, r128(0x40 * 0x80)),
          "paused: epilogue still applies alpha");
  }
  // ── 7. epilogue math: truncating single-level round, odd words verbatim ──
  {
    resetG();
    KiraStar& B = st.kiraStarInst[0];
    B.mode = 1;
    B.alpha[0] = 0x40;                            // 0x40*0x40 = 0x1000 → 0x20
    B.alpha[1] = 0x21;                            // 0x21*0x41 = 2145 → 16 trunc
    st.gameSpAnim = 0x40;                         // master for this check
    bind(0, 0, &recs[0][0]);
    bind(0, 1, &recs[0][1]);
    procKiraStar();
    CHECK(recs[0][0].g32(0x30) == expCol(0x11223344, 0x20),
          "epilogue a = 0x20");
    CHECK(recs[0][0].g32(0x48) == expCol(0x44556677, 0x20),
          "epilogue +0x48 a = 0x20");
    CHECK(recs[0][0].g32(0x34) == 0x11223345, "odd word +0x34 verbatim");
    CHECK(recs[0][0].g32(0x3c) == 0x22334456, "odd word +0x3c verbatim");
    CHECK(recs[0][0].g32(0x44) == 0x33445567, "odd word +0x44 verbatim");
    CHECK(recs[0][0].g32(0x4c) == 0x44556678, "odd word +0x4c verbatim");
    // Truncation lock: alpha 0x21 * master 0x40 = 2112; 2112/128 = 16
    // (the (x+0x7f)>>7 rounding form would give 17).
    CHECK(recs[0][1].g32(0x30) == expCol(0x11223345, 16),
          "2112/128 trunc = 16 (round128 form would give 17)");
  }
  // ── 8. null sprites skipped in the epilogue ──────────────────────────────
  {
    resetG();
    KiraStar& B = st.kiraStarInst[0];
    B.mode = 1; B.alpha[0] = 0x40;
    // slot 0 sprite stays null → no crash, no write target
    procKiraStar();
    CHECK(true, "null sprites skipped (cmp r6,#0 @001d7c68)");
  }
  // ── 9. two instances: independent state, B0 processed first ──────────────
  {
    SpawnScript sc = findNegSpawnSeed();
    resetG();
    KiraStar& B0 = st.kiraStarInst[0];
    KiraStar& B1 = st.kiraStarInst[1];
    B0.mode = 3; B0.kind = 1; B0.spawnGate = 0;
    B0.durationLimit = -1;                       // keep mode 3 after spawn
    B0.originX = 100; B0.spreadX = 20; B0.originY = 200; B0.spreadY = 30;
    bind(0, 0, &recs[0][0]);
    B1.mode = 4;                                  // drains this frame
    B1.alpha[0] = 0x40;
    bind(1, 0, &recs[1][0]);
    std::srand(sc.seed);
    procKiraStar();
    CHECK(B0.spawned[0] == 2, "instance 0 spawned (and aged once)");
    CHECK(B0.mode == 3, "instance 0 stays 3 (limit 0 …)");
    CHECK(B1.mode == 1, "instance 1 drained 4 -> 1");
    CHECK(recs[1][0].g32(0x30) == expCol(0x11223344, r128(0x40 * 0x80)),
          "instance 1 epilogue applied");
  }
  // Re-verify instance-0 spawn result independently (order: B0's RNG first).
  {
    SpawnScript sc = findNegSpawnSeed();
    resetG();
    KiraStar& B0 = st.kiraStarInst[0];
    KiraStar& B1 = st.kiraStarInst[1];
    B0.mode = 3; B0.kind = 1; B0.spawnGate = 0; B0.durationLimit = -1;
    B0.originX = 100; B0.spreadX = 20; B0.originY = 200; B0.spreadY = 30;
    bind(0, 0, &recs[0][0]);
    B1.mode = 1;                                  // consumes no rand
    bind(1, 0, &recs[1][0]);
    std::srand(sc.seed);
    procKiraStar();
    std::srand(sc.seed);
    (void)std::rand();
    int q1 = std::rand() % 20; bool n1 = (std::rand() % 20) > 10;
    int ex = (n1 ? -q1 : q1) + 100;
    CHECK(recs[0][0].g32(0x18) == creep(ex, 100),
          "B0 spawn used the FIRST rand values (instance order B0, B1)");
    CHECK(B1.spawned[0] == 0 && B1.mode == 1,
          "instance 1 untouched by instance 0's spawn");
  }
  // ── 10. modes > 4: straight to epilogue ──────────────────────────────────
  {
    resetG();
    KiraStar& B = st.kiraStarInst[0];
    B.mode = 5; B.alpha[0] = 0x40;
    bind(0, 0, &recs[0][0]);
    std::srand(42);
    int first = std::rand();
    std::srand(42);
    procKiraStar();
    CHECK(std::rand() == first, "mode 5: no RNG");
    CHECK(recs[0][0].g32(0x30) == expCol(0x11223344, r128(0x40 * 0x80)),
          "mode 5: epilogue only");
  }

  if (failures) { std::printf("procKiraStar: %d failures\n", failures); return 1; }
  std::printf("procKiraStar: all checks passed\n");
  return 0;
}
