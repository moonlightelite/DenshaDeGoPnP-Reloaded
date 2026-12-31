// al_motion_imp_test.cpp — the byte-exact lock test for the ALMotionImp port
// (src/graphics/al_motion_imp.h).
//
// Defines the framework seams as RECORDING fixtures, binds the fixture
// vtables, and locks the verified behaviour of every ported method against
// the original (Ghidra program `dgf`, ARM/little/32, image base 0x8000):
//   * the ctors (the flag-byte bit manipulation), D1/D0, Tick (all paths
//     including the TickTail PostMessage sequence), DoUpdate, SkipLoop,
//     PassLoop, JumpMarkerID/Index, SeekMarkerID/Index, CreateIntf, Init,
//     Exit, AddHandler;
//   * the static factories: CanLoad(uint)/CanLoad(name)/CanChange(uint)/
//     CanChange(name)/ChangeTry/CreateTry(classID)/CreateTry(name)/
//     CreateTry(stream) — including the stream-decode condition
//     `!(flags & 0x08) && (flags & 0x20)` (disassembly 0x270ad2-b60:
//     `lsls #28` N=bit3 -> skip; `lsls #26` N=bit5 -> Decode), the
//     CanLoad(uint) match -> release+buf-dtor+return-the-VT15-value /
//     no-match -> release+FindNext / terminal -> buf-dtor+return-0
//     structure (disassembly 0x270ada-b4c), the CreateTry(classID)
//     shared-found flag != -1 branch (MotionVT91(m, ShareVT26(sl))), and
//     the CreateTry(stream) NO-StreamVT4 exit.
//
// The seams are the REAL recording stand-ins (the byte-exact test's role);
// the host (al_seams_host.h) never meets this file (separate program, no
// ODR clash). Every locked method was verified this session against fresh
// Ghidra decompiles (0x270a50/0x270b74/0x270bb0/0x270c60/0x270ee4/
// 0x2710e8/0x271224) and the raw disassembly of CanLoad(uint) — no
// UNVERIFIED method body is locked here.

#include "../src/graphics/al_motion_imp.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

using namespace dgf::gfx::al;

// ══ Assertion helpers ═══════════════════════════════════════════════════════
static int g_failures = 0;
static int g_checks = 0;
#define CHECK(cond)                                                        \
    do {                                                                   \
        g_checks++;                                                        \
        if (!(cond)) {                                                     \
            g_failures++;                                                  \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);    \
        }                                                                  \
    } while (0)

// ══ Recording state ═════════════════════════════════════════════════════════
struct Rec {
    int     calls = 0;
    void*   a0 = nullptr;
    void*   a1 = nullptr;
    void*   a2 = nullptr;
    int32_t ai = 0;
    int32_t ai2 = 0;
};

// The base-ctor / updater / prop seams.
static Rec rFrameCtor, rCtrlCtor, rSleep, rCtrlD1, rMasterPropBind;
static Rec rAddController, rSetMotion;
static Rec rShareFindType, rShareFindName;
static Rec rBufCtor, rBufDtor, rFindFirst, rFindNext, rDecode,
    rCreateTryStream;
static Rec rPostMessage, rDestroySafe;
static Rec rPropBindCtor, rPropImpCtor, rSetID, rRegisterDtor, rAddProp;
static Rec rNewDelete;

// The ALMotionNew allocator log (the original's operator new carries
// (size, file, line)).
struct NewLog { size_t size; const char* file; uint32_t line; void* ptr; };
static NewLog g_newLog[16];
static int    g_newLogN = 0;

// Seam-configurable results.
static void*       g_masterPropBindSentinel = nullptr;
static void*       g_shareFindTypeResult = nullptr;
static void*       g_shareFindNameResult = nullptr;
static ALStreamImp* g_createTryStreamResult = nullptr;
static const char* g_createTryStreamName = nullptr;
static ALStreamImp* g_createTryStreamExt = nullptr;
static uint32_t    g_createTryStreamN = 0;
static int32_t     g_createTryStreamAttr = 0;

// The FindFirst/FindNext stream queue.
static ALStreamImp* g_streamQueue[8] = {};
static int          g_streamQueuePos = 0;

// The per-call argument logs (the last-call-only Recs are not enough for the
// multi-stream walks).
static int32_t g_vt15Targets[16]; static int g_vt15n = 0;
static int32_t g_vt25Targets[16]; static int g_vt25n = 0;
static int32_t g_vt25IDs[16];     static int g_vt25IDn = 0;
static int32_t g_vt91Args[16];    static int g_vt91n = 0;
struct LoadCall { ALMotionImp* m; ALStreamImp* s; int32_t id; const char* file;
                  int32_t attr; };
static LoadCall g_vt82Log[8]; static int g_vt82n = 0;
static const char* g_propNames[8]; static uint32_t g_propIDs[8];
static int g_propN = 0;
// The per-call VT15/VT25 return-value queues (the body's own field cannot
// vary within one walk).
static int32_t g_vt15Queue[16]; static int g_vt15QueuePos = 0;
static int32_t g_vt25Queue[16]; static int g_vt25QueuePos = 0;

// Vtable-slot fixture return values.
static int32_t g_vt64Ret = 0, g_vt76Ret = 0, g_vt93Ret = 0, g_vt97Ret = 0,
    g_vt98Ret = 0, g_vt99Ret = 0, g_vt103Ret = 0, g_vt104Ret = 0,
    g_vt134Ret = 0, g_refReleaseRet = 0, g_intfReleaseRet = 0,
    g_dummyD0Ret = 0, g_svt22Ret = 0, g_svt30Ret = 1;
static void* g_vt90Ret = nullptr;
static void* g_vt51Ret = nullptr;
static void* g_nodeVT97Ret = nullptr;
static void* g_nodeVT131Ret = nullptr;
static int32_t g_markerInfo[8] = {};

// The vtable-slot recording Recs (self dispatch).
static Rec rVt64, rVt51, rVt66, rVt76, rVt82, rVt85, rVt88, rVt89, rVt90,
    rVt91, rVt92, rVt93, rVt97, rVt98, rVt99, rVt102, rVt103, rVt104, rVt125,
    rVt126, rVt129, rVt134;
static Rec rFlCount, rFlClass, rFlName;
static Rec rBvt13, rBvt22;
static Rec rShvt14, rShvt26;
static Rec rNode85, rNode86, rNode87, rNode97, rNode131, rX95;
static Rec rRefRelease, rIntfRelease, rDummyD0;
static Rec rSvt4, rSvt22, rSvt28, rSvt30;

// ══ Fixture object types ════════════════════════════════════════════════════
// A handler (g_motionHandlers[] element). Layout prefix = ALMotionBody.
struct BodyFixture {
    const void* vtable;
    void*       vt13Ret;   // BodyVT13 (Create(node))
    int32_t     vt22Ret;   // BodyVT22 (GetLength)
};
static ALMotionBody* bodyPtr(BodyFixture* b) {
    return reinterpret_cast<ALMotionBody*>(b);
}
static BodyFixture* bodyOf(const void* b) {
    return const_cast<BodyFixture*>(reinterpret_cast<const BodyFixture*>(b));
}

// The share list (the ALShareList_FindType/FindName result).
struct ShareListFixture {
    const void* vtable;
    void*       vt14Ret;   // ShareVT14 (Get(node))
    int32_t     vt26Ret;   // ShareVT26 (GetSlot)
};

// The frame-list object (the MotionVT90 result).
struct FrameListFixture {
    const void* vtable;
    int32_t     count;
    int32_t     classIDs[4];
    const char* names[4];
};

// The NodeVT97 result object (the x with the 0x17c/4 slot).
struct Node97Obj {
    const void* vtable;
};
static Node97Obj g_node97Obj{};

// ══ Vtable slot functions (recording) ═══════════════════════════════════════
// The 1-arg/3-arg dual-arity slot 0x174 and the 2-arg/3-arg node slot 0x15c
// share one function; the extra args of a short call are register garbage in
// the C++ model and are NOT asserted for the short calls.
static int32_t vt64(ALMotionImp* m) {
    rVt64.calls++; rVt64.a0 = m; return g_vt64Ret;
}
static ALMotionImp* vt51(ALMotionImp* m) {
    rVt51.calls++; rVt51.a0 = m;
    return static_cast<ALMotionImp*>(g_vt51Ret);
}
static void vt66(ALMotionImp* m) { rVt66.calls++; rVt66.a0 = m; }
static int32_t vt76(ALMotionImp* m) {
    rVt76.calls++; rVt76.a0 = m; return g_vt76Ret;
}
static void vt82(ALMotionImp* m, ALStreamImp* s, int32_t id, const char* file,
                 int32_t attr) {
    rVt82.calls++; rVt82.a0 = m; rVt82.a1 = s;
    g_vt82Log[g_vt82n < 8 ? g_vt82n : 7] = {m, s, id, file, attr};
    if (g_vt82n < 8) g_vt82n++;
}
// The value of *idx captured DURING the vt85 call (the caller's local idx is
// out of scope after the call returns, so the test must not dereference
// rVt85.a1 post-call — that is a stack-use-after-scope).
static int32_t g_vt85IdxVal = -1;
static void vt85(ALMotionImp* m, int32_t* idx, const void* vt) {
    rVt85.calls++; rVt85.a0 = m; rVt85.a1 = idx;
    rVt85.a2 = const_cast<void*>(vt);
    g_vt85IdxVal = idx ? *idx : -1;
}
static void vt88(ALMotionImp* m) { rVt88.calls++; rVt88.a0 = m; }
static void vt89(ALMotionImp* m, int32_t a, int32_t f) {
    rVt89.calls++; rVt89.a0 = m; rVt89.ai = a; rVt89.ai2 = f;
}
static ALMotionImp* vt90(ALMotionImp* m) {
    rVt90.calls++; rVt90.a0 = m;
    return static_cast<ALMotionImp*>(g_vt90Ret);
}
static void vt91(ALMotionImp* m, int32_t i) {
    rVt91.calls++; rVt91.a0 = m;
    g_vt91Args[g_vt91n < 16 ? g_vt91n : 15] = i;
    if (g_vt91n < 16) g_vt91n++;
}
static void vt92(ALMotionImp* m, int32_t i) {
    rVt92.calls++; rVt92.a0 = m; rVt92.ai = i;
}
static int32_t vt93(ALMotionImp* m, ALMotionImp* self = nullptr,
                    int32_t v = 0) {
    rVt93.calls++; rVt93.a0 = m; rVt93.a1 = self; rVt93.ai = v;
    return g_vt93Ret;
}
static int32_t vt97(ALMotionImp* m) {
    rVt97.calls++; rVt97.a0 = m; return g_vt97Ret;
}
static int32_t vt98(ALMotionImp* m, int32_t i) {
    rVt98.calls++; rVt98.a0 = m; rVt98.ai = i; return g_vt98Ret;
}
static int32_t vt99(ALMotionImp* m) {
    rVt99.calls++; rVt99.a0 = m; return g_vt99Ret;
}
static int32_t vt102(ALMotionImp* m, int32_t i) {
    rVt102.calls++; rVt102.a0 = m; rVt102.ai = i;
    return g_markerInfo[i < 0 || i >= 8 ? 0 : i];
}
static int32_t vt103(ALMotionImp* m) {
    rVt103.calls++; rVt103.a0 = m; return g_vt103Ret;
}
static int32_t vt104(ALMotionImp* m) {
    rVt104.calls++; rVt104.a0 = m; return g_vt104Ret;
}
static void vt125(ALMotionImp* m) { rVt125.calls++; rVt125.a0 = m; }
static void vt126(ALMotionImp* m) { rVt126.calls++; rVt126.a0 = m; }
static void vt129(ALMotionImp* m, int32_t v) {
    rVt129.calls++; rVt129.a0 = m; rVt129.ai = v;
}
static int32_t vt134(ALMotionImp* m) {
    rVt134.calls++; rVt134.a0 = m; return g_vt134Ret;
}

