// src/graphics/al_motion_imp.h - ALMotionImp (the AL framework motion
// implementation: the marker/loop/seek frame-control methods + the
// CanLoad/CanChange/CreateTry/ChangeTry static factories + the Init/Exit
// class initialisation), the 64-bit re-implementation of the original's class
// (Ghidra program `dgf`, ARM/little/32, image base 0x8000).
//
// The original is a 32-bit ARM binary. The class is re-implemented 64-bit; the
// 32-bit field offsets are kept in comments. The BEHAVIOUR (the vtable + the
// method bodies + the arguments) is what is preserved byte-exactly. Every
// method below was decoded from the disassembly (ground truth), cross-checked
// against the decompiler for the vtable-method param mapping.
//
// -- Namespacing -------------------------------------------------------------
// All types live in dgf::gfx::al, matching the other AL framework ports
// (al_node.h's ALNode / ALNodeImp, al_font_imp.h's ALFontImp, ...).
//
// -- UNBOUND in the live host ------------------------------------------------
// The class is byte-exact but NOT wired into the live render: the engine seams
// it calls (allocation, the base ctors/ctors, the ShareList, the archive
// search, the updater, the propbind/prop machinery) are declared here and
// defined by the host or the byte-exact test (tests/al_motion_imp_test.cpp).
// main.cpp does not include this header.
//
// -- Vtable model (matching the al_node.h / al_font_imp.h convention) --------
// The original's primary vtable is @0x451448 (vtable_for_ALMotionImp{for
// `ALRefObjectImp'}), re-pointed to the base vtable @0x450ec0 by D1.
// in-scope slots (verified against each method body) are scattered, so the
// port models the vtable as the raw pointer member `vtable` + slot constants
// (byte-offset/4), and every self-virtual call goes through VFuncO(vtable,
// slot) exactly as the original dispatches (the host/test binds a
// recording-fixture vtable).
//
//   In-scope slots (self dispatch):
//     [0]   0x00  CreateIntf() const        @0x270268
//     [1]   0x04  ~ALMotionImp (D1)         @0x26ff78
//     [2]   0x08  ~ALMotionImp (D0)         @0x270390 (deleting)
//     [51]  0xcc  GetBody()                 (JumpMarkerID/Index)
//     [66]  0x108 (Tick finish notify)      (Tick tail)
//     [76]  0x130 GetLastFrame()            (Tick)
//     [82]  0x148 Load(stream,id,file,attr) (CreateTry, via the result's vt)
//     [85]  0x154 SeekFrame(idx*,vt)        (SeekMarkerID/Index, self)
//     [88]  0x160 (DoUpdate tail)           (DoUpdate)
//     [89]  0x164 DoUpdateBody(0,flags)     (DoUpdate)
//     [90]  0x168 GetFrameList()            (CanLoad/CanChange/CreateTry/
//                                           ChangeTry)
//     [91]  0x16c SetFrame(int)             (CreateTry)
//     [92]  0x170 SetFrameIdx(int)          (ChangeTry, self)
//     [93]  0x174 (body 3-arg / parent 1-arg)
//     [97]  0x184 (JumpMarkerID result)     (JumpMarkerID)
//     [98]  0x188 Jump(i)                   (SkipLoop tail)
//     [99]  0x18c (JumpMarkerIndex result)  (JumpMarkerIndex)
//     [102] 0x198 MarkerInfo(i)             (SkipLoop scan)
//     [103] 0x19c CurrentMarker()           (SkipLoop)
//     [104] 0x1a0 MarkerCount()             (SkipLoop)
//     [125] 0x1f4 (parent, CreateTry reuse)
//     [126] 0x1f8 (result, CreateTry reuse)
//     [129] 0x204 SetSlot(u16)              (CreateTry)
//     [131] 0x20c (node, Tick tail)
//     [134] 0x218 (parent, CreateTry)
//
//   Static methods (mangled _ZN11ALMotionImp...E... — no this):
//     Init     @0x2704fc   one-shot class initialisation (dummy bodies/motions)
//     CreateTry(node,parent,classID,flag)  @0x270c60
//     CreateTry(node,parent,name,flag)     @0x270ee4
//     CreateTry(node,parent,stream,flag)   @0x2710e8
//     ChangeTry(self,node,classID)         @0x271224
//
//   Out of scope (NOT ported, noted per the assignment):
//     * ALMotionImpAMT / ALMotionImpDynamic (the AMT / Dynamic sub-imps) and
//       their vtables / ctors / the D1/D0 stubs at 0x26fef0-0x26ff76.
//     * The ALArrayImp<ALMotionImpDynamicChild*> templated methods
//       (@0x25e15c/0x25e200).
//     * The _GLOBAL__sub_I_* static initialisers (@0x18c984/0x18ca40).
//     * The 13-byte refcount-decrement stub @0x270238 (not referenced by any
//       in-scope method).
//
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <new>

#include "object_exec.h"   // the shared VFuncO (dgf::gfx)
#include "al_node.h"       // al::ALNodeImp

