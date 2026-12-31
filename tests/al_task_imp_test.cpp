// al_task_imp_test.cpp — the byte-exact lock for ALTaskImp
// (src/graphics/al_task_imp.h): the vtable (the port's 5 slots: D1/D0/
// CreateIntf/GetSystemClassID/DoExec, mirroring the original's own virtuals
// at slots 0/7/11 of @0x479c10), the 2-arg ctor's field initializations, the
// CreateIntf 0x8 alloc + ALTask setup, the GetSystemClassID lazy-cache, the
// DoExec 4 paths, the resource-list methods (Add/Load/Unload + the Request
// variants + the All/Reload walks), the combined GetResourceID index, the
// Consign* create-task-resource setup, the Exec early/main paths, and the D1
// destructor (GlobalUseCount-- + release + the two list frees).
//
// The AL* seams are the recording fixtures (the port is unbound in the live
// host for now).

#include "../src/graphics/al_task_imp.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <stdexcept>
#include <vector>

// ── The fixture state (the seams record here) ───────────────────────────────
static size_t g_allocSize = 0;
static uint32_t g_allocLine = 0;
static int    g_allocCalls = 0;
static int    g_freeCalls = 0;
static void*  g_lastFree = nullptr;

static int    g_listAddCalls = 0;
static int    g_listRemoveCalls = 0;
static uint32_t g_lastRemoveIndex = 0;

static std::vector<uint32_t> g_load;        // ALResourceManager_LoadResource
static std::vector<uint32_t> g_unload;      // ALResourceManager_UnloadResource
static std::vector<uint32_t> g_reload;      // ALResourceManager_ReloadResource
static std::vector<uint32_t> g_loadReq;     // ALResourceManager_LoadResourceRequest
static std::vector<uint32_t> g_unloadReq;   // ALResourceManager_UnloadResourceRequest
static int    g_instanceCalls = 0;
static void*  g_instancePtr = reinterpret_cast<void*>(0x1);  // non-null default

static int    g_resCtor = 0;
static int    g_resLoad = 0;
static int    g_resUnload = 0;
static int    g_resVtable4 = 0;
static void*  g_resVtable4Target = nullptr;

static int    g_sysClassCalls = 0;
static const char* g_sysClassName = nullptr;
static uint32_t g_sysClassResult = 0;

static int    g_taskV6 = 0;
static dgf::gfx::al::ALTask* g_taskV6Target = nullptr;

// A static ALTask the fixture can point `task` at (path C1/D: task non-null).
static dgf::gfx::al::ALTask g_altask{};

// The exec-callback fixture (records the out buffer + altask + arg3).
static uint32_t g_cbOut0 = 0, g_cbOut1 = 0;
static dgf::gfx::al::ALTask* g_cbAltask = nullptr;
static uint32_t g_cbArg3 = 0;
static int    g_cbCalls = 0;
static void cbFixture(uint32_t* out, dgf::gfx::al::ALTask* altask, uint32_t arg3) {
    g_cbCalls++;
    g_cbOut0 = out ? out[0] : 0;
    g_cbOut1 = out ? out[1] : 0;
    g_cbAltask = altask;
    g_cbArg3 = arg3;
}

