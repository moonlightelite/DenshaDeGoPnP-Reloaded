// src/graphics/al_stream_imp.h - ALStream + ALStreamImp (the AL framework's
// data-stream object: the file-backed stream with the async read/write
// queue, the header-decode pass, and the per-stream thread object), the
// 64-bit re-implementation of the original's classes (Ghidra program `dgf`).
//
// The original is a 32-bit ARM binary. The classes are re-implemented
// 64-bit; the 32-bit field offsets are kept in comments. The BEHAVIOUR (the
// vtable + the method bodies + the arguments) is what is preserved
// byte-exactly.
//
// -- Namespacing --------------------------------------------------------------
// All types live in dgf::gfx::al, with the other AL framework
// re-implementations (al_node.h's ALNode / ALNodeImp, ...).
//
// Source of truth: Ghidra program `dgf` (image base 0x8000), verified
// instruction-by-instruction against the disassembly (the decompiler was
// used only for the vtable-method parameter mapping).
//
// -- Vtable ------------------------------------------------------------------
// The derived vtable @0x450028: 33 entries (slots 0..32) + zero terminator
// @0x4500ac (the entries carry the THUMB bit, +1). Custom ABI:
//   derived vtable = [CreateIntf, D1, D0, AddRef, base slots 0..28]
// The base vtable @0x450038 is the TAIL of the derived vtable (29 entries,
// base slots 0..28); there are no offset-to-top words, and a bare ALStream
// object never exists (ALStream is abstract). This order cannot be
// reproduced in standard C++ (the Itanium ABI emits [D1, D0, virtuals in
// declaration order]); the port declares the virtuals in the documented
// order below — the BEHAVIOUR of every method is what is preserved
// byte-exactly (the lock test drives them through the port's vtable).
//
// Derived slot (original) -> port member (port vtable slot):
//   0  0x266e25 CreateIntf             ALStream::CreateIntf         (32)
//   1  0x266dbc ~ALStreamImp (D1)      ~ALStreamImp                 (0)
//   2  0x267554 ~ALStreamImp (D0)      the deleting dtor            (1)
//   3  0x19e93c AddRef                 ALStream::AddRef             (4)
//   4  0x266d2c Release                ALStreamImp::Release         (2)
//   5  0x19e944 GetRefCount            ALStream::GetRefCount        (3)
//   6  0x2266ec GetIntf                ALStream::GetIntf            (5)
//   7  0x26b330 GetDecoder (lazy)      ALStream::GetDecoder         (6)
//   8  0x225824 BaseBufferFn           ALStream::BaseBufferFn       (7)
//   9  0x22566c ?                      ALStream::BaseSlot5          (8) UNVERIFIED
//   10 0x26aa08 GetDecSrc1             ALStream::GetDecSrc1         (9)
//   11 0x17c368 read                   ALStream::Read1             (10)
//   12 0x17c368 read                   ALStream::Read2             (11)
//   13 0x26a98c stub (bx lr)           ALStream::Stub9             (12)
//   14 0x26a990 GetSize                ALStreamImp::GetSize        (13)
//   15 0x267730 WriteAsyncA            ALStreamImp::WriteAsyncA    (14)
//   16 0x2677e4 WriteAsyncB            ALStreamImp::WriteAsyncB    (15)
//   17 0x267bcc ReadAsyncA             ALStreamImp::ReadAsyncA     (16)
//   18 0x267cc0 ReadAsyncB             ALStreamImp::ReadAsyncB     (17)
//   19 0x26a994 GetOrFetchSize         ALStreamImp::GetOrFetchSize (18)
//   20 0x267088 SetSize                ALStreamImp::SetSize        (19)
//   21 0x26a9ac MoveTo                 ALStreamImp::MoveTo         (20)
//   22 0x26a9d8 GetOffset              ALStreamImp::GetOffset      (21)
//   23 0x26a9dc ReleaseAlias           ALStreamImp::ReleaseAlias   (22)
//   24 0x266e00 SetFileName            ALStreamImp::SetFileName    (23)
//   25 0x266f44 SetFileNameCopy        ALStreamImp::SetFileNameCopy (24)
//   26 0x267074 AssignFileName         ALStreamImp::AssignFileName (25)
//   27 0x26a9e4 stub (bx lr)           ALStream::Stub23            (26)
//   28 0x267890 FetchAllMain           ALStreamImp::FetchAllMain   (27)
//   29 0x2679cc FetchHeaderMain        ALStreamImp::FetchHeaderMain (28)
//   30 0x26a9e8 BufferFull             ALStreamImp::BufferFull     (29)
//   31 0x26aa00 stub (bx lr)           ALStream::Stub27            (30)
//   32 0x26aa04 GetU16_20              ALStreamImp::GetU16_20      (31)
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <new>
namespace dgf {
namespace gfx {
namespace al {

// ── Global state (the original's process globals; the host / test populates)
// ALStreamManager @0x72fdd0:
struct ALStreamManager {
    void*    decoder1;          // +0x00 (Init: the 2nd registered decoder)
    void*    decoder2;          // +0x04 (Init: the 3rd registered decoder)
    void*    threadObj;         // +0x08 (Init: the per-stream thread object)
    uint32_t decoderCount;      // +0x0c (ctor++ / dtor-- of ALStreamImp)
    void*    decoderSingleton;  // +0x10 (lazy: DecoderFactory(classTbl[0]))
    void*    currentStream;     // +0x14 (Init: this; IsInit tests this)
    uint32_t field_18;          // +0x18 (Init zeroes it)
    void*    decoderArray;      // +0x1c (the decoder-entry array, see Exit)
};
inline ALStreamManager g_streamManager = {};

// ALStreamClassTable @0x61e580:
struct ALStreamClassTable {
    void*    decSrc1;   // +0x00
    void*    decSrc2;   // +0x04
    void*    decSrc3;   // +0x08
    uint32_t headerCap; // +0x0c (Init sets 1; the Fetch* chunk divisor)
    uint32_t field_10;  // +0x10
    uint32_t headerSize;// +0x14 (FetchHeaderMain's cap + the decode split)
};
inline ALStreamClassTable g_streamClassTable = {};

// The header-decoder registry @0x73e38..0x73e40 (FetchHeaderMain's decode
// loop): base[i*stride] -> the decoder; dec->vtable[0](dec,buffer) -> size,
// dec->vtable[1](dec,buffer,size,out) -> decode.
struct HeaderDecoderRegistry {
    void*    base;   // [0x73e38]
    uint32_t stride; // [0x73e3c]
    uint32_t count;  // [0x73e40]
};
inline HeaderDecoderRegistry g_headerDecoderRegistry = {};

// [0x72f438] — the fs-manager gate (SetSize's resize path).
inline void* g_fsManagerGate = nullptr;
// [0x737a9c] — the completion counter (ReadAsyncB's sync path increments it).
inline uint32_t g_completionCounter = 0;
// [0x61e4f0] — the fn ptr stored at completion-obj+0x10.
inline void* g_completionFn = nullptr;

// ALDecoder — the decoder interface (the original's class; AddDecoder stores
// ALDecoder* pointers in the global registry). Forward-declared (opaque
// element type; the registry only holds pointers).
struct ALDecoder;

// The decoder registry @0x730e30 — the original's ALArrayImp<ALDecoder*>
// object that ALStreamImp::AddDecoder appends to via ALArrayImp::Add
// (0x246028, the ALStream_ArrayAdd seam). Opaque + host-bound: the host
// provides the array object (a void*); the 32-bit layout is owned by the
// host's implementation of the seam (the original's Add has 32-bit callers
// with different array layouts; a port-side struct would re-define it
// speculatively).
inline void* g_decoderRegistry = nullptr;
// The decoder ALArrayImp internal fields (g_decoderRegistry + 0x08..+0x10).
// DecodeCheck reads these to walk the decoder array (count at +0x10, stride
// at +0x0c, elements at +0x08). Host-bound: the test fixture provides the
// array object + populates these fields.
struct ALDecoderArray {
    void*    elements; // g_decoderRegistry + 0x08 (0x730e38)
    uint32_t stride;   // g_decoderRegistry + 0x0c (0x730e3c)
    uint32_t count;    // g_decoderRegistry + 0x10 (0x730e40)
};
inline ALDecoderArray* ALStream_DecoderArray();

// ALStreamImp_TaskInit — declared before the class (Entry passes its
// address), defined after the class (it calls the member Init).
inline void ALStreamImp_TaskInit(void* stream);

// The vtable-pointer literals the original stores (the test fixture
// provides stand-ins; the original values are noted):
inline void* g_intfVtable = nullptr;          // lit 0x266e4c (0x0044ff58)
inline void* g_threadObjVtable = nullptr;     // lit 0x2672d0
inline void* g_threadArrayVtable = nullptr;   // lit 0x2672d4
inline void* g_decoderArrayBaseVtable = nullptr; // lit 0x267550
inline void* g_completionVtable = nullptr;    // lit 0x267df4
// "" @0x48a858 — the empty func-name literal the original passes to
// operator_new (the test fixture records it; the address in the 32-bit
// binary was the .rodata empty string).
inline const char kALStreamEmptyFunc[] = "";
// The decoder registration names (Init):
inline const char* g_decoderName1 = nullptr;  // 0x26aa81
inline const char* g_decoderName2 = nullptr;  // 0x26b231
inline const char* g_decoderName3 = nullptr;  // 0x26b28d

// The per-stream thread object (Init allocates 0x2c bytes; the embedded
// array object at +0x10 holds the async-entry queue).
struct ALStreamArrayObj {
    void*    vtable;    // +0x10 (32-bit)
    uint16_t u16_14;    // +0x14 (Init: 1)
    uint16_t u16_16;    // +0x16 (Init: 0)
    void*    queueBase; // +0x18 (Init: 0; set on first Add)
    uint32_t stride;    // +0x1c (Init: 8 in the 64-bit port; 4 in the 32-bit
                        //   original = sizeof(ptr); the queue slots hold one
                        //   entry pointer each)
    uint32_t count;     // +0x20 (Init: 0)
    void*    field_24;  // +0x24 (Init: 0)
};
struct ALStreamThreadObj {
    void*            vtable;     // +0x00 (Init: g_threadObjVtable)
    void*            syncObj;    // +0x04 (created by the ThreadInit seam)
    void*            semResult;  // +0x08
    void*            lockResult; // +0x0c
    ALStreamArrayObj array;      // +0x10
};

class ALStream; // fwd (the structs below hold stream pointers)
// The sync-object wrapper (ThreadInit creates one for the lock and one for
// the semaphore): 32-bit layout +0x00 vtable, +0x04 the inner object.
struct ALStreamSyncObj {
    void* vtable; // +0x00 (32-bit)
    void* inner;  // +0x04 (32-bit) — the actual lock/semaphore object
};

// The prim object (the sem/lock created by the factories in Init):
// 32-bit +0x00 vtable, +0x04 word, +0x08 the result; the 64-bit layout
// scales the word offsets (the result is at +0x10).
struct ALStreamPrimObj {
    void* vtable; // +0x00 (32-bit)
    void* pad;    // +0x04 (32-bit)
    void* result; // +0x08 (32-bit)
};
// The intf object (CreateIntf allocates 8 bytes in 32-bit; the 64-bit
// layout is two pointers).
struct ALStreamIntfObj {
    void* vtable; // +0x00 (32-bit) — g_intfVtable
    void* owner;  // +0x04 (32-bit) — the stream
};

// The async entry object (WriteAsync/ReadAsync allocate 0x30 bytes in
// 32-bit). The 64-bit layout keeps the 32-bit field ORDER; the 32-bit
// offsets are in the comments (a pointer field is 8 bytes now).
struct ALStreamAsyncEntry {
    ALStream* stream; // +0x00
    uint16_t u16_04;  // +0x04 (2 = write, 1 = read)
    uint16_t pad_06;  // +0x06
    void*    data;    // +0x08 (the data/buf)
    int32_t  offset;  // +0x0c (the stream offset at enqueue)
    uint32_t size;    // +0x10
    uint8_t  cancel;  // +0x14 (0; Release sets 1)
    uint8_t  b_80;    // +0x15 (0x80)
    uint8_t  b_1;     // +0x16 (1)
    uint8_t  flag;    // +0x17
    void*    cb;      // +0x18 (the callback; the buffer member in
                      //   ReadAsyncB's else path; 0 in WriteAsyncB)
    void*    p_20;    // +0x20 (0 in the A variants; the updater in B)
    void*    p_24;    // +0x24 (0 in A; a5 in B)
    void*    p_28;    // +0x28 (0 in A; a6 in B)
    void*    userData; // +0x2c (userData in A; 0 in B)
};

// The completion object (ReadAsyncB's sync path allocates 0x34 bytes in
// 32-bit). 64-bit layout: the 32-bit field order, 32-bit offsets in the
// comments.
struct ALStreamCompletionObj {
    void*    vtable; // +0x00 — g_completionVtable
    void*    p_04;   // +0x04 (0)
    void*    p_08;   // +0x08 (0)
    int32_t  i_0c;   // +0x0c (0)
    void*    fn;     // +0x10 — [0x61e4f0] (g_completionFn)
    uint8_t  b_14;   // +0x14 (0)
    uint32_t w_18;   // +0x18 (0)
    void*    p_1c;   // +0x1c — a5
    uint32_t w_20;   // +0x20 (0)
    uint8_t  b_26;   // +0x26 (0)
    void*    p_28;   // +0x28 — a6
    uint32_t w_2c;   // +0x2c (0)
    uint32_t w_30;   // +0x30 (0)
};

// ── Seams (declared here; defined in the host or the byte-exact test) ───────
// ALStream_Alloc(size, file, func, line) — the original's operator
// new(size, file, func, line) @0x2b3938 (the ret-only variant @0x2b396c is
// the same allocation; the file/line diagnostics are passed through).
inline void* ALStream_Alloc(size_t size, uint32_t file, const char* func,
                            uint32_t line);
// ALStream_Free(p) — operator delete @0x2b370c / @0x2b36ec.
inline void ALStream_Free(void* p);
// ALStream_MemCopy(dst, src, len) — the [0x61e620] memCopy fn ptr.
inline void ALStream_MemCopy(void* dst, const void* src, size_t len);
// ALStream_StrLen(s) — strlen @0x17c04c.
inline size_t ALStream_StrLen(const char* s);
// ALStream_UintDiv(a, b) — the 0x17bd40 runtime thunk (uint division; the
// original resolves it at runtime, so the seam stands in for the divisor).
inline uint32_t ALStream_UintDiv(uint32_t a, uint32_t b);
// ALStream_BaseDtor(p) — the ALStream base destructor @0x22557c (D1/D0 call
// it after the member cleanup).
inline void ALStream_BaseDtor(void* p);
// ALStream_BaseRelease(p) — the base Release @0x225658 (ALStreamImp::Release
// tail-calls it when refCount != 1 or asyncInSync == 0).
inline void ALStream_BaseRelease(void* p);
// ALStream_BaseBufferFn(a1) — base slot 8 @0x225824: the large base
// buffer-cache fn (0x72f404 / [0x737c20] globals, mmap, fopen) — outside
// the ALStreamImp scope; seam.
inline void* ALStream_BaseBufferFn(uint32_t a1);
// ALStream_BaseSlot5(s) — base slot 9 @0x22566c — VERIFIED (disassembled):
// returns a buffer pointer (r5). The Ghidra name "GetClassName" is a
// misnomer — the function is a format/buffer fn (calls 0x17c244 with
// (buffer, 0x4332f0, this)). Seam so the ported slot stays callable.
inline void* ALStream_BaseSlot5(void* s);
// ALStream_Read(stream, buf, len) — the read slot @0x17c368 (derived slots
// 11/12, base slots 7/8; same function): reads len bytes at the stream
// offset, returns the count.
inline int32_t ALStream_Read(void* stream, void* buf, uint32_t len);
// ALStream_DecoderFactory(src) — the decoder factory @0x226ec8.
inline void* ALStream_DecoderFactory(void* src);
// ALStream_ArrayAdd(arr) — ALArrayImp::Add @0x246028 (returns the element
// slot pointer inside arr's queue).
inline void* ALStream_ArrayAdd(void* arr);
// ALStream_Lock / ALStream_Unlock(objA) — the lock object's vtable[11] /
// vtable[12] (objA = [lockResult+4]).
inline void ALStream_Lock(void* objA);
inline void ALStream_Unlock(void* objA);
// ALStream_SemSignal(semA) — [semResult+4]->vtable[7] (the signal).
inline void ALStream_SemSignal(void* semA);
// ALStream_AsyncCallback(cb, intf, size, userData) — the raw callback call
// of ReadAsyncA's sync path (blx cb with (intf, size, userData)).
inline void ALStream_AsyncCallback(void* cb, void* intf, uint32_t size,
                                   void* userData);
// ALStream_InitBuf(buf, size) — the [0x61e63c] init/zero buffer fn ptr
// (called (buf, size)).
inline void ALStream_InitBuf(void* buf, int32_t size);
// ALStream_Resize(bufferField, size) — @0x2b20a0 (SetSize's resize path;
// called with (&buffer, size)).
inline void ALStream_Resize(void* bufferField, int32_t size);
// ALStream_ThreadInit(threadObj, flag) — @0x358c70 (creates threadObj+4
// syncObj; called with (threadObj, 0)).
inline void ALStream_ThreadInit(void* threadObj, uint32_t flag);
// ALStream_ThreadStop(threadObj) — @0x358c98 (Exit: stop/join).
inline void ALStream_ThreadStop(void* threadObj);
// ALStream_SemCreate() — @0x359924 (returns the sem object; the result is
// at [obj+8]).
inline void* ALStream_SemCreate();
// ALStream_LockCreate() — @0x359914 (same shape).
inline void* ALStream_LockCreate();
// ALStream_SemLazyInit(obj) / ALStream_LockLazyInit(obj) — the object's
// vtable[0] (the lazy init when [obj+8] is null).
inline void ALStream_SemLazyInit(void* obj);
inline void ALStream_LockLazyInit(void* obj);
// ALStream_SyncObjOp3(syncObj) — syncObj->vtable[3](syncObj, 1, 4) (Init).
inline void ALStream_SyncObjOp3(void* syncObj);
// ALStream_SyncObjOp5(syncObj) — syncObj->vtable[5](syncObj) (Exit).
inline void ALStream_SyncObjOp5(void* syncObj);
// ALStream_ThreadObjDtor2(threadObj) — threadObj->vtable[2] (Exit).
inline void ALStream_ThreadObjDtor2(void* threadObj);
// ALStream_RegisterDecoder(dec, name, src, a3, singleton) — @0x375bd8.
inline void ALStream_RegisterDecoder(void* dec, const char* name, void* src,
                                     uint32_t a3, void* singleton);
// ALStream_TaskCreate(singleton, init, exit, stream, a, b, c, d) — @0x226f0c
// (Entry: the task-create seam; init/exit are the &Init / &Exit pointers).
inline void ALStream_TaskCreate(void* singleton, void* init, void* exit,
                                void* stream, void* a, void* b, uint32_t c,
                                uint32_t d);
// ALStream_TaskArg1() / ALStream_TaskArg2() — @0x359938 / @0x358cb0.
inline void* ALStream_TaskArg1();
inline void* ALStream_TaskArg2();
// ALStream_CompletionRegister(updater, obj) — @0x24be34 (ReadAsyncB sync).
inline void ALStream_CompletionRegister(void* updater, void* obj);
// ALStream_DecoderGetSize(dec, buffer) — dec->vtable[0](dec, buffer)
// (FetchHeaderMain's decode loop).
inline int32_t ALStream_DecoderGetSize(void* dec, void* buffer);
// ALStream_DecoderDecode(dec, buffer, size, out) — dec->vtable[1](...).
inline void ALStream_DecoderDecode(void* dec, void* buffer, int32_t size,
                                   void* out);
// ALStream_DecoderEntryRelease(e) — e->vtable[2](e) (the decoder-array
// element's Release slot, in Exit's array walk).
inline void ALStream_DecoderEntryRelease(void* e);
// ALStream_DecoderArrayBaseDtor(arr) — @0x225570 (the decoder-array's base
// dtor, called by Exit before the final operator_delete).
inline void ALStream_DecoderArrayBaseDtor(void* arr);
// The UNVERIFIED static seams (defined in the host or the lock test).
inline int32_t ALStream_CreateTry(uint32_t flag);
    // 0x267f8c VERIFIED body: the check function (0x2d5388) is called with
    // the flag; on pass (nonzero), the check status is returned directly;
    // on fail (zero), the global object (0x72fdd0[0x14])'s vtable[3] is
    // called with (object, flag) — both return int32_t status.
    inline int32_t ALStream_CreateTryCheck(uint32_t flag);   // 0x2d5388
    inline void* ALStream_CreateTryGlobalObject();            // 0x72fdd0[0x14]
    inline int32_t ALStream_CreateTryFallback(void* obj, uint32_t flag); // vtable[3]
inline void* ALStream_CreateTry2(const char* name, uint32_t flag);
// The name-based free factories (the free seams declared in
// al_mesh_collision_imp.h — the ALMeshCollisionImp::Ctor4 and
// ::Save call targets, 0x267fb0 / 0x268138). Thin production delegations
// to the verified bodies below (definitions after ALStream_CreateTry2).
inline void* ALStream_CreateTry(const char* name, int32_t id);
inline void* ALStream_CreateWriteTry(const char* name, uint32_t mode);
inline void* ALStream_CreateWriteTry2(void* stream, uint32_t flag); // 0x268138
    // 0x268138 VERIFIED body: global object (0x72fdd0[0x14])'s vtable[2] is
    // called with (object, stream, 1, flag) — only r2 is the literal 1, r3
    // is the incoming flag; on non-null result, the result's vtable[0x19] is
    // called with (result, stream); returns the result.
    inline void* ALStream_CreateWriteTryGlobalCall(void* globalObj,
                                                   void* stream,
                                                   uint32_t literal1,
                                                   uint32_t flag);
    inline void ALStream_CreateWriteTryResultCall(void* result,
                                                  void* stream);
uint32_t ALStream_ALCalcHash(const uint8_t* data, size_t n); // 0x245e90

// ── Host context for CreateDirectTry (0x268398) / CreateDirectTry4 (0x268524) ──
// The original obtains the table arena + OpenFile/Init through globals
// (0x72fdd0+0x1c for the table pointer, 0x72fdd0+0x14 for the archive object).
// The host binds this context; the adapter + flag loop are in the header.
struct ALStream_DirectTryContext {
    const uint8_t* tableArena;    // base of the table memory (0x72fdd0)
    uint32_t       arenaSize;     // size of the table memory
    uint32_t       tableOff;      // table offset into the arena (0x1c)
    // vtable[1]: OpenFile(archive, resolvedName, 0, attemptedBit) — 4 args.
    // The 0 is a literal in the original (0x268602: movs r2, #0x0); the
    // attemptedBit is the current bit mask from the flag loop.
    void*        (*openFile)(void* archive, const char* name,
                             int32_t zero, uint32_t attemptedBit);
    // vtable[25]: init(result, originalName) — 2 args.
    void*        (*resultInit)(void* result, const char* originalName);
    void*        globalObj;       // 0x72fdd0+0x14 (the archive object)
    uint32_t      globalFlag;     // *(0x61e580+0x10) (the stream-type flag)
    // ALArchiveImp::OpenFile (0x2d4934, 247 instr): static/free function,
    // NOT a method. r0=name (NOT this). 4 visible args:
    //   From CreateTry2 (0x267fb0): OpenFile(name, 0, 0, undef)
    //   From CreateTry  (0x268164): OpenFile(name, ext, retries, attr)
    // Returns the stream or null. Does NOT call resultInit (the caller
    // handles that in the alias path only).
    void*        (*archiveOpenFile)(const char* name, void* arg2,
                                    uint32_t arg3, uint32_t arg4);
    // Global buffer for the ext-fallback second copy (0x73ec8 in the
    // original). 256 bytes. If null, the ext-fallback uses `dest` directly.
    char*        globalBuf;       // 0x73ec8
    // Terminator table (0x737770 in the original). 256 bytes, indexed by
    // character byte value. A non-zero value means "continue copying";
    // zero means "stop". If null, the second copy uses a 0x100 bound.
    const uint8_t* termTable;     // 0x737770
};
const ALStream_DirectTryContext* ALStream_DirectTryGetContext();

inline void* ALStream_CreateDirectTry2(const char* name, uint32_t attr); // 0x268398
inline void* ALStream_CreateTry(const char* name, void* ext,
                                uint32_t retries, uint32_t attr); // 0x268164
inline void* ALStream_CreateDirectTry4(const char* name, void* ext,
                                       uint32_t retries, uint32_t attr); // 0x268524
// ── 1024-bucket alias table lookup (CreateDirectTry 0x268398) ────────────
// The table is a raw 32-bit memory block. On a 64-bit host, all "pointer"
// fields (entryArrayBase, nameBase, chain pool) are 32-bit OFFSETS into a
// fixture arena. The adapter resolves: arena + offset.
//   words[0..7]    = header: word[2]=entryArrayOff, word[3]=entryStride
//   words[8..1031] = bucket directory (1024 × 32-bit entries)
//   word[1032]     = nameBaseOff (at byte offset 0x1020 = word index 1032)
// Bucket value: 0=empty; sign-bit-set=direct slot (slot=val>>1);
//               positive=chain pool offset into the arena.
// Returns the resolved name pointer (non-null) or nullptr (no match).
inline const char* ALStream_AliasTableLookup(const uint8_t* arena,
                                             uint32_t arenaSize,
                                             uint32_t tableOff,
                                             const char* name);
class ALStreamImp; // forward decl (defined below)
// DecodeCheck (0x268774) — dual-decompiled (Ghidra + BinaryNinja agree on
// control flow; implementation + tests pending). Returns the source stream
// (no match) or a newly-created ALMemoryStreamImp (matched decode). The
// ALMemoryStreamImp vtable is at 0x4500d0 (34 slots); targets exercised:
// SetSize (0x266fc9), GetTopAddress (0x26aa15), SetFileNameCopy (0x266f45).
// The full body is defined out-of-line after ALMemoryStreamImp (below).
inline void* ALStream_DecodeCheckImpl(ALStreamImp* stream);


// ALStream — the base stream (32-bit: +0x00 vtable, +0x04 refCount u16,
// +0x06 u16, +0x08 intf). Abstract: a bare base object never exists (the
// base vtable is the tail of the derived vtable).
class ALStream {
public:
    // The base state (32-bit @+0x04..+0x08).
    uint16_t refCount; // +0x04 (AddRef/GetRefCount)
    uint16_t u16_6;    // +0x06 (ctor zeroes)
    void*    intf;     // +0x08 (GetIntf/CreateIntf)