namespace dgf {
namespace gfx {
namespace al {

class ALMotionImp;   // forward
struct ALMotionBody;  // forward
struct ALStreamImp;   // forward
struct ALShareList;   // forward

// ── The engine objects (fixture-bound, vtable at +0x00) ─────────────────────

// ALRefObj — a minimal ALRefObject-family object. Release is vtable[4]
// (0x10/4); the Exit path calls vtable[2] (0x08/4).
struct ALRefObj {
    const void* vtable;   // @0x00
};

// ALMotionBody — a motion handler (the MotionHandlers[] element). The in-scope
// vtable slots (verified in CreateTry/CanLoad):
//   [13] 0x34  Create(node)     [15] 0x3c  CanLoad(target)
//   [22] 0x58  GetLength()      [25] 0x64  LoadID(target,classID)
struct ALMotionBody {
    const void* vtable;   // @0x00
};

// ALStreamImp — an archive stream. The in-scope vtable slots (verified):
//   [4]  0x10  Release()/VT4 (CanLoad/Exit shared-walk exit)
//   [22] 0x58  GetLength()   (CreateTry stream: target = pos + GetLength)
//   [28] 0x70  (called when VT30() == 0)
//   [30] 0x78  GetFlags()
struct ALStreamImp {
    const void* vtable;   // @0x00
    uint8_t     _pad4[0x1f - 8];
    uint8_t     flags;    // @0x1f (bit 5 && !bit 3 => Decode; verified at
                          //        0x270be4 / 0x270ad8: `lsls #28` N=bit3,
                          //        bmi-skip; `lsls #26` N=bit5, bpl-skip)
    uint8_t     _pad20[0x24 - 0x20];
    int32_t     parentArchive;  // @0x24 (the ALArchiveImp*; the shared
                                //        element walk's VT15/VT25 arg)
};

// ALShareList — the shared-motion list (ALMotionImp::ShareList global). The
// in-scope vtable slots (verified in CreateTry):
//   [14] 0x38  Get(node)      [26] 0x68  GetSlot()
struct ALShareList {
    const void* vtable;   // @0x00
};

// ALMotionInterface — the 8-byte motion interface object (this+0x08; created
// by CreateIntf). The original swaps its vtable from vtable_for_ALPropSet{for
// `ALRefObject'} to vtable_for_ALMotion{for `ALRefObject'} after releasing the
// old interface.
struct ALMotionInterface {
    const void* vtable;   // @0x00
    void*       owner;    // @0x04 (this)
};

// ALArchiveSearchBuffer — the archive-search buffer (a stack object in the
// original; FindFirst/FindNext are seams that take its address). The port
// models it opaquely; the test records the pointer.
struct ALArchiveSearchBuffer {
    int32_t _pad[4];      // 16 bytes (opaque)
};

// ALChildPropBind — the function-local static propbind in Init (32-bit
// offsets: the AddProp function-pointer field is at +0x54).
struct ALChildPropBind {
    const void* vtable;   // @0x00
    uint8_t     _pad8[0x54 - 8];
    void (*addProp)(void* self, void* prop);  // @0x54
};

// ALParamMessage — the 0x34-byte update message the Tick tail posts.
// 32-bit layout (verified @0x2700d2-0x2700fc):
struct ALParamMessage {
    const void* vtable;   // @0x00 (vtable_for_ALParamMessage)
    uint8_t     _pad4[4]; // @0x04
    uint32_t    w0c;      // @0x0c (0)
    const void* handler;  // @0x10 (&ALSystemImp::UpdateFrame)
    void*       updater;  // @0x14 (the node)
    uint32_t    w18;      // @0x18 (0)
    uint32_t    flags;    // @0x1c (0x80030000)
    uint32_t    w20;      // @0x20 (0)
    uint8_t     _pad24[2];
    uint8_t     b26;      // @0x26 (0)
    uint8_t     _pad27;
    uint32_t    w28;      // @0x28 (0)
    uint32_t    w2c;      // @0x2c (0)
    uint32_t    w30;      // @0x30 (0)
};

// ── Process-global data (seams / fixture-bound) ─────────────────────────────
// The original's globals (32-bit addresses in the comments):
//   0x731340  CurrentUpdateMotion (ALMotionImp*)
//   0x731344  ALMotionBody::_UseMotionBodyCount (the Init body counter)
//   0x7333b8  DummyMotion (ALMotionImp*)         0x7333bc  MotionPropBind
//   0x7333f4  MotionHandlerCount (int)           0x7333f8  MotionHandlers[]
//   0x7333a8/0x7333ac  the two DummyBody alias globals (the Init stores
//             0x7333ac first, 0x7333a8 second)
//   0x733440  DummyBody                0x73344c  DummyBlendMotion
//   0x7333f0  ChildPropMotion
//   0x731348  the ALShareList singleton (ALShareList::Find's list arg)
//   0x72edd4  ALSystemImp::UpdateAddFrame (0x1000)
//   0x737a9c  ALBaseMessage::GlobalUseCount
//   0x61e4f0  &ALSystemImp::UpdateFrame
//   0x451448  vtable_for_ALMotionImp{for ALRefObjectImp} (complete object;
//             the Ctor/D1 store)
//   0x451680  the dummy-motion vtable (0x451448 + 0x238; the Init computes
//             it: `add r9, r8, #0x238` @0x270694)
//   0x4512e0  vtable_for_ALDummyMotionBody (the Init body store @0x270600)
//   0x450ec0  the base vtable (the D1/D0 re-point)
//   0x48a858  "ALMotion.cpp" (the file pointer the alloc calls carry)

inline ALMotionImp* g_currentUpdateMotion = nullptr;    // 0x731340
inline int32_t      g_motionHandlerCount = 0;           // 0x7333f4
inline ALMotionBody* g_motionHandlers[26] = {};        // 0x7333f8-0x73343f
inline ALMotionBody  g_dummyAMTData{};                  // Init: MotionHandlers = &DummyAMTData
inline uint32_t     g_useMotionBodyCount = 0;           // 0x731344
inline ALRefObj*    g_dummyBody = nullptr;              // 0x733440
inline ALRefObj*    g_dummyBodyAliasA = nullptr;        // 0x7333a8
inline ALRefObj*    g_dummyBodyAliasB = nullptr;        // 0x7333ac
inline ALMotionImp* g_dummyMotion = nullptr;            // 0x7333b8
inline ALMotionImp* g_dummyBlendMotion = nullptr;       // 0x73344c
inline void*        g_motionPropBind = nullptr;         // 0x7333bc
inline void*        g_frameControllerPropBind = nullptr;
inline void*        g_childPropMotion = nullptr;        // 0x7333f0
inline ALStreamImp* g_motionExtList = nullptr;          // &MotionExtList
inline int32_t      g_updateAddFrame = 0x1000;          // 0x72edd4
inline uint32_t     g_msgGlobalUseCount = 0;            // 0x737a9c
inline const void*  g_updateFramePtr = nullptr;         // [0x61e4f0]
// The vtable pointer literals the ctors/Init store (fixture-bound):
inline const void*  g_vtableALMotionImp = nullptr;      // 0x451448
inline const void*  g_vtableMotionBase = nullptr;       // 0x450ec0
inline const void*  g_vtableParamMessage = nullptr;     // 0x2701d0
inline const void*  g_vtablePropSet = nullptr;          // ALPropSet{for ALRefObject}
inline const void*  g_vtableMotionIntf = nullptr;       // ALMotion{for ALRefObject}
inline const void*  g_vtableChildPropBind = nullptr;    // ALChildPropBind{for ALRefObjectBaseImp}
inline const void*  g_vtableChildPropImp = nullptr;     // ALChildPropImp{for ALRefObjectBaseImp}
inline const void*  g_vtableSpeedProp = nullptr;        // ALMotionSpeedPropImp
inline const void*  g_vtableBlendWeightProp = nullptr;  // ALMotionBlendWeightPropImp
inline const void*  g_vtableDummyMotionBody = nullptr;  // 0x4512e0 (ALDummyMotionBody)
inline const void*  g_vtableDummyMotion = nullptr;      // 0x451680 (= 0x451448 + 0x238)

// The file-pointer literal carried by the operator new calls (0x48a858):
inline const char* kFileALMotion = "ALMotion.cpp";
inline const char* kFileALPropSetImp = "ALPropSetImp.h";
inline const char* kFileALUpdaterImp = "ALUpdaterImp.h";

// The ALFixNum constant the ALFrameControllerImp::Ctor1 calls pass by
// pointer (the original stores 0xe0000 in a stack local, @0x2708d4/0x270640,
// and passes its address):
inline constexpr uint32_t kFixnum0xe0000 = 0xe0000;

// ── Seams (declared here; defined in the host or the byte-exact test) ───────

// operator new (0x2b3938) / operator delete (0x2b36ec) — the alloc calls carry
// (size, file, line); the seam records them and returns memory.
inline void* ALMotionNew(size_t size, const char* file, uint32_t line);
inline void  ALMotionNewDelete(void* p);

// The base ctors / dtors (the ALFrameControllerImp / ALControllerImp chain;
// names per the binary's mangled symbols):
inline void ALFrameControllerImp_Ctor(ALMotionImp* m, void* propbind,
                                      const uint32_t* fixnum);  // 0x2b85cc
inline void ALControllerImp_Ctor(ALMotionImp* m, const ALMotionImp* src);  // 0x29d500
inline void ALControllerImp_Sleep(ALMotionImp* m);        // 0x29d584
inline void ALControllerImp_D1(ALMotionImp* m);           // 0x29c0c4
inline void ALFrameControllerImp_CreateMasterPropBind();

// ALNodeImp direct calls:
inline void ALNodeImp_AddController(ALNodeImp* node, ALMotionImp* m);
inline void ALNodeImp_SetMotion(ALNodeImp* node, void* motion);   // 0x253b38

// The ShareList / archive seams (verified against the disassembly):
// ALShareList::Find (0x22656c): called with (the ALShareList singleton
// @0x731348, classID); returns a found element or 0. The port's seam folds
// the singleton list argument in. 0x226608 is the NAME overload: called
// with (the singleton, name) in CanLoad(name) @0x270bb8 and
// CreateTry(name) @0x270f2a.
inline void* ALShareList_FindType(uint32_t type);      // 0x22656c
inline void* ALShareList_FindName(const char* name);   // 0x226608
inline void  ALArchiveSearchBuffer_Ctor(ALArchiveSearchBuffer* b);  // 0x2d5574
inline void  ALArchiveSearchBuffer_Dtor(ALArchiveSearchBuffer* b);  // 0x2d55a0
inline ALStreamImp* ALArchiveImp_FindFirst(ALArchiveSearchBuffer* b,
                                           int32_t attr);          // 0x2d536c
inline ALStreamImp* ALArchiveImp_FindNext(ALArchiveSearchBuffer* b,
                                          int32_t attr);           // 0x2d5234
// The original FindFirst/FindNext write the result to an out-parameter
// (0x2d536c / 0x2d5234 take (out, buf, attr)); the seam folds that in.
inline void  ALStreamImp_Decode(ALStreamImp* s);       // 0x268ee8
inline ALStreamImp* ALStreamImp_CreateTry(const char* name, ALStreamImp* extList,
                                          uint32_t n, int32_t attr);  // 0x268164

// The updater / message direct calls (the Tick tail):
inline void ALUpdaterImp_PostMessage(ALNodeImp* node, ALParamMessage* msg);  // 0x24bd0c
inline void ALUpdaterImp_DestroySafe(ALNodeImp* node);                       // 0x24be70

// The prop machinery (Init; verified addresses):
inline void ALPropBind_Ctor(void* propbind, const void* master);  // 0x2b85cc
inline void ALPropImp_Ctor(void* p, const char* name, uint32_t id, uint32_t flag);
inline void ALShareObjectImp_SetID(void* p, int32_t id);          // 0x225f5e
inline void ALChildPropBind_RegisterDtor(void* propbind);         // __aeabi_atexit

// ALMotionBody vtable-slot call helpers (the handler dispatch):
static inline ALMotionImp* BodyVT13(ALMotionBody* b, ALNodeImp* node) {
    return VFuncO<ALMotionImp* (*)(ALMotionBody*, ALNodeImp*)>(b->vtable, 0x34 / 4)(b, node);
}
static inline int32_t BodyVT15(ALMotionBody* b, int32_t target) {
    return VFuncO<int32_t (*)(ALMotionBody*, int32_t)>(b->vtable, 0x3c / 4)(b, target);
}
static inline int32_t BodyVT22(ALMotionBody* b) {
    return VFuncO<int32_t (*)(ALMotionBody*)>(b->vtable, 0x58 / 4)(b);
}
static inline int32_t BodyVT25(ALMotionBody* b, int32_t target, int32_t classID) {
    return VFuncO<int32_t (*)(ALMotionBody*, int32_t, int32_t)>(b->vtable, 0x64 / 4)(b, target, classID);
}
// ALStreamImp vtable-slot call helpers:
static inline void StreamVT4(ALStreamImp* s) {
    VFuncO<void (*)(ALStreamImp*)>(s->vtable, 0x10 / 4)(s);
}
static inline int32_t StreamVT22(ALStreamImp* s) {
    return VFuncO<int32_t (*)(ALStreamImp*)>(s->vtable, 0x58 / 4)(s);
}
static inline void StreamVT28(ALStreamImp* s) {
    VFuncO<void (*)(ALStreamImp*)>(s->vtable, 0x70 / 4)(s);
}
static inline int32_t StreamVT30(ALStreamImp* s) {
    return VFuncO<int32_t (*)(ALStreamImp*)>(s->vtable, 0x78 / 4)(s);
}
// ALShareList vtable-slot call helpers:
static inline ALMotionImp* ShareVT14(ALShareList* sl, ALNodeImp* node) {
    return VFuncO<ALMotionImp* (*)(ALShareList*, ALNodeImp*)>(sl->vtable, 0x38 / 4)(sl, node);
}
static inline int32_t ShareVT26(ALShareList* sl) {
    return VFuncO<int32_t (*)(ALShareList*)>(sl->vtable, 0x68 / 4)(sl);
}
// The node ("updater") vtable-slot call helpers (the node is an
// ALNodeImp*; the slots are the ALUpdaterImp-side slots):
static inline void NodeVT85_2(ALNodeImp* node, ALMotionImp* m) {
    VFuncO<void (*)(ALNodeImp*, ALMotionImp*)>(node->vtable, 0x154 / 4)(node, m);
}
static inline void NodeVT87_2(ALNodeImp* node, ALMotionImp* m) {
    VFuncO<void (*)(ALNodeImp*, ALMotionImp*)>(node->vtable, 0x15c / 4)(node, m);
}
static inline void NodeVT87_3(ALNodeImp* node, ALMotionImp* m, int32_t pos) {
    VFuncO<void (*)(ALNodeImp*, ALMotionImp*, int32_t)>(node->vtable, 0x15c / 4)(node, m, pos);
}
static inline void NodeVT86(ALNodeImp* node, ALMotionImp* m) {
    // The node-attach slot. Verified 0x158 (NOT 0x160) at every attach
    // site: 0x270d0c/0x270d4a/0x270e74 (classID), 0x270f8e/0x270fca
    // (name), 0x2711d6 (stream), 0x271284 (ChangeTry).
    VFuncO<void (*)(ALNodeImp*, ALMotionImp*)>(node->vtable, 0x158 / 4)(node, m);
}
static inline void* NodeVT97(ALNodeImp* node) {
    return VFuncO<void* (*)(ALNodeImp*)>(node->vtable, 0x184 / 4)(node);
}
static inline void* NodeVT131(ALNodeImp* node) {
    return VFuncO<void* (*)(ALNodeImp*)>(node->vtable, 0x20c / 4)(node);
}

// ALMotionImp — the motion implementation.
class ALMotionImp {
public:
    // ── The 64-bit layout (32-bit offsets in the comments; the 64-bit
    //    pointers widen 0x00-0x17 to 3 words) ──────────────────────────────────
    const void*      vtable;     // @0x00 (0x44514d8 in the original; the
                                 //        host/test binds the fixture)
    mutable ALMotionInterface* intf;  // 32-bit @0x04 (CreateIntf is a const
                                      //        virtual; 64-bit @0x08)
    ALNodeImp*       node;       // 32-bit @0x14 (the owning node; the
                                 //        "updater" argument of the Tick tail;
                                 //        64-bit @0x10)
    uint8_t          _pad18[0x24];  // 64-bit @0x18-0x3b (base class fields)
    uint16_t         f3c;        // @0x3c (h16; the D1 SetMotion gate; the
                                 //        CreateTry slot id)
    uint16_t         f3e;        // @0x3e (h16)
    uint16_t         frameCur;   // @0x40 (h16; the current frame)
    uint16_t         framePrev;  // @0x42 (h16; JumpMarker* copies frameCur in)
    uint16_t         f44;        // @0x44 (h16)
    uint8_t          flags;      // @0x46 (the motion flags; ctor1 0x22,
                                 //        Tick |8, PassLoop |4)
    uint8_t          _pad47;     // @0x47
    int32_t          frameDelta; // @0x48 (0x1000 by the ctors)
    int32_t          framePos;   // @0x4c (the current position, <<12 units)
    int32_t          framePosNew; // @0x50 (the new position)
    uint8_t          _pad54[4];  // @0x54-0x57
    ALRefObj*        f58;        // @0x58 (released by D1/D0; copied by the
                                 //        copy ctor)
    // The object is 0x5c bytes in the original (the allocs use 0x5c); the
    // 64-bit port is 0x60.

