// al_mesh_collision_imp_test.cpp — the byte-exact lock for ALMeshCollisionImp
// (src/graphics/al_mesh_collision_imp.h): the vtable (slots 0-5 of the
// original's derived @0x462970), the D1 destructor field frees (+ the
// base-flag gate), the CreateSame alloc/ctor/bind chain, the
// DoCreateDrawCollision prim/group paths, the RefreshDrawCollision 6-vertex
// ring draw, the GetShapeID 0x4853454D constant, the
// CheckAddPolygon/CheckAddCopyVertex/CheckAddCopyPolygon degenerate+dedup
// guards, the AddVertexList/AddOffsetVertexList triangulation (incl. the
// even/odd swap), the AddLastHitPolygon ring advance, the CheckHit* early
// returns + the invMatrix frame cache, the Ctor1/2/3/4 field-init, and the
// Load/Save byte layout.
//
// The seams are the recording fixtures (the port is unbound in the live host
// for now). The name-based factories (ALStream_CreateTry(name, id) /
// ALStream_CreateWriteTry(name, mode)) are the PRODUCTION free bodies
// (al_stream_imp.h, delegating to the verified 0x267fb0 / 0x268138 class
// bodies); this test supplies the context + the manager-vtable call seams
// those bodies drive.

#include "../src/graphics/al_mesh_collision_imp.h"
#include "../src/graphics/al_stream_imp.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <initializer_list>
#include <stdexcept>

using namespace dgf::gfx;
using namespace dgf::gfx::al;

namespace {

// ── The fixture state (the seams record here) ──────────────────────────────

struct Stream {
    const uint8_t* rb = nullptr;  // the read source
    size_t rpos = 0;              // the read position (Virtual22)
    size_t rsize = 0;             // the read size (Virtual19)
    uint8_t* wb = nullptr;        // the write sink
    size_t wpos = 0;
    size_t wcap = 0;
    int v21 = 0; uint32_t v21mode = 0;
    int v19 = 0, v22 = 0, v4 = 0;
    // the name-based factory recording (the production free bodies in
    // al_stream_imp.h delegate to the verified class bodies; these record
    // the context callbacks + the manager-vtable calls they drive)
    int archiveOpenCalls = 0; const char* archiveOpenName = nullptr;
    int openFileCalls = 0; uint32_t openFileLastBit = 0;
    int resultInitCalls = 0; const char* resultInitName = nullptr;
    int createWriteCalls = 0;
    uint32_t writeLiteral1 = 0; uint32_t writeFlag = 0;
    int writeResultCalls = 0; void* writeResult = nullptr;
};

struct Fixture {
    // the frees (in call order; the D1's sequence is locked)
    int freeC = 0, freeAC = 0, freeGC = 0;
    void* freeSeq[12] = {0}; int freeSeqN = 0;
    void* lastFreeG = nullptr;
    // the base seams
    int baseCtorC = 0; uint32_t baseCtorId = 0;
    const void* baseCtorZV = nullptr; void* baseCtorPB = nullptr;
    int baseD1C = 0;
    int16_t flag28 = 0; void* base8c = nullptr;
    int reduceC = 0; void* reduceP = nullptr; uint32_t reduceSz = 0;
    // the allocs (in call order)
    int allocC = 0; size_t allocSz = 0; uint32_t allocLn = 0;
    uint32_t allocLnSeq[8] = {0}; int allocLnN = 0;
    int heapC = 0; uint32_t heapSz = 0;
    uint32_t heapSzSeq[8] = {0}; int heapSzN = 0;
    // the mesh-block fixture
    struct {
        int32_t mode = 0;
        uint32_t vcount0 = 0;
        int32_t polyCount = 0;
        int32_t polyVerts[8] = {0};
        uint8_t map[8][8] = {{0}};
        ALVectorUM verts[24];
    } mesh;
    // the draw fixtures
    void* fakePrimDraw = nullptr;
    void* nextVtx = nullptr;
    int primC = 0; uint32_t primN = 0; bool primF = true;
    int pV4 = 0, pV79 = 0, pV80 = 0, pV107 = 0, pV110 = 0;
    void* pV107color = nullptr; void* pV79parent = nullptr;
    int postureC = 0;
    int groupAllocC = 0; size_t groupAllocSz = 0; uint32_t groupAllocLn = 0;
    void* groupAllocR = nullptr;
    int groupConsC = 0; void* groupConsFn = nullptr;
    int gV72 = 0, gV127 = 0; uint32_t gV127f = 0; void* gV72child = nullptr;
    int dV29 = 0, dV30 = 0, dV31 = 0; uint32_t dV30mode = 0;
    int extC = 0; uint32_t extN = 0;
    int vtx9C = 0;
    float ptHist[24][3] = {{0}};
    const void* g1 = nullptr, *g2 = nullptr, *g3 = nullptr, *g4 = nullptr,
               *g5 = nullptr;
    // the frame
    int32_t frame = 0;
    // the matrix seams
    int invC = 0; float* invDst = nullptr; const void* invSrc = nullptr;
    int xfC = 0;
    // the base virtual + the UNCERTAINTY seams
    int bV63C = 0;
    int cbC = 0, mgC = 0, daC = 0;
    // the hit seams
    int hitSC = 0, hitLC = 0, hitBC = 0, hitCC = 0;
    void* hitSelf = nullptr; void* hitOther = nullptr;
    uint32_t hitRet = 0;
    // the node / propbind seams
    int nodeInitC = 0;
    int nodeV99C = 0; void* nodeV99N = nullptr; void* nodeV99I = nullptr;
    int propBindC = 0;
    // the streams
    Stream in, out;
    uint8_t inbuf[512];
    uint8_t outbuf[512];
    // the zero vector + the unit matrix
    ALVectorUM zeroVec;
    float unitMat[12];
};
Fixture F;

// The predicate recorder (the CheckAdd* custom triangle callback).
struct PredRec {
    int calls = 0;
    ALVectorUM v[64];  // 3 per call
};
PredRec g_pred;
bool (*g_predFn)(const ALVectorUM*, const ALVectorUM*, const ALVectorUM*) =
    nullptr;

static bool predRecFn(const ALVectorUM* a, const ALVectorUM* b,
                      const ALVectorUM* c) {
    g_pred.v[g_pred.calls * 3 + 0] = *a;
    g_pred.v[g_pred.calls * 3 + 1] = *b;
    g_pred.v[g_pred.calls * 3 + 2] = *c;
    ++g_pred.calls;
    return true;
}

static void resetSeams() {
    F = Fixture{};
    g_pred = PredRec{};
    g_predFn = predRecFn;  // the default: record + accept
    F.in.rb = F.inbuf;
    std::memset(F.unitMat, 0, sizeof F.unitMat);
    F.unitMat[0] = F.unitMat[5] = F.unitMat[10] = 1.0f;
}

// The vptr read (memcpy, C++17 — no std::bit_cast).
static const void* vptrOf(const ALMeshCollisionImp& o) {
    const void* p;
    std::memcpy(&p, &o, sizeof p);
    return p;
}

static void check(bool b, const char* what) {
    if (!b) throw std::runtime_error(what);
}

static ALVectorUM V(float x, float y, float z) {
    ALVectorUM v{};
    v.v[0] = x; v.v[1] = y; v.v[2] = z; v.v[3] = 1.0f;
    return v;
}

static ALTriangleUM T(const ALVectorUM& a, const ALVectorUM& b,
                      const ALVectorUM& c) {
    ALTriangleUM t{};
    t.a = a; t.b = b; t.c = c;
    return t;
}

static bool veq(const ALVectorUM& a, const ALVectorUM& b) {
    return std::memcmp(&a, &b, sizeof a) == 0;
}

static bool teq(const ALTriangleUM& a, const ALTriangleUM& b) {
    return std::memcmp(&a, &b, sizeof a) == 0;
}

// The stream-buffer builders (little-endian, the original's ARM host).
static void putu32(uint8_t*& p, uint32_t w) { std::memcpy(p, &w, 4); p += 4; }
static void putf32(uint8_t*& p, float f) {
    uint32_t w;
    std::memcpy(&w, &f, 4);
    putu32(p, w);
}

}  // namespace

