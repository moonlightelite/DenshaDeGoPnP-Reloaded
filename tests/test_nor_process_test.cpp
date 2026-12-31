// Locks the testNorProcess (0x213255) port against the disassembly.
//
// testNorProcess (260 instr, entry 0x213254, body to 0x21357e + literal pool
// 0x213580-0x2135b7) is the "normal test" camera/look-at driver:
//   INIT (once): WgpEntry(-1,0,6) -> HwgpMain = *slot (32-bit word),
//     st.wgpAddr = slot; InitMainGame, BgInitWork, BgReadData, CdSyncRead,
//     BgSetData; the A->B->C lazy slot chk/reset cascade; the 5 seeds
//     (accDc=-0.5f, accE0=0.785f, ldef=25.0f, plusz=0, trno=0).
//   STEP (per frame): slot re-cascade; the inkey axis bytes Y/X/C/Z (0x7f/
//     0x7e/0x7c/0x7d) -> deltas with deadzone |byte-0x80|<=0x31 (else
//     fmaf(-byte, k, offset): k1=0.0001953125f/0.025f for Y and X/C,
//     k2=0.003125f/0.4f for Z); the denkey[0x2c] bit 2 (+0.25f) / bit 3
//     (-0.25f) plusz nudge (two separate RMWs); accDc+=s11, accE0+=s10,
//     ldef+=s12; rotateInfinity(&accDc), rotateInfinity(&accE0); the camera
//     (UnitMatrix -> RotX(plusz+accDc) into m2 -> RotY(accE0) into m1 ->
//     ApplyMatrix(vec, m1, stateVec); stateVec[2] is the ldef slot);
//     the __setbgcamerapos clone overwrites m2 row0 = {0,2,0} and m1 row0
//     = {datE4, datE8+2.0f, datEc}; the 0.45-lerp of pos[0..2]/lpos[0..2]
//     toward the two row-0s (fmaf(row - old, 0.45f, old)); the render tail
//     (HwgpMain read, WgpGetWin0, WinSetView(win,&pos,&lpos,0.0f), HwgpMain
//     read AGAIN, WgpGetWin0, WinAddPacketDBCommonInfo, BgRend,
//     ttDelayTask(1)).
//
// Exact contract locked per phase:
//   P0 init happy path (slots invalid): exact 6-call order + the 32-bit
//      HwgpMain claim + wgpAddr + the 5 exact seeds (bit-compared).
//   P1 init cascade: valid slots + chk!=0 -> chk+reset per slot, A,B,C.
//   P2 init cascade: chk==0 -> chk only, no reset.
//   P3 init null WgpEntry: no HwgpMain/wgpAddr write.
//   P4 step deadzone baseline: no chk/reset; rotInf order; stateVec[2]=ldef;
//      pos/lpos lerped toward the helper row-0 pair (bit-compared against an
//      independent recomputation); pos[3]/lpos[3] and stateVec[0..1]
//      UNTOUCHED; WinSetView(&pos,&lpos,0.0f) arguments; render tail order.
//   P5 Y delta + deadzone boundaries (0xB1/0xB2/0x4F/0x4E).
//   P6 X vs C priority + both-deadzone.
//   P7 Z delta + ldef slot.
//   P8 denkey bit 2 / bit 3 / both (two-RMW order) / none.
//   P9 distPtr + guard valid: chk/reset argument addresses (state base for
//      the helper, &distPtr for the dist check) + ordering.
//   P10 render tail negatives (null HwgpMain, unbound seams).
//   P11 null inkeyP/denkeyP fallback (deadzone).
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "graphics/test_nor_process.h"
using namespace dgf;
template <typename T, typename U> T bitcast(U v) {
  static_assert(sizeof(T) == sizeof(U), "bitcast size mismatch");
  T t;
  std::memcpy(&t, &v, sizeof t);
  return t;
}

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)
#define CHECKF(a, b, msg)                                                    \
  do {                                                                       \
    uint32_t _a = bitcast<uint32_t>(a);                                      \
    uint32_t _b = bitcast<uint32_t>(b);                                      \
    if (_a != _b) {                                                          \
      std::printf("FAIL %s: got 0x%08x want 0x%08x (%s:%d)\n", msg, _a, _b,  \
                  __FILE__, __LINE__);                                       \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// ── Operation log ────────────────────────────────────────────────────────────
enum {
  OP_WGPE,   // WgpEntry(a0,a1,a2)
  OP_IMG,    // InitMainGame
  OP_BIW,    // BgInitWork
  OP_BRD,    // BgReadData
  OP_CDS,    // CdSyncRead
  OP_BSD,    // BgSetData
  OP_CHK,    // chk(arg)
  OP_RST,    // reset(arg)
  OP_ROTI,   // rotateInfinity(arg)
  OP_WIN0,   // WgpGetWin0(arg=grp)
  OP_WSV,    // WinSetView(win) - eye/lookAt/roll in globals
  OP_WADB,   // WinAddPacketDBCommonInfo(win)
  OP_BR,     // BgRend
  OP_DELAY,  // ttDelayTask(n)
};
struct Op {
  int kind;
  int a0;
  int a1;
  intptr_t arg;
};
static Op g_ops[128];
static int g_opsN = 0;
static void logOp(int kind, int a0 = 0, int a1 = 0, intptr_t arg = 0) {
  if (g_opsN < 128) {
    g_ops[g_opsN].kind = kind;
    g_ops[g_opsN].a0 = a0;
    g_ops[g_opsN].a1 = a1;
    g_ops[g_opsN].arg = arg;
  }
  ++g_opsN;
}
static void resetLog() {
  g_opsN = 0;
}

// ── Fixtures ─────────────────────────────────────────────────────────────────
static TestNorState g_st;
static TestNorFloats g_fl;
static uint8_t g_inkey[0x80];
static uint8_t g_denkey[0x30];
static void* g_inkeyPtr = g_inkey;
static void* g_denkeyPtr = g_denkey;
static void* g_hwgpMain = nullptr;
static uint32_t g_wgpSlotWord = 0x12345678;  // the HwgpMain word in the slot
static void* g_wgpSlotRet = nullptr;         // what WgpEntry returns
static int g_chkRet = 1;                     // the slotChk return value
static void* g_win = (void*)0xC0FFEE;        // what WgpGetWin0 returns

// WinSetView argument capture.
static void* g_wsvWin = nullptr;
static float* g_wsvEye = nullptr;
static float* g_wsvLookAt = nullptr;
static float g_wsvRoll = 0.0f;

static void setInkey(int c, int z, int x, int y) {
  g_inkey[0x7c] = (uint8_t)c;
  g_inkey[0x7d] = (uint8_t)z;
  g_inkey[0x7e] = (uint8_t)x;
  g_inkey[0x7f] = (uint8_t)y;
}
static void setDenkey(int32_t dk) {
  std::memcpy(g_denkey + 0x2c, &dk, 4);
}

// Recording seams.
static void* f_wgpEntry(int i, int k, int n) {
  logOp(OP_WGPE, i, k);
  return g_wgpSlotRet;
}
static void f_img() { logOp(OP_IMG); }
static void f_biw() { logOp(OP_BIW); }
static void f_brd() { logOp(OP_BRD); }
static void f_cds() { logOp(OP_CDS); }
static void f_bsd() { logOp(OP_BSD); }
static int f_chk(void* p) {
  logOp(OP_CHK, 0, 0, (intptr_t)p);
  return g_chkRet;
}
static void f_rst(void* p) { logOp(OP_RST, 0, 0, (intptr_t)p); }
static void f_roti(float* p) { logOp(OP_ROTI, 0, 0, (intptr_t)p); }
static void* f_win0(void* grp) {
  logOp(OP_WIN0, 0, 0, (intptr_t)grp);
  return g_win;
}
static void f_wsv(void* win, float* eye, float* lookAt, float roll) {
  g_wsvWin = win;
  g_wsvEye = eye;
  g_wsvLookAt = lookAt;
  g_wsvRoll = roll;
  logOp(OP_WSV, 0, 0, (intptr_t)win);
}
static void f_wadb(void* win) { logOp(OP_WADB, 0, 0, (intptr_t)win); }
static void f_br() { logOp(OP_BR); }
static void f_delay(int n) { logOp(OP_DELAY, n); }

// The exact original float constants (the literal pool, bit-exact).
static const float K1 = test_nor_process_detail::fbits(0x394ccccdu);  // 0.0001953125f
static const float C025 = test_nor_process_detail::fbits(0x3ccccccdu);  // 0.025f
static const float K2 = test_nor_process_detail::fbits(0x3b4ccccdu);  // 0.003125f
static const float C40 = test_nor_process_detail::fbits(0x3ecccccdu);  // 0.4f
static const float C45 = test_nor_process_detail::fbits(0x3ee66666u);  // 0.45f

static void bindAll() {
  using namespace test_nor_process_detail;
  bindInitMainGame(f_img);
  bindBgInitWork(f_biw);
  bindBgReadData(f_brd);
  bindCdSyncRead(f_cds);
  bindBgSetData(f_bsd);
  bindWgpEntry(f_wgpEntry);
  bindSlotChk(f_chk);
  bindSlotReset(f_rst);
  bindRotateInfinity(f_roti);
  bindWgpGetWin0(f_win0);
  bindWinSetView(f_wsv);
  bindWinAddDb(f_wadb);
  bindBgRend(f_br);
  bindTtDelayTask(f_delay);
  p_state = &g_st;
  p_floats = &g_fl;
  p_hwgpMain = &g_hwgpMain;
  p_inkeyP = &g_inkeyPtr;
  p_denkeyP = &g_denkeyPtr;
}

// The "valid" slot values (bit 30 clear) and "invalid" (bit 30 set).
static constexpr uint32_t SLOT_OK = 0x00000041;
static constexpr uint32_t SLOT_BAD = 0x40000041;

// Independent recomputation of the expected step results.
// in: the pre-step accumulators/plusz + the dat values + pre pos/lpos.
// out: expected post-step accumulators + pos/lpos (0..2).
static void expectCamera(float plusz, float accDc, float accE0, float datE4,
                         float datE8, float datEc, const float pos[3],
                         const float lpos[3], float ep[3], float el[3]) {
  gfx::ALMatrix m1{}, m2{};
  gfx::sceVu0UnitMatrix(m1);
  float angX = plusz + accDc;
  gfx::sceVu0RotMatrixX(angX, m2, m1);
  gfx::sceVu0RotMatrixY(accE0, m1, m2);
  // __setbgcamerapos clone row-0 overwrite.
  m2.m[0][0] = 0.0f;
  m2.m[0][1] = 2.0f;
  m2.m[0][2] = 0.0f;
  m1.m[0][0] = datE4;
  m1.m[0][1] = datE8 + 2.0f;
  m1.m[0][2] = datEc;
  for (int i = 0; i < 3; ++i) {
    ep[i] = dgf::vmlaf(m1.m[0][i] - pos[i], C45, pos[i]);
    el[i] = dgf::vmlaf(m2.m[0][i] - lpos[i], C45, lpos[i]);
  }
}

// Reset the fixtures to the post-init baseline used by the step phases.
static void resetStepFixtures() {
  std::memset(&g_st, 0, sizeof(g_st));
  g_st.guard = SLOT_BAD;
  g_st.slotA = g_st.slotB = g_st.slotC = SLOT_BAD;
  g_st.distPtr = SLOT_BAD;
  g_st.stateVec[0] = 0.1f;
  g_st.stateVec[1] = 0.2f;
  g_st.stateVec[2] = 0.0f;
  g_st.pos[0] = 1.0f;
  g_st.pos[1] = 2.0f;
  g_st.pos[2] = 3.0f;
  g_st.pos[3] = 7.0f;  // must remain untouched
  g_st.lpos[0] = 4.0f;
  g_st.lpos[1] = 5.0f;
  g_st.lpos[2] = 6.0f;
  g_st.lpos[3] = 9.0f;  // must remain untouched
  g_fl.datE4 = 1.5f;
  g_fl.datE8 = -2.25f;
  g_fl.datEc = 3.75f;
  g_fl.ldef = bitcast<float>(0x41c80000u);
  g_fl.accDc = bitcast<float>(0xbf000000u);
  g_fl.accE0 = bitcast<float>(0x3f48f5c3u);
  g_hwgpMain = (void*)0xABC00001;
  setInkey(0x80, 0x80, 0x80, 0x80);
  setDenkey(0);
  g_chkRet = 1;
  resetLog();
}

int main() {
  using namespace test_nor_process_detail;

  // ── P0: init happy path (slots invalid -> no cascade calls) ─────────────
  bindAll();
  resetLog();
  std::memset(&g_st, 0, sizeof(g_st));
  g_st.slotA = g_st.slotB = g_st.slotC = SLOT_BAD;
  g_fl = {};
  g_wgpSlotRet = (void*)&g_wgpSlotWord;
  impl_testNorProcessInit();
  {
    static const Op exp[] = {
        {OP_WGPE, -1, 0, 0}, {OP_IMG, 0, 0, 0}, {OP_BIW, 0, 0, 0},
        {OP_BRD, 0, 0, 0},   {OP_CDS, 0, 0, 0}, {OP_BSD, 0, 0, 0},
    };
    if (g_opsN != 6) {
      std::printf("FAIL P0: op count %d != 6\n", g_opsN);
      ++failures;
    } else {
      for (int i = 0; i < 6; ++i)
        if (g_ops[i].kind != exp[i].kind || g_ops[i].a0 != exp[i].a0 ||
            g_ops[i].a1 != exp[i].a1) {
          std::printf("FAIL P0: op %d kind %d a0 %d a1 %d (want kind %d)\n",
                      i, g_ops[i].kind, g_ops[i].a0, g_ops[i].a1,
                      exp[i].kind);
          ++failures;
          break;
        }
    }
  }
  CHECKF(g_fl.accDc, -0.5f, "P0 seed accDc");
  CHECKF(g_fl.accE0, 0.785f, "P0 seed accE0");
  CHECKF(g_fl.ldef, 25.0f, "P0 seed ldef");
  CHECKF(g_st.plusz, 0.0f, "P0 seed plusz");
  CHECK(g_st.trno == 0, "P0 seed trno");
  CHECK(g_hwgpMain == (void*)0x12345678, "P0 HwgpMain = slot 32-bit word");
  CHECK(g_st.wgpAddr ==
            static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&g_wgpSlotWord)),
        "P0 wgpAddr = slot");

  // ── P1: init cascade (valid slots, chk != 0 -> chk + reset, A,B,C) ──────
  resetLog();
  std::memset(&g_st, 0, sizeof(g_st));
  g_st.slotA = 0x00000041;
  g_st.slotB = 0x00000042;
  g_st.slotC = 0x00000043;
  g_chkRet = 1;
  impl_testNorProcessInit();
  {
    static const int expK[] = {OP_WGPE,  OP_IMG,  OP_BIW,  OP_BRD,  OP_CDS,
                               OP_BSD,   OP_CHK,  OP_RST,  OP_CHK,  OP_RST,
                               OP_CHK,   OP_RST};
    if (g_opsN != 12) {
      std::printf("FAIL P1: op count %d != 12\n", g_opsN);
      ++failures;
    } else {
      for (int i = 0; i < 12; ++i)
        if (g_ops[i].kind != expK[i]) {
          std::printf("FAIL P1: op %d kind %d want %d\n", i, g_ops[i].kind,
                      expK[i]);
          ++failures;
          break;
        }
      CHECK(g_ops[6].arg == (intptr_t)&g_st.slotA, "P1 chk &slotA");
      CHECK(g_ops[7].arg == (intptr_t)&g_st.slotA, "P1 rst &slotA");
      CHECK(g_ops[8].arg == (intptr_t)&g_st.slotB, "P1 chk &slotB");
      CHECK(g_ops[9].arg == (intptr_t)&g_st.slotB, "P1 rst &slotB");
      CHECK(g_ops[10].arg == (intptr_t)&g_st.slotC, "P1 chk &slotC");
      CHECK(g_ops[11].arg == (intptr_t)&g_st.slotC, "P1 rst &slotC");
    }
  }

  // ── P2: init cascade (valid slots, chk == 0 -> chk only) ────────────────
  resetLog();
  std::memset(&g_st, 0, sizeof(g_st));
  g_st.slotA = g_st.slotB = g_st.slotC = SLOT_OK;
  g_chkRet = 0;
  impl_testNorProcessInit();
  {
    static const int expK[] = {OP_WGPE, OP_IMG, OP_BIW, OP_BRD, OP_CDS,
                               OP_BSD,  OP_CHK, OP_CHK,  OP_CHK};
    if (g_opsN != 9) {
      std::printf("FAIL P2: op count %d != 9\n", g_opsN);
      ++failures;
    } else {
      for (int i = 0; i < 9; ++i)
        if (g_ops[i].kind != expK[i]) {
          std::printf("FAIL P2: op %d kind %d want %d\n", i, g_ops[i].kind,
                      expK[i]);
          ++failures;
          break;
        }
    }
  }

  // ── P3: init with null WgpEntry -> no HwgpMain/wgpAddr write ────────────
  resetLog();
  std::memset(&g_st, 0, sizeof(g_st));
  g_st.slotA = g_st.slotB = g_st.slotC = SLOT_BAD;
  g_wgpSlotRet = nullptr;
  g_hwgpMain = (void*)0xDEAD;
  impl_testNorProcessInit();
  CHECK(g_hwgpMain == (void*)0xDEAD, "P3 HwgpMain untouched on null slot");
  CHECK(g_st.wgpAddr == 0, "P3 wgpAddr untouched on null slot");

  // ── P4: step deadzone baseline ───────────────────────────────────────────
  resetStepFixtures();
  float pos0[3] = {1.0f, 2.0f, 3.0f};
  float lpos0[3] = {4.0f, 5.0f, 6.0f};
  float ep[3], el[3];
  float accDc = bitcast<float>(0xbf000000u);
  float accE0 = bitcast<float>(0x3f48f5c3u);
  float ldef = bitcast<float>(0x41c80000u);
  // all deadzone: s11=s10=s12=0 -> accDc'+=0, etc.
  accDc = accDc + 0.0f;
  accE0 = accE0 + 0.0f;
  ldef = ldef + 0.0f;
  float plusz = g_st.plusz;  // 0.0f
  expectCamera(plusz, accDc, accE0, g_fl.datE4, g_fl.datE8, g_fl.datEc, pos0,
               lpos0, ep, el);
  impl_testNorProcessStep();
  {
    // log: ROTI x2, WIN0, WSV, WIN0, WADB, BR, DELAY (no CHK/RST)
    static const int expK[] = {OP_ROTI, OP_ROTI, OP_WIN0, OP_WSV, OP_WIN0,
                               OP_WADB, OP_BR,    OP_DELAY};
    if (g_opsN != 8) {
      std::printf("FAIL P4: op count %d != 8\n", g_opsN);
      ++failures;
    } else {
      for (int i = 0; i < 8; ++i)
        if (g_ops[i].kind != expK[i]) {
          std::printf("FAIL P4: op %d kind %d want %d\n", i, g_ops[i].kind,
                      expK[i]);
          ++failures;
          break;
        }
    }
    CHECK(g_ops[0].arg == (intptr_t)&g_fl.accDc, "P4 rotInf &accDc first");
    CHECK(g_ops[1].arg == (intptr_t)&g_fl.accE0, "P4 rotInf &accE0 second");
    CHECK(g_ops[2].arg == (intptr_t)g_hwgpMain, "P4 win0 grp (1st)");
    CHECK(g_ops[4].arg == (intptr_t)g_hwgpMain, "P4 win0 grp (2nd)");
    CHECK(g_ops[3].a0 == 0 && g_ops[5].a0 == 0, "P4 (filler)");
    CHECK(g_wsvWin == g_win, "P4 WSV win");
    CHECK(g_wsvEye == g_st.pos, "P4 WSV eye = &pos");
    CHECK(g_wsvLookAt == g_st.lpos, "P4 WSV lookAt = &lpos");
    CHECKF(g_wsvRoll, 0.0f, "P4 WSV roll 0.0f");
    CHECKF(g_fl.accDc, accDc, "P4 accDc");
    CHECKF(g_fl.accE0, accE0, "P4 accE0");
    CHECKF(g_fl.ldef, ldef, "P4 ldef");
    CHECKF(g_st.plusz, 0.0f, "P4 plusz");
    CHECKF(g_st.stateVec[2], ldef, "P4 ldef slot (stateVec[2])");
    CHECKF(g_st.stateVec[0], 0.1f, "P4 stateVec[0] untouched");
    CHECKF(g_st.stateVec[1], 0.2f, "P4 stateVec[1] untouched");
    CHECKF(g_st.pos[0], ep[0], "P4 pos[0] lerp");
    CHECKF(g_st.pos[1], ep[1], "P4 pos[1] lerp");
    CHECKF(g_st.pos[2], ep[2], "P4 pos[2] lerp");
    CHECKF(g_st.pos[3], 7.0f, "P4 pos[3] untouched");
    CHECKF(g_st.lpos[0], el[0], "P4 lpos[0] lerp");
    CHECKF(g_st.lpos[1], el[1], "P4 lpos[1] lerp");
    CHECKF(g_st.lpos[2], el[2], "P4 lpos[2] lerp");
    CHECKF(g_st.lpos[3], 9.0f, "P4 lpos[3] untouched");
  }

  // ── P5: Y delta + deadzone boundaries ───────────────────────────────────
  // Y out (0xB2: |0xB2-0x80|=50>49): s11 = fmaf(-Y, K1, 0.025f)
  {
    resetStepFixtures();
    setInkey(0x80, 0x80, 0x80, 0xB2);
    float s11 = dgf::vmlaf(-static_cast<float>(0xB2), K1, C025);
    float expAccDc = bitcast<float>(0xbf000000u) + s11;
    impl_testNorProcessStep();
    CHECKF(g_fl.accDc, expAccDc, "P5 accDc after Y=0xB2");
  }
  // Y boundary in (0xB1: 49 -> 0.0f)
  {
    resetStepFixtures();
    setInkey(0x80, 0x80, 0x80, 0xB1);
    impl_testNorProcessStep();
    CHECKF(g_fl.accDc, bitcast<float>(0xbf000000u),
           "P5 accDc unchanged Y=0xB1 (49)");
  }
  // Y boundary out low (0x4E: |0x4E-0x80|=50>49)
  {
    resetStepFixtures();
    setInkey(0x80, 0x80, 0x80, 0x4E);
    float s11 = dgf::vmlaf(-static_cast<float>(0x4E), K1, C025);
    float expAccDc = bitcast<float>(0xbf000000u) + s11;
    impl_testNorProcessStep();
    CHECKF(g_fl.accDc, expAccDc, "P5 accDc after Y=0x4E");
  }
  // Y boundary in low (0x4F: 49 -> 0.0f)
  {
    resetStepFixtures();
    setInkey(0x80, 0x80, 0x80, 0x4F);
    impl_testNorProcessStep();
    CHECKF(g_fl.accDc, bitcast<float>(0xbf000000u),
           "P5 accDc unchanged Y=0x4F (49)");
  }

  // ── P6: X vs C priority + both-deadzone ─────────────────────────────────
  // X out (0x40: 64>49) -> s10 = f(X) regardless of C.
  {
    resetStepFixtures();
    setInkey(0xE8, 0x80, 0x40, 0x80);  // C out too, but X wins
    float s10 = dgf::vmlaf(-static_cast<float>(0x40), K1, C025);
    float expAccE0 = bitcast<float>(0x3f48f5c3u) + s10;
    impl_testNorProcessStep();
    CHECKF(g_fl.accE0, expAccE0, "P6 accE0 X=0x40 (X wins)");
  }
  // X in, C out (0xE8: 72>49) -> s10 = f(C)
  {
    resetStepFixtures();
    setInkey(0xE8, 0x80, 0x80, 0x80);
    float s10 = dgf::vmlaf(-static_cast<float>(0xE8), K1, C025);
    float expAccE0 = bitcast<float>(0x3f48f5c3u) + s10;
    impl_testNorProcessStep();
    CHECKF(g_fl.accE0, expAccE0, "P6 accE0 C=0xE8 (X dead, C out)");
  }
  // X in, C in -> 0.0f
  {
    resetStepFixtures();
    setInkey(0x80, 0x80, 0x80, 0x80);
    impl_testNorProcessStep();
    CHECKF(g_fl.accE0, bitcast<float>(0x3f48f5c3u),
           "P6 accE0 unchanged X/C dead");
  }

  // ── P7: Z delta + ldef slot ─────────────────────────────────────────────
  // Z out (0x4E: 50>49): s12 = fmaf(-Z, K2, 0.4f)
  {
    resetStepFixtures();
    setInkey(0x80, 0x4E, 0x80, 0x80);
    float s12 = dgf::vmlaf(-static_cast<float>(0x4E), K2, C40);
    float expLdef = bitcast<float>(0x41c80000u) + s12;
    impl_testNorProcessStep();
    CHECKF(g_fl.ldef, expLdef, "P7 ldef after Z=0x4E");
    CHECKF(g_st.stateVec[2], expLdef, "P7 ldef slot = new ldef");
  }
  // Z boundary in (0x4F: 49 -> 0.0f)
  {
    resetStepFixtures();
    setInkey(0x80, 0x4F, 0x80, 0x80);
    impl_testNorProcessStep();
    CHECKF(g_fl.ldef, bitcast<float>(0x41c80000u),
           "P7 ldef unchanged Z=0x4F (49)");
  }

  // ── P8: denkey bit 2 / bit 3 / both / none ──────────────────────────────
  // Use plusz = 0.3f (non-representable) to expose the two-RMW order.
  {
    resetStepFixtures();
    g_st.plusz = 0.3f;
    setDenkey(0x4);  // bit 2 -> +0.25f
    float expP = 0.3f + 0.25f;
    impl_testNorProcessStep();
    CHECKF(g_st.plusz, expP, "P8 plusz bit2 (+0.25f)");
  }
  {
    resetStepFixtures();
    g_st.plusz = 0.3f;
    setDenkey(0x8);  // bit 3 -> -0.25f
    float expP = 0.3f - 0.25f;
    impl_testNorProcessStep();
    CHECKF(g_st.plusz, expP, "P8 plusz bit3 (-0.25f)");
  }
  {
    resetStepFixtures();
    g_st.plusz = 0.3f;
    setDenkey(0xc);  // both -> (0.3f+0.25f) - 0.25f  (two RMWs)
    float expP = (0.3f + 0.25f) - 0.25f;
    impl_testNorProcessStep();
    CHECKF(g_st.plusz, expP, "P8 plusz both (two-RMW order)");
  }
  {
    resetStepFixtures();
    g_st.plusz = 0.3f;
    setDenkey(0);  // none
    impl_testNorProcessStep();
    CHECKF(g_st.plusz, 0.3f, "P8 plusz unchanged (no denkey bits)");
  }

  // ── P9: distPtr + guard valid -> chk/reset arg addresses + ordering ─────
  // distPtr valid (bit30 clear), guard valid (bit30 clear), chk != 0.
  {
    resetStepFixtures();
    g_st.distPtr = 0x00000123;
    g_st.guard = 0x00000045;
    g_chkRet = 1;
    impl_testNorProcessStep();
    // Expected log order: ROTI x2 (0x21338c/92), then CHK(&distPtr),
    // RST(&distPtr) (0x213396-0x213502), then the helper's CHK/RST (state
    // base, 0x2133e2 -> 0x213240), then the render tail.
    static const int expK[] = {OP_ROTI,  OP_ROTI,  OP_CHK,  OP_RST,   OP_CHK,
                               OP_RST,   OP_WIN0,  OP_WSV,  OP_WIN0,  OP_WADB,
                               OP_BR,    OP_DELAY};
    if (g_opsN != 12) {
      std::printf("FAIL P9: op count %d != 12\n", g_opsN);
      ++failures;
    } else {
      for (int i = 0; i < 12; ++i)
        if (g_ops[i].kind != expK[i]) {
          std::printf("FAIL P9: op %d kind %d want %d\n", i, g_ops[i].kind,
                      expK[i]);
          ++failures;
          break;
        }
      CHECK(g_ops[2].arg == (intptr_t)&g_st.distPtr, "P9 dist chk &distPtr");
      CHECK(g_ops[3].arg == (intptr_t)&g_st.distPtr, "P9 dist rst &distPtr");
      CHECK(g_ops[4].arg == (intptr_t)&g_st, "P9 helper chk = state base");
      CHECK(g_ops[5].arg == (intptr_t)&g_st, "P9 helper rst = state base");
    }
  }
  // guard valid but chk == 0 -> chk only (no reset)
  {
    resetStepFixtures();
    g_st.guard = 0x00000045;
    g_st.distPtr = SLOT_BAD;
    g_chkRet = 0;
    impl_testNorProcessStep();
    // ROTI, ROTI, CHK, WIN0, WSV, WIN0, WADB, BR, DELAY
    CHECK(g_opsN == 9, "P9b op count 9");
    CHECK(g_ops[0].kind == OP_ROTI && g_ops[1].kind == OP_ROTI, "P9b rotis");
    CHECK(g_ops[2].kind == OP_CHK && g_ops[2].arg == (intptr_t)&g_st,
          "P9b helper chk = state base");
  }

  // ── P10: render tail negatives ──────────────────────────────────────────
  // null HwgpMain -> no WIN0/WSV/WADB, but ROTI x2 + BR + DELAY still.
  {
    resetStepFixtures();
    g_hwgpMain = nullptr;
    impl_testNorProcessStep();
    // ROTI, ROTI, BR, DELAY
    CHECK(g_opsN == 4, "P10a null HwgpMain: op count 4");
    CHECK(g_ops[0].kind == OP_ROTI && g_ops[1].kind == OP_ROTI, "P10a rotis");
    CHECK(g_ops[2].kind == OP_BR, "P10a BR");
    CHECK(g_ops[3].kind == OP_DELAY && g_ops[3].a0 == 1, "P10a DELAY(1)");
  }
  // unbound winSetView (null) but HwgpMain valid -> WIN0 x2, no WSV.
  {
    resetStepFixtures();
    bindWinSetView(nullptr);
    impl_testNorProcessStep();
    // ROTI, ROTI, WIN0, WIN0, WADB, BR, DELAY
    CHECK(g_opsN == 7, "P10b unbound WSV: op count 7");
    CHECK(g_ops[2].kind == OP_WIN0 && g_ops[3].kind == OP_WIN0, "P10b win0s");
    CHECK(g_ops[4].kind == OP_WADB, "P10b wadb");
    bindWinSetView(f_wsv);
  }
  // unbound rotateInfinity + delay -> those skipped, render still.
  {
    resetStepFixtures();
    bindRotateInfinity(nullptr);
    bindTtDelayTask(nullptr);
    impl_testNorProcessStep();
    // WIN0, WSV, WIN0, WADB, BR
    CHECK(g_opsN == 5, "P10c unbound rotInf/delay: op count 5");
    CHECK(g_ops[0].kind == OP_WIN0 && g_ops[1].kind == OP_WSV, "P10c wsv");
    bindRotateInfinity(f_roti);
    bindTtDelayTask(f_delay);
  }

  // ── P11: null inkeyP/denkeyP fallback (deadzone) ────────────────────────
  {
    resetStepFixtures();
    p_inkeyP = nullptr;
    p_denkeyP = nullptr;
    impl_testNorProcessStep();
    // deadzone: accDc/E0/ldef unchanged, plusz unchanged
    CHECKF(g_fl.accDc, bitcast<float>(0xbf000000u), "P11 accDc");
    CHECKF(g_fl.accE0, bitcast<float>(0x3f48f5c3u), "P11 accE0");
    CHECKF(g_fl.ldef, bitcast<float>(0x41c80000u), "P11 ldef");
    CHECKF(g_st.plusz, 0.0f, "P11 plusz");
    p_inkeyP = &g_inkeyPtr;
    p_denkeyP = &g_denkeyPtr;
  }

  if (failures == 0) std::printf("test_nor_process: all checks passed\n");
  return failures;
}
