// gfx_dal_model_drawstart_test.cpp — DALModelDrawStart (0x19b1ac): the
// frame-boundary. For each model in ModelMap (entry order), mark nodes
// [refCount, nodeCount) in ModelDestroyList; then zero every UseModelMap
// refcount.
//
// This is a pure map-manipulation function (no vtable calls / seams), so the
// recording log stays empty; the tests assert the resulting MAP state.

#include "gfx_dal_model_fixture.h"

using dgf::gfx::DALModelDrawStart;

// ── Test 1: a model with refCount < nodeCount -> mark the excess nodes ──────
static void test_drawstart_marks_excess() {
    dmf_setup();
    dmf_buildVtables();
    dmf_reset();
    // model 1 has 3 nodes, refCount 2 -> node 2 is marked for destroy.
    dgf::gfx::g_modelMap.insert(1);
    dgf::gfx::g_modelMap.at(0).nodes.push_back(&st().node);
    dgf::gfx::g_modelMap.at(0).nodes.push_back(&st().node);
    dgf::gfx::g_modelMap.at(0).nodes.push_back(&st().node);
    dgf::gfx::g_useModelMap.insert(1, 2);
    DALModelDrawStart();
    dmf_expect({}, "DALModelDrawStart no vtable/seam operations");
    const auto& dl = dgf::gfx::g_modelDestroyList;
    if (dl.size() == 2 && dl[0] == 1 && dl[1] == 2)
        std::printf("[PASS] drawstart marked (model 1, node 2) for destroy\n");
    else
        throw std::runtime_error("drawstart marked the wrong nodes");
    const size_t useIdx = dgf::gfx::g_useModelMap.find(1);
    if (useIdx != dgf::gfx::al::UseModelMapPool::NOTFOUND &&
        dgf::gfx::g_useModelMap.at(useIdx).refCount == 0)
        std::printf("[PASS] drawstart zeroed the UseModelMap refcount\n");
    else
        throw std::runtime_error("drawstart did not zero the refcount");
}

// ── Test 2: a model with refCount == nodeCount -> nothing marked ────────────
static void test_drawstart_all_retained() {
    dmf_setup();
    dmf_buildVtables();
    dmf_reset();
    // model 1 has 1 node, refCount 1 -> nothing marked.
    dgf::gfx::g_modelMap.insert(1);
    dgf::gfx::g_modelMap.at(0).nodes.push_back(&st().node);
    dgf::gfx::g_useModelMap.insert(1, 1);
    DALModelDrawStart();
    dmf_expect({}, "DALModelDrawStart all-retained (nothing marked)");
    if (dgf::gfx::g_modelDestroyList.empty())
        std::printf("[PASS] drawstart marked nothing (all retained)\n");
    else
        throw std::runtime_error("drawstart marked a retained node");
    const size_t useIdx = dgf::gfx::g_useModelMap.find(1);
    if (useIdx != dgf::gfx::al::UseModelMapPool::NOTFOUND &&
        dgf::gfx::g_useModelMap.at(useIdx).refCount == 0)
        std::printf("[PASS] drawstart zeroed the refcount (all retained)\n");
    else
        throw std::runtime_error("drawstart did not zero the refcount");
}

// ── Test 3: no models -> no operations ──────────────────────────────────────
static void test_drawstart_empty() {
    dmf_setup();
    dmf_buildVtables();
    dmf_reset();
    DALModelDrawStart();
    dmf_expect({}, "DALModelDrawStart empty (no models)");
    if (dgf::gfx::g_modelDestroyList.empty())
        std::printf("[PASS] drawstart empty: no destroy list\n");
    else
        throw std::runtime_error("drawstart empty: unexpected destroy list");
}

int main() {
    test_drawstart_marks_excess();
    test_drawstart_all_retained();
    test_drawstart_empty();
    std::printf("All gfx_dal_model_drawstart_test passed.\n");
    return 0;
}
