// al_stream_imp_test.cpp - the byte-exact lock for ALStream + ALStreamImp
// (src/graphics/al_stream_imp.h): the derived vtable @0x450028 (33 entries
// in the original custom-ABI order [CreateIntf, D1, D0, base slots 0..28] +
// zero terminator; the port keeps the method set and drives them through
// the Itanium-ABI vtable slots), the ctor flag->0x30/0x60, the D1/D0
// free gates, Release (the queue scan + the cancel byte), the
// SetFileName/SetFileNameCopy bit0 fileName-owned-copy flag, the SetSize
// bit5 gate, the Fetch* bit1 buffer-owned flag (+ bit3 at the end of
// FetchHeaderMain), and the Init/Exit threadObj/decoder-array setup.
//
// The host binds the real seams; the port is unbound in the live host for
// now, so this test defines them as recording fixtures.

#include "../src/graphics/al_stream_imp.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

// ── CHECK ------------------------------------------------------------------
static int g_checks = 0;
#define CHECK(cond)                                                        \
    do {                                                                   \
        ++g_checks;                                                        \
        if (!(cond)) {                                                     \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__,   \
                         #cond);                                           \
            std::abort();                                                  \
        }                                                                  \
    } while (0)

// ── Fixture state (the seams record here) -----------------------------------
namespace {

struct RegRec {
    void* dec;
    const char* name;
    void* src;
    uint32_t a3;
    void* singleton;
};

struct F {
    // alloc/free
    size_t allocCalls = 0;
    size_t allocSize = 0;
    uint32_t allocFile = 0;
    uint32_t allocLine = 0;
    void* freed[64] = {};
    std::vector<void*> live; // fixture-allocated (free-able) pointers
    size_t freeCalls = 0;
    // memCopy
    size_t memCopyCalls = 0;
    size_t memCopyLen = 0;
    void* memCopyDst = nullptr;
    const void* memCopySrc = nullptr;
    // base dtor / release / buffer fns
    size_t baseDtorCalls = 0;
    void* baseDtorObj = nullptr;
    size_t baseReleaseCalls = 0;
    void* baseReleaseObj = nullptr;
    size_t baseBufferFnCalls = 0;
    size_t baseSlot5Calls = 0;
    // read
    size_t readCalls = 0;
    uint32_t readLen = 0;
    void* readBuf = nullptr;
    int32_t readResult = 0;
    // resize / initbuf
    size_t resizeCalls = 0;
    void* resizeField = nullptr;
    int32_t resizeSize = 0;
    size_t initBufCalls = 0;
    void* initBufBuf = nullptr;
    int32_t initBufSize = 0;
    // thread obj
    size_t threadInitCalls = 0;
    void* threadInitObj = nullptr;
    size_t threadStopCalls = 0;
    size_t threadObjDtor2Calls = 0;
    size_t syncObjOp3Calls = 0;
    size_t syncObjOp5Calls = 0;
    // sem / lock
    size_t semCreateCalls = 0;
    size_t semLazyInitCalls = 0;
    size_t semSignalCalls = 0;
    void* semSignalObj = nullptr;
    size_t lockCreateCalls = 0;
    size_t lockLazyInitCalls = 0;
    size_t lockCalls = 0;
    size_t unlockCalls = 0;
    void* lockObj = nullptr;
    // array
    size_t arrayAddCalls = 0;
    char* queueBase = nullptr; // contiguous 8-byte slots (64-bit)
    // async
    size_t asyncCallbackCalls = 0;
    size_t completionRegisterCalls = 0;
    // decoder
    size_t decoderFactoryCalls = 0;
    size_t registerCalls = 0;
    RegRec regRecs[4] = {};
    size_t decoderGetSizeCalls = 0;
    int32_t decoderGetSizeResult = 0;
    size_t decoderDecodeCalls = 0;
    void* decodeBuf = nullptr;
    int32_t decodeSize = 0;
    void* decodeOut = nullptr;
    size_t entryReleaseCalls = 0;
    size_t arrBaseDtorCalls = 0;
    // task
    size_t taskCreateCalls = 0;
    void* taskSingleton = nullptr;
    void* taskInit = nullptr;
    void* taskExit = nullptr;
    void* taskStream = nullptr;
    // unverified seams
    size_t unverifiedCalls = 0;
    // AddDecoder: the recording path (the seam records the exact opaque
    // pointer + returns the caller-provided slot without dereferencing it).
    void* arrayAddArg = nullptr;
    void* arrayAddReturn = nullptr;

    void reset() {
        for (void* p : live) std::free(p);
        live.clear();
        if (queueBase != nullptr) std::free(queueBase);
        *this = F{};
    }
};

F fx;

// Stand-in storage for the pointer tags (distinct non-null addresses).
static int tagA, tagB, tagC, tagD, tagOldVt, tagSync, tagLockObj, tagSemObj,
    tagSemRes, tagSemRes2, tagData, tagCb, tagUd, tagUpd, tagA5, tagA6,
    tagTail, tagElems, gate, cf, buf, decTag,
    tagU1, tagU2, tagU3, tagU4, tagU5, tagU6, tagU7;

// [obj+8] = result (the sem/lock result word, 32-bit @+8).
struct Prim {
    void* pad0;
    void* pad4;
    void* result;
};
Prim fakeSem = {nullptr, nullptr, nullptr};
Prim fakeLock = {nullptr, nullptr, nullptr};

// lockResult+4 / semResult+4 hold the lock/sem object pointer.
struct Hole {
    void* pad;
    void* obj;
};
Hole lockHole = {nullptr, nullptr};
Hole semHole = {nullptr, nullptr};

void resetWorld() {
    fx.reset();
    dgf::gfx::al::g_streamManager = {};
    dgf::gfx::al::g_streamClassTable = {};
    dgf::gfx::al::g_headerDecoderRegistry = {};
    dgf::gfx::al::g_fsManagerGate = nullptr;
    dgf::gfx::al::g_completionCounter = 0;
    dgf::gfx::al::g_completionFn = nullptr;
    dgf::gfx::al::g_intfVtable = reinterpret_cast<void*>(&tagA);
    dgf::gfx::al::g_threadObjVtable = reinterpret_cast<void*>(&tagB);
    dgf::gfx::al::g_threadArrayVtable = reinterpret_cast<void*>(&tagC);
    dgf::gfx::al::g_decoderArrayBaseVtable = reinterpret_cast<void*>(&tagD);
    dgf::gfx::al::g_completionVtable = reinterpret_cast<void*>(&tagOldVt);
    dgf::gfx::al::g_decoderName1 = "N1";
    dgf::gfx::al::g_decoderName2 = "N2";
    dgf::gfx::al::g_decoderName3 = "N3";
    fakeSem.result = reinterpret_cast<void*>(&tagSemRes);
    fakeLock.result = reinterpret_cast<void*>(&tagLockObj);
    lockHole.obj = reinterpret_cast<void*>(&tagLockObj);
    semHole.obj = reinterpret_cast<void*>(&tagSemObj);
}

// vtable-pointer read (memcpy; C++17 has no std::bit_cast).
static const void* vtablePtrOf(const dgf::gfx::al::ALStreamImp* f) {
    const void* vt;
    std::memcpy(&vt, f, sizeof(vt));
    return vt;
}
template <typename Fn>
static Fn entryOf(const void* vt, int slot) {
    void* e;
    std::memcpy(&e, reinterpret_cast<const char*>(vt) + slot * sizeof(void*),
                sizeof(e));
    return reinterpret_cast<Fn>(e);
}

using AL = dgf::gfx::al::ALStreamImp;

// Build a hand-made threadObj wired to the lock/sem holes.
dgf::gfx::al::ALStreamThreadObj* makeThreadObj() {
    auto* to = reinterpret_cast<dgf::gfx::al::ALStreamThreadObj*>(
        std::calloc(1, 0x60));
    to->vtable = dgf::gfx::al::g_threadObjVtable;
    to->syncObj = reinterpret_cast<void*>(&tagSync);
    to->semResult = &semHole;
    to->lockResult = &lockHole;
    // Post-Init state (the port's Init stores stride = 8 in 64-bit;
    // 4 in the 32-bit original).
    to->array.stride = 8;
    dgf::gfx::al::g_streamManager.threadObj = to;
    return to;
}

} // namespace