// The seam fixtures live in dgf::gfx::al (matching the header's declarations;
// the host binds the real ones later).
namespace dgf {
namespace gfx {
namespace al {

inline void* ALTask_Alloc(size_t size, uint32_t line) {
    g_allocSize = size;
    g_allocLine = line;
    g_allocCalls++;
    return std::calloc(1, size);
}
inline void ALTask_Free(void* p) {
    g_freeCalls++;
    g_lastFree = p;
    std::free(p);
}
inline const void* ALTaskArray_Vtable() {
    static const int kArrayVt = 0;
    return &kArrayVt;
}
inline const void* ALTaskIntf_Vtable() {
    static const int kIntfVt = 0;
    return &kIntfVt;
}
inline uint32_t& g_ALTask_SystemClassID() {
    static uint32_t v = 0;
    return v;
}
inline uint32_t& g_ALTask_GlobalUseCount() {
    static uint32_t v = 0;
    return v;
}
inline const char* g_ALTask_IntfClassName() {
    return "ALTaskImp";
}
inline uint32_t* ALTaskList_Add(ALTaskResourceList* list) {
    uint32_t newCount = list->count + 1;
    uint32_t* nw = static_cast<uint32_t*>(
        std::malloc(newCount * sizeof(uint32_t)));
    if (nw == nullptr) return nullptr;
    if (list->elements != nullptr)
        std::memcpy(nw, list->elements, list->count * sizeof(uint32_t));
    list->elements = nw;
    list->count = newCount;
    g_listAddCalls++;
    return nw + (newCount - 1);
}
inline void ALTaskList_Remove(ALTaskResourceList* list, uint32_t index) {
    g_listRemoveCalls++;
    g_lastRemoveIndex = index;
    uint32_t* old = list->elements;
    uint32_t newCount = (list->count > 0) ? list->count - 1 : 0;
    uint32_t* nw = static_cast<uint32_t*>(
        std::malloc((newCount ? newCount : 1) * sizeof(uint32_t)));
    for (uint32_t i = 0; i < newCount; i++)
        nw[i] = (i < index) ? old[i] : old[i + 1];
    std::free(old);
    list->elements = nw;
    list->count = newCount;
}
inline void* ALResourceManager_Instance() {
    g_instanceCalls++;
    return g_instancePtr;
}
inline void ALResourceManager_LoadResource(uint32_t id) { g_load.push_back(id); }
inline void ALResourceManager_UnloadResource(uint32_t id) { g_unload.push_back(id); }
inline void ALResourceManager_ReloadResource(uint32_t id) { g_reload.push_back(id); }
inline void ALResourceManager_LoadResourceRequest(uint32_t id) { g_loadReq.push_back(id); }
inline void ALResourceManager_UnloadResourceRequest(uint32_t id) { g_unloadReq.push_back(id); }
inline void ALResource_Construct(void* r) { (void)r; g_resCtor++; }
inline void ALResource_Load(void* r) { (void)r; g_resLoad++; }
inline void ALResource_Unload(void* r) { (void)r; g_resUnload++; }
inline void ALResource_Vtable4(void* r) { g_resVtable4++; g_resVtable4Target = r; }
inline void ALResource_ConsignTexture(void* r, void* p) { (void)r; (void)p; }
inline void ALResource_ConsignArchive(void* r, void* p) { (void)r; (void)p; }
inline void ALResource_ConsignStream(void* r, void* p) { (void)r; (void)p; }
inline void ALResource_ConsignFont(void* r, void* p) { (void)r; (void)p; }
inline void ALResource_ConsignSound(void* r, void* p) { (void)r; (void)p; }
inline void ALResource_ConsignObject(void* r, void* p) { (void)r; (void)p; }
inline void ALResource_ConsignNode(void* r, void* p) { (void)r; (void)p; }
inline void ALResource_ConsignPropSet(void* r, void* p) { (void)r; (void)p; }
inline void ALResource_ConsignTable(void* r, void* p) { (void)r; (void)p; }
inline uint32_t ALSystem_GetSystemClassID(const char* name) {
    g_sysClassCalls++;
    g_sysClassName = name;
    return g_sysClassResult;
}
inline void ALTask_Virtual6(ALTask* t) { g_taskV6++; g_taskV6Target = t; }

}}}  // namespace dgf::gfx::al

using namespace dgf::gfx;
using namespace dgf::gfx::al;

static void resetSeams() {
    g_allocSize = 0; g_allocLine = 0; g_allocCalls = 0;
    g_freeCalls = 0; g_lastFree = nullptr;
    g_listAddCalls = 0; g_listRemoveCalls = 0; g_lastRemoveIndex = 0;
    g_load.clear(); g_unload.clear(); g_reload.clear();
    g_loadReq.clear(); g_unloadReq.clear();
    g_instanceCalls = 0; g_instancePtr = reinterpret_cast<void*>(0x1);
    g_resCtor = 0; g_resLoad = 0; g_resUnload = 0;
    g_resVtable4 = 0; g_resVtable4Target = nullptr;
    g_sysClassCalls = 0; g_sysClassName = nullptr; g_sysClassResult = 0;
    g_taskV6 = 0; g_taskV6Target = nullptr;
    g_cbOut0 = 0; g_cbOut1 = 0; g_cbAltask = nullptr; g_cbArg3 = 0; g_cbCalls = 0;
    g_ALTask_SystemClassID() = 0;
    g_ALTask_GlobalUseCount() = 0;
    g_altask = {};
}

// The vptr read (memcpy, C++17 — no std::bit_cast).
static const void* vtablePtrOf(const ALTaskImp& t) {
    const void* ptr;
    std::memcpy(&ptr, &t, sizeof ptr);
    return ptr;
}