// Frame-list object slots.
static int32_t flCount(FrameListFixture* f) {
    rFlCount.calls++; rFlCount.a0 = f; return f->count;
}
static int32_t flClass(FrameListFixture* f, int32_t i) {
    rFlClass.calls++; rFlClass.a0 = f; rFlClass.ai = i;
    return f->classIDs[i];
}
static const char* flName(FrameListFixture* f, int32_t i) {
    rFlName.calls++; rFlName.a0 = f; rFlName.ai = i; return f->names[i];
}

// Body (handler) slots (the VT15/VT25 results come from the per-call queues).
static ALMotionImp* bvt13(ALMotionBody* b, ALNodeImp* node) {
    rBvt13.calls++; rBvt13.a0 = b; rBvt13.a1 = node;
    return static_cast<ALMotionImp*>(bodyOf(b)->vt13Ret);
}
static int32_t bvt15(ALMotionBody* b, int32_t target) {
    (void)b;
    g_vt15Targets[g_vt15n < 16 ? g_vt15n : 15] = target;
    if (g_vt15n < 16) g_vt15n++;
    const int32_t v =
        g_vt15Queue[g_vt15QueuePos < 16 ? g_vt15QueuePos : 15];
    if (g_vt15QueuePos < 16) g_vt15QueuePos++;
    return v;
}
static int32_t bvt22(ALMotionBody* b) {
    rBvt22.calls++; rBvt22.a0 = b; return bodyOf(b)->vt22Ret;
}
static int32_t bvt25(ALMotionBody* b, int32_t target, int32_t classID) {
    (void)b;
    g_vt25Targets[g_vt25n < 16 ? g_vt25n : 15] = target;
    if (g_vt25n < 16) g_vt25n++;
    g_vt25IDs[g_vt25IDn < 16 ? g_vt25IDn : 15] = classID;
    if (g_vt25IDn < 16) g_vt25IDn++;
    const int32_t v =
        g_vt25Queue[g_vt25QueuePos < 16 ? g_vt25QueuePos : 15];
    if (g_vt25QueuePos < 16) g_vt25QueuePos++;
    return v;
}

// Share-list slots.
static ALMotionImp* shvt14(ShareListFixture* sl, ALNodeImp* node) {
    rShvt14.calls++; rShvt14.a0 = sl; rShvt14.a1 = node;
    return static_cast<ALMotionImp*>(sl->vt14Ret);
}
static int32_t shvt26(ShareListFixture* sl) {
    rShvt26.calls++; rShvt26.a0 = sl; return sl->vt26Ret;
}

// Node slots (the fixture node vtable).
static void node85(ALNodeImp* n, ALMotionImp* m) {
    rNode85.calls++; rNode85.a0 = n; rNode85.a1 = m;
}
static void node86(ALNodeImp* n, ALMotionImp* m) {
    rNode86.calls++; rNode86.a0 = n; rNode86.a1 = m;
}
static void node87(ALNodeImp* n, ALMotionImp* m, int32_t pos) {
    rNode87.calls++; rNode87.a0 = n; rNode87.a1 = m; rNode87.ai = pos;
}
static void* node97(ALNodeImp* n) {
    rNode97.calls++; rNode97.a0 = n; return g_nodeVT97Ret;
}
static void* node131(ALNodeImp* n) {
    rNode131.calls++; rNode131.a0 = n; return g_nodeVT131Ret;
}
static void x95(Node97Obj* x, ALNodeImp* n) {
    rX95.calls++; rX95.a0 = x; rX95.a1 = n;
}

// Stream slots.
static void svt4(ALStreamImp* s) { rSvt4.calls++; rSvt4.a0 = s; }
static int32_t svt22(ALStreamImp* s) {
    rSvt22.calls++; rSvt22.a0 = s; return g_svt22Ret;
}
static void svt28(ALStreamImp* s) { rSvt28.calls++; rSvt28.a0 = s; }
static int32_t svt30(ALStreamImp* s) {
    rSvt30.calls++; rSvt30.a0 = s; return g_svt30Ret;
}

// Ref-object / interface / dummy-motion slots.
static int32_t refRelease(ALRefObj* r) {
    rRefRelease.calls++; rRefRelease.a0 = r; return g_refReleaseRet;
}
static int32_t intfRelease(void* old) {
    rIntfRelease.calls++; rIntfRelease.a0 = old; return g_intfReleaseRet;
}
static int32_t dummyD0(ALMotionImp* m) {
    rDummyD0.calls++; rDummyD0.a0 = m; return g_dummyD0Ret;
}

// ══ The fixture vtables ═════════════════════════════════════════════════════
static void* g_motionVT[256] = {};
static void* g_frameListVT[64] = {};
static void* g_bodyVT[64] = {};
static void* g_shareVT[64] = {};
static void* g_nodeVT[256] = {};
static void* g_xVT[128] = {};
static void* g_streamVT[64] = {};
static void* g_refVT[16] = {};
static void* g_intfVT[16] = {};
static void* g_dummyMotionVT[16] = {};
static void bindVT() {
    g_motionVT[0x100 / 4] = reinterpret_cast<void*>(&vt64);
    g_motionVT[0xcc / 4]  = reinterpret_cast<void*>(&vt51);
    g_motionVT[0x108 / 4] = reinterpret_cast<void*>(&vt66);
    g_motionVT[0x130 / 4] = reinterpret_cast<void*>(&vt76);
    g_motionVT[0x148 / 4] = reinterpret_cast<void*>(&vt82);
    g_motionVT[0x154 / 4] = reinterpret_cast<void*>(&vt85);
    g_motionVT[0x160 / 4] = reinterpret_cast<void*>(&vt88);
    g_motionVT[0x164 / 4] = reinterpret_cast<void*>(&vt89);
    g_motionVT[0x168 / 4] = reinterpret_cast<void*>(&vt90);
    g_motionVT[0x16c / 4] = reinterpret_cast<void*>(&vt91);
    g_motionVT[0x170 / 4] = reinterpret_cast<void*>(&vt92);
    g_motionVT[0x174 / 4] = reinterpret_cast<void*>(&vt93);
    g_motionVT[0x184 / 4] = reinterpret_cast<void*>(&vt97);
    g_motionVT[0x188 / 4] = reinterpret_cast<void*>(&vt98);
    g_motionVT[0x18c / 4] = reinterpret_cast<void*>(&vt99);
    g_motionVT[0x198 / 4] = reinterpret_cast<void*>(&vt102);
    g_motionVT[0x19c / 4] = reinterpret_cast<void*>(&vt103);
    g_motionVT[0x1a0 / 4] = reinterpret_cast<void*>(&vt104);
    g_motionVT[0x1f4 / 4] = reinterpret_cast<void*>(&vt125);
    g_motionVT[0x1f8 / 4] = reinterpret_cast<void*>(&vt126);
    g_motionVT[0x204 / 4] = reinterpret_cast<void*>(&vt129);
    g_motionVT[0x218 / 4] = reinterpret_cast<void*>(&vt134);
    g_frameListVT[0x40 / 4] = reinterpret_cast<void*>(&flCount);
    g_frameListVT[0x44 / 4] = reinterpret_cast<void*>(&flClass);
    g_frameListVT[0x48 / 4] = reinterpret_cast<void*>(&flName);
    g_bodyVT[0x34 / 4] = reinterpret_cast<void*>(&bvt13);
    g_bodyVT[0x3c / 4] = reinterpret_cast<void*>(&bvt15);
    g_bodyVT[0x58 / 4] = reinterpret_cast<void*>(&bvt22);
    g_bodyVT[0x64 / 4] = reinterpret_cast<void*>(&bvt25);
    g_shareVT[0x38 / 4] = reinterpret_cast<void*>(&shvt14);
    g_shareVT[0x68 / 4] = reinterpret_cast<void*>(&shvt26);
    g_nodeVT[0x154 / 4] = reinterpret_cast<void*>(&node85);
    g_nodeVT[0x158 / 4] = reinterpret_cast<void*>(&node86);
    g_nodeVT[0x15c / 4] = reinterpret_cast<void*>(&node87);
    g_nodeVT[0x184 / 4] = reinterpret_cast<void*>(&node97);
    g_nodeVT[0x20c / 4] = reinterpret_cast<void*>(&node131);
    g_xVT[0x17c / 4]    = reinterpret_cast<void*>(&x95);
    g_streamVT[0x10 / 4] = reinterpret_cast<void*>(&svt4);
    g_streamVT[0x58 / 4] = reinterpret_cast<void*>(&svt22);
    g_streamVT[0x70 / 4] = reinterpret_cast<void*>(&svt28);
    g_streamVT[0x78 / 4] = reinterpret_cast<void*>(&svt30);
    g_refVT[0x10 / 4]    = reinterpret_cast<void*>(&refRelease);
    g_intfVT[0x04 / 4]   = reinterpret_cast<void*>(&intfRelease);
    g_dummyMotionVT[0x08 / 4] = reinterpret_cast<void*>(&dummyD0);
}