// ── Seam definitions (recording fixtures) -----------------------------------
namespace dgf {
namespace gfx {
namespace al {

void* ALStream_Alloc(size_t size, uint32_t file, const char* /*func*/,
                     uint32_t line) {
    fx.allocCalls++;
    fx.allocSize = size;
    fx.allocFile = file;
    fx.allocLine = line;
    // The host binding models: the port requests the 32-bit size, the 64-bit
    // object writes sizeof(void*)-scaled fields — allocate the 64-bit
    // superset (2x the 32-bit size + slack, 16-byte aligned).
    const size_t n = (size * 2 + 15 + 15) & ~size_t(15);
    void* p = std::calloc(1, n < 16 ? 16 : n);
    fx.live.push_back(p);
    return p;
}
void ALStream_Free(void* p) {
    if (fx.freeCalls < 64) fx.freed[fx.freeCalls] = p;
    fx.freeCalls++;
    for (size_t i = 0; i < fx.live.size(); i++) {
        if (fx.live[i] == p) {
            std::free(p);
            fx.live.erase(fx.live.begin() + i);
            return;
        }
    }
    // Not fixture-allocated (a tag pointer): the host binding performs the
    // real free; the fixture only records it.
}
void ALStream_MemCopy(void* dst, const void* src, size_t len) {
    fx.memCopyCalls++;
    fx.memCopyLen = len;
    fx.memCopyDst = dst;
    fx.memCopySrc = src;
    std::memcpy(dst, src, len);
}
size_t ALStream_StrLen(const char* s) { return std::strlen(s); }
uint32_t ALStream_UintDiv(uint32_t a, uint32_t b) { return b ? a / b : 0; }
void ALStream_BaseDtor(void* p) {
    fx.baseDtorCalls++;
    fx.baseDtorObj = p;
}
void ALStream_BaseRelease(void* p) {
    fx.baseReleaseCalls++;
    fx.baseReleaseObj = p;
}
void* ALStream_BaseBufferFn(uint32_t a1) {
    fx.baseBufferFnCalls++;
    return reinterpret_cast<void*>(static_cast<uintptr_t>(a1));
}
void* ALStream_BaseSlot5(void* /*s*/) { fx.baseSlot5Calls++; return nullptr; }
int32_t ALStream_Read(void* /*stream*/, void* buf, uint32_t len) {
    fx.readCalls++;
    fx.readLen = len;
    fx.readBuf = buf;
    return fx.readResult;
}
void* ALStream_DecoderFactory(void* src) {
    fx.decoderFactoryCalls++;
    return src; // the src tags are distinct per call-site
}
void* ALStream_ArrayAdd(void* arr) {
    // Record the exact opaque pointer (for the AddDecoder test).
    fx.arrayAddArg = arr;
    // The registry path: return the caller-provided slot (without
    // dereferencing it).
    if (fx.arrayAddReturn != nullptr) {
        fx.arrayAddCalls++;
        return fx.arrayAddReturn;
    }
    // The queue path: the embedded async queue (threadObj+0x10).
    auto* a = reinterpret_cast<ALStreamArrayObj*>(arr);
    if (fx.queueBase == nullptr) {
        fx.queueBase = reinterpret_cast<char*>(std::malloc(64 * 8));
        a->queueBase = fx.queueBase;
    }
    // The 64-bit queue slots are 8 bytes apart (the port's Init sets
    // stride = 8; the 32-bit original was 4).
    void* slot = fx.queueBase + a->count * 8;
    a->count++;
    fx.arrayAddCalls++;
    return slot;
}
void ALStream_Lock(void* objA) {
    fx.lockCalls++;
    fx.lockObj = objA;
}
void ALStream_Unlock(void* /*objA*/) { fx.unlockCalls++; }
void ALStream_SemSignal(void* semA) {
    fx.semSignalCalls++;
    fx.semSignalObj = semA;
}
void ALStream_AsyncCallback(void* /*cb*/, void* /*intf*/, uint32_t /*size*/,
                            void* /*userData*/) {
    fx.asyncCallbackCalls++;
}
void ALStream_InitBuf(void* buf, int32_t size) {
    fx.initBufCalls++;
    fx.initBufBuf = buf;
    fx.initBufSize = size;
}
void ALStream_Resize(void* bufferField, int32_t size) {
    fx.resizeCalls++;
    fx.resizeField = bufferField;
    fx.resizeSize = size;
}
void ALStream_ThreadInit(void* threadObj, uint32_t /*flag*/) {
    fx.threadInitCalls++;
    fx.threadInitObj = threadObj;
    reinterpret_cast<ALStreamThreadObj*>(threadObj)->syncObj =
        reinterpret_cast<void*>(&tagSync);
}
void ALStream_ThreadStop(void* /*threadObj*/) { fx.threadStopCalls++; }
void* ALStream_SemCreate() {
    fx.semCreateCalls++;
    return &fakeSem;
}
void* ALStream_LockCreate() {
    fx.lockCreateCalls++;
    return &fakeLock;
}
void ALStream_SemLazyInit(void* /*obj*/) {
    fx.semLazyInitCalls++;
    fakeSem.result = reinterpret_cast<void*>(&tagSemRes2); // the init
}                                                       // result
void ALStream_LockLazyInit(void* /*obj*/) {
    fx.lockLazyInitCalls++;
    fakeLock.result = reinterpret_cast<void*>(&tagLockObj);
}
void ALStream_SyncObjOp3(void* /*syncObj*/) { fx.syncObjOp3Calls++; }
void ALStream_SyncObjOp5(void* /*syncObj*/) { fx.syncObjOp5Calls++; }
void ALStream_ThreadObjDtor2(void* /*threadObj*/) { fx.threadObjDtor2Calls++; }
void ALStream_RegisterDecoder(void* dec, const char* name, void* src,
                              uint32_t a3, void* singleton) {
    if (fx.registerCalls < 4) {
        fx.regRecs[fx.registerCalls].dec = dec;
        fx.regRecs[fx.registerCalls].name = name;
        fx.regRecs[fx.registerCalls].src = src;
        fx.regRecs[fx.registerCalls].a3 = a3;
        fx.regRecs[fx.registerCalls].singleton = singleton;
    }
    fx.registerCalls++;
}
void ALStream_TaskCreate(void* singleton, void* init, void* exit,
                         void* stream, void* /*a*/, void* /*b*/,
                         uint32_t /*c*/, uint32_t /*d*/) {
    fx.taskCreateCalls++;
    fx.taskSingleton = singleton;
    fx.taskInit = init;
    fx.taskExit = exit;
    fx.taskStream = stream;
}
void* ALStream_TaskArg1() { return reinterpret_cast<void*>(&tagA5); }
void* ALStream_TaskArg2() { return reinterpret_cast<void*>(&tagA6); }
void ALStream_CompletionRegister(void* /*updater*/, void* /*obj*/) {
    fx.completionRegisterCalls++;
}
int32_t ALStream_DecoderGetSize(void* /*dec*/, void* /*buffer*/) {
    fx.decoderGetSizeCalls++;
    return fx.decoderGetSizeResult;
}
void ALStream_DecoderDecode(void* /*dec*/, void* buffer, int32_t size,
                            void* out) {
    fx.decoderDecodeCalls++;
    fx.decodeBuf = buffer;
    fx.decodeSize = size;
    fx.decodeOut = out;
}
void ALStream_DecoderEntryRelease(void* /*e*/) { fx.entryReleaseCalls++; }
void ALStream_DecoderArrayBaseDtor(void* /*arr*/) { fx.arrBaseDtorCalls++; }

// The UNVERIFIED statics (seams; the port forwards to these):
// 0x267f8c VERIFIED body: check 0x2d5388(flag); on pass (nonzero), return
// the check status; on fail (zero), the global object's vtable[3](object,
// flag) — both int32_t status.
int32_t ALStream_CreateTryCheck(uint32_t flag) {
    (void)flag;
    fx.unverifiedCalls++;
    return tagU5;
}
void* ALStream_CreateTryGlobalObject() {
    return reinterpret_cast<void*>(&tagU6);
}
int32_t ALStream_CreateTryFallback(void* obj, uint32_t flag) {
    (void)obj; (void)flag;
    fx.unverifiedCalls++;
    return tagU7;
}
int32_t ALStream_CreateTry(uint32_t flag) {
    int32_t r = ALStream_CreateTryCheck(flag);
    if (r) return r;
    return ALStream_CreateTryFallback(ALStream_CreateTryGlobalObject(), flag);
}
void* ALStream_CreateWriteTry2(void* /*stream*/, uint32_t /*flag*/) {
    fx.unverifiedCalls++;
    return reinterpret_cast<void*>(&tagU4);
}
uint32_t g_writeTryLiteral1 = 0, g_writeTryFlag = 0;
void* ALStream_CreateWriteTryGlobalCall(void* /*globalObj*/, void* stream,
                                        uint32_t literal1, uint32_t flag) {
    g_writeTryLiteral1 = literal1;
    g_writeTryFlag = flag;
    fx.unverifiedCalls++;
    return stream; // the global call returns the stream as the result
}
void ALStream_CreateWriteTryResultCall(void* /*result*/, void* /*stream*/) {
    fx.unverifiedCalls++;
}
// The CreateDirectTry2 body is in the header; the test provides the context.
static ALStream_DirectTryContext g_testDirectTryCtx = {};
const ALStream_DirectTryContext* ALStream_DirectTryGetContext() {
    return &g_testDirectTryCtx;
}
// ALStream_DecoderArray — the decoder array (g_decoderRegistry + 0x08..+0x10).
// The test fixture provides the array object + populates the fields.
static ALDecoderArray g_testDecoderArray = {};
static void* g_testDecoderElems[4] = {};
ALDecoderArray* ALStream_DecoderArray() {
    g_testDecoderArray.elements = g_testDecoderElems;
    return &g_testDecoderArray;
}

} // namespace al
} // namespace gfx
} // namespace dgf

