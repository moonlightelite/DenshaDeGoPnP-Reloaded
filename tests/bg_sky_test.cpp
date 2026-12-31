// Locks the BgRend sky path (0x1a53b4 BgRend, 0x1a5221 BgReadData, 0x1a5201 BgSetData,
// 0x1a51d1 changeBg) against the decompile (Ghidra + BinaryNinja agree):
//   * BgReadData: sky texture = CreateTry(BgLightNo + 0x500000); far-BG textures
//     0x50000f + 2k (+1 when gameStatus+0x354 == 3, the night time-zone class);
//   * BgRend: three DALModelAdd per call (SKY 0x500000, BG0, BG1), all at pos (0,-15,0), the
//     queue holds the LAST call only; the sky command colour is _BaseColor/128 = (1,1,1,1);
//     BG alpha = 0.75 * (128 - BgAlpha)/128 for BG0, 0.75 * BgAlpha/128 for BG1;
//   * roty: -0.00015707963 rad per call while GameCondition bit 1 is clear (-0.00020943952 for the
//     bg_unitenv scroll word 2, frozen and reset to 0 for word 1, frozen while bit 1 is set).
#include <cmath>
#include <cstdio>

#include "gamelogic/game_loop.h"
#include "render/bg_renderer.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

static bool near(float a, float b, float eps = 1e-6f) { return std::fabs(a - b) <= eps; }

static void freshSession(GameState& gs, int lightNo, int timeZone) {
  bgMapClose();   // BgDeleteWork (harmless when nothing is open)
  gs = GameState();
  gs.bgLightNo = lightNo;
  gs.gameStatus354 = timeZone;
  gs.gameCondition = 0;   // bit 1 clear: the scroll runs
  nativeGameSession() = &gs;
  bgstate::g_bgRendRoty = 0.0f;
  g_chgBgTimOldNo = 0;
  bgMapOpen();            // BgInitWork + BgReadData + BgSetData
}

