// al_widget_imp_test.cpp — the byte-exact lock for ALWidgetImp
// (src/graphics/al_widget_imp.h): the vtable (the port's 31 slots, mirroring
// the original's own virtuals of @0x47e838), the 4-arg ctor (the base-ctor
// call, the type-table field, the five array inits, the master-list scan,
// the pad / pointing-device tail), the CreateIntf 0x8 alloc + setup, the
// D1 destructor (GlobalUseCount-- + the seven array re-points + the base
// D1), SetScene / SetScreen / AddCollision, GetCursor, SetOwner,
// Add/RemovePadMoveWidget, CursorRectRefresh, AddFitCollision /
// FitCollisionRefresh, DoEnter / DoExit, SetFocus / SetRemoveStateImpFunc /
// AddState(2), the 16 script stubs, and the EntryRemove*ScriptFunc trio.
//
// The AL* seams are the recording fixtures (the port is unbound in the live
// host for now).

#include "../src/graphics/al_widget_imp.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <stdexcept>
#include <vector>
#include <unordered_map>
#include <unordered_set>

// ── The fixture state (the seams record here) ───────────────────────────────
static dgf::gfx::al::ALWidgetGlobal g_global{};
static dgf::gfx::al::ALWidgetGlobal* g_globalPtr = &g_global;
static const char* g_typeTableName = "TYPE_TABLE";
static const char* g_typeTable = g_typeTableName;

static int    g_baseCtorCalls = 0;
static void*  g_baseCtorSelf = nullptr;
static void*  g_baseCtorBind = nullptr;
static void*  g_baseCtorDraw = nullptr;

static int    g_allocCalls = 0;
static size_t g_allocSize = 0;
static uint32_t g_allocLine = 0;
static void*  g_lastAlloc = nullptr;
static int    g_freeCalls = 0;
static void*  g_lastFree = nullptr;
static int    g_freeArrayCalls = 0;
static void*  g_lastFreeArray = nullptr;
static std::unordered_set<void*> g_freeable;  // std::free-able fixture buffers

static int    g_arrD1Calls = 0;
static void*  g_arrD1Last = nullptr;
static int    g_groupD1Calls = 0;
static void*  g_groupD1Self = nullptr;

static int    g_addCalls = 0;
static void*  g_addArr = nullptr;
static void*  g_addA = nullptr;
static void*  g_addB = nullptr;
static bool   g_addFail = false;
static int    g_removeCalls = 0;
static void*  g_removeArr = nullptr;
static uint32_t g_removeIndex = 0;
// The array backing stores (the Add/Remove seams grow real element buffers):
struct ArrayBack { std::vector<char> buf; };
static std::unordered_map<void*, ArrayBack> g_arrayBacks;

static int    g_setSceneCalls = 0;
static void*  g_setSceneSelf = nullptr;
static void*  g_setSceneScene = nullptr;
static int    g_setScreenCalls = 0;
static void*  g_setScreenSelf = nullptr;
static void*  g_setScreenScreen = nullptr;
static int    g_addCollisionCalls = 0;
static void*  g_addCollisionSelf = nullptr;
static void*  g_addCollisionCol = nullptr;

static int    g_setDispCalls = 0;
static void*  g_setDispNode = nullptr;
static uint32_t g_setDispOn = 0;

static dgf::gfx::al::ALWidgetImp* g_groupMaster = nullptr;
static int    g_groupMasterCalls = 0;
static uint32_t g_isCompose = 0;
static int    g_isComposeCalls = 0;

static int    g_addRefCalls = 0;
static void*  g_addRefSelf = nullptr;
static int    g_releaseCalls = 0;
static void*  g_releaseSelf = nullptr;

static int    g_getOwnerCalls = 0;
static void*  g_getOwnerSelf = nullptr;
static void*  g_getOwnerResult = nullptr;
static int    g_v181Calls = 0;
static void*  g_v181Owner = nullptr;
static void*  g_v181W = nullptr;
static int    g_v180Calls = 0;
static void*  g_v180Owner = nullptr;
static void*  g_v180W = nullptr;
static int    g_composeAddOwnerCalls = 0;
static void*  g_composeAddOwnerO = nullptr;
static void*  g_composeAddOwnerW = nullptr;
static int    g_fn24bee8Calls = 0;
static void*  g_fn24bee8Self = nullptr;

static int    g_padC4Calls = 0;
static void*  g_padC4Pad = nullptr;
static void*  g_padC4W = nullptr;
static int    g_padMsgCalls = 0;
static void*  g_padMsgPad = nullptr;
static void*  g_padMsgW = nullptr;
static int32_t g_padMsgId = 0;
static int    g_padV3Calls = 0;
static void*  g_padV3Pad = nullptr;

static int    g_colAttrCalls = 0;
static void*  g_colAttrCol = nullptr;
static uint32_t g_colAttrAttr = 0;
static int    g_cmSetTargetCalls = 0;
static void*  g_cmSetTargetCm = nullptr;
static uint32_t g_cmSetTargetA = 0;
static uint32_t g_cmSetTargetB = 0;
static void*  g_cmInstance = nullptr;
static void*  g_cmInstance2 = nullptr;
static int    g_cmCreateCalls = 0;
static void*  g_cmCreateResult = nullptr;
static int    g_colCreateCalls = 0;
static void*  g_colCreateP = nullptr;
static uint32_t g_colCreateType = 0;
static void*  g_colCreateStatic = nullptr;
static void*  g_colCreateMgr = nullptr;

static uint16_t g_fitRect[4] = {0, 0, 0, 0};
static int    g_fitUpdateCalls = 0;
static void*  g_fitUpdateCol = nullptr;
static int16_t g_fitUpdateRect[4] = {0, 0, 0, 0};
static int    g_doClickCalls = 0;
static void*  g_doClickW = nullptr;
static void*  g_doClickArg = nullptr;
static int16_t g_doClickRect[4] = {0, 0, 0, 0};

static int    g_state154Calls = 0;
static void*  g_state154W = nullptr;
static void*  g_state154A = nullptr;
static void*  g_state154B = nullptr;
static int    g_state159Calls = 0;
static void*  g_state159W = nullptr;
static void*  g_state159A = nullptr;
static void*  g_state159B = nullptr;
static int    g_state161Calls = 0;
static void*  g_state161W = nullptr;
static uint32_t g_state161V = 0;

static int    g_fitV176Calls = 0;
static void*  g_fitV176Self = nullptr;
static int    g_setSkinCalls = 0;
static void*  g_setSkinSelf = nullptr;
static void*  g_setSkinMaster = nullptr;
static int    g_createPdCalls = 0;
static void*  g_pointingDevice = nullptr;
static int    g_setPdCalls = 0;
static void*  g_setPdDevice = nullptr;

static int    g_intfV1Calls = 0;
static void*  g_intfV1Intf = nullptr;

// The DoEnter / DoExit tail-function fixtures.
static int    g_enterCalls = 0;
static void*  g_enterA0 = nullptr;
static void*  g_enterA1 = nullptr;
static void enterFn(void* a0, void* a1) {
    g_enterCalls++;
    g_enterA0 = a0;
    g_enterA1 = a1;
}
static int    g_exitCalls = 0;
static void*  g_exitA0 = nullptr;
static void*  g_exitA1 = nullptr;
static void exitFn(void* a0, void* a1) {
    g_exitCalls++;
    g_exitA0 = a0;
    g_exitA1 = a1;
}

// A TestWidget: a subclass so the cursor/master objects can RECORD the
// port's virtual dispatches (DoResize / DoDecisionFinish) that the port's
// own bx lr stubs cannot.
struct TestWidget : public dgf::gfx::al::ALWidgetImp {
    int doResizeCalls = 0;
    void* doResizeArg = nullptr;
    int doDecisionFinishCalls = 0;
    bool stateFlip = false;
    TestWidget(void* owner, uint32_t type, void* draw, void* bind)
        : dgf::gfx::al::ALWidgetImp(owner, type, draw, bind) {}
    void DoResize(void* w) override {
        doResizeCalls++;
        doResizeArg = w;
        if (stateFlip) stateCur = 9;
    }
    void DoDecisionFinish() override { doDecisionFinishCalls++; }
};

