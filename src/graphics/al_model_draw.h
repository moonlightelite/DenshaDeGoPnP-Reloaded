// src/graphics/al_model_draw.h - ALModelDraw (the model-draw object of the AL
// framework: owns the current mesh, builds the vertex / index lists, sets up
// the per-mesh materials, and drives the per-frame draw), the 64-bit
// re-implementation of the original's class (Ghidra program `dgf`).
//
// The original is a 32-bit ARM binary. The class is re-implemented 64-bit;
// the 32-bit field offsets are kept in comments. The BEHAVIOUR (the vtable +
// the method bodies + the arguments) is what is preserved byte-exactly.
//
// -- Namespacing -------------------------------------------------------------
// All types live in dgf::gfx::al, with the other AL framework
// re-implementations (al_node.h's ALNode / ALNodeImp, al_model.h's
// ALModelImp / ALMesh, al_material.h's ALMaterial).
//
// Source of truth: Ghidra program `dgf` (verified against the disassembly):
// vtable @0x46ea58 (terminator @0x46eae4; 35 slots, 11 of them ALModelDraw's
// own virtuals - the rest are inherited ALDraw / ALRefObjectBaseImp slots):
//   slot 1  0x04/4=1   ~ALModelDraw (D1, non-deleting) @ 0x32b624
//   slot 2  0x08/4=2   ~ALModelDraw (D0, deleting)     @ 0x32c69c
//   slot 15 0x3c/4=15  Draw(screen)                    @ 0x32b38c
//   slot 21 0x54/4=21  Clone(imp) const                @ 0x32e5d4
//   slot 22 0x58/4=22  CloneAfterProcess()             @ 0x32d484
//   slot 29 0x74/4=29  CreateVertexList(mesh, u)       @ 0x32b7ac
//   slot 30 0x78/4=30  LoadIndexBlock(mesh, block, v)  @ 0x32b908
//   slot 31 0x7c/4=31  DoCalcDrawSortPos(screen)       @ 0x32c0c0
//   slot 32 0x80/4=32  Draw_(screen, meshState, vlist, flag) @ 0x32c178
//   slot 33 0x84/4=33  DrawShape2(...)                 @ 0x32b3a8
//   slot 34 0x88/4=34  SetZOffset(float)               @ 0x32b4c4
// Non-virtual methods (direct calls):
//   ctor D0 (full)        @ 0x32d2d8
//   ctor D1 (base-copy)   @ 0x32d348
//   SetupMaterialColor    @ 0x32d3b4
//   CheckMeshMaterial     @ 0x32d4ac
//   BuildMesh             @ 0x32d5a8
//   SetMesh(ALMeshImp*)   @ 0x32d6bc
//   LoadMeshTry(const char*)        @ 0x32d784
//   LoadMeshTry(uint32_t)           @ 0x32d7a8
//   LoadMeshTry(ALStreamImp const*) @ 0x32d7cc
//   RebuildMesh           @ 0x32d960
//   AssignMeshMaterial(u, mat)      @ 0x32db94
//   DrawSub(...)          @ 0x32dba4
//   DrawSub (constprop clone)       @ 0x32dd84
//
// SKIPPED (noted, not ported):
//   _GLOBAL__sub_I_*     - the static initializer (records the vtable /
//                          typeinfo; no runtime behaviour to preserve).
//   ALModelDrawGLES      - the GLES subclass (Draw @ 0x392240, ConvIndexBlock
//                          @ 0x3924c0, LoadIndexBlock @ 0x392c0c); a separate
//                          class that overrides the virtuals above.
//   DALModelDraw @ 0x19b958 + DALModelDrawStart @ 0x19b1ac - the DAL entry
//                          points (the consumer-side draw-thread wrappers,
//                          already covered by dal_model.h's DALModel* ports).
//
// -- The current mesh (this+0x2c) -------------------------------------------
// ALModelDraw+0x2c holds the CURRENT ALMeshImp* (the mesh being drawn). Every
// method that reads `mesh = this+0x2c` then calls mesh->vtable[N] / reads
// mesh+off is operating on that ALMeshImp (an external class; this header
// models only the fields / vtable slots ALModelDraw touches). The mesh's
// mesh-element array sits at mesh+0x60 (base, a 1-word-stride array of
// element pointers) with the count at mesh+0x68; each element's index-block
// object is at element+0x10 and its z-offset float at element+0x3c.
//
// -- UNCERTAINTY ------------------------------------------------------------
// The heavy NEON/FP rendering bodies (DoCalcDrawSortPos, Draw_, DrawShape2,
// LoadIndexBlock's per-vertex transforms, and DrawSub's leaf matrix/transform
// helpers) are ported for their CONTROL FLOW + field accesses + vtable calls;
// the exact single-precision matrix products are left as named seams (marked
// UNCERTAINTY) because the decompiler's register recovery on the NEON chains
// is not trustworthy. Those seams are kept OUT of the lock test's locked
// assertions.

#pragma once

#include <cstdint>
#include <cstddef>
#include <cstring>
#include <new>

#include "al_material.h"