// ══ Seams (the port declares them `inline` in the header — the definitions
// ══ live here, in the same namespace). ═════════════════════════════════════
namespace dgf { namespace gfx { namespace al {
// The propbind's AddProp trampoline (installed by the ALPropBind_Ctor seam).
static void propAddPropRecord(void* self, void* prop) {
    rAddProp.calls++; rAddProp.a0 = self; rAddProp.a1 = prop;
}
inline void* ALMotionNew(size_t size, const char* file, uint32_t line) {
    void* p = ::operator new(128);  // generous: covers the 64-bit ALMotionImp
    g_newLog[g_newLogN < 16 ? g_newLogN : 15] = {size, file, line, p};
    if (g_newLogN < 16) g_newLogN++;
    return p;
}
inline void ALMotionNewDelete(void* p) {
    rNewDelete.calls++; rNewDelete.a0 = p;
    ::operator delete(p);
}
inline void ALFrameControllerImp_Ctor(ALMotionImp* m, void* propbind,
                                      const uint32_t* fixnum) {
    rFrameCtor.calls++; rFrameCtor.a0 = m; rFrameCtor.a1 = propbind;
    rFrameCtor.ai = (fixnum != nullptr) ? static_cast<int32_t>(*fixnum) : -1;
}
inline void ALControllerImp_Ctor(ALMotionImp* m, const ALMotionImp* src) {
    rCtrlCtor.calls++;
    rCtrlCtor.a0 = m;
    rCtrlCtor.a1 = reinterpret_cast<void*>(const_cast<ALMotionImp*>(src));
}
inline void ALControllerImp_Sleep(ALMotionImp* m) {
    rSleep.calls++; rSleep.a0 = m;
}
inline void ALControllerImp_D1(ALMotionImp* m) {
    rCtrlD1.calls++; rCtrlD1.a0 = m;
}
inline void ALFrameControllerImp_CreateMasterPropBind() {
    rMasterPropBind.calls++;
    g_frameControllerPropBind = &g_masterPropBindSentinel;
}
inline void ALNodeImp_AddController(ALNodeImp* node, ALMotionImp* m) {
    rAddController.calls++; rAddController.a0 = node; rAddController.a1 = m;
}
inline void ALNodeImp_SetMotion(ALNodeImp* node, void* motion) {
    rSetMotion.calls++; rSetMotion.a0 = node; rSetMotion.a1 = motion;
}
inline void* ALShareList_FindType(uint32_t type) {
    rShareFindType.calls++; rShareFindType.ai = type;
    return g_shareFindTypeResult;
}
inline void* ALShareList_FindName(const char* name) {
    rShareFindName.calls++;
    rShareFindName.a0 = reinterpret_cast<void*>(const_cast<char*>(name));
    return g_shareFindNameResult;
}
inline void ALArchiveSearchBuffer_Ctor(ALArchiveSearchBuffer* b) {
    rBufCtor.calls++; rBufCtor.a0 = b;
}
inline void ALArchiveSearchBuffer_Dtor(ALArchiveSearchBuffer* b) {
    rBufDtor.calls++; rBufDtor.a0 = b;
}
static ALStreamImp* popStream() {
    ALStreamImp* s =
        (g_streamQueuePos < 8) ? g_streamQueue[g_streamQueuePos] : nullptr;
    g_streamQueuePos++;
    return s;
}
inline ALStreamImp* ALArchiveImp_FindFirst(ALArchiveSearchBuffer* b,
                                           int32_t attr) {
    rFindFirst.calls++; rFindFirst.a0 = b; rFindFirst.ai = attr;
    return popStream();
}
inline ALStreamImp* ALArchiveImp_FindNext(ALArchiveSearchBuffer* b,
                                          int32_t attr) {
    rFindNext.calls++; rFindNext.a0 = b; rFindNext.ai = attr;
    return popStream();
}
inline void ALStreamImp_Decode(ALStreamImp* s) {
    rDecode.calls++; rDecode.a0 = s;
}
inline ALStreamImp* ALStreamImp_CreateTry(const char* name,
                                          ALStreamImp* extList, uint32_t n,
                                          int32_t attr) {
    rCreateTryStream.calls++;
    g_createTryStreamName = name;
    g_createTryStreamExt = extList;
    g_createTryStreamN = n;
    g_createTryStreamAttr = attr;
    return g_createTryStreamResult;
}
inline void ALUpdaterImp_PostMessage(ALNodeImp* node, ALParamMessage* msg) {
    rPostMessage.calls++; rPostMessage.a0 = node; rPostMessage.a1 = msg;
}
inline void ALUpdaterImp_DestroySafe(ALNodeImp* node) {
    rDestroySafe.calls++; rDestroySafe.a0 = node;
}
inline void ALPropBind_Ctor(void* propbind, const void* master) {
    rPropBindCtor.calls++; rPropBindCtor.a0 = propbind;
    rPropBindCtor.a1 = const_cast<void*>(master);
    // The original Ctor installs the AddProp function pointer (+0x54).
    static_cast<ALChildPropBind*>(propbind)->addProp = &propAddPropRecord;
}
inline void ALPropImp_Ctor(void* p, const char* name, uint32_t id,
                           uint32_t) {
    rPropImpCtor.calls++; rPropImpCtor.a0 = p;
    if (g_propN < 8) {
        g_propNames[g_propN] = name;
        g_propIDs[g_propN] = id;
        g_propN++;
    }
}
inline void ALShareObjectImp_SetID(void* p, int32_t id) {
    rSetID.calls++; rSetID.a0 = p; rSetID.ai = id;
}
inline void ALChildPropBind_RegisterDtor(void* propbind) {
    rRegisterDtor.calls++; rRegisterDtor.a0 = propbind;
}

}}}  // namespace dgf::gfx::al

// ══ The fixture objects ═════════════════════════════════════════════════════
static ALNodeImp g_node{};  // the fixture node (zeroed; vtable bound in main)

static BodyFixture      g_bodyA{}, g_bodyB{};
static ShareListFixture g_shareFix{};
static FrameListFixture g_frameList{};
static ALStreamImp      g_s1{}, g_s2{}, g_s3{}, g_s4{}, g_s5{}, g_s7{},
    g_s8{};
static ALStreamImp      g_extListFix{};
static ALRefObj         g_refFix{};
static ALMotionInterface g_oldIntf{};
static uint8_t g_createdBuf1[0x60], g_createdBuf2[0x60];
static ALMotionImp* createdFix(int which) {
    uint8_t* b = (which == 1) ? g_createdBuf1 : g_createdBuf2;
    std::memset(b, 0, 0x60);
    ALMotionImp* m = reinterpret_cast<ALMotionImp*>(b);
    m->vtable = g_motionVT;
    return m;
}

// A motion object via the class ctors (the seams run; the buffer is zeroed
// first so the ctor1 `old = flags` read is defined).
static ALMotionImp* makeMotionRaw(ALNodeImp* node, uint8_t preFlags = 0) {
    void* mem = ::operator new(0x60);
    std::memset(mem, 0, 0x60);
    if (preFlags != 0)
        *reinterpret_cast<volatile uint8_t*>(static_cast<uint8_t*>(mem) +
                                             offsetof(ALMotionImp, flags)) =
            preFlags;
    return new (mem) ALMotionImp(node);
}
static ALMotionImp* makeMotionCopyRaw(const ALMotionImp* src,
                                      ALNodeImp* node) {
    void* mem = ::operator new(0x60);
    std::memset(mem, 0, 0x60);
    return new (mem) ALMotionImp(src, node);
}
static ALMotionImp* makeMotionBuffer(const void* vtable) {
    void* mem = ::operator new(0x60);
    std::memset(mem, 0, 0x60);
    ALMotionImp* m = static_cast<ALMotionImp*>(mem);
    m->vtable = vtable;
    return m;
}
static void resetState() {
    static Rec* recs[] = {
        &rFrameCtor, &rCtrlCtor, &rSleep, &rCtrlD1, &rMasterPropBind,
        &rAddController, &rSetMotion, &rShareFindType, &rShareFindName,
        &rBufCtor, &rBufDtor, &rFindFirst, &rFindNext, &rDecode,
        &rCreateTryStream, &rPostMessage, &rDestroySafe, &rPropBindCtor,
        &rPropImpCtor, &rSetID, &rRegisterDtor, &rAddProp, &rNewDelete,
        &rVt64, &rVt51, &rVt66, &rVt76, &rVt82, &rVt85, &rVt88, &rVt89,
        &rVt90, &rVt91, &rVt92, &rVt93, &rVt97, &rVt98, &rVt99, &rVt102,
        &rVt103, &rVt104, &rVt125, &rVt126, &rVt129, &rVt134, &rFlCount,
        &rFlClass, &rFlName, &rBvt13, &rBvt22, &rShvt14, &rShvt26, &rNode85,
        &rNode86, &rNode87, &rNode97, &rNode131, &rX95, &rRefRelease,
        &rIntfRelease, &rDummyD0, &rSvt4, &rSvt22, &rSvt28, &rSvt30,
    };
    for (Rec* r : recs) *r = Rec{};
    g_newLogN = 0;
    g_streamQueuePos = 0;
    std::memset(g_streamQueue, 0, sizeof(g_streamQueue));
    g_vt15n = 0;
    g_vt25n = 0;
    g_vt25IDn = 0;
    g_vt91n = 0;
    g_vt82n = 0;
    g_propN = 0;
    std::memset(g_vt15Queue, 0, sizeof(g_vt15Queue));
    g_vt15QueuePos = 0;
    std::memset(g_vt25Queue, 0, sizeof(g_vt25Queue));
    g_vt25QueuePos = 0;
    g_shareFindTypeResult = nullptr;
    g_shareFindNameResult = nullptr;
    g_createTryStreamResult = nullptr;
    g_vt51Ret = nullptr;
    g_vt90Ret = nullptr;
    g_nodeVT97Ret = nullptr;
    g_nodeVT131Ret = nullptr;
    g_vt64Ret = 0;
    g_vt76Ret = 0;
    g_vt93Ret = 0;
    g_vt97Ret = 0;
    g_vt98Ret = 0;
    g_vt99Ret = 0;
    g_vt103Ret = 0;
    g_vt104Ret = 0;
    g_vt134Ret = 0;
    g_refReleaseRet = 0;
    g_intfReleaseRet = 0;
    g_dummyD0Ret = 0;
    g_svt22Ret = 0;
    g_svt30Ret = 1;
    std::memset(g_markerInfo, 0, sizeof(g_markerInfo));
    g_motionHandlerCount = 0;
    std::memset(g_motionHandlers, 0, sizeof(g_motionHandlers));
    g_currentUpdateMotion = nullptr;
    g_updateAddFrame = 0x1000;
    g_msgGlobalUseCount = 0;
    // The node's 0x14 gate word (the TickTail clears bit 22) + the 0x74
    // "current motion" word (the D1 SetMotion gate).
    *reinterpret_cast<uint32_t*>(reinterpret_cast<uint8_t*>(&g_node) + 0x14) =
        0;
    *reinterpret_cast<ALMotionImp**>(
        reinterpret_cast<uint8_t*>(&g_node) + 0x74) = nullptr;
}

// A stream with the fixture vtable + given flags/parent.
static void setStream(ALStreamImp* s, uint8_t flags, int32_t parent) {
    s->vtable = g_streamVT;
    s->flags = flags;
    s->parentArchive = parent;
}

// The full "archive match" setup: one handler (bodyA), one stream, VT15 = 1,
// VT25 = vt25val. (Call AFTER resetState; each case stays self-contained.)
static void setupArchiveMatch(ALStreamImp* s, uint8_t flags, int32_t pa,
                              int32_t vt25val) {
    setStream(s, flags, pa);
    g_streamQueue[0] = s;
    g_bodyA.vtable = g_bodyVT;
    g_motionHandlers[0] = bodyPtr(&g_bodyA);
    g_motionHandlerCount = 1;
    g_vt15Queue[0] = 1;
    g_vt25Queue[0] = vt25val;
}

