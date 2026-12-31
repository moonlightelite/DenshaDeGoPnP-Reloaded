// src/graphics/al_font_imp.h - ALFontImp (the AL framework font
// implementation: the glyph/character cache + the font metrics), the 64-bit
// re-implementation of the original's class (Ghidra program `dgf`, ARM/little/
// 32, image base 0x8000).
//
// The original is a 32-bit ARM binary. The class is re-implemented 64-bit; the
// 32-bit field offsets are kept in comments. The BEHAVIOUR (the vtable + the
// method bodies + the arguments) is what is preserved byte-exactly. Every
// method below was decoded from the disassembly (ground truth), cross-checked
// against the decompiler for the vtable-method param mapping.
//
// -- Namespacing -------------------------------------------------------------
// All types live in dgf::gfx::al, matching the other AL framework ports
// (al_node.h's ALNode / ALNodeImp, al_texture.h's ALTextureImp, ...).
//
// -- UNBOUND in the live host ------------------------------------------------
// The class is byte-exact but NOT wired into the live render: the engine seams
// it calls (allocation, the base refcount/share methods, the ShareList, the
// updater, the texture direct-calls, the system class registration) are
// declared here and defined by the host or the byte-exact test
// (tests/al_font_imp_test.cpp). main.cpp does not include this header.
//
// -- Vtable model (matching the al_node.h / dal_model.h convention) ----------
// The original's primary vtable is @0x454c30 (set in the ctors); the second
// vtable at 32-bit +0x1c is the ALRefObjectBaseImp/ALArrayBaseImp subobject
// (0x404350). The in-scope slots (verified against the ctor's vtable stores +
// each method body), as byte-offset/4:
//   [0]  0x00  CreateIntf()      @0x29e97c   (const)
//   [1]  0x04  ~ALFontImp (D1)   @0x29eed0
//   [2]  0x08  ~ALFontImp (D0)   @0x29efe8   (deleting)
//   [3]  0x0c  AddRef()          @0x29e7d8   (const)
//   [4]  0x10  Release()         @0x29e944   (const)
//   [7]  0x1c  GetSystemClassID()@0x2a2591   (const)   [out of scope]
//   [11] 0x2c  SetID(uint)       @0x29ea3c
//   [12] 0x30  SetName(name)     @0x29ea1c
//   [13] 0x34  MakeFromOutline   @0x2a1de4   [out of scope]
//   [14] 0x38  GetTexture() const@0x2a1de8   [out of scope]  (called by
//            GetBounds/GetWidth - supplied by the host/test fixture vtable)
//   [15] 0x3c  MakeChar() const  @0x2a1df4   [out of scope]  (called by
//            PreloadLetter16; a stub in this build, returns 0)
//   [16] 0x40  FreeChar(uint)    @0x29e7e0
//   [20] 0x50  GetWidth() const  @0x2a1e14   [out of scope]  (the no-arg
//            fallback called by GetWidth(uint))
//   [21] 0x54  GetWidth(uint)    @0x29ec24   (const)
//   [23] 0x5c  AddRefChar(uint)  @0x29e81c
//   [24] 0x60  GetBounds(out,id) @0x29e9f4   (const)
//   [28] 0x70  UseFilter(bool)   @0x29e82c
//   [29] 0x74  GetParent() const @0x2a1e38   [out of scope]  (a stub, returns
//            this; called by IsUsable)
//   [32] 0x80  0x2a1e45                      [out of scope]
//
//   The Itanium ABI emits D1/D0 as slots 0/1 then the virtuals in declaration
//   order; the original's primary base has many virtuals in the gaps, so the
//   in-scope slots are NOT a contiguous C++ vtable. The port therefore models
//   the vtable as the raw pointer member `vtable` + these slot constants, and
//   every self-virtual call goes through VFuncO(vtable, slot) exactly as the
//   original dispatches (the host/test binds a recording-fixture vtable).
//
//   Static methods (mangled _ZN9ALFontImp…E… — no this):
//     Init                   @0x29f1e0 (ALFontManager*)  one-shot class factory
//     Exit                   @0x29ecbc                   one-shot class teardown
//     Create                 @0x29f97c                   Manager->vt[0x10] tail
//     CreateOutline          @0x29f990 (name,id,bool,..)
//     GetStaticSystemClassID @0x29f568
//     Entry                  @0x29f58c (ALFontManager*)  ALSystemImp::AddClass
//     SetDefault             @0x29fcc0 (ALFontImp*)
//     PreloadUpdateFunc      @0x29e9d0 (ALUpdater*)      the preload callback
//
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "object_exec.h"   // the shared VFuncO (dgf::gfx)
#include "al_node.h"       // al::ALNodeImp
#include "al_texture.h"    // al::ALTextureImp

