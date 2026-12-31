// src/graphics/al_mesh_collision_imp.h - the ALMeshCollisionImp (the AL
// framework's 3D mesh collision implementation: the vertex/block/grid
// collision data + the hit tests + the last-hit polygon draw list), the
// 64-bit re-implementation of the original's class (Ghidra program `dgf`).
//
// The original is a 32-bit ARM binary. The class is re-implemented 64-bit;
// the 32-bit field offsets are kept in comments. The BEHAVIOUR (the vtable +
// the method bodies + the arguments) is what is preserved byte-exactly.
//
// -- Namespacing --------------------------------------------------------------
// All types live in dgf::gfx::al, with the other AL framework
// re-implementations (al_node.h's ALNode / ALNodeImp, al_task_imp.h's
// ALTaskImp, ...).
//
// -- Inheritance --------------------------------------------------------------
// ALMeshCollisionImp derives from AL3DRadiusCollisionImp (the original's
// base; typeinfo name "22AL3DRadiusCollisionImp"). The base has a 73-slot
// vtable (@0x4619a0, terminator @0x461ac4, typeinfo @0x4617b8) and is OUT OF
// SCOPE here (like the other AL re-implementations' bases). ALMeshCollisionImp
// overrides exactly 6 of the base's virtuals; the other 67 are inherited
// unchanged.
//
// Source of truth: Ghidra program `dgf` (verified against the disassembly).
// Derived vtable @0x462970 (header @0x462968: offset-to-top=0, typeinfo
// @0x462dc0, name "18ALMeshCollisionImp"; 73 vfunc slots, terminator
// @0x462a94, typeinfo @0x462a9c). The 6 overridden slots (the base's slot
// numbers, the base's address in parens):
//   slot 1  (D1)  ~ALMeshCollisionImp (complete)        @ 0x2dec9c  (base 0x2ec428)
//   slot 2  (D0)  ~ALMeshCollisionImp (deleting)        @ 0x2ded1c  (base 0x2eca08)
//   slot 56       CreateSame(ALNodeImp*) const          @ 0x2e9098  (base 0x23e0d4)
//   slot 60       DoCreateDrawCollision(ALColorUM&)     @ 0x2ea418  (base 0x2d8e94)
//   slot 62       RefreshDrawCollision()                @ 0x2df008  (base 0x2d8e98)
//   slot 68       GetShapeID() const                    @ 0x2ebd08  (base 0x17c368)
//
// The port's vtable (the Itanium ABI emits D1/D0 as slots 0/1, then the
// class's own virtuals in the original's relative slot order):
//   [0] ~ALMeshCollisionImp (D1)  [1] ~ALMeshCollisionImp (D0)
//   [2] CreateSame                [3] DoCreateDrawCollision
//   [4] RefreshDrawCollision      [5] GetShapeID
// (the 67 inherited base virtuals are dropped; the relative order of
// ALMeshCollisionImp's own overrides is preserved.)
//
// Non-virtual member methods (the original's direct members):
//   ALMeshCollisionImp(uint, ALMeshImp const*, pred, bool, ALPropBind*)   @ 0x2e8df4
//   ALMeshCollisionImp(uint, ALNodeImp const*, pred, bool, bool, ALPropBind*) @ 0x2e9174
//   ALMeshCollisionImp(ALStreamImp*, ALPropBind*)                         @ 0x2e9ab8
//   ALMeshCollisionImp(char const*, ALPropBind*)                          @ 0x2e9b48
//   Load(ALStreamImp*)                     @ 0x2e9680
//   Load2(ALStreamImp*)                    @ 0x2e9bec   (Lookup + Load + tail vtable[4])
//   Save(char const*, bool)                @ 0x2e9c10
//   CheckHitSphere(ALCollisionImp*)        @ 0x2e122c
//   CheckHit3DLine(ALCollisionImp*)        @ 0x2e24ec
//   CheckHitBox(ALCollisionImp*)           @ 0x2e2d30
//   CheckHitCapsule(ALCollisionImp*)       @ 0x2e6414
//   AddVertexList(ALMeshBlockImp const*, pred, int)   @ 0x2e81dc
//   AddOffsetVertexList(uint*, ALMatrix const&, ALMeshBlockImp const*, pred, int) @ 0x2e83ac
//   CheckAddPolygon(ALVectorUM& x3, pred, int)        @ 0x2e7e7c
//   CheckAddCopyVertex(uint*, ALVectorUM const&)      @ 0x2e7f04
//   CheckAddCopyPolygon(uint*, ALMatrix const&, ALVectorUM& x3, pred, int) @ 0x2e7f5c
//   AddLastHitPolygon(ALTriangleUM const&)            @ 0x2e7e0c
//   CalcBlockCount()                     @ 0x2e8588   (UNCERTAINTY - not fully decoded)
//   MakeGrid()                           @ 0x2e86dc   (UNCERTAINTY - not fully decoded)
//   CalcMinMax()                         @ 0x2e9600   (UNCERTAINTY - not fully decoded)
//   Entry()                              @ 0x2e7cf0   (UNCERTAINTY - not fully decoded)
//   CreateMasterPropBind()               @ 0x2e7c78   (UNCERTAINTY - not fully decoded)
//   DrawAllCollision()                   @ 0x2ea000   (UNCERTAINTY - not fully decoded)
//   SetDispAllCollision(...)             @ 0x2ea548   (UNCERTAINTY - not fully decoded)
//
// -- Behaviour notes (verified against the disassembly) ----------------------
// * sizeof(ALMeshCollisionImp) = 0x234 (CreateSame's operator_new(0x234)).
// * The D1/D0 "frees" are NO-OPS in this build: [0x61e61c] is a thunk to
//   `bx pc` (0x17bd6c); 0x2b36ec (guarded) and 0x2b370c (unguarded) wrap the
//   same global. So the destructor calls a no-op free on every heap field.
// * GetShapeID() returns 0x4853454D ("MESH" big-endian ASCII).
// * The last-hit polygons: a ring of 4 ALTriangleUM (0x30 each) at +0x90 /
//   +0xc0 / +0xf0 / +0x120, with 4 frame counters at +0x150..+0x15c and a
//   ring index at +0x160. AddLastHitPolygon appends (if new); RefreshDraw
//   Collision draws the 4 (v0,v1,v1,v2,v2,v0) iff each is < 0x3c frames old.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include "al_stream_imp.h"  // the shared ALStream_Read seam (the original's
                            // read slot, int32_t count) + the CreateTry /
                            // CreateWriteTry production bodies