// ══ The test groups ═════════════════════════════════════════════════════════
static void testCtors() {
    resetState();
    // Ctor #1 (node != null): the field setup + the flag mask.
    ALMotionImp* m = makeMotionRaw(&g_node);
    CHECK(m->vtable == g_vtableALMotionImp);
    CHECK(m->f3c == 0);
    CHECK(m->f3e == 0);
    CHECK(m->frameCur == 0);
    CHECK(m->framePrev == 0);
    CHECK(m->f44 == 0);
    CHECK(m->flags == 0x22);  // zero pre-flags: ((0 & 0xc0) | 0x22) & 0xbf
    CHECK(m->frameDelta == 0x1000);
    CHECK(m->framePos == 0);
    CHECK(m->framePosNew == 0);
    CHECK(m->f58 == nullptr);
    // ctor1 does NOT store the node field (the engine attach
    // path writes it; the port preserves that).
    CHECK(rFrameCtor.calls == 1);
    CHECK(rFrameCtor.a0 == m);
    CHECK(rFrameCtor.a1 == g_motionPropBind);  // null before Init
    CHECK(rFrameCtor.ai == 0xe0000);
    CHECK(rAddController.calls == 1);
    CHECK(rAddController.a0 == &g_node);
    CHECK(rAddController.a1 == m);
    CHECK(rSleep.calls == 1);
    CHECK(rSleep.a0 == m);
    // The flag mask with pre-flags 0x80 (bit 7): (0x80 | 0x22) & 0xbf = 0xa2.
    resetState();
    ALMotionImp* m2 = makeMotionRaw(nullptr, 0x80);
    CHECK(m2->flags == 0xa2);
    CHECK(rAddController.calls == 0);  // node == nullptr
    CHECK(rSleep.calls == 1);
    // Pre-flags 0x40 (bit 6): the mask's & 0xbf clears bit 6 -> 0x22.
    resetState();
    ALMotionImp* m3 = makeMotionRaw(nullptr, 0x40);
    CHECK(m3->flags == 0x22);

    // Ctor #2 (copy): the bit-by-bit flag copy + the sleep gate.
    resetState();
    ALMotionImp* src = makeMotionRaw(nullptr);
    src->flags = 0xCA;  // 0b1100_1010
    src->f3c = 0x11;
    src->f3e = 0x22;
    src->frameCur = 0x33;
    src->framePrev = 0x44;
    src->f44 = 0x55;
    src->frameDelta = 0x1234;
    src->framePos = 0x5678;
    src->framePosNew = 0x9abc;
    src->f58 = &g_refFix;
    ALMotionImp* cp = makeMotionCopyRaw(src, nullptr);
    // f = (pre & 0xfe) | src.b1<<1 | src.b2<<2 | 8 | src.b4<<4 | src.b5<<5 |
    //     src.b6<<6; pre = 0; 0xCA has b1 = b3 = b6 = b7 -> 0x02 | 0x08 |
    //     0x40 = 0x4a.
    CHECK(cp->flags == 0x4a);
    CHECK(cp->f3c == 0x11);
    CHECK(cp->f3e == 0x22);
    CHECK(cp->frameCur == 0x33);
    CHECK(cp->framePrev == 0x44);
    CHECK(cp->f44 == 0x55);
    CHECK(cp->frameDelta == 0x1234);
    CHECK(cp->framePos == 0x5678);
    CHECK(cp->framePosNew == 0x9abc);
    CHECK(cp->f58 == &g_refFix);
    CHECK(cp->vtable == g_vtableALMotionImp);
    CHECK(rCtrlCtor.calls == 1);
    CHECK(rCtrlCtor.a0 == cp);
    CHECK(rCtrlCtor.a1 == src);
    CHECK(rVt64.calls == 1);  // the gate (src's vt[0x100/4])
    CHECK(rSleep.calls == 1);  // only src's ctor slept (gate 0 -> no sleep)
    // The gate nonzero -> Sleep (cbnz r0 @ 0x270a0c).
    resetState();
    ALMotionImp* src2 = makeMotionRaw(nullptr);
    resetState();
    g_vt64Ret = 1;
    ALMotionImp* cp2 = makeMotionCopyRaw(src2, nullptr);
    CHECK(rVt64.calls == 1);
    CHECK(rSleep.calls == 1);  // the copy ctor slept
    CHECK(rSleep.a0 == cp2);
}

static void testDtors() {
    resetState();
    ALMotionImp* m = makeMotionRaw(&g_node);
    m->node = &g_node;
    m->f58 = &g_refFix;
    g_refReleaseRet = 0x11;
    g_currentUpdateMotion = m;
    *reinterpret_cast<ALMotionImp**>(reinterpret_cast<uint8_t*>(&g_node) +
                                     0x74) = m;
    ALMotionImp* r = m->Dtor1();
    CHECK(r == m);
    CHECK(m->vtable == g_vtableMotionBase);  // the final re-point
    CHECK(g_currentUpdateMotion == nullptr);
    CHECK(rSleep.calls == 2);  // the ctor + Dtor1
    CHECK(rRefRelease.calls == 1);
    CHECK(rRefRelease.a0 == &g_refFix);
    CHECK(rSetMotion.calls == 1);  // f3c == 0 && *(node+0x74) == m
    CHECK(rSetMotion.a0 == &g_node);
    CHECK(rSetMotion.a1 == g_dummyMotion);  // null before Init
    CHECK(rCtrlD1.calls == 1);
    CHECK(rCtrlD1.a0 == m);
    // f3c != 0: no SetMotion.
    resetState();
    ALMotionImp* m2 = makeMotionRaw(&g_node);
    m2->f3c = 7;
    *reinterpret_cast<ALMotionImp**>(reinterpret_cast<uint8_t*>(&g_node) +
                                     0x74) = m2;
    m2->Dtor1();
    CHECK(rSetMotion.calls == 0);
    // The node's 0x74 != m: no SetMotion.
    resetState();
    ALMotionImp* m3 = makeMotionRaw(&g_node);
    m3->node = &g_node;
    ALMotionImp* other = makeMotionRaw(nullptr);
    *reinterpret_cast<ALMotionImp**>(reinterpret_cast<uint8_t*>(&g_node) +
                                     0x74) = other;
    m3->Dtor1();
    CHECK(rSetMotion.calls == 0);
    // D0 = D1 + ALMotionNewDelete.
    resetState();
    ALMotionImp* m4 = makeMotionRaw(nullptr);
    m4->node = &g_node;
    m4->Dtor0();
    CHECK(rCtrlD1.calls == 1);
    CHECK(rNewDelete.calls == 1);
    CHECK(rNewDelete.a0 == m4);
}

static void testTick() {
    // T1: Path B, in range, the loop-around end (4 VT76 calls).
    resetState();
    ALMotionImp* m = makeMotionRaw(&g_node);
    m->node = &g_node;
    m->frameDelta = 0x1000;
    m->framePos = 0;
    g_vt76Ret = 1;
    int32_t r = m->Tick();
    CHECK(r == 1);
    CHECK(m->flags == 0x2a);  // 0x22 | 8
    // advance = Fold12(0x1000, 0x1000) = 0x1000; framePos = 0x1000 -
    // Shift12(1); framePosNew = 0 - Shift12(1).
    CHECK(m->framePos == 0);
    CHECK(m->framePosNew == -0x1000);
    CHECK(m->framePrev == 0);
    CHECK(rVt76.calls == 4);
    CHECK(rNode87.calls == 1);
    CHECK(rNode87.a0 == &g_node);
    CHECK(rNode87.a1 == m);
    CHECK(rNode87.ai == -0x1000);  // NodeVT87_3(node, this, newpos)
    // T2: Path B, delta < 0 -> TickWrapNeg.
    resetState();
    ALMotionImp* m2 = makeMotionRaw(&g_node);
    m2->node = &g_node;
    m2->frameDelta = -0x1000;
    m2->framePos = 0;
    g_vt76Ret = 1;
    r = m2->Tick();
    CHECK(r == 1);
    // advance = Fold12(-0x1000, 0x1000) = -0x1000; TickWrapNeg:
    // framePos = -0x1000 + Shift12(1); framePosNew = 0 + Shift12(1).
    CHECK(m2->framePos == 0);
    CHECK(m2->framePosNew == 0x1000);
    CHECK(rVt76.calls == 3);
    CHECK(rNode87.calls == 1);
    CHECK(rNode87.ai == 0x1000);
    // T3: Path A (bit 1 clear), in range -> TickNegTail -> 1.
    resetState();
    ALMotionImp* m3 = makeMotionRaw(&g_node);
    m3->node = &g_node;
    m3->flags = 0x20;
    m3->frameDelta = 0x1000;
    m3->framePos = 0;
    g_vt76Ret = 2;
    r = m3->Tick();
    CHECK(r == 1);
    CHECK(m3->flags == 0x28);
    CHECK(m3->framePos == 0x1000);  // the advance
    CHECK(rVt76.calls == 1);
    CHECK(rNode87.calls == 0);
    CHECK(rVt66.calls == 0);
    // T4: Path A, out of range -> TickTail (the finish path).
    resetState();
    ALMotionImp* m4 = makeMotionRaw(&g_node);
    m4->node = &g_node;
    m4->flags = 0x20;
    m4->frameDelta = 0x1000;
    m4->framePos = 0x3000;
    g_vt76Ret = 2;
    g_nodeVT97Ret = &g_node97Obj;
    *reinterpret_cast<uint32_t*>(reinterpret_cast<uint8_t*>(&g_node) + 0x14) =
        0x400000;
    r = m4->Tick();
    CHECK(r == 1);
    CHECK(m4->framePos == 0x2000);  // Shift12(vt76)
    CHECK(rVt76.calls == 2);
    CHECK(rVt66.calls == 1);
    CHECK(rPostMessage.calls == 1);
    CHECK(rPostMessage.a0 == &g_node);
    ALParamMessage* msg = static_cast<ALParamMessage*>(rPostMessage.a1);
    CHECK(msg != nullptr);
    if (msg != nullptr) {
        CHECK(msg->vtable == g_vtableParamMessage);
        CHECK(msg->handler == g_updateFramePtr);
        CHECK(msg->updater == &g_node);
        CHECK(msg->flags == 0x80030000u);
        CHECK(msg->w0c == 0);
        CHECK(msg->w18 == 0);
        CHECK(msg->w20 == 0);
        CHECK(msg->b26 == 0);
        CHECK(msg->w28 == 0);
        CHECK(msg->w2c == 0);
        CHECK(msg->w30 == 0);
    }
    CHECK(g_msgGlobalUseCount == 1);
    CHECK(g_newLogN == 1);
    CHECK(g_newLog[0].size == 0x34);
    CHECK(g_newLog[0].file == kFileALUpdaterImp);
    CHECK(g_newLog[0].line == 0x1cc);
    CHECK(*reinterpret_cast<uint32_t*>(
              reinterpret_cast<uint8_t*>(&g_node) + 0x14) == 0);
    CHECK(rNode87.calls == 1);  // the 2-arg NodeVT87_2 (pos not asserted)
    CHECK(rNode87.a0 == &g_node);
    CHECK(rNode87.a1 == m4);
    CHECK(rX95.calls == 1);  // NodeVT97 -> x->vt[0x17c/4](x, node)
    CHECK(rX95.a0 == &g_node97Obj);
    CHECK(rX95.a1 == &g_node);
    CHECK(rDestroySafe.calls == 0);
    // T4b: the 0x14 word with bit 23 set -> NodeVT131 null -> 1.
    resetState();
    ALMotionImp* m5 = makeMotionRaw(&g_node);
    m5->node = &g_node;
    m5->flags = 0x20;
    m5->frameDelta = 0x1000;
    m5->framePos = 0x3000;
    g_vt76Ret = 2;
    g_nodeVT97Ret = &g_node97Obj;
    g_nodeVT131Ret = nullptr;
    *reinterpret_cast<uint32_t*>(reinterpret_cast<uint8_t*>(&g_node) + 0x14) =
        0x800000;
    r = m5->Tick();
    CHECK(r == 1);
    CHECK(rNode131.calls == 1);
    CHECK(rDestroySafe.calls == 0);
    // T4c: NodeVT131 non-null -> DestroySafe -> 0.
    resetState();
    ALMotionImp* m6 = makeMotionRaw(&g_node);
    m6->node = &g_node;
    m6->flags = 0x20;
    m6->frameDelta = 0x1000;
    m6->framePos = 0x3000;
    g_vt76Ret = 2;
    g_nodeVT97Ret = &g_node97Obj;
    g_nodeVT131Ret = reinterpret_cast<void*>(0xdead0001);
    *reinterpret_cast<uint32_t*>(reinterpret_cast<uint8_t*>(&g_node) + 0x14) =
        0x800000;
    r = m6->Tick();
    CHECK(r == 0);
    CHECK(rDestroySafe.calls == 1);
    CHECK(rDestroySafe.a0 == &g_node);
    // T5: Path A, delta < 0, framePos < 0 after the advance -> TickTail.
    resetState();
    ALMotionImp* m7 = makeMotionRaw(&g_node);
    m7->node = &g_node;
    m7->flags = 0x20;
    m7->frameDelta = -0x1000;
    m7->framePos = 0;
    g_vt76Ret = 2;
    g_nodeVT97Ret = &g_node97Obj;
    r = m7->Tick();
    // framePos = 0 + Fold12(-0x1000, 0x1000) = -0x1000 < 0 -> TickTail:
    // frameDelta <= 0 -> framePos = 0.
    CHECK(r == 1);
    CHECK(m7->framePos == 0);
    CHECK(rVt76.calls == 0);
    CHECK(rVt66.calls == 1);
}