    // ── The vtable slot constants (byte-offset/4) ───────────────────────────
    static constexpr size_t kSlot_CreateIntf = 0x00 / 4;  // 0
    static constexpr size_t kSlot_D1         = 0x04 / 4;  // 1
    static constexpr size_t kSlot_D0         = 0x08 / 4;  // 2
    static constexpr size_t kSlot_GetBody    = 0xcc / 4;  // 51
    static constexpr size_t kSlot_FinishNotify = 0x108 / 4; // 66
    static constexpr size_t kSlot_GetLastFrame = 0x130 / 4; // 76
    static constexpr size_t kSlot_Load       = 0x148 / 4;  // 82
    static constexpr size_t kSlot_SeekFrame  = 0x154 / 4;  // 85
    static constexpr size_t kSlot_DoUpdateTail = 0x160 / 4; // 88
    static constexpr size_t kSlot_DoUpdateBody = 0x164 / 4; // 89
    static constexpr size_t kSlot_GetFrameList = 0x168 / 4; // 90
    static constexpr size_t kSlot_SetFrame   = 0x16c / 4;  // 91
    static constexpr size_t kSlot_SetFrameIdx = 0x170 / 4; // 92
    static constexpr size_t kSlot_F0x174     = 0x174 / 4;  // 93
    static constexpr size_t kSlot_F0x184     = 0x184 / 4;  // 97
    static constexpr size_t kSlot_Jump       = 0x188 / 4;  // 98
    static constexpr size_t kSlot_F0x18c     = 0x18c / 4;  // 99
    static constexpr size_t kSlot_MarkerInfo = 0x198 / 4;  // 102
    static constexpr size_t kSlot_CurrentMarker = 0x19c / 4; // 103
    static constexpr size_t kSlot_MarkerCount = 0x1a0 / 4; // 104
    static constexpr size_t kSlot_F0x1f4     = 0x1f4 / 4;  // 125
    static constexpr size_t kSlot_F0x1f8     = 0x1f8 / 4;  // 126
    static constexpr size_t kSlot_SetSlot    = 0x204 / 4;  // 129
    static constexpr size_t kSlot_F0x20c     = 0x20c / 4;  // 131
    static constexpr size_t kSlot_F0x218     = 0x218 / 4;  // 134