namespace dgf {
namespace gfx {
namespace al {

class ALFontImp;  // forward (ALFontChildImp::parent)

// ALFontChar — one 8-byte glyph-cache slot (the this+0x4c array element; the
// free list is a doubly-linked index chain over these). 32-bit layout:
//   +0x00  half  magic    (init 0xffff by InitFontChar; the ref-count paths
//            leave it untouched - its meaning is owned by the out-of-scope
//            glyph-data methods)
//   +0x02  half  refCount (0 = free, >0 = in use)
//   +0x04  half  next     (free-list next INDEX; 0xffff/-1 = end of list)
//   +0x06  half  prev     (free-list prev INDEX; 0xffff/-1 = head of list)
struct ALFontChar {
    uint16_t magic;    // @0x00
    uint16_t refCount; // @0x02
    uint16_t next;     // @0x04 (index, -1 end)
    uint16_t prev;     // @0x06 (index, -1 start)
};

// ALFontChildImp — a child font (vtable @0x454d50). The parent font's Release
// walks the child list and invokes the child's complete destructor (vtable[2],
// @0x29f075). 32-bit layout: parent@+0x88, next@+0x8c (the ctor @0x2a02b8
// appends itself to parent+0x70 via next).
struct ALFontChildImp {
    const void*      vtable;  // @0x00
    uint8_t          _pad[0x88];
    ALFontImp*       parent;  // @0x88
    ALFontChildImp*  next;    // @0x8c
};

// ALUpdaterImp — the updater object (this+0x6c). The font's methods touch it
// through the vtable (SetScene slot 61, SetUserData slot 16) and the direct
// engine calls (Destroy / ReleaseSafe / the ctor / SetUpdateFunc /
// SetUpdatePrio - all seams).
struct ALUpdaterImp {
    const void* vtable;   // @0x00 (SetScene 61, SetUserData 16)
};

// ALImageImp — the font image (this+0x3c). Only its vtable[3] AddRef is used
// (copy ctor).
struct ALImageImp {
    const void* vtable;   // @0x00 (AddRef at slot 3)
};

// ALFontCodeConv — the code conversion object (this+0x40). Only its vtable[3]
// AddRef is used (copy ctor).
struct ALFontCodeConv {
    const void* vtable;   // @0x00 (AddRef at slot 3)
};

// IconEntry — one 16-byte entry of the this+0x1c icon/updater array (the
// embedded ALArrayBaseImp subobject's elements). The same 16 bytes are read as
// an ICON rect (AddReleaseIcon) or a preloader UPDATER slot (the copy ctor /
// PreloadLetter16). 32-bit layout:
//   +0x00  short  x    (icon) / half0 (updater)
//   +0x02  short  y    (icon) / half1
//   +0x04  short  x2   (icon) / half2
//   +0x06  short  y2   (icon) / half3
//   +0x08  node*  node (icon) / ptr   (updater)
//   +0x0c  ushort type (icon) / key   (updater dedup key)
//   +0x0e  byte   flag
//   +0x0f  byte   (pad)
struct IconEntry {
    uint16_t   h0;      // @0x00
    uint16_t   h1;      // @0x02
    uint16_t   h2;      // @0x04
    uint16_t   h3;      // @0x06
    ALNodeImp* node;    // @0x08 (icon node / updater ptr)
    uint16_t   type;    // @0x0c (icon type / updater key)
    uint8_t    flag;    // @0x0e
    uint8_t    _pad;    // @0x0f
};

// ALXYWHUM — the GetBounds out-struct: 4 halfwords {x,y,w,h}.
struct ALXYWHUM {
    uint16_t x; // @0x00
    uint16_t y; // @0x02
    uint16_t w; // @0x04
    uint16_t h; // @0x06
};

// ALPointUM — an unsigned short point (the AddReleaseIcon rect corners).
struct ALPointUM {
    uint16_t x; // @0x00
    uint16_t y; // @0x02
};

// ── Process globals (the original's statics; the host/test populates them) ──
// _Default font (0x735a10), the use-count (0x735a14), the ShareList object
// (0x735a18), the font Manager (0x737a88), the DummyFontImp (0x737a8c) + its
// two mirror pointers (0x737a78/0x737a7c), the SystemClassID (0x737a90), the
// "ALFont" interface-name string (0x61e5f4+8 = 0x4550e8), the ALFont interface
// vtable (0x454a90, stored by CreateIntf), and the SystemScene (0x72f858).
inline ALFontImp*  g_fontDefault       = nullptr;  // 0x735a10
inline uint32_t    g_fontUseCount      = 0;        // 0x735a14
inline void*       g_fontShareList     = nullptr;  // 0x735a18
inline void*       g_fontManager       = nullptr;  // 0x737a88
inline ALFontImp*  g_fontDummy         = nullptr;  // 0x737a8c
inline void*       g_fontDummyMirrorA  = nullptr;  // 0x737a78
inline void*       g_fontDummyMirrorB  = nullptr;  // 0x737a7c
inline uint32_t    g_fontSystemClassID = 0;        // 0x737a90
inline const char* g_fontIfaceName     = "ALFont"; // 0x4550e8 (via 0x61e5f4+8)
inline const void* g_fontIntfVtable    = nullptr;  // 0x454a90 (CreateIntf)
inline void*       g_systemScene       = nullptr;  // 0x72f858 ALSceneImp::_SystemScene

// ── Engine seams (declared here; defined in the host or the byte-exact test) ─
// The original's allocation (the debug operator new / new[] carrying the
// ALFont.cpp file/line diagnostics — the size is the only behaviour that
// matters to the port):
inline void* (*s_fontAlloc)(size_t)        = nullptr; // operator new   @0x2b3938
inline void* (*s_fontAllocArray)(size_t)   = nullptr; // operator new[] @0x2b396c
inline void  (*s_fontFree)(void*)          = nullptr; // operator delete  @0x2b370c
inline void  (*s_fontFreeArray)(void*)     = nullptr; // operator delete[]@0x2b36ec
// The base refcount / share methods (direct, non-virtual in the original):
inline void (*s_refBaseRelease)(const ALFontImp*)    = nullptr; // @0x225658
inline void (*s_refBaseDtor)(ALFontImp*)              = nullptr; // @0x225608 (base dtor)
inline void (*s_shareSetName)(ALFontImp*, const char*) = nullptr; // @0x225b24
inline void (*s_shareSetID)(ALFontImp*, uint32_t)     = nullptr; // @0x225938
// The ShareList:
inline void  (*s_shareListAdd)(void* list, ALFontImp*)    = nullptr; // @0x226354
inline void* (*s_shareListFind)(void* list, const ALFontImp*) = nullptr; // @0x226608
inline void  (*s_shareListRemove)(void* list, ALFontImp*) = nullptr; // @0x226188
// The updater (this+0x6c) direct calls:
inline void (*s_updaterDestroy)(ALUpdaterImp*)      = nullptr; // @0x24a374
inline void (*s_updaterReleaseSafe)(ALUpdaterImp*)  = nullptr; // @0x24bee8
inline void (*s_updaterConstruct)(ALUpdaterImp*)    = nullptr; // @0x24a138
inline void (*s_updaterSetUpdateFunc)(ALUpdaterImp*, void*) = nullptr; // @0x24b9b0
inline void (*s_updaterSetUpdatePrio)(ALUpdaterImp*, int32_t) = nullptr; // @0x24c01c
// The embedded ALArrayBaseImp subobject (this+0x1c):
inline void* (*s_arrayBaseAdd)(void* arrObj) = nullptr; // ALArrayBaseImp::Add @0x246028
inline void  (*s_arrayBaseDtor)(void* arrObj) = nullptr; // ALArrayBaseImp dtor @0x225570
// The stream / system statics:
inline void*    (*s_streamCreateTry)(const ALFontImp*, uint32_t) = nullptr; // @0x267fb0
inline uint32_t (*s_sysGetClassID)(const char*)             = nullptr; // @0x226ec8
inline void     (*s_sysAddClass)(uint32_t, void*, void*, void*, uint32_t, uint32_t, uint32_t, uint32_t) = nullptr; // @0x226f0c
inline void     (*s_archiveAddPrepare)(void*)               = nullptr; // @0x2d54d0
inline void     (*s_scriptAddEntry)(uint32_t, void*, const char*, uint32_t, uint32_t) = nullptr; // @0x375bd8
inline uint32_t (*s_streamGetClassID)()                     = nullptr; // @0x267ed8
inline uint32_t (*s_texGetClassID)()                        = nullptr; // @0x29976c
// The texture direct (non-virtual) calls:
inline void (*s_texGetBounds)(ALTextureImp*, uint32_t, uint32_t, ALXYWHUM*) = nullptr; // @0x29a5cc
inline void (*s_texSetBoundsCopy)(ALTextureImp*, uint32_t, const ALXYWHUM*) = nullptr; // @0x29a320
inline int  (*s_texIsUsable)(ALTextureImp*)                     = nullptr; // @0x29a1b4
// The 16-bit unsigned divide (__aeabi_uidiv @0x17bd40) for MakeFixBounds.
inline uint32_t (*s_udiv)(uint32_t, uint32_t) = nullptr;

// ALFontImp — the font implementation (the glyph cache + the font metrics).
class ALFontImp {
public:
    // ── The 64-bit layout (32-bit offsets in the comments) ──────────────────
    const void*      vtable;     // @0x00 — the primary vtable (0x454c30 in the
                                 //        original; the host/test binds the fixture)
    const void*      baseVtable; // @0x1c — the ALRefObjectBaseImp/ALArrayBaseImp
                                 //        subobject vtable (0x404350)
    mutable uint16_t refCount;   // @0x04 — the 16-bit refcount (AddRef is a const
                                 //        virtual that bumps it; mutable)
    uint16_t         _f06;       // @0x06 (init 0)
    uint32_t         _f08;       // @0x08 (init 0)
    const char*      name;       // @0x0c — the name string (init "" @0x48a858)
    uint32_t         shareFlag;  // @0x10 — the ShareList registration flag (0 = not registered)
    uint32_t         _f14;       // @0x14 (init 0)
    uint32_t         _f18;       // @0x18 (init 0)
    uint16_t         arrCountHi; // @0x20 (init 1)
    uint16_t         _f22;       // @0x22 (init 0)
    IconEntry*       iconArray;  // @0x24 — the icon/updater entry array base
    uint32_t         iconStride; // @0x28 — the entry stride (init 0x10)
    uint32_t         iconCount;  // @0x2c — the entry count
    uint32_t         _f30;       // @0x30 (init 0)
    ALTextureImp*    texA;       // @0x34 — the main texture
    ALTextureImp*    texB;       // @0x38 — the second texture (nullable)
    ALImageImp*      image;      // @0x3c — the font image
    ALFontCodeConv*  codeconv;   // @0x40 — the code conversion
    mutable void*    intf;       // @0x44 — the ALFont interface pointer (CreateIntf
                                 //        is a const virtual that stores it; mutable)
    uint32_t         texSlotSel; // @0x48 — the A/B texture selector (GetTexture)
    ALFontChar*      charTable;  // @0x4c — the glyph-cache slot array base (n*8)
    void*            glyphTable; // @0x50 — the 1024-byte glyph/hash table (InitHash)
    uint32_t         _cell32;    // @0x54 — the cell block (the low half = the cell
                                 //        width; GetHalfSpaceWidth = (low half)>>1)
    uint32_t         _f58;       // @0x58 (uninit by the ctors)
    uint32_t         cellCount;  // @0x5c — the cell count (MakeFixBounds; uninit by the ctors)
    uint8_t          filterFlag; // @0x60 — the filter-enabled flag (UseFilter)
    uint8_t          _f61;       // @0x61
    uint8_t          _f62;       // @0x62
    uint32_t         _f64;       // @0x64
    uint8_t          _f66[2];    // @0x66 (never written by any ctor)
    uint16_t         _f68;       // @0x68
    uint16_t         _f6a;       // @0x6a
    ALUpdaterImp*    updater;    // @0x6c — the preloader updater object
    ALFontChildImp*  childHead;  // @0x70 — the child-font list head
    ALFontChar*      freeHead;   // @0x74 — the free-list head (set by InitFontChar)
    ALFontChar*      freeTail;   // @0x78 — the free-list tail (set by InitFontChar)
    uint32_t         _f7c;       // @0x7c
    uint32_t         _f80;       // @0x80
    uint32_t         _f84;       // @0x84 (the copy ctor copies it from src)