// The seam fixtures live in dgf::gfx::al (matching the header's seam
// declarations; the host binds the real ones in al_seams_host.h later).
namespace dgf {
namespace gfx {
namespace al {

inline void ALMeshCollision_Free(void* p) {
    ++F.freeC;
    if (F.freeSeqN < 12) F.freeSeq[F.freeSeqN++] = p;
}
inline void ALMeshCollision_FreeArray(void* p) {
    ++F.freeAC;
    if (F.freeSeqN < 12) F.freeSeq[F.freeSeqN++] = p;
}
inline void ALMeshCollision_FreeGuarded(void* p) {
    ++F.freeGC;
    F.lastFreeG = p;
}
inline void ALMeshCollision_BaseCtor(ALMeshCollisionImp* self, uint32_t id,
                                     const ALVectorUM* zeroVec,
                                     void* propBind) {
    (void)self;
    ++F.baseCtorC;
    F.baseCtorId = id;
    F.baseCtorZV = zeroVec;
    F.baseCtorPB = propBind;
}
inline void ALMeshCollision_BaseD1(ALMeshCollisionImp* self) {
    (void)self;
    ++F.baseD1C;
}
inline int16_t ALMeshCollision_BaseFlag28(const ALMeshCollisionImp* self) {
    (void)self;
    return F.flag28;
}
inline void* ALMeshCollision_Base8c(const ALMeshCollisionImp* self) {
    (void)self;
    return F.base8c;
}
inline void ALPlane_Ctor(ALPlane* p) { std::memset(p, 0, sizeof *p); }
inline const ALVectorUM* ALVectorUM_Zero() { return &F.zeroVec; }
inline const void* ALMatrixUM_UnitMatrix() { return F.unitMat; }
inline void* ALHeap_Alloc(uint32_t size) {
    ++F.heapC;
    F.heapSz = size;
    if (F.heapSzN < 8) F.heapSzSeq[F.heapSzN++] = size;
    return std::calloc(1, size ? size : 1);
}
inline void ALHeap_ReduceMemory(void* p, uint32_t size) {
    ++F.reduceC;
    F.reduceP = p;
    F.reduceSz = size;
}
inline void* ALMeshCollision_Alloc(size_t size, uint32_t line) {
    ++F.allocC;
    F.allocSz = size;
    F.allocLn = line;
    if (F.allocLnN < 8) F.allocLnSeq[F.allocLnN++] = line;
    return std::calloc(1, size ? size : 1);
}
inline uint32_t ALMeshCollision_OverflowGuard(uint32_t size) {
    return size < 0xfffffffu ? size : 0xfffffffu;
}
inline uint32_t ALMeshCollision_Magic2n3(uint32_t n) {
    // floor(2n/3): the original's 0xAAAAAAAB magic multiply-high.
    return static_cast<uint32_t>(
        (static_cast<uint64_t>(n) * 0xAAAAAAABull) >> 32);
}
inline uint32_t ALMeshCollision_Bswap32(uint32_t w) {
    return __builtin_bswap32(w);
}
inline int32_t ALVectorImp_IsEquals(const ALVectorUM* a, const ALVectorUM* b) {
    const int32_t r = (a->v[0] == b->v[0] && a->v[1] == b->v[1] &&
                       a->v[2] == b->v[2])
                          ? 1
                          : 0;
    return r;
}
inline void ALVectorImp_Assign(ALVectorUM* dst, const ALVectorUM* src) {
    *dst = *src;
}
inline bool ALMeshCollision_PredCall(void* pred, const ALVectorUM* a,
                                     const ALVectorUM* b, const ALVectorUM* c) {
    (void)pred;
    return g_predFn ? g_predFn(a, b, c) : true;
}
inline int32_t ALTriangle_IsEquals(const ALTriangleUM* a, const ALTriangleUM* b) {
    return std::memcmp(a, b, sizeof *a) == 0 ? 1 : 0;
}
inline void ALTriangle_Assign(ALTriangleUM* dst, const ALTriangleUM* src) {
    *dst = *src;
}
inline int32_t& g_ALSystem_UpdateFrame() { return F.frame; }
inline void ALStream_Virtual21(void* s, uint32_t mode) {
    Stream* st = static_cast<Stream*>(s);
    ++st->v21;
    st->v21mode = mode;
}
inline uint32_t ALStream_ReadU32(void* s) {
    Stream* st = static_cast<Stream*>(s);
    uint32_t w;
    std::memcpy(&w, st->rb + st->rpos, 4);
    st->rpos += 4;
    return w;
}
inline int32_t ALStream_Read(void* s, void* dst, uint32_t size) {
    Stream* st = static_cast<Stream*>(s);
    std::memcpy(dst, st->rb + st->rpos, size);
    st->rpos += size;
    return static_cast<int32_t>(size);  // the read count
}
inline int32_t ALStream_Virtual19(void* s) {
    Stream* st = static_cast<Stream*>(s);
    ++st->v19;
    return static_cast<int32_t>(st->rsize);
}
inline int32_t ALStream_Virtual22(void* s) {
    Stream* st = static_cast<Stream*>(s);
    ++st->v22;
    return static_cast<int32_t>(st->rpos);
}
inline void ALStream_Write(void* s, const void* src, uint32_t size) {
    Stream* st = static_cast<Stream*>(s);
    std::memcpy(st->wb + st->wpos, src, size);
    st->wpos += size;
}
inline void ALStream_WriteVector(void* s, const void* v, bool endian) {
    Stream* st = static_cast<Stream*>(s);
    const uint32_t* f = static_cast<const uint32_t*>(v);
    for (int i = 0; i < 4; ++i) {
        uint32_t w = f[i];
        if (endian) w = __builtin_bswap32(w);
        std::memcpy(st->wb + st->wpos, &w, 4);
        st->wpos += 4;
    }
}
// ── The name-based factory seams (the production free bodies in
//    al_stream_imp.h delegate to the verified class bodies; the test
//    supplies the context + the manager-vtable call seams) ──
// 0x267fb0 (ALStream_CreateTry2): the direct OpenFile first step + the
// flag loop. archiveOpenFile records the name + returns null (the flag
// loop path); openFile succeeds only at bit 0 — with globalFlag 0xffff,
// 16 attempts iff the Ctor4 id (the attr) is 0xffffffff (-1).
static char g_factoryTag;
static void* factoryArchiveOpen(const char* name, void* a2, uint32_t a3,
                                uint32_t a4) {
    (void)a2;
    (void)a3;
    (void)a4;
    ++F.in.archiveOpenCalls;
    F.in.archiveOpenName = name;
    return nullptr;
}
static void* factoryOpenFile(void* archive, const char* name, int32_t zero,
                             uint32_t attemptedBit) {
    (void)archive;
    (void)name;
    (void)zero;
    ++F.in.openFileCalls;
    F.in.openFileLastBit = attemptedBit;
    return (attemptedBit == 1) ? &F.in : nullptr;
}
static void* factoryResultInit(void* result, const char* name) {
    ++F.in.resultInitCalls;
    F.in.resultInitName = name;
    return result;
}
const ALStream_DirectTryContext* ALStream_DirectTryGetContext() {
    static ALStream_DirectTryContext ctx = {};
    ctx.archiveOpenFile = factoryArchiveOpen;
    ctx.openFile = factoryOpenFile;
    ctx.resultInit = factoryResultInit;
    ctx.globalObj = &g_factoryTag;
    ctx.globalFlag = 0xffff;
    return &ctx;
}
// 0x268138 (ALStreamImp::CreateWriteTry): the global object's vtable[2]
// (recorded literal1 == 1, flag == the Save mode 2) + the result's
// vtable[0x19] call.
void* ALStream_CreateTryGlobalObject() { return &g_factoryTag; }
void* ALStream_CreateWriteTryGlobalCall(void* /*globalObj*/, void* stream,
                                        uint32_t literal1, uint32_t flag) {
    (void)stream;
    ++F.out.createWriteCalls;
    F.out.writeLiteral1 = literal1;
    F.out.writeFlag = flag;
    F.out.wb = F.outbuf;
    F.out.wcap = sizeof F.outbuf;
    F.out.wpos = 0;
    return &F.out;
}
void ALStream_CreateWriteTryResultCall(void* result, void* /*stream*/) {
    ++F.out.writeResultCalls;
    F.out.writeResult = result;
}
// ALStream_ALCalcHash (0x245e90) — the alias-table hash (the production
// ALStream_CreateTry2 body emits the table lookup, which calls it; the
// fixture arena has no table — tableArena null — so the value is
// unconstrained; same recording hash as al_stream_imp_test).
uint32_t ALStream_ALCalcHash(const uint8_t* data, size_t n) {
    uint32_t h = 0;
    for (size_t i = 0; i < n; i++) h = h * 31 + data[i];
    return h;
}
inline void* ALStream_Lookup(void* arg, int32_t id) {
    (void)id;
    return arg;
}
inline void ALStream_Virtual4(void* s) {
    ++static_cast<Stream*>(s)->v4;
}
inline int32_t ALMeshBlock_Type(void* b) {
    (void)b;
    return F.mesh.mode;
}
inline uint32_t ALMeshBlock_VertexCount0(void* b) {
    (void)b;
    return F.mesh.vcount0;
}
inline int32_t ALMeshBlock_PolygonCount(void* b) {
    (void)b;
    return F.mesh.polyCount;
}
inline int32_t ALMeshBlock_VertexCountP(void* b, int32_t p) {
    (void)b;
    return F.mesh.polyVerts[p];
}
inline void ALMeshBlock_GetVertex(void* b, uint32_t p, uint32_t i,
                                  ALVectorUM* out) {
    // The original's arg order is (block, polyIndex, vertexIndex) — the
    // disassembly's calls are (mesh, 0, idx) in mode 0 and (mesh, p, idx)
    // in mode 1.
    (void)b;
    *out = (p == 0) ? F.mesh.verts[i] : F.mesh.verts[F.mesh.map[p][i]];
}
inline int32_t ALMeshBlock_TotalVertexCount(void* m) {
    if (m == nullptr) return 0;
    if (F.mesh.mode == 0) return static_cast<int32_t>(F.mesh.vcount0);
    int32_t t = 0;
    for (int i = 0; i < F.mesh.polyCount; ++i) t += F.mesh.polyVerts[i];
    return t;
}
inline uint32_t ALMeshBlock_BlockCount(void* m) {
    return m == nullptr ? 0 : 1;
}
inline void* ALMeshBlock_GetBlock(void* m, uint32_t i) {
    (void)i;
    return m;
}
inline void ALMeshCollision_NodeImpInit(ALMeshCollisionImp* self, void* node,
                                        void* pred, bool all, bool makeGrid) {
    (void)self;
    (void)node;
    (void)pred;
    (void)all;
    (void)makeGrid;
    ++F.nodeInitC;
}
inline void ALNode_ImpVirtual99(void* node, void* imp) {
    ++F.nodeV99C;
    F.nodeV99N = node;
    F.nodeV99I = imp;
}
inline void* ALPrim3DImp_Create(uint32_t count, bool flag) {
    ++F.primC;
    F.primN = count;
    F.primF = flag;
    return std::calloc(1, 0x100);
}
inline void ALPrim3D_Virtual4(void* prim) {
    (void)prim;
    ++F.pV4;
}
inline void ALPrim3D_Virtual79(void* prim, void* parent) {
    (void)prim;
    ++F.pV79;
    F.pV79parent = parent;
}
inline void ALPrim3D_Virtual80(void* prim, uint32_t flag) {
    (void)prim;
    (void)flag;
    ++F.pV80;
}
inline void ALPrim3D_Virtual107(void* prim, const void* color) {
    (void)prim;
    ++F.pV107;
    F.pV107color = const_cast<void*>(color);
}
inline void ALPrim3D_Virtual110(void* prim, uint32_t arg) {
    (void)prim;
    (void)arg;
    ++F.pV110;
}
inline void* ALPrim3D_DrawOf(void* prim) {
    (void)prim;
    return F.fakePrimDraw;
}
static char g_posture;
inline void* ALPosture_Create() {
    ++F.postureC;
    return &g_posture;
}
inline void* ALGroupNodeImp_Alloc(size_t size, uint32_t line) {
    ++F.groupAllocC;
    F.groupAllocSz = size;
    F.groupAllocLn = line;
    F.groupAllocR = std::calloc(1, size ? size : 1);
    return F.groupAllocR;
}
inline void ALGroupNodeImp_Construct(void* g, void* createFn, void* posture,
                                     void* propBind) {
    (void)g;
    (void)posture;
    (void)propBind;
    ++F.groupConsC;
    F.groupConsFn = createFn;
}
static char g_gnpb;
inline void* ALGroupNodeImp_GroupNodePropBind() { return &g_gnpb; }
inline void ALGroupNode_Virtual72(void* g, void* child) {
    (void)g;
    ++F.gV72;
    F.gV72child = child;
}
inline void ALGroupNode_Virtual127(void* g, uint32_t flag) {
    (void)g;
    ++F.gV127;
    F.gV127f = flag;
}
inline void ALPrim3DDraw_Virtual29(void* pd) {
    (void)pd;
    ++F.dV29;
}
inline void ALPrim3DDraw_Virtual30(void* pd, uint32_t mode) {
    (void)pd;
    ++F.dV30;
    F.dV30mode = mode;
}
inline void ALPrim3DDraw_Virtual31(void* pd) {
    (void)pd;
    ++F.dV31;
}
inline void ALPrim3DDraw_ExtendVList(void* pd, uint32_t count) {
    (void)pd;
    ++F.extC;
    F.extN = count;
}
inline void* ALPrim3DDraw_NextVertex(void* pd) {
    (void)pd;
    return F.nextVtx;
}
inline void ALVertexDraw_Virtual9(void* vtx, const float* pt, const void* a1,
                                  const void* a2, const void* a3,
                                  const void* a4, const void* a5) {
    (void)vtx;
    if (F.vtx9C < 24) std::memcpy(F.ptHist[F.vtx9C], pt, 12);
    ++F.vtx9C;
    F.g1 = a1; F.g2 = a2; F.g3 = a3; F.g4 = a4; F.g5 = a5;
}
static float g_733608[3] = {0.0f, 0.0f, 0.0f};
static float g_733638[3] = {0.0f, 0.0f, 0.0f};
inline const float* ALGlobal_Vector733608() { return g_733608; }
inline const float* ALGlobal_Vector733638() { return g_733638; }
static void* g_meshPropBind = nullptr;
inline void*& g_ALMeshCollision_MeshPropBind() { return g_meshPropBind; }
inline void ALPropBindBind_MeshPropBind() {
    ++F.propBindC;
    g_meshPropBind = &g_gnpb;
}
inline void ALMatrixImp_Inv(float* dst, const void* src) {
    ++F.invC;
    F.invDst = dst;
    F.invSrc = src;
    std::memset(dst, 0, 48);
}
inline void ALMatrixImp_TransformPoint(const void* mat, const ALVectorUM* src,
                                       ALVectorUM* dst) {
    ++F.xfC;
    const float* m = static_cast<const float*>(mat);
    dst->v[0] = m[0] * src->v[0] + m[1] * src->v[1] + m[2] * src->v[2] + m[3];
    dst->v[1] = m[4] * src->v[0] + m[5] * src->v[1] + m[6] * src->v[2] + m[7];
    dst->v[2] = m[8] * src->v[0] + m[9] * src->v[1] + m[10] * src->v[2] + m[11];
    dst->v[3] = 1.0f;
}
inline void ALMeshCollision_BaseVirtual63(ALMeshCollisionImp* self) {
    (void)self;
    ++F.bV63C;
}
inline uint32_t ALMeshCollision_HitSphere(ALMeshCollisionImp* self,
                                          void* other) {
    ++F.hitSC;
    F.hitSelf = self;
    F.hitOther = other;
    return F.hitRet;
}
inline uint32_t ALMeshCollision_Hit3DLine(ALMeshCollisionImp* self,
                                          void* other) {
    ++F.hitLC;
    F.hitSelf = self;
    F.hitOther = other;
    return F.hitRet;
}
inline uint32_t ALMeshCollision_HitBox(ALMeshCollisionImp* self, void* other) {
    ++F.hitBC;
    F.hitSelf = self;
    F.hitOther = other;
    return F.hitRet;
}
inline uint32_t ALMeshCollision_HitCapsule(ALMeshCollisionImp* self,
                                           void* other) {
    ++F.hitCC;
    F.hitSelf = self;
    F.hitOther = other;
    return F.hitRet;
}
inline void ALMeshCollision_CalcBlockCount(ALMeshCollisionImp* self) {
    (void)self;
    ++F.cbC;
}
inline void ALMeshCollision_MakeGrid(ALMeshCollisionImp* self) {
    (void)self;
    ++F.mgC;
}
inline void ALMeshCollision_DrawAllCollision(ALMeshCollisionImp* self) {
    (void)self;
    ++F.daC;
}

}}}  // namespace dgf::gfx::al

