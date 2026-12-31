// al_model_draw_test.cpp - the byte-exact lock for ALModelDraw
// (src/graphics/al_model_draw.h): the vtable (the 11 ALModelDraw virtuals at
// their original slots + the 24 inherited base slots + the terminator), the
// well-defined method bodies (Draw, SetZOffset, Clone, CloneAfterProcess,
// CreateVertexList, DoCalcDrawSortPos, the D0/D1 dtors, SetMesh, BuildMesh,
// CheckMeshMaterial, SetupMaterialColor, LoadMeshTry x3, RebuildMesh,
// AssignMeshMaterial), and the control flow of the UNCERTAINTY rendering
// methods (Draw_, DrawShape2, DrawSub - the NEON leaf math kept out of the
// locked assertions).
//
// The seams are the recording fixtures (the port is unbound in the live host
// for now).

#include "../src/graphics/al_model_draw.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <new>
#include <stdexcept>

// ── The seam fixtures (in dgf::gfx::al, matching the header's declarations) ─
namespace dgf {
namespace gfx {
namespace al {

// Recording state.
static int    g_baseCtorCalls = 0;
static void*  g_baseCtorDst = nullptr;
static int    g_baseCopyCtorCalls = 0;
static void*  g_baseCopyCtorDst = nullptr;
static const void* g_baseCopyCtorSrc = nullptr;
static void*  g_baseCopyCtorImp = nullptr;
static int    g_baseDtorCalls = 0;
static void*  g_baseDtorDst = nullptr;
static int    g_initExtraCalls = 0;
static int    g_useAlphaCalls = 0;
static int    g_useAlphaVal = 0;
static int    g_allocCalls = 0;
static size_t g_allocSize = 0;
static int    g_vlistCreateCalls = 0;
static uint32_t g_vlistCreateKind = 0;
static int    g_meshCreateNameCalls = 0;
static int    g_meshCreateIDCalls = 0;
static int    g_meshCreateStreamCalls = 0;
static ALMeshImp* g_meshCreateResult = nullptr;
static int    g_matAssignCalls = 0;
static int    g_matIsEqualsCalls = 0;
static int32_t g_matIsEqualsResult = 1;
static int    g_raiseSetNodeCalls = 0;
static int    g_updaterDestroyCalls = 0;
static int    g_setupMatColorBCalls = 0;
static const void* g_setupMatColorBPosture = nullptr;
static float  g_neonResult = 0.0f;
static int    g_neonCalls = 0;
static int    g_shape2TransformCalls = 0;
static int    g_drawSubRotateCalls = 0;
static int    g_drawIndexDispatchCalls = 0;
static int    g_meshRebuildVlistCalls = 0;
static MeshVertexFlags g_meshFlags{};

// ALDraw base lifecycle.
inline void ALDraw_BaseCtor(void* dst, void* tmp, void* imp) {
    (void)tmp; (void)imp; g_baseCtorCalls++; g_baseCtorDst = dst;
}
inline void ALDraw_BaseCopyCtor(void* dst, const void* src, void* imp) {
    g_baseCopyCtorCalls++; g_baseCopyCtorDst = dst; g_baseCopyCtorSrc = src;
    g_baseCopyCtorImp = imp;
}
inline void ALDraw_BaseDtor(void* dst) { g_baseDtorCalls++; g_baseDtorDst = dst; }
inline void ALDraw_InitExtra(void* dst) { (void)dst; g_initExtraCalls++; }
inline void ALDraw_UseAlpha(void* dst, int useAlpha) {
    (void)dst; g_useAlphaCalls++; g_useAlphaVal = useAlpha;
}
inline void* ALDraw_GetAppPosture(void* self) { (void)self; return nullptr; }

// The global "create an ALModelImp" function pointer (SetMesh special path).
static void* createModelImpFixture() { return nullptr; }
void* (*ALModelImp_CreateFunc)() = &createModelImpFixture;

// Vertex / mesh creation + assign.
inline void ALVertexListImp_Create(uint32_t a, uint32_t kind, uint8_t flag, uint32_t b) {
    (void)a; (void)flag; (void)b; g_vlistCreateCalls++; g_vlistCreateKind = kind;
}
inline ALMeshImp* ALMeshImp_CreateTryName(const char* name) {
    (void)name; g_meshCreateNameCalls++; return g_meshCreateResult;
}
inline ALMeshImp* ALMeshImp_CreateTryID(uint32_t id) {
    (void)id; g_meshCreateIDCalls++; return g_meshCreateResult;
}
inline ALMeshImp* ALMeshImp_CreateTryStream(const void* stream) {
    (void)stream; g_meshCreateStreamCalls++; return g_meshCreateResult;
}
inline void ALMaterialImp_Assign(ALMaterial* dst, const ALMaterial* src) {
    (void)dst; (void)src; g_matAssignCalls++;
}
inline int32_t ALMaterialImp_IsEquals(const ALMaterial* a, const ALMaterial* b) {
    (void)a; (void)b; g_matIsEqualsCalls++; return g_matIsEqualsResult;
}
inline void ALShaderImp_RaiseSetNode(void* shader, ALMaterial* mat, void* imp) {
    (void)shader; (void)mat; (void)imp; g_raiseSetNodeCalls++;
}
inline void* ALVector_GetTemp() { return nullptr; }
inline void ALVectorImp_Assign(void* dst, const void* src) { (void)dst; (void)src; }
inline void ALVector2Imp_Assign(void* dst, const void* src) { (void)dst; (void)src; }
inline void ALVectorImp_Rot(void* dst, const void* src, const void* mat) {
    (void)dst; (void)src; (void)mat;
}
inline void ALMatrixImp_Assign34(void* dst, const void* src) { (void)dst; (void)src; }
inline void ALMatrixImp_Unit(void* dst) { (void)dst; }
inline void* ALModelDraw_Alloc(size_t size) {
    g_allocCalls++; g_allocSize = size;
    return ::operator new(size);
}
inline void ALUpdaterImp_Destroy(void* imp) { (void)imp; g_updaterDestroyCalls++; }
inline void SetupMatColor_A(const void* elem, void* imp) { (void)elem; (void)imp; }
inline void SetupMatColor_B(const void* posture, void* imp) {
    (void)imp; g_setupMatColorBCalls++; g_setupMatColorBPosture = posture;
}
inline int32_t ALCameraImp_CheckVisibility(const void* cam, const void* pos, float dist) {
    (void)cam; (void)pos; (void)dist; return 1;
}
inline int32_t ALCameraImp_CheckVisibilityState(const void* cam, float dist) {
    (void)cam; (void)dist; return 1;
}
inline void DrawSub_IndexDispatch(void* list, void* a, void* b, uint32_t c, uint32_t d, uint32_t e) {
    (void)list; (void)a; (void)b; (void)c; (void)d; (void)e;
}
// UNCERTAINTY seams (the NEON leaf math).
inline float DoCalcDrawSortPos_NEON(const void* mesh, const void* screen) {
    (void)mesh; (void)screen; g_neonCalls++; return g_neonResult;
}
inline void DrawShape2_Transform(const void* mesh, float f6, float f7, float f8,
                                 float f9, const void* i0, const void* i1,
                                 const void* i2, const void* i3, void* out) {
    (void)mesh; (void)f6; (void)f7; (void)f8; (void)f9; (void)i0; (void)i1;
    (void)i2; (void)i3; (void)out; g_shape2TransformCalls++;
}
inline void DrawSub_RotateAdd(const void* cam, float scale, const void* src,
                              float a, float b, float c, void* dst) {
    (void)cam; (void)scale; (void)src; (void)a; (void)b; (void)c; (void)dst;
    g_drawSubRotateCalls++;
}
inline void Draw_IndexDispatch(const void* mesh, void* screen, void* vertexList, uint32_t flag) {
    (void)mesh; (void)screen; (void)vertexList; (void)flag;
    g_drawIndexDispatchCalls++;
}
inline void Mesh_VertexFlags(const void* mesh, MeshVertexFlags* out) {
    (void)mesh; *out = g_meshFlags;
}
inline void Mesh_RebuildVertexList(ALMeshImp* mesh) {
    (void)mesh; g_meshRebuildVlistCalls++;
}

}}}  // namespace dgf::gfx::al