// ── 1. The vtable: the port's 5 slots (D1/D0/CreateIntf/GetSystemClassID/
//    DoExec), locked by BEHAVIOUR ────────────────────────────────────────────
static void test_vtable() {
    ALTaskImp imp(nullptr);
    const void* vptr = vtablePtrOf(imp);
    const void* const* vt = reinterpret_cast<const void* const*>(vptr);
    if (vt[0] == nullptr || vt[1] == nullptr)
        throw std::runtime_error("vtable: D1/D0 slots empty");
    if (vt[0] == vt[1])
        throw std::runtime_error("vtable: D1 and D0 must be distinct");

    // Slot 2 (CreateIntf, original slot 0 @ 0x354860): the 0x8 alloc + the
    // ALTask setup + the task store, called through the vtable.
    resetSeams();
    void* p = reinterpret_cast<void* (*)(const ALTaskImp*)>(
        const_cast<void*>(vt[2]))(&imp);
    if (g_allocCalls != 1 || g_allocSize != sizeof(ALTask) || g_allocLine != 0x1d9)
        throw std::runtime_error("vtable: slot 2 must alloc 0x8 @ line 0x1d9");
    if (p != imp.task)
        throw std::runtime_error("vtable: slot 2 must store the ALTask in task");
    ALTask* t = static_cast<ALTask*>(p);
    if (t->vtable != ALTaskIntf_Vtable())
        throw std::runtime_error("vtable: slot 2 must set ALTask.vtable");
    if (t->imp != &imp)
        throw std::runtime_error("vtable: slot 2 must set ALTask.imp = this");
    std::free(p);

    // Slot 3 (GetSystemClassID, original slot 7 @ 0x357998): the lazy cache,
    // called through the vtable.
    resetSeams();
    g_sysClassResult = 0xABCD;
    uint32_t id = reinterpret_cast<uint32_t (*)(const ALTaskImp*)>(
        const_cast<void*>(vt[3]))(&imp);
    if (id != 0xABCD || g_sysClassCalls != 1 || std::strcmp(g_sysClassName, "ALTaskImp") != 0)
        throw std::runtime_error("vtable: slot 3 must compute via the seam");
    if (g_ALTask_SystemClassID() != 0xABCD)
        throw std::runtime_error("vtable: slot 3 must cache the id");
    // second call: the cache (no seam call) — only reset the call counter
    // (NOT the cached id, which resetSeams would clear)
    g_sysClassCalls = 0;
    id = reinterpret_cast<uint32_t (*)(const ALTaskImp*)>(
        const_cast<void*>(vt[3]))(&imp);
    if (id != 0xABCD || g_sysClassCalls != 0)
        throw std::runtime_error("vtable: slot 3 must use the cache");

    // Slot 4 (DoExec, original slot 11 @ 0x354824): the 4 paths, called
    // through the vtable.
    resetSeams();
    ALTaskImp imp2(nullptr);
    imp2.execCallback = cbFixture;
    imp2.task = &g_altask;  // path C1: callback + task
    uint32_t buf[2] = {0xdeadbeef, 0xcafef00d};
    reinterpret_cast<void (*)(ALTaskImp*, uint32_t*, uint32_t)>(
        const_cast<void*>(vt[4]))(&imp2, buf, 0x77);
    if (g_cbCalls != 1 || g_cbAltask != &g_altask || g_cbArg3 != 0x77)
        throw std::runtime_error("vtable: slot 4 (path C1) must call cb(out,task,arg3)");
    if (buf[0] != 0 || buf[1] != 0)
        throw std::runtime_error("vtable: slot 4 must zero out[0..1]");
    if (g_allocCalls != 0 || g_taskV6 != 0)
        throw std::runtime_error("vtable: slot 4 (path C1) must not alloc/v6");
}

// ── 2. The ctor (0x355384): the field initializations + GlobalUseCount++ ────
static void test_ctor() {
    resetSeams();
    ALTaskImp imp(&g_altask);
    if (imp.flag04 != 1 || imp.flag06 != 0)
        throw std::runtime_error("ctor: flag04/flag06 must be 1/0");
    if (imp.task != &g_altask)
        throw std::runtime_error("ctor: task must be the argument");
    if (imp.field0c != 0)
        throw std::runtime_error("ctor: field0c must be 0");
    if (imp.consignList.vtable != ALTaskArray_Vtable())
        throw std::runtime_error("ctor: consignList.vtable must be set");
    if (imp.consignList.flag04 != 1 || imp.consignList.flag06 != 0)
        throw std::runtime_error("ctor: consignList.flags must be 1/0");
    if (imp.consignList.elements != nullptr || imp.consignList.count != 0)
        throw std::runtime_error("ctor: consignList.elements/count must be 0");
    if (imp.consignList.stride != 4)
        throw std::runtime_error("ctor: consignList.stride must be 4");
    if (imp.consignList.cap != 0)
        throw std::runtime_error("ctor: consignList.cap must be 0");
    if (imp.loadedList.vtable != ALTaskArray_Vtable())
        throw std::runtime_error("ctor: loadedList.vtable must be set");
    if (imp.loadedList.flag04 != 1 || imp.loadedList.flag06 != 0)
        throw std::runtime_error("ctor: loadedList.flags must be 1/0");
    if (imp.loadedList.elements != nullptr || imp.loadedList.count != 0)
        throw std::runtime_error("ctor: loadedList.elements/count must be 0");
    if (imp.loadedList.stride != 4)
        throw std::runtime_error("ctor: loadedList.stride must be 4");
    if (imp.loadedList.cap != 0)
        throw std::runtime_error("ctor: loadedList.cap must be 0");
    if (imp.createTaskResource != nullptr)
        throw std::runtime_error("ctor: createTaskResource must be 0");
    if (imp.byte48 != 1 || imp.byte49 != 1 || imp.flag4a != 0)
        throw std::runtime_error("ctor: byte48/byte49/flag4a must be 1/1/0");
    if (imp.field4c != 0)
        throw std::runtime_error("ctor: field4c must be 0");
    if (imp.execCallback != nullptr)
        throw std::runtime_error("ctor: execCallback must be 0");
    if (g_ALTask_GlobalUseCount() != 1)
        throw std::runtime_error("ctor: must increment GlobalUseCount");
}