namespace dgf {
namespace gfx {
namespace al {

// ── Small value types (the original's 32-bit AL value objects) ─────────────
// ALVectorUM - a 4-float vector (the original's 0x10-byte ALVectorUM; the
// 0x10 stride is verified by CheckAddCopyVertex's 0x10 step).
struct ALVectorUM {
    float v[4];  // @+0x00..+0x0f (x,y,z,w)
};
// ALTriangleUM - 3 ALVectorUM (the original's 0x30-byte triangle; the 0x30
// stride is verified by AddLastHitPolygon / RefreshDrawCollision).
struct ALTriangleUM {
    ALVectorUM a;  // @+0x00
    ALVectorUM b;  // @+0x10
    ALVectorUM c;  // @+0x20
};
// ALPlane - the embedded plane (the original's sub-object at +0x164; the
// ctor is a seam, ALPlane_Ctor). 4 floats (normal xyz + distance), 0x10.
struct ALPlane {
    float n[4];  // @+0x00..+0x0f
};

class ALMeshCollisionImp;  // forward decl (the seams take ALMeshCollisionImp*)

// ── Seams (declared here; defined in the host or the byte-exact test) ───────
// ALMeshCollision_Free(p) — the [0x61e61c] no-op free (the D1/D0 heap frees;
// the original is a thunk to `bx pc`). Used on vertexList/vectorBase/
// offsetArray.
inline void ALMeshCollision_Free(void* p);
// ALMeshCollision_FreeArray(p) — the 0x2b370c free (the same [0x61e61c]
// no-op, unguarded). Used on indexArray/gridCells + Load's tmp/tmp2.
inline void ALMeshCollision_FreeArray(void* p);
// ALMeshCollision_FreeGuarded(p) — the 0x2b36ec guarded free (if(p) no-op).
// Used on the base +0x8c field and D0's this.
inline void ALMeshCollision_FreeGuarded(void* p);
// ALMeshCollision_BaseCtor(this, id, zeroVec, propBind) — the base ctor
// (the original's 0x2d6778, the ALCollisionImp/AL3DRadiusCollisionImp ctor).
inline void ALMeshCollision_BaseCtor(ALMeshCollisionImp* self, uint32_t id,
                                     const ALVectorUM* zeroVec, void* propBind);
// ALMeshCollision_BaseD1(this) — the base's complete destructor (the
// original's 0x2d643c, called at the tail of the D1).
inline void ALMeshCollision_BaseD1(ALMeshCollisionImp* self);
// ALMeshCollision_BaseFlag28(this) — the base's int16 @+0x28 (the D1's
// signed flag that gates the +0x8c free).
inline int16_t ALMeshCollision_BaseFlag28(const ALMeshCollisionImp* self);
// ALMeshCollision_Base8c(this) — the base's pointer @+0x8c (freed by the D1
// when BaseFlag28 < 0).
inline void* ALMeshCollision_Base8c(const ALMeshCollisionImp* self);
// ALPlane_Ctor(p) — the embedded plane's ctor (the original's 0x2825c8).
inline void ALPlane_Ctor(ALPlane* p);
// ALVectorUM_Zero() — the ALVectorUM::Zero static (the original's 0x7334ec).
inline const ALVectorUM* ALVectorUM_Zero();
// ALMatrixUM_UnitMatrix() — the &ALMatrixUM::UnitMatrix global (0x7336fc).
inline const void* ALMatrixUM_UnitMatrix();
// ALHeap_Alloc(size) — the small/large heap alloc (the original's
// CurrentSmallHeapImp->vtable[1] for size<=0x100, else
// CurrentLargeHeapImp->vtable[2]).
inline void* ALHeap_Alloc(uint32_t size);
// ALHeap_ReduceMemory(p, size) — ALHeapImp::ReduceMemory (the original's
// 0x2b20a0; shrinks the heap block to `size`).
inline void ALHeap_ReduceMemory(void* p, uint32_t size);
// ALMeshCollision_Alloc(size, line) — the traced operator_new (the original's
// _ZnwjPKcS0_j; file "ALCollision3D.cpp" / "ALNodeImp.h", the line varies).
inline void* ALMeshCollision_Alloc(size_t size, uint32_t line);
// ALMeshCollision_OverflowGuard(size) — the size overflow guard (the
// original's min(size, 0xfffffff) before the Alloc).
inline uint32_t ALMeshCollision_OverflowGuard(uint32_t size);
// ALMeshCollision_Magic2n3(n) — floor(2n/3) (the original's 0xAAAAAAAB
// magic multiply-high; the Load offsetArray size = Magic2n3(2n)>>1, the
// Save u16 count = Magic2n3(n)>>1).
inline uint32_t ALMeshCollision_Magic2n3(uint32_t n);
// ALMeshCollision_Bswap32(w) — the byte-swap (the original's `rev`).
inline uint32_t ALMeshCollision_Bswap32(uint32_t w);
// ALVectorImp_IsEquals(a, b) — 1 iff the 3-float vectors are equal (the
// original's 0x281c88).
inline int32_t ALVectorImp_IsEquals(const ALVectorUM* a, const ALVectorUM* b);
// ALVectorImp_Assign(dst, src) — copy the vector (the original's Assign).
inline void ALVectorImp_Assign(ALVectorUM* dst, const ALVectorUM* src);
// ALMeshCollision_PredCall(pred, a, b, c) — the custom triangle predicate
// (the original's param_3 callback, bool(ALVectorUM&,ALVectorUM&,ALVectorUM&)).
inline bool ALMeshCollision_PredCall(void* pred, const ALVectorUM* a,
                                     const ALVectorUM* b, const ALVectorUM* c);
// ALTriangle_IsEquals(a, b) / ALTriangle_Assign(dst, src) — the ALTriangle
// compare/copy (the original's ALTriangle methods).
inline int32_t ALTriangle_IsEquals(const ALTriangleUM* a, const ALTriangleUM* b);
inline void ALTriangle_Assign(ALTriangleUM* dst, const ALTriangleUM* src);
// ALSystem_UpdateFrame() — the current frame counter (the original's
// ALSystemImp::UpdateFrame global).
inline int32_t& g_ALSystem_UpdateFrame();
// ALStream_* — the stream operations (the original's ALStreamImp methods):
//   Vtable21(s,4) (seek/endian), ReadU32, Read, Vtable19/22 (pos/size),
//   Write, WriteVector, CreateTry, CreateWriteTry, Lookup, Vtable4 (release).
//   Read is the shared ALStream_Read seam (al_stream_imp.h — int32_t
//   count; Load ignores the return value). CreateTry/CreateWriteTry are
//   production-defined in al_stream_imp.h (thin delegations to the
//   verified 0x267fb0 / 0x268138 class bodies).
inline void     ALStream_Virtual21(void* s, uint32_t mode);
inline uint32_t ALStream_ReadU32(void* s);
inline int32_t  ALStream_Virtual19(void* s);
inline int32_t  ALStream_Virtual22(void* s);
inline void     ALStream_Write(void* s, const void* src, uint32_t size);
inline void     ALStream_WriteVector(void* s, const void* v, bool endian);
inline void*    ALStream_CreateTry(const char* name, int32_t id);
inline void*    ALStream_CreateWriteTry(const char* name, uint32_t mode);
inline void*    ALStream_Lookup(void* arg, int32_t id);
inline void     ALStream_Virtual4(void* s);
// ALMeshBlock_* — the mesh-block operations (the original's ALMeshBlockImp
// vtable calls in AddVertexList / Ctor1):
//   Type (vtable[12]), VertexCount0 (vtable[44],0), PolygonCount (vtable[45]),
//   VertexCountP (vtable[44],p), GetVertex (vtable[46]+[23]),
//   TotalVertexCount, ForEachBlock.
inline int32_t  ALMeshBlock_Type(void* block);
inline uint32_t ALMeshBlock_VertexCount0(void* block);
inline int32_t  ALMeshBlock_PolygonCount(void* block);
inline int32_t  ALMeshBlock_VertexCountP(void* block, int32_t p);
inline void     ALMeshBlock_GetVertex(void* block, uint32_t i, uint32_t p,
                                      ALVectorUM* out);
inline int32_t  ALMeshBlock_TotalVertexCount(void* mesh);
inline uint32_t ALMeshBlock_BlockCount(void* mesh);
inline void*    ALMeshBlock_GetBlock(void* mesh, uint32_t i);
template <typename F>
inline void ALMeshBlock_ForEachBlock(void* mesh, F f) {
    uint32_t n = ALMeshBlock_BlockCount(mesh);
    for (uint32_t i = 0; i < n; ++i) f(ALMeshBlock_GetBlock(mesh, i));
}
// ALMeshCollision_NodeImpInit — the Ctor2 body (UNCERTAINTY).
inline void ALMeshCollision_NodeImpInit(ALMeshCollisionImp* self, void* node,
                                        void* pred, bool all, bool makeGrid);
// ALNode_ImpVirtual99(node, imp) — the node's vtable[99] (the CreateSame
// child-bind, the original's 0x2e91c2).
inline void ALNode_ImpVirtual99(void* node, void* imp);
// ALPrim3D / ALGroupNode / ALPosture / ALVertexDraw — the draw-primitive
// operations (the original's ALPrim3DImp / ALGroupNodeImp / ALPosture /
// ALVertexDraw methods):
inline void*    ALPrim3DImp_Create(uint32_t count, bool flag);
inline void     ALPrim3D_Virtual4(void* prim);
inline void     ALPrim3D_Virtual79(void* prim, void* parent);
inline void     ALPrim3D_Virtual80(void* prim, uint32_t flag);
inline void     ALPrim3D_Virtual107(void* prim, const void* color);
inline void     ALPrim3D_Virtual110(void* prim, uint32_t arg);
inline void*    ALPrim3D_DrawOf(void* prim);  // +0x70
inline void*    ALPosture_Create();
inline void*    ALGroupNodeImp_Alloc(size_t size, uint32_t line);
inline void     ALGroupNodeImp_Construct(void* g, void* createFn, void* posture,
                                         void* propBind);
inline void*    ALGroupNodeImp_GroupNodePropBind();
inline void     ALGroupNode_Virtual72(void* g, void* child);
inline void     ALGroupNode_Virtual127(void* g, uint32_t flag);
inline void     ALPrim3DDraw_Virtual29(void* pd);
inline void     ALPrim3DDraw_Virtual30(void* pd, uint32_t mode);
inline void     ALPrim3DDraw_Virtual31(void* pd);
inline void     ALPrim3DDraw_ExtendVList(void* pd, uint32_t count);
inline void*    ALPrim3DDraw_NextVertex(void* pd);
inline void     ALVertexDraw_Virtual9(void* vtx, const float* pt,
                                      const void* g1, const void* g2,
                                      const void* g3, const void* g4,
                                      const void* g5);
// ALGlobal_Vector733608 / ALGlobal_Vector733638 — the zero-initialized
// 3-float globals at 0x733608 / 0x733638 (RefreshDrawCollision's per-vertex
// draw args).
inline const float* ALGlobal_Vector733608();
inline const float* ALGlobal_Vector733638();
// g_ALMeshCollision_MeshPropBind / ALPropBindBind_MeshPropBind — the
// CreateSame static (the __cxa_guard lazy-init of the MeshPropBind).
inline void*&  g_ALMeshCollision_MeshPropBind();
inline void    ALPropBindBind_MeshPropBind();
// ALMatrixImp_Inv(dst, src) — the matrix inverse (the CheckHit* cache; the
// original's ALMatrixImp::Inv).
inline void ALMatrixImp_Inv(float* dst, const void* src);
// ALMatrixImp_TransformPoint(mat, src, dst) — transform a 3-float point by
// the 12-float 3x4 matrix (the CheckAddCopyPolygon SSE block, 0x2e7f6c..).
inline void ALMatrixImp_TransformPoint(const void* mat, const ALVectorUM* src,
                                       ALVectorUM* dst);
// ALMeshCollision_BaseVirtual63(self) — the base vtable[63] tail call (the
// AddLastHitPolygon's 0x2e7e7a; the base's draw-refresh virtual, out of
// scope).
inline void ALMeshCollision_BaseVirtual63(ALMeshCollisionImp* self);
// ALMeshCollision_HitSphere/Hit3DLine/HitBox/HitCapsule(self, other) — the
// heavy SSE grid-traversal hit tests (UNCERTAINTY - not byte-verified; the
// verified early returns + the invMatrix cache are in the methods).
inline uint32_t ALMeshCollision_HitSphere(ALMeshCollisionImp* self, void* other);
inline uint32_t ALMeshCollision_Hit3DLine(ALMeshCollisionImp* self, void* other);
inline uint32_t ALMeshCollision_HitBox(ALMeshCollisionImp* self, void* other);
inline uint32_t ALMeshCollision_HitCapsule(ALMeshCollisionImp* self, void* other);
// ALMeshCollision_CalcBlockCount/MakeGrid/DrawAllCollision(self) — the
// UNCERTAINTY method bodies (declared on the class, not byte-verified):
// seam the calls so the verified bodies (Ctor1's makeGrid path,
// DoCreateDrawCollision's group path) link + stay observable.
inline void ALMeshCollision_CalcBlockCount(ALMeshCollisionImp* self);
inline void ALMeshCollision_MakeGrid(ALMeshCollisionImp* self);
inline void ALMeshCollision_DrawAllCollision(ALMeshCollisionImp* self);
// ALMeshCollisionImp — the 3D mesh collision implementation (the 64-bit
// re-implementation; the 32-bit field offsets are in the comments).
class ALMeshCollisionImp {
public:
    // [hidden vptr @0x00 — the derived vtable (0x462970 in the original)]
    // [base class AL3DRadiusCollisionImp / ALCollisionImp fields @0x04-0x23 —
    //  out of scope; not modelled.]
    // All the data fields carry default member initializers (the all-zero
    // fixture baseline): the class has a vtable, so under C++17 it is NOT an
    // aggregate and `ALMeshCollisionImp o{};` would not zero-initialize it
    // (the implicit default ctor is non-trivial). The Ctor1-4 re-set every
    // field they own, so the initializers change no live behaviour.
    void*      drawPrim = nullptr;  // @0x24 (the draw primitive: ALPrim3DImp* or
                           //   ALGroupNodeImp*; created by DoCreateDrawCollision)
    // [base @0x25-0x8b — out of scope]
    const void* transformMatrix = nullptr;  // @0x8c (&ALMatrixUM::UnitMatrix at init)
    // @0x90, 0xc0, 0xf0, 0x120 — the 4 last-hit triangles (0x30 each).
    ALTriangleUM lastHit[4] = {};  // @0x90 (0x30 stride)
    // @0x150, 0x154, 0x158, 0x15c — the 4 last-hit frame counters.
    int32_t   lastHitFrame[4] = {};  // @0x150
    // @0x160 — the last-hit ring index (0-3).
    uint32_t  ringIndex = 0;
    // @0x164 — the embedded plane.
    ALPlane   plane = {};
    // [gap 0x174-0x1a3 — out of scope / not modelled]
    // @0x1a4, 0x1b4 — two 4-float vectors (Load/Save read/write 0x10 each).
    float     vecA[4] = {};  // @0x1a4
    float     vecB[4] = {};  // @0x1b4
    // @0x1c4 — the inverse-transform matrix (12 floats, 0x30; cached by the
    // CheckHit* methods, invalidated when invFrame != UpdateFrame).
    float     invMatrix[12] = {};  // @0x1c4
    // @0x1f4 — the frame the invMatrix was computed at (UpdateFrame cache).
    int32_t   invFrame = 0;
    // @0x1f8, 0x1fc, 0x200 — the grid dims (gy, gz, gx).
    int32_t   gridGy = 0;  // @0x1f8
    int32_t   gridGz = 0;  // @0x1fc
    int32_t   gridGx = 0;  // @0x200
    // @0x204 — the index array (indexCount int32s; the grid-cell indices).
    int32_t*  indexArray = nullptr;
    // @0x208 — the grid-cell pointer array (gridGx*gridGy*gridGz pointers).
    void**    gridCells = nullptr;
    // @0x20c — the vector base (vectorCount ALVectorUM of 0x10 each).
    void*     vectorBase = nullptr;
    // @0x210 — the vertex list (vertexCount vertex pointers of 4 bytes each;
    // each triangle = 3 consecutive pointers).
    void**    vertexList = nullptr;
    // @0x214 — the offset array ((vertexCount*2)/3 uint16s).
    void*     offsetArray = nullptr;
    // @0x218 — (word; init 0).
    int32_t   field218 = 0;
    // @0x21c — the vertex count (n; a multiple of 3 after each polygon).
    int32_t   vertexCount = 0;
    // @0x220 — (header word; Load reads it, Save writes it).
    int32_t   header220 = 0;
    // @0x224 — (header word; init 0x18).
    int32_t   header224 = 0;
    // @0x228 — the vector count (the count in vectorBase).
    int32_t   vectorCount = 0;
    // @0x22c — the index count (m; the count in indexArray).
    int32_t   indexCount = 0;
    // @0x230, 0x231 — two trailing bytes (init 0).
    uint8_t   byte230 = 0;
    uint8_t   byte231 = 0;
    // [0x232-0x233 — padding to the 0x234 object size]

