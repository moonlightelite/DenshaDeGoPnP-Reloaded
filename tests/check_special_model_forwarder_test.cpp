// check_special_model_forwarder_test.cpp — locks the native_ports.h
// CheckSpecialModel() forwarder's no-session cleanup.
//
// The forwarder (native_ports.h) binds the impl's seams to the native list
// scanners + the SpecialModel session mirror when a session exists; with no
// session it clears every global seam slot so a later session cannot inherit a
// stale pointer from a prior bound call. This test pins that cleanup for the
// two list-head seams (GetStageMapAnimList / GetSigAnimTbl) that the no-session
// branch previously failed to clear: a prior fixture/integration binding must
// NOT survive a no-session call — it would otherwise be dereferenced by a later
// impl_CheckSpecialModel() and bypass the opaque-token safety (the original
// treats an unbound list-head as a miss, not a live pointer).
//
// Note: check_special_model_test.cpp covers impl_CheckSpecialModel directly
// (it includes only graphics/check_special_model.h). This test covers the
// forwarder's no-session branch, which lives in native_ports.h.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"

using namespace dgf;
namespace csm = check_special_model_detail;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// Dummy list-head getters: valid non-null bindings whose bodies are never
// exercised by the no-session path (which only clears the slot pointers).
static MAP_OKI_ANIM_TAG* dummyMapList() { return nullptr; }
static const csm::SigAnimRec* dummySigTbl() { return nullptr; }

int main() {
  // Start clean: no session (the forwarder takes the no-session branch).
  nativeGameSession() = nullptr;

  // Bind the two list-head seams — simulating a prior fixture/integration
  // binding that a later no-session call must invalidate.
  csm::bindGetStageMapAnimList(dummyMapList);
  csm::bindGetSigAnimTbl(dummySigTbl);
  CHECK(csm::s_getStageMapAnimList == dummyMapList, "setup: map-list seam bound");
  CHECK(csm::s_getSigAnimTbl == dummySigTbl, "setup: sig-tbl seam bound");

  // No session: the forwarder must clear every seam slot (no work, no crash).
  CheckSpecialModel();

  // THE advisory's concern: the prior list-head bindings must NOT survive —
  // the no-session branch cleared both (otherwise a later impl call would
  // dereference the stale pointer instead of treating the head as a miss).
  CHECK(csm::s_getStageMapAnimList == nullptr,
        "no-session: GetStageMapAnimList binding cleared");
  CHECK(csm::s_getSigAnimTbl == nullptr, "no-session: GetSigAnimTbl binding cleared");

  // Completeness: the other six slots are cleared too (no dangling mirror or
  // predicate pointer).
  CHECK(csm::p_specialModel == nullptr, "no-session: p_specialModel cleared");
  CHECK(csm::s_rilOkiCheckDeleteModel == nullptr, "no-session: delete-model cleared");
  CHECK(csm::s_rilOkiCheckMoveModel == nullptr, "no-session: move-model cleared");
  CHECK(csm::s_rilOkiCheckHumanModel == nullptr, "no-session: human-model cleared");
  CHECK(csm::s_rilOkiCheckReflectionModel == nullptr,
        "no-session: reflection-model cleared");
  CHECK(csm::s_rilOkiCheckScrollModel == nullptr, "no-session: scroll-model cleared");

  if (failures == 0) std::printf("check_special_model_forwarder_test: all PASS\n");
  return failures == 0 ? 0 : 1;
}