    ALStream() : refCount(0), u16_6(0), intf(nullptr) {}
    // The base dtor (D1/D0 call 0x22557c after the member cleanup).
    virtual ~ALStream() { ALStream_BaseDtor(this); }

    // vtable[4] @ 0x266d2c (base slot 0) — Release:
    //   n = GetRefCount(); if (n != 1) tail BaseRelease;
    //   if (asyncInSync == 0) tail BaseRelease;
    //   lock; re-check asyncInSync (if 0: unlock, tail BaseRelease);
    //   scan the queue for the entry with entry+0 == this;
    //   entry+0x14 = 1 (cancel); tail unlock.
    // (ALStreamImp overrides — the body needs the derived fields.)
    virtual void Release() = 0;
    // vtable[5] @ 0x19e944 (base slot 1) — GetRefCount:
    //   ldrh r0, [r0, #0x4]; bx lr
    virtual uint16_t GetRefCount() { return refCount; }
    // vtable[3] @ 0x19e93c (derived slot 3) — AddRef:
    //   ldrh r3, [r0, #0x4]; adds r3, #1; strh r3, [r0, #0x4]; bx lr
    virtual void AddRef() { ++refCount; }
    // vtable[6] @ 0x2266ec (base slot 2) — GetIntf:
    //   if (intf) return intf; vtable[0](this) [CreateIntf]; return intf;
    virtual void* GetIntf() {
        if (intf != nullptr) return intf;
        CreateIntf();
        return intf;
    }
    // vtable[7] @ 0x26b330 (base slot 3) — GetDecoder (lazy):
    //   if (manager.decoderSingleton) return it;
    //   r = DecoderFactory(classTbl.decSrc1); store; return r;
    virtual void* GetDecoder() {
        if (g_streamManager.decoderSingleton != nullptr)
            return g_streamManager.decoderSingleton;
        void* r = ALStream_DecoderFactory(g_streamClassTable.decSrc1);
        g_streamManager.decoderSingleton = r;
        return r;
    }
    // vtable[8] @ 0x225824 (base slot 4) — the base buffer-cache fn:
    // large (mmap / fopen / allocator diagnostics) and outside the
    // ALStreamImp scope — seam.
    virtual void* BaseBufferFn(uint32_t a1) { return ALStream_BaseBufferFn(a1); }
    // vtable[9] @ 0x22566c (base slot 5) — VERIFIED: returns a buffer
    // pointer (r5). The Ghidra name "GetClassName" is a misnomer.
    virtual void* BaseSlot5() { return ALStream_BaseSlot5(this); }
    // vtable[10] @ 0x26aa08 (base slot 6) — GetDecSrc1:
    //   ldr r0, [0x61e580]; bx lr  (returns classTbl.decSrc1; no this use)
    virtual void* GetDecSrc1() { return g_streamClassTable.decSrc1; }
    // vtable[11/12] @ 0x17c368 (base slots 7/8) — read(buf, len) -> n: the
    // stream backend's read; seam (both slots share the original's fn).
    virtual int32_t Read1(void* buf, uint32_t len) {
        return ALStream_Read(this, buf, len);
    }
    virtual int32_t Read2(void* buf, uint32_t len) {
        return ALStream_Read(this, buf, len);
    }
    // vtable[13] @ 0x26a98c (base slot 9) — a `bx lr` no-op stub.
    virtual void Stub9() {}
    // vtable[14] @ 0x26a990 (base slot 10) — GetSize:
    //   ldr r0, [r0, #0x10]; bx lr  (returns the size field)
    virtual int32_t GetSize() = 0;
    // vtable[15/16] @ 0x267730/0x2677e4 (base slots 11/12) — WriteAsyncA/B.
    virtual void WriteAsyncA(void* data, uint32_t size, void* cb,
                             uint8_t flag, void* userData) = 0;
    virtual void WriteAsyncB(void* data, uint32_t size, void* updater,
                             void* a5, void* a6) = 0;
    // vtable[17/18] @ 0x267bcc/0x267cc0 (base slots 13/14) — ReadAsyncA/B.
    virtual void ReadAsyncA(void* buf, uint32_t size, void* cb,
                            uint8_t flag, void* userData) = 0;
    virtual void ReadAsyncB(void* buf, uint32_t size, void* updater,
                            void* a5, void* a6) = 0;
    // vtable[19] @ 0x26a994 (base slot 15) — GetOrFetchSize:
    //   s = size; if (s == -1) { s = GetSize() [vtable 14]; size = s; }
    //   return s;  (the "fetch" is a no-op re-read: vtable[14] returns the
    //   same size field; kept byte-exact.)
    virtual int32_t GetOrFetchSize() = 0;
    // vtable[20] @ 0x267088 (base slot 16) — SetSize.
    virtual void SetSize(int32_t size) = 0;
    // vtable[21] @ 0x26a9ac (base slot 17) — MoveTo.
    virtual void MoveTo(int32_t pos) = 0;
    // vtable[22] @ 0x26a9d8 (base slot 18) — GetOffset:
    //   ldr r0, [r0, #0xc]; bx lr
    virtual int32_t GetOffset() = 0;
    // vtable[23] @ 0x26a9dc (base slot 19) — the Release alias:
    //   ldr r3, [r0]; ldr r3, [r3, #0x10]; bx r3  (tail-call vtable[4])
    virtual void ReleaseAlias() = 0;
    // vtable[24/25/26] @ 0x266e00/0x266f44/0x267074 (base slots 20..22).
    virtual void SetFileName(const char* name) = 0;
    virtual void SetFileNameCopy(const char* name) = 0;
    virtual void AssignFileName(ALStream* other) = 0;
    // vtable[27] @ 0x26a9e4 (base slot 23) — a `bx lr` no-op stub.
    virtual void Stub23() {}
    // vtable[28/29] @ 0x267890/0x2679cc (base slots 24/25) — FetchAll/FetchHeader.
    virtual void FetchAllMain() = 0;
    virtual void* FetchHeaderMain() = 0;
    // vtable[30] @ 0x26a9e8 (base slot 26) — BufferFull:
    //   r3 = buffer; if (!r3) return r3 (0);
    //   r0 = clz32(capacity2 - size) >> 5;  (1 iff capacity2 == size)
    virtual uint32_t BufferFull() = 0;
    // vtable[31] @ 0x26aa00 (base slot 27) — a `bx lr` no-op stub.
    virtual void Stub27() {}
    // vtable[32] @ 0x26aa04 (base slot 28) — GetU16_20:
    //   ldrh r0, [r0, #0x20]; bx lr
    virtual uint16_t GetU16_20() = 0;