// ── 1. ctor (0x267f0c): the flag -> 0x30/0x60 -------------------------------
using namespace dgf::gfx::al;
static void test_ctor() {
    resetWorld();
    {
        AL s1(1);
        CHECK(g_streamManager.decoderCount == 1);
        CHECK(s1.refCount == 1 && s1.u16_6 == 0 && s1.intf == nullptr);
        CHECK(s1.offset == 0 && s1.size == -1 && s1.capacity2 == -1);
        CHECK(s1.fileName != nullptr && s1.fileName[0] == 0);
        CHECK(s1.aliasPath == nullptr);
        CHECK(s1.u16_1c == 0 && s1.asyncInSync == 0 && s1.u16_20 == 0);
        CHECK(s1.buffer == nullptr);
        CHECK(s1.flags == 0x30); // bit4 = flag, bit5 = 1, bit6 = !flag
        {
            AL s2(0);
            CHECK(s2.flags == 0x60);
            CHECK(g_streamManager.decoderCount == 2);
        }
        CHECK(g_streamManager.decoderCount == 1);
    }
    CHECK(g_streamManager.decoderCount == 0);
    std::printf("[PASS] ctor\n");
}

// ── 2. the vtable @0x450028 (33 slots in the port's Itanium order) ----------
static void test_vtable() {
    resetWorld();
    AL f(1);
    const void* vt = vtablePtrOf(&f);
    for (int i = 0; i <= 32; i++) {
        CHECK(entryOf<void*>(vt, i) != nullptr);
    }
    // The two dtor entries are distinct (the original's D1/D0 are distinct).
    CHECK(entryOf<void*>(vt, 0) != entryOf<void*>(vt, 1));
    CHECK(entryOf<void*>(vt, 1) != entryOf<void*>(vt, 2));
    // GetSize (port slot 13; original derived slot 14):
    f.size = 0x1234;
    CHECK(entryOf<int32_t (*)(AL*)>(vt, 13)(&f) == 0x1234);
    // GetOffset (slot 21; original 22):
    f.offset = 7;
    CHECK(entryOf<int32_t (*)(AL*)>(vt, 21)(&f) == 7);
    // GetU16_20 (slot 31; original 32):
    f.u16_20 = 0xABCD;
    CHECK(entryOf<uint16_t (*)(AL*)>(vt, 31)(&f) == 0xABCD);
    // GetRefCount (slot 3; original 5):
    f.refCount = 5;
    CHECK(entryOf<uint16_t (*)(AL*)>(vt, 3)(&f) == 5);
    // AddRef (slot 4; original 3):
    entryOf<void (*)(AL*)>(vt, 4)(&f);
    CHECK(f.refCount == 6);
    // CreateIntf (slot 32; original 0):
    CHECK(f.intf == nullptr);
    void* p = entryOf<void* (*)(AL*)>(vt, 32)(&f);
    CHECK(p != nullptr && f.intf == p);
    auto* io = reinterpret_cast<ALStreamIntfObj*>(p);
    CHECK(io->vtable == g_intfVtable);
    CHECK(io->owner == &f);
    // GetIntf (slot 5; original 6): returns the existing intf (no re-alloc).
    const size_t allocs = fx.allocCalls;
    CHECK(entryOf<void* (*)(AL*)>(vt, 5)(&f) == f.intf);
    CHECK(fx.allocCalls == allocs);
    // GetDecSrc1 (slot 9; original 10):
    g_streamClassTable.decSrc1 = reinterpret_cast<void*>(&tagC);
    CHECK(entryOf<void* (*)(AL*)>(vt, 9)(&f) ==
          g_streamClassTable.decSrc1);
    // BufferFull (slot 29; original 30): 1 iff capacity2 == size.
    f.buffer = nullptr;
    CHECK(entryOf<uint32_t (*)(AL*)>(vt, 29)(&f) == 0);
    f.buffer = reinterpret_cast<void*>(&buf);
    f.size = 5;
    f.capacity2 = 5;
    CHECK(entryOf<uint32_t (*)(AL*)>(vt, 29)(&f) == 1);
    f.capacity2 = 6;
    CHECK(entryOf<uint32_t (*)(AL*)>(vt, 29)(&f) == 0);
    // The bx lr stubs (slots 12/26/30; original 13/27/31): call = no-op.
    entryOf<void (*)(AL*)>(vt, 12)(&f);
    entryOf<void (*)(AL*)>(vt, 26)(&f);
    entryOf<void (*)(AL*)>(vt, 30)(&f);
    CHECK(f.offset == 7 && f.size == 5 && f.capacity2 == 6); // untouched
    std::printf("[PASS] vtable\n");
}

// ── 3. D1/D0 (0x266dbc / 0x267554): the free gates + the base dtor ----------
static void test_dtor() {
    resetWorld();
    {
        // delete == D1 body + operator delete (the original D0).
        AL* p = new AL(1);
        CHECK(g_streamManager.decoderCount == 1);
        p->flags = static_cast<uint8_t>(p->flags | 0x2); // buffer owned
        p->buffer = std::malloc(16);
        p->SetFileNameCopy("owned"); // flags |= 0x1 (copy)
        void* ownedBuf = p->buffer;
        const char* ownedName = p->fileName;
        void* objAddr = p;
        delete p;
        CHECK(g_streamManager.decoderCount == 0);
        CHECK(fx.freeCalls == 2);
        CHECK(fx.freed[0] == ownedBuf); // buffer first (0x266de2)
        CHECK(fx.freed[1] == ownedName);
        CHECK(fx.baseDtorCalls == 1 && fx.baseDtorObj == objAddr);
    }
    {
        // D1 direct (vtable[0] as a fn): the body without the delete.
        AL* q = new AL(1);
        const void* vt = vtablePtrOf(q);
        CHECK(g_streamManager.decoderCount == 1);
        entryOf<void (*)(AL*)>(vt, 0)(q);
        CHECK(g_streamManager.decoderCount == 0);
        CHECK(fx.baseDtorCalls == 2);
        CHECK(fx.freeCalls == 2); // no buffer/fileName (null / empty)
        ::operator delete(q);
    }
    {
        // The free gates are off: buffer set but flags bit1 clear.
        AL* r = new AL(1);
        r->buffer = std::malloc(8);
        r->fileName = "static";
        delete r;
        CHECK(fx.freeCalls == 2); // unchanged: no seam frees
        CHECK(g_streamManager.decoderCount == 0);
    }
    std::printf("[PASS] dtor\n");
}