    // ── The vtable slot constants (byte-offset/4) ────────────────────────────
    static constexpr size_t kSlot_CreateIntf      = 0x00 / 4; // 0
    static constexpr size_t kSlot_D1              = 0x04 / 4; // 1
    static constexpr size_t kSlot_D0              = 0x08 / 4; // 2
    static constexpr size_t kSlot_AddRef          = 0x0c / 4; // 3
    static constexpr size_t kSlot_Release         = 0x10 / 4; // 4
    static constexpr size_t kSlot_SetID           = 0x2c / 4; // 11
    static constexpr size_t kSlot_SetName         = 0x30 / 4; // 12
    static constexpr size_t kSlot_FreeChar        = 0x40 / 4; // 16
    static constexpr size_t kSlot_MakeChar        = 0x3c / 4; // 15
    static constexpr size_t kSlot_GetTexture      = 0x38 / 4; // 14
    static constexpr size_t kSlot_GetWidthNoArg   = 0x50 / 4; // 20
    static constexpr size_t kSlot_GetWidth        = 0x54 / 4; // 21
    static constexpr size_t kSlot_AddRefChar      = 0x5c / 4; // 23
    static constexpr size_t kSlot_GetBounds       = 0x60 / 4; // 24
    static constexpr size_t kSlot_UseFilter       = 0x70 / 4; // 28
    static constexpr size_t kSlot_GetParent       = 0x74 / 4; // 29
    // The child-font vtable slot (ALFontChildImp): the complete destructor.
    static constexpr size_t kChildSlot_D0         = 0x08 / 4; // 2
    // The texture vtable slots (ALTextureImp @0x453320):
    static constexpr size_t kTexSlot_SetMinFilter = 0x84 / 4; // 33
    static constexpr size_t kTexSlot_SetMagFilter = 0x88 / 4; // 34
    static constexpr size_t kTexSlot_GetWidth     = 0x38 / 4; // 14
    static constexpr size_t kTexSlot_GetHeight    = 0x3c / 4; // 15
    // The node vtable slots (ALNodeImp @0x44d530):
    static constexpr size_t kNodeSlot_AddRef      = 0x0c / 4; // 3
    static constexpr size_t kNodeSlot_Release     = 0x10 / 4; // 4
    static constexpr size_t kNodeSlot_SetScene    = 0xf4 / 4; // 61
    // The updater vtable slots (ALUpdaterImp):
    static constexpr size_t kUpdSlot_SetUserData  = 0x40 / 4; // 16
    static constexpr size_t kUpdSlot_SetScene     = 0xf4 / 4; // 61

    // ── Constructors ─────────────────────────────────────────────────────────
    // Default ctor @0x29f5e8 — every field init + GlobalUseCount++.
    ALFontImp() {
        // The original stores the vtable pointers (0x454c30 / 0x404350); the
        // port leaves them null for the host/test to bind the fixtures.
        vtable = nullptr;
        baseVtable = nullptr;
        ++g_fontUseCount;          // 0x29f5fc/0x29f60a/0x29f612 (inline)
        refCount   = 1;            // 0x04
        _f06       = 0;            // 0x06
        _f08       = 0;            // 0x08
        name       = "";           // 0x0c ("" @0x48a858)
        shareFlag  = 0;            // 0x10
        _f14       = 0;            // 0x14
        _f18       = 0;            // 0x18
        arrCountHi = 1;            // 0x20
        _f22       = 0;            // 0x22
        iconArray  = nullptr;      // 0x24
        iconStride = 0x10;         // 0x28
        iconCount  = 0;            // 0x2c
        _f30       = 0;            // 0x30
        texA       = nullptr;      // 0x34
        texB       = nullptr;      // 0x38
        image      = nullptr;      // 0x3c
        codeconv   = nullptr;      // 0x40
        intf       = nullptr;      // 0x44
        texSlotSel = 0;            // 0x48
        charTable  = nullptr;      // 0x4c
        glyphTable = nullptr;      // 0x50
        _cell32    = 0;            // 0x54 (uninit in the original)
        _f58       = 0;            // 0x58 (uninit in the original)
        cellCount  = 0;            // 0x5c (uninit in the original)
        filterFlag = 0;            // 0x60
        _f61       = 0;            // 0x61
        _f62       = 0;            // 0x62
        _f64       = 0;            // 0x64
        _f66[0] = _f66[1] = 0;     // 0x66 (not written; zeroed for portability)
        _f68       = 0;            // 0x68
        _f6a       = 0;            // 0x6a
        updater    = nullptr;      // 0x6c
        childHead  = nullptr;      // 0x70
        freeHead   = nullptr;      // 0x74 (not init'd by the original; InitFontChar)
        freeTail   = nullptr;      // 0x78 (not init'd by the original; InitFontChar)
        _f7c       = 0;            // 0x7c
        _f80       = 0;            // 0x80
        _f84       = 0;            // 0x84
    }

    // 3-arg ctor @0x29f670 (codeconv, texture, image) — identical to the
    // default ctor except codeconv/texture/image are stored from the args
    // WITHOUT AddRef (the font takes ownership).
    ALFontImp(ALFontCodeConv* cc, ALTextureImp* tex, ALImageImp* img)
        : ALFontImp() {
        codeconv = cc;  // 0x40
        texA     = tex; // 0x34
        image    = img; // 0x3c
    }