    // ── vtable[0] (original slot 1) @ 0x2dec9c — D1 (complete) ─────────────
    //   0x2deca6   this->vtable = 0x462970;            (the D1 re-point)
    //   0x2deca8   if (vertexList)   FreeNoop(vertexList);   [0x61e61c]
    //   0x2decba   if (vectorBase)   FreeNoop(vectorBase);   [0x61e61c]
    //   0x2deccc   if (indexArray)   FreeArray(indexArray);  0x2b370c
    //   0x2decd6   if (gridCells)    FreeArray(gridCells);   0x2b370c
    //   0x2dece0   if (offsetArray)  FreeNoop(offsetArray);  [0x61e61c]
    //   0x2decee   h = (int16)(this->+0x28);
    //   0x2decf4   this->vtable = 0x4619a0;            (the base re-point)
    //   0x2decf8   if (h < 0) FreeGuarded(this->+0x8c);      0x2b36ec
    //   0x2ded02   AL3DRadiusCollisionImp::~D1(this);  0x2d643c
    // NOTE: every free is a NO-OP in this build ([0x61e61c] -> `bx pc`).
    virtual ~ALMeshCollisionImp() {
        if (vertexList  != nullptr) ALMeshCollision_Free(vertexList);   // 0x2decb4
        if (vectorBase  != nullptr) ALMeshCollision_Free(vectorBase);   // 0x2decc6
        if (indexArray  != nullptr) ALMeshCollision_FreeArray(indexArray); // 0x2decce
        if (gridCells   != nullptr) ALMeshCollision_FreeArray(gridCells);  // 0x2decd8
        if (offsetArray != nullptr) ALMeshCollision_Free(offsetArray);    // 0x2decec
        int16_t h = ALMeshCollision_BaseFlag28(this);                   // 0x2decee/decf2
        if (h < 0) ALMeshCollision_FreeGuarded(ALMeshCollision_Base8c(this)); // 0x2decf8/decfc
        ALMeshCollision_BaseD1(this);                                    // 0x2ded02
    }
    // vtable[1] (original slot 2) @ 0x2ded1c — D0 (deleting): D1(this) +
    // FreeGuarded(this) (the original's 0x2b36ec, a no-op in this build). The
    // C++ `delete` emits exactly this shape; the port uses the compiler's
    // deleting destructor (D1 + operator delete).

    // vtable[2] (original slot 56) @ 0x2e9098 — CreateSame(node) const:
    //   lazy-init the static MeshPropBind (__cxa_guard + ALCollisionImp::
    //   CreateMasterPropBind + ALPropBind ctor + __aeabi_atexit);
    //   p = operator_new(0x234, "ALCollision3D.cpp", "", 0xab0);
    //   ALMeshCollisionImp(p, 0, null, null, true, MeshPropBind);  (the ctor1)
    //   node->vtable[0x188/4=99](node, p);
    //   return p;
    virtual void* CreateSame(void* node) const {
        ALPropBindBind_MeshPropBind();                    // 0x2e90a2..: the guard
        void* p = ALMeshCollision_Alloc(0x234, 0xab0);    // 0x2e9158: op_new(0x234,...,0xab0)
        static_cast<ALMeshCollisionImp*>(p)->Ctor1(       // 0x2e9174.. (the ctor1)
            0, nullptr, nullptr, true,
            g_ALMeshCollision_MeshPropBind());
        ALNode_ImpVirtual99(node, p);                     // 0x2e91c2: vtable[99]
        return p;
    }