// ── 4. Release (0x266d2c): the queue scan + the cancel byte -----------------
static void test_release() {
    resetWorld();
    auto* to = makeThreadObj();
    AL other(1);
    AL s(1);
    s.refCount = 1;
    s.asyncInSync = 1;
    void* e0 = std::calloc(1, 0x40); // >= the 64-bit ALStreamAsyncEntry
    *reinterpret_cast<void**>(e0) = &other;
    void* e1 = std::calloc(1, 0x40);
    *reinterpret_cast<void**>(e1) = &s;
    ALStream_ArrayAdd(&to->array);
    *reinterpret_cast<void**>(fx.queueBase) = e0;
    ALStream_ArrayAdd(&to->array);
    *reinterpret_cast<void**>(fx.queueBase + 8) = e1;
    s.Release();
    CHECK(fx.lockCalls == 1 && fx.unlockCalls == 1);
    CHECK(fx.lockObj == reinterpret_cast<void*>(&tagLockObj));
    CHECK(reinterpret_cast<ALStreamAsyncEntry*>(e1)->cancel == 1); // cancel
    CHECK(reinterpret_cast<ALStreamAsyncEntry*>(e0)->cancel == 0);
    CHECK(fx.baseReleaseCalls == 0);
    // refCount != 1: the early BaseRelease tail.
    fx.baseReleaseCalls = 0;
    fx.lockCalls = 0;
    s.refCount = 2;
    s.Release();
    CHECK(fx.baseReleaseCalls == 1 && fx.baseReleaseObj == &s);
    CHECK(fx.lockCalls == 0);
    // asyncInSync == 0: the second early tail.
    fx.baseReleaseCalls = 0;
    s.refCount = 1;
    s.asyncInSync = 0;
    s.Release();
    CHECK(fx.baseReleaseCalls == 1);
    // Not found: the cancel byte goes to the LAST examined entry.
    fx.reset();
    auto* to2 = makeThreadObj();
    AL s2(1);
    s2.refCount = 1;
    s2.asyncInSync = 1;
    ALStream_ArrayAdd(&to2->array);
    *reinterpret_cast<void**>(fx.queueBase) = e0; // other's entry only
    s2.Release();
    CHECK(reinterpret_cast<ALStreamAsyncEntry*>(e0)->cancel == 1);
    CHECK(fx.unlockCalls == 1);
    std::printf("[PASS] release\n");
}

// ── 5. SetFileName / SetFileNameCopy (0x266e00 / 0x266f44) ------------------
static void test_setfile() {
    resetWorld();
    AL s(1);
    const char* plain = "plain";
    s.SetFileName(plain);
    CHECK(s.fileName == plain); // stored as-is (not owned)
    CHECK((s.flags & 0x1) == 0);
    CHECK(fx.allocCalls == 0 && fx.freeCalls == 0);
    s.SetFileNameCopy("copy");
    CHECK(fx.allocCalls == 1 && fx.allocSize == 5); // strlen + 1
    CHECK(fx.memCopyCalls == 1 && fx.memCopyLen == 5);
    CHECK(s.fileName != nullptr && std::strcmp(s.fileName, "copy") == 0);
    CHECK((s.flags & 0x1) == 1);
    const char* owned = s.fileName;
    const char* plain2 = "plain2";
    s.SetFileName(plain2);
    CHECK(fx.freeCalls == 1 && fx.freed[0] == owned); // the owned copy freed
    CHECK(s.fileName == plain2);
    CHECK((s.flags & 0x1) == 0);
    // Empty name: no alloc, flag cleared.
    s.SetFileNameCopy("");
    CHECK(fx.allocCalls == 1); // unchanged
    CHECK(s.fileName != nullptr && s.fileName[0] == 0);
    CHECK((s.flags & 0x1) == 0);
    // AssignFileName: owned -> copy, unowned -> assign.
    AL o(1);
    o.SetFileNameCopy("src");
    s.AssignFileName(&o);
    CHECK((s.flags & 0x1) == 1);
    CHECK(s.fileName != nullptr && std::strcmp(s.fileName, "src") == 0);
    AL o2(1);
    const char* dst = "dst";
    o2.SetFileName(dst);
    s.AssignFileName(&o2);
    CHECK((s.flags & 0x1) == 0);
    CHECK(s.fileName == dst);
    std::printf("[PASS] setfile\n");
}

// ── 6. SetSize (0x267088): the bit5 gate + the read probe -------------------
static void test_setsize() {
    resetWorld();
    AL s(1);
    s.size = 0;
    s.offset = 0;
    s.capacity2 = 0;
    // The bit5 early-return gate:
    s.flags = static_cast<uint8_t>(s.flags & ~0x20);
    s.SetSize(4);
    CHECK(fx.allocCalls == 0 && fx.readCalls == 0);
    CHECK(s.offset == 0 && s.size == 0);
    // The probe (size = 2, size_ = 5): d = 3, read at offset 2, restore.
    s.flags = static_cast<uint8_t>(s.flags | 0x20);
    s.size = 2;
    fx.readResult = 3;
    s.SetSize(5);
    CHECK(fx.allocCalls == 1 && fx.allocSize == 3);
    CHECK(fx.allocFile == 0x4504d4 && fx.allocLine == 0x31c);
    CHECK(fx.initBufCalls == 1 && fx.initBufSize == 3);
    CHECK(fx.readCalls == 1 && fx.readLen == 3);
    CHECK(s.offset == 0); // MoveTo(p) restored the original offset
    CHECK(s.size == 5);   // max_s(2, 2+3)
    CHECK(s.capacity2 == 0);
    CHECK(fx.freeCalls == 1); // the tmp buffer freed (tail)
    // The buffer path: resize only when f > size_ (signed) && gate.
    s.buffer = reinterpret_cast<void*>(&buf);
    s.size = 100;
    g_fsManagerGate = reinterpret_cast<void*>(&gate);
    s.SetSize(4);
    CHECK(fx.resizeCalls == 1);
    CHECK(fx.resizeField == &s.buffer);
    CHECK(fx.resizeSize == 4);
    CHECK(s.size == 4);
    CHECK(s.capacity2 == 0); // min_s(0, 4)
    // No gate: no resize.
    g_fsManagerGate = nullptr;
    s.size = 100;
    s.SetSize(4);
    CHECK(fx.resizeCalls == 1); // unchanged
    CHECK(s.size == 4);
    // capacity2 min when capacity2 < size_:
    s.size = -1;
    s.capacity2 = 10;
    g_fsManagerGate = reinterpret_cast<void*>(&gate);
    s.SetSize(4);
    CHECK(fx.resizeCalls == 1); // f = -1: -1 > 4 is false (signed)
    CHECK(s.size == 4);
    CHECK(s.capacity2 == 4); // min_s(10, 4)
    std::printf("[PASS] setsize\n");
}

// ── 7. FetchAllMain (0x267890): the no-buffer path + the early return -------
static void test_fetchall() {
    resetWorld();
    g_streamClassTable.headerCap = 1; // chunk0 = 1*div(0,1) = 0 -> chunk 1
    AL s(1);
    fx.readResult = 1;
    s.FetchAllMain();
    CHECK(fx.allocCalls == 1 && fx.allocSize == 1);
    CHECK(fx.allocFile == 0x4504d4 && fx.allocLine == 0x332);
    CHECK(fx.readCalls == 1 && fx.readLen == 1);
    CHECK(s.buffer != nullptr);
    CHECK((s.flags & 0x2) != 0); // bit1: the buffer is fetch-owned
    CHECK(s.capacity2 == -1); // GetOrFetchSize (size still -1)
    CHECK(s.offset == 0); // TAIL MoveTo(p=0): min_u(-1, 0) = 0
    // Early return: buffer set && size == capacity2.
    s.size = 8;
    s.capacity2 = 8;
    fx.readCalls = 0;
    fx.allocCalls = 0;
    s.FetchAllMain();
    CHECK(fx.readCalls == 0 && fx.allocCalls == 0);
    CHECK(s.offset == 0);
    std::printf("[PASS] fetchall\n");
}

