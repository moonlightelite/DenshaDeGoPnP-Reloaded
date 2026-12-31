// gfx_dal_model_fixture.h — shared recording-fixture for the 4 model-draw DAL
// tests (gfx_dal_model_{init,draw,exec,drawstart}_test.cpp).
//
// The seams (al_*.h + dal_model.h, in dgf::gfx::al) are defined here as
// RECORDING fixtures: each vtable call and seam appends a token to a global
// log. The tests build a crafted scene graph / command, run one DALModel*
// function, and assert the exact operation sequence — the byte-exact contract
// (control flow + the sequence of operations and their arguments) the port
// must preserve.
//
// The scene-graph objects are the port's 64-bit al:: layout structs, so the
// field mapping is exercised end-to-end.

#pragma once

#include "../src/graphics/dal_model.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

namespace al = dgf::gfx::al;  // the al:: types (dgf::gfx::al::ALNode, ...)

// ── The recording log ───────────────────────────────────────────────────────
inline std::vector<std::string>& dmf_log() {
    static std::vector<std::string> log;
    return log;
}
inline void dmf_rec(const char* s) { dmf_log().push_back(s); }
inline void dmf_recf(const char* f, int v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%s(%d)", f, v);
    dmf_log().push_back(buf);
}
inline void dmf_reset() { dmf_log().clear(); }
inline void dmf_expect(const std::vector<std::string>& want, const char* name) {
    if (dmf_log() != want) {
        std::fprintf(stderr, "[FAIL] %s\n  want: ", name);
        for (auto& s : want) std::fprintf(stderr, "%s ", s.c_str());
        std::fprintf(stderr, "\n  got:  ");
        for (auto& s : dmf_log()) std::fprintf(stderr, "%s ", s.c_str());
        std::fprintf(stderr, "\n");
        throw std::runtime_error(name);
    }
    std::printf("[PASS] %s\n", name);
}

// Store a function pointer in a `void*` vtable slot (VFuncO reads it back).
template <typename Fn>
static inline void* dmf_asVoid(Fn fn) { return reinterpret_cast<void*>(fn); }

// ── The scene-graph state ───────────────────────────────────────────────────
struct DmfState {
    // The model node (a model node: its imp has the mesh-walk vtable slots).
    al::ALNode             node{};
    al::ALNodeImp          imp{};
    al::ALVector           vec{};
    al::ALVector           vec2{};       // the linked (2nd) vecObj
    al::ModelMat           mm{};         // imp+0x70
    al::MatStateS          S{};          // mm+0x14
    al::TexHolder          holder{};     // S+0x10
    // The mesh hierarchy.
    al::ALModelImp         model{};
    al::D                  D{};          // model+0x70
    al::A2                 A2{};         // D+0x58
    al::MatWrapper         wrapper{};    // mesh+0x08
    al::ALMesh             mesh{};
    al::MeshMaterialList   T{};          // D+0x2c
    al::ALMaterial         mat{};
    // The texture objects.
    al::ALTextureImp       texImp{};
    al::ALTexture          tex{};        // T0
    al::TexResult          result{};     // CreateTry result
    al::Loadable           loadable{};   // AssembleTry result
    al::Screen             screen{};
    // Vtables (arrays of function pointers; VFuncO indexes them by slot).
    void* nodeVtbl[128]{};
    void* vecVtbl[128]{};
    void* wrapperVtbl[128]{};
    void* matListVtbl[128]{};
    void* matVtbl[128]{};
    void* mmVtbl[128]{};
    void* holderVtbl[128]{};
    void* resultVtbl[128]{};
    void* loadableVtbl[128]{};
    void* texImpVtbl[128]{};
    void* texVtbl[128]{};
    // Controls (the test sets these before running).
    int            meshCount   = 0;          // node-imp GetMeshCount
    uint32_t       wrapperTag  = 0x2020444du;  // MatWrapper GetMaterialTag
    int            matCount    = 0;          // MeshMaterialList GetMeshCount
    al::ALTexture* matTex      = nullptr;    // ALMaterial_GetTexture returns
    int            isEqualsRet = 1;          // ALVectorImp_IsEquals returns
    int32_t        basePrio    = 100;        // ALNodeImp_GetBaseDrawPrio returns
    uint32_t       screenRet   = 0;          // ALNode_GetScreen returns
    float          scale[3]    = {1, 1, 1};  // ALVector GetScale returns
    float          refColorObj[8] = {0};  // custom-colour object (floats at +4)
};
inline DmfState& st() { static DmfState s; return s; }