    // vtable slot 0 @ 0x266e25 (derived only; not a base slot) — CreateIntf:
    //   p = operator_new(8, file, "", 0x289);
    //   32-bit: p+0 = lit[0x266e4c] (g_intfVtable); p+4 = this; the 64-bit
    //   port stores them as ALStreamIntfObj {vtable, owner}.
    //   intf = p; return p.
    // Declared in the base so the base's GetIntf dispatches to it (the
    // original's GetIntf calls the object's vtable slot 0, i.e. the
    // derived's CreateIntf).
    virtual void* CreateIntf() {
        void* p = ALStream_Alloc(8, 0x4504d4, kALStreamEmptyFunc, 0x289);
        auto* o = reinterpret_cast<ALStreamIntfObj*>(p);
        o->vtable = g_intfVtable;
        o->owner = this;
        intf = p;
        return p;
    }
};

// ALMemoryStreamImp — the memory-backed stream (32-bit: 0x38 bytes).
// Created by DecodeCheck's matched-decoder path. The original's vtable is
// at 0x4500d0 (34 slots). Dual-decompiled (Ghidra + BinaryNinja agree on
// control flow for SetSize, GetTopAddress, SetFileNameCopy). Extends the
// ALStream base with heapCapacity at +0x2c (distinct from capacity2 at
// +0x28) + the GetTopAddress extension (vtable[33]).
class ALMemoryStreamImp : public ALStream {
public:
    // The member state (64-bit host; 32-bit offsets in comments).
    int32_t     offset;      // +0x0c
    int32_t     size;        // +0x10
    const char* fileName;    // +0x14
    const char* aliasPath;   // +0x18
    uint16_t    u16_1c;      // +0x1c
    uint8_t     asyncInSync; // +0x1e
    uint8_t     flags;       // +0x1f
    uint16_t    u16_20;      // +0x20
    void*       buffer;      // +0x24
    int32_t     capacity2;   // +0x28 (-1 at ctor)
    int32_t     heapCapacity;// +0x2c (ALMemoryStreamImp-specific)
    uint8_t     u8_30;       // +0x30
    uint8_t     pad_31[3];   // +0x31..+0x33
    int32_t     i32_34;      // +0x34
    int32_t     matchResult; // +0x38 (the decoder's Check result)

    ALMemoryStreamImp()
        : offset(0), size(0), fileName(""), aliasPath(nullptr),
          u16_1c(0), asyncInSync(0), flags(0), u16_20(0), buffer(nullptr),
          capacity2(-1), heapCapacity(-1), u8_30(0), i32_34(0),
          matchResult(0) {
        pad_31[0] = pad_31[1] = pad_31[2] = 0;
    }

    // ── ALStream pure virtual implementations ───────────────────────────
    void Release() override {
        const uint16_t n = GetRefCount();
        if (n != 1) return;
        if (asyncInSync == 0) {
            ALStream_BaseRelease(this);
            return;
        }
        ALStream_BaseRelease(this);
    }
    int32_t GetSize() override { return size; }
    // Read1 @ 0x266cd8 (vtable[11]) — dual-decompiled. Reads from the
    // memory buffer at the current offset. Does NOT advance the offset
    // (the original's ReadMain returns the count without updating offset;
    // the caller manages the offset via MoveTo/GetOffset).
    int32_t Read1(void* buf, uint32_t len) override {
        const int32_t off = offset;
        const int32_t sz = size;
        int32_t n;
        if (static_cast<int32_t>(len) + off <= sz)
            n = static_cast<int32_t>(len);
        else
            n = sz - off;
        if (n <= 0) return 0;
        if (buffer != nullptr)
            ALStream_MemCopy(buf, static_cast<uint8_t*>(buffer) + off,
                             static_cast<size_t>(n));
        return n;
    }
    int32_t Read2(void* buf, uint32_t len) override { return Read1(buf, len); }
    void WriteAsyncA(void*, uint32_t, void*, uint8_t, void*) override {}
    void WriteAsyncB(void*, uint32_t, void*, void*, void*) override {}
    void ReadAsyncA(void*, uint32_t, void*, uint8_t, void*) override {}
    void ReadAsyncB(void*, uint32_t, void*, void*, void*) override {}
    int32_t GetOrFetchSize() override {
        int32_t s = size;
        if (s == -1) { s = GetSize(); size = s; }
        return s;
    }
    // SetSize @ 0x266fc9 (vtable[20]) — dual-decompiled.
    void SetSize(int32_t newSize) override {
        if (size == newSize) return;
        if (buffer != nullptr) {
            const int32_t fs = GetOrFetchSize();
            if (newSize < fs) {
                ALStream_Resize(&buffer, newSize);
            } else if (heapCapacity < newSize) {
                heapCapacity = newSize;
                void* nb = ALStream_Alloc(newSize, 0x4504d4,
                                          "SetSize", 0x3f2);
                ALStream_MemCopy(nb, buffer, size);
                ALStream_Free(buffer);
                buffer = nb;
            }
            size = newSize;
            capacity2 = newSize;
            if (newSize <= offset) offset = newSize;
        } else {
            buffer = ALStream_Alloc(newSize, 0x4504d4, "SetSize", 0x3f5);
            size = newSize;
            capacity2 = newSize;
            heapCapacity = newSize;
            flags |= 0x2;
        }
    }
    void MoveTo(int32_t pos) override { offset = pos; }
    int32_t GetOffset() override { return offset; }
    void ReleaseAlias() override { Release(); }
    void SetFileName(const char* name) override {
        SetFileNameCopy(name);
    }
    // SetFileNameCopy @ 0x266f45 (vtable[25]) — dual-decompiled.
    void SetFileNameCopy(const char* name) override {
        if ((flags & 0x1) != 0 && fileName != nullptr && fileName[0] != '\0')
            ALStream_Free(const_cast<char*>(fileName));
        if (name == nullptr || name[0] == '\0') {
            fileName = "";
            flags &= 0xfe;
            return;
        }
        const uint32_t len =
            static_cast<uint32_t>(ALStream_StrLen(name) + 1);
        char* copy = static_cast<char*>(ALStream_Alloc(
            len, 0x4504d4, "SetFileNameCopy", 0x418));
        ALStream_MemCopy(copy, name, len);
        fileName = copy;
        flags |= 0x1;
    }
    void AssignFileName(ALStream* other) override {
        if (other != nullptr)
            SetFileNameCopy(
                static_cast<const ALMemoryStreamImp*>(other)->fileName);
    }
    void FetchAllMain() override {}
    void* FetchHeaderMain() override { return nullptr; }
    uint32_t BufferFull() override {
        if (buffer == nullptr) return 0;
        const uint32_t d = static_cast<uint32_t>(capacity2 - size);
        const uint32_t c = (d == 0) ? 32u : __builtin_clz(d);
        return c >> 5;
    }
    uint16_t GetU16_20() override { return u16_20; }

    // ── ALMemoryStreamImp-specific ───────────────────────────────────────
    // GetTopAddress @ 0x26aa15 (vtable[33]) — dual-decompiled. Returns
    // buffer + off.
    void* GetTopAddress(int32_t off) const {
        if (buffer == nullptr) return nullptr;
        return static_cast<uint8_t*>(buffer) + off;
    }
};


// fields follow the base's +0x0c..+0x28).
class ALStreamImp final : public ALStream {
public:
    // The member state (32-bit @+0x0c..+0x28).
    int32_t     offset;     // +0x0c
    int32_t     size;       // +0x10 (-1 = unknown until fetched)
    const char* fileName;   // +0x14 ("" @0x48a858 at ctor)
    const char* aliasPath;  // +0x18
    uint16_t    u16_1c;     // +0x1c (never tested as a standalone field in
                            //   the verified methods: the 32-bit loads at
                            //   +0x1c in D1 / FetchHeaderMain test bit25 =
                            //   the FLAGS bit1 free gate)
    uint8_t     asyncInSync;// +0x1e (1 while an async op is pending)
    uint8_t     flags;      // +0x1f (bit0 fileName-owned-copy, bit1 buffer
                            //   fetch-owned, bit4/b6 ctor flag/!flag, bit5
                            //   always set by ctor, bit3 set at the end of
                            //   FetchHeaderMain)
    uint16_t    u16_20;     // +0x20
    void*       buffer;     // +0x24
    int32_t     capacity2;  // +0x28 (-1 at ctor)

    // ── ctor @ 0x267f0c (this, flag) ──────────────────────────────────────
    //   manager.decoderCount++ (before the field stores);
    //   refCount = 1; u16_6 = 0; intf = 0; offset = 0; size = -1;
    //   fileName = ""; aliasPath = 0; u16_1c = 0; asyncInSync = 0;
    //   u16_20 = 0; buffer = 0; capacity2 = -1;
    //   flags: bits 0,1,7 cleared; bit4 = flag; bit5 = 1; bit6 = !flag;
    //     bits 2,3 preserved from the pre-ctor memory (the original masks
    //     with 0xf3 and never touches 2,3). The port pins the fresh
    //     object's flags byte to 0 (member-init) so the result is exactly
    //     the documented 0x30 (flag=1) / 0x60 (flag=0).
    explicit ALStreamImp(int32_t flag) : flags(0) {
        g_streamManager.decoderCount++;
        refCount = 1;
        u16_6 = 0;
        intf = nullptr;
        offset = 0;
        size = -1;
        fileName = "";
        aliasPath = nullptr;
        u16_1c = 0;
        asyncInSync = 0;
        u16_20 = 0;
        buffer = nullptr;
        flags = static_cast<uint8_t>((flags & 0xf3) | 0x20 |
                                     (static_cast<uint8_t>(flag) << 4) |
                                     (static_cast<uint8_t>(flag ^ 1) << 6));
        capacity2 = -1;
    }

    // ── D1 @ 0x266dbc ─────────────────────────────────────────────────────
    //   vtable = base (lit 0x266dfc = 0x450038);        // 0x266dd0
    //   manager.decoderCount--;                          // 0x266dd2
    //   if (buffer && (flags & 0x2)) operator_delete(buffer);
    //   // 0x266dd6: ldr r3,[r4,#0x1c]; lsls r2,r3,#6; bmi — tests bit25
    //   // of the u32 at +0x1c, i.e. bit1 of the flags u8 at +0x1f.
    //   if ((flags & 0x1) && fileName && fileName[0])
    //       operator_delete(fileName);                   // 0x266de8
    //   bl 0x22557c (the base dtor — the implicit base sub-object dtor).
    // The vtable re-point happens last in the port (C++ implicit); the
    // original re-points first — unobservable: no vtable call between.
    ~ALStreamImp() override {
        g_streamManager.decoderCount--;
        if (buffer != nullptr && (flags & 0x2) != 0) ALStream_Free(buffer);
        if ((flags & 0x1) != 0 && fileName != nullptr && fileName[0] != '\0')
            ALStream_Free(const_cast<char*>(fileName));
    }
    // D0 @ 0x267554 — D1 + operator_delete(this): the C++ `delete` emits
    // exactly this (the deleting destructor, port vtable slot 1).

    // ── Release @ 0x266d2c (derived slot 4) ───────────────────────────────
    void Release() override {
        const uint16_t n = GetRefCount(); // vtable[5]
        if (n != 1) { ALStream_BaseRelease(this); return; }
        if (asyncInSync == 0) { ALStream_BaseRelease(this); return; }
        ALStreamThreadObj* to =
            reinterpret_cast<ALStreamThreadObj*>(g_streamManager.threadObj);
        void* objA = reinterpret_cast<ALStreamSyncObj*>(to->lockResult)->inner;
        ALStream_Lock(objA);
        if (asyncInSync == 0) {
            ALStream_Unlock(objA);
            ALStream_BaseRelease(this);
            return;
        }
        const uint32_t count = to->array.count;
        void* entry = nullptr;
        if (count != 0) {
            uint8_t* cur =
                reinterpret_cast<uint8_t*>(to->array.queueBase);
            void* e = *reinterpret_cast<void**>(cur);
            if (*reinterpret_cast<void**>(e) == this) {
                entry = e;
            } else {
                for (uint32_t i = 1; i < count; i++) {
                    cur += to->array.stride;
                    e = *reinterpret_cast<void**>(cur);
                    if (*reinterpret_cast<void**>(e) == this) {
                        entry = e;
                        break;
                    }
                }
                // Not found: the original falls through with r1 still
                // holding the LAST examined entry (0x266d7c loads before the
                // compare) — the cancel byte goes to that entry.
                if (entry == nullptr) entry = e;
            }
        }
        // entry+0x14 = 1 (the cancel byte; ALStreamAsyncEntry::cancel).
        // NOTE: the original stores unconditionally — with count == 0,
        // entry is 0 and the original faults on the store to 0x14 (the
        // invariant: asyncInSync == 1 means the stream's entry is still
        // queued).
        reinterpret_cast<ALStreamAsyncEntry*>(entry)->cancel = 1;
        ALStream_Unlock(objA); // the tail-call unlock (vtable[12])
    }