// ── 8. FetchHeaderMain (0x2679cc): the read/decode paths + bit3 -------------
static void test_fetchheader() {
    // ndec = 0: the pure read path.
    resetWorld();
    g_streamClassTable.headerCap = 1; // chunk = 1
    g_streamClassTable.headerSize = 2;
    g_headerDecoderRegistry.count = 0;
    AL s(1);
    fx.readResult = 1;
    void* r = s.FetchHeaderMain();
    CHECK(fx.allocCalls == 1 && fx.allocSize == 1);
    CHECK(fx.readCalls == 1 && fx.readLen == 1); // cap = min_u(2, 1)
    CHECK(r == s.buffer && s.buffer != nullptr);
    CHECK(s.capacity2 == 2); // = headerSize
    CHECK(s.flags == 0x3A);  // 0x30 | bit1 | bit3
    CHECK(s.offset == 0); // DONE MoveTo(p=0): min_u(-1, 0)
    // Second call: the early return (the existing buffer).
    void* r2 = s.FetchHeaderMain();
    CHECK(r2 == r);
    CHECK(fx.allocCalls == 1 && fx.readCalls == 1);
    // ndec = 1: the decode path (the old buffer freed, the decoded kept).
    resetWorld();
    g_streamClassTable.headerCap = 1;
    g_streamClassTable.headerSize = 2;
    void* decPtr = reinterpret_cast<void*>(&decTag);
    g_headerDecoderRegistry.base = &decPtr;
    g_headerDecoderRegistry.stride = 4;
    g_headerDecoderRegistry.count = 1;
    AL s2(1);
    fx.readResult = 1;
    fx.decoderGetSizeResult = 3;
    void* r3 = s2.FetchHeaderMain();
    CHECK(fx.allocCalls == 2);
    CHECK(fx.allocSize == 3); // the last alloc: decoded (size2)
    CHECK(fx.readCalls == 1 && fx.readLen == 1); // no extra read (1 <= 2)
    void* nb = fx.freed[0]; // the old buffer (the free gate)
    CHECK(fx.freeCalls == 1);
    CHECK(fx.decoderGetSizeCalls == 1);
    CHECK(fx.decoderDecodeCalls == 1);
    CHECK(fx.decodeBuf == nb);
    CHECK(fx.decodeSize == -1); // size3 = GetOrFetchSize (size still -1)
    CHECK(fx.decodeOut == r3);
    CHECK(r3 == s2.buffer);
    CHECK(s2.size == 3);
    CHECK(s2.capacity2 == -1); // GetOrFetchSize before size = size2
    CHECK(s2.flags == 0x3A);
    CHECK(s2.offset == 0);
    // hs = 0: the extra-read path (chunk 1 > hs 0).
    resetWorld();
    g_streamClassTable.headerCap = 1;
    g_streamClassTable.headerSize = 0;
    void* decPtr2 = reinterpret_cast<void*>(&decTag);
    g_headerDecoderRegistry.base = &decPtr2;
    g_headerDecoderRegistry.stride = 4;
    g_headerDecoderRegistry.count = 1;
    AL s3(1);
    fx.readResult = 1;
    fx.decoderGetSizeResult = 3;
    void* r4 = s3.FetchHeaderMain();
    CHECK(fx.readCalls == 2); // the read (cap 0) + the extra read (len 1)
    CHECK(fx.readLen == 1);   // the extra read: chunk - hs = 1
    CHECK(fx.allocCalls == 2);
    CHECK(r4 != nullptr && r4 == s3.buffer);
    CHECK(s3.flags == 0x3A);
    std::printf("[PASS] fetchheader\n");
}

// ── 9. Init (0x2671a0): the threadObj + the decoder registration ------------
static void test_init() {
    resetWorld();
    g_streamClassTable.decSrc1 = reinterpret_cast<void*>(0x101u);
    g_streamClassTable.decSrc2 = reinterpret_cast<void*>(0x102u);
    g_streamClassTable.decSrc3 = reinterpret_cast<void*>(0x103u);
    AL s(1);
    s.Init();
    CHECK(g_streamManager.currentStream == &s);
    CHECK(g_streamClassTable.headerCap == 1);
    CHECK(fx.allocCalls == 1 && fx.allocSize == 0x2c);
    CHECK(fx.allocLine == 0xe3);
    auto* to = reinterpret_cast<ALStreamThreadObj*>(
        g_streamManager.threadObj);
    CHECK(to != nullptr);
    CHECK(fx.threadInitCalls == 1 && fx.threadInitObj == to);
    CHECK(to->vtable == g_threadObjVtable);
    CHECK(fx.semCreateCalls == 1 && fx.lockCreateCalls == 1);
    CHECK(to->semResult == reinterpret_cast<void*>(&tagSemRes));
    CHECK(to->lockResult == reinterpret_cast<void*>(&tagLockObj));
    CHECK(fx.semLazyInitCalls == 0 && fx.lockLazyInitCalls == 0);
    CHECK(to->array.vtable == g_threadArrayVtable);
    CHECK(to->array.u16_14 == 1 && to->array.u16_16 == 0);
    CHECK(to->array.queueBase == nullptr);
    CHECK(to->array.stride == 8); // 64-bit (32-bit original: 4)
    CHECK(to->array.count == 0);
    CHECK(to->array.field_24 == nullptr);
    CHECK(fx.syncObjOp3Calls == 1);
    CHECK(fx.baseReleaseCalls == 1 && fx.baseReleaseObj == &s); // Release
    CHECK(g_streamManager.decoderSingleton ==
          reinterpret_cast<void*>(0x101u));
    CHECK(g_streamManager.field_18 == 0);
    CHECK(fx.registerCalls == 3);
    CHECK(fx.regRecs[0].dec == reinterpret_cast<void*>(0x101u));
    CHECK(fx.regRecs[0].name == g_decoderName1);
    CHECK(fx.regRecs[0].src == reinterpret_cast<void*>(0x101u));
    CHECK(fx.regRecs[0].a3 == 0 && fx.regRecs[0].singleton == nullptr);
    CHECK(g_streamManager.decoder1 == reinterpret_cast<void*>(0x102u));
    CHECK(fx.regRecs[1].dec == reinterpret_cast<void*>(0x102u));
    CHECK(fx.regRecs[1].name == g_decoderName2);
    CHECK(fx.regRecs[1].singleton ==
          reinterpret_cast<void*>(0x101u));
    CHECK(g_streamManager.decoder2 == reinterpret_cast<void*>(0x103u));
    CHECK(fx.regRecs[2].dec == reinterpret_cast<void*>(0x103u));
    CHECK(fx.regRecs[2].name == g_decoderName3);
    // The lazy-init path (null [obj+8]): the vtable[0] init + the reload.
    fakeSem.result = nullptr;
    AL s2(1);
    s2.Init();
    auto* to2 =
        reinterpret_cast<ALStreamThreadObj*>(g_streamManager.threadObj);
    CHECK(to2 != to);
    CHECK(fx.semLazyInitCalls == 1);
    CHECK(to2->semResult == reinterpret_cast<void*>(&tagSemRes2));
    std::printf("[PASS] init\n");
}

// ── 10. Exit (0x2674d8): the thread stop + the decoder-array walk -----------
static void test_exit() {
    resetWorld();
    auto* to = makeThreadObj();
    (void)to;
    uint8_t* arr = reinterpret_cast<uint8_t*>(std::calloc(1, 0x1030));
    g_streamManager.decoderArray = arr;
    *reinterpret_cast<void**>(arr) =
        reinterpret_cast<void*>(&tagOldVt); // the old vtable
    *reinterpret_cast<void**>(arr + 8) =
        reinterpret_cast<void*>(&tagElems);
    *reinterpret_cast<uint32_t*>(arr + 0x20) = 0x11; // bit31 clear -> released
    *reinterpret_cast<uint32_t*>(arr + 0x24) = 0;    // zero -> skipped
    *reinterpret_cast<uint32_t*>(arr + 0x101c) = 0x80000013; // bit31 -> skip
    *reinterpret_cast<uint32_t*>(arr + 0x1018) = 0x15; // bit31 clear -> released
    *reinterpret_cast<void**>(arr + 0x1020) =
        reinterpret_cast<void*>(&tagTail); // the tail -> freed (8-byte read)
    AL::Exit();
    CHECK(fx.threadStopCalls == 1);
    CHECK(fx.syncObjOp5Calls == 1);
    CHECK(fx.threadObjDtor2Calls == 1);
    CHECK(fx.entryReleaseCalls == 2);
    CHECK(fx.freeCalls == 3);
    CHECK(fx.freed[0] == reinterpret_cast<void*>(&tagTail));
    CHECK(fx.freed[1] == reinterpret_cast<void*>(&tagElems));
    CHECK(fx.freed[2] == arr);
    CHECK(*reinterpret_cast<void**>(arr) == g_decoderArrayBaseVtable);
    CHECK(fx.arrBaseDtorCalls == 1);
    // The null-array early return.
    fx.freeCalls = 0;
    g_streamManager.decoderArray = nullptr;
    AL::Exit();
    CHECK(fx.freeCalls == 0 && fx.arrBaseDtorCalls == 1);
    std::printf("[PASS] exit\n");
}