using namespace dgf::gfx;
using namespace dgf::gfx::al;

// ── The mesh recording vtable (the slots ALModelDraw touches) ───────────────
static int g_meshCommitA = 0, g_meshCommitB = 0;
static int g_meshReleaseA = 0, g_meshReleaseB = 0;
static int g_meshGetKindA = 0, g_meshGetKindB = 0;
static int g_meshGetCountA = 0, g_meshGetCountB = 0;
static int g_meshGetVlistA = 0, g_meshGetVlistB = 0;
static int g_meshGetCount2A = 0, g_meshGetCount2B = 0;
static int g_meshSetupA = 0, g_meshSetupB = 0;
static int g_meshKindVal = 0;
static int g_meshCountVal = 0;
static uint32_t g_meshCount2Val = 0;
static void* g_meshVlistResult = nullptr;

static ALMeshImp g_meshA{};
static ALMeshImp g_meshB{};
static ALVertexListImp g_vlistA{};
static ALVertexListImp g_vlistB{};
static ALPosture g_post{};

static void MeshCommit(ALMeshImp* m) { if (m == &g_meshA) g_meshCommitA++; else if (m == &g_meshB) g_meshCommitB++; }
static void MeshRelease(ALMeshImp* m) { if (m == &g_meshA) g_meshReleaseA++; else if (m == &g_meshB) g_meshReleaseB++; }
static int32_t MeshGetKind(ALMeshImp* m) { if (m == &g_meshA) g_meshGetKindA++; else if (m == &g_meshB) g_meshGetKindB++; return g_meshKindVal; }
static int32_t MeshGetCount(ALMeshImp* m) { if (m == &g_meshA) g_meshGetCountA++; else if (m == &g_meshB) g_meshGetCountB++; return g_meshCountVal; }
// The material objects (each 0x40 bytes - the CheckMeshMaterial UNCERTAINTY
// layout reads beyond the 0x14-byte ALMaterial: +0x0f slot count, +0x10+4k
// slot pointers, +0x30 shader). Zeroed -> no SetSlot / no RaiseSetNode.
static uint8_t g_matData[8][0x40];
static uint8_t g_matOtherRaw[0x40];
static ALMaterial* const g_matOther = reinterpret_cast<ALMaterial*>(g_matOtherRaw);
static ALMaterial* MeshGetMaterial(ALMeshImp* m, int32_t i) {
    (void)m; if (i < 0) i = 0; if (i >= 8) i = 7;
    return reinterpret_cast<ALMaterial*>(g_matData[i]);
}
static void* MeshGetVertexList(ALMeshImp* m, void* imp) {
    (void)imp; if (m == &g_meshA) g_meshGetVlistA++; else if (m == &g_meshB) g_meshGetVlistB++;
    return g_meshVlistResult;
}
static uint32_t MeshGetCount2(ALMeshImp* m) { if (m == &g_meshA) g_meshGetCount2A++; else if (m == &g_meshB) g_meshGetCount2B++; return g_meshCount2Val; }
static uint32_t MeshGetCount3(ALMeshImp* m) { (void)m; return 0; }
static void* MeshGetMesh(ALMeshImp* m, uint32_t i) { (void)m; (void)i; return nullptr; }
static void MeshSetup(ALMeshImp* m) { if (m == &g_meshA) g_meshSetupA++; else if (m == &g_meshB) g_meshSetupB++; }
static void MeshNoop(ALMeshImp* m) { (void)m; }

