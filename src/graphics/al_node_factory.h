// src/graphics/al_node_factory.h — ALNodeFactory (the AL framework node
// factory: creates ALNode objects by type), the 64-bit re-implementation of
// the original's class (Ghidra program `dgf`).
//
// The original is a 32-bit ARM binary. The class is re-implemented 64-bit;
// the 32-bit field offsets are kept in comments. The BEHAVIOUR (the vtable +
// the method bodies + the arguments) is what is preserved byte-exactly.
//
// ── Namespacing ──────────────────────────────────────────────────────────────
// All types live in dgf::gfx::al, with the other AL framework
// re-implementations (al_node.h's ALNode / ALNodeImp, ...).
//
// Source of truth: Ghidra program `dgf` (verified against the disassembly):
//   vtable @0x44afc0 (terminator @0x44afd8; vfn @0x44afb8 = 0; typeinfo
//   @0x44dfa0, the name "13ALNodeFactory" @0x44df90):
//     slot 0  0x00/4   ~ALNodeFactory (D1) @ 0x25a8e8
//       // ldr r3,[lit 0x44afc0]; str r3,[r0]; bx lr
//       //   re-point the vtable at the (base) vtable; no member data.
//     slot 1  0x04/4   ~ALNodeFactory (D0) @ 0x25b600
//       // str vtable; bl operator_delete (0x2b36ec); return this
//     slot 2  0x08/4   Init               @ 0x25a8f4   (stub: bx lr)
//     slot 3  0x0c/4   Exit               @ 0x25a8f8   (stub: bx lr)
//     slot 4  0x10/4   CreateDraw(imp)    @ 0x24fe4c   (const)
//       // p = operator_new(0x2c, file, "", 0x1acb);
//       // ALDraw::ALDraw(p, imp, true); return p;
//     slot 5  0x14/4   GetObjectMainType  @ 0x25a8fc   (const)
//       // movw r0,#0x444e; bx lr
//
//   Static methods (mangled _ZN13ALNodeFactory…Ej — no this):
//     CreateByID  @ 0x259dfc (uint) -> void*
//     IsGroupType @ 0x259e54 (uint) -> u8
//     GetTypeName @ 0x259ea0 (uint) -> const char*
//     all three walk the static factory table (below) from the LAST element
//     down to the first, comparing element+0x04 (the type word).
//
//   The static factory table: ALNodeImp::Factories @0x72fd74 (the mangled
//   _ZN9ALNodeImp9FactoriesE), an ALArrayImp<ALNodeFactoryDefine> object:
//     vtable@+0x00, refcount@+0x04, elements@+0x08, size@+0x0c, count@+0x10.
//   The walks read the three data fields directly (movw/movt + ldr); the
//   element STRIDE is read from the size field (not assumed).
//
//   The ALArrayImp<ALNodeFactoryDefine> template helpers are NOT part of the
//   ALNodeFactory behaviour (the static table is accessed directly, not
//   through them) and are skipped here:
//     ALArrayImp<ALNodeFactoryDefine>::Release         @ 0x25b5d0
//       // cbz r0; ldr r3,[r0]; ldr r3,[r3,#0x8]; bx r3 (vtable[2] ref-release)
//     ALArrayImp<ALNodeFactoryDefine>::GetIntfClassName @ 0x25b5dc (static)
//       // movw r0,#0x4428; movt r0,#0x40; bx lr
//     ALArrayImp<ALNodeFactoryDefine>::~ALArrayImp     @ 0x25e180 (D1) /
//       @ 0x25e228 (D0)  // count=0; vtable re-point; delete elements@+0x08;
//                        // base destructor (ALRefObjectBaseImp)
//
//   Callers (context for the return-value typing): the AOD model loaders
//   (ALAssembleHandlerAod::LoadSub @ 0x2a9a64 / LoadSub5 @ 0x2a981c) call
//   CreateByID with the node-header type (header+0x08) and use the result as
//   an ALNodeImp (write result+0x58; vtable calls at +0x140/+0x110) — i.e.
//   the registered AOD types carry the createAsImp byte (element+0x0d) set.
#pragma once