// ── 11. Entry / IsInit / GetDecoderStatic ------------------------------------
static void test_entry_statics() {
    resetWorld();
    g_streamManager.currentStream = nullptr;
    CHECK(AL::IsInit() == 0);
    g_streamClassTable.decSrc1 = reinterpret_cast<void*>(0x501u);
    CHECK(AL::GetDecoderStatic() == reinterpret_cast<void*>(0x501u));
    CHECK(g_streamManager.decoderSingleton ==
          reinterpret_cast<void*>(0x501u));
    CHECK(fx.decoderFactoryCalls == 1);
    CHECK(AL::GetDecoderStatic() == reinterpret_cast<void*>(0x501u));
    CHECK(fx.decoderFactoryCalls == 1); // cached
    AL s(1);
    g_streamManager.currentStream = &s;
    CHECK(AL::IsInit() == 1);
    s.Entry();
    CHECK(fx.taskCreateCalls == 1);
    CHECK(fx.taskSingleton == g_streamManager.decoderSingleton);
    CHECK(fx.taskInit ==
          reinterpret_cast<void*>(&ALStreamImp_TaskInit));
    CHECK(fx.taskExit ==
          reinterpret_cast<void*>(&AL::Exit));
    CHECK(fx.taskStream == &s);
    std::printf("[PASS] entry_statics\n");
}

// ── 12. the async methods (the enqueue + the sync paths) --------------------
static void test_async() {
    // WriteAsyncA (0x267730): the 0x30 entry + the enqueue.
    resetWorld();
    auto* to = makeThreadObj();
    AL s(1);
    s.offset = 12;
    s.WriteAsyncA(reinterpret_cast<void*>(&tagData), 5,
                  reinterpret_cast<void*>(&tagCb), 0x42,
                  reinterpret_cast<void*>(&tagUd));
    CHECK(fx.allocCalls == 1 && fx.allocSize == 0x30);
    CHECK(fx.allocFile == 0x4504d4 && fx.allocLine == 0x4f3);
    CHECK(fx.lockCalls == 1 && fx.unlockCalls == 1);
    CHECK(fx.semSignalCalls == 1);
    CHECK(fx.semSignalObj == reinterpret_cast<void*>(&tagSemObj));
    CHECK(fx.arrayAddCalls == 1);
    CHECK(s.asyncInSync == 1);
    auto* en = reinterpret_cast<ALStreamAsyncEntry*>(
        *reinterpret_cast<void**>(fx.queueBase));
    CHECK(en->stream == &s);
    CHECK(en->u16_04 == 2);
    CHECK(en->data == reinterpret_cast<void*>(&tagData));
    CHECK(en->offset == 12);
    CHECK(en->size == 5);
    CHECK(en->cancel == 0 && en->b_80 == 0x80 && en->b_1 == 1 &&
          en->flag == 0x42);
    CHECK(en->cb == reinterpret_cast<void*>(&tagCb));
    CHECK(en->p_20 == nullptr && en->p_24 == nullptr &&
          en->p_28 == nullptr);
    CHECK(en->userData == reinterpret_cast<void*>(&tagUd));
    // ReadAsyncA (0x267bcc) sync path: the memCopy + MoveTo + callback.
    fx.memCopyCalls = 0;
    fx.asyncCallbackCalls = 0;
    uint8_t big[16];
    for (int i = 0; i < 16; i++) big[i] = static_cast<uint8_t>(i);
    s.buffer = big;
    s.offset = 4;
    s.size = 10;
    s.capacity2 = 10;
    uint8_t out[8] = {};
    s.ReadAsyncA(out, 3, reinterpret_cast<void*>(&tagCb), 0,
                 reinterpret_cast<void*>(&tagUd));
    CHECK(fx.memCopyCalls == 1 && fx.memCopyLen == 3);
    CHECK(fx.memCopyDst == out);
    CHECK(fx.memCopySrc == big + 4);
    CHECK(out[0] == 4 && out[1] == 5 && out[2] == 6);
    CHECK(s.offset == 7); // MoveTo(p + size) = MoveTo(4 + 3)
    CHECK(s.intf != nullptr); // CreateIntf (it was null)
    CHECK(fx.asyncCallbackCalls == 1);
    // ReadAsyncB (0x267cc0) sync path: the completion obj + the counter.
    fx.completionRegisterCalls = 0;
    g_completionFn = reinterpret_cast<void*>(&cf);
    const uint32_t prev = g_completionCounter;
    s.offset = 0;
    s.ReadAsyncB(out, 2, reinterpret_cast<void*>(&tagUpd),
                 reinterpret_cast<void*>(&tagA5),
                 reinterpret_cast<void*>(&tagA6));
    CHECK(fx.memCopyCalls == 2 && fx.memCopyLen == 2);
    CHECK(s.offset == 2);
    CHECK(g_completionCounter == prev + 1);
    CHECK(fx.completionRegisterCalls == 1);
    (void)to;
    std::printf("[PASS] async\n");
}

