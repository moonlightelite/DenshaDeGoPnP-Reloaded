// gfx_dal_model_draw_test.cpp — DALModelDraw (0x19b958): look up the model in
// ModelMap/UseModelMap (reuse a node or create one), then ShowHide(1) +
// SetScreen + set the shared last-model store.
//
// The recording-fixture vtables + seams (gfx_dal_model_fixture.h) capture the
// operation sequence; each test asserts the exact sequence — the byte-exact
// contract. The last test asserts the INTEGRATION: DALModelDraw writes the
// shared last-model store that DALModelGetLast (dal_model_getlast.h) reads —
// ONE store, not two.

#include "gfx_dal_model_fixture.h"

using dgf::gfx::DALModelDraw;
using dgf::gfx::DALModelGetLast;

// ── Test 1: new model (not in ModelMap) -> AssembleTry + Init + ShowHide +
//             SetScreen + setLastModel ───────────────────────────────────────
static void test_draw_new_model() {
    dmf_setup();
    dmf_buildVtables();
    dmf_reset();
    st().meshCount = 1;  // no mesh walk
    DALModelDraw(&st().screen, 1);
    dmf_expect({
        "AssembleTry(1)", "GetMeshCount",  // assembleModelNode + DALModelInit
        "ShowHide(1)", "SetScreen",
    }, "DALModelDraw new model (AssembleTry + Init + ShowHide + SetScreen)");
    // The ModelMap + UseModelMap were updated.
    if (dgf::gfx::g_modelMap.find(1) != dgf::gfx::al::ModelMapPool::NOTFOUND)
        std::printf("[PASS] DALModelDraw inserted into ModelMap\n");
    else
        throw std::runtime_error("DALModelDraw did not insert into ModelMap");
    const size_t useIdx = dgf::gfx::g_useModelMap.find(1);
    if (useIdx != dgf::gfx::al::UseModelMapPool::NOTFOUND &&
        dgf::gfx::g_useModelMap.at(useIdx).refCount == 1)
        std::printf("[PASS] DALModelDraw set UseModelMap refCount=1\n");
    else
        throw std::runtime_error("DALModelDraw did not set UseModelMap refCount=1");
}

// ── Test 2: existing model (reuse a node) -> ShowHide + SetScreen only ──────
static void test_draw_reuse_model() {
    dmf_setup();
    dmf_buildVtables();
    dmf_reset();
    st().meshCount = 1;
    // Pre-populate: model 1 has 1 node, refCount 0.
    dgf::gfx::g_modelMap.insert(1);
    dgf::gfx::g_modelMap.at(0).nodes.push_back(&st().node);
    dgf::gfx::g_useModelMap.insert(1, 0);
    DALModelDraw(&st().screen, 1);
    dmf_expect({
        "ShowHide(1)", "SetScreen",
    }, "DALModelDraw reuse model (no AssembleTry)");
    const size_t useIdx = dgf::gfx::g_useModelMap.find(1);
    if (useIdx != dgf::gfx::al::UseModelMapPool::NOTFOUND &&
        dgf::gfx::g_useModelMap.at(useIdx).refCount == 1)
        std::printf("[PASS] DALModelDraw reuse incremented refCount 0->1\n");
    else
        throw std::runtime_error("DALModelDraw reuse did not increment refCount");
}

// ── Test 3: INTEGRATION — DALModelDraw writes the shared last-model store that
//             DALModelGetLast reads (one store, end-to-end connection). ──────
static void test_draw_sets_getlast() {
    dmf_setup();
    dmf_buildVtables();
    dmf_reset();
    st().meshCount = 1;
    // Precondition: the store is zero (no model yet).
    if (DALModelGetLast() != 0)
        throw std::runtime_error("precondition: last model should be 0");
    DALModelDraw(&st().screen, 1);  // a new model -> the node is &st().node
    const uintptr_t got = DALModelGetLast();
    const uintptr_t want = reinterpret_cast<uintptr_t>(&st().node);
    if (got == want)
        std::printf("[PASS] DALModelDraw -> DALModelGetLast returns the drawn node\n");
    else
        throw std::runtime_error(
            "DALModelDraw did not set the store DALModelGetLast reads");
}

int main() {
    test_draw_new_model();
    test_draw_reuse_model();
    test_draw_sets_getlast();
    std::printf("All gfx_dal_model_draw_test passed.\n");
    return 0;
}