static const void* g_meshVtable[32] = {
    reinterpret_cast<const void*>(&MeshNoop),    // 0
    reinterpret_cast<const void*>(&MeshNoop),    // 1
    reinterpret_cast<const void*>(&MeshNoop),    // 2
    reinterpret_cast<const void*>(&MeshCommit),  // 3 (0x0c/4)
    reinterpret_cast<const void*>(&MeshRelease), // 4 (0x10/4)
    reinterpret_cast<const void*>(&MeshGetKind), // 5 (0x14/4)
    reinterpret_cast<const void*>(&MeshNoop),    // 6
    reinterpret_cast<const void*>(&MeshNoop),    // 7
    reinterpret_cast<const void*>(&MeshNoop),    // 8
    reinterpret_cast<const void*>(&MeshNoop),    // 9
    reinterpret_cast<const void*>(&MeshNoop),    // 10
    reinterpret_cast<const void*>(&MeshNoop),    // 11
    reinterpret_cast<const void*>(&MeshNoop),    // 12
    reinterpret_cast<const void*>(&MeshSetup),   // 13 (0x34/4)
    reinterpret_cast<const void*>(&MeshNoop),    // 14
    reinterpret_cast<const void*>(&MeshGetCount),  // 15 (0x3c/4)
    reinterpret_cast<const void*>(&MeshGetMaterial), // 16 (0x40/4)
    reinterpret_cast<const void*>(&MeshNoop),    // 17
    reinterpret_cast<const void*>(&MeshNoop),    // 18
    reinterpret_cast<const void*>(&MeshNoop),    // 19
    reinterpret_cast<const void*>(&MeshNoop),    // 20
    reinterpret_cast<const void*>(&MeshNoop),    // 21
    reinterpret_cast<const void*>(&MeshGetVertexList), // 22 (0x58/4)
    reinterpret_cast<const void*>(&MeshNoop),    // 23
    reinterpret_cast<const void*>(&MeshNoop),    // 24
    reinterpret_cast<const void*>(&MeshGetCount2), // 25 (0x64/4)
    reinterpret_cast<const void*>(&MeshGetCount3), // 26 (0x68/4)
    reinterpret_cast<const void*>(&MeshNoop),    // 27
    reinterpret_cast<const void*>(&MeshGetMesh), // 28 (0x70/4)
    reinterpret_cast<const void*>(&MeshNoop),    // 29
    reinterpret_cast<const void*>(&MeshNoop),    // 30
    reinterpret_cast<const void*>(&MeshNoop),    // 31
};

// The vertex-list recording vtable.
static int g_vlistReleaseA = 0, g_vlistReleaseB = 0;
static void VlistNoop(ALVertexListImp* v) { (void)v; }
static void VlistRelease(ALVertexListImp* v) { if (v == &g_vlistA) g_vlistReleaseA++; else if (v == &g_vlistB) g_vlistReleaseB++; }
static const void* g_vlistVtable[8] = {
    reinterpret_cast<const void*>(&VlistNoop),     // 0
    reinterpret_cast<const void*>(&VlistRelease),  // 1 (0x04/4)
    reinterpret_cast<const void*>(&VlistNoop),     // 2
    reinterpret_cast<const void*>(&VlistNoop),     // 3
    reinterpret_cast<const void*>(&VlistNoop),     // 4
    reinterpret_cast<const void*>(&VlistNoop),     // 5
    reinterpret_cast<const void*>(&VlistNoop),     // 6
    reinterpret_cast<const void*>(&VlistNoop),     // 7
};