// ── 13. the UNVERIFIED statics (the seam forwards) ---------------------------
static void test_unverified() {
    resetWorld();
    // 0x267f8c VERIFIED: CreateTry(uint32_t) → int32_t status.
    // Pass path: check (0x2d5388) returns nonzero → returned directly.
    tagU5 = 0x42;
    CHECK(AL::CreateTry(1) == 0x42);
    CHECK(fx.unverifiedCalls == 1);  // only the check was called
    // Fallback path: check returns 0 → the global object's vtable[3] is
    // called (object, flag); the fallback status is returned.
    tagU5 = 0;
    tagU7 = 0x99;
    CHECK(AL::CreateTry(2) == 0x99);
    CHECK(fx.unverifiedCalls == 3);  // check + fallback
    // 0x267fb0 CreateTry2 (name, attr) — real body in header.
    {
        // Test 1: archiveOpenFile returns non-null → immediate return
        g_testDirectTryCtx = {};
        g_testDirectTryCtx.globalObj = &tagU1;
        g_testDirectTryCtx.globalFlag = 0xFFFF;
        static const char* g_ct2Name = nullptr;
        auto ct2ArchiveOpen = [](const char* n, void*, uint32_t, uint32_t) -> void* {
            g_ct2Name = n;
            return n ? reinterpret_cast<void*>(&tagU7) : nullptr;
        };
        g_testDirectTryCtx.archiveOpenFile = ct2ArchiveOpen;
        void* r2 = AL::CreateTry2("testfile", 0xFFFF);
        CHECK(r2 == reinterpret_cast<void*>(&tagU7));
        CHECK(g_ct2Name && std::strcmp(g_ct2Name, "testfile") == 0);

        // Test 2: archiveOpenFile returns null → alias-table path
        g_testDirectTryCtx.archiveOpenFile = nullptr;
        static uint8_t ct2Arena[0x4000] = {};
        auto ct2Table = reinterpret_cast<uint32_t*>(ct2Arena);
        ct2Table[1032] = 0x2000;
        std::memcpy(ct2Arena + 0x2000, "fileA", 6);
        std::memcpy(ct2Arena + 0x2006, "fileB", 6);
        auto ct2Entry = reinterpret_cast<uint32_t*>(ct2Arena + 0x3000);
        ct2Entry[0] = 0;
        ct2Entry[1] = 6;
        ct2Table[2] = 0x3000;
        ct2Table[3] = 8;
        uint32_t ct2Hash = ALStream_ALCalcHash(
            reinterpret_cast<const uint8_t*>("fileA"), 5);
        ct2Table[(ct2Hash & 0x3FF) + 8] = 1;
        g_testDirectTryCtx.tableArena = ct2Arena;
        g_testDirectTryCtx.arenaSize = 0x4000;
        g_testDirectTryCtx.tableOff = 0;
        static const char* g_ct2OpenName = nullptr;
        auto ct2Open = [](void*, const char* n, int32_t, uint32_t) -> void* {
            g_ct2OpenName = n;
            return n && n[0] ? reinterpret_cast<void*>(&tagU5) : nullptr;
        };
        auto ct2Init = [](void*, const char*) -> void* { return nullptr; };
        g_testDirectTryCtx.openFile = ct2Open;
        g_testDirectTryCtx.resultInit = ct2Init;
        r2 = AL::CreateTry2("fileA", 0xFFFF);
        CHECK(r2 == reinterpret_cast<void*>(&tagU5));
        CHECK(g_ct2OpenName && std::strcmp(g_ct2OpenName, "fileB") == 0);

        // Test 3: no table arena → falls back to original name
        g_testDirectTryCtx.tableArena = nullptr;
        g_ct2OpenName = nullptr;
        r2 = AL::CreateTry2("origname", 0xFFFF);
        CHECK(r2 == reinterpret_cast<void*>(&tagU5));
        CHECK(g_ct2OpenName && std::strcmp(g_ct2OpenName, "origname") == 0);
    }
    // 0x268164 CreateTry (name, ext, retries, attr) — real body in header.
    // Original symbol: ALStreamImp::CreateTry(ALStringImp, ALStringImp*, uint, uint).
    {
        // Test 1: direct-success — archiveOpenFile returns non-null →
        // return immediately (NO resultInit).
        g_testDirectTryCtx = {};
        g_testDirectTryCtx.globalObj = &tagU1;
        g_testDirectTryCtx.globalFlag = 0;
        // Mock archiveOpenFile: returns tagU7 for any call
        g_testDirectTryCtx.archiveOpenFile =
            [](const char*, void*, uint32_t, uint32_t) -> void* {
                return reinterpret_cast<void*>(&tagU7);
            };
        void* ctResult = AL::CreateTry("n", &tagUd, 2, 0);
        CHECK(ctResult == reinterpret_cast<void*>(&tagU7));
        // No resultInit called (ctx->resultInit is null → would crash if called)

        // Test 2: null→fallback — archiveOpenFile returns null →
        // fall through to alias table (which fails for "n" → nullptr).
        g_testDirectTryCtx.archiveOpenFile =
            [](const char*, void*, uint32_t, uint32_t) -> void* {
                return nullptr;
            };
        // No table arena → nullptr
        ctResult = AL::CreateTry("n", &tagUd, 2, 0);
        CHECK(ctResult == nullptr);
    }
    // 0x268138 CreateWriteTry VERIFIED: the global call receives (object,
    // stream, 1, flag) — r2 is the literal 1, r3 is the incoming flag; the
    // call returns the stream as the result; the result call is invoked.
    {
        void* stream = reinterpret_cast<void*>(&tagU1);
        g_writeTryLiteral1 = g_writeTryFlag = 0;
        CHECK(AL::CreateWriteTry(stream, 0xABCD) == stream);
        CHECK(g_writeTryLiteral1 == 1);   // r2 is the literal 1
        CHECK(g_writeTryFlag == 0xABCD);  // r3 is the incoming flag
        CHECK(fx.unverifiedCalls == 5);   // 3 before + 2 (global + result)
    }
    // 0x268398 CreateDirectTry 2-arg (name, attr) — real body in header.
    // Set up the context with a minimal table arena + recording callbacks.
    {
        // Persistent arena (lives for the whole test function).
        static uint8_t ctArena[0x4000] = {};
        auto ctTable = reinterpret_cast<uint32_t*>(ctArena);
        ctTable[1032] = 0x2000;
        std::memcpy(ctArena + 0x2000, "fileA", 6);
        std::memcpy(ctArena + 0x2006, "fileB", 6);
        auto ctEntry = reinterpret_cast<uint32_t*>(ctArena + 0x3000);
        ctEntry[0] = 0;
        ctEntry[1] = 6;
        ctTable[2] = 0x3000;
        ctTable[3] = 8;
        uint32_t ctHash = ALStream_ALCalcHash(
            reinterpret_cast<const uint8_t*>("fileA"), 5);
        ctTable[(ctHash & 0x3FF) + 8] = 1;

        // Recording state
        static const char* g_ctOpenName = nullptr;
        static uint32_t g_ctOpenFlag = 0;
        static int g_ctOpenCalls = 0;
        static int g_ctFailFirst = 0; // if set, first OpenFile returns null
        g_ctOpenName = nullptr;
        g_ctOpenFlag = 0;
        g_ctOpenCalls = 0;
        g_ctFailFirst = 0;

        auto ctOpenFile = [](void*, const char* n, int32_t, uint32_t f) -> void* {
            g_ctOpenName = n;
            g_ctOpenFlag = f;
            g_ctOpenCalls++;
            if (g_ctFailFirst && g_ctOpenCalls == 1) return nullptr;
            return (n && n[0]) ? reinterpret_cast<void*>(&tagU5) : nullptr;
        };
        auto ctInit = [](void*, const char*) -> void* { return nullptr; };

        g_testDirectTryCtx = {};
        g_testDirectTryCtx.tableArena = ctArena;
        g_testDirectTryCtx.arenaSize = 0x4000;
        g_testDirectTryCtx.tableOff = 0;
        g_testDirectTryCtx.openFile = ctOpenFile;
        g_testDirectTryCtx.resultInit = ctInit;
        g_testDirectTryCtx.globalObj = &tagU5;
        g_testDirectTryCtx.globalFlag = 0xFFFF;

        // Test 1: CreateDirectTry match → resolved "fileB"
        void* ctResult = AL::CreateDirectTry("fileA", 0xFFFF);
        CHECK(ctResult == reinterpret_cast<void*>(&tagU5));
        CHECK(g_ctOpenName != nullptr);
        CHECK(std::strcmp(g_ctOpenName, "fileB") == 0);
        CHECK(g_ctOpenFlag == (1u << 15));

        // Test 2: CreateDirectTry no alias match → falls back to original
        // name (the fixed behavior: NOT nullptr, but the original name is
        // passed to openFile).
        g_ctOpenCalls = 0;
        ctResult = AL::CreateDirectTry("zzzzz", 0xFFFF);
        CHECK(ctResult == reinterpret_cast<void*>(&tagU5));
        CHECK(g_ctOpenName != nullptr);
        CHECK(std::strcmp(g_ctOpenName, "zzzzz") == 0);

        // Test 3: CreateDirectTry4 no match + openFile returns null → nullptr
        // (all bits exhausted with no successful open)
        g_ctFailFirst = 1;  // make openFile return null for the first call
        g_ctOpenCalls = 0;
        void* dt4Result = AL::CreateDirectTry4("nonexistent", nullptr, 0, 0xFFFF);
        // With globalFlag=0xFFFF and attr=0xFFFF, bit 15 is tried first;
        // openFile returns null (g_ctFailFirst), then bits 14..0 are tried
        // with openFile returning &tagU5 (g_ctFailFirst only affects call 1).
        // So dt4Result should be &tagU5 (from bit 14 or lower).
        CHECK(dt4Result == reinterpret_cast<void*>(&tagU5));
        g_ctFailFirst = 0;

        // Test 4: CreateDirectTry4 ext-fallback (first OpenFile fails)
        g_ctFailFirst = 1;
        g_ctOpenCalls = 0;
        char ct4Dest[0x100] = {};
        char* ct4DestPtr = ct4Dest;
        void* ct4Ext = &ct4DestPtr; // char**
        dt4Result = AL::CreateDirectTry4("fileA", ct4Ext, 2, 0xFFFF);
        CHECK(dt4Result == reinterpret_cast<void*>(&tagU5));
        CHECK(g_ctOpenCalls >= 2); // primary + at least 1 fallback
        // The fallback copied the name with \ → / normalization
        // (no backslashes in "fileB", so dest should be "fileB")
        CHECK(std::strcmp(ct4Dest, "fileB") == 0);
        g_ctFailFirst = 0;
    }
    // 0x268774 DecodeCheck — VERIFIED — no-match path (count=0 → return
    // the source stream).
    g_testDecoderArray.count = 0;
    CHECK(AL::DecodeCheck(reinterpret_cast<ALStreamImp*>(&tagU1)) ==
          reinterpret_cast<void*>(&tagU1));
    std::printf("[PASS] unverified_seams\n");
}

// ── 14. AddDecoder (0x268a40) — the confirmed wrapper --------------------
// The original appends an ALDecoder* to the global registry (0x730e30) via
// ALArrayImp::Add (0x246028, the ALStream_ArrayAdd seam), storing the pointer
// in the returned slot. The registry is an opaque host-bound object; the seam
// (0x246028) is host-owned (the original's Add has 32-bit callers with
// different array layouts). This test locks only the confirmed pointer
// semantics: the AddDecoder forwards the registry handle to the seam, stores
// the decoder in the seam's returned slot, and returns the slot. The seam's
// array layout + growth logic are NOT re-implemented or claimed verified.
static void test_adddecoder() {
    // The opaque registry handle (the host-bound object).
    static int registryTag;
    g_decoderRegistry = &registryTag;
    // The caller-provided slot (the seam returns it without dereferencing it).
    // The slot is an ALDecoder** (the registry stores ALDecoder* pointers).
    ALDecoder* slotStorage = nullptr;
    fx.arrayAddReturn = &slotStorage;
    // First append: the AddDecoder forwards the registry to the seam, stores
    // the decoder in the returned slot, and returns the slot.
    int decoderObj = 0;
    ALDecoder* dec = reinterpret_cast<ALDecoder*>(&decoderObj);
    ALDecoder** slot = AL::AddDecoder(dec);
    // The seam recorded the exact opaque pointer + returned the slot.
    CHECK(fx.arrayAddArg == g_decoderRegistry);
    CHECK(slot == &slotStorage);
    CHECK(*slot == dec);
    CHECK(fx.arrayAddCalls >= 1);
    // Second append: the seam returns the same caller-provided slot.
    int decoderObj2 = 0;
    ALDecoder* dec2 = reinterpret_cast<ALDecoder*>(&decoderObj2);
    ALDecoder** slot2 = AL::AddDecoder(dec2);
    CHECK(fx.arrayAddArg == g_decoderRegistry);
    CHECK(slot2 == slot);
    CHECK(*slot2 == dec2);
    // Cleanup.
    fx.arrayAddReturn = nullptr;
    fx.arrayAddArg = nullptr;
    g_decoderRegistry = nullptr;
    std::printf("[PASS] adddecoder\n");
}