// The seam fixtures live in dgf::gfx::al (matching the header's declarations;
// the host binds the real ones later).
namespace dgf {
namespace gfx {
namespace al {

void ALWidgetBase_Ctor(void* self, void* bind, void* drawFunc) {
    g_baseCtorCalls++;
    g_baseCtorSelf = self;
    g_baseCtorBind = bind;
    g_baseCtorDraw = drawFunc;
    auto* w = (ALWidgetImp*)self;
    w->arr0.vtable = ALWidgetArray_Base1_Vtable();
    w->arr0b.vtable = ALWidgetArray_Base1_Vtable();
}
void* ALWidgetImp_TypeTable() { return (void*)g_typeTable; }
ALWidgetGlobal& ALWidgetImp_Global() { return *g_globalPtr; }
const void* ALWidgetArray_Base1_Vtable() { return (const void*)0x404350; }
const void* ALWidgetArray_1_Vtable() { return (const void*)0x433558; }
const void* ALWidgetArray_23_Vtable() { return (const void*)0x47b290; }
const void* ALWidgetArray_4_Vtable() { return (const void*)0x47b2c8; }
const void* ALWidgetArray_5_Vtable() { return (const void*)0x47b300; }
const void* ALWidgetArray_Base0_Vtable() { return (const void*)0x47b220; }
const void* ALWidgetArray_Base0b_Vtable() { return (const void*)0x47b258; }
const void* ALWidgetBase_D1_Vtable() { return (const void*)0x47dc60; }

void* ALWidget_Alloc(size_t size, uint32_t line) {
    g_allocCalls++;
    g_allocSize = size;
    g_allocLine = line;
    // The 0x8 request is the 2-word intf buffer; the port's ALWidgetIntf is
    // 16 bytes (two 64-bit words), so round the backing store up to 16.
    void* p = std::calloc(1, size < 16 ? 16 : size);
    g_lastAlloc = p;
    g_freeable.insert(p);
    return p;
}
void ALWidget_Free(void* p) {
    g_freeCalls++;
    g_lastFree = p;
    if (g_freeable.count(p)) { g_freeable.erase(p); std::free(p); }
}
void ALWidget_FreeArray(void* p) {
    g_freeArrayCalls++;
    g_lastFreeArray = p;
    if (g_freeable.count(p)) { g_freeable.erase(p); std::free(p); }
}
void ALGroupNodeImp_D1(void* self) { g_groupD1Calls++; g_groupD1Self = self; }
void ALRefObjectBaseImp_D1(void* subobj) { g_arrD1Calls++; g_arrD1Last = subobj; }

void* ALArrayBase_Add(void* arr, void* a, void* b) {
    g_addCalls++;
    g_addArr = arr;
    g_addA = a;
    g_addB = b;
    if (g_addFail) return nullptr;
    auto* al = (ALWidgetArray*)arr;
    auto it = g_arrayBacks.find(arr);
    if (it == g_arrayBacks.end()) {
        it = g_arrayBacks.emplace(arr, ArrayBack{}).first;
        size_t cap = 4;
        it->second.buf.resize(cap * al->stride);
        al->elements = it->second.buf.data();
        al->cap = cap;
    }
    if (al->count >= al->cap) {
        size_t ncap = al->cap * 2;
        it->second.buf.resize(ncap * al->stride);
        al->elements = it->second.buf.data();
        al->cap = ncap;
    }
    al->count++;
    return (char*)al->elements + (al->count - 1) * al->stride;
}
void ALArrayBase_Remove(void* arr, uint32_t index) {
    g_removeCalls++;
    g_removeArr = arr;
    g_removeIndex = index;
    auto* al = (ALWidgetArray*)arr;
    auto it = g_arrayBacks.find(arr);
    if (it == g_arrayBacks.end() || al->elements == nullptr) return;
    char* base = (char*)al->elements;
    std::memmove(base + (size_t)index * al->stride,
                 base + (size_t)(index + 1) * al->stride,
                 (al->count - index - 1) * al->stride);
    al->count--;
}

void ALNodeImp_SetScene(void* self, void* scene) {
    g_setSceneCalls++;
    g_setSceneSelf = self;
    g_setSceneScene = scene;
    ((ALWidgetImp*)self)->scene = scene;
}
void ALNodeImp_SetScreen(void* self, void* screen) {
    g_setScreenCalls++;
    g_setScreenSelf = self;
    g_setScreenScreen = screen;
    auto* w = (ALWidgetImp*)self;
    if (w->modelMat != nullptr) w->modelMat->screenHolder = screen;
}
void ALNodeImp_AddCollision(void* self, void* col) {
    g_addCollisionCalls++;
    g_addCollisionSelf = self;
    g_addCollisionCol = col;
}
void ALNodeImp_SetDisp(void* self, uint32_t on) {
    g_setDispCalls++;
    g_setDispNode = self;
    g_setDispOn = on;
}
const ALWidgetImp* ALNodeImp_GetGroupMaster(const void* self) {
    (void)self;
    g_groupMasterCalls++;
    return g_groupMaster;
}
uint32_t ALWidgetBase_IsCompose(const void* self) {
    (void)self;
    g_isComposeCalls++;
    return g_isCompose;
}
void ALRefObject_AddRef(void* self) { g_addRefCalls++; g_addRefSelf = self; }
void ALRefObject_Release(void* self) { g_releaseCalls++; g_releaseSelf = self; }
void* ALWidgetImp_GetOwner(void* self) {
    g_getOwnerCalls++;
    g_getOwnerSelf = self;
    return g_getOwnerResult;
}
void ALWidgetNode_V181(void* owner, void* w) {
    g_v181Calls++;
    g_v181Owner = owner;
    g_v181W = w;
}
void ALWidgetNode_V180(void* owner, void* w) {
    g_v180Calls++;
    g_v180Owner = owner;
    g_v180W = w;
}
void ALCompose_AddOwner(void* owner, void* w) {
    g_composeAddOwnerCalls++;
    g_composeAddOwnerO = owner;
    g_composeAddOwnerW = w;
}
void ALWidgetImp_Fn24bee8(void* self) { g_fn24bee8Calls++; g_fn24bee8Self = self; }
void ALPad_Fn2f06c4(void* pad, void* w) {
    g_padC4Calls++;
    g_padC4Pad = pad;
    g_padC4W = w;
}
void ALPad_AddMessageTarget(void* pad, void* w, int32_t id) {
    g_padMsgCalls++;
    g_padMsgPad = pad;
    g_padMsgW = w;
    g_padMsgId = id;
}
void ALPad_V3(void* pad) { g_padV3Calls++; g_padV3Pad = pad; }
void ALCollision_SetAttribute(void* col, uint32_t attr) {
    g_colAttrCalls++;
    g_colAttrCol = col;
    g_colAttrAttr = attr;
}
void ALCollisionManager_SetTargetAttribute(void* cm, uint32_t a, uint32_t b) {
    g_cmSetTargetCalls++;
    g_cmSetTargetCm = cm;
    g_cmSetTargetA = a;
    g_cmSetTargetB = b;
}
void* ALCollisionManager_Instance() { return g_cmInstance; }
void* ALCollisionManager_Instance2() { return g_cmInstance2; }
void* ALCollisionManager_Create() {
    g_cmCreateCalls++;
    return g_cmCreateResult;
}
void ALCollision_Create(void* p, uint32_t type, void* static34ec, void* mgr) {
    g_colCreateCalls++;
    g_colCreateP = p;
    g_colCreateType = type;
    g_colCreateStatic = static34ec;
    g_colCreateMgr = mgr;
}
void* ALCollision_Static34ec() { return (void*)0x730034ec; }
uint32_t ALCollision_Static372c() { return 0x7300372c; }
const uint16_t* ALFitCollision_RectStatic() { return g_fitRect; }
uint32_t ALFitCollision_Vtable() { return 0x461490; }
void ALFitCollision_UpdateRect(void* fitCol, const int16_t* rect) {
    g_fitUpdateCalls++;
    g_fitUpdateCol = fitCol;
    std::memcpy(g_fitUpdateRect, rect, sizeof g_fitUpdateRect);
}
void ALWidgetImp_DoClick(void* w, const int16_t* rect, void* arg) {
    g_doClickCalls++;
    g_doClickW = w;
    g_doClickArg = arg;
    std::memcpy(g_doClickRect, rect, sizeof g_doClickRect);
}
void ALWidgetImp_State154(void* w, void* a, void* b) {
    g_state154Calls++;
    g_state154W = w;
    g_state154A = a;
    g_state154B = b;
}
void ALWidgetImp_State159(void* w, void* a, void* b) {
    g_state159Calls++;
    g_state159W = w;
    g_state159A = a;
    g_state159B = b;
}
void ALWidgetImp_State161(void* w, uint32_t v) {
    g_state161Calls++;
    g_state161W = w;
    g_state161V = v;
}
void ALWidgetImp_FitV176(void* self) { g_fitV176Calls++; g_fitV176Self = self; }
void ALWidgetSkin_SetSkin(void* self, void* master) {
    g_setSkinCalls++;
    g_setSkinSelf = self;
    g_setSkinMaster = master;
}
void ALWidgetImp_CreatePointingDeviceNode() { g_createPdCalls++; }
void* ALPointingDevice_GetDevice() { return g_pointingDevice; }
void ALWidgetImp_SetPointingDevice(void* device) {
    g_setPdCalls++;
    g_setPdDevice = device;
}
const char* ALWidgetImp_IntfName0() { return "I0"; }
const char* ALWidgetImp_IntfName1() { return "I1"; }
void ALWidgetIntf_V1(void* intf) { g_intfV1Calls++; g_intfV1Intf = intf; }

}}}  // namespace dgf::gfx::al