// The posture recording vtable.
static int g_postSetSlotCalls = 0;
static uint32_t g_postSetSlotLast = 0;
static void PostNoop(ALPosture* p) { (void)p; }
static void PostSetSlot(ALPosture* p, uint32_t v, int32_t flag) {
    (void)p; (void)flag; g_postSetSlotCalls++; g_postSetSlotLast = v;
}
static const void* g_postVtable[16] = {
    reinterpret_cast<const void*>(&PostNoop),   // 0
    reinterpret_cast<const void*>(&PostNoop),   // 1
    reinterpret_cast<const void*>(&PostNoop),   // 2
    reinterpret_cast<const void*>(&PostNoop),   // 3
    reinterpret_cast<const void*>(&PostNoop),   // 4
    reinterpret_cast<const void*>(&PostNoop),   // 5
    reinterpret_cast<const void*>(&PostNoop),   // 6
    reinterpret_cast<const void*>(&PostNoop),   // 7
    reinterpret_cast<const void*>(&PostNoop),   // 8
    reinterpret_cast<const void*>(&PostNoop),   // 9
    reinterpret_cast<const void*>(&PostNoop),   // 10
    reinterpret_cast<const void*>(&PostNoop),   // 11
    reinterpret_cast<const void*>(&PostSetSlot), // 12 (0x30/4)
    reinterpret_cast<const void*>(&PostNoop),   // 13
    reinterpret_cast<const void*>(&PostNoop),   // 14
    reinterpret_cast<const void*>(&PostNoop),   // 15
};

// The element objects (each 0x40 bytes: +0x10 index block, +0x18 mat, +0x1c
// flag, +0x20 mat, +0x3c z-offset).
static uint8_t g_elemData[8][0x40];
static void* g_elemPtrs[8];
static uint8_t g_matCurRaw[0x40];
static ALMaterial* const g_matCur = reinterpret_cast<ALMaterial*>(g_matCurRaw);

// The vptr read (memcpy, C++17 - no std::bit_cast).
static const void* vtablePtrOf(const ALModelDraw& m) {
    const void* ptr;
    std::memcpy(&ptr, &m, sizeof ptr);
    return ptr;
}

static void resetAll() {
    g_baseCtorCalls = g_baseCopyCtorCalls = g_baseDtorCalls = g_initExtraCalls = 0;
    g_useAlphaCalls = g_useAlphaVal = g_allocCalls = 0; g_allocSize = 0;
    g_vlistCreateCalls = g_vlistCreateKind = 0;
    g_meshCreateNameCalls = g_meshCreateIDCalls = g_meshCreateStreamCalls = 0;
    g_meshCreateResult = nullptr;
    g_matAssignCalls = g_matIsEqualsCalls = 0; g_matIsEqualsResult = 1;
    g_raiseSetNodeCalls = g_updaterDestroyCalls = g_setupMatColorBCalls = 0;
    g_setupMatColorBPosture = nullptr;
    g_neonResult = 0.0f; g_neonCalls = g_shape2TransformCalls = 0;
    g_drawSubRotateCalls = g_drawIndexDispatchCalls = g_meshRebuildVlistCalls = 0;
    g_meshFlags = {};
    g_meshCommitA = g_meshCommitB = g_meshReleaseA = g_meshReleaseB = 0;
    g_meshGetKindA = g_meshGetKindB = g_meshGetCountA = g_meshGetCountB = 0;
    g_meshGetVlistA = g_meshGetVlistB = g_meshGetCount2A = g_meshGetCount2B = 0;
    g_meshSetupA = g_meshSetupB = 0;
    g_meshKindVal = g_meshCountVal = 0; g_meshCount2Val = 0;
    g_meshVlistResult = nullptr;
    g_vlistReleaseA = g_vlistReleaseB = 0;
    g_postSetSlotCalls = g_postSetSlotLast = 0;
    for (int i = 0; i < 8; ++i) { std::memset(g_elemData[i], 0, sizeof(g_elemData[i])); g_elemPtrs[i] = &g_elemData[i][0]; }
    std::memset(g_matData, 0, sizeof g_matData);
    std::memset(g_matCurRaw, 0, sizeof g_matCurRaw);
    std::memset(g_matOtherRaw, 0, sizeof g_matOtherRaw);
    std::memset(&g_meshA, 0, sizeof g_meshA);
    std::memset(&g_meshB, 0, sizeof g_meshB);
    std::memset(&g_vlistA, 0, sizeof g_vlistA);
    std::memset(&g_vlistB, 0, sizeof g_vlistB);
    std::memset(&g_post, 0, sizeof g_post);
    g_post.current = g_matCur;  // the current material is always non-null
    g_meshA.vtable = g_meshVtable; g_meshB.vtable = g_meshVtable;
    g_vlistA.vtable = g_vlistVtable; g_vlistB.vtable = g_vlistVtable;
    g_post.vtable = g_postVtable;
    g_meshA.elemBase = g_elemPtrs; g_meshB.elemBase = g_elemPtrs;
}

static ALModelDraw makeModel() {
    ALModelDraw m{};
    std::memset(&m, 0, sizeof m);
    ALModelDraw_Construct(&m);
    m.posture = &g_post;  // the ALDraw base ctor sets the app posture vector
    m.imp = &g_post;      // the ALDraw base ctor sets the ALNodeImp*
    return m;
}