// ── 1. The vtable: the slot order of the original's @0x462970 ──────────────
// Slots are locked by BEHAVIOUR (this compiler encodes virtual pmf addresses
// as indices, not raw addresses, so address-compare is not portable):
//   [0] D1, [1] D0 (distinct; D0 = the deleting destructor, not called here
//   — the port's `delete` uses the compiler's real operator delete),
//   [2] CreateSame (the 0x234 alloc + the ctor1 + the node vtable[99] bind),
//   [3] DoCreateDrawCollision (the 0x60 prim + the refresh + the vtable[110]),
//   [4] RefreshDrawCollision (the 6-vertex ring draw),
//   [5] GetShapeID (0x4853454D).
static void test_vtable() {
    ALMeshCollisionImp o{};
    const void* vptr = vptrOf(o);
    const void* const* vt = reinterpret_cast<const void* const*>(vptr);
    for (int i = 0; i < 6; ++i)
        check(vt[i] != nullptr, "vtable: slot empty");
    check(vt[0] != vt[1], "vtable: D1 and D0 must be distinct");
    for (int i = 2; i < 6; ++i)
        check(vt[i] != vt[0] && vt[i] != vt[1], "vtable: duplicate slot");

    // Slot 5 (GetShapeID, original slot 68, 0x2ebd08).
    const uint32_t sid = reinterpret_cast<uint32_t (*)(const ALMeshCollisionImp*)>(
                             const_cast<void*>(vt[5]))(&o);
    check(sid == 0x4853454D, "vtable: slot 5 must return 0x4853454D");

    // Slot 2 (CreateSame, original slot 56, 0x2e9098).
    resetSeams();
    static int g_node;
    void* p = reinterpret_cast<void* (*)(const ALMeshCollisionImp*, void*)>(
                  const_cast<void*>(vt[2]))(&o, &g_node);
    check(p != nullptr, "vtable: slot 2 must return the new object");
    check(F.propBindC == 1, "vtable: slot 2 must lazy-init the MeshPropBind");
    check(F.allocC == 1 && F.allocSz == 0x234 && F.allocLn == 0xab0,
          "vtable: slot 2 must alloc 0x234 (line 0xab0) once");
    check(F.nodeV99C == 1 && F.nodeV99N == &g_node && F.nodeV99I == p,
          "vtable: slot 2 must bind (node, p) via vtable[99]");
    ALMeshCollisionImp* c = static_cast<ALMeshCollisionImp*>(p);
    check(c->header224 == 0x18, "vtable: slot 2 ctor header224");
    check(c->transformMatrix == ALMatrixUM_UnitMatrix(),
          "vtable: slot 2 ctor transformMatrix");
    check(c->vertexList == nullptr, "vtable: slot 2 ctor vertexList (null mesh)");
    check(F.baseCtorC == 1 && F.baseCtorId == 0 &&
              F.baseCtorPB == g_ALMeshCollision_MeshPropBind(),
          "vtable: slot 2 ctor base ctor args");

    // Slot 3 (DoCreateDrawCollision, original slot 60, 0x2ea418): the no-grid
    // path.
    resetSeams();
    F.fakePrimDraw = &g_posture;
    o.drawPrim = nullptr;
    o.byte231 = 0;
    reinterpret_cast<void (*)(ALMeshCollisionImp*, const void*)>(
        const_cast<void*>(vt[3]))(&o, &g_node);
    check(F.primC == 1 && F.primN == 0x60 && F.primF == false,
          "vtable: slot 3 must Create(0x60, false)");
    check(o.drawPrim != nullptr, "vtable: slot 3 must store the prim");
    check(F.dV29 == 1 && F.dV30 == 1 && F.dV30mode == 3 && F.dV31 == 1,
          "vtable: slot 3 must run the refresh (point mode 3)");
    check(F.pV110 == 1, "vtable: slot 3 must call prim->vtable[110](0)");

    // Slot 4 (RefreshDrawCollision, original slot 62, 0x2df008): 2 live
    // triangles (the ring frames 100/100, the stale 30, the zero 0).
    resetSeams();
    ALMeshCollisionImp o2{};
    o2.drawPrim = &g_posture;
    F.fakePrimDraw = &g_posture;
    F.nextVtx = &g_posture;
    o2.lastHit[0] = T(V(1, 0, 0), V(0, 1, 0), V(0, 0, 1));
    o2.lastHit[1] = T(V(1, 1, 0), V(1, 0, 1), V(0, 1, 1));
    o2.lastHitFrame[0] = 100;
    o2.lastHitFrame[1] = 100;
    o2.lastHitFrame[2] = 0;
    o2.lastHitFrame[3] = 30;  // 100-30 = 70 > 0x3b: stale
    F.frame = 100;
    reinterpret_cast<void (*)(ALMeshCollisionImp*)>(
        const_cast<void*>(vt[4]))(&o2);
    check(F.extC == 12 && F.vtx9C == 12,
          "vtable: slot 4 must draw 2 x 6 vertices");
    check(F.dV29 == 1 && F.dV30 == 1 && F.dV30mode == 3 && F.dV31 == 1,
          "vtable: slot 4 point mode 3 + vtable[31]");
    // The a,b,b,c,c,a order of the 6 verts of each triangle.
    static const float k_want[36] = {
        // tri 0: a,b,b,c,c,a
        1, 0, 0,  0, 1, 0,  0, 1, 0,  0, 0, 1,  0, 0, 1,  1, 0, 0,
        // tri 1: a,b,b,c,c,a
        1, 1, 0,  1, 0, 1,  1, 0, 1,  0, 1, 1,  0, 1, 1,  1, 1, 0};
    for (int i = 0; i < 36; ++i)
        check(F.ptHist[i / 3][i % 3] == k_want[i],
              "vtable: slot 4 vertex order");
    check(F.g1 == ALGlobal_Vector733608() && F.g2 == ALGlobal_Vector733638() &&
              F.g3 == ALGlobal_Vector733638() && F.g4 == ALGlobal_Vector733638() &&
              F.g5 == ALGlobal_Vector733638(),
          "vtable: slot 4 vertex draw globals");
}