// ── 3. CreateIntf (0x354860): the direct (non-virtual) form ─────────────────
static void test_createdintf() {
    resetSeams();
    ALTaskImp imp(nullptr);
    void* p = imp.CreateIntf();
    if (g_allocCalls != 1 || g_allocSize != sizeof(ALTask) || g_allocLine != 0x1d9)
        throw std::runtime_error("CreateIntf: must alloc 0x8 @ line 0x1d9");
    ALTask* t = static_cast<ALTask*>(p);
    if (t->vtable != ALTaskIntf_Vtable() || t->imp != &imp)
        throw std::runtime_error("CreateIntf: must set ALTask.{vtable,imp}");
    if (imp.task != t)
        throw std::runtime_error("CreateIntf: must store task");
    std::free(p);
}

// ── 4. GetSystemClassID (0x357998): the lazy-cache logic ────────────────────
static void test_getsystemclassid() {
    resetSeams();
    ALTaskImp imp(nullptr);
    // first call: computes (seam) + caches
    g_sysClassResult = 0x1234;
    uint32_t id = imp.GetSystemClassID();
    if (id != 0x1234 || g_sysClassCalls != 1)
        throw std::runtime_error("GetSystemClassID: first call must compute");
    if (g_ALTask_SystemClassID() != 0x1234)
        throw std::runtime_error("GetSystemClassID: must cache");
    // second call: the cache (no seam) — only reset the call counter
    g_sysClassCalls = 0;
    id = imp.GetSystemClassID();
    if (id != 0x1234 || g_sysClassCalls != 0)
        throw std::runtime_error("GetSystemClassID: second call must use cache");
    // the static form (0x3553e8): same body
    resetSeams();
    g_sysClassResult = 0x5678;
    uint32_t sid = ALTaskImp::GetStaticSystemClassID();
    if (sid != 0x5678 || g_sysClassCalls != 1 || g_ALTask_SystemClassID() != 0x5678)
        throw std::runtime_error("GetStaticSystemClassID: must compute + cache");
}

// ── 5. DoExec (0x354824): the 4 paths ───────────────────────────────────────
static void test_doexec() {
    // path C1: callback + task (non-null) -> cb(out, task, arg3)
    resetSeams();
    {
        ALTaskImp imp(&g_altask);
        imp.execCallback = cbFixture;
        uint32_t buf[2] = {1, 2};
        imp.DoExec(buf, 0x77);
        if (g_cbCalls != 1 || g_cbAltask != &g_altask || g_cbArg3 != 0x77)
            throw std::runtime_error("DoExec C1: must call cb(out,task,arg3)");
        if (buf[0] != 0 || buf[1] != 0)
            throw std::runtime_error("DoExec C1: must zero out");
        if (g_allocCalls != 0 || g_taskV6 != 0)
            throw std::runtime_error("DoExec C1: must not alloc/v6");
    }
    // path E: callback + no task -> CreateIntf() then cb(out, newTask, arg3)
    resetSeams();
    {
        ALTaskImp imp(nullptr);
        imp.execCallback = cbFixture;
        uint32_t buf[2] = {1, 2};
        imp.DoExec(buf, 0x78);
        if (g_cbCalls != 1)
            throw std::runtime_error("DoExec E: must call cb");
        if (g_allocCalls != 1 || g_allocSize != sizeof(ALTask))
            throw std::runtime_error("DoExec E: must CreateIntf (0x8 alloc)");
        if (g_cbAltask != imp.task || g_cbAltask == nullptr)
            throw std::runtime_error("DoExec E: cb must get the created task");
        if (buf[0] != 0 || buf[1] != 0)
            throw std::runtime_error("DoExec E: must zero out");
        if (g_taskV6 != 0)
            throw std::runtime_error("DoExec E: must not call v6");
        std::free(imp.task);
    }
    // path D: no callback + task (non-null) -> task->vtable[6](task)
    resetSeams();
    {
        ALTaskImp imp(&g_altask);
        imp.execCallback = nullptr;
        uint32_t buf[2] = {1, 2};
        imp.DoExec(buf, 0x79);
        if (g_taskV6 != 1 || g_taskV6Target != &g_altask)
            throw std::runtime_error("DoExec D: must call task->v6");
        if (g_cbCalls != 0 || g_allocCalls != 0)
            throw std::runtime_error("DoExec D: must not cb/alloc");
        if (buf[0] != 0 || buf[1] != 0)
            throw std::runtime_error("DoExec D: must zero out");
    }
    // path F: no callback + no task -> nothing (just zero out)
    resetSeams();
    {
        ALTaskImp imp(nullptr);
        imp.execCallback = nullptr;
        uint32_t buf[2] = {1, 2};
        imp.DoExec(buf, 0x7a);
        if (g_cbCalls != 0 || g_taskV6 != 0 || g_allocCalls != 0)
            throw std::runtime_error("DoExec F: must do nothing (no cb/v6/alloc)");
        if (buf[0] != 0 || buf[1] != 0)
            throw std::runtime_error("DoExec F: must zero out");
    }
}