    // Self-dispatch helpers (through the fixture-bound vtable):
    static ALMotionImp* MotionVT51(ALMotionImp* m) {
        return VFuncO<ALMotionImp* (*)(ALMotionImp*)>(m->vtable, kSlot_GetBody)(m);
    }
    static void MotionVT66(ALMotionImp* m) {
        VFuncO<void (*)(ALMotionImp*)>(m->vtable, kSlot_FinishNotify)(m);
    }
    static int32_t MotionVT76(ALMotionImp* m) {
        return VFuncO<int32_t (*)(ALMotionImp*)>(m->vtable, kSlot_GetLastFrame)(m);
    }
    static void MotionVT82(ALMotionImp* m, ALStreamImp* s, int32_t id,
                           const char* file, int32_t attr) {
        VFuncO<void (*)(ALMotionImp*, ALStreamImp*, int32_t, const char*, int32_t)>(
            m->vtable, kSlot_Load)(m, s, id, file, attr);
    }
    static void MotionVT85(ALMotionImp* m, int32_t* idx, const void* vt) {
        VFuncO<void (*)(ALMotionImp*, int32_t*, const void*)>(
            m->vtable, kSlot_SeekFrame)(m, idx, vt);
    }
    static void MotionVT88(ALMotionImp* m) {
        VFuncO<void (*)(ALMotionImp*)>(m->vtable, kSlot_DoUpdateTail)(m);
    }
    static void MotionVT89(ALMotionImp* m, int32_t a, uint8_t f) {
        VFuncO<void (*)(ALMotionImp*, int32_t, uint8_t)>(
            m->vtable, kSlot_DoUpdateBody)(m, a, f);
    }
    static ALMotionImp* MotionVT90(ALMotionImp* m) {
        return VFuncO<ALMotionImp* (*)(ALMotionImp*)>(m->vtable, kSlot_GetFrameList)(m);
    }
    static void MotionVT91(ALMotionImp* m, int32_t i) {
        VFuncO<void (*)(ALMotionImp*, int32_t)>(m->vtable, kSlot_SetFrame)(m, i);
    }
    static void MotionVT92(ALMotionImp* m, int32_t i) {
        VFuncO<void (*)(ALMotionImp*, int32_t)>(m->vtable, kSlot_SetFrameIdx)(m, i);
    }
    static int32_t MotionVT93(ALMotionImp* m) {
        return VFuncO<int32_t (*)(ALMotionImp*)>(m->vtable, kSlot_F0x174)(m);
    }
    static void MotionVT93_3(ALMotionImp* m, ALMotionImp* self, uint16_t v) {
        VFuncO<void (*)(ALMotionImp*, ALMotionImp*, uint16_t)>(
            m->vtable, kSlot_F0x174)(m, self, v);
    }
    static int32_t MotionVT97(ALMotionImp* m) {
        return VFuncO<int32_t (*)(ALMotionImp*)>(m->vtable, kSlot_F0x184)(m);
    }
    static int32_t MotionVT98(ALMotionImp* m, int32_t i) {
        return VFuncO<int32_t (*)(ALMotionImp*, int32_t)>(m->vtable, kSlot_Jump)(m, i);
    }
    static int32_t MotionVT99(ALMotionImp* m) {
        return VFuncO<int32_t (*)(ALMotionImp*)>(m->vtable, kSlot_F0x18c)(m);
    }
    static int32_t MotionVT102(ALMotionImp* m, int32_t i) {
        return VFuncO<int32_t (*)(ALMotionImp*, int32_t)>(m->vtable, kSlot_MarkerInfo)(m, i);
    }
    static int32_t MotionVT103(ALMotionImp* m) {
        return VFuncO<int32_t (*)(ALMotionImp*)>(m->vtable, kSlot_CurrentMarker)(m);
    }
    static int32_t MotionVT104(ALMotionImp* m) {
        return VFuncO<int32_t (*)(ALMotionImp*)>(m->vtable, kSlot_MarkerCount)(m);
    }
    static void MotionVT125(ALMotionImp* m) {
        VFuncO<void (*)(ALMotionImp*)>(m->vtable, kSlot_F0x1f4)(m);
    }
    static void MotionVT126(ALMotionImp* m) {
        VFuncO<void (*)(ALMotionImp*)>(m->vtable, kSlot_F0x1f8)(m);
    }
    static void MotionVT129(ALMotionImp* m, uint16_t v) {
        VFuncO<void (*)(ALMotionImp*, uint16_t)>(m->vtable, kSlot_SetSlot)(m, v);
    }
    static int32_t MotionVT134(ALMotionImp* m) {
        return VFuncO<int32_t (*)(ALMotionImp*)>(m->vtable, kSlot_F0x218)(m);
    }

    // ── Constructors ─────────────────────────────────────────────────────────
    // Ctor #1 @0x2708bc — ALMotionImp(ALNodeImp*).
    explicit ALMotionImp(ALNodeImp* nd) {
        ALFrameControllerImp_Ctor(this, g_motionPropBind,
                                  &kFixnum0xe0000);   // 0x2708de (fixnum @0x2708d4)
        uint8_t old = flags;                                  // 0x2708e2 (garbage)
        f3c = 0;                                              // 0x2708ee
        f3e = 0;                                              // 0x2708f4
        vtable = g_vtableALMotionImp;                         // 0x2708fa
        frameCur = 0;                                         // 0x270900
        flags = static_cast<uint8_t>((static_cast<uint8_t>((old & 0xc0) | 0x22) & 0xbf));
        framePrev = 0;                                        // 0x270908
        f44 = 0;                                              // 0x27090c
        framePos = 0;                                         // 0x270910
        framePosNew = 0;                                      // 0x270912
        f58 = nullptr;                                        // 0x270914
        frameDelta = 0x1000;                                  // 0x270916
        if (nd != nullptr)                                    // 0x270918
            ALNodeImp_AddController(nd, this);
        ALControllerImp_Sleep(this);                          // 0x270924
    }

    // Ctor #2 @0x270944 — ALMotionImp(const ALMotionImp*, ALNodeImp*).
    // The flag byte is copied bit-by-bit from src (bits 1,2,4,5,6 copied, bit 3
    // forced 1, bit 0 cleared; bit 7 keeps the pre-existing value).
    ALMotionImp(const ALMotionImp* src, ALNodeImp* nd) {
        ALControllerImp_Ctor(this, src);                      // 0x27094e (src as arg2)
        uint8_t f = static_cast<uint8_t>(flags & 0xfe);       // 0x270952-5c
        f3e = src->f3e;                                       // 0x270956
        f3c = src->f3c;                                       // 0x270958
        frameCur = src->frameCur;                             // 0x270960
        framePrev = src->framePrev;                           // 0x270964
        f44 = src->f44;                                       // 0x270968
        flags = f;                                            // 0x27096c
        f = static_cast<uint8_t>(f | ((src->flags >> 1) & 1) << 1);   // 0x270980
        f = static_cast<uint8_t>(f | ((src->flags >> 2) & 1) << 2);   // 0x2709a0
        f = static_cast<uint8_t>(f | 8);                     // 0x2709aa
        f = static_cast<uint8_t>(f | ((src->flags >> 4) & 1) << 4);   // 0x2709bc
        f = static_cast<uint8_t>(f | ((src->flags >> 5) & 1) << 5);   // 0x2709d2
        f = static_cast<uint8_t>(f | ((src->flags >> 6) & 1) << 6);   // 0x2709e4
        flags = f;
        vtable = g_vtableALMotionImp;                         // 0x270992
        frameDelta = src->frameDelta;                         // 0x2709ea
        framePos = src->framePos;                             // 0x2709ee
        framePosNew = src->framePosNew;                       // 0x2709f2
        f58 = src->f58;                                       // 0x2709f6
        if (nd != nullptr)                                    // 0x2709f8
            ALNodeImp_AddController(nd, this);
        // 0x270a0c: cbnz r0 — Sleep if src's vt[0x100/4=64] is NONZERO;
        if (VFuncO<int32_t (*)(const ALMotionImp*)>(src->vtable, 0x100 / 4)(src)
                == 0)
            return;
        ALControllerImp_Sleep(this);                          // 0x270a16
    }

    // ── Destructors ──────────────────────────────────────────────────────────
    // D1 @0x26ff78 — the non-deleting destructor (returns `this`).
    ALMotionImp* Dtor1() {
        vtable = g_vtableALMotionImp;                         // 0x26ff7c/88
        if (g_currentUpdateMotion == this)                    // 0x26ff8a-90
            g_currentUpdateMotion = nullptr;
        ALControllerImp_Sleep(this);                          // 0x26ff92
        if (f58 != nullptr)                                   // 0x26ff96-9e
            VFuncO<void (*)(ALRefObj*)>(f58->vtable, 0x10 / 4)(f58);
        if (static_cast<int16_t>(f3c) == 0) {                 // 0x26ffa0-a2 (ldrh)
            ALNodeImp* nd = node;                             // 0x26ffa4
            const ALMotionImp* cur =
                *reinterpret_cast<const ALMotionImp**>(
                    reinterpret_cast<uint8_t*>(nd) + 0x74);
            if (this == cur) {
                // 0x26ffba-ca: SetMotion(node, [0x7333b8] = DummyMotion)
                ALNodeImp_SetMotion(nd,
                    reinterpret_cast<void*>(g_dummyMotion));
            }
        }
        vtable = g_vtableMotionBase;                          // 0x26ffac-b0
        ALControllerImp_D1(this);                             // 0x26ffb2
        return this;
    }

    // D0 @0x270390 — the deleting destructor.
    void Dtor0() {
        Dtor1();
        ALMotionNewDelete(this);                              // 0x2703d0
    }