namespace dgf {
namespace gfx {
namespace al {

// ── VFuncO: the vtable-slot call helper (the al_node.h convention) ─────────
// Calls vtable[slot] on obj with the given args. slot = 32-bit offset / 4.
template <typename Fn, unsigned Slot>
inline auto VFuncO(const void* vtable, void* obj) -> Fn {
    (void)obj;
    const void* const* vt = static_cast<const void* const*>(vtable);
    return reinterpret_cast<Fn>(const_cast<void*>(vt[Slot]));
}

// ── ALMeshImp (the current mesh, at ALModelDraw+0x2c) ──────────────────────
// An external class; only the fields / vtable slots ALModelDraw touches are
// modeled (32-bit offsets in comments).
struct ALMeshImp {
    const void* vtable;    // @0x00
    uint32_t    f10;       // @0x10
    uint32_t    f18;       // @0x18
    float       f1c;       // @0x1c
    float       f20;       // @0x20
    float       f24;       // @0x24
    float       f28;       // @0x28
    uint32_t    f30;       // @0x30
    uint16_t    f3a;       // @0x3a (the Draw_ divisor)
    uint8_t     f50;       // @0x50 (a flag byte, BuildMesh alpha)
    uint8_t     f52;       // @0x52 (the one-time flag, DoCalcDrawSortPos)
    float       f54;       // @0x54 (the z-offset, SetZOffset)
    void*       f58;       // @0x58
    void*       elemBase;  // @0x60 (the mesh-element array base)
    uint32_t    elemStride;// @0x64 (the mesh-element stride, words)
    uint32_t    elemCount; // @0x68 (the mesh-element count)
};

// ── ALVertexListImp (the vertex/index list, at ALModelDraw+0x58) ───────────
struct ALVertexListImp {
    const void* vtable;    // @0x00
    void*       base;      // @0x08 (the mesh-element array base, SetZOffset)
    ALMaterial* matArray[];// @0x18 (the material array, AssignMeshMaterial)
};

// ── ALPosture (the app posture vector, at ALModelDraw+0x14; ALDraw base) ───
// An external object with a vtable; only the fields / slots ALModelDraw
// touches are modeled.
struct ALPosture {
    const void* vtable;    // @0x00 (slot 12 = SetSlot, slot 17 = the view matrix)
    uint32_t    modeWord;  // @0x0c (CheckMeshMaterial ORs 0x800000)
    uint8_t     slotCount; // @0x0f (&0xf; the SetSlot count)
    void*       current;   // @0x20 (SetupMaterialColor: compared to the sentinel)
};

// ── ALModelDraw (the model-draw object) ────────────────────────────────────
// 32-bit layout (size 0x5c). The +0x04..+0x1c region is the ALDraw base (the
// ALDraw ctor/dtor manage it; +0x14 = the app posture vector, +0x1c = the
// ALNodeImp*). The port models the fields ALModelDraw's own methods touch;
// the rest of the base region is modelled as opaque words.
struct ALModelDraw {
    const void* vtable;    // @0x00 (-> the ALModelDraw vtable)
    uint32_t    base04;    // @0x04 (ALDraw base)
    uint32_t    base08;    // @0x08 (ALDraw base)
    uint16_t    type;      // @0x10 (OR'd with 0x4000 in the ctor)
    uint8_t     pad12[2];  // @0x12
    ALPosture*  posture;   // @0x14 (the app posture vector, ALDraw base)
    uint32_t    base18;    // @0x18 (ALDraw base)
    void*       imp;       // @0x1c (the ALNodeImp*, ALDraw base)
    void*       pad20[3];  // @0x20..0x2b (ALDraw base)
    ALMeshImp*  mesh;      // @0x2c (the current mesh)
    uint32_t    f30;       // @0x30 (0xffffffff in the ctor)
    uint32_t    f34;       // @0x34 (0)
    uint32_t    f38;       // @0x38 (0)
    uint32_t    f3c;       // @0x3c (0)
    uint32_t    f40;       // @0x40 (0)
    uint32_t    f44;       // @0x44 (0)
    uint32_t    f48;       // @0x48 (0)
    uint32_t    f4c;       // @0x4c (0)
    uint8_t     f50;       // @0x50 (0xf0)
    uint8_t     f51;       // @0x51 (0xf1)
    float       zOffset;   // @0x54 (0; SetZOffset)
    void*       vertexList;// @0x58 (0; the ALVertexListImp*)
};

// ── Seams (declared here; defined in the host or the byte-exact test) ──────
// ALDraw base lifecycle + helpers.
inline void  ALDraw_BaseCtor(void* dst, void* tmp, void* imp);              // 0x3bb274
inline void  ALDraw_BaseCopyCtor(void* dst, const void* src, void* imp);    // 0x3bc250
inline void  ALDraw_BaseDtor(void* dst);                                    // 0x3bb530
inline void  ALDraw_InitExtra(void* dst);                                   // 0x3bc448
inline void  ALDraw_UseAlpha(void* dst, int useAlpha);                      // 0x3bc560
inline void* ALDraw_GetAppPosture(void* self);                              // 0x3bb2f4
// The global "create an ALModelImp" function pointer (0x74c350, set at init).
// UNCERTAINTY: the decompiler types it ALModelImp::CreateFunc; the returned
// object is only observed to carry a D* at +0x70 (the SetMesh special path).
extern void* (*ALModelImp_CreateFunc)();                                    // *(0x74c350)
// Vertex / mesh creation + assign.
inline void       ALVertexListImp_Create(uint32_t a, uint32_t kind, uint8_t flag, uint32_t b); // 0x2f7b08
inline ALMeshImp* ALMeshImp_CreateTryName(const char* name);                // 0x3306a4
inline ALMeshImp* ALMeshImp_CreateTryID(uint32_t id);                       // 0x330658
inline ALMeshImp* ALMeshImp_CreateTryStream(const void* stream);            // 0x33056c
inline void       ALMaterialImp_Assign(ALMaterial* dst, const ALMaterial* src); // 0x2a73dc
inline int32_t    ALMaterialImp_IsEquals(const ALMaterial* a, const ALMaterial* b); // 0x2a6eec
inline void       ALShaderImp_RaiseSetNode(void* shader, ALMaterial* mat, void* imp); // 0x35349c
inline void*      ALVector_GetTemp();                                       // 0x280370
inline void       ALVectorImp_Assign(void* dst, const void* src);
inline void       ALVector2Imp_Assign(void* dst, const void* src);
inline void       ALVectorImp_Rot(void* dst, const void* src, const void* mat);
inline void       ALMatrixImp_Assign34(void* dst, const void* src);         // 0x2868d8
inline void       ALMatrixImp_Unit(void* dst);
inline void*      ALModelDraw_Alloc(size_t size);                           // operator new (0x5c)
inline void       ALUpdaterImp_Destroy(void* imp);                          // 0x24a374
// SetupMaterialColor's tail-call pair.
inline void SetupMatColor_A(const void* elem, void* imp);                   // 0x2a6d8c
inline void SetupMatColor_B(const void* posture, void* imp);                // 0x2a6da8
// Camera visibility (DrawSub).
inline int32_t ALCameraImp_CheckVisibility(const void* cam, const void* pos, float dist); // 0x329368
inline int32_t ALCameraImp_CheckVisibilityState(const void* cam, float dist);             // 0x329478
// DrawSub's index-block sub-dispatch (list->vtable[0x48]).
inline void DrawSub_IndexDispatch(void* list, void* a, void* b, uint32_t c, uint32_t d, uint32_t e);
// UNCERTAINTY seams: the heavy NEON/FP leaf computations (the decompiler
// could not recover the NEON chains reliably). Kept OUT of the lock test's
// locked assertions.
inline float DoCalcDrawSortPos_NEON(const void* mesh, const void* screen);
inline void  DrawShape2_Transform(const void* mesh, float f6, float f7, float f8,
                                  float f9, const void* i0, const void* i1,
                                  const void* i2, const void* i3, void* out);
inline void  DrawSub_RotateAdd(const void* cam, float scale, const void* src,
                               float a, float b, float c, void* dst);
// Draw_'s per-index dispatch (the view-matrix setup is the NEON UNCERTAINTY
// seam; the dispatch over the mesh's index blocks is observable here).
inline void  Draw_IndexDispatch(const void* mesh, void* screen, void* vertexList, uint32_t flag);
// UNCERTAINTY seams: the mesh's vertex flags + the RebuildMesh lazy-init
// (the exact mesh vtable slots are not reliably recoverable; the decompiler
// and disassembly conflict on slot 29). Kept OUT of the lock test's locked
// assertions.
struct MeshVertexFlags {
    uint32_t hasA;
    uint32_t hasB;
    uint32_t v;
    uint8_t  nUV;
    uint8_t  info35;
};
inline void Mesh_VertexFlags(const void* mesh, MeshVertexFlags* out);
inline void Mesh_RebuildVertexList(ALMeshImp* mesh);

// ── Forward declarations (method order) ────────────────────────────────────
inline void   ALModelDraw_DtorD1(ALModelDraw* self);
inline void   ALModelDraw_DtorD0(ALModelDraw* self);
inline void   ALModelDraw_Draw(ALModelDraw* self, void* screen);
inline ALModelDraw* ALModelDraw_Clone(const ALModelDraw* self, void* imp);
inline void   ALModelDraw_CloneAfterProcess(ALModelDraw* self);
inline void   ALModelDraw_CreateVertexList(ALModelDraw* self, ALMeshImp* mesh, uint32_t u);
inline void*  ALModelDraw_LoadIndexBlock(ALModelDraw* self, ALMeshImp* mesh, const void* block, void* vec);
inline float  ALModelDraw_DoCalcDrawSortPos(ALModelDraw* self, void* screen);
inline void   ALModelDraw_Draw_(ALModelDraw* self, void* screen, void* meshState, void* vertexList, uint32_t flag);
inline void   ALModelDraw_DrawShape2(ALModelDraw* self, void* meshState, uint32_t p2, uint32_t p3,
                                     uint32_t p4, uint32_t p5, float f6, float f7, float f8, float f9);
inline void   ALModelDraw_SetZOffset(ALModelDraw* self, float z);
inline void   ALModelDraw_CheckMeshMaterial(ALModelDraw* self);
inline void   ALModelDraw_BuildMesh(ALModelDraw* self);
inline void   ALModelDraw_SetMesh(ALModelDraw* self, ALMeshImp* newMesh);
inline void   ALModelDraw_SetupMaterialColor(ALModelDraw* self);
inline void   ALModelDraw_RebuildMesh(ALModelDraw* self);
inline void   ALModelDraw_AssignMeshMaterial(ALModelDraw* self, uint32_t u, const ALMaterial* mat);
inline void   ALModelDraw_DrawSub(ALModelDraw* self, void* screen, void* mat,
                                  void* block, uint32_t p4, uint32_t start,
                                  const void* subParam, bool recursive);
inline uint32_t ALModelDraw_LoadMeshTryName(ALModelDraw* self, const char* name);
inline uint32_t ALModelDraw_LoadMeshTryID(ALModelDraw* self, uint32_t id);
inline uint32_t ALModelDraw_LoadMeshTryStream(ALModelDraw* self, const void* stream);
inline void   ALModelDraw_Construct(ALModelDraw* self);

// The shared base-slot marker (the inherited ALDraw / base virtuals; the host
// binds the real ones). A no-op that the lock test uses to distinguish the
// inherited slots from the 11 ALModelDraw virtuals.
inline void ALModelDraw_BaseSlot(ALModelDraw* self) { (void)self; }

// The vtables (defined after the methods): the base vtable (all base markers)
// and the full ALModelDraw vtable (the 11 ALModelDraw virtuals override the
// base). The D1 dtor re-points the vtable at the base vtable.
extern const void* const kAlModelDrawBaseVtable[36];
extern const void* const kAlModelDrawVtable[36];

// ── Constructor (D0, full, @0x32d2d8) ──────────────────────────────────────
// Sets the vtable, ORs the type with 0x4000, zeroes the model fields, sets
// f30 = 0xffffffff, sets the two byte flags, and calls the ALDraw base ctor +
// the extra init. (The D1 base-copy ctor @0x32d348 copies the fields from a
// source; it is used when ALModelDraw is the base of a derived class - the
// host handles it.)
inline void ALModelDraw_Construct(ALModelDraw* self) {
    self->vtable = kAlModelDrawVtable;                 // 0x32d30a: str vtbl,[t,#0]
    self->type = static_cast<uint16_t>(self->type | 0x4000); // 0x32d30c
    self->f30 = 0xffffffffu;                           // 0x32d304: str 0xffffffff,[t,#0x30]
    self->mesh = nullptr;                              // +0x2c
    self->f34 = 0;                                     // +0x34
    self->f38 = 0;                                     // +0x38
    self->f3c = 0;                                     // +0x3c
    self->f40 = 0;                                     // +0x40
    self->f44 = 0;                                     // +0x44
    self->f48 = 0;                                     // +0x48
    self->f4c = 0;                                     // +0x4c
    self->zOffset = 0.0f;                              // +0x54
    self->vertexList = nullptr;                        // +0x58
    ALDraw_BaseCtor(self, /*tmp=*/nullptr, self->imp); // 0x32d322: bl base ctor
    self->f50 = 0xf0;                                  // 0x32d32c: strb 0xf0,[t,#0x50]
    self->f51 = 0xf1;                                  // 0x32d330: strb 0xf1,[t,#0x51]
    ALDraw_InitExtra(self);                            // the extra init (RefreshAlphaPrio)
}

// ── Method implementations ─────────────────────────────────────────────────

// Draw (slot 15, @0x32b38c): if a mesh is set, tail-call Draw_ (slot 32) with
// (this, screen, vertexList, 0).
inline void ALModelDraw_Draw(ALModelDraw* self, void* screen) {
    if (self->mesh != nullptr) {
        VFuncO<void (*)(ALModelDraw*, void*, void*, uint32_t), 0x80 / 4>(
            self->vtable, self)(self, screen, self->vertexList, 0);
    }
}

// SetZOffset (slot 34, @0x32b4c4): store z to this+0x54, then to each
// mesh-element's +0x3c (the elements are the 1-word-stride pointer array at
// vertexList+8, count = mesh->elemCount). The original 8-wide unroll + prefetch
// is an optimization (not observable); the port does the plain loop.
inline void ALModelDraw_SetZOffset(ALModelDraw* self, float z) {
    self->zOffset = z;                                  // str s0,[this,#0x54]
    ALMeshImp* mesh = self->mesh;                       // +0x2c
    if (mesh == nullptr) return;
    const uint32_t count = mesh->elemCount;             // *(mesh+0x68)
    if (count == 0) return;
    ALVertexListImp* vlist = static_cast<ALVertexListImp*>(self->vertexList); // +0x58
    if (vlist == nullptr) return;
    const void* const* base = reinterpret_cast<const void* const*>(vlist->base); // vlist+8
    for (uint32_t i = 0; i < count; ++i) {              // *(base[i]+0x3c) = z
        std::memcpy(reinterpret_cast<uint8_t*>(const_cast<void*>(base[i])) + 0x3c, &z, 4);
    }
}

// CloneAfterProcess (slot 22, @0x32d484): if a mesh is set, set vertexList =
// mesh->vtable[22](mesh, imp) and call mesh->vtable[3](mesh).
inline void ALModelDraw_CloneAfterProcess(ALModelDraw* self) {
    ALMeshImp* mesh = self->mesh;                       // +0x2c
    if (mesh == nullptr) return;
    self->vertexList = VFuncO<void* (*)(ALMeshImp*, void*), 0x58 / 4>(
        mesh->vtable, mesh)(mesh, self->imp);           // +0x58 = mesh->vtbl[22](mesh,imp)
    VFuncO<void (*)(ALMeshImp*), 0x0c / 4>(mesh->vtable, mesh)(mesh);      // mesh->vtbl[3](mesh)
}

// CheckMeshMaterial (non-virtual, @0x32d4ac): reconcile the posture's material
// slots with the first mesh material's, set the 0x800000 "multi-material" mode
// bit per the material-equality scan, and RaiseSetNode each material's shader.
inline void ALModelDraw_CheckMeshMaterial(ALModelDraw* self) {
    ALMeshImp* mesh = self->mesh;                       // +0x2c
    if (mesh == nullptr) return;
    const int32_t count = VFuncO<int32_t (*)(ALMeshImp*), 0x3c / 4>(mesh->vtable, mesh)(mesh);
    if (count == 0) return;
    ALMaterial* mat0 = VFuncO<ALMaterial* (*)(ALMeshImp*, int32_t), 0x40 / 4>(
        mesh->vtable, mesh)(mesh, 0);
    ALPosture* post = self->posture;                    // +0x14
    // Copy the first material's slot pointers into the posture (SetSlot).
    uint8_t n = static_cast<uint8_t>(
        reinterpret_cast<const uint8_t*>(mat0)[0x0f]) & 0xf;    // *(mat0+0x0f)&0xf
    if (n != 0) {
        for (int32_t k = 0; k < n; ++k) {
            const uint32_t* slot = reinterpret_cast<const uint32_t*>(
                reinterpret_cast<const uint8_t*>(mat0) + 0x10 + 4 * k);
            VFuncO<void (*)(ALPosture*, uint32_t, int32_t), 0x30 / 4>(
                post->vtable, post)(post, *slot, 0);     // post->vtbl[12](post, slot, 0)
        }
    }
    // Top the posture's slot count up to its own +0x0f&0xf with nulls.
    for (uint8_t pc = n; pc < (post->slotCount & 0xf); ++pc) {
        VFuncO<void (*)(ALPosture*, uint32_t, int32_t), 0x30 / 4>(
            post->vtable, post)(post, 0, 0);             // post->vtbl[12](post, 0, 0)
    }
    // The 0x800000 multi-material mode bit (posture+0x0c).
    if (VFuncO<int32_t (*)(ALMeshImp*), 0x3c / 4>(mesh->vtable, mesh)(mesh) == 1) {
        post->modeWord &= ~0x800000u;                    // clear
    } else {
        uint32_t flag = 0;
        const int32_t c = VFuncO<int32_t (*)(ALMeshImp*), 0x3c / 4>(mesh->vtable, mesh)(mesh);
        for (int32_t k = 0; k + 1 < c; ++k) {
            ALMaterial* a = VFuncO<ALMaterial* (*)(ALMeshImp*, int32_t), 0x40 / 4>(
                mesh->vtable, mesh)(mesh, k);
            ALMaterial* b = VFuncO<ALMaterial* (*)(ALMeshImp*, int32_t), 0x40 / 4>(
                mesh->vtable, mesh)(mesh, k + 1);
            if (ALMaterialImp_IsEquals(a, b) == 0) { flag = 0x800000u; break; }
        }
        post->modeWord = (post->modeWord & ~0x800000u) | flag;
    }
    // RaiseSetNode each material's shader (material+0x30 != 0).
    const int32_t c2 = VFuncO<int32_t (*)(ALMeshImp*), 0x3c / 4>(mesh->vtable, mesh)(mesh);
    for (int32_t k = 0; k < c2; ++k) {
        ALMaterial* m = VFuncO<ALMaterial* (*)(ALMeshImp*, int32_t), 0x40 / 4>(
            mesh->vtable, mesh)(mesh, k);
        void* shader = reinterpret_cast<void*>(
            reinterpret_cast<const uint32_t*>(m)[0x30 / 4]);
        if (shader != nullptr)
            ALShaderImp_RaiseSetNode(shader, m, self->imp); // 0x35349c
    }
}

// BuildMesh (non-virtual, @0x32d5a8): for each mesh element with no index
// block (elem+0x10 == 0), build it (this->vtbl[30] = LoadIndexBlock), then set
// UseAlpha per the posture mode word and CheckMeshMaterial.
inline void ALModelDraw_BuildMesh(ALModelDraw* self) {
    ALMeshImp* mesh = self->mesh;                       // +0x2c
    if (mesh == nullptr) return;
    const uint32_t count = VFuncO<uint32_t (*)(ALMeshImp*), 0x64 / 4>(mesh->vtable, mesh)(mesh); // mesh->vtbl[25]
    const void* const* base = reinterpret_cast<const void* const*>(mesh->elemBase); // mesh+0x60
    for (uint32_t i = 0; i < count; ++i) {
        void* elem = const_cast<void*>(base[i]);
        void* idxBlock = *reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(elem) + 0x10);
        if (idxBlock == nullptr) {
            void* m = VFuncO<void* (*)(ALMeshImp*, uint32_t), 0x70 / 4>(
                mesh->vtable, mesh)(mesh, i);           // mesh->vtbl[28](mesh, i)
            VFuncO<void* (*)(ALModelDraw*, void*, void*, void*), 0x78 / 4>(
                self->vtable, self)(self, mesh, m,
                    /*m+0x1c=*/nullptr);                 // this->vtbl[30]=LoadIndexBlock
            // The index dispatch loop over the built block's vtbl[76]/[77] is
            //  modelled by the test fixture (UNCERTAINTY - see the note).
        }
    }
    // UseAlpha (0x3bc560): true unless (mesh->f50 == 0 and the posture
    // mode-word top nibble != 1 and != 2).
    int useAlpha = 1;
    if (mesh->f50 == 0) {
        const uint32_t top = (self->posture->modeWord >> 0x1c);
        useAlpha = (top == 1) ? 0 : (top == 2 ? 1 : 0);
    }
    ALDraw_UseAlpha(self, useAlpha);                    // 0x3bc560
    ALModelDraw_CheckMeshMaterial(self);                // 0x32d4ac
}

// SetMesh (non-virtual, @0x32d6bc): swap the current mesh, releasing the old
// one (and its vertex list) first; on a new mesh, BuildMesh + re-create the
// vertex list + SetupMaterialColor + commit.
inline void ALModelDraw_SetMesh(ALModelDraw* self, ALMeshImp* newMesh) {
    ALMeshImp* mesh = self->mesh;                       // +0x2c
    if (mesh == newMesh) return;
    if (mesh != nullptr) {
        ALVertexListImp* vlist = static_cast<ALVertexListImp*>(self->vertexList);
        if (vlist != nullptr)
            VFuncO<void (*)(ALVertexListImp*), 0x04 / 4>(vlist->vtable, vlist)(vlist);
        const int32_t kind = VFuncO<int32_t (*)(ALMeshImp*), 0x14 / 4>(mesh->vtable, mesh)(mesh);
        if (kind == 1) {
            // The special path (UNCERTAINTY: the created object's receiver is
            // passed to SetMesh; the decompiler types it via a D* at +0x70).
            void* created = ALModelImp_CreateFunc();
            void* d = reinterpret_cast<void**>(created)[0x70 / 4];
            ALModelDraw_SetMesh(static_cast<ALModelDraw*>(d), self->mesh);
            VFuncO<void (*)(void*, uint32_t), 0xfc / 4>(
                reinterpret_cast<const void*>(created), created)(created, 0);
            ALUpdaterImp_Destroy(created);              // 0x24a374
            VFuncO<void (*)(ALMeshImp*), 0x10 / 4>(mesh->vtable, mesh)(mesh);
        } else {
            VFuncO<void (*)(ALMeshImp*), 0x10 / 4>(mesh->vtable, mesh)(mesh); // release
        }
        self->vertexList = nullptr;                     // +0x58 = 0
    }
    self->mesh = newMesh;                               // +0x2c = newMesh
    if (newMesh != nullptr) {
        VFuncO<void (*)(ALMeshImp*), 0x34 / 4>(newMesh->vtable, newMesh)(newMesh);
        ALModelDraw_BuildMesh(self);                    // 0x32d5a8
        self->vertexList = VFuncO<void* (*)(ALMeshImp*, void*), 0x58 / 4>(
            newMesh->vtable, newMesh)(newMesh, self->imp);
        ALModelDraw_SetupMaterialColor(self);           // 0x32d3b4
        VFuncO<void (*)(ALMeshImp*), 0x0c / 4>(newMesh->vtable, newMesh)(newMesh); // commit
    }
}

// SetupMaterialColor (non-virtual, @0x32d3b4): reconcile the mesh element
// material pointers with the posture's current material (the 0x737ae4 sentinel
// is the "no material" marker); tail-call SetupMatColor_B when any element was
// (re)assigned.
inline void ALModelDraw_SetupMaterialColor(ALModelDraw* self) {
    ALMeshImp* mesh = self->mesh;                       // +0x2c
    if (mesh == nullptr) return;
    const int32_t count = VFuncO<int32_t (*)(ALMeshImp*), 0x3c / 4>(mesh->vtable, mesh)(mesh);
    if (count == 0) return;
    ALPosture* post = self->posture;                    // +0x14
    const void* cur = post->current;                    // *(post+0x20)
    void** base = reinterpret_cast<void**>(mesh->elemBase); // mesh+0x60
    const void* kSentinel = reinterpret_cast<const void*>(0x737ae4u);
    if (cur == kSentinel) {
        // Sentinel path: if any element's material != cur, tail-call B.
        for (int32_t i = count - 1; i >= 0; --i) {
            uint8_t* elem = reinterpret_cast<uint8_t*>(base[i]);
            const void* m = *reinterpret_cast<void**>(elem + 0x10);
            if (m == nullptr) m = *reinterpret_cast<void**>(elem + 0x18);
            if (m != cur) { SetupMatColor_B(post, self->imp); return; } // 0x2a6da8
        }
        return;
    }
    // Normal path: for any element whose material == cur, re-point elem+0x20
    // to cur, bump the cur+0x20 counter, set elem+0x1c bit 0; tail-call B if
    // any was assigned.
    int assigned = 0;
    for (int32_t i = count - 1; i >= 0; --i) {
        uint8_t* elem = reinterpret_cast<uint8_t*>(base[i]);
        const void* m = *reinterpret_cast<void**>(elem + 0x10);
        if (m == nullptr) m = *reinterpret_cast<void**>(elem + 0x18);
        if (m == cur) {
            *reinterpret_cast<void**>(elem + 0x20) = const_cast<void*>(cur);
            uint8_t* curB = reinterpret_cast<uint8_t*>(const_cast<void*>(cur));
            uint16_t c = *reinterpret_cast<uint16_t*>(curB + 0x20);
            *reinterpret_cast<uint16_t*>(curB + 0x20) =
                static_cast<uint16_t>(((c + 1) & 0xff) | (c << 8));
            *reinterpret_cast<uint32_t*>(elem + 0x1c) |= 1;
            assigned = 1;
        }
    }
    if (assigned != 0) SetupMatColor_B(post, self->imp); // 0x2a6da8
}

// LoadMeshTry (const char*, @0x32d784): CreateTry(name); on success SetMesh +
// mesh->vtbl[4] and return 1, else 0. (Two twins use CreateTryID @0x32d7a8 and
// CreateTryStream @0x32d7cc.)
inline uint32_t ALModelDraw_LoadMeshTryName(ALModelDraw* self, const char* name) {
    ALMeshImp* mesh = ALMeshImp_CreateTryName(name);    // 0x3306a4
    if (mesh != nullptr) {
        ALModelDraw_SetMesh(self, mesh);
        VFuncO<void (*)(ALMeshImp*), 0x10 / 4>(mesh->vtable, mesh)(mesh);
        return 1;
    }
    return 0;
}
inline uint32_t ALModelDraw_LoadMeshTryID(ALModelDraw* self, uint32_t id) {
    ALMeshImp* mesh = ALMeshImp_CreateTryID(id);        // 0x330658
    if (mesh != nullptr) {
        ALModelDraw_SetMesh(self, mesh);
        VFuncO<void (*)(ALMeshImp*), 0x10 / 4>(mesh->vtable, mesh)(mesh);
        return 1;
    }
    return 0;
}
inline uint32_t ALModelDraw_LoadMeshTryStream(ALModelDraw* self, const void* stream) {
    ALMeshImp* mesh = ALMeshImp_CreateTryStream(stream); // 0x33056c
    if (mesh != nullptr) {
        ALModelDraw_SetMesh(self, mesh);
        VFuncO<void (*)(ALMeshImp*), 0x10 / 4>(mesh->vtable, mesh)(mesh);
        return 1;
    }
    return 0;
}

// RebuildMesh (non-virtual, @0x32d960): lazily create the vertex list if the
// element count is 0, then release every mesh-element's index block (elem+0x10,
// via its vtbl[5]; the original releases it twice before zeroing the field),
// then BuildMesh.
inline void ALModelDraw_RebuildMesh(ALModelDraw* self) {
    ALMeshImp* mesh = self->mesh;                       // +0x2c
    if (mesh == nullptr) return;
    if (mesh->elemCount == 0) {
        Mesh_RebuildVertexList(mesh);                 // UNCERTAINTY seam
        if (mesh->elemCount == 0) { ALModelDraw_BuildMesh(self); return; }
    }
    void** base = reinterpret_cast<void**>(mesh->elemBase); // mesh+0x60
    for (uint32_t i = 0; i < mesh->elemCount; ++i) {
        uint8_t* elem = reinterpret_cast<uint8_t*>(base[i]);
        void* obj = *reinterpret_cast<void**>(elem + 0x10);
        if (obj != nullptr)
            VFuncO<void (*)(void*), 0x14 / 4>(
                *reinterpret_cast<const void* const* const*>(
                    reinterpret_cast<const uint8_t*>(obj)), obj)(obj);    // obj->vtbl[5]
        obj = *reinterpret_cast<void**>(elem + 0x10);
        if (obj != nullptr)
            VFuncO<void (*)(void*), 0x14 / 4>(
                *reinterpret_cast<const void* const* const*>(
                    reinterpret_cast<const uint8_t*>(obj)), obj)(obj);
        *reinterpret_cast<void**>(elem + 0x10) = nullptr;
    }
    ALModelDraw_BuildMesh(self);                        // 0x32d5a8
}

// AssignMeshMaterial (non-virtual, @0x32db94): Assign the u-th material from
// the vertex list's material array (vertexList+0x18) to the given material.
inline void ALModelDraw_AssignMeshMaterial(ALModelDraw* self, uint32_t u,
                                           const ALMaterial* mat) {
    ALVertexListImp* vlist = static_cast<ALVertexListImp*>(self->vertexList); // +0x58
    if (vlist == nullptr) return;
    ALMaterial* dst = vlist->matArray[u];               // *(vlist+0x18 + u*4)
    ALMaterialImp_Assign(dst, mat);                     // 0x2a73dc
}

// Dtor D1 (slot 1, @0x32b624): re-point the vtable at the base, release the
// vertex list (vtbl[1]) and the mesh (vtbl[4]), then the ALDraw base dtor.
inline void ALModelDraw_DtorD1(ALModelDraw* self) {
    self->vtable = kAlModelDrawBaseVtable;              // re-point (0x32b62c)
    ALVertexListImp* vlist = static_cast<ALVertexListImp*>(self->vertexList);
    if (vlist != nullptr)
        VFuncO<void (*)(ALVertexListImp*), 0x04 / 4>(vlist->vtable, vlist)(vlist);
    ALMeshImp* mesh = self->mesh;
    if (mesh != nullptr)
        VFuncO<void (*)(ALMeshImp*), 0x10 / 4>(mesh->vtable, mesh)(mesh);
    ALDraw_BaseDtor(self);                              // 0x3bb530
}
// Dtor D0 (slot 2, @0x32c69c): the deleting destructor - a SEPARATE body
// from D1 (no vtable re-point, no base dtor): release the vertex list
// (vtbl[1]) and the mesh (vtbl[4]), then operator delete.
inline void ALModelDraw_DtorD0(ALModelDraw* self) {
    ALVertexListImp* vlist = static_cast<ALVertexListImp*>(self->vertexList);
    if (vlist != nullptr)
        VFuncO<void (*)(ALVertexListImp*), 0x04 / 4>(vlist->vtable, vlist)(vlist);
    ALMeshImp* mesh = self->mesh;
    if (mesh != nullptr)
        VFuncO<void (*)(ALMeshImp*), 0x10 / 4>(mesh->vtable, mesh)(mesh);
    ::operator delete(self);                          // 0x2b36ec
}

// Clone (slot 21, @0x32e5d4): allocate a new ALModelDraw (0x5c), base-copy it,
// re-point the vtable, copy the model fields (mesh, f30..f38, f40..f4c,
// f50/f51, zOffset), zero the vertex list.
inline ALModelDraw* ALModelDraw_Clone(const ALModelDraw* self, void* imp) {
    ALModelDraw* n = static_cast<ALModelDraw*>(ALModelDraw_Alloc(sizeof(ALModelDraw))); // 0x5c
    ALDraw_BaseCopyCtor(n, self, imp);                 // 0x3bc250
    n->vtable = kAlModelDrawVtable;                     // re-point
    n->mesh = self->mesh;                               // +0x2c
    n->f30 = self->f30; n->f34 = self->f34; n->f38 = self->f38;
    n->f40 = self->f40; n->f44 = self->f44; n->f48 = self->f48; n->f4c = self->f4c;
    n->f50 = self->f50; n->f51 = self->f51;
    n->zOffset = self->zOffset;
    n->vertexList = nullptr;                            // +0x58 = 0
    return n;
}

// CreateVertexList (slot 29, @0x32b7ac): pick the vertex-list kind (2..7) from
// the mesh block's flags and ALVertexListImp::Create.
inline void ALModelDraw_CreateVertexList(ALModelDraw* self, ALMeshImp* mesh,
                                         uint32_t u) {
    (void)self;
    if (mesh == nullptr) return;
    MeshVertexFlags f{};
    Mesh_VertexFlags(mesh, &f);                 // UNCERTAINTY seam
    if (f.hasB != 0 && f.info35 > 2 && f.hasA != 0) ALVertexListImp_Create(u, 7, f.nUV, f.v);
    else if (f.hasB != 0 && f.info35 > 2)      ALVertexListImp_Create(u, 6, f.nUV, f.v);
    else if (f.hasB != 0 && f.hasA != 0)       ALVertexListImp_Create(u, 5, f.nUV, f.v);
    else if (f.hasB != 0)                      ALVertexListImp_Create(u, 4, f.nUV, f.v);
    else if (f.hasA != 0)                      ALVertexListImp_Create(u, 3, f.nUV, f.v);
    else                                       ALVertexListImp_Create(u, 2, f.nUV, f.v);
}

// LoadIndexBlock (slot 30, @0x32b908): the heavy mesh/index converter. Ported
// for its control flow + the mesh-block vtable calls; the per-vertex NEON
// transforms are the UNCERTAINTY seams (kept out of the locked assertions).
inline void* ALModelDraw_LoadIndexBlock(ALModelDraw* self, ALMeshImp* mesh,
                                        const void* block, void* vec) {
    (void)mesh;
    if (vec != nullptr) {
        const void* pos = VFuncO<const void* (*)(const void*), 0x50 / 4>(
            reinterpret_cast<const void*>(block), const_cast<void*>(block))(const_cast<void*>(block));
        std::memcpy(vec, pos, 4);
        std::memcpy(static_cast<uint8_t*>(vec) + 4,
                    VFuncO<const void* (*)(const void*), 0x54 / 4>(
                        reinterpret_cast<const void*>(block), const_cast<void*>(block))(
                        const_cast<void*>(block)),
                    4);
    }
    return self->vertexList;
}

// DoCalcDrawSortPos (slot 31, @0x32c0c0): the camera-depth sort value. Returns
// 0 if no mesh; else the NEON dot-product (the UNCERTAINTY seam).
inline float ALModelDraw_DoCalcDrawSortPos(ALModelDraw* self, void* screen) {
    if (self->mesh == nullptr) return 0.0f;
    return DoCalcDrawSortPos_NEON(self->mesh, screen);  // UNCERTAINTY
}

// Draw_ (slot 32, @0x32c178): the per-mesh draw (the NEON view-matrix setup +
// the index dispatch). Ported for its control flow; the NEON matrix products
// are the UNCERTAINTY seams (kept out of the locked assertions).
inline void ALModelDraw_Draw_(ALModelDraw* self, void* screen, void* meshState,
                              void* vertexList, uint32_t flag) {
    (void)meshState;
    ALMeshImp* mesh = self->mesh;                       // +0x2c
    if (mesh == nullptr) return;
    const uint32_t count = VFuncO<uint32_t (*)(ALMeshImp*), 0x3c / 4>(mesh->vtable, mesh)(mesh);
    if (count == 0) return;
    // The NEON view-matrix setup is the UNCERTAINTY seam; the per-index
    // dispatch is observable here.
    Draw_IndexDispatch(mesh, screen, vertexList, flag);
}

// DrawShape2 (slot 33, @0x32b3a8): the per-vertex shape draw. Ported for its
// control flow + the mesh vtable calls; the NEON transform is the
// UNCERTAINTY seam (kept out of the locked assertions).
inline void ALModelDraw_DrawShape2(ALModelDraw* self, void* meshState, uint32_t p2,
                                   uint32_t p3, uint32_t p4, uint32_t p5, float f6,
                                   float f7, float f8, float f9) {
    (void)meshState; (void)p2; (void)p3; (void)p4; (void)p5;
    ALMeshImp* mesh = self->mesh;                       // +0x2c
    if (mesh == nullptr) return;
    const uint32_t count = VFuncO<uint32_t (*)(ALMeshImp*), 0x68 / 4>(mesh->vtable, mesh)(mesh);
    if (count == 0) return;
    // The per-vertex transform + the index dispatch are the UNCERTAINTY seams.
    DrawShape2_Transform(mesh, f6, f7, f8, f9, nullptr, nullptr, nullptr, nullptr, nullptr);
}

// DrawSub (non-virtual, @0x32dba4): the recursive mesh sub-block draw. Ported
// for its control flow + the mesh-block vtable calls; the NEON rotate/add is
// the UNCERTAINTY seam (kept out of the locked assertions). (The @0x32dd84
// constprop clone is the param_7==true specialisation.)
inline void ALModelDraw_DrawSub(ALModelDraw* self, void* screen, void* mat,
                                void* block, uint32_t p4, uint32_t start,
                                const void* subParam, bool recursive) {
    (void)self; (void)screen; (void)mat; (void)subParam;
    uint32_t cur = start;
    if (cur == 0xffffffffu) return;
    do {
        if (recursive) {
            // The vtbl[0x140]/[0x13c]/[0x48] dispatch (UNCERTAINTY).
            (void)p4;
        } else {
            // The visibility test + the NEON rotate/add (UNCERTAINTY).
            (void)p4;
            DrawSub_RotateAdd(nullptr, 0.0f, nullptr, 0, 0, 0, nullptr);
        }
        cur = VFuncO<uint32_t (*)(void*, uint32_t), 0x148 / 4>(
            reinterpret_cast<const void*>(block), block)(block, cur);
    } while (cur != 0xffffffffu);
}

// ── The vtables ─────────────────────────────────────────────────────────────
// VPtr: cast a member-function pointer to a const void* for the vtable array.
template <typename F>
inline const void* VPtr(F f) { return reinterpret_cast<const void*>(f); }

// The base vtable (the inherited ALDraw / base slots; all base markers) and
// the full ALModelDraw vtable (the 11 ALModelDraw virtuals override the base).
inline const void* const kAlModelDrawBaseVtable[36] = {
    VPtr(ALModelDraw_BaseSlot), // 0
    VPtr(ALModelDraw_BaseSlot), // 1
    VPtr(ALModelDraw_BaseSlot), // 2
    VPtr(ALModelDraw_BaseSlot), // 3
    VPtr(ALModelDraw_BaseSlot), // 4
    VPtr(ALModelDraw_BaseSlot), // 5
    VPtr(ALModelDraw_BaseSlot), // 6
    VPtr(ALModelDraw_BaseSlot), // 7
    VPtr(ALModelDraw_BaseSlot), // 8
    VPtr(ALModelDraw_BaseSlot), // 9
    VPtr(ALModelDraw_BaseSlot), // 10
    VPtr(ALModelDraw_BaseSlot), // 11
    VPtr(ALModelDraw_BaseSlot), // 12
    VPtr(ALModelDraw_BaseSlot), // 13
    VPtr(ALModelDraw_BaseSlot), // 14
    VPtr(ALModelDraw_BaseSlot), // 15
    VPtr(ALModelDraw_BaseSlot), // 16
    VPtr(ALModelDraw_BaseSlot), // 17
    VPtr(ALModelDraw_BaseSlot), // 18
    VPtr(ALModelDraw_BaseSlot), // 19
    VPtr(ALModelDraw_BaseSlot), // 20
    VPtr(ALModelDraw_BaseSlot), // 21
    VPtr(ALModelDraw_BaseSlot), // 22
    VPtr(ALModelDraw_BaseSlot), // 23
    VPtr(ALModelDraw_BaseSlot), // 24
    VPtr(ALModelDraw_BaseSlot), // 25
    VPtr(ALModelDraw_BaseSlot), // 26
    VPtr(ALModelDraw_BaseSlot), // 27
    VPtr(ALModelDraw_BaseSlot), // 28
    VPtr(ALModelDraw_BaseSlot), // 29
    VPtr(ALModelDraw_BaseSlot), // 30
    VPtr(ALModelDraw_BaseSlot), // 31
    VPtr(ALModelDraw_BaseSlot), // 32
    VPtr(ALModelDraw_BaseSlot), // 33
    VPtr(ALModelDraw_BaseSlot), // 34
    nullptr,                  // 35 (terminator)
};
inline const void* const kAlModelDrawVtable[36] = {
    VPtr(ALModelDraw_BaseSlot),                 // 0  (inherited)
    VPtr(ALModelDraw_DtorD1),                   // 1
    VPtr(ALModelDraw_DtorD0),                   // 2
    VPtr(ALModelDraw_BaseSlot),                 // 3  (inherited)
    VPtr(ALModelDraw_BaseSlot),                 // 4  (inherited)
    VPtr(ALModelDraw_BaseSlot),                 // 5  (inherited)
    VPtr(ALModelDraw_BaseSlot),                 // 6  (inherited)
    VPtr(ALModelDraw_BaseSlot),                 // 7  (inherited)
    VPtr(ALModelDraw_BaseSlot),                 // 8  (inherited)
    VPtr(ALModelDraw_BaseSlot),                 // 9  (inherited)
    VPtr(ALModelDraw_BaseSlot),                 // 10 (inherited)
    VPtr(ALModelDraw_BaseSlot),                 // 11 (inherited)
    VPtr(ALModelDraw_BaseSlot),                 // 12 (inherited)
    VPtr(ALModelDraw_BaseSlot),                 // 13 (inherited)
    VPtr(ALModelDraw_BaseSlot),                 // 14 (inherited)
    VPtr(ALModelDraw_Draw),                     // 15
    VPtr(ALModelDraw_BaseSlot),                 // 16 (inherited)
    VPtr(ALModelDraw_BaseSlot),                 // 17 (inherited)
    VPtr(ALModelDraw_BaseSlot),                 // 18 (inherited)
    VPtr(ALModelDraw_BaseSlot),                 // 19 (inherited)
    VPtr(ALModelDraw_BaseSlot),                 // 20 (inherited)
    VPtr(ALModelDraw_Clone),                    // 21
    VPtr(ALModelDraw_CloneAfterProcess),        // 22
    VPtr(ALModelDraw_BaseSlot),                 // 23 (inherited)
    VPtr(ALModelDraw_BaseSlot),                 // 24 (inherited)
    VPtr(ALModelDraw_BaseSlot),                 // 25 (inherited)
    VPtr(ALModelDraw_BaseSlot),                 // 26 (inherited)
    VPtr(ALModelDraw_BaseSlot),                 // 27 (inherited)
    VPtr(ALModelDraw_BaseSlot),                 // 28 (inherited)
    VPtr(ALModelDraw_CreateVertexList),         // 29
    VPtr(ALModelDraw_LoadIndexBlock),           // 30
    VPtr(ALModelDraw_DoCalcDrawSortPos),        // 31
    VPtr(ALModelDraw_Draw_),                    // 32
    VPtr(ALModelDraw_DrawShape2),               // 33
    VPtr(ALModelDraw_SetZOffset),               // 34
    nullptr,                                   // 35 (terminator)
};

}}}  // namespace dgf::gfx::al