// ── Vtable fixture functions (each records its call) ────────────────────────
// Node-imp (model node) vtable slots (dal_model.h):
//   69 GetMeshCount  74 GetMesh  80 ShowHide  101 SetDrawPrio
//   107 SetBaseColor  111 SetObjFlag0  112 SetUseScale  118 InvalidateMaterial
static int32_t    dmf_nodeGetMeshCount(al::ALNodeImp*)               { dmf_rec("GetMeshCount"); return st().meshCount; }
static al::ALMesh* dmf_nodeGetMesh(al::ALNodeImp*, int32_t i)        { dmf_recf("GetMesh", i); return &st().mesh; }
static void       dmf_nodeShowHide(al::ALNodeImp*, int32_t v)        { dmf_recf("ShowHide", v); }
static void       dmf_nodeSetDrawPrio(al::ALNodeImp*, int32_t*)      { dmf_rec("SetDrawPrio"); }
static void       dmf_nodeSetBaseColor(al::ALNodeImp*, const float*) { dmf_rec("SetBaseColor"); }
static void       dmf_nodeSetObjFlag0(al::ALNodeImp*, int32_t v)     { dmf_recf("SetObjFlag0", v); }
static void       dmf_nodeSetUseScale(al::ALNodeImp*, uint8_t v)     { dmf_recf("SetUseScale", v); }
static void       dmf_nodeInvalidateMaterial(al::ALNodeImp*)         { dmf_rec("InvalidateMaterial"); }
// ALVector vtable (Invalidate 4, GetScale 15).
static void    dmf_vecInvalidate(al::ALVector*)         { dmf_rec("VecInvalidate"); }
static float*  dmf_vecGetScale(al::ALVector*)           { dmf_rec("GetScale"); return st().scale; }
// MatWrapper vtable (lazy init 0, GetMaterialTag 11).
static void       dmf_wrapperLazyInit(al::MatWrapper* w)        { dmf_rec("WrapperLazyInit"); w->model = &st().model; }
static uint32_t   dmf_wrapperGetMaterialTag(al::MatWrapper*)    { dmf_rec("GetMaterialTag"); return st().wrapperTag; }
// MeshMaterialList vtable (GetMeshCount 15).
static int32_t    dmf_matListGetMeshCount(al::MeshMaterialList*) { dmf_rec("GetMatCount"); return st().matCount; }
// ALMaterial vtable (Begin 3, End 4, SetMode 15, SetTexMode 18, SetBlend 19,
//                    SetModeIndex 26).
static void dmf_matBegin(al::ALMaterial*)                   { dmf_rec("MatBegin"); }
static void dmf_matEnd(al::ALMaterial*)                     { dmf_rec("MatEnd"); }
static void dmf_matSetMode(al::ALMaterial*, int32_t v)      { dmf_recf("SetMode", v); }
static void dmf_matSetTexMode(al::ALMaterial*, int32_t v)   { dmf_recf("SetTexMode", v); }
static void dmf_matSetBlend(al::ALMaterial*, int32_t v)     { dmf_recf("SetBlend", v); }
static void dmf_matSetModeIndex(al::ALMaterial*, int32_t v) { dmf_recf("SetModeIndex", v); }
// ModelMat vtable (SetTexture 20).
static void dmf_mmSetTexture(al::ModelMat*, al::ALTextureImp*, int32_t) { dmf_rec("ModelSetTexture"); }
// TexHolder vtable (lazy init 0).
static void dmf_holderLazyInit(al::TexHolder*)              { dmf_rec("HolderLazyInit"); }
// TexResult vtable (lazy load 0).
static void dmf_resultLazyLoad(al::TexResult*)              { dmf_rec("TexLazyLoad"); }
// Loadable vtable (Load 0).
static void dmf_loadableLoad(al::Loadable* l)               { dmf_rec("Load"); l->node = &st().node; }
// ALTextureImp vtable (0x84/4=52, 0x88/4=53).
static void dmf_texImp52(al::ALTextureImp*, int32_t)        { dmf_rec("TexImp52"); }
static void dmf_texImp53(al::ALTextureImp*, int32_t)        { dmf_rec("TexImp53"); }
// ALTexture (T0) vtable (finalize 0x08/4=2).
static void dmf_texFinalize(al::ALTexture*)                 { dmf_rec("TexFinalize"); }