    // Copy ctor @0x29f708 (src) — copies the scalar block + image/codeconv
    // (with AddRef), zeroes the rest, then deep-copies src's icon/updater
    // array.
    explicit ALFontImp(const ALFontImp& src) {
        // 0x29f70e: the first store is iconStride = 0x10.
        iconStride = 0x10;
        name       = "";            // 0x0c
        // Copy the scalar block from src (0x54 word, 0x58, 0x5c, 0x60-0x62
        // bytes, 0x64, 0x68h, 0x6ah, 0x84). 0x66 (2 bytes) is NOT copied.
        _cell32    = src._cell32;   // 0x54
        _f58       = src._f58;      // 0x58
        cellCount  = src.cellCount; // 0x5c
        filterFlag = src.filterFlag;// 0x60
        _f61       = src._f61;      // 0x61
        _f62       = src._f62;      // 0x62
        _f64       = src._f64;      // 0x64
        _f68       = src._f68;      // 0x68
        _f6a       = src._f6a;      // 0x6a
        _f84       = src._f84;      // 0x84
        refCount   = 1;             // 0x04
        arrCountHi = 1;             // 0x20
        vtable     = nullptr;       // 0x00 (0x454c30 in the original)
        baseVtable = nullptr;       // 0x1c (0x404350 in the original)
        // Zero the rest.
        _f06 = 0; _f08 = 0; shareFlag = 0; _f14 = 0; _f18 = 0; _f22 = 0;
        iconArray = nullptr; iconCount = 0;
        _f30 = 0; texA = nullptr; texB = nullptr;
        intf = nullptr; texSlotSel = 0;
        charTable = nullptr; glyphTable = nullptr;
        _f66[0] = _f66[1] = 0;  // not copied; zeroed for portability
        updater = nullptr; childHead = nullptr;
        freeHead = nullptr; freeTail = nullptr;
        _f7c = 0; _f80 = 0;
        // image (src+0x3c): copy the pointer + AddRef if non-null.
        image = src.image;
        if (image != nullptr)
            VFuncO<void (*)(ALImageImp*)>(image->vtable, 3)(image);
        // codeconv (src+0x40): copy the pointer + AddRef if non-null.
        codeconv = src.codeconv;
        if (codeconv != nullptr)
            VFuncO<void (*)(ALFontCodeConv*)>(codeconv->vtable, 3)(codeconv);
        // Deep-copy the icon/updater array (this+0x1c subobject, 16-byte
        // entries). UNCERTAINTY: the original's flag==0 new-slot path has a
        // compiler misordering (a dead 16-byte zero/stale store overwrites the
        // ptr/key/flag stores); the port uses the decompiler's live-store
        // interpretation (see the decoded note). Kept out of the locked tests.
        for (uint32_t i = 0; i < src.iconCount; ++i) {
            const IconEntry& s = src.iconArray[i];
            if (s.node != nullptr)
                VFuncO<void (*)(ALNodeImp*)>(s.node->vtable, kNodeSlot_AddRef)(s.node);
            IconEntry* dst = nullptr;
            for (int32_t j = static_cast<int32_t>(iconCount) - 1; j >= 0; --j)
                if (iconArray[j].type == s.type) { dst = &iconArray[j]; break; }
            if (dst != nullptr) {
                if (s_updaterReleaseSafe)
                    s_updaterReleaseSafe(reinterpret_cast<ALUpdaterImp*>(dst->node));
                dst->node = s.node;
                if (s.flag == 1) { dst->h0 = s.h0; dst->h1 = s.h1; dst->h2 = s.h2; dst->h3 = s.h3; }
            } else {
                void* e = s_arrayBaseAdd ? s_arrayBaseAdd(arraySubObj()) : nullptr;
                IconEntry* n = static_cast<IconEntry*>(e);
                if (s.flag == 1) std::memcpy(n, &s, sizeof(IconEntry));
                else { n->h0 = n->h1 = n->h2 = n->h3 = 0; n->node = s.node;
                       n->type = s.type; n->flag = 0; }
            }
        }
        ++g_fontUseCount;
    }

    // Copy assignment — the original's implicit (shallow, memberwise) copy
    // assignment. Declared (defaulted) so the user-declared copy ctor does not
    // deprecate the implicitly-declared one (-Wdeprecated-copy).
    ALFontImp& operator=(const ALFontImp&) = default;

    // ── Destructor (D1, the non-deleting dtor) @0x29eed0 ───────────────────
    // The 99-instruction disassembly decodes to, in order (the D0 deleting
    // dtor @0x29efe8 is this + operator delete, emitted by the ABI):
    //   1.  --g_fontUseCount (0x735a14)
    //   2.  vtable = <dtor vtable> (lit 0x29efdc; the C++ "during-dtor" trick)
    //   3.  if (codeconv) codeconv->vtable[4](codeconv)   // Release
    //   4.  if (image)    image->vtable[4](image)         // Release
    //   5.  if (texA)     texA->vtable[4](texA)           // Release
    //   6.  if (texB)     texB->vtable[4](texB)           // Release
    //   7.  if (shareFlag) ALShareList::Remove(shareList, this)  // 0x226188
    //   8.  if (intf)     intf->vtable[1](intf)           // the ALFont iface dtor
    //   9.  if (glyphTable) sweep the 1024-byte table (128 64-bit slots in the
    //        port; 256 32-bit slots originally): release each entry OUTSIDE
    //        [charTable, charTable+cellCount*8] via vtable[2], clear the slot;
    //        then free the table. (In-range entries belong to the charTable
    //        block, freed as a whole in step 10.)
    //   10. if (charTable) free(charTable)
    //   11. for i in iconCount-1..0: ReleaseSafe(iconArray[i].node)
    //   12. iconCount = 0
    //   13. if (g_fontDefault == this) g_fontDefault = nullptr
    //   14. if (updater)   ALUpdaterImp::Destroy(updater)    // 0x24a374
    //   15. baseVtable = <base dtor vtable> (lit 0x29efe4)
    //   16. if (iconArray) free(iconArray)
    //   17. ALArrayBaseImp dtor (this+0x1c)                  // 0x225570
    //   18. ALRefObjectBaseImp dtor (this)                   // 0x225608
    ~ALFontImp() {
        --g_fontUseCount;
        vtable = nullptr;                       // the original stores the dtor vtable
        if (codeconv != nullptr)
            VFuncO<void (*)(ALFontCodeConv*)>(codeconv->vtable, 4)(codeconv);
        if (image != nullptr)
            VFuncO<void (*)(ALImageImp*)>(image->vtable, 4)(image);
        if (texA != nullptr)
            VFuncO<void (*)(ALTextureImp*)>(texA->vtable, 4)(texA);
        if (texB != nullptr)
            VFuncO<void (*)(ALTextureImp*)>(texB->vtable, 4)(texB);
        if (shareFlag != 0 && s_shareListRemove)
            s_shareListRemove(g_fontShareList, this);
        if (intf != nullptr) {
            // intf is the 8-byte ALFont interface wrapper {vtable, this}; the
            // dtor loads wrapper[0] (the vtable) then dispatches vtable[1].
            const void* const* wrapper = static_cast<const void* const*>(intf);
            const void* const* ivtable = static_cast<const void* const*>(wrapper[0]);
            VFuncO<void (*)(void*)>(ivtable, 1)(intf);
        }
        if (glyphTable != nullptr) {
            void** gt = static_cast<void**>(glyphTable);
            const uintptr_t lo = reinterpret_cast<uintptr_t>(charTable);
            const uintptr_t hi = lo + (static_cast<uintptr_t>(cellCount) << 3);
            for (size_t i = 0; i < 0x400 / sizeof(void*); ++i) {
                void* e = gt[i];
                if (e != nullptr) {
                    const uintptr_t ep = reinterpret_cast<uintptr_t>(e);
                    // 0x29ef3c bcc (ep<lo, unsigned) and 0x29ef46 !bls (ep>hi):
                    // release only entries OUTSIDE the charTable range.
                    if (ep < lo || ep > hi)
                        VFuncO<void (*)(void*)>(static_cast<const void* const*>(e), 2)(e);
                }
                gt[i] = nullptr;
            }
            if (s_fontFree) s_fontFree(glyphTable);
        }
        if (charTable != nullptr && s_fontFree)
            s_fontFree(charTable);
        for (uint32_t i = iconCount; i > 0; --i) {
            IconEntry* e = &iconArray[i - 1];
            if (s_updaterReleaseSafe)
                s_updaterReleaseSafe(reinterpret_cast<ALUpdaterImp*>(e->node));
        }
        iconCount = 0;
        if (g_fontDefault == this) g_fontDefault = nullptr;
        if (updater != nullptr && s_updaterDestroy)
            s_updaterDestroy(updater);
        baseVtable = nullptr;                   // the original stores the base dtor vtable
        if (iconArray != nullptr && s_fontFree)
            s_fontFree(iconArray);
        if (s_arrayBaseDtor) s_arrayBaseDtor(arraySubObj());
        if (s_refBaseDtor) s_refBaseDtor(this);
    }

    // arraySubObj() — the ALArrayBaseImp subobject address (32-bit this+0x1c,
    // where baseVtable lives). The original passes this+0x1c as `this` to
    // ALArrayBaseImp::Add.
    void* arraySubObj() const {
        return const_cast<void*>(static_cast<const void*>(&baseVtable));
    }