// ── 2. The D1 destructor: the field frees + the base-flag gate ─────────────
static void test_destructor() {
    resetSeams();
    static void* s1; static void* s2; static int32_t s3;
    static void* s4; static void* s5; static void* s6;
    ALMeshCollisionImp o{};
    o.vertexList = &s1;
    o.vectorBase = &s2;
    o.indexArray = &s3;
    o.gridCells = &s4;
    o.offsetArray = &s5;
    F.flag28 = -1;
    F.base8c = &s6;
    o.~ALMeshCollisionImp();
    check(F.freeC == 3 && F.freeAC == 2, "D1: free counts");
    check(F.freeSeqN == 5 && F.freeSeq[0] == &s1 && F.freeSeq[1] == &s2 &&
              F.freeSeq[2] == &s3 && F.freeSeq[3] == &s4 &&
              F.freeSeq[4] == &s5,
          "D1: free order (vertexList, vectorBase, indexArray, gridCells, "
          "offsetArray)");
    check(F.freeGC == 1 && F.lastFreeG == &s6, "D1: flag<0 frees the +0x8c");
    check(F.baseD1C == 1, "D1: the base D1 tail call");

    resetSeams();
    ALMeshCollisionImp o2{};
    F.flag28 = 0;  // >= 0: the +0x8c is NOT freed
    o2.~ALMeshCollisionImp();
    check(F.freeC == 0 && F.freeAC == 0 && F.freeGC == 0 && F.baseD1C == 1,
          "D1: flag>=0 skips the guarded free");
}

// ── 3. CreateSame (direct form): the full chain ────────────────────────────
static void test_create_same() {
    resetSeams();
    static int g_node;
    ALMeshCollisionImp o{};
    void* p = o.CreateSame(&g_node);
    ALMeshCollisionImp* c = static_cast<ALMeshCollisionImp*>(p);
    check(F.allocC == 1 && F.allocSz == 0x234 && F.allocLn == 0xab0,
          "CreateSame: operator_new(0x234, line 0xab0)");
    check(F.baseCtorC == 1 && F.baseCtorId == 0 &&
              F.baseCtorZV == ALVectorUM_Zero() &&
              F.baseCtorPB == g_ALMeshCollision_MeshPropBind(),
          "CreateSame: the ctor1 (0, null, null, true, MeshPropBind)");
    check(F.nodeV99C == 1 && F.nodeV99N == &g_node && F.nodeV99I == p,
          "CreateSame: the node->vtable[99](node, p) bind");
    check(c->header224 == 0x18 && c->transformMatrix == ALMatrixUM_UnitMatrix(),
          "CreateSame: the ctor field-init");
    check(c->vertexList == nullptr && c->vectorBase == nullptr &&
              c->indexArray == nullptr && c->gridCells == nullptr &&
              c->offsetArray == nullptr,
          "CreateSame: the null-mesh early return");
    check(c->lastHitFrame[0] == 0 && c->lastHitFrame[1] == 0 &&
              c->lastHitFrame[2] == 0 && c->lastHitFrame[3] == 0 &&
              c->ringIndex == 0,
          "CreateSame: the ring init");
}

// ── 4. DoCreateDrawCollision: the 4 paths ──────────────────────────────────
static void test_docrateadraw_collision() {
    static const float g_color[4] = {0, 0, 0, 0};

    // Path A: no grid (byte231 == 0).
    resetSeams();
    F.fakePrimDraw = &g_posture;
    ALMeshCollisionImp o{};
    o.DoCreateDrawCollision(g_color);
    check(F.primC == 1 && F.primN == 0x60 && F.primF == false,
          "DoCreate: no-grid Create(0x60, false)");
    check(o.drawPrim != nullptr, "DoCreate: drawPrim stored");
    check(F.dV29 == 1 && F.dV31 == 1, "DoCreate: the refresh ran");
    check(F.pV110 == 1, "DoCreate: prim->vtable[110](0)");

    // Path B: drawPrim already set: no-op.
    resetSeams();
    ALMeshCollisionImp o1{};
    o1.drawPrim = &g_posture;
    o1.DoCreateDrawCollision(g_color);
    check(F.primC == 0 && F.pV107 == 0 && F.daC == 0,
          "DoCreate: existing prim is a no-op");

    // Path C: grid present, indexCount*6 < 0x10000.
    resetSeams();
    ALMeshCollisionImp o2{};
    o2.byte231 = 1;
    o2.indexCount = 100;
    o2.DoCreateDrawCollision(g_color);
    check(F.primC == 1 && F.primN == 600, "DoCreate: grid Create(indexCount*6)");
    check(o2.drawPrim != nullptr && F.pV107 == 1 &&
              F.pV107color == g_color,
          "DoCreate: the tail SetBaseColor(drawPrim, color)");
    check(F.groupAllocC == 0 && F.daC == 0, "DoCreate: no group, no DrawAll");

    // Path D: grid present, indexCount*6 >= 0x10000 (12000*6 = 72000): the
    // group path, the 0x2aaa chunking (12000 = 10922 + 1078).
    resetSeams();
    ALMeshCollisionImp o3{};
    o3.byte231 = 1;
    o3.indexCount = 12000;
    o3.DoCreateDrawCollision(g_color);
    check(F.postureC == 1 && F.groupAllocC == 1 && F.groupAllocSz == 0x90 &&
              F.groupAllocLn == 0x774,
          "DoCreate: group alloc 0x90 (line 0x774)");
    check(F.groupConsC == 1 && F.groupConsFn != nullptr,
          "DoCreate: the group ctor (the 0x2504f1 create fn)");
    check(o3.drawPrim == F.groupAllocR, "DoCreate: drawPrim = the group");
    check(F.gV127 == 1 && F.gV127f == 1, "DoCreate: group->vtable[127](1)");
    check(F.primC == 2 && F.primN == 6468,
          "DoCreate: the 2nd sub-prim (1078*6)");
    check(F.pV79 == 2 && F.pV79parent == F.groupAllocR && F.pV80 == 2 &&
              F.gV72 == 2 && F.pV4 == 2,
          "DoCreate: the sub-prim wiring (79/80/72/4)");
    check(F.pV107 == 3, "DoCreate: 2 sub SetBaseColor + the tail");
    check(F.daC == 1, "DoCreate: DrawAllCollision (the UNCERTAINTY seam)");
}

// ── 5. RefreshDrawCollision: the ring draw + the skips + the guards ────────
static void test_refresh_draw_collision() {
    // 2 live triangles + 1 stale + 1 zero-frame.
    resetSeams();
    ALMeshCollisionImp o{};
    o.drawPrim = &g_posture;
    F.fakePrimDraw = &g_posture;
    F.nextVtx = &g_posture;
    o.lastHit[0] = T(V(1, 0, 0), V(0, 1, 0), V(0, 0, 1));
    o.lastHit[1] = T(V(1, 1, 0), V(1, 0, 1), V(0, 1, 1));
    o.lastHitFrame[0] = 100;
    o.lastHitFrame[1] = 100;
    o.lastHitFrame[2] = 0;
    o.lastHitFrame[3] = 100 - 0x3c;  // 100-38 = 60 > 0x3b: stale
    F.frame = 100;
    o.RefreshDrawCollision();
    check(F.extC == 12 && F.vtx9C == 12, "Refresh: 2 x 6 vertices");
    check(F.dV29 == 1 && F.dV30 == 1 && F.dV30mode == 3 && F.dV31 == 1,
          "Refresh: vtable[29]/[30](3)/[31]");
    check(F.extN == 1, "Refresh: ExtendVList(pd, 1)");

    // The 0x3c-frame staleness boundary: frame diff exactly 0x3b is drawn,
    // 0x3c is skipped.
    resetSeams();
    ALMeshCollisionImp o1{};
    o1.drawPrim = &g_posture;
    F.fakePrimDraw = &g_posture;
    o1.lastHitFrame[0] = 100 - 0x3b;  // diff 0x3b: drawn
    o1.lastHitFrame[1] = 100 - 0x3c;  // diff 0x3c: skipped
    o1.lastHitFrame[2] = 100 - 0x3b;
    o1.lastHitFrame[3] = 100 - 0x3c;
    F.frame = 100;
    o1.RefreshDrawCollision();
    check(F.extC == 12 && F.vtx9C == 12, "Refresh: the 0x3b/0x3c boundary");

    // The guards: no drawPrim / grid present.
    resetSeams();
    ALMeshCollisionImp o2{};
    o2.RefreshDrawCollision();  // drawPrim == 0
    ALMeshCollisionImp o3{};
    o3.drawPrim = &g_posture;
    o3.byte231 = 1;
    o3.RefreshDrawCollision();
    check(F.dV29 == 0 && F.extC == 0 && F.vtx9C == 0,
          "Refresh: the drawPrim/byte231 guards");
}