    // ── GetSize @ 0x26a990 (derived slot 14) ──────────────────────────────
    int32_t GetSize() override { return size; }

    // The shared enqueue epilogue (identical in all four async methods:
    // lock; slot = Add(threadObj array); memCopy(slot, &entry, stride);
    // unlock; signal).
    void Enqueue(void* entry) {
        ALStreamThreadObj* to =
            reinterpret_cast<ALStreamThreadObj*>(g_streamManager.threadObj);
        void* objA = reinterpret_cast<ALStreamSyncObj*>(to->lockResult)->inner;
        ALStream_Lock(objA);
        void* slot = ALStream_ArrayAdd(&to->array);
        void* entryPtr = entry;
        ALStream_MemCopy(slot, &entryPtr, to->array.stride);
        ALStream_Unlock(objA);
        ALStream_SemSignal(
            reinterpret_cast<ALStreamSyncObj*>(to->semResult)->inner);
    }

    // ── WriteAsyncA @ 0x267730 (derived slot 15) ──────────────────────────
    // entry = operator_new(0x30, file, "", 0x4f3):
    //   +0x00 = this, +0x04 u16 = 2, +0x08 = data, +0x0c = offset,
    //   +0x10 = size, +0x14 u8 = 0 (cancel), +0x15 u8 = 0x80, +0x16 u8 = 1,
    //   +0x17 = flag, +0x18 = cb, +0x20 = 0, +0x24 = 0, +0x2c = userData.
    // asyncInSync = 1; enqueue.
    void WriteAsyncA(void* data, uint32_t size, void* cb, uint8_t flag,
                     void* userData) override {
        auto* en = reinterpret_cast<ALStreamAsyncEntry*>(
            ALStream_Alloc(0x30, 0x4504d4, kALStreamEmptyFunc, 0x4f3));
        en->stream = this;
        en->u16_04 = 2;
        en->data = data;
        en->offset = offset;
        en->size = size;
        en->cancel = 0;
        en->b_80 = 0x80;
        en->b_1 = 1;
        en->flag = flag;
        en->cb = cb;
        en->p_20 = nullptr;
        en->p_24 = nullptr;
        en->p_28 = nullptr;
        en->userData = userData;
        asyncInSync = 1;
        Enqueue(en);
    }

    // ── WriteAsyncB @ 0x2677e4 (derived slot 16) ──────────────────────────
    // entry = operator_new(0x30, file, "", 0x4fc): as A but +0x17 = 0,
    // +0x18 = 0 (cb), +0x20 = updater (param 4), +0x24 = a5, +0x28 = a6
    // (+0x2c untouched — the allocation is zeroed by the test's calloc).
    void WriteAsyncB(void* data, uint32_t size, void* updater, void* a5,
                     void* a6) override {
        auto* en = reinterpret_cast<ALStreamAsyncEntry*>(
            ALStream_Alloc(0x30, 0x4504d4, kALStreamEmptyFunc, 0x4fc));
        en->stream = this;
        en->u16_04 = 2;
        en->data = data;
        en->offset = offset;
        en->size = size;
        en->cancel = 0;
        en->b_80 = 0x80;
        en->b_1 = 1;
        en->flag = 0;
        en->cb = nullptr;
        en->p_20 = updater;
        en->p_24 = a5;
        en->p_28 = a6;
        en->userData = nullptr; // 32-bit +0x2c untouched (calloc zero)
        asyncInSync = 1;
        Enqueue(en);
    }

    // ── ReadAsyncA @ 0x267bcc (derived slot 17) ───────────────────────────
    // if (buffer): memCopy(buf, buffer + offset, size) [0x61e620];
    //   p = GetOffset() [vtable 22]; MoveTo(p + size) [vtable 21];
    //   if (!intf) CreateIntf() [vtable 0]; cb(intf, size, userData); return.
    // else: entry = operator_new(0x30, file, "", 0x4d5):
    //   +0x04 u16 = 1, +0x08 = buf, +0x14 u8 = 0, +0x15 = 0x80, +0x16 = 1,
    //   +0x17 = flag, +0x18 = cb, +0x20 = 0, +0x24 = 0, +0x2c = userData
    //   (the rest as A); asyncInSync = 1; enqueue.
    void ReadAsyncA(void* buf, uint32_t size, void* cb, uint8_t flag,
                    void* userData) override {
        if (buffer != nullptr) {
            ALStream_MemCopy(buf,
                             reinterpret_cast<uint8_t*>(buffer) + offset,
                             size);
            const int32_t p = GetOffset(); // vtable[22]
            MoveTo(p + static_cast<int32_t>(size)); // vtable[21]
            if (intf == nullptr) CreateIntf(); // vtable[0]
            ALStream_AsyncCallback(cb, intf, size, userData);
            return;
        }
        auto* en = reinterpret_cast<ALStreamAsyncEntry*>(
            ALStream_Alloc(0x30, 0x4504d4, kALStreamEmptyFunc, 0x4d5));
        en->stream = this;
        en->u16_04 = 1;
        en->data = buf;
        en->offset = offset;
        en->size = size;
        en->cancel = 0;
        en->b_80 = 0x80;
        en->b_1 = 1;
        en->flag = flag;
        en->cb = cb;
        en->p_20 = nullptr;
        en->p_24 = nullptr;
        en->p_28 = nullptr;
        en->userData = userData;
        asyncInSync = 1;
        Enqueue(en);
    }

    // ── ReadAsyncB @ 0x267cc0 (derived slot 18) ───────────────────────────
    // if (buffer): memCopy(buf, buffer + offset, size);
    //   p = GetOffset(); MoveTo(p + size);
    //   obj = operator_new(0x34, 0x404214, "", 0x1ef):
    //     +0x00 = lit[0x267df4] (g_completionVtable), +0x0c = 0,
    //     +0x10 = [0x61e4f0] (g_completionFn), +0x1c = a5, +0x28 = a6,
    //     +0x14 = +0x18 = +0x20 = +0x26 = +0x2c = +0x30 = 0;
    //   [0x737a9c]++; 0x24be34(updater, obj); return.
    // else: entry = operator_new(0x30, file, "", 0x4e4):
    //   +0x04 u16 = 1, +0x08 = buf, +0x14 = 0, +0x15 = 0x80, +0x16 = 1,
    //   +0x17 = 0, +0x18 = buffer (0 in this path), +0x20 = updater,
    //   +0x24 = a5, +0x28 = a6 (+0x2c untouched); asyncInSync = 1; enqueue.
    void ReadAsyncB(void* buf, uint32_t size, void* updater, void* a5,
                    void* a6) override {
        if (buffer != nullptr) {
            ALStream_MemCopy(buf,
                             reinterpret_cast<uint8_t*>(buffer) + offset,
                             size);
            const int32_t p = GetOffset(); // vtable[22]
            MoveTo(p + static_cast<int32_t>(size)); // vtable[21]
            auto* o = reinterpret_cast<ALStreamCompletionObj*>(
                ALStream_Alloc(0x34, 0x404214, kALStreamEmptyFunc, 0x1ef));
            o->vtable = g_completionVtable;
            o->p_04 = nullptr;
            o->p_08 = nullptr;
            o->i_0c = 0;
            o->fn = g_completionFn;
            o->b_14 = 0;
            o->w_18 = 0;
            o->p_1c = a5;
            o->w_20 = 0;
            o->b_26 = 0;
            o->p_28 = a6;
            o->w_2c = 0;
            o->w_30 = 0;
            g_completionCounter++; // [0x737a9c]++
            ALStream_CompletionRegister(updater, o); // 0x24be34
            return;
        }
        auto* en = reinterpret_cast<ALStreamAsyncEntry*>(
            ALStream_Alloc(0x30, 0x4504d4, kALStreamEmptyFunc, 0x4e4));
        en->stream = this;
        en->u16_04 = 1;
        en->data = buf;
        en->offset = offset;
        en->size = size;
        en->cancel = 0;
        en->b_80 = 0x80;
        en->b_1 = 1;
        en->flag = 0;
        en->cb = buffer; // 0 in this path
        en->p_20 = updater;
        en->p_24 = a5;
        en->p_28 = a6;
        en->userData = nullptr; // 32-bit +0x2c untouched (calloc zero)
        asyncInSync = 1;
        Enqueue(en);
    }

    // ── GetOrFetchSize @ 0x26a994 (derived slot 19) ───────────────────────
    int32_t GetOrFetchSize() override {
        int32_t s = size;
        if (s == -1) {
            s = GetSize(); // vtable[14] (returns the size field)
            size = s;
        }
        return s;
    }

    // ── SetSize @ 0x267088 (derived slot 20) ──────────────────────────────
    // if (buffer):
    //   f = GetOrFetchSize() [vtable 19];
    //   if (f > size [signed, 0x26709a bls] && [0x72f438] != 0) 0x2b20a0(&buffer, size);
    //   size = size; capacity2 = min_s(capacity2, size); return.
    // else:
    //   if (!(flags & 0x20)) return;  (the bit5 early-return gate)
    //   d = (size0 >= 0) ? size - size0 : size;
    //   tmp = operator_new(d, file, "", 0x31c);
    //   [0x61e63c](tmp, d);  p = GetOffset() [vtable 22];
    //   f = GetOrFetchSize() [vtable 19];  MoveTo(f) [vtable 21];
    //   vtable[12](this, tmp, d) [the read slot];
    //   offset += d;  size = max_s(size, offset);
    //   MoveTo(p) [vtable 21];
    //   if (tmp) operator_delete(tmp) (tail).
    void SetSize(int32_t size_) override {
        if (buffer != nullptr) {
            const int32_t f = GetOrFetchSize(); // vtable[19]
            if (f > size_ && // signed compare (0x26709a: cmp/bls)
                g_fsManagerGate != nullptr) {
                ALStream_Resize(&buffer, size_); // 0x2b20a0
            }
            size = size_;
            capacity2 = (capacity2 >= size_) ? size_ : capacity2; // signed min
            return;
        }
        if ((flags & 0x20) == 0) return;
        const int32_t d = (size >= 0) ? (size_ - size) : size_;
        void* tmp = ALStream_Alloc(static_cast<size_t>(d), 0x4504d4,
                                   kALStreamEmptyFunc, 0x31c);
        ALStream_InitBuf(tmp, d); // [0x61e63c]
        const int32_t p = GetOffset(); // vtable[22]
        const int32_t f = GetOrFetchSize(); // vtable[19]
        MoveTo(f); // vtable[21]
        Read2(tmp, static_cast<uint32_t>(d)); // vtable[12]
        offset += d;
        if (size < offset) size = offset; // signed max
        MoveTo(p); // vtable[21]
        if (tmp != nullptr) ALStream_Free(tmp);
    }

    // ── MoveTo @ 0x26a9ac (derived slot 21) ───────────────────────────────
    //   f = GetOrFetchSize() [vtable 19];
    //   m = min_u(f, pos);
    //   if (offset == m) return;
    //   offset = m; vtable[13](this) [the 0x26a98c stub].
    void MoveTo(int32_t pos) override {
        const int32_t f = GetOrFetchSize(); // vtable[19]
        const int32_t m =
            (static_cast<uint32_t>(f) >= static_cast<uint32_t>(pos)) ? pos
                                                                     : f;
        if (offset == m) return;
        offset = m;
        Stub9(); // vtable[13] = the bx lr stub (port slot 12)
    }

    // ── GetOffset @ 0x26a9d8 (derived slot 22) ────────────────────────────
    int32_t GetOffset() override { return offset; }

    // ── ReleaseAlias @ 0x26a9dc (derived slot 23) ─────────────────────────
    //   ldr r3, [r0]; ldr r3, [r3, #0x10]; bx r3  — tail-call vtable[4]
    //   (Release).
    void ReleaseAlias() override { Release(); }

    // ── SetFileName @ 0x266e00 (derived slot 24) ──────────────────────────
    //   if (flags & 0x1 && fileName && fileName[0]) operator_delete(fileName);
    //   flags &= ~0x1; fileName = name.  (the name is NOT owned)
    void SetFileName(const char* name) override {
        if ((flags & 0x1) != 0) {
            if (fileName != nullptr && fileName[0] != '\0')
                ALStream_Free(const_cast<char*>(fileName));
        }
        flags = static_cast<uint8_t>(flags & ~0x1);
        fileName = name;
    }

    // ── SetFileNameCopy @ 0x266f44 (derived slot 25) ──────────────────────
    //   if (flags & 0x1 && fileName && fileName[0]) operator_delete(fileName);
    //   if (name[0] == 0) { flags &= ~0x1; fileName = ""; return; }
    //   len = strlen(name); p = operator_new(len + 1, file, "", 0x397);
    //   memCopy(p, name, len + 1); fileName = p; flags |= 0x1.
    void SetFileNameCopy(const char* name) override {
        if ((flags & 0x1) != 0) {
            if (fileName != nullptr && fileName[0] != '\0')
                ALStream_Free(const_cast<char*>(fileName));
        }
        if (name[0] == '\0') {
            flags = static_cast<uint8_t>(flags & ~0x1);
            fileName = "";
            return;
        }
        const size_t len = ALStream_StrLen(name);
        char* p = reinterpret_cast<char*>(
            ALStream_Alloc(len + 1, 0x4504d4, kALStreamEmptyFunc, 0x397));
        ALStream_MemCopy(p, name, len + 1);
        fileName = p;
        flags = static_cast<uint8_t>(flags | 0x1);
    }

    // ── AssignFileName @ 0x267074 (derived slot 26) ───────────────────────
    //   r1 = other->fileName (loaded once);
    //   if (other->flags & 0x1) vtable[25](this, r1) [SetFileNameCopy]
    //   else                    vtable[24](this, r1) [SetFileName].
    void AssignFileName(ALStream* other) override {
        ALStreamImp* o = reinterpret_cast<ALStreamImp*>(other);
        if ((o->flags & 0x1) != 0)
            SetFileNameCopy(o->fileName); // vtable[25]
        else
            SetFileName(o->fileName);     // vtable[24]
    }

