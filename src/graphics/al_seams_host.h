// src/graphics/al_seams_host.h — the LIVE host definitions of the AL framework
// seams (al_node.h / al_model.h / al_material.h / al_texture.h / dal_model.h)
// + the retained-model host state the seams drive: the host vtables (the
// retained-state setters/getters the 4 DALModel* functions dispatch through),
// the model-node factory (AssembleTry), the texture registry (CreateTry), and
// the per-node state records the original's 32-bit engine objects (the
// posture / model-mat / screen-manager) hold but the port's minimal 64-bit
// structs do not model.
//
// ── What this file is ───────────────────────────────────────────────────────
// The byte-exact tests (tests/gfx_dal_model_*_test.cpp) define the seams as
// RECORDING fixtures. This file defines them as the REAL host implementations:
// the port's 4 DALModel* functions (dal_model.h) run live in main.cpp against
// these. The host and each test are separate programs, so the two definitions
// never meet (no ODR conflict).
//
// ── Porting conventions (matching object_exec.h / the al_*.h headers) ──────
// * 32-bit layout in comments; 64-bit re-implementation. What is preserved is
//   BEHAVIOUR (control flow + the exact op sequence + arguments), verified
//   against Ghidra program `dgf` (image base 0x8000).
// * VTABLE calls go through VFuncO (slot = byteOff/4). The host vtables below
//   are the real slot functions (retained-state storage); the byte-exact test
//   binds recording-fixture vtables instead.
//
// ── Seam source addresses (Ghidra `dgf`, verified) ──────────────────────────
//   ALNode::SetScreen          0x251ee4  imp->vtable[0x19c/4=103](imp, screen+4)
//   ALNode::GetScreen          0x251ec4  tm = ModelMat+0x18; id @tm+0x128; lazy init vtable[0]
//   ALNodeImp::GetBaseDrawPrio 0x256cc8  (out, imp): idx = ushort @ModelMat+0x06 x0x10;
//                                           tm = ModelMat+0x18: near @+0x6c, base @+0x70,
//                                           a @+0x74, b @+0x78; 4-branch mapping (below)
//   ALNodeImp::SetQuat         0x2554bc  (imp, quat): store quat @posture+0xb4/+0xbc;
//                                           posture+0xc0 word: if !(bit1) vtable[4] + |=0x22;
//                                           linked+0x30 byte = (x&0xbf)|0x40
//   ALNodeImp::SetScale        0x252cd0  (imp, f*): posture->vtable[8](x,y,z)
//   ALNodeImp::SetScaleF       0x252ae8  (imp, f):  posture->vtable[8](s,s,s)
//   ALVectorImp::IsEquals      0x281c88  strict per-component float equality
//   ALModelImp::GetMeshMaterial 0x32d2cc *( *( *( *(model+0x70)+0x58)+0x18) + u*4 )
//   ALMaterial::GetTexture     0x2a6650  holder = the slot's holder (slot 0 = mat+0x10 in
//                                           the port; 32-bit original reads it from the
//                                           material's table slot (slot+4)); tex = holder+0x40;
//                                           if (tex) return tex; holder->vtable[0](holder); return
//   ALMaterial::SetTexture     0x2a666c  imp = tex ? *(tex+4) : 0; mat->vtable[0x30/4=12](mat, imp)
//   ALTextureImp::CreateTry    0x29a130  ShareList.Find(texID); found: retain + return;
//                                           else CreateDirectTry (stream loader)
//   ALAssemble::AssembleTry    0x2a9414  build/look up the node for modelID (UserHandlers
//                                           table / archive search)
//   ALUpdaterImp::Destroy      0x24a374  flag |=0x800; child notify (vtable[8]);
//                                           unregister (vtable[58]); flag=(flag&~0x108)|0x1000;
//                                           vtable[56]; recycle into the 0x100-slot pool

#pragma once

#include "dal_model.h"   // the al:: types + the 4 DALModel* functions + VFuncO
#include "al_stream_imp.h"  // the stream/archive port functions + context struct

#include <memory>
#include <unordered_map>