// ── 6. GetShapeID ──────────────────────────────────────────────────────────
static void test_get_shape_id() {
    ALMeshCollisionImp o{};
    check(o.GetShapeID() == 0x4853454D, "GetShapeID: 0x4853454D (MESH BE)");
}

// ── 7. CheckAddPolygon: the degenerate/predicate guards + the append ──────
static void test_check_add_polygon() {
    ALVectorUM a = V(1, 0, 0), b = V(0, 1, 0), c = V(0, 0, 1);

    // The accept: vertexCount += 3.
    resetSeams();
    ALMeshCollisionImp o{};
    o.vertexList = static_cast<void**>(std::calloc(8, sizeof(void*)));
    o.CheckAddPolygon(a, b, c, nullptr, -1);
    check(o.vertexCount == 3, "CheckAddPolygon: vertexCount += 3");
    check(g_pred.calls == 0, "CheckAddPolygon: no predicate call (null pred)");

    // The degenerate triangles (any two equal): skipped.
    resetSeams();
    ALMeshCollisionImp o1{};
    o1.vertexList = static_cast<void**>(std::calloc(8, sizeof(void*)));
    o1.CheckAddPolygon(a, a, c, nullptr, -1);
    o1.CheckAddPolygon(a, b, b, nullptr, -1);
    o1.CheckAddPolygon(c, a, c, nullptr, -1);
    check(o1.vertexCount == 0, "CheckAddPolygon: the degenerate guards");

    // The predicate (called with the 3 verts; rejection skips).
    resetSeams();
    g_predFn = nullptr;  // no predicate fn -> the seam accepts
    ALMeshCollisionImp o2{};
    o2.vertexList = static_cast<void**>(std::calloc(8, sizeof(void*)));
    static int g_predTag;
    o2.CheckAddPolygon(a, b, c, &g_predTag, -1);
    check(o2.vertexCount == 3, "CheckAddPolygon: the predicate accept");
    g_predFn = [](const ALVectorUM* x, const ALVectorUM* y, const ALVectorUM* z) {
        (void)x;
        (void)y;
        (void)z;
        return false;
    };
    o2.CheckAddPolygon(a, b, c, &g_predTag, -1);
    check(o2.vertexCount == 3, "CheckAddPolygon: the predicate rejection");

    // The offsetArray store (the u16 at (vertexCount/3) before the add).
    resetSeams();
    ALMeshCollisionImp o3{};
    o3.vertexList = static_cast<void**>(std::calloc(8, sizeof(void*)));
    o3.offsetArray = std::calloc(4, 2);
    o3.CheckAddPolygon(a, b, c, nullptr, 42);
    check(static_cast<uint16_t*>(o3.offsetArray)[0] == 42,
          "CheckAddPolygon: offsetArray[0] = offset");
    o3.CheckAddPolygon(V(9, 8, 7), V(7, 9, 8), V(8, 7, 9), nullptr, 43);
    check(static_cast<uint16_t*>(o3.offsetArray)[1] == 43,
          "CheckAddPolygon: offsetArray[1] = offset");
    check(o3.vertexCount == 6, "CheckAddPolygon: the 2nd polygon");
}

// ── 8. CheckAddCopyVertex: the vectorBase dedup ────────────────────────────
static void test_check_add_copy_vertex() {
    resetSeams();
    ALMeshCollisionImp o{};
    o.vectorBase = std::calloc(4, 0x10);
    uint32_t count = 0;

    void* p1 = o.CheckAddCopyVertex(&count, V(1, 2, 3));
    check(count == 1 && p1 == o.vectorBase, "CopyVertex: the first copy");

    void* p2 = o.CheckAddCopyVertex(&count, V(1, 2, 3));
    check(p2 == p1 && count == 1, "CopyVertex: the existing match (no copy)");

    void* p3 = o.CheckAddCopyVertex(&count, V(4, 5, 6));
    check(count == 2 && p3 == static_cast<char*>(o.vectorBase) + 0x10,
          "CopyVertex: the new copy at [*count]");
    ALVectorUM* v3 = static_cast<ALVectorUM*>(p3);
    check(v3->v[0] == 4 && v3->v[1] == 5 && v3->v[2] == 6,
          "CopyVertex: the copy contents");
}

// ── 9. CheckAddCopyPolygon: the transform + the dedup + the guards ────────
static void test_check_add_copy_polygon() {
    ALVectorUM a = V(1, 0, 0), b = V(0, 1, 0), c = V(0, 0, 1);
    const void* unit = ALMatrixUM_UnitMatrix();

    // The accept (identity transform): 3 unique copies.
    resetSeams();
    ALMeshCollisionImp o{};
    o.vertexList = static_cast<void**>(std::calloc(8, sizeof(void*)));
    o.vectorBase = std::calloc(8, 0x10);
    o.offsetArray = std::calloc(4, 2);
    uint32_t count = 0;
    o.CheckAddCopyPolygon(&count, unit, a, b, c, nullptr, 7);
    check(F.xfC == 3, "CopyPolygon: the 3 transforms");
    check(o.vertexCount == 3 && count == 3, "CopyPolygon: 3 unique copies");
    check(o.vertexList[0] == o.vectorBase &&
              o.vertexList[1] == static_cast<char*>(o.vectorBase) + 0x10 &&
              o.vertexList[2] == static_cast<char*>(o.vectorBase) + 0x20,
          "CopyPolygon: the vertexList -> vectorBase slots");
    check(static_cast<uint16_t*>(o.offsetArray)[0] == 7,
          "CopyPolygon: the offset store");

    // The cross-polygon dedup: the same triangle twice reuses the copies
    // (a==c would be a degenerate guard-reject, not a dedup).
    resetSeams();
    ALMeshCollisionImp o1{};
    o1.vertexList = static_cast<void**>(std::calloc(8, sizeof(void*)));
    o1.vectorBase = std::calloc(8, 0x10);
    uint32_t count1 = 0;
    o1.CheckAddCopyPolygon(&count1, unit, a, b, c, nullptr, -1);
    o1.CheckAddCopyPolygon(&count1, unit, a, b, c, nullptr, -1);
    check(o1.vertexCount == 6 && count1 == 3,
          "CopyPolygon: the cross-polygon dedup (count stays 3)");
    check(o1.vertexList[3] == o1.vertexList[0] &&
              o1.vertexList[4] == o1.vertexList[1] &&
              o1.vertexList[5] == o1.vertexList[2],
          "CopyPolygon: the dedup slot reuse");

    // The degenerate-after-transform guard (the zero matrix collapses all 3
    // to the origin).
    resetSeams();
    float zeroMat[12] = {0};
    ALMeshCollisionImp o2{};
    o2.vertexList = static_cast<void**>(std::calloc(8, sizeof(void*)));
    o2.vectorBase = std::calloc(8, 0x10);
    uint32_t count2 = 0;
    o2.CheckAddCopyPolygon(&count2, zeroMat, a, b, c, nullptr, -1);
    check(F.xfC == 3 && o2.vertexCount == 0 && count2 == 0,
          "CopyPolygon: the degenerate-after-transform guard");

    // The predicate gets the TRANSFORMED verts.
    resetSeams();
    ALMeshCollisionImp o3{};
    o3.vertexList = static_cast<void**>(std::calloc(8, sizeof(void*)));
    o3.vectorBase = std::calloc(8, 0x10);
    uint32_t count3 = 0;
    float trans[12];  // the +10 x-translation
    std::memcpy(trans, ALMatrixUM_UnitMatrix(), 48);
    trans[3] = 10.0f;
    // (the default g_predFn = predRecFn records + accepts; the port must
    // hand it the TRANSFORMED verts.)
    static int g_cpTag;
    o3.CheckAddCopyPolygon(&count3, trans, a, b, c, &g_cpTag, -1);
    check(g_pred.calls == 1 && o3.vertexCount == 3 &&
              veq(g_pred.v[0], V(11, 0, 0)) && veq(g_pred.v[1], V(10, 1, 0)) &&
              veq(g_pred.v[2], V(10, 0, 1)),
          "CopyPolygon: the predicate on transformed verts");
}

