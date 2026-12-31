// al_node_factory_test.cpp — the byte-exact lock for ALNodeFactory
// (src/graphics/al_node_factory.h): the vtable (slots 0-5 of the original's
// @0x44afc0), the CreateDraw body (the 0x2c allocation + the ALDraw ctor
// with the true flag), the GetObjectMainType 0x444e constant, the Init/Exit
// stubs, and the three static table walks (CreateByID / IsGroupType /
// GetTypeName, the tail-first scan over the ALNodeImp::Factories table).
//
// The ALDraw allocation/ctor seams are the recording fixtures (the port is
// unbound in the live host for now).

#include "../src/graphics/al_node_factory.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <stdexcept>

// The fixture state (the seams record here).
static size_t g_allocSize = 0;
static size_t g_allocCalls = 0;
static void*  g_allocResult = nullptr;

static void*  g_ctorP = nullptr;
static dgf::gfx::al::ALNodeImp* g_ctorImp = nullptr;
static uint32_t   g_ctorFlag = 0;
static int    g_ctorCalls = 0;

// The seam fixtures live in dgf::gfx::al (matching the header's seam
// declarations; the host binds the real ones in al_seams_host.h later).
namespace dgf {
namespace gfx {
namespace al {

// The ALDraw allocation seam (recording fixture).
inline void* ALDraw_Alloc(size_t size) {
    g_allocSize = size;
    g_allocCalls++;
    g_allocResult = std::calloc(1, size);
    return g_allocResult;
}
// The ALDraw ctor seam (recording fixture).
inline void ALDraw_Construct(void* p, ALNodeImp* imp, uint32_t flag) {
    g_ctorP = p;
    g_ctorImp = imp;
    g_ctorFlag = flag;
    g_ctorCalls++;
}

}}}  // namespace dgf::gfx::al

using namespace dgf::gfx;
using namespace dgf::gfx::al;


// The createFn fixtures (the element's create function, the original's
// element+0x00 code pointer, called by CreateByID).
static ALNode     g_nodeA{};    // createAsImp=1 result (imp extracted)
static ALNode     g_nodeB{};    // createAsImp=0 result (returned as-is)
static ALNode     g_nodeLast{};
static int    g_createCalls = 0;

static ALNode* createFnA() { ++g_createCalls; return &g_nodeA; }
static ALNode* createFnB() { ++g_createCalls; return &g_nodeB; }
static ALNode* createFnLast() { ++g_createCalls; return &g_nodeLast; }

static void resetSeams() {
    g_allocSize = 0; g_allocCalls = 0; g_allocResult = nullptr;
    g_ctorP = nullptr; g_ctorImp = nullptr; g_ctorFlag = 0; g_ctorCalls = 0;
    g_createCalls = 0;
    g_nodeFactories = {};
}

// The vptr read (memcpy, C++17 — no std::bit_cast).
static const void* vtablePtrOf(const ALNodeFactory& f) {
    const void* ptr;
    std::memcpy(&ptr, &f, sizeof ptr);
    return ptr;
}

// ── 1. The vtable: the slot order of the original's @0x44afc0 ───────────────
// Slots are locked by BEHAVIOUR (this compiler encodes virtual pmf addresses
// as indices, not raw addresses, so address-compare is not portable):
//   vt[0] D1, vt[1] D0 (distinct), vt[2]/vt[3] Init/Exit (no-op stubs),
//   vt[4] CreateDraw (the 0x2c alloc + ctor(imp,true)),
//   vt[5] GetObjectMainType (0x444e).
static void test_vtable() {
    ALNodeFactory f;
    ALNodeImp imp{};

    const void* vptr = vtablePtrOf(f);
    const void* const* vt = reinterpret_cast<const void* const*>(vptr);
    if (vt[0] == nullptr || vt[1] == nullptr)
        throw std::runtime_error("vtable: D1/D0 slots empty");
    if (vt[0] == vt[1])
        throw std::runtime_error("vtable: D1 and D0 must be distinct");
    // Slot 5 (GetObjectMainType, 0x25a8fc): the 0x444e constant, called
    // through the vtable.
    const uint32_t mainType =
        reinterpret_cast<uint32_t (*)(ALNodeFactory*)>(const_cast<void*>(vt[5]))(&f);
    if (mainType != 0x444e)
        throw std::runtime_error("vtable: slot 5 must return 0x444e");

    // Slot 4 (CreateDraw, 0x24fe4c): the 0x2c alloc + the ctor (imp, true),
    // called through the vtable.
    resetSeams();
    void* p = reinterpret_cast<void* (*)(ALNodeFactory*, ALNodeImp*)>(
        const_cast<void*>(vt[4]))(&f, &imp);
    if (g_allocCalls != 1 || g_allocSize != 0x2c)
        throw std::runtime_error("vtable: slot 4 must alloc 0x2c once");
    if (g_ctorCalls != 1 || g_ctorP != p || g_ctorImp != &imp || g_ctorFlag != 1)
        throw std::runtime_error("vtable: slot 4 must ctor (p, imp, 1)");
    std::free(p);

    // Slots 2/3 (Init/Exit, the bx lr stubs): virtual no-ops.
    resetSeams();
    reinterpret_cast<void (*)(ALNodeFactory*)>(const_cast<void*>(vt[2]))(&f);
    reinterpret_cast<void (*)(ALNodeFactory*)>(const_cast<void*>(vt[3]))(&f);
    if (g_allocCalls != 0 || g_ctorCalls != 0 || g_createCalls != 0)
        throw std::runtime_error("vtable: Init/Exit must be no-ops");
}