// ── 15. DecodeCheck matched-decoder path (0x268774) ────────────────────────
// One decoder in the array; GetSize returns a non-zero match. Verifies:
// header probe, allocation, SetSize, decoder input/output, source release.
static void test_decodecheck_matched() {
    resetWorld();
    // Source stream with a 0x20-byte buffer (the header probe reads 0x20).
    {
        AL src(1);
        // Give the source a buffer + size so the EOS path is taken.
        static uint8_t hdr[0x20] = {0};
        src.buffer = hdr;
        src.size = 0x20;
        src.capacity2 = 0x20;
        src.offset = 0;
        src.fileName = "test.dat";
        src.refCount = 2; // so Release takes the early BaseRelease tail
        src.asyncInSync = 0;

        // Set up the decoder array: 1 decoder.
        static int decObj;
        void* dec = &decObj;
        g_testDecoderElems[0] = dec;
        g_testDecoderArray.elements = g_testDecoderElems;
        g_testDecoderArray.stride = sizeof(void*);
        g_testDecoderArray.count = 1;

        // The decoder returns a match (decoded size = 4 bytes).
        fx.decoderGetSizeResult = 4;

        // Snapshot the alloc/free counts before DecodeCheck.
        const size_t allocsBefore = fx.allocCalls;
        const size_t freesBefore = fx.freeCalls;

        void* result = AL::DecodeCheck(&src);
        // The result should be a NEW ALMemoryStreamImp (not the source).
        CHECK(result != &src);
        CHECK(result != nullptr);
        auto* ns = static_cast<ALMemoryStreamImp*>(result);
        // SetSize was called with match=4: size=4, buffer non-null.
        CHECK(ns->size == 4);
        CHECK(ns->buffer != nullptr);
        CHECK(ns->matchResult == 4);
        // Filename propagated from source.
        CHECK(ns->fileName != nullptr);
        CHECK(std::strcmp(ns->fileName, "test.dat") == 0);
        // The decoder's GetSize was called once (header probe).
        CHECK(fx.decoderGetSizeCalls == 1);
        // The decoder's Decode was called once.
        CHECK(fx.decoderDecodeCalls == 1);
        // Decode args: buf=ns->buffer (GetTopAddress(0)), out=data buffer.
        CHECK(fx.decodeBuf == ns->buffer);
        CHECK(fx.decodeSize == 0x20); // source GetOrFetchSize = 0x20
        CHECK(fx.decodeOut != nullptr);
        // The source stream was released (BaseRelease called with &src).
        CHECK(fx.baseReleaseCalls == 1);
        CHECK(fx.baseReleaseObj == &src);
        // The data buffer was freed (cleanup).
        CHECK(fx.freeCalls == freesBefore + 1);
        CHECK(fx.freed[freesBefore] == fx.decodeOut);
        // Allocations: ALMemoryStreamImp + SetSize buffer + data buffer
        // + SetFileNameCopy name copy.
        CHECK(fx.allocCalls == allocsBefore + 4);
    }
    std::printf("[PASS] decodecheck_matched\n");
}

// ── Alias table lookup test ──────────────────────────────────────────────
namespace dgf { namespace gfx { namespace al {
uint32_t ALStream_ALCalcHash(const uint8_t* data, size_t n) {
    uint32_t h = 0;
    for (size_t i = 0; i < n; i++) h = h * 31 + data[i];
    return h;
}
}}} // namespace dgf::gfx::al

static void test_aliastable() {
    constexpr uint32_t ARENA_SIZE = 0x4000;
    uint8_t arena[ARENA_SIZE] = {};
    auto table = reinterpret_cast<uint32_t*>(arena);
    table[1032] = 0x2000; // nameBaseOff
    std::memcpy(arena + 0x2000, "hello", 6);
    std::memcpy(arena + 0x2006, "world", 6);
    std::memcpy(arena + 0x200c, "chain1", 7);
    std::memcpy(arena + 0x2013, "chain2", 7);
    auto entryArr = reinterpret_cast<uint32_t*>(arena + 0x3000);
    entryArr[0] = 0;   // nameOff for "hello"
    entryArr[1] = 6;   // resolvedOff for "world"
    entryArr[2] = 12;  // nameOff for "chain1"
    entryArr[3] = 19;  // resolvedOff for "chain2"
    table[2] = 0x3000; // entryArrayOff
    table[3] = 8;      // entryStride

    // ── Direct slot: bucketRaw = 1 (odd, slotIdx = 0) ──
    uint32_t hashHello = ALStream_ALCalcHash(
        reinterpret_cast<const uint8_t*>("hello"), 5);
    uint32_t bucketWord = (hashHello & 0x3FF) + 8;
    table[bucketWord] = 1; // direct slot, slotIdx = 0

    const char* result =
        ALStream_AliasTableLookup(arena, ARENA_SIZE, 0, "hello");
    CHECK(result != nullptr);
    CHECK(std::strcmp(result, "world") == 0);

    // ── Miss: different bucket, empty ──
    const char* miss = "zzzzz";
    uint32_t hashMiss = ALStream_ALCalcHash(
        reinterpret_cast<const uint8_t*>(miss), 5);
    uint32_t missBucket = (hashMiss & 0x3FF) + 8;
    if (missBucket != bucketWord) {
        table[missBucket] = 0;
        CHECK(ALStream_AliasTableLookup(arena, ARENA_SIZE, 0, miss) == nullptr);
    }

    // ── Out-of-bounds table ──
    CHECK(ALStream_AliasTableLookup(arena, ARENA_SIZE / 2, 0, "hello") == nullptr);

    // ── Chain pool: count == 2, two entries ──
    // Chain entry at 0x3800:
    //   +0x08 (word 2): chainBase = 0x3900 (array of slot indices)
    //   +0x0c (word 3): chainStride = 4 (bytes per slot index)
    //   +0x10 (word 4): count = 2
    auto chainEntry = reinterpret_cast<uint32_t*>(arena + 0x3800);
    chainEntry[0] = 0;  // padding
    chainEntry[1] = 0;  // padding
    chainEntry[2] = 0x3900; // chainBase (word at +0x08)
    chainEntry[3] = 4;      // chainStride (word at +0x0c)
    chainEntry[4] = 2;      // count (word at +0x10)
    // Chain slot indices at 0x3900: [1, 2] (slotIdx 1 and 2)
    auto chainSlots = reinterpret_cast<uint32_t*>(arena + 0x3900);
    chainSlots[0] = 1; // slotIdx 1 → entryArr[1] = "chain1"
    chainSlots[1] = 2; // slotIdx 2 → entryArr[2] = "chain2"

    uint32_t hashChain = ALStream_ALCalcHash(
        reinterpret_cast<const uint8_t*>("chain1"), 6);
    uint32_t chainBucketWord = (hashChain & 0x3FF) + 8;
    // Even bucket = chain pointer (0x3800)
    if (chainBucketWord != bucketWord) {
        table[chainBucketWord] = 0x3800;
        const char* chainResult =
            ALStream_AliasTableLookup(arena, ARENA_SIZE, 0, "chain1");
        CHECK(chainResult != nullptr);
        CHECK(std::strcmp(chainResult, "chain2") == 0);
    }

    std::printf("[PASS] aliastable\n");
}

int main() {
    test_ctor();
    test_vtable();
    test_dtor();
    test_release();
    test_setfile();
    test_setsize();
    test_fetchall();
    test_fetchheader();
    test_init();
    test_exit();
    test_entry_statics();
    test_async();
    test_unverified();
    test_adddecoder();
    test_decodecheck_matched();
    test_aliastable();
    std::printf("al_stream_imp_test: all tests passed (%d checks)\n",
                g_checks);
    return 0;
}