// ── 6. AddResource (0x355408): the consign-list dedup ───────────────────────
static void test_addresource() {
    resetSeams();
    ALTaskImp imp(nullptr);
    imp.AddResource(0x10);
    if (imp.consignList.count != 1 || imp.consignList.elements[0] != 0x10)
        throw std::runtime_error("AddResource: must add 0x10");
    imp.AddResource(0x20);
    if (imp.consignList.count != 2 || imp.consignList.elements[1] != 0x20)
        throw std::runtime_error("AddResource: must add 0x20");
    imp.AddResource(0x10);  // duplicate: no add
    if (imp.consignList.count != 2)
        throw std::runtime_error("AddResource: must dedup 0x10");
    if (g_listAddCalls != 2)
        throw std::runtime_error("AddResource: must call Add exactly twice");
}

// ── 7. LoadResource (0x35543c): the consign-precedence logic ────────────────
static void test_loadresource() {
    resetSeams();
    ALTaskImp imp(nullptr);
    // not consigned, not loaded -> load + add to the loaded list
    imp.LoadResource(0x30);
    if (g_load.size() != 1 || g_load[0] != 0x30)
        throw std::runtime_error("LoadResource: must Load 0x30");
    if (imp.loadedList.count != 1 || imp.loadedList.elements[0] != 0x30)
        throw std::runtime_error("LoadResource: must add 0x30 to loaded");
    // already loaded -> do nothing
    resetSeams();
    imp.LoadResource(0x30);
    if (g_load.size() != 0 || imp.loadedList.count != 1)
        throw std::runtime_error("LoadResource: must dedup (already loaded)");
    // consigned takes precedence: consigned -> do nothing (even if not loaded)
    imp.AddResource(0x40);
    resetSeams();
    imp.LoadResource(0x40);
    if (g_load.size() != 0 || imp.loadedList.count != 1)
        throw std::runtime_error("LoadResource: consign must take precedence");
}

// ── 8. LoadAllResource (0x3554a4): create-task + the consign list ───────────
static void test_loadallresource() {
    resetSeams();
    ALTaskImp imp(nullptr);
    imp.consignList.elements =
        static_cast<uint32_t*>(std::malloc(2 * sizeof(uint32_t)));
    imp.consignList.elements[0] = 0x50;
    imp.consignList.elements[1] = 0x60;
    imp.consignList.count = 2;
    imp.createTaskResource = reinterpret_cast<void*>(0xdead0);
    imp.LoadAllResource();
    if (g_resLoad != 1)
        throw std::runtime_error("LoadAllResource: must Load the create-task");
    if (g_load.size() != 2 || g_load[0] != 0x50 || g_load[1] != 0x60)
        throw std::runtime_error("LoadAllResource: must Load the consign list");
    if (imp.loadedList.count != 0)
        throw std::runtime_error("LoadAllResource: must NOT track in loaded");
}

// ── 9. UnloadResource (0x3554dc): find + Unload + Remove ────────────────────
static void test_unloadresource() {
    resetSeams();
    ALTaskImp imp(nullptr);
    imp.loadedList.elements =
        static_cast<uint32_t*>(std::malloc(3 * sizeof(uint32_t)));
    imp.loadedList.elements[0] = 0x70;
    imp.loadedList.elements[1] = 0x80;
    imp.loadedList.elements[2] = 0x90;
    imp.loadedList.count = 3;
    imp.UnloadResource(0x80);  // found at index 1
    if (g_unload.size() != 1 || g_unload[0] != 0x80)
        throw std::runtime_error("UnloadResource: must Unload 0x80");
    if (g_listRemoveCalls != 1 || g_lastRemoveIndex != 1)
        throw std::runtime_error("UnloadResource: must Remove index 1");
    if (imp.loadedList.count != 2 || imp.loadedList.elements[1] != 0x90)
        throw std::runtime_error("UnloadResource: must shift the list");
    // not found -> do nothing
    resetSeams();
    imp.UnloadResource(0xff);
    if (g_unload.size() != 0 || g_listRemoveCalls != 0)
        throw std::runtime_error("UnloadResource: not-found must do nothing");
}