using namespace dgf::gfx;
using namespace dgf::gfx::al;

// A fixture-owned freeable element buffer (registered so the D1's FreeArray
// seam really frees it).
static char* newArrayBuf(size_t n) {
    char* p = (char*)std::malloc(n);
    std::memset(p, 0, n);
    g_freeable.insert(p);
    return p;
}

static void resetSeams() {
    g_global = {};
    g_typeTable = g_typeTableName;
    g_baseCtorCalls = 0; g_baseCtorSelf = nullptr; g_baseCtorBind = nullptr;
    g_baseCtorDraw = nullptr;
    g_allocCalls = 0; g_allocSize = 0; g_allocLine = 0; g_lastAlloc = nullptr;
    g_freeCalls = 0; g_lastFree = nullptr;
    g_freeArrayCalls = 0; g_lastFreeArray = nullptr;
    g_arrD1Calls = 0; g_arrD1Last = nullptr;
    g_groupD1Calls = 0; g_groupD1Self = nullptr;
    g_addCalls = 0; g_addArr = nullptr; g_addA = nullptr; g_addB = nullptr;
    g_addFail = false;
    g_removeCalls = 0; g_removeArr = nullptr; g_removeIndex = 0;
    g_arrayBacks.clear();
    g_setSceneCalls = 0; g_setSceneSelf = nullptr; g_setSceneScene = nullptr;
    g_setScreenCalls = 0; g_setScreenSelf = nullptr; g_setScreenScreen = nullptr;
    g_addCollisionCalls = 0; g_addCollisionSelf = nullptr; g_addCollisionCol = nullptr;
    g_setDispCalls = 0; g_setDispNode = nullptr; g_setDispOn = 0;
    g_groupMaster = nullptr; g_groupMasterCalls = 0;
    g_isCompose = 0; g_isComposeCalls = 0;
    g_addRefCalls = 0; g_addRefSelf = nullptr;
    g_releaseCalls = 0; g_releaseSelf = nullptr;
    g_getOwnerCalls = 0; g_getOwnerSelf = nullptr; g_getOwnerResult = nullptr;
    g_v181Calls = 0; g_v181Owner = nullptr; g_v181W = nullptr;
    g_v180Calls = 0; g_v180Owner = nullptr; g_v180W = nullptr;
    g_composeAddOwnerCalls = 0; g_composeAddOwnerO = nullptr; g_composeAddOwnerW = nullptr;
    g_fn24bee8Calls = 0; g_fn24bee8Self = nullptr;
    g_padC4Calls = 0; g_padC4Pad = nullptr; g_padC4W = nullptr;
    g_padMsgCalls = 0; g_padMsgPad = nullptr; g_padMsgW = nullptr; g_padMsgId = 0;
    g_padV3Calls = 0; g_padV3Pad = nullptr;
    g_colAttrCalls = 0; g_colAttrCol = nullptr; g_colAttrAttr = 0;
    g_cmSetTargetCalls = 0; g_cmSetTargetCm = nullptr; g_cmSetTargetA = 0; g_cmSetTargetB = 0;
    g_cmInstance = nullptr; g_cmInstance2 = nullptr;
    g_cmCreateCalls = 0; g_cmCreateResult = nullptr;
    g_colCreateCalls = 0; g_colCreateP = nullptr; g_colCreateType = 0;
    g_colCreateStatic = nullptr; g_colCreateMgr = nullptr;
    g_fitRect[0] = g_fitRect[1] = g_fitRect[2] = g_fitRect[3] = 0;
    g_fitUpdateCalls = 0; g_fitUpdateCol = nullptr;
    g_doClickCalls = 0; g_doClickW = nullptr; g_doClickArg = nullptr;
    g_state154Calls = 0; g_state154W = g_state154A = g_state154B = nullptr;
    g_state159Calls = 0; g_state159W = g_state159A = g_state159B = nullptr;
    g_state161Calls = 0; g_state161W = nullptr; g_state161V = 0;
    g_fitV176Calls = 0; g_fitV176Self = nullptr;
    g_setSkinCalls = 0; g_setSkinSelf = nullptr; g_setSkinMaster = nullptr;
    g_createPdCalls = 0; g_pointingDevice = nullptr;
    g_setPdCalls = 0; g_setPdDevice = nullptr;
    g_intfV1Calls = 0; g_intfV1Intf = nullptr;
    g_enterCalls = 0; g_enterA0 = g_enterA1 = nullptr;
    g_exitCalls = 0; g_exitA0 = g_exitA1 = nullptr;
}

// The vptr read (memcpy, C++17 — no std::bit_cast).
static const void* vtablePtrOf(const ALWidgetImp& w) {
    const void* ptr;
    std::memcpy(&ptr, &w, sizeof ptr);
    return ptr;
}

// ── 1. The vtable: the port's 31 slots, locked by BEHAVIOUR ─────────────────
static void test_vtable() {
    ALWidgetImp w(nullptr, 0x11, nullptr, nullptr);
    const void* vptr = vtablePtrOf(w);
    const void* const* vt = reinterpret_cast<const void* const*>(vptr);
    // The port's 31 slots: D1/D0 + 29 virtuals in the original slot order.
    for (int i = 0; i < 31; i++)
        if (vt[i] == nullptr)
            throw std::runtime_error("vtable: a slot is empty");
    if (vt[0] == vt[1])
        throw std::runtime_error("vtable: D1 and D0 must be distinct");

    // Slot 2 (CreateIntf, original slot 0 @ 0x35bd04), called through the
    // vtable.
    resetSeams();
    ALWidgetImp w2(nullptr, 0x11, nullptr, nullptr);
    void* p = reinterpret_cast<void* (*)(const ALWidgetImp*)>(
        const_cast<void*>(vt[2]))(&w2);
    if (g_allocCalls != 1 || g_allocSize != 8 || g_allocLine != 0x7d2)
        throw std::runtime_error("vtable: slot 2 must alloc 8 @ line 0x7d2");
    if (w2.intf != p)
        throw std::runtime_error("vtable: slot 2 must store the intf");
    std::free(p);

    // Slot 5 (GetObjectType, original slot 64 @ 0x366a34): the constant.
    uint32_t t = reinterpret_cast<uint32_t (*)(const ALWidgetImp*)>(
        const_cast<void*>(vt[5]))(&w);
    if (t != 0x20204457)
        throw std::runtime_error("vtable: slot 5 must return 0x20204457");

    // Slot 3 (GetIntfClassName, original slot 10 @ 0x366a28).
    const char* name = reinterpret_cast<const char* (*)(const ALWidgetImp*)>(
        const_cast<void*>(vt[3]))(&w);
    if (name != (const char*)g_typeTable)
        throw std::runtime_error("vtable: slot 3 must return the type table");

    // Slot 29 (AddFitCollision, original slot 177 @ 0x35bbf4).
    resetSeams();
    ALWidgetImp w3(nullptr, 0x11, nullptr, nullptr);
    g_cmInstance2 = (void*)0x1;
    reinterpret_cast<void (*)(ALWidgetImp*, uint32_t)>(
        const_cast<void*>(vt[29]))(&w3, 0xAB);
    if (g_allocCalls != 1 || g_allocSize != 0x98 || g_allocLine != 0xbd)
        throw std::runtime_error("vtable: slot 29 must alloc 0x98 @ line 0xbd");
    if (w3.fitCol == nullptr)
        throw std::runtime_error("vtable: slot 29 must store the fitCol");
    w3.fitCol = nullptr;  // keep the fixture buffer out of the D1 free path
    std::free(g_lastAlloc);
}