    // vtable[3] (original slot 60) @ 0x2ea418 — DoCreateDrawCollision(color):
    //   if (drawPrim == 0):
    //     if (byte231 == 0):  // no grid
    //       prim = ALPrim3DImp::Create(0x60, false); drawPrim = prim;
    //       vtable[62](this);                       (RefreshDrawCollision)
    //       prim->vtable[0x1bc/4=110](prim, 0);
    //     else:                // grid present
    //       if (indexCount*6 < 0x10000) prim = Create(indexCount*6, false);
    //       else { group = new ALGroupNodeImp(0x90); drawPrim = group;
    //              group->vtable[0x1fc/4=127](group,1);
    //              for (remaining=indexCount; remaining; remaining-=chunk):
    //                chunk = min(remaining, 0x2aaa);
    //                sub = ALPrim3DImp::Create(chunk*6, false);
    //                sub->vtable[79](sub, group); sub->vtable[107](sub, color);
    //                sub->vtable[80](sub, 1); group->vtable[72](group, sub);
    //                sub->vtable[4](sub); }
    //              DrawAllCollision(this);
    //       drawPrim->vtable[107](drawPrim, color);   (SetBaseColor)
    //   (no-op if drawPrim != 0)
    virtual void DoCreateDrawCollision(const void* color) {
        if (drawPrim != nullptr) return;                  // 0x2ea41c: cbnz
        if (byte231 == 0) {                               // 0x2ea424: ldrb
            void* prim = ALPrim3DImp_Create(0x60, false); // 0x2ea428
            drawPrim = prim;                              // 0x2ea42c
            RefreshDrawCollision();                       // 0x2ea430: vtable[62]
            ALPrim3D_Virtual110(prim, 0);                 // 0x2ea438: vtable[110]
        } else {
            if (static_cast<uint32_t>(indexCount) * 6u < 0x10000u) {
                drawPrim = ALPrim3DImp_Create(
                    static_cast<uint32_t>(indexCount) * 6u, false);
            } else {
                void* posture = ALPosture_Create();       // 0x2ea45a
                void* group = ALGroupNodeImp_Alloc(0x90, 0x774); // 0x2ea462
                ALGroupNodeImp_Construct(group,
                    reinterpret_cast<void*>(0x2504f1),    // 0x2ea474: the create fn
                    posture,
                    ALGroupNodeImp_GroupNodePropBind());  // 0x2ea478
                drawPrim = group;                         // 0x2ea47c
                ALGroupNode_Virtual127(group, 1);         // 0x2ea484: vtable[127]
                uint32_t remaining = static_cast<uint32_t>(indexCount);
                while (remaining != 0) {
                    uint32_t chunk = remaining;           // 0x2ea490
                    if (0x2aa9u < remaining) chunk = 0x2aaa; // 0x2ea49a
                    void* sub = ALPrim3DImp_Create(chunk * 6u, false); // 0x2ea4a2
                    ALPrim3D_Virtual79(sub, group);       // 0x2ea4aa: vtable[79]
                    ALPrim3D_Virtual107(sub, color);      // 0x2ea4b2: vtable[107]
                    ALPrim3D_Virtual80(sub, 1);           // 0x2ea4ba: vtable[80]
                    ALGroupNode_Virtual72(group, sub);    // 0x2ea4c2: vtable[72]
                    ALPrim3D_Virtual4(sub);               // 0x2ea4ca: vtable[4]
                    remaining -= chunk;                   // 0x2ea4ce
                }
                ALMeshCollision_DrawAllCollision(this);    // 0x2ea4d2: (UNCERTAINTY)
            }
            ALPrim3D_Virtual107(drawPrim, color);         // 0x2ea4e0: vtable[107]
        }
    }

    // vtable[4] (original slot 62) @ 0x2df008 — RefreshDrawCollision():
    //   if (drawPrim != 0 && byte231 == 0):
    //     pd = drawPrim->+0x70;
    //     pd->vtable[29](); pd->vtable[30](pd, 3);          (point mode 3)
    //     frame = UpdateFrame;                              (loaded once)
    //     for (i = 0; i < 4; i++):  // 4 last-hit triangles (stride 0x30 @ +0x90)
    //       if (lastHitFrame[i] == 0) continue;
    //       if ((frame - lastHitFrame[i]) > 0x3b) continue;  (unsigned, 0x2df05a-60)
    //       // draw the 6 verts of triangle i in the order a,b,b,c,c,a:
    //       for (k in {0,1,1,2,2,0}):  // 0x2df082..0x2df21a
    //         pt = the 3 floats of lastHit[i].{a,b,c}[pat[k]];
    //         ALPrim3DDraw_ExtendVList(pd, 1);              (bl 0x2ff87c)
    //         vtx = *(*((void**)pd + 0x2c/4) + 1);          (pd->+0x2c, then +0x4)
    //         vtx->vtable[9](vtx, &pt, &g733608, &g733638,
    //                         &g733638, &g733638, &g733638);
    //     pd->vtable[31]();
    virtual void RefreshDrawCollision() {
        void* prim = drawPrim;                             // 0x2df00e
        if (prim == nullptr || byte231 != 0) return;       // 0x2df010..18
        void* pd = ALPrim3D_DrawOf(prim);                  // 0x2df020: +0x70
        ALPrim3DDraw_Virtual29(pd);                        // 0x2df036: vtable[29]
        ALPrim3DDraw_Virtual30(pd, 3);                     // 0x2df03c: vtable[30]
        int32_t frame = g_ALSystem_UpdateFrame();          // 0x2df046-4e: once
        for (int i = 0; i < 4; ++i) {                      // 0x2df052: i*4 = 0,4,8,12
            if (lastHitFrame[i] == 0) continue;            // 0x2df054/58: [this+i*4+0x150]
            if (static_cast<uint32_t>(frame - lastHitFrame[i]) > 0x3bu)
                continue;                                  // 0x2df05a-60: rsb/cmp/bls
            static const unsigned pat[6] = {0, 1, 1, 2, 2, 0};  // a,b,b,c,c,a
            for (unsigned k = 0; k < 6; ++k) {
                const ALVectorUM* vert =
                    reinterpret_cast<const ALVectorUM*>(
                        reinterpret_cast<const uint8_t*>(&lastHit[i])
                        + 0x10 * pat[k]);
                float pt[3] = { vert->v[0], vert->v[1], vert->v[2] };
                ALPrim3DDraw_ExtendVList(pd, 1);           // 0x2df09a: bl 0x2ff87c
                void* vtx = ALPrim3DDraw_NextVertex(pd);   // 0x2df0b2/b4: +0x2c,+0x4
                ALVertexDraw_Virtual9(vtx, pt,             // 0x2df0c4: vtable[9]
                    ALGlobal_Vector733608(),               // r2 (0x733608)
                    ALGlobal_Vector733638(),               // r3 (0x733638)
                    ALGlobal_Vector733638(),               // sp[0]
                    ALGlobal_Vector733638(),               // sp[4]
                    ALGlobal_Vector733638());              // sp[8]
            }
        }
        ALPrim3DDraw_Virtual31(pd);                        // 0x2df074: vtable[31]
    }

    // vtable[5] (original slot 68) @ 0x2ebd08 — GetShapeID() const:
    //   return 0x4853454D;  ("MESH" big-endian ASCII)
    virtual uint32_t GetShapeID() const {
        return 0x4853454D;                                 // 0x2ebd0c
    }

    // ── Constructor 1 @ 0x2e8df4 ────────────────────────────────────────────
    // ALMeshCollisionImp(id, mesh, pred, makeGrid, propBind):
    //   ALCollisionImp(id, Zero, propBind);  (the base ctor, 0x2d6778)
    //   transformMatrix = &UnitMatrix (0x7336fc);
    //   vtable = 0x462970;
    //   ALPlane(plane);  (0x2825c8)
    //   invFrame = 0; indexArray = gridCells = offsetArray = field218 =
    //     vertexCount = header220 = vectorCount = indexCount = 0;
    //   byte230 = byte231 = 0; vectorBase = 0; header224 = 0x18;
    //   total = <sum over mesh blocks of the vertex counts>;
    //   if (total == 0) { vertexList = 0; return; }
    //   vertexList = ALHeap_Alloc(total*4);
    //   for (each mesh block): AddVertexList(this, block, pred, -1);
    //   ALHeapImp::ReduceMemory(&vertexList, vertexCount*4);
    //   if (makeGrid) { CalcBlockCount(); MakeGrid(); }
    //   lastHitFrame[0..3] = 0; ringIndex = 0;  (the 5 words @0x150-0x160)
    // (The ctor1 is a seam for the base/heap/mesh work; the port models the
    // verified field-init + the AddVertexList/CalcBlockCount/MakeGrid calls.)
    void Ctor1(uint32_t id, void* mesh, void* pred, bool makeGrid,
               void* propBind) {
        ALMeshCollision_BaseCtor(this, id, ALVectorUM_Zero(), propBind); // 0x2e8e0c
        transformMatrix = ALMatrixUM_UnitMatrix();          // 0x2e8e1e: 0x7336fc
        plane = ALPlane();                                  // 0x2e8e24: ALPlane_Ctor
        invFrame = 0;                                       // 0x2e8e2e
        indexArray = nullptr; gridCells = nullptr;          // 0x2e8e32/38
        offsetArray = nullptr; field218 = 0;                // 0x2e8e3c/40
        vertexCount = 0; header220 = 0;                     // 0x2e8e44/48
        vectorCount = 0; indexCount = 0;                    // 0x2e8e4c/50
        byte230 = 0; byte231 = 0;                           // 0x2e8e54/58
        vectorBase = nullptr;                               // 0x2e8e5c
        header224 = 0x18;                                   // 0x2e8e60
        int32_t total = ALMeshBlock_TotalVertexCount(mesh); // 0x2e8e64..0x2e8eb2
        if (total == 0) {                                   // 0x2e8eb4: cbnz
            vertexList = nullptr;                           // 0x2e8eb6
            return;
        }
        // 0x2e8ec0..: ALHeap_Alloc(total * 4) in the original (the 32-bit
        // pointer slots); the 64-bit port sizes the slots by sizeof(void*).
        vertexList = static_cast<void**>(
            ALHeap_Alloc(static_cast<uint32_t>(total) *
                         static_cast<uint32_t>(sizeof(void*))));
        ALMeshBlock_ForEachBlock(mesh,                       // 0x2e8ee2..
            [this, pred](void* block) {
                AddVertexList(block, pred, -1);             // 0x2e8f06
            });
        ALHeap_ReduceMemory(vertexList,                      // 0x2e8f18..22
            static_cast<uint32_t>(vertexCount) *
            static_cast<uint32_t>(sizeof(void*)));
        if (makeGrid) {                                     // 0x2e8f26: cmp r9
            ALMeshCollision_CalcBlockCount(this);          // (UNCERTAINTY)
            ALMeshCollision_MakeGrid(this);                // (UNCERTAINTY)
        }
        lastHitFrame[0] = 0; lastHitFrame[1] = 0;           // 0x2e8f2c..40
        lastHitFrame[2] = 0; lastHitFrame[3] = 0;
        ringIndex = 0;
    }