    // ── Refcount / share (in-scope virtuals) ─────────────────────────────────
    // AddRef @0x29e7d8 (const) — vtable[3]. 0x29e7d8 ldrh r3,[r0,#4]; adds
    // r3,#1; strh r3,[r0,#4]; bx lr. Increments the 16-bit refcount at this+4.
    void AddRef() const {
        refCount = static_cast<uint16_t>(refCount + 1);
    }

    // Release @0x29e944 (const) — vtable[4]. If refcount != 1, tail-call the
    // base Release (s_refBaseRelease). If refcount == 1, walk the child-font
    // list (next = child+0x8c, saved before each call) and invoke each child's
    // complete destructor (child->vtable[2]), stopping at NULL; then tail-call
    // the base Release (decrements to 0, deletes).
    void Release() const {
        if (refCount != 1) {
            if (s_refBaseRelease) s_refBaseRelease(this);
            return;
        }
        for (ALFontChildImp* c = childHead; c != nullptr; c = c->next)
            VFuncO<void (*)(ALFontChildImp*)>(c->vtable, kChildSlot_D0)(c);
        if (s_refBaseRelease) s_refBaseRelease(this);
    }

    // SetName @0x29ea1c — vtable[12]. Calls the base ALShareObjectImp::SetName
    // (this, name); if this+0x10 (shareFlag) == 0, tail-calls
    // ALShareList::Add(ShareList, this) to register it.
    void SetName(const char* n) {
        if (s_shareSetName) s_shareSetName(this, n);
        if (shareFlag == 0 && s_shareListAdd) s_shareListAdd(g_fontShareList, this);
    }

    // SetID @0x29ea3c — vtable[11]. Calls the base ALShareObjectImp::SetID
    // (this, id); if shareFlag == 0, tail-calls ALShareList::Add.
    void SetID(uint32_t id) {
        if (s_shareSetID) s_shareSetID(this, id);
        if (shareFlag == 0 && s_shareListAdd) s_shareListAdd(g_fontShareList, this);
    }

    // CreateIntf @0x29e97c (const) — vtable[0]. Allocates an 8-byte interface
    // wrapper {vtable 0x454a90, this}, stores it at this+0x44, returns it.
    //   0x29e990 movs r0,#8; bl operator_new(8, file, "", 990)
    //   0x29e99a ldr r2,[lit 0x454a90]; stm r0,{r2,r4}; str r0,[r4,#0x44]
    void* CreateIntf() const {
        void* p = s_fontAlloc ? s_fontAlloc(8) : nullptr;
        if (p != nullptr) {
            const void** w = static_cast<const void**>(p);
            w[0] = g_fontIntfVtable;  // 0x454a90 (the ALFont interface vtable)
            w[1] = const_cast<ALFontImp*>(this);
            intf = p;                 // 0x44
        }
        return p;
    }

    // ── The glyph-cache free list (in-scope virtuals + the char cache) ───────
    // FreeChar @0x29e7e0 (charId) — vtable[16]. Decrement the 16-bit refcount
    // of the slot entry = charTable + charId*8; if it reaches 0, append the
    // slot to the tail of the doubly-linked free list (head freeHead, tail
    // freeTail). Disassembly verified:
    //   0x29e7e0 ldr r3,[r0,#4c]; cbz r3,ret
    //   0x29e7e4 add.w r1,r3,r1,lsl#3 (entry); ldrh r2,[r1,#2]; subs r2,#1;
    //   uxth; strh; cbnz r2,ret
    //   non-empty: strh idx,[tail,#4]; strh tailIdx,[entry,#6];
    //   empty:     str entry,[r0,#74]; strh 0xffff,[entry,#6];
    //   tail:      str entry,[r0,#78]; strh 0xffff,[entry,#4]
    void FreeChar(uint32_t charId) {
        if (charTable == nullptr) return;
        ALFontChar* e = &charTable[charId];                        // base + id*8
        e->refCount = static_cast<uint16_t>(e->refCount - 1);      // ldrh/subs/uxth/strh
        if (e->refCount != 0) return;
        const uint32_t idx =
            static_cast<uint32_t>(reinterpret_cast<uintptr_t>(e) -
                                  reinterpret_cast<uintptr_t>(charTable)) >> 3;
        if (freeTail != nullptr) {                                 // non-empty list
            freeTail->next = static_cast<uint16_t>(idx);           // oldtail->next
            e->prev = static_cast<uint16_t>(
                (reinterpret_cast<uintptr_t>(freeTail) -
                 reinterpret_cast<uintptr_t>(charTable)) >> 3);    // entry->prev
        } else {                                                   // empty list
            freeHead = e;                                          // head = entry
            e->prev = 0xffff;                                      // entry->prev = -1
        }
        freeTail = e;                                              // tail = entry
        e->next = 0xffff;                                          // entry->next = -1
    }

    // AddRefChar @0x29e81c (charId) — vtable[23]. Increments the 16-bit
    // refcount of the slot charTable + charId*8. No base/bounds check.
    void AddRefChar(uint32_t charId) {
        ALFontChar* e = &charTable[charId];                        // base + id*8
        e->refCount = static_cast<uint16_t>(e->refCount + 1);
    }

    // GetFreeChar @0x29ff6c — pops the head free slot from the index-linked
    // free list, marks it in-use (refCount = 1), links the new head's prev to
    // -1 (or clears head/tail when empty), returns the slot index (or -1).
    uint32_t GetFreeChar() {
        ALFontChar* head = freeHead;
        if (head == nullptr) return 0xffffffffu;                   // empty -> -1
        const int32_t nextIdx = static_cast<int16_t>(head->next);
        if (nextIdx != -1) {                                       // list not empty
            freeHead = &charTable[static_cast<uint32_t>(nextIdx)];
            freeHead->prev = 0xffff;                               // newhead->prev
        } else {
            freeHead = nullptr;
            freeTail = nullptr;
        }
        const uint32_t idx =
            (reinterpret_cast<uintptr_t>(head) -
             reinterpret_cast<uintptr_t>(charTable)) >> 3;
        head->refCount = 1;                                        // in-use
        return idx;
    }

    // AddFreeChar @0x29ffb0 (slot) — pushes a char slot onto the tail of the
    // free list: clears refCount, sets next = -1, links prev to the old tail's
    // index (or -1 + becomes head when empty), links old tail's next, updates
    // tail.
    void AddFreeChar(ALFontChar* slot) {
        slot->refCount = 0;                                        // in-use = 0
        const uint32_t idx =
            (reinterpret_cast<uintptr_t>(slot) -
             reinterpret_cast<uintptr_t>(charTable)) >> 3;
        if (freeTail != nullptr) {                                 // non-empty list
            freeTail->next = static_cast<uint16_t>(idx);
            slot->prev = static_cast<uint16_t>(
                (reinterpret_cast<uintptr_t>(freeTail) -
                 reinterpret_cast<uintptr_t>(charTable)) >> 3);
        } else {                                                   // empty list
            freeHead = slot;
            slot->prev = 0xffff;
        }
        freeTail = slot;
        slot->next = 0xffff;
    }

    // UseFontChar @0x29ffe4 (c) — if c->refCount != 0, increment it and
    // return. Else splice c out of the doubly-linked free list (head/tail,
    // next=c->next, prev=c->prev) and set c->refCount = 1.
    void UseFontChar(ALFontChar* c) {
        if (c->refCount != 0) {
            c->refCount = static_cast<uint16_t>(c->refCount + 1);
            return;
        }
        const int32_t nx = static_cast<int16_t>(c->next);
        const int32_t pv = static_cast<int16_t>(c->prev);
        if (nx != -1) {                                            // next-side splice
            ALFontChar* n = &charTable[static_cast<uint32_t>(nx)];
            n->prev = (c == freeHead) ? 0xffff : static_cast<uint16_t>(pv);
            if (c == freeHead) freeHead = n;
        } else {
            freeHead = nullptr;
        }
        if (pv != -1) {                                            // prev-side splice
            ALFontChar* p = &charTable[static_cast<uint32_t>(pv)];
            p->next = static_cast<uint16_t>(nx);
            if (c == freeTail) freeTail = p;
        } else if (nx == -1) {
            freeTail = nullptr;                                    // only element
        }
        c->refCount = 1;                                           // in-use
    }

