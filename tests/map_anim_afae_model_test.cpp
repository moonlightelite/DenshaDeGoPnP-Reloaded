// Locks the MapAnim_AfaeModel (0x1ef161) port against the disassembly.
// Covers the afar-model list renderer:
// - null list: no-op (cbz at 0x1ef168).
// - WinSetDBBaseColorF(128,128,128,128) is called exactly once, before the walk.
// - per record: the 9 rotation/scale matrix slots are multiplied by the record
//   scale (p[5]) and the 3-int translation column (p[1..3]) is stored as RAW
//   int bits (NOT scaled); the model index is (int16)OkiModelTable[idx].
// - the walk advances p by 7 words (28 bytes) and stops at a NEGATIVE next
//   index (signed bge at 0x1ef26a); record[4] is never read.
// The trRotMatrixY2 callee (0x199af8) is a `bx lr` no-op, so leaving the seam
// null is behaviorally identical and the matrix stays a pure scale + translation.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "graphics/map_anim_afae_model.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

static uint32_t floatBits(float f) {
  uint32_t b;
  std::memcpy(&b, &f, 4);
  return b;
}

// -- seam recorders ----------------------------------------------------------
static int baseColorCalls = 0;
static float baseColorArg[4] = {};
static void recBaseColor(float r, float g, float b, float a) {
  baseColorCalls++;
  baseColorArg[0] = r;
  baseColorArg[1] = g;
  baseColorArg[2] = b;
  baseColorArg[3] = a;
}

static int rendCalls = 0;
static uint32_t rendHwin[2] = {};
static float rendMatrix[2][12] = {};
static int rendModel[2] = {};
static uint32_t rendOkiHead[2] = {}, rendTexHead[2] = {}, rendFlag[2] = {};
static void recRend(uint32_t hwin, const float* m, int model, uint32_t oki,
                    uint32_t tex, int flag) {
  const int i = rendCalls;
  if (i < 2) {
    rendHwin[i] = hwin;
    std::memcpy(rendMatrix[i], m, 48);
    rendModel[i] = model;
    rendOkiHead[i] = oki;
    rendTexHead[i] = tex;
    rendFlag[i] = flag;
  }
  rendCalls++;
}

int main() {
  namespace st = map_afae_detail;

  // Reset the bindable seams (each scenario rebinds what it needs).
  st::s_getStageAfarModelList = nullptr;
  st::s_winSetDBBaseColorF = nullptr;
  st::s_trRotMatrixY2 = nullptr;
  st::s_pdbRendModelWin = nullptr;
  st::s_okiModelTable = nullptr;
  st::s_hwinFar = 0;
  st::s_okiModelDatHead = 0;
  st::s_sectionTextureDatHead = 0;

  // -- 1. null list: no-op (0x1ef168 cbz) ----------------------------------
  {
    baseColorCalls = 0;
    rendCalls = 0;
    st::s_winSetDBBaseColorF = recBaseColor;
    st::s_pdbRendModelWin = recRend;
    impl_MapAnim_AfaeModel();
    CHECK(baseColorCalls == 0, "null list: no base color");
    CHECK(rendCalls == 0, "null list: no renders");
  }

  // -- 2. two records + negative terminator --------------------------------
  {
    const float twoF = 2.0f;
    const float halfF = 0.5f;
    // 15 words: record A [0..6], record A next=[7]=record B model idx,
    // record B [8..13], record B next=[14]=-1.
    static int32_t list[15];
    list[0] = 10;
    list[1] = 100;
    list[2] = 200;
    list[3] = 300;
    list[4] = 999; // skipped (never read)
    std::memcpy(&list[5], &twoF, 4);
    list[6] = 0x1234;
    list[7] = 20; // record B model idx (record A's p[7])
    list[8] = -10;
    list[9] = 5;
    list[10] = 0;
    list[11] = 0; // skipped
    std::memcpy(&list[12], &halfF, 4);
    list[13] = 0;
    list[14] = -1; // terminator

    static int16_t table[64];
    std::memset(table, 0, sizeof(table));
    table[5] = 0xAB; // record A idx 10 -> byte offset 10 -> int16[5]
    table[10] = 0xCD; // record B idx 20 -> byte offset 20 -> int16[10]

    baseColorCalls = 0;
    rendCalls = 0;
    st::s_getStageAfarModelList = [] { return (const int32_t*)list; };
    st::s_winSetDBBaseColorF = recBaseColor;
    st::s_pdbRendModelWin = recRend;
    st::s_okiModelTable = table;
    st::s_hwinFar = 0xDEADBEEF;
    st::s_okiModelDatHead = 0x1111;
    st::s_sectionTextureDatHead = 0x2222;

    impl_MapAnim_AfaeModel();

    CHECK(baseColorCalls == 1, "base color once");
    CHECK(baseColorArg[0] == 128.0f && baseColorArg[1] == 128.0f &&
              baseColorArg[2] == 128.0f && baseColorArg[3] == 128.0f,
          "base color 128,128,128,128");
    CHECK(rendCalls == 2, "two renders");

    // Record A: scale 2.0 -> diagonal 2, translation (100,200,300) raw bits.
    CHECK(rendHwin[0] == 0xDEADBEEF, "A hwin");
    CHECK(rendModel[0] == (int)0xAB, "A model idx");
    CHECK(rendOkiHead[0] == 0x1111, "A oki head");
    CHECK(rendTexHead[0] == 0x2222, "A tex head");
    CHECK(rendFlag[0] == 1, "A flag");
    CHECK(rendMatrix[0][0] == 2.0f && rendMatrix[0][5] == 2.0f &&
              rendMatrix[0][10] == 2.0f,
          "A diagonal scaled by 2.0");
    CHECK(rendMatrix[0][1] == 0.0f && rendMatrix[0][2] == 0.0f &&
              rendMatrix[0][4] == 0.0f && rendMatrix[0][6] == 0.0f &&
              rendMatrix[0][8] == 0.0f && rendMatrix[0][9] == 0.0f,
          "A off-diagonal zero");
    CHECK(floatBits(rendMatrix[0][3]) == 100u && floatBits(rendMatrix[0][7]) == 200u &&
              floatBits(rendMatrix[0][11]) == 300u,
          "A translation raw bits (100,200,300)");

    // Record B: scale 0.5 -> diagonal 0.5, translation (-10,5,0) raw bits.
    CHECK(rendModel[1] == (int)0xCD, "B model idx");
    CHECK(rendMatrix[1][0] == 0.5f && rendMatrix[1][5] == 0.5f &&
              rendMatrix[1][10] == 0.5f,
          "B diagonal scaled by 0.5");
    CHECK(floatBits(rendMatrix[1][3]) == (uint32_t)(int32_t)-10 &&
              floatBits(rendMatrix[1][7]) == 5u && floatBits(rendMatrix[1][11]) == 0u,
          "B translation raw bits (-10,5,0)");
  }

  // -- 3. first index already negative: no render, base color still called --
  {
    static int32_t list[1] = {-1};
    baseColorCalls = 0;
    rendCalls = 0;
    st::s_getStageAfarModelList = [] { return (const int32_t*)list; };
    st::s_winSetDBBaseColorF = recBaseColor;
    st::s_pdbRendModelWin = recRend;
    st::s_okiModelTable = nullptr;
    impl_MapAnim_AfaeModel();
    CHECK(baseColorCalls == 1, "negative first idx: base color still called");
    CHECK(rendCalls == 0, "negative first idx: no renders");
  }

  return failures;
}