int main() {
  static GameState gs;

  // ---- BgReadData: texture ids -------------------------------------------------
  freshSession(gs, 9, 1);   // Yamanote 01: bg_light_no 9, daytime
  CHECK(bgstate::BgLightNo == 9, "BgLightNo latched from the diagram");
  CHECK(bgimpl::bgTextureToken(bgstate::_BGTexture) == 0x500009,
        "sky texture = 0x500000 + BgLightNo (bg_noon_3)");
  CHECK(bgimpl::bgTextureToken(bgstate::_FarBGTexture[0]) == 0x50000f, "far BG 0 = BILD01A (0x50000f)");
  CHECK(bgimpl::bgTextureToken(bgstate::_FarBGTexture[1]) == 0x500011, "far BG 1 = BILD02A (0x500011)");
  CHECK(bgimpl::bgTextureToken(bgstate::_FarBGTexture[2]) == 0x500013, "far BG 2 = YAMA01A (0x500013)");
  CHECK(bgimpl::bgTextureToken(bgstate::_FarBGTexture[7]) == 0x50001d, "far BG 7 = 0x50001d");

  freshSession(gs, 0, 3);   // bg_light_no 0 reads as 7; night time zone selects the B pictures
  CHECK(bgstate::BgLightNo == 7, "bg_light_no 0 -> 7");
  CHECK(bgimpl::bgTextureToken(bgstate::_BGTexture) == 0x500007, "sky texture for env 7");
  CHECK(bgimpl::bgTextureToken(bgstate::_FarBGTexture[0]) == 0x500010, "night far BG 0 = BILD01B (0x500010)");
  CHECK(bgimpl::bgTextureToken(bgstate::_FarBGTexture[2]) == 0x500014, "night far BG 2 = YAMA01B (0x500014)");

  // ---- BgRend: the three commands ---------------------------------------------------
  freshSession(gs, 9, 1);
  BgRend();
  CHECK(bgimpl::g_modelCount == 3, "BgRend queues three commands");
  const bgimpl::BgModelCmd& sky = bgimpl::g_modelQueue[0];
  const bgimpl::BgModelCmd& bg0 = bgimpl::g_modelQueue[1];
  const bgimpl::BgModelCmd& bg1 = bgimpl::g_modelQueue[2];
  CHECK(sky.texnum == 0x500009, "sky command carries the BgLightNo texture");
  CHECK(near(sky.pos[0], 0.0f) && near(sky.pos[1], -15.0f) && near(sky.pos[2], 0.0f), "sky at (0,-15,0)");
  CHECK(bg0.texnum == 0x50000f && bg1.texnum == 0x50000f, "steady state: both rings use far BG 0");
  CHECK(near(bg0.pos[1], -15.0f) && near(bg1.pos[1], -15.0f), "rings at y -15");
  CHECK(near(sky.color[0], 1.0f) && near(sky.color[1], 1.0f) && near(sky.color[2], 1.0f) &&
            near(sky.color[3], 1.0f),
        "sky colour (1,1,1,1): _BaseColor 128 / 128");
  CHECK(near(bg0.color[3], 0.0f), "BG0 alpha 0 once BgAlpha is 128");
  CHECK(near(bg1.color[3], 0.75f), "BG1 alpha 0.75 once BgAlpha is 128");
  CHECK(near(bg1.color[0], 1.0f) && near(bg1.color[1], 1.0f) && near(bg1.color[2], 1.0f), "ring rgb 1");
  BgRend();
  CHECK(bgimpl::g_modelCount == 3, "the queue holds one frame (reset each call)");

  // ---- roty ----------------------------------------------------------------------------
  freshSession(gs, 9, 1);
  for (int i = 0; i < 100; ++i) BgRend();
  CHECK(near(bgstate::g_bgRendRoty, -100 * 0.00015707963f, 1e-5f), "slow scroll: -0.00015707963 per call");
  freshSession(gs, 13, 1);   // bg_unitenv scroll word 2
  for (int i = 0; i < 100; ++i) BgRend();
  CHECK(near(bgstate::g_bgRendRoty, -100 * 0.00020943952f, 1e-5f), "fast scroll (word 2)");
  freshSession(gs, 10, 3);   // scroll word 1: fixed
  for (int i = 0; i < 10; ++i) BgRend();
  CHECK(near(bgstate::g_bgRendRoty, 0.0f), "fixed scroll (word 1) keeps roty 0");
  freshSession(gs, 9, 1);
  for (int i = 0; i < 10; ++i) BgRend();
  const float r10 = bgstate::g_bgRendRoty;
  gs.gameCondition = 2;      // GameCondition bit 1 set: frozen
  for (int i = 0; i < 10; ++i) BgRend();
  CHECK(near(bgstate::g_bgRendRoty, r10), "roty frozen while GameCondition bit 1 is set");
  gs.gameCondition = 0;
  // The accumulation is bit for bit the original's: BgRend()::roty (0x6cd6b4) read from the live original at the tick-exact stops of the Yamanote 01 departure
  // intro capture (tools/lane/orig_gldt_seq.sh, hold sqa: `w_roty` of stops.jsonl, K = the number of RendMap calls since the process start; 339 of 339 stops equal the float32
  // accumulation, ten of them are pinned here). The call count K is what a frame's cloud phase is; the port's intro reaches the same K at the same sequence tick when the
  // loading display makes no RendMap call (src/main.cpp gDemoLoadingFrame, DGF_BGREND_LOADING_SKIP).
  {
    struct Reg { int k; float roty; };
    static const Reg kOrig[] = {{337, -0.0529358797f}, {347, -0.0545066856f}, {437, -0.068643935f}, {637, -0.100060053f}, {740, -0.116239354f},
                                {968, -0.152052447f}, {1142, -0.179383174f}, {1220, -0.191634879f}, {1268, -0.199174389f}, {1448, -0.227447554f}};
    freshSession(gs, 9, 1);
    int calls = 0;
    for (const Reg& r : kOrig) {
      while (calls < r.k) { BgRend(); ++calls; }
      CHECK(bgstate::g_bgRendRoty == r.roty, "roty after K BgRend calls equals the original's register bit for bit");
    }
  }
  freshSession(gs, 9, 1);
  bgstate::g_bgRendRoty = -3.14159f;   // wraps at -pi
  BgRend();
  CHECK(bgstate::g_bgRendRoty > 3.0f, "roty wraps from -pi to +pi");

  // ---- bg_unitenv records: bgunity stays on the env's own record (the lightdat handle is wired) ----
  for (int no = 1; no <= 14; ++no) {
    freshSession(gs, no, 1);
    CHECK(bgstate::bgunity == &bgstate::bgUnitenvSlot(no), "bgunity is the env's own bg_unitenv record");
    CHECK(bgstate::bgunity->lightinfo != nullptr, "the bg_unitenv record carries its lightdat handle");
  }
  freshSession(gs, 10, 3);   // a night env: the record's mode words, not the default record's zeros
  CHECK(bgstate::bgunity->trainTimeMode == 1 && bgstate::bgunity->mapTimeMode == 1,
        "env 10 trainTimeMode / mapTimeMode are the authored 1 / 1");
  CHECK(bgstate::bgunity->scrollRate == 1, "env 10 scroll word 1 (fixed)");

  // ---- the far-BG crossfade ------------------------------------------------------------------
  freshSession(gs, 9, 1);
  bgimpl::g_modelCount = 0;
  BgEventTag tag{0xc0};      // type 0xc0 -> far BG 1
  CHECK(changeBg(&tag) == 1, "changeBg accepts 0xbf..0xc1");
  CHECK(bgstate::chgMode == 1 && bgstate::_FarBGNo == 1 && bgstate::_PrevFarBGNo == 0 &&
            near(bgstate::BgAlpha, 0.0f),
        "crossfade state after changeBg");
  BgRend();
  CHECK(near(bgstate::BgAlpha, 1.0f), "BgAlpha += 1 per call");
  CHECK(near(bgimpl::g_modelQueue[1].color[3], 0.75f * 127.0f / 128.0f), "BG0 (previous) fades out");
  CHECK(near(bgimpl::g_modelQueue[2].color[3], 0.75f * 1.0f / 128.0f), "BG1 (current) fades in");
  CHECK(bgimpl::g_modelQueue[1].texnum == 0x50000f && bgimpl::g_modelQueue[2].texnum == 0x500011,
        "BG0 draws the previous far BG, BG1 the current one");
  for (int i = 0; i < 200; ++i) BgRend();
  CHECK(bgstate::chgMode == 0 && near(bgstate::BgAlpha, 128.0f), "crossfade ends at 128");
  CHECK(near(bgimpl::g_modelQueue[1].color[3], 0.0f) && near(bgimpl::g_modelQueue[2].color[3], 0.75f),
        "after the crossfade BG1 is at 0.75");

  bgMapClose();
  if (failures == 0) std::printf("bg_sky_test: all checks passed\n");
  return failures == 0 ? 0 : 1;
}