    // InitFontChar @0x2a0058 — allocates the glyph-cache slot array (n =
    // cellCount, n*8 bytes) and builds the ordered free list 0->1->...->n-1.
    //   n = this->0x5c; new[] (n>0xfe00000 ? 0xffffffff : n*8); base->0x4c;
    //   loop i=1..n: slot(i-1) = {0xffff, 0, i, i-2}; head = base;
    //   tail = base+(n-1)*8; tail->next = 0xffff.
    void InitFontChar() {
        const uint32_t n = cellCount;
        const size_t size =
            (n > 0xfe00000u) ? 0xffffffffu : static_cast<size_t>(n) << 3;
        charTable = static_cast<ALFontChar*>(
            s_fontAllocArray ? s_fontAllocArray(size) : nullptr);
        for (uint32_t i = 1; i <= n; ++i) {
            ALFontChar* s = &charTable[i - 1];
            s->magic    = 0xffff;
            s->refCount = 0;
            s->next     = static_cast<uint16_t>(i);        // (i-1)+1
            s->prev     = static_cast<uint16_t>(i - 2);    // (i-1)-1 (0xffff for i=1)
        }
        freeHead = charTable;                               // head = base (slot 0)
        if (n > 0) {
            freeTail = &charTable[n - 1];
            freeTail->next = 0xffff;                        // tail->next = -1
        }
    }

    // InitHash @0x2a00d4 — the 1024-byte glyph/hash table = new[1024]
    // zero-cleared (memset); stored at this+0x50.
    void InitHash() {
        void* p = s_fontAllocArray ? s_fontAllocArray(0x400) : nullptr;
        if (p != nullptr) std::memset(p, 0, 0x400);
        glyphTable = p;
    }

    // ── The font metrics ─────────────────────────────────────────────────────
    // GetBounds @0x29e9f4 (out, charId) const — vtable[24]. out =
    // GetTexture()->GetBounds(charId, 0); copies the 4 halfwords.
    void GetBounds(ALXYWHUM* out, uint32_t charId) const {
        ALTextureImp* tex =
            VFuncO<ALTextureImp* (*)(const ALFontImp*)>(vtable, kSlot_GetTexture)(this);
        ALXYWHUM b{};
        if (s_texGetBounds) s_texGetBounds(tex, charId, 0, &b);
        *out = b;
    }

    // GetWidth @0x29ec24 (glyphId) const — vtable[21]. If GetTexture() != 0,
    // returns the glyph width = GetBounds(tex, glyphId, 0)->w (the +4 half,
    // sign-extended); otherwise tail-calls the no-arg GetWidth() virtual
    // (vtable[20]).
    int16_t GetWidth(uint32_t glyphId) const {
        ALTextureImp* tex =
            VFuncO<ALTextureImp* (*)(const ALFontImp*)>(vtable, kSlot_GetTexture)(this);
        if (tex != nullptr) {
            ALXYWHUM b{};
            if (s_texGetBounds) s_texGetBounds(tex, glyphId, 0, &b);
            return static_cast<int16_t>(b.w);      // *(result+4), sign-extended
        }
        return VFuncO<int16_t (*)(const ALFontImp*)>(vtable, kSlot_GetWidthNoArg)(this);
    }

    // GetHalfSpaceWidth @0x29fa04 — returns *(short*)(this+0x54) >> 1 (the
    // half-cell advance).
    uint16_t GetHalfSpaceWidth() const {
        return static_cast<uint16_t>((_cell32 & 0xffffu) >> 1);
    }

    // GetStringWidth @0x29fe44 (str) — the display width of a JIS-style string.
    // Bytes 0x80-0x9f and >= 0xdf are 2-byte lead chars (full GetWidth());
    // other non-NUL bytes add GetWidth()>>1; '\n' ends the scan. '%' handling:
    // '%%' adds half-width + skips 2; '%r' skips 3 then scans a raw run ending
    // at '\r'/'\n'/','; other '%X' skips the '%'. The width unit is GetWidth()
    // (vtable[20], the no-arg virtual).
    //   0x29fe52 class test: db = (c>=0xdf) || ((c-0x80)&0xff <= 0x1f)
    uint32_t GetStringWidth(const char* str) const {
        auto width = [&]() {
            return static_cast<uint32_t>(
                VFuncO<int16_t (*)(const ALFontImp*)>(vtable, kSlot_GetWidthNoArg)(this));
        };
        auto isDB = [](unsigned char c) {
            return (c >= 0xdfu) || (((c - 0x80u) & 0xffu) <= 0x1fu);
        };
        uint32_t total = 0;
        const unsigned char* p = reinterpret_cast<const unsigned char*>(str);
        for (;;) {
            const unsigned char c = *p;
            if (c == 0x0a) break;                              // '\n' ends
            if (c == 0x25) {                                   // '%'
                const unsigned char n = p[1];
                if (n == 0x25) { total += width() >> 1; p += 2; }  // '%%'
                else if (n == 'r') {                           // '%r'
                    p += 3;
                    for (;;) {
                        const unsigned char rc = *p;
                        if (rc == 0 || rc == '\r' || rc == '\n' || rc == ',') break;
                        const bool db = isDB(rc);
                        total += db ? width() : (width() >> 1);
                        p += db ? 2 : 1;
                    }
                } else { p += 1; }                             // other '%X'
                continue;
            }
            if (c == 0) break;
            const bool db = isDB(c);
            total += db ? width() : (width() >> 1);
            p += db ? 2 : 1;
        }
        return total;
    }

    // IsUsable @0x2a010c — if *(vcall[29] this) == 0x54464c41 ("ALFT") return
    // 1, else return the base ALTextureImp::IsUsable(this). The stub GetParent
    // (vtable[29]) returns this, so with the real vtable it always delegates to
    // the base.
    //   0x2a010c ldr r3,[r0,#0]; ldr r3,[r3,#74]; blx r3 (GetParent)
    //   ldr r2,[r0,#0]; cmp r2,#0x54464c41; beq ret1; mov r0,r4; b baseIsUsable
    int IsUsable() const {
        void* parent =
            VFuncO<void* (*)(const ALFontImp*)>(vtable, kSlot_GetParent)(this);
        const uint32_t tag = parent ? *static_cast<uint32_t*>(parent) : 0;
        if (tag == 0x54464c41u) return 1;
        if (s_texIsUsable) return s_texIsUsable(texA);  // base ALTextureImp::IsUsable
        return 0;
    }

    // ── The filter + icons ───────────────────────────────────────────────────
    // UseFilter @0x29e82c (b) — vtable[28]. For each of the two texture slots
    // (texA, texB): if non-null, call SetMinFilter(b) then SetMagFilter(b)
    // (the ALTextureImp vtable slots 33/34). Then stores b into filterFlag.
    // (The decompiler showed the 2nd call zero-arg; the disassembly passes the
    // bool to BOTH calls — ground truth.)
    void UseFilter(bool b) {
        const int32_t v = b ? 1 : 0;
        ALTextureImp* slots[2] = {texA, texB};
        for (ALTextureImp* t : slots) {
            if (t != nullptr) {
                VFuncO<void (*)(ALTextureImp*, int32_t)>(
                    t->vtable, kTexSlot_SetMinFilter)(t, v);
                VFuncO<void (*)(ALTextureImp*, int32_t)>(
                    t->vtable, kTexSlot_SetMagFilter)(t, v);
            }
        }
        filterFlag = b ? 1 : 0;
    }