// ── 10. AddVertexList: the triangulation (mode 0 + mode 1) ─────────────────
static void test_add_vertex_list() {
    ALVectorUM v[6] = {V(0, 0, 0), V(1, 0, 0), V(0, 1, 0), V(0, 0, 1),
                       V(1, 1, 1), V(1, 0, 1)};

    // Mode 0 (the triangle list): 6 verts -> 2 triangles, in order.
    resetSeams();
    static int g_avlTag;
    std::memcpy(F.mesh.verts, v, sizeof v);
    F.mesh.mode = 0;
    F.mesh.vcount0 = 6;
    ALMeshCollisionImp o{};
    o.vertexList = static_cast<void**>(std::calloc(8, sizeof(void*)));
    o.AddVertexList(&F.mesh, &g_avlTag, -1);
    check(o.vertexCount == 6, "AddVertexList: mode 0 the 2 triangles");
    check(g_pred.calls == 2, "AddVertexList: 2 CheckAddPolygon calls");
    check(veq(g_pred.v[0], v[0]) && veq(g_pred.v[1], v[1]) &&
              veq(g_pred.v[2], v[2]) && veq(g_pred.v[3], v[3]) &&
              veq(g_pred.v[4], v[4]) && veq(g_pred.v[5], v[5]),
          "AddVertexList: mode 0 the (v0,v1,v2),(v3,v4,v5) order");

    // Mode 0 with a non-multiple-of-3 vcount (7 -> 6 used).
    resetSeams();

    std::memcpy(F.mesh.verts, v, sizeof v);
    F.mesh.vcount0 = 7;
    ALMeshCollisionImp o1b{};
    o1b.vertexList = static_cast<void**>(std::calloc(8, sizeof(void*)));
    o1b.AddVertexList(&F.mesh, &g_avlTag, -1);
    check(o1b.vertexCount == 6, "AddVertexList: mode 0 vcount/3*3");

    // Mode 1 (the polygon fan): 1 poly of 5 verts -> 3 triangles, the
    // even/odd swap ((i-1)&1).
    resetSeams();
    std::memcpy(F.mesh.verts, v, sizeof v);
    F.mesh.mode = 1;
    F.mesh.polyCount = 1;
    F.mesh.polyVerts[0] = 5;
    for (int i = 0; i < 5; ++i) F.mesh.map[0][i] = static_cast<uint8_t>(i);
    ALMeshCollisionImp o1{};
    o1.vertexList = static_cast<void**>(std::calloc(12, sizeof(void*)));
    o1.AddVertexList(&F.mesh, &g_avlTag, -1);
    check(o1.vertexCount == 9, "AddVertexList: mode 1 the 3 fan triangles");
    check(g_pred.calls == 3, "AddVertexList: 3 CheckAddPolygon calls");
    // i=1 (even): (v0,v1,v2); i=2 (odd): (v1,v3,v2); i=3 (even): (v2,v3,v4).
    check(veq(g_pred.v[0], v[0]) && veq(g_pred.v[1], v[1]) &&
              veq(g_pred.v[2], v[2]) && veq(g_pred.v[3], v[1]) &&
              veq(g_pred.v[4], v[3]) && veq(g_pred.v[5], v[2]) &&
              veq(g_pred.v[6], v[2]) && veq(g_pred.v[7], v[3]) &&
              veq(g_pred.v[8], v[4]),
          "AddVertexList: mode 1 the even/odd swap order");

    // Mode 1, polyVerts == 2: skipped.
    resetSeams();
    F.mesh.polyVerts[0] = 2;
    ALMeshCollisionImp o2{};
    o2.vertexList = static_cast<void**>(std::calloc(8, sizeof(void*)));
    o2.AddVertexList(&F.mesh, nullptr, -1);
    check(o2.vertexCount == 0, "AddVertexList: mode 1 the 2-vert skip");
}

// ── 11. AddOffsetVertexList: the triangulation via CheckAddCopyPolygon ─────
static void test_add_offset_vertex_list() {
    ALVectorUM v[6] = {V(0, 0, 0), V(1, 0, 0), V(0, 1, 0), V(0, 0, 1),
                       V(1, 1, 1), V(1, 0, 1)};
    const void* unit = ALMatrixUM_UnitMatrix();

    // Mode 0: 6 unique verts -> 6 copies, the vertexList = the slots.
    resetSeams();
    std::memcpy(F.mesh.verts, v, sizeof v);
    F.mesh.mode = 0;
    F.mesh.vcount0 = 6;
    ALMeshCollisionImp o{};
    o.vertexList = static_cast<void**>(std::calloc(8, sizeof(void*)));
    o.vectorBase = std::calloc(8, 0x10);
    uint32_t count = 0;
    o.AddOffsetVertexList(&count, unit, &F.mesh, nullptr, -1);
    check(o.vertexCount == 6 && count == 6, "AddOffset: mode 0 the 6 copies");
    for (int i = 0; i < 6; ++i)
        check(o.vertexList[i] == static_cast<char*>(o.vectorBase) + i * 0x10,
              "AddOffset: mode 0 the vertexList slot mapping");
    ALVectorUM* w = static_cast<ALVectorUM*>(o.vertexList[4]);
    check(w->v[0] == 1 && w->v[1] == 1 && w->v[2] == 1,
          "AddOffset: mode 0 the copy contents");

    // The cross-triangle dedup: tri 2 = (v0, v1, v3') reuses slots 0/1.
    resetSeams();
    std::memcpy(F.mesh.verts, v, sizeof v);
    F.mesh.verts[3] = v[0];  // tri 2 = (v0, v1, v5) reuses slots 0/1
    F.mesh.verts[4] = v[1];
    F.mesh.vcount0 = 6;
    ALMeshCollisionImp o1{};
    o1.vertexList = static_cast<void**>(std::calloc(8, sizeof(void*)));
    o1.vectorBase = std::calloc(8, 0x10);
    uint32_t count1 = 0;
    o1.AddOffsetVertexList(&count1, unit, &F.mesh, nullptr, -1);
    check(o1.vertexCount == 6 && count1 == 4,
          "AddOffset: the cross-triangle dedup (count 4)");
    check(o1.vertexList[3] == o1.vertexList[0] &&
              o1.vertexList[4] == o1.vertexList[1] &&
              o1.vertexList[5] == static_cast<char*>(o1.vectorBase) + 3 * 0x10,
          "AddOffset: the dedup slot reuse");

    // Mode 1: the fan triangulation via the copy path.
    resetSeams();
    std::memcpy(F.mesh.verts, v, sizeof v);
    F.mesh.mode = 1;
    F.mesh.polyCount = 1;
    F.mesh.polyVerts[0] = 5;
    for (int i = 0; i < 5; ++i) F.mesh.map[0][i] = static_cast<uint8_t>(i);
    ALMeshCollisionImp o2{};
    o2.vertexList = static_cast<void**>(std::calloc(12, sizeof(void*)));
    o2.vectorBase = std::calloc(8, 0x10);
    uint32_t count2 = 0;
    static int g_aoTag;
    o2.AddOffsetVertexList(&count2, unit, &F.mesh, &g_aoTag, -1);
    check(o2.vertexCount == 9, "AddOffset: mode 1 the 3 fan triangles");
    check(g_pred.calls == 3, "AddOffset: mode 1 the 3 copy polygons");
}

// ── 12. AddLastHitPolygon: the guards + the ring advance ───────────────────
static uint8_t g_pd[0x20];  // the fake draw object (the pd)
static void test_add_last_hit_polygon() {
    ALTriangleUM tri = T(V(1, 0, 0), V(0, 1, 0), V(0, 0, 1));
    *(int16_t*)(g_pd + 0x10) = -1;  // the < 0 gate

    // Guard: no drawPrim.
    resetSeams();
    ALMeshCollisionImp o{};
    o.AddLastHitPolygon(tri);
    check(F.bV63C == 0 && o.ringIndex == 0, "LastHit: the no-drawPrim guard");

    // Guard: the pd int16 @+0x10 >= 0.
    resetSeams();
    ALMeshCollisionImp o1{};
    o1.drawPrim = &g_posture;
    F.fakePrimDraw = g_pd;
    *(int16_t*)(g_pd + 0x10) = 1;
    o1.AddLastHitPolygon(tri);
    check(F.bV63C == 0, "LastHit: the pd>=0 guard");

    // Guard: the triangle == the PREVIOUS ring slot ((ringIndex+3)&3).
    resetSeams();
    ALMeshCollisionImp o2{};
    o2.drawPrim = &g_posture;
    F.fakePrimDraw = g_pd;
    *(int16_t*)(g_pd + 0x10) = -1;
    o2.ringIndex = 0;
    o2.lastHit[3] = tri;
    o2.AddLastHitPolygon(tri);
    check(F.bV63C == 0, "LastHit: the prev-slot-duplicate guard");

    // The accept: the ring slot + the frame stamp + the advance + the tail.
    resetSeams();
    ALMeshCollisionImp o3{};
    o3.drawPrim = &g_posture;
    F.fakePrimDraw = g_pd;
    o3.ringIndex = 3;
    o3.lastHit[2] = T(V(9, 9, 9), V(8, 8, 8), V(7, 7, 7));  // != tri
    F.frame = 77;
    o3.AddLastHitPolygon(tri);
    check(teq(o3.lastHit[3], tri), "LastHit: the ring slot assign");
    check(o3.lastHitFrame[3] == 77, "LastHit: the frame stamp (UpdateFrame)");
    check(o3.ringIndex == 0, "LastHit: the ring advance ((3+1)&3)");
    check(F.bV63C == 1, "LastHit: the base vtable[63] tail call");
}

// ── 13. CheckHit*: the early returns + the invMatrix frame cache ──────────
static void test_check_hit() {
    using HitFn = uint32_t (ALMeshCollisionImp::*)(void*);
    static char g_other;
    static void* g_vsent;
    struct Case { HitFn fn; int* counter; const char* name; };
    const Case cases[4] = {
        {&ALMeshCollisionImp::CheckHitSphere, &F.hitSC, "Sphere"},
        {&ALMeshCollisionImp::CheckHit3DLine, &F.hitLC, "3DLine"},
        {&ALMeshCollisionImp::CheckHitBox, &F.hitBC, "Box"},
        {&ALMeshCollisionImp::CheckHitCapsule, &F.hitCC, "Capsule"},
    };
    for (const Case& c : cases) {
        // The early returns (vertexList / gridCells == 0).
        resetSeams();
        ALMeshCollisionImp o{};
        check((o.*c.fn)(&g_other) == 0, c.name);
        check(*c.counter == 0 && F.invC == 0, c.name);
        o.vertexList = &g_vsent;
        check((o.*c.fn)(&g_other) == 0, c.name);
        check(*c.counter == 0, c.name);

        // The full path: the invMatrix refresh + the seam call + the return.
        o.gridCells = &g_vsent;
        o.invFrame = 0;
        F.frame = 5;
        o.transformMatrix = ALMatrixUM_UnitMatrix();
        F.hitRet = 0xabcd;
        check((o.*c.fn)(&g_other) == 0xabcd, c.name);
        check(*c.counter == 1 && F.invC == 1 && F.invDst == o.invMatrix &&
                  F.invSrc == ALMatrixUM_UnitMatrix() && o.invFrame == 5,
              c.name);
        check(F.hitSelf == &o && F.hitOther == &g_other, c.name);

        // The cache: the 2nd call skips the Inv (invFrame == UpdateFrame).
        check((o.*c.fn)(&g_other) == 0xabcd, c.name);
        check(*c.counter == 2 && F.invC == 1, c.name);
    }
}