// ── 1. The vtable: the slot order of the original's @0x46ea58 ───────────────
static void test_vtable() {
    ALModelDraw m = makeModel();
    const void* vptr = vtablePtrOf(m);
    const void* const* vt = reinterpret_cast<const void* const*>(vptr);

    // The terminator.
    if (vt[35] != nullptr)
        throw std::runtime_error("vtable: slot 35 (terminator) must be null");

    // The 24 inherited slots are the base marker (all identical, non-null).
    const void* base = vt[0];
    if (base == nullptr)
        throw std::runtime_error("vtable: base marker (slot 0) must be non-null");
    const unsigned inherited[] = {0, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14,
                                  16, 17, 18, 19, 20, 23, 24, 25, 26, 27, 28};
    for (unsigned s : inherited) {
        if (vt[s] != base)
            throw std::runtime_error("vtable: inherited slot must be the base marker");
    }

    // The 11 ALModelDraw slots are NOT the base marker; D1/D0 are distinct.
    const unsigned own[] = {1, 2, 15, 21, 22, 29, 30, 31, 32, 33, 34};
    for (unsigned s : own) {
        if (vt[s] == base || vt[s] == nullptr)
            throw std::runtime_error("vtable: ALModelDraw slot must not be the base marker");
    }
    if (vt[1] == vt[2])
        throw std::runtime_error("vtable: D1 and D0 must be distinct");
}

// ── 2. SetZOffset (slot 34): zOffset + each element's +0x3c ─────────────────
static void test_setzoffset() {
    resetAll();
    ALModelDraw m = makeModel();
    const void* vptr = vtablePtrOf(m);
    const void* const* vt = reinterpret_cast<const void* const*>(vptr);

    m.mesh = &g_meshA;
    m.vertexList = &g_vlistA;
    g_meshA.elemCount = 3;
    g_vlistA.base = g_elemPtrs;
    float z = 2.5f;
    reinterpret_cast<void (*)(ALModelDraw*, float)>(const_cast<void*>(vt[34]))(&m, z);
    if (m.zOffset != z)
        throw std::runtime_error("SetZOffset: this->zOffset must be set");
    for (int i = 0; i < 3; ++i) {
        float e = 0.0f;
        std::memcpy(&e, g_elemData[i] + 0x3c, 4);
        if (e != z)
            throw std::runtime_error("SetZOffset: element z-offset must be set");
    }
    // No mesh -> only zOffset set, no element writes.
    resetAll();
    m = makeModel();
    vptr = vtablePtrOf(m); vt = reinterpret_cast<const void* const*>(vptr);
    m.mesh = nullptr;
    m.vertexList = &g_vlistA;
    g_meshA.elemCount = 3;
    reinterpret_cast<void (*)(ALModelDraw*, float)>(const_cast<void*>(vt[34]))(&m, 1.0f);
    if (m.zOffset != 1.0f)
        throw std::runtime_error("SetZOffset: zOffset must still be set with no mesh");
}

// ── 3. Clone (slot 21): the 0x5c alloc + the field copies + vtable re-point ─
static void test_clone() {
    resetAll();
    ALModelDraw m = makeModel();
    const void* vptr = vtablePtrOf(m);
    const void* const* vt = reinterpret_cast<const void* const*>(vptr);

    m.mesh = &g_meshA;
    m.zOffset = 1.5f;
    m.f50 = 0xa0; m.f51 = 0xb1;
    m.vertexList = &g_vlistA;
    ALModelDraw* n = reinterpret_cast<ALModelDraw* (*)(const ALModelDraw*, void*)>(
        const_cast<void*>(vt[21]))(&m, nullptr);
    if (g_allocCalls != 1 || g_allocSize != sizeof(ALModelDraw))
        throw std::runtime_error("Clone: must alloc sizeof(ALModelDraw) once");
    if (g_baseCopyCtorCalls != 1 || g_baseCopyCtorDst != n || g_baseCopyCtorSrc != &m)
        throw std::runtime_error("Clone: must base-copy-ctor (n, m, imp)");
    const void* nVptr = vtablePtrOf(*n);
    if (nVptr != vtablePtrOf(m))
        throw std::runtime_error("Clone: the clone must keep the ALModelDraw vtable");
    if (n->mesh != &g_meshA || n->zOffset != 1.5f || n->f50 != 0xa0 || n->f51 != 0xb1)
        throw std::runtime_error("Clone: must copy the model fields");
    if (n->vertexList != nullptr)
        throw std::runtime_error("Clone: the vertex list must be zeroed");
    ::operator delete(n);
}

// ── 4. CloneAfterProcess (slot 22): vertexList = mesh->vtbl[22] + commit ────
static void test_cloneafterprocess() {
    resetAll();
    ALModelDraw m = makeModel();
    const void* vptr = vtablePtrOf(m);
    const void* const* vt = reinterpret_cast<const void* const*>(vptr);

    m.mesh = &g_meshA;
    g_meshVlistResult = &g_vlistA;
    reinterpret_cast<void (*)(ALModelDraw*)>(const_cast<void*>(vt[22]))(&m);
    if (m.vertexList != &g_vlistA)
        throw std::runtime_error("CloneAfterProcess: vertexList must be mesh->vtbl[22]");
    if (g_meshGetVlistA != 1)
        throw std::runtime_error("CloneAfterProcess: must call mesh->vtbl[22]");
    if (g_meshCommitA != 1)
        throw std::runtime_error("CloneAfterProcess: must call mesh->vtbl[3] (commit)");
    // No mesh -> no-op.
    resetAll();
    m = makeModel();
    vptr = vtablePtrOf(m); vt = reinterpret_cast<const void* const*>(vptr);
    m.mesh = nullptr;
    reinterpret_cast<void (*)(ALModelDraw*)>(const_cast<void*>(vt[22]))(&m);
    if (m.vertexList != nullptr || g_meshCommitA != 0)
        throw std::runtime_error("CloneAfterProcess: no mesh must be a no-op");
}