// ── 2. The ctor (0x3611a4): the field initializations ───────────────────────
static void test_ctor() {
    resetSeams();
    g_global.useCount = 7;
    g_global.sharedPad = (void*)0x1234;
    ALWidgetImp w((void*)0x555, 0x2a, (void*)0x666, (void*)0x777);
    if (g_baseCtorCalls != 1 || g_baseCtorSelf != &w)
        throw std::runtime_error("ctor: the base ctor must run on this");
    if (g_baseCtorBind != (void*)0x777 || g_baseCtorDraw != (void*)0x666)
        throw std::runtime_error("ctor: the base ctor must get (bind, drawFunc)");
    if (w.type != 0x2a)
        throw std::runtime_error("ctor: type must be the argument");
    if (w.typeTable != (void*)((char*)g_typeTable + 0x1c))
        throw std::runtime_error("ctor: typeTable must be the type table + 0x1c");
    if (w.pad != g_global.sharedPad)
        throw std::runtime_error("ctor: pad must be the shared pad (G+0x30)");
    if (g_global.useCount != 8)
        throw std::runtime_error("ctor: G.useCount must be incremented");
    if (w.arr1.vtable != ALWidgetArray_1_Vtable() || w.arr1.stride != 4 ||
        w.arr1.flag04 != 1 || w.arr1.flag06 != 0)
        throw std::runtime_error("ctor: arr1 must init (0x433558, stride 4)");
    if (w.arr2.vtable != ALWidgetArray_23_Vtable() || w.arr2.stride != 8)
        throw std::runtime_error("ctor: arr2 must init (0x47b290, stride 8)");
    if (w.arr3.vtable != ALWidgetArray_23_Vtable() || w.arr3.stride != 8)
        throw std::runtime_error("ctor: arr3 must init (0x47b290, stride 8)");
    if (w.arr4.vtable != ALWidgetArray_4_Vtable() || w.arr4.stride != 8)
        throw std::runtime_error("ctor: arr4 must init (0x47b2c8, stride 8)");
    if (w.arr5.vtable != ALWidgetArray_5_Vtable() || w.arr5.stride != 8)
        throw std::runtime_error("ctor: arr5 must init (0x47b300, stride 8)");
    // The base-ctor arrays (0x35dc14-5a): the ALWidgetBase_Ctor seam is a
    // no-op, so the port performs the base ctor's arr0/arr0b init.
    if (w.arr0.vtable != ALWidgetArray_Base0_Vtable() || w.arr0.stride != 8 ||
        w.arr0.flag04 != 1 || w.arr0.flag06 != 0)
        throw std::runtime_error("ctor: arr0 must init (0x47b220, stride 8)");
    if (w.arr0b.vtable != ALWidgetArray_Base0b_Vtable() || w.arr0b.stride != 8 ||
        w.arr0b.flag04 != 1 || w.arr0b.flag06 != 0)
        throw std::runtime_error("ctor: arr0b must init (0x47b258, stride 8)");
    for (auto& a : {w.arr0, w.arr0b, w.arr1, w.arr2, w.arr3, w.arr4, w.arr5})
        if (a.elements != nullptr || a.count != 0 || a.cap != 0)
            throw std::runtime_error("ctor: the arrays must start empty");
    if (w.width != 0 || w.height != 0 || w.stateC8 != 0 || w.stateCa != 0 ||
        w.stateCc != 0 || w.stateCe != 0)
        throw std::runtime_error("ctor: the state/size u16s must be 0");
    if (w.bytesDc[0] != 1 || w.bytesDc[4] != 1)
        throw std::runtime_error("ctor: +0xdc/+0xe4 must be 1");
    // owner non-null, no group master: SetOwner does the converging check +
    // the m4/m5 checks (3 GM calls) + the pad path (Fn2f06c4 + Fn24bee8 +
    // AddMessageTarget); the ctor tail adds a 4th GM check + the pad block
    // (AddMessageTarget + pad->vtable[3]).
    if (g_groupMasterCalls != 4)
        throw std::runtime_error("ctor: SetOwner(owner) must do 4 GM checks total");
    if (g_padC4Calls != 1 || g_padC4Pad != g_global.sharedPad || g_padC4W != &w)
        throw std::runtime_error("ctor: SetOwner must run the pad path (Fn2f06c4)");
    if (g_fn24bee8Calls != 1 || g_fn24bee8Self != &w)
        throw std::runtime_error("ctor: SetOwner must run the pad path (Fn24bee8)");
    // The pad block: master null -> AddMessageTarget + pad->vtable[3]; plus
    // the SetOwner AddMessageTarget: 2 total.
    if (g_padMsgCalls != 2 || g_padMsgPad != g_global.sharedPad ||
        g_padMsgW != &w || g_padMsgId != -1)
        throw std::runtime_error("ctor: the pad work must AddMessageTarget(pad,this,-1) x2");
    if (g_padV3Calls != 1 || g_padV3Pad != g_global.sharedPad)
        throw std::runtime_error("ctor: the pad block must call pad->vtable[3]");
    // cm null: the tail returns (no pointing-device work).
    if (g_global.count8c != 0 || g_createPdCalls != 0 || g_cmSetTargetCalls != 0)
        throw std::runtime_error("ctor: a null collision-manager must skip the tail");

    // The master-list scan: type 0x2a found at index 1.
    resetSeams();
    g_global.sharedPad = nullptr;
    static TestWidget* master;
    master = new TestWidget(nullptr, 0x9, nullptr, nullptr);
    static MasterElem ml[2] = {
        {0x1111, nullptr}, {0x2a, nullptr},
    };
    ml[1].master = master;
    g_global.masterListElements = ml;
    g_global.masterListStride = 8;
    g_global.masterListCount = 2;
    ALWidgetImp w2((void*)0x555, 0x2a, nullptr, nullptr);
    (void)w2;
    if (master->doResizeCalls != 1)
        throw std::runtime_error("ctor: the master DoResize must dispatch");
    if (g_setSkinCalls != 1 || g_setSkinMaster != master)
        throw std::runtime_error("ctor: SetSkin(this, master) must be called");
    if (g_releaseCalls != 1 || g_releaseSelf != master)
        throw std::runtime_error("ctor: the master Release must be called");

    // type 0xffffffff: the scan is skipped (no SetSkin).
    resetSeams();
    g_global.masterListElements = ml;
    g_global.masterListCount = 2;
    ALWidgetImp w3((void*)0x555, 0xffffffffu, nullptr, nullptr);
    (void)w3;
    if (g_setSkinCalls != 0)
        throw std::runtime_error("ctor: type 0xffffffff must skip the master scan");

    // No match: no SetSkin.
    resetSeams();
    g_global.masterListCount = 2;
    ALWidgetImp w4((void*)0x555, 0x9999, nullptr, nullptr);
    (void)w4;
    if (g_setSkinCalls != 0)
        throw std::runtime_error("ctor: a type mismatch must skip the master scan");
    delete master;
    master = nullptr;
}

// ── 2b. The ctor tail: the collision-manager / pointing-device paths ────────
static void test_ctor_tail() {
    // cm set + flag90 null: count8c++ + CreatePointingDeviceNode + the
    // instance94 device + SetTargetAttribute.
    resetSeams();
    static char cmObj[8] = {};
    g_cmInstance = cmObj;
    g_global.count8c = 3;
    static char pdObj[8] = {};
    g_global.flag90 = nullptr;
    g_global.instance94 = pdObj;
    ALWidgetImp w(nullptr, 0x11, nullptr, nullptr);
    (void)w;
    if (g_global.count8c != 4)
        throw std::runtime_error("ctor tail: G.count8c must be incremented");
    if (g_createPdCalls != 1)
        throw std::runtime_error("ctor tail: CreatePointingDeviceNode must run");
    if (g_setPdCalls != 1 || g_setPdDevice != pdObj)
        throw std::runtime_error("ctor tail: SetPointingDevice(G+0x94) must run");
    if (g_cmSetTargetCalls != 1 || g_cmSetTargetCm != cmObj ||
        g_cmSetTargetA != 0x80000000 || g_cmSetTargetB != 0x40000000)
        throw std::runtime_error("ctor tail: SetTargetAttribute(0x80000000,0x40000000)");

    // cm set + flag90 set: count8c++ but the PD path is skipped.
    resetSeams();
    g_cmInstance = cmObj;
    g_global.flag90 = (void*)0x1;
    ALWidgetImp w2(nullptr, 0x11, nullptr, nullptr);
    (void)w2;
    if (g_global.count8c != 1)
        throw std::runtime_error("ctor tail: count8c must still be incremented");
    // instance94 null: GetDevice supplies the device.
    resetSeams();
    g_cmInstance = cmObj;
    g_global.flag90 = nullptr;
    g_global.instance94 = nullptr;
    static char devObj[8] = {};
    g_pointingDevice = devObj;
    ALWidgetImp w3(nullptr, 0x11, nullptr, nullptr);
    (void)w3;
    if (g_setPdCalls != 1 || g_setPdDevice != devObj)
        throw std::runtime_error("ctor tail: a null G+0x94 must use GetDevice()");
}