// ── 10. UnloadAllResource (0x355528): consign + loaded + create-task x2 ─────
static void test_unloadallresource() {
    resetSeams();
    ALTaskImp imp(nullptr);
    imp.consignList.elements =
        static_cast<uint32_t*>(std::malloc(1 * sizeof(uint32_t)));
    imp.consignList.elements[0] = 0xa0;
    imp.consignList.count = 1;
    imp.loadedList.elements =
        static_cast<uint32_t*>(std::malloc(1 * sizeof(uint32_t)));
    imp.loadedList.elements[0] = 0xb0;
    imp.loadedList.count = 1;
    imp.createTaskResource = reinterpret_cast<void*>(0xdead0);
    imp.UnloadAllResource();
    if (g_unload.size() != 2 || g_unload[0] != 0xa0 || g_unload[1] != 0xb0)
        throw std::runtime_error("UnloadAllResource: must Unload consign+loaded");
    if (g_resUnload != 2)
        throw std::runtime_error("UnloadAllResource: must Unload create-task x2");
    if (imp.loadedList.count != 0)
        throw std::runtime_error("UnloadAllResource: must clear loaded.count");
}

// ── 11. The Request methods (0x355b78/0x355be0/0x355c18/0x355c64/0x355ccc) ──
static void test_request_methods() {
    // LoadResourceRequest: same as LoadResource but the Request seam
    resetSeams();
    {
        ALTaskImp imp(nullptr);
        imp.LoadResourceRequest(0xc0);
        if (g_loadReq.size() != 1 || g_loadReq[0] != 0xc0)
            throw std::runtime_error("LoadResourceRequest: must call the seam");
        if (imp.loadedList.count != 1)
            throw std::runtime_error("LoadResourceRequest: must add to loaded");
    }
    // LoadAllResourceRequest: create-task Load + the consign list Request
    resetSeams();
    {
        ALTaskImp imp(nullptr);
        imp.consignList.elements =
            static_cast<uint32_t*>(std::malloc(1 * sizeof(uint32_t)));
        imp.consignList.elements[0] = 0xd0;
        imp.consignList.count = 1;
        imp.createTaskResource = reinterpret_cast<void*>(0xdead0);
        imp.LoadAllResourceRequest();
        if (g_resLoad != 1)
            throw std::runtime_error("LoadAllResourceRequest: must Load create-task");
        if (g_loadReq.size() != 1 || g_loadReq[0] != 0xd0)
            throw std::runtime_error("LoadAllResourceRequest: must Request the consign");
    }
    // UnloadResourceRequest: find in loaded + Request + Remove
    resetSeams();
    {
        ALTaskImp imp(nullptr);
        imp.loadedList.elements =
            static_cast<uint32_t*>(std::malloc(2 * sizeof(uint32_t)));
        imp.loadedList.elements[0] = 0xe0;
        imp.loadedList.elements[1] = 0xf0;
        imp.loadedList.count = 2;
        imp.UnloadResourceRequest(0xf0);  // found at index 1
        if (g_unloadReq.size() != 1 || g_unloadReq[0] != 0xf0)
            throw std::runtime_error("UnloadResourceRequest: must call the seam");
        if (g_lastRemoveIndex != 1)
            throw std::runtime_error("UnloadResourceRequest: must Remove index 1");
    }
    // UnloadAllResourceRequest: the Instance null check up front (skip)
    resetSeams();
    {
        ALTaskImp imp(nullptr);
        g_instancePtr = nullptr;  // the Instance is null
        imp.UnloadAllResourceRequest();
        if (g_instanceCalls != 1)
            throw std::runtime_error(
                "UnloadAllResourceRequest: null Instance must check once");
        if (g_unloadReq.size() != 0 || g_resUnload != 0)
            throw std::runtime_error(
                "UnloadAllResourceRequest: null Instance must skip");
    }
    // UnloadAllResourceRequest: non-null Instance -> Request the loaded list
    resetSeams();
    {
        ALTaskImp imp(nullptr);
        g_instancePtr = reinterpret_cast<void*>(0x1);  // the Instance is non-null
        imp.loadedList.elements =
            static_cast<uint32_t*>(std::malloc(1 * sizeof(uint32_t)));
        imp.loadedList.elements[0] = 0x100;
        imp.loadedList.count = 1;
        imp.UnloadAllResourceRequest();
        if (g_instanceCalls != 1)
            throw std::runtime_error("UnloadAllResourceRequest: must check Instance once");
        if (g_unloadReq.size() != 1 || g_unloadReq[0] != 0x100)
            throw std::runtime_error("UnloadAllResourceRequest: must Request the loaded");
    }
    // ReloadAllResource: the consign + loaded list Request (no create-task)
    resetSeams();
    {
        ALTaskImp imp(nullptr);
        imp.consignList.elements =
            static_cast<uint32_t*>(std::malloc(1 * sizeof(uint32_t)));
        imp.consignList.elements[0] = 0x110;
        imp.consignList.count = 1;
        imp.loadedList.elements =
            static_cast<uint32_t*>(std::malloc(1 * sizeof(uint32_t)));
        imp.loadedList.elements[0] = 0x120;
        imp.loadedList.count = 1;
        imp.ReloadAllResource();
        if (g_reload.size() != 2 || g_reload[0] != 0x110 || g_reload[1] != 0x120)
            throw std::runtime_error("ReloadAllResource: must Reload consign+loaded");
    }
}