// ── 14. Ctor1: the field-init + the mesh add + the reduce ─────────────────
static void test_ctor1() {
    ALVectorUM v[6] = {V(0, 0, 0), V(1, 0, 0), V(0, 1, 0), V(0, 0, 1),
                       V(1, 1, 1), V(1, 0, 1)};
    // The full ctor (makeGrid = false).
    resetSeams();
    std::memcpy(F.mesh.verts, v, sizeof v);
    F.mesh.mode = 0;
    F.mesh.vcount0 = 6;
    ALMeshCollisionImp o{};
    o.Ctor1(99, &F.mesh, nullptr, false, &g_gnpb);
    check(F.baseCtorC == 1 && F.baseCtorId == 99 &&
              F.baseCtorZV == ALVectorUM_Zero() && F.baseCtorPB == &g_gnpb,
          "Ctor1: the base ctor (id, Zero, propBind)");
    check(o.transformMatrix == ALMatrixUM_UnitMatrix(), "Ctor1: transformMatrix");
    check(o.header224 == 0x18 && o.invFrame == 0 && o.field218 == 0 &&
              o.header220 == 0 && o.vectorCount == 0 && o.indexCount == 0 &&
              o.byte230 == 0 && o.byte231 == 0,
          "Ctor1: the field-init");
    check(o.indexArray == nullptr && o.gridCells == nullptr &&
              o.offsetArray == nullptr && o.vectorBase == nullptr,
          "Ctor1: the null pointers");
    check(F.heapC == 1 && F.heapSz == 6 * sizeof(void*),
          "Ctor1: the vertexList heap (6*sizeof(void*))");
    check(o.vertexList != nullptr && F.reduceC == 1 && F.reduceP == o.vertexList &&
              F.reduceSz == 6 * sizeof(void*),
          "Ctor1: the ReduceMemory(vertexList, vertexCount*sizeof(void*))");
    check(o.vertexCount == 6, "Ctor1: the AddVertexList mesh add");
    check(F.cbC == 0 && F.mgC == 0, "Ctor1: no grid (makeGrid false)");
    check(o.lastHitFrame[0] == 0 && o.lastHitFrame[1] == 0 &&
              o.lastHitFrame[2] == 0 && o.lastHitFrame[3] == 0 &&
              o.ringIndex == 0,
          "Ctor1: the ring init");

    // The null-mesh early return (total == 0).
    resetSeams();
    ALMeshCollisionImp o1{};
    o1.Ctor1(99, nullptr, nullptr, true, &g_gnpb);
    check(o1.vertexList == nullptr && F.heapC == 0 && F.reduceC == 0 &&
              F.cbC == 0,
          "Ctor1: the total==0 early return");

    // makeGrid = true: the 2 UNCERTAINTY seams.
    resetSeams();
    std::memcpy(F.mesh.verts, v, sizeof v);
    F.mesh.mode = 0;
    F.mesh.vcount0 = 6;
    ALMeshCollisionImp o2{};
    o2.Ctor1(99, &F.mesh, nullptr, true, &g_gnpb);
    check(F.cbC == 1 && F.mgC == 1, "Ctor1: the makeGrid seams");
}

// ── 15. Ctor2: the field-init + the NodeImpInit seam ───────────────────────
static void test_ctor2() {
    resetSeams();
    static char g_node;
    ALMeshCollisionImp o{};
    o.Ctor2(7, &g_node, nullptr, true, true, &g_gnpb);
    check(F.baseCtorC == 1 && F.baseCtorId == 7, "Ctor2: the base ctor");
    check(o.transformMatrix == ALMatrixUM_UnitMatrix() && o.header224 == 0x18 &&
              o.invFrame == 0 && o.vertexCount == 0,
          "Ctor2: the field-init");
    check(F.nodeInitC == 1, "Ctor2: the NodeImpInit seam (the UNCERTAINTY body)");
    check(o.lastHitFrame[0] == 0 && o.ringIndex == 0, "Ctor2: the ring init");
}

// ── 16. Load (via Ctor3): the byte layout ──────────────────────────────────
static void build_load_buffer() {
    uint8_t* p = F.inbuf;
    // The 8 header words: header224, gridGy, gridGz, gridGx, vertexCount,
    // header220, vectorCount, indexCount.
    putu32(p, 0x11);
    putu32(p, 2);
    putu32(p, 3);
    putu32(p, 4);
    putu32(p, 3);
    putu32(p, 0x22);
    putu32(p, 1);
    putu32(p, 2);
    // vecB first (the 0x2e9710 read), then vecA.
    putf32(p, 0.1f); putf32(p, 0.2f); putf32(p, 0.3f); putf32(p, 1.0f);
    putf32(p, 1.1f); putf32(p, 1.2f); putf32(p, 1.3f); putf32(p, 1.0f);
    // vectorBase (vectorCount * 0x10 = 16 bytes).
    putf32(p, 7.0f); putf32(p, 8.0f); putf32(p, 9.0f); putf32(p, 1.0f);
    // tmp (vertexCount * 4 = 12 bytes): the vertex vectorBase indices.
    putu32(p, 0);
    putu32(p, 0);
    putu32(p, 0);
    // indexArray (indexCount * 4 = 8 bytes).
    putu32(p, 5);
    putu32(p, 0xFFFFFFFFu);  // -1
    // tmp2 (cnt * 4 = 24 * 4 = 96 bytes): the grid-cell index words.
    putu32(p, 0);            // cell 0 -> indexArray + 0
    putu32(p, 2);            // cell 1 -> indexArray + 8
    for (int i = 2; i < 24; ++i) putu32(p, 0xFFFFFFFFu);  // -1 -> null
    F.in.rpos = 0;
    F.in.rsize = p - F.inbuf;
    // Two extra bytes: the pos < size -> the offsetArray read
    // (Magic2n3(2*3)>>1 = 2).
    *p = 0x99;
    p[1] = 0x77;
    F.in.rsize = p - F.inbuf + 2;
}

static void check_loaded(ALMeshCollisionImp& o) {
    check(o.header224 == 0x11 && o.gridGy == 2 && o.gridGz == 3 && o.gridGx == 4,
          "Load: the header dims");
    check(o.vertexCount == 3 && o.header220 == 0x22 && o.vectorCount == 1 &&
              o.indexCount == 2,
          "Load: the header counts");
    check(o.vecA[0] == 1.1f && o.vecA[1] == 1.2f && o.vecA[2] == 1.3f &&
              o.vecA[3] == 1.0f && o.vecB[0] == 0.1f && o.vecB[1] == 0.2f &&
              o.vecB[2] == 0.3f && o.vecB[3] == 1.0f,
          "Load: the vecA/vecB (vecB read first)");
    const float* vb = static_cast<const float*>(o.vectorBase);
    check(o.vectorBase != nullptr && vb[0] == 7.0f && vb[1] == 8.0f &&
              vb[2] == 9.0f && vb[3] == 1.0f,
          "Load: the vectorBase contents");
    for (int i = 0; i < 3; ++i)
        check(o.vertexList[i] == o.vectorBase,
              "Load: the vertexList = vectorBase + 0*0x10");
    const int32_t* ia = o.indexArray;
    check(ia[0] == 5 && ia[1] == -1, "Load: the indexArray contents");
    check(o.gridCells[0] == static_cast<void*>(o.indexArray) &&
              o.gridCells[1] == reinterpret_cast<char*>(o.indexArray) + 8 &&
              o.gridCells[2] == nullptr && o.gridCells[23] == nullptr,
          "Load: the gridCells mapping (w==-1 -> null)");
    check(o.offsetArray != nullptr &&
              static_cast<const uint8_t*>(o.offsetArray)[0] == 0x99 &&
              static_cast<const uint8_t*>(o.offsetArray)[1] == 0x77,
          "Load: the offsetArray read (Magic2n3(6)>>1 = 2 bytes)");
    check(F.in.v21 == 1 && F.in.v21mode == 4 && F.in.v19 == 1 && F.in.v22 == 1,
          "Load: the stream vtable calls (21/19/22)");
    check(F.heapC == 3 && F.heapSzSeq[0] == 0x10 &&
              F.heapSzSeq[1] == 3 * sizeof(void*) && F.heapSzSeq[2] == 2,
          "Load: the vectorBase (0x10) + vertexList (3*sizeof(void*)) + "
          "offsetArray (2) heaps");
    check(F.allocC == 4, "Load: the 4 traced allocs (tmp/index/grid/tmp2)");
    check(F.allocLnSeq[0] == 0x9ad && F.allocLnSeq[1] == 0x9b8 &&
              F.allocLnSeq[2] == 0x9bd && F.allocLnSeq[3] == 0x9bf,
          "Load: the alloc lines");
    check(F.freeAC == 2, "Load: the tmp/tmp2 frees (0x2b370c)");
}

static void test_ctor3() {
    resetSeams();
    build_load_buffer();
    ALMeshCollisionImp o{};
    o.Ctor3(&F.in, &g_gnpb);
    check(F.baseCtorC == 1 && F.baseCtorId == 0, "Ctor3: the base ctor");
    check_loaded(o);
    check(o.lastHitFrame[0] == 0 && o.ringIndex == 0, "Ctor3: the ring init");
}