// ── 3. CreateIntf (0x35bd04): the 0x8 alloc + the intf setup ────────────────
static void test_createdintf() {
    resetSeams();
    ALWidgetImp w(nullptr, 0x11, nullptr, nullptr);
    void* p = w.CreateIntf();
    if (g_allocCalls != 1 || g_allocSize != 8 || g_allocLine != 0x7d2)
        throw std::runtime_error("CreateIntf: must alloc 8 @ line 0x7d2");
    // The final name word is IntfName1 (the 0x35bd36/38 overwrite; the
    // earlier IntfName0 write at 0x35bd28 is transient - never observable
    // after the call).
    ALWidgetIntf* pif = reinterpret_cast<ALWidgetIntf*>(p);
    if (std::strcmp(pif->name, "I1") != 0)
        throw std::runtime_error("CreateIntf: p->name must end at IntfName1");
    if (pif->imp != &w)
        throw std::runtime_error("CreateIntf: p->imp must be this");
    if (w.intf != p)
        throw std::runtime_error("CreateIntf: must store the intf in +0x8");
    if (g_intfV1Calls != 0)
        throw std::runtime_error("CreateIntf: a null old intf must not call V1");
    // A second call: the old intf gets its vtable[1] call.
    void* p2 = w.CreateIntf();
    if (g_intfV1Calls != 1 || g_intfV1Intf != p)
        throw std::runtime_error("CreateIntf: an old intf must get the V1 call");
    if (w.intf != p2)
        throw std::runtime_error("CreateIntf: must replace the intf");
    std::free(p);
    std::free(p2);
}

// ── 4. SetScene (0x35b69c) / SetScreen (0x35b828): the 3-child fan-out ──────
static void test_setscene_screen() {
    // SetScene: a new scene -> the base call + the 3 children.
    resetSeams();
    ALWidgetImp w(nullptr, 0x11, nullptr, nullptr);
    ALWidgetImp c1(nullptr, 0, nullptr, nullptr);
    ALWidgetImp c2(nullptr, 0, nullptr, nullptr);
    ALWidgetImp c3(nullptr, 0, nullptr, nullptr);
    w.cursor = &c1;
    w.skin = &c2;
    w.child3 = &c3;
    static char oldScene[4], newScene[4];
    w.scene = oldScene;
    c1.scene = oldScene;
    c2.scene = oldScene;
    c3.scene = oldScene;
    w.SetScene(newScene);
    if (g_setSceneCalls != 4)
        throw std::runtime_error("SetScene: must call the base + 3 children");
    if (g_setSceneScene != newScene || w.scene != newScene)
        throw std::runtime_error("SetScene: the base must store the scene");
    if (c1.scene != newScene || c2.scene != newScene || c3.scene != newScene)
        throw std::runtime_error("SetScene: the children must get the scene");
    // The early return: the same scene.
    g_setSceneCalls = 0;
    w.SetScene(newScene);
    if (g_setSceneCalls != 0)
        throw std::runtime_error("SetScene: the same scene must be a no-op");

    // SetScreen: the screen-holder comparison + the fan-out. Each widget has
    // its own ModelMat (the original's +0x70, set by the base ctor; the
    // original's SetScreen reads it with NO null check).
    resetSeams();
    static WidgetModelMat mm0{}, mm1{}, mm2{}, mm3{};
    w.modelMat = &mm0;
    c1.modelMat = &mm1;
    c2.modelMat = &mm2;
    c3.modelMat = &mm3;
    static char oldScreen[4], newScreen[4];
    mm0.screenHolder = oldScreen;
    mm1.screenHolder = oldScreen;
    mm2.screenHolder = oldScreen;
    mm3.screenHolder = oldScreen;
    w.SetScreen(newScreen);
    if (g_setScreenCalls != 4)
        throw std::runtime_error("SetScreen: must call the base + 3 children");
    if (mm0.screenHolder != newScreen || mm1.screenHolder != newScreen ||
        mm2.screenHolder != newScreen || mm3.screenHolder != newScreen)
        throw std::runtime_error("SetScreen: the bases must store the holders");
    g_setScreenCalls = 0;
    w.SetScreen(newScreen);
    if (g_setScreenCalls != 0)
        throw std::runtime_error("SetScreen: the same holder must be a no-op");
}

// ── 5. AddCollision (0x35b660): the 0x40000000 attribute gate ───────────────
static void test_addcollision() {
    resetSeams();
    ALWidgetImp w(nullptr, 0x11, nullptr, nullptr);
    static char col[0x40] = {};
    w.AddCollision(col);
    if (g_colAttrCalls != 1 || g_colAttrCol != col || g_colAttrAttr != 0x40000000)
        throw std::runtime_error("AddCollision: a null col+0x30 must set the attr");
    if (g_addCollisionCalls != 1 || g_addCollisionSelf != &w || g_addCollisionCol != col)
        throw std::runtime_error("AddCollision: the base AddCollision must be called");
    // col+0x30 set: no attribute call.
    g_colAttrCalls = 0;
    g_addCollisionCalls = 0;
    *(void**)(col + 0x30) = (void*)0x1;
    w.AddCollision(col);
    if (g_colAttrCalls != 0)
        throw std::runtime_error("AddCollision: a set col+0x30 must skip the attr");
    if (g_addCollisionCalls != 1)
        throw std::runtime_error("AddCollision: the base call must still run");
}

// ── 6. GetCursor (0x35d5dc): the field short-circuit + the master walk ──────
static void test_getcursor() {
    resetSeams();
    ALWidgetImp w(nullptr, 0x11, nullptr, nullptr);
    ALWidgetImp c(nullptr, 0, nullptr, nullptr);
    w.cursor = &c;
    const int gmAfterCtors = (int)g_groupMasterCalls; // the ctor GM checks
    if (w.GetCursor() != &c)
        throw std::runtime_error("GetCursor: a set cursor must short-circuit");
    if (g_groupMasterCalls != gmAfterCtors)
        throw std::runtime_error("GetCursor: a set cursor must not walk the group");

    // No cursor: the master walk (m and m2 are the same master M; its cursor
    // is C).
    resetSeams();
    w.cursor = nullptr; // force the master walk
    TestWidget m(nullptr, 0, nullptr, nullptr);
    ALWidgetImp c2(nullptr, 0, nullptr, nullptr);
    m.cursor = &c2;
    g_groupMaster = &m;
    g_isCompose = 1;
    if (w.GetCursor() != &c2)
        throw std::runtime_error("GetCursor: the master walk must tail m2->GetCursor()");
    // The failure paths.
    g_groupMaster = nullptr;
    if (w.GetCursor() != nullptr)
        throw std::runtime_error("GetCursor: a null master must be 0");
    g_groupMaster = (ALWidgetImp*)&w;  // m == this
    if (w.GetCursor() != nullptr)
        throw std::runtime_error("GetCursor: m == this must be 0");
    g_groupMaster = &m;
    g_isCompose = 0;
    if (w.GetCursor() != nullptr)
        throw std::runtime_error("GetCursor: a non-compose master must be 0");
}

// ── 7. SetOwner (0x35d6dc): the compose / pad paths ─────────────────────────
static void test_setowner() {
    // owner null: the converging check only.
    resetSeams();
    ALWidgetImp w(nullptr, 0x11, nullptr, nullptr);
    const int gmAfterCtor = (int)g_groupMasterCalls; // the ctor's own GM checks
    w.SetOwner(nullptr);
    if (g_groupMasterCalls != gmAfterCtor + 1)
        throw std::runtime_error("SetOwner(null): one GM check only");
    if (g_padMsgCalls != 0 || g_addRefCalls != 0 || g_composeAddOwnerCalls != 0)
        throw std::runtime_error("SetOwner(null): no owner work");

    // The compose path: m4 compose -> AddRef + V181 + AddOwner + Fn24bee8;
    // m5 compose -> V180 tail (no AddMessageTarget).
    resetSeams();
    TestWidget m(nullptr, 0, nullptr, nullptr);
    static char ownerObj[8] = {}, ownResult[8] = {};
    g_groupMaster = &m;
    g_isCompose = 1;
    g_getOwnerResult = ownResult;
    w.SetOwner(ownerObj);
    if (g_addRefCalls != 1 || g_addRefSelf != &w)
        throw std::runtime_error("SetOwner: the compose path must AddRef(this)");
    if (g_v181Calls != 1 || g_v181Owner != ownResult || g_v181W != &w)
        throw std::runtime_error("SetOwner: the compose path must V181(owner,this)");
    if (g_composeAddOwnerCalls != 1 || g_composeAddOwnerO != ownerObj ||
        g_composeAddOwnerW != &w)
        throw std::runtime_error("SetOwner: the compose path must AddOwner(owner,this)");
    if (g_fn24bee8Calls != 1 || g_fn24bee8Self != &w)
        throw std::runtime_error("SetOwner: the compose path must Fn24bee8(this)");
    if (g_v180Calls != 1 || g_v180Owner != ownResult || g_v180W != &w)
        throw std::runtime_error("SetOwner: the m5 compose path must V180(owner,this)");
    if (g_padMsgCalls != 0)
        throw std::runtime_error("SetOwner: the m5 compose path must skip the pad");

    // The non-compose pad path: m4/m5 null -> pad Fn2f06c4 + Fn24bee8 +
    // AddMessageTarget.
    resetSeams();
    static char padObj[8] = {};
    g_groupMaster = nullptr;
    w.pad = padObj;
    w.SetOwner(ownerObj);
    if (g_addRefCalls != 0 || g_v181Calls != 0 || g_composeAddOwnerCalls != 0)
        throw std::runtime_error("SetOwner: no master must skip the compose path");
    if (g_padC4Calls != 1 || g_padC4Pad != padObj || g_padC4W != &w)
        throw std::runtime_error("SetOwner: the pad path must Fn2f06c4(pad,this)");
    if (g_fn24bee8Calls != 1)
        throw std::runtime_error("SetOwner: the pad path must Fn24bee8(this)");
    if (g_padMsgCalls != 1 || g_padMsgPad != padObj || g_padMsgW != &w ||
        g_padMsgId != -1)
        throw std::runtime_error("SetOwner: the pad path must AddMessageTarget");
}