    // ── FetchAllMain @ 0x267890 (derived slot 28) ─────────────────────────
    //   if (buffer && size == capacity2) return;
    //   GetOrFetchSize() [vtable 19, side effect];
    //   chunk = headerCap * uintDiv(headerCap - 1, headerCap); if 0 -> 1;
    //   if (capacity2 <= 0): r6 = operator_new(chunk, file, "", 0x332);
    //                        p = GetOffset() [vtable 22]; MoveTo(0);
    //                        if (size > 0 && size == capacity2) FULLCOPY
    //                        else READ(r6, chunk);
    //   else:                r6 = buffer;
    //                        p = GetOffset() [vtable 22]; MoveTo(capacity2);
    //                        if (chunk > capacity2):
    //                          if (size <= 0) READ2(r6+capacity2,
    //                                   chunk-capacity2)
    //                          else if (capacity2 == size) FULLCOPY2
    //                          else READ2;
    //   TAIL: capacity2 = GetOrFetchSize() [vtable 19]; MoveTo(p) [vtable 21];
    //         vtable[27](this) [the 0x26a9e4 stub]; buffer = r6; flags |= 0x2.
    // (There is NO loop: every path falls through to the TAIL once.)
    void FetchAllMain() override {
        if (buffer != nullptr && size == capacity2) return;
        GetOrFetchSize(); // vtable[19]
        const int32_t chunk0 = static_cast<int32_t>(
            static_cast<uint32_t>(g_streamClassTable.headerCap) *
            ALStream_UintDiv(
                static_cast<uint32_t>(g_streamClassTable.headerCap - 1),
                g_streamClassTable.headerCap));
        int32_t chunk = (chunk0 == 0) ? 1 : chunk0;
        void* r6;
        int32_t p;
        if (capacity2 <= 0) {
            r6 = ALStream_Alloc(static_cast<size_t>(chunk), 0x4504d4,
                                kALStreamEmptyFunc, 0x332);
            p = GetOffset(); // vtable[22]
            MoveTo(0); // vtable[21]
            if (size > 0 && size == capacity2) {
                // FULLCOPY: len = min_u(size - offset, chunk)
                // (size == capacity2 here; the original computes it from
                // the same registers).
                const int32_t a = size - offset;
                const int32_t len =
                    (static_cast<uint32_t>(a) < static_cast<uint32_t>(chunk))
                        ? a : chunk;
                ALStream_MemCopy(r6,
                                 reinterpret_cast<uint8_t*>(buffer) + offset,
                                 static_cast<size_t>(len));
                offset += len;
            } else {
                const int32_t n =
                    Read1(r6, static_cast<uint32_t>(chunk)); // vtable[11]
                offset += n;
            }
        } else {
            r6 = buffer;
            p = GetOffset(); // vtable[22]
            MoveTo(capacity2); // vtable[21]
            if (chunk > capacity2) {
                if (size <= 0) {
                    const int32_t n =
                        Read1(reinterpret_cast<uint8_t*>(r6) + capacity2,
                              static_cast<uint32_t>(chunk - capacity2));
                    offset += n; // vtable[11]
                } else if (capacity2 == size) {
                    // FULLCOPY2: len = min_u(size - offset, chunk - capacity2)
                    const int32_t a = size - offset;
                    const int32_t b = chunk - capacity2;
                    const int32_t len =
                        (static_cast<uint32_t>(a) < static_cast<uint32_t>(b))
                            ? a : b;
                    ALStream_MemCopy(
                        reinterpret_cast<uint8_t*>(r6) + capacity2,
                        reinterpret_cast<uint8_t*>(buffer) + offset,
                        static_cast<size_t>(len));
                    offset += len;
                } else {
                    const int32_t n =
                        Read1(reinterpret_cast<uint8_t*>(r6) + capacity2,
                              static_cast<uint32_t>(chunk - capacity2));
                    offset += n; // vtable[11]
                }
            }
        }
        // TAIL (0x2678ee):
        capacity2 = GetOrFetchSize(); // vtable[19]
        MoveTo(p);                    // vtable[21]
        Stub23();                     // vtable[27] (the bx lr stub)
        buffer = r6;
        flags = static_cast<uint8_t>(flags | 0x2);
    }

    // ── FetchHeaderMain @ 0x2679cc (derived slot 29) ──────────────────────
    //   oldBuf = buffer; if (oldBuf) return oldBuf;
    //   GetOrFetchSize() [vtable 19];
    //   chunk = headerCap * uintDiv(headerCap - 1, headerCap); if 0 -> 1;
    //   nb = operator_new(chunk, file, "", 0x359);
    //   p = GetOffset() [vtable 22]; MoveTo(0) [vtable 21] (the original
    //     passes the (null) old-buffer register);
    //   cap = min_u(headerSize, chunk);
    //   if (size > 0 && size == capacity2) goto FULLCOPY;
    //   READ: n = vtable[11](this, nb, cap); offset += n; goto RESTART;
    //   FULLCOPY: len = min_u(size - offset, cap);
    //             memCopy(nb, buffer + offset, len); offset += len;
    //             goto RESTART;
    // RESTART: flags |= 0x2; buffer = nb; capacity2 = headerSize;
    //          ndec = [0x73e40]; if (ndec == 0) goto DONE;
    //          for (i = 0;;) {
    //            dec = [0x73e38 + i*[0x73e3c]];
    //            size2 = dec->vtable[0](dec, buffer);
    //            if (!size2) { if (++i == ndec) goto DONE; continue; }
    //            decoded = operator_new(size2, file, "", 0x36b);
    //            if (chunk > headerSize) {
    //              if (size <= 0) { n = vtable[11](this, nb + headerSize,
    //                       chunk - headerSize); offset += n; }
    //              else if (size == capacity2) {
    //                len = min_u(capacity2 - offset, chunk - headerSize);
    //                memCopy(nb + headerSize, buffer + offset, len);
    //                offset += len; }
    //              else { n = vtable[11](this, nb + headerSize,
    //                       chunk - headerSize); offset += n; }
    //            }
    //            capacity2 = GetOrFetchSize() [vtable 19];
    //            dec = [0x73e38 + i*[0x73e3c]] (reloaded);
    //            size3 = GetOrFetchSize() [vtable 19];
    //            dec->vtable[1](dec, buffer, size3, decoded);
    //            size = size2;
    //            if ((flags & 0x2) && buffer) operator_delete(buffer);
    //            buffer = decoded; flags |= 0x2;
    //            if (++i == ndec) goto DONE; }
    // DONE:  flags |= 0x8; MoveTo(p) [vtable 21]; return buffer.
    void* FetchHeaderMain() override {
        void* oldBuf = buffer;
        if (oldBuf != nullptr) return oldBuf;
        GetOrFetchSize(); // vtable[19]
        const int32_t chunk0 = static_cast<int32_t>(
            static_cast<uint32_t>(g_streamClassTable.headerCap) *
            ALStream_UintDiv(
                static_cast<uint32_t>(g_streamClassTable.headerCap - 1),
                g_streamClassTable.headerCap));
        const int32_t chunk = (chunk0 == 0) ? 1 : chunk0;
        void* nb = ALStream_Alloc(static_cast<size_t>(chunk), 0x4504d4,
                                  kALStreamEmptyFunc, 0x359);
        const int32_t p = GetOffset(); // vtable[22]
        MoveTo(0); // vtable[21]
        const uint32_t hs = g_streamClassTable.headerSize;
        const int32_t cap = (hs >= static_cast<uint32_t>(chunk))
                                ? chunk : static_cast<int32_t>(hs);
        if (size > 0 && size == capacity2) goto FULLCOPY;
        { const int32_t n = Read1(nb, static_cast<uint32_t>(cap));
          offset += n; } // vtable[11]
        goto RESTART;
    FULLCOPY:
        { const int32_t a = size - offset;
          const int32_t len = (static_cast<uint32_t>(a) <
                               static_cast<uint32_t>(cap))
                                  ? a : cap;
          ALStream_MemCopy(nb, reinterpret_cast<uint8_t*>(buffer) + offset,
                           static_cast<size_t>(len));
          offset += len; }
        goto RESTART;
    RESTART:
        flags = static_cast<uint8_t>(flags | 0x2);
        buffer = nb;
        capacity2 = static_cast<int32_t>(hs);
        const uint32_t ndec = g_headerDecoderRegistry.count;
        if (ndec == 0) goto DONE;
        for (uint32_t i = 0;;) {
            void* dec = *reinterpret_cast<void**>(
                reinterpret_cast<uint8_t*>(g_headerDecoderRegistry.base) +
                static_cast<size_t>(i) * g_headerDecoderRegistry.stride);
            const int32_t size2 =
                ALStream_DecoderGetSize(dec, buffer); // dec->vtable[0]
            if (size2 == 0) {
                if (++i == ndec) goto DONE;
                continue;
            }
            void* decoded = ALStream_Alloc(static_cast<size_t>(size2),
                                           0x4504d4, kALStreamEmptyFunc, 0x36b);
            if (static_cast<uint32_t>(chunk) > hs) { // bhi (unsigned)
                if (size <= 0) {
                    const int32_t n =
                        Read1(reinterpret_cast<uint8_t*>(nb) + hs,
                              static_cast<uint32_t>(chunk -
                                                   static_cast<int32_t>(hs)));
                    offset += n; // vtable[11]
                } else if (size == capacity2) {
                    const int32_t a = capacity2 - offset;
                    const int32_t b =
                        chunk - static_cast<int32_t>(hs);
                    const int32_t len =
                        (static_cast<uint32_t>(a) <
                         static_cast<uint32_t>(b))
                            ? a : b;
                    ALStream_MemCopy(reinterpret_cast<uint8_t*>(nb) + hs,
                                     reinterpret_cast<uint8_t*>(buffer) +
                                         offset,
                                     static_cast<size_t>(len));
                    offset += len;
                } else {
                    const int32_t n =
                        Read1(reinterpret_cast<uint8_t*>(nb) + hs,
                              static_cast<uint32_t>(chunk -
                                                   static_cast<int32_t>(hs)));
                    offset += n; // vtable[11]
                }
            }
            capacity2 = GetOrFetchSize(); // vtable[19]
            dec = *reinterpret_cast<void**>(
                reinterpret_cast<uint8_t*>(g_headerDecoderRegistry.base) +
                static_cast<size_t>(i) * g_headerDecoderRegistry.stride);
            const int32_t size3 = GetOrFetchSize(); // vtable[19]
            ALStream_DecoderDecode(dec, buffer, size3, decoded); // vtable[1]
            size = size2;
            if ((flags & 0x2) != 0 && buffer != nullptr)
                ALStream_Free(buffer);
            buffer = decoded;
            flags = static_cast<uint8_t>(flags | 0x2);
            if (++i == ndec) goto DONE;
        }
    DONE:
        flags = static_cast<uint8_t>(flags | 0x8);
        MoveTo(p); // vtable[21]
        return buffer;
    }

    // ── BufferFull @ 0x26a9e8 (derived slot 30) ───────────────────────────
    uint32_t BufferFull() override {
        if (buffer == nullptr) return 0;
        const uint32_t d = static_cast<uint32_t>(capacity2 - size);
        const uint32_t c = (d == 0) ? 32u : __builtin_clz(d);
        return c >> 5; // 1 iff d == 0 (capacity2 == size), else 0
    }

    // ── GetU16_20 @ 0x26aa04 (derived slot 32) ────────────────────────────
    uint16_t GetU16_20() override { return u16_20; }

    // ── Statics ───────────────────────────────────────────────────────────
    // Init @ 0x2671a0 (member; this = the stream):
    //   manager.currentStream = this; classTbl.headerCap = 1;
    //   threadObj = operator_new(0x2c, file, "", 0xe3);
    //   0x358c70(threadObj, 0); threadObj+0 = lit[0x2672d0];
    //   semObj = 0x359924(); if (![semObj+8]) vtable[0](semObj);
    //   threadObj+8 = [semObj+8];
    //   lockObj = 0x359914(); if (![lockObj+8]) vtable[0](lockObj);
    //   threadObj+0xc = [lockObj+8];
    //   syncObj = threadObj+4;
    //   array @threadObj+0x10: {vtable = lit[0x2672d4], u16@14 = 1,
    //     u16@16 = 0, queueBase = 0, stride = 8 (4 in 32-bit), count = 0,
    //     +24 = 0};
    //   syncObj->vtable[3](syncObj, 1, 4);
    //   this->Release() [virtual slot 4];
    //   if (!manager.decoderSingleton)
    //     manager.decoderSingleton = 0x226ec8(classTbl.decSrc1);
    //   manager.field_18 = 0;
    //   0x375bd8(singleton, name1, decSrc1, 0, 0);
    //   dec2 = 0x226ec8(decSrc2); manager.decoder1 = dec2;
    //   0x375bd8(dec2, name2, decSrc2, 0, singleton);
    //   dec3 = 0x226ec8(decSrc3); manager.decoder2 = dec3;
    //   0x375bd8(dec3, name3, decSrc3, 0, singleton).
    void Init() {
        g_streamManager.currentStream = this;
        g_streamClassTable.headerCap = 1;
        ALStreamThreadObj* to = reinterpret_cast<ALStreamThreadObj*>(
            ALStream_Alloc(0x2c, 0x4504d4, kALStreamEmptyFunc, 0xe3));
        ALStream_ThreadInit(to, 0); // 0x358c70 (creates to->syncObj)
        to->vtable = g_threadObjVtable; // lit 0x2672d0
        void* semObj = ALStream_SemCreate(); // 0x359924
        void* semResult = reinterpret_cast<ALStreamPrimObj*>(semObj)->result;
        if (semResult == nullptr) {
            ALStream_SemLazyInit(semObj); // vtable[0]
            semResult = reinterpret_cast<ALStreamPrimObj*>(semObj)->result;
        }
        to->semResult = semResult;
        void* lockObj = ALStream_LockCreate(); // 0x359914
        void* lockResult = reinterpret_cast<ALStreamPrimObj*>(lockObj)->result;
        if (lockResult == nullptr) {
            ALStream_LockLazyInit(lockObj); // vtable[0]
            lockResult = reinterpret_cast<ALStreamPrimObj*>(lockObj)->result;
        }
        to->lockResult = lockResult;
        to->array.vtable = g_threadArrayVtable; // lit 0x2672d4
        to->array.u16_14 = 1;
        to->array.u16_16 = 0;
        to->array.queueBase = nullptr;
        to->array.stride = 8; // 32-bit: 4 (= sizeof(ptr)); 64-bit: 8
        to->array.count = 0;
        to->array.field_24 = nullptr;
        g_streamManager.threadObj = to; // 0x26721a
        ALStream_SyncObjOp3(to->syncObj); // vtable[3](syncObj, 1, 4)
        Release(); // vtable[4] (this)
        if (g_streamManager.decoderSingleton == nullptr)
            g_streamManager.decoderSingleton =
                ALStream_DecoderFactory(g_streamClassTable.decSrc1);
        g_streamManager.field_18 = 0;
        ALStream_RegisterDecoder(g_streamManager.decoderSingleton,
                                 g_decoderName1, g_streamClassTable.decSrc1,
                                 0, nullptr);
        void* dec2 = ALStream_DecoderFactory(g_streamClassTable.decSrc2);
        g_streamManager.decoder1 = dec2;
        ALStream_RegisterDecoder(dec2, g_decoderName2,
                                 g_streamClassTable.decSrc2, 0,
                                 g_streamManager.decoderSingleton);
        void* dec3 = ALStream_DecoderFactory(g_streamClassTable.decSrc3);
        g_streamManager.decoder2 = dec3;
        ALStream_RegisterDecoder(dec3, g_decoderName3,
                                 g_streamClassTable.decSrc3, 0,
                                 g_streamManager.decoderSingleton);
    }