    // AddReleaseIcon @0x29fcec (overload A, 2 args) — (this, node, type).
    // AddRefs the new node; walks the 16-byte icon entries from the back
    // comparing entry->type; if found, ReleaseSafes the old node and stores the
    // new one at entry->node; if not, ALArrayBaseImp::Add appends an entry
    // {0,0,0,0, node, type, flag=0}; then moves the node into the SystemScene
    // (node->SetScene(node, g_systemScene)) and Releases the local reference.
    void AddReleaseIcon(ALNodeImp* node, uint32_t type) {
        VFuncO<void (*)(ALNodeImp*)>(node->vtable, kNodeSlot_AddRef)(node);
        bool found = false;
        for (int32_t i = static_cast<int32_t>(iconCount) - 1; i >= 0; --i) {
            IconEntry* e = &iconArray[i];
            if (e->type == static_cast<uint16_t>(type)) {
                if (s_updaterReleaseSafe)
                    s_updaterReleaseSafe(reinterpret_cast<ALUpdaterImp*>(e->node));
                e->node = node;
                found = true;
                break;
            }
        }
        if (!found && s_arrayBaseAdd) {
            IconEntry* e = static_cast<IconEntry*>(s_arrayBaseAdd(arraySubObj()));
            e->h0 = e->h1 = e->h2 = e->h3 = 0;
            e->node = node;
            e->type = static_cast<uint16_t>(type);
            e->flag = 0;
        }
        VFuncO<void (*)(ALNodeImp*, void*)>(node->vtable, kNodeSlot_SetScene)(
            node, g_systemScene);
        VFuncO<void (*)(ALNodeImp*)>(node->vtable, kNodeSlot_Release)(node);
    }

    // AddReleaseIcon @0x29fd7c (overload B, 4 args) — (this, node, type, pt1,
    // pt2). Same as overload A but also stores the rectangle: pt1->x/y ->
    // entry h0/h1, pt2->x/y -> entry h2/h3; new entries get flag = 1.
    void AddReleaseIcon(ALNodeImp* node, uint32_t type, const ALPointUM* pt1,
                        const ALPointUM* pt2) {
        VFuncO<void (*)(ALNodeImp*)>(node->vtable, kNodeSlot_AddRef)(node);
        bool found = false;
        for (int32_t i = static_cast<int32_t>(iconCount) - 1; i >= 0; --i) {
            IconEntry* e = &iconArray[i];
            if (e->type == static_cast<uint16_t>(type)) {
                if (s_updaterReleaseSafe)
                    s_updaterReleaseSafe(reinterpret_cast<ALUpdaterImp*>(e->node));
                e->h0 = pt1->x; e->h1 = pt1->y;
                e->h2 = pt2->x; e->h3 = pt2->y;
                e->node = node;
                found = true;
                break;
            }
        }
        if (!found && s_arrayBaseAdd) {
            IconEntry* e = static_cast<IconEntry*>(s_arrayBaseAdd(arraySubObj()));
            e->h0 = pt1->x; e->h1 = pt1->y;
            e->h2 = pt2->x; e->h3 = pt2->y;
            e->node = node;
            e->type = static_cast<uint16_t>(type);
            e->flag = 1;
        }
        VFuncO<void (*)(ALNodeImp*, void*)>(node->vtable, kNodeSlot_SetScene)(
            node, g_systemScene);
        VFuncO<void (*)(ALNodeImp*)>(node->vtable, kNodeSlot_Release)(node);
    }

    // MakeFixBounds @0x29fa0c (cellW, cellH, cols, rows) — fills fixed cell
    // bounds: computes grid cols (tex width/cellW if cols==0) and rows (tex
    // height/cellH if rows==0), stores count = cols*rows at cellCount,
    // allocates an array of 4-halfword cells {x=col*cellW, y=row*cellH,
    // w=cellW, h=cellH}, applies to the main texture (texA) and optional
    // second texture (texB), frees the temp array.
    void MakeFixBounds(uint32_t cellW, uint32_t cellH, uint32_t cols, uint32_t rows) {
        if (cols == 0 && texA != nullptr) {
            const uint32_t w =
                VFuncO<uint32_t (*)(ALTextureImp*, uint32_t)>(texA->vtable, kTexSlot_GetWidth)(texA, 0);
            cols = s_udiv ? s_udiv(w, cellW) : 0;
        }
        if (rows == 0 && texA != nullptr) {
            const uint32_t h =
                VFuncO<uint32_t (*)(ALTextureImp*, uint32_t)>(texA->vtable, kTexSlot_GetHeight)(texA, 0);
            rows = s_udiv ? s_udiv(h, cellH) : 0;
        }
        const uint32_t count = cols * rows;
        cellCount = count;
        const size_t size =
            (count > 0xfe00000u) ? 0xffffffffu : static_cast<size_t>(count) << 3;
        ALXYWHUM* bounds =
            static_cast<ALXYWHUM*>(s_fontAlloc ? s_fontAlloc(size) : nullptr);
        if (bounds != nullptr) {
            for (uint32_t r = 0; r < rows; ++r)
                for (uint32_t c = 0; c < cols; ++c) {
                    ALXYWHUM& b = bounds[r * cols + c];
                    b.x = static_cast<uint16_t>(c * cellW);
                    b.y = static_cast<uint16_t>(r * cellH);
                    b.w = static_cast<uint16_t>(cellW);
                    b.h = static_cast<uint16_t>(cellH);
                }
            if (s_texSetBoundsCopy) {
                if (texA != nullptr) s_texSetBoundsCopy(texA, count, bounds);
                if (texB != nullptr) s_texSetBoundsCopy(texB, count, bounds);
            }
            s_fontFree(bounds);
        }
    }

    // PreloadLetter16 @0x2a0138 (str) — lazy-inits the updater (if updater
    // == 0: new 0x48B, ctor(NULL,NULL), SetUpdateFunc(PreloadUpdateFunc),
    // updater=this+0x6c, SetScene(up, g_systemScene), SetUserData(up, this),
    // SetUpdatePrio(up, 0xfe000)). Then for each u16 char until 0: id =
    // MakeChar() (vtable[15]); if id != -1, FreeChar(id) (vtable[16]).
    void PreloadLetter16(const uint16_t* str) {
        if (updater == nullptr) {
            updater = static_cast<ALUpdaterImp*>(
                s_fontAlloc ? s_fontAlloc(0x48) : nullptr);
            if (updater == nullptr) return;
            if (s_updaterConstruct) s_updaterConstruct(updater);
            if (s_updaterSetUpdateFunc)
                s_updaterSetUpdateFunc(updater, reinterpret_cast<void*>(+PreloadUpdateFunc));
            VFuncO<void (*)(ALUpdaterImp*, void*)>(
                updater->vtable, kUpdSlot_SetScene)(updater, g_systemScene);
            VFuncO<void (*)(ALUpdaterImp*, void*)>(
                updater->vtable, kUpdSlot_SetUserData)(updater, this);
            if (s_updaterSetUpdatePrio) s_updaterSetUpdatePrio(updater, 0xfe000);
        }
        for (const uint16_t* s = str; *s != 0; ++s) {
            const int32_t id = static_cast<int32_t>(
                VFuncO<int32_t (*)(const ALFontImp*)>(vtable, kSlot_MakeChar)(this));
            if (id != -1)
                VFuncO<void (*)(ALFontImp*, uint32_t)>(vtable, kSlot_FreeChar)(
                    this, static_cast<uint32_t>(id));
        }
    }

    // GetLogLevel @0x2a0108 — a constant stub returning 0.
    uint32_t GetLogLevel() const { return 0; }

    // SetLogLevel @0x2a0104 — a no-op stub (logging unimplemented in this
    // build); the ALLOG_LEVEL arg is never read.
    void SetLogLevel(uint32_t) const {}

    // GetInternalDebugFont @0x2a0134 — a constant stub returning NULL.
    ALFontImp* GetInternalDebugFont() const { return nullptr; }

    // GetDemandStream @0x29f9e0 — if this font is already registered in the
    // ShareList (ALShareList::Find(g_fontShareList, this) returns non-null),
    // returns 0 (no demand stream needed). Otherwise, creates a demand stream
    // (ALStreamImp::CreateTry(this, -1)) and returns it.
    //   0x29f9e4 ldr r0,[lit g_fontShareList]; mov r1,r4(this); bl 0x226608
    //   0x29f9ec cbz r0,create; movs r0,#0; pop {r4,pc}   // found -> return 0
    //   0x29f9f2 mov r0,r4; mov.w r1,#-1; bl 0x267fb0     // CreateTry(this,-1)
    void* GetDemandStream() {
        if (s_shareListFind && s_shareListFind(g_fontShareList, this) != nullptr)
            return nullptr;
        if (s_streamCreateTry)
            return s_streamCreateTry(this, 0xffffffffu);
        return nullptr;
    }