// ── 12. GetResourceID (0x355d20): the combined index ────────────────────────
static void test_getresourceid() {
    ALTaskImp imp(nullptr);
    imp.consignList.elements =
        static_cast<uint32_t*>(std::malloc(2 * sizeof(uint32_t)));
    imp.consignList.elements[0] = 0x200;
    imp.consignList.elements[1] = 0x210;
    imp.consignList.count = 2;
    imp.loadedList.elements =
        static_cast<uint32_t*>(std::malloc(1 * sizeof(uint32_t)));
    imp.loadedList.elements[0] = 0x220;
    imp.loadedList.count = 1;
    if (imp.GetResourceID(0) != 0x200 || imp.GetResourceID(1) != 0x210)
        throw std::runtime_error("GetResourceID: consign index must map");
    if (imp.GetResourceID(2) != 0x220)
        throw std::runtime_error("GetResourceID: loaded index must map");
}

// ── 13. GetCreateTaskResource (0x355d48): create if unset ───────────────────
static void test_getcreatetaskresource() {
    resetSeams();
    ALTaskImp imp(nullptr);
    void* r = imp.GetCreateTaskResource();
    if (g_allocCalls != 1 || g_allocSize != 0x7c || g_allocLine != 0x285)
        throw std::runtime_error("GetCreateTaskResource: must alloc 0x7c @ 0x285");
    if (g_resCtor != 1 || g_resLoad != 1)
        throw std::runtime_error("GetCreateTaskResource: must ctor + Load");
    if (imp.createTaskResource != r)
        throw std::runtime_error("GetCreateTaskResource: must set +0x44");
    // second call: returns the existing (no alloc)
    resetSeams();
    void* r2 = imp.GetCreateTaskResource();
    if (r2 != r || g_allocCalls != 0 || g_resCtor != 0)
        throw std::runtime_error("GetCreateTaskResource: must return existing");
    std::free(r);
}

// ── 14. The Consign* (0x355db0..0x356170): the create-task setup ────────────
static void test_consign() {
    resetSeams();
    ALTaskImp imp(nullptr);
    imp.ConsignTexture(reinterpret_cast<void*>(0x300));
    if (g_allocCalls != 1 || g_allocSize != 0x7c)
        throw std::runtime_error("ConsignTexture: must create (0x7c alloc)");
    if (g_resCtor != 1 || g_resLoad != 1)
        throw std::runtime_error("ConsignTexture: must ctor + Load");
    if (imp.createTaskResource == nullptr)
        throw std::runtime_error("ConsignTexture: must set +0x44");
    // second Consign (the resource is set): no new alloc
    resetSeams();
    imp.ConsignArchive(reinterpret_cast<void*>(0x310));
    if (g_allocCalls != 0 || g_resCtor != 0)
        throw std::runtime_error("ConsignArchive: must NOT re-create");
    std::free(imp.createTaskResource);
}