// ── 17. Ctor4: the CreateTry + Load + the release ─────────────────────────
static void test_ctor4() {
    resetSeams();
    build_load_buffer();
    ALMeshCollisionImp o{};
    o.Ctor4("meshname", &g_gnpb);
    // The production free body delegates to 0x267fb0 (ALStream_CreateTry2):
    // the direct OpenFile(name, 0, 0) first step (the name locked), then
    // the alias/flag path — 16 attempts with globalFlag 0xffff iff the id
    // is 0xffffffff (-1), success at bit 0, resultInit(result, name) on
    // the way out.
    check(F.in.archiveOpenCalls == 1 && F.in.archiveOpenName != nullptr &&
              std::strcmp(F.in.archiveOpenName, "meshname") == 0,
          "Ctor4: the direct OpenFile(name, 0, 0) first step");
    check(F.in.openFileCalls == 16 && F.in.openFileLastBit == 1,
          "Ctor4: the flag loop over all 16 bits (the id -1)");
    check(F.in.resultInitCalls == 1 && F.in.resultInitName != nullptr &&
              std::strcmp(F.in.resultInitName, "meshname") == 0,
          "Ctor4: the resultInit(result, name) on success");
    check_loaded(o);
    check(F.in.v4 == 1, "Ctor4: the stream release (vtable[4])");
}

// ── 18. Load2: the Lookup + Load + the tail release ────────────────────────
static void test_load2() {
    resetSeams();
    build_load_buffer();
    ALMeshCollisionImp o{};
    o.Load2(&F.in);
    check_loaded(o);
    check(F.in.v4 == 1, "Load2: the tail vtable[4]");
}

// ── 19. Save: the byte layout (both endians) ───────────────────────────────
static void build_save_object(ALMeshCollisionImp& o) {
    o.header224 = 0x11;
    o.gridGy = 2;
    o.gridGz = 3;
    o.gridGx = 4;
    o.vertexCount = 6;
    o.header220 = 0x22;
    o.vectorCount = 6;
    o.indexCount = 2;
    o.vecA[0] = 1.1f; o.vecA[1] = 1.2f; o.vecA[2] = 1.3f; o.vecA[3] = 1.0f;
    o.vecB[0] = 0.1f; o.vecB[1] = 0.2f; o.vecB[2] = 0.3f; o.vecB[3] = 1.0f;
    o.vectorBase = std::calloc(6, 0x10);
    float* vb = static_cast<float*>(o.vectorBase);
    vb[0] = 7.0f; vb[1] = 8.0f; vb[2] = 9.0f; vb[3] = 1.0f;
    o.vertexList = static_cast<void**>(std::calloc(6, sizeof(void*)));
    for (int i = 0; i < 6; ++i)
        o.vertexList[i] = static_cast<char*>(o.vectorBase) + i * 0x10;
    o.indexArray = static_cast<int32_t*>(std::calloc(2, 4));
    o.indexArray[0] = 5;
    o.indexArray[1] = -1;
    o.gridCells = static_cast<void**>(std::calloc(24, sizeof(void*)));
    o.gridCells[0] = o.indexArray;
    o.gridCells[1] = reinterpret_cast<char*>(o.indexArray) + 8;
    // cells 2..23 stay null
    o.offsetArray = std::calloc(4, 1);
    static_cast<uint8_t*>(o.offsetArray)[0] = 0x34;  // u16 @0 = 0x1234 (LE)
    static_cast<uint8_t*>(o.offsetArray)[1] = 0x12;
    static_cast<uint8_t*>(o.offsetArray)[2] = 0x56;  // u16 @1 = 0x5612
}

static void check_save_bytes(uint8_t* got, size_t n, bool endian) {
    uint8_t want[512];
    uint8_t* p = want;
    auto w32 = [&](uint32_t v) {
        if (endian) v = __builtin_bswap32(v);
        std::memcpy(p, &v, 4);
        p += 4;
    };
    auto wf = [&](float f) {
        uint32_t v;
        std::memcpy(&v, &f, 4);
        w32(v);
    };
    // The magic word: raw bytes, NOT endian-swapped (0x2e9c2e: the
    // Write(&DAT_00462fec, 4) precedes the rev path).
    uint32_t magic = 0x462fec;
    std::memcpy(p, &magic, 4);
    p += 4;
    w32(0x11);  // header224
    w32(2);      // gridGy
    w32(3);      // gridGz
    w32(4);      // gridGx
    w32(6);      // vertexCount
    w32(0x22);   // header220
    w32(6);      // vectorCount
    w32(2);      // indexCount
    wf(0.1f); wf(0.2f); wf(0.3f); wf(1.0f);  // vecB first
    wf(1.1f); wf(1.2f); wf(1.3f); wf(1.0f);  // vecA
    for (int i = 0; i < 6; ++i) {  // the vectorBase entries
        if (i == 0) { wf(7.0f); wf(8.0f); wf(9.0f); wf(1.0f); }
        else { wf(0.0f); wf(0.0f); wf(0.0f); wf(0.0f); }
    }
    for (int i = 0; i < 6; ++i) w32(static_cast<uint32_t>(i));  // vertex words
    auto pack = [&](uint32_t w) {
        // The 0x2e9df2..32 pack: [19:0]=w[31:12], [21:20]=w[11:10],
        // [23:22]=w[9:8], [25:24]=w[7:6], [27:26]=w[5:4], [29:28]=w[3:2],
        // [31:30]=w[1:0] (then byte-swapped by w32 in endian mode).
        return (w >> 12) | ((w >> 10) & 3) << 20 | ((w >> 8) & 3) << 22 |
               ((w >> 6) & 3) << 24 | ((w >> 4) & 3) << 26 | ((w >> 2) & 3) << 28 |
               (w & 3) << 30;
    };
    if (endian) {
        w32(pack(5));
        w32(pack(0xFFFFFFFFu));  // the packed index words
    } else {
        w32(5);
        w32(0xFFFFFFFFu);        // the plain index words
    }
    w32(0);            // cell 0 -> indexArray + 0
    w32(2);            // cell 1 -> indexArray + 8
    for (int i = 2; i < 24; ++i) w32(0xFFFFFFFFu);
    // The offsetArray u16s (Magic2n3(6)>>1 = 2, at byte offsets 0, 1):
    // rev16 when endian.
    for (uint16_t u : {uint16_t{0x1234}, uint16_t{0x5612}}) {
        if (endian) u = static_cast<uint16_t>((u << 8) | (u >> 8));
        std::memcpy(p, &u, 2);
        p += 2;
    }
    check(static_cast<size_t>(p - want) == n, "Save: the byte count");
    check(std::memcmp(got, want, n) == 0, "Save: the byte layout");
}

static void test_save() {
    // The early return (vertexCount == 0).
    resetSeams();
    ALMeshCollisionImp o0{};
    o0.Save("n", false);
    check(F.out.createWriteCalls == 0, "Save: the vertexCount==0 early return");

    // The plain (endian = false) layout.
    resetSeams();
    ALMeshCollisionImp o{};
    build_save_object(o);
    o.Save("n", false);
    check(F.out.createWriteCalls == 1, "Save: the CreateWriteTry");
    // The production free body delegates to 0x268138
    // (ALStreamImp::CreateWriteTry): the global object's vtable[2]
    // receives (object, name, 1, mode) — literal1 == 1, the mode == 2
    // (0x2e9c26) — and the result's vtable[0x19] is called on the
    // non-null result.
    check(F.out.writeLiteral1 == 1 && F.out.writeFlag == 2,
          "Save: the GlobalCall (object, name, 1, mode 2)");
    check(F.out.writeResultCalls == 1 && F.out.writeResult == &F.out,
          "Save: the result vtable[0x19] call");
    check(F.out.v4 == 1, "Save: the stream release (vtable[4])");
    check_save_bytes(F.outbuf, F.out.wpos, false);

    // The endian-swapped layout.
    resetSeams();
    o = ALMeshCollisionImp{};
    build_save_object(o);
    o.Save("n", true);
    check(F.out.createWriteCalls == 1, "Save: the CreateWriteTry (endian)");
    check_save_bytes(F.outbuf, F.out.wpos, true);
}
// The seam models the original's no-op free, so the harness's fixture
// allocations (the seam's callocs) are intentionally never freed; disable
// LeakSanitizer for the fixture run (the heap-error checks stay enabled).
#if defined(__SANITIZE_ADDRESS__)
extern "C" void __lsan_disable(void);
#endif

int main() {
#if defined(__SANITIZE_ADDRESS__)
    __lsan_disable();
#endif
    test_vtable();
    printf("[PASS] vtable\n");
    test_destructor();
    printf("[PASS] destructor\n");
    test_create_same();
    printf("[PASS] create_same\n");
    test_docrateadraw_collision();
    printf("[PASS] docrateadraw_collision\n");
    test_refresh_draw_collision();
    printf("[PASS] refresh_draw_collision\n");
    test_get_shape_id();
    printf("[PASS] get_shape_id\n");
    test_check_add_polygon();
    printf("[PASS] check_add_polygon\n");
    test_check_add_copy_vertex();
    printf("[PASS] check_add_copy_vertex\n");
    test_check_add_copy_polygon();
    printf("[PASS] check_add_copy_polygon\n");
    test_add_vertex_list();
    printf("[PASS] add_vertex_list\n");
    test_add_offset_vertex_list();
    printf("[PASS] add_offset_vertex_list\n");
    test_add_last_hit_polygon();
    printf("[PASS] add_last_hit_polygon\n");
    test_check_hit();
    printf("[PASS] check_hit\n");
    test_ctor1();
    printf("[PASS] ctor1\n");
    test_ctor2();
    printf("[PASS] ctor2\n");
    test_ctor3();
    printf("[PASS] ctor3\n");
    test_ctor4();
    printf("[PASS] ctor4\n");
    test_load2();
    printf("[PASS] load2\n");
    test_save();
    printf("[PASS] save\n");
    printf("al_mesh_collision_imp_test: all tests passed\n");
    return 0;
}