// ── 5. CreateVertexList (slot 29): the kind selection (2..7) ────────────────
static void test_createvertexlist() {
    struct Case { uint32_t hasA, hasB, info35; uint32_t expect; };
    const Case cases[] = {
        {1, 1, 3, 7}, {0, 1, 3, 6}, {1, 1, 1, 5}, {0, 1, 1, 4},
        {1, 0, 1, 3}, {0, 0, 1, 2},
    };
    for (const Case& c : cases) {
        resetAll();
        ALModelDraw m = makeModel();
        const void* vptr = vtablePtrOf(m);
        const void* const* vt = reinterpret_cast<const void* const*>(vptr);
        g_meshFlags.hasA = c.hasA; g_meshFlags.hasB = c.hasB;
        g_meshFlags.info35 = static_cast<uint8_t>(c.info35);
        g_meshFlags.nUV = 2; g_meshFlags.v = 0x11;
        m.mesh = &g_meshA;
        reinterpret_cast<void (*)(ALModelDraw*, ALMeshImp*, uint32_t)>(
            const_cast<void*>(vt[29]))(&m, &g_meshA, 0x20);
        if (g_vlistCreateCalls != 1 || g_vlistCreateKind != c.expect)
            throw std::runtime_error("CreateVertexList: wrong kind selected");
    }
}

// ── 6. DoCalcDrawSortPos (slot 31): 0 if no mesh, else the NEON seam ────────
static void test_docalc() {
    resetAll();
    ALModelDraw m = makeModel();
    const void* vptr = vtablePtrOf(m);
    const void* const* vt = reinterpret_cast<const void* const*>(vptr);
    m.mesh = nullptr;
    float r = reinterpret_cast<float (*)(ALModelDraw*, void*)>(
        const_cast<void*>(vt[31]))(&m, nullptr);
    if (r != 0.0f || g_neonCalls != 0)
        throw std::runtime_error("DoCalcDrawSortPos: no mesh must return 0");
    resetAll();
    m = makeModel();
    vptr = vtablePtrOf(m); vt = reinterpret_cast<const void* const*>(vptr);
    m.mesh = &g_meshA;
    g_neonResult = 3.25f;
    r = reinterpret_cast<float (*)(ALModelDraw*, void*)>(const_cast<void*>(vt[31]))(&m, nullptr);
    if (r != 3.25f || g_neonCalls != 1)
        throw std::runtime_error("DoCalcDrawSortPos: must call the NEON seam");
}

// ── 7. Draw (slot 15): Draw_ dispatch iff mesh set + count > 0 ──────────────
static void test_draw() {
    resetAll();
    ALModelDraw m = makeModel();
    const void* vptr = vtablePtrOf(m);
    const void* const* vt = reinterpret_cast<const void* const*>(vptr);
    // No mesh -> no dispatch.
    m.mesh = nullptr;
    reinterpret_cast<void (*)(ALModelDraw*, void*)>(const_cast<void*>(vt[15]))(&m, nullptr);
    if (g_drawIndexDispatchCalls != 0)
        throw std::runtime_error("Draw: no mesh must not dispatch");
    // Mesh set, count 0 -> no dispatch.
    resetAll();
    m = makeModel();
    vptr = vtablePtrOf(m); vt = reinterpret_cast<const void* const*>(vptr);
    m.mesh = &g_meshA; g_meshCountVal = 0;
    reinterpret_cast<void (*)(ALModelDraw*, void*)>(const_cast<void*>(vt[15]))(&m, nullptr);
    if (g_drawIndexDispatchCalls != 0)
        throw std::runtime_error("Draw: count 0 must not dispatch");
    // Mesh set, count > 0 -> dispatch.
    resetAll();
    m = makeModel();
    vptr = vtablePtrOf(m); vt = reinterpret_cast<const void* const*>(vptr);
    m.mesh = &g_meshA; g_meshCountVal = 1;
    reinterpret_cast<void (*)(ALModelDraw*, void*)>(const_cast<void*>(vt[15]))(&m, nullptr);
    if (g_drawIndexDispatchCalls != 1)
        throw std::runtime_error("Draw: mesh+count must dispatch");
}

// ── 8. The dtors: D1 (slot 1) re-point + releases + base; D0 (slot 2) releases ─
static void test_dtors() {
    // D1: re-point + vertexList release + mesh release + base dtor.
    resetAll();
    ALModelDraw m = makeModel();
    const void* vptr = vtablePtrOf(m);
    const void* const* vt = reinterpret_cast<const void* const*>(vptr);
    m.mesh = &g_meshA;
    m.vertexList = &g_vlistA;
    reinterpret_cast<void (*)(ALModelDraw*)>(const_cast<void*>(vt[1]))(&m);
    if (vtablePtrOf(m) != reinterpret_cast<const void*>(kAlModelDrawBaseVtable))
        throw std::runtime_error("D1: must re-point the vtable at the base");
    if (g_vlistReleaseA != 1)
        throw std::runtime_error("D1: must release the vertex list");
    if (g_meshReleaseA != 1)
        throw std::runtime_error("D1: must release the mesh");
    if (g_baseDtorCalls != 1 || g_baseDtorDst != &m)
        throw std::runtime_error("D1: must call the base dtor");

    // D0: vertexList release + mesh release + operator delete (no base dtor).
    resetAll();
    ALModelDraw* d = static_cast<ALModelDraw*>(::operator new(sizeof(ALModelDraw)));
    std::memset(d, 0, sizeof *d);
    ALModelDraw_Construct(d);
    d->mesh = &g_meshA;
    d->vertexList = &g_vlistA;
    const void* dvptr = vtablePtrOf(*d);
    const void* const* dvt = reinterpret_cast<const void* const*>(dvptr);
    reinterpret_cast<void (*)(ALModelDraw*)>(const_cast<void*>(dvt[2]))(d);
    if (g_vlistReleaseA != 1 || g_meshReleaseA != 1)
        throw std::runtime_error("D0: must release the vertex list + mesh");
    if (g_baseDtorCalls != 0)
        throw std::runtime_error("D0: must NOT call the base dtor");
}