static void testDoUpdate() {
    resetState();
    ALMotionImp* m = makeMotionRaw(nullptr);
    m->flags = 0x18;
    m->DoUpdate();
    CHECK(g_currentUpdateMotion == m);
    CHECK(rVt89.calls == 1);
    CHECK(rVt89.a0 == m);
    CHECK(rVt89.ai == 0);
    CHECK(rVt89.ai2 == 0x18);
    CHECK(rVt88.calls == 1);
    resetState();
    ALMotionImp* m2 = makeMotionRaw(nullptr);
    m2->flags = 0;
    m2->DoUpdate();
    CHECK(rVt89.calls == 0);
    CHECK(rVt88.calls == 1);
}

static void testSkipPass() {
    // SkipLoop: the jump marker at i = 2 (0xff81 & 0xfff0 == 0xff80).
    resetState();
    ALMotionImp* m = makeMotionRaw(nullptr);
    g_vt104Ret = 3;
    g_vt103Ret = 0;
    g_markerInfo[1] = 0x1234;
    g_markerInfo[2] = 0xff81;
    g_vt98Ret = 0x99;
    int32_t r = m->SkipLoop();
    CHECK(r == 0x99);
    CHECK(rVt98.calls == 1);
    CHECK(rVt98.ai == 2);
    CHECK(rVt102.calls == 2);
    // No jump: i runs 1..count (inclusive), returns the current marker.
    resetState();
    g_vt104Ret = 3;
    g_markerInfo[1] = 5;
    g_markerInfo[2] = 6;
    g_markerInfo[3] = 7;
    r = m->SkipLoop();
    CHECK(r == 0);  // g_vt103Ret
    CHECK(rVt98.calls == 0);
    CHECK(rVt102.calls == 3);
    // The current marker as the start: result = 2, jump at i = 3.
    resetState();
    g_vt104Ret = 3;
    g_vt103Ret = 2;
    std::memset(g_markerInfo, 0, sizeof(g_markerInfo));
    g_markerInfo[3] = 0xff80;
    r = m->SkipLoop();
    CHECK(r == g_vt98Ret);
    CHECK(rVt98.ai == 3);
    // PassLoop: flags |= 4.
    resetState();
    ALMotionImp* m2 = makeMotionRaw(nullptr);
    m2->flags = 0x22;
    m2->PassLoop();
    CHECK(m2->flags == 0x26);
}

static void testJumpSeek() {
    // JumpMarkerID: vt97 -> vt51 -> vt93_3(body, this, framePrev);
    // framePrev = frameCur; return vt97.
    resetState();
    ALMotionImp* m = makeMotionRaw(nullptr);
    ALMotionImp* body = makeMotionBuffer(g_motionVT);
    g_vt97Ret = 7;
    g_vt51Ret = body;
    m->frameCur = 0x11;
    m->framePrev = 0x22;
    int32_t r = m->JumpMarkerID(0x12345678);  // the arg is unused
    CHECK(r == 7);
    CHECK(rVt51.calls == 1);
    CHECK(rVt93.calls == 1);
    CHECK(rVt93.a0 == body);
    CHECK(rVt93.a1 == m);
    CHECK(rVt93.ai == 0x22);  // framePrev (before the copy)
    CHECK(m->framePrev == 0x11);
    // JumpMarkerIndex: the same with vt99.
    resetState();
    g_vt99Ret = 9;
    g_vt51Ret = body;
    r = m->JumpMarkerIndex(0);
    CHECK(r == 9);
    CHECK(rVt93.calls == 1);
    CHECK(m->framePrev == 0x11);
    // SeekMarkerID: idx != 0 -> 0; idx == 0 -> vt85(this, &idx, vtable) -> 1.
    resetState();
    int32_t s = m->SeekMarkerID(5);
    CHECK(s == 0);
    CHECK(rVt85.calls == 0);
    s = m->SeekMarkerID(0);
    CHECK(s == 1);
    CHECK(rVt85.calls == 1);
    CHECK(rVt85.a0 == m);
    CHECK(rVt85.a2 == m->vtable);  // the third arg is the vtable itself
    CHECK(g_vt85IdxVal == 0);  // idx value captured during the call (not the stale pointer)
    s = m->SeekMarkerIndex(0);
    CHECK(s == 1);
    CHECK(rVt85.calls == 2);
}

static void testCreateIntf() {
    resetState();
    ALMotionImp* m = makeMotionRaw(nullptr);
    void* r = m->CreateIntf();
    CHECK(r == nullptr);  // no old interface -> release result 0
    CHECK(g_newLogN == 1);
    CHECK(g_newLog[0].size == 8);
    CHECK(g_newLog[0].file == kFileALMotion);
    CHECK(g_newLog[0].line == 0x3a8);
    ALMotionInterface* ni = static_cast<ALMotionInterface*>(g_newLog[0].ptr);
    CHECK(m->intf == ni);
    CHECK(ni->owner == m);
    CHECK(ni->vtable == g_vtableMotionIntf);  // the final store wins
    CHECK(rIntfRelease.calls == 0);
    // The second call releases the old interface (vt[0x04/4]).
    g_oldIntf.vtable = g_intfVT;
    g_intfReleaseRet = 0x42;
    m->intf = &g_oldIntf;
    r = m->CreateIntf();
    CHECK(r == reinterpret_cast<void*>(0x42));
    CHECK(rIntfRelease.calls == 1);
    CHECK(rIntfRelease.a0 == &g_oldIntf);
    CHECK(m->intf != &g_oldIntf);
    CHECK(m->intf->vtable == g_vtableMotionIntf);
    CHECK(m->intf->owner == m);
}

static void testInitExit() {
    resetState();
    g_motionPropBind = nullptr;
    g_frameControllerPropBind = nullptr;
    g_childPropMotion = nullptr;
    g_useMotionBodyCount = 0;
    g_dummyBody = nullptr;
    g_dummyBodyAliasA = nullptr;
    g_dummyBodyAliasB = nullptr;
    g_dummyMotion = nullptr;
    g_dummyBlendMotion = nullptr;
    g_motionHandlerCount = 0;

    ALMotionImp::Init();

    CHECK(g_motionPropBind != nullptr);
    CHECK(rMasterPropBind.calls == 1);
    CHECK(g_frameControllerPropBind == &g_masterPropBindSentinel);
    CHECK(rPropBindCtor.calls == 1);
    CHECK(rPropBindCtor.a0 == g_motionPropBind);
    CHECK(rPropBindCtor.a1 == &g_masterPropBindSentinel);
    CHECK(static_cast<ALChildPropBind*>(g_motionPropBind)->vtable ==
          g_vtableChildPropBind);
    // The alloc sequence (size, file, line).
    CHECK(g_newLogN == 6);
    CHECK(g_newLog[0].size == 0x1c);
    CHECK(g_newLog[0].file == kFileALPropSetImp);
    CHECK(g_newLog[0].line == 0x2c4);
    CHECK(g_newLog[1].size == 0x1c);
    CHECK(g_newLog[1].file == kFileALMotion);
    CHECK(g_newLog[1].line == 0xc3);
    CHECK(g_newLog[2].size == 0x1c);
    CHECK(g_newLog[2].line == 0xc5);
    CHECK(g_newLog[3].size == 0x2c);
    CHECK(g_newLog[3].line == 0xd4);
    CHECK(g_newLog[4].size == 0x5c);
    CHECK(g_newLog[4].line == 0xd9);
    CHECK(g_newLog[5].size == 0x5c);
    CHECK(g_newLog[5].line == 0xdb);
    // The prop ctor sequence.
    CHECK(rPropImpCtor.calls == 3);
    CHECK(g_propNames[0] != nullptr &&
          std::strcmp(g_propNames[0], "Motion") == 0);
    CHECK(g_propIDs[0] == 0x4519c4);
    CHECK(g_propNames[1] != nullptr &&
          std::strcmp(g_propNames[1], "Speed") == 0);
    CHECK(g_propIDs[1] == 0x4519d4);
    CHECK(g_propNames[2] != nullptr &&
          std::strcmp(g_propNames[2], "BlendWeight") == 0);
    CHECK(g_propIDs[2] == 0x4519f0);
    // The Motion prop: the vtable store + the ChildPropMotion global.
    CHECK(g_childPropMotion == g_newLog[0].ptr);
    CHECK(*static_cast<const void**>(g_newLog[0].ptr) == g_vtableChildPropImp);
    // The AddProp calls (through the propbind's addProp set by the Ctor).
    CHECK(rAddProp.calls == 2);
    CHECK(rAddProp.a0 == g_motionPropBind);
    CHECK(g_newLog[1].ptr != nullptr &&
          *static_cast<const void**>(g_newLog[1].ptr) == g_vtableSpeedProp);
    CHECK(g_newLog[2].ptr != nullptr &&
          *static_cast<const void**>(g_newLog[2].ptr) ==
              g_vtableBlendWeightProp);
    CHECK(rRegisterDtor.calls == 1);
    CHECK(rRegisterDtor.a0 == g_motionPropBind);
    // The handler table.
    CHECK(g_motionHandlers[0] == &g_dummyAMTData);
    CHECK(g_motionHandlerCount == 1);
    // The dummy motion body (the 0x2c-byte object).
    CHECK(g_dummyBody == static_cast<ALRefObj*>(g_newLog[3].ptr));
    CHECK(g_useMotionBodyCount == 1);
    if (g_dummyBody != nullptr) {
        const uint8_t* b = reinterpret_cast<const uint8_t*>(g_dummyBody);
        CHECK(g_dummyBody->vtable == g_vtableDummyMotionBody);
        // 64-bit layout note: the original's h16 fields @+0x4/@+0x6 sit
        // inside the widened 8-byte vtable store, and the widened 8-byte
        // file-pointer store @+0xc clobbers @+0x10 (the original's 4-byte
        // stores do not collide; the port preserves the store ORDER and
        // offsets, so the final byte state is what is locked here).
        CHECK(*reinterpret_cast<const uint32_t*>(b + 0x8) == 0);
        CHECK(*reinterpret_cast<const uintptr_t*>(b + 0xc) ==
              reinterpret_cast<uintptr_t>(kFileALMotion));
        bool zeros = true;
        for (uint32_t off = 0x14; off <= 0x28; off += 4)
            zeros = zeros &&
                    *reinterpret_cast<const uint32_t*>(b + off) == 0;
        CHECK(zeros);
    }
    CHECK(rSetID.calls == 1);
    CHECK(rSetID.a0 == g_dummyBody);
    CHECK(rSetID.ai == -1);
    CHECK(g_dummyBodyAliasA == g_dummyBody);
    CHECK(g_dummyBodyAliasB == g_dummyBody);
    // The two dummy motions (the ctor #1 field setup + the vtable swap).
    CHECK(g_dummyMotion == static_cast<ALMotionImp*>(g_newLog[4].ptr));
    CHECK(g_dummyBlendMotion == static_cast<ALMotionImp*>(g_newLog[5].ptr));
    CHECK(rFrameCtor.calls == 2);  // the two dummy-motion ctors
    CHECK(rAddController.calls == 0);  // node == nullptr
    if (g_dummyMotion != nullptr && g_dummyBlendMotion != nullptr) {
        CHECK(g_dummyMotion->vtable == g_vtableDummyMotion);
        CHECK(g_dummyBlendMotion->vtable == g_vtableDummyMotion);
        CHECK(g_dummyMotion->frameDelta == 0x1000);
        CHECK(g_dummyMotion->flags == 0x22);
        CHECK(g_dummyMotion->f58 == nullptr);
        CHECK(g_dummyMotion->node == nullptr);
    }
    // The one-shot: a second Init() is a no-op.
    const int newCalls = g_newLogN;
    const int addCalls = rAddProp.calls;
    ALMotionImp::Init();
    CHECK(g_newLogN == newCalls);
    CHECK(rAddProp.calls == addCalls);
    CHECK(rMasterPropBind.calls == 1);

    // Exit: release the dummy body (vt[0x10/4]), the D0 of both dummy
    // motions (vt[0x08/4]); clear MotionPropBind; return the last D0 result.
    ALRefObj dummyBodyRef{};
    dummyBodyRef.vtable = g_refVT;
    g_dummyBody = &dummyBodyRef;
    g_dummyBlendMotion = makeMotionBuffer(g_dummyMotionVT);
    g_dummyMotion = makeMotionBuffer(g_dummyMotionVT);
    g_motionPropBind = reinterpret_cast<void*>(0xb00d0001);
    g_refReleaseRet = 0x11;
    g_dummyD0Ret = 0x22;
    int32_t r = ALMotionImp::Exit();
    CHECK(r == 0x22);  // the last D0 (the dummy motion)
    CHECK(rRefRelease.calls == 1);
    CHECK(rRefRelease.a0 == &dummyBodyRef);
    CHECK(rDummyD0.calls == 2);
    CHECK(rDummyD0.a0 == g_dummyMotion);  // the last call
    CHECK(g_motionPropBind == nullptr);
}