    // ── Tick @0x26ffe4 ───────────────────────────────────────────────────────
    // The frame-advance tick. Returns 1 (the motion continues) or 0 (the
    // updater was destroyed). The branch dispatch (0x27000e-22) is the
    // `flags|8` byte shifted left 30 — a condition on BIT 1 (0x02) of the
    // flags. The head advance is the 64-bit delta*UpdateAddFrame folded by
    // >>12 (smull/lsr/orr @0x26fffc-0x270020); the end comparisons are the
    // 32-bit `last << 12` (lsl #0xc) — verified against the disassembly.
    static int32_t Fold12(int32_t a, int32_t b) {   // (a*b) >> 12, 32-bit wrap
        return static_cast<int32_t>(
            (static_cast<int64_t>(a) * static_cast<int64_t>(b)) >> 12);
    }
    static int32_t Shift12(int32_t a) {             // a << 12, 32-bit wrap
        return static_cast<int32_t>(static_cast<uint32_t>(a) << 12);
    }
    int32_t Tick() {
        const int32_t delta = frameDelta;                     // 0x26ffe8
        const int32_t pos = framePos;                         // 0x26fffa
        const uint8_t f = static_cast<uint8_t>(flags | 8);    // 0x26fff6/0x270004
        ALNodeImp* nd = node;                                 // 0x270008
        flags = f;                                            // 0x27000a
        framePosNew = pos;                                    // 0x270010
        framePrev = frameCur;                                 // 0x270012 (strh)
        framePos = pos + Fold12(delta, g_updateAddFrame);     // 0x26fffc-0x270020
        if ((f & 0x02) == 0) {                                // 0x27000e-22
            // ── Path A (flag bit 1 clear) ────────────────────────────────
            if (delta <= 0) {                                 // 0x27007a
                return TickNegTail();                         // 0x27016a-72
            }
            const int32_t last = MotionVT76(this);            // 0x27007e-84
            if (framePos <= Shift12(last)) {                  // 0x270088
                return TickNegTail();                         // 0x270168-72
            }
            return TickTail();                                // 0x27008e
        }
        // ── Path B (flag bit 1 set) ──────────────────────────────────────
        if (delta <= 0) {                                     // 0x270026
            if (delta < 0)                                    // 0x27015e
                return TickWrapNeg();                         // 0x270174-b6
            return 1;                                         // 0x270162
        }
        const int32_t last = MotionVT76(this);                // 0x27002a-30
        if (framePos < Shift12(last)) {                       // 0x270038
            if (frameDelta < 0)                               // 0x27015c-60
                return TickWrapNeg();
            return 1;                                         // 0x270162
        }
        const int32_t last2 = MotionVT76(this);               // 0x27003c-44
        if (delta > Shift12(last2))                           // 0x270048
            framePos = 0;                                     // 0x270050 (itt gt)
        if (delta <= Shift12(last2)) {                        // 0x270052
            framePos = framePos - Shift12(MotionVT76(this));  // 0x2701bc-cc
        }
        // 0x270056-72 (the shared end of both branches):
        const int32_t newpos = framePosNew - Shift12(MotionVT76(this));
        framePosNew = newpos;                                 // 0x270070
        NodeVT87_3(nd, this, newpos);                         // 0x270072
        return 1;
    }

    // 0x270168-72 — Path A exit (delta<=0 or position in range): the
    // original reloads frameDelta and re-uses r2 (the new framePos).
    int32_t TickNegTail() {
        if (frameDelta >= 0) return 1;                        // 0x270168-6c
        if (framePos >= 0) return 1;                          // 0x27016e-70
        return TickTail();                                    // 0x270172
    }

    // 0x270174-b6 — Path B backward wrap (delta<0; r2 = the new framePos in
    // both entry paths).
    int32_t TickWrapNeg() {
        ALNodeImp* nd = node;
        if (framePos > 0) return 1;                           // 0x270174
        const int32_t x = MotionVT76(this);                   // 0x27017c-80
        const int32_t d = frameDelta;                         // 0x270182
        if (d > Shift12(x))
            framePos = 0;                                     // 0x27018a/8c
        else
            framePos = framePos + Shift12(MotionVT76(this));  // 0x270198-a0
        const int32_t newpos =
            framePosNew + Shift12(MotionVT76(this));          // 0x2701aa-b2
        framePosNew = newpos;
        NodeVT87_3(nd, this, newpos);                         // 0x2701b6 -> 0x27006a
        return 1;
    }

    // The Tick "finished" tail @0x27008e-0x270158 (the PostMessage + detach
    // path).
    int32_t TickTail() {
        ALNodeImp* nd = node;
        MotionVT66(this);                                     // 0x270098
        ALParamMessage* msg = static_cast<ALParamMessage*>(
            ALMotionNew(0x34, kFileALUpdaterImp, 0x1cc));     // 0x27009e-b4
        msg->handler = g_updateFramePtr;                      // 0x2700dc
        msg->updater = nd;                                    // 0x2700da
        g_msgGlobalUseCount++;                                // 0x2700d8/e6
        msg->flags = 0x80030000u;                             // 0x2700e0
        msg->w0c = 0;                                         // 0x2700ea
        msg->vtable = g_vtableParamMessage;                   // 0x2700ec
        msg->w18 = 0;                                         // 0x2700f0
        msg->w20 = 0;                                         // 0x2700f2
        msg->b26 = 0;                                         // 0x2700f4
        msg->w28 = 0;                                         // 0x2700f8
        msg->w2c = 0;                                         // 0x2700fa
        msg->w30 = 0;                                         // 0x2700fc
        ALUpdaterImp_PostMessage(nd, msg);                    // 0x2700fe
        if (frameDelta <= 0)                                  // 0x270102-06
            framePos = 0;                                     // 0x2701b8
        else
            framePos = Shift12(MotionVT76(this));             // 0x270110-14
        // 0x270116-122 (the node's 0x14 word, bit 22 cleared):
        uint32_t& f14 = *reinterpret_cast<uint32_t*>(
            reinterpret_cast<uint8_t*>(nd) + 0x14);
        f14 &= ~0x400000u;
        NodeVT87_2(nd, this);                                 // 0x270124-28
        void* x = NodeVT97(nd);                               // 0x27012a-32
        VFuncO<void (*)(void*, ALNodeImp*)>(
            *reinterpret_cast<const void* const*>(x), 0x17c / 4)(x, nd);  // 0x270134-3c
        if (static_cast<int32_t>(f14) << 8 >= 0)              // 0x27013e-42 bpl
            return 1;
        void* y = NodeVT131(nd);                              // 0x270144-4c
        if (y == nullptr)                                     // 0x27014e
            return 1;
        ALUpdaterImp_DestroySafe(nd);                         // 0x270150-52
        return 0;                                             // 0x270156-58
    }

    // ── DoUpdate @0x26fec0 ───────────────────────────────────────────────────
    void DoUpdate() {
        const uint8_t f = flags;                              // 0x26fec6
        g_currentUpdateMotion = this;                         // 0x26fed0
        if ((f & 0x18) != 0)                                  // 0x26fed2 (tst)
            MotionVT89(this, 0, f);                           // 0x26fed8-ee
        MotionVT88(this);                                     // 0x26fee2-ee (tail bx)
    }

    // ── SkipLoop @0x26fe58 ───────────────────────────────────────────────────
    int32_t SkipLoop() {
        const int32_t count = MotionVT104(this);              // 0x26fe60-64
        int32_t result = MotionVT103(this);                   // 0x26fe6c-70
        int32_t i = result + 1;                               // 0x26fe72
        while (static_cast<uint32_t>(count) >= static_cast<uint32_t>(i)) {
            const int32_t r = MotionVT102(this, i);           // 0x26fe84-8e
            if ((r & 0xfff0) == 0xff80)
                return MotionVT98(this, i);                   // 0x26fea4-8 (tail)
            i++;                                              // 0x26fe7e
        }
        return result;                                        // 0x26feaa
    }

    // ── PassLoop @0x26feb0 ───────────────────────────────────────────────────
    void PassLoop() {
        flags = static_cast<uint8_t>(flags | 4);              // 0x26feb0-bc
    }

    // ── JumpMarkerID @0x26fdf0 / JumpMarkerIndex @0x26fe24 ───────────────────
    // The argument is unused by both (verified: r1 is never read).
    int32_t JumpMarkerID(uint32_t) {
        const int32_t r = MotionVT97(this);                   // 0x26fdf4-fa
        ALMotionImp* body = MotionVT51(this);                 // 0x26fdfe-06
        MotionVT93_3(body, this, framePrev);                  // 0x26fe08-14
        framePrev = frameCur;                                 // 0x26fe16-1c (ldrh/strh)
        return r;
    }
    int32_t JumpMarkerIndex(uint32_t) {
        const int32_t r = MotionVT99(this);                   // 0x26fe2a-2e
        ALMotionImp* body = MotionVT51(this);                 // 0x26fe32-3a
        MotionVT93_3(body, this, framePrev);                  // 0x26fe3c-48
        framePrev = frameCur;                                 // 0x26fe4a-50
        return r;
    }

    // ── SeekMarkerID @0x2701f0 / SeekMarkerIndex @0x270214 ───────────────────
    // Both: if (idx != 0) return 0; this->vt[85](this, &idx, this->vtable);
    // return 1. (The third argument is the vtable pointer itself — verified.)
    int32_t SeekMarkerID(uint32_t idx) {
        if (idx != 0) return 0;                               // 0x2701f0
        int32_t v = static_cast<int32_t>(idx);
        MotionVT85(this, &v, vtable);                         // 0x2701f6-08
        return 1;                                             // 0x27020a
    }
    int32_t SeekMarkerIndex(uint32_t idx) {
        if (idx != 0) return 0;                               // 0x270214
        int32_t v = static_cast<int32_t>(idx);
        MotionVT85(this, &v, vtable);                         // 0x27021a-2c
        return 1;                                             // 0x27022e
    }

    // ── CreateIntf @0x270268 (const) ─────────────────────────────────────────
    void* CreateIntf() const {
        ALMotionInterface* ni = static_cast<ALMotionInterface*>(
            ALMotionNew(8, kFileALMotion, 0x3a8));            // 0x270282
        ni->vtable = g_vtablePropSet;                         // 0x27028c
        ni->owner = const_cast<ALMotionImp*>(this);           // 0x27028c
        ALMotionInterface* old = intf;                        // 0x270290 *(this+8)
        int32_t r = 0;
        if (old != nullptr)                                   // 0x270292
            r = VFuncO<int32_t (*)(void*)>(
                *reinterpret_cast<const void* const*>(old), 0x04 / 4)(old);
        ni->vtable = g_vtableMotionIntf;                      // 0x27029c
        intf = ni;                                            // 0x27029e
        return reinterpret_cast<void*>(r);
    }