    // ── Constructor 2 @ 0x2e9174 (the node-imp based ctor) ─────────────────
    // ALMeshCollisionImp(id, node, pred, all, makeGrid, propBind): iterates
    // the node's children (vtable[88]/[92]), extracts mesh blocks for the
    // matching child types (vtable[64] == DAT_2020444d), and adds the vertex
    // lists (AddVertexList / AddOffsetVertexList) with the node's transform.
    // UNCERTAINTY: the per-child matrix math (Assign34/Translation2/IsEquals34)
    // and the two-pass count/add loop are not fully verified; the field-init
    // and the heap/ReduceMemory structure are verified.
    void Ctor2(uint32_t id, void* node, void* pred, bool all, bool makeGrid,
               void* propBind) {
        ALMeshCollision_BaseCtor(this, id, ALVectorUM_Zero(), propBind); // 0x2e9174..
        transformMatrix = ALMatrixUM_UnitMatrix();
        plane = ALPlane();
        indexArray = nullptr; gridCells = nullptr;
        offsetArray = nullptr; invFrame = 0;
        field218 = 0; vertexCount = 0; header220 = 0;
        vectorCount = 0; indexCount = 0; header224 = 0x18;
        byte230 = 0; byte231 = 0;
        // (the two-pass child iteration + heap alloc + AddVertexList /
        //  AddOffsetVertexList + ReduceMemory; UNCERTAINTY — see comment)
        ALMeshCollision_NodeImpInit(this, node, pred, all, makeGrid);
        lastHitFrame[0] = 0; lastHitFrame[1] = 0;
        lastHitFrame[2] = 0; lastHitFrame[3] = 0; ringIndex = 0;
    }

    // ── Constructor 3 @ 0x2e9ab8 (the stream ctor) ──────────────────────────
    // ALMeshCollisionImp(stream, propBind): the field-init (header224=0x18,
    // the rest 0) + Load(stream) + the 5 trailing words 0.
    void Ctor3(void* stream, void* propBind) {
        ALMeshCollision_BaseCtor(this, 0, ALVectorUM_Zero(), propBind); // 0x2e9ab8..
        transformMatrix = ALMatrixUM_UnitMatrix();
        plane = ALPlane();
        invFrame = 0; indexArray = nullptr; gridCells = nullptr;
        vectorBase = nullptr; vertexList = nullptr; offsetArray = nullptr;
        field218 = 0; vertexCount = 0;
        byte230 = 0; byte231 = 0; header224 = 0x18;
        Load(stream);                                       // 0x2e9b30
        lastHitFrame[0] = 0; lastHitFrame[1] = 0;
        lastHitFrame[2] = 0; lastHitFrame[3] = 0; ringIndex = 0;
    }

    // ── Constructor 4 @ 0x2e9b48 (the name ctor) ────────────────────────────
    // ALMeshCollisionImp(name, propBind): the field-init +
    //   stream = ALStreamImp::CreateTry(name, -1); Load(stream);
    //   stream->vtable[4](stream);  (release)
    //   + the 5 trailing words 0.
    void Ctor4(const char* name, void* propBind) {
        ALMeshCollision_BaseCtor(this, 0, ALVectorUM_Zero(), propBind); // 0x2e9b48..
        transformMatrix = ALMatrixUM_UnitMatrix();
        plane = ALPlane();
        invFrame = 0; indexArray = nullptr; gridCells = nullptr;
        vectorBase = nullptr; vertexList = nullptr; offsetArray = nullptr;
        field218 = 0; vertexCount = 0;
        byte230 = 0; byte231 = 0; header224 = 0x18;
        void* stream = ALStream_CreateTry(name, -1);        // 0x2e9bd2
        Load(stream);                                       // 0x2e9bdc
        ALStream_Virtual4(stream);                          // 0x2e9be4: vtable[4]
        lastHitFrame[0] = 0; lastHitFrame[1] = 0;
        lastHitFrame[2] = 0; lastHitFrame[3] = 0; ringIndex = 0;
    }