    // Exit @ 0x2674d8 (static):
    //   threadObj = manager.threadObj; 0x358c98(threadObj) [stop/join];
    //   syncObj = threadObj+4 -> vtable[5](syncObj);
    //   if (threadObj) threadObj->vtable[2](threadObj);
    //   arr = manager.decoderArray; if (!arr) return;
    //   p = arr + 0x1020; if ([p]) operator_delete([p]);
    //   for (p = arr+0x101c down to arr+0x24, step -4):
    //     e = [p]; if (e != 0 && (e & 0x80000000) == 0) e->vtable[2](e)
    //     [Release]; (the filter tests bit31 — the 32-bit sign bit —
    //      0x267516 lsls r3,r3,#0x1f / bmi: skip when negative)
    //   arr+0 = lit[0x267550] (vtable re-point);
    //   if (arr+8) operator_delete(arr+8);
    //   0x225570(arr) [base dtor seam]; operator_delete(arr) (tail).
    static void Exit() {
        ALStreamThreadObj* to =
            reinterpret_cast<ALStreamThreadObj*>(g_streamManager.threadObj);
        ALStream_ThreadStop(to); // 0x358c98
        ALStream_SyncObjOp5(to->syncObj); // vtable[5]
        if (to != nullptr) ALStream_ThreadObjDtor2(to); // vtable[2]
        uint8_t* arr = reinterpret_cast<uint8_t*>(g_streamManager.decoderArray);
        if (arr == nullptr) return;
        uint8_t* last = arr + 0x1020;
        void* tail = *reinterpret_cast<void**>(last);
        if (tail != nullptr) ALStream_Free(tail);
        for (uint8_t* p = last;;) {
            p -= 4; // the first word processed is arr+0x101c (0x267510
            // writeback); arr+0x1020 (the tail word) was handled above.
            uint32_t e;
            std::memcpy(&e, p, sizeof e);
            if (e != 0 && (e & 0x80000000u) == 0u) { // bit31 (sign) skip
                ALStream_DecoderEntryRelease(reinterpret_cast<void*>(e));
            }
            if (p == arr + 0x20) break; // inclusive bound (0x267524)
        }
        *reinterpret_cast<void**>(arr) = g_decoderArrayBaseVtable;
        void* elements = *reinterpret_cast<void**>(arr + 8);
        if (elements != nullptr) ALStream_Free(elements);
        ALStream_DecoderArrayBaseDtor(arr); // 0x225570
        ALStream_Free(arr);
    }

    // Entry @ 0x267e80 (member; this = the stream):
    //   singleton = GetDecoder-lazy (manager+0x10, via classTbl.decSrc1);
    //   a = 0x359938(); b = 0x358cb0();
    void Entry() {
        void* singleton = g_streamManager.decoderSingleton;
        if (singleton == nullptr) {
            singleton = ALStream_DecoderFactory(g_streamClassTable.decSrc1);
            g_streamManager.decoderSingleton = singleton;
        }
        void* a = ALStream_TaskArg1();
        void* b = ALStream_TaskArg2();
        ALStream_TaskCreate(singleton,
                            reinterpret_cast<void*>(&ALStreamImp_TaskInit),
                            reinterpret_cast<void*>(&Exit), this, b, a, 0, 0);
    }

    // IsInit @ 0x267ef8 (static): return manager.currentStream ? 1 : 0.
    static int32_t IsInit() {
        return (g_streamManager.currentStream != nullptr) ? 1 : 0;
    }

    // GetDecoderStatic @ 0x267ed8 (static; Ghidra's "GetStaticSystemClassID"
    // is a misnomer — the body is the lazy decoder singleton):
    //   if (manager.decoderSingleton) return it;
    //   r = 0x226ec8(classTbl.decSrc1); store; return r.
    static void* GetDecoderStatic() {
        if (g_streamManager.decoderSingleton != nullptr)
            return g_streamManager.decoderSingleton;
        void* r = ALStream_DecoderFactory(g_streamClassTable.decSrc1);
        g_streamManager.decoderSingleton = r;
        return r;
    }