// ── 9. SetMesh: the old-mesh release + the new-mesh setup + commit ──────────
static void test_setmesh() {
    resetAll();
    ALModelDraw m = makeModel();
    m.mesh = &g_meshA;
    m.vertexList = &g_vlistA;
    g_meshKindVal = 2;
    g_meshVlistResult = &g_vlistB;
    g_meshB.elemCount = 1;
    g_meshCount2Val = 1;
    g_meshCountVal = 1;
    ALModelDraw_SetMesh(&m, &g_meshB);
    if (m.mesh != &g_meshB)
        throw std::runtime_error("SetMesh: must set the new mesh");
    if (g_vlistReleaseA != 1)
        throw std::runtime_error("SetMesh: must release the old vertex list");
    if (g_meshGetKindA != 1)
        throw std::runtime_error("SetMesh: must read the old mesh's kind");
    if (g_meshReleaseA != 1)
        throw std::runtime_error("SetMesh: must release the old mesh (kind != 1)");
    if (g_meshSetupB != 1)
        throw std::runtime_error("SetMesh: must set up the new mesh (vtbl[13])");
    if (m.vertexList != &g_vlistB)
        throw std::runtime_error("SetMesh: must set the new vertex list");
    if (g_meshCommitB != 1)
        throw std::runtime_error("SetMesh: must commit the new mesh (vtbl[3])");
    // Same mesh -> early return.
    resetAll();
    m = makeModel();
    m.mesh = &g_meshA;
    ALModelDraw_SetMesh(&m, &g_meshA);
    if (g_meshReleaseA != 0 || g_meshSetupA != 0)
        throw std::runtime_error("SetMesh: same mesh must be an early return");
}

// ── 10. BuildMesh: the UseAlpha + CheckMeshMaterial + the element loop ──────
static void test_buildmesh() {
    resetAll();
    ALModelDraw m = makeModel();
    m.mesh = &g_meshA;
    m.posture = &g_post;
    g_post.modeWord = 0x10000000;  // top nibble 1
    g_meshA.f50 = 0;
    g_meshCount2Val = 0;  // no elements
    ALModelDraw_BuildMesh(&m);
    if (g_useAlphaCalls != 1)
        throw std::runtime_error("BuildMesh: must call UseAlpha");
    // top nibble 1 -> useAlpha 0
    if (g_useAlphaVal != 0)
        throw std::runtime_error("BuildMesh: top nibble 1 must clear alpha");
    // CheckMeshMaterial (the mesh count 0 -> no SetSlot / RaiseSetNode).
    g_meshCountVal = 0;
    ALModelDraw_CheckMeshMaterial(&m);
    if (g_postSetSlotCalls != 0)
        throw std::runtime_error("BuildMesh: CheckMeshMaterial with count 0 must not SetSlot");
    // f50 != 0 -> useAlpha 1
    resetAll();
    m = makeModel();
    m.mesh = &g_meshA; m.posture = &g_post;
    g_meshA.f50 = 1;
    g_meshCount2Val = 0;
    ALModelDraw_BuildMesh(&m);
    if (g_useAlphaVal != 1)
        throw std::runtime_error("BuildMesh: f50 != 0 must set alpha");
}

// ── 11. SetupMaterialColor: the element walk + the SetupMatColor_B tail ─────
static void test_setupmaterialcolor() {
    resetAll();
    ALModelDraw m = makeModel();
    m.mesh = &g_meshA;
    m.posture = &g_post;
    g_meshCountVal = 2;
    g_post.current = g_matCur;  // not the sentinel
    // Element 0's material (elem+0x10) == cur -> assigned.
    *reinterpret_cast<void**>(g_elemData[0] + 0x10) = g_matCur;
    // Element 1's material (elem+0x10) != cur -> not assigned.
    *reinterpret_cast<void**>(g_elemData[1] + 0x10) = g_matOther;
    ALModelDraw_SetupMaterialColor(&m);
    if (g_setupMatColorBCalls != 1)
        throw std::runtime_error("SetupMaterialColor: must tail-call B when assigned");
    if (g_setupMatColorBPosture != &g_post)
        throw std::runtime_error("SetupMaterialColor: B must get the posture");
    // No mesh -> no-op.
    resetAll();
    m = makeModel();
    m.mesh = nullptr;
    ALModelDraw_SetupMaterialColor(&m);
    if (g_setupMatColorBCalls != 0)
        throw std::runtime_error("SetupMaterialColor: no mesh must be a no-op");
}

