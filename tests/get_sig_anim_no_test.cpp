// Locks the GetSigAnimNo (0x213c20) port against the disassembly.
//
// GetSigAnimNo is the signal-animation consumer (142 bytes, 0x213c20-0x213cac;
// one parameter: the OKI_TAG*). It finds the siganim bridge entry whose
// trigger XYZ exactly matches the OKI position, then scans the stage
// signal-animation table for that trigger's expected model_id and returns the
// entry's animation number (or -1 on any miss).
//
// Phase 1 drives the happy path (XYZ match + model_id in the stage list):
// the returned animation number (both a scanned position and the first slot).
// Phase 2 is the XYZ-mismatch negative control (no bridge entry matches -> -1).
// Phase 3 is the model_id-miss negative control (XYZ matches but the stage
// list lacks the expected model_id -> -1). Phase 4 is the animNo=0 negative
// control (XYZ matches but the entry's animNo is 0 -> -1). Phase 5 is the
// null-stage-list negative control (GetSigAnimTbl returns null -> -1).
// Phase 6 is the unbound-bridge negative control (hardening -> -1).
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "graphics/get_sig_anim_no.h"
using namespace dgf::gsn;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// ── The fixtures ───────────────────────────────────────────────────────────
static SiganimEntry g_bridge[0x40];
static SigAnimTrigger g_trig;
static SigAnimRec g_stageList[8];
static OkiTag g_oki;

static const SigAnimRec* f_getSigAnimTbl() {
  return g_stageList;
}

static void reset() {
  std::memset(g_bridge, 0, sizeof(g_bridge));
  std::memset(&g_trig, 0, sizeof(g_trig));
  std::memset(g_stageList, 0, sizeof(g_stageList));
  std::memset(&g_oki, 0, sizeof(g_oki));
  bindGetSigAnimTbl(f_getSigAnimTbl);
  bindSiganimBridge(g_bridge);
}

int main() {
  // ── Phase 1: the happy path — XYZ match + model_id in the stage list ─────
  reset();
  // The trigger at bridge slot 2: XYZ = (1,2,3), model_id = 42, animNo = 7.
  g_trig.modelId = 42;
  g_trig.x = 1.0f; g_trig.y = 2.0f; g_trig.z = 3.0f;
  g_bridge[2].triggerPtr = &g_trig;
  g_bridge[2].animNo = 7;
  // The OKI_TAG matches the trigger XYZ.
  g_oki.x = 1.0f; g_oki.y = 2.0f; g_oki.z = 3.0f;
  // The stage list: [10, 42, 99, -1] (42 is at index 1, requires a scan).
  g_stageList[0].modelId = 10;
  g_stageList[1].modelId = 42;
  g_stageList[2].modelId = 99;
  g_stageList[3].modelId = -1;
  CHECK(impl_GetSigAnimNo(&g_oki) == 7, "phase1: XYZ match + model_id=42 (scanned) -> animNo=7");

  // The model_id is the FIRST in the list (no scan needed).
  g_stageList[0].modelId = 42;
  g_stageList[1].modelId = -1;
  CHECK(impl_GetSigAnimNo(&g_oki) == 7, "phase1b: model_id=42 first -> animNo=7");

  // ── Phase 2: XYZ mismatch — no bridge entry matches ──────────────────────
  reset();
  g_trig.modelId = 42;
  g_trig.x = 1.0f; g_trig.y = 2.0f; g_trig.z = 3.0f;
  g_bridge[2].triggerPtr = &g_trig;
  g_bridge[2].animNo = 7;
  // The OKI_TAG does NOT match (z differs).
  g_oki.x = 1.0f; g_oki.y = 2.0f; g_oki.z = 3.5f;
  g_stageList[0].modelId = 42;
  g_stageList[1].modelId = -1;
  CHECK(impl_GetSigAnimNo(&g_oki) == -1, "phase2: XYZ mismatch -> -1");

  // ── Phase 3: model_id miss — XYZ matches but the stage list lacks 42 ─────
  reset();
  g_trig.modelId = 42;
  g_trig.x = 1.0f; g_trig.y = 2.0f; g_trig.z = 3.0f;
  g_bridge[2].triggerPtr = &g_trig;
  g_bridge[2].animNo = 7;
  g_oki.x = 1.0f; g_oki.y = 2.0f; g_oki.z = 3.0f;
  // The stage list lacks model_id 42 ([10, 99, -1]).
  g_stageList[0].modelId = 10;
  g_stageList[1].modelId = 99;
  g_stageList[2].modelId = -1;
  CHECK(impl_GetSigAnimNo(&g_oki) == -1, "phase3: model_id miss -> -1");

  // ── Phase 4: animNo = 0 — XYZ matches but the entry's animNo is 0 ────────
  reset();
  g_trig.modelId = 42;
  g_trig.x = 1.0f; g_trig.y = 2.0f; g_trig.z = 3.0f;
  g_bridge[2].triggerPtr = &g_trig;
  g_bridge[2].animNo = 0;  // no anim
  g_oki.x = 1.0f; g_oki.y = 2.0f; g_oki.z = 3.0f;
  g_stageList[0].modelId = 42;
  g_stageList[1].modelId = -1;
  CHECK(impl_GetSigAnimNo(&g_oki) == -1, "phase4: animNo=0 -> -1");

  // ── Phase 5: null stage list — GetSigAnimTbl returns null ────────────────
  reset();
  bindGetSigAnimTbl([]() -> const SigAnimRec* { return nullptr; });
  g_trig.modelId = 42;
  g_trig.x = 1.0f; g_trig.y = 2.0f; g_trig.z = 3.0f;
  g_bridge[2].triggerPtr = &g_trig;
  g_bridge[2].animNo = 7;
  g_oki.x = 1.0f; g_oki.y = 2.0f; g_oki.z = 3.0f;
  CHECK(impl_GetSigAnimNo(&g_oki) == -1, "phase5: null stage list -> -1");

  // ── Phase 6: unbound bridge — hardening ──────────────────────────────────
  reset();
  unbindSiganimBridge();
  CHECK(impl_GetSigAnimNo(&g_oki) == -1, "phase6: unbound bridge -> -1");

  if (failures == 0) std::printf("get_sig_anim_no_test: all checks passed\n");
  return failures;
}