#include "al_node.h"

#include <cstddef>
#include <cstdint>

namespace dgf {
namespace gfx {
namespace al {

// ALNodeFactoryDefine — one element of the node-factory table (the 32-bit
// original's ALArrayImp<ALNodeFactoryDefine> element; the stride is read from
// the array header at runtime, the 32-bit stride is 0x10).
//   32-bit layout: createFn@+0x00, type@+0x04, name@+0x08, isGroup@+0x0c,
//   createAsImp@+0x0d.
struct ALNodeFactoryDefine {
    using CreateFn = ALNode* (*)();
    CreateFn    createFn;    // @0x00 — the create function (CreateByID calls it)
    uint32_t    type;        // @0x04 — the type ID (the scan key)
    const char* name;        // @0x08 — the type name (GetTypeName's result)
    uint8_t     isGroup;     // @0x0c — IsGroupType's result (ldrb, unsigned)
    uint8_t     createAsImp; // @0x0d — non-zero: CreateByID returns node->imp
    uint8_t     _pad[3];     // pad to the 32-bit stride (0x10)
};

// NodeFactoryTable — the node-factory table data fields (the original's
// ALNodeImp::Factories @0x72fd74, the ALArrayImp<ALNodeFactoryDefine> object
// whose vtable/refcount@+0x00/+0x04 belong to the refcounted-container type,
// not to the ALNodeFactory behaviour).
struct NodeFactoryTable {
    ALNodeFactoryDefine* elements;  // @+0x08 (32-bit) — the element array
    uint32_t             size;      // @+0x0c (32-bit) — the element stride
    uint32_t             count;     // @+0x10 (32-bit) — the element count
};

// The original's ALNodeImp::Factories static (the process-global table; the
// host / test populates it).
inline NodeFactoryTable g_nodeFactories = {};

// ── Seams (declared here; defined in the host or the byte-exact test) ───────
// ALDraw_Alloc(size) — the ALDraw allocation (the original's operator
// new(size, file, func, line) variant @0x2b3938 — _ZnwjPKcS0_j — which
// CreateDraw calls with 0x2c + the ALNode.cpp diagnostics).
inline void* ALDraw_Alloc(size_t size);
// ALDraw_Construct(p, imp, flag) — the ALDraw constructor (the original's
// ALDraw::ALDraw(p, imp, true) @0x3bb58c, ALNode.cpp).
inline void ALDraw_Construct(void* p, ALNodeImp* imp, uint32_t flag);

// ALNodeFactory — the node factory (creates ALNode objects by type).
// The vtable (the Itanium ABI emits D1/D0 as slots 0/1, then the virtuals in
// declaration order) matches the original @0x44afc0 slot-for-slot:
//   [0] ~ALNodeFactory (D1)   [1] ~ALNodeFactory (D0)   [2] Init
//   [3] Exit                  [4] CreateDraw            [5] GetObjectMainType
class ALNodeFactory {
public:
    // vtable[0] @ 0x25a8e8 — ~ALNodeFactory (D1): the vtable re-point only
    // (the original has no member data; the trivial destructor matches).
    virtual ~ALNodeFactory() = default;
    // vtable[1] @ 0x25b600 — the deleting destructor (D0): D1 +
    // operator_delete(this) — the C++ `delete` emits exactly this.
    // vtable[2] @ 0x25a8f4 — Init: a stub (bx lr).
    virtual void Init() {}
    // vtable[3] @ 0x25a8f8 — Exit: a stub (bx lr).
    virtual void Exit() {}
    // vtable[4] @ 0x24fe4c — CreateDraw(imp) const:
    //   0x24fe60/66  p = operator_new(0x2c, file, "", 0x1acb);
    //   0x24fe6a/70  ALDraw::ALDraw(p, imp, true);
    //   0x24fe74     return p;
    virtual void* CreateDraw(ALNodeImp* imp) const {
        void* p = ALDraw_Alloc(0x2c);   // the 0x2c-byte ALDraw
        ALDraw_Construct(p, imp, 1);    // the ALDraw ctor (flag = true)
        return p;
    }
    // vtable[5] @ 0x25a8fc — GetObjectMainType() const: returns 0x444e
    // (no this access: movw r0,#0x444e; bx lr).
    virtual uint32_t GetObjectMainType() const { return 0x444e; }