static void testAddHandler() {
    resetState();
    g_motionHandlerCount = 3;
    g_motionHandlers[0] = bodyPtr(&g_bodyA);
    ALMotionImp::AddHandler(bodyPtr(&g_bodyB));
    CHECK(g_motionHandlerCount == 4);
    CHECK(g_motionHandlers[3] == bodyPtr(&g_bodyB));
}

static void testCanLoadUInt() {
    // The frame-list match -> 1 (no shared find, no archive).
    resetState();
    ALMotionImp* m = makeMotionRaw(nullptr);
    g_frameList.vtable = g_frameListVT;
    g_frameList.count = 2;
    g_frameList.classIDs[0] = 0x10;
    g_frameList.classIDs[1] = 0x20;
    g_vt90Ret = &g_frameList;
    int32_t r = m->CanLoad(0x20);
    CHECK(r == 1);
    CHECK(rFlCount.calls == 2);  // the count is reloaded every iteration
    CHECK(rFlClass.calls == 2);
    CHECK(rShareFindType.calls == 0);
    CHECK(rFindFirst.calls == 0);
    CHECK(rBufCtor.calls == 0);
    // No frame-list match + the shared find non-null -> 1.
    resetState();
    g_vt90Ret = nullptr;
    g_shareFindTypeResult = &g_shareFix;
    r = m->CanLoad(0x20);
    CHECK(r == 1);
    CHECK(rShareFindType.calls == 1);
    CHECK(rShareFindType.ai == 0x20);
    CHECK(rFindFirst.calls == 0);
    CHECK(rBufCtor.calls == 0);
    // Archive match: release + buf dtor + return the VT15 VALUE (not 1).
    resetState();
    g_vt90Ret = nullptr;
    g_shareFindTypeResult = nullptr;
    setupArchiveMatch(&g_s1, 0x28, 0xABCD0001, 0);  // bit5 + bit3: no decode
    g_vt15Queue[0] = 5;  // the VT15 value to return
    r = m->CanLoad(0x30);
    CHECK(r == 5);  // the VT15 value
    CHECK(rFindFirst.calls == 1);
    CHECK(rFindFirst.ai == 0x41000030);
    CHECK(rDecode.calls == 0);
    CHECK(rSvt4.calls == 1);
    CHECK(rSvt4.a0 == &g_s1);
    CHECK(rBufDtor.calls == 1);
    CHECK(rFindNext.calls == 0);
    CHECK(g_vt15n == 1);
    CHECK(g_vt15Targets[0] == static_cast<int32_t>(0xABCD0001));  // the parentArchive arg
    CHECK(g_vt25n == 1);
    CHECK(g_vt25Targets[0] == static_cast<int32_t>(0xABCD0001));
    CHECK(g_vt25IDs[0] == 0x30);
    CHECK(rSvt30.calls == 1);
    CHECK(rSvt28.calls == 0);  // VT30 != 0 -> no VT28
    // No match on s1 (both handlers VT15 = 0) -> release + FindNext; the
    // match on s2 -> release + buf dtor + return the s2 VT15 value.
    resetState();
    g_vt90Ret = nullptr;
    g_shareFindTypeResult = nullptr;
    setStream(&g_s1, 0x00, 0x11);
    setStream(&g_s2, 0x20, 0xEF);  // bit5 only -> decode
    g_streamQueue[0] = &g_s1;
    g_streamQueue[1] = &g_s2;
    g_bodyA.vtable = g_bodyVT;
    g_bodyB.vtable = g_bodyVT;
    g_motionHandlers[0] = bodyPtr(&g_bodyA);
    g_motionHandlers[1] = bodyPtr(&g_bodyB);
    g_motionHandlerCount = 2;
    g_vt15Queue[0] = 0;  // s1, handler 0
    g_vt15Queue[1] = 0;  // s1, handler 1
    g_vt15Queue[2] = 3;  // s2, handler 0 -> match
    g_vt25Queue[0] = 0;
    r = m->CanLoad(0x30);
    CHECK(r == 3);  // the s2 VT15 value
    CHECK(rSvt4.calls == 2);  // s1 released, then s2 released
    CHECK(rFindNext.calls == 1);
    CHECK(rDecode.calls == 1);
    CHECK(rDecode.a0 == &g_s2);
    CHECK(rBufDtor.calls == 1);
    CHECK(g_vt15n == 3);
    CHECK(g_vt15Targets[0] == 0x11);
    CHECK(g_vt15Targets[1] == 0x11);
    CHECK(g_vt15Targets[2] == 0xEF);
    // No match anywhere: FindNext -> null -> buf dtor + return 0.
    resetState();
    g_vt90Ret = nullptr;
    g_shareFindTypeResult = nullptr;
    setStream(&g_s1, 0x00, 0x11);
    g_streamQueue[0] = &g_s1;
    g_bodyA.vtable = g_bodyVT;
    g_bodyB.vtable = g_bodyVT;
    g_motionHandlers[0] = bodyPtr(&g_bodyA);
    g_motionHandlers[1] = bodyPtr(&g_bodyB);
    g_motionHandlerCount = 2;
    g_vt15Queue[0] = 0;
    g_vt15Queue[1] = 0;
    r = m->CanLoad(0x30);
    CHECK(r == 0);
    CHECK(rSvt4.calls == 1);
    CHECK(rFindNext.calls == 1);
    CHECK(rBufDtor.calls == 1);
    // The decode-condition matrix (one stream, one handler, no match):
    // !(flags & 0x08) && (flags & 0x20) -> Decode.
    const uint8_t decFlags[] = {0x00, 0x08, 0x20, 0x28, 0x30};
    const int32_t decExpect[] = {0, 0, 1, 0, 1};
    for (int i = 0; i < 5; i++) {
        resetState();
        g_vt90Ret = nullptr;
        g_shareFindTypeResult = nullptr;
        setStream(&g_s1, decFlags[i], 0x11);
        g_streamQueue[0] = &g_s1;
        g_bodyA.vtable = g_bodyVT;
        g_motionHandlers[0] = bodyPtr(&g_bodyA);
        g_motionHandlerCount = 1;
        g_vt15Queue[0] = 0;
        m->CanLoad(0x30);
        CHECK(rDecode.calls == decExpect[i]);
    }
    // VT30 == 0 -> VT28 is called.
    resetState();
    g_vt90Ret = nullptr;
    g_shareFindTypeResult = nullptr;
    g_svt30Ret = 0;
    setStream(&g_s1, 0x00, 0x11);
    g_streamQueue[0] = &g_s1;
    g_bodyA.vtable = g_bodyVT;
    g_motionHandlers[0] = bodyPtr(&g_bodyA);
    g_motionHandlerCount = 1;
    g_vt15Queue[0] = 0;
    m->CanLoad(0x30);
    CHECK(rSvt30.calls == 1);
    CHECK(rSvt28.calls == 1);
    CHECK(rSvt28.a0 == &g_s1);
    CHECK(rDecode.calls == 0);
}

static void testCanLoadName() {
    // The shared find by name non-null -> 1 (no CreateTry call).
    resetState();
    ALMotionImp* m = makeMotionRaw(nullptr);
    g_shareFindNameResult = &g_shareFix;
    int32_t r = m->CanLoad("walkman");
    CHECK(r == 1);
    CHECK(rShareFindName.calls == 1);
    CHECK(rShareFindName.a0 ==
          reinterpret_cast<void*>(const_cast<char*>("walkman")));
    CHECK(rCreateTryStream.calls == 0);
    // Shared null + CreateTry null -> 0 (the CreateTry args are locked).
    resetState();
    g_shareFindNameResult = nullptr;
    g_createTryStreamResult = nullptr;
    r = m->CanLoad("ghost");
    CHECK(r == 0);
    CHECK(rCreateTryStream.calls == 1);
    CHECK(g_createTryStreamName != nullptr &&
          std::strcmp(g_createTryStreamName, "ghost") == 0);
    CHECK(g_createTryStreamExt == g_motionExtList);
    CHECK(g_createTryStreamN == 2);
    CHECK(g_createTryStreamAttr == -1);
    // The shared stream: the handler walk returns the VT15 VALUE (not 1).
    resetState();
    g_shareFindNameResult = nullptr;
    g_createTryStreamResult = &g_s3;
    setStream(&g_s3, 0x20, 0x77);  // decode
    g_bodyA.vtable = g_bodyVT;
    g_motionHandlers[0] = bodyPtr(&g_bodyA);
    g_motionHandlerCount = 1;
    g_vt15Queue[0] = 9;
    r = m->CanLoad("shared");
    CHECK(r == 9);
    CHECK(rDecode.calls == 1);
    CHECK(rSvt4.calls == 1);
    CHECK(rSvt4.a0 == &g_s3);
    CHECK(g_vt15Targets[0] == 0x77);
    // All-zero walk: release + return 0.
    resetState();
    g_shareFindNameResult = nullptr;
    g_createTryStreamResult = &g_s4;
    setStream(&g_s4, 0x00, 0x77);  // no decode
    g_bodyA.vtable = g_bodyVT;
    g_motionHandlers[0] = bodyPtr(&g_bodyA);
    g_motionHandlerCount = 1;
    g_vt15Queue[0] = 0;
    r = m->CanLoad("nada");
    CHECK(r == 0);
    CHECK(rDecode.calls == 0);
    CHECK(rSvt4.calls == 1);
    CHECK(rSvt4.a0 == &g_s4);
}