    // ── Load @ 0x2e9680 ─────────────────────────────────────────────────────
    // Load(stream):
    //   stream->vtable[21](stream, 4);              (0x2e9692: seek/endian)
    //   header224 = Read(); gridGy = Read(); gridGz = Read(); gridGx = Read();
    //   vertexCount = Read(); header220 = Read(); vectorCount = Read();
    //   indexCount = Read();
    //   Read(&vecB, 0x10); Read(&vecA, 0x10);            (0x2e9710/0x2e9722: vecB first)
    //   if (vertexCount != 0):
    //     if (vectorCount == 0) vectorBase = 0;
    //     else { vectorBase = HeapAlloc(vectorCount*0x10); Read(vectorBase, ...); }
    //     vertexList = HeapAlloc(vertexCount*4);        (0x2e974e; the 32-bit
    //                                                     pointer slots)
    //     tmp = Alloc(vertexCount*4, 0x9ad);            (0x2e978c; file words)
    //     Read(tmp, vertexCount*4);
    //     for (w < vertexCount):
    //         vertexList[w] = vectorBase + tmp[w]*0x10; (the re-base)
    //     FreeArray(tmp);                                (0x2b370c, the no-op)
    //   if (indexCount != 0):
    //     indexArray = Alloc(indexCount*4); Read(indexArray, indexCount*4);
    //     cnt = gridGx*gridGy*gridGz;
    //     if (cnt != 0):
    //       gridCells = Alloc(cnt*4); tmp2 = Alloc(cnt*4); Read(tmp2, cnt*4);
    //       for (i < cnt): w = tmp2[i];
    //         gridCells[i] = (w == -1) ? 0 : indexArray + w*4;
    //       FreeArray(tmp2);
    //   a = stream->vtable[22](stream); b = stream->vtable[19](stream);
    //   if (a < b): sz = Magic2n3(vertexCount*2) >> 1;
    //               offsetArray = HeapAlloc(sz); Read(offsetArray, sz);
    void Load(void* stream) {
        ALStream_Virtual21(stream, 4);                     // 0x2e9692
        header224 = ALStream_ReadU32(stream);              // 0x2e969e..
        gridGy      = ALStream_ReadU32(stream);
        gridGz      = ALStream_ReadU32(stream);
        gridGx      = ALStream_ReadU32(stream);
        vertexCount = ALStream_ReadU32(stream);
        header220   = ALStream_ReadU32(stream);
        vectorCount = ALStream_ReadU32(stream);
        indexCount  = ALStream_ReadU32(stream);
        ALStream_Read(stream, vecB, 0x10);                 // 0x2e9710: &+0x1b4 (vecB first)
        ALStream_Read(stream, vecA, 0x10);                 // 0x2e9722: &+0x1a4
        int32_t n = vertexCount;
        if (n != 0) {                                      // 0x2e9708
            if (vectorCount == 0) {                        // 0x2e9728
                vectorBase = nullptr;                      // 0x2e9732
            } else {
                vectorBase = ALHeap_Alloc(                 // 0x2e9a46
                    static_cast<uint32_t>(vectorCount) << 4);
                ALStream_Read(stream, vectorBase,          // 0x2e9a66
                    static_cast<uint32_t>(vectorCount) << 4);
            }
            // 0x2e974e..62: vertexList = ALHeap_Alloc(vertexCount*4) in the
            // original (the 32-bit pointer slots); the 64-bit port sizes
            // them by sizeof(void*).
            vertexList = static_cast<void**>(
                ALHeap_Alloc(static_cast<uint32_t>(n) *
                             static_cast<uint32_t>(sizeof(void*))));
            // 0x2e977c..8c: tmp = the traced Alloc of the raw 32-bit file
            // words (one int32 per vertex), read + re-based below.
            int32_t n2 = vertexCount;
            void* tmp = ALMeshCollision_Alloc(
                ALMeshCollision_OverflowGuard(
                    static_cast<uint32_t>(n2) << 2), 0x9ad);
            ALStream_Read(stream, tmp,                     // 0x2e979c
                ALMeshCollision_OverflowGuard(
                    static_cast<uint32_t>(n2) << 2));
            if (n2 != 0) {                                 // 0x2e97a4
                const int32_t* src = static_cast<const int32_t*>(tmp);
                for (int32_t w = 0; w < n2; ++w) {         // 0x2e97cc..98ae
                    vertexList[w] =
                        static_cast<char*>(vectorBase) + src[w] * 0x10;
                }
            }
            ALMeshCollision_FreeArray(tmp);               // 0x2e98b0..b8: if (tmp) bl 0x2b370c
        }
        int32_t m = indexCount;
        if (m != 0) {                                      // 0x2e98c2
            indexArray = static_cast<int32_t*>(            // 0x2e98d4
                ALMeshCollision_Alloc(
                    ALMeshCollision_OverflowGuard(
                        static_cast<uint32_t>(m) << 2), 0x9b8));
            ALStream_Read(stream, indexArray,              // 0x2e98e6
                ALMeshCollision_OverflowGuard(
                    static_cast<uint32_t>(m) << 2));
            int32_t cnt = gridGx * gridGy * gridGz;
            if (cnt != 0) {                                // 0x2e9922
                // 0x2e990c..2c: the traced Alloc of cnt*4 in the original
                // (the 32-bit pointer slots); the 64-bit port sizes them by
                // sizeof(void*).
                gridCells = static_cast<void**>(           // 0x2e992c/0x2e9936
                    ALMeshCollision_Alloc(
                        ALMeshCollision_OverflowGuard(
                            static_cast<uint32_t>(cnt) *
                            static_cast<uint32_t>(sizeof(void*))), 0x9bd));
                void* tmp2 = ALMeshCollision_Alloc(        // 0x2e9952
                    ALMeshCollision_OverflowGuard(
                        static_cast<uint32_t>(cnt) << 2), 0x9bf);
                ALStream_Read(stream, tmp2,                // 0x2e9964
                    ALMeshCollision_OverflowGuard(
                        static_cast<uint32_t>(cnt) << 2));
                const int32_t* src = static_cast<const int32_t*>(tmp2);
                for (int32_t i = 0; i < cnt; ++i) {        // 0x2e9970..c0
                    int32_t w = src[i];
                    gridCells[i] = (w == -1) ? nullptr
                        : reinterpret_cast<char*>(indexArray) + w * 4;
                }
                ALMeshCollision_FreeArray(tmp2);           // 0x2e99ca..ce: if (tmp2) bl 0x2b370c
            }
        }
        int32_t a = ALStream_Virtual22(stream);            // 0x2e99da: vtable[22]
        int32_t b = ALStream_Virtual19(stream);            // 0x2e99e6: vtable[19]
        if (b > a) {                                       // 0x2e99e8/ea: bcc (a < b)
            size_t sz = (ALMeshCollision_Magic2n3(
                             static_cast<uint32_t>(vertexCount) << 1)) >> 1;
            offsetArray = ALHeap_Alloc(                    // 0x2e9a14
                ALMeshCollision_OverflowGuard(sz));
            ALStream_Read(stream, offsetArray,
                ALMeshCollision_OverflowGuard(sz));
        }
    }

    // ── Load2 @ 0x2e9bec (the id-based load) ────────────────────────────────
    // Load2(streamOrId): obj = ALStream_Lookup(arg, -1); Load(obj);
    //   tail: obj->vtable[4](obj);
    void Load2(void* streamOrId) {
        void* obj = ALStream_Lookup(streamOrId, -1);       // 0x2e9bf6
        Load(obj);                                         // 0x2e9c00
        ALStream_Virtual4(obj);                            // 0x2e9c06: vtable[4]
    }

    // ── Save @ 0x2e9c10 ─────────────────────────────────────────────────────
    // Save(name, endian):
    //   if (vertexCount == 0) return;
    //   stream = ALStreamImp::CreateWriteTry(name, 2);
    //   Write(stream, &DAT_00462fec, 4);            (the magic word)
    //   for (w of {header224, gridGy, gridGz, gridGx, vertexCount, header220,
    //              vectorCount, indexCount}):
    //     Write(stream, endian ? bswap32(w) : w, 4);
    //   WriteVector(stream, &vecB, endian); WriteVector(stream, &vecA, endian);
    //   for (i < vectorCount): WriteVector(stream, &vectorBase[i*0x10], endian);
    //   if (vertexCount != 0) for (i < vertexCount):
    //     w = (vertexList[i] - vectorBase) >> 4;
    //     Write(stream, endian ? bswap32(w) : w, 4);
    //   if (indexCount != 0):
    //     if (endian) for (i < indexCount):
    //       w = indexArray[i];
    //       Write(stream, bswap32(PackIndex(w)), 4);
    //     else for (i < indexCount): Write(stream, indexArray[i], 4);
    //   cnt = gridGx*gridGy*gridGz;
    //   if (cnt != 0) for (i < cnt):
    //     p = gridCells[i]; w = (p==0) ? 0xffffffff : (p - indexArray) >> 2;
    //     Write(stream, endian ? bswap32(w) : w, 4);
    //   if (offsetArray != 0 && vertexCount > 2):
    //     for (i < Magic2n3(vertexCount)>>1):
    //       u = the u16 at offsetArray + i;            (byte offset i)
    //       Write(stream, endian ? rev16(u) : u, 2);
    //   stream->vtable[4](stream);
    // NOTE: No identified top-level invocation of Save() (grep for
    // .Save()/->Save()/::Save() in src/ returned none). The free seam
    // ALStream_CreateWriteTry is production-defined in al_stream_imp.h
    // (delegating to the verified ALStreamImp::CreateWriteTry, 0x268138);
    // the test supplies the manager-vtable call seams it drives.
    void Save(const char* name, bool endian) {
        if (vertexCount == 0) return;                      // 0x2e9c1c: cbnz
        void* stream = ALStream_CreateWriteTry(name, 2);   // 0x2e9c2a
        uint32_t magic = 0x462fec;                         // 0x2e9c2e: DAT_00462fec
        ALStream_Write(stream, &magic, 4);                 // 0x2e9c3a
        uint32_t hdrs[8] = { static_cast<uint32_t>(header224),
                             static_cast<uint32_t>(gridGy),
                             static_cast<uint32_t>(gridGz),
                             static_cast<uint32_t>(gridGx),
                             static_cast<uint32_t>(vertexCount),
                             static_cast<uint32_t>(header220),
                             static_cast<uint32_t>(vectorCount),
                             static_cast<uint32_t>(indexCount) };
        for (int i = 0; i < 8; ++i) {                      // 0x2e9c3e..0x2e9cc0
            uint32_t w = hdrs[i];
            if (endian) w = ALMeshCollision_Bswap32(w);    // 0x2e9f78: rev
            ALStream_Write(stream, &w, 4);
        }
        ALStream_WriteVector(stream, vecB, endian);        // 0x2e9ccc: &+0x1b4 (vecB first)
        ALStream_WriteVector(stream, vecA, endian);        // 0x2e9cd8: &+0x1a4
        for (int32_t i = 0; i < vectorCount; ++i) {        // 0x2e9ce4..0x2e9d02
            ALStream_WriteVector(stream,
                static_cast<char*>(vectorBase) + i * 0x10, endian);
        }
        int32_t n = vertexCount;
        if (n != 0) {                                      // 0x2e9d04
            for (int32_t i = 0; i < n; ++i) {
                uint32_t w = static_cast<uint32_t>(
                    (static_cast<char*>(vertexList[i]) -
                     static_cast<char*>(vectorBase)) >> 4);
                if (endian) w = ALMeshCollision_Bswap32(w);
                ALStream_Write(stream, &w, 4);             // 0x2e9d20/0x2e9ec4
            }
        }
        int32_t m = indexCount;
        if (m != 0) {                                      // 0x2e9d3e
            if (endian) {                                  // 0x2e9de4: packed
                for (int32_t i = 0; i < m; ++i) {
                    uint32_t w = static_cast<uint32_t>(indexArray[i]);
                    uint32_t packed =
                        (w >> 12)                                  // [19:0]=w[31:12]
                        | ((uint32_t)((w >> 10) & 3) << 20)        // [21:20]=w[11:10]
                        | ((uint32_t)((w >> 8) & 3) << 22)         // [23:22]=w[9:8]
                        | ((uint32_t)((w >> 6) & 3) << 24)         // [25:24]=w[7:6]
                        | ((uint32_t)((w >> 4) & 3) << 26)         // [27:26]=w[5:4]
                        | ((uint32_t)((w >> 2) & 3) << 28)         // [29:28]=w[3:2]
                        | (w & 3) << 30;                     // [31:30]=w[1:0]
                    uint32_t out = ALMeshCollision_Bswap32(packed); // 0x2e9e32: rev
                    ALStream_Write(stream, &out, 4);
                }
            } else {                                       // 0x2e9d48: plain
                for (int32_t i = 0; i < m; ++i)
                    ALStream_Write(stream, &indexArray[i], 4);
            }
        }
        int32_t cnt = gridGx * gridGy * gridGz;
        if (cnt != 0) {                                    // 0x2e9d68/0x2e9e78
            for (int32_t i = 0; i < cnt; ++i) {
                char* p = static_cast<char*>(gridCells[i]);
                uint32_t w = (p == nullptr) ? 0xffffffffu
                    : static_cast<uint32_t>(
                          (p - reinterpret_cast<char*>(indexArray)) >> 2);
                if (endian) w = ALMeshCollision_Bswap32(w);
                ALStream_Write(stream, &w, 4);             // 0x2e9f08/0x2e9e68
            }
        }
        if (offsetArray != nullptr && vertexCount > 2) {   // 0x2e9d82/d88
            for (size_t i = 0,
                        lim = ALMeshCollision_Magic2n3(
                                  static_cast<uint32_t>(n)) >> 1;
                 i < lim; ++i) {                           // 0x2e9dbc..dc4
                uint16_t u;
                std::memcpy(
                    &u, static_cast<const uint8_t*>(offsetArray) + i, 2);
                uint16_t out = endian
                    ? static_cast<uint16_t>(
                          (uint16_t(u) << 8) | (uint16_t(u) >> 8))  // 0x2e9f56: rev16
                    : u;
                ALStream_Write(stream, &out, 2);
            }
        }
        ALStream_Virtual4(stream);                         // 0x2e9f74: vtable[4]
    }