    // ── Init @0x2704fc (static) ──────────────────────────────────────────────
    // One-shot class initialisation. The original's C++ guard variable for
    // the function-local static propbind sits at 0x731334 (the header
    // comment said 0x731340 — the verified literal @0x270720/0x270760 is
    // 0x731334); the port models it as the plain `initDone` static (same
    // one-shot semantics for the unbound port).
    static void Init() {
        if (g_motionPropBind != nullptr) return;              // 0x27050e
        static ALChildPropBind propbind{};
        static bool initDone = false;
        if (!initDone) {
            initDone = true;
            if (g_frameControllerPropBind == nullptr)         // 0x27072c
                ALFrameControllerImp_CreateMasterPropBind();  // 0x270798
            ALPropBind_Ctor(&propbind, g_frameControllerPropBind);  // 0x270730
            propbind.vtable = g_vtableChildPropBind;          // 0x27074c
            void* motionProp = ALMotionNew(0x1c, kFileALPropSetImp, 0x2c4);
            ALPropImp_Ctor(motionProp, "Motion", 0x4519c4, 0);  // 0x27076e
            *reinterpret_cast<const void**>(motionProp) =
                g_vtableChildPropImp;                         // 0x270776
            g_childPropMotion = motionProp;                   // 0x270778
            ALChildPropBind_RegisterDtor(&propbind);          // 0x270792
        }
        g_motionPropBind = &propbind;                         // 0x27053a
        void (*addProp)(void*, void*) = propbind.addProp;     // 0x27053e
        void* speedProp = ALMotionNew(0x1c, kFileALMotion, 0xc3);
        ALPropImp_Ctor(speedProp, "Speed", 0x4519d4, 0);      // 0x27055a
        *reinterpret_cast<const void**>(speedProp) = g_vtableSpeedProp;
        addProp(&propbind, speedProp);                        // 0x270566
        addProp = propbind.addProp;                           // 0x270582 (reload)
        void* blendProp = ALMotionNew(0x1c, kFileALMotion, 0xc5);
        ALPropImp_Ctor(blendProp, "BlendWeight", 0x4519f0, 0);  // 0x2705a0
        *reinterpret_cast<const void**>(blendProp) = g_vtableBlendWeightProp;
        addProp(&propbind, blendProp);                        // 0x2705c0
        // The original stores MotionHandlers = &DummyAMTData (the array base
        // is the dummy AMT handler; behaviourally: the first handler).
        g_motionHandlers[0] = &g_dummyAMTData;                // 0x2705d0
        g_motionHandlerCount = 1;                             // 0x2705d4
        // The dummy motion body (0x2c bytes):
        ALRefObj* body = static_cast<ALRefObj*>(
            ALMotionNew(0x2c, kFileALMotion, 0xd4));          // 0x2705da
        g_useMotionBodyCount = 1;                             // 0x2705de-f8
        *reinterpret_cast<uint16_t*>(reinterpret_cast<uint8_t*>(body) + 0x4) = 1;
        *reinterpret_cast<uint16_t*>(reinterpret_cast<uint8_t*>(body) + 0x6) = 0;
        body->vtable = g_vtableDummyMotionBody;               // 0x270600
        *reinterpret_cast<uint32_t*>(reinterpret_cast<uint8_t*>(body) + 0x8) = 0;
        for (uint32_t off = 0x10; off <= 0x28; off += 4)      // 0x270608-14
            *reinterpret_cast<uint32_t*>(
                reinterpret_cast<uint8_t*>(body) + off) = 0;
        *reinterpret_cast<uintptr_t*>(reinterpret_cast<uint8_t*>(body) + 0xc) =
            reinterpret_cast<uintptr_t>(kFileALMotion);     // 0x270616
        g_dummyBody = body;                                   // 0x27061a
        ALShareObjectImp_SetID(body, -1);                     // 0x27061e
        // 0x270634: the original stores the aliases in the order
        // 0x7333ac (B) then 0x7333a8 (A); both = the dummy body.
        g_dummyBodyAliasB = g_dummyBody;                      // 0x270634
        g_dummyBodyAliasA = g_dummyBody;                      // 0x270638
        // The two dummy motions (0x5c bytes each): the ctor #1 field setup
        // minus the AddController, then the vtable swap. The original's
        // intermediate/redundant vtable stores (0x451448 @0x27068a/0x2706d4)
        // coincide with the port's ctor's own store and are unobservable, so
        // only the final store to g_vtableDummyMotion (= 0x451448 + 0x238) is
        // modelled.
        ALMotionImp* dm = static_cast<ALMotionImp*>(
            ALMotionNew(0x5c, kFileALMotion, 0xd9));          // 0x27063c
        new (dm) ALMotionImp(nullptr);
        dm->vtable = g_vtableDummyMotion;                     // 0x2706a0
        g_dummyMotion = dm;
        ALMotionImp* dm2 = static_cast<ALMotionImp*>(
            ALMotionNew(0x5c, kFileALMotion, 0xdb));          // 0x2706b4
        new (dm2) ALMotionImp(nullptr);
        dm2->vtable = g_vtableDummyMotion;                    // 0x270706
        g_dummyBlendMotion = dm2;
    }

    // ── Exit @0x270880 (static) ──────────────────────────────────────────────
    // Returns the last release result (int).
    static int32_t Exit() {
        // 0x27088c-92: the original dereferences [0x733440] (DummyBody)
        // unconditionally for the release — a null global is a crash in the
        // original too. The port matches that (no null check).
        VFuncO<int32_t (*)(ALRefObj*)>(g_dummyBody->vtable, 0x10 / 4)(
            g_dummyBody);
        int32_t r = 0;
        if (g_dummyBlendMotion != nullptr)                    // 0x270898
            r = VFuncO<int32_t (*)(ALMotionImp*)>(
                g_dummyBlendMotion->vtable, 0x08 / 4)(g_dummyBlendMotion);
        if (g_dummyMotion != nullptr)                         // 0x2708ac
            r = VFuncO<int32_t (*)(ALMotionImp*)>(
                g_dummyMotion->vtable, 0x08 / 4)(g_dummyMotion);
        g_motionPropBind = nullptr;                           // 0x2708b6
        return r;
    }

    // ── AddHandler @0x270a34 (static) ────────────────────────────────────────
    static void AddHandler(ALMotionBody* body) {
        const int32_t old = g_motionHandlerCount;             // 0x270a3c
        g_motionHandlerCount = old + 1;                       // 0x270a46
        g_motionHandlers[old] = body;                         // 0x270a4a
    }

    // ── CanLoad(uint) @0x270a50 (const) ──────────────────────────────────────
    // (re-verified 2026-09 instruction-by-instruction)
    int32_t CanLoad(uint32_t classID) const {
        ALMotionImp* obj = MotionVT90(const_cast<ALMotionImp*>(this));
        if (obj != nullptr) {
            int32_t i = 0;
            for (;;) {
                // The original reloads the count (vt[0x40/4]) on every
                // iteration (0x270a78/0x270a7e) — observable in the fixture.
                const int32_t n =
                    VFuncO<int32_t (*)(ALMotionImp*)>(
                        obj->vtable, 0x40 / 4)(obj);
                if (static_cast<uint32_t>(i) >= static_cast<uint32_t>(n))
                    break;                                // 0x270a80/a82
                if (VFuncO<int32_t (*)(ALMotionImp*, int32_t)>(
                        obj->vtable, 0x44 / 4)(obj, i)
                        == static_cast<int32_t>(classID))
                    return 1;                                 // 0x270a8e
                i++;
            }
        }
        // 0x270a84: the shared find is called with (the ALShareList singleton
        // @0x731348, classID); the port's seam folds the list in.
        if (ALShareList_FindType(classID) != nullptr)         // 0x270a8c
            return 1;
        ALArchiveSearchBuffer buf;
        ALArchiveSearchBuffer_Ctor(&buf);                     // 0x270aa0 (0x2d5574)
        const int32_t attr = static_cast<int32_t>(classID) | 0x41000000;
        ALStreamImp* stream = ALArchiveImp_FindFirst(&buf, attr);  // 0x270aaa
        int32_t result = 0;
        while (stream != nullptr) {
            if (StreamVT30(stream) == 0) StreamVT28(stream);  // 0x270acc
            if ((stream->flags & 0x20) != 0 && (stream->flags & 0x08) == 0)
                ALStreamImp_Decode(stream);                   // 0x270ad8 (0x268ee8)
            // 0x270ae0: the VT15/VT25 argument is the stream's parentArchive
            // ([stream+0x24]) — NOT a length computation.
            const int32_t parent = stream->parentArchive;
            // The handler walk (0x270ada-0x270af2) reads the element base
            // through the literal @0x270b70 (MotionHandlers[]) and the count
            // through [0x732438+0xfbc] (MotionHandlerCount). It reloads the
            // count on every iteration and exits on `count <= i` (bls after
            // cmp count, i) — so the body runs for i = 0..count-1 (count
            // iterations; the one-past handler is never read).
            int32_t i = 0;
            for (;;) {
                const int32_t count = g_motionHandlerCount;   // 0x270ada/aea
                if (count != 0) {                             // 0x270ae6
                    ALMotionBody* h = g_motionHandlers[i];    // 0x270af4
                    result = BodyVT15(h, parent);             // 0x270afe
                    if (result != 0                           // 0x270b02
                            && BodyVT25(h, parent,
                                        static_cast<int32_t>(classID))
                                   != -1) {                   // 0x270b16
                        StreamVT4(stream);                    // 0x270b20
                        ALArchiveSearchBuffer_Dtor(&buf);     // 0x270b24
                        return result;                        // 0x270b28 (r11 = VT15)
                    }
                }
                i++;
                if (static_cast<uint32_t>(count) <= static_cast<uint32_t>(i))
                    break;                                    // 0x270af2
            }
            StreamVT4(stream);                                // 0x270b32
            stream = ALArchiveImp_FindNext(&buf, attr);       // 0x270b3a
        }
        ALArchiveSearchBuffer_Dtor(&buf);                     // 0x270b4c → b22
        return 0;                                             // 0x270b48
    }