    // ── Static methods ───────────────────────────────────────────────────────
    // PreloadUpdateFunc @0x29e9d0 (ALUpdater* updater) — the preload callback
    // (no this). imp = the updater interface's impl pointer (updater+4);
    // node = imp+0xc; call node->vtable[22](node); then if *(*(imp+0x38)+0x824)
    // == 0, call imp->Destroy(); finally set node+0x6c = 0.
    static void PreloadUpdateFunc(void* updater) {
        if (updater == nullptr) return;
        uint8_t* imp = reinterpret_cast<uint8_t*>(updater) + 4;
        imp = *reinterpret_cast<uint8_t**>(imp);
        if (imp == nullptr) return;
        void* node = *reinterpret_cast<void**>(imp + 0x0c);
        if (node != nullptr)
            VFuncO<void (*)(void*)>(
                *reinterpret_cast<const void* const**>(node), 0x58 / 4)(node);
        uint8_t* big = *reinterpret_cast<uint8_t**>(imp + 0x38);
        if (big == nullptr || *reinterpret_cast<uint32_t*>(big + 0x824) == 0)
            if (s_updaterDestroy) s_updaterDestroy(reinterpret_cast<ALUpdaterImp*>(imp));
        if (node != nullptr)
            *reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(node) + 0x6c) = nullptr;
    }

    // SetDefault @0x29fcc0 (newDefault) — swaps the global default font
    // (g_fontDefault): if different, releases the old one (vtable[4]), stores
    // the new one, AddRefs it (vtable[3]).
    static void SetDefault(ALFontImp* f) {
        ALFontImp* old = g_fontDefault;
        if (old == f) return;
        if (old != nullptr)
            VFuncO<void (*)(ALFontImp const*)>(old->vtable, kSlot_Release)(old);
        g_fontDefault = f;
        if (f != nullptr)
            VFuncO<void (*)(ALFontImp const*)>(f->vtable, kSlot_AddRef)(f);
    }

    // GetStaticSystemClassID @0x29f568 (static) — returns the class ID, lazily
    // computing it from the "ALFont" interface name via ALSystemImp.
    static uint32_t GetStaticSystemClassID() {
        if (g_fontSystemClassID != 0) return g_fontSystemClassID;
        g_fontSystemClassID = s_sysGetClassID ? s_sysGetClassID(g_fontIfaceName) : 0;
        return g_fontSystemClassID;
    }

    // Create @0x29f97c (static-style factory entry) — loads the global font
    // Manager singleton and tail-calls its virtual slot 0x10 (no-arg create).
    static void Create() {
        if (g_fontManager == nullptr) return;
        VFuncO<void (*)(void*)>(
            *reinterpret_cast<const void* const**>(g_fontManager), 0x10 / 4)(g_fontManager);
    }

    // CreateOutline @0x29f990 (name, id, bool, bool) — creates a new font via
    // the Manager singleton, initializes it from an outline (the newobj's
    // MakeFromOutline vtable[13]), sets its name (vtable[12]), adds it to the
    // ShareList, returns it. param_4 is unused in the body.
    //   UNCERTAINTY: the decompiler labels the inner-call r1 as `name`, but the
    //   disassembly (mov r1,r5) shows r1=this; the port passes this (the font)
    //   as the 2nd arg to both MakeFromOutline and SetName.
    static ALFontImp* CreateOutline(const char* name, uint32_t id, bool p3, bool) {
        ALFontImp* newobj = nullptr;
        if (g_fontManager != nullptr)
            newobj = static_cast<ALFontImp*>(
                VFuncO<void* (*)(void*)>(
                    *reinterpret_cast<const void* const**>(g_fontManager), 0x10 / 4)(g_fontManager));
        if (newobj != nullptr) {
            VFuncO<void (*)(ALFontImp*, ALFontImp*, const char*, uint32_t, bool)>(
                newobj->vtable, 0x34 / 4)(newobj, g_fontDefault, name, id, p3);
            VFuncO<void (*)(ALFontImp*, ALFontImp*)>(newobj->vtable, kSlot_SetName)(
                newobj, g_fontDefault);
            if (s_shareListAdd) s_shareListAdd(g_fontShareList, newobj);
        }
        return newobj;
    }

    // Entry @0x29f58c (ALFontManager* manager) — registers the ALFont class
    // with ALSystem: AddClass(clsid, create=Init, destroy=Exit, manager,
    // streamClsid, texClsid, 0, 0).
    static void Entry(void* manager) {
        const uint32_t clsid = GetStaticSystemClassID();
        const uint32_t streamClsid = s_streamGetClassID ? s_streamGetClassID() : 0;
        const uint32_t texClsid = s_texGetClassID ? s_texGetClassID() : 0;
        if (s_sysAddClass)
            s_sysAddClass(clsid, reinterpret_cast<void*>(+Init),
                          reinterpret_cast<void*>(+Exit), manager, streamClsid,
                          texClsid, 0, 0);
    }

    // Init @0x29f1e0 (ALFontManager* manager) — the one-shot static class
    // factory: stores the manager, calls manager->vt[2], destroys the previous
    // _Default (vt[2]), lazily allocates the 0x88-byte DummyFontImp (default
    // ctor field init) into g_fontDummy + its two mirrors, registers the
    // archive prepare function + the script class entry, then returns.
    static void Init(void* manager) {
        if (g_fontManager != nullptr) return;      // already initialized
        g_fontManager = manager;
        if (manager != nullptr)
            VFuncO<void (*)(void*)>(
                *reinterpret_cast<const void* const**>(manager), 0x08 / 4)(manager);
        if (g_fontDefault != nullptr) {
            VFuncO<void (*)(ALFontImp*)>(g_fontDefault->vtable, kSlot_D0)(g_fontDefault);
            g_fontDefault = nullptr;
        }
        if (g_fontDummy == nullptr) {
            g_fontDummy = new ALFontImp();         // the 0x88-byte dummy
            ++g_fontUseCount;
            g_fontDummyMirrorA = g_fontDummy;
            g_fontDummyMirrorB = g_fontDummy;
        }
        if (s_archiveAddPrepare)
            s_archiveAddPrepare(reinterpret_cast<void*>(+ArchivePrepareFunc));
        if (g_fontSystemClassID == 0) g_fontSystemClassID = GetStaticSystemClassID();
        if (s_scriptAddEntry)
            s_scriptAddEntry(g_fontSystemClassID, reinterpret_cast<void*>(+EntryFunc),
                             g_fontIfaceName, 0, 0);
    }

    // Exit @0x29ecbc (static) — destroys _Default (vt[2] deleting dtor) then
    // nulls it; calls Manager->vt[3] then nulls Manager; if the DummyFontImp is
    // set, tail-calls its vt[2] (deleting dtor) without clearing the global.
    static void Exit() {
        if (g_fontDefault != nullptr) {
            VFuncO<void (*)(ALFontImp*)>(g_fontDefault->vtable, kSlot_D0)(g_fontDefault);
            g_fontDefault = nullptr;
        }
        if (g_fontManager != nullptr) {
            VFuncO<void (*)(void*)>(
                *reinterpret_cast<const void* const**>(g_fontManager), 0x0c / 4)(g_fontManager);
            g_fontManager = nullptr;
        }
        if (g_fontDummy != nullptr)
            delete g_fontDummy;                    // vt[2] deleting dtor
    }

    // ArchivePrepareFunc @0x2a11fd + EntryFunc @0x2a1ec5 — the registered
    // callback targets (out of scope; referenced by Init/Entry). The port
    // supplies valid no-op addresses so the seams record the correct pointers.
    static void ArchivePrepareFunc() {}
    static void EntryFunc() {}
};

}  // namespace al
}  // namespace gfx
}  // namespace dgf