// ── Build the vtables ───────────────────────────────────────────────────────
inline void dmf_buildVtables() {
    DmfState& s = st();
    std::memset(s.nodeVtbl, 0, sizeof s.nodeVtbl);
    std::memset(s.vecVtbl, 0, sizeof s.vecVtbl);
    std::memset(s.wrapperVtbl, 0, sizeof s.wrapperVtbl);
    std::memset(s.matListVtbl, 0, sizeof s.matListVtbl);
    std::memset(s.matVtbl, 0, sizeof s.matVtbl);
    std::memset(s.mmVtbl, 0, sizeof s.mmVtbl);
    std::memset(s.holderVtbl, 0, sizeof s.holderVtbl);
    std::memset(s.resultVtbl, 0, sizeof s.resultVtbl);
    std::memset(s.loadableVtbl, 0, sizeof s.loadableVtbl);
    std::memset(s.texImpVtbl, 0, sizeof s.texImpVtbl);
    std::memset(s.texVtbl, 0, sizeof s.texVtbl);
    s.nodeVtbl[69]  = dmf_asVoid(dmf_nodeGetMeshCount);
    s.nodeVtbl[74]  = dmf_asVoid(dmf_nodeGetMesh);
    s.nodeVtbl[80]  = dmf_asVoid(dmf_nodeShowHide);
    s.nodeVtbl[101] = dmf_asVoid(dmf_nodeSetDrawPrio);
    s.nodeVtbl[107] = dmf_asVoid(dmf_nodeSetBaseColor);
    s.nodeVtbl[111] = dmf_asVoid(dmf_nodeSetObjFlag0);
    s.nodeVtbl[112] = dmf_asVoid(dmf_nodeSetUseScale);
    s.nodeVtbl[118] = dmf_asVoid(dmf_nodeInvalidateMaterial);
    s.vecVtbl[4]    = dmf_asVoid(dmf_vecInvalidate);
    s.vecVtbl[15]   = dmf_asVoid(dmf_vecGetScale);
    s.wrapperVtbl[0]  = dmf_asVoid(dmf_wrapperLazyInit);
    s.wrapperVtbl[11] = dmf_asVoid(dmf_wrapperGetMaterialTag);
    s.matListVtbl[15] = dmf_asVoid(dmf_matListGetMeshCount);
    s.matVtbl[3]  = dmf_asVoid(dmf_matBegin);
    s.matVtbl[4]  = dmf_asVoid(dmf_matEnd);
    s.matVtbl[15] = dmf_asVoid(dmf_matSetMode);
    s.matVtbl[18] = dmf_asVoid(dmf_matSetTexMode);
    s.matVtbl[19] = dmf_asVoid(dmf_matSetBlend);
    s.matVtbl[26] = dmf_asVoid(dmf_matSetModeIndex);
    s.mmVtbl[20]  = dmf_asVoid(dmf_mmSetTexture);
    s.holderVtbl[0]  = dmf_asVoid(dmf_holderLazyInit);
    s.resultVtbl[0]  = dmf_asVoid(dmf_resultLazyLoad);
    s.loadableVtbl[0] = dmf_asVoid(dmf_loadableLoad);
    s.texImpVtbl[52] = dmf_asVoid(dmf_texImp52);
    s.texImpVtbl[53] = dmf_asVoid(dmf_texImp53);
    s.texVtbl[2]  = dmf_asVoid(dmf_texFinalize);
}

// ── The seam definitions (recording fixtures) — in dgf::gfx::al to match the
//    declarations in the al_*.h / dal_model.h. ───────────────────────────────
namespace dgf { namespace gfx { namespace al {
inline TexResult* ALTextureImp_CreateTry(uint32_t texID) {
    dmf_recf("CreateTry", (int)texID);
    return &st().result;
}
inline void ALNode_SetScreen(ALNode*, void*) { dmf_rec("SetScreen"); }
inline uint32_t ALNode_GetScreen(const ALNode*) { dmf_rec("GetScreen"); return st().screenRet; }
inline int32_t ALNodeImp_GetBaseDrawPrio(const ALNodeImp*) { dmf_rec("GetBaseDrawPrio"); return st().basePrio; }
inline void ALNodeImp_SetQuat(ALNodeImp*, const float*) { dmf_rec("SetQuat"); }
inline void ALNodeImp_SetScale(ALNodeImp*, const float*) { dmf_rec("SetScale"); }
inline void ALNodeImp_SetScaleF(ALNodeImp*, float) { dmf_rec("SetScaleF"); }
inline int32_t ALVectorImp_IsEquals(const float*, const float*) { dmf_rec("IsEquals"); return st().isEqualsRet; }
inline ALMaterial* ALModelImp_GetMeshMaterial(ALModelImp*, uint32_t u) { dmf_recf("GetMeshMaterial", (int)u); return &st().mat; }
inline ALTexture* ALMaterial_GetTexture(ALMaterial*, uint32_t) { dmf_rec("GetTexture"); return st().matTex; }
inline void ALMaterial_SetTexture(ALMaterial*, ALTexture*) { dmf_rec("MatSetTexture"); }
inline Loadable* ALAssemble_AssembleTry(int, uint32_t modelID, bool) { dmf_recf("AssembleTry", (int)modelID); return &st().loadable; }
inline void ALUpdaterImp_Destroy(ALNodeImp*) { dmf_rec("Destroy"); }
}}}  // namespace dgf::gfx::al