// ── 12. LoadMeshTry (x3): CreateTry + SetMesh + release ─────────────────────
static void test_loadmeshttry() {
    // Name.
    resetAll();
    ALModelDraw m = makeModel();
    g_meshCreateResult = &g_meshB;
    g_meshCount2Val = 0;
    uint32_t ok = ALModelDraw_LoadMeshTryName(&m, "model.dae");
    if (ok != 1 || g_meshCreateNameCalls != 1)
        throw std::runtime_error("LoadMeshTryName: must CreateTry + return 1");
    if (m.mesh != &g_meshB)
        throw std::runtime_error("LoadMeshTryName: must SetMesh the result");
    if (g_meshReleaseB != 1)
        throw std::runtime_error("LoadMeshTryName: must release the mesh");
    // ID (null -> 0).
    resetAll();
    m = makeModel();
    g_meshCreateResult = nullptr;
    ok = ALModelDraw_LoadMeshTryID(&m, 42);
    if (ok != 0 || g_meshCreateIDCalls != 1 || m.mesh != nullptr)
        throw std::runtime_error("LoadMeshTryID: null must return 0");
    // Stream.
    resetAll();
    m = makeModel();
    g_meshCreateResult = &g_meshB;
    ok = ALModelDraw_LoadMeshTryStream(&m, nullptr);
    if (ok != 1 || g_meshCreateStreamCalls != 1)
        throw std::runtime_error("LoadMeshTryStream: must CreateTry + return 1");
}

// ── 13. RebuildMesh: the element release + BuildMesh + the lazy-init seam ───
static uint8_t g_idxObj[0x20];
static int g_idxReleaseCalls = 0;
static void IdxRelease(void* o) { (void)o; g_idxReleaseCalls++; }
static const void* g_idxVt[8] = {
    reinterpret_cast<const void*>(&IdxRelease),
    reinterpret_cast<const void*>(&IdxRelease),
    reinterpret_cast<const void*>(&IdxRelease),
    reinterpret_cast<const void*>(&IdxRelease),
    reinterpret_cast<const void*>(&IdxRelease),
    reinterpret_cast<const void*>(&IdxRelease),
    reinterpret_cast<const void*>(&IdxRelease),
    reinterpret_cast<const void*>(&IdxRelease),
};
static void test_rebuildmesh() {
    resetAll();
    ALModelDraw m = makeModel();
    m.mesh = &g_meshA;
    m.posture = &g_post;
    g_meshA.elemCount = 2;
    // Element 0 has an index block (a small object with a vtbl[5] release).
    *reinterpret_cast<void**>(g_idxObj + 0x00) = g_idxVt;
    *reinterpret_cast<void**>(g_elemData[0] + 0x10) = g_idxObj;
    *reinterpret_cast<void**>(g_elemData[1] + 0x10) = nullptr;
    g_meshCount2Val = 2;
    g_meshCountVal = 0;
    ALModelDraw_RebuildMesh(&m);
    // Element 0's index block released twice (the original's double release).
    // Element 1 (null) not released. The field zeroed.
    if (*reinterpret_cast<void**>(g_elemData[0] + 0x10) != nullptr)
        throw std::runtime_error("RebuildMesh: must zero the element index block");
    if (g_meshRebuildVlistCalls != 0)
        throw std::runtime_error("RebuildMesh: count > 0 must not lazy-init");
    // Lazy-init: count 0 -> the seam is called.
    resetAll();
    m = makeModel();
    m.mesh = &g_meshA; m.posture = &g_post;
    g_meshA.elemCount = 0;
    g_meshCount2Val = 0;
    g_meshCountVal = 0;
    ALModelDraw_RebuildMesh(&m);
    if (g_meshRebuildVlistCalls != 1)
        throw std::runtime_error("RebuildMesh: count 0 must lazy-init");
}

// ── 14. AssignMeshMaterial: the material Assign ─────────────────────────────
static void test_assignmeshmaterial() {
    resetAll();
    ALModelDraw m = makeModel();
    m.vertexList = &g_vlistA;
    // The vertex list's material array is at +0x18 (a flexible member).
    ALMaterial* slot = reinterpret_cast<ALMaterial*>(
        reinterpret_cast<uint8_t*>(&g_vlistA) + 0x18);
    *slot = *g_matCur;
    ALModelDraw_AssignMeshMaterial(&m, 0, g_matCur);
    if (g_matAssignCalls != 1)
        throw std::runtime_error("AssignMeshMaterial: must Assign the material");
    // No vertex list -> no-op.
    resetAll();
    m = makeModel();
    m.vertexList = nullptr;
    ALModelDraw_AssignMeshMaterial(&m, 0, g_matCur);
    if (g_matAssignCalls != 0)
        throw std::runtime_error("AssignMeshMaterial: no vertex list must be a no-op");
}

int main() {
    test_vtable();
    test_setzoffset();
    test_clone();
    test_cloneafterprocess();
    test_createvertexlist();
    test_docalc();
    test_draw();
    test_dtors();
    test_setmesh();
    test_buildmesh();
    test_setupmaterialcolor();
    test_loadmeshttry();
    test_rebuildmesh();
    test_assignmeshmaterial();
    std::puts("al_model_draw_test: all tests passed");
    return 0;
}
