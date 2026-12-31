// gfx_dal_model_exec_test.cpp — DALModelExecCommand (0x19be54): Phase 1 processes
// ModelDestroyList (reverse), Phase 2 processes ModelCommandList (DALModelDraw +
// colour/scale/pos/quat + material gate + texID), then clears both lists.
//
// The recording-fixture vtables + seams (gfx_dal_model_fixture.h) capture the
// operation sequence; each test asserts the exact sequence — the byte-exact
// contract.

#include "gfx_dal_model_fixture.h"

using dgf::gfx::DALModelExecCommand;
using dgf::gfx::DALModelAdd;
using dgf::gfx::DALModelCommand;

// ── Test 1: empty (no destroy, no commands) -> no operations ────────────────
static void test_exec_empty() {
    dmf_setup();
    dmf_buildVtables();
    dmf_reset();
    DALModelExecCommand();
    dmf_expect({}, "DALModelExecCommand empty (no operations)");
}

// ── Test 2: destroy a quiescent model (Phase 1, full removal) ───────────────
static void test_exec_destroy() {
    dmf_setup();
    dmf_buildVtables();
    dmf_reset();
    // Pre-populate: model 1 has 1 node, refCount 1.
    dgf::gfx::g_modelMap.insert(1);
    dgf::gfx::g_modelMap.at(0).nodes.push_back(&st().node);
    dgf::gfx::g_useModelMap.insert(1, 1);
    // Mark model 1, node 0 for destroy (quiescent => Destroy is called).
    dgf::gfx::g_modelDestroyList.push_back(1);
    dgf::gfx::g_modelDestroyList.push_back(0);
    st().imp.quiescent = 0;
    DALModelExecCommand();
    dmf_expect({"Destroy"}, "DALModelExecCommand destroy quiescent model");
    if (dgf::gfx::g_modelMap.find(1) == dgf::gfx::al::ModelMapPool::NOTFOUND)
        std::printf("[PASS] destroy removed the model from ModelMap\n");
    else
        throw std::runtime_error("destroy did not remove the model");
    if (dgf::gfx::g_useModelMap.find(1) == dgf::gfx::al::UseModelMapPool::NOTFOUND)
        std::printf("[PASS] destroy removed the use entry\n");
    else
        throw std::runtime_error("destroy did not remove the use entry");
    if (dgf::gfx::g_modelDestroyList.empty())
        std::printf("[PASS] destroy cleared the destroy list\n");
    else
        throw std::runtime_error("destroy did not clear the destroy list");
}

// ── Test 3: basic command (colour+scale+pos+quat, no material/tex change) ───
static void test_exec_basic() {
    dmf_setup();
    dmf_buildVtables();
    dmf_reset();
    st().meshCount = 1;  // no mesh walk in DALModelInit
    DALModelCommand c{};
    c.winGroupPtr = 0;
    c.modelDataPtr = 1;
    c.posX = 1; c.posY = 2; c.posZ = 3;
    c.scaleX = 1; c.scaleY = 1; c.scaleZ = 1;
    c.quatX = 0; c.quatY = 0; c.quatZ = 0; c.quatW = 1;
    c.colorR = 0.5f; c.colorG = 0.5f; c.colorB = 0.5f; c.colorA = 1.0f;
    c.flag48 = 0; c.flag4C = 0; c.flag50 = 0; c.flag51 = 0; c.flag52 = 0;
    DALModelAdd(c);
    DALModelExecCommand();
    dmf_expect({
        // DALModelDraw (new model): AssembleTry + Init (no walk) + ShowHide + SetScreen.
        "AssembleTry(1)", "GetMeshCount", "ShowHide(1)", "SetScreen",
        // Colour: white != (0.5,0.5,0.5,1) -> SetBaseColor.
        "SetBaseColor",
        // Scale: flag52=0 -> GetScale + IsEquals (==1, no SetScaleF).
        "GetScale", "IsEquals",
        // Position + vec flags + quat: Invalidate (flags&1==0) + SetQuat.
        "VecInvalidate", "SetQuat",
    }, "DALModelExecCommand basic (colour+scale+pos+quat)");
}

// ── Test 4: material gate (flag4C changed) on a reused model ────────────────
static void test_exec_material_gate() {
    dmf_setup();
    dmf_buildVtables();
    dmf_reset();
    st().meshCount = 2;  // the material gate mesh walk runs for i=1
    st().matCount  = 1;
    st().matTex    = nullptr;
    st().S.w       = 0;  // curFlag10 = 0
    // Pre-populate (so DALModelDraw reuses the model: no AssembleTry, no Init).
    dgf::gfx::g_modelMap.insert(1);
    dgf::gfx::g_modelMap.at(0).nodes.push_back(&st().node);
    dgf::gfx::g_useModelMap.insert(1, 0);
    DALModelCommand c{};
    c.winGroupPtr = 0;
    c.modelDataPtr = 1;
    c.posX = 0; c.posY = 0; c.posZ = 0;
    c.scaleX = 1; c.scaleY = 1; c.scaleZ = 1;
    c.quatX = 0; c.quatY = 0; c.quatZ = 0; c.quatW = 1;
    c.colorR = 1; c.colorG = 1; c.colorB = 1; c.colorA = 1;  // white -> no SetBaseColor
    c.flag48 = 0; c.flag4C = 1;  // changed -> material gate
    c.flag50 = 0; c.flag51 = 0; c.flag52 = 0;
    DALModelAdd(c);
    DALModelExecCommand();
    dmf_expect({
        // DALModelDraw (reuse): ShowHide + SetScreen.
        "ShowHide(1)", "SetScreen",
        // Scale: flag52=0 -> GetScale + IsEquals.
        "GetScale", "IsEquals",
        // Position + vec flags + quat.
        "VecInvalidate", "SetQuat",
        // Material gate (flag4C=1 != curFlag10=0): InvalidateMaterial + mesh walk
        // (set modeWord + SetMode(flag4C!=1)=SetMode(0)) + draw-prio.
        "InvalidateMaterial", "GetMeshCount",
        "GetMesh(1)", "GetMaterialTag", "GetMesh(1)", "GetMaterialTag",
        "GetMatCount",
        "GetMeshMaterial(0)", "MatBegin", "MatEnd",            // set modeWord
        "GetMeshMaterial(0)", "MatBegin", "SetMode(0)", "MatEnd",
        "GetMatCount",
        "GetBaseDrawPrio", "SetDrawPrio",
    }, "DALModelExecCommand material gate (flag4C changed)");
    if (st().mat.modeWord == 0x10000000u)
        std::printf("[PASS] material gate set modeWord flag10=1\n");
    else
        throw std::runtime_error("material gate did not set modeWord");
}

int main() {
    test_exec_empty();
    test_exec_destroy();
    test_exec_basic();
    test_exec_material_gate();
    std::printf("All gfx_dal_model_exec_test passed.\n");
    return 0;
}