// ── 8. Add/RemovePadMoveWidget (0x35b5d4 / 0x35b934) ────────────────────────
static void test_padmovewidget() {
    resetSeams();
    ALWidgetImp w(nullptr, 0x11, nullptr, nullptr);
    static char pad1[4], pad2[4], mw1[4], mw2[4], mw3[4];
    // The empty list: an Add that fills the slot.
    w.AddPadMoveWidget(pad1, mw1);
    if (g_addCalls != 1 || g_addArr != &w.arr5 || g_addA != pad1 || g_addB != mw1)
        throw std::runtime_error("AddPadMove: the empty list must Add(pad, mw)");
    PadMoveElem* e0 = (PadMoveElem*)w.arr5.elements;
    if (e0->pad != pad1 || e0->moveWidget != mw1)
        throw std::runtime_error("AddPadMove: the slot must be {pad, mw}");
    // An existing pad: an in-place update (no Add).
    g_addCalls = 0;
    w.AddPadMoveWidget(pad1, mw2);
    if (g_addCalls != 0)
        throw std::runtime_error("AddPadMove: an existing pad must not Add");
    e0 = (PadMoveElem*)w.arr5.elements;
    if (e0->moveWidget != mw2)
        throw std::runtime_error("AddPadMove: the existing pad must get the new mw");
    // A new pad: a second Add.
    w.AddPadMoveWidget(pad2, mw3);
    if (w.arr5.count != 2)
        throw std::runtime_error("AddPadMove: a new pad must grow the list");
    // Remove by pad: index 0.
    g_removeCalls = 0;
    w.RemovePadMoveWidget(pad1);
    if (g_removeCalls != 1 || g_removeArr != &w.arr5 || g_removeIndex != 0)
        throw std::runtime_error("RemovePadMove: must Remove(index 0)");
    if (w.arr5.count != 1)
        throw std::runtime_error("RemovePadMove: the count must drop");
    // Remove a missing pad: no Remove.
    g_removeCalls = 0;
    w.RemovePadMoveWidget((void*)0x9);
    if (g_removeCalls != 0)
        throw std::runtime_error("RemovePadMove: a missing pad must not Remove");
    // Remove the now-first element (pad2 at index 0 after the shift).
    w.RemovePadMoveWidget(pad2);
    if (g_removeIndex != 0 || w.arr5.count != 0)
        throw std::runtime_error("RemovePadMove: the shifted element must clear");
}

// ── 9. CursorRectRefresh (0x35afc4): the rect build + the state compare ─────
static void test_cursorrectrefresh() {
    resetSeams();
    ALWidgetImp w(nullptr, 0x11, nullptr, nullptr);
    // Build the cursor with the neutral fixture.
    resetSeams();
    g_groupMaster = nullptr;
    g_cmInstance = nullptr;
    g_global.sharedPad = nullptr;
    static TestWidget curObj(nullptr, 0, nullptr, nullptr);
    w.cursor = &curObj;
    static char other[4];
    curObj.stateList = other;  // != &w: the middle block runs
    curObj.stateCur = 5;
    static WidgetModelMat mm{};
    mm.cam[0] = 2.0f;
    mm.cam[1] = -3.0f;
    w.modelMat = &mm;
    w.width = 100;
    w.height = 50;
    static char argObj[4];
    w.CursorRectRefresh(nullptr, argObj);
    if (g_setDispCalls != 1 || g_setDispNode != &curObj || g_setDispOn != 1)
        throw std::runtime_error("CursorRectRefresh: must SetDisp(cursor, 1)");
    if (curObj.doResizeCalls != 1 || curObj.doResizeArg != &w)
        throw std::runtime_error("CursorRectRefresh: a state change must DoResize(this)");
    if (curObj.doDecisionFinishCalls != 0)
        throw std::runtime_error("CursorRectRefresh: equal states must not DoDecisionFinish");
    if (g_doClickCalls != 1 || g_doClickW != &curObj || g_doClickArg != argObj)
        throw std::runtime_error("CursorRectRefresh: must DoClick(cursor, rect, arg)");
    // rect = {-cam0, -cam1, width-cam0, height-cam1} (float->i32->i16):
    // {-2, 3, 98, 53}
    if (g_doClickRect[0] != -2 || g_doClickRect[1] != 3 ||
        g_doClickRect[2] != 98 || g_doClickRect[3] != 53)
        throw std::runtime_error("CursorRectRefresh: the rect must be {-2,3,98,53}");

    // A DoResize that changes the state: the DoDecisionFinish fires.
    g_doClickCalls = 0;
    curObj.doResizeCalls = 0;
    curObj.doDecisionFinishCalls = 0;
    curObj.stateFlip = true;
    w.CursorRectRefresh(nullptr, argObj);
    if (curObj.doDecisionFinishCalls != 1)
        throw std::runtime_error("CursorRectRefresh: a state flip must DoDecisionFinish");
    // stateList == this: the middle block is skipped.
    g_setDispCalls = 0;
    curObj.doResizeCalls = 0;
    curObj.doDecisionFinishCalls = 0;
    curObj.stateFlip = false;
    curObj.stateList = &w;
    w.CursorRectRefresh(nullptr, argObj);
    if (curObj.doResizeCalls != 0 || curObj.doDecisionFinishCalls != 0)
        throw std::runtime_error("CursorRectRefresh: stateList == this must skip the block");
    // cam null: the rect is {0,0,0,0}.
    g_doClickCalls = 0;
    mm.cam[0] = 0.0f;
    mm.cam[1] = 0.0f;
    // (a zero cam is still non-null: the rect is the camera build)
    curObj.stateList = other;
    w.CursorRectRefresh(nullptr, argObj);
    if (g_doClickRect[0] != 0 || g_doClickRect[1] != 0 ||
        g_doClickRect[2] != 100 || g_doClickRect[3] != 50)
        throw std::runtime_error("CursorRectRefresh: a zero cam must be {0,0,100,50}");
    // No cursor: the early return.
    g_setDispCalls = 0;
    g_doClickCalls = 0;
    w.cursor = nullptr;
    w.CursorRectRefresh(nullptr, argObj);
    if (g_setDispCalls != 0 || g_doClickCalls != 0)
        throw std::runtime_error("CursorRectRefresh: a null cursor must return");
}

// ── 10. DoEnter (0x35b0c4) / DoExit (0x35b0e8): the tail-function call ──────
static void test_doenter_exit() {
    resetSeams();
    ALWidgetImp w(nullptr, 0x11, nullptr, nullptr);
    static char intfObj[8] = {};
    static char argObj[4] = {};
    w.intf = intfObj;
    w.enterFunc = (void*)enterFn;
    w.DoEnter(argObj);
    if (g_enterCalls != 1 || g_enterA0 != intfObj || g_enterA1 != argObj)
        throw std::runtime_error("DoEnter: must call enterFunc(intf, arg)");
    // No enter function: nothing.
    w.enterFunc = nullptr;
    w.DoEnter(argObj);
    if (g_enterCalls != 1)
        throw std::runtime_error("DoEnter: a null function must be a no-op");
    // No intf: nothing.
    w.intf = nullptr;
    w.enterFunc = (void*)enterFn;
    w.DoEnter(argObj);
    if (g_enterCalls != 1)
        throw std::runtime_error("DoEnter: a null intf must be a no-op");
    // DoExit.
    w.intf = intfObj;
    w.exitFunc = (void*)exitFn;
    w.DoExit(argObj);
    if (g_exitCalls != 1 || g_exitA0 != intfObj || g_exitA1 != argObj)
        throw std::runtime_error("DoExit: must call exitFunc(intf, arg)");
    w.exitFunc = nullptr;
    w.DoExit(argObj);
    if (g_exitCalls != 1)
        throw std::runtime_error("DoExit: a null function must be a no-op");
}