static void testCanChange() {
    // The frame-list walk only (no shared find, no archive walk).
    resetState();
    ALMotionImp* m = makeMotionRaw(nullptr);
    g_frameList.vtable = g_frameListVT;
    g_frameList.count = 2;
    g_frameList.classIDs[0] = 0x10;
    g_frameList.classIDs[1] = 0x20;
    g_vt90Ret = &g_frameList;
    int32_t r = m->CanChange(0x20);
    CHECK(r == 1);
    CHECK(rShareFindType.calls == 0);
    CHECK(rFindFirst.calls == 0);
    r = m->CanChange(0x99);
    CHECK(r == 0);
    resetState();
    g_vt90Ret = nullptr;
    r = m->CanChange(0x20);
    CHECK(r == 0);
    // The name overload is a one-line stub (movs r0, #0).
    CHECK(m->CanChange("anything") == 0);
}

static void testChangeTry() {
    // self's frame list null -> 0.
    resetState();
    ALMotionImp* self = makeMotionRaw(nullptr);
    g_vt90Ret = nullptr;
    int32_t r = ALMotionImp::ChangeTry(self, &g_node, 0x10);
    CHECK(r == 0);
    CHECK(rNode85.calls == 0);
    // Count 0 -> 0.
    resetState();
    g_frameList.vtable = g_frameListVT;
    g_frameList.count = 0;
    g_vt90Ret = &g_frameList;
    r = ALMotionImp::ChangeTry(self, &g_node, 0x10);
    CHECK(r == 0);
    // Match at i = 1: NodeVT85_2 + MotionVT92 + NodeVT86 -> 1.
    resetState();
    g_frameList.count = 2;
    g_frameList.classIDs[0] = 0x10;
    g_frameList.classIDs[1] = 0x55;
    g_vt90Ret = &g_frameList;
    r = ALMotionImp::ChangeTry(self, &g_node, 0x55);
    CHECK(r == 1);
    CHECK(rNode85.calls == 1);
    CHECK(rNode85.a0 == &g_node);
    CHECK(rNode85.a1 == self);
    CHECK(rVt92.calls == 1);
    CHECK(rVt92.a0 == self);
    CHECK(rVt92.ai == 1);
    CHECK(rNode86.calls == 1);
    CHECK(rNode86.a0 == &g_node);
    CHECK(rNode86.a1 == self);
    // No match -> 0 (the full walk).
    resetState();
    g_vt90Ret = &g_frameList;
    r = ALMotionImp::ChangeTry(self, &g_node, 0x99);
    CHECK(r == 0);
    CHECK(rFlClass.calls == 2);
    CHECK(rNode85.calls == 0);
}

static void testCreateTryClassID() {
    ALMotionImp* parent = makeMotionRaw(nullptr);
    parent->f3c = 0xABCD;
    parent->f58 = nullptr;
    // The frame-list match, flag == -1 -> parent (no node calls).
    resetState();
    g_frameList.vtable = g_frameListVT;
    g_frameList.count = 1;
    g_frameList.classIDs[0] = 0x40;
    g_vt90Ret = &g_frameList;
    ALMotionImp* r = ALMotionImp::CreateTry(&g_node, parent, 0x40, -1);
    CHECK(r == parent);
    CHECK(rNode85.calls == 0);
    CHECK(rVt91.calls == 0);
    CHECK(rShareFindType.calls == 0);
    // The frame-list match, flag != -1: NodeVT85_2 + MotionVT91(i) +
    // NodeVT86 -> parent.
    resetState();
    g_vt90Ret = &g_frameList;
    r = ALMotionImp::CreateTry(&g_node, parent, 0x40, 3);
    CHECK(r == parent);
    CHECK(rNode85.calls == 1);
    CHECK(rNode85.a0 == &g_node);
    CHECK(rNode85.a1 == parent);
    CHECK(rVt91.calls == 1);
    CHECK(rVt91.a0 == parent);
    CHECK(g_vt91Args[0] == 0);
    CHECK(rNode86.calls == 1);
    CHECK(rNode86.a1 == parent);
    CHECK(rShareFindType.calls == 0);
    // The shared-found, flag == -1: no VT91, no ShareVT26.
    resetState();
    g_vt90Ret = nullptr;
    g_shareFindTypeResult = &g_shareFix;
    g_shareFix.vtable = g_shareVT;
    ALMotionImp* sharedM = makeMotionBuffer(g_motionVT);
    g_shareFix.vt14Ret = sharedM;
    g_shareFix.vt26Ret = 7;
    r = ALMotionImp::CreateTry(&g_node, parent, 0x50, -1);
    CHECK(r == sharedM);
    CHECK(rNode85.calls == 1);
    CHECK(rVt125.calls == 1);
    CHECK(rVt125.a0 == parent);
    CHECK(rShvt14.calls == 1);
    CHECK(rShvt14.a0 == &g_shareFix);
    CHECK(rShvt14.a1 == &g_node);
    CHECK(rVt129.calls == 1);
    CHECK(rVt129.a0 == sharedM);
    CHECK(rVt129.ai == 0xABCD);  // parent->f3c
    CHECK(rVt126.calls == 1);
    CHECK(rVt126.a0 == sharedM);
    CHECK(rVt91.calls == 0);     // flag == -1
    CHECK(rShvt26.calls == 0);
    CHECK(rNode86.calls == 1);
    CHECK(rNode86.a1 == sharedM);
    // The shared-found, flag != -1: MotionVT91(m, ShareVT26(sl)).
    resetState();
    g_vt90Ret = nullptr;
    g_shareFindTypeResult = &g_shareFix;
    r = ALMotionImp::CreateTry(&g_node, parent, 0x50, 5);
    CHECK(r == sharedM);
    CHECK(rShvt26.calls == 1);
    CHECK(rShvt26.a0 == &g_shareFix);
    CHECK(rVt91.calls == 1);
    CHECK(rVt91.a0 == sharedM);
    CHECK(g_vt91Args[0] == 7);  // the ShareVT26 value, NOT the flag
    CHECK(rNode86.calls == 1);
    CHECK(rNode86.a1 == sharedM);
    // The archive match (a != b): the VT13 create path.
    resetState();
    g_vt90Ret = nullptr;
    g_shareFindTypeResult = nullptr;
    ALMotionImp* created = createdFix(1);
    g_bodyA.vt13Ret = created;
    g_bodyA.vt22Ret = 50;
    g_vt93Ret = 100;  // b = 100 != a = 50
    setupArchiveMatch(&g_s5, 0x20, 0x12345678, 0x2a);
    r = ALMotionImp::CreateTry(&g_node, parent, 0x60, 3);
    CHECK(r == created);
    CHECK(rFindFirst.calls == 1);
    CHECK(rFindFirst.ai == 0x41000060);
    CHECK(rDecode.calls == 1);
    CHECK(g_vt15Targets[0] == 0x12345678);  // the parentArchive arg
    CHECK(g_vt25IDs[0] == 0x60);
    CHECK(rNode85.calls == 1);
    CHECK(rNode85.a1 == parent);
    CHECK(rBvt22.calls == 1);
    CHECK(rVt93.calls == 1);
    CHECK(rBvt13.calls == 1);
    CHECK(rBvt13.a0 == reinterpret_cast<void*>(bodyPtr(&g_bodyA)));
    CHECK(rBvt13.a1 == &g_node);
    CHECK(rVt129.calls == 1);
    CHECK(rVt129.a0 == created);
    CHECK(rVt129.ai == 0xABCD);
    CHECK(g_vt82n == 1);
    CHECK(g_vt82Log[0].m == created);
    CHECK(g_vt82Log[0].s == &g_s5);
    CHECK(g_vt82Log[0].id == 0x60);  // the classID
    CHECK(g_vt82Log[0].file == kFileALMotion);
    CHECK(g_vt82Log[0].attr == 0x2a);  // the VT25 value (flag != -1)
    CHECK(rSvt4.calls == 1);
    CHECK(rSvt4.a0 == &g_s5);
    CHECK(rNode86.calls == 1);
    CHECK(rNode86.a1 == created);
    CHECK(rBufDtor.calls == 1);
    // The archive match, a == b and c != 0: the VT13 path + the VT134 call.
    resetState();
    g_vt90Ret = nullptr;
    g_shareFindTypeResult = nullptr;
    g_bodyA.vt13Ret = created;
    g_bodyA.vt22Ret = 100;  // a = b = 100
    g_vt93Ret = 100;
    g_vt134Ret = 7;
    setupArchiveMatch(&g_s5, 0x20, 0x12345678, 0x2a);
    r = ALMotionImp::CreateTry(&g_node, parent, 0x60, 3);
    CHECK(r == created);
    CHECK(rVt134.calls == 1);
    CHECK(rBvt13.calls == 1);
    // The archive match, a == b and c == 0: release parent->f58, m = parent.
    resetState();
    g_vt90Ret = nullptr;
    g_shareFindTypeResult = nullptr;
    g_bodyA.vt22Ret = 100;
    g_vt93Ret = 100;
    g_vt134Ret = 0;
    parent->f58 = &g_refFix;
    setupArchiveMatch(&g_s5, 0x20, 0x12345678, 0x2a);
    r = ALMotionImp::CreateTry(&g_node, parent, 0x60, 3);
    CHECK(r == parent);
    CHECK(rVt134.calls == 1);
    CHECK(rBvt13.calls == 0);
    CHECK(rRefRelease.calls == 1);
    CHECK(rRefRelease.a0 == &g_refFix);
    CHECK(g_vt82n == 1);
    CHECK(g_vt82Log[0].m == parent);
    CHECK(rNode86.calls == 1);
    CHECK(rNode86.a1 == parent);
    // The archive match, a != b, flag == -1: attr5 = -1 (not VT25).
    resetState();
    g_vt90Ret = nullptr;
    g_shareFindTypeResult = nullptr;
    g_bodyA.vt13Ret = created;
    g_bodyA.vt22Ret = 50;
    g_vt93Ret = 100;
    g_vt134Ret = 0;
    parent->f58 = nullptr;
    setupArchiveMatch(&g_s5, 0x20, 0x12345678, 0x2a);
    r = ALMotionImp::CreateTry(&g_node, parent, 0x60, -1);
    CHECK(r == created);
    CHECK(g_vt82Log[0].attr == -1);  // flag == -1 -> -1
    // The archive no-match: FindNext -> null -> buf dtor + nullptr.
    resetState();
    g_vt90Ret = nullptr;
    g_shareFindTypeResult = nullptr;
    g_bodyA.vt13Ret = created;
    g_bodyA.vt22Ret = 50;
    g_vt93Ret = 100;
    g_vt134Ret = 0;
    parent->f58 = nullptr;
    setupArchiveMatch(&g_s5, 0x20, 0x12345678, 0x2a);
    g_vt15Queue[0] = 0;  // overwrite: no match
    r = ALMotionImp::CreateTry(&g_node, parent, 0x60, 3);
    CHECK(r == nullptr);
    CHECK(rSvt4.calls == 1);
    CHECK(rFindNext.calls == 1);
    CHECK(rBufDtor.calls == 1);
    CHECK(rNode85.calls == 0);
}