// ── 2. CreateDraw (0x24fe4c): the direct (non-virtual) form ────────────────
static void test_createdraw() {
    ALNodeFactory f;
    ALNodeImp imp{};

    resetSeams();
    void* p = f.CreateDraw(&imp);
    if (g_allocCalls != 1) throw std::runtime_error("CreateDraw: one alloc");
    if (g_allocSize != 0x2c)
        throw std::runtime_error("CreateDraw: the ALDraw is 0x2c bytes");
    if (g_allocResult != p)
        throw std::runtime_error("CreateDraw: returns the alloc result");
    if (g_ctorCalls != 1) throw std::runtime_error("CreateDraw: one ctor");
    if (g_ctorP != p) throw std::runtime_error("CreateDraw: ctor on the alloc");
    if (g_ctorImp != &imp) throw std::runtime_error("CreateDraw: ctor imp arg");
    if (g_ctorFlag != 1)
        throw std::runtime_error("CreateDraw: the ctor flag is true (1)");
    std::free(p);

    // const-ness: CreateDraw is a const member (the original's _ZNK…).
    const ALNodeFactory cf;
    resetSeams();
    void* p2 = cf.CreateDraw(&imp);
    if (p2 != g_allocResult || g_allocSize != 0x2c)
        throw std::runtime_error("CreateDraw: const form");
    std::free(p2);
}

// ── 3. The table walks: CreateByID / IsGroupType / GetTypeName ─────────────
static void test_table_walks() {
    // Empty table: all three return the not-found values.
    resetSeams();
    if (ALNodeFactory::CreateByID(0x1234) != nullptr)
        throw std::runtime_error("CreateByID: empty table -> null");
    if (ALNodeFactory::IsGroupType(0x1234) != 0)
        throw std::runtime_error("IsGroupType: empty table -> 0");
    if (std::strcmp(ALNodeFactory::GetTypeName(0x1234), "") != 0)
        throw std::runtime_error("GetTypeName: empty table -> \"\"");

    // Two entries (stride = sizeof(ALNodeFactoryDefine)):
    //   [0] type 0xA5, name "first",  isGroup 1, createAsImp 1 (createFnA)
    //   [1] type 0xB7, name "second", isGroup 0xAB, createAsImp 0 (createFnB)
    ALNodeImp impA{}; g_nodeA.imp = &impA;
    ALNodeFactoryDefine elems[2] = {
        {createFnA, 0xA5, "first", 1, 1, {0, 0, 0}},
        {createFnB, 0xB7, "second", 0xAB, 0, {0, 0, 0}},
    };
    g_nodeFactories.elements = elems;
    g_nodeFactories.size = sizeof(ALNodeFactoryDefine);
    g_nodeFactories.count = 2;

    // CreateByID: the createAsImp=1 entry returns the node's imp (the
    // original's ldr r0,[r0,#4]).
    if (ALNodeFactory::CreateByID(0xA5) != &impA)
        throw std::runtime_error("CreateByID: createAsImp=1 -> node->imp");
    // CreateByID: the createAsImp=0 entry returns the raw createFn result.
    if (ALNodeFactory::CreateByID(0xB7) != &g_nodeB)
        throw std::runtime_error("CreateByID: createAsImp=0 -> the node");
    if (g_createCalls != 2)
        throw std::runtime_error("CreateByID: one createFn call per lookup");
    // CreateByID: no match -> null (no createFn call).
    g_createCalls = 0;
    if (ALNodeFactory::CreateByID(0xEE) != nullptr)
        throw std::runtime_error("CreateByID: no match -> null");
    if (g_createCalls != 0)
        throw std::runtime_error("CreateByID: no createFn call on no match");

    // IsGroupType: the matched element's +0x0c byte (both values).
    if (ALNodeFactory::IsGroupType(0xA5) != 1)
        throw std::runtime_error("IsGroupType: element 0 -> 1");
    if (ALNodeFactory::IsGroupType(0xB7) != 0xAB)
        throw std::runtime_error("IsGroupType: element 1 -> 0xAB");
    if (ALNodeFactory::IsGroupType(0xEE) != 0)
        throw std::runtime_error("IsGroupType: no match -> 0");

    // GetTypeName: the matched element's +0x08 name; "" on no match.
    if (std::strcmp(ALNodeFactory::GetTypeName(0xA5), "first") != 0)
        throw std::runtime_error("GetTypeName: element 0 name");
    if (std::strcmp(ALNodeFactory::GetTypeName(0xB7), "second") != 0)
        throw std::runtime_error("GetTypeName: element 1 name");
    if (std::strcmp(ALNodeFactory::GetTypeName(0xEE), "") != 0)
        throw std::runtime_error("GetTypeName: no match -> \"\"");
}