    // ── Static methods (the original's _ZN13ALNodeFactory…Ej — no this) ────
    // CreateByID @ 0x259dfc — scan the table from the last element down to
    // the first for `type` (element+0x04). Found: call element->createFn;
    // if element+0x0d (createAsImp) == 0 return the result (a node), else
    // return *(result+4) (the node's imp). Not found / empty table: 0.
    //   0x259e04/08  i = count - 1; if (i < 0) return 0;
    //   0x259e14/1a  e = &elements[i] (stride = the size field); ldr [e,#4]
    //   0x259e1c..   cmp [e,#4], type; the do/while walks i down to 0
    //   0x259e3c     ldrb [e,#0xd]; cbnz:  r = createFn(); return *(r+4)
    //   0x259e40/46  else:                tail-call createFn(), return it
    static void* CreateByID(uint32_t type) {
        const NodeFactoryTable& t = g_nodeFactories;
        const int32_t i0 = static_cast<int32_t>(t.count - 1u);
        if (i0 < 0) return nullptr;                    // 0x259e0a: bmi → 0
        const uint8_t* base = reinterpret_cast<const uint8_t*>(t.elements);
        for (int32_t i = i0;;) {
            const ALNodeFactoryDefine* e = reinterpret_cast<const ALNodeFactoryDefine*>(
                base + static_cast<size_t>(i) * t.size);
            if (e->type == type) {
                if (e->createAsImp == 0)
                    return e->createFn();              // 0x259e40/46: bx r3
                ALNode* n = e->createFn();             // 0x259e4a: blx r3
                return n->imp;                         // 0x259e4c: ldr [r0,#4]
            }
            if (i == 0) return nullptr;                // 0x259e2e/38: i-- → 0
            --i;
        }
    }

    // IsGroupType @ 0x259e54 — the same tail-first scan; returns the matched
    // element's +0x0c byte (ldrb, unsigned); 0 on empty table / no match.
    static uint8_t IsGroupType(uint32_t type) {
        const NodeFactoryTable& t = g_nodeFactories;
        const int32_t i0 = static_cast<int32_t>(t.count - 1u);
        if (i0 < 0) return 0;                          // 0x259e62: bmi → 0
        const uint8_t* base = reinterpret_cast<const uint8_t*>(t.elements);
        for (int32_t i = i0;;) {
            const ALNodeFactoryDefine* e = reinterpret_cast<const ALNodeFactoryDefine*>(
                base + static_cast<size_t>(i) * t.size);
            if (e->type == type) return e->isGroup;    // 0x259e96: ldrb [e,#0xc]
            if (i == 0) return 0;                      // 0x259e86/90
            --i;
        }
    }

    // GetTypeName @ 0x259ea0 — the same tail-first scan; returns the matched
    // element's +0x08 char*; the empty "" constant on empty table / no match
    // (the original returns the "" literal, 0x48a858).
    static const char* GetTypeName(uint32_t type) {
        const NodeFactoryTable& t = g_nodeFactories;
        const int32_t i0 = static_cast<int32_t>(t.count - 1u);
        if (i0 < 0) return "";                         // 0x259eee: "" @0x48a858
        const uint8_t* base = reinterpret_cast<const uint8_t*>(t.elements);
        for (int32_t i = i0;;) {
            const ALNodeFactoryDefine* e = reinterpret_cast<const ALNodeFactoryDefine*>(
                base + static_cast<size_t>(i) * t.size);
            if (e->type == type) return e->name;       // 0x259ee8: ldr [e,#8]
            if (i == 0) return "";                     // 0x259ed2/dc
            --i;
        }
    }
};

}}}  // namespace dgf::gfx::al