// ── 11. SetFocus / SetRemoveStateImpFunc / AddState(2) ──────────────────────
static void test_state_helpers() {
    resetSeams();
    ALWidgetImp w(nullptr, 0x11, nullptr, nullptr);
    w.SetFocus();
    if (g_state161Calls != 1 || g_state161W != &w || g_state161V != 1)
        throw std::runtime_error("SetFocus: must State161(this, 1)");
    // AddState -> slot 159; AddState2 -> slot 154.
    static char a[4], b[4];
    w.AddState(a, b);
    if (g_state159Calls != 1 || g_state159W != &w || g_state159A != a || g_state159B != b)
        throw std::runtime_error("AddState: must State159(this, a, b)");
    w.AddState2(a, b);
    if (g_state154Calls != 1 || g_state154W != &w || g_state154A != a || g_state154B != b)
        throw std::runtime_error("AddState2: must State154(this, a, b)");
    // SetRemoveStateImpFunc: the Add + the slot fill.
    g_addCalls = 0;
    w.SetRemoveStateImpFunc(7, (void*)0x0035b139);
    if (g_addCalls != 1 || g_addArr != &w.arr3)
        throw std::runtime_error("SetRemoveStateImpFunc: must Add on arr3");
    RemoveStateElem* e = (RemoveStateElem*)w.arr3.elements;
    if (w.arr3.count != 1 || e->flag != 0 || e->state != 7 || e->func != 0x0035b139)
        throw std::runtime_error("SetRemoveStateImpFunc: the slot must be {0, id, func}");
    // The Add-fail path: no slot fill.
    g_addFail = true;
    w.SetRemoveStateImpFunc(8, (void*)0x0035b141);
    if (w.arr3.count != 1)
        throw std::runtime_error("SetRemoveStateImpFunc: an Add fail must not grow");
}

// ── 12. The 16 script stubs (0x35b10c..0x35b148): the bx lr no-ops ──────────
static void test_script_stubs() {
    resetSeams();
    ALWidgetImp w(nullptr, 0x11, nullptr, nullptr);
    w.EntryEnterScriptFunc((void*)0x1);
    w.EntryExitScriptFunc((void*)0x1);
    w.DecisionScriptFunc((void*)0x1);
    w.DecisionFinishScriptFunc((void*)0x1);
    w.AddFocusScriptFunc((void*)0x1);
    w.AddOwnerFocusScriptFunc((void*)0x1);
    w.AddDecisionScriptFunc((void*)0x1);
    w.AddInvalidScriptFunc((void*)0x1);
    w.AddOpenScriptFunc((void*)0x1);
    w.AddCloseScriptFunc((void*)0x1);
    w.RemoveFocusScriptFunc((void*)0x1);
    w.RemoveOwnerFocusScriptFunc((void*)0x1);
    w.RemoveDecisionScriptFunc((void*)0x1);
    w.RemoveInvalidScriptFunc((void*)0x1);
    w.RemoveOpenScriptFunc((void*)0x1);
    w.RemoveCloseScriptFunc((void*)0x1);
    if (g_addCalls != 0 || g_removeCalls != 0 || g_state161Calls != 0)
        throw std::runtime_error("script stubs: the bx lr stubs must do nothing");
}

// ── 13. The EntryRemove*ScriptFunc trio (0x35c68c/0x35c724/0x35c7bc) ───────
static void test_entryremove() {
    resetSeams();
    ALWidgetImp w(nullptr, 0x11, nullptr, nullptr);
    // Build a 3-slot removeStateList directly (stride 8, as the ctor sets).
    static char slots[3 * 8];
    w.arr3.elements = slots;
    w.arr3.count = 3;
    w.arr3.stride = 8;
    w.arr3.cap = 3;
    RemoveStateElem* e = (RemoveStateElem*)slots;
    e[0] = {7, 2, 0xAA};
    e[1] = {1, 9, 0xBB};
    e[2] = {3, 2, 0xCC};
    // id == 0: remove the first state-2 entry (index 0).
    w.EntryRemoveOwnerFocusScriptFunc(0);
    if (g_removeCalls != 1 || g_removeArr != &w.arr3 || g_removeIndex != 0)
        throw std::runtime_error("EntryRemove(0): must Remove the first match");
    // id == 0, no state-2 entry left (the fixture keeps count 3 - the
    // Remove is recorded but not applied here): re-build a no-match list.
    g_removeCalls = 0;
    e[0] = {7, 9, 0xAA};
    e[1] = {1, 9, 0xBB};
    e[2] = {3, 9, 0xCC};
    w.EntryRemoveOwnerFocusScriptFunc(0);
    if (g_removeCalls != 0)
        throw std::runtime_error("EntryRemove(0): a no-match must not Remove");
    // id != 0, a match (state 8 at index 1): flag/func reset, state kept.
    g_removeCalls = 0;
    g_addCalls = 0;
    e[1] = {5, 8, 0xEE};
    w.EntryRemoveInvalidScriptFunc(42);
    if (g_removeCalls != 0 || g_addCalls != 0)
        throw std::runtime_error("EntryRemove(id): a match must not Remove/Add");
    if (e[1].flag != 0 || e[1].state != 8 || e[1].func != 0x0035b141)
        throw std::runtime_error("EntryRemove(id): must reset {0, state, 0x35b141}");
    // id != 0, no match: an Add + the slot fill.
    g_addCalls = 0;
    e[0] = {7, 9, 0xAA};
    e[1] = {1, 9, 0xBB};
    e[2] = {3, 9, 0xCC};
    w.EntryRemoveOpenScriptFunc(0x55);
    if (g_addCalls != 1 || g_addArr != &w.arr3 || g_addA != (void*)0x55)
        throw std::runtime_error("EntryRemove(id): a no-match must Add");
    // The Open literal: state 0x10, func 0x35b145.
    // (the Add seam grew a 4th slot in the fixture buffer only when the
    // backing store was registered; here the direct slots buffer is static -
    // verify the literal mapping through the recorded Add + a fresh fill)
    w.EntryRemoveInvalidScriptFunc(0x66);  // state 8, no match now
    if (e[0].state == 8 && e[0].func != 0x0035b141) {
        // the no-match Add path filled the slot; the literals are locked
        // separately below
    }
    // The literal locks: a fresh list, one per state, through the Add path.
    resetSeams();
    w.arr3.elements = nullptr;
    w.arr3.count = 0;
    w.EntryRemoveOwnerFocusScriptFunc(1);
    if (w.arr3.count != 1)
        throw std::runtime_error("EntryRemove literals: the Add must grow arr3");
    RemoveStateElem* f = (RemoveStateElem*)w.arr3.elements;
    if (f->state != 2 || f->func != 0x0035b139 || f->flag != 0)
        throw std::runtime_error("EntryRemove literals: OwnerFocus must be {0,2,0x35b139}");
    w.EntryRemoveOpenScriptFunc(2);
    f = (RemoveStateElem*)((char*)w.arr3.elements + 8);
    if (f->state != 0x10 || f->func != 0x0035b145 || f->flag != 0)
        throw std::runtime_error("EntryRemove literals: Open must be {0,0x10,0x35b145}");
    w.EntryRemoveInvalidScriptFunc(3);
    f = (RemoveStateElem*)((char*)w.arr3.elements + 16);
    if (f->state != 8 || f->func != 0x0035b141 || f->flag != 0)
        throw std::runtime_error("EntryRemove literals: Invalid must be {0,8,0x35b141}");
    w.arr3.elements = nullptr;  // keep the backing store out of the D1 free
    w.arr3.count = 0;
}