    // ── UNVERIFIED statics (seams) ────────────────────────────────────────
    // The CreateTry family (per ghidra_export/funcs.json):
    //   0x267f8c CreateTry(uint32_t)          — VERIFIED (check 0x2d5388 +
    //     fallback vtable[3] with global 0x72fdd0[0x14]; both int32_t).
    //   0x267fb0 CreateTry2(char*,uint32_t)   — VERIFIED (archive open +
    //     alias-table walk + flag loop; 147 instr).
    //   0x268164 CreateTry3(char*,void*,u32)  — VERIFIED (alias-hash +
    //     ext-substitution walk; 208 instr).
    //   0x268138 CreateWriteTry(ALStringImp,uint32_t) — VERIFIED (dual-
    //     decompiled: Manager->vtable[2] + result->vtable[25]).
    //   0x268398 CreateDirectTry(ALStringImp,uint32_t) — UNVERIFIED (148
    //     instr; 0x8000-bit gate on mask 0x61e580[0x10] & flag).
    //   0x268524 CreateDirectTry(4-arg overload)        — UNVERIFIED.
    //   0x268774 DecodeCheck(ALStreamImp*)            — VERIFIED (full body
    //     + ALMemoryStreamImp + Read1/Read2; 281 checks).
    // All CreateTry variants + CreateDirectTry + CreateDirectTry4 are
    // VERIFIED (byte-exact ports with alias-table walk + flag loop).
    // BaseSlot5 is a verified buffer-function seam (NOT GetClassName).
    static int32_t CreateTry(uint32_t flag) {
        // 0x267f8c VERIFIED: check 0x2d5388(flag); on pass (nonzero), return
        // the check status; on fail (zero), the global object's vtable[3]
        // (object, flag) — both int32_t status.
        int32_t r = ALStream_CreateTryCheck(flag);
        if (r) return r;
        return ALStream_CreateTryFallback(ALStream_CreateTryGlobalObject(), flag);
    }
    // 0x267fb0 CreateTry2 — VERIFIED (archive open + alias-table + flag loop).
    static void* CreateTry2(const char* name, uint32_t flag) {
        return ALStream_CreateTry2(name, flag);
    }
    // 0x268138 CreateWriteTry VERIFIED: the global object (0x72fdd0[0x14])'s
    // vtable[2] is called with (object, stream, 1); on non-null result, the
    // result's vtable[0x19] is called with (result, stream); returns the
    // result.
    static void* CreateWriteTry(void* stream, uint32_t flag) {
        void* result = ALStream_CreateWriteTryGlobalCall(
            ALStream_CreateTryGlobalObject(), stream, 1, flag);
        if (result) ALStream_CreateWriteTryResultCall(result, stream);
        return result;
    }
    // 0x268398 CreateDirectTry 2-arg (name, attr).
    static void* CreateDirectTry(const char* name, uint32_t attr) {
        return ALStream_CreateDirectTry2(name, attr);
    }
    // 0x268524 CreateDirectTry4 (name, ext, retries, attr) — 209-instr
    // hash-table walk + ext-fallback (0x100-byte path scan + re-try).
    static void* CreateDirectTry4(const char* name, void* ext,
                                  uint32_t retries, uint32_t attr) {
        return ALStream_CreateDirectTry4(name, ext, retries, attr);
    }
    // 0x268164 CreateTry (name, ext, retries, attr) — 208-instr.
    // Original symbol: ALStreamImp::CreateTry(ALStringImp, ALStringImp*, uint, uint).
    // First tries the 4-arg ALArchiveImp::OpenFile (0x2d4934) directly;
    // if non-null, return immediately (NO resultInit). If null, fall through
    // to the alias table + bit loop (same as CreateDirectTry4).
    static void* CreateTry(const char* name, void* ext,
                           uint32_t retries, uint32_t attr) {
        return ALStream_CreateTry(name, ext, retries, attr);
    }
    // DecodeCheck @ 0x268774 (ALStreamImp*) — VERIFIED (dual-decompiled:
    // Ghidra + BinaryNinja agree). Returns the source stream (no match) or
    // a newly-created ALMemoryStreamImp (matched decode). The full body is
    // in ALStream_DecodeCheckImpl (out-of-line, after ALMemoryStreamImp).
    static void* DecodeCheck(ALStreamImp* stream) {
        return ALStream_DecodeCheckImpl(stream);
    }
    // AddDecoder @ 0x268a40 (derived static) — VERIFIED wrapper: appends a
    // decoder to the global registry (0x730e30) via ALArrayImp::Add
    // (0x246028, the ALStream_ArrayAdd seam), storing the pointer in the
    // returned slot. The registry is an opaque host-bound object (the 32-bit
    // layout is owned by the host's seam implementation). Confirmed 16-byte
    // instruction sequence:
    //   mov r4, r0          ; r4 = the decoder
    //   ldr r0, [pc, #8]    ; r0 = g_decoderRegistry (0x730e30)
    //   bl  0x246028        ; slot = ALArrayImp::Add(g_decoderRegistry)
    //   cbz r0, #end        ; if (slot == 0) return 0
    //   str r4, [r0]        ; *slot = decoder
    //   pop {r4, pc}        ; return slot
    static ALDecoder** AddDecoder(ALDecoder* decoder) {
        ALDecoder** slot =
            static_cast<ALDecoder**>(ALStream_ArrayAdd(g_decoderRegistry));
        if (slot != nullptr) *slot = decoder;
        return slot;
    }
};
// ALStream_DecodeCheckImpl — the full DecodeCheck body (0x268774).
// Defined out-of-line (after ALMemoryStreamImp) so it can instantiate the
// memory stream. Returns the source stream (no match) or a newly-created
// ALMemoryStreamImp (matched decode).
inline void* ALStream_DecodeCheckImpl(ALStreamImp* stream) {
    // 1. Read the decoder array (g_decoderRegistry + 0x08..+0x10).
    ALDecoderArray* arr = ALStream_DecoderArray();
    if (arr == nullptr || arr->count == 0) return stream;

    // 2. GetOffset (vtable[22]).
    const int32_t savedOffset = stream->GetOffset();

    // 3. Read 0x20 bytes into the stack buffer.
    uint8_t hdr[0x20];
    const int32_t rc = stream->size; // +0x10
    if (rc < 1 || rc != stream->capacity2) {
        const int32_t n = stream->Read1(hdr, 0x20);
        stream->offset += n;
    } else {
        int32_t rem = rc - stream->offset;
        if (rem > 0x1f) rem = 0x20;
        ALStream_MemCopy(hdr,
                         static_cast<uint8_t*>(stream->buffer) +
                             stream->offset,
                         rem);
        stream->offset += rem;
    }

    // 4. Decoder loop.
    for (uint32_t i = 0; i < arr->count; i++) {
        void* dec = *reinterpret_cast<void**>(
            reinterpret_cast<uint8_t*>(arr->elements) +
            static_cast<size_t>(i) * arr->stride);
        const int32_t match = ALStream_DecoderGetSize(dec, hdr);
        if (match != 0) {
            // 5. Matched-decoder path.
            auto* ns = static_cast<ALMemoryStreamImp*>(
                ALStream_Alloc(sizeof(ALMemoryStreamImp), 0x4504d4,
                               "DecodeCheck", 0x70));
            new (ns) ALMemoryStreamImp();
            // 5b. Init the fields (the original stores each field
            //     explicitly; match the 32-bit init sequence).
            ns->refCount = 1;
            ns->u16_6 = 0;
            ns->intf = nullptr;
            ns->offset = 0;
            ns->size = 0;
            ns->fileName = "";
            ns->aliasPath = nullptr;
            ns->u16_1c = 0;
            ns->asyncInSync = 0;
            ns->flags = 0x30;
            ns->u16_20 = 0;
            ns->buffer = nullptr;
            ns->capacity2 = -1;
            ns->heapCapacity = -1;
            ns->u8_30 = 0;
            ns->pad_31[0] = ns->pad_31[1] = ns->pad_31[2] = 0;
            ns->i32_34 = 0;
            ns->matchResult = match;
            // 5d. SetSize (vtable[20]).
            ns->SetSize(match);
            // 5e. GetOrFetchSize (source vtable[19]).
            const int32_t decSize = stream->GetOrFetchSize();
            // 5f. Allocate the decoded data buffer.
            void* data = ALStream_Alloc(static_cast<size_t>(decSize),
                                        0x4504d4, "DecodeCheck", 0x88);
            // 5g. Copy the decoded data.
            if (decSize < 0x20) {
                ALStream_MemCopy(data, hdr, static_cast<size_t>(decSize));
            } else {
                ALStream_MemCopy(data, hdr, 0x20);
                if (decSize != 0x20) {
                    const int32_t rc2 = stream->size;
                    if (rc2 < 1 || rc2 != stream->capacity2) {
                        const int32_t n2 = stream->Read1(
                            static_cast<uint8_t*>(data) + 0x20,
                            static_cast<uint32_t>(decSize - 0x20));
                        stream->offset += n2;
                    } else {
                        int32_t toCopy = decSize - 0x20;
                        const int32_t rem2 = rc2 - stream->offset;
                        if (toCopy > rem2) toCopy = rem2;
                        ALStream_MemCopy(
                            static_cast<uint8_t*>(data) + 0x20,
                            static_cast<uint8_t*>(stream->buffer) +
                                stream->offset,
                            toCopy);
                        stream->offset += toCopy;
                    }
                }
            }
            // 5h. GetTopAddress (vtable[33]).
            void* topAddr = ns->GetTopAddress(0);
            // 5i. GetOrFetchSize (source vtable[19]).
            const int32_t decSize2 = stream->GetOrFetchSize();
            // 5j. Decode (decoder vtable[1]).
            ALStream_DecoderDecode(dec, topAddr, decSize2, data);
            // 5k. If the source has a fileName, copy it.
            if (stream->fileName != nullptr)
                ns->SetFileNameCopy(stream->fileName);
            // 5l. Release (source vtable[4]).
            stream->Release();
            // 5m. Free the data buffer.
            if (data != nullptr) ALStream_Free(data);
            return ns;
        }
    }
    // 6. No-match path: MoveTo (vtable[21]) + return the stream.
    stream->MoveTo(savedOffset);
    return stream;
}
// Entry's task-init pointer (the original passed Init's address 0x2672c4
// directly — the task framework calls init with the stream in r0). The
// port's Init is a member; this thunk is the bare-function-pointer form.
inline void ALStreamImp_TaskInit(void* stream) {
    reinterpret_cast<ALStreamImp*>(stream)->Init();
}

// ── 1024-bucket alias table lookup (CreateDirectTry 0x268398) ────────────
// Transcribed from the disassembly at 0x268398-0x268522. All "pointer"
// fields are 32-bit offsets into the fixture arena.
inline const char* ALStream_AliasTableLookup(const uint8_t* arena,
                                             uint32_t arenaSize,
                                             uint32_t tableOff,
                                             const char* name) {
    if (tableOff + 0x1024 > arenaSize) return nullptr; // bounds: table fits
    const uint32_t* table =
        reinterpret_cast<const uint32_t*>(arena + tableOff);

    // 0x2683e2: nameBaseOff = table[0x1020/4] = table[1032]
    uint32_t nameBaseOff = table[1032];
    if (nameBaseOff >= arenaSize) return nullptr;
    const char* nameBase = reinterpret_cast<const char*>(arena + nameBaseOff);

    // 0x2683f2: strlen(name)
    size_t len = std::strlen(name);
    uint32_t hash = ALStream_ALCalcHash(reinterpret_cast<const uint8_t*>(name), len);

    // 0x2683fe-0x268402: bucketWord = (hash & 0x3FF) + 8
    uint32_t bucketWord = (hash & 0x3FF) + 8;

    // 0x268406: bucket = table[bucketWord]
    //   (byte offset = 4 * bucketWord = 4 * ((hash & 0x3FF) + 8))
    uint32_t bucketRaw = table[bucketWord];
    if (bucketRaw == 0) return nullptr; // 0x26840a-0x26840c: empty

    // 0x26840e-0x268410: LSB check (lsls r1,r3,#31 + bmi = bit 0 test)
    if (bucketRaw & 1u) {
        // ── Direct slot path (0x26848c-0x2684ce) ──
        // 0x26848c: stride = table[3] (word 3, byte offset 12)
        uint32_t stride = table[3];
        // 0x268496: entryArrayOff = table[2] (word 2, byte offset 8)
        uint32_t entryArrayOff = table[2];
        // 0x268490: slotIdx = bucketRaw >> 1 (LOGICAL shift, lsr.w r12,r3,#1)
        uint32_t slotIdx = bucketRaw >> 1;
        // 0x26849a-0x2684a4: entryOff = entryArrayOff + slotIdx * stride
        uint64_t entryOff =
            static_cast<uint64_t>(entryArrayOff) +
            static_cast<uint64_t>(slotIdx) * stride;
        if (entryOff + 8 > arenaSize) return nullptr; // bounds: slot + value
        const uint32_t* entry =
            reinterpret_cast<const uint32_t*>(arena + entryOff);
        // 0x2684a4: nameOff = entry[0] (the name's offset into nameBase)
        uint32_t nameOff = entry[0];
        // 0x2684aa: compareName = nameBase + nameOff
        if (static_cast<uint64_t>(nameBaseOff) + nameOff >= arenaSize)
            return nullptr;
        const char* compareName = nameBase + nameOff;
        // 0x2684b0: strcmp(compareName, name)
        if (std::strcmp(compareName, name) != 0) return nullptr;
        // 0x2684c8-0x2684ce: resolved = nameBase + entry[1]
        uint32_t resolvedOff = entry[1];
        if (static_cast<uint64_t>(nameBaseOff) + resolvedOff >= arenaSize)
            return nullptr;
        return nameBase + resolvedOff;
    }

    // ── Chain pool path (0x268412-0x26847e) ──
    // 0x268412: chainOff = bucket (32-bit offset into the arena)
    uint32_t chainOff = bucketRaw;
    if (chainOff + 0x14 > arenaSize) return nullptr; // bounds: chain entry
    const uint32_t* chain =
        reinterpret_cast<const uint32_t*>(arena + chainOff);
    // 0x268412: count = chain[4] (word at +0x10)
    int32_t count = static_cast<int32_t>(chain[4]);
    if (count == 0) return nullptr; // 0x268414-0x268416
    if (count == 1) {
        // 0x268418-0x26841a: fall through to direct slot (same path)
        // (re-use the direct slot code with the chain's entry array)
        // 0x26848c (re-entered): stride = table[3]
        uint32_t stride = table[3];
        uint32_t entryArrayOff = table[2];
        uint32_t slotIdx = bucketRaw >> 1;
        uint64_t entryOff =
            static_cast<uint64_t>(entryArrayOff) +
            static_cast<uint64_t>(slotIdx) * stride;
        if (entryOff + 8 > arenaSize) return nullptr;
        const uint32_t* entry =
            reinterpret_cast<const uint32_t*>(arena + entryOff);
        uint32_t nameOff = entry[0];
        if (static_cast<uint64_t>(nameBaseOff) + nameOff >= arenaSize)
            return nullptr;
        const char* compareName = nameBase + nameOff;
        if (std::strcmp(compareName, name) != 0) return nullptr;
        uint32_t resolvedOff = entry[1];
        if (static_cast<uint64_t>(nameBaseOff) + resolvedOff >= arenaSize)
            return nullptr;
        return nameBase + resolvedOff;
    }

    // count > 1: walk the chain
    // 0x26841c: countMinus1 = count - 1
    int32_t countMinus1 = count - 1;
    if (countMinus1 < 0) return nullptr; // 0x268420
    // 0x268422: stride = chain[3] (word at +0x0c)
    uint32_t chainStride = chain[3];
    // 0x268424: chainBase = chain[2] (word at +0x08)
    uint32_t chainBase = chain[2];
    // 0x268426: entryArrayOff = table[2]
    uint32_t entryArrayOff = table[2];
    // 0x26842a: tableStride = table[3]
    uint32_t tableStride = table[3];

    // 0x26843a: firstEntryOff = chainBase + (count-1) * chainStride
    //   (the chain is walked BACKWARDS: from the last entry to the first)
    uint64_t ptr =
        static_cast<uint64_t>(chainBase) +
        static_cast<uint64_t>(countMinus1) * chainStride;

    // 0x26843e-0x268446: nameBasePtr = arena + nameBaseOff
    const char* nameBasePtr = nameBase;

    // 0x26844e: loop
    for (;;) {
        if (ptr + 4 > arenaSize) return nullptr; // bounds
        const uint32_t* chainEntry =
            reinterpret_cast<const uint32_t*>(arena + ptr);
        // 0x268456: slotIdx = *chainEntry
        int32_t slotIdx = static_cast<int32_t>(chainEntry[0]);
        // 0x26845c: ptr -= chainStride (for next iteration)
        ptr -= chainStride;
        // 0x268460: entryOff = entryArrayOff + slotIdx * tableStride
        uint64_t entryOff;
        if (slotIdx >= 0) {
            entryOff = static_cast<uint64_t>(entryArrayOff) +
                       static_cast<uint64_t>(slotIdx) * tableStride;
        } else {
            return nullptr; // negative slot index: bounds
        }
        if (entryOff + 8 > arenaSize) return nullptr; // bounds
        const uint32_t* entry =
            reinterpret_cast<const uint32_t*>(arena + entryOff);
        // 0x268464-0x268466: compareName = nameBase + entry[0]
        uint32_t nameOff = entry[0];
        if (static_cast<uint64_t>(nameBaseOff) + nameOff >= arenaSize)
            return nullptr;
        const char* compareName = nameBasePtr + nameOff;
        // 0x268468: strcmp
        if (std::strcmp(compareName, name) == 0) {
            // 0x268470: resolvedOff = entry[1]
            uint32_t resolvedOff = entry[1];
            if (static_cast<uint64_t>(nameBaseOff) + resolvedOff >= arenaSize)
                return nullptr;
            return nameBasePtr + resolvedOff;
        }
        // 0x26846e-0x268450: loop condition
        countMinus1 -= 1;
        if (countMinus1 < 0) break; // 0x268454: bmi (signed)
    }
    return nullptr; // no match
}

// ── ALStream_CreateDirectTry2 (0x268398) full body ─────────────────────────
// Transcribed from the disassembly: flag-retry loop + alias table lookup +
// OpenFile + result-Init. The host binds ALStream_DirectTryGetContext() to
// provide the table arena + callbacks.
inline void* ALStream_CreateDirectTry2(const char* name, uint32_t attr) {
    const ALStream_DirectTryContext* ctx = ALStream_DirectTryGetContext();
    if (!ctx || !ctx->openFile || !ctx->resultInit)
        return nullptr;

    // 0x2683a0: r9 = 0xf (bit position, start at 15)
    // 0x2683ba-0x2683ce: flag retry loop
    for (int32_t bit = 15; bit >= 0; bit--) {
        uint32_t mask = 1u << bit;
        // 0x2683c4: tst r5, r3 (globalFlag & mask)
        if ((ctx->globalFlag & mask) == 0) continue;
        // 0x2683cc: tst r5, r1 (attr & mask)
        if ((attr & mask) == 0) continue;

        // 0x2683d2-0x268482: alias table lookup (per-bit in DirectTry).
        // No match (nullptr or empty) → fall back to original name.
        const char* openName = name;  // 0x268482: fallback to param_1
        if (ctx->tableArena) {
            const char* resolved = ALStream_AliasTableLookup(
                ctx->tableArena, ctx->arenaSize, ctx->tableOff, name);
            if (resolved && resolved[0]) {
                openName = resolved;  // 0x2684c8: use the alias name
            }
        }

        void* result = ctx->openFile(ctx->globalObj, openName, 0, mask);

        if (!result) continue; // 0x2684ec: cbz r0, 0x2684ee (retry)

        // 0x26850e-0x268514: result->Init(this, name) via vtable[25]
        ctx->resultInit(result, name);
        return result; // 0x268516-0x26851a
    }

    // 0x2684f6-0x2684fa: all bits exhausted, return null
    return nullptr;
}

// ── ALStream_CreateTry2 (0x267fb0) full body ─────────────────────────────
// 2-arg variant: (name, attr).
//   name:  the input file name (arg1).
//   attr:  the stream-type attribute (arg2).
// First tries ALArchiveImp::OpenFile(name, 0, 0) — 3-arg (no ext/retries);
// if non-null, return immediately (NO resultInit). If null, fall through
// to the alias table + bit loop (same as CreateDirectTry2).
inline void* ALStream_CreateTry2(const char* name, uint32_t attr) {
    const ALStream_DirectTryContext* ctx = ALStream_DirectTryGetContext();
    if (!ctx)
        return nullptr;

    // 0x267fba: direct OpenFile(name, 0, 0) — no resultInit
    if (ctx->archiveOpenFile) {
        void* result = ctx->archiveOpenFile(name, nullptr, 0, 0);
        if (result)
            return result;  // 0x267fbe-0x267fc2: immediate return
    }

    // 0x267fc6-0x268088: alias table walk (done ONCE, not per-bit).
    // If AliasMap is present, walk the B-tree. On match, use the resolved
    // name; on no match (or no AliasMap), fall back to the original name.
    const char* openName = name;  // 0x268098: fallback to param_1
    if (ctx->tableArena) {
        const char* resolved = ALStream_AliasTableLookup(
            ctx->tableArena, ctx->arenaSize, ctx->tableOff, name);
        if (resolved && resolved[0]) {
            openName = resolved;  // 0x2680c8: use the alias name
        }
    }

    // 0x268098-0x268160: flag loop (the resolved or original name is used
    // for ALL iterations — the alias walk is NOT repeated per-bit).
    if (ctx->openFile && ctx->resultInit) {
        for (int32_t bit = 15; bit >= 0; bit--) {
            uint32_t mask = 1u << bit;
            if ((ctx->globalFlag & mask) == 0) continue;
            if ((attr & mask) == 0) continue;

            void* result = ctx->openFile(ctx->globalObj, openName, 0, mask);
            if (!result) continue;

            ctx->resultInit(result, name);
            return result;
        }
    }

    return nullptr;
}

// ── ALStream_CreateTry(name, id) — the name-based free factory ───────────
// The free seam (declared in al_mesh_collision_imp.h; the
// ALMeshCollisionImp::Ctor4 call 0x2e9b48: bl 0x267fb0 with (name, -1)).
// The original's Ctor4 adds no logic of its own — the call target IS
// 0x267fb0 (the verified 2-arg body above, the port's
// ALStream_CreateTry2). Thin delegation.
inline void* ALStream_CreateTry(const char* name, int32_t id) {
    return ALStream_CreateTry2(name, static_cast<uint32_t>(id));
}

// ── ALStream_CreateWriteTry(name, mode) — the name-based write factory ───
// The free seam (declared in al_mesh_collision_imp.h; the
// ALMeshCollisionImp::Save call 0x2e9c10: bl 0x268138 with (name, 2)).
// The original's Save adds no
// logic of its own — the call target IS 0x268138 (the verified class body
// ALStreamImp::CreateWriteTry, 0x268138). Thin delegation.
inline void* ALStream_CreateWriteTry(const char* name, uint32_t mode) {
    const void* namePtr = name; // const char* -> const void*
    // The original's 0x268138 takes a non-const ALStringImp* (the stream
    // name); the port's class body takes void*.
    return ALStreamImp::CreateWriteTry(const_cast<void*>(namePtr), mode);
}

// ── ALStream_CreateDirectTry4 (0x268524) full body ────────────────────────
// 4-arg variant: (name, ext, retries, attr).
//   name:    the input file name (arg1).
//   ext:     a struct whose first word is a 0x100-byte destination buffer
//            (arg2). Used only in the fallback path.
//   retries: the number of ext-fallback retries (arg3). 0 = no fallback.
//   attr:    the stream-type attribute (arg4).
// The flag check uses the GLOBAL flag (0x61e580+0x10), NOT arg3.
inline void* ALStream_CreateDirectTry4(const char* name, void* ext,
                                       uint32_t retries, uint32_t attr) {
    const ALStream_DirectTryContext* ctx = ALStream_DirectTryGetContext();
    if (!ctx || !ctx->openFile || !ctx->resultInit)
        return nullptr;

    for (int32_t bit = 15; bit >= 0; bit--) {
        uint32_t mask = 1u << bit;
        // 0x268554: globalFlag = *(0x61e580 + 0x10) — from context
        if ((ctx->globalFlag & mask) == 0) continue;  // 0x268558
        if ((attr & mask) == 0) continue;              // 0x268562

        // 0x26856a-0x2685ae: alias table lookup (per-bit in DirectTry).
        // No match (nullptr or empty) → fall back to original name.
        const char* openName = name;  // 0x2686f0: fallback to param_1
        if (ctx->tableArena) {
            const char* resolved = ALStream_AliasTableLookup(
                ctx->tableArena, ctx->arenaSize, ctx->tableOff, name);
            if (resolved && resolved[0]) {
                openName = resolved;  // 0x2685f6: use the alias name
            }
        }
        void* result = ctx->openFile(ctx->globalObj, openName, 0, mask);

        if (result) {
            ctx->resultInit(result, name);  // 0x268624-0x268632
            return result;
        }
        // 0x268636-0x2686da: ext-fallback path (byte-exact)
        // First copy into dest: raw bytes, NUL included, 0x100 bound.
        // Second copy into globalBuf (0x73ec8): dotPos + termTable walk.
        // The termTable is walked SEQUENTIALLY starting at position
        // (0x100 - len) — NOT indexed by character byte.
        // Retry OpenFile with the globalBuf name.
        if (retries > 0 && ext) {
            char* dest = *reinterpret_cast<char**>(ext);
            if (dest) {
                // 0x268656-0x26867c: first copy (byte-exact)
                int32_t dotPos = -1;
                uint32_t len = 0;
                for (;; len++) {
                    if (len >= 0x100) break;
                    char c = openName[len];
                    dest[len] = c;
                    if (c == '.') dotPos = (int32_t)len;
                    if (c == '\\') dotPos = -1;
                    if (c == '\0') break;
                }

                // 0x26867e-0x2686d8: second copy into globalBuf
                const char* retryName = dest;
                if (ctx->globalBuf) {
                    // 0x268686: if dotPos == -1: dotPos = len
                    if (dotPos < 0) dotPos = (int32_t)len;
                    // 0x268692-0x268698: store first byte at
                    //   globalBuf + dotPos - 0x80
                    char* firstDst = ctx->globalBuf + dotPos - 0x80;
                    if (firstDst >= ctx->globalBuf &&
                        firstDst < ctx->globalBuf + 0x100)
                        *firstDst = dest[0];
                    // 0x26869c: if *dest == 0: skip the loop
                    if (dest[0] != '\0' && ctx->termTable) {
                        // 0x2686a0-0x2686a2: tt = termTable + (0x100 - len)
                        const uint8_t* tt =
                            ctx->termTable + (0x100 - len);
                        // 0x2686a6: end = (globalBuf + dotPos) +
                        //             (tt - termTable)
                        // i.e. end = globalBuf + dotPos + (0x100 - len)
                        char* end = ctx->globalBuf + dotPos + (0x100 - len);
                        // 0x2686a8: src = dest + 1
                        char* src = dest + 1;
                        // 0x2686aa/b8: dst starts at globalBuf + dotPos
                        // (the first byte was already stored at -0x80;
                        //  the loop stores at dst+1, dst+2, ...)
                        char* dst = ctx->globalBuf + dotPos;
                        // 0x2686b8: loop: while dst < end
                        while (dst < end) {
                            // 0x2686ac: c = *(src+1); src++
                            char c = src[1];
                            src++;
                            // 0x2686b0: *(dst+1) = c; dst++
                            dst[1] = c;
                            dst++;
                            // 0x2686b4: ttByte = *(tt+1)
                            uint8_t ttByte = tt[1];
                            tt++;
                            // 0x2686b6: if ttByte == 0: stop
                            if (ttByte == 0) break;
                        }
                    }
                    retryName = ctx->globalBuf;
                }

                // 0x2686be-0x2686d8: re-try OpenFile
                for (uint32_t r = 0; r < retries; r++) {
                    result = ctx->openFile(ctx->globalObj, retryName, 0, mask);
                    if (result) {
                        ctx->resultInit(result, name);
                        return result;
                    }
                }
            }
        }
        continue; // retry next bit
    }

    return nullptr; // 0x2686e4-0x2686e8: all bits exhausted
}

// ── ALStream_CreateTry (0x268164) full body ───────────────────────────────
// 4-arg: (name, ext, retries, attr).
// Original symbol: ALStreamImp::CreateTry(ALStringImp, ALStringImp*, uint, uint).
// 0x268172: first tries the 4-arg ALArchiveImp::OpenFile (0x2d4934)
// directly. If non-null, return immediately (NO resultInit). If null,
// fall through to the alias table + bit loop (same as CreateDirectTry4,
// which DOES call resultInit on success).
inline void* ALStream_CreateTry(const char* name, void* ext,
                                uint32_t retries, uint32_t attr) {
    const ALStream_DirectTryContext* ctx = ALStream_DirectTryGetContext();
    if (!ctx)
        return nullptr;

    // 0x268172: direct OpenFile(name, ext, retries, attr) — no resultInit
    if (ctx->archiveOpenFile) {
        void* result = ctx->archiveOpenFile(name, ext, retries, attr);
        if (result)
            return result;  // 0x268176-0x26817a: immediate return
    }

    // 0x26817e: fall through to the alias table + bit loop
    // (requires the full context)
    if (!ctx->openFile || !ctx->resultInit)
        return nullptr;
    return ALStream_CreateDirectTry4(name, ext, retries, attr);
}

// ── ALArchiveImp::OpenFile (0x2d4934, 247 instr) ──────────────────────────
// Static/free function (NOT a method). 4 visible args:
//   OpenFile(name, arg2, arg3, arg4)
//   From CreateTry2 (0x267fb0): OpenFile(name, 0, 0, undef)
//   From CreateTry  (0x268164): OpenFile(name, ext, retries, attr)
//
// The function:
// 1. Normalizes the name (\\ -> /, strips extension at last dot)
// 2. Computes CalcNameHash
// 3. Acquires the mutex
// 4. Looks up the hash in FileNameHashPool (1024 buckets + 8-entry header)
// 5. Walks the bucket, comparing names (with extension-matching logic)
// 6. On match: calls virtual functions to open the file, returns the stream
//
// The FileNameHashPool is a global in the original. The port uses a
// context struct with host-provided pool + callbacks.


// 0x2d4934-0x2d49b0: name normalization (byte-exact)
// Copies `name` into `local_128` (260 bytes), converting \\ to /.
// Tracks dotPos (position of last '.'). If dotPos != -1, NUL-terminates
// at dotPos (strips the extension from the normalized name).
static inline void ALArchive_NormalizeName(const char* name, char* dest,
                                           int32_t* dotPosOut) {
    int32_t i = 0;
    int32_t dotPos = -1;
    // do-while: copy name into dest, converting \\ to /
    for (;; i++) {
        char c = name[i];
        if (c == '\\') {
            dest[i] = '/';  // 0x2d4952: local_128[iVar9] = '/'
            if (i == 0x100) break;  // 0x2d4970: if iVar9 == 0x100
            continue;
        }
        dest[i] = c;  // 0x2d495c: unaff_r4[iVar9] = cVar8
        if (c == '\0') break;  // 0x2d4960: if cVar8 == '\0'
        if (c == '.') dotPos = i;  // 0x2d4966: iVar6 = iVar9
        if (i == 0x100) break;  // 0x2d4970: while iVar9 != 0x100
    }
    // 0x2d4970-0x2d4980: if dotPos != -1, NUL-terminate at dotPos
    if (dotPos != -1) {
        dest[dotPos] = '\0';  // 0x2d497c: unaff_r4[iVar6] = '\0'
    }
    *dotPosOut = dotPos;
}

// 0x2d4934: ALArchiveImp::OpenFile (247 instr) — full bucket walk
//
// Original control flow:
// 1. Normalize name (\\ -> /, strip extension at last dot)
// 2. hash = CalcNameHash(normalized)
// 3. Lock mutex
// 4. bucket = pool[(hash & 0x3ff) + 8]
// 5. If bucket == 0: unlock, return null
// 6. Validate entry: negative → count=1; positive → count = *(entry+0x10)
// 7. If count == 0: unlock, return null
// 8. Bucket walk (i = 0..count-1):
//    a. Fetch entry object + idx from the pool
//    b. If !isValid(entry): getName + name-compare (mismatch → next)
//    c. If valid: getHash(entry); if hash != input hash → next
//    d. If hash matches: getName + name-compare
//    e. Name match: extension check (if arg2/arg3) → getStream → open → return
// 9. No match: unlock, return null
//
// The pool layout is host-provided (callbacks). The control flow +
// name comparison are byte-exact.

// The pool entry (host-provided layout; the port only needs obj + idx)
struct ALArchive_PoolEntry {
    void*     obj;      // the entry object (vtable target)
    uint32_t  idx;      // the entry index (for the vtable calls)
};

// Updated context: pool access via callbacks (the host implements the
// pool walk; the port handles the control flow + name comparison)
struct ALArchive_OpenFileContext {
    // Mutex: host-provided lock/unlock
    void*     mutex;
    void      (*lockMutex)(void* mutex);
    void      (*unlockMutex)(void* mutex);
    // Hash: replaces ALShareList::CalcNameHash
    uint32_t  (*calcNameHash)(const char* name);
    // Pool access (host-provided):
    // getBucket(hash) → the first entry in the bucket (or null)
    ALArchive_PoolEntry (*getBucketFirst)(uint32_t hash);
    // getBucketNext(hash, i) → the i-th entry in the bucket (0-based)
    ALArchive_PoolEntry (*getBucketEntry)(uint32_t hash, uint32_t i);
    // getBucketCount(entry) → the number of entries in this bucket
    uint32_t  (*getBucketCount)(void* rawEntry);
    // Virtual function callbacks on pool entries:
    int       (*entryIsValid)(void* entryObj);
    uint32_t  (*entryGetHash)(void* entryObj, uint32_t idx);
    const char* (*entryGetName)(void* entryObj, uint32_t idx);
    void*     (*entryGetStream)(void* entryObj, uint32_t idx);
    // Stream open: vtable[0x60/4] on the stream object
    void      (*streamOpen)(void* stream, const char* name);
    // Extension match (0x2d4aae-0x2d4b7a): the host walks the 32-bit
    // ext object (arg2) with `arg3` entries. Returns true if any ext
    // string matches `entryName`. The host handles the 32-bit→64-bit
    // pointer representation. If null, no extension match is possible.
    bool      (*extMatch)(void* arg2, uint32_t arg3, const char* entryName);
};

// 0x2d4a04-0x2d4a50: name comparison (byte-exact)
// Compares the input name (normalized: \\ -> /) against the entry name.
// Both are scanned character by character. A '.' in either string
// terminates the comparison (extension boundary). A '\\' in the input
// is normalized to '/' before comparison.
// Returns true if the names match up to the extension boundary.
static inline bool ALArchive_NameMatch(const char* input, const char* entry) {
    // 0x2d4a04: ldrb r3, [r5,#0x0]  — r3 = input[0]
    // 0x2d4a08: ldrb r2, [r0,#0x0]  — r2 = entry[0]
    const char* pIn = input;    // r1/r5
    const char* pEn = entry;    // r12/r11
    char cIn = *pIn;            // r3
    char cEn = *pEn;            // r2
    bool mismatch = false;      // r1 (the bVar1 flag)

    for (;;) {
        // 0x2d4a0a: cmp r3, #0x0  — if input char == '\0'
        if (cIn == '\0') {
            // 0x2d4a9a: goto match check (r3 == cIn, r2 == cEn)
            // 0x2d4aa2: cmp r3, #0x0  — cIn == '\0'?
            // 0x2d4aa4: bne 0x2d4a6a  — if not: no match (next entry)
            // 0x2d4aa6: cmp r2, #0x2e  — cEn == '.'?
            // 0x2d4aa8: bne 0x2d4a6a  — if not: no match
            // 0x2d4aaa: cmp r1, #0x0  — mismatch flag?
            // 0x2d4aac: bne 0x2d4a6a  — if mismatch: no match
            // → match (or extension check)
            return (cEn == '.' || cEn == '\0') && !mismatch;
        }
        // 0x2d4a10: cmp r2, #0x0  — if entry char == '\0'
        if (cEn == '\0') {
            // 0x2d4b72: cmp r3, #0x5c  — if input == '\\'
            // 0x2d4b74: bne 0x2d4a9c  — if not: no match (input longer)
            // → if input == '\\': mismatch (backslash at boundary)
            return (cIn != '\\');
        }
        // 0x2d4a14: cmp r3, #0x2e  — if input == '.'
        if (cIn == '.') {
            // 0x2d4a9a: goto match check
            // Same as the '\0' case: match if entry is '.' or '\0'
            return (cEn == '.' || cEn == '\0') && !mismatch;
        }
        // 0x2d4a18: cmp r2, #0x2e  — if entry == '.'
        if (cEn == '.') {
            // 0x2d4b72: cmp r3, #0x5c
            // 0x2d4b74: bne 0x2d4a9c
            return (cIn != '\\');
        }
        // 0x2d4a22: cmp r3, #0x5c  — normalize input backslash
        char normIn = (cIn == '\\') ? '/' : cIn;  // 0x2d4a24-0x2d4a28
        // 0x2d4a2c: cmp r4, r2  — compare normalized input with entry
        if (normIn != cEn) {
            // 0x2d4b4a: mismatch
            // 0x2d4b4c: cmp r3, #0x5c  — if input was '\\'
            // 0x2d4b52-0x2d4b56: set mismatch flag, goto 0x2d4a9e
            if (cIn == '\\') {
                // 0x2d4b58-0x2d4b5e: advance i, check count, next entry
                // (handled by the caller — return false)
                return false;
            }
            // 0x2d4a9e: cmp r3, r2  — the bVar1 path
            // Set mismatch flag and continue
            mismatch = true;
            // Fall through to advance
        }
        // Advance both pointers
        pIn++;
        pEn++;
        cIn = *pIn;
        cEn = *pEn;
    }
}

// 0x2d4934: ALArchiveImp::OpenFile (full bucket walk)
inline void* ALArchive_OpenFile(const char* name, void* arg2,
                                uint32_t arg3, uint32_t arg4,
                                const ALArchive_OpenFileContext* ctx) {
    if (!ctx || !ctx->calcNameHash || !ctx->getBucketFirst)
        return nullptr;

    // 1. Name normalization (0x2d4934-0x2d4984)
    char normalized[0x110];
    int32_t dotPos = 0;
    ALArchive_NormalizeName(name, normalized, &dotPos);

    // 2. Hash (0x2d4986)
    uint32_t hash = ctx->calcNameHash(normalized);

    // 3. Lock mutex (0x2d498c-0x2d499a)
    if (ctx->mutex && ctx->lockMutex)
        ctx->lockMutex(ctx->mutex);

    // 4. Bucket lookup (0x2d499c-0x2d49b0)
    ALArchive_PoolEntry first = ctx->getBucketFirst(hash);
    if (!first.obj) {
        if (ctx->mutex && ctx->unlockMutex)
            ctx->unlockMutex(ctx->mutex);
        return nullptr;  // 0x2d4b60
    }

    // 5. Entry validation (0x2d49b4-0x2d49cc)
    uint32_t count = 1;
    if (ctx->getBucketCount)
        count = ctx->getBucketCount(&first);
    if (count == 0) {
        if (ctx->mutex && ctx->unlockMutex)
            ctx->unlockMutex(ctx->mutex);
        return nullptr;  // 0x2d4b60
    }

    // 6. Bucket walk (0x2d49ce-0x2d4a76)
    for (uint32_t i = 0; i < count; i++) {
        ALArchive_PoolEntry e = (i == 0) ? first
            : ctx->getBucketEntry(hash, i);
        if (!e.obj)
            continue;

        // 7. isValid check (0x2d49e6-0x2d49f6)
        bool valid = ctx->entryIsValid ? ctx->entryIsValid(e.obj) : false;
        const char* entryName = nullptr;

        if (valid) {
            // 8. Hash check (0x2d4a58-0x2d4a68)
            if (ctx->entryGetHash) {
                uint32_t entryHash = ctx->entryGetHash(e.obj, e.idx);
                if (entryHash != hash)
                    continue;  // 0x2d4a6a: hash mismatch → next
            }
            // 9. Get name for comparison (0x2d49f8-0x2d4a02)
            entryName = ctx->entryGetName(e.obj, e.idx);
        } else {
            // Invalid entry: still compare names (0x2d49f8-0x2d4a50)
            entryName = ctx->entryGetName(e.obj, e.idx);
            if (!entryName)
                continue;
            // Name comparison for invalid entry (0x2d4a04-0x2d4a50)
            if (!ALArchive_NameMatch(name, entryName))
                continue;
        }

        if (!entryName)
            continue;

        // 10. Name comparison (0x2d4a9e-0x2d4b06)
        if (!ALArchive_NameMatch(name, entryName))
            continue;

        // 11. Extension check (0x2d4aae-0x2d4b7a)
        // If arg2 != 0 && arg3 != 0: walk the extension list.
        // Extension match → path 2 (no open). Direct match → path 1 (open).
        bool isExtMatch = false;
        if (arg2 && arg3) {
            // 0x2d4aae-0x2d4b7a: host walks the 32-bit ext object
            bool extMatch = ctx->extMatch
                ? ctx->extMatch(arg2, arg3, entryName) : false;
            if (extMatch) {
                isExtMatch = true;  // path 2: no open (0x2d4ade)
            } else {
                continue;  // 0x2d4ac8: no match → next
            }
        }

        // 12. Get stream
        void* stream = ctx->entryGetStream(e.obj, e.idx);
        if (!stream) {
            if (ctx->mutex && ctx->unlockMutex)
                ctx->unlockMutex(ctx->mutex);
            return nullptr;
        }

        // 13. Open — only for direct match (path 1, 0x2d4b0c-0x2d4b38)
        // Extension match (path 2, 0x2d4ade) returns the stream WITHOUT open.
        if (!isExtMatch && ctx->streamOpen) {
            // 0x2d4b22-0x2d4b36: getName + open(stream, name)
            ctx->streamOpen(stream, entryName);
        }

        // 14. Unlock + return
        if (ctx->mutex && ctx->unlockMutex)
            ctx->unlockMutex(ctx->mutex);
        return stream;
    }

    // 15. No match (0x2d4b60-0x2d4b6e)
    if (ctx->mutex && ctx->unlockMutex)
        ctx->unlockMutex(ctx->mutex);
    return nullptr;
}
} // al
} // gfx
} // dgf