    // ── CheckAddPolygon @ 0x2e7e7c ──────────────────────────────────────────
    // CheckAddPolygon(a, b, c, pred, offset): skip a degenerate triangle
    // (any two verts equal) and a rejected custom predicate; else append the
    // 3 vertex pointers to vertexList (vertexCount += 3) and, if offsetArray
    // is set, store offset in the u16 array.
    void CheckAddPolygon(const ALVectorUM& a, const ALVectorUM& b,
                         const ALVectorUM& c, void* pred, int32_t offset) {
        if (ALVectorImp_IsEquals(&a, &b) != 0) return;     // 0x2e7e82
        if (ALVectorImp_IsEquals(&b, &c) != 0) return;     // 0x2e7e8c
        if (ALVectorImp_IsEquals(&c, &a) != 0) return;     // 0x2e7e96
        if (pred != nullptr &&
            !ALMeshCollision_PredCall(pred, &a, &b, &c))   // 0x2e7ea0..ae
            return;
        uint32_t n = static_cast<uint32_t>(vertexCount);   // 0x2e7eb4
        if (offsetArray != nullptr) {                      // 0x2e7ebc
            static_cast<uint16_t*>(offsetArray)[n / 3] =
                static_cast<uint16_t>(offset);             // 0x2e7ec2/c6: strh @(n/3)*2
        }
        vertexList[n] = const_cast<ALVectorUM*>(&a);       // 0x2e7ecc
        vertexList[n + 1] = const_cast<ALVectorUM*>(&b);   // 0x2e7ed0
        vertexCount = static_cast<int32_t>(n + 3);         // 0x2e7ed4
        vertexList[n + 2] = const_cast<ALVectorUM*>(&c);   // 0x2e7ed8
    }

    // ── CheckAddCopyVertex @ 0x2e7f04 ───────────────────────────────────────
    // CheckAddCopyVertex(count, v): find an existing copy of v in vectorBase
    // (0x10 stride, *count entries) and return its pointer; else copy v into
    // vectorBase[*count], ++*count, and return the new pointer.
    void* CheckAddCopyVertex(uint32_t* count, const ALVectorUM& v) {
        uint32_t n = 0;
        if (*count != 0) {                                 // 0x2e7f08
            for (uint32_t i = 0; i < *count; ++i) {
                void* p = static_cast<char*>(vectorBase) + i * 0x10;
                if (ALVectorImp_IsEquals(static_cast<const ALVectorUM*>(p), &v) != 0) // 0x2e7f18
                    return p;                              // 0x2e7f1c
                n = *count;
            }
        }
        void* p = static_cast<char*>(vectorBase) + n * 0x10; // 0x2e7f28
        ALVectorImp_Assign(static_cast<ALVectorUM*>(p), &v);  // 0x2e7f30
        *count = n + 1;                                    // 0x2e7f38
        return p;                                          // 0x2e7f3c
    }

    // ── CheckAddCopyPolygon @ 0x2e7f5c ─────────────────────────────────────
    // CheckAddCopyPolygon(count, mat, a, b, c, pred, offset): transform the
    // 3 verts by mat (the 12-float 3x4 matrix); skip a degenerate transformed
    // triangle (any two equal) and a rejected predicate (the predicate gets
    // the TRANSFORMED verts); else store offset in the u16 array at n/3,
    // ++vertexCount, then dedup-append the 3 transformed verts via
    // CheckAddCopyVertex (each into vectorBase if new) — vertexCount += 3.
    void CheckAddCopyPolygon(uint32_t* count, const void* mat,
                             const ALVectorUM& a, const ALVectorUM& b,
                             const ALVectorUM& c, void* pred,
                             int32_t offset) {
        ALVectorUM a1, b1, c1;
        ALMatrixImp_TransformPoint(mat, &a, &a1);          // 0x2e7f6c..805c
        ALMatrixImp_TransformPoint(mat, &b, &b1);
        ALMatrixImp_TransformPoint(mat, &c, &c1);
        if (ALVectorImp_IsEquals(&a1, &b1) != 0) return;   // 0x2e8060
        if (ALVectorImp_IsEquals(&b1, &c1) != 0) return;   // 0x2e8070
        if (ALVectorImp_IsEquals(&c1, &a1) != 0) return;   // 0x2e807c
        if (pred != nullptr &&
            !ALMeshCollision_PredCall(pred, &a1, &b1, &c1)) // 0x2e8088..96
            return;
        uint32_t n = static_cast<uint32_t>(vertexCount);   // 0x2e80a2
        if (offsetArray != nullptr) {                      // 0x2e8098
            static_cast<uint16_t*>(offsetArray)[n / 3] =
                static_cast<uint16_t>(offset);             // 0x2e80b8: strh
        }
        vertexCount++;                                     // 0x2e80c2
        vertexList[n] = CheckAddCopyVertex(count, a1);     // 0x2e80c6..0x2e80f8
        vertexCount++;                                     // 0x2e8100
        vertexList[static_cast<uint32_t>(vertexCount) - 1] =
            CheckAddCopyVertex(count, b1);                 // 0x2e8108..0x2e8136
        vertexCount++;                                     // 0x2e813e
        vertexList[static_cast<uint32_t>(vertexCount) - 1] =
            CheckAddCopyVertex(count, c1);                 // 0x2e8146..0x2e816e
    }

    // ── AddVertexList @ 0x2e81dc ────────────────────────────────────────────
    // AddVertexList(block, pred, offset): triangulate the mesh block and
    // CheckAddPolygon each triangle. mode = block->vtable[12]():
    //   if (mode == 0):  // triangle list
    //     vcount = block->vtable[44](block, 0);
    //     for (i < (vcount/3)*3; i += 3):
    //       CheckAddPolygon(getVert(i), getVert(i+1), getVert(i+2), pred, offset);
    //   else:            // polygon list (fan triangulation)
    //     polyCount = block->vtable[45](block);
    //     for (p < polyCount):
    //       polyVerts = block->vtable[44](block, p);
    //       if (polyVerts != 2) for (i = 1; i < polyVerts-2; i++):
    //         CheckAddPolygon(..., pred, offset);
    void AddVertexList(void* block, void* pred, int32_t offset) {
        int32_t mode = ALMeshBlock_Type(block);            // 0x2e81e2: vtable[12]
        if (mode == 0) {                                   // 0x2e81e8
            uint32_t vcount = ALMeshBlock_VertexCount0(block); // 0x2e81ec: vtable[44]
            uint32_t triN = vcount / 3;
            if (triN != 0) {                               // 0x2e81f4
                for (uint32_t i = 0; i != triN * 3; i += 3) { // 0x2e8200
                    ALVectorUM va, vb, vc;
                    ALMeshBlock_GetVertex(block, 0,     i,     &va); // vtable[46]+[23]
                    ALMeshBlock_GetVertex(block, 0,     i + 1, &vb);
                    ALMeshBlock_GetVertex(block, 0,     i + 2, &vc);
                    CheckAddPolygon(va, vb, vc, pred, offset); // 0x2e8270
                }
            }
        } else {                                           // 0x2e8274
            int32_t polyCount = ALMeshBlock_PolygonCount(block); // 0x2e8278: vtable[45]
            if (polyCount != 0) {                          // 0x2e8280
                for (int32_t p = 0; p != polyCount; ++p) { // 0x2e828c
                    int32_t polyVerts = ALMeshBlock_VertexCountP(block, p); // vtable[44]
                    // 0x2e8294: only polyVerts == 2 is skipped; for
                    // polyVerts < 2 the original would emit one triangle with
                    // out-of-range vertex indices (the fan loop below is
                    // naturally empty there).
                    if (polyVerts != 2) {                  // 0x2e8294
                        for (int32_t i = 1; i <= polyVerts - 2; ++i) { // 0x2e82a0
                            ALVectorUM va, vb, vc;
                            if ((i - 1) & 1) {             // 0x2e82b4: even/odd swap
                                ALMeshBlock_GetVertex(block, p, i - 1, &va);
                                ALMeshBlock_GetVertex(block, p, i + 1, &vb);
                                ALMeshBlock_GetVertex(block, p, i,     &vc);
                            } else {
                                ALMeshBlock_GetVertex(block, p, i - 1, &va);
                                ALMeshBlock_GetVertex(block, p, i,     &vb);
                                ALMeshBlock_GetVertex(block, p, i + 1, &vc);
                            }
                            CheckAddPolygon(va, vb, vc, pred, offset); // 0x2e8310
                        }
                    }
                }
            }
        }
    }