    // ── CanLoad(name) @0x270bb0 (const) ──────────────────────────────────────
    // The original signature takes ALStringImp (implicit const char* decay);
    // the port models the decayed parameter. (re-verified 2026-09)
    int32_t CanLoad(const char* name) const {
        if (ALShareList_FindName(name) != nullptr)            // 0x270bbc (0x226608)
            return 1;
        // 0x270bd0: the ext-list arg is the literal @0x270c58 = 0x733448
        // (MotionExtList); the port folds it into g_motionExtList.
        ALStreamImp* stream =
            ALStreamImp_CreateTry(name, g_motionExtList, 2, -1);  // 0x268164
        if (stream == nullptr) return 0;                      // 0x270bda
        if (StreamVT30(stream) == 0) StreamVT28(stream);      // 0x270bdc/c46
        if ((stream->flags & 0x20) != 0 && (stream->flags & 0x08) == 0)
            ALStreamImp_Decode(stream);                       // 0x270bf2 (0x268ee8)
        // The shared walk (0x270c04-0x270c42): every MotionHandlers[] element
        // (base 0x7333f8), VT15(elem, parentArchive); a nonzero result
        // returns that result (not 1). The walk reloads the count on every
        // iteration and exits on `count <= i` (bls after cmp count, i) — the
        // body runs for i = 0..count-1 (count iterations; the one-past
        // handler is never read).
        int32_t result = 0;
        int32_t i = 0;
        for (;;) {
            const int32_t count = g_motionHandlerCount;       // 0x270c04/c10
            if (count != 0) {                                 // 0x270c0c
                ALMotionBody* h = g_motionHandlers[i];        // 0x270c18
                result = BodyVT15(h, stream->parentArchive);  // 0x270c24
                if (result != 0) {                            // 0x270c28
                    StreamVT4(stream);                        // 0x270c34
                    return result;                            // 0x270bc2
                }
            }
            i++;                                              // 0x270c1e
            if (static_cast<uint32_t>(count) <= static_cast<uint32_t>(i))
                break;                                        // 0x270c16
        }
        StreamVT4(stream);                                    // 0x270c42
        return 0;                                             // 0x270c3e → 0x270bc2
    }

    // ── CanChange(uint) @0x270b74 (const) ────────────────────────────────────
    int32_t CanChange(uint32_t classID) const {
        ALMotionImp* obj = MotionVT90(const_cast<ALMotionImp*>(this));
        if (obj != nullptr) {
            int32_t i = 0;
            for (;;) {
                // The original reloads the count (vt[0x40/4]) on every
                // iteration (0x270b92/0x270b98).
                const int32_t n =
                    VFuncO<int32_t (*)(ALMotionImp*)>(
                        obj->vtable, 0x40 / 4)(obj);
                if (static_cast<uint32_t>(i) >= static_cast<uint32_t>(n))
                    break;                                // 0x270b9a/ba4
                if (VFuncO<int32_t (*)(ALMotionImp*, int32_t)>(
                        obj->vtable, 0x44 / 4)(obj, i)
                        == static_cast<int32_t>(classID))
                    return 1;                                 // 0x270baa
                i++;
            }
        }
        return 0;                                             // 0x270ba8
    }

    // ── CanChange(name) @0x270c5c (const) ────────────────────────────────────
    // A one-line stub (movs r0,#0; bx lr).
    int32_t CanChange(const char*) const {
        return 0;                                             // 0x270c5e
    }

    // ── CreateTry(node, parent, classID, flag) @0x270c60 (static) ────────────
    static ALMotionImp* CreateTry(ALNodeImp* node, ALMotionImp* parent,
                                  uint32_t classID, int32_t flag) {
        ALMotionImp* obj = MotionVT90(parent);                // 0x270c78
        if (obj != nullptr) {
            int32_t i = 0;
            for (;; i++) {
                if (static_cast<uint32_t>(i) >=
                        static_cast<uint32_t>(
                            VFuncO<int32_t (*)(ALMotionImp*)>(
                                obj->vtable, 0x40 / 4)(obj)))
                    break;
                if (VFuncO<int32_t (*)(ALMotionImp*, int32_t)>(
                        obj->vtable, 0x44 / 4)(obj, i)
                        == static_cast<int32_t>(classID)) {
                    if (flag == -1)                           // 0x270d1a-1e
                        return parent;
                    // Slot 0x154 is 2-arg: the r2 = flag+1 at 0x270d18 is the
                    // beq's adds, not an argument (the shared path 0x270cb6
                    // calls the same slot with r2 unset).
                    NodeVT85_2(node, parent);                 // 0x270d2e
                    MotionVT91(parent, i);                    // 0x270d3c
                    NodeVT86(node, parent);                   // 0x270d4a
                    return parent;                            // 0x270d50
                }
            }
        }
        ALShareList* sl =
            static_cast<ALShareList*>(ALShareList_FindType(classID));  // 0x270ca0
        if (sl != nullptr) {
            // The reuse path @0x270caa-0x270d12:
            NodeVT85_2(node, parent);                         // 0x270cb6
            MotionVT125(parent);                              // 0x270cc2
            ALMotionImp* m = ShareVT14(sl, node);             // 0x270ccc
            MotionVT129(m, parent->f3c);                      // 0x270cda
            MotionVT126(m);                                   // 0x270ce4
            if (flag != -1) {                                 // 0x270cea
                const int32_t x = ShareVT26(sl);              // 0x270cf8
                MotionVT91(m, x);                             // 0x270cfe
            }
            NodeVT86(node, m);                                // 0x270d0c
            return m;                                         // 0x270d12
        }
        // The archive-create path @0x270d54-0x270e9e (re-verified 2026-09):
        ALArchiveSearchBuffer buf;
        ALArchiveSearchBuffer_Ctor(&buf);                     // 0x270d5c
        const int32_t attr = static_cast<int32_t>(classID) | 0x41000000;  // 0x270d54-5a
        ALStreamImp* stream = ALArchiveImp_FindFirst(&buf, attr);          // 0x270d66
        while (stream != nullptr) {
            if (StreamVT30(stream) == 0) StreamVT28(stream);  // 0x270d86
            if ((stream->flags & 0x20) != 0 && (stream->flags & 0x08) == 0)
                ALStreamImp_Decode(stream);                   // 0x270eb0 (0x268ee8)
            // 0x270daa: the VT15/VT25 argument is the stream's parentArchive
            // ([stream+0x24]).
            const int32_t target = stream->parentArchive;
            ALMotionImp* foundM = nullptr;
            int32_t i = 0;
            for (;;) {
                const int32_t count = g_motionHandlerCount;   // 0x270d9e/dba
                if (count != 0) {
                    ALMotionBody* h = g_motionHandlers[i];    // 0x270dc4
                    if (BodyVT15(h, target) != 0) {           // 0x270dd2
                        const int32_t r =
                            BodyVT25(h, target, static_cast<int32_t>(classID));
                        if (r != -1) {                        // 0x270de8
                            // 0x270dea-0x270e7e:
                            NodeVT85_2(node, parent);         // 0x270e02 (2-arg;
                                                               // r2 = flag is the cmp's ldr)
                            ALMotionBody* h2 = g_motionHandlers[i];  // 0x270e04-0a
                            const int32_t a = BodyVT22(h2);   // 0x270e12
                            const int32_t b = MotionVT93(parent); // 0x270e20
                            ALMotionImp* m;
                            if (a != b) {                     // 0x270e24 (ne)
                                m = BodyVT13(h2, node);       // 0x270e34
                                MotionVT129(m, parent->f3c);  // 0x270e42
                            } else {
                                const int32_t c = MotionVT134(parent);  // 0x270ec0
                                if (c != 0) {                 // 0x270ec4
                                    m = BodyVT13(h2, node);   // 0x270e34
                                    MotionVT129(m, parent->f3c); // 0x270e42
                                } else {
                                    if (parent->f58 != nullptr)   // 0x270ec6-ea
                                        VFuncO<void (*)(ALRefObj*)>(
                                            parent->f58->vtable, 0x10 / 4)(
                                            parent->f58);
                                    m = parent;                 // 0x270ed2
                                }
                            }
                            const int32_t attr5 = (flag == -1) ? -1 : r;  // 0x270dfc
                            MotionVT82(m, stream, static_cast<int32_t>(classID),
                                       kFileALMotion, attr5);  // 0x270e5c
                            StreamVT4(stream);                  // 0x270e66
                            NodeVT86(node, m);                  // 0x270e74
                            foundM = m;                         // 0x270e76
                            break;
                        }
                    }
                }
                i++;
                if (static_cast<uint32_t>(count) <= static_cast<uint32_t>(i))
                    break;                                      // 0x270dc2
            }
            if (foundM != nullptr) {
                ALArchiveSearchBuffer_Dtor(&buf);               // 0x270e78
                return foundM;                                  // 0x270e7e
            }
            StreamVT4(stream);                                  // 0x270e88
            stream = ALArchiveImp_FindNext(&buf, attr);         // 0x270e90
        }
        ALArchiveSearchBuffer_Dtor(&buf);                       // 0x270ea0 → e78
        return nullptr;                                         // 0x270e9e
    }