static void testCreateTryName() {
    ALMotionImp* parent = makeMotionRaw(nullptr);
    parent->f3c = 0x7777;
    parent->f58 = nullptr;
    // The name match (strcmp), flag == -1 -> parent.
    resetState();
    g_frameList.vtable = g_frameListVT;
    g_frameList.count = 2;
    g_frameList.names[0] = "a";
    g_frameList.names[1] = "b";
    g_vt90Ret = &g_frameList;
    ALMotionImp* r = ALMotionImp::CreateTry(&g_node, parent, "b", -1);
    CHECK(r == parent);
    CHECK(rFlName.calls == 2);
    CHECK(rNode85.calls == 0);
    // The name match, flag != -1: NodeVT85_2 + MotionVT91(i) + NodeVT86.
    resetState();
    g_vt90Ret = &g_frameList;
    r = ALMotionImp::CreateTry(&g_node, parent, "b", 2);
    CHECK(r == parent);
    CHECK(rNode85.calls == 1);
    CHECK(rVt91.calls == 1);
    CHECK(g_vt91Args[0] == 1);  // the matched index
    CHECK(rNode86.calls == 1);
    // The shared (by name), flag == -1: no VT91, no ShareVT26.
    resetState();
    g_vt90Ret = nullptr;
    g_shareFindNameResult = &g_shareFix;
    g_shareFix.vtable = g_shareVT;
    ALMotionImp* sharedM = makeMotionBuffer(g_motionVT);
    g_shareFix.vt14Ret = sharedM;
    g_shareFix.vt26Ret = 7;
    r = ALMotionImp::CreateTry(&g_node, parent, "shared", -1);
    CHECK(r == sharedM);
    CHECK(rShareFindName.calls == 1);
    CHECK(rVt125.calls == 1);
    CHECK(rShvt14.calls == 1);
    CHECK(rVt129.calls == 1);
    CHECK(rVt129.ai == 0x7777);  // parent->f3c
    CHECK(rVt126.calls == 1);
    CHECK(rVt91.calls == 0);
    CHECK(rShvt26.calls == 0);  // the name path has no ShareVT26
    CHECK(rNode86.calls == 1);
    CHECK(rNode86.a1 == sharedM);
    // The shared (by name), flag != -1: MotionVT91(m, the RAW flag).
    resetState();
    g_vt90Ret = nullptr;
    g_shareFindNameResult = &g_shareFix;
    r = ALMotionImp::CreateTry(&g_node, parent, "shared", 3);
    CHECK(r == sharedM);
    CHECK(rVt91.calls == 1);
    CHECK(rVt91.a0 == sharedM);
    CHECK(g_vt91Args[0] == 3);  // the raw flag, NOT the ShareVT26 value
    CHECK(rShvt26.calls == 0);
    // The stream path: CreateTry(name, extList, 2, -1) + the walk.
    resetState();
    g_vt90Ret = nullptr;
    g_shareFindNameResult = nullptr;
    g_createTryStreamResult = &g_s7;
    setStream(&g_s7, 0x20, 0x99);  // decode
    ALMotionImp* created = createdFix(2);
    g_bodyA.vt13Ret = created;
    g_bodyA.vt22Ret = 50;
    g_bodyA.vtable = g_bodyVT;
    g_motionHandlers[0] = bodyPtr(&g_bodyA);
    g_motionHandlerCount = 1;
    g_vt15Queue[0] = 1;
    g_vt93Ret = 100;
    r = ALMotionImp::CreateTry(&g_node, parent, "streamy", 4);
    CHECK(r == created);
    CHECK(rCreateTryStream.calls == 1);
    CHECK(g_createTryStreamName != nullptr &&
          std::strcmp(g_createTryStreamName, "streamy") == 0);
    CHECK(g_createTryStreamExt == g_motionExtList);
    CHECK(g_createTryStreamN == 2);
    CHECK(g_createTryStreamAttr == -1);
    CHECK(rDecode.calls == 1);
    CHECK(g_vt15Targets[0] == 0x99);
    CHECK(g_vt82n == 1);
    CHECK(g_vt82Log[0].m == created);
    CHECK(g_vt82Log[0].s == &g_s7);
    CHECK(g_vt82Log[0].id == 0);  // the name path passes 0 (not a classID)
    CHECK(g_vt82Log[0].file != nullptr &&
          std::strcmp(g_vt82Log[0].file, "streamy") == 0);  // name = file arg
    CHECK(g_vt82Log[0].attr == 4);  // the raw flag
    CHECK(rSvt4.calls == 1);
    CHECK(rSvt4.a0 == &g_s7);
    CHECK(rNode86.calls == 1);
    CHECK(rNode86.a1 == created);
    // CreateTry null -> nullptr.
    resetState();
    g_vt90Ret = nullptr;
    g_shareFindNameResult = nullptr;
    g_createTryStreamResult = nullptr;
    r = ALMotionImp::CreateTry(&g_node, parent, "none", 4);
    CHECK(r == nullptr);
    // The stream no-match: release + nullptr.
    resetState();
    g_vt90Ret = nullptr;
    g_shareFindNameResult = nullptr;
    g_createTryStreamResult = &g_s7;
    setStream(&g_s7, 0x00, 0x99);
    g_bodyA.vtable = g_bodyVT;
    g_motionHandlers[0] = bodyPtr(&g_bodyA);
    g_motionHandlerCount = 1;
    g_vt15Queue[0] = 0;
    r = ALMotionImp::CreateTry(&g_node, parent, "nomatch", 4);
    CHECK(r == nullptr);
    CHECK(rDecode.calls == 0);
    CHECK(rSvt4.calls == 1);
}

static void testCreateTryStream() {
    ALMotionImp* parent = makeMotionRaw(nullptr);
    parent->f3c = 0x3333;
    parent->f58 = nullptr;
    ALMotionImp* created = createdFix(1);
    // The self-contained setup (CreateTry(stream) takes the stream directly).
    auto setup = [&]() {
        setStream(&g_s8, 0x28, 0x11);  // bit5 + bit3 -> NO decode
        g_svt22Ret = 0x22;
        g_bodyA.vt13Ret = created;
        g_bodyA.vt22Ret = 50;
        g_bodyA.vtable = g_bodyVT;
        g_motionHandlers[0] = bodyPtr(&g_bodyA);
        g_motionHandlerCount = 1;
        g_vt15Queue[0] = 1;
        g_vt93Ret = 100;
    };
    // Match, flag == 0: no VT25 call; r6 = 0; target = parent + GetLength.
    resetState();
    setup();
    ALMotionImp* r = ALMotionImp::CreateTry(&g_node, parent, &g_s8, 0);
    CHECK(r == created);
    CHECK(rDecode.calls == 0);  // bit 3 set -> skip
    CHECK(rSvt30.calls == 1);
    CHECK(rSvt22.calls == 1);
    CHECK(g_vt15Targets[0] == 0x11 + 0x22);  // parentArchive + GetLength
    CHECK(g_vt25n == 0);  // flag == 0 -> no VT25
    CHECK(rNode85.calls == 1);
    CHECK(rBvt22.calls == 1);
    CHECK(rBvt13.calls == 1);
    CHECK(rVt129.calls == 1);
    CHECK(rVt129.a0 == created);
    CHECK(rVt129.ai == 0x3333);
    CHECK(g_vt82n == 1);
    CHECK(g_vt82Log[0].m == created);
    CHECK(g_vt82Log[0].s == &g_s8);
    CHECK(g_vt82Log[0].id == 0);  // the flag
    CHECK(g_vt82Log[0].file == kFileALMotion);
    CHECK(g_vt82Log[0].attr == 0);  // r6 = flag = 0
    CHECK(rSvt4.calls == 0);  // NO stream release on this path
    CHECK(rNode86.calls == 1);
    CHECK(rNode86.a1 == created);
    // Match, flag != 0, VT25 == -1: the early return 0.
    resetState();
    setup();
    g_vt25Queue[0] = -1;
    r = ALMotionImp::CreateTry(&g_node, parent, &g_s8, 5);
    CHECK(r == nullptr);
    CHECK(g_vt25n == 1);
    CHECK(g_vt25Targets[0] == 0x33);
    CHECK(g_vt25IDs[0] == 5);
    CHECK(rNode85.calls == 0);
    CHECK(g_vt82n == 0);
    CHECK(rSvt4.calls == 0);
    // Match, flag != 0, VT25 != -1: r6 = the VT25 value; id = the flag.
    resetState();
    setup();
    g_vt25Queue[0] = 0x33;
    r = ALMotionImp::CreateTry(&g_node, parent, &g_s8, 5);
    CHECK(r == created);
    CHECK(g_vt82Log[0].id == 5);
    CHECK(g_vt82Log[0].attr == 0x33);
    CHECK(rNode86.calls == 1);
    // No match: return 0.
    resetState();
    setup();
    g_vt15Queue[0] = 0;
    r = ALMotionImp::CreateTry(&g_node, parent, &g_s8, 5);
    CHECK(r == nullptr);
    CHECK(rSvt4.calls == 0);
    CHECK(rNode85.calls == 0);
}

int main() {
    bindVT();
    g_node.vtable = g_nodeVT;
    g_node97Obj.vtable = g_xVT;
    g_refFix.vtable = g_refVT;
    // The vtable-pointer sentinels (distinct addresses; the original's
    // literals in the header comments).
    g_vtableALMotionImp = g_motionVT;
    g_vtableMotionBase = reinterpret_cast<const void*>(0x450ec0);
    g_vtableParamMessage = reinterpret_cast<const void*>(0x2701d0);
    g_vtablePropSet = reinterpret_cast<const void*>(0x450001);
    g_vtableMotionIntf = reinterpret_cast<const void*>(0x450002);
    g_vtableChildPropBind = reinterpret_cast<const void*>(0x450003);
    g_vtableChildPropImp = reinterpret_cast<const void*>(0x450004);
    g_vtableSpeedProp = reinterpret_cast<const void*>(0x450005);
    g_vtableBlendWeightProp = reinterpret_cast<const void*>(0x450006);
    g_vtableDummyMotionBody = reinterpret_cast<const void*>(0x4512e0);
    g_vtableDummyMotion = reinterpret_cast<const void*>(0x451680);
    g_updateFramePtr = reinterpret_cast<const void*>(0x61e4f0);
    g_motionExtList = &g_extListFix;

    testCtors();
    testDtors();
    testTick();
    testDoUpdate();
    testSkipPass();
    testJumpSeek();
    testCreateIntf();
    testInitExit();
    testAddHandler();
    testCanLoadUInt();
    testCanLoadName();
    testCanChange();
    testChangeTry();
    testCreateTryClassID();
    testCreateTryName();
    testCreateTryStream();

    if (g_failures == 0)
        std::printf("al_motion_imp_test: PASS (%d checks)\n", g_checks);
    else
        std::printf("al_motion_imp_test: FAIL (%d failures / %d checks)\n",
                    g_failures, g_checks);
    return g_failures == 0 ? 0 : 1;
}