    // ── AddOffsetVertexList @ 0x2e83ac ─────────────────────────────────────
    // AddOffsetVertexList(count, mat, block, pred, offset): the
    // AddVertexList triangulation, but each triangle goes through
    // CheckAddCopyPolygon (the mat transform + the vectorBase dedup); the
    // even/odd vertex order swap is the same as AddVertexList's.
    void AddOffsetVertexList(uint32_t* count, const void* mat,
                             void* block, void* pred, int32_t offset) {
        int32_t mode = ALMeshBlock_Type(block);            // 0x2e83c0: vtable[12]
        if (mode == 0) {                                   // 0x2e83c8
            uint32_t vcount = ALMeshBlock_VertexCount0(block); // 0x2e83d2
            uint32_t triN = vcount / 3;                    // 0x2e83d4-e0
            if (triN != 0) {                               // 0x2e83e4
                for (uint32_t i = 0; i != triN * 3; i += 3) { // 0x2e83ea
                    ALVectorUM va, vb, vc;
                    ALMeshBlock_GetVertex(block, 0,     i,     &va); // vtable[46]+[23]
                    ALMeshBlock_GetVertex(block, 0,     i + 1, &vb);
                    ALMeshBlock_GetVertex(block, 0,     i + 2, &vc);
                    CheckAddCopyPolygon(count, mat, va, vb, vc, pred, offset); // 0x2e845a
                }
            }
        } else {                                           // 0x2e8468
            int32_t polyCount = ALMeshBlock_PolygonCount(block); // 0x2e846c: vtable[45]
            for (int32_t p = 0; p < polyCount; ++p) {      // 0x2e8574..7c
                int32_t polyVerts = ALMeshBlock_VertexCountP(block, p); // 0x2e8482
                if (polyVerts != 2) {                      // 0x2e8484
                    for (int32_t i = 1; i <= polyVerts - 2; ++i) { // 0x2e850a
                        ALVectorUM va, vb, vc;
                        if ((i - 1) & 1) {                 // 0x2e8512: odd (i-1)
                            ALMeshBlock_GetVertex(block, p, i - 1, &va);
                            ALMeshBlock_GetVertex(block, p, i + 1, &vb);
                            ALMeshBlock_GetVertex(block, p, i,     &vc);
                        } else {
                            ALMeshBlock_GetVertex(block, p, i - 1, &va);
                            ALMeshBlock_GetVertex(block, p, i,     &vb);
                            ALMeshBlock_GetVertex(block, p, i + 1, &vc);
                        }
                        CheckAddCopyPolygon(count, mat, va, vb, vc, pred, offset); // 0x2e8506
                    }
                }
            }
        }
    }

    // ── AddLastHitPolygon @ 0x2e7e0c ────────────────────────────────────────
    // AddLastHitPolygon(tri): if a draw target exists (this->+0x24) and the
    // draw object's (drawPrim->+0x70) int16 @+0x10 is < 0, and the triangle
    // differs from the PREVIOUS ring slot ((ringIndex+3)&3), assign it into
    // the ring slot lastHit[ringIndex], stamp lastHitFrame[ringIndex] =
    // UpdateFrame, advance ringIndex = (ringIndex+1)&3, then tail-call
    // vtable[63] (the base's draw-refresh virtual; not overridden here).
    void AddLastHitPolygon(const ALTriangleUM& tri) {
        if (drawPrim == nullptr) return;                   // 0x2e7e0c/12
        void* pd = ALPrim3D_DrawOf(drawPrim);              // 0x2e7e14: +0x70
        if (static_cast<int16_t>(
                reinterpret_cast<const uint16_t*>(pd)[0x10 / 2]) >= 0) return; // 0x2e7e16-1a
        if (ALTriangle_IsEquals(&lastHit[(ringIndex + 3u) & 3u], &tri) != 0)
            return;                                       // 0x2e7e1c-38: prev slot
        ALTriangle_Assign(&lastHit[ringIndex], &tri);      // 0x2e7e3c/4c
        lastHitFrame[ringIndex] = g_ALSystem_UpdateFrame(); // 0x2e7e5e/6e: +0x150
        ringIndex = (ringIndex + 1u) & 3u;                 // 0x2e7e66/72
        ALMeshCollision_BaseVirtual63(this);               // 0x2e7e7a: tail vtable[63]
    }

    // ── CheckHit* (the hit tests) ───────────────────────────────────────────
    // CheckHitSphere/3DLine/Box/Capsule(other) — each:
    //   if (vertexList == 0) return 0;                    (0x2e1332/0x2e2752/
    //                                                       0x2e313a/0x2e657a)
    //   if (gridCells == 0) return 0;
    //   if (invFrame != UpdateFrame) {                    (invFrame @0x1f4)
    //     invMatrix = ALMatrixImp::Inv(invMatrix, transformMatrix); // 0x28897c
    //     invFrame = UpdateFrame; }
    //   <the heavy SSE grid traversal, incl. other->byte2a's matrix
    //    pre-multiply>; return the hit result (0 = no hit).
    // The heavy traversal is 800-1190 instructions in the original; it is
    // modelled as a seam (UNCERTAINTY - not byte-verified).
    // NOTE: the original's CheckHitSphere takes (other, mesh) — the mesh
    // (this) is the SECOND argument; the other three take (mesh, other).
    uint32_t CheckHitSphere(void* other) {                 // @ 0x2e122c
        if (vertexList == nullptr) return 0;               // 0x2e122c/40
        if (gridCells == nullptr) return 0;                // 0x2e1242/48
        if (invFrame != g_ALSystem_UpdateFrame()) {        // 0x2e124e/5a
            ALMatrixImp_Inv(invMatrix, transformMatrix);   // 0x2e125c/68
            invFrame = g_ALSystem_UpdateFrame();           // 0x2e126c/72
        }
        return ALMeshCollision_HitSphere(this, other);     // 0x2e1276..
    }
    uint32_t CheckHit3DLine(void* other) {                 // @ 0x2e24ec
        if (vertexList == nullptr) return 0;               // 0x2e24ec/fe
        if (gridCells == nullptr) return 0;                // 0x2e2502/08
        if (invFrame != g_ALSystem_UpdateFrame()) {        // 0x2e2510/20
            ALMatrixImp_Inv(invMatrix, transformMatrix);   // 0x2e2522/2a
            invFrame = g_ALSystem_UpdateFrame();           // 0x2e252e/30
        }
        return ALMeshCollision_Hit3DLine(this, other);     // 0x2e2534..
    }
    uint32_t CheckHitBox(void* other) {                    // @ 0x2e2d30
        if (vertexList == nullptr) return 0;               // 0x2e2d30/3a
        if (gridCells == nullptr) return 0;                // 0x2e2d44/4a
        if (invFrame != g_ALSystem_UpdateFrame()) {
            ALMatrixImp_Inv(invMatrix, transformMatrix);
            invFrame = g_ALSystem_UpdateFrame();
        }
        return ALMeshCollision_HitBox(this, other);        // 0x2e2d54..
    }
    uint32_t CheckHitCapsule(void* other) {                // @ 0x2e6414
        if (vertexList == nullptr) return 0;               // 0x2e6414/1e
        if (gridCells == nullptr) return 0;                // 0x2e6430/36
        if (invFrame != g_ALSystem_UpdateFrame()) {
            ALMatrixImp_Inv(invMatrix, transformMatrix);
            invFrame = g_ALSystem_UpdateFrame();
        }
        return ALMeshCollision_HitCapsule(this, other);    // 0x2e643e..
    }

    // ── The rest (UNCERTAINTY - not fully decoded; declared for completeness) ─
    void CalcBlockCount();        // @ 0x2e8588
    void MakeGrid();              // @ 0x2e86dc
    void CalcMinMax();            // @ 0x2e9600
    void Entry();                 // @ 0x2e7cf0
    void* CreateMasterPropBind(); // @ 0x2e7c78
    void DrawAllCollision();      // @ 0x2ea000
    void SetDispAllCollision(int32_t a, int32_t b);  // @ 0x2ea548
};


}}}  // namespace dgf::gfx::al