// ── Scene-graph setup (reset to a known state before each test) ─────────────
inline void dmf_setup() {
    DmfState& s = st();
    s.node.imp   = &s.imp;
    s.imp.vtable = s.nodeVtbl;
    s.imp.vec    = &s.vec;
    s.imp.modelMat = &s.mm;
    s.imp.quiescent = 0;  // 0 => Destroy is allowed
    s.vec.vtable = s.vecVtbl;
    s.vec.data[0] = s.vec.data[1] = s.vec.data[2] = 0;
    s.vec.linked = nullptr;
    s.vec.flags  = 0;
    s.vec2.vtable = s.vecVtbl;
    s.vec2.linked = nullptr;
    s.vec2.flags  = 0;
    s.mm.vtable  = s.mmVtbl;
    s.mm.S       = &s.S;
    s.mm.screenHolder = nullptr;
    s.S.w        = 0;
    s.S.texHolder = &s.holder;
    s.S.flags    = 0;
    s.S.customColor = nullptr;
    s.holder.vtable = s.holderVtbl;
    s.holder.currentTex = nullptr;
    s.model.vtable = s.nodeVtbl;
    s.model.d    = &s.D;
    s.D.t        = &s.T;
    s.D.a        = &s.A2;
    s.A2.matArray = &s.mat;
    s.wrapper.vtable = s.wrapperVtbl;
    s.wrapper.model = &s.model;
    s.mesh.vtable  = s.nodeVtbl;
    s.mesh.matWrapper = &s.wrapper;
    s.T.vtable     = s.matListVtbl;
    s.mat.vtable   = s.matVtbl;
    s.mat.modeWord = 0;
    s.mat.texture  = nullptr;
    s.texImp.vtable = s.texImpVtbl;
    s.texImp.id     = 0;
    s.texImp.flagByte = 0;
    s.tex.vtable   = s.texVtbl;
    s.tex.imp      = &s.texImp;
    s.result.vtable = s.resultVtbl;
    s.result.texture = &s.tex;
    s.loadable.vtable = s.loadableVtbl;
    s.loadable.node = &s.node;  // AssembleTry -> node (not null, no Load)
    s.screen.vtable = s.nodeVtbl;
    s.screen.id     = 0;
    // Controls.
    s.meshCount   = 0;
    s.wrapperTag  = 0x2020444du;
    s.matCount    = 0;
    s.matTex      = nullptr;
    s.isEqualsRet = 1;
    s.basePrio    = 100;
    s.screenRet   = 0;
    s.scale[0] = s.scale[1] = s.scale[2] = 1;
    std::memset(s.refColorObj, 0, sizeof s.refColorObj);
    // Reset the process-globals the DAL functions read.
    dgf::gfx::g_modelMap.clear();
    dgf::gfx::g_useModelMap.clear();
    dgf::gfx::g_modelDestroyList.clear();
    dgf::gfx::clearModelCommands();
    dgf::gfx::setLastModel(0);
    dgf::gfx::g_modelDummyTexImp = {};
    dgf::gfx::g_nodeType      = 0x2020444du;
    dgf::gfx::g_mapScreen     = {nullptr, 0};
    dgf::gfx::g_alDMapScreen  = &dgf::gfx::g_mapScreen;
    dgf::gfx::g_lightColor[0] = dgf::gfx::g_lightColor[1] =
        dgf::gfx::g_lightColor[2] = dgf::gfx::g_lightColor[3] = 1;
    dgf::gfx::g_white[0] = dgf::gfx::g_white[1] =
        dgf::gfx::g_white[2] = dgf::gfx::g_white[3] = 1;
    dgf::gfx::g_convTextureUse16 = 0;
    dgf::gfx::g_gameStatus0x354  = 0;
    dgf::gfx::g_one[0] = dgf::gfx::g_one[1] = dgf::gfx::g_one[2] = 1;
}
