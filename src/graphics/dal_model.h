// src/graphics/dal_model.h — the byte-exact port of the 4 model-draw DAL
// functions: DALModelInit, DALModelDraw, DALModelExecCommand, DALModelDrawStart.
//
// These are the CONSUMER-side (draw-thread) of the retained-mode model pipeline.
// The L4 scene emitters (trRilRend*/BgRend/TdbRend*/PdbRend*) feed the
// 84-byte DALModelCommand queue (model_cmd.h); these functions consume it and
// drive the retained scene graph (ALNode/ALModel/ALMaterial/ALTexture).
//
// Source of truth: Ghidra program `dgf` (verified against the disassembly):
//   DALModelInit        @ 0x198f64
//   DALModelDrawStart   @ 0x19b1ac
//   DALModelAdd         @ 0x19b35c   (the queue producer — model_cmd.h)
//   DALModelDraw        @ 0x19b958
//   DALModelExecCommand @ 0x19be54
// Every vtable slot and field offset below was verified against the
// disassembly; the slot passed to VFuncO is the byte offset / 4.
//
// ── What is preserved byte-exactly ──────────────────────────────────────────
// The BEHAVIOUR: the control flow + the exact sequence of operations (vtable
// calls, seam calls, and the model-map / destroy-list / refcount mutations)
// and their arguments. The 84-byte DALModelCommand (model_cmd.h) is the
// byte-exact command struct; ModelDestroyList carries (modelID, nodeIndex)
// pairs in the original's order.
//
// ── Namespacing ──────────────────────────────────────────────────────────────
// The AL framework types (al_*.h) AND the helper types (Screen, Loadable, the
// model-map pools) live in dgf::gfx::al, isolated from the pre-existing
// object_exec.h / scene.h types (dgf::gfx / dgf::gfx::scene). The DAL functions
// + the process-globals stay in dgf::gfx (the public API); they reference the
// al:: types explicitly (al::ALNode, al::ALNodeImp, ...) and the SHARED VFuncO
// + globals from object_exec.h (VFuncO, g_lightColor, g_white, g_one,
// g_convTextureUse16, g_gameStatus0x354 — NOT redefined here).
//
// ── Porting conventions (matching object_exec.h) ────────────────────────────
//  * The original is a 32-bit ARM binary. The model-map / global data are
//    re-implemented 64-bit (named members, std::vector); the 32-bit layout is
//    kept in comments. What is preserved is the BEHAVIOUR, not the 32-bit
//    layout.
//  * VTABLE calls go through VFuncO (slot = byteOff/4). The host binds real
//    objects; the byte-exact test binds recording-fixture vtables.
//  * STATIC AL functions (AssembleTry / Destroy / CreateTry / GetTexture /
//    SetTexture / GetMeshMaterial / SetScreen / GetScreen / GetBaseDrawPrio /
//    SetQuat / SetScale / SetScaleF / IsEquals) are SEAMS: declared in the AL
//    headers (al_*.h) or here (in dgf::gfx::al), defined by the host or the
//    byte-exact test.
//
// ── UNBOUND in the host (not a live renderer) ───────────────────────────────
// The seams have no host definition yet; only the byte-exact tests
// (tests/gfx_dal_model_*_test.cpp) define them. main.cpp does not include this
// header. Bridging to the live render needs real seam implementations.
//
// ── Mesh-walk note (verified) ───────────────────────────────────────────────
// Both DALModelInit and DALModelExecCommand's per-mesh loops iterate
// `for (i = count-1; 0 < i; i--)` — i.e. meshes [1, count-1], SKIPPING mesh 0
// (the base mesh). This is the original's behaviour and is preserved.
//
// ── Direct (non-virtual) calls (verified from the disassembly) ──────────────
//   ALNodeImp::SetQuat          0x2554bc  (imp, quat)   — seam
//   ALNodeImp::GetBaseDrawPrio  0x256cc8  (imp)         — seam (returns the prio)
//   ALNodeImp::SetScale         0x252cd0  (imp, f*)     — seam (NOT a vtable call)
//   ALNodeImp::SetScaleF        0x252ae8  (imp, f)      — seam (NOT a vtable call)
//   ALVectorImp::IsEquals       0x281c88  (a, b)        — seam (returns 0/1)
//   ALTextureImp::CreateTry     0x29a130  (texID)       — seam (returns TexResult)
//   ALUpdaterImp::Destroy       0x24a374  (imp)         — seam
//   ALAssemble::AssembleTry     0x2a9414  (a, id, b)    — seam (returns Loadable)
//   ALModelImp::GetMeshMaterial 0x32d2cc  (model, u)    — seam (returns ALMaterial)

#pragma once

#include <cstdint>
#include <cstddef>
#include <vector>