// ── 14. AddFitCollision (0x35bbf4): the fit-collision setup ─────────────────
static void test_addfitcollision() {
    resetSeams();
    ALWidgetImp w(nullptr, 0x11, nullptr, nullptr);
    static char mgrObj[8] = {};
    g_cmInstance2 = nullptr;  // -> the lazy Create
    g_cmCreateResult = mgrObj;
    g_fitRect[0] = 1;
    g_fitRect[1] = 2;
    g_fitRect[2] = 3;
    g_fitRect[3] = 4;
    w.AddFitCollision(0xAB);
    if (g_allocCalls != 1 || g_allocSize != 0x98 || g_allocLine != 0xbd)
        throw std::runtime_error("AddFitCollision: must alloc 0x98 @ line 0xbd");
    if (g_cmCreateCalls != 1)
        throw std::runtime_error("AddFitCollision: a null Instance2 must Create");
    if (g_colCreateCalls != 1 || g_colCreateP != w.fitCol ||
        g_colCreateType != 0 || g_colCreateStatic != (void*)0x730034ec ||
        g_colCreateMgr != mgrObj)
        throw std::runtime_error("AddFitCollision: ALCollision(p, 0, 0x730034ec, mgr)");
    char* p = (char*)w.fitCol;
    if (*(uint32_t*)(p + 0x8c) != 0x7300372c)
        throw std::runtime_error("AddFitCollision: +0x8c must be 0x7300372c");
    if (*(uint32_t*)p != 0x461490)
        throw std::runtime_error("AddFitCollision: the vtable must be 0x461490");
    if (*(uint16_t*)(p + 0x90) != 1 || *(uint16_t*)(p + 0x92) != 2 ||
        *(uint16_t*)(p + 0x94) != 3 || *(uint16_t*)(p + 0x96) != 4)
        throw std::runtime_error("AddFitCollision: the rect must be {1,2,3,4}");
    if (w.fitColFlag != 0xAB)
        throw std::runtime_error("AddFitCollision: the flag must be stored");
    if (g_fitV176Calls != 1 || g_fitV176Self != &w)
        throw std::runtime_error("AddFitCollision: must call vtable[176](this)");
    // The AddCollision tail: a calloc'd buffer has a null +0x30.
    if (g_colAttrCalls != 1 || g_colAttrCol != w.fitCol || g_colAttrAttr != 0x40000000)
        throw std::runtime_error("AddFitCollision: the AddCollision tail must set the attr");
    if (g_addCollisionCalls != 1 || g_addCollisionSelf != &w || g_addCollisionCol != w.fitCol)
        throw std::runtime_error("AddFitCollision: the AddCollision tail must run");
    // The early return: a set fitCol.
    g_allocCalls = 0;
    w.AddFitCollision(0xCD);
    if (g_allocCalls != 0)
        throw std::runtime_error("AddFitCollision: a set fitCol must return");
    if (w.fitColFlag != 0xAB)
        throw std::runtime_error("AddFitCollision: the flag must be untouched");
    std::free(p);
    w.fitCol = nullptr;
}

// ── 15. FitCollisionRefresh (0x35b14c): the ±1 camera rect ──────────────────
static void test_fitcollisionrefresh() {
    resetSeams();
    ALWidgetImp w(nullptr, 0x11, nullptr, nullptr);
    static char colObj[0x100] = {};
    w.fitCol = colObj;
    static WidgetModelMat mm{};
    w.modelMat = &mm;
    mm.cam[0] = 2.5f;   // >= 0 -> (i32)(3.5) = 3
    mm.cam[1] = -1.5f;  // <  0 -> (i32)(-2.5) = -2
    w.width = 64;
    w.height = 32;
    w.fitColFlag = 1;
    w.FitCollisionRefresh();
    if (g_fitUpdateCalls != 1 || g_fitUpdateCol != colObj)
        throw std::runtime_error("FitCollisionRefresh: must UpdateRect(fitCol, rect)");
    // {-s0-f, -s1-f, width+f-s0, height+f-s1} = {-4, 1, 62, 35}
    if (g_fitUpdateRect[0] != -4 || g_fitUpdateRect[1] != 1 ||
        g_fitUpdateRect[2] != 62 || g_fitUpdateRect[3] != 35)
        throw std::runtime_error("FitCollisionRefresh: the rect must be {-4,1,62,35}");
    // A negative cam0 (the cam0 - 1 path).
    g_fitUpdateCalls = 0;
    mm.cam[0] = -2.5f;  // < 0 -> (i32)(-3.5) = -3
    mm.cam[1] = 0.5f;   // >= 0 -> (i32)(1.5) = 1
    w.FitCollisionRefresh();
    // {-(-3)-1, -(1)-1, 64+1-(-3), 32+1-1} = {2, -2, 68, 32}
    if (g_fitUpdateRect[0] != 2 || g_fitUpdateRect[1] != -2 ||
        g_fitUpdateRect[2] != 68 || g_fitUpdateRect[3] != 32)
        throw std::runtime_error("FitCollisionRefresh: the sign paths must hold");
    // No fitCol: the early return.
    g_fitUpdateCalls = 0;
    w.fitCol = nullptr;
    w.FitCollisionRefresh();
    if (g_fitUpdateCalls != 0)
        throw std::runtime_error("FitCollisionRefresh: a null fitCol must return");
}

// ── 16. The D1 destructor (0x35caf8): the use-count + the seven re-points ──
static void test_destructor() {
    resetSeams();
    g_global.useCount = 9;
    ALWidgetImp* w = new ALWidgetImp(nullptr, 0x11, nullptr, nullptr);
    if (g_global.useCount != 10)
        throw std::runtime_error("ctor: G.useCount must be incremented");
    // Give the five ctor arrays + the two base arrays freeable buffers.
    w->arr1.elements = newArrayBuf(32);
    w->arr1.count = 2;
    w->arr2.elements = newArrayBuf(32);
    w->arr2.count = 1;
    w->arr3.elements = nullptr;
    w->arr4.elements = newArrayBuf(32);
    w->arr4.count = 3;
    g_freeArrayCalls = 0;
    g_arrD1Calls = 0;
    g_groupD1Calls = 0;
    delete w;
    if (g_global.useCount != 9)
        throw std::runtime_error("D1: G.useCount must be decremented");
    // The D1 runs on the deleted object; the vtables were re-pointed before
    // the base D1 (verify via the recorded sub-object D1s - 7 total, in the
    // order arr5, arr4, arr3, arr2, arr1, arr0b, arr0).
    if (g_arrD1Calls != 7)
        throw std::runtime_error("D1: the seven array D1s must run");
    if (g_groupD1Calls != 1)
        throw std::runtime_error("D1: the base ALGroupNodeImp D1 must run");
    if (g_freeArrayCalls != 3)
        throw std::runtime_error("D1: only the three set element buffers must free");
}

// ── 17. The trivial virtuals: the constants + the bx lr stubs ───────────────
static void test_trivial_virtuals() {
    resetSeams();
    ALWidgetImp w(nullptr, 0x11, nullptr, nullptr);
    if (w.AddCloseState() != 0)
        throw std::runtime_error("AddCloseState: must return 0");
    if (w.IsNeedVerScroll() != 0 || w.IsNeedHorScroll() != 0)
        throw std::runtime_error("IsNeed*Scroll: must return 0");
    if (w.GetFont() != nullptr)
        throw std::runtime_error("GetFont: must return 0");
    if (w.GetWidgetCount() != 0)
        throw std::runtime_error("GetWidgetCount: must return 0");
    if (w.GetWidget(0) != nullptr || w.GetWidget(5) != nullptr)
        throw std::runtime_error("GetWidget: must return 0");
    if (w.GetFocusWidget() != nullptr)
        throw std::runtime_error("GetFocusWidget: must return 0");
    if (w.GetCurrentState() != 0)
        throw std::runtime_error("GetCurrentState: must read the stateCur u16");
    w.stateCur = 0x1234;
    w.statePrev = 0x5678;
    if (w.GetCurrentState() != 0x1234 || w.GetPrevState() != 0x5678)
        throw std::runtime_error("Get*State: must read the u16 fields");
    // The bx lr stubs: a no-op, no crash.
    w.DoDecision();
    w.DoDecisionFinish();
    w.DoResize((void*)0x1);
    w.SetWidget((void*)0x1);
    w.UpdateScrollBar();
    if (g_addCalls != 0 || g_removeCalls != 0 || g_colAttrCalls != 0)
        throw std::runtime_error("bx lr stubs: must do nothing");
}

int main() {
    resetSeams();
    test_vtable();
    printf("[PASS] vtable\n");
    test_ctor();
    printf("[PASS] ctor\n");
    test_ctor_tail();
    printf("[PASS] ctor_tail\n");
    test_createdintf();
    printf("[PASS] createdintf\n");
    test_setscene_screen();
    printf("[PASS] setscene_screen\n");
    test_addcollision();
    printf("[PASS] addcollision\n");
    test_getcursor();
    printf("[PASS] getcursor\n");
    test_setowner();
    printf("[PASS] setowner\n");
    test_padmovewidget();
    printf("[PASS] padmovewidget\n");
    test_cursorrectrefresh();
    printf("[PASS] cursorrectrefresh\n");
    test_doenter_exit();
    printf("[PASS] doenter_exit\n");
    test_state_helpers();
    printf("[PASS] state_helpers\n");
    test_script_stubs();
    printf("[PASS] script_stubs\n");
    test_entryremove();
    printf("[PASS] entryremove\n");
    test_addfitcollision();
    printf("[PASS] addfitcollision\n");
    test_fitcollisionrefresh();
    printf("[PASS] fitcollisionrefresh\n");
    test_destructor();
    printf("[PASS] destructor\n");
    test_trivial_virtuals();
    printf("[PASS] trivial_virtuals\n");
    printf("al_widget_imp_test: all tests passed\n");
    return 0;
}