// ── 15. Exec (0x3561e8): the early + main paths ─────────────────────────────
static void test_exec() {
    // early path (param3 == 0): DoExec(out, param2) + flag4a = 0
    resetSeams();
    {
        ALTaskImp imp(&g_altask);
        imp.execCallback = cbFixture;
        uint32_t buf[2] = {1, 2};
        void* r = imp.Exec(buf, 0x400, 0);
        if (g_cbCalls != 1 || g_cbArg3 != 0x400)
            throw std::runtime_error("Exec early: must DoExec(out, param2)");
        if (imp.flag4a != 0)
            throw std::runtime_error("Exec early: must clear flag4a");
        if (r != buf)
            throw std::runtime_error("Exec early: must return out");
        if (g_load.size() != 0 || g_unload.size() != 0 || g_resLoad != 0)
            throw std::runtime_error("Exec early: must not load/unload");
    }
    // main path (param3 != 0): Load(+0x44), LoadResource(consign), DoExec,
    // UnloadResource(consign), UnloadResource(loaded), Unload(+0x44) x2,
    // loaded.count = 0, flag4a = 0
    resetSeams();
    {
        ALTaskImp imp(&g_altask);
        imp.execCallback = cbFixture;
        imp.consignList.elements =
            static_cast<uint32_t*>(std::malloc(1 * sizeof(uint32_t)));
        imp.consignList.elements[0] = 0x500;
        imp.consignList.count = 1;
        imp.loadedList.elements =
            static_cast<uint32_t*>(std::malloc(1 * sizeof(uint32_t)));
        imp.loadedList.elements[0] = 0x510;
        imp.loadedList.count = 1;
        imp.createTaskResource = reinterpret_cast<void*>(0xdead0);
        imp.flag4a = 1;
        uint32_t buf[2] = {1, 2};
        void* r = imp.Exec(buf, 0x401, 1);
        if (g_resLoad != 1)
            throw std::runtime_error("Exec main: must Load the create-task");
        if (g_load.size() != 1 || g_load[0] != 0x500)
            throw std::runtime_error("Exec main: must LoadResource(consign)");
        if (g_cbCalls != 1 || g_cbArg3 != 0x401)
            throw std::runtime_error("Exec main: must DoExec(out, param2)");
        if (g_unload.size() != 2 || g_unload[0] != 0x500 || g_unload[1] != 0x510)
            throw std::runtime_error("Exec main: must UnloadResource(consign+loaded)");
        if (g_resUnload != 2)
            throw std::runtime_error("Exec main: must Unload the create-task x2");
        if (imp.loadedList.count != 0 || imp.flag4a != 0)
            throw std::runtime_error("Exec main: must clear loaded.count + flag4a");
        if (r != buf)
            throw std::runtime_error("Exec main: must return out");
    }
}

// ── 16. The D1 destructor (0x3549d4): GlobalUseCount-- + release + frees ────
static void test_destructor() {
    resetSeams();
    g_ALTask_GlobalUseCount() = 5;
    {
        ALTaskImp imp(nullptr);
        imp.createTaskResource = reinterpret_cast<void*>(0xdead0);
        imp.consignList.elements =
            static_cast<uint32_t*>(std::malloc(1 * sizeof(uint32_t)));
        imp.consignList.count = 1;
        imp.loadedList.elements =
            static_cast<uint32_t*>(std::malloc(1 * sizeof(uint32_t)));
        imp.loadedList.count = 1;
        // scope-exit -> the D1 destructor
    }
    // The ctor incremented (5 -> 6) and the D1 dtor decremented (6 -> 5):
    // the net is 0, so the count is back to the initial 5. (If the dtor did
    // not decrement, it would be 6.)
    if (g_ALTask_GlobalUseCount() != 5)
        throw std::runtime_error("~ALTaskImp: must decrement GlobalUseCount");
    if (g_resVtable4 != 1)
        throw std::runtime_error("~ALTaskImp: must release the create-task (vtable[4])");
    if (g_freeCalls != 2)
        throw std::runtime_error("~ALTaskImp: must free both list element arrays");
}

// ── 17. SetLogLevel (0x3562b0): the bx lr stub ──────────────────────────────
static void test_setloglevel() {
    resetSeams();
    ALTaskImp imp(nullptr);
    imp.SetLogLevel();
    if (g_allocCalls != 0 || g_resLoad != 0 || g_load.size() != 0)
        throw std::runtime_error("SetLogLevel: must be a no-op stub");
}

int main() {
    resetSeams();
    test_vtable();
    printf("[PASS] vtable\n");
    test_ctor();
    printf("[PASS] ctor\n");
    test_createdintf();
    printf("[PASS] createdintf\n");
    test_getsystemclassid();
    printf("[PASS] getsystemclassid\n");
    test_doexec();
    printf("[PASS] doexec\n");
    test_addresource();
    printf("[PASS] addresource\n");
    test_loadresource();
    printf("[PASS] loadresource\n");
    test_loadallresource();
    printf("[PASS] loadallresource\n");
    test_unloadresource();
    printf("[PASS] unloadresource\n");
    test_unloadallresource();
    printf("[PASS] unloadallresource\n");
    test_request_methods();
    printf("[PASS] request_methods\n");
    test_getresourceid();
    printf("[PASS] getresourceid\n");
    test_getcreatetaskresource();
    printf("[PASS] getcreatetaskresource\n");
    test_consign();
    printf("[PASS] consign\n");
    test_exec();
    printf("[PASS] exec\n");
    test_destructor();
    printf("[PASS] destructor\n");
    test_setloglevel();
    printf("[PASS] setloglevel\n");
    printf("al_task_imp_test: all tests passed\n");
    return 0;
}