#include "model_cmd.h"
#include "object_exec.h"   // VFuncO + the shared globals (g_lightColor, g_white, ...)
#include "al_node.h"
#include "al_model.h"
#include "dal_model_getlast.h"  // the shared last-model store (lastModel/setLastModel/DALModelGetLast)

namespace dgf {
namespace gfx {

namespace al {

// ── Screen / AssembleTry-result layout structs ──────────────────────────────
// Screen — the screen object. The screen ID is the field GetScreen returns
// (32-bit @+0x128 on the holder; the port names it directly). The map screen
// is lazily initialised via vtable[0] when its ID is 0.
struct Screen {
    const void* vtable;   // @0x00 (lazy init at slot 0)
    uint32_t    id;       // the screen ID
};
// Loadable — the ALAssemble::AssembleTry result. node @+0x08 (result[2]);
// lazy-load (Load) is vtable[0].
struct Loadable {
    const void* vtable;   // @0x00 (Load at slot 0)
    void*       node;     // @0x08 (the ALNode*)
};

// ── Model-map pools (re-implemented 64-bit; the 32-bit layout is a 1024-
//    bucket ALHashPool, but only the entry order + find/insert/remove
//    semantics are observable — preserved here with a std::vector in entry
//    order and swap-with-last removal, exactly as the original compacts) ─────
struct ModelMapEntry {
    uint32_t           modelID;  // @+0x00 (4-byte key)
    std::vector<ALNode*> nodes;  // the retained nodes (insertion order)
};
struct UseModelMapEntry {
    uint32_t modelID;   // @+0x00 (4-byte key)
    uint32_t refCount;  // @+0x04 (the per-frame use count)
};
class ModelMapPool {
  public:
    static constexpr size_t NOTFOUND = static_cast<size_t>(-1);
    size_t find(uint32_t modelID) const {
        for (size_t i = 0; i < entries_.size(); ++i)
            if (entries_[i].modelID == modelID) return i;
        return NOTFOUND;
    }
    size_t insert(uint32_t modelID) {
        entries_.push_back(ModelMapEntry{modelID, {}});
        return entries_.size() - 1;
    }
    void remove(size_t idx) {  // swap-with-last (the original's compaction)
        entries_[idx] = entries_.back();
        entries_.pop_back();
    }
    ModelMapEntry&       at(size_t i)       { return entries_[i]; }
    const ModelMapEntry& at(size_t i) const { return entries_[i]; }
    size_t size() const { return entries_.size(); }
    void clear() { entries_.clear(); }
  private:
    std::vector<ModelMapEntry> entries_;
};
class UseModelMapPool {
  public:
    static constexpr size_t NOTFOUND = static_cast<size_t>(-1);
    size_t find(uint32_t modelID) const {
        for (size_t i = 0; i < entries_.size(); ++i)
            if (entries_[i].modelID == modelID) return i;
        return NOTFOUND;
    }
    size_t insert(uint32_t modelID, uint32_t refCount) {
        entries_.push_back(UseModelMapEntry{modelID, refCount});
        return entries_.size() - 1;
    }
    void remove(size_t idx) {  // swap-with-last
        entries_[idx] = entries_.back();
        entries_.pop_back();
    }
    UseModelMapEntry&       at(size_t i)       { return entries_[i]; }
    const UseModelMapEntry& at(size_t i) const { return entries_[i]; }
    size_t size() const { return entries_.size(); }
    void clear() { entries_.clear(); }
  private:
    std::vector<UseModelMapEntry> entries_;
};

// ── Seams (declared here, in dgf::gfx::al; defined in the host or test) ─────
// ALAssemble::AssembleTry(a, modelID, b) — build/look up the node for modelID.
// Returns the Loadable result (node @+0x08; lazy-load via vtable[0]). 0x2a9414.
inline Loadable* ALAssemble_AssembleTry(int a, uint32_t modelID, bool b);
// ALUpdaterImp::Destroy(imp) — destroy a retained node's implementation.
// 0x24a374.
inline void ALUpdaterImp_Destroy(ALNodeImp* imp);

}  // namespace al

// ── Process-global data (the original's module globals, re-implemented) ────
inline al::ModelMapPool     g_modelMap;          // 0x6c8b60
inline al::UseModelMapPool  g_useModelMap;       // 0x6c9c58
inline std::vector<uint32_t> g_modelDestroyList;  // 0x6cad50 (pairs)
// (the last-model store is the single source of truth in dal_model_getlast.h:
//  lastModel() — DALModelDraw updates it via setLastModel, and DALModelGetLast
//  returns it; see 0x6c8b64.)

// ── Bindable globals (the host / test sets these) ───────────────────────────
// NOTE: g_lightColor, g_white, g_one, g_convTextureUse16, g_gameStatus0x354
// come from object_exec.h (shared) — they are NOT redefined here.
inline al::ALTextureImp g_modelDummyTexImp = {};      // the model-draw dummy texture
inline uint32_t         g_nodeType      = 0x2020444du;  // ALModel::NODE_TYPE (sentinel)
inline al::Screen       g_mapScreen     = {nullptr, 0};  // ALDMapScreen (the map screen)
inline al::Screen*      g_alDMapScreen  = &g_mapScreen;

// ── DALModelInit (0x198f64) ─────────────────────────────────────────────────
// For each mesh [1, count-1] (skipping mesh 0): type-check the material
// wrapper, then for each mesh-material set the texture mode + blend based on
// the texture's IsUseAlpha, and finally SetModeIndex(2).
inline void DALModelInit(al::ALNode* node) {
    al::ALNodeImp* imp = node->imp;
    const int32_t meshCount =
        VFuncO<int32_t (*)(al::ALNodeImp*)>(imp->vtable, 0x114 / 4)(imp);  // GetMeshCount
    int32_t i = meshCount - 1;
    if (0 < i) {
        do {
            al::ALMesh* mesh =
                VFuncO<al::ALMesh* (*)(al::ALNodeImp*, int32_t)>(imp->vtable, 0x128 / 4)(imp, i);
            al::MatWrapper* wrapper = mesh->matWrapper;
            if (wrapper == nullptr) {
                VFuncO<void (*)(al::MatWrapper*)>(wrapper->vtable, 0)(wrapper);  // lazy init
                wrapper = mesh->matWrapper;
            }
            if (VFuncO<uint32_t (*)(al::MatWrapper*)>(wrapper->vtable, 0x2c / 4)(wrapper)
                    != g_nodeType) {
                --i;
                continue;
            }
            // Re-fetch (the original does a redundant second GetMesh + type check).
            mesh = VFuncO<al::ALMesh* (*)(al::ALNodeImp*, int32_t)>(imp->vtable, 0x128 / 4)(imp, i);
            wrapper = mesh->matWrapper;
            if (wrapper == nullptr) {
                VFuncO<void (*)(al::MatWrapper*)>(wrapper->vtable, 0)(wrapper);
                wrapper = mesh->matWrapper;
            }
            if (wrapper != nullptr &&
                VFuncO<uint32_t (*)(al::MatWrapper*)>(wrapper->vtable, 0x2c / 4)(wrapper)
                    != g_nodeType) {
                wrapper = nullptr;
            }
            if (wrapper == nullptr) {
                --i;
                continue;
            }
            al::ALModelImp* model = wrapper->model;   // wrapper+4
            al::MeshMaterialList* T = model->d->t;    // *(model+0x70+0x2c)
            if (T != nullptr) {
                for (uint32_t u = 0;
                     T != nullptr &&
                     u < static_cast<uint32_t>(
                            VFuncO<int32_t (*)(al::MeshMaterialList*)>(T->vtable, 0x3c / 4)(T));
                     ++u) {
                    al::ALMaterial* mat = al::ALModelImp_GetMeshMaterial(model, u);
                    VFuncO<void (*)(al::ALMaterial*)>(mat->vtable, 0x0c / 4)(mat);  // Begin
                    al::ALTexture* tex = al::ALMaterial_GetTexture(mat, 0);
                    if (tex == nullptr) {
                        VFuncO<void (*)(al::ALMaterial*)>(mat->vtable, 0x10 / 4)(mat);  // End
                        mat = al::ALModelImp_GetMeshMaterial(model, u);
                        VFuncO<void (*)(al::ALMaterial*)>(mat->vtable, 0x0c / 4)(mat);  // Begin
                        VFuncO<void (*)(al::ALMaterial*, int32_t)>(mat->vtable, 0x48 / 4)(mat, 0);  // SetTexMode(0)
                        VFuncO<void (*)(al::ALMaterial*)>(mat->vtable, 0x10 / 4)(mat);  // End
                    } else {
                        al::ALMaterial* mat2 = al::ALModelImp_GetMeshMaterial(model, u);
                        VFuncO<void (*)(al::ALMaterial*)>(mat2->vtable, 0x0c / 4)(mat2);  // Begin
                        al::ALTexture* tex2 = al::ALMaterial_GetTexture(mat2, 0);
                        uint32_t useAlpha =
                            (tex2 != nullptr && tex2->imp != nullptr)
                                ? tex2->imp->IsUseAlpha()
                                : 0;
                        VFuncO<void (*)(al::ALMaterial*)>(mat2->vtable, 0x10 / 4)(mat2);  // End
                        VFuncO<void (*)(al::ALMaterial*)>(mat->vtable, 0x10 / 4)(mat);    // End (first)
                        if (useAlpha != 0) {
                            mat = al::ALModelImp_GetMeshMaterial(model, u);
                            VFuncO<void (*)(al::ALMaterial*)>(mat->vtable, 0x0c / 4)(mat);  // Begin
                            VFuncO<void (*)(al::ALMaterial*, int32_t)>(mat->vtable, 0x48 / 4)(mat, 1);  // SetTexMode(1)
                            VFuncO<void (*)(al::ALMaterial*)>(mat->vtable, 0x10 / 4)(mat);  // End
                            mat = al::ALModelImp_GetMeshMaterial(model, u);
                            VFuncO<void (*)(al::ALMaterial*)>(mat->vtable, 0x0c / 4)(mat);  // Begin
                            VFuncO<void (*)(al::ALMaterial*, int32_t)>(mat->vtable, 0x4c / 4)(mat, 0x80);  // SetBlend(0x80)
                            VFuncO<void (*)(al::ALMaterial*)>(mat->vtable, 0x10 / 4)(mat);  // End
                        } else {
                            mat = al::ALModelImp_GetMeshMaterial(model, u);
                            VFuncO<void (*)(al::ALMaterial*)>(mat->vtable, 0x0c / 4)(mat);  // Begin
                            VFuncO<void (*)(al::ALMaterial*, int32_t)>(mat->vtable, 0x48 / 4)(mat, 0);  // SetTexMode(0)
                            VFuncO<void (*)(al::ALMaterial*)>(mat->vtable, 0x10 / 4)(mat);  // End
                        }
                    }
                    mat = al::ALModelImp_GetMeshMaterial(model, u);
                    VFuncO<void (*)(al::ALMaterial*)>(mat->vtable, 0x0c / 4)(mat);  // Begin
                    VFuncO<void (*)(al::ALMaterial*, int32_t)>(mat->vtable, 0x68 / 4)(mat, 2);  // SetModeIndex(2)
                    VFuncO<void (*)(al::ALMaterial*)>(mat->vtable, 0x10 / 4)(mat);  // End
                    T = model->d->t;  // re-read (loop condition)
                }
            }
            --i;
        } while (i != 0);
    }
}

// assembleModelNode — AssembleTry + lazy-load + DALModelInit (the original's
// inlined node-creation in both DALModelDraw paths).
inline al::ALNode* assembleModelNode(uint32_t modelID) {
    al::Loadable* result = al::ALAssemble_AssembleTry(0, modelID, false);
    al::ALNode* node = static_cast<al::ALNode*>(result->node);
    if (node == nullptr) {
        VFuncO<void (*)(al::Loadable*)>(result->vtable, 0)(result);  // lazy load
        node = static_cast<al::ALNode*>(result->node);
    }
    DALModelInit(node);
    return node;
}

// ── DALModelDraw (0x19b958) ─────────────────────────────────────────────────
// Look up modelID in ModelMap (reuse a node at index refCount, or create one)
// and UseModelMap (increment the refcount). Then ShowHide(1) + SetScreen +
// set LastModel (g_lastModel).
inline void DALModelDraw(void* screen, uint32_t modelID) {
    const size_t modelEntry = g_modelMap.find(modelID);
    const size_t useEntry   = g_useModelMap.find(modelID);
    const uint32_t refCount =
        (useEntry == al::UseModelMapPool::NOTFOUND) ? 0 : g_useModelMap.at(useEntry).refCount;

    al::ALNode* node;
    if (modelEntry == al::ModelMapPool::NOTFOUND) {
        node = assembleModelNode(modelID);
        const size_t newEntry = g_modelMap.insert(modelID);
        g_modelMap.at(newEntry).nodes.push_back(node);
    } else {
        const size_t nodeCount = g_modelMap.at(modelEntry).nodes.size();
        if (refCount < nodeCount) {
            node = g_modelMap.at(modelEntry).nodes[refCount];  // reuse
        } else {
            node = assembleModelNode(modelID);
            g_modelMap.at(modelEntry).nodes.push_back(node);   // append
        }
    }
    // Update the UseModelMap refcount (refCount + 1; insert if absent).
    const size_t useIdx = g_useModelMap.find(modelID);
    if (useIdx != al::UseModelMapPool::NOTFOUND)
        g_useModelMap.at(useIdx).refCount = refCount + 1;
    else
        g_useModelMap.insert(modelID, refCount + 1);

    VFuncO<void (*)(al::ALNodeImp*, int32_t)>(node->imp->vtable, 0x140 / 4)(node->imp, 1);
    al::ALNode_SetScreen(node, screen);
    setLastModel(reinterpret_cast<uintptr_t>(node));  // the shared last-model store
}

// ── Mesh-walk helper: type-check a mesh's wrapper and return the model, or 0.
//    (The original inlines this in ExecCommand; the port factors it out — the
//    operation sequence is identical.) ───────────────────────────────────────
inline al::ALModelImp* validMeshModel(al::ALNodeImp* imp, int32_t i) {
    al::ALMesh* mesh =
        VFuncO<al::ALMesh* (*)(al::ALNodeImp*, int32_t)>(imp->vtable, 0x128 / 4)(imp, i);
    al::MatWrapper* wrapper = mesh->matWrapper;
    if (wrapper == nullptr) {
        VFuncO<void (*)(al::MatWrapper*)>(wrapper->vtable, 0)(wrapper);  // lazy init
        wrapper = mesh->matWrapper;
    }
    if (VFuncO<uint32_t (*)(al::MatWrapper*)>(wrapper->vtable, 0x2c / 4)(wrapper) != g_nodeType)
        return nullptr;
    // Re-fetch (the original's redundant second GetMesh + type check).
    mesh = VFuncO<al::ALMesh* (*)(al::ALNodeImp*, int32_t)>(imp->vtable, 0x128 / 4)(imp, i);
    wrapper = mesh->matWrapper;
    if (wrapper == nullptr) {
        VFuncO<void (*)(al::MatWrapper*)>(wrapper->vtable, 0)(wrapper);
        wrapper = mesh->matWrapper;
    }
    if (wrapper != nullptr &&
        VFuncO<uint32_t (*)(al::MatWrapper*)>(wrapper->vtable, 0x2c / 4)(wrapper) != g_nodeType)
        wrapper = nullptr;
    if (wrapper == nullptr)
        return nullptr;
    return wrapper->model;
}

// ── DALModelExecCommand (0x19be54) ──────────────────────────────────────────
// Phase 1: process ModelDestroyList (in reverse). For each (modelID,
// nodeIndex): look up the node, Destroy it if quiescent, then fully remove the
// model (nodeIndex==0) or compact the node list (nodeIndex!=0). Clear the list.
// Phase 2: process ModelCommandList. For each command: DALModelDraw (the node
// ends up in g_lastModel), then set colour/scale/position/quat, and (if the
// flags changed) the material flag10 + draw-prio, and (if texID set) the
// texture. Clear the list.
inline void DALModelExecCommand() {
    // ── Phase 1: ModelDestroyList ───────────────────────────────────────────
    size_t destroyCount = g_modelDestroyList.size() / 2;
    for (size_t k = destroyCount; k-- > 0;) {
        const uint32_t modelID   = g_modelDestroyList[k * 2 + 0];
        const uint32_t nodeIndex = g_modelDestroyList[k * 2 + 1];
        const size_t modelEntry = g_modelMap.find(modelID);
        if (modelEntry == al::ModelMapPool::NOTFOUND) continue;
        std::vector<al::ALNode*>& nodes = g_modelMap.at(modelEntry).nodes;
        if (nodeIndex >= nodes.size()) continue;
        al::ALNode* node = nodes[nodeIndex];
        al::ALNodeImp* imp = node->imp;
        // Destroy if quiescent (the original reads *(imp+0x38+0x824) == 0).
        if (imp->quiescent == 0)
            al::ALUpdaterImp_Destroy(imp);
        if (nodeIndex == 0) {
            // Full removal: drop the model from ModelMap + UseModelMap.
            g_modelMap.remove(modelEntry);
            const size_t useIdx = g_useModelMap.find(modelID);
            if (useIdx != al::UseModelMapPool::NOTFOUND) g_useModelMap.remove(useIdx);
        } else {
            // Compaction: remove just this node (memmove semantics; the other
            // nodes' order is preserved).
            nodes.erase(nodes.begin() + static_cast<long>(nodeIndex));
        }
    }
    g_modelDestroyList.clear();

    // ── Phase 2: ModelCommandList ───────────────────────────────────────────
    std::vector<DALModelCommand>& cmds = modelCommandList();
    const size_t cmdCount = cmds.size();
    for (size_t ci = 0; ci < cmdCount; ++ci) {
        const DALModelCommand& c = cmds[ci];
        DALModelDraw(reinterpret_cast<void*>(c.winGroupPtr), c.modelDataPtr);  // the node ends up in the last-model store
        al::ALNode* node = reinterpret_cast<al::ALNode*>(DALModelGetLast());  // the node Draw just set
        al::ALNodeImp* imp = node->imp;
        al::ModelMat* mm = imp->modelMat;  // imp+0x70
        al::MatStateS* S = mm->S;          // mm+0x14

        // ── Colour ──────────────────────────────────────────────────────────
        float cr = c.colorR, cg = c.colorG, cb = c.colorB, ca = c.colorA;
        if (g_convTextureUse16 != 0 && g_gameStatus0x354 != 3) {
            bool skipLight = false;
            if (ca == 1.0f) {
                const uint32_t scr = al::ALNode_GetScreen(node);
                uint32_t mapID = g_alDMapScreen->id;
                if (mapID == 0) {
                    VFuncO<void (*)(al::Screen*)>(g_alDMapScreen->vtable, 0)(g_alDMapScreen);  // lazy init
                    mapID = g_alDMapScreen->id;
                }
                if (scr == mapID) skipLight = true;
            }
            if (!skipLight) {
                cg = cg * g_lightColor[1];
                cb = cb * g_lightColor[2];
                cr = cr * g_lightColor[0];
            }
        }
        // custom-colour reference (bit 4 of S->flags): the 4 colour floats sit
        // at +0x10 within the object customColor points at (i.e. +4 floats past
        // the base) — verified at 0x19c2ec. Otherwise White.
        const float* refColor = (S->flags & 0x10u) ? (S->customColor + 4) : g_white;
        const bool colorUnchanged =
            (refColor[0] == cr && refColor[1] == cg && refColor[2] == cb && refColor[3] == ca);
        if (!colorUnchanged) {
            // The original passes &local_38: one contiguous 4-float {R,G,B,A}
            // stack block (decompiled locals @0x38/0x34/0x30/0x2c). An explicit
            // array preserves the values under any host register allocation.
            float ccol[4] = {cr, cg, cb, ca};
            VFuncO<void (*)(al::ALNodeImp*, const float*)>(imp->vtable, 0x1ac / 4)(imp, ccol);  // SetBaseColor
        }
        if (c.flag52 != 0) {
            al::ALNodeImp_SetScale(imp, &c.scaleX);  // SetScale (direct call, 0x252cd0)
        } else {
            al::ALVector* vec = imp->vec;
            float* cur = VFuncO<float* (*)(al::ALVector*)>(vec->vtable, 0x3c / 4)(vec);  // GetScale
            if (al::ALVectorImp_IsEquals(cur, g_one) == 0)
                al::ALNodeImp_SetScaleF(imp, 1.0f);  // SetScaleF(1.0) (direct call, 0x252ae8)
        }

        // ── Position + vector flags + quat ──────────────────────────────────
        al::ALVector* vec = imp->vec;
        vec->data[0] = c.posX; vec->data[1] = c.posY; vec->data[2] = c.posZ;  // Assign
        if ((vec->flags & 1u) == 0)
            VFuncO<void (*)(al::ALVector*)>(vec->vtable, 0x10 / 4)(vec);  // Invalidate
        vec->flags = static_cast<uint8_t>(vec->flags | 0x21u);
        if (vec->linked != nullptr)
            vec->linked->flags = static_cast<uint8_t>((vec->linked->flags & 0xbf) | 0x40);
        al::ALNodeImp_SetQuat(imp, &c.quatX);  // SetQuat (direct call)

        // ── Material flag10 gate (flag4C) + draw-prio ───────────────────────
        const uint32_t curFlag10 = static_cast<uint32_t>(S->w >> 28);
        if (static_cast<uint32_t>(c.flag4C) != curFlag10) {
            VFuncO<void (*)(al::ALNodeImp*)>(imp->vtable, 0x1d8 / 4)(imp);  // InvalidateMaterial
            const int32_t meshCount =
                VFuncO<int32_t (*)(al::ALNodeImp*)>(imp->vtable, 0x114 / 4)(imp);  // GetMeshCount
            int32_t i = meshCount - 1;
            if (0 < i) {
                do {
                    al::ALModelImp* model = validMeshModel(imp, i);
                    if (model != nullptr) {
                        al::MeshMaterialList* T = model->d->t;
                        if (T != nullptr) {
                            for (uint32_t u = 0;
                                 T != nullptr &&
                                 u < static_cast<uint32_t>(
                                        VFuncO<int32_t (*)(al::MeshMaterialList*)>(T->vtable, 0x3c / 4)(T));
                                 ++u) {
                                al::ALMaterial* mat = al::ALModelImp_GetMeshMaterial(model, u);
                                VFuncO<void (*)(al::ALMaterial*)>(mat->vtable, 0x0c / 4)(mat);  // Begin
                                mat->modeWord =
                                    (mat->modeWord & 0x00ffffffu) |
                                    (static_cast<uint32_t>(c.flag4C) << 28);
                                VFuncO<void (*)(al::ALMaterial*)>(mat->vtable, 0x10 / 4)(mat);  // End
                                mat = al::ALModelImp_GetMeshMaterial(model, u);
                                VFuncO<void (*)(al::ALMaterial*)>(mat->vtable, 0x0c / 4)(mat);  // Begin
                                VFuncO<void (*)(al::ALMaterial*, int32_t)>(mat->vtable, 0x3c / 4)(
                                    mat, c.flag4C != 1);  // SetMode(flag4C != 1)
                                VFuncO<void (*)(al::ALMaterial*)>(mat->vtable, 0x10 / 4)(mat);  // End
                                T = model->d->t;  // re-read (loop condition)
                            }
                        }
                    }
                    --i;
                } while (i != 0);
            }
            // Draw-prio: flag4C==1 -> base-0x1000, else base.
            int32_t basePrio = al::ALNodeImp_GetBaseDrawPrio(imp);  // GetBaseDrawPrio (direct call)
            int32_t prio = (c.flag4C == 1) ? (basePrio - 0x1000) : basePrio;
            VFuncO<void (*)(al::ALNodeImp*, int32_t*)>(imp->vtable, 0x194 / 4)(imp, &prio);  // SetDrawPrio
        }

        // ── texID (flag48) ──────────────────────────────────────────────────
        const uint32_t texID = c.flag48;
        if (texID != 0) {
            al::TexHolder* holder = S->texHolder;
            al::ALTexture* curTex = holder->currentTex;
            bool textureChanged = false;
            al::ALTexture* tex = nullptr;
            if (curTex == nullptr) {
                VFuncO<void (*)(al::TexHolder*)>(holder->vtable, 0)(holder);  // lazy init
                curTex = holder->currentTex;  // re-read
                if (curTex != nullptr) {
                    // fall through to the compare
                } else {
                    al::TexResult* result = al::ALTextureImp_CreateTry(texID);
                    tex = result->texture;
                    if (tex == nullptr) {
                        VFuncO<void (*)(al::TexResult*)>(result->vtable, 0)(result);  // lazy load
                        tex = result->texture;
                    }
                    textureChanged = true;
                }
            }
            if (!textureChanged) {
                const uint32_t curID =
                    (curTex != nullptr && curTex->imp != nullptr) ? curTex->imp->id : 0;
                if (texID != curID) {
                    al::TexResult* result = al::ALTextureImp_CreateTry(texID);
                    tex = result->texture;
                    if (tex == nullptr) {
                        VFuncO<void (*)(al::TexResult*)>(result->vtable, 0)(result);  // lazy load
                        tex = result->texture;
                    }
                    textureChanged = true;
                }
            }
            if (textureChanged) {
                // do_texture: model-level SetTexture + mesh walk + flag52 + finalize.
                al::ALTextureImp* texImp =
                    (tex != nullptr && tex->imp != nullptr) ? tex->imp : &g_modelDummyTexImp;
                VFuncO<void (*)(al::ModelMat*, al::ALTextureImp*, int32_t)>(mm->vtable, 0x50 / 4)(
                    mm, texImp, 0);  // model SetTexture
                const int32_t meshCount =
                    VFuncO<int32_t (*)(al::ALNodeImp*)>(imp->vtable, 0x114 / 4)(imp);  // GetMeshCount
                int32_t i = meshCount - 1;
                if (0 < i) {
                    do {
                        al::ALModelImp* model = validMeshModel(imp, i);
                        if (model != nullptr) {
                            if (texID != 0) {
                                if (texImp != nullptr) {
                                    VFuncO<void (*)(al::ALTextureImp*, int32_t)>(texImp->vtable, 0x84 / 4)(texImp, 1);
                                    VFuncO<void (*)(al::ALTextureImp*, int32_t)>(texImp->vtable, 0x88 / 4)(texImp, 1);
                                }
                                al::MeshMaterialList* T = model->d->t;
                                if (T != nullptr) {
                                    for (uint32_t u = 0;
                                         T != nullptr &&
                                         u < static_cast<uint32_t>(
                                                VFuncO<int32_t (*)(al::MeshMaterialList*)>(T->vtable, 0x3c / 4)(T));
                                         ++u) {
                                        al::ALMaterial* mat = al::ALModelImp_GetMeshMaterial(model, u);
                                        VFuncO<void (*)(al::ALMaterial*)>(mat->vtable, 0x0c / 4)(mat);  // Begin
                                        al::ALMaterial_SetTexture(mat, tex);
                                        VFuncO<void (*)(al::ALMaterial*)>(mat->vtable, 0x10 / 4)(mat);  // End
                                        if (c.flag52 != 0) {
                                            mat = al::ALModelImp_GetMeshMaterial(model, u);
                                            VFuncO<void (*)(al::ALMaterial*)>(mat->vtable, 0x0c / 4)(mat);  // Begin
                                            VFuncO<void (*)(al::ALMaterial*, int32_t)>(mat->vtable, 0x48 / 4)(mat, 0);  // SetTexMode(0)
                                            VFuncO<void (*)(al::ALMaterial*)>(mat->vtable, 0x10 / 4)(mat);  // End
                                        } else {
                                            mat = al::ALModelImp_GetMeshMaterial(model, u);
                                            VFuncO<void (*)(al::ALMaterial*)>(mat->vtable, 0x0c / 4)(mat);  // Begin
                                            al::ALTexture* t1 = al::ALMaterial_GetTexture(mat, 0);
                                            if (t1 == nullptr) {
                                                VFuncO<void (*)(al::ALMaterial*)>(mat->vtable, 0x10 / 4)(mat);  // End
                                                mat = al::ALModelImp_GetMeshMaterial(model, u);
                                                VFuncO<void (*)(al::ALMaterial*)>(mat->vtable, 0x0c / 4)(mat);  // Begin
                                                VFuncO<void (*)(al::ALMaterial*, int32_t)>(mat->vtable, 0x48 / 4)(mat, 0);  // SetTexMode(0)
                                                VFuncO<void (*)(al::ALMaterial*)>(mat->vtable, 0x10 / 4)(mat);  // End
                                            } else {
                                                al::ALMaterial* mat2 = al::ALModelImp_GetMeshMaterial(model, u);
                                                VFuncO<void (*)(al::ALMaterial*)>(mat2->vtable, 0x0c / 4)(mat2);  // Begin
                                                al::ALTexture* t2 = al::ALMaterial_GetTexture(mat2, 0);
                                                uint32_t useAlpha =
                                                    (t2 != nullptr && t2->imp != nullptr)
                                                        ? t2->imp->IsUseAlpha()
                                                        : 0;
                                                VFuncO<void (*)(al::ALMaterial*)>(mat2->vtable, 0x10 / 4)(mat2);  // End
                                                VFuncO<void (*)(al::ALMaterial*)>(mat->vtable, 0x10 / 4)(mat);    // End (first)
                                                if (useAlpha != 0) {
                                                    mat = al::ALModelImp_GetMeshMaterial(model, u);
                                                    VFuncO<void (*)(al::ALMaterial*)>(mat->vtable, 0x0c / 4)(mat);  // Begin
                                                    VFuncO<void (*)(al::ALMaterial*, int32_t)>(mat->vtable, 0x48 / 4)(mat, 1);  // SetTexMode(1)
                                                    VFuncO<void (*)(al::ALMaterial*)>(mat->vtable, 0x10 / 4)(mat);  // End
                                                    mat = al::ALModelImp_GetMeshMaterial(model, u);
                                                    VFuncO<void (*)(al::ALMaterial*)>(mat->vtable, 0x0c / 4)(mat);  // Begin
                                                    VFuncO<void (*)(al::ALMaterial*, int32_t)>(mat->vtable, 0x4c / 4)(mat, 0x80);  // SetBlend(0x80)
                                                    VFuncO<void (*)(al::ALMaterial*)>(mat->vtable, 0x10 / 4)(mat);  // End
                                                } else {
                                                    mat = al::ALModelImp_GetMeshMaterial(model, u);
                                                    VFuncO<void (*)(al::ALMaterial*)>(mat->vtable, 0x0c / 4)(mat);  // Begin
                                                    VFuncO<void (*)(al::ALMaterial*, int32_t)>(mat->vtable, 0x48 / 4)(mat, 0);  // SetTexMode(0)
                                                    VFuncO<void (*)(al::ALMaterial*)>(mat->vtable, 0x10 / 4)(mat);  // End
                                                }
                                            }
                                        }
                                        T = model->d->t;  // re-read (loop condition)
                                    }
                                }
                            }
                        }
                        --i;
                    } while (i != 0);
                }
                if (c.flag52 != 0) {
                    VFuncO<void (*)(al::ALNodeImp*, uint8_t)>(imp->vtable, 0x1c0 / 4)(imp, 0);  // SetUseScale(0)
                    VFuncO<void (*)(al::ALNodeImp*, int32_t)>(imp->vtable, 0x1bc / 4)(imp, 0);   // SetObjFlag0(0)
                }
                if (tex != nullptr)
                    VFuncO<void (*)(al::ALTexture*)>(tex->vtable, 0x08 / 4)(tex);  // finalize (T0->vtable[2])
            }
        }
    }
    cmds.clear();
}

// ── DALModelDrawStart (0x19b1ac) ────────────────────────────────────────────
// Frame-boundary: for each model in ModelMap (entry order), mark nodes
// [refCount, nodeCount) in ModelDestroyList; then zero every UseModelMap
// refcount.
inline void DALModelDrawStart() {
    const size_t modelCount = g_modelMap.size();
    for (size_t i = 0; i < modelCount; ++i) {
        const uint32_t modelID = g_modelMap.at(i).modelID;
        uint32_t refCount = 0;
        const size_t useIdx = g_useModelMap.find(modelID);
        if (useIdx != al::UseModelMapPool::NOTFOUND)
            refCount = g_useModelMap.at(useIdx).refCount;
        const size_t nodeCount = g_modelMap.at(i).nodes.size();
        for (size_t nodeIndex = refCount; nodeIndex < nodeCount; ++nodeIndex) {
            g_modelDestroyList.push_back(modelID);
            g_modelDestroyList.push_back(static_cast<uint32_t>(nodeIndex));
        }
    }
    const size_t useCount = g_useModelMap.size();
    for (size_t i = 0; i < useCount; ++i)
        g_useModelMap.at(i).refCount = 0;
}

}}  // namespace gfx, dgf
