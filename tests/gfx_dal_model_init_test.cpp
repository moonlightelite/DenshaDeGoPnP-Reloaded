// gfx_dal_model_init_test.cpp — DALModelInit (0x198f64): the mesh-walk that sets
// the texture mode + blend per mesh-material (and finally SetModeIndex(2)).
//
// The recording-fixture vtables + seams (gfx_dal_model_fixture.h) capture the
// operation sequence; each test asserts the exact sequence — the byte-exact
// contract (control flow + operations + arguments).
//
// Note: the mesh-material loop condition `u < GetMatCount()` is evaluated once
// per iteration, so for matCount=1 GetMatCount is called TWICE (the u=0
// condition passes, the u=1 condition fails).

#include "gfx_dal_model_fixture.h"

using dgf::gfx::DALModelInit;

// ── Test 1: meshCount=1 -> no mesh walk (mesh 0 is skipped) ─────────────────
static void test_init_empty() {
    dmf_setup();
    dmf_buildVtables();
    dmf_reset();
    st().meshCount = 1;
    DALModelInit(&st().node);
    dmf_expect({"GetMeshCount"}, "DALModelInit meshCount=1 (no walk)");
}

// ── Test 2: one mesh (i=1), null texture -> the SetTexMode(0) fallback ──────
static void test_init_null_texture() {
    dmf_setup();
    dmf_buildVtables();
    dmf_reset();
    st().meshCount = 2;       // loop runs for i=1 only
    st().matCount  = 1;       // the mesh has 1 material
    st().matTex    = nullptr; // GetTexture returns null
    DALModelInit(&st().node);
    dmf_expect({
        "GetMeshCount",
        "GetMesh(1)", "GetMaterialTag",            // first type check
        "GetMesh(1)", "GetMaterialTag",            // redundant re-fetch + check
        "GetMatCount",                             // u=0 loop condition
        "GetMeshMaterial(0)", "MatBegin", "GetTexture",
        "MatEnd",                                  // tex == null
        "GetMeshMaterial(0)", "MatBegin", "SetTexMode(0)", "MatEnd",
        "GetMeshMaterial(0)", "MatBegin", "SetModeIndex(2)", "MatEnd",
        "GetMatCount",                             // u=1 loop condition (fails)
    }, "DALModelInit null texture (SetTexMode(0) fallback)");
}

// ── Test 3: one mesh (i=1), use-alpha texture -> SetTexMode(1) + SetBlend ───
static void test_init_use_alpha() {
    dmf_setup();
    dmf_buildVtables();
    dmf_reset();
    st().meshCount = 2;        // loop runs for i=1 only
    st().matCount  = 1;        // the mesh has 1 material
    st().matTex    = &st().tex; // GetTexture returns the texture
    st().texImp.flagByte = 0x40; // IsUseAlpha = 1
    DALModelInit(&st().node);
    dmf_expect({
        "GetMeshCount",
        "GetMesh(1)", "GetMaterialTag",            // first type check
        "GetMesh(1)", "GetMaterialTag",            // redundant re-fetch + check
        "GetMatCount",                             // u=0 loop condition
        "GetMeshMaterial(0)", "MatBegin", "GetTexture",
        "GetMeshMaterial(0)", "MatBegin", "GetTexture",  // use-alpha probe
        "MatEnd", "MatEnd",                        // end probe + end first
        "GetMeshMaterial(0)", "MatBegin", "SetTexMode(1)", "MatEnd",
        "GetMeshMaterial(0)", "MatBegin", "SetBlend(128)", "MatEnd",
        "GetMeshMaterial(0)", "MatBegin", "SetModeIndex(2)", "MatEnd",
        "GetMatCount",                             // u=1 loop condition (fails)
    }, "DALModelInit use-alpha (SetTexMode(1) + SetBlend(0x80))");
}

// ── Test 4: one mesh whose wrapper tag != g_nodeType -> skipped ─────────────
static void test_init_type_mismatch() {
    dmf_setup();
    dmf_buildVtables();
    dmf_reset();
    st().meshCount  = 2;
    st().wrapperTag = 0xdeadbeefu;  // != g_nodeType (0x2020444d) -> skip
    DALModelInit(&st().node);
    dmf_expect({
        "GetMeshCount",
        "GetMesh(1)", "GetMaterialTag",            // first type check (mismatch)
    }, "DALModelInit wrapper type mismatch (skip)");
}

int main() {
    test_init_empty();
    test_init_null_texture();
    test_init_use_alpha();
    test_init_type_mismatch();
    std::printf("All gfx_dal_model_init_test passed.\n");
    return 0;
}