    // ── CreateTry(node, parent, name, flag) @0x270ee4 (static) ───────────────
    // The original signature takes ALStringImp (implicit const char* decay).
    static ALMotionImp* CreateTry(ALNodeImp* node, ALMotionImp* parent,
                                  const char* name, int32_t flag) {
        ALMotionImp* obj = MotionVT90(parent);                // 0x270efc
        if (obj != nullptr) {
            int32_t i = 0;
            for (;; i++) {
                if (static_cast<uint32_t>(i) >=
                        static_cast<uint32_t>(
                            VFuncO<int32_t (*)(ALMotionImp*)>(
                                obj->vtable, 0x40 / 4)(obj)))
                    break;
                if (std::strcmp(
                        VFuncO<const char* (*)(ALMotionImp*, int32_t)>(
                            obj->vtable, 0x48 / 4)(obj, i),
                        name) == 0) {                         // 0x270f0c
                    if (flag == -1)                           // 0x270f9c
                        return parent;
                    NodeVT85_2(node, parent);                 // 0x270fae
                    MotionVT91(parent, i);                    // 0x270fbc
                    NodeVT86(node, parent);                   // 0x270fca
                    return parent;                            // 0x270fd0
                }
            }
        }
        ALShareList* sl =
            static_cast<ALShareList*>(ALShareList_FindName(name));  // 0x270f2a
        if (sl != nullptr) {
            // 0x270f40-0x270f90:
            NodeVT85_2(node, parent);
            MotionVT125(parent);
            ALMotionImp* m = ShareVT14(sl, node);
            MotionVT129(m, parent->f3c);
            MotionVT126(m);
            if (flag != -1) MotionVT91(m, flag);              // 0x270f80 (raw flag)
            NodeVT86(node, m);                                // 0x270f8e
            return m;
        }
        ALStreamImp* stream =
            ALStreamImp_CreateTry(name, g_motionExtList, 2, -1);  // 0x270fde
        if (stream == nullptr) return nullptr;                // 0x270f94
        if (StreamVT30(stream) == 0) StreamVT28(stream);      // 0x270ff0
        if ((stream->flags & 0x20) != 0 && (stream->flags & 0x08) == 0)
            ALStreamImp_Decode(stream);                       // 0x270ffc
        // 0x271014: the VT15 argument is the stream's parentArchive
        // ([stream+0x24]).
        const int32_t target = stream->parentArchive;
        int32_t i = 0;
        for (;;) {
            const int32_t count = g_motionHandlerCount;       // 0x271016/1e
            if (count != 0) {
                ALMotionBody* h = g_motionHandlers[i];        // 0x271028
                if (BodyVT15(h, target) != 0) {               // 0x271036
                    NodeVT85_2(node, parent);                 // 0x271046
                    ALMotionBody* h2 = g_motionHandlers[i];
                    const int32_t a = BodyVT22(h2);           // 0x271052
                    const int32_t b = MotionVT93(parent);     // 0x271060
                    ALMotionImp* m;
                    if (a != b) {
                        m = BodyVT13(h2, node);               // 0x271072
                        MotionVT129(m, parent->f3c);          // 0x271080
                    } else {
                        const int32_t c = MotionVT134(parent);    // 0x2710c6
                        if (c != 0) {
                            m = BodyVT13(h2, node);
                            MotionVT129(m, parent->f3c);
                        } else {
                            if (parent->f58 != nullptr)
                                VFuncO<void (*)(ALRefObj*)>(
                                    parent->f58->vtable, 0x10 / 4)(parent->f58);
                            m = parent;
                        }
                    }
                    MotionVT82(m, stream, 0, name, flag);     // 0x271094
                    StreamVT4(stream);                        // 0x27109e
                    NodeVT86(node, m);                        // 0x2710a0
                    return m;                                 // 0x270f90
                }
            }
            i++;
            if (static_cast<uint32_t>(count) <= static_cast<uint32_t>(i))
                break; // 0x271026
        }
        StreamVT4(stream);
        return nullptr;
    }

    // ── CreateTry(node, parent, stream, flag) @0x2710e8 (static) ─────────────
    static ALMotionImp* CreateTry(ALNodeImp* node, ALMotionImp* parent,
                                  ALStreamImp* stream, int32_t flag) {
        if (StreamVT30(stream) == 0) StreamVT28(stream);      // 0x271100
        if ((stream->flags & 0x20) != 0 && (stream->flags & 0x08) == 0)
            ALStreamImp_Decode(stream);                       // 0x27110a
        // 0x271128: target = the stream's parentArchive ([stream+0x24])
        // plus its length (VT22).
        const int32_t target = stream->parentArchive + StreamVT22(stream);
        int32_t i = 0;
        for (;;) {
            const int32_t count = g_motionHandlerCount;       // 0x271124/2e
            if (count != 0) {
                ALMotionBody* h = g_motionHandlers[i];        // 0x271138
                if (BodyVT15(h, target) != 0) {               // 0x271146
                    int32_t r6 = flag;
                    if (flag != 0) {                          // 0x27114e
                        const int32_t r = BodyVT25(h, target, flag);  // 0x271160
                        if (r == -1)
                            return 0;                         // 0x271166
                        r6 = r;
                    }
                NodeVT85_2(node, parent);                     // 0x271174
                ALMotionBody* h2 = g_motionHandlers[i];
                const int32_t a = BodyVT22(h2);               // 0x271182
                const int32_t b = MotionVT93(parent);         // 0x271190
                ALMotionImp* m;
                if (a != b) {
                    m = BodyVT13(h2, node);                   // 0x2711a2
                    MotionVT129(m, parent->f3c);              // 0x2711b0
                } else {
                    const int32_t c = MotionVT134(parent);    // 0x271208
                    if (c != 0) {
                        m = BodyVT13(h2, node);
                        MotionVT129(m, parent->f3c);
                    } else {
                        if (parent->f58 != nullptr)
                            VFuncO<void (*)(ALRefObj*)>(
                                parent->f58->vtable, 0x10 / 4)(parent->f58);
                        m = parent;
                    }
                }
                MotionVT82(m, stream, flag, kFileALMotion, r6);  // 0x2711c8
                NodeVT86(node, m);                            // 0x2711d6
                return m;                                     // 0x2711dc
                }
            }
            i++;
            if (static_cast<uint32_t>(count) <= static_cast<uint32_t>(i))
                break; // 0x271136
        }
        return 0;                                             // 0x2711e4
    }

    // ── ChangeTry(self, node, classID) @0x271224 (static) ────────────────────
    static int32_t ChangeTry(ALMotionImp* self, ALNodeImp* node,
                             uint32_t classID) {
        ALMotionImp* obj = MotionVT90(self);                  // 0x271230-34
        if (obj == nullptr) return 0;                         // 0x271236
        const int32_t count =
            VFuncO<int32_t (*)(ALMotionImp*)>(obj->vtable, 0x40 / 4)(obj);
        if (count == 0) return 0;                             // 0x271242
        int32_t i = 0;
        for (;;) {
            if (VFuncO<int32_t (*)(ALMotionImp*, int32_t)>(
                    obj->vtable, 0x44 / 4)(obj, i)
                    == static_cast<int32_t>(classID)) {       // 0x271256-5a
                NodeVT85_2(node, self);                       // 0x271268
                MotionVT92(self, i);                          // 0x271276
                NodeVT86(node, self);                         // 0x271284
                return 1;                                     // 0x271286
            }
            i++;
            if (i == count) return 0;                         // 0x27124a-4c
        }
    }
};

}}}  // namespace dgf::gfx::al