namespace dgf {
namespace gfx {
namespace al {

// ══ Host retained-model state ═══════════════════════════════════════════════

// Per-node render state + the fields the original keeps in the 32-bit posture
// / model-mat / screen-manager objects (32-bit offsets in the comments; the
// port's minimal ALVector / ModelMat structs do not model them).
struct HostNodeState {
    // The node's transform (the original's posture object = the port's vec).
    float    quat[4]       = {0, 0, 0, 1}; // posture+0xb4 (x,y) / +0xbc (z,w)
    float    scale[3]      = {1, 1, 1};    // the posture scale (posture vtable[8])
    // GetBaseDrawPrio's inputs (0x256cc8):
    uint16_t prioIdx       = 0;            // the ushort @ModelMat+0x06 (x0x10)
    int32_t  depthNear     = 0;            // tm+0x6c
    int32_t  depthBase     = 0;            // tm+0x70
    int32_t  depthA        = 0;            // tm+0x74
    int32_t  depthB        = 0;            // tm+0x78
    // The retained render state (the node-imp vtable slot setters).
    int32_t  drawPrio      = 0;            // SetDrawPrio (slot 101) — the *prio
    bool     visible       = true;         // ShowHide (slot 80)
    float    baseColor[4]   = {1, 1, 1, 1}; // SetBaseColor (slot 107)
    int32_t  objFlag0      = 0;            // SetObjFlag0 (slot 111)
    uint8_t  useScale      = 0;            // SetUseScale (slot 112)
    bool     matInvalid    = false;        // InvalidateMaterial (slot 118)
    bool     transformDirty = false;       // vec Invalidate (slot 4)
    ALTextureImp* modelTexImp = nullptr;   // model SetTexture (ModelMat slot 20)
    bool     destroyed     = false;        // ALUpdaterImp_Destroy
};

// Per-material state (the ALMaterial vtable slot setters; the port models
// only modeWord in the struct).
struct HostMatState {
    bool            inTxn      = false;   // Begin (3) / End (4)
    int32_t         mode       = 0;       // SetMode (15)
    int32_t         texMode    = 0;       // SetTexMode (18)
    int32_t         blend      = 0;       // SetBlend (19)
    int32_t         modeIndex  = 0;       // SetModeIndex (26)
    ALTextureImp*   currentImp = nullptr; // SetTexture (12)
};

// The model definition — the per-modelID SHARED objects (the original's
// class-level model: every node instance of a modelID shares the model, the
// material array, and the per-material holders).
struct HostModelDef {
    ALModelImp       model;
    D                d;
    A2               a2;
    MeshMaterialList matList;
    std::vector<ALMaterial> mats;
    std::vector<TexHolder>  matHolders;  // slot-0 holder per material
    std::vector<HostMatState> matState;
    int32_t  materialCount = 0;
    uint32_t materialTag   = 0x2020444du; // MatWrapper GetMaterialTag
};

// A retained model node (one instance; DALModelDraw's node list holds them,
// the original's ModelMap nodes vector).
struct HostModelNode {
    ALNode         node;
    ALNodeImp      imp;
    ALVector       vec;
    ALVector       vecLinked;   // vec.linked (the 2nd vecObj)
    ModelMat       mm;
    MatStateS      S;
    TexHolder      holder;      // S.texHolder (the node's current texture)
    Loadable       loadable;    // the AssembleTry result
    std::vector<ALMesh>     meshes;
    std::vector<MatWrapper> wrappers;
    HostNodeState  state;
    uint32_t       modelID   = 0;
    int32_t        meshCount = 0;
    HostModelDef*  def       = nullptr;
};

// The texture registry entry (the CreateTry result + the T0/imp pair).
struct HostTexture {
    ALTextureImp imp;
    ALTexture    t0;
    TexResult    result;
    bool         finalized = false;   // the T0 finalize (slot 2) marker
};

// The node blueprint (hostRegisterModel: what a modelID's node contains).
struct HostBlueprint {
    int32_t        meshCount     = 0;
    uint32_t       materialTag   = 0x2020444du;
    int32_t        materialCount = 0;
    std::vector<uint32_t> matTexID;     // per material: slot-0 texture ID (0 = none)
    std::vector<uint32_t> matModeWord;  // per material: initial modeWord
};

// ── The registries (function-local statics; the codebase's process-global
//    idiom, cf. modelCommandList() / g_modelMap) ─────────────────────────────
inline std::unordered_map<uint32_t, HostBlueprint>& hostBlueprints() {
    static std::unordered_map<uint32_t, HostBlueprint> m;
    return m;
}
inline std::unordered_map<uint32_t, std::unique_ptr<HostModelDef>>& hostModelDefs() {
    static std::unordered_map<uint32_t, std::unique_ptr<HostModelDef>> m;
    return m;
}
inline std::unordered_map<uint32_t, std::vector<HostModelNode*>>& hostNodeList() {
    static std::unordered_map<uint32_t, std::vector<HostModelNode*>> m;
    return m;
}
inline std::unordered_map<uint32_t, std::unique_ptr<HostTexture>>& hostTextures() {
    static std::unordered_map<uint32_t, std::unique_ptr<HostTexture>> m;
    return m;
}
// Reverse maps (the vtable slot functions resolve their owner object).
inline std::unordered_map<const void*, HostModelNode*>& hostImpToNode() {
    static std::unordered_map<const void*, HostModelNode*> m;
    return m;
}
inline std::unordered_map<const void*, HostModelNode*>& hostVecToNode() {
    static std::unordered_map<const void*, HostModelNode*> m;
    return m;
}
inline std::unordered_map<const void*, HostModelDef*>& hostWrapperToDef() {
    static std::unordered_map<const void*, HostModelDef*> m;
    return m;
}
inline std::unordered_map<const void*, HostModelNode*>& hostMMToNode() {
    static std::unordered_map<const void*, HostModelNode*> m;
    return m;
}
inline std::unordered_map<const void*, std::pair<HostModelDef*, int32_t>>& hostMatToDef() {
    static std::unordered_map<const void*, std::pair<HostModelDef*, int32_t>> m;
    return m;
}
inline std::unordered_map<const void*, HostModelDef*>& hostMatListToDef() {
    static std::unordered_map<const void*, HostModelDef*> m;
    return m;
}
inline std::unordered_map<const ALTextureImp*, ALTexture*>& hostT0OfImp() {
    static std::unordered_map<const ALTextureImp*, ALTexture*> m;
    return m;
}
struct HostHolderCtx { HostModelNode* node; uint32_t texID; };  // node != null: the node holder
inline std::unordered_map<const void*, HostHolderCtx>& hostHolderCtx() {
    static std::unordered_map<const void*, HostHolderCtx> m;
    return m;
}
// Forward declaration (defined below; the holder lazy init resolves a
// bound texture ID through it).
inline HostTexture* hostFindTexture(uint32_t texID);

// ── Owner lookups ───────────────────────────────────────────────────────────
// hostNodeOfImp: the retained node owning `imp` (public; the test asserts
// the retained state through it).
inline HostModelNode* hostNodeOfImp(const ALNodeImp* imp) {
    auto it = hostImpToNode().find(imp);
    return it == hostImpToNode().end() ? nullptr : it->second;
}
static HostModelNode* hVecOfVec(const ALVector* vec) {
    auto it = hostVecToNode().find(vec);
    return it == hostVecToNode().end() ? nullptr : it->second;
}
static HostMatState* hMatState(ALMaterial* mat) {
    auto it = hostMatToDef().find(mat);
    if (it == hostMatToDef().end()) return nullptr;
    auto& pr = it->second;
    return &pr.first->matState[static_cast<size_t>(pr.second)];
}
static ALTexture* hT0OfImp(ALTextureImp* imp) {
    if (imp == nullptr) return nullptr;
    auto it = hostT0OfImp().find(imp);
    return it == hostT0OfImp().end() ? nullptr : it->second;
}

// ── The host vtable slot functions (the retained-state setters/getters) ─────
// Node-imp (model node) vtable slots (dal_model.h):
//   69 GetMeshCount  74 GetMesh  80 ShowHide  101 SetDrawPrio
//   107 SetBaseColor  111 SetObjFlag0  112 SetUseScale  118 InvalidateMaterial
static int32_t hNodeGetMeshCount(ALNodeImp* imp) {
    HostModelNode* n = hostNodeOfImp(imp);
    return n != nullptr ? n->meshCount : 0;
}
static ALMesh* hNodeGetMesh(ALNodeImp* imp, int32_t i) {
    HostModelNode* n = hostNodeOfImp(imp);
    if (n == nullptr || i < 0 || i >= n->meshCount) return nullptr;
    return &n->meshes[static_cast<size_t>(i)];
}
static void hNodeShowHide(ALNodeImp* imp, int32_t v) {
    if (HostModelNode* n = hostNodeOfImp(imp)) n->state.visible = (v != 0);
}
static void hNodeSetDrawPrio(ALNodeImp* imp, int32_t* prio) {
    if (HostModelNode* n = hostNodeOfImp(imp))
        if (prio != nullptr) n->state.drawPrio = *prio;
}
static void hNodeSetBaseColor(ALNodeImp* imp, const float* c) {
    if (HostModelNode* n = hostNodeOfImp(imp))
        if (c != nullptr)
            for (int k = 0; k < 4; k++) n->state.baseColor[k] = c[k];
}
static void hNodeSetObjFlag0(ALNodeImp* imp, int32_t v) {
    if (HostModelNode* n = hostNodeOfImp(imp)) n->state.objFlag0 = v;
}
static void hNodeSetUseScale(ALNodeImp* imp, uint8_t v) {
    if (HostModelNode* n = hostNodeOfImp(imp)) n->state.useScale = v;
}
static void hNodeInvalidateMaterial(ALNodeImp* imp) {
    if (HostModelNode* n = hostNodeOfImp(imp)) n->state.matInvalid = true;
}
// ALVector vtable slots: 4 Invalidate, 15 GetScale.
static void hVecInvalidate(ALVector* vec) {
    if (HostModelNode* n = hVecOfVec(vec)) n->state.transformDirty = true;
}
static float* hVecGetScale(ALVector* vec) {
    HostModelNode* n = hVecOfVec(vec);
    return n != nullptr ? n->state.scale : g_one;  // unknown vec: identity scale
}
// MatWrapper vtable slots: 0 lazy init, 11 GetMaterialTag.
static void hWrapperLazyInit(MatWrapper* w) {
    if (w == nullptr) return;
    auto it = hostWrapperToDef().find(w);
    if (it != hostWrapperToDef().end()) w->model = &it->second->model;  // idempotent
}
static uint32_t hWrapperGetMaterialTag(MatWrapper* w) {
    auto it = hostWrapperToDef().find(w);
    return it == hostWrapperToDef().end() ? 0u : it->second->materialTag;
}
// MeshMaterialList vtable slot: 15 GetMeshCount.
static int32_t hMatListGetMeshCount(MeshMaterialList* t) {
    auto it = hostMatListToDef().find(t);
    return it == hostMatListToDef().end() ? 0 : it->second->materialCount;
}
// ALMaterial vtable slots: 3 Begin, 4 End, 12 SetTexture, 15 SetMode,
// 18 SetTexMode, 19 SetBlend, 26 SetModeIndex.
static void hMatBegin(ALMaterial* mat)    { if (HostMatState* s = hMatState(mat)) s->inTxn = true; }
static void hMatEnd(ALMaterial* mat)      { if (HostMatState* s = hMatState(mat)) s->inTxn = false; }
static void hMatSetMode(ALMaterial* mat, int32_t v)    { if (HostMatState* s = hMatState(mat)) s->mode = v; }
static void hMatSetTexMode(ALMaterial* mat, int32_t v) { if (HostMatState* s = hMatState(mat)) s->texMode = v; }
static void hMatSetBlend(ALMaterial* mat, int32_t v)   { if (HostMatState* s = hMatState(mat)) s->blend = v; }
static void hMatSetModeIndex(ALMaterial* mat, int32_t v) { if (HostMatState* s = hMatState(mat)) s->modeIndex = v; }
static void hMatSetTexture(ALMaterial* mat, ALTextureImp* imp) {
    // The original stores the texture on the material (GetTexture reads it
    // back). Host: the material's slot-0 holder + the host state.
    if (HostMatState* s = hMatState(mat)) s->currentImp = imp;
    auto* holder = reinterpret_cast<TexHolder*>(mat->texture);
    if (holder != nullptr) holder->currentTex = hT0OfImp(imp);
}
// ModelMat vtable slot: 20 SetTexture.
static void hMMSetTexture(ModelMat* mm, ALTextureImp* imp, int32_t slot) {
    auto it = hostMMToNode().find(mm);
    if (it != hostMMToNode().end()) it->second->state.modelTexImp = imp;
    (void)slot;
}
// TexHolder vtable slot: 0 lazy init.
static void hHolderLazyInit(TexHolder* holder) {
    // The original's lazy init resolves the holder's current texture.
    // Host: the node holder resolves from the node's model texture
    // (state.modelTexImp); the material holder from its bound texture ID
    // (the blueprint).
    auto it = hostHolderCtx().find(holder);
    if (it == hostHolderCtx().end()) return;
    const HostHolderCtx& ctx = it->second;
    ALTexture* t0 = nullptr;
    if (ctx.node != nullptr)
        t0 = hT0OfImp(ctx.node->state.modelTexImp);
    else if (ctx.texID != 0) {
        auto* tex = hostFindTexture(ctx.texID);
        if (tex != nullptr) t0 = &tex->t0;
    }
    holder->currentTex = t0;
}
// TexResult vtable slot: 0 lazy load.
static void hResultLazyLoad(TexResult* r) {
    // The original's lazy load pulls the texture from the archive stream.
    // The host has no archive stream (Phase 1): a registered texture is
    // already ready (CreateTry returns it); a not-ready one stays null
    // (ExecCommand falls back to g_modelDummyTexImp).
    (void)r;
}
// Loadable vtable slot: 0 Load.
static void hLoadableLoad(Loadable* l) {
    // The host factory builds the node before the Loadable is returned, so
    // Load (called only when node == nullptr) is a no-op here.
    (void)l;
}
// ALTextureImp vtable slots: 52, 53 (the bind calls; GL pipeline state — not
// modeled in the port's ALTextureImp).
static void hTexImpBind52(ALTextureImp* imp, int32_t v) { (void)imp; (void)v; }
static void hTexImpBind53(ALTextureImp* imp, int32_t v) { (void)imp; (void)v; }
// ALTexture (T0) vtable slot: 2 finalize.
static void hTexFinalize(ALTexture* t) {
    if (t == nullptr) return;
    for (auto& pr : hostTextures())
        if (&pr.second->t0 == t) { pr.second->finalized = true; break; }
}
// Screen vtable slot: 0 lazy init (the map-screen ID is bound by the host
// when the window-group facility lands; a bare init leaves the ID as set).
static void hScreenLazyInit(Screen* s) { (void)s; }

// ── The host vtables (the arrays VFuncO indexes by slot = byteOff/4) ────────
inline const void* hostNodeVT() {
    static void* vt[128] = {};
    static bool inited = false;
    if (!inited) {
        inited = true;
        vt[0x114 / 4] = reinterpret_cast<void*>(&hNodeGetMeshCount);       // 69
        vt[0x128 / 4] = reinterpret_cast<void*>(&hNodeGetMesh);            // 74
        vt[0x140 / 4] = reinterpret_cast<void*>(&hNodeShowHide);           // 80
        vt[0x194 / 4] = reinterpret_cast<void*>(&hNodeSetDrawPrio);        // 101
        vt[0x1ac / 4] = reinterpret_cast<void*>(&hNodeSetBaseColor);       // 107
        vt[0x1bc / 4] = reinterpret_cast<void*>(&hNodeSetObjFlag0);        // 111
        vt[0x1c0 / 4] = reinterpret_cast<void*>(&hNodeSetUseScale);        // 112
        vt[0x1d8 / 4] = reinterpret_cast<void*>(&hNodeInvalidateMaterial); // 118
    }
    return vt;
}
inline const void* hostVecVT() {
    static void* vt[128] = {};
    static bool inited = false;
    if (!inited) {
        inited = true;
        vt[0x10 / 4] = reinterpret_cast<void*>(&hVecInvalidate);   // 4
        vt[0x3c / 4] = reinterpret_cast<void*>(&hVecGetScale);     // 15
    }
    return vt;
}
inline const void* hostWrapperVT() {
    static void* vt[128] = {};
    static bool inited = false;
    if (!inited) {
        inited = true;
        vt[0]        = reinterpret_cast<void*>(&hWrapperLazyInit);        // 0
        vt[0x2c / 4] = reinterpret_cast<void*>(&hWrapperGetMaterialTag);  // 11
    }
    return vt;
}
inline const void* hostMatListVT() {
    static void* vt[128] = {};
    static bool inited = false;
    if (!inited) {
        inited = true;
        vt[0x3c / 4] = reinterpret_cast<void*>(&hMatListGetMeshCount);  // 15
    }
    return vt;
}
inline const void* hostMatVT() {
    static void* vt[128] = {};
    static bool inited = false;
    if (!inited) {
        inited = true;
        vt[0x0c / 4] = reinterpret_cast<void*>(&hMatBegin);        // 3
        vt[0x10 / 4] = reinterpret_cast<void*>(&hMatEnd);          // 4
        vt[0x30 / 4] = reinterpret_cast<void*>(&hMatSetTexture);   // 12
        vt[0x3c / 4] = reinterpret_cast<void*>(&hMatSetMode);      // 15
        vt[0x48 / 4] = reinterpret_cast<void*>(&hMatSetTexMode);   // 18
        vt[0x4c / 4] = reinterpret_cast<void*>(&hMatSetBlend);     // 19
        vt[0x68 / 4] = reinterpret_cast<void*>(&hMatSetModeIndex); // 26
    }
    return vt;
}
inline const void* hostMMVT() {
    static void* vt[128] = {};
    static bool inited = false;
    if (!inited) {
        inited = true;
        vt[0x50 / 4] = reinterpret_cast<void*>(&hMMSetTexture);   // 20
    }
    return vt;
}
inline const void* hostHolderVT() {
    static void* vt[128] = {};
    static bool inited = false;
    if (!inited) {
        inited = true;
        vt[0] = reinterpret_cast<void*>(&hHolderLazyInit);   // 0
    }
    return vt;
}
inline const void* hostResultVT() {
    static void* vt[128] = {};
    static bool inited = false;
    if (!inited) {
        inited = true;
        vt[0] = reinterpret_cast<void*>(&hResultLazyLoad);   // 0
    }
    return vt;
}
inline const void* hostLoadableVT() {
    static void* vt[128] = {};
    static bool inited = false;
    if (!inited) {
        inited = true;
        vt[0] = reinterpret_cast<void*>(&hLoadableLoad);   // 0
    }
    return vt;
}
inline const void* hostTexImpVT() {
    static void* vt[128] = {};
    static bool inited = false;
    if (!inited) {
        inited = true;
        vt[0x84 / 4] = reinterpret_cast<void*>(&hTexImpBind52);   // 52
        vt[0x88 / 4] = reinterpret_cast<void*>(&hTexImpBind53);   // 53
    }
    return vt;
}
inline const void* hostTexVT() {
    static void* vt[128] = {};
    static bool inited = false;
    if (!inited) {
        inited = true;
        vt[0x08 / 4] = reinterpret_cast<void*>(&hTexFinalize);   // 2
    }
    return vt;
}
inline const void* hostScreenVT() {
    static void* vt[128] = {};
    static bool inited = false;
    if (!inited) {
        inited = true;
        vt[0] = reinterpret_cast<void*>(&hScreenLazyInit);   // 0
    }
    return vt;
}

// ── The texture registry (CreateTry) ────────────────────────────────────────
inline HostTexture* hostRegisterTexture(uint32_t texID, bool useAlpha = false) {
    auto& reg = hostTextures();
    auto it = reg.find(texID);
    if (it != reg.end()) return it->second.get();
    auto tex = std::make_unique<HostTexture>();
    tex->imp.vtable   = hostTexImpVT();
    tex->imp.id       = texID;
    tex->imp.flagByte = useAlpha ? 0x40u : 0u;   // bit 6 = IsUseAlpha
    tex->t0.vtable    = hostTexVT();
    tex->t0.imp       = &tex->imp;
    tex->result.vtable  = hostResultVT();
    tex->result.texture = &tex->t0;
    hostT0OfImp()[&tex->imp] = &tex->t0;
    auto inserted = reg.emplace(texID, std::move(tex));
    return inserted.first->second.get();
}
inline HostTexture* hostFindTexture(uint32_t texID) {
    auto it = hostTextures().find(texID);
    return it == hostTextures().end() ? nullptr : it->second.get();
}

// ── The model-node factory (AssembleTry) ────────────────────────────────────
// hostRegisterModel: describe what a modelID's node contains (the host binds
// this from the model data when the map passes land).
inline void hostRegisterModel(uint32_t modelID, const HostBlueprint& bp) {
    hostBlueprints()[modelID] = bp;
}
inline HostModelDef& hostModelDef(uint32_t modelID) {
    auto& defs = hostModelDefs();
    auto it = defs.find(modelID);
    if (it != defs.end()) return *it->second;
    auto def = std::make_unique<HostModelDef>();
    auto bpIt = hostBlueprints().find(modelID);
    if (bpIt != hostBlueprints().end()) {
        def->materialCount = bpIt->second.materialCount;
        def->materialTag   = bpIt->second.materialTag;
    }
    def->model.vtable = hostNodeVT();   // (the model shares the node-imp table)
    def->model.d      = &def->d;
    def->d.t          = &def->matList;
    def->d.a          = &def->a2;
    def->matList.vtable = hostMatListVT();
    def->mats.resize(static_cast<size_t>(def->materialCount));
    def->matHolders.resize(static_cast<size_t>(def->materialCount));
    def->matState.resize(static_cast<size_t>(def->materialCount));
    def->a2.matArray = def->mats.empty() ? nullptr : def->mats.data();
    for (int u = 0; u < def->materialCount; ++u) {
        const size_t i = static_cast<size_t>(u);
        def->mats[i].vtable = hostMatVT();
        def->mats[i].modeWord =
            (bpIt != hostBlueprints().end() && u < static_cast<int>(bpIt->second.matModeWord.size()))
                ? bpIt->second.matModeWord[i] : 0;
        def->matHolders[i].vtable = hostHolderVT();
        def->matHolders[i].currentTex = nullptr;
        def->mats[i].texture = reinterpret_cast<ALTextureImp*>(&def->matHolders[i]);
        hostMatToDef()[&def->mats[i]] = {def.get(), u};
        hostHolderCtx()[&def->matHolders[i]] =
            {nullptr,
             (bpIt != hostBlueprints().end() && u < static_cast<int>(bpIt->second.matTexID.size()))
                 ? bpIt->second.matTexID[i] : 0};
    }
    hostMatListToDef()[&def->matList] = def.get();
    auto inserted = defs.emplace(modelID, std::move(def));
    return *inserted.first->second;
}
// hostCreateNode: build one node instance (the original's AssembleTry builds
// a fresh instance per call; the reuse is DALModelDraw's job).
inline HostModelNode* hostCreateNode(uint32_t modelID) {
    HostModelDef& def = hostModelDef(modelID);
    HostModelNode* n = new HostModelNode();
    n->modelID = modelID;
    n->def = &def;
    auto bpIt = hostBlueprints().find(modelID);
    n->meshCount = (bpIt != hostBlueprints().end()) ? bpIt->second.meshCount : 0;
    n->meshes.resize(static_cast<size_t>(n->meshCount));
    n->wrappers.resize(static_cast<size_t>(n->meshCount));
    for (int i = 0; i < n->meshCount; ++i) {
        const size_t j = static_cast<size_t>(i);
        n->meshes[j].vtable = hostNodeVT();
        n->meshes[j].matWrapper = &n->wrappers[j];
        n->wrappers[j].vtable = hostWrapperVT();
        n->wrappers[j].model = &def.model;
        hostWrapperToDef()[&n->wrappers[j]] = &def;
    }
    n->node.imp = &n->imp;
    n->imp.vtable = hostNodeVT();
    n->imp.vec = &n->vec;
    n->imp.modelMat = &n->mm;
    n->imp.quiescent = 0;   // 0 => Destroy is allowed
    n->vec.vtable = hostVecVT();
    n->vec.data[0] = n->vec.data[1] = n->vec.data[2] = 0;
    n->vec.linked = &n->vecLinked;
    n->vec.flags = 0;
    n->vecLinked.vtable = hostVecVT();
    n->vecLinked.linked = nullptr;
    n->vecLinked.flags = 0;
    n->mm.vtable = hostMMVT();
    n->mm.S = &n->S;
    n->mm.screenHolder = nullptr;
    n->S.w = 0;
    n->S.texHolder = &n->holder;
    n->S.flags = 0;
    n->S.customColor = nullptr;
    n->holder.vtable = hostHolderVT();
    n->holder.currentTex = nullptr;
    n->loadable.vtable = hostLoadableVT();
    n->loadable.node = &n->node;
    // The reverse maps (the vtable slot functions resolve their owner).
    hostImpToNode()[&n->imp] = n;
    hostVecToNode()[&n->vec] = n;
    hostVecToNode()[&n->vecLinked] = n;
    hostMMToNode()[&n->mm] = n;
    hostHolderCtx()[&n->holder] = {n, 0};
    hostNodeList()[modelID].push_back(n);
    return n;
}
inline size_t hostNodeCount(uint32_t modelID) {
    auto it = hostNodeList().find(modelID);
    return it == hostNodeList().end() ? 0 : it->second.size();
}
// hostDestroyNode: the ALUpdaterImp_Destroy host body (the original's flag
// ops + unregister + pool recycle; the node is removed from the model's node
// list — AssembleTry rebuilds on demand).
inline void hostDestroyNode(ALNodeImp* imp) {
    auto it = hostImpToNode().find(imp);
    if (it == hostImpToNode().end()) return;
    HostModelNode* n = it->second;
    n->state.destroyed = true;
    auto& list = hostNodeList()[n->modelID];
    for (size_t i = 0; i < list.size(); ++i)
        if (list[i] == n) { list[i] = list.back(); list.pop_back(); break; }
    hostImpToNode().erase(it);
    hostVecToNode().erase(&n->vec);
    hostVecToNode().erase(&n->vecLinked);
    hostMMToNode().erase(&n->mm);
    hostHolderCtx().erase(&n->holder);
    for (auto& w : n->wrappers) hostWrapperToDef().erase(&w);
    delete n;
}

// hostReset: clear all the host retained-model state (the test boundary; the
// host's main.cpp runs the pipeline across the whole process).
inline void hostReset() {
    for (auto& pr : hostNodeList())
        for (HostModelNode* n : pr.second) delete n;
    hostNodeList().clear();
    hostModelDefs().clear();
    hostBlueprints().clear();
    hostTextures().clear();
    hostImpToNode().clear();
    hostVecToNode().clear();
    hostWrapperToDef().clear();
    hostMMToNode().clear();
    hostMatToDef().clear();
    hostMatListToDef().clear();
    hostT0OfImp().clear();
    hostHolderCtx().clear();
}

// ══ The seam definitions (the live host implementations) ════════════════════

// ALNode::SetScreen (0x251ee4): imp->vtable[0x19c/4=103](imp, screen+4) —
// attach the screen to the node. The port stores the screen on the node's
// model-mat holder (GetScreen reads it back — the 32-bit engine's
// screen-manager pointer @ModelMat+0x18).
inline void ALNode_SetScreen(ALNode* node, void* screen) {
    if (node != nullptr && node->imp != nullptr && node->imp->modelMat != nullptr)
        node->imp->modelMat->screenHolder = screen;
}

// ALNode::GetScreen (0x251ec4): tm = ModelMat+0x18; return the ID (32-bit
// @tm+0x128), lazily initialising the holder (vtable[0]) when it is 0.
inline uint32_t ALNode_GetScreen(const ALNode* node) {
    if (node == nullptr || node->imp == nullptr || node->imp->modelMat == nullptr)
        return 0;
    auto* tm = static_cast<const Screen*>(node->imp->modelMat->screenHolder);
    if (tm == nullptr) return 0;   // no screen attached (a 0 handle)
    if (tm->id != 0) return tm->id;
    if (tm->vtable != nullptr)
        VFuncO<void (*)(Screen*)>(const_cast<Screen*>(tm)->vtable, 0)(const_cast<Screen*>(tm));
    return tm->id;
}

// ALNodeImp::GetBaseDrawPrio (0x256cc8): the depth-range mapping.
//   idx = (ushort @ModelMat+0x06) * 0x10; tm = ModelMat+0x18 (the
//   screen-manager): near @+0x6c, base @+0x70, a @+0x74, b @+0x78.
//     idx < a-b    -> near
//     idx < a      -> base - b
//     idx <= a+b   -> base
//     else         -> (a+b) + ((r + (r u>> 31)) s>> 1), r = 0xff000 - (a+b)
// (verified @0x256cfa-0x256cf8: the sum is added AFTER the arithmetic
// round-half shift; the sign bit is taken with an UNSIGNED shift; the out
// pointer is flattened to the return value in the port).
inline int32_t ALNodeImp_GetBaseDrawPrio(const ALNodeImp* imp) {
    const HostModelNode* n = hostNodeOfImp(imp);
    if (n == nullptr) return 0;
    const HostNodeState& s = n->state;
    const int32_t idx = static_cast<int32_t>(s.prioIdx) * 0x10;
    const int32_t a = s.depthA, b = s.depthB;
    if (idx < a - b)    return s.depthNear;
    if (idx < a)        return s.depthBase - b;
    if (idx <= a + b)   return s.depthBase;
    const int32_t sum = a + b;
    const int32_t r = 0xff000 - sum;
    return sum + ((r + static_cast<int32_t>(static_cast<uint32_t>(r) >> 31)) >> 1);
}

// ALNodeImp::SetQuat (0x2554bc): store the quat @posture+0xb4/+0xbc; the
// flag byte @posture+0x30 is the SAME byte ExecCommand's position path
// writes (0x21) — verified @0x255546-0x255578: if bit 1 (0x02) is clear,
// Invalidate (posture vtable[4]); then flags |= 0x22 (unconditional); the
// linked vec's flags byte (32-bit @+0x30) = (x&0xbf)|0x40. (The original
// also upgrades a type-0 posture to AL3DQuatPosture first — deep engine
// memory management; the observable effect is the quat store + flags.)
inline void ALNodeImp_SetQuat(ALNodeImp* imp, const float* quat) {
    if (imp == nullptr || quat == nullptr) return;
    HostModelNode* n = hostNodeOfImp(imp);
    if (n == nullptr) return;
    HostNodeState& s = n->state;
    s.quat[0] = quat[0]; s.quat[1] = quat[1];
    s.quat[2] = quat[2]; s.quat[3] = quat[3];
    ALVector* vec = imp->vec;
    if (vec == nullptr) return;
    if ((vec->flags & 0x02u) == 0)
        VFuncO<void (*)(ALVector*)>(vec->vtable, 0x10 / 4)(vec);  // Invalidate
    vec->flags = static_cast<uint8_t>(vec->flags | 0x22u);
    if (vec->linked != nullptr)
        vec->linked->flags = static_cast<uint8_t>((vec->linked->flags & 0xbf) | 0x40);
}

// ALNodeImp::SetScale (0x252cd0): posture->vtable[8](x, y, z) (the original
// upgrades a type-0 posture to ALPostureScale first — deep engine memory
// management; the observable effect is the scale application).
inline void ALNodeImp_SetScale(ALNodeImp* imp, const float* scale) {
    if (imp == nullptr || scale == nullptr) return;
    HostModelNode* n = hostNodeOfImp(imp);
    if (n == nullptr) return;
    n->state.scale[0] = scale[0];
    n->state.scale[1] = scale[1];
    n->state.scale[2] = scale[2];
}

// ALNodeImp::SetScaleF (0x252ae8): posture->vtable[8](s, s, s).
inline void ALNodeImp_SetScaleF(ALNodeImp* imp, float scale) {
    if (imp == nullptr) return;
    HostModelNode* n = hostNodeOfImp(imp);
    if (n == nullptr) return;
    n->state.scale[0] = scale;
    n->state.scale[1] = scale;
    n->state.scale[2] = scale;
}

// ALVectorImp::IsEquals (0x281c88): strict per-component float equality.
inline int32_t ALVectorImp_IsEquals(const float* a, const float* b) {
    return (a[0] == b[0] && a[1] == b[1] && a[2] == b[2]) ? 1 : 0;
}

// ALModelImp::GetMeshMaterial (0x32d2cc): *( *( *( *(model+0x70)+0x58)+0x18)
// + u*4 ) — the u-th mesh's material (the model's material array).
inline ALMaterial* ALModelImp_GetMeshMaterial(ALModelImp* model, uint32_t u) {
    return &model->d->a->matArray[u];
}

// ALMaterial::GetTexture (0x2a6650): holder = the slot's holder (slot 0 =
// ALMaterial.texture in the port — the 32-bit original reads it from the
// material's table slot (slot+4)); tex = holder+0x40 (the port names it
// TexHolder.currentTex); if (tex) return tex; holder->vtable[0](holder)
// (lazy init); return holder+0x40.
inline ALTexture* ALMaterial_GetTexture(ALMaterial* mat, uint32_t slot) {
    const uintptr_t base = reinterpret_cast<uintptr_t>(&mat->texture);
    auto* holder = reinterpret_cast<TexHolder*>(
        *reinterpret_cast<const uintptr_t*>(base + slot * sizeof(void*)));
    if (holder == nullptr) return nullptr;
    ALTexture* tex = holder->currentTex;
    if (tex != nullptr) return tex;
    if (holder->vtable != nullptr)
        VFuncO<void (*)(TexHolder*)>(holder->vtable, 0)(holder);   // lazy init
    return holder->currentTex;
}

// ALMaterial::SetTexture (0x2a666c): imp = tex ? *(tex+4) : 0;
// mat->vtable[0x30/4=12](mat, imp).
inline void ALMaterial_SetTexture(ALMaterial* mat, ALTexture* tex) {
    ALTextureImp* imp = (tex != nullptr) ? tex->imp : nullptr;
    VFuncO<void (*)(ALMaterial*, ALTextureImp*)>(mat->vtable, 0x30 / 4)(mat, imp);
}

// ALTextureImp::CreateTry (0x29a130): ShareList.Find(texID); found: remove
// from the destroy list + retain (imp->vtable[3]) + return; else
// CreateDirectTry (the stream loader). Host: the texture registry — a
// registered texture returns ready; an unknown ID returns a not-ready result
// (texture null; the lazy load is a no-op — no archive stream in the host;
// ExecCommand falls back to g_modelDummyTexImp).
inline TexResult* ALTextureImp_CreateTry(uint32_t texID) {
    HostTexture* tex = hostFindTexture(texID);
    if (tex == nullptr) {
        static TexResult unknown = {hostResultVT(), nullptr};
        return &unknown;
    }
    tex->result.texture = &tex->t0;
    return &tex->result;
}

// ALAssemble::AssembleTry (0x2a9414): build/look up the node for modelID (the
// original walks the UserHandlers table / the archive search). Host: build a
// fresh node instance from the blueprint registry (hostRegisterModel); an
// unregistered modelID gets a minimal node (no meshes — the framework runs,
// the mesh data is pending with the map passes).
inline Loadable* ALAssemble_AssembleTry(int a, uint32_t modelID, bool b) {
    (void)a; (void)b;
    HostModelNode* n = hostCreateNode(modelID);
    n->loadable.node = &n->node;
    return &n->loadable;
}

// ALUpdaterImp::Destroy (0x24a374): flag |=0x800; child notify (vtable[8]);
// unregister (vtable[58]); flag = (flag&~0x108)|0x1000; vtable[56]; recycle
// into the 0x100-slot pool. Host: mark destroyed + recycle the node (remove
// it from the model's node list; AssembleTry rebuilds on demand).
inline void ALUpdaterImp_Destroy(ALNodeImp* imp) {
    hostDestroyNode(imp);
}

// ── Stream/Archive production definitions ─────────────────────────────────
// The port's ALStream_CreateTry / ALStream_CreateWriteTry / ALArchive_OpenFile
// functions (al_stream_imp.h) are byte-exact ports of the original's
// file-open logic. They use host-provided context (ALStream_DirectTryContext
// / ALArchive_OpenFileContext). The host's file loading is data-driven
// (scene atlas, .aar files), NOT stream-based — so the production context
// is null. The port functions safely return nullptr when the context is
// null. A future integration can wire these to the host's archive system.

const ALStream_DirectTryContext* ALStream_DirectTryGetContext() {
    // No production stream context — the host loads files directly.
    return nullptr;
}

}}}  // namespace dgf::gfx::al