// ── 4. The tail-first scan order (last matching element wins) ───────────────
static void test_tail_first() {
    // Three entries, type 0x99 at index 0 and 2: the LAST (index 2) must win.
    ALNodeImp impLast{}; g_nodeLast.imp = &impLast;
    ALNodeFactoryDefine elems[3] = {
        {createFnB, 0x99, "dup-first", 7, 0, {0, 0, 0}},
        {createFnA, 0x42, "middle", 0, 0, {0, 0, 0}},
        {createFnLast, 0x99, "dup-last", 9, 1, {0, 0, 0}},
    };
    g_nodeFactories.elements = elems;
    g_nodeFactories.size = sizeof(ALNodeFactoryDefine);
    g_nodeFactories.count = 3;

    if (ALNodeFactory::CreateByID(0x99) != &impLast)
        throw std::runtime_error("tail-first: CreateByID must take the last match");
    if (ALNodeFactory::IsGroupType(0x99) != 9)
        throw std::runtime_error("tail-first: IsGroupType must take the last match");
    if (std::strcmp(ALNodeFactory::GetTypeName(0x99), "dup-last") != 0)
        throw std::runtime_error("tail-first: GetTypeName must take the last match");

    // The match at index 0 (the walk must reach the first element).
    if (std::strcmp(ALNodeFactory::GetTypeName(0x42), "middle") != 0)
        throw std::runtime_error("tail-first: the middle element is reachable");
    if (ALNodeFactory::CreateByID(0x99) != &impLast)
        throw std::runtime_error("tail-first: re-lookup stable");
}

// ── 5. The stride is read from the array header (not assumed) ───────────────
static void test_stride_from_header() {
    // Double the stride: the elements sit at 2*sizeof(element) apart, and the
    // table's size field says so. The original reads the stride from the size
    // field (ldr r5,[r2,#0x80]) — the port must too.
    ALNodeImp impA{}; g_nodeA.imp = &impA;
    uint8_t storage[sizeof(ALNodeFactoryDefine) * 2 * 2] = {0};
    ALNodeFactoryDefine* e0 = reinterpret_cast<ALNodeFactoryDefine*>(storage);
    ALNodeFactoryDefine* e1 = e0 + 2;
    *e0 = ALNodeFactoryDefine{createFnA, 0x11, "stride-a", 3, 1, {0, 0, 0}};
    *e1 = ALNodeFactoryDefine{createFnB, 0x22, "stride-b", 0x5C, 0, {0, 0, 0}};

    g_nodeFactories.elements = e0;
    g_nodeFactories.size = sizeof(ALNodeFactoryDefine) * 2;
    g_nodeFactories.count = 2;

    if (ALNodeFactory::CreateByID(0x11) != &impA)
        throw std::runtime_error("stride: element 0 (custom stride) -> imp");
    if (ALNodeFactory::CreateByID(0x22) != &g_nodeB)
        throw std::runtime_error("stride: element 1 (custom stride)");
    if (ALNodeFactory::IsGroupType(0x22) != 0x5C)
        throw std::runtime_error("stride: IsGroupType element 1");
    if (std::strcmp(ALNodeFactory::GetTypeName(0x11), "stride-a") != 0)
        throw std::runtime_error("stride: GetTypeName element 0");
    if (std::strcmp(ALNodeFactory::GetTypeName(0x22), "stride-b") != 0)
        throw std::runtime_error("stride: GetTypeName element 1");
}

// ── 6. The destructor (D0, 0x25b600): the vtable re-point + operator_delete ─
static void test_destructor() {
    // A heap object: `delete` runs the D0 (D1's vtable re-point +
    // operator_delete). The class has no member data (the D1 body is the
    // re-point only) — a clean delete is the lock.
    for (int i = 0; i < 16; ++i) {
        ALNodeFactory* f = new ALNodeFactory();
        f->Init();
        f->Exit();
        if (f->GetObjectMainType() != 0x444e)
            throw std::runtime_error("destructor: GetObjectMainType before delete");
        delete f;
    }
}

int main() {
    resetSeams();
    test_vtable();
    printf("[PASS] vtable\n");
    test_createdraw();
    printf("[PASS] createdraw\n");
    test_table_walks();
    printf("[PASS] table_walks\n");
    test_tail_first();
    printf("[PASS] tail_first\n");
    test_stride_from_header();
    printf("[PASS] stride_from_header\n");
    test_destructor();
    printf("[PASS] destructor\n");
    printf("al_node_factory_test: all tests passed\n");
    return 0;
}
